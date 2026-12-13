// Diva offline two-product machine (120 cabinet): PANTY in the top row
// (columns 1-2, one spring each), BELT in rows 2 and 3 (columns 3-4, two
// springs per piece). The customer presses a product's button, then inserts a
// 10 Tk note or taps a card, and gets one piece. No network: stock is counted
// here, and each product has a restock button inside the machine.
// Per-machine settings: config.h. Wiring: Layout.h.
#include "config.h"
#include "config_check.h"
#include "version.h"

#include <Preferences.h>
#include "src/MultiButton/PinButton.h"
#if HAS_RFID
#include "src/Rdm6300/rdm6300.h"
Rdm6300 rdm6300;
constexpr int RFID_RX_PIN = 5;
// A card held at the reader counts once, until it was away this long.
constexpr unsigned long RFID_TAG_TIMEOUT_MS = 5000UL;
#endif

#include "Layout.h"
#include "Stock.h"
#include "Motors.h"
#if HAS_CASH
#include "Cash.h"
#endif
#include "display.h"

// After a button press: how long the customer has to pay. With cash as in the
// other cash machines (60 s); card only as on the two-group machine (15 s).
constexpr unsigned long PAYMENT_TIMEOUT_MS = HAS_CASH ? 60000UL : 15000UL;
// A note whose pulses stop before PULSES_ACCEPTED isn't counted after this.
constexpr unsigned long NOTE_GAP_TIMEOUT_MS = 5000UL;
constexpr unsigned long MESSAGE_MS = 3000UL;  // error and result screens

// A press of any length counts (isClick(): as soon as the button goes down).
PinButton productButton[PRODUCT_COUNT] = {PinButton(PRODUCTS[0].button), PinButton(PRODUCTS[1].button)};
PinButton restockButton[PRODUCT_COUNT] = {PinButton(PRODUCTS[0].restockButton),
                                          PinButton(PRODUCTS[1].restockButton)};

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

#if HAS_RFID
// Drops card reads queued while the customer wasn't asked for a card.
void flushRfidReader() {
  for (uint8_t i = 0; i < 4; i++) {
    rdm6300.get_new_tag_id();
    delay(5U);
  }
}
#endif

void showPaymentScreen() {
#if HAS_CASH && HAS_RFID
  // both ways to pay, one screen after the other
  if ((millis() / 2000UL) % 2 == 0) showImage(insertTenTaka_t);
  else showImage(holdRfid_t);
#elif HAS_CASH
  showImage(insertTenTaka_t);
#else
  showImage(holdRfid_t);
#endif
}

// Waits for one 10 Tk note or (offline) any card. Returns whether it was paid.
bool waitForPayment() {
#if HAS_RFID
  flushRfidReader();
#endif
#if HAS_CASH
  cashAcceptorOn();
  Serial.println("Accepting a note");
#endif
  int pulses = 0;
  unsigned long lastActivityAt = millis();

  while (true) {
    const unsigned long now = millis();
    if (pulses == 0 && now - lastActivityAt > PAYMENT_TIMEOUT_MS) break;
    if (pulses > 0 && now - lastActivityAt > NOTE_GAP_TIMEOUT_MS) break;
    if (pulses == 0) showPaymentScreen();

#if HAS_CASH
    // Once a note is coming, only count its pulses (nothing else in between).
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
      continue;
    }
#else
    delay(20U);
#endif

#if HAS_RFID
    if (pulses == 0) {
      const uint32_t tag = rdm6300.get_new_tag_id();
      if (tag != 0) {
#if HAS_CASH
        cashAcceptorOff();
#endif
        Serial.printf("Card: %u\n", (unsigned)tag);
        return true;
      }
    }
#endif
  }

#if HAS_CASH
  cashAcceptorOff();
  if (pulses > 0) {
    Serial.printf("Note not counted: %d pulses (%d needed)\n", pulses, PULSES_ACCEPTED);
  }
#endif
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
  if (waitForPayment()) dispense(p);
#if HAS_RFID
  flushRfidReader();
#endif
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
  Serial.println("Machine:       offline, two products");
  Serial.printf("Payment:       cash %s, card %s\n", HAS_CASH ? "yes" : "no", HAS_RFID ? "yes" : "no");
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
#if HAS_CASH
  cashInit();
#endif

  displayInit();
  showImage(welcome_t);
  delay(2000U);

  stockNvs.begin("stock", false);
  for (int p = 0; p < PRODUCT_COUNT; p++) {
    bool usable = false;
    stock[p] = loadStock(stockNvs, PRODUCTS[p].name, PRODUCTS[p].columnCount, PRODUCTS[p].perColumn, usable);
    if (!usable) {
      Serial.printf("%s: no saved stock for this setting: fill it and press its restock button\n",
                    PRODUCTS[p].name);
    }
    printStock(p);
  }

#if HAS_RFID
  rdm6300.begin(RFID_RX_PIN);
  rdm6300.set_tag_timeout(RFID_TAG_TIMEOUT_MS);
#endif
  Serial.printf("Free heap: %u\n", (unsigned)ESP.getFreeHeap());
  Serial.println("Now we loop.");
}

void loop() {
  for (int p = 0; p < PRODUCT_COUNT; p++) {
    productButton[p].update();
    restockButton[p].update();
  }

  for (int p = 0; p < PRODUCT_COUNT; p++) {
    if (restockButton[p].isClick()) {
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
