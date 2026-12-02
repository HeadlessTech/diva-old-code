// Payloads.h - the messages the tracker sends on vms/<machine ID>/tracker.
// The VMS reads them in routes/tracker (tracker.validator.ts); change both
// together. Pure code, tested on the computer (tests/host/tracker_payloads_test.cpp).
#pragma once

#include <stdio.h>
#include <string.h>

#define ALARM_PAYLOAD "{\"info\":\"alarm\",\"type\":\"VANDALIZATION\"}"

// e.g. {"info":"gps","fixValid":true,"latitude":23.780600,"longitude":90.407000}
// or   {"info":"gps","fixValid":false,"latitude":null,"longitude":null}
// The caller passes only positions that passed the fix checks (GpsTracker).
// Returns false if the buffer is too small.
inline bool formatGpsPayload(char* buf, size_t size, bool fixValid, double latitude, double longitude) {
  int n;
  if (fixValid) {
    n = snprintf(buf, size, "{\"info\":\"gps\",\"fixValid\":true,\"latitude\":%.6f,\"longitude\":%.6f}",
                 latitude, longitude);
  } else {
    n = snprintf(buf, size, "{\"info\":\"gps\",\"fixValid\":false,\"latitude\":null,\"longitude\":null}");
  }
  return n > 0 && static_cast<size_t>(n) < size;
}

// The longest GPS payload (-90.000000, -180.000000) is 76 characters.
#define GPS_PAYLOAD_SIZE 96
