// Sensors: SHT4x (readings, heater pulse, temperature / humidity offsets) and PMS5003.
//
// The offsets are measurement settings (/api/config) that apply from the next reading. There is
// no second sensor to compare with, so the form previews what the latest reading becomes.

import { post } from '../api.js';
import { badge, esc, icon, kv, setHtml, toast } from '../dom.js';
import { DASH, duration, int, num } from '../format.js';
import { refreshConfig } from '../live.js';
import { sinceStatus, state } from '../store.js';
import { action } from './common.js';

const T_LIM = [-10, 10];
const RH_LIM = [-20, 20];

function head(title, b) {
  return `<div class="hd"><h2>${title}</h2>${b}</div>`;
}

// Same as rht_correct() in the firmware: the humidity follows the corrected temperature (same dew
// point), then the humidity offset; kept within 0..100 %.
const satVp = (t) => 6.112 * Math.exp((17.62 * t) / (243.12 + t));
function correct(t, rh, tOff, rhOff) {
  const tc = t - tOff;
  const r = (tOff === 0 ? rh : (rh * satVp(t)) / satVp(tc)) - rhOff;
  return [tc, Math.min(100, Math.max(0, r))];
}

const reading = (t, rh) => (t == null || rh == null ? DASH : `${num(t, 1)} °C, ${num(rh, 1)} %`);

function renderRht(s, dt) {
  const r = s.sensors.rht;
  const p = s.point;
  const corrected = r.t_offset !== 0 || r.rh_offset !== 0;
  setHtml(
    'se-rht',
    head('SHT4x temperature / humidity', r.present ? badge('ok', 'Detected') : badge('err', 'Not found')) +
      kv([
        r.present ? ['Serial number', `0x${r.serial.toString(16).toUpperCase().padStart(8, '0')}`] : null,
        ['Latest reading', p && p.t != null ? `${reading(p.t, p.rh)} (${duration(p.age_s + dt)} ago)` : DASH],
        corrected ? ['As measured', reading(r.raw_t, r.raw_rh)] : null,
        p && p.dp != null ? ['Dew point', `${num(p.dp, 1)} °C`] : null,
        ['Offsets', corrected ? `${num(r.t_offset, 1)} °C, ${num(r.rh_offset, 1)} %` : 'none'],
        ['Heater pulses', int(r.heater_pulses)],
        r.heater_cooldown_s > 0 ? ['Heater available in', duration(r.heater_cooldown_s)] : null,
      ])
  );
  document.getElementById('se-heater').disabled = !r.present || r.heater_cooldown_s > 0;
}

function renderPm(s, dt) {
  const p = s.sensors.pm;
  setHtml(
    'se-pm',
    head('PMS5003 particle sensor', p.on ? badge('info', `Running ${duration(p.on_s + dt)}`) : badge('info', 'Sleeping')) +
      kv([
        ['Frames received', int(p.frames)],
        ['Checksum errors', int(p.checksum_errors)],
        ['Length errors', int(p.length_errors)],
        ['Times woken', int(p.wakes)],
        s.cycle?.pm_paused ? ['PM measurement', 'paused: humidity too high'] : null,
      ])
  );
}

// ---------------- offsets ----------------

// Rebuilt only when the saved offsets change, never under the user's typing.
function renderOffset(s) {
  const box = document.getElementById('se-off');
  if (!box) return;
  const r = s.sensors.rht;
  if (!r.present) {
    box.innerHTML = '';
    box.dataset.sig = '';
    return;
  }
  const sig = JSON.stringify([r.t_offset, r.rh_offset]);
  if (box.dataset.sig !== sig && !box.contains(document.activeElement)) {
    box.dataset.sig = sig;
    box.innerHTML = `<form id="se-off-f" novalidate>
  <h3>Offsets</h3>
  <div class="field"><label for="se-toff">Temperature offset</label><div class="inp"><input type="number" id="se-toff" value="${esc(
    num(r.t_offset, 1)
  )}" min="${T_LIM[0]}" max="${T_LIM[1]}" step="0.1" inputmode="decimal" aria-describedby="se-toff-h se-toff-m"><span>°C</span></div>
  <div class="hint" id="se-toff-h">How much the sensor reads too warm (sun on the shield, heat from the board); subtracted, and the humidity is recomputed for the corrected temperature (same dew point). ${T_LIM[0]} to ${T_LIM[1]} °C.</div><div class="msg err" id="se-toff-m"></div></div>
  <div class="field"><label for="se-rhoff">Humidity offset</label><div class="inp"><input type="number" id="se-rhoff" value="${esc(
    num(r.rh_offset, 1)
  )}" min="${RH_LIM[0]}" max="${RH_LIM[1]}" step="0.1" inputmode="decimal" aria-describedby="se-rhoff-h se-rhoff-m"><span>%</span></div>
  <div class="hint" id="se-rhoff-h">How much the humidity still reads too high after that; subtracted. ${RH_LIM[0]} to ${RH_LIM[1]} %.</div><div class="msg err" id="se-rhoff-m"></div></div>
  <p class="note" id="se-off-prev" aria-live="polite"></p>
  <div class="actions"><button class="btn primary" type="submit">${icon('save')}Save offsets</button><span class="note">Applies from the next reading</span></div>
</form>`;
  }
  preview();
}

