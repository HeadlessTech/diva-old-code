// Host stand-in for the Arduino core: only what the host tests use.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

unsigned long millis();  // each test defines it (a fake clock)
