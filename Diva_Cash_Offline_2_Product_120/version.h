// version.h - firmware version. Raise it with every release that goes to
// machines (major.minor.patch); the build date and time are added for you.
#pragma once

#define FIRMWARE_VERSION "1.0.0"

// Printed at boot, e.g. "1.0.0 OFF2P Dec 13 2026 10:15:00"
// (OFF2P = offline, two products).
#define FW_VERSION FIRMWARE_VERSION " OFF2P " __DATE__ " " __TIME__
