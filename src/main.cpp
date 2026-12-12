// ESP32-H2 SuperMini + SHT41 -> Zigbee router (repeater) with temperature/humidity
// and optional backup-battery level reporting.
//
// It runs as a Zigbee *router*, so it relays traffic for other devices and never
// sleeps. It's meant to live on wall power with a small LiPo as backup.
//
// Wiring:
//   SHT41 VIN -> 3V3
//   SHT41 GND -> GND (GPIO14 is still driven LOW, so the old "soft ground"
//                wiring to GPIO14 keeps working too)
//   SHT41 SCL -> GPIO13
//   SHT41 SDA -> GPIO12
//   Battery: the board's own LiPo connector/charger; sense via LiPo+ -> 470k ->
//            GPIO4 -> 470k -> GND, 100nF GPIO4 -> GND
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

static constexpr uint8_t PIN_SENSOR_GND = 14;
static constexpr uint8_t PIN_SCL = 13;
static constexpr uint8_t PIN_SDA = 12;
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
static constexpr uint32_t SAMPLE_INTERVAL_MS = 10000;
static constexpr uint32_t BATTERY_INTERVAL_MS = 300000;  // 5 min

// ZCL Basic.PowerSource: 0x01 mains (single phase), bit 7 = battery backup.
static constexpr uint8_t POWER_SOURCE_MAINS_WITH_BATTERY = 0x81;

static constexpr uint8_t POWER_SOURCE_MAINS = 0x01;

// The library's setPowerSource() fails on this core (Basic.PowerSource already
// exists, so adding it errors) and bails before adding the battery cluster. It
// also only knows mains *or* battery. This subclass does both properly.
// Call before Zigbee.addEndpoint().
class RouterTempSensor : public ZigbeeTempSensor {
public:
  using ZigbeeTempSensor::ZigbeeTempSensor;

  bool configurePower(bool battery, uint8_t percent, uint8_t decivolts) {
    _power_source_raw = battery ? POWER_SOURCE_MAINS_WITH_BATTERY : POWER_SOURCE_MAINS;
    bool ok = addOrSetEpClusterAttr(EZB_ZCL_CLUSTER_ID_BASIC, EZB_ZCL_CLUSTER_SERVER, EZB_ZCL_ATTR_BASIC_POWER_SOURCE_ID, &_power_source_raw,
                                    ezb_zcl_basic_cluster_desc_add_attr);
    if (!battery) return ok;

    _battery_percentage = (percent > 100 ? 100 : percent) * 2;  // ZCL unit is 0.5 %
    _battery_voltage = decivolts;
    ezb_zcl_cluster_desc_t pc = ezb_zcl_power_config_create_cluster_desc(&_power_config_cfg, EZB_ZCL_CLUSTER_SERVER);
    ezb_err_t ret = ezb_zcl_power_config_cluster_desc_add_attr(pc, EZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID, &_battery_percentage);
    if (ret == EZB_ERR_NONE) ret = ezb_zcl_power_config_cluster_desc_add_attr(pc, EZB_ZCL_ATTR_POWER_CONFIG_BATTERY_VOLTAGE_ID, &_battery_voltage);
    if (ret == EZB_ERR_NONE) ret = ezb_af_endpoint_add_cluster_desc(_ep_desc, pc);
    return ok && ret == EZB_ERR_NONE;
  }

private:
  uint8_t _power_source_raw = POWER_SOURCE_MAINS;
};

RouterTempSensor zbSensor(ENDPOINT);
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

// ---------- Factory reset ----------

static void checkFactoryReset() {
  if (digitalRead(PIN_BOOT) != LOW) return;
  uint32_t start = millis();
  while (digitalRead(PIN_BOOT) == LOW) {
    delay(50);
    if (millis() - start > 3000) {
      Serial.println("Factory resetting Zigbee...");
      Zigbee.factoryReset();
    }
  }
}

// ---------- Arduino ----------

void setup() {
  Serial.begin(115200);
  // Give a USB serial monitor a moment to attach so the boot log isn't lost.
  while (!Serial && millis() < 3000) delay(10);

  pinMode(PIN_SENSOR_GND, OUTPUT);
  digitalWrite(PIN_SENSOR_GND, LOW);
  delay(5);  // SHT4x power-up time is ~1 ms

  pinMode(PIN_BOOT, INPUT_PULLUP);
  pinMode(PIN_VBAT, INPUT);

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

  // Must come before any endpoint configuration.
  if (!Zigbee.role(ZIGBEE_ROUTER)) {
    Serial.println("Zigbee.role() failed, rebooting");
    delay(1000);
    ESP.restart();
  }

  zbSensor.setManufacturerAndModel("DIY", "H2-SHT41-Router");
  zbSensor.setMinMaxValue(-40, 125);
  zbSensor.setTolerance(0.2);
  zbSensor.addHumiditySensor(0, 100, 1.8);
  if (!zbSensor.configurePower(hasBattery, lipoPercent(vbat), (uint8_t)lroundf(vbat * 10))) {
    Serial.println("Power source / battery cluster setup failed");
    hasBattery = false;
  }
  Zigbee.addEndpoint(&zbSensor);

  Serial.println("Starting Zigbee...");
  if (!Zigbee.begin()) {
    Serial.println("Zigbee failed to start, rebooting");
    delay(1000);
    ESP.restart();
  }
  Serial.print("Joining network");
  while (!Zigbee.connected()) {
    checkFactoryReset();
    Serial.print(".");
    delay(200);
  }
  Serial.println(" joined.");

  // Report at least every 5 min, at most every 10 s, or on a 0.1 C / 1 %RH change.
  zbSensor.setReporting(10, 300, 0.1);
  zbSensor.setHumidityReporting(10, 300, 1);
}

void loop() {
  static uint32_t lastSample = 0;
  static uint32_t lastBattery = 0;
  static bool first = true;

  checkFactoryReset();

#ifdef ADC_SCAN
  static uint32_t lastScan = 0;
  if (millis() - lastScan >= 1000) {
    lastScan = millis();
    Serial.printf("GPIO5 %lu mV\n", (unsigned long)analogReadMilliVolts(5));
  }
#endif

  if (first || millis() - lastSample >= SAMPLE_INTERVAL_MS) {
    lastSample = millis();
    float t, h;
    if (sht4xRead(t, h)) {
      Serial.printf("T=%.2f C  RH=%.1f %%\n", t, h);
      zbSensor.setTemperature(t);
      zbSensor.setHumidity(h);
    } else {
      Serial.println("SHT41 read failed");
    }
  }

  if (hasBattery && (first || millis() - lastBattery >= BATTERY_INTERVAL_MS)) {
    lastBattery = millis();
    updateBattery(Zigbee.connected());
  }

  first = false;
  delay(50);
}
