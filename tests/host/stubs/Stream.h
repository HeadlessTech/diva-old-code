// Host stand-in for Arduino's Stream: the calls the card reader library makes.
#pragma once
#include "Arduino.h"

class Stream {
 public:
  virtual ~Stream() = default;
  virtual int available() = 0;
  virtual int peek() = 0;
  virtual int read() = 0;
  virtual size_t readBytes(char* buffer, size_t length) = 0;
  void setTimeout(unsigned long) {}
};
