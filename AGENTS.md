# AGENTS.md

Guide for developers and AI agents working on this repository. `README.md`
is the production team's flashing guide. This file covers what each folder
is, how the firmware works and how to change it safely.

## Context

Diva sanitary pad vending machines run on an ESP32 (ESP32 Dev Module) with a
composite-video screen, motors with limit switches, and optional RFID card
reader, bKash QR payment (server side) and cash note acceptor. They talk to
the **VMS server** over **MQTT with TLS** through our Mosquitto broker
**`iot-mqtt.headless.ltd:8883`**, over a SIM800 GSM modem or Wi-Fi.

Machines handle money and people's access to products: keep changes small,
build every configuration, and test on a board before anything is flashed to
a machine. Never change the message formats without the matching VMS change.

## Goals

- **One firmware for every live machine** (`All_in_One`): every size, every
  payment mix and the two-group machine from the same code. The production
  team edits only `config.h` and flashes with the Arduino IDE; a wrong
  setting stops the build with a message that names it.
- **Never dispense twice, never charge for nothing:** a dispense is
  confirmed to the server only after every motor turn completed; a repeated
  command is ignored.
- **Machines stay online on their own:** GSM or Wi-Fi, recover from broken
  connections by restarting, no manual reset in the field.
- **Tracker** (`Diva_GPS_Alarms_Tracker`): the machine's GPS position on the
  dashboard map, and vandalism alarms that are rare and certain. A false
  alarm is worse than a missed light hit (see
  [GPS and alarm tracker](#gps-and-alarm-tracker)).
- **Planned:** board health in the `/status` heartbeat (uptime, restart
  cause, free heap, signal) stored by the VMS; remote firmware updates
  (needs flash space, see [Memory](#memory-the-main-constraint)).

## Folders

| Folder | What it is | State |
|---|---|---|
| `All_in_One/` | Vending firmware 2.0 for every live machine: standard 20/40/60/120/160 and the two-group 160 (BELT/PANTY). Card, bKash and cash over MQTT to the VMS. | **Current and polished.** Running on field machines. All work on vending goes here. Built and host-tested by CI. |
| `Diva_GPS_Alarms_Tracker/` | Firmware 1.0 of the optional second ESP32 in a machine: GPS receiver + MPU6050 accelerometer, sends positions and vandalism alarms over Wi-Fi. | **Current, in progress.** Connection and GPS work (board-tested). Alarm detection is untuned and too sensitive: don't enable alarms for a real site until it is tuned from recordings. Built by CI. |
| `Diva_Cash_Offline_2_Product_120/` | Offline cash firmware 1.0 for the 120 cabinet with two products: PANTY in the top row (columns 1-2), BELT in rows 2-3 (columns 3-4, two springs per piece). Button, then a 10 Tk note; stock counted on the board. Wired like the `DIva_CASH_160_Weird_15` board. | **Current, new.** Built and host-tested by CI; needs its first board test. See [Offline two-product machine](#offline-two-product-machine). |
| `tools/` | Build, flash, test and library scripts, and `sensor_lab.py` (tracker sensor recordings). | Current. |
| `tests/host/` | Firmware logic tests that run on the computer, with small ESP32 stand-ins in `stubs/`. | Current. Run by CI. |
| `.github/workflows/firmware.yml` | CI: ShellCheck, host tests, `tools/build-all.sh`. | Current. |
| `build/` | Build output (gitignored): `build-all/`, `host-tests/`, and `hwtest/` bench builds with real machine IDs and Wi-Fi. | Local only. |
| `All_in_One_Weird/` | The two-group 160 firmware on AWS IoT. | **Deprecated.** Building it stops with an `#error` (see its `DEPRECATED.md`). Everything it did is in `All_in_One` (`TYPE_TWO_GROUP_160`). Reference only. |
| `DIva_CASH_160/` | Standalone cash machine: push the button, insert ten-taka notes, one pad. No network. Composite display, round-robin columns counted in EEPROM, `totalColumn 1` as committed. | **Legacy, untouched.** Not built by CI. Own pin table (switches 21/19/18/13 with columns 3-4 on 18 and 5-8 on 13). |
| `DIva_CASH_160_Weird/` | Standalone cash machine with two product types: LARGE in columns 1-2 (two motors per column, button GPIO 39) and NORMAL in columns 3-6 (button GPIO 34), 20 per column, two reset buttons (36 NORMAL, 5 LARGE; held 1.75 s), stock per type in EEPROM. Limit switches 5-6 on GPIO 16/17. No network. | **Legacy, untouched.** Not built by CI. |
| `Diva_CASH_160_Weird_15/` | Same as `DIva_CASH_160_Weird`, except LARGE columns hold 15 pads. | **Legacy, untouched.** Not built by CI. |
| `DIva_CASH_keypad/` | Standalone cash machine, 3 columns, plus an admin keypad (PCF8574) and OLED: PIN-gated free dispense, PIN change with `*6969#`. Has its own `README.md`. | **Legacy, untouched.** Not built by CI. Motors 23/4/2, switches 19/18/13. |
| `Diva_Keypad/` | PIN-only machine (no cash, no button, OLED only), 160 = 8 columns, derived from `DIva_CASH_keypad`. Has its own `README.md`. | **Legacy.** Not built by CI. As committed, `#define TEST 1` is on (1 pad per column): comment it out before a real flash. |
| `Diva_Cash_RFID_Offline_160/` | Offline cash + card machine on `All_in_One`'s structure (display, `Global.h`, `FeatureCash.h`): **any** card tap dispenses (no card list, no server), stock counted in EEPROM. `MACHINE_ID "BAIO20"`, `MACHINE_SIZE 60` hard-coded. | **Legacy.** Not built by CI. Needs the PinButton and Rdm6300 libraries installed in the Arduino IDE (not vendored). |
| `DIva_PUSH_160_With_Display/` | Free push-button machine (no payment), composite display, 3 columns, EEPROM counters. | **Legacy, untouched.** Not built by CI. |

None of the legacy folders talk to a network. Leave them alone unless asked;
they use their own pin tables, so never copy pins between them and
`All_in_One`. The VMS's HTTP sync endpoints (`/machine/sync/...`) aren't
used by any firmware in this repo.

## Related repos

The repos are checked out next to each other (on this Mac under
`/Users/tom/headless/`):

| Repo | Local path | What it is |
|---|---|---|
| **VMS** `HeadlessTech/vms` | `../vms` (`/Users/tom/headless/diva/vms`) | The server and dashboard. Read its `AGENTS.md` before changing anything the machines send or receive. |
| **Broker** `HeadlessTech/iot-mqtt` | `/Users/tom/headless/IOT/iot-mqtt` | Mosquitto config, logins and topic rules (ACL), our CA (`scripts/make-ca.sh`). A new topic needs a rule there. |
| **Display app** `HeadlessTech/diva_android_display_app_rn` | `../diva_android_display_app_rn` | React Native app on the Android screen of some machines: plays the institution's video, polls the VMS `GET /machine/display-video/metadata/:pid`. No link to this firmware. |

**About the VMS** (TypeScript on Bun/Node, Hono, MongoDB, React dashboard;
production `vms.headless.ltd`, deployed by Coolify when a PR merges into
`main`):

- It is the other half of the [server contract](#server-contract-dont-change-without-vms):
  `src/server/services/mqtt/client.ts` (topics, routing),
  `src/server/routes/dispense/` (authorizes card/cash requests, sends and
  resends dispense commands, confirms on sync), `src/server/routes/payment/`
  (bKash checkout, pings the machine first), `src/server/routes/tracker/`
  (tracker messages), `src/server/services/locks/stock.lock.ts` (columns
  reserved while a dispense is open).
- Its integration tests (`tests/integration/`, Docker) run a simulated
  machine, `tests/integration/helpers/machine.ts`, that sends exactly this
  firmware's messages. When a message changes here, change that helper and
  its tests in the same step.
- The dashboard holds what the firmware doesn't: machine IDs, stock per
  column (the column count comes from there, not from `MACHINE_SIZE`),
  sizes and prices, cards, limits, and the institution switches for GPS
  tracking and the alarm center.

## Working here

- A branch per change, a PR into `main`; the user reviews and merges.
- Per-machine configs (real `MACHINE_ID`, Wi-Fi name and password) go on a
  `machine/<ID>` branch on top of `main` (e.g. `machine/MDEMO`). Those
  branches are flashed from, rebased when `main` changes, and **never
  merged**: `main` keeps `CHANGE_ME`, so a flash from `main` can't produce a
  second machine with the same ID.
- Flash a vending board only with the machine's power off. The tracker has
  no motors.
- Test machine: DEMO01 in the "Office demo" institution (production VMS;
  there is no staging server). MDEMO ("Mohammadpur Demo") is a real 120
  machine used for board tests, with a tracker inside.

## Layout (`All_in_One/`)

```
All_in_One.ino        setup(), loop() -> loopStandard() or loopTwoGroup(), buttons, onMqttMessage()
config.h              per-machine settings; the ONLY file production edits
config_check.h        rejects bad config.h at build time; derives USE_WIFI, HAS_*_MODULE, IS_TWO_GROUP
broker.h              broker address and the machines' shared login ("vms"); password at the top
version.h             FIRMWARE_VERSION; FW_VERSION is sent in the "online" status
IoT_Root_CA.h         BearSSL trust anchors: our main + backup CA (generated in iot-mqtt)
Client.h              pickBestClient(): network up, then initializeSSL(); transport watchdog
GsmClient.h           SIM800 via TinyGSM on Serial2 (APN "INTERNET")
WifiClient.h          Wi-Fi station (WIFI_SSID / WIFI_PASSWORD from config.h)
SSL.h                 SSLClient (BearSSL) over the GSM or Wi-Fi client
MQTT.h                PubSubClient: connect (LWT, cleanSession=false), status, publish, recovery/reboot
RequestsResponse.h    sync and dispense requests; handleDispenseResponse(), handleSyncResponse()
Dispense.h            motor and limit-switch wiring per machine type; runs the motors
FeatureCash.h         cash note acceptor (pulse counting)
Global.h              state machine, pending request, NVS-saved history of dispense numbers, two-group state
display.h             screen: layout, displayInit(), showImage(), the start screen (one per build,
                      chosen by the modules: each image is 20.8 KB of flash)
display_*.h/.cpp      composite video driver (DAC on GPIO 25) and graphics, adapted
i_*.h                 168x124 screen images (and the 220x47 logo), 8-bit pixels in flash
src/                  the libraries, copied in by tools/vendor-libraries.sh (don't edit by hand)
```

`tools/`: `build-all.sh` (build every configuration + config checks),
`build.sh` (build/flash/monitor, macOS/Linux; `-t` for the tracker, `-o` for
the offline two-product machine),
`vendor-libraries.sh` (library upgrades, both firmwares), `check-shared.sh`
(the files both firmwares share are identical), `sensor_lab.py` (tracker
sensor recordings). Production flashes with the Arduino IDE (see README).

## Building and testing

```bash
tools/test-host.sh            # firmware logic on the computer (dispense history, card reader, tracker messages)
tools/build-all.sh            # before every commit: all machine types + the tracker, config.h mistakes, shared files
tools/build-all.sh --quick    # one build per machine type + the checks
tools/build.sh -p /dev/cu.usbserial-XXXX -m   # flash a test board and watch the log
```

GitHub Actions (`.github/workflows/firmware.yml`) runs ShellCheck on the
`tools/` scripts, the host tests and `tools/build-all.sh` on every PR and push
to `main`. Host tests live in
`tests/host/` with small stand-ins for the ESP32 APIs in `tests/host/stubs/`;
add one there when you change logic that can run without the board.

- ESP32 board package **2.0.17** exactly (`config_check.h` enforces it);
  board `esp32:esp32:esp32` with default options.
- Libraries are in `All_in_One/src` (ArduinoJson 7.4.3, MultiButton 1.3.0,
  PubSubClient 2.8, Rdm6300 2.0.0, SSLClient 1.6.11, TinyGSM 0.12.0). Includes
  use `"src/<Lib>/..."`. To upgrade, run `tools/vendor-libraries.sh`, which
  also re-applies our patches (three to SSLClient, below, and one to
  Rdm6300) and fails if one no longer fits. It fills the tracker's `src/`
  too (the same PubSubClient and patched SSLClient, plus TinyGPSPlus 1.0.3).
- Verification: host tests pass, every configuration builds, then a board
  test with serial output and a test machine (e.g. DEMO01 in "Office
  demo"). The VMS repo's integration tests
  play a machine with exactly this firmware's messages (its contract tests).
  Say in your summary what was built and tested and what still needs the board.

## Configuration (config.h -> config_check.h)

Production sets values in `config.h`; `config_check.h` refuses missing,
misspelled or conflicting settings with a message naming the setting, then
derives the switches the code uses (`USE_WIFI`,
`HAS_RFID_MODULE`, `HAS_BKASH_MODULE`, `HAS_CASH_MODULE`, `IS_TWO_GROUP`).
Never set the derived switches by hand (it's rejected). When you add a
setting: add it to `config.h` with a comment, check it in `config_check.h`,
print it in the boot log, add a case to `tools/build-all.sh`, and document it
in `README.md`.

## Server contract (don't change without VMS)

Topics; client ID = machine ID,
login `vms` (the broker only allows a machine its own topics):

| Topic | Direction | Messages |
|---|---|---|
| `vms/<id>/pub` | machine -> server | `{"info":"sync"}`, `{"info":"sync","dispenseNo":N}` (confirms a dispense), `{"info":"dispense","rfid":"<card>"}` (no `rfid` = cash), plus `"size":"BELT"/"PANTY"` on two-group |
| `vms/<id>/sub` | server -> machine | dispense: `{"info":"dispense","status":200,"row","column" or "columns":[..],"dispenseNo","type":"bkash"?}` or an error status; sync: `{"info":"sync","status":200,"count":N,"stock":{sizeId:n}?}` |
| `vms/<id>/status` | machine -> server | `{"message":"online","fw":"2.0.0 STD ..."}` every 30 s; last will `{"message":"offline"}` |
| `vms/<id>/ping` | both | server sends `ping` (bKash checkout), machine answers `pong` |
| `vms/<id>/tracker` | tracker -> server | `{"info":"gps","fixValid":true,"latitude":23.780600,"longitude":90.407000}` (no fix: `false`, `null`, `null`); `{"info":"alarm","type":"VANDALIZATION"}`. Client ID `<id>-tracker` |

Dispense statuses: 200 dispense, 400 unauthorized, 402 card blocked,
403 limit crossed, 404 no stock or size, 405 not enough points.

## How it works

- **Boot:** config banner, display, saved dispense history (NVS), network,
  TLS, MQTT connect (`cleanSession=false`, LWT), subscribe `sub` + `ping`,
  sync, idle screen.
- **Loop:** status every 30 s, sync every 90 s (and every 30 s while out of
  stock), pong when pinged, buttons, card reader, timeouts. Restart after 42
  days of uptime when idle.
- **Card/cash dispense:** the machine publishes a request and waits (25 s,
  then "try again"; a late reply still dispenses). The server answers 200 with
  a `dispenseNo` and resends the command until confirmed.
  `handleDispenseResponse()` saves the number first (NVS ring of 100), runs
  the motors, then confirms with `{"info":"sync","dispenseNo":N}`. A number
  already in the history is ignored, so redeliveries never dispense twice.
- **Motor fault:** a dispense is confirmed only if every motor turn completed:
  the limit switch had left its rest position at the first check and was
  reached again before the timeout. Otherwise the machine shows "something
  went wrong" and sends a plain sync; the dispense stays unconfirmed (VMS
  deducts no points or stock and refunds bKash). Standard machines run the
  motor 1 s before the first switch check (`MOTOR_START_WAIT_MS`); 0.5 s is
  too short (no pad, not confirmed).
  Each turn logs `Turn: switch released after N ms, motor ran M ms`
  (from rest the switch releases after about 0.45-0.75 s). Change
  motor timing only with such logs from real machines: the springs and
  switches differ per machine, and a wrong value gives stuck or double
  dispenses.
- **Card reader:** a new card counts only after two packets in a row (our
  Rdm6300 patch; a single bad packet once passed the checksum). After a card
  dispense that card is ignored for 5 s (`CARD_COOLDOWN_MS`), other cards
  aren't. Taps during a dispense or the cash screens are dropped
  (`flushRfidReader()`).
- **bKash:** the server sends the dispense command (`"type":"bkash"`) after
  payment; same handling.
- **Two-group:** a button press of any length chooses BELT or PANTY (state
  `AWAITING_RFID`, 15 s; a sync reply doesn't end it),
  then the card; the request carries `size`. Per-group stock comes from the
  sync reply.
- **Recovery:** most failures (publish failed, transport lost, preflight
  timeout) reboot the ESP32 on purpose: broken TLS sessions in SSLClient
  could not be recovered in place. After 4 failed MQTT attempts it reboots too.
- **Known fragility:** the dispense runs inside PubSubClient's message
  callback, and the motor loop calls `mqtt.loop()` again from there. It works
  with PubSubClient 2.8 (the dispense-number history prevents double
  dispensing) but don't build more on it.

## Memory (the main constraint)

Heap is about 300 KB at boot. Budget, roughly: display ~60 KB (one buffer
holding only the drawn rows: logo + one 168x124 image; the rest of the screen
shares one black row), Wi-Fi stack ~55 KB on Wi-Fi machines, SSLClient 8.6 KB
(BearSSL with a 2 KB record buffer). `initializeSSL()` reboots below 55 KB
free. The boot log prints free heap before/after the display and TLS.

- All screen images must be exactly 168x124 (checked at build time); they're
  drawn in the image area only when the picture changes. Drawing anywhere
  else lands in an invisible scratch row (see `CompositeGraphics::init`).
- Flash: the Wi-Fi build is at about 92% of the 1.25 MB app partition. The
  images are uncompressed (21 KB each); compress them before adding features
  that need more flash (e.g. remote updates).
- Avoid heap churn: fixed buffers for messages, no `String` building in hot
  paths, `printf` lines under 64 characters (longer ones allocate).

## TLS

- BearSSL via SSLClient over the GSM or Wi-Fi client. Its 2 KB buffer is
  split into receive (1451 bytes) and send (597 bytes), so TLS records are
  512 bytes; the broker honours the "max fragment length" extension
  (checked: 512 and 2048 accepted).
- Trust anchors: our main and backup CA (valid 2020-2050). The broker
  certificate is valid 2020-2045. BearSSL checks certificate dates against
  the **build date** (no clock on the board): any build from 2020 on works
  until 2045. When the broker certificate is renewed, keep a start date in
  the past (iot-mqtt `scripts/make-ca.sh` does).
- **Our patches to SSLClient** (`tools/vendor-libraries.sh`, each explained
  there):
  - the TLS random generator is seeded from the ESP32 hardware RNG instead
    of an analog pin. Never pass a pin to SSLClient: A5 = GPIO 33 is the
    column-6 motor pin.
  - full duplex with separate receive and send buffers. With one shared
    buffer, sending (every MQTT acknowledgement) threw away received data
    that was still unread. BearSSL's own split overlaps the halves at 2 KB.
  - no `flush()` after sending a record: on the ESP32 `WiFiClient::flush()`
    discards received data. Without these two the connection breaks
    ("invalid padding, or the record MAC is not correct") whenever the broker
    and the machine send at the same time, worst after a reconnect, when
    queued messages arrive at once.
  - Test: send a burst of QoS 1 messages to a test machine, while it is
    connected and while it reboots (queued); all must arrive.

## Pins

| GPIO | Standard | Two-group 160 |
|---|---|---|
| 23, 22, 4, 2, 32, 33, 26, 27 | motors, columns 1-8 | motors: col 1 = 23+22, col 2 = 4+2, cols 3-6 = 32, 33, 26, 27 |
| 21, 19, 18, 13 | limit switches (20-60: one per column; 120/160: shared by column pairs) | limit switches of cols 1 and 2 (two each) |
| 34, 35 | 35 = cash acceptor pulses (if cash) | limit switches cols 3-4 (34) and 5-6 (35); no internal pull-ups, the board needs resistors |
| 14 | cash acceptor enable | - |
| 39, 36 | cash button, reset button (sync; long press reconnect) | top (BELT) and bottom (PANTY) buttons |
| 5 | RFID reader (Serial1 RX) | same |
| 16, 17 | SIM800 modem (Serial2) | same |
| 25 | composite video (DAC) | same |

`MACHINE_SIZE` only changes which switch columns 2 and 3 read (20-60: their
own, 21/19/18; 120/160: shared in pairs, 1+2 = 21, 3+4 = 19, 5+6 = 18,
7+8 = 13). The legacy sketches in this repo wire some machines differently
(e.g. `DIva_CASH_keypad`: motors 23/4/2, switches 19/18/13), so a machine is
checked with one dispense per column after flashing (README). A shared
switch reads "at rest" only when both springs of the pair are at rest.

## Gotchas

- Machine ID = MQTT client ID = topic part. It must match the VMS dashboard.
- Two machines with the same ID knock each other off the broker.
- The motors can turn while the board is flashed or starts up, because the
  motor pins aren't driven yet. `setup()` drives them LOW first thing; before
  that (flashing, bootloader) only the hardware decides, so flash with the
  machine off, and on a bench with motors don't open the serial port in a
  way that resets the board (Arduino Serial Monitor does).
- Two-group stock in VMS must have columns 1-2 as `BELT` and 3-6 as `PANTY`,
  matching the wiring, or a PANTY order runs a BELT motor.
- `broker.h` holds the shared machine password (committed on purpose: every
  machine carries it in flash anyway). Changing it means reflashing every
  machine.
- The code uses ArduinoJson 6-style calls (`StaticJsonDocument`,
  `containsKey`) on ArduinoJson 7: deprecation warnings are expected.

## GPS and alarm tracker

`Diva_GPS_Alarms_Tracker/` is the firmware of the second ESP32 in a machine
(GPS receiver + MPU6050). It has nothing to do with vending: it only
publishes on `vms/<id>/tracker` (see the server contract), and the VMS keeps
it off the dispense path. Wi-Fi only.

```
Diva_GPS_Alarms_Tracker.ino   setup(), loop(): connection, alarms, GPS every 15 min, status line every 15 s
config.h, config_check.h      MACHINE_ID (the vending board's), WIFI_SSID/PASSWORD, MEASUREMENT_MODE
version.h                     FIRMWARE_VERSION (1.x); printed at boot as "1.0.0 TRK <build date>"
MQTT.h, SSL.h                 PubSubClient over SSLClient, as in All_in_One; keepConnected(), publishTracker()
broker.h, IoT_Root_CA.h,      identical copies of All_in_One's (tools/check-shared.sh, also run by
WifiClient.h, src/PubSubClient,   build-all.sh and CI): change All_in_One's copy, then copy it over
src/SSLClient
Payloads.h                    the two messages (host test: tests/host/tracker_payloads_test.cpp)
GpsTracker.*                  TinyGPSPlus on UART2 in its own task; a fix is fresh (<= 3 s), finite, not (0, 0)
AntiTheftDetector.*           MPU6050 at 100 Hz in its own task (priority 2): calibrate, detect, queue events
```

- **Login:** user `vms` and the shared password (broker.h), client ID
  `<id>-tracker`, so the two boards never knock each other off. The broker
  needs a rule letting `vms` publish to `vms/+/tracker` (repo iot-mqtt).
  No last will, status, subscriptions or ping: those are the vending board's.
- **QoS 0**, like everything the vending board publishes (PubSubClient
  can't publish QoS 1). `publishTracker()` runs `mqtt.loop()` after
  publishing, which makes SSLClient send the buffered data. Never call
  `sslClient->flush()` for this: it waits for data from the broker, which a
  QoS 0 publish never gets, times out after 30 s and breaks the connection.
- **GPS:** one message right after connecting (with or without a fix), the
  first fix as soon as there is one, then every 15 minutes. Nothing is
  queued while offline. The VMS ignores messages without a fix.
- **Alarms:** the detector queues up to 8 events; the loop sends at most one
  per minute and removes it only once sent. The VMS merges repeats into the
  machine's open alarm (`count`).
- **Recovery** (as in All_in_One, but the detector keeps running):
  no Wi-Fi at boot: retry every 10 s, no restart. Wi-Fi lost after MQTT was
  up, 4 failed MQTT connects, or a failed publish: restart. An unsent alarm
  is kept across a restart in RTC memory (not across a power cut). Restart
  after 42 days of uptime.
- **Detection:** baseline while still (500 samples within 20 s), suspicious =
  deviation over max(noise floor, 8 x calibration noise), alarm = 20 of the
  last 30 samples (0.3 s), then cooldown 5 s and a new baseline once still.
  The thresholds are untuned and **too sensitive for a machine in use**
  (door, refill, motor). Tune them from recordings: flash with
  `MEASUREMENT_MODE 1` (no alarms; every sample as a 13-column CSV line) and
  record labelled scenarios with `tools/sensor_lab.py`.
- **What the alarm detection must meet** (decided with the user; the design
  comes after recordings of quiet, door, dispense, refill, light hits and
  vandalism in a real machine):
  - An alarm must be rare and certain: a light accidental hit, the door,
    a refill or a dispense never raises one. No single-impact alarms.
  - No per-machine calibration or detection test: it must scale to every
    machine.
  - Machines stand on the floor, hang on a wall or are mounted, and the
    sensor's orientation and tilt differ between machines and can change:
    use orientation-independent features (deviation from the learned
    gravity vector, gyro magnitude, tilt change against the baseline).
  - The ESP does all the signal processing and sends only rare events;
    no sensor streaming, and the server's work per message stays trivial.
  - Possible later: a threshold as an institution setting in the VMS, and a
    door switch so an unlock card explains a door opening.
- **Mounting:** the sensor is screwed rigidly to the cabinet body or circuit
  box, not to the door (a hinged door doesn't pass vibration to the body)
  and not on foam or tape.
- **GPS antenna:** inside a steel cabinet the receiver sees 0-2 satellites;
  it needs an external antenna outside the metal or a spot with sky view.
- **Pins:** GPS TX -> GPIO 16 (RX2), GPS RX -> 17 (TX2); MPU6050 SDA 21,
  SCL 22, address 0x68.

## Offline two-product machine

`Diva_Cash_Offline_2_Product_120/` is a separate firmware, not an
`All_in_One` type: cash only, no network, so none of the server contract
applies. It does what `DIva_CASH_160_Weird(_15)` did, for the 120 cabinet,
built from `All_in_One`'s parts instead of the legacy sketch: the
memory-light display (`display_*` files and images are All_in_One's, checked
identical by `tools/check-shared.sh`), the vendored MultiButton, motors off
first thing in `setup()`, and the turn check with `Turn:` log lines.

```
Diva_Cash_Offline_2_Product_120.ino   setup(), loop(): restock and product buttons, waitForNote(), dispense()
config.h, config_check.h      PANTY_PER_COLUMN, BELT_PER_COLUMN: 15 or 20 (old HAS_* / MACHINE_ID settings refused)
Layout.h                      every pin: columns (motors + limit switches), products (columns, buttons), cash acceptor
Stock.h                       stock per product, saved in NVS (host test: tests/host/offline_stock_test.cpp)
Motors.h                      runColumn(): one motor or two together, turn check, Turn: lines
Cash.h                        note acceptor: a note counts at 25 of ~30 pulses
display.h                     the screens this machine uses (all existing images)
```

| Column | Product | Motors | Limit switches |
|---|---|---|---|
| 1, 2 | PANTY (top row), button 34, restock 36 | 23; 22 | 21 (shared by 1 and 2) |
| 3 | BELT (row 2), button 39, restock 5 | 4 + 2 together | 19, 18 |
| 4 | BELT (row 3) | 32 + 33 together | 13, 16 |

Cash acceptor 35 (pulses) and 14 (enable), as on every cash machine; video on
25. Pins 34, 35, 36 and 39 need the board's pull-up resistors. The wiring is
the hardware team's "GNB machine pin out and product style" document, the
same board conventions as `DIva_CASH_160_Weird_15` (restock 36/5, a limit
switch on 16, the single-spring product's button on 34). `Layout.h` refuses,
at build time, a column or button on a cash acceptor pin.

- **Buttons** (as on the earlier cash machines): a product button selects at
  once, on press (`isClick()`), however long it is held. A restock button
  acts only when held 3 s (`isLongClick()` with a 3 s long-press time,
  reported while still held, as `DIva_CASH_160` and the other cash sketches
  do; Weird used 1.75 s); a shorter press does nothing.
- **Flow:** product button -> sold out: "refill" 3 s; else the note acceptor
  is on for 60 s. Once a note's pulses start, only pulses are counted
  (`pulseIn` misses a pulse already under way); pulses that stop before 25
  give up after 5 s and log `Note not counted`. Then one piece.
- **Stock:** each product's columns are emptied in order. A piece is saved
  as taken before the motors run (a power cut mid-turn costs one piece of
  the count, never a paid sale from an empty column) and given back if the
  turn fails: "something went wrong", the note is kept, and the next sale
  tries the same column. Restock marks the product full. No saved count, or
  one saved with other `*_PER_COLUMN`, loads as **empty**, so a machine
  never sells from columns it only believes are full.
- **Decided with the user:** cash only (an earlier card + cash folder,
  `Diva_Cash_RFID_Offline_2_Product_120`, is in git history); one piece per
  10 Tk note, both products; 15 or 20 per column; restock held 3 s;
  existing images only.
- **Another layout** (a request for a different cabinet or product mix,
  e.g. a 160): a copy of this folder with its own `Layout.h`, `config.h` and
  folder name (e.g. `Diva_Cash_Offline_2_Product_160`), so production can't
  flash the wrong wiring; keep every other file identical (add the folder to
  `tools/check-shared.sh`). `Layout.h` is the only place that knows the
  wiring; this folder's is the 120 cabinet's.

## Open questions (hardware team)

- Motor timeout: when a limit switch doesn't trigger in 8-10 s the motor is
  stopped and the dispense is no longer confirmed (no charge). On MDEMO (a
  120) both timeouts seen were the shared switch: the other spring of the
  pair was off its rest position, so the input never read "at rest" and the
  motor ran about 3 turns. A shorter timeout (turns took 2.5-3.2 s there)
  would limit that, but needs turn times from other machines first (`Turn:`
  log lines).
- Cash: pulses per ten-taka note (the code dispenses at 25 pulses; one note
  on MDEMO counted only 23 and timed out without a pad). The cash counting
  code stays as it is unless the user decides otherwise.
- Two-group board: pull-up resistors on GPIO 34 and 35.
- Pull-down resistors on the motor driver inputs, so the motors stay off
  while the board is flashed or in its bootloader. Low priority: a power cut
  and power on never moves the motors; flashing or pressing EN with the
  machine on can.
- Which field machines are wired like a legacy sketch instead of the
  `All_in_One` pin table (shows as every dispense on a column failing).
