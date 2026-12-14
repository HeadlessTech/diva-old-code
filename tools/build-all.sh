#!/usr/bin/env bash
# Builds the firmwares for a set of real machine configurations and checks
# that config.h mistakes stop the build with the right message: the vending
# firmware (All_in_One), the GPS and alarm tracker (Diva_GPS_Alarms_Tracker)
# and the offline two-product machine (Diva_Cash_RFID_Offline_2_Product_120).
# Run after every change, before testing on a board:
#
#   tools/build-all.sh            all builds and checks
#   tools/build-all.sh --quick    one build per machine type, all checks
#
# Each build uses a copy of the sketch with its own config.h, kept in build/
# (ignored by git) so the next run only rebuilds what changed. The real
# config.h files are never touched.
set -uo pipefail
cd "$(dirname "$0")/.." || exit 1

FQBN=esp32:esp32:esp32
QUICK=0; [ "${1:-}" = "--quick" ] && QUICK=1
WORK=build/build-all
mkdir -p "$WORK"

# config ID TYPE SIZE NETWORK SSID PASSWORD RFID BKASH CASH
config() {
  cat <<EOF
#define MACHINE_ID "$1"
#define MACHINE_TYPE $2
#define MACHINE_SIZE $3
#define NETWORK $4
#define WIFI_SSID "$5"
#define WIFI_PASSWORD "$6"
#define HAS_RFID $7
#define HAS_BKASH $8
#define HAS_CASH $9
EOF
}

# tracker ID SSID MEASUREMENT_MODE
tracker() {
  cat <<EOF
#define MACHINE_ID "$1"
#define WIFI_SSID "$2"
#define WIFI_PASSWORD "password"
#define MEASUREMENT_MODE $3
EOF
}

# offline CASH RFID PANTY_PER_COLUMN BELT_PER_COLUMN
offline() {
  cat <<EOF
#define HAS_CASH $1
#define HAS_RFID $2
#define PANTY_PER_COLUMN $3
#define BELT_PER_COLUMN $4
EOF
}

SKETCH=All_in_One  # the sketch that build and rejects use

prepare() {  # name, config text -> sketch folder path
  local dir="$WORK/$1/$SKETCH"
  mkdir -p "$dir"
  # keep timestamps so unchanged files aren't rebuilt
  rsync -a --delete --exclude config.h "$SKETCH/" "$dir/"
  printf '%s\n' "$2" > "$dir/config.h.new"
  if cmp -s "$dir/config.h.new" "$dir/config.h"; then rm "$dir/config.h.new"; else mv "$dir/config.h.new" "$dir/config.h"; fi
  echo "$dir"
}

pass=0 fail=0
ok()  { echo "  PASS  $*"; pass=$((pass + 1)); }
bad() { echo "  FAIL  $*"; fail=$((fail + 1)); }

build() {  # name, config text
  local name=$1 dir out
  dir=$(prepare "$name" "$2")
  if out=$(arduino-cli compile --fqbn "$FQBN" --build-path "$WORK/$name/build" "$dir" 2>&1); then
    local flash pct ram
    flash=$(echo "$out" | sed -nE 's/^Sketch uses ([0-9]+) bytes.*/\1/p')
    pct=$(echo "$out" | sed -nE 's/^Sketch uses [0-9]+ bytes \(([0-9]+)%\).*/\1/p')
    ram=$(echo "$out" | sed -nE 's/^Global variables use ([0-9]+) bytes.*/\1/p')
    ok "$(printf '%-24s flash %7s (%s%%)  static RAM %6s' "$name" "$flash" "$pct" "$ram")"
    # a warning, not a failure: little room is left for new code in this build
    if [ "${pct:-0}" -ge 95 ]; then echo "  WARN  $name uses ${pct}% of the app partition"; fi
  else
    bad "$name does not build:"
    echo "$out" | grep -E "error|Error" | head -5 | sed 's/^/        /'
  fi
}

rejects() {  # name, expected message, config text
  local name=$1 expect=$2 dir out
  dir=$(prepare "reject-$name" "$3")
  if ! out=$(arduino-cli compile --fqbn "$FQBN" --build-path "$WORK/reject-$name/build" "$dir" 2>&1) \
    && grep -qF -- "$expect" <<<"$out"; then
    ok "rejects $name"
  else
    bad "should reject $name with \"$expect\""
    echo "$out" | grep -E "error" | head -3 | sed 's/^/        /'
  fi
}

echo "== machine configurations"
build standard-160-gsm "$(config JJMBRM160 TYPE_STANDARD 160 NETWORK_GSM "" "" 1 0 0)"
build two-group-160-gsm "$(config BBKD01 TYPE_TWO_GROUP_160 160 NETWORK_GSM "" "" 1 1 0)"
if [ $QUICK = 0 ]; then
  build standard-20-all-modules "$(config BAIO20 TYPE_STANDARD 20 NETWORK_GSM "" "" 1 1 1)"
  build standard-60-gsm "$(config bracit-brm60-01 TYPE_STANDARD 60 NETWORK_GSM "" "" 1 1 0)"
  build standard-40-cash-only "$(config BBCM40 TYPE_STANDARD 40 NETWORK_GSM "" "" 0 0 1)"
  build standard-120-all-modules "$(config CAAB120 TYPE_STANDARD 120 NETWORK_GSM "" "" 1 1 1)"
  build standard-160-wifi "$(config UCEP02 TYPE_STANDARD 160 NETWORK_WIFI "Diva" "password" 1 1 0)"
  # the largest build: WiFi with card, bKash and cash
  build standard-20-wifi-all "$(config BAIO20W TYPE_STANDARD 20 NETWORK_WIFI "Diva" "password" 1 1 1)"
  # the remaining module combinations, so every start screen is built
  build standard-40-card-cash "$(config BCC40 TYPE_STANDARD 40 NETWORK_GSM "" "" 1 0 1)"
  build standard-40-cash-bkash "$(config BCB40 TYPE_STANDARD 40 NETWORK_GSM "" "" 0 1 1)"
  build standard-40-bkash-only "$(config BBO40 TYPE_STANDARD 40 NETWORK_GSM "" "" 0 1 0)"
