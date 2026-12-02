// config.h: the only file to edit for each tracker. A missing or wrong
// setting stops the build with a message that names it.

// Machine ID, exactly as in the VMS dashboard (the same as the vending board's)
#define MACHINE_ID "CHANGE_ME"

// The site's Wi-Fi (the tracker connects over Wi-Fi only)
#define WIFI_SSID ""
#define WIFI_PASSWORD ""

// 0 = normal: sends GPS and alarms
// 1 = measurement (software team): no alarms; streams the sensor readings as
//     CSV over USB for tools/sensor_lab.py, to tune the alarm detection
#define MEASUREMENT_MODE 0
