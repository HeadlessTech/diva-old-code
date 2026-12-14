// config.h: the only file to edit for each machine. A missing or wrong
// setting stops the build with a message that names it.
//
// Offline cash machine with two products: the customer presses the PANTY or
// BELT button, then inserts a 10 Tk note. No network, no machine ID.

// Pieces in a full column: 15 or 20
#define PANTY_PER_COLUMN 20  // top row, columns 1-2
#define BELT_PER_COLUMN 15   // rows 2 and 3, columns 3-4
