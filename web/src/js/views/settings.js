// Settings: form generated from /api/config. Only changed fields are sent. The device checks them
// (ranges and rules between fields); measurement settings apply when saved, InfluxDB and time
// after a restart. Wi-Fi (tried live there) and the setup hotspot are set on the Network page,
// so their keys are left out.

import { post } from '../api.js';
import { esc, icon, setHtml, toast } from '../dom.js';
import { refreshConfig } from '../live.js';
import { state } from '../store.js';
import { action } from './common.js';

// key: [label, unit, hint]
const HIDDEN = new Set(['wifi_ssid', 'wifi_pass', 'ap_pass']);
const GROUPS = [
  [
    'InfluxDB and time',
    {
      ifx_url: ['Server URL', '', 'For example http://192.168.1.20:8086. An IP address is more reliable than a .local name.'],
      ifx_org: ['Organisation', '', 'Name or ID'],
      ifx_bucket: ['Bucket'],
      ifx_token: ['API token', '', 'Needs write access to the bucket'],
      loc: ['Location tag', '', 'Stored as the loc tag on every point. Also names the setup hotspot: AQI-<tag>-<MAC>'],
      ntp_server: ['NTP server', '', 'Used together with a public fallback server'],
    },
  ],
  [
    'Measurement',
    {
      interval_s: ['Interval', 's', 'One point per interval, aligned to the clock'],
      warmup_s: ['PM sensor warm-up', 's', 'The PMS5003 datasheet asks for at least 30 s'],
      frames: ['Frames averaged'],
      sample_max_s: ['Longest sampling time', 's'],
      pm_every_n: [
        'Measure PM on every Nth point',
        '',
        '1 = every point. Points in between have temperature and humidity only, and the PM sensor stays off for them',
      ],
    },
  ],
  [
    'Temperature and humidity correction (SHT4x)',
    {
      t_offset: ['Temperature offset', '°C', 'How much the sensor reads too warm; subtracted, and the humidity follows (same dew point). Also on the Sensors page'],
      rh_offset: ['Humidity offset', '%', 'How much the humidity still reads too high after that; subtracted'],
    },
  ],
  [
    'Humidity and sensor heater',
    {
      rh_flag: ['Mark points as humid from', '%'],
      rh_skip_on: ['Pause PM from', '%', 'Fog and near-saturated air give wrong PM readings'],
      rh_skip_off: ['Resume PM below', '%'],
      heater_rh: ['Sensor heater threshold', '%'],
      heater_high_for_s: ['Heat after humidity stays high for', 's'],
      heater_repeat_s: ['Heat again at most every', 's'],
      heater_settle_s: ['Settling time after heating', 's'],
    },
  ],
];

// "rh_skip_on" -> "“Pause PM from”" in messages from the device
const LABELS = Object.fromEntries(GROUPS.flatMap(([, keys]) => Object.entries(keys).map(([k, [label]]) => [k, label])));
const KEY_RE = new RegExp(`\\b(${Object.keys(LABELS).join('|')})\\b`, 'g');
const readable = (msg) => {
  const t = msg.replace(KEY_RE, (k) => `“${LABELS[k]}”`);
  return t[0].toUpperCase() + t.slice(1);
};
const fmt = (n) => String(Number(n));

// What the measurement settings mean for the PM sensor, from the values in the form. Same rule as
// the firmware (AppMeasCycle.cpp): the sensor is switched off after each measurement unless the
// next one would switch it on again within pm_min_sleep_s.
const FRAME_S = 1; // the PMS5003 sends about one frame a second; the first one is dropped

function dur(s) {
  s = Math.round(s);
  if (s < 90) return `${s} s`;
  if (s < 3600) return s % 60 ? `${Math.floor(s / 60)} min ${s % 60} s` : `${s / 60} min`;
  const m = Math.round((s % 3600) / 60);
  return m ? `${Math.floor(s / 3600)} h ${m} min` : `${s / 3600} h`;
}

function pmCalc() {
  const box = document.getElementById('cf-pm-calc');
  if (!box) return;
  const v = {};
  for (const key of ['interval_s', 'warmup_s', 'frames', 'sample_max_s', 'pm_every_n']) {
    const el = document.getElementById(`cf-${key}`);
    const k = original(key);
    v[key] = el ? Number(el.value) : NaN;
    if (!el || el.value.trim() === '' || !Number.isFinite(v[key]) || (k && (v[key] < k.min || v[key] > k.max))) {
      box.innerHTML = '';
      return;
    }
  }
  const { interval_s: iv, warmup_s: warm, frames, sample_max_s: smax, pm_every_n: n } = v;
  if (warm + smax + 1 >= iv) {
    box.innerHTML = ''; // the interval field shows that error when saving
    return;
  }
  const on = warm + Math.min(smax, (frames + 1) * FRAME_S);
  const off = n * iv - on;
  const nth = n === 1 ? 'every point' : `every ${n === 2 ? '2nd' : n === 3 ? '3rd' : `${n}th`} point`;
  const minSleep = shownCfg.pm_min_sleep_s ?? 15;
  if (n === 1 && off < minSleep) {
    box.innerHTML = `<div class="banner warn">${icon('warn')}<p><strong>The PM sensor fan will run all the time.</strong> Its break between measurements would be about ${dur(
      off
    )}, and breaks under ${minSleep} s aren't worth switching it off for. To let it rest, use a longer interval, a shorter warm-up or fewer frames, or measure PM on every 2nd point or less often.</p></div>`;
    return;
  }
  box.innerHTML = `<p class="note">PM every ${dur(n * iv)} (${nth}). The PM sensor runs about ${dur(on)} per measurement, then rests about ${dur(
    off
  )}.</p>`;
}

