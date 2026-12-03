// AntiTheftDetector.cpp - vandalism detection with the MPU6050 (accelerometer
// + gyroscope), in its own task at 100 samples per second.
//
// It calibrates a baseline while the machine stands still, then counts a
// sample as suspicious when acceleration or rotation leaves the baseline by
// more than a threshold (noise x multiplier, at least the noise floor). 20
// suspicious samples out of the last 30 make one alarm event; the detector
// then waits for stillness and calibrates a new baseline. In measurement mode
// it only streams the samples as CSV (tools/sensor_lab.py) and never alarms.
#include "AntiTheftDetector.h"

#include <Wire.h>
#include <math.h>
#include "config.h"

namespace {
// MPU6050 on I2C: SDA GPIO 21, SCL GPIO 22.
constexpr uint8_t kSdaPin = 21;
constexpr uint8_t kSclPin = 22;
constexpr uint8_t kMpuAddress = 0x68;
// Above the GPS and Arduino loop tasks (both priority 1).
constexpr UBaseType_t kTaskPriority = 2;

// Detection tuning, unchanged from the first tracker code. Too sensitive for
// a machine in use (door, refill, motor): to be set from recordings.
// Still = rotation changes by at most this between two samples (10 ms)
constexpr float kStillGyroDeltaDps = 3.0f;
constexpr float kStillAccelDeltaG = 0.04f;
constexpr float kCalibMaxAccelStdG = 0.04f;
constexpr float kCalibMaxGyroStdDps = 1.0f;
constexpr float kAccelNoiseFloorG = 0.03f;
constexpr float kGyroNoiseFloorDps = 1.5f;
constexpr float kNoiseMultiplier = 8.0f;
// After an alarm, find a stationary interval and calibrate a new baseline.
constexpr uint32_t kAlarmCooldownMs = 5000;
constexpr uint32_t kRecoveryStableMs = 2000;
constexpr uint32_t kSensorRetryMs = 5000;

constexpr uint8_t kWhoAmI = 0x75;
constexpr uint8_t kPowerManagement = 0x6B;
constexpr uint8_t kSampleRate = 0x19;
constexpr uint8_t kConfig = 0x1A;
constexpr uint8_t kGyroConfig = 0x1B;
constexpr uint8_t kAccelConfig = 0x1C;
constexpr uint8_t kAccelData = 0x3B;
constexpr uint16_t kCalibrationSamples = 500;
#if !MEASUREMENT_MODE
constexpr uint8_t kWindowSize = 30;
constexpr uint8_t kRequiredSuspicious = 20;
#endif
constexpr uint32_t kCalibrationTimeoutMs = 20000;
#if !MEASUREMENT_MODE
constexpr uint8_t kEventQueueSize = 8;

enum class RecoveryPhase : uint8_t {
  COOLDOWN,
  WAIT_STILL,
  CALIBRATING,
  RETRY_WAIT,
  WAIT_QUEUE_SPACE
};
#endif

struct Sample {
  float axis[6]; // ax, ay, az in g; gx, gy, gz in degrees/second
};

struct RunningStats {
  uint16_t count = 0;
  float mean[6] = {};
  float m2[6] = {};

  void clear() {
    count = 0;
    for (uint8_t i = 0; i < 6; ++i) mean[i] = m2[i] = 0;
  }

  void add(const Sample &sample) {
    ++count;
    for (uint8_t i = 0; i < 6; ++i) {
      const float delta = sample.axis[i] - mean[i];
      mean[i] += delta / count;
      m2[i] += delta * (sample.axis[i] - mean[i]);
    }
  }

