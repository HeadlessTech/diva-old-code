// AntiTheftDetector.h - vandalism detection (MPU6050), see the .cpp.
#pragma once

#include <Arduino.h>

// The numbers are the "state" column of the measurement CSV.
enum class AntiTheftState : uint8_t {
  INITIALIZING,   // 0
  CALIBRATING,    // 1
  ARMED,          // 2 (measuring, in measurement mode)
  ALARM_PENDING,  // 3: alarm latched, waiting for stillness to recalibrate
  SENSOR_FAULT    // 4
};

// One alarm, queued (up to 8) until the loop has sent it.

struct TheftEvent {
  uint32_t detectedAtMs;
  float accelDeviationG;
  float gyroDeviationDps;
  float accelThresholdG;
  float gyroThresholdDps;
};

bool beginAntiTheft();
AntiTheftState antiTheftState();
bool peekTheftEvent(TheftEvent &event);
void acknowledgeTheftEvent();
