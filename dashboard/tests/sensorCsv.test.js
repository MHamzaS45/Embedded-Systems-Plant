import test from 'node:test';
import assert from 'node:assert/strict';
import { serializeSensorCsv } from '../src/services/sensorCsv.js';

test('serializes feed samples with ISO timestamps and all recorded channels', () => {
  const csv = serializeSensorCsv([{
    bootId: 99,
    sampleId: 5,
    timestamp: Date.parse('2026-12-07T01:00:00.000Z'),
    temperature: 21.4,
    humidity: 53.2,
    soilRaw: 1540,
    soil: 47,
    lightRaw: 2490,
    light: 62,
    boardTemperature: 22.1,
    boardHumidity: 49,
    growDuty: 80,
    alerts: 0,
    wifiConnected: true,
    mqttConnected: false,
  }]);

  assert.equal(csv.split('\r\n')[0], '"boot_id","sample_id","timestamp","air_temperature_c","air_humidity_percent","soil_raw","soil_moisture_percent","light_raw","light_level_percent","board_temperature_c","board_humidity_percent","grow_light_duty_percent","alert_mask","wifi_connected","mqtt_connected"');
  assert.equal(csv.split('\r\n')[1], '"99","5","2026-12-07T01:00:00.000Z","21.4","53.2","1540","47","2490","62","22.1","49","80","0","true","false"');
});

test('leaves unavailable sensor readings blank and escapes CSV quotes', () => {
  const csv = serializeSensorCsv([{
    bootId: 99,
    sampleId: 8,
    timestamp: Date.parse('2026-12-07T01:00:00.000Z'),
    temperature: null,
    humidity: null,
    soilRaw: 0,
    soil: 47,
    lightRaw: null,
    light: 62,
    boardTemperature: null,
    boardHumidity: null,
    growDuty: 0,
    alerts: 16,
    wifiConnected: true,
    mqttConnected: false,
    unused: 'ignored "value"',
  }]);

  assert.equal(csv.split('\r\n')[1], '"99","8","2026-12-07T01:00:00.000Z","","","0","47","","62","","","0","16","true","false"');
});
