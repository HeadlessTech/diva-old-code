// Diva vending machine firmware, for every machine type.
// Per-machine settings are in config.h (the only file to edit per machine).
#include "config.h"
#include "config_check.h"

#include "src/ArduinoJson/ArduinoJson.h"
#include "src/MultiButton/PinButton.h"

#if defined(HAS_RFID_MODULE)
#include "src/Rdm6300/rdm6300.h"
Rdm6300 rdm6300;
#endif

#include "Global.h"
#include "Client.h"
#include "MQTT.h"
#include "Dispense.h"
#include "RequestsResponse.h"
#if defined(HAS_CASH_MODULE)
#include "FeatureCash.h"
#endif
#include "display.h"

#if IS_TWO_GROUP
PinButton topButton(GPIO_NUM_39);     // chooses the BELT group
PinButton bottomButton(GPIO_NUM_36);  // chooses the PANTY group
#else
PinButton pushButton(GPIO_NUM_39);    // cash: start accepting a note
PinButton resetButton(GPIO_NUM_36);   // sync now; long press: reconnect
#endif

uint32_t lastRfidTag = 0;
unsigned long lastRfidTime = 0;
// 5 s cooldown: long enough to survive a motor run + sync round-trip so the
// card cannot re-trigger immediately after a dispense or after reconnect.
const unsigned long RFID_DEBOUNCE_MS = 5000;

// Same-card cool-down: after a card dispense, that card is ignored for this
// long, so tapping on (the user thinks it didn't work) doesn't give another
// pad and take more points. Other cards are not affected.
const unsigned long CARD_COOLDOWN_MS = 5000;
uint32_t cooldownTag = 0;
unsigned long cooldownStartedAt = 0;

bool isCardCoolingDown(uint32_t tag, unsigned long now) {
  if (tag != cooldownTag || now - cooldownStartedAt >= CARD_COOLDOWN_MS) return false;
  Serial.println("Same card again right after its dispense: ignored (cool-down)");
  return true;
}

static bool pongPending = false; // toggled by onMQTT handler

#if IS_TWO_GROUP

// A group button chooses the group (the customer then taps the card within
// GROUP_RFID_TIMEOUT_MS). A press of any length counts: a firm press (from
// 0.3 s) is a "long click" to the button library.
void checkTopButton() {
  // In dual-group mode, push button (GPIO39) = Top group selector
  topButton.update();

  if (topButton.isSingleClick() == 1 || topButton.isLongClick() == 1) {
    GLOBAL_STATE currState;
    getGlobalState(currState);
    DispenseRequest currentDispReq;
    getDispenseRequest(currentDispReq);
    if (currState == GLOBAL_STATE::IDLE && !currentDispReq.isExpectingResponse) {
      Serial.println("Top button pressed - selecting top group");
      // Check local per-size stock before entering AWAITING_RFID
      if (getStockForSize(SIZE_BELT) == 0 && sizeStock.belt == 0 && sizeStock.panty == 0) {
        // could be sizeStock not populated yet (first sync); let it through
      } else if (getStockForSize(SIZE_BELT) == 0) {
        Serial.println("BELT stock empty - showing refill");
        showImage(refill_t);
        delay(2000U);
        showImage(pushBtnOrScanQR_t);
        return;
      }
      flushRfidReader();
      selectedGroup = SIZE_BELT;
      groupSelectedAt = millis();
      setGlobalState(GLOBAL_STATE::AWAITING_RFID);
      showImage(holdRfid_t);
    } else if (currState == GLOBAL_STATE::AWAITING_RFID) {
      // Switch group selection while already waiting
      Serial.println("Switching to top group");
      selectedGroup = SIZE_BELT;
      groupSelectedAt = millis();
    }
  }
}

