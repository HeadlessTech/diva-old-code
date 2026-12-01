// RequestsResponse.h
#pragma once

#include "Global.h"
#include "MQTT.h"
#include "Dispense.h"
#include "display.h"

// Callback registered by the main sketch to reset the RFID debounce state
// (lastRfidTag / lastRfidTime) whenever the RFID reader is restarted.
// This prevents a held card from instantly re-triggering after a dispense.
static void (*_rfidResetCallback)() = nullptr;
inline void setRfidResetCallback(void (*fn)()) { _rfidResetCallback = fn; }

// Callback registered by the main sketch to start the same-card cool-down
// after a card dispense (see CARD_COOLDOWN_MS in All_in_One.ino).
static void (*_cardCooldownCallback)() = nullptr;
inline void setCardCooldownCallback(void (*fn)()) { _cardCooldownCallback = fn; }

#if defined(HAS_RFID_MODULE)
// C-belt: flush any RFID tag events the reader queued while we were busy
// (dispensing / reconnecting), WITHOUT tearing down the HardwareSerial.
// Uses the library's own read path (no Serial1 buffer-sharing assumptions)
// and avoids the rdm6300 end()/begin() pair that leaks ~150 bytes per call.
// The 5 s sketch debounce (lastRfidTag / lastRfidTime) is the real gate that
// prevents a held / rapidly re-tapped card from re-firing a dispense.
void flushRfidReader() {
  for (uint8_t i = 0; i < 4; i++) { rdm6300.get_new_tag_id(); delay(5U); }
  if (_rfidResetCallback) _rfidResetCallback();
}
#endif

bool sendSyncRequest(bool isAcknowledgement) {
  globalData.isServerCommunication = false;

  StaticJsonDocument<48> mqttDocToSend;

  Serial.println("Sending sync request...");
  
  if (!establishMqttConnection(RecoveryImageMode::NONE)) {
    return false;
  }

  int lastDispenseNo = 0;
  getLastDispenseNo(lastDispenseNo);
  // Only skip if this is an acknowledgement send and there is no
  // dispense number to acknowledge. A plain sync (isAcknowledgement=false)
  // must always be published so the machine gets the initial stock count.
  if (isAcknowledgement && lastDispenseNo == 0) return true;

  mqttDocToSend["info"] = "sync";
  if (isAcknowledgement) mqttDocToSend["dispenseNo"] = lastDispenseNo;

  mqttDocToSend.shrinkToFit();

  char mqtt_buffer[48];

  serializeJson(mqttDocToSend, mqtt_buffer);

  if (!publishBuffer(mqtt_buffer, RecoveryImageMode::CONNECT_FAIL)) {
    return false;
  }

  Serial.print("Published: ");
  Serial.println(mqtt_buffer);
  return true;
}

// rfid: the card number, or nullptr for cash. sizeId: the group on a
// two-group machine (SIZE_BELT / SIZE_PANTY), otherwise nullptr.
// e.g. {"rfid":"4294967295","info":"dispense","size":"PANTY"} (56 chars)
bool sendDispenseRequest(const char* rfid, const char* sizeId = nullptr) {
  // Run the MQTT loop briefly instead of blocking — keeps the SSL connection
  // alive and avoids the 1 s dead-window that triggered reconnects.
  mqtt.loop();

  StaticJsonDocument<96> mqttDocToSend;

  if (rfid != nullptr) mqttDocToSend["rfid"] = rfid;
  mqttDocToSend["info"] = "dispense";
  if (sizeId != nullptr) mqttDocToSend["size"] = sizeId;

  char mqtt_buffer[96];

  serializeJson(mqttDocToSend, mqtt_buffer);

  if (!publishBuffer(mqtt_buffer, RecoveryImageMode::DISPENSE_FAIL)) {
    return false;
  }

  Serial.print("Published: ");
  Serial.println(mqtt_buffer);

  DispenseRequest currentDispReq;
  currentDispReq.isExpectingResponse = true;
  currentDispReq.requestedAt = millis();
  setDispenseRequest(currentDispReq);
  return true;
}


