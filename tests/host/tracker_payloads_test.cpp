// Host test for the tracker's messages (Diva_GPS_Alarms_Tracker/Payloads.h):
// exactly what the VMS expects on vms/<id>/tracker (tracker.validator.ts),
// and the longest position still fits the buffer.
//
// Run with tools/test-host.sh.
#include <cstdio>
#include <cstring>

#include "../../Diva_GPS_Alarms_Tracker/Payloads.h"

static int passed = 0, failed = 0;
#define CHECK(cond, what)                                   \
  do {                                                      \
    if (cond) {                                             \
      passed++;                                             \
      std::printf("  PASS  %s\n", what);                    \
    } else {                                                \
      failed++;                                             \
      std::printf("  FAIL  %s  (%s:%d)\n", what, __FILE__, __LINE__); \
    }                                                       \
  } while (0)

int main() {
  char buf[GPS_PAYLOAD_SIZE];

  CHECK(formatGpsPayload(buf, sizeof buf, true, 23.7806, 90.407) &&
            std::strcmp(buf, "{\"info\":\"gps\",\"fixValid\":true,\"latitude\":23.780600,\"longitude\":90.407000}") == 0,
        "a fix: both coordinates as numbers, 6 decimals");

  CHECK(formatGpsPayload(buf, sizeof buf, false, 23.7806, 90.407) &&
            std::strcmp(buf, "{\"info\":\"gps\",\"fixValid\":false,\"latitude\":null,\"longitude\":null}") == 0,
        "no fix: null coordinates, whatever was passed");

  CHECK(formatGpsPayload(buf, sizeof buf, true, -90.0, -180.0) && std::strlen(buf) == 76,
        "the longest position (-90, -180) fits: 76 characters");

  char small[40];
  CHECK(!formatGpsPayload(small, sizeof small, true, 23.7806, 90.407), "too small a buffer is refused");

  CHECK(std::strcmp(ALARM_PAYLOAD, "{\"info\":\"alarm\",\"type\":\"VANDALIZATION\"}") == 0,
        "the alarm message");

  std::printf("passed: %d  failed: %d\n", passed, failed);
  return failed == 0 ? 0 : 1;
}