void checkBottomButton() {
  bottomButton.update();

  if (bottomButton.isSingleClick() == 1 || bottomButton.isLongClick() == 1) {
    GLOBAL_STATE currState;
    getGlobalState(currState);
    DispenseRequest currentDispReq;
    getDispenseRequest(currentDispReq);
    if (currState == GLOBAL_STATE::IDLE && !currentDispReq.isExpectingResponse) {
      Serial.println("Bottom button pressed - selecting bottom group");
      // Check local per-size stock before entering AWAITING_RFID
      if (getStockForSize(SIZE_PANTY) == 0 && sizeStock.belt == 0 && sizeStock.panty == 0) {
        // could be sizeStock not populated yet (first sync); let it through
      } else if (getStockForSize(SIZE_PANTY) == 0) {
        Serial.println("PANTY stock empty - showing refill");
        showImage(refill_t);
        delay(2000U);
        showImage(pushBtnOrScanQR_t);
        return;
      }
      flushRfidReader();
      selectedGroup = SIZE_PANTY;
      groupSelectedAt = millis();
      setGlobalState(GLOBAL_STATE::AWAITING_RFID);
      showImage(holdRfid_t);
    } else if (currState == GLOBAL_STATE::AWAITING_RFID) {
      // Switch group selection while already waiting
      Serial.println("Switching to bottom group");
      selectedGroup = SIZE_PANTY;
      groupSelectedAt = millis();
    }
  }
}

void checkButtons() {
  checkTopButton();
  checkBottomButton();
}

void checkButtonsWhileConnecting() {
  checkButtons();
}

#else  // standard machines

void checkPushButton() {
#ifdef HAS_CASH_MODULE
  pushButton.update();
  if (pushButton.isSingleClick() == 1 || pushButton.isLongClick() == 1) {
    Serial.println("Pressed push button");

    // Guard: only start cash flow when idle and not waiting for another response
    GLOBAL_STATE currBtnState;
    getGlobalState(currBtnState);
    if (currBtnState != GLOBAL_STATE::IDLE) return;

    DispenseRequest currBtnDispReq;
    getDispenseRequest(currBtnDispReq);
    if (currBtnDispReq.isExpectingResponse) return;

    bool isOk = checkServerCommunicationForCashAcceptor();
    if (isOk) {
      turnOnCashAcceptor();
    }
#if defined(HAS_RFID_MODULE)
    // The reader keeps card taps while the cash screens are up (up to 15 s +
    // 50 s); without this a card tapped then would start a dispense
    // afterwards. Drop them: the user taps again to use the card.
    flushRfidReader();
#endif
  }
#endif
}


void checkResetButton() {
  resetButton.update();
  if (resetButton.isSingleClick() == 1) {
    Serial.println("Pressed reset button");
    sendSyncRequest(false);
  }
  if (resetButton.isLongClick() == 1) {
    showImage(connecting_t);
    Serial.println("Long pressed reset button");
    pickBestClient();
    setupMqtt();
    sendSyncRequest(false);
  }
}

void checkButtonsWhileConnecting() {
  checkResetButton();
}

#endif  // IS_TWO_GROUP


unsigned long monitorStart = millis();
unsigned long monitorInterval = 15000UL;
unsigned long syncStart = millis();
unsigned long syncInterval = 90000UL;
void monitorHealth() {
  unsigned long currentMillis = millis();
  // free memory in the serial log, for anyone reading it on site
  if (currentMillis - monitorStart >= monitorInterval) {
    Serial.printf("\n[System Monitor] Free heap at runtime: %.2f KB\n\n", ESP.getFreeHeap() / 1024.0);
    monitorStart = currentMillis;
  }

  if (currentMillis - syncStart >= syncInterval) {
    // send a sync request to server to keep connection open
    sendSyncRequest(false);
    syncStart = currentMillis;
  }

  // more than 42 days of uptime
  if (currentMillis > 3628800000) {
    GLOBAL_STATE state;
    getGlobalState(state);
    if (state == GLOBAL_STATE::IDLE || state == GLOBAL_STATE::EMPTY_STOCK) {
      // restart when not busy
      ESP.restart();
    }
  }
}

