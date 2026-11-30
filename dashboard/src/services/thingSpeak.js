const FEED_INTERVAL_MS = 20_000;

export function getFeedConfiguration() {
  const channelId = import.meta.env.VITE_THINGSPEAK_CHANNEL_ID?.trim();
  const feedUrl = import.meta.env.VITE_SENSOR_FEED_URL?.trim();

  return {
    channelId,
    feedUrl,
    readApiKey: import.meta.env.VITE_THINGSPEAK_READ_API_KEY?.trim(),
    configured: Boolean(feedUrl || channelId),
  };
}

function readNumber(value) {
  if (value === null || value === undefined || value === '') return null;
  const number = Number(value);
  return Number.isFinite(number) ? number : null;
}

export function normalizeFeed(feed) {
  if (!feed || typeof feed !== 'object' || !Array.isArray(feed.feeds)) {
    throw new Error('The sensor feed returned an unexpected response.');
  }

  return feed.feeds
    .map((entry) => {
      const timestamp = Date.parse(entry.created_at);
      if (!Number.isFinite(timestamp)) return null;

      return {
        id: entry.entry_id ?? timestamp,
        timestamp,
        temperature: readNumber(entry.field1),
        humidity: readNumber(entry.field2),
        soil: readNumber(entry.field3),
        light: readNumber(entry.field4),
        boardTemperature: readNumber(entry.field5),
        boardHumidity: readNumber(entry.field6),
        growDuty: readNumber(entry.field7),
        alerts: readNumber(entry.field8) ?? 0,
      };
    })
    .filter(Boolean)
    .sort((a, b) => a.timestamp - b.timestamp);
}

export async function fetchThingSpeakFeeds(config, signal) {
  const url = config.feedUrl
    ? new URL(config.feedUrl, window.location.origin)
    : new URL(
        `https://api.thingspeak.com/channels/${encodeURIComponent(config.channelId)}/feeds.json`,
      );

  url.searchParams.set('results', '800');

  // A ThingSpeak read key is read-only, but any VITE_ variable is visible to
  // visitors. Use a server-side proxy instead when the channel must stay private.
  if (!config.feedUrl && config.readApiKey) {
    url.searchParams.set('api_key', config.readApiKey);
  }

  const response = await fetch(url, { signal, headers: { Accept: 'application/json' } });
  if (!response.ok) {
    throw new Error(`Sensor feed request failed (HTTP ${response.status}).`);
  }

  let payload;
  try {
    payload = await response.json();
  } catch {
    throw new Error('The sensor feed did not return valid JSON.');
  }

  if (payload?.error) {
    throw new Error(typeof payload.error === 'string' ? payload.error : 'Sensor feed error.');
  }

  return normalizeFeed(payload);
}

export { FEED_INTERVAL_MS };
