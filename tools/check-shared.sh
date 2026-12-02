#!/usr/bin/env bash
# The vending firmware (All_in_One) and the GPS and alarm tracker
# (Diva_GPS_Alarms_Tracker) connect the same way: the same broker login, CA
# certificates, Wi-Fi code and TLS/MQTT libraries. The Arduino IDE can't
# include files from another sketch folder, so each folder has its own copy.
# This fails when a copy differs, e.g. after a password or CA change made in
# only one folder. Edit All_in_One's copy, then copy it over.
set -uo pipefail
cd "$(dirname "$0")/.." || exit 1

A=All_in_One
B=Diva_GPS_Alarms_Tracker
status=0
for path in broker.h IoT_Root_CA.h WifiClient.h src/PubSubClient src/SSLClient; do
  if diff -r -q "$A/$path" "$B/$path" >/dev/null; then
    echo "  same  $path"
  else
    echo "  DIFFERENT  $path: run   cp -R $A/$path $(dirname "$B/$path")/"
    status=1
  fi
done
exit $status