void setup() {
  // Motors off before anything else. Until a motor pin is driven, the motor
  // driver's input floats and the motor can turn: the springs move whenever
  // the board starts with the machine powered (flashing, or a restart after a
  // connection failure). Set the level first, so the pin never drives HIGH.
  // Flashing and the bootloader come before this: flash with the machine off.
  for (auto motorPin : motorPins) {
    digitalWrite(motorPin, LOW);
    pinMode(motorPin, OUTPUT);
  }

  setCpuFrequencyMhz(240);
  Serial.begin(115200);

  delay(500);

  // ---- Configuration from config.h (one-shot boot log) ----
  Serial.println();
  Serial.println("========================================");
  Serial.printf("Firmware:      %s\n", FW_VERSION);
  Serial.printf("Machine ID:    %s\n", MACHINE_ID);
  Serial.printf("Machine type:  %s\n", IS_TWO_GROUP ? "TWO_GROUP_160" : "STANDARD");
  Serial.printf("Machine size:  %d\n", MACHINE_SIZE);
#ifdef USE_WIFI
  Serial.printf("Network:       WIFI (%s)\n", WIFI_SSID);
#else
  Serial.println("Network:       GSM");
#endif
  Serial.printf("Modules:       RFID %s, BKASH %s, CASH %s\n", HAS_RFID ? "yes" : "no",
                HAS_BKASH ? "yes" : "no", HAS_CASH ? "yes" : "no");

  delay(200U);
  Serial.printf("CPU Freq: %d MHz\n", getCpuFrequencyMhz());
  Serial.printf("XTAL Freq: %d MHz\n", getXtalFrequencyMhz());
  Serial.printf("Reset reason: %d\n", esp_reset_reason());

  Serial.println("========================================");
  Serial.println();

#if defined(HAS_CASH_MODULE)
  pinMode(NOTE_ACCEPTOR_RX, INPUT_PULLUP);
  pinMode(NOTE_ACCEPTOR_TX, OUTPUT);

  turnOffCashAcceptor();
#endif

  for (auto limitSwitch : motorLimitSwitches) {
    pinMode(limitSwitch, INPUT_PULLUP);
  }
  // (motor pins: set first thing in setup())

  delay(100U);

  Serial.printf("Free heap before display: %u\n", (unsigned)ESP.getFreeHeap());
  displayInit();
  Serial.printf("Free heap after display:  %u\n", (unsigned)ESP.getFreeHeap());
  showImage(welcome_t);
  delay(2000U);

  // Restore dispense-no history from NVS BEFORE MQTT connects, so the dedup
  // guard is active the moment an inflight broker message could arrive.
  loadDispenseHistory();

  setGlobalState(GLOBAL_STATE::CONNECT);
  showImage(connecting_t);
  pickBestClient();

  showImage(connecting_t);
  Serial.println("Setting up MQTT");
  setupMqtt();

  delay(50U);
  while (!establishMqttConnection()) {
    checkButtonsWhileConnecting();
  }

  sendSyncRequest(false);

  Serial.println("Now we loop.");
  showModuleImage();

#if defined(HAS_RFID_MODULE)
  rdm6300.begin(GPIO_NUM_5);
#endif
  
  // Register the mqtt.loop() callback so runMotorSpring() can keep the
  // MQTT/SSL connection alive while the motor is spinning.
  setMqttLoopCallback([]() { mqtt.loop(); });
  
#if defined(HAS_RFID_MODULE)
  setRfidResetCallback([]() { lastRfidTag = 0; lastRfidTime = millis(); });
  // lastRfidTag is still the card that asked for the dispense at this point
  setCardCooldownCallback([]() { cooldownTag = lastRfidTag; cooldownStartedAt = millis(); });
  // make internal reader debounce match our constant (ms)
  rdm6300.set_tag_timeout(RFID_DEBOUNCE_MS);
  Serial.println("RFID listener started");
#endif
}


#if IS_TWO_GROUP

