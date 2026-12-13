// Motors.h - runs one column: its motor, or both motors together, until each
// spring is back at rest. Same turn check as All_in_One: a turn completed if
// the limit switch had left its rest position at the first check and was
// reached again before the timeout.
#pragma once

#include "Layout.h"

// How long the motors run before the limit switches are first checked: by then
// every spring must have left its rest position. 1 s, as in every Diva firmware
// (0.5 s was too short on a 120 machine: no pad).
constexpr unsigned long MOTOR_START_WAIT_MS = 1000UL;
// Safety stop after the first check, as in All_in_One: 8 s for a single
// spring (standard machines), 10 s for two springs (two-group machine).
constexpr unsigned long SINGLE_TIMEOUT_MS = 8000UL;
constexpr unsigned long DOUBLE_TIMEOUT_MS = 10000UL;

void motorsOff() {
  for (const Column& c : COLUMNS) {
    for (int i = 0; i < c.motorCount; i++) {
      digitalWrite(c.motors[i], LOW);
      pinMode(c.motors[i], OUTPUT);
    }
  }
}

// Returns whether every motor of the column completed its turn.
// number: the column's number for the log (1-based).
bool runColumn(const Column& c, int number) {
  const int n = c.motorCount;
  long releasedAfterMs[2] = {-1, -1};
  unsigned long ranMs[2] = {0, 0};
  bool leftRest[2] = {false, false};
  bool backAtRest[2] = {false, false};

  Serial.printf("Column %d: motor %d", number, c.motors[0]);
  if (n == 2) Serial.printf(" + %d", c.motors[1]);
  Serial.println();

  for (int i = 0; i < n; i++) digitalWrite(c.motors[i], HIGH);
  const unsigned long motorOnAt = millis();

  // Wait for the springs to leave their switches. The switches are read here
  // only to log when they were released.
  while (millis() - motorOnAt < MOTOR_START_WAIT_MS) {
    delay(25U);
    for (int i = 0; i < n; i++) {
      if (releasedAfterMs[i] < 0 && digitalRead(c.limitSwitches[i]) == LOW) {
        releasedAfterMs[i] = (long)(millis() - motorOnAt);
      }
    }
  }

  // First check. A switch still at rest stops its motor at once: the turn
  // failed (jam, wire, motor) and must not continue.
  for (int i = 0; i < n; i++) {
    leftRest[i] = digitalRead(c.limitSwitches[i]) == LOW;
    if (!leftRest[i]) {
      digitalWrite(c.motors[i], LOW);
      ranMs[i] = millis() - motorOnAt;
    }
  }

  const unsigned long timeoutMs = n == 2 ? DOUBLE_TIMEOUT_MS : SINGLE_TIMEOUT_MS;
  const unsigned long checkAt = millis();
  bool running = true;
  while (running && millis() - checkAt <= timeoutMs) {
    delay(25U);
    running = false;
    for (int i = 0; i < n; i++) {
      if (!leftRest[i] || backAtRest[i]) continue;
      if (digitalRead(c.limitSwitches[i]) != LOW) {
        digitalWrite(c.motors[i], LOW);
        ranMs[i] = millis() - motorOnAt;
        backAtRest[i] = true;
      } else {
        running = true;
      }
    }
  }

  bool ok = true;
  for (int i = 0; i < n; i++) {
    digitalWrite(c.motors[i], LOW);  // always, normal stop or timeout
    const bool timedOut = leftRest[i] && !backAtRest[i];
    if (timedOut) {
      ranMs[i] = millis() - motorOnAt;
      Serial.printf("motor %d TIMEOUT (switch %d not back in %lu ms) - forced stop\n", c.motors[i],
                    c.limitSwitches[i], timeoutMs);
    }
    // One line per turn, to see the timing margins in the machine's log.
    Serial.printf("Turn: motor %d, switch released after %ld ms (-1 = not seen), motor ran %lu ms\n",
                  c.motors[i], releasedAfterMs[i], ranMs[i]);
    if (!leftRest[i] || timedOut) ok = false;
  }
  Serial.println(ok ? "Dispense Done!" : "Dispense FAILED: a limit switch did not show a full turn");
  return ok;
}
