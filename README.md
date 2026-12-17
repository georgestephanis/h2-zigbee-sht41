# h2-zigbee-sht41

ESP32-H2 SuperMini + SHT41 as a **Zigbee router** (repeater) that also reports
temperature, humidity and, when one is wired, the level of a backup LiPo. Its
onboard RGB LED is a colour light that Home Assistant controls.

**Documentation: <https://georgestephanis.github.io/h2-zigbee-sht41/>**
(source in [`docs/`](docs/)).

## Quick start

| SHT41 | SuperMini |
|-------|-----------|
| VIN   | 3V3       |
| GND   | GND       |
| SCL   | GPIO14    |
| SDA   | GPIO13    |

```bash
python3 -m venv .venv && .venv/bin/pip install "platformio>=6.2"
.venv/bin/pio run -t upload
```

Put ZHA in permit-join and power the board. The LED blinks blue while it
joins and shows green for 2 s once it has. Hold BOOT for 3 s to leave the
network.

`platformio.ini` pins pioarduino **55.03.313** (Arduino core 3.3.13,
esp-zigbee-lib 1.6.8). Don't move it to core 4.x yet; see
[Toolchain notes](docs/toolchain.md). Boards that ran a 4.x build need a
one-time [erase and re-pair](docs/firmware.md#upgrading-a-board-that-ran-a-core-4x-build).

## More

- [Hardware](docs/hardware.md): wiring, status LED, battery divider, mounting
- [Firmware](docs/firmware.md): build, `flash.sh`, upgrading, test switches
- [Home Assistant](docs/home-assistant.md): pairing, entities, the light, troubleshooting
- [C3 OLED variant](docs/c3-oled.md): ESP32-C3 + 0.42″ OLED over Wi-Fi (ESPHome)
- [Toolchain notes](docs/toolchain.md): why core 3.3 is pinned

## License

[GPL-3.0-or-later](LICENSE): firmware, scripts and documentation.