// Two-group 160 machine (from All_in_One_Weird): a group button, then the card.
void loopTwoGroup() {
  monitorHealth();

  pickBestClientInLoop();

  if (!mqtt.connected()) {
    showImage(connecting_t);

    setGlobalState(GLOBAL_STATE::CONNECT);
    Serial.println("MQTT not connected");
    while (!establishMqttConnection()) {
      checkButtons();
      if (globalData.mqttReconnectAttempts >= 3) {
        pickBestClient();
      }
      monitorHealth();
    }

  #if defined(HAS_RFID_MODULE)
    // Flush any tags the reader buffered while we were stuck reconnecting and
    // reset the debounce, without ending/beginning the reader (which leaks a
    // HardwareSerial on every call in this library).
    flushRfidReader();
  #endif
    return;
  }

  mqtt.loop();

  if (pongPending) {
    drainInbound();
    // server asked with a ping, send a pong to server
    Serial.printf("Sending pong to %s\n", pingTOPIC);
    mqtt.publish(pingTOPIC, "pong");
    mqtt.loop();
    pongPending = false;
  }

  sendCurrentStatusInLoop();

  if (!globalData.hasStock) {
    // Non-blocking empty-stock wait: keep the outer loop alive so
    // monitorHealth, pickBestClientInLoop, RFID, and push buttons paths all
    // still run. Auto re-request stock every 30s so the device recovers
    // without a reset-button press when the server restocks.
    // The refill screen is asked for on every pass (showImage only draws a
    // change): the sync reply sets EMPTY_STOCK itself, so drawing it only on
    // entering EMPTY_STOCK left "collect your pad" on screen.
    GLOBAL_STATE refillState;
    getGlobalState(refillState);
    if (refillState != GLOBAL_STATE::EMPTY_STOCK) {
      setGlobalState(GLOBAL_STATE::EMPTY_STOCK);
    }
    showImage(refill_t);

    mqtt.loop();
    checkButtons();
    sendCurrentStatusInLoop();

    static unsigned long lastRefillSyncAt = 0UL;
    if (millis() - lastRefillSyncAt > 30000U) {
      sendSyncRequest(false);
      lastRefillSyncAt = millis();
    }
  } else {
    // we got stock !

    GLOBAL_STATE currState;
    getGlobalState(currState);

    DispenseRequest currentDispReq;
    getDispenseRequest(currentDispReq);

    if (currState == GLOBAL_STATE::IDLE && !currentDispReq.isExpectingResponse) {
      showImage(pushBtnOrScanQR_t);
    }

    // check for push button (cash/group selection)
    checkButtons();

#if defined(HAS_CASH_MODULE)
    // Cash flow can block for a while and mutate both state and pending
    // request tracking. Refresh before making RFID/timeout decisions.
    getGlobalState(currState);
    getDispenseRequest(currentDispReq);
#endif

    // --- Dual-group mode: button press → AWAITING_RFID → RFID tap → dispense ---
    if (currState == GLOBAL_STATE::AWAITING_RFID) {
      if (millis() - groupSelectedAt > GROUP_RFID_TIMEOUT_MS) {
        // timed out
        Serial.println("Group selection timeout - returning to idle");
        flushRfidReader();
        selectedGroup = nullptr;
        setGlobalState(GLOBAL_STATE::IDLE);
        showImage(pushBtnOrScanQR_t);
      } else if (currentDispReq.isExpectingResponse) {
        // Awaiting server response: keep MQTT alive and watch for timeout.
        // RFID is intentionally not read here; a held card must not
        // re-trigger after the debounce expires while a request is pending
        mqtt.loop();
        getDispenseRequest(currentDispReq);

        // give up gracefully after 25s instead of rebooting.
        // the broker (cleanSession=false) still holds the queued response;
        // when it arrives later, handleDispenseResponse will run the motor
        // and the NVS-persisted dedup history prevents a double-dispense.
        if (currentDispReq.isExpectingResponse && millis() - currentDispReq.requestedAt > 25000U) {
          Serial.println("Dispense response timed out - giving up gracefully (no reboot)");
          currentDispReq.isExpectingResponse = false;
          currentDispReq.requestedAt = 0;
          setDispenseRequest(currentDispReq);
          showImage(tryAgain_t);
          delay(2000U);
          selectedGroup = nullptr;
          setGlobalState(GLOBAL_STATE::IDLE);
        }
      } 
#if defined(HAS_RFID_MODULE)
      else if (rdm6300.get_new_tag_id()) {
        uint32_t currentTag = rdm6300.get_tag_id();

        unsigned long currentTime = millis();

        // Only process if it's a different tag or enough time has passed
        if (!isCardCoolingDown(currentTag, currentTime) &&
          (currentTag != lastRfidTag ||
          (currentTime - lastRfidTime) > RFID_DEBOUNCE_MS)) {
          
          showImage(rfidProcessing_t);
          String rfid = String(currentTag);
          Serial.print("RFID read: ");
          Serial.println(rfid);
          Serial.print("Selected group: ");
          Serial.println(selectedGroup);

          // Latch debounce state NOW, before the blocking send call,
          // so any re-read that slips through is already gated.
          lastRfidTag = currentTag;
          lastRfidTime = currentTime;

          if (!sendDispenseRequest(rfid.c_str(), selectedGroup)) {
            recoverConnectionOrRestart("rfid dispense publish failed", RecoveryImageMode::DISPENSE_FAIL);
          }
          selectedGroup = nullptr;
        }
      }
#endif
    } else if (currState == GLOBAL_STATE::IDLE) {
      getDispenseRequest(currentDispReq);
      if (currentDispReq.isExpectingResponse) {
        // A card request is still waiting for the server after the 15 s
        // group window ended. As on standard machines: give up after 25 s
        // and show "try again" instead of rebooting. A late reply still
        // dispenses (the broker keeps it; the saved dispense numbers prevent
        // a double dispense).
        mqtt.loop();
        if (millis() - currentDispReq.requestedAt > 25000U) {
          Serial.println("Dispense response timeout - giving up gracefully (no reboot)");
          currentDispReq.isExpectingResponse = false;
          currentDispReq.requestedAt = 0;
          setDispenseRequest(currentDispReq);
          showImage(tryAgain_t);
          delay(2000U);
          setGlobalState(GLOBAL_STATE::IDLE);
        }
      }
    }

    // Only return to IDLE if we are not in a transient state
    getGlobalState(currState);
    if (currState != GLOBAL_STATE::AWAITING_RFID &&
        currState != GLOBAL_STATE::DISPENSE &&
        currState != GLOBAL_STATE::SYNC) {
      setGlobalState(GLOBAL_STATE::IDLE);
    }
  }
}

