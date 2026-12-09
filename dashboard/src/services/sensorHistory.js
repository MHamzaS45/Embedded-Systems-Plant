export const MAX_HISTORY_SAMPLES = 10_000;

export function loadSensorHistory(key) {
  const stored = window.localStorage.getItem(key);
  if (!stored) return [];

  let history;
  try {
    history = JSON.parse(stored);
  } catch {
    throw new Error('Saved sensor history is not valid JSON.');
  }
  if (!Array.isArray(history) || history.some(
    (sample) => !sample || typeof sample.id !== 'string' || !Number.isFinite(sample.timestamp),
  )) {
    throw new Error('Saved sensor history has an invalid format.');
  }

  return history.slice(-MAX_HISTORY_SAMPLES);
}

export function mergeSensorHistory(history, sample) {
  const samples = new Map(history.map((entry) => [entry.id, entry]));
  samples.set(sample.id, sample);
  return [...samples.values()]
    .sort((a, b) => a.timestamp - b.timestamp)
    .slice(-MAX_HISTORY_SAMPLES);
}

export function saveSensorHistory(key, history) {
  window.localStorage.setItem(key, JSON.stringify(history));
}
