// Simulated device API for UI work without hardware. Mirrors the firmware's routes and JSON.
//
// Scenarios (dev.mjs --mock=<name>): ok (default), offline (InfluxDB unreachable, cache grows),
// humid (RH above the PM pause threshold), setup (no Wi-Fi set: hotspot only, clock not set:
// points are held in memory until the clock is set from the browser).
// Wi-Fi: scans list a fixed set of networks; joining works with the password "password123"
// (or none for open networks).
// The measurement cycle runs on the real clock: points at whole minutes, warm-up + sampling
// before each. Firmware upload and restart drop the connection for a few seconds, then the
// "new" firmware runs on trial for 30 s.

const KEYS = [
  ['wifi_ssid', 'str', 32, 'home-iot'],
  ['wifi_pass', 'str', 64, 'secret', true],
  ['ifx_url', 'str', 95, 'http://192.168.1.20:8086'],
  ['ifx_org', 'str', 47, 'home'],
  ['ifx_bucket', 'str', 47, 'env_sensors'],
  ['ifx_token', 'str', 127, 'token', true],
  ['ntp_server', 'str', 63, 'pool.ntp.org'],
  ['loc', 'str', 31, 'outdoor'],
  ['ap_pass', 'str', 63, 'aqi-setup', true],
  // numbers: [key, type, 0, default, false, min, max] (include/AppDefault.h limits)
  ['interval_s', 'int', 0, 60, false, 10, 3600],
  ['warmup_s', 'int', 0, 10, false, 0, 300],
  ['frames', 'int', 0, 5, false, 1, 30],
  ['sample_max_s', 'int', 0, 15, false, 3, 120],
  ['pm_every_n', 'int', 0, 1, false, 1, 60],
  ['rh_flag', 'float', 0, 80, false, 0, 100],
  ['rh_skip_on', 'float', 0, 95, false, 0, 100],
  ['rh_skip_off', 'float', 0, 92, false, 0, 100],
  ['heater_rh', 'float', 0, 80, false, 0, 100],
  ['heater_high_for_s', 'int', 0, 1800, false, 60, 86400],
  ['heater_repeat_s', 'int', 0, 1800, false, 60, 86400],
  ['heater_settle_s', 'int', 0, 20, false, 0, 300],
  ['t_offset', 'float', 0, 0, false, -10, 10],
  ['rh_offset', 'float', 0, 0, false, -20, 20],
];
const DEFAULTS = Object.fromEntries(KEYS.map(([k, , , v]) => [k, v]));
const LIVE = KEYS.filter(([, type]) => type !== 'str').map(([k]) => k); // applied when saved
const AP_LIVE = ['ap_pass']; // network settings that apply when saved (hotspot)
const netOnly = (c) => JSON.stringify(Object.fromEntries(Object.entries(c).filter(([k]) => !LIVE.includes(k) && !AP_LIVE.includes(k))));
const APP_SLOT = 1441792;
const NETS = [
  { ssid: 'home-iot', rssi: -52, ch: 11, auth: 'wpa2', ok: true },
  { ssid: 'Garden-Mesh', rssi: -61, ch: 6, auth: 'wpa2/wpa3', ok: true },
  { ssid: 'Workshop', rssi: -66, ch: 1, auth: 'wpa3', ok: true },
  { ssid: 'CoffeeShop Free', rssi: -71, ch: 1, auth: 'open', ok: true },
  { ssid: 'OfficeCorp', rssi: -74, ch: 11, auth: 'enterprise', ok: false },
  { ssid: 'Neighbour-2.4', rssi: -79, ch: 6, auth: 'wpa2', ok: true },
  { ssid: 'OldRouter', rssi: -86, ch: 3, auth: 'wep', ok: false },
];
const MOCK_PASS = 'password123';
const AP_FALLBACK_S = 120;
const MAC6 = '4C7100';
// SHT4x: the simulated sensor reads this much warm (same dew point as the air), and the
// correction applied with the offsets, as rht_correct() in the firmware.
const SHT_WARM_C = 0.8;
const satVp = (t) => 6.112 * Math.exp((17.62 * t) / (243.12 + t));
const rhAt = (t, rh, t2) => (rh * satVp(t)) / satVp(t2);
function rhtCorrect(t, rh, tOff, rhOff) {
  const tc = t - tOff;
  return [tc, Math.min(100, Math.max(0, (tOff === 0 ? rh : rhAt(t, rh, tc)) - rhOff))];
}
// Setup hotspot name, as the firmware builds it: AQI-<loc>-<MAC6>, loc cut to fit 32 characters.
const apSsid = (loc) => {
  const tag = loc.replace(/[^A-Za-z0-9_-]+/g, '-').replace(/^-+/, '').slice(0, 32 - 4 - 1 - 6).replace(/-+$/, '');
  return tag ? `AQI-${tag}-${MAC6}` : `AQI-${MAC6}`;
};
const AP_CLOSE_DELAY_S = 60;
const JOIN_TIMEOUT_S = 25;
const RECORD_BYTES = 39;

