const FEED_INTERVAL_MS = 3_000;

export function getSensorDeviceConfiguration() {
  const deviceUrl = import.meta.env.VITE_SENSOR_DEVICE_URL?.trim().replace(/\/+$/, '');

  return {
    deviceUrl,
    historyKey: deviceUrl ? `plant-sensor-history:${deviceUrl}` : null,
    configured: Boolean(deviceUrl),
  };
}

function readNumber(value) {
  if (value === null || value === undefined || value === '') return null;
  const number = Number(value);
  return Number.isFinite(number) ? number : null;
}

export function normalizeSensorSample(sample, receivedAt = Date.now()) {
  if (!sample || typeof sample !== 'object') {
    throw new Error('The Pico W returned an unexpected sensor response.');
  }

  const sampleId = readNumber(sample.sampleId);
  const bootId = readNumber(sample.bootId);
  const sampledAtMs = readNumber(sample.sampledAtMs);
  const uptimeMs = readNumber(sample.uptimeMs);
  if (bootId === null || sampleId === null || sampledAtMs === null || uptimeMs === null) {
    throw new Error('The Pico W response is missing its sample timestamp.');
  }

  const ageMs = Math.max(0, uptimeMs - sampledAtMs);
  return {
    id: `${bootId}-${sampleId}-${sampledAtMs}`,
    bootId,
    sampleId,
    timestamp: Math.max(0, receivedAt - ageMs),
    temperature: readNumber(sample.temperature),
    humidity: readNumber(sample.humidity),
    boardTemperature: readNumber(sample.boardTemperature),
    boardHumidity: readNumber(sample.boardHumidity),
    soilRaw: readNumber(sample.soilRaw),
    soil: readNumber(sample.soil),
    lightRaw: readNumber(sample.lightRaw),
    light: readNumber(sample.light),
    growDuty: readNumber(sample.growDuty),
    alerts: readNumber(sample.alerts) ?? 0,
    wifiConnected: sample.wifiConnected === true,
    mqttConnected: sample.mqttConnected === true,
  };
}

export async function fetchSensorSample(config, signal) {
  let url;
  try {
    url = new URL('/api/readings', config.deviceUrl);
  } catch {
    throw new Error('Set VITE_SENSOR_DEVICE_URL to the Pico W URL, for example http://192.168.1.50.');
  }

  const response = await fetch(url, { signal, headers: { Accept: 'application/json' } });
  if (!response.ok) {
    throw new Error(`Pico W sensor request failed (HTTP ${response.status}).`);
  }

  let payload;
  try {
    payload = await response.json();
  } catch {
    throw new Error('The Pico W sensor endpoint did not return valid JSON.');
  }

  return normalizeSensorSample(payload);
}

export { FEED_INTERVAL_MS };
