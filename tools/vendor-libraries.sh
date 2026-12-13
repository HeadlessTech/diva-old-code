#!/usr/bin/env bash
# Copies the firmwares' Arduino libraries into each sketch's src/ folder, so
# they build the same way in the Arduino IDE and with arduino-cli, with nothing
# to install except the ESP32 board package. Run it only to upgrade a library:
#
#   tools/vendor-libraries.sh [path-to-Arduino-libraries]   (default ~/Documents/Arduino/libraries)
#
# then build every configuration (tools/build-all.sh), test on a board, and
# commit both src/ folders together with their new src/VERSIONS.txt:
#
#   All_in_One/src               the vending firmware's libraries
#   Diva_GPS_Alarms_Tracker/src  the tracker's: the same PubSubClient and
#                                patched SSLClient, plus TinyGPSPlus
#   Diva_Cash_RFID_Offline_2_Product_120/src   the offline two-product machine's:
#                                All_in_One's MultiButton and patched Rdm6300
#
# One mechanical change is made to the copies: a library normally has its own
# folder on the compiler's include path, so it may include its files from
# anywhere as <ArduinoJson/...> or "inner.h". Inside a sketch's src/ folder it
# does not, so every include of a library's own file is rewritten to a path
# relative to the including file. Apart from that, only the patches below.
set -euo pipefail
cd "$(dirname "$0")/.."

LIBS="${1:-$HOME/Documents/Arduino/libraries}"
VENDING=All_in_One/src
VENDING_LIBS=(ArduinoJson MultiButton PubSubClient Rdm6300 SSLClient TinyGSM)
TRACKER=Diva_GPS_Alarms_Tracker/src
TRACKER_LIBS=(PubSubClient SSLClient TinyGPSPlus)
OFFLINE=Diva_Cash_RFID_Offline_2_Product_120/src
OFFLINE_LIBS=(MultiButton Rdm6300)  # copied from $VENDING, patches included

for name in "${VENDING_LIBS[@]}" "${TRACKER_LIBS[@]}"; do
  [ -f "$LIBS/$name/library.properties" ] || { echo "missing library: $LIBS/$name" >&2; exit 1; }
done

copy_libs() {  # destination, library names...
  local dest=$1 name src version url license
  shift
  rm -rf "${dest:?}"
  mkdir -p "$dest"
  echo "# Libraries copied by tools/vendor-libraries.sh. Do not edit by hand." > "$dest/VERSIONS.txt"
  for name in "$@"; do
    src="$LIBS/$name"
    version=$(grep -m1 '^version=' "$src/library.properties" | cut -d= -f2)
    url=$(grep -m1 '^url=' "$src/library.properties" | cut -d= -f2)
    mkdir -p "$dest/$name"
    cp -R "$src/src/." "$dest/$name/"
    # TinyGPSPlus has no license file; its license (LGPL 2.1) is in its headers
    license=$(find "$src" -maxdepth 1 -type f -iname 'licen[cs]e*' | sort | head -1)
    if [ -n "$license" ]; then cp "$license" "$dest/$name/"; fi
    rm -f "$dest/$name/CMakeLists.txt"
    echo "$name $version $url" >> "$dest/VERSIONS.txt"
  done
  make_includes_relative "$dest" "$@"
}

make_includes_relative() {  # destination, library names...
  python3 - "$@" <<'PY'
import os, re, sys
dest, names = sys.argv[1], sys.argv[2:]
inc = re.compile(r'^(\s*#\s*include\s*)([<"])([^>"]+)[>"](.*)$')
for name in names:
    root = os.path.join(dest, name)
    changed = 0
    for d, _, files in os.walk(root):
        for f in files:
            if not f.endswith((".c", ".cpp", ".h", ".hpp", ".tpp")):
                continue
            path = os.path.join(d, f)
            with open(path, errors="surrogateescape") as fh:
                lines = fh.readlines()
            out = []
            for line in lines:
                m = inc.match(line.rstrip("\n"))
                if m:
                    target = m.group(3)
                    beside = os.path.isfile(os.path.join(d, target))
                    at_root = os.path.isfile(os.path.join(root, target))
                    # An own file not reachable from here as written: quoted
                    # includes look beside the file, angle includes only on
                    # the include path, which won't contain the library.
                    if at_root and (m.group(2) == "<" or not beside):
                        rel = os.path.relpath(os.path.join(root, target), d)
                        line = '%s"%s"%s\n' % (m.group(1), rel, m.group(4))
                        changed += 1
                out.append(line)
            if out != lines:
                with open(path, "w", errors="surrogateescape") as fh:
                    fh.writelines(out)
    print("  %-13s %d includes made relative" % (name, changed))
PY
}

