// Overview: AQI tile, latest readings, measurement cycle with "Measure now", PM details.

import { inkOn, pm25Aqi } from '../aqi.js';
import { post } from '../api.js';
import { badge, esc, icon, setHtml, toast } from '../dom.js';
import { DASH, ago, clock, duration, int, num } from '../format.js';
import { refreshStatus } from '../live.js';
import { sinceStatus, state } from '../store.js';
import { cfgValue, clockDiff, setClockFromBrowser } from './common.js';

const CLOCK_WARN_S = 120; // device and browser clocks this far apart: offer to set it

const STEPS = [
  { id: 'rht-pre-read', label: 'Pre-read' },
  { id: 'pm-warmup', label: 'Warm-up', pm: true },
  { id: 'pm-sample', label: 'Sampling', pm: true },
  { id: 'wait-slot', label: 'Waiting' },
  { id: 'rht-final-read', label: 'Final read' },
];

const PM_NOT_MEASURED = {
  skip_rh: 'Not measured: humidity too high (fog or near saturation)',
  skip_sched: 'Not measured: PM is not scheduled for every point',
  err: 'Not measured: the PM sensor sent no valid data',
};

let requestedAt = 0; // last "Measure now" click

function tile(label, value, unit, extra = '') {
  return `<div class="tile"><div class="k"><span>${esc(label)}</span>${extra}</div><div class="v">${esc(value)}${
    unit ? `<small>${esc(unit)}</small>` : ''
  }</div></div>`;
}

function renderAqi(p, dt) {
  const el = document.getElementById('ov-aqi');
  const lab = '<div class="lab">PM2.5 · US EPA AQI</div>';
  let html;
  let color = null;
  if (!p) {
    html = `${lab}<div class="v">${DASH}</div><div class="sub">Waiting for the first measurement</div>`;
  } else {
    const when = `${p.ts ? `Measured at ${clock(p.ts)}` : 'Measured'}, ${ago(p.age_s + dt)}${p.manual ? ' (manual)' : ''}`;
    if (!p.pm) {
      html = `${lab}<div class="v">${DASH}</div><div class="sub">${esc(PM_NOT_MEASURED[p.pm_state] || 'No PM data')}</div><div class="fine">${esc(when)}</div>`;
    } else {
      const a = pm25Aqi(p.pm.pm25);
      color = a.color;
      html = `${lab}<div class="v">${a.aqi}${a.beyond ? '+' : ''}<small>AQI</small></div>
<div class="cat">${esc(a.name)}</div>
<div class="sub">PM2.5 ${esc(p.pm.pm25)} µg/m³</div>
<div class="fine">${esc(when)}<br>Indicative: from this reading alone. The official AQI uses 24-hour averages.</div>`;
    }
  }
  el.classList.toggle('empty', !p?.pm);
  el.style.setProperty('--c', color || 'var(--panel)');
  el.style.setProperty('--fg', color ? inkOn(color) : 'var(--ink)');
  setHtml('ov-aqi', html);
}

function renderTiles(s) {
  const p = s.point;
  const pm = p?.pm;
  setHtml(
    'ov-tiles',
    [
      tile('PM1.0', pm ? pm.pm1 : DASH, 'µg/m³'),
      tile('PM10', pm ? pm.pm10 : DASH, 'µg/m³'),
      tile('Temperature', num(p?.t, 1), '°C'),
      tile('Humidity', num(p?.rh, 1), '%', p?.rh_hi ? badge('warn', 'High') : ''),
      tile('Dew point', num(p?.dp, 1), '°C'),
      tile('Battery', num(s.bat.v, 2), 'V', s.bat.pct != null ? `<span>${s.bat.pct} %</span>` : ''),
    ].join('')
  );
}

function stepText(c, phaseS) {
  switch (c.phase) {
    case 'rht-pre-read':
      return 'reading humidity';
    case 'pm-warmup':
      return `PM sensor warming up, ${Math.max(0, Math.ceil(c.warmup_s - phaseS))} s left`;
    case 'pm-sample':
      return `sampling, ${c.frames ?? 0} of ${c.frames_target} frames`;
    case 'wait-slot':
      return 'waiting for the point time';
    case 'rht-final-read':
      return 'final reading';
    default:
      return c.phase;
  }
}

