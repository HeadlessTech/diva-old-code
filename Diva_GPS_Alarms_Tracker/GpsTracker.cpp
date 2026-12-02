// GpsTracker.cpp - reads the GPS receiver (NMEA, 9600 baud) on UART2 in its
// own task, so parsing continues while the loop is busy connecting.
#include "GpsTracker.h"

#include <math.h>
#include "src/TinyGPSPlus/TinyGPS++.h"

namespace {
// GPS TX -> GPIO 16 (RX2), GPS RX -> GPIO 17 (TX2, optional)
constexpr int kRxPin = 16;
constexpr int kTxPin = 17;
constexpr uint32_t kBaud = 9600;
constexpr uint32_t kMaxFixAgeMs = 3000;
constexpr uint32_t kMaxInfoAgeMs = 5000;

HardwareSerial gpsSerial(2);
TinyGPSPlus gps;
QueueHandle_t snapshotQueue = nullptr;

void gpsTask(void *) {
  for (;;) {
    while (gpsSerial.available() > 0) gps.encode(gpsSerial.read());

    GpsSnapshot snapshot = {};
    snapshot.capturedAtMs = millis();
    const double lat = gps.location.lat();
    const double lon = gps.location.lng();
    snapshot.fixValid = gps.location.isValid() &&
        gps.location.age() <= kMaxFixAgeMs &&
        isfinite(lat) && isfinite(lon) &&
        lat >= -90.0 && lat <= 90.0 &&
        lon >= -180.0 && lon <= 180.0 &&
        !(lat == 0.0 && lon == 0.0);
    if (snapshot.fixValid) {
      snapshot.latitude = lat;
      snapshot.longitude = lon;
    }

    snapshot.satellitesValid = gps.satellites.isValid() &&
        gps.satellites.age() <= kMaxInfoAgeMs;
    if (snapshot.satellitesValid) snapshot.satellites = gps.satellites.value();
    snapshot.hdopValid = gps.hdop.isValid() &&
        gps.hdop.age() <= kMaxInfoAgeMs && isfinite(gps.hdop.hdop());
    if (snapshot.hdopValid) snapshot.hdop = gps.hdop.hdop();
    snapshot.nmeaChars = gps.charsProcessed();
    snapshot.failedChecksums = gps.failedChecksum();

    xQueueOverwrite(snapshotQueue, &snapshot);
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}
}  // namespace

bool beginGps() {
  gpsSerial.setRxBufferSize(4096);
  gpsSerial.begin(kBaud, SERIAL_8N1, kRxPin, kTxPin);
  snapshotQueue = xQueueCreate(1, sizeof(GpsSnapshot));
  if (!snapshotQueue) return false;
  return xTaskCreate(gpsTask, "diva-gps", 4096, nullptr, 1, nullptr) == pdPASS;
}

bool readGpsSnapshot(GpsSnapshot &snapshot) {
  return snapshotQueue && xQueuePeek(snapshotQueue, &snapshot, 0) == pdTRUE;
}
