// Video maths for the phone (SPEC §4.8, §7): deflicker, frame selection, timing, overlay, export format.
// Pure functions, no DOM; tested in test/web/video.test.html. Classic script (works from file://).
var TL = window.TL || (window.TL = {});

TL.video = (function () {
  // sRGB 8-bit value <-> linear light 0..1 (exact sRGB curve)
  function srgbToLin(v) {
    var c = v / 255;
    return c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4);
  }
  function linToSrgb(l) {
    if (l <= 0) return 0;
    if (l >= 1) return 255;
    var c = l <= 0.0031308 ? 12.92 * l : 1.055 * Math.pow(l, 1 / 2.4) - 0.055;
    return Math.round(c * 255);
  }
  var LIN = new Float64Array(256);
  for (var i = 0; i < 256; i++) LIN[i] = srgbToLin(i);

  // Mean linear luma of RGBA pixel data, every `step`-th pixel.
  function meanLinear(data, step) {
    step = step || 1;
    var sum = 0, n = 0;
    for (var p = 0; p < data.length; p += 4 * step) {
      sum += 0.2126 * LIN[data[p]] + 0.7152 * LIN[data[p + 1]] + 0.0722 * LIN[data[p + 2]];
      n++;
    }
    return n ? sum / n : 0;
  }

  function median(values) {
    var a = values.slice().sort(function (x, y) { return x - y; });
    var m = a.length >> 1;
    return a.length % 2 ? a[m] : (a[m - 1] + a[m]) / 2;
  }

  // Target brightness: median over a centred window of w frames. Near the ends the window shrinks
  // symmetrically, so a steady change (a sunset) is followed exactly; the first and last frames keep theirs.
  function deflickerTargets(means, w) {
    var half = Math.max(0, Math.floor((w - 1) / 2)), out = new Array(means.length);
    for (var i = 0; i < means.length; i++) {
      var h = Math.min(half, i, means.length - 1 - i);
      out[i] = median(means.slice(i - h, i + h + 1));
    }
    return out;
  }

  // Gain per frame in linear light, clamped (user: 0.5-2).
  function deflickerGains(means, w, lo, hi) {
    lo = lo || 0.5;
    hi = hi || 2;
    var t = deflickerTargets(means, w);
    return means.map(function (m, i) {
      if (m <= 0) return 1;
      return Math.min(hi, Math.max(lo, t[i] / m));
    });
  }

  // 256-entry table applying a linear-light gain to sRGB values.
  function gainLut(g) {
    var lut = new Uint8ClampedArray(256);
    for (var v = 0; v < 256; v++) lut[v] = linToSrgb(LIN[v] * g);
    return lut;
  }

  function applyLut(data, lut) {
    for (var p = 0; p < data.length; p += 4) {
      data[p] = lut[data[p]];
      data[p + 1] = lut[data[p + 1]];
      data[p + 2] = lut[data[p + 2]];
    }
  }

  // Frame numbers (1-based) from..to inclusive, one out of `skip`.
  function selectFrames(total, from, to, skip) {
    from = Math.max(1, Math.min(total, from | 0 || 1));
    to = Math.max(from, Math.min(total, to | 0 || total));
    skip = Math.max(1, skip | 0 || 1);
    var out = [];
    for (var n = from; n <= to; n += skip) out.push(n);
    return out;
  }

  function videoSeconds(count, fps) { return fps > 0 ? count / fps : 0; }

  // First format the browser can record (SPEC §7).
  var MIMES = ['video/mp4;codecs=avc1', 'video/mp4', 'video/webm;codecs=vp9', 'video/webm;codecs=vp8', 'video/webm'];
  function pickMime(isSupported) {
    for (var i = 0; i < MIMES.length; i++) if (isSupported(MIMES[i])) return MIMES[i];
    return '';
  }
  function extensionOf(mime) { return mime.indexOf('mp4') >= 0 ? 'mp4' : 'webm'; }

  function pad(n, w) { n = String(n); while (n.length < (w || 2)) n = '0' + n; return n; }

  // "2026-12-03 17:45:10" in a zone given by its UTC offset in minutes.
  function formatStamp(utcMs, offsetMin) {
    var d = new Date(utcMs + offsetMin * 60000);
    return d.getUTCFullYear() + '-' + pad(d.getUTCMonth() + 1) + '-' + pad(d.getUTCDate()) + ' ' +
      pad(d.getUTCHours()) + ':' + pad(d.getUTCMinutes()) + ':' + pad(d.getUTCSeconds());
  }

  // "+1:02:03" since the start, when the clock was never set.
  function formatElapsed(ms) {
    var s = Math.max(0, Math.round(ms / 1000));
    return '+' + Math.floor(s / 3600) + ':' + pad(Math.floor(s / 60) % 60) + ':' + pad(s % 60);
  }

  // Time of each frame: start UTC + t_ms (filled in even when the clock was set after the start, SPEC §4.4).
  function frameTimes(session, rows) {
    var map = {};
    rows.forEach(function (r) {
      if (!r.n) return;
      map[r.n] = session.start_utc_ms != null ? { utc: session.start_utc_ms + r.t_ms } : { elapsed: r.t_ms };
    });
    return map;
  }

  function stampText(t, offsetMin) {
    if (!t) return '';
    return t.utc != null ? formatStamp(t.utc, offsetMin) : formatElapsed(t.elapsed);
  }

  // Overlay geometry: corner "tl", "tr", "bl", "br"; size "s", "m", "l" as a share of the height.
  function stampLayout(corner, size, w, h) {
    var px = Math.max(10, Math.round(h * ({ s: 0.035, m: 0.05, l: 0.07 }[size] || 0.05)));
    var m = Math.round(px * 0.6);
    return {
      px: px,
      x: corner[1] === 'l' ? m : w - m,
      y: corner[0] === 't' ? m : h - m,
      align: corner[1] === 'l' ? 'left' : 'right',
      baseline: corner[0] === 't' ? 'top' : 'bottom'
    };
  }

  // Parse log.csv (SPEC §6) into objects with numbers.
  function parseLog(text) {
    var lines = text.trim().split(/\r?\n/), head = lines.shift().split(',');
    return lines.filter(Boolean).map(function (line) {
      var cells = line.split(','), r = {};
      head.forEach(function (h, i) {
        var v = cells[i];
        r[h] = h === 'status' ? v : (v === '' || v === undefined ? null : Number(v));
      });
      return r;
    });
  }

  return {
    srgbToLin: srgbToLin, linToSrgb: linToSrgb, meanLinear: meanLinear, median: median,
    deflickerTargets: deflickerTargets, deflickerGains: deflickerGains, gainLut: gainLut, applyLut: applyLut,
    selectFrames: selectFrames, videoSeconds: videoSeconds, pickMime: pickMime, extensionOf: extensionOf,
    formatStamp: formatStamp, formatElapsed: formatElapsed, frameTimes: frameTimes, stampText: stampText,
    stampLayout: stampLayout, parseLog: parseLog
  };
})();
