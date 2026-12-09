import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  FEED_INTERVAL_MS,
  fetchSensorSample,
  getSensorDeviceConfiguration,
} from './services/sensorDevice.js';
import {
  loadSensorHistory,
  mergeSensorHistory,
  saveSensorHistory,
} from './services/sensorHistory.js';
import { serializeSensorCsv } from './services/sensorCsv.js';

const FEED_TIMEOUT_MS = 15_000;

const ALERTS = [
  { bit: 1, label: 'Soil moisture is low', detail: 'Below the 30% dry threshold.' },
  { bit: 2, label: 'Light level is low', detail: 'Grow-light control is requested.' },
  { bit: 4, label: 'Air temperature is low', detail: 'Below the 10°C threshold.' },
  { bit: 8, label: 'Soil moisture is high', detail: 'Above the 85% wet threshold.' },
  { bit: 16, label: 'Sensor fault detected', detail: 'A required air or light reading is unavailable.' },
];

const ranges = [
  { label: '1 hour', value: '1h', duration: 60 * 60 * 1000 },
  { label: '24 hours', value: '24h', duration: 24 * 60 * 60 * 1000 },
  { label: '7 days', value: '7d', duration: 7 * 24 * 60 * 60 * 1000 },
];

function makePreviewFeeds() {
  const now = Date.now();
  return Array.from({ length: 28 }, (_, index) => {
    const minutesAgo = (27 - index) * 20;
    const phase = index / 4;
    return {
      id: `preview-${index}`,
      timestamp: now - minutesAgo * 60_000,
      temperature: 21.8 + Math.sin(phase) * 1.4,
      humidity: 53 + Math.cos(phase / 2) * 5,
      soil: Math.round(47 - index * 0.25 + Math.sin(phase) * 2),
      light: Math.round(62 + Math.sin(phase / 2) * 19),
      boardTemperature: 22.4 + Math.sin(phase / 2) * 1.1,
      boardHumidity: 49 + Math.cos(phase / 3) * 4,
      growDuty: index > 19 ? 80 : 0,
      alerts: 0,
    };
  });
}

function Icon({ name, size = 20 }) {
  const paths = {
    leaf: <><path d="M20 4c-8 0-14 3-14 10a6 6 0 0 0 6 6c7 0 10-6 8-16Z" /><path d="M4 20c3-5 7-8 12-11" /></>,
    sun: <><circle cx="12" cy="12" r="4" /><path d="M12 2v2m0 16v2M4.93 4.93l1.42 1.42m11.3 11.3 1.42 1.42M2 12h2m16 0h2M4.93 19.07l1.42-1.42m11.3-11.3 1.42-1.42" /></>,
    drop: <><path d="M12 22a7 7 0 0 0 7-7c0-4-7-13-7-13S5 11 5 15a7 7 0 0 0 7 7Z" /><path d="M9 16a3 3 0 0 0 3 3" /></>,
    thermometer: <><path d="M14 14.76V5a4 4 0 0 0-8 0v9.76a6 6 0 1 0 8 0Z" /><path d="M10 11v7" /></>,
    sprout: <><path d="M12 22v-9" /><path d="M12 13c-5 0-8-3-8-8 5 0 8 3 8 8Zm0 3c0-5 3-8 8-8 0 5-3 8-8 8Z" /></>,
    activity: <><path d="M3 12h4l3-8 4 16 3-8h4" /></>,
    alert: <><path d="m10.3 3.9-8.1 14A2 2 0 0 0 4 21h16a2 2 0 0 0 1.8-3.1l-8.1-14a2 2 0 0 0-3.4 0Z" /><path d="M12 9v4m0 4h.01" /></>,
    refresh: <><path d="M20 7v5h-5" /><path d="M4 17v-5h5" /><path d="M5.6 9a7 7 0 0 1 11.6-2L20 12M4 12l2.8 5a7 7 0 0 0 11.6-2" /></>,
    download: <><path d="M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4" /><path d="m7 10 5 5 5-5" /><path d="M12 15V3" /></>,
    arrow: <><path d="M7 17 17 7M7 7h10v10" /></>,
    wifi: <><path d="M5 12.55a11 11 0 0 1 14.08 0" /><path d="M1.42 9a16 16 0 0 1 21.16 0" /><path d="M8.53 16.11a6 6 0 0 1 6.95 0" /><path d="M12 20h.01" /></>,
    clock: <><circle cx="12" cy="12" r="9" /><path d="M12 7v5l3 2" /></>,
    check: <path d="m5 12 4 4L19 6" />,
    gauge: <><path d="M12 14 16 8" /><path d="M3.3 17a10 10 0 1 1 17.4 0" /><path d="M12 14a2 2 0 1 0 0 4 2 2 0 0 0 0-4Z" /></>,
  };

  return (
    <svg
      aria-hidden="true"
      width={size}
      height={size}
      viewBox="0 0 24 24"
      fill="none"
      stroke="currentColor"
      strokeWidth="1.7"
      strokeLinecap="round"
      strokeLinejoin="round"
    >
      {paths[name]}
    </svg>
  );
}

