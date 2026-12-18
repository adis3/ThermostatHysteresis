#include <Arduino.h>
#include <BitRegisterIOAdapter.h>
#include <SerialLogger.h>
#include <TemperatureDS18B20.h>
#include <TemperatureBase.h>
#include <ThermostatHysteresis.h>
#include <stdio.h>

namespace {

  constexpr uint8_t kOneWirePin = 13;
  constexpr uint8_t kOneWireAddressAir[8] = {
      0x28, 0xFF, 0x69, 0xB3, 0x01, 0x15, 0x03, 0xE9
  };
  constexpr uint8_t kOneWireAddressWater[8] = {
      0x28, 0xFF, 0x81, 0xA1, 0x01, 0x15, 0x04, 0xB1
  };
  constexpr TemperatureBase::CalibrationPoint kAirCalibration[] = {
      {0.00f, 0.3f},
      {17.25f, 17.2f},
      {40.00f, 40.0f},
  };
  constexpr TemperatureBase::CalibrationPoint kWaterCalibration[] = {
      {0.00f, 0.3f},
      {17.25f, 17.2f},
      {40.00f, 40.0f},
  };

  constexpr bool kInvertOutput = false;
  constexpr uint8_t kThermostatOutputPin = 12;
  constexpr uint32_t kAirSensorSampleIntervalS = 20;
  constexpr uint32_t kWaterSensorSampleIntervalS = 30;
  constexpr float kInitialTargetC = 25.0f;

  // Logged objects are constructed in setup(), after Serial.begin().
  SerialLogger* g_logger = nullptr;
  TemperatureDS18B20Bus* g_oneWireBus = nullptr;
  TemperatureDS18B20* g_air_temperature = nullptr;
  TemperatureDS18B20* g_water_temperature = nullptr;
  struct CallbackContext {
    // const char* name;
    uint32_t notifications;
  };
  CallbackContext g_air_context = {0};
  CallbackContext g_water_context = {0};
  BitRegisterIOAdapter* g_heater = nullptr;
  ThermostatHysteresis* g_thermostat = nullptr;
  CallbackContext g_thermostat_context = {0};
  bool g_thermostat_initialized = false;

  void HandleAirSensorUpdate(const TemperatureBase& source, const TemperatureBase::State& state, void* context){
    if ( !g_air_temperature || !context || !g_logger ) {
      return;
    }
    auto* counter = static_cast<CallbackContext*>(context);
    ++counter->notifications;
    char line[64];
    snprintf(line, sizeof(line), "Air sensor notifications: %lu",
            static_cast<unsigned long>(counter->notifications));
    g_logger->Log(LogLevel::Info, "App.HandleAirSensorUpdate", line);
  }

  void HandleWaterSensorUpdate(const TemperatureBase& source, const TemperatureBase::State& state, void* context){
    if ( !g_water_temperature || !context || !g_logger ) {
      return;
    }
    auto* counter = static_cast<CallbackContext*>(context);
    ++counter->notifications;
    char line[64];
    snprintf(line, sizeof(line), "Water sensor notifications: %lu",
            static_cast<unsigned long>(counter->notifications));
    g_logger->Log(LogLevel::Info, "App.HandleWaterSensorUpdate", line);
  }

  bool ThermostatSetup(uint32_t now_ms, float initial_target_c) {
    g_logger->Log(LogLevel::Debug, "App.ThermostatSetup", "Starting thermostat setup");
    ThermostatHysteresis::Config config;
    config.mode = ThermostatBase::Mode::Heating;
    config.target_c = initial_target_c;
    config.hysteresis_c = 0.5f;
    config.minimum_target_c = 0.0f;
    config.maximum_target_c = 60.0f;
    config.evaluation_interval_seconds = 0;
    config.maximum_reading_age_seconds = 60;
    config.initial_demand = false;
    config.initial_output = false;
    config.error_output = true;
    if (!g_thermostat->SetConfig(config)) {
      g_logger->Log(LogLevel::Error, "App.ThermostatSetup", "Failed to set thermostat config");
      return false;
    }
    if (!g_thermostat->Begin(millis())) {
      return false;
    }
    return true;
  }

