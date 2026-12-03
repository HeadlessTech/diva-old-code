// MQTT.h - the tracker's connection to our broker, the same way the vending
// board connects (All_in_One/MQTT.h): PubSubClient over SSLClient, login
// "vms" from broker.h. Client ID <machine ID>-tracker, so neither board knocks
// the other off. It only publishes, to one topic, QoS 0: no last will, status,
// subscriptions or ping (those belong to the vending board).
#pragma once

#include "src/PubSubClient/PubSubClient.h"

#include "broker.h"  // broker address and the machines' login
#include "SSL.h"

#define TRACKER_CLIENT_ID MACHINE_ID "-tracker"
#define trackerTOPIC "vms/" MACHINE_ID "/tracker"
#define MQTT_PACKET_SIZE 256

PubSubClient mqtt;

// In the .ino: restarts the board and keeps an unsent alarm.
void restartTracker(const char* reason);

constexpr unsigned long WIFI_RETRY_MS = 10000UL;
constexpr unsigned long BASE_RETRY_MS = 2000UL;
constexpr unsigned long MAX_RETRY_MS = 60000UL;
constexpr uint8_t RESTART_AFTER_MQTT_FAILS = 4;

bool mqttHasConnected = false;  // since boot

void setupMqtt() {
  mqtt.setServer(MQTT_BROKER, MQTT_PORT);
  mqtt.setBufferSize(MQTT_PACKET_SIZE);
  mqtt.setKeepAlive(30);  // notice a dead connection within about a minute
}

bool connectMqtt() {
  if (!sslClient) {
    initializeSSL();
  } else {
    sslClient->stop();  // drop the old session first, as All_in_One does
    delay(500U);
  }
  mqtt.setClient(*sslClient);

  Serial.println("MQTT Connecting ....");
  if (!mqtt.connect(TRACKER_CLIENT_ID, MQTT_DEVICE_USERNAME, MQTT_DEVICE_PASSWORD)) {
    // PubSubClient state: -4..-1 network/timeout, 2 client ID rejected,
    // 4 wrong username or password, 5 not authorized (see broker.h).
    Serial.printf("MQTT connect failed, state %d\n", mqtt.state());
    return false;
  }
  mqttHasConnected = true;
  Serial.println("MQTT broker Connected!");
  return true;
}

// Called every loop. Keeps Wi-Fi and MQTT up and returns true when connected.
// - No Wi-Fi: tries again every 10 s, without restarting, so the detector
//   keeps watching and alarms wait in its queue.
// - Wi-Fi lost after MQTT was up: restarts, as the vending board does (a
//   broken TLS session in SSLClient is cleared by a restart).
// - MQTT fails with Wi-Fi up: tries again after 4, 8, 16 ... 60 s and
//   restarts after 4 failures in a row.
bool keepConnected() {
  static unsigned long lastTryAt = 0;
  static unsigned long waitMs = 0;
  static uint8_t mqttFails = 0;

  if (WiFi.status() != WL_CONNECTED && mqttHasConnected) restartTracker("Wi-Fi lost");
  if (mqtt.connected()) return true;
  if (waitMs && millis() - lastTryAt < waitMs) return false;
  lastTryAt = millis();

  if (WiFi.status() != WL_CONNECTED) {
    if (!tryWifiConnect()) {
      Serial.println("Could not connect to wifi; trying again in 10 s");
      lastTryAt = millis();
      waitMs = WIFI_RETRY_MS;
      return false;
    }
    Serial.printf("Using WiFi Strength: %d\n", WiFi.RSSI());
  }

  if (connectMqtt()) {
    mqttFails = 0;
    waitMs = 0;
    return true;
  }
  if (++mqttFails >= RESTART_AFTER_MQTT_FAILS) restartTracker("MQTT failed 4 times");
  waitMs = min(BASE_RETRY_MS << mqttFails, MAX_RETRY_MS);
  lastTryAt = millis();
  Serial.printf("MQTT retry %u in %lu ms\n", mqttFails, waitMs);
  return false;
}

// Publishes on the tracker topic. SSLClient holds written data until its
// engine runs again; mqtt.loop() runs it and sends the data without waiting
// for anything back (as All_in_One does after publishing). Not
// sslClient->flush(): that waits for data from the broker, which never comes
// for a QoS 0 publish, so it timed out after 30 s and broke the connection.
// False if the connection broke while sending.
bool publishTracker(const char* payload) {
  if (!mqtt.connected()) return false;
  if (!mqtt.publish(trackerTOPIC, payload)) return false;
  mqtt.loop();
  return mqtt.connected();
}
