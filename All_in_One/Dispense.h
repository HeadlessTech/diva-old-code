// Dispense.h
#pragma once

// Callback registered by the main sketch so the motor spin loop can call
// mqtt.loop() without introducing a circular include between Dispense.h and MQTT.h.
static void (*_mqttLoopCallback)() = nullptr;
inline void setMqttLoopCallback(void (*fn)()) { _mqttLoopCallback = fn; }

constexpr int motorPins[8] = {
  GPIO_NUM_23, GPIO_NUM_22,
  GPIO_NUM_4, GPIO_NUM_2,
  GPIO_NUM_32, GPIO_NUM_33,
  GPIO_NUM_26, GPIO_NUM_27,
};
#if IS_TWO_GROUP
// Two-group 160 machine: 6 limit switches
// Col 1 (BELT):  motor1(23) + motor2(22) -> limit1(21) + limit2(19)
// Col 2 (BELT):  motor3(4)  + motor4(2)  -> limit3(18) + limit4(13)
// Col 3 (PANTY): motor5(32) -> limit5(34)
// Col 4 (PANTY): motor6(33) -> limit5(34)
// Col 5 (PANTY): motor7(26) -> limit6(35)
// Col 6 (PANTY): motor8(27) -> limit6(35)
// GPIO 34 and 35 have no internal pull-up (INPUT_PULLUP does nothing there),
// so the board must have pull-up resistors on them. GPIO 35 is the cash
// acceptor's input on standard machines, so this machine has no cash.
constexpr int motorLimitSwitches[6] = {
  GPIO_NUM_21, GPIO_NUM_19,
  GPIO_NUM_18, GPIO_NUM_13,
  GPIO_NUM_34, GPIO_NUM_35,
};
#else
// Standard machines: up to 60 (1-3 columns), each column has its own limit
// switch; 120 and 160 (6 or 8 columns), columns share them in pairs
// (1-2, 3-4, 5-6, 7-8). See dispenseProcess().
constexpr int motorLimitSwitches[4] = { 
  GPIO_NUM_21, GPIO_NUM_19, 
  GPIO_NUM_18, GPIO_NUM_13 
};
#endif

#if IS_TWO_GROUP

// NORMAL dispense: single motor, single limit switch (with timeout)
// Returns whether the turn completed: the limit switch had left its position
// at the first check and was reached again before the timeout. Reporting only:
// the motor is driven exactly as before.
bool dispenseNormal(int m, int l) {
  digitalWrite(m, HIGH);
  Serial.printf("Motor Pin: %d\nLimit switch: %d\n", m, l);

  delay(1000U); // wait for motor to get out of rotation sensor first

  int h = digitalRead(l);
  const bool leftSwitch = (h == LOW);  // reporting only
  uint32_t dispenseStartMillis = millis();

  while (h == LOW && millis() - dispenseStartMillis < 10000U) {
    delay(25U);
    if (_mqttLoopCallback) _mqttLoopCallback();
    h = digitalRead(l);
    if (h != LOW) {
      digitalWrite(m, LOW);
    }
    Serial.print(h);
  }

  // timeout safety
  digitalWrite(m, LOW);
  Serial.println("");
  return leftSwitch && h != LOW;
}

// LARGE dispense: dual motor, dual limit switch (with timeout)
// Returns whether both turns completed (see dispenseNormal). Reporting only.
bool dispenseLarge(int m1, int m2, int l1, int l2) {
  digitalWrite(m1, HIGH);
  digitalWrite(m2, HIGH);
  delay(1000); // wait for motors to get out of rotation sensor first

  Serial.printf("Motor pins: %d, %d\nLimit switches: %d, %d\n", m1, m2, l1, l2);

  int h0 = digitalRead(l1);
  int h1 = digitalRead(l2);
  const bool leftSwitches = (h0 == LOW && h1 == LOW);  // reporting only
  uint32_t dispenseStartMillis = millis();

  while ((h0 == LOW || h1 == LOW) && (millis() - dispenseStartMillis < 10000U)) {
    delay(25U);
    if (_mqttLoopCallback) _mqttLoopCallback();
    h0 = digitalRead(l1);
    h1 = digitalRead(l2);

    if (h0 != LOW) {
      digitalWrite(m1, LOW);
    }
    if (h1 != LOW) {
      digitalWrite(m2, LOW);
    }

    Serial.print(h0);
    Serial.print(h1);
  }

  // timeout safety
  digitalWrite(m1, LOW);
  digitalWrite(m2, LOW);
  Serial.println("");
  return leftSwitches && h0 != LOW && h1 != LOW;
}

// Returns whether the column's turn completed (reporting only).
bool dispenseProcess(int col) {
  Serial.println("Dispensing... ");
  bool ok = false;
  // 160-cap dual-group machine: cols 1-2 are LARGE (dual motor), cols 3-6 are NORMAL (single motor)
  switch (col) {
  case 1: ok = dispenseLarge(motorPins[0], motorPins[1], motorLimitSwitches[0], motorLimitSwitches[1]); break;
  case 2: ok = dispenseLarge(motorPins[2], motorPins[3], motorLimitSwitches[2], motorLimitSwitches[3]); break;
  case 3: ok = dispenseNormal(motorPins[4], motorLimitSwitches[4]); break;
  case 4: pinMode(motorPins[5], OUTPUT); ok = dispenseNormal(motorPins[5], motorLimitSwitches[4]); break;  // shares limit5 with col 3
  case 5: ok = dispenseNormal(motorPins[6], motorLimitSwitches[5]); break;
  case 6: ok = dispenseNormal(motorPins[7], motorLimitSwitches[5]); break;  // shares limit6 with col 5
  default: break;
  }

  Serial.println(ok ? "Dispense Done!" : "Dispense FAILED: the limit switch did not show a full turn");
  return ok;
}