  void OnThermostatUpdate(const ThermostatHysteresis& thermostat,
                          const ThermostatHysteresis::State& state, void* context) {
    if (!g_logger || !context) {
      return;
    }
    auto* counter = static_cast<CallbackContext*>(context);
    ++counter->notifications;
    char line[192];
    snprintf(line, sizeof(line),
             "Thermostat '%.32s': status=%s demand=%u output=%u pending=%u "
             "startup_test=%u output_changed_at=%lu s notifications=%lu",
             thermostat.GetName(), ThermostatBase::StatusText(state.status),
             static_cast<unsigned>(state.demand),
             static_cast<unsigned>(state.output),
             static_cast<unsigned>(state.pending),
             static_cast<unsigned>(state.startup_testing),
             static_cast<unsigned long>(state.output_changed_at_seconds),
             static_cast<unsigned long>(counter->notifications));
    g_logger->Log(LogLevel::Info, "App.OnThermostatUpdate", line);
  }

}  // namespace

void setup() {
  Serial.begin(115200);
  { // Initialize logger
    static SerialLogger logger(Serial, LogLevel::Debug);
    g_logger = &logger;
    logger.Log(LogLevel::Debug, "App.setup", "Starting app setup");
  }
  { // Initialize OneWire bus
    static TemperatureDS18B20Bus oneWireBus(kOneWirePin, g_logger, "Main OneWire bus");
    g_oneWireBus = &oneWireBus;
  }
  { // Initialize temperature sensors
    static TemperatureDS18B20 airSensor(*g_oneWireBus, kOneWireAddressAir, g_logger, "Air sensor", kAirSensorSampleIntervalS);
    if (!airSensor.SetCalibration(kAirCalibration)) {
      g_logger->Log(LogLevel::Error, "App.setup", "Invalid air sensor calibration");
    }
    if (!airSensor.OnUpdate(HandleAirSensorUpdate, &g_air_context, "HandleAirSensorUpdate")){
      g_logger->Log(LogLevel::Error, "App.setup", "Failed to add airSensor OnUpdate");
    }
    g_air_temperature = &airSensor;
    static TemperatureDS18B20 waterSensor(*g_oneWireBus, kOneWireAddressWater, g_logger, "Water sensor", kWaterSensorSampleIntervalS);
    if (!waterSensor.SetCalibration(kWaterCalibration)) {
      g_logger->Log(LogLevel::Error, "App.setup", "Invalid water sensor calibration");
    }
    if (!waterSensor.OnUpdate(HandleWaterSensorUpdate, &g_water_context, "HandleWaterSensorUpdate")){
      g_logger->Log(LogLevel::Error, "App.setup", "Failed to add waterSensor OnUpdate");
    }
    g_water_temperature = &waterSensor;
  }
  { // Check sensor readiness
    if (!g_oneWireBus->Begin()){
      g_logger->Log(LogLevel::Error, "App.setup", "No ready sensor; the bus will retry automatically");
    }
    if (!g_air_temperature->IsReady()) {
      g_logger->Log(LogLevel::Error, "App.setup", "Air sensor is not ready");
    }
    if (!g_water_temperature->IsReady()) {
      g_logger->Log(LogLevel::Error, "App.setup", "Water sensor is not ready");
    }
  }
  { // Initialize heater and thermostat
    static BitRegisterIOAdapter heater(kThermostatOutputPin, BitRegisterIOAdapter::OUTPUT_MODE, g_logger, "Heater", kInvertOutput);
    g_heater = &heater;
    static ThermostatHysteresis thermostat(*g_air_temperature, heater, g_logger, "Heating");
    g_thermostat = &thermostat;
    if (!thermostat.OnUpdate(OnThermostatUpdate, &g_thermostat_context)) {
      g_logger->Log(LogLevel::Error, "App.setup", "Failed to add thermostat OnUpdate");
    }
    if (!(g_thermostat_initialized = ThermostatSetup(millis(), kInitialTargetC))) {
      g_logger->Log(LogLevel::Error, "App.setup", "Thermostat initialization failed");
    }
  }
}

void loop() {
  g_oneWireBus->Update(millis());
  g_thermostat->Update(millis());
  delay (1);
}
