// Host stand-in for the ESP32 HardwareSerial, only so the card reader library
// compiles; the tests give it their own Stream.
#pragma once
#include "Stream.h"

#define SERIAL_8N1 0x800001c

class HardwareSerial : public Stream {
 public:
  explicit HardwareSerial(int) {}
  void begin(unsigned long, uint32_t, int8_t, int8_t) {}
  void end() {}
  int available() override { return 0; }
  int peek() override { return -1; }
  int read() override { return -1; }
  size_t readBytes(char*, size_t) override { return 0; }
};