#else  // standard machines

void loopStandard() {
  monitorHealth();

  pickBestClientInLoop();

  if (mqtt.connected()) {
    mqtt.loop();

    if (pongPending) {
      drainInbound();
      // server asked with a ping, send a pong to server
      Serial.printf("Sending pong to %s\n", pingTOPIC);
      mqtt.publish(pingTOPIC, "pong");
      mqtt.loop();
      pongPending = false;
    }

    sendCurrentStatusInLoop();

    if (!globalData.hasStock) {
      // Non-blocking empty-stock wait: keep the outer loop alive so
      // monitorHealth, pickBestClientInLoop, RFID, and push-button paths all
      // still run. Auto-re-request stock every 30 s so the device recovers
      // without a reset-button press when the server restocks.
      // The refill screen is asked for on every pass (showImage only draws a
      // change): the sync reply sets EMPTY_STOCK itself, so drawing it only on
      // entering EMPTY_STOCK left "collect your pad" on screen.
      GLOBAL_STATE refillState;
      getGlobalState(refillState);
      if (refillState != GLOBAL_STATE::EMPTY_STOCK) {
        setGlobalState(GLOBAL_STATE::EMPTY_STOCK);
      }
      showImage(refill_t);

      mqtt.loop();
      checkResetButton();
      sendCurrentStatusInLoop();

      static unsigned long lastRefillSyncAt = 0UL;
      if (millis() - lastRefillSyncAt > 30000U) {
        sendSyncRequest(false);
        lastRefillSyncAt = millis();
      }
    } else {
      GLOBAL_STATE currState;
      getGlobalState(currState);

      DispenseRequest currentDispReq;
      getDispenseRequest(currentDispReq);

      if (currState == GLOBAL_STATE::IDLE && !currentDispReq.isExpectingResponse) {
        showModuleImage();
      }

      // check for push button (cash)
      checkPushButton();

      // Cash flow can block for a while and mutate both state and pending
      // request tracking. Refresh before making RFID/timeout decisions.
      getGlobalState(currState);
      getDispenseRequest(currentDispReq);

      if (currState == GLOBAL_STATE::IDLE) {
        if (currentDispReq.isExpectingResponse) {
          // Awaiting server response: keep MQTT alive and watch for timeout.
          // RFID is intentionally not read here — a held card must not
          // re-trigger after the debounce expires while a request is pending.
          mqtt.loop();
          getDispenseRequest(currentDispReq);
          // give up gracefully after 25 s instead of rebooting.
          // The broker (cleanSession=false) still holds the queued response;
          // when it arrives later, handleDispenseResponse will run the motor
          // and the NVS-persisted dedup history prevents a double-dispense.
          if (currentDispReq.isExpectingResponse && millis() - currentDispReq.requestedAt > 25000U) {
            Serial.println("Dispense response timeout - giving up gracefully (no reboot)");
            currentDispReq.isExpectingResponse = false;
            currentDispReq.requestedAt = 0;
            setDispenseRequest(currentDispReq);
            showImage(tryAgain_t);
            delay(2000U);
            setGlobalState(GLOBAL_STATE::IDLE);
          }
        } 
#if defined(HAS_RFID_MODULE)
        else if (rdm6300.get_new_tag_id()) {
          uint32_t currentTag = rdm6300.get_tag_id();

          unsigned long currentTime = millis();

          // Only process if it's a different tag or enough time has passed
          if (!isCardCoolingDown(currentTag, currentTime) &&
            (currentTag != lastRfidTag ||
            (currentTime - lastRfidTime) > RFID_DEBOUNCE_MS)) {

            showImage(rfidProcessing_t);
            String rfid = String(currentTag);
            Serial.print("RFID read: ");
            Serial.println(rfid);

            // Latch debounce state NOW, before the blocking send call,
            // so any re-read that slips through is already gated.
            lastRfidTag = currentTag;
            lastRfidTime = currentTime;

            setGlobalState(GLOBAL_STATE::DISPENSE);
            if (!sendDispenseRequest(rfid.c_str())) {
              recoverConnectionOrRestart("rfid dispense publish failed", RecoveryImageMode::DISPENSE_FAIL);
            }
          }
        }
#endif
      }
      // Reset state to IDLE only when we actually ran the dispense/RFID/cash
      // branch. Do NOT reset in the empty-stock branch - keeping EMPTY_STOCK
      // stable across iterations lets the "enter once" guard above avoid
      // re-flipping the framebuffer every loop tick.
      setGlobalState(GLOBAL_STATE::IDLE);
    }
  } else {
    showImage(connecting_t);

    setGlobalState(GLOBAL_STATE::CONNECT);
    Serial.println("MQTT not connected");
    while (!establishMqttConnection()) {
      checkResetButton();
      if (globalData.mqttReconnectAttempts >= 3) {
        pickBestClient();
      }
      monitorHealth();
    }

#if defined(HAS_RFID_MODULE)
    // Flush any tags the reader buffered while we were stuck reconnecting and
    // reset the debounce, without ending/beginning the reader (which leaks a
    // HardwareSerial on every call in this library).
    flushRfidReader();
#endif
  }
}