let form = null;
let shownCfg = null; // the config object the form was built from

function field(k, [label, unit, hint] = [k.key]) {
  const id = `cf-${k.key}`;
  if (k.min !== undefined && k.type !== 'str') hint = `${hint ? `${hint}. ` : ''}Allowed: ${fmt(k.min)} to ${fmt(k.max)}${unit ? ` ${unit}` : ''}`;
  const desc = `${hint ? `${id}-h ` : ''}${id}-m`;
  let input;
  if (k.type === 'str' && k.secret) {
    input = `<input type="password" id="${id}" name="${k.key}" maxlength="${k.max}" autocomplete="new-password" aria-describedby="${desc}" placeholder="${
      k.set ? 'Saved (hidden). Type to replace' : 'Not set'
    }">`;
  } else if (k.type === 'str') {
    input = `<input type="text" id="${id}" name="${k.key}" maxlength="${k.max}" value="${esc(k.value)}" spellcheck="false" autocomplete="off" aria-describedby="${desc}">`;
  } else {
    const float = k.type === 'float';
    input = `<input type="number" id="${id}" name="${k.key}" value="${esc(k.value)}" step="${float ? 'any' : 1}"${k.min !== undefined ? ` min="${k.min}" max="${k.max}"` : ''} inputmode="${
      float ? 'decimal' : 'numeric'
    }" aria-describedby="${desc}">`;
  }
  // Always four parts (label, input, hint, message): they line up across a row of fields.
  return `<div class="field"><label for="${id}">${esc(label)}</label><div class="inp">${input}${unit ? `<span>${esc(unit)}</span>` : ''}</div><div class="hint"${
    hint ? ` id="${id}-h"` : ''
  }>${hint ? esc(hint) : ''}</div><div class="msg" id="${id}-m"></div></div>`;
}

function renderForm(cfg) {
  shownCfg = cfg;
  if (!cfg) {
    form.innerHTML = '<p class="note">Loading settings…</p>';
    return;
  }
  const byKey = new Map(cfg.keys.map((k) => [k.key, k]));
  const used = new Set(HIDDEN);
  const when = (keys) => (keys.every((k) => k.live) ? 'Applied when saved' : 'Applied after a restart');
  const group = (title, keys, fields, i) =>
    `<section class="card cfg-group" role="group" aria-labelledby="cf-g${i}"><h2 id="cf-g${i}">${esc(title)}</h2><p class="note">${when(
      keys
    )}</p><div class="cfg-body">${fields.join('')}</div>${
      keys.some((k) => k.key === 'pm_every_n') ? '<div class="cfg-calc" id="cf-pm-calc" aria-live="polite"></div>' : ''
    }</section>`;
  const sets = GROUPS.map(([title, specs], i) => {
    const keys = Object.keys(specs).filter((key) => byKey.has(key));
    keys.forEach((key) => used.add(key));
    const fields = keys.map((key) => field(byKey.get(key), specs[key]));
    return keys.length ? group(title, keys.map((key) => byKey.get(key)), fields, i) : '';
  });
  const other = cfg.keys.filter((k) => !used.has(k.key));
  if (other.length) sets.push(group('Other', other, other.map((k) => field(k)), GROUPS.length));
  form.innerHTML = sets.join('');
  markDirty();
}

function original(key) {
  return shownCfg.keys.find((k) => k.key === key);
}

// Changed fields as { key: value }, or null with the offending field marked.
function changes() {
  const out = {};
  let bad = null;
  for (const el of form.querySelectorAll('input')) {
    const k = original(el.name);
    if (!k) continue;
    if (k.secret) {
      if (el.value !== '') out[k.key] = el.value;
    } else if (k.type === 'str') {
      if (el.value !== k.value) out[k.key] = el.value;
    } else if (el.value.trim() === '' || Number.isNaN(Number(el.value))) {
      setMsg(k.key, 'err', 'Enter a number');
      bad ??= el;
    } else if (k.min !== undefined && (Number(el.value) < k.min || Number(el.value) > k.max)) {
      setMsg(k.key, 'err', `Must be ${fmt(k.min)} to ${fmt(k.max)}`);
      bad ??= el;
    } else if (k.type === 'int' && !Number.isInteger(Number(el.value))) {
      setMsg(k.key, 'err', 'Enter a whole number');
      bad ??= el;
    } else if (Number(el.value) !== Number(k.value)) {
      out[k.key] = el.value.trim();
    }
  }
  if (bad) {
    bad.focus();
    return null;
  }
  return out;
}

