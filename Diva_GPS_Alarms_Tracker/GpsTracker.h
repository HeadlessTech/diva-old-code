// GpsTracker.h - the GPS receiver, read in its own task.
#pragma once

#include <Arduino.h>

struct GpsSnapshot {
  uint32_t capturedAtMs;
  // a fresh (at most 3 s old), finite position inside the world map, not (0, 0)
  bool fixValid;
  double latitude;
  double longitude;
  // diagnostics for the status line
  bool satellitesValid;
  uint32_t satellites;  // satellites used for the position
  bool hdopValid;
  double hdop;          // horizontal precision (lower is better; under 2 is good)
  uint32_t nmeaChars;   // characters received from the GPS since boot
  uint32_t failedChecksums;
};

bool beginGps();
bool readGpsSnapshot(GpsSnapshot &snapshot);
