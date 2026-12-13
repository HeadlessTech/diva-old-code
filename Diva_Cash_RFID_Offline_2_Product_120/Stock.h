// Stock.h - each product's stock, counted on the machine (offline: no server).
// A product's columns are emptied in order; a restock marks them all full.
// Saved in NVS after every dispense, so a power cut keeps the count.
// Host test: tests/host/offline_stock_test.cpp.
#pragma once

#include <stdint.h>
#include <Preferences.h>

struct Stock {
  uint16_t columns;    // how many columns the product has
  uint16_t perColumn;  // pieces in a full column
  uint16_t column;     // the column dispensing now (0 = the product's first)
  uint16_t taken;      // pieces taken from that column
};

inline Stock fullStock(uint16_t columns, uint16_t perColumn) { return {columns, perColumn, 0, 0}; }

inline Stock emptyStock(uint16_t columns, uint16_t perColumn) {
  return {columns, perColumn, (uint16_t)(columns - 1), perColumn};
}

inline int remaining(const Stock& s) { return (s.columns - s.column) * s.perColumn - s.taken; }

inline bool hasStock(const Stock& s) { return remaining(s) > 0; }

// After a completed dispense from s.column: one piece fewer, and the next
// column once this one is empty.
inline void countOne(Stock& s) {
  if (!hasStock(s)) return;
  s.taken++;
  if (s.taken >= s.perColumn && s.column + 1 < s.columns) {
    s.column++;
    s.taken = 0;
  }
}

// A saved count is used only if it belongs to the same layout and size
// (columns, perColumn) and is in range.
inline bool isUsable(const Stock& s, uint16_t columns, uint16_t perColumn) {
  return s.columns == columns && s.perColumn == perColumn && s.column < columns && s.taken <= perColumn &&
         (s.taken < perColumn || s.column == columns - 1);
}

inline void saveStock(Preferences& nvs, const char* key, const Stock& s) { nvs.putBytes(key, &s, sizeof s); }

// The saved count, or empty when there is none or it can't be used: the
// first start after flashing, or after *_PER_COLUMN was changed. The product
// then shows "refill" until it is filled and its restock button pressed, so
// the machine never takes money for a column it only believes is full.
inline Stock loadStock(Preferences& nvs, const char* key, uint16_t columns, uint16_t perColumn, bool& usable) {
  Stock s = {};
  usable = nvs.getBytes(key, &s, sizeof s) == sizeof s && isUsable(s, columns, perColumn);
  return usable ? s : emptyStock(columns, perColumn);
}
