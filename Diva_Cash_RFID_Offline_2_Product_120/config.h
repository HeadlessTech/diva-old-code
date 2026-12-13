// config.h: the only file to edit for each machine. A missing or wrong
// setting stops the build with a message that names it.
//
// Offline two-product machine: the customer presses the PANTY or BELT button,
// then pays with a 10 Tk note or taps a card. No network, no machine ID.

// Payment: 1 = installed, 0 = not installed (at least one of the two).
// Offline, any card dispenses: there is no card list.
#define HAS_CASH 1
#define HAS_RFID 0

// Pieces in a full column (springs of 15 or 20)
#define PANTY_PER_COLUMN 20  // top row, columns 1-2
#define BELT_PER_COLUMN 15   // rows 2 and 3, columns 3-4