function formatTime(timestamp, options = { hour: 'numeric', minute: '2-digit' }) {
  return timestamp ? new Date(timestamp).toLocaleTimeString([], options) : '--';
}

function formatAge(timestamp, referenceTime) {
  if (!timestamp || !referenceTime) return 'No reading';
  const seconds = Math.max(0, Math.floor((referenceTime - timestamp) / 1000));
  if (seconds < 60) return 'Just now';
  if (seconds < 3600) return `${Math.floor(seconds / 60)} min ago`;
  if (seconds < 86400) return `${Math.floor(seconds / 3600)} hr ago`;
  return `${Math.floor(seconds / 86400)} days ago`;
}

function feedStatus(latest, demo, error, referenceTime) {
  if (demo) return { label: 'Preview mode', tone: 'preview' };
  if (error) return { label: 'Feed unavailable', tone: 'offline' };
  if (!latest) return { label: 'Waiting for data', tone: 'pending' };
  const age = (referenceTime ?? latest.timestamp) - latest.timestamp;
  if (age <= 90_000) return { label: 'Live', tone: 'live' };
  if (age <= 5 * 60_000) return { label: 'Delayed', tone: 'warning' };
  return { label: 'Offline', tone: 'offline' };
}

function SensorValue({ value, unit, decimals = 0 }) {
  return (
    <>
      {value === null || value === undefined ? '--' : Number(value).toFixed(decimals)}
      <span className="value-unit">{value === null || value === undefined ? '' : unit}</span>
    </>
  );
}

function MetricCard({ title, icon, value, unit, decimals, note, tone, progress, badge }) {
  return (
    <article className={`metric-card ${tone}`}>
      <div className="metric-top">
        <div className="metric-icon"><Icon name={icon} size={19} /></div>
        <span className="metric-label">{title}</span>
        {badge && <span className={`tiny-badge ${badge.tone}`}>{badge.label}</span>}
      </div>
      <div className="metric-value">
        <SensorValue value={value} unit={unit} decimals={decimals} />
      </div>
      {progress !== undefined && (
        <div className="metric-progress" aria-label={`${title}: ${progress ?? 0}%`}>
          <span style={{ width: `${Math.min(100, Math.max(0, progress ?? 0))}%` }} />
        </div>
      )}
      <div className="metric-note">{note}</div>
    </article>
  );
}