function stepProgress(c, phaseS, pointS) {
  switch (c.phase) {
    case 'pm-warmup':
      return phaseS / c.warmup_s;
    case 'pm-sample':
      return (c.frames ?? 0) / c.frames_target;
    case 'wait-slot':
      return phaseS / (phaseS + Math.max(0, pointS ?? 0) || 1);
    default:
      return 0.5;
  }
}

function at(s, dt, inS) {
  const left = duration(Math.max(0, Math.ceil(inS)));
  return s.time.valid ? `at ${clock(s.time.epoch + dt + inS)}, in ${left}` : `in ${left}`;
}

function renderCycle(s, cfg, dt) {
  const c = s.cycle;
  const inCycle = c.in_cycle ?? !['idle', 'rht-heater'].includes(c.phase);
  const phaseS = c.phase_s + dt;
  const pointS = c.point_s != null ? c.point_s - dt : null;
  const nextS = c.next_s - dt;

  let title;
  let sub;
  if (c.phase === 'rht-heater') {
    title = 'Humidity sensor heater pulse';
    sub = 'Removes condensation; the next readings reuse the last values for a few seconds.';
  } else if (!inCycle) {
    title = 'Idle';
    sub = `Next point ${at(s, dt, nextS)}`;
  } else {
    const kind = c.manual ? 'Manual measurement' : 'Measuring';
    title = `${kind}: ${stepText(c, phaseS)}`;
    sub = pointS == null ? '' : pointS > 0.5 ? `Point ${at(s, dt, pointS)}` : 'Point being taken';
  }
  setHtml('ov-phase', esc(title));
  setHtml('ov-next', esc(sub));

  const idx = STEPS.findIndex((x) => x.id === c.phase);
  const pmSkipped = inCycle && (c.pm === 'skip_rh' || c.pm === 'skip_sched');
  setHtml(
    'ov-steps',
    STEPS.map((st, i) => {
      let cls = '';
      let w = 0;
      if (inCycle && st.pm && pmSkipped) cls = 'skip';
      else if (inCycle && i < idx) cls = 'done';
      else if (inCycle && i === idx) {
        cls = 'cur';
        w = Math.min(100, Math.max(4, stepProgress(c, phaseS, pointS) * 100));
      }
      return `<li class="${cls}"${i === idx && inCycle ? ' aria-current="step"' : ''}><i><b${cls === 'cur' ? ` style="width:${w.toFixed(0)}%"` : ''}></b></i>${esc(st.label)}</li>`;
    }).join('')
  );

  const notes = [];
  if (c.pm_paused)
    notes.push(
      `PM is paused while humidity is at or above ${cfgValue(cfg, 'rh_skip_on') ?? '?'} % (fog or near saturation). It resumes at ${cfgValue(cfg, 'rh_skip_off') ?? '?'} %.`
    );
  if (c.rh_high_s > 0)
    notes.push(
      `Humidity has been at or above ${cfgValue(cfg, 'heater_rh') ?? '?'} % for ${duration(c.rh_high_s)}. The sensor heater pulses after ${duration(cfgValue(cfg, 'heater_high_for_s'))}.`
    );
  setHtml('ov-policy', esc(notes.join(' ')));

  const btn = document.getElementById('ov-measure');
  btn.disabled = (inCycle && c.manual) || Date.now() - requestedAt < 4000;
}

