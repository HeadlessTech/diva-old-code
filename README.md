# Diva vending machine firmware

**`All_in_One`** is the firmware for every Diva machine that talks to the VMS
server live (card, bKash, cash):

- standard machines of size 20, 40, 60, 120 and 160
- the two-group 160 machine (BELT on the top button, PANTY on the bottom)

**`Diva_GPS_Alarms_Tracker`** is the firmware for the second ESP32 that some
machines have: it sends the machine's GPS position and vandalism alarms
over Wi-Fi (see [Flashing a tracker](#flashing-a-tracker)).

**`Diva_Cash_RFID_Offline_2_Product_120`** is for the offline 120 machine with two
products, PANTY and BELT, paid with a 10 Tk note (see
[Flashing an offline two-product machine](#flashing-an-offline-two-product-machine)).

The other folders are older standalone firmwares (cash, keypad, push
button, offline card) that don't connect to the VMS; they are not part of
this setup. `All_in_One_Weird` is
deprecated (see its `DEPRECATED.md`).

## Flashing a machine

Everything that differs between machines is in **one file:
`All_in_One/config.h`**. You never edit anything else.

### One-time setup on the computer

1. Install the **Arduino IDE**, then the **ESP32 board package version
   2.0.17** (Tools > Board > Boards Manager > "esp32" by Espressif > 2.0.17).
   No libraries need installing: they are in `All_in_One/src`.
2. If no port shows up when the board is plugged in, install the USB driver
   for the board's USB chip (CP210x or CH340).

### For each machine

1. **Check the machine in the VMS dashboard** and copy its machine ID exactly.
2. **Edit `All_in_One/config.h`:**

   | Setting | What to put |
   |---|---|
   | `MACHINE_ID` | the machine ID from the dashboard, e.g. `"JJMBRM160"` |
   | `MACHINE_TYPE` | `TYPE_STANDARD`, or `TYPE_TWO_GROUP_160` for the BELT/PANTY machine |
   | `MACHINE_SIZE` | `20`, `40`, `60`, `120` or `160` |
   | `NETWORK` | `NETWORK_GSM` (SIM card) or `NETWORK_WIFI` |
   | `WIFI_SSID`, `WIFI_PASSWORD` | the site's Wi-Fi name and password (Wi-Fi only; `""` on GSM) |
   | `HAS_RFID`, `HAS_BKASH`, `HAS_CASH` | `1` if the machine has that payment, `0` if not |

3. **Switch the machine's power off**, then plug in the USB cable (the board
   runs from USB). While the board is flashed or starts up, its motor pins
   aren't driven and the motors can turn, which moves the springs off their
   rest position.
4. **Flash:** open `All_in_One/All_in_One.ino`, choose board **ESP32 Dev
   Module** (default options) and the port, and press Upload.
5. **Open the Serial Monitor** (115200 baud) while the machine is still off
   (opening it restarts the board), **then switch the machine on** and watch
   the log. A good start looks like:
   ```
   Firmware:      2.0.0 STD Nov 27 2026 10:15:00
   Machine ID:    JJMBRM160
   ...
   MQTT broker Connected!
   Published status on topic: vms/JJMBRM160/status
   ```
   The machine then shows as online in the dashboard.
6. **Test every column.** In the dashboard, set the stock of every column to
   1, then tap a card once per column, at least 5 s apart (the server picks
   the lowest column that has stock). Each tap must give one pad and the log
   must show `Dispense Done!`. A column that fails every time is wired
   differently from the firmware's pin table: report it to the software team.

### Refilling

Leave every spring where its cam presses the limit switch (its rest
position). On 120 and 160 machines two columns share one limit switch
(1+2, 3+4, 5+6, 7+8): if one spring is left off its rest position, the other
column of the pair spins until the 8 s safety stop and can push out several
pads.

### If a dispense fails

The screen shows "something went wrong" and the card is not charged. The log
shows why:

- `Turn: switch released after N ms (-1 = not seen), motor ran M ms`: one
  line per motor turn. A normal turn releases the switch within 1 s and
  runs about 2.5-3 s.
- `TIMEOUT ... forced stop` after about 9 s: the limit switch never came back.
  On a 120 or 160 machine, check that the other spring of the pair is at rest
  (see Refilling); otherwise the switch or its wire.
- `Dispense FAILED` with `switch released after -1 ms`: the spring didn't
  leave the switch within 1 s: the motor didn't turn (jam, wire, motor).

### If the build stops with an error

The build refuses to make a firmware with wrong settings, and the message
names the setting:

| Message contains | Fix |
|---|---|
| `set MACHINE_ID` | `MACHINE_ID` is still `"CHANGE_ME"` |
| `MACHINE_ID may only contain` | the ID has a space or another character; copy it exactly |
| `must all be there` | a setting is missing or misspelled; compare with the table above |
| `must be 20, 40, 60, 120 or 160` | `MACHINE_SIZE` |
| `WIFI_SSID is empty` | Wi-Fi machine without a network name |
| `TYPE_TWO_GROUP_160 can't have HAS_CASH 1` | the two-group machine has no cash acceptor |
| `Install ESP32 board package 2.0.17` | install that exact board package version |

### If the machine doesn't connect

The log says why:

- `Could not connect to GSM` / `wifi`: SIM, signal, or Wi-Fi name/password.
- `MQTT connect failed, state 4` or `5`: the machines' login in
  `All_in_One/broker.h` doesn't match the broker.
- `MQTT connect failed, state -2`: the broker `iot-mqtt.headless.ltd`
  couldn't be reached, or the secure (TLS) connection failed. On Wi-Fi, if
  this repeats every few minutes while phones near the machine stay online,
  the Wi-Fi signal inside the cabinet is too weak: move the router closer or
  use GSM.
- Connected, but the dashboard shows nothing: the machine ID differs from
  the dashboard.

## Flashing a tracker

The GPS and alarm tracker is a second ESP32 in the machine, with a GPS
receiver and an MPU6050 motion sensor. It has its own firmware and its own
**`Diva_GPS_Alarms_Tracker/config.h`**; the one-time setup is the same as above.

1. **Edit `Diva_GPS_Alarms_Tracker/config.h`:**

   | Setting | What to put |
   |---|---|
   | `MACHINE_ID` | the **same** machine ID as the machine's vending board |
   | `WIFI_SSID`, `WIFI_PASSWORD` | the site's Wi-Fi name and password |
   | `MEASUREMENT_MODE` | `0` (the software team uses `1` to record sensor data) |

2. **Flash:** open `Diva_GPS_Alarms_Tracker/Diva_GPS_Alarms_Tracker.ino`,
   board **ESP32 Dev Module**, the tracker's port, Upload.
3. **Watch the log** (115200 baud). A good start looks like:
   ```
   Firmware:      1.0.0 TRK Dec 2 2026 10:15:00
   Machine ID:    JJMBRM160
   Client ID:     JJMBRM160-tracker
   ...
   MQTT broker Connected!
   GPS sent: {"info":"gps","fixValid":false,"latitude":null,"longitude":null}
   [Status] MPU armed, GPS no fix sats 4 hdop 3.1 nmea +7600 bad 0, WiFi -58, MQTT up, heap 210 KB
   ```
   - `MPU armed`: the motion sensor is calibrated (it needs the machine to
     stand still for 5 seconds). `MPU FAULT`: check the sensor's wiring
     (SDA 21, SCL 22).
   - `GPS fix ...` takes a few minutes outdoors or near a window. `nmea +0`
     means nothing arrives from the GPS: check its power and its TX wire on
     GPIO 16.

The position shows on the dashboard map once GPS tracking is switched on
for the institution (super admin). Wiring: GPS TX -> GPIO 16, GPS RX ->
GPIO 17, MPU6050 SDA -> GPIO 21, SCL -> GPIO 22, common ground.

## Flashing an offline two-product machine

The 120 cabinet with two products and no network: **PANTY** in the top row
(columns 1 and 2), **BELT** in rows 2 and 3 (columns 3 and 4, two springs per
piece). The customer presses the product's button, then inserts a 10 Tk note and
gets one piece. Without a network the machine counts its
own stock, and each product has a restock button inside the machine.

1. **Edit `Diva_Cash_RFID_Offline_2_Product_120/config.h`:**

   | Setting | What to put |
   |---|---|
   | `HAS_CASH`, `HAS_RFID` | `HAS_CASH 1`, `HAS_RFID 0` (as committed). This machine's wiring uses the card reader's pin for a restock button, so the build refuses `HAS_RFID 1`. |
   | `PANTY_PER_COLUMN`, `BELT_PER_COLUMN` | pieces in a full column of that product, e.g. `20` or `15` |

2. **Switch the machine's power off** (see [Flashing a machine](#flashing-a-machine)),
   open `Diva_Cash_RFID_Offline_2_Product_120/Diva_Cash_RFID_Offline_2_Product_120.ino`,
   board **ESP32 Dev Module**, the port, Upload.
3. **Open the Serial Monitor** (115200 baud), **then switch the machine on**.
   A good start looks like:
   ```
   Firmware:      1.0.0 OFF2P Dec 13 2026 10:15:00
   Payment:       cash yes, card no
   PANTY          columns 1-2, 20 per column, button 34, restock 36
   BELT           columns 3-4, 15 per column, button 39, restock 5
   ...
   PANTY: no saved stock for this setting: fill it and press its restock button
   ```
4. **Fill both products, then press each product's restock button once**
   (a short press is enough). The screen shows "Sync Completed" and the log
   `PANTY restocked` / `BELT restocked`. A newly flashed machine shows
   "Please Refill" until then; so does a product whose `*_PER_COLUMN` was
   changed.
5. **Test both products:** one sale each. The log shows the column and
   `Dispense Done!`. Columns 2 and 4 are used once columns 1 and 3 are empty.

### Refilling (offline two-product machine)

Fill the product completely, then press its restock button: it marks that
product full, whatever was left. Leave every spring at rest. Columns 1 and 2
share one limit switch: if one of their springs is left off its rest
position, the other column spins until the safety stop.

A failed dispense ("something went wrong") isn't counted: the next sale tries
the same column. The note was taken (no refund offline). The log explains it
with the same `Turn:` lines as on the online machines (see
[If a dispense fails](#if-a-dispense-fails)). A note the machine didn't count
shows as `Note not counted: N pulses (25 needed)`.

## Testing (software team)

- `tools/test-host.sh` runs the firmware logic tests on the computer, and
  `tools/build-all.sh` builds every machine type and checks that `config.h`
  mistakes are rejected. Run both before every commit; GitHub Actions runs
  them on every PR.
- `tools/build.sh -p <port> -m` builds, flashes and shows the log
  (macOS/Linux); add `-t` for the tracker, `-o` for the offline two-product
  machine.
- `tools/sensor_lab.py` plots and records the tracker's motion sensor
  (tracker flashed with `MEASUREMENT_MODE 1`), to tune the alarm detection.
- Test on a board with a test machine in a test institution (e.g. DEMO01 in
  "Office demo").

How the firmware works, and what not to change, is in `AGENTS.md`.