function SensorChart({ data, range }) {
  const width = 760;
  const height = 220;
  const left = 34;
  const right = 8;
  const top = 7;
  const bottom = 28;
  const plotWidth = width - left - right;
  const plotHeight = height - top - bottom;
  const sampled = data.length > 100
    ? Array.from({ length: 100 }, (_, index) => data[Math.round(index * (data.length - 1) / 99)])
    : data;
  const points = sampled.map((entry, index) => ({
    ...entry,
    x: left + (sampled.length < 2 ? plotWidth / 2 : (index / (sampled.length - 1)) * plotWidth),
    soilY: entry.soil == null ? null : top + plotHeight * (1 - entry.soil / 100),
    lightY: entry.light == null ? null : top + plotHeight * (1 - entry.light / 100),
  }));
  const makePaths = (key) => {
    const lines = [];
    const areas = [];
    let segment = [];

    const finishSegment = () => {
      if (segment.length > 1) {
        const line = segment.map((point, index) => `${index ? 'L' : 'M'}${point.x},${point[key]}`).join(' ');
        lines.push(line);
        areas.push(`${line} L${segment[segment.length - 1].x},${top + plotHeight} L${segment[0].x},${top + plotHeight} Z`);
      } else if (segment.length === 1) {
        lines.push(`M${segment[0].x},${segment[0][key]}`);
      }
      segment = [];
    };

    points.forEach((point) => {
      if (point[key] == null) finishSegment();
      else segment.push(point);
    });
    finishSegment();
    return { line: lines.join(' '), area: areas.join(' ') };
  };
  const soilPaths = makePaths('soilY');
  const lightPaths = makePaths('lightY');
  const tickIndexes = [...new Set([0, 0.33, 0.66, 1].map((fraction) => Math.round((points.length - 1) * fraction)))];

  return (
    <svg className="sensor-chart" viewBox={`0 0 ${width} ${height}`} role="img" aria-label="Soil moisture and light level history">
      <defs>
        <linearGradient id="soilFill" x1="0" y1="0" x2="0" y2="1">
          <stop offset="0%" stopColor="#518761" stopOpacity=".17" />
          <stop offset="95%" stopColor="#518761" stopOpacity=".01" />
        </linearGradient>
        <linearGradient id="lightFill" x1="0" y1="0" x2="0" y2="1">
          <stop offset="0%" stopColor="#dfad57" stopOpacity=".14" />
          <stop offset="95%" stopColor="#dfad57" stopOpacity=".01" />
        </linearGradient>
      </defs>
      {[0, 25, 50, 75, 100].map((tick) => {
        const y = top + plotHeight * (1 - tick / 100);
        return (
          <g key={tick}>
            <line x1={left} x2={width - right} y1={y} y2={y} stroke="#edf0e9" strokeDasharray="3 5" />
            <text x={left - 9} y={y + 3} textAnchor="end" fill="#8b9388" fontSize="10">{tick}</text>
          </g>
        );
      })}
      <path d={soilPaths.area} fill="url(#soilFill)" />
      <path d={lightPaths.area} fill="url(#lightFill)" />
      <path d={soilPaths.line} fill="none" stroke="#548765" strokeWidth="2.5" strokeLinejoin="round" strokeLinecap="round" />
      <path d={lightPaths.line} fill="none" stroke="#d3a14e" strokeWidth="2" strokeLinejoin="round" strokeLinecap="round" />
      {points.map((point) => (
        <g key={point.id}>
          {point.soilY != null && <circle cx={point.x} cy={point.soilY} r="2" fill="#548765"><title>{`${formatTime(point.timestamp)} · Soil ${point.soil}%`}</title></circle>}
          {point.lightY != null && <circle cx={point.x} cy={point.lightY} r="2" fill="#d3a14e"><title>{`${formatTime(point.timestamp)} · Light ${point.light}%`}</title></circle>}
        </g>
      ))}
      {tickIndexes.map((index) => points[index] && (
        <text key={index} x={points[index].x} y={height - 5} textAnchor={index === 0 ? 'start' : index === points.length - 1 ? 'end' : 'middle'} fill="#8b9388" fontSize="10">
            {formatTime(points[index].timestamp, range === '7d' ? { weekday: 'short', hour: 'numeric' } : { hour: 'numeric', minute: '2-digit' })}
        </text>
      ))}
    </svg>
  );
}

