// Settings: form generated from /api/config. Only changed fields are sent; saved settings apply
// after a restart. Wi-Fi is set on the Network page (tried live there), so its keys are left out.

import { post } from '../api.js';
import { esc, icon, setHtml, toast } from '../dom.js';
import { refreshConfig } from '../live.js';
import { state } from '../store.js';
import { action } from './common.js';

// key: [label, unit, hint]
const HIDDEN = new Set(['wifi_ssid', 'wifi_pass']);
const GROUPS = [
  [
    'InfluxDB and time',
    {
      ifx_url: ['Server URL', '', 'For example http://192.168.1.20:8086. An IP address is more reliable than a .local name.'],
      ifx_org: ['Organisation', '', 'Name or ID'],
      ifx_bucket: ['Bucket'],
      ifx_token: ['API token', '', 'Needs write access to the bucket'],
      loc: ['Location tag', '', 'Stored as the loc tag on every point'],
      ntp_server: ['NTP server', '', 'Used together with a public fallback server'],
    },
  ],
  [
    'Measurement',
    {
      interval_s: ['Interval', 's', 'One point per interval, aligned to the clock'],
      warmup_s: ['PM sensor warm-up', 's', 'The PMS5003 datasheet asks for at least 30 s'],
      frames: ['Frames averaged', '', '1 to 30'],
      sample_max_s: ['Longest sampling time', 's'],
      pm_every_n: ['Measure PM every Nth point', '', '1 = every point; temperature and humidity are always measured'],
      min_sleep_s: ['Shortest PM sensor sleep', 's', 'The fan keeps running if it would sleep for less'],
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

let form = null;
let shownCfg = null; // the config object the form was built from

function field(k, [label, unit, hint] = [k.key]) {
  const id = `cf-${k.key}`;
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
    input = `<input type="number" id="${id}" name="${k.key}" value="${esc(k.value)}" step="${float ? 'any' : 1}" min="0" inputmode="${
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
  const group = (title, fields, i) =>
    `<section class="card cfg-group" role="group" aria-labelledby="cf-g${i}"><h2 id="cf-g${i}">${esc(title)}</h2><div class="cfg-body">${fields.join(
      ''
    )}</div></section>`;
  const sets = GROUPS.map(([title, keys], i) => {
    const fields = Object.entries(keys)
      .filter(([key]) => byKey.has(key))
      .map(([key, spec]) => {
        used.add(key);
        return field(byKey.get(key), spec);
      });
    return fields.length ? group(title, fields, i) : '';
  });
  const other = cfg.keys.filter((k) => !used.has(k.key));
  if (other.length) sets.push(group('Other', other.map((k) => field(k)), GROUPS.length));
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
  document.getElementById('cf-save').disabled = n === 0;
  document.getElementById('cf-revert').disabled = n === 0;
}

function renderBanner(cfg) {
  setHtml(
    'cf-banner',
    cfg?.pending
      ? `<div class="banner">${icon('info')}<p>Saved settings take effect after a restart.</p><button class="btn" type="button" id="cf-restart">${icon(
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
    await refreshConfig();
    renderForm(state.config);
    for (const [key, msg] of Object.entries(r.errors || {})) setMsg(key, 'warn', `Saved, but ${msg}`);
    toast('Saved. Restart to apply');
  } catch (err) {
    const errors = err.body?.errors;
    if (errors && Object.keys(errors).length) {
      for (const [key, msg] of Object.entries(errors)) setMsg(key, 'err', msg[0].toUpperCase() + msg.slice(1));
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
    'Defaults restored. Restart to apply',
    'Reset every setting, including Wi-Fi and InfluxDB, to the firmware defaults? This takes effect after a restart; cached points are kept.',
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
<p class="note" style="margin:0 0 12px">Wi-Fi is set on the <a href="#network">Network</a> page. The API token can't be read back; leave it empty to keep the saved one.</p>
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
        action('/api/reboot', 'Restarting: the page reconnects by itself', 'Restart the device now to apply the saved settings?', 'Restart');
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
