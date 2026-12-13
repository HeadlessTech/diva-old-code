#!/usr/bin/env bash
# Files that several firmwares share must stay identical. The Arduino IDE
# can't include files from another sketch folder, so each folder has its own
# copy; All_in_One's is the original.
#  - the GPS and alarm tracker (Diva_GPS_Alarms_Tracker) connects the same
#    way: the same broker login, CA certificates, Wi-Fi code and TLS/MQTT
#    libraries
#  - the offline two-product machine (Diva_Cash_RFID_Offline_2_Product_120) uses
#    the same display driver, button and card reader libraries and images
# This fails when a copy differs, e.g. after a password or CA change made in
# only one folder. Edit All_in_One's copy, then copy it over.
set -uo pipefail
cd "$(dirname "$0")/.." || exit 1

A=All_in_One
status=0

same() {  # folder, paths that must be identical to All_in_One's
  local b=$1 path
  shift
  for path in "$@"; do
    if diff -r -q "$A/$path" "$b/$path" >/dev/null; then
      echo "  same  $b/$path"
    else
      echo "  DIFFERENT  $b/$path: run   cp -R $A/$path $(dirname "$b/$path")/"
      status=1
    fi
  done
}

same Diva_GPS_Alarms_Tracker broker.h IoT_Root_CA.h WifiClient.h src/PubSubClient src/SSLClient

same Diva_Cash_RFID_Offline_2_Product_120 \
  display_Color.cpp display_Color.h display_CompositeColorOutput.h display_CompositeGraphics.h display_Image.h \
  src/MultiButton src/Rdm6300 \
  i_HeadlessLogo.h i_Welcome.h i_CashOnly.h i_Dispensing.h i_CollectProduct.h i_Refill.h \
  i_SomethingWentWrong.h i_InsertTenTaka.h i_NoteProcessing.h i_NoteAccepted.h i_HoldRfid.h

exit $status