fi

echo "== config.h mistakes stop the build"
base() { config JJMBRM160 TYPE_STANDARD 160 NETWORK_GSM "" "" 1 0 0; }
rejects machine-id-not-set "set MACHINE_ID" "$(base | sed 's/^#define MACHINE_ID .*/#define MACHINE_ID "CHANGE_ME"/')"
rejects machine-id-with-space "may only contain letters" "$(base | sed 's/^#define MACHINE_ID .*/#define MACHINE_ID "JJM 160"/')"
rejects missing-setting "HAS_RFID, HAS_BKASH and HAS_CASH must all be there" "$(base | grep -v HAS_CASH)"
rejects misspelled-setting "HAS_RFID, HAS_BKASH and HAS_CASH must all be there" "$(base | sed 's/HAS_RFID 1/HAS_RFIDX 1/')"
rejects misspelled-type "MACHINE_TYPE must be" "$(base | sed 's/TYPE_STANDARD/TYPE_STANDRD/')"
rejects bad-size "MACHINE_SIZE must be" "$(base | sed 's/MACHINE_SIZE 160/MACHINE_SIZE 100/')"
rejects module-not-0-or-1 "must each be 1 (installed) or 0" "$(base | sed 's/HAS_RFID 1/HAS_RFID 2/')"
rejects no-payment-module "no payment module" "$(base | sed 's/HAS_RFID 1/HAS_RFID 0/')"
rejects wifi-without-name "WIFI_SSID is empty" "$(base | sed 's/NETWORK_GSM/NETWORK_WIFI/')"
rejects old-style-switch "Old setting found" "$({ base; echo "#define USE_WIFI"; })"
rejects two-group-with-cash "can't have HAS_CASH 1" "$(config BBKD01 TYPE_TWO_GROUP_160 160 NETWORK_GSM "" "" 1 1 1)"
rejects two-group-not-160 "needs MACHINE_SIZE 160" "$(config BBKD01 TYPE_TWO_GROUP_160 120 NETWORK_GSM "" "" 1 1 0)"
rejects two-group-without-rfid "needs HAS_RFID 1" "$(config BBKD01 TYPE_TWO_GROUP_160 160 NETWORK_GSM "" "" 0 1 0)"

echo "== tracker (Diva_GPS_Alarms_Tracker)"
SKETCH=Diva_GPS_Alarms_Tracker
build tracker "$(tracker DEMO01 "Diva" 0)"
build tracker-measurement "$(tracker DEMO01 "Diva" 1)"
rejects tracker-id-not-set "set MACHINE_ID" "$(tracker CHANGE_ME "Diva" 0)"
rejects tracker-without-wifi "WIFI_SSID is empty" "$(tracker DEMO01 "" 0)"
rejects tracker-bad-mode "MEASUREMENT_MODE must be 0" "$(tracker DEMO01 "Diva" 2)"
rejects tracker-old-setting "Old setting found" "$({ tracker DEMO01 "Diva" 0; echo "#define DIVA_DEVELOPMENT 1"; })"

echo "== offline two-product machine (Diva_Cash_RFID_Offline_2_Product_120)"
SKETCH=Diva_Cash_RFID_Offline_2_Product_120
build offline-cash "$(offline 1 0 20 15)"
if [ $QUICK = 0 ]; then
  build offline-cash-20-20 "$(offline 1 0 20 20)"
fi
# its wiring uses GPIO 5, the card reader's pin, for a restock button
rejects offline-card "HAS_RFID 1 doesn't fit this machine" "$(offline 0 1 20 15)"
rejects offline-cash-card "HAS_RFID 1 doesn't fit this machine" "$(offline 1 1 20 15)"
rejects offline-no-payment "no payment installed" "$(offline 0 0 20 15)"
rejects offline-missing-setting "PANTY_PER_COLUMN and BELT_PER_COLUMN must both be there" "$(offline 1 0 20 15 | grep -v BELT_PER_COLUMN)"
rejects offline-module-not-0-or-1 "must each be 1 (installed) or 0" "$(offline 2 0 20 15)"
rejects offline-bad-per-column "BELT_PER_COLUMN must be between 5 and 40" "$(offline 1 0 20 150)"

echo "== shared files are the same in every firmware"
if tools/check-shared.sh >/dev/null; then ok "shared files"; else bad "shared files differ (tools/check-shared.sh)"; fi

echo
echo "passed: $pass  failed: $fail"
[ $fail -eq 0 ]