export function createMock(scenario = 'ok') {
  let active = { ...DEFAULTS, ...(scenario === 'setup' ? { wifi_ssid: '', wifi_pass: '' } : {}) }; // what the "running" firmware uses
  let edited = { ...active }; // saved, applied after restart
  let bootAt = Date.now();
  let boot = 7;
  let downUntil = 0; // restarting: connections are dropped
  let fw = '0.1.0';
  let running = 'app0';
  let slotState = 'undefined';
  let update = 'none';
  let trialEnd = 0;

  const logs = [];
  let logSeq = 0;
  const sse = new Set();

  const sim = {
    phase: 'idle',
    phaseAt: Date.now(),
    cyc: null,
    seq: 0,
    sched: 0,
    next: 0,
    measureReq: false,
    pmPaused: scenario === 'humid',
    pmOnAt: 0,
    point: null,
    pmErr: 0,
    rhSkip: 0,
    heaterPulses: 0,
    frames: 0,
    wakes: 0,
  };
  const up = {
    live: 0,
    from_cache: 0,
    to_cache: 0,
    dropped: 0,
    errors: 0,
    last: '',
    status: 0,
    msg: '',
    okAt: 0,
    ms: 0,
    retryAt: 0,
    held: 0,
    records: 0,
    capacity: 1048576,
    dropped_full: 0,
    dropped_corrupt: 0,
  };
  const clk = { valid: scenario !== 'setup', offsetMs: 0, source: scenario === 'setup' ? '' : 'ntp', syncs: scenario === 'setup' ? 0 : 1, last: 0 };
  const wifi = {
    up: !!active.wifi_ssid,
    upAt: Date.now(),
    downAt: Date.now(),
    apOn: !active.wifi_ssid,
    apForced: false,
    scan: { state: 'idle', startAt: 0, doneAt: 0, nets: [] },
    join: { state: 'idle', ssid: '', error: '', reason: 0, startAt: 0, endAt: 0, outcome: null },
  };
  const env = { pm25: 31, t: 19.5, rh: scenario === 'humid' ? 96 : 66 };

  const uptime = () => (Date.now() - bootAt) / 1000;
  const epoch = () => (clk.valid ? Math.floor((Date.now() + clk.offsetMs) / 1000) : 0);
  const lead = () => (active.warmup_s + active.sample_max_s) * 1000 + 1000;
  const nextSlot = (from) => {
    const iv = active.interval_s * 1000;
    let n = Math.ceil(from / iv) * iv;
    if (n - lead() < from) n += iv;
    return n;
  };
  sim.next = nextSlot(Date.now() + 2000);

  function log(lvl, tag, msg) {
    const line = `[${uptime().toFixed(3).padStart(9)}] ${lvl} ${tag.padEnd(6)} ${msg}`;
    logs.push([++logSeq, line]);
    if (logs.length > 100) logs.shift();
    broadcast('log', line, logSeq);
  }

  function broadcast(event, data, id) {
    for (const res of sse) res.write(`${id ? `id: ${id}\n` : ''}event: ${event}\ndata: ${data}\n\n`);
  }

  function setPhase(p) {
    sim.phase = p;
    sim.phaseAt = Date.now();
  }

  // ---------------- measurement cycle ----------------

  function begin(manual) {
    const now = Date.now();
    sim.cyc = { seq: ++sim.seq, manual, slot: manual ? now : sim.next, pm: 'pending', frames: 0 };
    if (!manual) {
      sim.next += active.interval_s * 1000;
      sim.cyc.planned = sim.sched++ % active.pm_every_n === 0;
    } else sim.cyc.planned = true;
    log('I', 'cycle', `#${sim.seq} start (${manual ? 'manual' : 'scheduled'}, point in ${((sim.cyc.slot - now) / 1000).toFixed(1)} s, PM planned)`);
    setPhase('rht-pre-read');
  }

  function drift() {
    env.pm25 = Math.max(2, env.pm25 + (Math.random() - 0.5) * 6);
    env.t += (Math.random() - 0.5) * 0.3;
    if (scenario !== 'humid') env.rh = Math.min(90, Math.max(40, env.rh + (Math.random() - 0.5) * 2));
  }

  function finish() {
    const c = sim.cyc;
    drift();
    const rawT = env.t + SHT_WARM_C;
    sim.raw = { t: rawT, rh: Math.min(100, rhAt(env.t, env.rh, rawT)) };
    const [t, rh] = rhtCorrect(sim.raw.t, sim.raw.rh, active.t_offset, active.rh_offset);
    const a = 17.62;
    const b = 243.12;
    const g = Math.log(rh / 100) + (a * t) / (b + t);
    const pm25 = Math.round(env.pm25);
    const pm =
      c.pm === 'ok'
        ? {
            pm1: Math.round(pm25 * 0.65),
            pm25,
            pm10: Math.round(pm25 * 1.3),
            pm1c: Math.round(pm25 * 0.95),
            pm25c: Math.round(pm25 * 1.45),
            pm10c: Math.round(pm25 * 1.6),
            n03: Math.round(pm25 * 52),
            n05: Math.round(pm25 * 40),
            n10: Math.round(pm25 * 9),
            n25: Math.round(pm25 * 0.6),
            n50: Math.round(pm25 * 0.05),
            n100: 0,
            frames: c.frames,
          }
        : null;
    sim.point = {
      seq: c.seq,
      tsMs: c.slot,
      manual: c.manual,
      pm_state: c.pm,
      pm,
      t: +t.toFixed(2),
      rh: +rh.toFixed(1),
      dp: +((b * g) / (a - g)).toFixed(1),
      rh_hi: rh >= active.rh_flag,
      vbat: 4.12,
    };
    if (c.pm === 'skip_rh') sim.rhSkip++;
    setPhase('idle');
    sim.cyc = null;
    log('I', 'cycle', `#${c.seq} done: pm2.5 ${pm ? pm.pm25 : '-'} ug/m3, t ${t.toFixed(1)} C, rh ${rh.toFixed(1)} %`);
    broadcast('point', JSON.stringify(pointJson()));
    if (!clk.valid) {
      up.held++;
      log('I', 'uplink', `clock not set yet, holding point (${up.held} held)`);
    } else write(1);
  }

  function step() {
    const now = Date.now();
    const inPhase = now - sim.phaseAt;
    const c = sim.cyc;
    switch (sim.phase) {
      case 'idle':
        if (sim.newCfg) {
          Object.assign(active, sim.newCfg);
          sim.newCfg = null;
          sim.next = nextSlot(now);
          log('I', 'cycle', 'settings changed');
          log('I', 'cycle', `interval ${active.interval_s}s, warm-up ${active.warmup_s}s, ${active.frames} frames (max ${active.sample_max_s}s), PM every ${active.pm_every_n} cycle(s)`);
          log('I', 'cycle', `aligned to clock, next point in ${((sim.next - now) / 1000).toFixed(1)} s`);
        }
        if (now >= sim.next - lead()) begin(false);
        else if (sim.measureReq) {
          sim.measureReq = false;
          begin(true);
        }
        break;
      case 'rht-pre-read':
        if (inPhase < 30) break;
        if (sim.pmPaused) {
          c.pm = 'skip_rh';
          setPhase('wait-slot');
        } else if (!c.planned) {
          c.pm = 'skip_sched';
          setPhase('wait-slot');
        } else {
          sim.pmOnAt = now;
          sim.wakes++;
          log('D', 'pms', 'on');
          c.pm = 'running';
          setPhase('pm-warmup');
        }
        break;
      case 'pm-warmup':
        if (inPhase >= active.warmup_s * 1000) setPhase('pm-sample');
        break;
      case 'pm-sample': {
        const f = Math.min(active.frames, Math.floor(inPhase / 1050));
        if (f > c.frames) {
          c.frames = f;
          sim.frames++;
          log('D', 'pms', `frame ${f}: pm2.5 atm=${Math.round(env.pm25)}`);
        }
        if (c.frames >= active.frames || inPhase >= active.sample_max_s * 1000) {
          c.pm = 'ok';
          sim.pmOnAt = 0;
          log('D', 'pms', 'off');
          setPhase('wait-slot');
        }
        break;
      }
      case 'wait-slot':
        if (now >= c.slot) setPhase('rht-final-read');
        break;
      case 'rht-final-read':
        if (inPhase >= 30) finish();
        break;
      case 'rht-heater':
        if (inPhase >= 1200) setPhase('idle');
        break;
    }

    if (up.records && wifi.up && up.last !== 'retry' && scenario !== 'offline' && now >= up.retryAt) drain();
    wifiStep(now);
    if (update === 'pending' && now >= trialEnd) {
      update = 'confirmed';
      slotState = 'valid';
      log('I', 'update', `firmware ${fw} confirmed`);
    }
  }

  // ---------------- uplink ----------------

  function write(n) {
    const now = Date.now();
    if (!wifi.up) {
      // station down: straight to the cache, no write attempt
      up.to_cache += n;
      up.records += n;
      return;
    }
    if (scenario === 'offline') {
      up.errors++;
      up.to_cache += n;
      up.records += n;
      up.last = 'retry';
      up.status = -1;
      up.msg = 'connect 192.168.1.20:8086 failed';
      up.ms = 4000;
      up.retryAt = now + 20000;
      log('W', 'influx', `write failed: retry, status -1 ${up.msg} (${up.records} cached)`);
      return;
    }
    up.live += n;
    up.last = 'ok';
    up.status = 204;
    up.msg = '';
    up.okAt = now;
    up.ms = 30 + Math.round(Math.random() * 40);
    log('D', 'influx', `write ok in ${up.ms} ms (live ${up.live})`);
  }

  function drain() {
    const n = Math.min(100, up.records);
    up.records -= n;
    up.from_cache += n;
    up.okAt = Date.now();
    up.retryAt = Date.now() + 1500;
    log('D', 'influx', `sent ${n} cached record(s), ${up.records} left`);
  }

  // ---------------- Wi-Fi ----------------

  function wifiStep(now) {
    const sc = wifi.scan;
    if (sc.state === 'running' && now - sc.startAt >= 3000) {
      sc.state = 'done';
      sc.doneAt = now;
      sc.nets = NETS.map((n) => ({ ...n, rssi: n.rssi - Math.round(Math.random() * 4) }));
      log('I', 'net', `scan: ${sc.nets.length} network(s)`);
    }
    const j = wifi.join;
    if (j.state === 'trying' && now - j.startAt >= j.outcome.after) {
      j.endAt = now;
      if (j.outcome.ok) {
        j.state = 'ok';
        active.wifi_ssid = edited.wifi_ssid = j.ssid;
        wifi.up = true;
        wifi.upAt = now;
        log('I', 'net', `joined "${j.ssid}", saved`);
      } else {
        j.state = 'failed';
        j.error = j.outcome.error;
        j.reason = j.outcome.reason;
        wifi.up = !!active.wifi_ssid;
        if (wifi.up) wifi.upAt = now;
        log('W', 'net', `could not join "${j.ssid}": ${j.error} (reason ${j.reason}), back to "${active.wifi_ssid}"`);
      }
    }
    const busy = sc.state === 'running' || j.state === 'trying';
    if (!active.wifi_ssid && !wifi.apOn) wifi.apOn = true;
    if (wifi.up && wifi.apOn && !wifi.apForced && !busy && now - wifi.upAt >= AP_CLOSE_DELAY_S * 1000) {
      wifi.apOn = false;
      log('I', 'net', 'setup hotspot closed');
    }
    if (!wifi.up && active.wifi_ssid && !wifi.apOn && now - wifi.downAt >= AP_FALLBACK_S * 1000) wifi.apOn = true;
  }

  function wifiJson() {
    const now = Date.now();
    const j = wifi.join;
    const closeIn = wifi.apOn && !wifi.apForced && wifi.up ? Math.max(1, AP_CLOSE_DELAY_S - Math.floor((now - wifi.upAt) / 1000)) : 0;
    return {
      host: 'aqi-4c7100',
      sta: {
        ssid: active.wifi_ssid,
        up: wifi.up,
        ip: wifi.up ? '192.168.1.61' : '',
        rssi: wifi.up ? -55 : 0,
        ch: wifi.up ? 11 : 0,
        down_s: wifi.up ? 0 : Math.floor((now - wifi.downAt) / 1000),
      },
      ap: {
        on: wifi.apOn,
        forced: wifi.apForced,
        ssid: apSsid(active.loc),
        ip: wifi.apOn ? '192.168.4.1' : '',
        clients: wifi.apOn && scenario === 'setup' ? 1 : 0,
        close_in_s: closeIn,
        fallback_s: AP_FALLBACK_S,
        close_delay_s: AP_CLOSE_DELAY_S,
        retry_s: wifi.apOn && scenario === 'setup' ? 180 : 30,
      },
      join: {
        state: j.state,
        ssid: j.ssid,
        error: j.state === 'failed' ? j.error : '',
        reason: j.state === 'idle' ? 0 : j.reason,
        elapsed_s: j.state === 'idle' ? 0 : Math.floor(((j.endAt || now) - j.startAt) / 1000),
        timeout_s: JOIN_TIMEOUT_S,
      },
      scan: { state: wifi.scan.state, age_s: wifi.scan.doneAt ? Math.floor((now - wifi.scan.doneAt) / 1000) : 0, nets: wifi.scan.state === 'idle' ? [] : wifi.scan.nets },
    };
  }

  function wifiJoin(params) {
    const ssid = params.get('ssid') ?? '';
    const pass = params.get('pass') ?? '';
    if (!ssid || ssid.length > 32 || (pass.length > 0 && pass.length < 8) || pass.length > 64)
      return [400, { ok: false, error: 'network name must be 1 to 32 characters, password empty or 8 to 64' }];
    if (wifi.scan.state === 'running' || wifi.join.state === 'trying')
      return [409, { ok: false, error: 'a scan or connection attempt is already running' }];
    const net = NETS.find((n) => n.ssid === ssid);
    let outcome;
    if (!net) outcome = { ok: false, after: 6000, error: 'not_found', reason: 201 };
    else if (!net.ok) outcome = { ok: false, after: 5000, error: 'security', reason: 211 };
    else if (net.auth !== 'open' && pass !== MOCK_PASS) outcome = { ok: false, after: 5000, error: 'auth', reason: 15 };
    else outcome = { ok: true, after: 4000 };
    wifi.join = { state: 'trying', ssid, error: '', reason: 0, startAt: Date.now(), endAt: 0, outcome };
    wifi.up = false;
    wifi.downAt = Date.now();
    log('I', 'web', `join "${ssid}" requested`);
    return [200, { ok: true }];
  }

  // ---------------- JSON ----------------

  function pointJson() {
    const p = sim.point;
    if (!p) return null;
    const { tsMs, ...rest } = p;
    return { ...rest, ts: Math.floor(tsMs / 1000), age_s: Math.floor((Date.now() - tsMs) / 1000) };
  }

  function status() {
    const now = Date.now();
    const c = sim.cyc;
    const inCycle = !!c;
    const cycle = {
      phase: sim.phase,
      phase_s: +((now - sim.phaseAt) / 1000).toFixed(1),
      next_s: +((sim.next - now) / 1000).toFixed(1),
      active: sim.phase !== 'idle',
      in_cycle: inCycle,
      interval_s: active.interval_s,
      warmup_s: active.warmup_s,
      sample_max_s: active.sample_max_s,
      frames_target: active.frames,
      cycles: sim.seq,
      pm_err: sim.pmErr,
      rh_skip: sim.rhSkip,
      pm_paused: sim.pmPaused,
      rh_high_s: env.rh >= active.heater_rh ? Math.floor(uptime()) : 0,
    };
    if (inCycle) Object.assign(cycle, { manual: c.manual, point_s: +((c.slot - now) / 1000).toFixed(1), pm: c.pm, frames: c.frames });
    return {
      dev: {
        id: 'e465b84c7100',
        loc: active.loc,
        host: 'aqi-4c7100',
        fw,
        boot,
        uptime_s: Math.floor(uptime()),
        heap: 121000 + Math.round(Math.random() * 3000),
        heap_min: 118200,
        update,
        cfg_pending: netOnly(active) !== netOnly(edited),
      },
      net: {
        up: wifi.up,
        ssid: active.wifi_ssid,
        ip: wifi.up ? '192.168.1.61' : '',
        rssi: wifi.up ? -55 - Math.round(Math.random() * 4) : 0,
        connects: 1,
        down_s: wifi.up ? 0 : Math.floor((now - wifi.downAt) / 1000),
        ap: wifi.apOn,
        ap_forced: wifi.apForced,
        ap_ip: wifi.apOn ? '192.168.4.1' : '',
      },
      time: { valid: clk.valid, epoch: epoch(), syncs: clk.syncs, source: clk.source, last_sync: clk.last, drift_max_s: 30, ntp_every_s: 3600 },
      bat: { v: 4.12, pct: 92 },
      cycle,
      sensors: {
        rht: {
          present: true,
          serial: 324116582,
          heater_pulses: sim.heaterPulses,
          heater_cooldown_s: 0,
          t_offset: active.t_offset,
          rh_offset: active.rh_offset,
          raw_t: sim.raw ? +sim.raw.t.toFixed(2) : null,
          raw_rh: sim.raw ? +sim.raw.rh.toFixed(2) : null,
        },
        pm: { on: !!sim.pmOnAt, on_s: sim.pmOnAt ? +((now - sim.pmOnAt) / 1000).toFixed(1) : 0, wakes: sim.wakes, frames: sim.frames, checksum_errors: 0, length_errors: 0 },
      },
      point: pointJson(),
      uplink: {
        live: up.live,
        from_cache: up.from_cache,
        to_cache: up.to_cache,
        dropped: up.dropped,
        errors: up.errors,
        last: up.last,
        status: up.status,
        msg: up.msg,
        ok_age_s: up.okAt ? Math.floor((now - up.okAt) / 1000) : null,
        ms: up.ms,
        retry_s: up.last === 'retry' ? Math.max(0, Math.ceil((up.retryAt - now) / 1000)) : 0,
        held: up.held,
      },
      cache: {
        ok: true,
        records: up.records,
        bytes: up.records * RECORD_BYTES,
        capacity: up.capacity,
        dropped_full: up.dropped_full,
        dropped_corrupt: up.dropped_corrupt,
      },
    };
  }

  function sys() {
    return {
      fw,
      sdk: 'v5.5.6-436-ga45de8ccca1',
      uptime_s: Math.floor(uptime()),
      reset: update === 'none' ? 'power-on' : 'software',
      chip: { model: 'ESP32-D0WD-V3', rev: 301, cores: 2, mhz: 240 },
      heap: { size: 292840, free: 121500, min: 118200, max_block: 81908 },
      flash: { size: 4194304, app_used: 1205872, app_slot: APP_SLOT, running, next: running === 'app0' ? 'app1' : 'app0', state: slotState },
      fs: { total: 1179648, used: 16384 + Math.ceil((up.records * RECORD_BYTES) / 4096) * 4096 },
      net: {
        host: 'aqi-4c7100',
        mac: 'E4:65:B8:4C:71:00',
        sta: wifi.up ? { up: true, ssid: active.wifi_ssid, ip: '192.168.1.61', gw: '192.168.1.1', rssi: -55, ch: 11 } : { up: false },
        ap: wifi.apOn ? { on: true, ip: '192.168.4.1', clients: scenario === 'setup' ? 1 : 0 } : { on: false },
      },
      event_clients: sse.size,
    };
  }

  function config() {
    return {
      pending: netOnly(active) !== netOnly(edited),
      pm_min_sleep_s: 15,
      keys: KEYS.map(([key, type, max, , secret, min, hi]) => {
        if (type === 'str')
          return secret ? { key, type, max, secret: true, set: edited[key] !== '', live: AP_LIVE.includes(key) } : { key, type, max, value: edited[key], live: false };
        return { key, type, value: edited[key], min, max: hi, live: true };
      }),
    };
  }

  // Rules between settings, as config_check() in the firmware: [key, message] or null.
  function checkRules(c) {
    if (c.ap_pass.length < 8 || c.ap_pass.length > 63) return ['ap_pass', 'must have 8 to 63 characters'];
    if (c.rh_skip_off > c.rh_skip_on) return ['rh_skip_off', `must not be above rh_skip_on (${c.rh_skip_on} %)`];
    const lead = c.warmup_s + c.sample_max_s + 1;
    if (lead >= c.interval_s) {
      if (c.interval_s !== active.interval_s) return ['interval_s', `must be longer than warmup_s + sample_max_s + 1 s (${lead} s)`];
      return [c.warmup_s !== active.warmup_s ? 'warmup_s' : 'sample_max_s', `warmup_s + sample_max_s + 1 s must be shorter than interval_s (${c.interval_s} s)`];
    }
    return null;
  }

  // Saved measurement settings: taken over by the cycle when it is idle.
  function saveApp() {
    const app = Object.fromEntries(LIVE.map((k) => [k, edited[k]]));
    if (LIVE.some((k) => app[k] !== active[k])) sim.newCfg = app;
    // Hotspot password: at once; an open hotspot restarts with it.
    if (edited.ap_pass !== active.ap_pass && wifi.apOn) log('I', 'net', 'hotspot settings applied, hotspot restarts with the new password');
    for (const k of AP_LIVE) active[k] = edited[k];
  }

  // Same rules and messages as the firmware.
  function applyConfig(params) {
    const next = { ...edited };
    const errors = {};
    let failed = false;
    let applied = 0;
    for (const [k, v] of params) {
      const spec = KEYS.find((x) => x[0] === k);
      if (!spec) {
        errors[k] = 'unknown key';
        failed = true;
        continue;
      }
      const [, type, max, , , lo, hi] = spec;
      if (type === 'str') {
        if (v.length > max) {
          errors[k] = 'invalid value';
          failed = true;
          continue;
        }
        next[k] = v;
      } else if (type === 'int') {
        if (!/^\d+$/.test(v)) {
          errors[k] = 'invalid value';
          failed = true;
          continue;
        }
        if (Number(v) < lo || Number(v) > hi) {
          errors[k] = `must be ${lo} to ${hi}`;
          failed = true;
          continue;
        }
        next[k] = Number(v);
      } else {
        const f = Number(v);
        if (v.trim() === '' || !Number.isFinite(f)) {
          errors[k] = 'invalid value';
          failed = true;
          continue;
        }
        if (f < lo || f > hi) {
          errors[k] = `must be ${lo} to ${hi}`;
          failed = true;
          continue;
        }
        next[k] = f;
      }
      applied++;
    }
    if (!failed && applied) {
      const bad = checkRules(next);
      if (bad) {
        errors[bad[0]] = bad[1];
        failed = true;
      }
    }
    if (!failed && applied) {
      edited = next;
      saveApp();
      const pend = netOnly(active) !== netOnly(edited);
      log('I', 'web', `${applied} setting(s) saved${pend ? '; network settings apply after reboot' : ', applied'}`);
    } else if (failed) log('W', 'web', 'settings rejected, nothing changed');
    const body = { errors, ok: !failed && applied > 0, applied: failed ? 0 : applied, saved: !failed && applied > 0 };
    body.pending = body.restart = netOnly(active) !== netOnly(edited);
    if (!applied && !failed) body.error = 'no settings in request (form-encoded key=value expected)';
    return [failed || !applied ? 400 : 200, body];
  }

  // ---------------- restart ----------------

  function restart(afterUpdate) {
    setTimeout(() => {
      for (const res of sse) res.destroy();
      sse.clear();
      downUntil = Date.now() + 5000;
      setTimeout(() => {
        bootAt = Date.now();
        boot++;
        active = { ...edited };
        Object.assign(wifi, { up: !!active.wifi_ssid, upAt: Date.now(), downAt: Date.now(), apOn: !active.wifi_ssid, apForced: false });
        wifi.scan = { state: 'idle', startAt: 0, doneAt: 0, nets: [] };
        wifi.join = { state: 'idle', ssid: '', error: '', reason: 0, startAt: 0, endAt: 0, outcome: null };
        logs.length = 0;
        logSeq = 0;
        sim.phase = 'idle';
        sim.cyc = null;
        sim.next = nextSlot(Date.now() + 2000);
        if (afterUpdate) {
          running = running === 'app0' ? 'app1' : 'app0';
          slotState = 'pending-verify';
          update = 'pending';
          trialEnd = Date.now() + 33000;
          fw = fw.replace(/\d+$/, (n) => String(Number(n) + 1));
        } else if (update !== 'none') update = 'none';
        log('I', 'cfg', `loaded from NVS (boot ${boot})`);
        log('I', 'web', 'listening on port 80, http://aqi-4c7100.local/');
        if (afterUpdate) log('W', 'update', `new firmware ${fw} on trial: kept after 30 s of Wi-Fi, else rolled back`);
      }, 5000);
    }, 1000);
  }

  // ---------------- HTTP ----------------

  setInterval(step, 100);
  setInterval(() => broadcast('status', JSON.stringify(status())), 2000);
  log('I', 'web', 'listening on port 80, http://aqi-4c7100.local/');

  const json = (res, code, body) => {
    res.writeHead(code, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' });
    res.end(JSON.stringify(body));
  };
  const ok = (res) => json(res, 200, { ok: true });

  async function readBody(req) {
    const chunks = [];
    for await (const c of req) chunks.push(c);
    return Buffer.concat(chunks);
  }

  return async function handle(req, res) {
    if (Date.now() < downUntil) {
      req.socket.destroy(); // like a device that is restarting
      return;
    }
    const url = new URL(req.url, 'http://x');
    const route = `${req.method} ${url.pathname}`;
    switch (route) {
      case 'GET /api/status':
        return json(res, 200, status());
      case 'GET /api/sys':
        return json(res, 200, sys());
      case 'GET /api/config':
        return json(res, 200, config());
      case 'POST /api/config': {
        const [code, body] = applyConfig(new URLSearchParams((await readBody(req)).toString()));
        return json(res, code, body);
      }
      case 'POST /api/config/defaults':
        edited = { ...DEFAULTS };
        saveApp();
        log('I', 'web', `settings reset to defaults${netOnly(active) !== netOnly(edited) ? '; network settings apply after reboot' : ', applied'}`);
        return ok(res);
      case 'GET /api/logs': {
        const from = Number(url.searchParams.get('from') || 0);
        const first = logs.length ? logs[0][0] : logSeq + 1;
        const lines = logs.filter(([s]) => s >= from).slice(0, 50);
        const next = lines.length ? lines[lines.length - 1][0] + 1 : Math.max(from, first);
        return json(res, 200, { first, lines, next, more: next <= logSeq });
      }
      case 'GET /api/events':
        res.writeHead(200, { 'Content-Type': 'text/event-stream', 'Cache-Control': 'no-cache', Connection: 'keep-alive' });
        res.write('retry: 2000\n\n');
        sse.add(res);
        req.on('close', () => sse.delete(res));
        return;
      case 'POST /api/measure':
        log('I', 'web', 'manual measurement requested');
        sim.measureReq = true;
        return ok(res);
      case 'POST /api/heater':
        log('I', 'web', 'heater pulse requested');
        if (sim.phase === 'idle') {
          sim.heaterPulses++;
          setPhase('rht-heater');
        }
        return ok(res);
      case 'POST /api/cache/flush':
        log('I', 'web', 'cache flush requested');
        if (scenario !== 'offline' && up.records) up.retryAt = 0;
        return ok(res);
      case 'POST /api/cache/clear':
        log('W', 'web', 'cache clear requested');
        up.records = 0;
        return ok(res);
      case 'GET /api/wifi':
        return json(res, 200, wifiJson());
      case 'POST /api/wifi/scan':
        if (wifi.scan.state === 'running' || wifi.join.state === 'trying')
          return json(res, 409, { ok: false, error: 'a scan or connection attempt is already running' });
        wifi.scan = { ...wifi.scan, state: 'running', startAt: Date.now() };
        return ok(res);
      case 'POST /api/wifi/join': {
        const [code, body] = wifiJoin(new URLSearchParams((await readBody(req)).toString()));
        return json(res, code, body);
      }
      case 'POST /api/wifi/ap': {
        const on = new URLSearchParams((await readBody(req)).toString()).get('on');
        if (on !== '0' && on !== '1') return json(res, 400, { ok: false, error: 'on must be 0 or 1' });
        if (on === '0' && wifi.apForced && wifi.up) wifi.apOn = false; // turned off while connected: closes now
        wifi.apForced = on === '1';
        if (wifi.apForced) wifi.apOn = true;
        log('I', 'net', `setup hotspot ${wifi.apForced ? 'turned on (stays on until turned off or restart)' : 'back to automatic'}`);
        return ok(res);
      }
      case 'POST /api/time': {
        const q = new URLSearchParams((await readBody(req)).toString());
        const ms = Number(q.get('ms'));
        if (!Number.isInteger(ms) || ms < 1704067200000 || ms > 4102444800000)
          return json(res, 400, { ok: false, error: 'time out of range' });
        const before = clk.valid ? Date.now() + clk.offsetMs : 0;
        const off = before ? before - ms : 0;
        if (q.get('auto') === '1' && before && Math.abs(off) <= 30000) return json(res, 200, { ok: true, applied: false, offset_ms: off });
        Object.assign(clk, { valid: true, offsetMs: ms - Date.now(), source: 'manual', syncs: clk.syncs + 1, last: Math.floor(ms / 1000) });
        log('I', 'time', before ? `clock set from a browser, it was off by ${(off / 1000).toFixed(1)} s` : 'clock set from a browser (was not set)');
        if (up.held) {
          log('I', 'uplink', `clock set, sending ${up.held} held point(s)`);
          write(up.held);
          up.held = 0;
        }
        return json(res, 200, { ok: true, applied: true, offset_ms: off });
      }
      case 'POST /api/factory-reset':
        log('W', 'web', 'factory reset requested');
        log('W', 'app', 'factory reset: deleting stored settings (cached points are kept)');
        edited = { ...DEFAULTS };
        ok(res);
        restart(false);
        return;
      case 'POST /api/reboot':
        ok(res);
        restart(false);
        return;
      case 'POST /api/ota': {
        const body = await readBody(req);
        const i = body.indexOf(Buffer.from([0xe9])); // multipart preamble ends right before the image
        if (i < 0) return json(res, 400, { ok: false, error: 'begin: Wrong Magic Byte' });
        await new Promise((r) => setTimeout(r, 800));
        json(res, 200, { ok: true, bytes: body.length - i, reboot: true });
        restart(true);
        return;
      }
      default:
        return json(res, 404, { ok: false, error: 'not found' });
    }
  };
}
