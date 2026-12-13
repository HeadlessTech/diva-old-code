// Layout.h - the machine's wiring: which motors and limit switches make each
// column, and which columns and buttons belong to each product. This is the
// 120 cabinet: PANTY in the top row, BELT in rows 2 and 3.
// A machine wired differently is a change here (and in the docs), not in
// config.h. GPIO 34-39 have no internal pull-up: the board has resistors.
#pragma once

#include <stdint.h>

struct Column {
  uint8_t motorCount;        // 1, or 2 for a column whose two springs turn together
  uint8_t motors[2];
  uint8_t limitSwitches[2];  // one per motor; HIGH = spring at rest
};

// Column numbers in the log are 1-based (column 1 = COLUMNS[0]).
constexpr Column COLUMNS[] = {
  {1, {23}, {21}},          // column 1: PANTY, top row
  {1, {22}, {21}},          // column 2: PANTY, top row (shares limit switch 21 with column 1)
  {2, {4, 2}, {19, 18}},    // column 3: BELT, row 2 (two springs per piece)
  {2, {32, 33}, {13, 27}},  // column 4: BELT, row 3 (two springs per piece)
};
constexpr int COLUMN_COUNT = sizeof COLUMNS / sizeof COLUMNS[0];

struct Product {
  const char* name;       // also its key in the saved stock
  uint8_t firstColumn;    // index into COLUMNS
  uint8_t columnCount;    // its columns, emptied in order
  uint16_t perColumn;     // pieces in a full column (config.h)
  uint8_t button;         // the customer chooses the product
  uint8_t restockButton;  // inside the machine: marks the product full
};

constexpr Product PRODUCTS[] = {
  {"PANTY", 0, 2, PANTY_PER_COLUMN, 39, 36},
  {"BELT", 2, 2, BELT_PER_COLUMN, 34, 26},
};
constexpr int PRODUCT_COUNT = sizeof PRODUCTS / sizeof PRODUCTS[0];

static_assert(PRODUCT_COUNT == 2, "the sketch has a button pair for each of two products");
static_assert(PRODUCTS[0].firstColumn + PRODUCTS[0].columnCount <= COLUMN_COUNT &&
                  PRODUCTS[1].firstColumn + PRODUCTS[1].columnCount <= COLUMN_COUNT,
              "a product uses a column that is not in COLUMNS");
