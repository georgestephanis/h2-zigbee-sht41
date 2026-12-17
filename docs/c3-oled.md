---
title: C3 OLED variant
lede: The same SHT41 on an ESP32-C3 with a tiny built-in screen, over Wi-Fi instead of Zigbee.
---

The ESP32-C3 has no 802.15.4 radio, so it can't join Zigbee. This variant is
an [ESPHome](https://esphome.io) config instead of Arduino code:
[`esphome/c3-oled.yaml`](../esphome/c3-oled.yaml). It joins Wi-Fi and talks
to Home Assistant over the ESPHome API.

## Hardware

- ABrobot ESP32-C3 with the 0.42″ OLED (SSD1306, 72×40). Out of the box it
  says "ABrobot".
- Sensirion SHT41 breakout

The OLED is wired on the board to I²C **SDA GPIO5 / SCL GPIO6** (0x3C).
Connect the SHT41 (0x44) to the same two pins, plus 3V3 and GND. The board
already has pull-ups on 5/6. If the bus gives errors, remove the ones on the
SHT41 breakout. GPIO8 is the blue LED (active low) and GPIO9 is BOOT, so
don't use either for the sensor.

Solder the sensor with the board unpowered. ESPHome checks for the SHT41 once
at boot and doesn't try again. If it was missing, restart the board.

Board reference: [ESP32-C3 0.42" OLED](https://emalliab.wordpress.com/2025/02/12/esp32-c3-0-42-oled/)
(pinout, schematic notes and quirks).

The screen shows the temperature in °F, with relative humidity below it. It
shows `--` until the SHT41 answers.

## Heat

The board warms up, and a warm board reads high. To keep it cool, it runs at
80 MHz, keeps Wi-Fi in light power-save at 8.5 dB, reads the sensor every
3 minutes and redraws the screen only when a new reading arrives. Put the SHT41 on a few
centimetres of wire, away from the board, rather than right against it.

## Build and flash

Put a `secrets.yaml` next to the config. It's gitignored, so never commit it.
It needs these keys: `iot_wifi_ssid`, `iot_wifi_password`, `c3_oled_api_key`
(32 random bytes, base64), `c3_oled_ota_password` and `c3_oled_ap_password`.

```bash
esphome run esphome/c3-oled.yaml
```

The first flash goes over USB. After that, `esphome run` can update the board
over Wi-Fi. If the board can't join Wi-Fi, it starts a "C3 Climate Setup"
hotspot with a captive portal.

## Home Assistant

Home Assistant discovers `c3-oled-climate` under **Settings → Devices &
services**. Add it with the `c3_oled_api_key`. It provides Temperature,
Humidity and a Wi-Fi signal diagnostic.
