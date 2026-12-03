// Diva GPS and alarms tracker: the second ESP32 in a machine. It sends the
// machine's GPS position every 15 minutes and a vandalism alarm when the
// MPU6050 detects one, over Wi-Fi to our broker (see MQTT.h). It never
// touches the vending board's topics. Settings: config.h only.
#include "config.h"
#include "config_check.h"
#include "version.h"

#include <esp_attr.h>
#include "AntiTheftDetector.h"
#include "GpsTracker.h"
#include "MQTT.h"
#include "Payloads.h"

constexpr unsigned long GPS_INTERVAL_MS = 15UL * 60UL * 1000UL;
// At most one alarm message per minute; more alarms wait in the queue.
constexpr unsigned long ALARM_MIN_INTERVAL_MS = 60000UL;
// The position must be this fresh to be sent as a fix.
constexpr unsigned long GPS_SNAPSHOT_MAX_AGE_MS = 3000UL;
constexpr unsigned long STATUS_INTERVAL_MS = 15000UL;
// Restart before millis() wraps (49 days), as the vending board does.
constexpr unsigned long RESTART_AFTER_MS = 42UL * 24UL * 3600UL * 1000UL;

bool gpsReady = false;

// An alarm not yet sent when the board restarts on purpose is kept in RTC
// memory, which survives a restart (not a power cut), and sent after it.
RTC_NOINIT_ATTR uint32_t rtcPendingAlarm;
constexpr uint32_t RTC_ALARM_MARK = 0xA1A2A3A4;
bool alarmFromBeforeRestart = false;

void restartTracker(const char* reason) {
  TheftEvent event;
  const bool alarmPending = alarmFromBeforeRestart || peekTheftEvent(event);
  rtcPendingAlarm = alarmPending ? RTC_ALARM_MARK : 0;
  Serial.printf("Restarting: %s%s\n", reason, alarmPending ? " (alarm kept)" : "");
  delay(200U);
  ESP.restart();
}

// --- alarms ---------------------------------------------------------------
void sendPendingAlarm() {
#if !MEASUREMENT_MODE
  static bool hasAttempted = false;
  static unsigned long lastAttemptAt = 0;

  TheftEvent event;
  const bool fromDetector = peekTheftEvent(event);
  if (!alarmFromBeforeRestart && !fromDetector) return;
  if (hasAttempted && millis() - lastAttemptAt < ALARM_MIN_INTERVAL_MS) return;
  hasAttempted = true;
  lastAttemptAt = millis();

  if (!publishTracker(ALARM_PAYLOAD)) {
    restartTracker("alarm publish failed");
    return;
  }
  if (alarmFromBeforeRestart) {
    alarmFromBeforeRestart = false;
  } else {
    acknowledgeTheftEvent();  // removes it from the detector's queue
  }
  Serial.println("Alarm sent on " trackerTOPIC);
#endif
}

// --- GPS ------------------------------------------------------------------
// The first message right after connecting (with or without a fix), the
// first fix as soon as there is one, then every 15 minutes. Nothing is
// queued while offline: the next message is the current position.
void sendGpsWhenDue() {
  static bool hasSent = false;
  static bool hasSentFix = false;
  static unsigned long lastSentAt = 0;

  if (!gpsReady) return;
  GpsSnapshot snapshot = {};
  if (!readGpsSnapshot(snapshot)) return;
  // a stopped GPS task must never make old coordinates look live
  if (millis() - snapshot.capturedAtMs > GPS_SNAPSHOT_MAX_AGE_MS) snapshot.fixValid = false;

  const bool firstFix = snapshot.fixValid && !hasSentFix;
  if (hasSent && !firstFix && millis() - lastSentAt < GPS_INTERVAL_MS) return;

  char payload[GPS_PAYLOAD_SIZE];
  if (!formatGpsPayload(payload, sizeof payload, snapshot.fixValid, snapshot.latitude, snapshot.longitude)) return;
  if (!publishTracker(payload)) {
    restartTracker("GPS publish failed");
    return;
  }
  hasSent = true;
  if (snapshot.fixValid) hasSentFix = true;
  lastSentAt = millis();
  Serial.printf("GPS sent: %s\n", payload);
}

