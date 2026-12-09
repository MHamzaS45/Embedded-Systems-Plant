# Verdant Plant Station Dashboard

A React dashboard that reads live samples directly from the Raspberry Pi Pico W over the local Wi-Fi network. The Pico W exposes the latest sensor sample at `http://<device-ip>/api/readings`; the dashboard does not use ThingSpeak as its live data source.

## Run locally

Use Node.js 20.19+ or 22.12+ (required by Vite 8):

```sh
cd dashboard
npm ci
```

After flashing the firmware and connecting the Pico W to Wi-Fi, open its USB serial output at 115200 baud and note the line:

```text
Direct sensor API: http://192.168.1.50/api/readings
```

Create `dashboard/.env.local` with the device's base URL (do not include `/api/readings`):

```dotenv
VITE_SENSOR_DEVICE_URL=http://192.168.1.50
```

Start the dashboard:

```sh
npm run dev
```

Keep the Pico W and the browser on the same local network. The firmware returns read-only sensor JSON with CORS headers; no Node API proxy, ThingSpeak channel, API key, or MQTT credentials are needed by the dashboard. If the browser asks for local network access, allow it. Reserve the Pico W's DHCP address in the router or update `.env.local` if its address changes.

The browser polls the Pico W every 3 seconds, records each distinct sample in local storage (up to 10,000 readings per device), and provides CSV export for the selected chart range. Preview data is shown only when `VITE_SENSOR_DEVICE_URL` is unset; it is never exported as sensor data.

The HTTP endpoint is read-only and unauthenticated for use on a trusted local network. Any device on that network can read sensor measurements. Do not expose port 80 to the public internet. A dashboard hosted over HTTPS cannot directly fetch the Pico W's plain-HTTP endpoint due to browser mixed-content restrictions; use the local Vite HTTP dashboard or a trusted HTTPS proxy.

## Direct sensor response

`GET /api/readings` returns the latest completed sample, including DHT22 and board DHT11 values, calibrated and raw soil/light readings, grow-light duty, alerts, sample timing, and Wi-Fi/MQTT state. A `503` response means the firmware has not completed its first sample yet. The dashboard reports unreachable devices and retains its last successful local history.

## Quality checks

```sh
npm run lint
npm run build
node --test tests/*.test.js
```
