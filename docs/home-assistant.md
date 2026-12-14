---
title: Home Assistant
lede: Pairing with ZHA, what the entities are, driving the light, and what to check when something goes quiet.
---

## Pairing

1. In ZHA, choose **Add device** (permit-join).
2. Power or reset the board. The LED blinks blue while joining and shows green for 2 s once joined.
3. Name the device after its room. ZHA then names the entities, for example `sensor.bedroom_temperature`.

To leave the network and pair again, hold BOOT for 3 s: the LED turns orange, then red.

## Entities

One ZHA device, "DIY H2-SHT41-Router", provides:

| Entity | Notes |
|---|---|
| `sensor.<room>_temperature` | Reported at most every 10 s and at least every 5 min, or sooner on a 0.1 °C change |
| `sensor.<room>_humidity` | Same timing, or sooner on a 1 %RH change |
| `light.<device>` | The onboard LED: XY colour and brightness, no colour temperature |
| `button.<device>_identify` | ZHA's standard identify button |
| Battery sensor | Only when the [battery divider](hardware.md#battery-optional) is fitted |
| RSSI / LQI sensors | Disabled by default; enable them to watch link quality |

## Using the light

The light is meant as an indicator: a dim colour on the wall for things like "window open" or "laundry done". It starts off after every power-up.

```yaml
action: light.turn_on
target:
  entity_id: light.bedroom_climate_sensor
data:
  rgb_color: [255, 0, 0]
  brightness: 40
```

Because the light only works in XY colour, Home Assistant converts RGB to XY and back. A requested `[0, 0, 255]` therefore reads back as about `[11, 0, 255]`. That's expected, not a fault.

## Troubleshooting

| Symptom | Check |
|---|---|
| "Device did not respond", or readings stop a while after boot | The firmware was built on Arduino core 4.x. Rebuild on the pinned 3.3 toolchain and follow the [upgrade steps](firmware.md#upgrading-a-board-that-ran-a-core-4x-build). |
| The light shows a colour-temperature control | ZHA cached an older interview. Remove the device from ZHA and pair it again. |
| Readings a few °C high | The SHT41 is too close to the board. See [Hardware](hardware.md). |
| Weak LQI right after re-pairing | It rejoined somewhere else, such as next to your computer, and kept that route. Give it some time on the wall, or reset it there. |
| No battery entity | GPIO4 read under 2.5 V at boot. Check the divider and the battery. |
