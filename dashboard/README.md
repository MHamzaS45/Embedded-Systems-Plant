# Verdant Plant Station Dashboard

A responsive React dashboard for the Raspberry Pi Pico W plant station. The firmware publishes sensor data to ThingSpeak over MQTT; this dashboard reads the channel's JSON feed and refreshes it every 20 seconds.

## Telemetry mapping

The dashboard follows the firmware's ThingSpeak field assignments:

| Field | Reading | Source |
| --- | --- | --- |
| 1 | Air temperature, °C | External DHT22 (GP22) |
| 2 | Relative humidity, % | External DHT22 (GP22) |
| 3 | Soil moisture, % | Capacitive probe (ADC0) |
| 4 | Light level, % | Si1151 |
| 5 | Board temperature, °C | On-board DHT11 (GP0) |
| 6 | Board relative humidity, % | On-board DHT11 (GP0) |
| 7 | Grow-light duty, % | PWM output |
| 8 | Alert bit mask | Firmware control state |

Alert bits: `1` dry soil, `2` low light, `4` low temperature, `8` wet soil, and `16` sensor fault. The firmware combines DHT22 and light-sensor failures into the sensor-fault bit. Raw ADC values and Wi-Fi/MQTT connection state are not published in the channel fields, so the dashboard does not present them as available measurements.

## Run locally

Use Node.js 20.19+ or 22.12+ (required by Vite 8):

```sh
cd dashboard
npm ci
```

Create `.env.local` in this directory:

```dotenv
VITE_THINGSPEAK_CHANNEL_ID=your_channel_id
```

For a public ThingSpeak channel, the channel ID is sufficient. Start the dashboard:

```sh
npm run dev
```

Without a channel configured the UI uses clearly labeled preview data. With a channel configured, an unavailable or empty feed is reported instead of being replaced with sample readings.

## Deploy

Build the static site with `npm run build`; the production assets are written to `dashboard/dist/`. Deploy this directory to any static host that serves an SPA (for example, Vercel, Netlify, or Cloudflare Pages), with the project root set to `dashboard/`. Add `VITE_THINGSPEAK_CHANNEL_ID` to the host's build environment and rebuild after changing it.

For a private ThingSpeak channel, a `VITE_THINGSPEAK_READ_API_KEY` can be used, but Vite embeds all `VITE_` values in public browser assets. Use only a read-only key and assume it is public. For stronger protection, provide a same-origin server-side proxy as `VITE_SENSOR_FEED_URL`; it should return the ThingSpeak `feeds.json` response shape and keep the read key in a server-only environment variable. Do not put MQTT publish credentials, Wi-Fi credentials, or a ThingSpeak write key in the dashboard.

## Quality checks

```sh
npm run lint
npm run build
```