// --- status line ------------------------------------------------------------
const char* detectorStateName(AntiTheftState state) {
  switch (state) {
    case AntiTheftState::INITIALIZING: return "starting";
    case AntiTheftState::CALIBRATING: return "calibrating";
#if MEASUREMENT_MODE
    case AntiTheftState::ARMED: return "measuring";
#else
    case AntiTheftState::ARMED: return "armed";
#endif
    case AntiTheftState::ALARM_PENDING: return "alarm";
    case AntiTheftState::SENSOR_FAULT: return "FAULT";
  }
  return "?";
}

// One line every 15 s, e.g.
// [Status] MPU armed, GPS fix 23.780600,90.407000 sats 9 hdop 0.9 nmea +7600
//   bad 0, WiFi -58, MQTT up, heap 180 KB
// "nmea +0" means nothing arrives from the GPS: check its power, TX -> GPIO 16,
// ground. "sats" are the satellites used for the position.
void printStatus() {
  static unsigned long lastAt = 0;
  static uint32_t lastNmeaChars = 0;
  if (lastAt && millis() - lastAt < STATUS_INTERVAL_MS) return;
  lastAt = millis();

  char gpsText[96] = "GPS task not running";
  GpsSnapshot s = {};
  if (gpsReady && readGpsSnapshot(s)) {
    char position[32] = "no fix";
    if (s.fixValid && millis() - s.capturedAtMs <= GPS_SNAPSHOT_MAX_AGE_MS) {
      snprintf(position, sizeof position, "fix %.6f,%.6f", s.latitude, s.longitude);
    }
    char sats[8] = "-", hdop[8] = "-";
    if (s.satellitesValid) snprintf(sats, sizeof sats, "%u", (unsigned)s.satellites);
    if (s.hdopValid) snprintf(hdop, sizeof hdop, "%.1f", s.hdop);
    snprintf(gpsText, sizeof gpsText, "GPS %s sats %s hdop %s nmea +%u bad %u", position, sats, hdop,
             (unsigned)(s.nmeaChars - lastNmeaChars), (unsigned)s.failedChecksums);
    lastNmeaChars = s.nmeaChars;
  }
  char wifi[8] = "down";
  if (WiFi.status() == WL_CONNECTED) snprintf(wifi, sizeof wifi, "%d", (int)WiFi.RSSI());
  char line[192];
  snprintf(line, sizeof line, "[Status] MPU %s, %s, WiFi %s, MQTT %s, heap %u KB",
           detectorStateName(antiTheftState()), gpsText, wifi, mqtt.connected() ? "up" : "down",
           (unsigned)(ESP.getFreeHeap() / 1024));
  // one write, so the sensor task's lines can't land in the middle
  Serial.printf("%s\n", line);
}

// --------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200U);

  Serial.println();
  Serial.println("========================================");
  Serial.printf("Firmware:      %s\n", FW_VERSION);
  Serial.printf("Machine ID:    %s\n", MACHINE_ID);
  Serial.printf("Client ID:     %s\n", TRACKER_CLIENT_ID);
  Serial.printf("Topic:         %s\n", trackerTOPIC);
  Serial.printf("Network:       WIFI (%s)\n", WIFI_SSID);
#if MEASUREMENT_MODE
  Serial.println("Mode:          MEASUREMENT (no alarms; sensor CSV below)");
#else
  Serial.println("Mode:          normal (GPS + alarms)");
#endif
  Serial.println("Pins:          GPS TX->16 RX<-17, MPU6050 SDA 21 SCL 22");
  Serial.printf("Reset reason: %d\n", esp_reset_reason());
  Serial.println("========================================");
  Serial.println();

  // only a restart keeps RTC memory; after power-on it holds random bits
  alarmFromBeforeRestart = esp_reset_reason() != ESP_RST_POWERON && rtcPendingAlarm == RTC_ALARM_MARK;
  rtcPendingAlarm = 0;
  if (alarmFromBeforeRestart) Serial.println("Alarm from before the restart: sending it first");

  gpsReady = beginGps();
  if (!gpsReady) Serial.println("GPS task could not start");
  if (!beginAntiTheft()) Serial.println("MPU6050 task could not start");

  setupMqtt();
  Serial.println("Now we loop.");
}

void loop() {
  printStatus();
  // mqtt.loop() is false when it found the connection gone: reconnect next time
  if (keepConnected() && mqtt.loop()) {
    sendPendingAlarm();
    sendGpsWhenDue();
  }
  // restart when nothing waits to be sent
  TheftEvent event;
  if (millis() > RESTART_AFTER_MS && !alarmFromBeforeRestart && !peekTheftEvent(event)) {
    restartTracker("42 days of uptime");
  }
  delay(20U);
}