void handleDispenseResponse(JsonDocument mqttDoc) {
  int status = mqttDoc["status"];

  Serial.println(status);

  switch (status) {
    case 200:
      {
        int newDispenseNo = mqttDoc["dispenseNo"].as<int>();
        setLastDispenseNo(newDispenseNo);
        String type = mqttDoc["type"];

        if (type == "bkash") {
#if defined(HAS_BKASH_MODULE)
          showImage(bkashComplete_t);
#endif
          delay(1000U);
        } else {
          // was I expecting a dispense ?
          DispenseRequest currentDispReq;
          getDispenseRequest(currentDispReq);
          if (currentDispReq.isExpectingResponse) {
            Serial.println("Removing expectations...");
            currentDispReq.isExpectingResponse = false;
            currentDispReq.requestedAt = 0;
            setDispenseRequest(currentDispReq);
          }
        }

        Serial.println(newDispenseNo);

        setGlobalState(GLOBAL_STATE::DISPENSE);
        // show image
        showImage(dispensing_t);
        delay(100U);

        // A dispense is confirmed (and charged) only if every motor turn
        // completed; see dispenseProcess(). Reporting only: the motors run as before.
        bool allTurnsCompleted = true;

        // check if multiple columns are specified
        if (mqttDoc.containsKey("columns")) {
          JsonArray columns = mqttDoc["columns"];
          Serial.print("Dispensing multiple products: ");
          Serial.println(columns.size());
          
          for (int i = 0; i < columns.size(); i++) {
            int col = columns[i];
            Serial.print("Dispensing from column: ");
            Serial.println(col);
            
            // set column for motor selection
            if (!dispenseProcess(col)) allTurnsCompleted = false;
            mqtt.loop();

            // Brief inter-dispense pause — keep MQTT alive throughout.
            for (int j = 0; j < 2; j++) { mqtt.loop(); delay(100U); }
          }
        } else {
          // single column dispense (existing logic)
          int column = mqttDoc["column"];
          if (!dispenseProcess(column)) allTurnsCompleted = false;
          mqtt.loop();
        }
        if (allTurnsCompleted) {
          showImage(collectProduct_t);
          setGlobalState(GLOBAL_STATE::SYNC);
          sendSyncRequest(true);
        } else {
          // Not confirmed: the server keeps the dispense open (no points or
          // stock deducted; bKash is refunded by the refund job), and its
          // repeated command is ignored because the number is in the history.
          Serial.println("Dispense not confirmed: motor fault");
          showImage(somethingWentWrong_t);
          setGlobalState(GLOBAL_STATE::SYNC);
          sendSyncRequest(false);  // plain sync: stock count only
          // ~3 s on screen together with the wait below, like the other errors
          for (uint8_t i = 0; i < 4; i++) { mqtt.loop(); delay(250U); }
        }

#if defined(HAS_RFID_MODULE)
        // The card that asked for this dispense is ignored for a while, so
        // tapping on doesn't give another pad by accident (not for bKash).
        if (type != "bkash" && _cardCooldownCallback) _cardCooldownCallback();

        // Flush any tags the reader buffered during the dispense (the motor run
        // can take a few seconds, during which the library wasn't being polled),
        // then reset the 5 s debounce so a card held throughout can't re-fire.
        // We no longer end()/begin() the reader - that leaks a HardwareSerial.
        flushRfidReader();
#endif

        setGlobalState(GLOBAL_STATE::IDLE);
        for (uint8_t i = 0; i < 8; i++) { mqtt.loop(); delay(250U); }
        break;
      }
    case 400:
      Serial.println("UnAuthorized request");
      showImage(unauthorizedRequest_t);
      delay(3000U);
      break;
    case 402:
      Serial.println("RFID BLOCKED");
#if defined(HAS_RFID_MODULE)
      showImage(rfidBlocked_t);
#else
      showImage(somethingWentWrong_t);
#endif
      delay(3000U);
      break;
    case 403:
      Serial.println("Limit crossed");
#if defined(HAS_RFID_MODULE)
      showImage(rfidLimitCrossed_t);
#else
      showImage(somethingWentWrong_t);
#endif
      delay(3000U);
      break;
    case 404:
      Serial.println("Product not found");
      showImage(refill_t);
      delay(3000U);
      break;
    case 405:
      // There is no "not enough points" image; "limit crossed" is the
      // closest message (reusing it costs no memory).
      Serial.println("Not enough points");
#if defined(HAS_RFID_MODULE)
      showImage(rfidLimitCrossed_t);
#else
      showImage(somethingWentWrong_t);
#endif
      delay(3000U);
      break;
    default:
      Serial.println("invalid status code");
      showImage(somethingWentWrong_t);
      delay(1500U);
      showImage(tryAgain_t);
      delay(1500U);
      break;
  }

  if (status != 200) {
    if (!globalData.hasStock) {
      showImage(refill_t);
      setGlobalState(GLOBAL_STATE::EMPTY_STOCK);
      Serial.println("product sesh.");
    }

    // was I expecting a dispense ?
    DispenseRequest currentDispReq;
    getDispenseRequest(currentDispReq);
    if (currentDispReq.isExpectingResponse) {
      Serial.println("Removing expectations...");
      currentDispReq.isExpectingResponse = false;
      currentDispReq.requestedAt = 0;
      setDispenseRequest(currentDispReq);
    }
  }
}

void handleSyncResponse(const JsonDocument& mqttDoc) {
  int status = mqttDoc["status"];

  switch (status) {
    case 200:
      {
        globalData.isServerCommunication = true;

        int count = mqttDoc["count"].as<int>();
        globalData.hasStock = count >= 1;

#if IS_TWO_GROUP
        // Per-group stock: the server sends "stock" (by size ID) for machines
        // with more than one size.
        if (mqttDoc.containsKey("stock")) {
          JsonObjectConst stockObj = mqttDoc["stock"].as<JsonObjectConst>();
          sizeStock.belt  = stockObj[SIZE_BELT]  | (uint16_t)0;
          sizeStock.panty = stockObj[SIZE_PANTY] | (uint16_t)0;
          Serial.printf("Size stock - BELT: %u, PANTY: %u\n", sizeStock.belt, sizeStock.panty);
        }
#endif

        GLOBAL_STATE state;
        getGlobalState(state);
        if (count <= 0) {
          setGlobalState(GLOBAL_STATE::EMPTY_STOCK);
          Serial.println("product sesh.");
        } else if (state == GLOBAL_STATE::AWAITING_RFID) {
          // Two-group: a customer chose a group and is about to tap the
          // card. A sync reply (every 90 s) used to end that wait here, so
          // the tap was ignored. Keep waiting; the 15 s window still applies.
        } else {
          setGlobalState(GLOBAL_STATE::IDLE);

#if defined(HAS_RFID_MODULE)
          flushRfidReader();
#endif

        }
        break;
      }
    default:
      Serial.println("Something went wrong!");
      break;
  }
}

