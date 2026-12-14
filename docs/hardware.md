---
title: Hardware
lede: Parts, wiring, the optional battery sense divider and mounting notes.
---

## Parts

- ESP32-H2 SuperMini
- Sensirion SHT41 breakout
- USB-C wall power supply
- Optional: a small single-cell LiPo for the board's battery connector, plus two 470 kΩ resistors and a 100 nF capacitor for battery sense

## SHT41 wiring

| SHT41 | SuperMini |
|-------|-----------|
| VIN   | 3V3       |
| GND   | GND       |
| SCL   | GPIO14    |
| SDA   | GPIO13    |

> A router's radio never sleeps and warms the board, so an SHT41 mounted right on it reads a few °C warm. Mount it a few centimetres away on wires. This build uses a 3D-printed mount.

## Status LED

The onboard RGB LED (a WS2812 on GPIO8, marked "8") shows status:

| Colour | Meaning |
|---|---|
| Blue blink | Searching for or joining a network |
| Green for 2 s | Joined |
| Orange | BOOT held |
| Red | Factory reset fired (BOOT held for 3 s) |

The rest of the time Home Assistant controls the LED as a light. It starts off after every power-up. This board's LED takes red and green swapped; `led()` in `src/main.cpp` swaps them back.

## Battery (optional)

The board has its own LiPo connector and charger ("BATT" LED) but no usable battery-voltage sense. GPIO5 reacts to the battery, but it drifts between 0.2 and 0.55 V on a full cell, so it looks like the charger's current-sense pin. To report battery level, add this divider:

```
LiPo+ ──470k──┬──470k── GND
              │
            GPIO4 ──100nF── GND
```

The divider draws about 4 µA. If GPIO4 reads under 2.5 V at boot (no divider, or no battery), the device announces itself as mains-only and no battery entity appears.

A router can't sleep, so the battery only covers outages. Expect hours rather than days from a small cell.

## Tidying up

The power and BATT LEDs can come off. On a wall-powered unit with no battery they're only light pollution. The firmware never drives them.