function renderTables(p) {
  const pm = p?.pm;
  if (!pm) {
    const msg = `<p class="note">${p ? 'No PM data in the latest point.' : 'No measurement yet.'}</p>`;
    setHtml('ov-pm', msg);
    setHtml('ov-cnt', msg);
    return;
  }
  const rows = [
    ['PM1.0', pm.pm1, pm.pm1c],
    ['PM2.5', pm.pm25, pm.pm25c],
    ['PM10', pm.pm10, pm.pm10c],
  ];
  setHtml(
    'ov-pm',
    `<table><thead><tr><th scope="col">Size</th><th class="r" scope="col">Ambient</th><th class="r" scope="col">Standard (CF=1)</th></tr></thead><tbody>${rows
      .map(([k, a, c]) => `<tr><th scope="row">${k}</th><td class="r">${int(a)}</td><td class="r">${int(c)}</td></tr>`)
      .join('')}</tbody></table><p class="note" style="margin-top:8px">Average of ${esc(pm.frames)} sensor frames.</p>`
  );
  const counts = [
    ['0.3 µm', pm.n03],
    ['0.5 µm', pm.n05],
    ['1.0 µm', pm.n10],
    ['2.5 µm', pm.n25],
    ['5.0 µm', pm.n50],
    ['10 µm', pm.n100],
  ];
  setHtml(
    'ov-cnt',
    `<table><thead><tr><th scope="col">Particles larger than</th><th class="r" scope="col">Count</th></tr></thead><tbody>${counts
      .map(([k, v]) => `<tr><th scope="row">${k}</th><td class="r">${int(v)}</td></tr>`)
      .join('')}</tbody></table>`
  );
}

async function measure() {
  requestedAt = Date.now();
  document.getElementById('ov-measure').disabled = true;
  const running = state.status?.cycle?.in_cycle;
  try {
    await post('/api/measure');
    toast(running ? 'Queued: starts when the current measurement ends' : 'Measurement started');
    refreshStatus();
  } catch (e) {
    requestedAt = 0;
    toast(`Could not start the measurement: ${e.message}`);
  }
}

function renderClock(s, dt) {
  const btn = `<button class="btn" type="button" data-clock>${icon('clock')}Set clock from this browser</button>`;
  let html = '';
  if (!s.time.valid) {
    const held = s.uplink.held;
    html = `<div class="banner warn">${icon('warn')}<p><b>The device clock is not set</b> (no internet time). New points wait in memory${
      held ? ` (${int(held)} now)` : ''
    } until it is, and are lost if the device restarts first.</p>${btn}</div>`;
  } else {
    const d = clockDiff(s, dt);
    if (Math.abs(d) >= CLOCK_WARN_S)
      html = `<div class="banner">${icon('info')}<p>The device clock is ${duration(Math.abs(d))} ${
        d > 0 ? 'ahead of' : 'behind'
      } this browser’s. Point times come from the device clock.</p>${btn}</div>`;
  }
  setHtml('ov-clock', html);
}

function render(st) {
  const s = st.status;
  if (!s) return;
  const dt = sinceStatus();
  renderClock(s, dt);
  renderAqi(s.point, dt);
  renderTiles(s);
  renderCycle(s, st.config, dt);
  renderTables(s.point);
}

export default {
  id: 'overview',
  title: 'Overview',
  icon: 'gauge',
  mount(root) {
    root.innerHTML = `
<div id="ov-clock"></div>
<div class="hero">
  <section class="aqi" id="ov-aqi" aria-label="Air quality"></section>
  <div class="tiles" id="ov-tiles"></div>
</div>
<section class="card">
  <h2>Measurement</h2>
  <div class="row">
    <div><p class="big" id="ov-phase">${DASH}</p><p class="note" id="ov-next"></p></div>
    <button class="btn primary" id="ov-measure" type="button">${icon('play')}Measure now</button>
  </div>
  <ol class="steps" id="ov-steps" aria-label="Measurement steps"></ol>
  <p class="note" id="ov-policy"></p>
</section>
<div class="grid" style="margin-top:14px">
  <section class="card"><h2>Particulate matter · µg/m³</h2><div id="ov-pm"></div></section>
  <section class="card"><h2>Particle counts · per 0.1 L of air</h2><div id="ov-cnt"></div></section>
</div>`;
    root.querySelector('#ov-measure').addEventListener('click', measure);
    root.querySelector('#ov-clock').addEventListener('click', (e) => e.target.closest('[data-clock]') && setClockFromBrowser());
  },
  update: render,
  tick: render,
};
