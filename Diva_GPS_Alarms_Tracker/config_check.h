// config_check.h - checks config.h. Not edited per tracker. Every problem
// stops the build with a message naming the setting in config.h.
#pragma once

#include <esp_arduino_version.h>

// The firmware is built and tested with exactly this ESP32 board package.
#if ESP_ARDUINO_VERSION_MAJOR != 2 || ESP_ARDUINO_VERSION_MINOR != 0 || ESP_ARDUINO_VERSION_PATCH != 17
#error "Install ESP32 board package 2.0.17 (Arduino IDE: Tools > Board > Boards Manager > esp32 > 2.0.17)"
#endif

// The settings of the earlier tracker code now have these names.
#if defined(DIVA_MACHINE_ID) || defined(DIVA_DEVELOPMENT) || defined(DIVA_MEASUREMENT_MODE)
#error "Old setting found (DIVA_*): set MACHINE_ID, WIFI_SSID, WIFI_PASSWORD and MEASUREMENT_MODE in config.h instead"
#endif

// --- every setting is present ----------------------------------------------
#ifndef MACHINE_ID
#error "config.h: MACHINE_ID is missing"
#endif
#if !defined(WIFI_SSID) || !defined(WIFI_PASSWORD)
#error "config.h: WIFI_SSID and WIFI_PASSWORD must be there"
#endif
#ifndef MEASUREMENT_MODE
#error "config.h: MEASUREMENT_MODE is missing"
#endif

// --- every setting has an allowed value ------------------------------------
#if MEASUREMENT_MODE != 0 && MEASUREMENT_MODE != 1
#error "config.h: MEASUREMENT_MODE must be 0 (normal) or 1 (measurement)"
#endif

namespace config_check {
constexpr bool sameText(const char* a, const char* b) {
  return *a == *b && (*a == '\0' || sameText(a + 1, b + 1));
}
constexpr bool idCharsOk(const char* s) {
  return *s == '\0' || (((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') ||
                         *s == '-' || *s == '_') &&
                        idCharsOk(s + 1));
}
}  // namespace config_check

static_assert(sizeof(MACHINE_ID) > 1, "config.h: MACHINE_ID is empty");
static_assert(sizeof(MACHINE_ID) <= 33, "config.h: MACHINE_ID is longer than 32 characters");
static_assert(config_check::idCharsOk(MACHINE_ID),
              "config.h: MACHINE_ID may only contain letters, digits, - and _ (no spaces)");
static_assert(!config_check::sameText(MACHINE_ID, "CHANGE_ME"),
              "config.h: set MACHINE_ID to this machine's ID from the VMS dashboard");
static_assert(sizeof(WIFI_SSID) > 1, "config.h: WIFI_SSID is empty; the tracker needs the site's Wi-Fi");