function preview() {
  const out = document.getElementById('se-off-prev');
  if (!out) return;
  const r = state.status?.sensors.rht;
  const tOff = Number(document.getElementById('se-toff').value);
  const rhOff = Number(document.getElementById('se-rhoff').value);
  let text = 'No second sensor to compare with: check against a thermometer and hygrometer placed next to the radiation shield.';
  if (r?.raw_t != null && Number.isFinite(tOff) && Number.isFinite(rhOff)) {
    const [t, rh] = correct(r.raw_t, r.raw_rh, tOff, rhOff);
    text = `The last reading, ${reading(r.raw_t, r.raw_rh)} as measured, becomes ${reading(t, rh)} with these offsets. ${text}`;
  }
  if (out.textContent !== text) out.textContent = text;
}

function check(id, [lo, hi], unit) {
  const inp = document.getElementById(id);
  const m = document.getElementById(`${id}-m`);
  const v = Number(inp.value);
  const ok = inp.value.trim() !== '' && Number.isFinite(v) && v >= lo && v <= hi;
  m.textContent = ok ? '' : `Enter a value from ${lo} to ${hi} ${unit}`;
  if (ok) inp.removeAttribute('aria-invalid');
  else inp.setAttribute('aria-invalid', 'true');
  return ok ? Math.round(v * 100) / 100 : null;
}

async function saveOffsets(e) {
  e.preventDefault();
  const r = state.status?.sensors.rht;
  const t = check('se-toff', T_LIM, '°C');
  const rh = check('se-rhoff', RH_LIM, '%');
  if (t == null || rh == null) {
    document.getElementById(t == null ? 'se-toff' : 'se-rhoff').focus();
    return;
  }
  const body = {};
  if (!r || t !== r.t_offset) body.t_offset = String(t);
  if (!r || rh !== r.rh_offset) body.rh_offset = String(rh);
  if (!Object.keys(body).length) {
    toast('Nothing to save');
    return;
  }
  try {
    await post('/api/config', body);
    document.activeElement?.blur();
    document.getElementById('se-off').dataset.sig = '';
    toast('Offsets saved: applied from the next reading');
    refreshConfig();
  } catch (err) {
    const errors = err.body?.errors || {};
    toast(`Not saved: ${errors.t_offset || errors.rh_offset || err.message}`);
  }
}

function render(st) {
  const s = st.status;
  if (!s) return;
  const dt = sinceStatus();
  renderRht(s, dt);
  renderPm(s, dt);
  renderOffset(s);
}

export default {
  id: 'sensors',
  title: 'Sensors',
  icon: 'sensor',
  mount(root) {
    root.innerHTML = `
<div class="grid">
  <section class="card"><div id="se-rht"></div>
    <div class="actions"><button class="btn" id="se-heater" type="button">${icon('flame')}Heater pulse</button></div>
    <p class="note" style="margin-top:8px">Dries the humidity sensor (200 mW for 1 s). The device also does this by itself after long periods of high humidity.</p>
    <div id="se-off" class="off"></div>
  </section>
  <section class="card"><div id="se-pm"></div></section>
</div>`;
    const off = root.querySelector('#se-off');
    off.addEventListener('submit', saveOffsets);
    off.addEventListener('input', preview);
    root.querySelector('#se-heater').addEventListener('click', () => action('/api/heater', 'Heater pulse requested'));
  },
  update: render,
  tick: render,
};
