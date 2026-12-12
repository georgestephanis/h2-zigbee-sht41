# h2-zigbee-sht41

ESP32-H2 SuperMini + SHT41 as a **Zigbee router** (repeater) that also reports
temperature, humidity and, when one is wired, the level of a backup LiPo.

It's built to run on wall power. Routers can't sleep, so the backup battery only
covers outages; expect hours rather than days from a small cell.

## Wiring

| SHT41 | SuperMini |
|-------|-----------|
| VIN   | 3V3       |
| GND   | GND (or GPIO14: the firmware still drives it LOW as a "soft ground") |
| SCL   | GPIO13    |
| SDA   | GPIO12    |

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

## Build / flash

Needs PlatformIO Core 6.2+ (the pioarduino platform refuses older Cores). If
another tool pins an older PlatformIO, give this its own venv:

```bash
python3 -m venv .venv && .venv/bin/pip install "platformio>=6.2"
.venv/bin/pio run -t upload
.venv/bin/pio device monitor
```

`./flash.sh` writes an already-built image (`.pio/build/*/firmware.factory.bin`)
with esptool, without PlatformIO, then opens the serial log.

Test switches (add to `build_flags`):

- `-D FORCE_BATTERY_TEST`: run the battery code path without a battery.
- `-D ADC_SCAN`: log GPIO1–5 at boot and GPIO5 every second.
- `-D VBAT_DIVIDER_CAL=2.03`: calibrate the divider (multimeter V ÷ reading on GPIO4).

## Hardware notes

- The SHT41 sits right on the board, and a router's radio never sleeps, so it
  reads a few °C warm. Mount it a few cm away on wires for room temperature.
- Remove the power LED if you like; the BATT LED is the charger's status light.

## Use

- Pair: put ZHA in permit-join, then power or reset the board.
- Leave network / re-pair: hold BOOT for 3 s.
- Temperature/humidity: at most every 10 s, at least every 5 min, or on a
  0.1 °C / 1 %RH change. Battery: every 5 min.
