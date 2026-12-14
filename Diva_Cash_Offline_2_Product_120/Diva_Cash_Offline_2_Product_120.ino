// Diva offline cash machine with two products (120 cabinet): PANTY in the top
// row (columns 1-2, one spring each), BELT in rows 2 and 3 (columns 3-4, two
// springs per piece). The customer presses a product's button, then inserts a
// 10 Tk note, and gets one piece. No network: stock is counted here, and each
// product has a restock button inside the machine (held 3 s).
// Per-machine settings: config.h. Wiring: Layout.h.
#include "config.h"
#include "config_check.h"
#include "version.h"

#include <Preferences.h>
#include "src/MultiButton/PinButton.h"

#include "Layout.h"
#include "Stock.h"
#include "Motors.h"
#include "Cash.h"
#include "display.h"

// After a button press: how long the customer has to insert a note, as on the
// other cash machines.
constexpr unsigned long PAYMENT_TIMEOUT_MS = 60000UL;
// A note whose pulses stop before PULSES_ACCEPTED isn't counted after this.
constexpr unsigned long NOTE_GAP_TIMEOUT_MS = 5000UL;
constexpr unsigned long MESSAGE_MS = 3000UL;  // error and result screens

// Product buttons: a press selects the product at once (isClick(): as soon as
// the button goes down), however long it is held.
PinButton productButton[PRODUCT_COUNT] = {PinButton(PRODUCTS[0].button), PinButton(PRODUCTS[1].button)};

// Restock buttons: only a 3 s hold restocks (isLongClick(), reported while the
// button is still held); a shorter press does nothing. As on the other cash
// machines, so a bump while refilling can't mark a product full.
constexpr int RESTOCK_HOLD_MS = 3000;
const MultiButtonConfig restockConfig = {20, 250, RESTOCK_HOLD_MS};  // debounce, (unused), long press
PinButton restockButton[PRODUCT_COUNT] = {PinButton(PRODUCTS[0].restockButton, &restockConfig),
                                          PinButton(PRODUCTS[1].restockButton, &restockConfig)};

Preferences stockNvs;
Stock stock[PRODUCT_COUNT];

void printStock(int p) {
  const Stock& s = stock[p];
  Serial.printf("%s: %d of %d left (column %d, %d taken)\n", PRODUCTS[p].name, remaining(s),
                s.columns * s.perColumn, PRODUCTS[p].firstColumn + s.column + 1, s.taken);
}

void restock(int p) {
  stock[p] = fullStock(PRODUCTS[p].columnCount, PRODUCTS[p].perColumn);
  saveStock(stockNvs, PRODUCTS[p].name, stock[p]);
  Serial.printf("%s restocked\n", PRODUCTS[p].name);
  printStock(p);
  showImage(restocked_t);
  delay(2000U);
}

// Waits for one 10 Tk note. Returns whether it was paid.
bool waitForNote() {
  cashAcceptorOn();
  Serial.println("Accepting a note");
  showImage(insertTenTaka_t);
  int pulses = 0;
  unsigned long lastActivityAt = millis();

  while (true) {
    const unsigned long now = millis();
    if (pulses == 0 && now - lastActivityAt > PAYMENT_TIMEOUT_MS) break;
    if (pulses > 0 && now - lastActivityAt > NOTE_GAP_TIMEOUT_MS) break;

    // Nothing else runs between the pulses of a note.
    if (cashPulse(pulses == 0 ? 200000UL : 1000000UL)) {
      if (pulses == 0) showImage(noteProcessing_t);
      pulses++;
      lastActivityAt = millis();
      if (pulses >= PULSES_ACCEPTED) {
        cashAcceptorOff();
        Serial.printf("Note accepted (%d pulses)\n", pulses);
        showImage(noteAccepted_t);
        delay(600U);
        return true;
      }
    }
  }

  cashAcceptorOff();
  if (pulses > 0) {
    Serial.printf("Note not counted: %d pulses (%d needed)\n", pulses, PULSES_ACCEPTED);
  }
  Serial.println("No payment: time out");
  showImage(timeOut_t);
  delay(2000U);
  return false;
}

