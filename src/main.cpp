// SPDX-License-Identifier: GPL-3.0-or-later
// ESP32-H2 SuperMini + SHT41 -> Zigbee router (repeater) with temperature/humidity
// and optional backup-battery level reporting.
//
// It runs as a Zigbee *router*, so it relays traffic for other devices and never
// sleeps. It's meant to live on wall power with a small LiPo as backup.
//
// Wiring:
//   SHT41 VIN -> 3V3
//   SHT41 GND -> GND
//   SHT41 SCL -> GPIO14 (yellow)
//   SHT41 SDA -> GPIO13 (green)
//   Status LED: onboard WS2812 on GPIO8 (this one is GRB-swapped, see led())
//   Battery: the board's own LiPo connector/charger; sense via LiPo+ -> 470k ->
//            GPIO4 -> 470k -> GND, 100nF GPIO4 -> GND
//
// LED: blue blink = searching/joining, green 2 s = joined, orange = BOOT held,
// red = factory reset. The rest of the time it's a Zigbee colour light
// (endpoint 11, XY colour only) that Home Assistant controls; it starts off
// after power-up.
//
// Toolchain: pinned to Arduino core 3.3.13 / Zigbee SDK 1.6.8 (see README).
//
// Battery: checked at boot. If GPIO4 reads a plausible LiPo voltage, a battery
// (Power Configuration) cluster is added and reported; otherwise the device says
// it's mains-only and no battery entity appears in Home Assistant.
//
// Pairing: power it up with your coordinator in permit-join mode.
// Factory reset (leave network): hold the BOOT button (GPIO9) for 3 s.

#ifndef ZIGBEE_MODE_ZCZR
#error "Zigbee router mode is not selected (build with -D ZIGBEE_MODE_ZCZR)"
#endif

#include <Arduino.h>
#include <Wire.h>
#include "Zigbee.h"
#include "zcl/esp_zigbee_zcl_power_config.h"

static constexpr uint8_t PIN_SCL = 14;
static constexpr uint8_t PIN_SDA = 13;
static constexpr uint8_t PIN_LED = 8;  // onboard WS2812, marked "8"
static constexpr uint8_t PIN_BOOT = BOOT_PIN;  // GPIO9 on ESP32-H2
// Battery sense: external 470k/470k divider from LiPo+ to GPIO4.
// (GPIO5 on this board reacts to the battery but drifts 0.2-0.55 V on a full cell,
// so it looks like the charger's current-sense pin, not a voltage divider.)
static constexpr uint8_t PIN_VBAT = 4;
#ifndef VBAT_DIVIDER_CAL
#define VBAT_DIVIDER_CAL 2.0f  // calibrate as multimeter VBAT / (reported V / 2)
#endif
static constexpr float VBAT_DIVIDER = VBAT_DIVIDER_CAL;
static constexpr float VBAT_PRESENT_MIN = 2.5f;  // below this: no battery wired

static constexpr uint8_t SHT4X_ADDR = 0x44;
static constexpr uint8_t SHT4X_MEASURE_HIGH = 0xFD;
static constexpr uint8_t SHT4X_SOFT_RESET = 0x94;

static constexpr uint8_t ENDPOINT = 10;
static constexpr uint8_t LIGHT_ENDPOINT = 11;
static constexpr uint32_t SAMPLE_INTERVAL_MS = 10000;
static constexpr uint32_t BATTERY_INTERVAL_MS = 300000;  // 5 min

// ZCL Basic.PowerSource: 0x01 mains (single phase), bit 7 = battery backup.
static constexpr uint8_t POWER_SOURCE_MAINS_WITH_BATTERY = 0x81;

static constexpr uint8_t POWER_SOURCE_MAINS = 0x01;

// The library's setPowerSource() only knows mains *or* battery. This device is
// mains-powered with an optional backup cell, which ZCL spells 0x81, and it still
// needs the Power Configuration cluster for the battery level. Call before
// Zigbee.addEndpoint().
class RouterTempSensor : public ZigbeeTempSensor {
public:
  using ZigbeeTempSensor::ZigbeeTempSensor;

