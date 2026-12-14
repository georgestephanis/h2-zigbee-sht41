---
title: Firmware
lede: Building, flashing, upgrading and the build-time test switches.
---

## Build

The build needs PlatformIO Core 6.2+, because the pioarduino platform refuses older Cores. If another tool pins an older PlatformIO, give this project its own venv:

```bash
python3 -m venv .venv && .venv/bin/pip install "platformio>=6.2"
.venv/bin/pio run                 # build
.venv/bin/pio run -t upload       # build and flash
.venv/bin/pio device monitor      # serial log, 115200 baud
```

`platformio.ini` pins pioarduino **55.03.313**. Don't move it to the floating `stable` URL; [Toolchain notes](toolchain.md) explains why.

## Flash a built image

`./flash.sh` writes `.pio/build/*/firmware.factory.bin` with esptool, without PlatformIO, then opens the serial log. It keeps the Zigbee pairing.

```bash
./flash.sh            # keep pairing
./flash.sh --erase    # wipe the whole chip first; the device must re-pair
```

A healthy boot log looks like this:

```
Battery sense: probe 34 mV, 0.19 V -> no battery
Starting Zigbee...
Joining network.... joined.
T=22.75 C  RH=48.9 %
```

## Upgrading a board that ran a core 4.x build

Core 3.3 uses a different partition layout (a `zb_storage` partition at 0x3EA000, where the 4.x layout had spiffs) and stores the network differently. The first flash therefore needs a full erase, and the device has to re-pair:

1. In Home Assistant, remove the device from ZHA so that ZHA interviews it again.
2. Build and flash with an erase:

   ```bash
   .venv/bin/pio run
   ./flash.sh --erase
   ```

3. Put ZHA in permit-join. The LED blinks blue until the device joins, then shows green for 2 s. The serial log prints `joined.` and then a reading every 10 s.
4. Check the entity IDs. ZHA usually keeps the old device and entity names, but rename them if it picked new ones.

Later flashes don't need `--erase`.

## Test switches

Add these to `build_flags` in `platformio.ini`:

| Flag | Effect |
|---|---|
| `-D FORCE_BATTERY_TEST` | Run the battery code path without a battery |
| `-D ADC_SCAN` | Log GPIO1–5 at boot and GPIO5 every second |
| `-D VBAT_DIVIDER_CAL=2.03` | Calibrate the divider (multimeter voltage ÷ reading on GPIO4) |

## Code map

Everything is in `src/main.cpp`:

- `RouterTempSensor` (endpoint 10) is a `ZigbeeTempSensor` with humidity and a power-configuration cluster that reports mains or battery.
- `XyLight` (endpoint 11) is a `ZigbeeColorDimmableLight` whose colour cluster is rebuilt without the colour-temperature attributes the library always adds. Without this, ZHA offers a colour-temperature control that the light ignores.
- The SHT41 is read directly over I²C, with a CRC check, every 10 s.
- `checkFactoryReset()` watches BOOT (GPIO9). Holding it for 3 s leaves the network.
