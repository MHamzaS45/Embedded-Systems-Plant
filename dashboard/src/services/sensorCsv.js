const columns = [
  ['bootId', 'boot_id'],
  ['sampleId', 'sample_id'],
  ['timestamp', 'timestamp'],
  ['temperature', 'air_temperature_c'],
  ['humidity', 'air_humidity_percent'],
  ['soilRaw', 'soil_raw'],
  ['soil', 'soil_moisture_percent'],
  ['lightRaw', 'light_raw'],
  ['light', 'light_level_percent'],
  ['boardTemperature', 'board_temperature_c'],
  ['boardHumidity', 'board_humidity_percent'],
  ['growDuty', 'grow_light_duty_percent'],
  ['alerts', 'alert_mask'],
  ['wifiConnected', 'wifi_connected'],
  ['mqttConnected', 'mqtt_connected'],
];

function escapeCsvCell(value) {
  return `"${String(value ?? '').replace(/"/g, '""')}"`;
}

export function serializeSensorCsv(feeds) {
  const rows = [
    columns.map(([, heading]) => heading),
    ...feeds.map((feed) => columns.map(([key]) => (
      key === 'timestamp' ? new Date(feed.timestamp).toISOString() : feed[key]
    ))),
  ];

  return rows.map((row) => row.map(escapeCsvCell).join(',')).join('\r\n');
}