  bool configurePower(bool battery, uint8_t percent, uint8_t decivolts) {
    uint8_t source = battery ? POWER_SOURCE_MAINS_WITH_BATTERY : POWER_SOURCE_MAINS;
    esp_zb_attribute_list_t *basic = esp_zb_cluster_list_get_cluster(_cluster_list, ESP_ZB_ZCL_CLUSTER_ID_BASIC, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    if (!basic || esp_zb_cluster_update_attr(basic, ESP_ZB_ZCL_ATTR_BASIC_POWER_SOURCE_ID, &source) != ESP_OK) return false;
    _power_source = (zb_power_source_t)source;
    if (!battery) return true;

    // The stack copies attribute values when they're added, so locals are fine.
    uint8_t pct = (percent > 100 ? 100 : percent) * 2;  // ZCL unit is 0.5 %
    esp_zb_attribute_list_t *pc = esp_zb_zcl_attr_list_create(ESP_ZB_ZCL_CLUSTER_ID_POWER_CONFIG);
    esp_err_t ret = esp_zb_power_config_cluster_add_attr(pc, ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID, &pct);
    if (ret == ESP_OK) ret = esp_zb_power_config_cluster_add_attr(pc, ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_VOLTAGE_ID, &decivolts);
    if (ret == ESP_OK) ret = esp_zb_cluster_list_add_power_config_cluster(_cluster_list, pc, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    return ret == ESP_OK;
  }
};

RouterTempSensor zbSensor(ENDPOINT);
// The library always adds colour-temperature attributes to the colour cluster,
// and ZHA offers a colour-temp mode whenever that attribute exists, whatever
// color_capabilities says. Rebuild the cluster without them.
class XyLight : public ZigbeeColorDimmableLight {
public:
  using ZigbeeColorDimmableLight::ZigbeeColorDimmableLight;
  bool dropColorTemp() {
    esp_zb_color_cluster_cfg_t cfg = {
      .current_x = ESP_ZB_ZCL_COLOR_CONTROL_CURRENT_X_DEF_VALUE,
      .current_y = ESP_ZB_ZCL_COLOR_CONTROL_CURRENT_Y_DEF_VALUE,
      .color_mode = ZIGBEE_COLOR_MODE_CURRENT_X_Y,
      .options = ESP_ZB_ZCL_COLOR_CONTROL_OPTIONS_DEFAULT_VALUE,
      .enhanced_color_mode = ZIGBEE_COLOR_MODE_CURRENT_X_Y,
      .color_capabilities = ZIGBEE_COLOR_CAPABILITY_X_Y,
    };
    esp_zb_attribute_list_t *cc = esp_zb_color_control_cluster_create(&cfg);
    uint8_t zero = 0;  // hue/sat: the library's setLight() writes them
    esp_zb_color_control_cluster_add_attr(cc, ESP_ZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_HUE_ID, &zero);
    esp_zb_color_control_cluster_add_attr(cc, ESP_ZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_SATURATION_ID, &zero);
    return esp_zb_cluster_list_update_color_control_cluster(_cluster_list, cc, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE) == ESP_OK;
  }
};
XyLight zbLight(LIGHT_ENDPOINT);
static bool hasBattery = false;

// ---------- SHT41 ----------

static uint8_t sht4xCrc(const uint8_t *data, size_t len) {
  uint8_t crc = 0xFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++) crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : (crc << 1);
  }
  return crc;
}

static bool sht4xRead(float &tempC, float &rh) {
  Wire.beginTransmission(SHT4X_ADDR);
  Wire.write(SHT4X_MEASURE_HIGH);
  if (Wire.endTransmission() != 0) return false;
  delay(10);  // high-precision measurement takes max 8.3 ms
  if (Wire.requestFrom(SHT4X_ADDR, (uint8_t)6) != 6) return false;
  uint8_t buf[6];
  for (int i = 0; i < 6; i++) buf[i] = Wire.read();
  if (sht4xCrc(buf, 2) != buf[2] || sht4xCrc(buf + 3, 2) != buf[5]) return false;
  uint16_t rawT = (buf[0] << 8) | buf[1];
  uint16_t rawH = (buf[3] << 8) | buf[4];
  tempC = -45.0f + 175.0f * rawT / 65535.0f;
  rh = constrain(-6.0f + 125.0f * rawH / 65535.0f, 0.0f, 100.0f);
  return true;
}

// ---------- Battery ----------

static float readBatteryVolts() {
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(PIN_VBAT);
  return (mv / 16.0f) / 1000.0f * VBAT_DIVIDER;
}

