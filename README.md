# h2-zigbee-sht41

ESP32-H2 SuperMini + SHT41 as a **Zigbee router** (repeater) that also reports
temperature, humidity and, when one is wired, the level of a backup LiPo.

It's built to run on wall power. Routers can't sleep, so the backup battery only
covers outages; expect hours rather than days from a small cell.

## Wiring

| SHT41 | SuperMini |
|-------|-----------|
| VIN   | 3V3       |
| GND   | GND       |
| SCL   | GPIO14    |
| SDA   | GPIO13    |

## Status LED / light

The onboard RGB LED (a WS2812 on GPIO8, marked "8") shows status: blue blink
while searching for or joining a network, green for 2 s once joined, orange
while BOOT is held and red when the factory reset fires.

The rest of the time it's a Zigbee colour light (endpoint 11) that Home
Assistant shows as a light entity on the same device, so automations can set
its colour and brightness. It offers XY colour only (no colour temperature; see
Toolchain) and starts off after every power-up. This board's LED takes red and
green swapped; `led()` in `src/main.cpp` swaps them back.

The board has its own LiPo connector and charger ("BATT" LED). It has no usable
battery-voltage sense, though: GPIO5 reacts to the battery but drifts between
0.2 and 0.55 V on a full cell, so it looks like the charger's current-sense pin.
To report battery level, add this divider:

```
LiPo+ ──470k──┬──470k── GND
              │
            GPIO4 ──100nF── GND
```

The divider draws about 4 µA. Without it (GPIO4 reads under 2.5 V at boot) the
device announces itself as mains-only and no battery entity appears.

## Toolchain (pinned)

`platformio.ini` pins pioarduino **55.03.313**: Arduino core 3.3.13, ESP-IDF
5.5.6 and Espressif's Zigbee SDK (esp-zigbee-lib) **1.6.8**. Don't move it to
pioarduino's floating `stable` URL.

`stable` moved to Arduino core 4.0.0 in November 2026, which brings Zigbee SDK
2.1.0, a rewrite of the stack. Built against it, this device:

- joined and paired fine, and commands from Home Assistant reached it, but its
  replies and attribute reports mostly stopped reaching the coordinator a short
  while after each boot ("device did not respond" in ZHA, stale readings);
- left every colour command unanswered, because the stack raises a
  `COLOR_MODE_CHANGE` callback that the Arduino Zigbee library has no case for;
- stopped answering at all after a MoveToColorTemperature command, until a
  reboot.

Transmit power (already 20 dBm), the network address and the NWK frame counter
(which survives reboots correctly) were all checked and ruled out. Try 4.x again
only once its Zigbee library has matured, and re-test the light and reporting
for a few hours before trusting it.

## Build / flash

Needs PlatformIO Core 6.2+ (the pioarduino platform refuses older Cores). If
another tool pins an older PlatformIO, give this its own venv:

```bash
python3 -m venv .venv && .venv/bin/pip install "platformio>=6.2"
.venv/bin/pio run -t upload
.venv/bin/pio device monitor
```

`./flash.sh` writes an already-built image (`.pio/build/*/firmware.factory.bin`)
with esptool, without PlatformIO, then opens the serial log. It keeps the Zigbee
pairing. `./flash.sh --erase` wipes the whole chip first.

### Upgrading a board that ran a core 4.x build

Core 3.3 uses a different partition layout (a `zb_storage` partition at
0x3EA000, where the 4.x layout had spiffs) and stores the network differently,
so the first flash needs a full erase and the device re-pairs:

1. In Home Assistant, remove the device from ZHA, so ZHA interviews it again
   and drops the colour-temperature control it cached from the 4.x build.
2. Build and flash with an erase:

   ```bash
   .venv/bin/pio run
   ./flash.sh --erase
   ```

3. Put ZHA in permit-join. The LED blinks blue until the device joins, then
   shows green for 2 s. The serial log prints `joined.` and then a reading every
   10 s.
4. Rename the entities back if ZHA picked new IDs.

Later flashes don't need `--erase`.

Test switches (add to `build_flags`):

- `-D FORCE_BATTERY_TEST`: run the battery code path without a battery.
- `-D ADC_SCAN`: log GPIO1–5 at boot and GPIO5 every second.
- `-D VBAT_DIVIDER_CAL=2.03`: calibrate the divider (multimeter V ÷ reading on GPIO4).

## Hardware notes

- A router's radio never sleeps and warms the board, so an SHT41 mounted right
  on it reads a few °C warm. Keep it a few cm away on wires (this build uses a
  3D-printed mount for that).
- The power and BATT LEDs can come off; on a wall-powered unit with no battery
  they're only light pollution. The firmware never drives them.

## Use

- Pair: put ZHA in permit-join, then power or reset the board.
- Leave network / re-pair: hold BOOT for 3 s.
- Temperature/humidity: at most every 10 s, at least every 5 min, or on a
  0.1 °C / 1 %RH change. Battery: every 5 min.
