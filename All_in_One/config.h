// config.h: the only file to edit for each machine. A missing or wrong
// setting stops the build with a message that names it.

// Machine ID, exactly as in the VMS dashboard
#define MACHINE_ID "CHANGE_ME"

// TYPE_STANDARD, or TYPE_TWO_GROUP_160 (BELT top button, PANTY bottom button)
#define MACHINE_TYPE TYPE_STANDARD

// 20, 40, 60, 120 or 160
#define MACHINE_SIZE 20

// NETWORK_GSM or NETWORK_WIFI (Wi-Fi name and password: Wi-Fi machines only)
#define NETWORK NETWORK_GSM
#define WIFI_SSID ""
#define WIFI_PASSWORD ""

// Installed modules: 1 = yes, 0 = no
#define HAS_RFID 1
#define HAS_BKASH 1
#define HAS_CASH 0

// SERVER_PRODUCTION for every machine (SERVER_STAGING: no staging server now)
#define SERVER SERVER_PRODUCTION
