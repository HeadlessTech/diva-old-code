// config_check.h - checks config.h. Not edited per machine. Every problem
// stops the build with a message naming the setting in config.h.
#pragma once

#include <esp_arduino_version.h>

// The firmware is built and tested with exactly this ESP32 board package.
#if ESP_ARDUINO_VERSION_MAJOR != 2 || ESP_ARDUINO_VERSION_MINOR != 0 || ESP_ARDUINO_VERSION_PATCH != 17
#error "Install ESP32 board package 2.0.17 (Arduino IDE: Tools > Board > Boards Manager > esp32 > 2.0.17)"
#endif

// Settings of other firmwares: this machine takes cash only.
#if defined(HAS_CASH) || defined(HAS_RFID) || defined(HAS_BKASH) || defined(MACHINE_ID)
#error "config.h: this firmware takes cash only and has no machine ID: remove HAS_CASH, HAS_RFID, HAS_BKASH and MACHINE_ID"
#endif

// --- every setting is present ----------------------------------------------
#if !defined(PANTY_PER_COLUMN) || !defined(BELT_PER_COLUMN)
#error "config.h: PANTY_PER_COLUMN and BELT_PER_COLUMN must both be there"
#endif

// --- every setting has an allowed value ------------------------------------
#if PANTY_PER_COLUMN != 15 && PANTY_PER_COLUMN != 20
#error "config.h: PANTY_PER_COLUMN must be 15 or 20 (pieces in a full column)"
#endif
#if BELT_PER_COLUMN != 15 && BELT_PER_COLUMN != 20
#error "config.h: BELT_PER_COLUMN must be 15 or 20 (pieces in a full column)"
#endif