patch_sslclient() {  # the SSLClient folder
# Patch: seed SSLClient's TLS random generator from the ESP32 hardware RNG.
# SSLClient seeds BearSSL (whose only seed it is) with 16 analogRead()s of the
# pin given to its constructor. The firmware passed A5 = GPIO 33, which is the
# column-6 motor pin: every TLS connection switched that motor pin to an
# analog input, and the "random" bytes were readings of a pin held LOW.
python3 - "$1/SSLClient.cpp" <<'PY'
import re, sys
p = sys.argv[1]
s = open(p).read()
old = re.compile(r"[ \t]*for \(uint8_t i = 0; i < sizeof rng_seeds; i\+\+\)\s*\n"
                 r"\s*rng_seeds\[i\] = static_cast<uint8_t>\(analogRead\(m_analog_pin\)\);")
new = ("    // Diva patch (tools/vendor-libraries.sh): use the ESP32 hardware random\n"
       "    // number generator instead of analogRead(m_analog_pin), which reconfigured\n"
       "    // a motor pin and gave next to no entropy.\n"
       "    esp_fill_random(rng_seeds, sizeof rng_seeds);")
s, n = old.subn(lambda m: new, s)
assert n == 1, "SSLClient.cpp changed upstream: review the RNG patch"
inc = '#include "SSLClient.h"\n'
assert s.count(inc) == 1
s = s.replace(inc, inc + "#include <esp_random.h>  // Diva patch, see below\n")
open(p, "w").write(s)
print("  SSLClient     patched: TLS seeded from the ESP32 hardware RNG")
PY

# Patch: run the TLS engine full duplex, with separate receive and send
# buffers. With its 2 KB buffer SSLClient used one buffer for both directions,
# so sending while received data was still unread made it throw that data away
# ("Discarded unread data to favor a write operation") and could corrupt the
# record being received. MQTT acknowledges every QoS 1 message it receives, so
# a burst of queued messages (e.g. after a reconnect) lost messages or broke the
# connection, again on every reconnect. BearSSL's own full-duplex split
# (br_ssl_engine_set_buffer with bidi) overlaps the two buffers when the buffer
# is this small, so the split is made here: receive 1451 bytes (a 512-byte
# record + 325 overhead fits), send 597 (512 + 85). BearSSL then negotiates
# 512-byte records. Same 2 KB, no extra memory.
python3 - "$1/SSLClient.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
old = ("    // check if the buffer size is half or full duplex\n"
       "    constexpr auto duplex = sizeof m_iobuf <= BR_SSL_BUFSIZE_MONO ? 0 : 1;\n"
       "    br_ssl_engine_set_buffer(&m_sslctx.eng, m_iobuf, sizeof m_iobuf, duplex);\n")
new = ("    // Diva patch (tools/vendor-libraries.sh): full duplex, with separate\n"
       "    // receive and send buffers, so sending (e.g. an MQTT acknowledgement)\n"
       "    // never discards or overwrites received data that is still unread.\n"
       "    // br_ssl_engine_set_buffer(..., 1) would overlap them at this size.\n"
       "    constexpr size_t out_len = 512 + 85;  // 512-byte records + overhead\n"
       "    static_assert(sizeof m_iobuf >= out_len + 512 + 325, \"m_iobuf too small\");\n"
       "    br_ssl_engine_set_buffers_bidi(&m_sslctx.eng,\n"
       "        m_iobuf, sizeof m_iobuf - out_len,\n"
       "        m_iobuf + sizeof m_iobuf - out_len, out_len);\n")
assert s.count(old) == 1, "SSLClient.cpp changed upstream: review the duplex patch"
s = s.replace(old, new)
open(p, "w").write(s)
print("  SSLClient     patched: TLS engine full duplex, separate buffers")
PY

# Patch: don't flush the network client after sending a TLS record. On the
# ESP32, WiFiClient::flush() does not wait for sending: it marks all received
# data as read, i.e. throws it away. SSLClient called it after every record it
# sent, so TLS data the broker had already sent was lost whenever the machine
# sent something at that moment (an MQTT acknowledgement, its status, a
# subscribe). The next record then failed to decrypt ("invalid padding, or the
# record MAC is not correct") and the connection dropped; worst right after a
# reconnect, when the broker delivers the queued messages at once. WiFi writes
# go out at once and TinyGSM's flush() only waits for sending, so nothing needs
# the call. The flush() in stop() stays (discarding while closing is right).
python3 - "$1/SSLClient.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
old = ("            wlen = get_arduino_client().write(buf, len);\n"
       "            get_arduino_client().flush();\n")
new = ("            wlen = get_arduino_client().write(buf, len);\n"
       "            // Diva patch (tools/vendor-libraries.sh): no flush() here; on the\n"
       "            // ESP32 WiFiClient::flush() discards received data that is unread.\n")
assert s.count(old) == 1, "SSLClient.cpp changed upstream: review the flush patch"
s = s.replace(old, new)
open(p, "w").write(s)
print("  SSLClient     patched: no flush() after sending a record")
PY
}

