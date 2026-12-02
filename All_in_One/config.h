// config.h for MDEMO (Mohammadpur Demo): standard 120 (6 columns), Wi-Fi,
// card + bKash + cash. Branch machine/MDEMO only: main keeps the template.

// Machine ID, exactly as in the VMS dashboard
#define MACHINE_ID "MDEMO"

// TYPE_STANDARD, or TYPE_TWO_GROUP_160 (BELT top button, PANTY bottom button)
#define MACHINE_TYPE TYPE_STANDARD

// 20, 40, 60, 120 or 160
#define MACHINE_SIZE 120

// NETWORK_GSM or NETWORK_WIFI (Wi-Fi name and password: Wi-Fi machines only)
#define NETWORK NETWORK_WIFI
#define WIFI_SSID "Wifiless"
#define WIFI_PASSWORD "headtechless"

// Installed modules: 1 = yes, 0 = no
#define HAS_RFID 1
#define HAS_BKASH 1
#define HAS_CASH 1
