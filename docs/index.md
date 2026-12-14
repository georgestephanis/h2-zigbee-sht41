---
title: H2 Zigbee climate sensor
lede: An ESP32-H2 SuperMini and an SHT41 make a wall-powered Zigbee router. It extends your mesh and reports temperature, humidity and, optionally, a backup battery. Its onboard LED doubles as a colour light that Home Assistant controls.
---

## What it does

- **Zigbee router (repeater).** It's always on and strengthens the mesh for battery devices nearby.
- **Temperature and humidity** from a remote SHT41, reported at most every 10 s and at least every 5 min, or sooner on a 0.1 °C or 1 %RH change.
- **RGB light.** Home Assistant sees the onboard WS2812 as a light entity (XY colour plus brightness), so automations can use it as an indicator.
- **Backup battery (optional).** With a LiPo and a two-resistor divider, it reports the battery's voltage and percentage. Without them it announces itself as mains-only.

<div class="cards">
  <a href="hardware.html"><strong>Hardware</strong><span>Parts, wiring, the battery divider, mounting.</span></a>
  <a href="firmware.html"><strong>Firmware</strong><span>Build, flash, upgrade and test switches.</span></a>
  <a href="home-assistant.html"><strong>Home Assistant</strong><span>Pairing, entities, the light, troubleshooting.</span></a>
  <a href="toolchain.html"><strong>Toolchain notes</strong><span>Why the Arduino core is pinned to 3.3.</span></a>
</div>

## Quick start

1. Wire the SHT41 to **GPIO14 (SCL)** and **GPIO13 (SDA)**, with power from 3V3 and GND. See [Hardware](hardware.md).
2. Build and flash:

   ```bash
   python3 -m venv .venv && .venv/bin/pip install "platformio>=6.2"
   .venv/bin/pio run -t upload
   ```

3. Put ZHA in permit-join and power the board. The LED blinks blue while joining and shows green for 2 s once joined.
4. Rename the device and entities in Home Assistant to suit the room. See [Home Assistant](home-assistant.md).

## At a glance

| | |
|---|---|
| Board | ESP32-H2 SuperMini |
| Sensor | Sensirion SHT41 (I²C, 0x44) |
| Zigbee role | Router |
| Endpoints | 10: temperature, humidity, power · 11: colour dimmable light |
| Toolchain | pioarduino 55.03.313 (Arduino core 3.3.13, esp-zigbee-lib 1.6.8) |
| Leave network | Hold BOOT for 3 s |