echo "Copying into $VENDING:"
copy_libs "$VENDING" "${VENDING_LIBS[@]}"
patch_sslclient "$VENDING/SSLClient"

# Patch: accept a new card only when two card packets in a row carry it. The
# RDM6300 sends a packet about every 65 ms while a card is near, so this adds
# about 65 ms. A board test read card 12726437 once as 12726272 with a valid
# checksum; a single bad packet like that is now ignored. Packets of the card
# already being read are taken as before.
python3 - "$VENDING/Rdm6300" <<'PY'
import sys
d = sys.argv[1]
p = d + "/rdm6300.cpp"
s = open(p).read()
old = ("\t/* if a new tag appears- return it */\n"
       "\tif (tag_id) {\n"
       "\t\t_tag_id = tag_id;\n")
new = ("\t/* if a new tag appears- return it */\n"
       "\tif (tag_id) {\n"
       "\t\t/* Diva patch (tools/vendor-libraries.sh): a card other than the one\n"
       "\t\t * being read counts only once two packets in a row carry it, so a\n"
       "\t\t * rare bad packet that passes the checksum is ignored. */\n"
       "\t\tif (tag_id != _tag_id && tag_id != _candidate_tag_id) {\n"
       "\t\t\t_candidate_tag_id = tag_id;\n"
       "\t\t\treturn;\n"
       "\t\t}\n"
       "\t\t_candidate_tag_id = 0;\n"
       "\t\t_tag_id = tag_id;\n")
assert s.count(old) == 1, "rdm6300.cpp changed upstream: review the two-packet patch"
open(p, "w").write(s.replace(old, new))
p = d + "/rdm6300.h"
s = open(p).read()
old = "\t\tuint32_t _tag_id = 0;\n"
new = old + "\t\tuint32_t _candidate_tag_id = 0;  // Diva patch, see _update()\n"
assert s.count(old) == 1, "rdm6300.h changed upstream: review the two-packet patch"
open(p, "w").write(s.replace(old, new))
print("  Rdm6300       patched: a new card needs two packets in a row")
PY

echo "Copying into $TRACKER:"
copy_libs "$TRACKER" "${TRACKER_LIBS[@]}"
patch_sslclient "$TRACKER/SSLClient"

echo "Copying into $OFFLINE (All_in_One's copies):"
rm -rf "${OFFLINE:?}"
mkdir -p "$OFFLINE"
echo "# Libraries copied by tools/vendor-libraries.sh. Do not edit by hand." > "$OFFLINE/VERSIONS.txt"
for name in "${OFFLINE_LIBS[@]}"; do
  cp -R "$VENDING/$name" "$OFFLINE/"
  grep "^$name " "$VENDING/VERSIONS.txt" >> "$OFFLINE/VERSIONS.txt"
done

for dest in "$VENDING" "$TRACKER" "$OFFLINE"; do
  echo "Copied into $dest:"
  sed 1d "$dest/VERSIONS.txt"
done

# the two firmwares' shared files and libraries must stay identical
tools/check-shared.sh