#else  // standard machines

// How long the motor runs before the limit switch is first checked: by then the
// spring must have left its rest position. 1 s, as in every earlier Diva
// firmware (All_in_One_GSM, the two-group routines, the cash sketches). The
// 0.5 s this code had was too short on MDEMO (a 120): the switch still read
// "at rest", so the motor stopped after half a second and gave no pad.
static const unsigned long MOTOR_START_WAIT_MS = 1000UL;

// Returns whether the turn completed: the limit switch had left its position at
// the first check and was reached again before the timeout.
bool runMotorSpring(int motorPin, int limitSwitch) {  // spring-type dispense chamber
  delay(20U);
  digitalWrite(motorPin, HIGH);
  const unsigned long motorOnAt = millis();
  // Wait for the spring to leave the switch, keeping MQTT alive. The switch is
  // read here only to log when it was released.
  long releasedAfterMs = -1;
  while (millis() - motorOnAt < MOTOR_START_WAIT_MS) {
    if (_mqttLoopCallback) _mqttLoopCallback();
    delay(25U);
    if (releasedAfterMs < 0 && digitalRead(limitSwitch) == LOW) {
      releasedAfterMs = (long)(millis() - motorOnAt);
    }
  }

  Serial.printf("MotorPin: %d\nLimit switch: %d\n", motorPin, limitSwitch);

  int h = digitalRead(limitSwitch);
  Serial.println(h);
  const bool leftSwitch = (h == LOW);  // reporting only

  // Safety timeout: if the limit switch never triggers within 8 s, force-stop the motor.
  static const unsigned long MOTOR_TIMEOUT_MS = 8000UL;
  unsigned long motorStart = millis();
  bool timedOut = false;
  while (h == LOW) {
    if (millis() - motorStart > MOTOR_TIMEOUT_MS) {
      timedOut = true;
      break;
    }
    delay(25U);
    if (_mqttLoopCallback) _mqttLoopCallback(); // keep MQTT/SSL alive during spin
    h = digitalRead(limitSwitch);
    Serial.print(h);
  }
  // Always drop the pin, normal stop or timeout. Belt-and-suspenders: re-assert
  // OUTPUT in case the GPIO got flipped back to INPUT by some peripheral driver.
  // pinMode(motorPin, OUTPUT);
  digitalWrite(motorPin, LOW);
  const unsigned long ranMs = millis() - motorOnAt;
  if (timedOut) {
    Serial.printf("\nmotor %d TIMEOUT (no limit-switch edge in %lu ms) - forced stop\n",
                  motorPin, MOTOR_TIMEOUT_MS);
  } else {
    Serial.print("\nmotor ");
    Serial.print(motorPin);
    Serial.println(" stop");
  }
  // One line per turn, to see the timing margins in the machine's log.
  Serial.printf("Turn: switch released after %ld ms (-1 = not seen), motor ran %lu ms\n",
                releasedAfterMs, ranMs);
  return leftSwitch && !timedOut;
}

// Returns whether the column's turn completed (reporting only).
bool dispenseProcess(int col) {
  Serial.println("Dispensing... ");
  bool ok = false;
  switch (col) {
    case 1:
      ok = runMotorSpring(motorPins[0], motorLimitSwitches[0]);
      break;
    case 2:
      ok = runMotorSpring(motorPins[1], MACHINE_SIZE <= 60 ? motorLimitSwitches[1] : motorLimitSwitches[0]);
      break;
    case 3:
      ok = runMotorSpring(motorPins[2], MACHINE_SIZE <= 60 ? motorLimitSwitches[2] : motorLimitSwitches[1]);
      break;
    case 4:
      ok = runMotorSpring(motorPins[3], motorLimitSwitches[1]);
      break;
    case 5:
      ok = runMotorSpring(motorPins[4], motorLimitSwitches[2]);
      break;
    case 6:
      // GPIO 33 was switched to an analog input before every TLS connection
      // (SSLClient read it as A5 for randomness; fixed, see SSL.h). Setting
      // OUTPUT again before driving it is kept as a harmless safeguard.
      pinMode(motorPins[5], OUTPUT);
      ok = runMotorSpring(motorPins[5], motorLimitSwitches[2]);
      break;
    case 7:
      ok = runMotorSpring(motorPins[6], motorLimitSwitches[3]);
      break;
    case 8:
      ok = runMotorSpring(motorPins[7], motorLimitSwitches[3]);
      break;
    default:
      break;
  }
  Serial.println(ok ? "Dispense Done!" : "Dispense FAILED: the limit switch did not show a full turn");
  return ok;
}

#endif  // IS_TWO_GROUP