// Rough resting-voltage curve for a single LiPo cell.
static uint8_t lipoPercent(float v) {
  static const float curve[][2] = {
    {4.20f, 100}, {4.10f, 90}, {4.00f, 80}, {3.92f, 70}, {3.87f, 60}, {3.82f, 50},
    {3.79f, 40},  {3.77f, 30}, {3.74f, 20}, {3.68f, 10}, {3.60f, 5},  {3.30f, 0},
  };
  const size_t n = sizeof(curve) / sizeof(curve[0]);
  if (v >= curve[0][0]) return 100;
  if (v <= curve[n - 1][0]) return 0;
  for (size_t i = 1; i < n; i++) {
    if (v >= curve[i][0]) {
      float f = (v - curve[i][0]) / (curve[i - 1][0] - curve[i][0]);
      return (uint8_t)lroundf(curve[i][1] + f * (curve[i - 1][1] - curve[i][1]));
    }
  }
  return 0;
}

static void updateBattery(bool report) {
  float v = readBatteryVolts();
  uint8_t pct = lipoPercent(v);
  Serial.printf("Battery %.2f V (%u %%)\n", v, pct);
  zbSensor.setBatteryVoltage((uint8_t)lroundf(v * 10));
  zbSensor.setBatteryPercentage(pct);
  if (report) zbSensor.reportBatteryPercentage();
}

// ---------- Status LED ----------

// This board's LED takes red and green swapped relative to rgbLedWrite(),
// so swap them back here. Keep it dim: it's a wall-mounted sensor.
static void led(uint8_t r, uint8_t g, uint8_t b) { rgbLedWrite(PIN_LED, g, r, b); }
static void ledOff() { led(0, 0, 0); }

// Called from the join and main loops: blink blue while not on a network.
static void ledJoiningTick() {
  led(0, 0, (millis() / 400) % 2 ? 24 : 0);
}

// ---------- Home Assistant light ----------

// Zigbee callbacks run on the stack's task, so they only record what HA asked
// for; loop() paints it, which keeps the status colours from racing it.
static volatile uint8_t haR = 0, haG = 0, haB = 0;  // already scaled by level, 0 = off
static volatile bool haDirty = true;

static void onHaRgb(bool state, uint8_t r, uint8_t g, uint8_t b, uint8_t level) {
  uint16_t lv = state ? level : 0;
  haR = (uint8_t)(r * lv / 255);
  haG = (uint8_t)(g * lv / 255);
  haB = (uint8_t)(b * lv / 255);
  haDirty = true;
}

static void ledShowHa() {
  haDirty = false;
  led(haR, haG, haB);
}

// ---------- Factory reset ----------

static void checkFactoryReset() {
  if (digitalRead(PIN_BOOT) != LOW) return;
  uint32_t start = millis();
  led(32, 12, 0);  // orange: BOOT held
  while (digitalRead(PIN_BOOT) == LOW) {
    delay(50);
    if (millis() - start > 3000) {
      Serial.println("Factory resetting Zigbee...");
      led(48, 0, 0);
      Zigbee.factoryReset();
    }
  }
  ledShowHa();
}

// ---------- Arduino ----------

static void sampleSht() {
  float t, h;
  if (sht4xRead(t, h)) {
    Serial.printf("T=%.2f C  RH=%.1f %%\n", t, h);
    zbSensor.setTemperature(t);
    zbSensor.setHumidity(h);
  } else {
    Serial.println("SHT41 read failed");
  }
}