#endif  // IS_TWO_GROUP

void loop() {
#if IS_TWO_GROUP
  loopTwoGroup();
#else
  loopStandard();
#endif
}


void onMqttMessage(char* topic, byte* message, unsigned int len) {
  char msg[len + 1];
  memcpy(msg, message, len);
  msg[len] = '\0';

  Serial.println("\n MQTT message received");
  Serial.printf("Topic: %s \n", topic);
  Serial.printf("Message: %s \n", msg);

  if (strcmp(topic, pingTOPIC) == 0 && strcmp(msg, "ping") == 0) {
    pongPending = true;
    return;
  }

  StaticJsonDocument<256> mqttDoc;

  deserializeJson(mqttDoc, msg);

  String info = mqttDoc["info"];

  if (info == "dispense") {
    GLOBAL_STATE currentState;
    getGlobalState(currentState);

    int lastDispenseNo = 0;
    getLastDispenseNo(lastDispenseNo);

    Serial.printf("Last dispenseNo: %d\n", lastDispenseNo);

    int thisDispenseNo = mqttDoc["dispenseNo"].as<int>();
    Serial.printf("This dispenseNo: %d\n", thisDispenseNo);

    // proceed only if not currently dispensing, and the received dispenseNo
    // is not already in our recent history
    if (
      currentState != GLOBAL_STATE::DISPENSE && 
      currentState != GLOBAL_STATE::SYNC &&
      (lastDispenseNo == 0 || !isDispenseInHistory(thisDispenseNo))
      ) {
      handleDispenseResponse(mqttDoc);
    } else {
      Serial.println("Ignoring dispense response: already processed recently.");
    }
  } else if (info == "sync") {
    handleSyncResponse(mqttDoc);
  }
}




