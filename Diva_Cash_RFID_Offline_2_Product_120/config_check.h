// config_check.h - checks config.h. Not edited per machine. Every problem
// stops the build with a message naming the setting in config.h.
#pragma once

#include <esp_arduino_version.h>

// The firmware is built and tested with exactly this ESP32 board package.
#if ESP_ARDUINO_VERSION_MAJOR != 2 || ESP_ARDUINO_VERSION_MINOR != 0 || ESP_ARDUINO_VERSION_PATCH != 17
#error "Install ESP32 board package 2.0.17 (Arduino IDE: Tools > Board > Boards Manager > esp32 > 2.0.17)"
#endif

// --- every setting is present ----------------------------------------------
#if !defined(HAS_CASH) || !defined(HAS_RFID)
#error "config.h: HAS_CASH and HAS_RFID must both be there (1 or 0)"
#endif
#if !defined(PANTY_PER_COLUMN) || !defined(BELT_PER_COLUMN)
#error "config.h: PANTY_PER_COLUMN and BELT_PER_COLUMN must both be there"
#endif

// --- every setting has an allowed value ------------------------------------
#if (HAS_CASH != 0 && HAS_CASH != 1) || (HAS_RFID != 0 && HAS_RFID != 1)
#error "config.h: HAS_CASH and HAS_RFID must each be 1 (installed) or 0 (not installed)"
#endif
#if !HAS_CASH && !HAS_RFID
#error "config.h: no payment installed; set HAS_CASH or HAS_RFID (or both) to 1"
#endif
#if PANTY_PER_COLUMN < 5 || PANTY_PER_COLUMN > 40
#error "config.h: PANTY_PER_COLUMN must be between 5 and 40 (pieces in a full column, e.g. 15 or 20)"
#endif
#if BELT_PER_COLUMN < 5 || BELT_PER_COLUMN > 40
#error "config.h: BELT_PER_COLUMN must be between 5 and 40 (pieces in a full column, e.g. 15 or 20)"
#endif
