// The phone app (SPEC §7): views, polling, sessions, video player and export. Classic script (works from file://).
var TL = window.TL || (window.TL = {});

TL.app = (function () {
  var api = TL.api, V = TL.video;
  function $(id) { return document.getElementById(id); }
  function on(id, ev, fn) { $(id).addEventListener(ev, fn); }

  // ---- formatting ----
  function fmtBytes(b) {
    if (b >= 1048576) return (b / 1048576).toFixed(1) + ' MB';
    if (b >= 1024) return Math.round(b / 1024) + ' KB';
    return b + ' B';
  }
  function fmtDuration(s) {
    s = Math.max(0, Math.round(s));
    if (s < 60) return s + ' s';
    if (s < 3600) return Math.floor(s / 60) + ' min ' + (s % 60 ? (s % 60) + ' s' : '');
    if (s < 86400) return Math.floor(s / 3600) + ' h ' + Math.round((s % 3600) / 60) + ' min';
    return Math.floor(s / 86400) + ' d ' + Math.round((s % 86400) / 3600) + ' h';
  }
  function offsetLabel(min) {
    var sign = min < 0 ? '-' : '+', a = Math.abs(min);
    return 'UTC' + sign + Math.floor(a / 60) + (a % 60 ? ':' + ('0' + a % 60).slice(-2) : '');
  }
  function sessionDate(s) {
    return s.start_utc_ms != null ? V.formatStamp(s.start_utc_ms, s.tz.offset_min).slice(0, 16) : 'clock not set';
  }

  var toastTimer;
  function toast(msg, bad) {
    var t = $('toast');
    t.textContent = msg;
    t.className = bad ? 'bad' : '';
    t.hidden = false;
    clearTimeout(toastTimer);
    toastTimer = setTimeout(function () { t.hidden = true; }, 3500);
  }
  function fail(e) { toast(e.message || String(e), true); }

  // ---- views ----
  var current = 'dash';
  function show(view) {
    current = view;
    ['dash', 'preview', 'start', 'sessions', 'video'].forEach(function (v) { $('view-' + v).hidden = v !== view; });
    document.querySelectorAll('nav button').forEach(function (b) { b.classList.toggle('active', b.dataset.go === view); });
    if (view === 'preview') liveLoop();
    if (view === 'start') fillStart();
    if (view === 'sessions') loadSessions();
    if (view === 'video') fillVideoSessions();
  }
  document.querySelectorAll('[data-go]').forEach(function (b) {
    b.addEventListener('click', function () { show(b.dataset.go); });
  });

  // ---- status polling and dashboard ----
  var status = null, settings = null, lastN = -1;
  function poll() {
    api.status().then(function (s) {
      status = s;
      $('hdr-conn').textContent = 'connected';
      $('hdr-conn').className = 'badge ok';
      renderDash();
      if (current === 'start') renderCalc();
    }).catch(function () {
      $('hdr-conn').textContent = 'offline';
      $('hdr-conn').className = 'badge bad';
    }).then(function () { setTimeout(poll, 1000); });
  }

  function renderDash() {
    var s = status, ses = s.session;
    $('hdr-ip').textContent = s.wifi.ip;
    var stateText = ses ? (ses.state === 'paused_full' ? 'paused: full' : (ses.started === false ? 'starting' : 'running')) : 'idle';
    $('dash-state').textContent = stateText;
    $('dash-state').className = 'badge ' + (ses ? (ses.state === 'paused_full' ? 'warn' : 'ok') : '');
    $('dash-name').textContent = ses ? ses.name + ' · ' + ses.preset + ' · every ' + fmtDuration(ses.interval_s) : 'No session running.';
    $('dash-frames').textContent = ses ? ses.frames : '-';
    $('dash-next').textContent = ses ? fmtDuration(ses.next_due_ms / 1000) : '-';
    $('dash-missed').textContent = ses ? ses.missed : '-';
    $('dash-left').textContent = ses ? ses.frames_left + ' / ' + fmtDuration(ses.time_left_s) : '-';
    $('dash-paused').hidden = !ses || ses.state !== 'paused_full';
    $('dash-stop').hidden = !ses;
    $('dash-new').hidden = !!ses;
    if (ses && ses.frames && ses.frames !== lastN) {
      lastN = ses.frames;
      api.frameUrl(ses.id, ses.frames, 'prev').then(function (u) { $('dash-last').src = u; $('dash-last').hidden = false; });
    }
    if (!ses) { $('dash-last').hidden = true; lastN = -1; }
    var st = s.storage, usable = Math.max(0, st.free - st.reserve);
    $('dash-storage').textContent = (st.backend === 'flash' ? 'internal flash' : 'microSD') + ', ' + fmtBytes(usable) +
      ' free of ' + fmtBytes(st.total) + ' (Standard ≈ ' + st.estimate.standard + ' photos)';
    $('dash-clock').innerHTML = s.time.set ? 'set (' + s.time.source + ')' : '<span class="badge warn">not set</span>';
    $('dash-wifi').textContent = s.wifi.mode === 'sta' ? s.wifi.ssid + ', ' + s.wifi.rssi + ' dBm' :
      s.wifi.mode === 'ap' ? 'own network "' + s.wifi.ssid + '"' : 'off';
    $('dash-ip').textContent = 'http://' + s.wifi.ip + (s.wifi.mode === 'sta' ? '  ·  http://' + s.name + '.local' : '');
    $('dash-uptime').textContent = fmtDuration(s.uptime_s);
    $('dash-errors').textContent = s.errors;
    $('dash-reset').textContent = s.reset_reason;
  }

  on('dash-stop', 'click', function () {
    if (!confirm('Stop the session? Photos taken so far are kept.')) return;
    api.stop().then(function () { toast('Session stopped'); }).catch(fail);
  });

  // ---- preview ----
  var liveBusy = false, focusBest = 0, focusMean = 0;
  function liveLoop() {
    if (current !== 'preview' || liveBusy) return;
    liveBusy = true;
    var focus = $('focus-on').checked;
    api.live(focus).then(function (f) {
      var c = $('live'), ctx = c.getContext('2d');
      c.width = f.img.width;
      c.height = f.img.height;
      ctx.drawImage(f.img, 0, 0);
      if ($('grid-on').checked) {
        ctx.strokeStyle = 'rgba(255,255,255,0.5)';
        ctx.lineWidth = Math.max(1, c.width / 400);
        for (var i = 1; i < 3; i++) {
          ctx.beginPath(); ctx.moveTo(c.width * i / 3, 0); ctx.lineTo(c.width * i / 3, c.height); ctx.stroke();
          ctx.beginPath(); ctx.moveTo(0, c.height * i / 3); ctx.lineTo(c.width, c.height * i / 3); ctx.stroke();
        }
      }
      $('live-note').hidden = f.live;
      $('focus-box').hidden = !focus || !f.live;
      if (focus && f.live) showFocus(f.focus, f.mean);
    }).catch(function () { /* no frame yet: retry */ }).then(function () {
      liveBusy = false;
      setTimeout(liveLoop, 150);
    });
  }
  // best of the current focus run; reset when the scene brightness changes by more than 20 % (SPEC §4.7)
  function showFocus(score, mean) {
    if (!focusMean || Math.abs(mean - focusMean) > 0.2 * focusMean) { focusBest = 0; focusMean = mean; }
    focusBest = Math.max(focusBest, score);
    var scale = focusBest > 0 ? 100 / (focusBest * 1.2) : 0;
    $('focus-score').textContent = score.toFixed(3);
    $('focus-best').textContent = focusBest.toFixed(3);
    $('focus-bar').style.width = Math.min(100, score * scale) + '%';
    $('focus-best-mark').style.left = Math.min(100, focusBest * scale) + '%';
  }
  on('focus-on', 'change', function () { focusBest = 0; focusMean = 0; });

  // ---- start and settings ----
  var ZONES = [
    ['Asia/Taipei', 480], ['Asia/Singapore', 480], ['Asia/Shanghai', 480], ['Asia/Hong_Kong', 480],
    ['Asia/Tokyo', 540], ['Asia/Seoul', 540], ['Asia/Bangkok', 420], ['Asia/Kolkata', 330],
    ['UTC', 0], ['Europe/London (winter)', 0], ['Europe/London (summer)', 60], ['Europe/Paris (winter)', 60],
    ['Europe/Paris (summer)', 120], ['America/New_York (winter)', -300], ['America/New_York (summer)', -240],
    ['America/Los_Angeles (winter)', -480], ['America/Los_Angeles (summer)', -420]
  ];
  var NOMINAL = { standard: 42000, high: 140000, full: 225000 };  // same as lib/core/presets.cpp

  function presetValue() { return document.querySelector('input[name=preset]:checked').value; }

  function fillStart() {
    api.settings().then(function (s) {
      settings = s;
      var tz = $('st-tz');
      tz.innerHTML = '';
      ZONES.forEach(function (z, i) {
        var o = document.createElement('option');
        o.value = i;
        o.textContent = z[0] + ' (' + offsetLabel(z[1]) + ')';
        if (z[0] === s.tz.name && z[1] === s.tz.offset_min) o.selected = true;  // last one used
        tz.appendChild(o);
      });
      document.querySelectorAll('input[name=preset]').forEach(function (r) { r.checked = r.value === s.capture.preset; });
      var iv = s.capture.interval_s, unit = iv % 3600 === 0 ? 3600 : iv % 60 === 0 ? 60 : 1;
      $('st-interval').value = iv / unit;
      $('st-interval-unit').value = unit;
      $('st-exposure').value = s.exposure.mode;
      $('set-rotate').checked = s.capture.rotate180;
      $('set-mirror').checked = s.capture.mirror;
      $('set-k').value = s.exposure.k;
      $('set-s').value = Math.round(s.exposure.s * 100) / 100;
      $('set-maxexp').value = s.exposure.max_exposure_ms;
      $('set-maxgain').value = s.exposure.max_gain_db;
      $('set-mains').value = s.exposure.mains_hz;
      $('set-wifi-mode').value = s.wifi.mode;
      $('set-ssid').value = s.wifi.ssid;
      $('set-fallback').value = s.wifi.fallback_s;
      renderCalc();
    }).catch(fail);
  }

  function startRequest() {
    var interval = Math.round(Number($('st-interval').value) * Number($('st-interval-unit').value));
    var type = $('st-end-type').value, value = Number($('st-end-value').value);
    if (type === 'duration') value = Math.round(value * Number($('st-end-unit').value));
    var z = ZONES[Number($('st-tz').value) || 0];
    return {
      name: $('st-name').value.trim(), preset: presetValue(), interval_s: interval,
      end: { type: type, value: type === 'none' ? 0 : value },
      tz: { name: z[0], offset_min: z[1] },
      exposure: { mode: $('st-exposure').value }
    };
  }

  // Live calculation: photos, duration, video length, and whether it fits (SPEC §4.1).
  function renderCalc() {
    var r = startRequest(), est = status ? status.storage.estimate : null;
    $('st-end-value').hidden = r.end.type === 'none';
    $('st-end-unit').hidden = r.end.type !== 'duration';
    if (est) {
      $('st-estimate').textContent = 'Photos that fit now: Standard ' + est.standard + ' · High ' + est.high + ' · Full ' + est.full;
    }
    if (!(r.interval_s >= 1)) { $('st-calc').textContent = 'Interval: at least 1 s.'; return; }
    var fit = est ? est[r.preset] : Infinity, planned = Infinity;
    if (r.end.type === 'frames') planned = r.end.value;
    if (r.end.type === 'duration') planned = Math.ceil(r.end.value / r.interval_s);
    var frames = Math.min(planned, fit);
    var text = frames === Infinity ? 'Runs until stopped.' :
      frames + ' photos over ' + fmtDuration(frames * r.interval_s) + ' → video of ' +
      V.videoSeconds(frames, 30).toFixed(1) + ' s at 30 fps (' + fmtBytes(frames * NOMINAL[r.preset]) + ').';
    $('st-calc').textContent = text;
    var warn = '';
    if (planned !== Infinity && planned > fit) {
      warn = 'Does not fit: only ' + fit + ' photos fit at this quality (' + fmtDuration(fit * r.interval_s) +
        '). The session will pause, then stop, when storage is full. Long sessions need a microSD card (not supported yet).';
    } else if (planned === Infinity && est) {
      warn = 'Storage fills after about ' + fit + ' photos (' + fmtDuration(fit * r.interval_s) + ').';
    }
    $('st-warn').textContent = warn;
    $('st-warn').hidden = !warn;
  }
  ['st-interval', 'st-interval-unit', 'st-end-type', 'st-end-value', 'st-end-unit'].forEach(function (id) {
    on(id, 'input', renderCalc);
  });
  document.querySelectorAll('input[name=preset]').forEach(function (r) { r.addEventListener('change', renderCalc); });

  on('st-start', 'click', function () {
    var r = startRequest();
    if (!(r.interval_s >= 1)) return toast('Interval: at least 1 s', true);
    $('st-start').disabled = true;
    api.start(r).then(function (s) {
      toast('Session "' + s.name + '" started');
      $('st-name').value = '';
      show('dash');
    }).catch(fail).then(function () { $('st-start').disabled = false; });
  });

  on('set-save', 'click', function () {
    var body = {
      capture: { rotate180: $('set-rotate').checked, mirror: $('set-mirror').checked },
      exposure: {
        k: Number($('set-k').value), s: Number($('set-s').value), max_exposure_ms: Number($('set-maxexp').value),
        max_gain_db: Number($('set-maxgain').value), mains_hz: Number($('set-mains').value)
      },
      wifi: {
        mode: $('set-wifi-mode').value, ssid: $('set-ssid').value.trim(), password: $('set-pass').value,
        ap_password: $('set-ap-pass').value, fallback_s: Number($('set-fallback').value)
      }
    };
    var wifiChanged = settings && (body.wifi.mode !== settings.wifi.mode || body.wifi.ssid !== settings.wifi.ssid ||
      body.wifi.password || body.wifi.ap_password);
    api.saveSettings(body).then(function (s) {
      settings = s;
      $('set-pass').value = '';
      $('set-ap-pass').value = '';
      toast(wifiChanged ? 'Saved. Wi-Fi restarts: reconnect the phone if needed.' : 'Saved');
    }).catch(fail);
  });

  // ---- sessions ----
  var sessions = [], detail = null, thumbsShown = 0, viewerN = 1, viewerSize = 'prev';

  function thumb(id, n, cls) {
    var holder = document.createElement('img');
    holder.alt = '#' + n;
    if (cls) holder.className = cls;
    holder.loading = 'lazy';
    api.frameUrl(id, n, 'prev').then(function (u) { holder.src = u; }).catch(function () {});
    return holder;
  }

  function loadSessions() {
    $('sess-detail').hidden = true;
    $('sess-list').hidden = false;
    api.sessions().then(function (list) {
      sessions = list;
      var box = $('sess-list');
      box.innerHTML = '';
      if (!list.length) box.innerHTML = '<div class="card muted">No sessions yet.</div>';
      list.forEach(function (s) {
        var card = document.createElement('div');
        card.className = 'card sess';
        if (s.frames) card.appendChild(thumb(s.id, s.frames, ''));
        var text = document.createElement('div');
        var end = s.state !== 'done' ? 'running' : s.end_reason === 'reboot' ? 'ended by reboot' + (s.reset_reason ? ' (' + s.reset_reason + ')' : '') : 'ended: ' + s.end_reason;
        text.innerHTML = '<div class="t"></div><div class="m"></div><div class="m"></div>';
        text.children[0].textContent = s.name;
        text.children[1].textContent = sessionDate(s) + ' · ' + s.frames + ' photos · every ' + fmtDuration(s.interval_s);
        text.children[2].textContent = s.preset + ' · ' + fmtBytes(s.bytes) + ' · ' + end;
        card.appendChild(text);
        card.addEventListener('click', function () { openSession(s.id); });
        box.appendChild(card);
      });
    }).catch(fail);
  }

  function openSession(id) {
    api.session(id).then(function (s) {
      detail = s;
      $('sess-list').hidden = true;
      $('sess-detail').hidden = false;
      $('sess-title').textContent = s.name;
      $('sess-info').textContent = sessionDate(s) + ' (' + s.tz.name + ') · ' + s.frames + ' photos, ' + s.missed +
        ' missed, ' + s.errors + ' errors · ' + s.preset + ' ' + s.width + '×' + s.height + ' · ' + fmtBytes(s.bytes) +
        (s.state === 'done' ? ' · ended: ' + s.end_reason : ' · running');
      $('sess-delete').disabled = s.state !== 'done';
      api.logUrl(s.id).then(function (u) { $('sess-log').href = u; $('sess-log').download = s.id + '-log.csv'; });
      $('sess-thumbs').innerHTML = '';
      thumbsShown = 0;
      moreThumbs();
    }).catch(fail);
  }
  function moreThumbs() {
    var box = $('sess-thumbs'), until = Math.min(detail.frames, thumbsShown + 60);
    for (var n = thumbsShown + 1; n <= until; n++) {
      (function (n) {
        var t = thumb(detail.id, n, '');
        t.addEventListener('click', function () { openViewer(n); });
        box.appendChild(t);
      })(n);
    }
    thumbsShown = until;
    $('sess-more').hidden = thumbsShown >= detail.frames;
  }
  on('sess-more', 'click', moreThumbs);
  on('sess-back', 'click', loadSessions);
  on('sess-video', 'click', function () { show('video'); selectVideoSession(detail.id); });
  on('sess-rename', 'click', function () {
    var name = prompt('New name', detail.name);
    if (!name) return;
    api.rename(detail.id, name.trim()).then(function () { openSession(detail.id); }).catch(fail);
  });
  on('sess-delete', 'click', function () {
    if (!confirm('Delete "' + detail.name + '" and its ' + detail.frames + ' photos? This cannot be undone.')) return;
    api.del(detail.id).then(function () { toast('Deleted'); loadSessions(); }).catch(fail);
  });

  function openViewer(n) {
    viewerN = Math.max(1, Math.min(detail.frames, n));
    $('viewer').hidden = false;
    $('viewer-label').textContent = viewerN + ' / ' + detail.frames + (viewerSize === 'full' ? ' (full)' : '');
    api.frameUrl(detail.id, viewerN, viewerSize).then(function (u) {
      $('viewer-img').src = u;
      $('viewer-dl').href = u;
      $('viewer-dl').download = detail.id + '-' + ('00000' + viewerN).slice(-6) + (viewerSize === 'full' ? '' : '-preview') + '.jpg';
    }).catch(fail);
  }
  on('viewer-prev', 'click', function () { openViewer(viewerN - 1); });
  on('viewer-next', 'click', function () { openViewer(viewerN + 1); });
  on('viewer-full', 'click', function () { viewerSize = viewerSize === 'full' ? 'prev' : 'full'; $('viewer-full').textContent = viewerSize === 'full' ? 'Preview size' : 'Full resolution'; openViewer(viewerN); });
  on('viewer-close', 'click', function () { $('viewer').hidden = true; });

  // ---- video ----
  var vid = { s: null, times: {}, means: {}, cache: {}, playing: false, exporting: false, cancel: false };

  function fillVideoSessions() {
    api.sessions().then(function (list) {
      var sel = $('vid-session'), keep = vid.s ? vid.s.id : null;
      sel.innerHTML = '';
      list.filter(function (s) { return s.frames > 0; }).forEach(function (s) {
        var o = document.createElement('option');
        o.value = s.id;
        o.textContent = s.name + ' (' + s.frames + ')';
        sel.appendChild(o);
      });
      if (keep) sel.value = keep;
      if (sel.value && (!vid.s || vid.s.id !== sel.value)) selectVideoSession(sel.value);
    }).catch(fail);
  }
  on('vid-session', 'change', function () { selectVideoSession($('vid-session').value); });

  function selectVideoSession(id) {
    stopPlay();
    return Promise.all([api.session(id), api.logText(id)]).then(function (r) {
      var s = r[0];
      vid = { s: s, times: V.frameTimes(s, V.parseLog(r[1])), means: {}, cache: {}, playing: false, exporting: false, cancel: false };
      $('vid-session').value = id;
      $('vid-from').value = 1;
      $('vid-to').value = s.frames;
      $('vid-from').max = $('vid-to').max = s.frames;
      renderVideoInfo();
      return drawAt(0);
    }).catch(fail);
  }

  function opts() {
    return {
      fps: Math.max(1, Math.min(60, Number($('vid-fps').value) || 30)),
      frames: vid.s ? V.selectFrames(vid.s.frames, Number($('vid-from').value), Number($('vid-to').value), Number($('vid-skip').value)) : [],
      deflicker: $('vid-deflicker').checked,
      window: Number($('vid-window').value) || 9,
      stamp: $('vid-stamp').checked,
      corner: $('vid-corner').value,
      size: $('vid-size').value
    };
  }

  function renderVideoInfo() {
    $('vid-window-box').hidden = !$('vid-deflicker').checked;
    $('vid-stamp-box').hidden = !$('vid-stamp').checked;
    if (!vid.s) { $('vid-info').textContent = 'No session with photos yet.'; return; }
    var o = opts(), secs = V.videoSeconds(o.frames.length, o.fps);
    var mime = V.pickMime(function (m) { return !!(window.MediaRecorder && MediaRecorder.isTypeSupported(m)); });
    $('vid-info').textContent = o.frames.length + ' photos at ' + o.fps + ' fps → ' + secs.toFixed(1) + ' s of video, ' +
      vid.s.preview_width + '×' + vid.s.preview_height + ', ' + (mime ? V.extensionOf(mime).toUpperCase() : 'no recording format in this browser');
    var warn = '';
    if (secs > 120) warn = 'Long export: it runs in real time, about ' + fmtDuration(secs) + '. Use "1 photo out of" to shorten it.';
    if (o.frames.length > 2000) warn += ' Many photos: the phone downloads about ' + fmtBytes(o.frames.length * 20000) + '.';
    $('vid-warn').textContent = warn;
    $('vid-warn').hidden = !warn;
  }
  ['vid-fps', 'vid-from', 'vid-to', 'vid-skip', 'vid-deflicker', 'vid-window', 'vid-stamp', 'vid-corner', 'vid-size'].forEach(function (id) {
    on(id, 'change', function () { renderVideoInfo(); if (!vid.playing && !vid.exporting) drawAt(0); });
  });

  // preview frames, fetched ahead in batches and dropped behind, never all in memory (SPEC §7)
  function frameImg(n) {
    if (!vid.cache[n]) vid.cache[n] = api.frameImage(vid.s.id, n, 'prev');
    return vid.cache[n];
  }
  function prefetch(list, i) {
    for (var j = i; j < Math.min(list.length, i + 20); j++) frameImg(list[j]);
    for (var k = 0; k < i - 5; k++) delete vid.cache[list[k]];
  }

  var meanCanvas = document.createElement('canvas');
  meanCanvas.width = 64;
  meanCanvas.height = 48;
  // mean linear light of each frame, from its preview (one pass, with progress)
  function ensureMeans(list, progress) {
    var ctx = meanCanvas.getContext('2d', { willReadFrequently: true }), i = 0;
    function next() {
      while (i < list.length && vid.means[list[i]] != null) i++;
      if (vid.cancel) return Promise.reject(new Error('cancelled'));
      if (i >= list.length) return Promise.resolve();
      var n = list[i];
      return api.frameImage(vid.s.id, n, 'prev').then(function (img) {
        ctx.drawImage(img, 0, 0, 64, 48);
        vid.means[n] = V.meanLinear(ctx.getImageData(0, 0, 64, 48).data, 1);
        if (progress) progress(i + 1, list.length);
        i++;
        return next();
      });
    }
    return next();
  }

  function gainsFor(o) {
    if (!o.deflicker) return null;
    var g = V.deflickerGains(o.frames.map(function (n) { return vid.means[n]; }), o.window, 0.5, 2), map = {};
    o.frames.forEach(function (n, i) { map[n] = g[i]; });
    return map;
  }

  function render(ctx, img, n, gains, o) {
    var w = ctx.canvas.width, h = ctx.canvas.height;
    ctx.drawImage(img, 0, 0, w, h);
    var g = gains ? gains[n] : 1;
    if (g && Math.abs(g - 1) > 0.002) {
      var data = ctx.getImageData(0, 0, w, h);
      V.applyLut(data.data, V.gainLut(g));
      ctx.putImageData(data, 0, 0);
    }
    if (o.stamp) {
      var text = V.stampText(vid.times[n], vid.s.tz.offset_min), L = V.stampLayout(o.corner, o.size, w, h);
      ctx.font = '600 ' + L.px + 'px system-ui, sans-serif';
      ctx.textAlign = L.align;
      ctx.textBaseline = L.baseline;
      ctx.lineWidth = Math.max(2, L.px / 6);
      ctx.strokeStyle = 'rgba(0,0,0,0.7)';
      ctx.strokeText(text, L.x, L.y);
      ctx.fillStyle = '#fff';
      ctx.fillText(text, L.x, L.y);
    }
  }

  function sizeCanvas(c) {
    c.width = vid.s.preview_width & ~1;   // even sizes for the video encoders
    c.height = vid.s.preview_height & ~1;
  }

  function withMeans(o, label) {
    if (!o.deflicker) return Promise.resolve();
    $('vid-progress-box').hidden = false;
    return ensureMeans(o.frames, function (i, n) {
      $('vid-progress').value = i / n;
      $('vid-progress-text').textContent = label + ' ' + i + ' / ' + n;
    }).then(function () { $('vid-progress-box').hidden = true; });
  }

  function drawAt(i) {
    if (!vid.s) return Promise.resolve();
    var o = opts(), n = o.frames[i];
    if (!n) return Promise.resolve();
    var c = $('vid-canvas');
    sizeCanvas(c);
    return withMeans(o, 'Measuring brightness').then(function () {
      return frameImg(n);
    }).then(function (img) {
      render(c.getContext('2d'), img, n, gainsFor(o), o);
      $('vid-pos').textContent = 'photo ' + n + ' (' + (i + 1) + ' / ' + o.frames.length + ')';
    }).catch(fail);
  }

  function stopPlay() { vid.playing = false; $('vid-play').textContent = 'Play'; }
  on('vid-play', 'click', function () {
    if (vid.playing) return stopPlay();
    if (!vid.s) return;
    var o = opts(), c = $('vid-canvas'), ctx = c.getContext('2d'), frameMs = 1000 / o.fps, i = 0, t0;
    vid.playing = true;
    vid.cancel = false;
    $('vid-play').textContent = 'Pause';
    sizeCanvas(c);
    withMeans(o, 'Measuring brightness').then(function () {
      var gains = gainsFor(o);
      t0 = performance.now();
      (function step() {
        if (!vid.playing) return;
        if (i >= o.frames.length) return stopPlay();
        var n = o.frames[i];
        prefetch(o.frames, i);
        frameImg(n).then(function (img) {
          render(ctx, img, n, gains, o);
          $('vid-pos').textContent = 'photo ' + n + ' (' + (i + 1) + ' / ' + o.frames.length + ')';
          i++;
          setTimeout(step, Math.max(0, t0 + i * frameMs - performance.now()));
        }).catch(function (e) { stopPlay(); fail(e); });
      })();
    }).catch(function (e) { stopPlay(); fail(e); });
  });

  // a compressed frame, unpacked for drawing (an ImageBitmap where the browser has it)
  function decode(blob) {
    if (window.createImageBitmap) return createImageBitmap(blob);
    return new Promise(function (resolve, reject) {
      var img = new Image(), u = URL.createObjectURL(blob);
      img.onload = function () { URL.revokeObjectURL(u); resolve(img); };
      img.onerror = function () { URL.revokeObjectURL(u); reject(new Error('image failed')); };
      img.src = u;
    });
  }
  function getBlob(n, tries) {
    return api.frameBlob(vid.s.id, n, 'prev').catch(function (e) {
      if (tries > 1 && !vid.cancel) return getBlob(n, tries - 1);
      throw e;
    });
  }
  // every selected frame, still compressed (about 10 KB each), before recording starts: the board sends about
  // 7 photos per second, slower than any video, and waiting while recording ends up in the file (SPEC §7)
  function loadAll(list) {
    var blobs = new Array(list.length), next = 0, done = 0;
    function worker() {
      if (vid.cancel) return Promise.reject(new Error('cancelled'));
      if (next >= list.length) return Promise.resolve();
      var k = next++;
      return getBlob(list[k], 3).then(function (b) {
        blobs[k] = b;
        done++;
        $('vid-progress').value = done / list.length;
        $('vid-progress-text').textContent = 'Loading photos ' + done + ' / ' + list.length;
        return worker();
      });
    }
    return Promise.all([worker(), worker(), worker(), worker()]).then(function () { return blobs; });
  }

  // Export: all frames loaded first, then drawn one by one at 1/fps onto a canvas recorded by MediaRecorder
  // (real time, so nothing may wait on the board while it records).
  function exportVideo() {
    var mime = V.pickMime(function (m) { return !!(window.MediaRecorder && MediaRecorder.isTypeSupported(m)); });
    if (!mime) return toast('This browser cannot record video', true);
    var o = opts(), frameMs = 1000 / o.fps, c = document.createElement('canvas');
    sizeCanvas(c);
    var ctx = c.getContext('2d', { willReadFrequently: o.deflicker });
    var stream = c.captureStream(0), track = stream.getVideoTracks()[0];
    var manual = track && typeof track.requestFrame === 'function';
    if (!manual) { stream = c.captureStream(o.fps); track = stream.getVideoTracks()[0]; }
    var rec = new MediaRecorder(stream, { mimeType: mime, videoBitsPerSecond: 5000000 }), chunks = [];
    rec.ondataavailable = function (e) { if (e.data && e.data.size) chunks.push(e.data); };
    var result = { drawn: 0, late: 0 };
    vid.exporting = true;
    vid.cancel = false;
    stopPlay();
    $('vid-export').disabled = true;
    $('vid-cancel').hidden = false;
    $('vid-result').hidden = true;
    return withMeans(o, 'Measuring brightness').then(function () {
      $('vid-progress-box').hidden = false;
      return loadAll(o.frames);
    }).then(function (blobs) {
      var gains = gainsFor(o);
      return decode(blobs[0]).then(function (first) {
        rec.start(1000);
        var t0 = performance.now(), i = 0, img = first;
        return new Promise(function (resolve, reject) {
          (function step() {
            if (vid.cancel) return reject(new Error('cancelled'));
            var n = o.frames[i];
            render(ctx, img, n, gains, o);
            if (manual) track.requestFrame();
            if (img.close) img.close();
            blobs[i] = null;
            result.drawn++;
            if (performance.now() > t0 + (i + 1) * frameMs) result.late++;  // drawn after its own slot
            i++;
            $('vid-progress').value = i / o.frames.length;
            $('vid-progress-text').textContent = 'Recording ' + i + ' / ' + o.frames.length;
            if (i >= o.frames.length) return setTimeout(resolve, frameMs);  // the last frame keeps its 1/fps too
            decode(blobs[i]).then(function (b) {  // unpacked while the current frame is shown
              img = b;
              setTimeout(step, Math.max(0, t0 + i * frameMs - performance.now()));
            }).catch(reject);
          })();
        });
      });
    }).then(function () {
      return new Promise(function (resolve) { rec.onstop = resolve; rec.stop(); });
    }).then(function () {
      var blob = new Blob(chunks, { type: mime.split(';')[0] }), url = URL.createObjectURL(blob);
      var name = vid.s.name.replace(/[^\w-]+/g, '_') + '.' + V.extensionOf(mime);
      var r = $('vid-result');
      r.hidden = false;
      r.innerHTML = '';
      var a = document.createElement('a');
      a.href = url;
      a.download = name;
      a.className = 'button';
      a.textContent = 'Save ' + name + ' (' + fmtBytes(blob.size) + ')';
      r.appendChild(a);
      r.appendChild(document.createTextNode(' ' + result.drawn + ' frames drawn, ' + result.late + ' late.'));
      a.click();
      TL.app.lastExport = { drawn: result.drawn, late: result.late, bytes: blob.size, mime: mime };
    }).catch(function (e) {
      if (rec.state !== 'inactive') rec.stop();
      if (e.message !== 'cancelled') fail(e); else toast('Export cancelled');
    }).then(function () {
      vid.exporting = false;
      $('vid-export').disabled = false;
      $('vid-cancel').hidden = true;
      $('vid-progress-box').hidden = true;
    });
  }
  on('vid-export', 'click', function () { if (vid.s) exportVideo(); });
  on('vid-cancel', 'click', function () { vid.cancel = true; });

  // ---- start ----
  if (api.isMock) $('mock-badge').hidden = false;
  api.setTime(Date.now()).catch(function () {});  // the phone's clock, for AP mode without NTP
  poll();
  show('dash');

  return { show: show, toast: toast, selectVideoSession: selectVideoSession, exportVideo: exportVideo, opts: opts,
    state: function () { return { status: status, vid: vid, current: current }; } };
})();
