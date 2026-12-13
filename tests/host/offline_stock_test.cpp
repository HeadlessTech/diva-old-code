// Host test for the stock count of the offline two-product machine
// (Diva_Cash_RFID_Offline_2_Product_120/Stock.h): columns emptied in order, the
// count kept across a power cut, and a saved count that doesn't fit the
// settings never taken as stock.
//
// Run with tools/test-host.sh.
#include <cstdio>

#include "../../Diva_Cash_RFID_Offline_2_Product_120/Stock.h"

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

static Stock reload(const char* key, uint16_t columns, uint16_t perColumn, bool& usable) {
  Preferences nvs;  // a power cut: a fresh handle, the same flash
  nvs.begin("stock");
  return loadStock(nvs, key, columns, perColumn, usable);
}

int main() {
  std::printf("== stock count (Diva_Cash_RFID_Offline_2_Product_120/Stock.h)\n");
  Preferences nvs;
  nvs.begin("stock");
  bool usable = true;

  Stock panty = loadStock(nvs, "PANTY", 2, 20, usable);
  CHECK(!usable && !hasStock(panty), "first start after flashing: empty until restocked");
  countOne(panty);
  CHECK(remaining(panty) == 0, "an empty product stays empty");

  panty = fullStock(2, 20);
  CHECK(remaining(panty) == 40 && panty.column == 0, "restocked PANTY: 2 x 20 = 40, column 1 first");
  for (int i = 0; i < 19; i++) countOne(panty);
  CHECK(panty.column == 0 && panty.taken == 19, "19 sold: still the first column");
  countOne(panty);
  CHECK(panty.column == 1 && panty.taken == 0 && remaining(panty) == 20, "20 sold: on to the second column");
  for (int i = 0; i < 19; i++) countOne(panty);
  CHECK(hasStock(panty) && remaining(panty) == 1, "39 sold: one left");
  countOne(panty);
  CHECK(!hasStock(panty) && panty.column == 1 && panty.taken == 20, "40 sold: empty, never past the last column");

  Stock belt = fullStock(2, 15);
  CHECK(remaining(belt) == 30, "restocked BELT: 2 x 15 = 30");
  for (int i = 0; i < 30; i++) countOne(belt);
  CHECK(!hasStock(belt), "30 BELT sold: empty");

  Stock some = fullStock(2, 15);
  for (int i = 0; i < 17; i++) countOne(some);
  saveStock(nvs, "BELT", some);
  Stock back = reload("BELT", 2, 15, usable);
  CHECK(usable && back.column == 1 && back.taken == 2 && remaining(back) == 13, "a power cut keeps the count");

  saveStock(nvs, "PANTY", panty);
  back = reload("PANTY", 2, 20, usable);
  CHECK(usable && !hasStock(back), "a power cut keeps a sold-out product sold out");

  back = reload("BELT", 2, 20, usable);
  CHECK(!usable && !hasStock(back), "per-column count changed in config.h: empty until restocked");
  back = reload("BELT", 3, 15, usable);
  CHECK(!usable && !hasStock(back), "a different number of columns: empty until restocked");

  Stock bad = {2, 15, 5, 0};
  saveStock(nvs, "BELT", bad);
  back = reload("BELT", 2, 15, usable);
  CHECK(!usable && !hasStock(back), "a column out of range is not taken as stock");
  bad = {2, 15, 0, 15};
  saveStock(nvs, "BELT", bad);
  back = reload("BELT", 2, 15, usable);
  CHECK(!usable, "a full count on a column that isn't the last is not used");

  nvs.putBytes("BELT", "x", 1);
  back = reload("BELT", 2, 15, usable);
  CHECK(!usable && !hasStock(back), "a saved record of the wrong size is not used");

  std::printf("passed: %d  failed: %d\n", passed, failed);
  return failed ? 1 : 0;
}