// One piece of product p, paid. Counted only if the turn completed.
void dispense(int p) {
  Stock& s = stock[p];
  const Stock before = s;
  const int column = PRODUCTS[p].firstColumn + s.column;
  // Saved as taken before the motors run: a power cut during the turn (the
  // piece most likely out) then costs one piece of the count, never a sale
  // from an empty column at the end.
  countOne(s);
  saveStock(stockNvs, PRODUCTS[p].name, s);
  showImage(dispensing_t);
  if (runColumn(COLUMNS[column], column + 1)) {
    printStock(p);
    showImage(collectProduct_t);
  } else {
    // Not counted: the same column is tried on the next sale. The note was
    // taken; the log shows why (see README, "If a dispense fails").
    s = before;
    saveStock(stockNvs, PRODUCTS[p].name, s);
    Serial.printf("%s: not counted\n", PRODUCTS[p].name);
    showImage(somethingWentWrong_t);
  }
  delay(MESSAGE_MS);
}

void sell(int p) {
  Serial.printf("\n%s button\n", PRODUCTS[p].name);
  if (!hasStock(stock[p])) {
    Serial.printf("%s: sold out\n", PRODUCTS[p].name);
    showImage(refill_t);
    delay(MESSAGE_MS);
    return;
  }
  if (waitForNote()) dispense(p);
}

void setup() {
  // Motors off before anything else: until a motor pin is driven, the motor
  // driver's input floats and the motor can turn. Flashing and the bootloader
  // come before this: flash with the machine off.
  motorsOff();

  setCpuFrequencyMhz(240);
  Serial.begin(115200);
  delay(500U);

  Serial.println();
  Serial.println("========================================");
  Serial.printf("Firmware:      %s\n", FW_VERSION);
  Serial.println("Machine:       offline cash, two products");
  for (const Product& product : PRODUCTS) {
    Serial.printf("%-6s         columns %d-%d, %d per column, button %d, restock %d\n", product.name,
                  product.firstColumn + 1, product.firstColumn + product.columnCount, product.perColumn,
                  product.button, product.restockButton);
  }
  Serial.printf("Reset reason:  %d\n", esp_reset_reason());
  Serial.println("========================================");

  for (const Column& c : COLUMNS) {
    for (int i = 0; i < c.motorCount; i++) pinMode(c.limitSwitches[i], INPUT_PULLUP);
  }
  cashInit();

  displayInit();
  showImage(welcome_t);
  delay(2000U);

  stockNvs.begin("stock", false);
  for (int p = 0; p < PRODUCT_COUNT; p++) {
    bool usable = false;
    stock[p] = loadStock(stockNvs, PRODUCTS[p].name, PRODUCTS[p].columnCount, PRODUCTS[p].perColumn, usable);
    if (!usable) {
      Serial.printf("%s: no saved stock for this setting: fill it, hold its restock button 3 s\n",
                    PRODUCTS[p].name);
    }
    printStock(p);
  }

  Serial.printf("Free heap: %u\n", (unsigned)ESP.getFreeHeap());
  Serial.println("Now we loop.");
}

void loop() {
  for (int p = 0; p < PRODUCT_COUNT; p++) {
    productButton[p].update();
    restockButton[p].update();
  }

  for (int p = 0; p < PRODUCT_COUNT; p++) {
    if (restockButton[p].isLongClick()) {
      restock(p);
      return;
    }
  }

  bool anyStock = false;
  for (const Stock& s : stock) anyStock = anyStock || hasStock(s);
  showImage(anyStock ? pushButton_t : refill_t);

  for (int p = 0; p < PRODUCT_COUNT; p++) {
    if (productButton[p].isClick()) {
      sell(p);
      return;
    }
  }
  delay(5U);
}