function App() {
  const config = useMemo(() => getSensorDeviceConfiguration(), []);
  const demo = !config.configured;
  const [feeds, setFeeds] = useState(() => demo ? makePreviewFeeds() : []);
  const feedsRef = useRef(feeds);
  const [feedError, setFeedError] = useState('');
  const [loading, setLoading] = useState(false);
  const [lastChecked, setLastChecked] = useState(null);
  const [range, setRange] = useState('24h');
  const [refreshKey, setRefreshKey] = useState(0);
  const [historyReady, setHistoryReady] = useState(demo);

  useEffect(() => {
    if (demo) return undefined;

    try {
      const savedFeeds = loadSensorHistory(config.historyKey);
      feedsRef.current = savedFeeds;
      setFeeds(savedFeeds);
    } catch (error) {
      setFeedError(`Could not load saved sensor history: ${error.message}`);
    } finally {
      setHistoryReady(true);
    }
    return undefined;
  }, [config.historyKey, demo]);

  useEffect(() => {
    if (!config.configured || !historyReady) return undefined;

    let active = true;
    let controller;
    let timeoutId;
    let inFlight = false;

    const updateFeeds = async () => {
      if (inFlight) return;
      inFlight = true;
      controller = new AbortController();
      timeoutId = window.setTimeout(() => controller.abort(), FEED_TIMEOUT_MS);
      setLoading(true);
      try {
        const nextSample = await fetchSensorSample(config, controller.signal);
        if (!active) return;
        const nextFeeds = mergeSensorHistory(feedsRef.current, nextSample);
        feedsRef.current = nextFeeds;
        setFeeds(nextFeeds);
        try {
          saveSensorHistory(config.historyKey, nextFeeds);
          setFeedError('');
        } catch (error) {
          setFeedError(`Live readings arrived but could not be saved in this browser: ${error.message}`);
        }
      } catch (error) {
        if (!active) return;
        setFeedError(error.name === 'AbortError'
          ? 'Sensor feed request timed out.'
          : error.message || 'Could not load sensor data.');
      } finally {
        window.clearTimeout(timeoutId);
        if (active) {
          setLastChecked(Date.now());
          setLoading(false);
        }
        inFlight = false;
      }
    };

    updateFeeds();
    const intervalId = window.setInterval(updateFeeds, FEED_INTERVAL_MS);
    return () => {
      active = false;
      controller?.abort();
      window.clearTimeout(timeoutId);
      window.clearInterval(intervalId);
    };
  }, [config, historyReady, refreshKey]);

  const refresh = useCallback(() => setRefreshKey((key) => key + 1), []);
  const latest = feeds.at(-1) ?? null;
  const referenceTime = lastChecked ?? (demo ? latest?.timestamp : null);
  const status = feedStatus(latest, demo, feedError, referenceTime);
  const selectedRange = ranges.find((item) => item.value === range) ?? ranges[1];
  const visibleFeeds = useMemo(() => {
    const cutoff = (referenceTime ?? latest?.timestamp ?? 0) - selectedRange.duration;
    return feeds.filter((feed) => feed.timestamp >= cutoff);
  }, [feeds, latest?.timestamp, referenceTime, selectedRange.duration]);
  const downloadCsv = useCallback(() => {
    if (demo || !visibleFeeds.length) return;

    const blob = new Blob([`\uFEFF${serializeSensorCsv(visibleFeeds)}`], {
      type: 'text/csv;charset=utf-8',
    });
    const url = URL.createObjectURL(blob);
    const link = document.createElement('a');
    link.href = url;
    link.download = `plant-readings-${range}-${new Date().toISOString().replace(/[:.]/g, '-')}.csv`;
    document.body.appendChild(link);
    link.click();
    link.remove();
    window.setTimeout(() => URL.revokeObjectURL(url), 1000);
  }, [demo, range, visibleFeeds]);

  const activeAlerts = latest
    ? ALERTS.filter((alert) => (latest.alerts & alert.bit) !== 0)
    : [];
  const sensorFault = activeAlerts.some((alert) => alert.bit === 16);
  const soilBadge = latest?.soil == null
    ? { label: 'No signal', tone: 'muted' }
    : latest.soil < 30
      ? { label: 'Needs water', tone: 'warn' }
      : latest.soil > 85
        ? { label: 'Too wet', tone: 'warn' }
        : { label: 'Healthy', tone: 'good' };
  const lightBadge = latest?.light == null
    ? { label: 'No signal', tone: 'muted' }
    : latest.light < 25
      ? { label: 'Low light', tone: 'warn' }
      : latest.light > 90
        ? { label: 'Bright', tone: 'good' }
        : { label: 'Optimal', tone: 'good' };
  const growStatus = latest?.growDuty == null
    ? 'Not reported'
    : latest.growDuty > 0
      ? 'Supplemental lighting active'
      : 'Natural light is sufficient';

  return (
    <div className="app-shell">
      <aside className="sidebar">
        <a className="brand" href="#overview" aria-label="Verdant overview">
          <span className="brand-mark"><Icon name="leaf" size={23} /></span>
          <span className="brand-name">verdant<span>.</span><small>PLANT STATION</small></span>
        </a>
        <div className="nav-caption">WORKSPACE</div>
        <nav className="side-nav" aria-label="Main navigation">
          <a className="nav-link selected" href="#overview"><Icon name="gauge" />Overview</a>
          <a className="nav-link" href="#trends"><Icon name="activity" />Sensor trends</a>
          <a className="nav-link" href="#conditions"><Icon name="sprout" />Conditions</a>
          <a className="nav-link" href="#device"><Icon name="wifi" />Device health</a>
        </nav>
        <div className="sidebar-bottom">
          <div className="device-mini">
            <div className="device-mini-icon"><Icon name="sprout" size={18} /></div>
            <div><strong>Plant station</strong><span>Raspberry Pi Pico W</span></div>
            <span className={`device-dot ${status.tone}`} />
          </div>
          <div className="sidebar-foot">SMART GROWING · 01</div>
        </div>
      </aside>

      <main className="main-content" id="overview">
        <header className="topbar">
          <div className="breadcrumb"><span>Workspace</span><span className="crumb-slash">/</span><strong>Overview</strong></div>
          <div className="topbar-right">
            <div className={`connection-pill ${status.tone}`}>
              <span className="status-dot" />
              {status.label}
            </div>
            <button className={`icon-button ${loading ? 'spinning' : ''}`} onClick={refresh} title="Refresh sensor data" aria-label="Refresh sensor data" disabled={loading && !feeds.length}>
              <Icon name="refresh" size={17} />
            </button>
            <span className="topbar-time"><Icon name="clock" size={15} />{lastChecked ? `Synced ${formatAge(lastChecked, lastChecked)}` : demo ? 'Sample feed' : 'Not synced'}</span>
          </div>
        </header>

        <div className="page-wrap">
          <section className="welcome-row">
            <div>
              <div className="eyebrow"><span className="eyebrow-line" />YOUR GROW SPACE</div>
              <h1>Good growing<span>.</span></h1>
              <p className="welcome-copy">A clear view of your plant's environment and care system.</p>
            </div>
            <div className="updated-card">
              <span className="updated-icon"><Icon name="clock" size={17} /></span>
              <div><small>LAST SENSOR UPDATE</small><strong>{latest ? formatTime(latest.timestamp, { hour: 'numeric', minute: '2-digit', second: '2-digit' }) : '--'}</strong></div>
            </div>
          </section>

          {demo && (
            <div className="notice preview-notice" role="status">
              <span className="notice-icon"><Icon name="activity" size={17} /></span>
              <div><strong>Preview data</strong><span>Set <code>VITE_SENSOR_DEVICE_URL</code> in <code>dashboard/.env.local</code> to the Pico W's LAN URL to read its sensors directly.</span></div>
              <span className="preview-tag">DEMO</span>
            </div>
          )}
          {feedError && (
            <div className="notice error-notice" role="alert">
              <span className="notice-icon"><Icon name="alert" size={17} /></span>
              <div><strong>Live feed unavailable</strong><span>{feedError} Showing the last readings received.</span></div>
              <button className="notice-retry" onClick={refresh}>Try again</button>
            </div>
          )}
          {!demo && !feedError && !feeds.length && !loading && (
            <div className="notice preview-notice" role="status">
              <span className="notice-icon"><Icon name="clock" size={17} /></span>
              <div><strong>Waiting for the first reading</strong><span>Check that the Pico W is online and the configured device URL is correct.</span></div>
            </div>
          )}

          <section className="metric-grid" aria-label="Latest sensor readings">
            <MetricCard
              title="Soil moisture"
              icon="drop"
              value={latest?.soil}
              unit="%"
              note={latest?.soil == null ? 'No reading in latest sample' : 'Capacitive probe · ADC0'}
              tone="soil-card"
              progress={latest?.soil}
              badge={soilBadge}
            />
            <MetricCard
              title="Light level"
              icon="sun"
              value={latest?.light}
              unit="%"
              note={latest?.light == null ? 'No reading in latest sample' : 'Si1151 · calibrated'}
              tone="light-card"
              progress={latest?.light}
              badge={lightBadge}
            />
            <MetricCard
              title="Outdoor air"
              icon="thermometer"
              value={latest?.temperature}
              unit="°C"
              decimals={1}
              note={latest?.humidity == null ? 'External DHT22 · GP22' : `${latest.humidity.toFixed(1)}% relative humidity`}
              tone="air-card"
              badge={{ label: latest?.temperature == null ? 'No signal' : 'DHT22', tone: latest?.temperature == null ? 'muted' : 'good' }}
            />
            <MetricCard
              title="Grow light"
              icon="sprout"
              value={latest?.growDuty}
              unit="%"
              note={growStatus}
              tone="grow-card"
              progress={latest?.growDuty}
              badge={{ label: latest?.growDuty > 0 ? 'On' : latest?.growDuty === 0 ? 'Off' : 'Unknown', tone: latest?.growDuty > 0 ? 'good' : 'muted' }}
            />
          </section>

          <section className="content-grid" id="trends">
            <article className="panel trend-panel">
              <div className="panel-heading">
                <div>
                  <div className="panel-kicker">SENSOR HISTORY</div>
                  <h2>Environmental trends</h2>
                  <p>Direct sensor samples recorded by this browser</p>
                </div>
                <div className="trend-actions">
                  <div className="range-tabs" role="group" aria-label="Trend time range">
                    {ranges.map((item) => (
                      <button
                        className={range === item.value ? 'active' : ''}
                        key={item.value}
                        onClick={() => setRange(item.value)}
                        aria-pressed={range === item.value}
                      >
                        {item.label}
                      </button>
                    ))}
                  </div>
                  <button className="export-button" onClick={downloadCsv} disabled={demo || !visibleFeeds.length}>
                    <Icon name="download" size={14} /> Export CSV
                  </button>
                </div>
              </div>
              <div className="chart-legend">
                <span><i className="legend-dot soil-dot" />Soil moisture</span>
                <span><i className="legend-dot light-dot" />Light level</span>
                <span className="legend-unit">PERCENT</span>
              </div>
              <div className="chart-wrap">
                {visibleFeeds.length ? (
                  <SensorChart data={visibleFeeds} range={range} />
                ) : (
                  <div className="empty-chart"><Icon name="activity" size={22} /><span>No samples in this time range.</span></div>
                )}
              </div>
              <div className="chart-footnote"><span><Icon name="clock" size={14} />Reads Pico W every {FEED_INTERVAL_MS / 1000}s · saved locally</span><span>{visibleFeeds.length} samples shown</span></div>
            </article>

            <article className="panel alert-panel" id="conditions">
              <div className="panel-heading compact-heading">
                <div><div className="panel-kicker">PLANT HEALTH</div><h2>Current conditions</h2></div>
                <div className={`alert-count ${activeAlerts.length ? 'has-alerts' : ''}`}>{activeAlerts.length.toString().padStart(2, '0')}</div>
              </div>
              {activeAlerts.length ? (
                <div className="alert-list">
                  {activeAlerts.map((alert) => (
                    <div className="alert-item" key={alert.bit}>
                      <span className="alert-symbol"><Icon name="alert" size={16} /></span>
                      <div><strong>{alert.label}</strong><span>{alert.detail}</span></div>
                    </div>
                  ))}
                </div>
              ) : (
                <div className="healthy-state">
                  <span className="healthy-icon"><Icon name="check" size={19} /></span>
                  <strong>{latest ? 'All clear' : 'No readings yet'}</strong>
                  <span>{latest ? 'No active alerts reported by the station.' : 'Alerts will appear when the station reports.'}</span>
                </div>
              )}
              <div className="threshold-box">
                <span className="threshold-title">CONTROL THRESHOLDS</span>
                <div><span>Dry soil</span><strong>&lt; 30%</strong></div>
                <div><span>Low light</span><strong>&lt; 25%</strong></div>
                <div><span>Grow light on / clear</span><strong>&lt; 5% / &gt; 8%</strong></div>
                <div><span>Low air temperature</span><strong>&lt; 10°C</strong></div>
              </div>
              {sensorFault && <p className="fault-note">The firmware combines air and light sensor failures into one fault bit; check both sensor channels.</p>}
            </article>
          </section>

          <section className="panel channels-panel" id="device">
            <div className="panel-heading channel-heading">
              <div><div className="panel-kicker">CONNECTED HARDWARE</div><h2>Sensor channels</h2></div>
              <span className="sample-age"><Icon name="clock" size={14} />{latest ? `Latest sample ${formatAge(latest.timestamp, referenceTime)}` : 'No samples received'}</span>
            </div>
            <div className="channel-grid">
              <div className="channel-item">
                <span className="channel-icon climate"><Icon name="thermometer" size={18} /></span>
                <div className="channel-copy"><strong>Outdoor climate</strong><span>DHT22 · GP22</span></div>
                <div className="channel-reading"><b>{latest?.temperature == null ? '--' : `${latest.temperature.toFixed(1)}°`}</b><span>{latest?.humidity == null ? 'No current sample' : `${latest.humidity.toFixed(1)}% RH`}</span></div>
                <span className={`channel-state ${latest?.temperature == null || latest?.humidity == null ? 'muted' : 'ok'}`}><i />{latest?.temperature == null || latest?.humidity == null ? 'No data' : 'Reporting'}</span>
              </div>
              <div className="channel-item">
                <span className="channel-icon board"><Icon name="thermometer" size={18} /></span>
                <div className="channel-copy"><strong>Board climate</strong><span>On-board DHT11 · GP0</span></div>
                <div className="channel-reading"><b>{latest?.boardTemperature == null ? '--' : `${latest.boardTemperature.toFixed(1)}°`}</b><span>{latest?.boardHumidity == null ? 'No current sample' : `${latest.boardHumidity.toFixed(1)}% RH`}</span></div>
                <span className={`channel-state ${latest?.boardTemperature == null || latest?.boardHumidity == null ? 'muted' : 'ok'}`}><i />{latest?.boardTemperature == null || latest?.boardHumidity == null ? 'No data' : 'Reporting'}</span>
              </div>
              <div className="channel-item">
                <span className="channel-icon soil"><Icon name="drop" size={18} /></span>
                <div className="channel-copy"><strong>Soil moisture</strong><span>ADC0 · {latest?.soilRaw == null ? 'raw unavailable' : `${latest.soilRaw} raw`}</span></div>
                <div className="channel-reading"><b>{latest?.soil == null ? '--' : `${latest.soil}%`}</b><span>Calibrated percentage</span></div>
                <span className={`channel-state ${latest?.soil == null ? 'muted' : 'ok'}`}><i />{latest?.soil == null ? 'No data' : 'Reporting'}</span>
              </div>
              <div className="channel-item">
                <span className="channel-icon light"><Icon name="sun" size={18} /></span>
                <div className="channel-copy"><strong>Ambient light</strong><span>Si1151 · {latest?.lightRaw == null ? 'raw unavailable' : `${latest.lightRaw} raw`}</span></div>
                <div className="channel-reading"><b>{latest?.light == null ? '--' : `${latest.light}%`}</b><span>Calibrated percentage</span></div>
                <span className={`channel-state ${latest?.light == null ? 'muted' : 'ok'}`}><i />{latest?.light == null ? 'No data' : 'Reporting'}</span>
              </div>
            </div>
            <div className="channel-footer"><span><Icon name="wifi" size={15} />Pico W direct sensor API</span><span>{latest ? `Wi-Fi ${latest.wifiConnected ? 'connected' : 'offline'} · MQTT ${latest.mqttConnected ? 'connected' : 'offline'}` : `Polls every ${FEED_INTERVAL_MS / 1000}s`}</span></div>
          </section>

          <footer className="page-footer">
            <span>VERDANT PLANT STATION <span className="footer-divider">·</span> BUILT FOR HEALTHY GROWING</span>
            <span>{status.label}{latest ? ` · Last sample ${formatAge(latest.timestamp, referenceTime)}` : ''}</span>
          </footer>
        </div>
      </main>
    </div>
  );
}

export default App;
