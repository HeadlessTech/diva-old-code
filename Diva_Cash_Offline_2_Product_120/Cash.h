// Cash.h - the note acceptor, as on every Diva cash machine: NOTE_ACCEPTOR_ENABLE
// switches it on, and it pulses NOTE_ACCEPTOR_PULSES LOW for each note it
// takes: about 30 pulses for a 10 Tk note (pins: Layout.h). Both products cost
// one 10 Tk note.
#pragma once

#include "Layout.h"

constexpr int PULSES_PER_NOTE = 30;
constexpr int PULSES_ACCEPTED = PULSES_PER_NOTE - 5;  // a little margin, as before

void cashAcceptorOff() { digitalWrite(NOTE_ACCEPTOR_ENABLE, LOW); }
void cashAcceptorOn() { digitalWrite(NOTE_ACCEPTOR_ENABLE, HIGH); }

void cashInit() {
  pinMode(NOTE_ACCEPTOR_PULSES, INPUT);
  pinMode(NOTE_ACCEPTOR_ENABLE, OUTPUT);
  cashAcceptorOff();
}

// Waits up to timeoutUs for one pulse. Keep the time between calls short:
// a pulse that is already under way when pulseIn() starts is not counted.
bool cashPulse(unsigned long timeoutUs) { return pulseIn(NOTE_ACCEPTOR_PULSES, LOW, timeoutUs) != 0; }
