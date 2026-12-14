#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Flash the ESP32-H2 SuperMini with the Zigbee SHT41 router firmware, then open the serial log.
#   ./flash.sh          write the built image, keeping the Zigbee pairing
#   ./flash.sh --erase  erase the whole chip first (needed when the partition
#                       layout or Zigbee SDK changes; the device must re-pair)
set -e
cd "$(dirname "$0")"
PY=python3
[ -x "$HOME/.platformio/penv/bin/python" ] && PY="$HOME/.platformio/penv/bin/python"
$PY -m esptool version >/dev/null 2>&1 || $PY -m pip install -q esptool pyserial
IMG=$(ls .pio/build/*/firmware.factory.bin 2>/dev/null | head -1)
[ -z "$IMG" ] && { echo "No built image - run: pio run"; exit 1; }
PORT=$(ls /dev/cu.usbmodem* 2>/dev/null | head -1)
[ -z "$PORT" ] && { echo "No /dev/cu.usbmodem* port found - is the board plugged in?"; exit 1; }
if [ "$1" = "--erase" ]; then
  echo "Erasing the whole chip via $PORT ..."
  $PY -m esptool --chip esp32h2 --port "$PORT" erase-flash
fi
echo "Flashing via $PORT ..."
$PY -m esptool --chip esp32h2 --port "$PORT" --baud 460800 write-flash 0x0 "$IMG"
echo "Done. Showing serial output (Ctrl-] to quit)..."
sleep 2
$PY -m serial.tools.miniterm "$PORT" 115200
