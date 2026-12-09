import test from 'node:test';
import assert from 'node:assert/strict';
import { normalizeSensorSample } from '../src/services/sensorDevice.js';
import { mergeSensorHistory } from '../src/services/sensorHistory.js';

test('normalizes direct Pico W readings and estimates the sample time', () => {
  const sample = normalizeSensorSample({
    bootId: 99,
    sampleId: 12,
    sampledAtMs: 8_000,
    uptimeMs: 9_250,
    temperature: 21.4,
    humidity: 53.2,
    boardTemperature: 22.1,
    boardHumidity: 49,
    soilRaw: 1540,
    soil: 47,
    lightRaw: 2490,
    light: 62,
    growDuty: 80,
    alerts: 0,
    wifiConnected: true,
    mqttConnected: false,
  }, 1_800_000);

  assert.equal(sample.id, '99-12-8000');
  assert.equal(sample.timestamp, 1_798_750);
  assert.equal(sample.temperature, 21.4);
  assert.equal(sample.soilRaw, 1540);
  assert.equal(sample.wifiConnected, true);
  assert.equal(sample.mqttConnected, false);
});

test('rejects direct readings without a device sample timestamp', () => {
  assert.throws(
    () => normalizeSensorSample({ temperature: 21.4 }),
    /missing its sample timestamp/,
  );
});

test('records each sensor sample once and keeps history ordered', () => {
  const history = [
    { id: '1-1000', timestamp: 1000, soil: 40 },
    { id: '2-2000', timestamp: 2000, soil: 41 },
  ];
  const merged = mergeSensorHistory(history, { id: '2-2000', timestamp: 2000, soil: 42 });

  assert.deepEqual(merged, [
    { id: '1-1000', timestamp: 1000, soil: 40 },
    { id: '2-2000', timestamp: 2000, soil: 42 },
  ]);
});