void setup() {
  Serial.begin(115200);
  // Give a USB serial monitor a moment to attach so the boot log isn't lost.
  while (!Serial && millis() < 3000) delay(10);

  delay(5);  // SHT4x power-up time is ~1 ms

  pinMode(PIN_BOOT, INPUT_PULLUP);
  pinMode(PIN_VBAT, INPUT);
  ledOff();

  Wire.begin(PIN_SDA, PIN_SCL, 100000);
  Wire.beginTransmission(SHT4X_ADDR);
  Wire.write(SHT4X_SOFT_RESET);
  Wire.endTransmission();
  delay(2);

#ifdef ADC_SCAN  // diagnostic: what does each ADC pin see, floating vs pulled down?
  for (uint8_t pin = 1; pin <= 5; pin++) {
    pinMode(pin, INPUT);
    delay(5);
    uint32_t a = analogReadMilliVolts(pin);
    pinMode(pin, INPUT_PULLDOWN);
    delay(5);
    uint32_t b = analogReadMilliVolts(pin);
    pinMode(pin, INPUT);
    Serial.printf("ADC GPIO%u: %lu mV, with pull-down %lu mV\n", pin, (unsigned long)a, (unsigned long)b);
  }
#endif

  // Detect the divider: with the internal pull-down on, an unconnected pin reads
  // ~0 V, while the 470k divider still lifts it well above PRESENCE_MV.
  static constexpr uint32_t PRESENCE_MV = 150;
  pinMode(PIN_VBAT, INPUT_PULLDOWN);
  delay(5);
  uint32_t probe = 0;
  for (int i = 0; i < 8; i++) probe += analogReadMilliVolts(PIN_VBAT);
  probe /= 8;
  pinMode(PIN_VBAT, INPUT);
  delay(5);
  float vbat = readBatteryVolts();
  hasBattery = probe >= PRESENCE_MV && vbat >= VBAT_PRESENT_MIN;
#ifdef FORCE_BATTERY_TEST  // bench test of the battery code path without a battery
  hasBattery = true;
#endif
  Serial.printf("Battery sense: probe %lu mV, %.2f V -> %s\n", (unsigned long)probe, vbat, hasBattery ? "battery present" : "no battery");

  zbSensor.setManufacturerAndModel("DIY", "H2-SHT41-Router");
  zbSensor.setMinMaxValue(-40, 125);
  zbSensor.setTolerance(0.2);
  zbSensor.addHumiditySensor(0, 100, 1.8);
  if (!zbSensor.configurePower(hasBattery, lipoPercent(vbat), (uint8_t)lroundf(vbat * 10))) {
    Serial.println("Power source / battery cluster setup failed");
    hasBattery = false;
  }
  Zigbee.addEndpoint(&zbSensor);

  zbLight.setManufacturerAndModel("DIY", "H2-SHT41-Router");
  // XY colour only: it covers every colour, whites included. (Colour
  // temperature wedged command replies on Zigbee SDK 2.x; it hasn't been
  // retested on 1.x, so it stays off.)
  if (!zbLight.dropColorTemp()) Serial.println("Colour cluster rebuild failed");
  zbLight.setLightColorCapabilities(ZIGBEE_COLOR_CAPABILITY_X_Y);
  zbLight.onLightChangeRgb(onHaRgb);
  Zigbee.addEndpoint(&zbLight);

  Serial.println("Starting Zigbee...");
  if (!Zigbee.begin(ZIGBEE_ROUTER)) {
    Serial.println("Zigbee failed to start, rebooting");
    delay(1000);
    ESP.restart();
  }
  // The attributes start at 0 (32 F / 0 %), and ZHA reads them while it
  // interviews a newly joined device. Fill them in before that can happen.
  sampleSht();
  Serial.print("Joining network");
  while (!Zigbee.connected()) {
    checkFactoryReset();
    ledJoiningTick();
    Serial.print(".");
    delay(200);
  }
  Serial.println(" joined.");
  led(0, 32, 0);  // green for 2 s, then loop() hands the LED to HA

  // Report at least every 5 min, at most every 10 s, or on a 0.1 C / 1 %RH change.
  zbSensor.setReporting(10, 300, 0.1);
  zbSensor.setHumidityReporting(10, 300, 1);
}

void loop() {
  static uint32_t lastSample = 0;
  static uint32_t lastBattery = 0;
  static bool first = true;
  static uint32_t joinedAt = millis();
  static bool greenOn = true;
  static bool wasConnected = true;

  checkFactoryReset();

  bool connected = Zigbee.connected();
  if (!connected) {
    ledJoiningTick();
  } else if (!wasConnected) {
    ledShowHa();  // rejoined after a dropout
  } else if (greenOn) {
    if (millis() - joinedAt >= 2000) {
      greenOn = false;
      ledShowHa();
    }
  } else if (haDirty) {
    ledShowHa();
  }
  wasConnected = connected;

#ifdef ADC_SCAN
  static uint32_t lastScan = 0;
  if (millis() - lastScan >= 1000) {
    lastScan = millis();
    Serial.printf("GPIO5 %lu mV\n", (unsigned long)analogReadMilliVolts(5));
  }
#endif

  if (first || millis() - lastSample >= SAMPLE_INTERVAL_MS) {
    lastSample = millis();
    sampleSht();
  }

  if (hasBattery && (first || millis() - lastBattery >= BATTERY_INTERVAL_MS)) {
    lastBattery = millis();
    updateBattery(Zigbee.connected());
  }

  first = false;
  delay(50);
}