  float standardDeviation(uint8_t axis) const {
    return count > 1 ? sqrtf(m2[axis] / (count - 1)) : 0;
  }
};

volatile AntiTheftState state = AntiTheftState::INITIALIZING;
#if !MEASUREMENT_MODE
QueueHandle_t eventQueue = nullptr;
#endif
RunningStats calibration;
float baseline[6] = {};
float accelThresholdG = 0;
float gyroThresholdDps = 0;
#if !MEASUREMENT_MODE
uint8_t suspiciousWindow[kWindowSize] = {};
uint8_t windowPosition = 0;
uint8_t windowCount = 0;
uint8_t suspiciousCount = 0;
#endif

bool writeRegister(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(kMpuAddress);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool readRegister(uint8_t reg, uint8_t &value) {
  Wire.beginTransmission(kMpuAddress);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 ||
      Wire.requestFrom(static_cast<uint8_t>(kMpuAddress),
                       static_cast<uint8_t>(1)) != 1) return false;
  value = Wire.read();
  return true;
}

bool initializeSensor() {
  uint8_t identity = 0;
  if (!readRegister(kWhoAmI, identity) || identity != 0x68)
    return false;
  // 1 kHz internal rate / (1 + 9) = 100 Hz, +/-2 g and +/-250 dps.
  return writeRegister(kPowerManagement, 0x01) &&
         writeRegister(kConfig, 0x03) &&
         writeRegister(kSampleRate, 9) &&
         writeRegister(kGyroConfig, 0) &&
         writeRegister(kAccelConfig, 0);
}

bool readSample(Sample &sample) {
  Wire.beginTransmission(kMpuAddress);
  Wire.write(kAccelData);
  if (Wire.endTransmission(false) != 0 ||
      Wire.requestFrom(static_cast<uint8_t>(kMpuAddress),
                       static_cast<uint8_t>(14)) != 14) return false;
  int16_t raw[7];
  bool allMotionRegistersZero = true;
  for (uint8_t i = 0; i < 7; ++i) {
    const uint16_t high = static_cast<uint8_t>(Wire.read());
    const uint16_t low = static_cast<uint8_t>(Wire.read());
    raw[i] = static_cast<int16_t>((high << 8) | low);
    if (i != 3 && raw[i] != 0) allMotionRegistersZero = false;
  }
  // An all-zero motion frame usually indicates a broken or unready sensor;
  // it must never establish a baseline or count as a theft sample.
  if (allMotionRegistersZero) return false;
  for (uint8_t i = 0; i < 3; ++i) {
    sample.axis[i] = raw[i] / 16384.0f;
    sample.axis[i + 3] = raw[i + 4] / 131.0f;
    if (!isfinite(sample.axis[i]) || !isfinite(sample.axis[i + 3])) return false;
  }
  return true;
}

float magnitude3(const float *values) {
  return sqrtf(values[0] * values[0] + values[1] * values[1] +
               values[2] * values[2]);
}

bool readingsStable(const RunningStats &stats) {
  for (uint8_t i = 0; i < 6; ++i) {
    const float limit = i < 3 ? kCalibMaxAccelStdG :
                                kCalibMaxGyroStdDps;
    if (stats.standardDeviation(i) > limit) return false;
  }
  return true;
}

// A gyro reads a few dps even when still (its zero-rate offset; 4.6 dps on
// the test board), so stillness is judged by how much the readings change
// between samples, not by their absolute value. The calibration's baseline
// then removes the offset.
bool stationarySample(const Sample &sample, const Sample &previous,
                      bool havePrevious) {
  float accelDelta[3] = {};
  float gyroDelta[3] = {};
  for (uint8_t i = 0; i < 3; ++i) {
    accelDelta[i] = sample.axis[i] - previous.axis[i];
    gyroDelta[i] = sample.axis[i + 3] - previous.axis[i + 3];
  }
  const float accelMagnitude = magnitude3(sample.axis);
  return accelMagnitude >= 0.7f && accelMagnitude <= 1.3f &&
         (!havePrevious ||
          (magnitude3(accelDelta) <= kStillAccelDeltaG &&
           magnitude3(gyroDelta) <= kStillGyroDeltaDps));
}

void finishCalibration() {
  float accelVariance = 0;
  float gyroVariance = 0;
  for (uint8_t i = 0; i < 6; ++i) {
    baseline[i] = calibration.mean[i];
    const float deviation = calibration.standardDeviation(i);
    if (i < 3) accelVariance += deviation * deviation;
    else gyroVariance += deviation * deviation;
  }
  accelThresholdG = fmaxf(kAccelNoiseFloorG,
                          kNoiseMultiplier * sqrtf(accelVariance));
  gyroThresholdDps = fmaxf(kGyroNoiseFloorDps,
                           kNoiseMultiplier * sqrtf(gyroVariance));
#if !MEASUREMENT_MODE
  memset(suspiciousWindow, 0, sizeof(suspiciousWindow));
  windowPosition = windowCount = suspiciousCount = 0;
#endif
  state = AntiTheftState::ARMED;
#if MEASUREMENT_MODE
  Serial.printf("MPU6050 baseline ready: accel %.4f g, gyro %.3f dps\n",
                accelThresholdG, gyroThresholdDps);
#else
  Serial.printf("MPU6050 armed: accel %.4f g, gyro %.3f dps\n",
                accelThresholdG, gyroThresholdDps);
#endif
}

void detectorTask(void *) {
  Wire.begin(kSdaPin, kSclPin);
  Wire.setClock(400000);
  Wire.setTimeOut(10);
#if MEASUREMENT_MODE
  Serial.println("ms,ax_g,ay_g,az_g,gx_dps,gy_dps,gz_dps,accel_dev_g,gyro_dev_dps,accel_threshold_g,gyro_threshold_dps,suspicious,state");
#endif
  TickType_t wake = xTaskGetTickCount();
  uint32_t retryAtMs = 0;
  uint32_t calibrationStartedMs = 0;
  uint32_t lastCalibrationLogMs = 0;
#if !MEASUREMENT_MODE
  uint32_t alarmLatchedAtMs = 0;
  uint32_t stillStartedMs = 0;
  RunningStats stillness;
  RecoveryPhase recoveryPhase = RecoveryPhase::COOLDOWN;
  TheftEvent overflowEvent = {};
  bool overflowPending = false;
#endif
  uint8_t readFailures = 0;
  Sample previous = {};
  bool havePrevious = false;

  for (;;) {
    const uint32_t now = millis();
    if (state == AntiTheftState::SENSOR_FAULT) {
      if (static_cast<int32_t>(now - retryAtMs) < 0) {
        vTaskDelay(pdMS_TO_TICKS(100));
        continue;
      }
      state = AntiTheftState::INITIALIZING;
    }
    if (state == AntiTheftState::INITIALIZING) {
      if (!initializeSensor()) {
        state = AntiTheftState::SENSOR_FAULT;
        retryAtMs = now + kSensorRetryMs;
        Serial.println("MPU6050 initialization failed; retrying");
        continue;
      }
      calibration.clear();
      calibrationStartedMs = now;
      havePrevious = false;
      readFailures = 0;
      state = AntiTheftState::CALIBRATING;
      Serial.println("MPU6050 waiting for 5 seconds of stationary samples");
      wake = xTaskGetTickCount();
    }
#if !MEASUREMENT_MODE
    if (state == AntiTheftState::ALARM_PENDING) {
      if (overflowPending && xQueueSend(eventQueue, &overflowEvent, 0) == pdTRUE) {
        overflowPending = false;
        Serial.println("Queued theft event after MQTT backlog cleared");
      }
      if (recoveryPhase == RecoveryPhase::RETRY_WAIT) {
        if (static_cast<int32_t>(now - retryAtMs) < 0) {
          vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
          continue;
        }
        if (!initializeSensor()) {
          retryAtMs = now + kSensorRetryMs;
          Serial.println("MPU6050 recovery initialization failed; retrying");
          vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
          continue;
        }
        readFailures = 0;
        havePrevious = false;
        stillness.clear();
        recoveryPhase = now - alarmLatchedAtMs >= kAlarmCooldownMs ?
            RecoveryPhase::WAIT_STILL : RecoveryPhase::COOLDOWN;
        Serial.println("MPU6050 recovery sensor ready");
      }
      if (recoveryPhase == RecoveryPhase::WAIT_QUEUE_SPACE &&
          !overflowPending) {
        // Collect a fresh baseline after the held incident enters the FIFO;
        // the unit may have moved while the MQTT backlog was full.
        stillness.clear();
        havePrevious = false;
        recoveryPhase = RecoveryPhase::WAIT_STILL;
        Serial.println("MPU6050 theft event queued; waiting for stillness");
      }
    }
#endif

    Sample sample = {};
    if (!readSample(sample)) {
      if (++readFailures >= 3) {
#if !MEASUREMENT_MODE
        if (state == AntiTheftState::ALARM_PENDING) {
          recoveryPhase = RecoveryPhase::RETRY_WAIT;
          retryAtMs = now + kSensorRetryMs;
          readFailures = 0;
          Serial.println("MPU6050 read fault; alarm remains latched, retrying");
        } else
#endif
        {
          state = AntiTheftState::SENSOR_FAULT;
          retryAtMs = now + kSensorRetryMs;
          Serial.println("MPU6050 read fault; retrying");
        }
#if !MEASUREMENT_MODE
      } else if (state == AntiTheftState::ALARM_PENDING) {
        stillness.clear();
        calibration.clear();
        havePrevious = false;
#endif
      }
      vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
      continue;
    }
    readFailures = 0;
    if (state == AntiTheftState::CALIBRATING) {
      const bool still = stationarySample(sample, previous, havePrevious);
      previous = sample;
      havePrevious = true;
      if (still) calibration.add(sample);
      else calibration.clear();
      if (calibration.count == kCalibrationSamples) {
        if (readingsStable(calibration)) finishCalibration();
        else calibration.clear();
      }
      if (state == AntiTheftState::CALIBRATING &&
          now - lastCalibrationLogMs >= 1000UL) {
        lastCalibrationLogMs = now;
        Serial.printf("MPU6050 calibrating: %u/%u stationary samples, accel=(%.3f,%.3f,%.3f) g, gyro=(%.2f,%.2f,%.2f) dps\n",
                      static_cast<unsigned>(calibration.count),
                      static_cast<unsigned>(kCalibrationSamples),
                      sample.axis[0], sample.axis[1], sample.axis[2],
                      sample.axis[3], sample.axis[4], sample.axis[5]);
      }
      if (state == AntiTheftState::CALIBRATING &&
          millis() - calibrationStartedMs >= kCalibrationTimeoutMs) {
        state = AntiTheftState::SENSOR_FAULT;
        retryAtMs = millis() + kSensorRetryMs;
        Serial.println("MPU6050 calibration unstable; retrying");
      }
    } else if (state == AntiTheftState::ARMED
#if !MEASUREMENT_MODE
               || state == AntiTheftState::ALARM_PENDING
#endif
               ) {
      float delta[6];
      for (uint8_t i = 0; i < 6; ++i) delta[i] = sample.axis[i] - baseline[i];
      const float accelDeviation = magnitude3(delta);
      const float gyroDeviation = magnitude3(delta + 3);
      const uint8_t suspicious = accelDeviation > accelThresholdG ||
                                 gyroDeviation > gyroThresholdDps;
#if !MEASUREMENT_MODE
      if (state == AntiTheftState::ARMED) {
        if (windowCount == kWindowSize)
          suspiciousCount -= suspiciousWindow[windowPosition];
        else ++windowCount;
        suspiciousWindow[windowPosition] = suspicious;
        suspiciousCount += suspicious;
        windowPosition = (windowPosition + 1) % kWindowSize;
        // A partially filled window can already contain enough evidence.
        if (suspiciousCount >= kRequiredSuspicious) {
          TheftEvent event = {now, accelDeviation, gyroDeviation,
                              accelThresholdG, gyroThresholdDps};
          if (xQueueSend(eventQueue, &event, 0) != pdTRUE) {
            overflowEvent = event;
            overflowPending = true;
            Serial.println("Theft event waiting for MQTT queue space");
          }
          alarmLatchedAtMs = now;
          recoveryPhase = RecoveryPhase::COOLDOWN;
          state = AntiTheftState::ALARM_PENDING;
          Serial.println("Theft alarm latched");
        }
      } else {
        if (recoveryPhase == RecoveryPhase::COOLDOWN &&
            now - alarmLatchedAtMs >= kAlarmCooldownMs) {
          recoveryPhase = RecoveryPhase::WAIT_STILL;
          stillness.clear();
          havePrevious = false;
          Serial.println("MPU6050 cooldown ended; waiting for stillness");
        }
        if (recoveryPhase == RecoveryPhase::WAIT_STILL) {
          const bool still = stationarySample(sample, previous, havePrevious);
          previous = sample;
          havePrevious = true;
          if (still) {
            if (stillness.count == 0) stillStartedMs = now;
            stillness.add(sample);
            if (now - stillStartedMs >= kRecoveryStableMs) {
              const uint32_t minimumSamples = kRecoveryStableMs / 10UL;
              if (stillness.count >= minimumSamples && readingsStable(stillness)) {
                recoveryPhase = RecoveryPhase::CALIBRATING;
                calibration.clear();
                calibrationStartedMs = now;
                havePrevious = false;
                Serial.println("MPU6050 stable; calibrating new baseline");
              } else {
                stillness.clear();
                havePrevious = false;
              }
            }
          } else {
            stillness.clear();
          }
        } else if (recoveryPhase == RecoveryPhase::CALIBRATING) {
          const bool still = stationarySample(sample, previous, havePrevious);
          previous = sample;
          havePrevious = true;
          if (still) calibration.add(sample);
          else calibration.clear();
          if (calibration.count == kCalibrationSamples) {
            if (!readingsStable(calibration)) {
              recoveryPhase = RecoveryPhase::RETRY_WAIT;
              retryAtMs = now + kSensorRetryMs;
              Serial.println("MPU6050 recalibration unstable; retrying");
            } else if (overflowPending) {
              recoveryPhase = RecoveryPhase::WAIT_QUEUE_SPACE;
              Serial.println("MPU6050 calibrated; waiting to queue theft event");
            } else {
              finishCalibration();
            }
          }
          if (state == AntiTheftState::ALARM_PENDING &&
              recoveryPhase == RecoveryPhase::CALIBRATING &&
              now - calibrationStartedMs >= kCalibrationTimeoutMs) {
            recoveryPhase = RecoveryPhase::RETRY_WAIT;
            retryAtMs = now + kSensorRetryMs;
            Serial.println("MPU6050 recalibration timed out; retrying");
          }
        }
      }
#endif
#if MEASUREMENT_MODE
      Serial.printf("%lu,%.5f,%.5f,%.5f,%.4f,%.4f,%.4f,%.5f,%.4f,%.5f,%.4f,%u,%u\n",
                    static_cast<unsigned long>(now), sample.axis[0], sample.axis[1],
                    sample.axis[2], sample.axis[3], sample.axis[4], sample.axis[5],
                    accelDeviation, gyroDeviation, accelThresholdG,
                    gyroThresholdDps, suspicious, static_cast<unsigned>(state));
#endif
    }
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
  }
}
} // namespace

bool beginAntiTheft() {
#if !MEASUREMENT_MODE
  eventQueue = xQueueCreate(kEventQueueSize, sizeof(TheftEvent));
  if (!eventQueue) return false;
#endif
  if (xTaskCreate(detectorTask, "diva-mpu6050", 4096, nullptr,
                  kTaskPriority, nullptr)
      != pdPASS) {
#if !MEASUREMENT_MODE
    vQueueDelete(eventQueue);
    eventQueue = nullptr;
#endif
    state = AntiTheftState::SENSOR_FAULT;
    return false;
  }
  return true;
}

AntiTheftState antiTheftState() { return state; }

bool peekTheftEvent(TheftEvent &event) {
#if MEASUREMENT_MODE
  (void)event;
  return false;
#else
  return eventQueue && xQueuePeek(eventQueue, &event, 0) == pdTRUE;
#endif
}

void acknowledgeTheftEvent() {
#if !MEASUREMENT_MODE
  TheftEvent event;
  if (eventQueue) xQueueReceive(eventQueue, &event, 0);
#endif
}