function setMsg(key, kind, text) {
  const m = document.getElementById(`cf-${key}-m`);
  const inp = document.getElementById(`cf-${key}`);
  if (!m) return;
  m.className = `msg ${kind}`;
  m.textContent = text;
  if (kind === 'err') inp.setAttribute('aria-invalid', 'true');
  else inp.removeAttribute('aria-invalid');
}

function clearMsgs() {
  for (const m of form.querySelectorAll('.msg')) m.textContent = '';
  for (const i of form.querySelectorAll('[aria-invalid]')) i.removeAttribute('aria-invalid');
}

function markDirty() {
  if (!shownCfg) return;
  let n = 0;
  for (const el of form.querySelectorAll('input')) {
    const k = original(el.name);
    if (!k) continue;
    const changed = k.secret ? el.value !== '' : k.type === 'str' ? el.value !== k.value : Number(el.value) !== Number(k.value);
    el.classList.toggle('changed', changed);
    if (changed) n++;
  }
  setHtml('cf-dirty', n ? `${n} unsaved ${n === 1 ? 'change' : 'changes'}` : '');
  pmCalc();
  document.getElementById('cf-save').disabled = n === 0;
  document.getElementById('cf-revert').disabled = n === 0;
}

function renderBanner(cfg) {
  setHtml(
    'cf-banner',
    cfg?.pending
      ? `<div class="banner">${icon('info')}<p>Saved InfluxDB and time settings take effect after a restart.</p><button class="btn" type="button" id="cf-restart">${icon(
          'power'
        )}Restart now</button></div>`
      : ''
  );
}

async function save(e) {
  e.preventDefault();
  clearMsgs();
  const ch = changes();
  if (!ch) return;
  if (!Object.keys(ch).length) {
    toast('Nothing to save');
    return;
  }
  const btn = document.getElementById('cf-save');
  btn.disabled = true;
  try {
    const r = await post('/api/config', ch);
    const later = Object.keys(ch).some((key) => !original(key)?.live);
    await refreshConfig();
    renderForm(state.config);
    toast(later && r.restart ? 'Saved. InfluxDB and time changes apply after a restart' : 'Saved and applied');
  } catch (err) {
    const errors = err.body?.errors;
    if (errors && Object.keys(errors).length) {
      for (const [key, msg] of Object.entries(errors)) setMsg(key, 'err', readable(msg));
      toast('Nothing saved: fix the marked fields');
    } else {
      toast(`Not saved: ${err.message}`);
    }
    markDirty();
  }
}

async function resetDefaults() {
  const ok = await action(
    '/api/config/defaults',
    'Defaults restored',
    'Reset every setting, including Wi-Fi and InfluxDB, to the firmware defaults? Measurement settings change at once, the rest after a restart; cached points are kept.',
    'Reset'
  );
  if (ok) {
    await refreshConfig();
    renderForm(state.config);
  }
}

export default {
  id: 'settings',
  title: 'Settings',
  icon: 'sliders',
  mount(root) {
    root.innerHTML = `
<div id="cf-banner"></div>
<p class="note" style="margin:0 0 12px">Wi-Fi and the setup hotspot are set on the <a href="#network">Network</a> page. The API token can't be read back; leave it empty to keep the saved one.</p>
<form class="cfg" id="cf" novalidate></form>
<div class="cfg-bar">
  <div class="actions">
    <button class="btn primary" id="cf-save" type="submit" form="cf">${icon('save')}Save</button>
    <button class="btn" id="cf-revert" type="button">${icon('undo')}Undo changes</button>
    <span class="note" id="cf-dirty"></span>
  </div>
  <button class="btn danger" id="cf-defaults" type="button">Reset to defaults</button>
</div>`;
    form = root.querySelector('#cf');
    form.addEventListener('submit', save);
    form.addEventListener('input', markDirty);
    root.querySelector('#cf-revert').addEventListener('click', () => {
      clearMsgs();
      renderForm(shownCfg);
    });
    root.querySelector('#cf-defaults').addEventListener('click', resetDefaults);
    root.querySelector('#cf-banner').addEventListener('click', (e) => {
      if (e.target.closest('#cf-restart'))
        action('/api/reboot', 'Restarting: the page reconnects by itself', 'Restart the device now to apply the saved InfluxDB and time settings?', 'Restart');
    });
    renderForm(state.config);
    if (!state.config) refreshConfig();
  },
  unmount() {
    form = null;
    shownCfg = null;
  },
  update(st) {
    // Build the form once the settings arrive; never rebuild under the user's edits.
    if (st.config && !shownCfg) renderForm(st.config);
    renderBanner(st.config);
  },
};
