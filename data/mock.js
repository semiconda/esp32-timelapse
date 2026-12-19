// Mock mode (SPEC §7): a fake device with fake sessions, so the app and the video export are developed
// without the board. Frames are drawn in code onto canvases: images loaded from file:// would taint the canvas.
var TL = window.TL || (window.TL = {});

TL.mock = (function () {
  var TOTAL = 13565952;
  var PRESETS = {
    standard: { w: 800, h: 600, div: 2, bytes: 80000 },
    high: { w: 1600, h: 1200, div: 4, bytes: 240000 },
    full: { w: 2048, h: 1536, div: 4, bytes: 405000 }
  };
  var bootMs = Date.now();
  var clockSet = false;
  var counter = 3;
  var settings = {
    wifi: { mode: 'sta_ap', ssid: 'home', password: '', ap_password: '', fallback_s: 30 },
    capture: { preset: 'standard', interval_s: 5, rotate180: false, mirror: false },
    exposure: { mode: 'auto', k: 0.5, s: 1 / 3, max_exposure_ms: 1000, max_gain_db: 24, mains_hz: 60 },
    tz: { name: 'Asia/Taipei', offset_min: 480 }
  };

  function session(id, name, kind, preset, frames, interval, startUtc, endReason, extra) {
    var p = PRESETS[preset];
    var s = {
      id: id, name: name, kind: kind, state: 'done', end_reason: endReason, preset: preset,
      width: p.w, height: p.h, preview_width: p.w / p.div, preview_height: p.h / p.div,
      interval_s: interval, end: { type: 'none', value: 0 }, tz: { name: 'Asia/Taipei', offset_min: 480 },
      start_utc_ms: startUtc, frames: frames, missed: 0, errors: 0, bytes: frames * p.bytes,
      exposure: JSON.parse(JSON.stringify(settings.exposure)), rotate180: false, mirror: false
    };
    for (var k in extra) s[k] = extra[k];
    return s;
  }

  var sessions = [
    session('s0003', 'Basil on the windowsill', 'plant', 'standard', 75, 300, Date.UTC(2026, 10, 28, 0, 0, 0), 'user', {}),
    session('s0002', 'Clouds at sunset', 'sky', 'standard', 36, 5, Date.UTC(2026, 10, 30, 8, 40, 0), 'duration',
      { end: { type: 'duration', value: 180 } }),
    session('s0001', 'Desk lamp test (flicker)', 'flicker', 'standard', 40, 2, null, 'reboot',
      { reset_reason: 'brownout', missed: 1 })
  ];
  var active = null;  // the running mock session, if any

  function delay(v) { return new Promise(function (r) { setTimeout(function () { r(v); }, 30); }); }
  function fail(msg, status) { var e = new Error(msg); e.status = status; return Promise.reject(e); }
  function clone(o) { return JSON.parse(JSON.stringify(o)); }
  function find(id) { return sessions.filter(function (s) { return s.id === id; })[0]; }
  function used() { return sessions.reduce(function (a, s) { return a + s.bytes; }, 0); }
  function reserve() { return Math.max(256 * 1024, Math.floor(TOTAL * 0.03)); }
  function framesLeft(bytes) { return Math.max(0, Math.floor((TOTAL - used() - reserve()) / bytes)); }

  // advance the running session with the wall clock
  function tick() {
    if (!active) return;
    var elapsed = Date.now() - active.t0;
    var slots = Math.floor(elapsed / (active.interval_s * 1000)) + 1;
    var fit = active.frames + framesLeft(PRESETS[active.preset].bytes);
    var want = Math.min(slots, fit);
    if (active.end.type === 'frames') want = Math.min(want, active.end.value);
    if (active.end.type === 'duration') want = Math.min(want, Math.ceil(active.end.value / active.interval_s));
    active.frames = want;
    active.bytes = want * PRESETS[active.preset].bytes;
    var dueNext = active.t0 + slots * active.interval_s * 1000;
    active.next_due_ms = Math.max(0, dueNext - Date.now());
    active.frames_left = framesLeft(PRESETS[active.preset].bytes);
    active.time_left_s = active.frames_left * active.interval_s;
    var ended = (active.end.type === 'frames' && want >= active.end.value) ||
      (active.end.type === 'duration' && want >= Math.ceil(active.end.value / active.interval_s));
    if (ended) finish(active.end.type);
    else if (want < slots) finish('full');
  }
  function finish(reason) {
    active.state = 'done';
    active.end_reason = reason;
    delete active.next_due_ms; delete active.frames_left; delete active.time_left_s; delete active.t0;
    active = null;
  }

  // ---- drawing ----
  function lcg(seed) { return function () { seed = (seed * 1664525 + 1013904223) >>> 0; return seed / 4294967296; }; }

  function drawPlant(ctx, w, h, growth, light) {
    var g = ctx.createLinearGradient(0, 0, 0, h);
    g.addColorStop(0, 'rgb(' + Math.round(200 * light) + ',' + Math.round(190 * light) + ',' + Math.round(170 * light) + ')');
    g.addColorStop(1, 'rgb(' + Math.round(140 * light) + ',' + Math.round(120 * light) + ',' + Math.round(100 * light) + ')');
    ctx.fillStyle = g;
    ctx.fillRect(0, 0, w, h);
    ctx.fillStyle = 'rgb(' + Math.round(150 * light) + ',' + Math.round(80 * light) + ',' + Math.round(50 * light) + ')';
    ctx.fillRect(w * 0.38, h * 0.72, w * 0.24, h * 0.28);
    var stem = h * (0.08 + 0.5 * growth);
    ctx.strokeStyle = 'rgb(' + Math.round(40 * light) + ',' + Math.round(120 * light) + ',' + Math.round(40 * light) + ')';
    ctx.lineWidth = Math.max(2, w * 0.012);
    ctx.beginPath();
    ctx.moveTo(w * 0.5, h * 0.72);
    ctx.lineTo(w * 0.5, h * 0.72 - stem);
    ctx.stroke();
    ctx.fillStyle = 'rgb(' + Math.round(60 * light) + ',' + Math.round(160 * light) + ',' + Math.round(60 * light) + ')';
    var leaves = 1 + Math.floor(growth * 6);
    for (var i = 0; i < leaves; i++) {
      var y = h * 0.72 - stem * (i + 1) / (leaves + 0.5), side = i % 2 ? 1 : -1, size = w * (0.04 + 0.05 * growth);
      ctx.beginPath();
      ctx.ellipse(w * 0.5 + side * size, y, size, size * 0.45, side * 0.4, 0, Math.PI * 2);
      ctx.fill();
    }
  }

  function drawSky(ctx, w, h, t, n) {
    var day = 1 - t;  // sunset over the session
    var g = ctx.createLinearGradient(0, 0, 0, h);
    g.addColorStop(0, 'rgb(' + Math.round(40 + 60 * day) + ',' + Math.round(60 + 110 * day) + ',' + Math.round(120 + 110 * day) + ')');
    g.addColorStop(0.75, 'rgb(' + Math.round(200 * (0.4 + 0.6 * day) + 50 * t) + ',' + Math.round(140 * (0.3 + 0.7 * day)) + ',' + Math.round(90 * day + 30) + ')');
    g.addColorStop(0.75, 'rgb(20,30,25)');
    g.addColorStop(1, 'rgb(10,15,12)');
    ctx.fillStyle = g;
    ctx.fillRect(0, 0, w, h);
    var rnd = lcg(7);
    for (var i = 0; i < 6; i++) {
      var x = ((rnd() * w + n * w * 0.012 * (1 + i * 0.2)) % (w * 1.4)) - w * 0.2, y = h * (0.1 + rnd() * 0.45);
      ctx.fillStyle = 'rgba(255,255,255,' + (0.35 + 0.3 * day) + ')';
      ctx.beginPath();
      ctx.ellipse(x, y, w * (0.08 + rnd() * 0.06), h * 0.04, 0, 0, Math.PI * 2);
      ctx.fill();
    }
  }

  function linearGain(ctx, w, h, gain) {
    var img = ctx.getImageData(0, 0, w, h);
    TL.video.applyLut(img.data, TL.video.gainLut(gain));
    ctx.putImageData(img, 0, 0);
  }

  function drawFrame(s, n, size) {
    var div = size === 'full' ? 1 : PRESETS[s.preset].div;
    var w = Math.round(s.width / div), h = Math.round(s.height / div);
    if (size === 'full') { w = Math.min(w, 1024); h = Math.round(w * s.height / s.width); }  // keep mock memory small
    var c = document.createElement('canvas');
    c.width = w;
    c.height = h;
    var ctx = c.getContext('2d'), t = s.frames > 1 ? (n - 1) / (s.frames - 1) : 0;
    if (s.kind === 'sky') drawSky(ctx, w, h, t, n);
    else drawPlant(ctx, w, h, t, s.kind === 'flicker' ? 0.8 : 0.9 + 0.1 * Math.sin(n / 5));
    if (s.kind === 'flicker') {
      if (n % 13 === 0) linearGain(ctx, w, h, 2);      // a lamp switching: 2x brighter in linear light
      else if (n % 17 === 0) linearGain(ctx, w, h, 0.7);
    }
    ctx.fillStyle = 'rgba(0,0,0,0.35)';
    ctx.font = Math.round(h * 0.04) + 'px sans-serif';
    ctx.fillText('mock ' + s.id + ' #' + n, h * 0.03, h * 0.97);
    return c;
  }

  var lensPhase = 0;
  function drawLive(focus) {
    var c = document.createElement('canvas');
    c.width = focus ? 512 : 640;
    c.height = focus ? 384 : 480;
    var ctx = c.getContext('2d');
    lensPhase += 0.08;
    var blur = Math.abs(Math.sin(lensPhase)) * 6;  // someone turning the lens through focus
    ctx.filter = 'blur(' + blur.toFixed(1) + 'px)';
    drawPlant(ctx, c.width, c.height, 0.6, 0.95);
    ctx.filter = 'none';
    return { img: c, live: true, focus: 0.9 / (1 + blur * blur), mean: 118 };
  }

  function logRows(s) {
    var rows = ['n,k,t_ms,utc_ms,synced,exposure_us,gain,ev,mean_y,mean_linear,clipped_pct,rssi,bytes,capture_ms,status'];
    var k = 0;
    for (var n = 1; n <= s.frames; n++, k++) {
      if (s.kind === 'flicker' && n === 20) {
        rows.push(',' + k + ',' + k * s.interval_s * 1000 + ',0,0,0,0,0,0,0,0,-60,0,0,missed');
        k++;
      }
      var t = k * s.interval_s * 1000 + 180;
      var utc = s.start_utc_ms != null ? s.start_utc_ms + t : 0;
      rows.push([n, k, t, utc, s.start_utc_ms != null ? 1 : 0, 20000, 1.5, 14.87, 118, 0.18, 0.2, -58,
        PRESETS[s.preset].bytes, 420, 'ok'].join(','));
    }
    return rows.join('\n') + '\n';
  }

  var api = {
    isMock: true,
    status: function () {
      tick();
      var est = {};
      for (var p in PRESETS) est[p] = framesLeft(PRESETS[p].bytes);
      return delay({
        name: 'esp32-timelapse', fw: 'mock', uptime_s: Math.round((Date.now() - bootMs) / 1000), errors: 0,
        reset_reason: 'power-on',
        time: { set: clockSet, source: clockSet ? 'phone' : 'none', utc_ms: clockSet ? Date.now() : 0 },
        wifi: { mode: 'sta', ssid: 'home', ip: '192.168.1.42', rssi: -58 },
        storage: { backend: 'flash', total: TOTAL, free: TOTAL - used(), reserve: reserve(), estimate: est },
        session: active ? clone(active) : null
      });
    },
    settings: function () {
      var s = clone(settings);
      s.wifi.password = '';
      s.wifi.ap_password = '';
      return delay(s);
    },
    saveSettings: function (s) {
      ['wifi', 'capture', 'exposure', 'tz'].forEach(function (g) {
        if (!s[g]) return;
        for (var k in s[g]) {
          if ((k === 'password' || k === 'ap_password') && !s[g][k]) continue;
          settings[g][k] = s[g][k];
        }
      });
      if (s.wifi && s.wifi.ap_password && s.wifi.ap_password.length < 8)
        return fail('the AP password needs at least 8 characters', 400);
      return api.settings();
    },
    setTime: function () { clockSet = true; return delay({ ok: true, source: 'phone' }); },
    start: function (req) {
      if (active) return fail('a session is already running', 409);
      var preset = req.preset || settings.capture.preset;
      if (framesLeft(PRESETS[preset].bytes) < 1) return fail('storage full: delete a session first', 507);
      counter++;
      var id = 's' + ('000' + counter).slice(-4);
      var s = session(id, req.name || 'Session ' + counter, 'plant', preset, 0, req.interval_s || 5,
        clockSet ? Date.now() : null, null, {});
      s.state = 'running';
      s.end = req.end || { type: 'none', value: 0 };
      if (req.tz) s.tz = req.tz;
      if (req.exposure) for (var k in req.exposure) s.exposure[k] = req.exposure[k];
      s.t0 = Date.now();
      sessions.unshift(s);
      active = s;
      settings.capture.preset = preset;
      settings.capture.interval_s = s.interval_s;
      if (req.tz) settings.tz = clone(req.tz);
      tick();
      return delay(clone(s));
    },
    stop: function () {
      if (!active) return fail('no session is running', 409);
      var s = active;
      finish('user');
      return delay(clone(s));
    },
    sessions: function () { tick(); return delay(clone(sessions)); },
    session: function (id) { tick(); var s = find(id); return s ? delay(clone(s)) : fail('no such session', 404); },
    rename: function (id, name) {
      var s = find(id);
      if (!s) return fail('no such session', 404);
      if (!name || name.length > 60) return fail('the name needs 1-60 characters', 400);
      s.name = name;
      return delay(clone(s));
    },
    del: function (id) {
      if (active && active.id === id) return fail('the running session cannot be deleted', 409);
      var before = sessions.length;
      sessions = sessions.filter(function (s) { return s.id !== id; });
      return sessions.length < before ? delay({ ok: true }) : fail('no such session', 404);
    },
    logText: function (id) { var s = find(id); return s ? delay(logRows(s)) : fail('no such log', 404); },
    logUrl: function (id) {
      return api.logText(id).then(function (t) { return URL.createObjectURL(new Blob([t], { type: 'text/csv' })); });
    },
    frameImage: function (id, n, size) {
      var s = find(id);
      if (!s || n < 1 || n > s.frames) return fail('no such frame', 404);
      return delay(drawFrame(s, n, size));
    },
    frameBlob: function (id, n, size) {
      return api.frameImage(id, n, size).then(function (c) {
        return new Promise(function (r) { c.toBlob(r, 'image/jpeg', 0.9); });
      });
    },
    frameUrl: function (id, n, size) {
      return api.frameImage(id, n, size).then(function (c) {
        return new Promise(function (r) { c.toBlob(function (b) { r(URL.createObjectURL(b)); }, 'image/jpeg', 0.9); });
      });
    },
    live: function (focus) {
      if (active) {
        tick();
        if (!active || !active.frames) return fail('no frame yet, try again', 503);
        var f = drawFrame(active, active.frames, 'prev');
        return delay({ img: f, live: false, focus: 0, mean: 0 });
      }
      return delay(drawLive(focus));
    }
  };

  return { api: api, drawFrame: drawFrame };
})();

TL.api = (location.protocol === 'file:' || /[?&]mock\b/.test(location.search)) ? TL.mock.api : TL.deviceApi;
