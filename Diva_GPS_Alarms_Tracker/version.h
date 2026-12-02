// version.h - tracker firmware version. Raise it with every release that
// goes to machines (major.minor.patch); the build date and time are added.
#pragma once

#define FIRMWARE_VERSION "1.0.0"

// Printed at boot, e.g. "1.0.0 TRK Dec 2 2026 10:15:00" (TRK = tracker).
#define FW_VERSION FIRMWARE_VERSION " TRK " __DATE__ " " __TIME__
