# Hysteresis thermostat with OneWire sensors

This example uses two DS18B20 sensors on a shared OneWire bus and controls a
heating output using the air sensor. It requires the TemperatureDS18B20,
DallasTemperature, OneWire, SerialLogger, TemperatureBase, ThermostatBase,
BitRegisterIOAdapter, ILogger, and ThermostatHysteresis libraries.

Before using the example, configure the sensor ROM addresses, calibration
tables, pin numbers, and output polarity for your hardware. The example uses
logical ON for `error_output`, so check that this fault behavior is appropriate
for the connected equipment. The water sensor is monitored but does not control
the thermostat.
