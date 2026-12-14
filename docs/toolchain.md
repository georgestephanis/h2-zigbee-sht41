---
title: Toolchain notes
lede: Why the firmware is pinned to Arduino core 3.3, and what to test before moving off it.
---

## The pin

`platformio.ini` pins pioarduino **55.03.313**:

| Component | Version |
|---|---|
| Arduino core | 3.3.13 |
| ESP-IDF | 5.5.6 |
| esp-zigbee-lib (Espressif Zigbee SDK) | 1.6.8 |

Don't move it to pioarduino's floating `stable` URL.

## Why not core 4.x

`stable` moved to Arduino core 4.0.0 in November 2026. That brings Zigbee SDK 2.1.0, a rewrite of the stack. Built against it, this device had three problems:

- It joined and paired fine, and commands from Home Assistant reached it. A short while after each boot, though, most of its replies and attribute reports stopped reaching the coordinator. ZHA showed "device did not respond" and stale readings.
- It left every colour command unanswered. The stack raises a `COLOR_MODE_CHANGE` callback that the Arduino Zigbee library has no case for.
- It stopped answering at all after a MoveToColorTemperature command, until it was rebooted.

Transmit power (already 20 dBm), the network address and the NWK frame counter (which survives reboots correctly) were all checked and ruled out.

## Before trying 4.x again

Wait until its Zigbee library has matured. Then reflash with an erase and re-pair. Re-test the light (colour changes and off, both straight after boot and 30 minutes later) and leave it reporting for a few hours before trusting it.

## The colour-temperature attribute

The Arduino Zigbee library adds `color_temperature` and its physical min/max to every colour light, whatever `color_capabilities` says. ZHA offers a colour-temperature mode whenever that attribute exists, so `XyLight::dropColorTemp()` rebuilds the colour cluster without it. Home Assistant then lists `supported_color_modes: ["xy"]` only.
