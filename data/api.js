// Client of the device API (SPEC §5). TL.api is this client on the device, or TL.mock.api from file://.
var TL = window.TL || (window.TL = {});

TL.deviceApi = (function () {
  function check(res) {
    if (res.ok) return res;
    return res.json().catch(function () { return {}; }).then(function (j) {
      var e = new Error(j.error || ('HTTP ' + res.status));
      e.status = res.status;
      throw e;
    });
  }
  function get(path) {
    return fetch(path, { cache: 'no-store' }).then(check).then(function (r) { return r.json(); });
  }
  function post(path, body) {
    return fetch(path, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(body || {})
    }).then(check).then(function (r) { return r.json(); });
  }
  function q(id) { return encodeURIComponent(id); }
  function frameUrl(id, n, size) { return '/api/frame?id=' + q(id) + '&n=' + n + '&size=' + size; }

  function loadImage(url) {
    return new Promise(function (resolve, reject) {
      var img = new Image();
      img.onload = function () { resolve(img); };
      img.onerror = function () { reject(new Error('image failed: ' + url)); };
      img.src = url;
    });
  }

  return {
    isMock: false,
    status: function () { return get('/api/status'); },
    settings: function () { return get('/api/settings'); },
    saveSettings: function (s) { return post('/api/settings', s); },
    setTime: function (utcMs) { return post('/api/time', { utc_ms: utcMs }); },
    start: function (req) { return post('/api/session/start', req); },
    stop: function () { return post('/api/session/stop'); },
    sessions: function () { return get('/api/sessions'); },
    session: function (id) { return get('/api/session?id=' + q(id)); },
    rename: function (id, name) { return post('/api/session/rename', { id: id, name: name }); },
    del: function (id) { return post('/api/session/delete', { id: id }); },
    logText: function (id) {
      return fetch('/api/log?id=' + q(id), { cache: 'no-store' }).then(check).then(function (r) { return r.text(); });
    },
    logUrl: function (id) { return Promise.resolve('/api/log?id=' + q(id)); },
    frameImage: function (id, n, size) { return loadImage(frameUrl(id, n, size)); },
    // the JPEG itself, still compressed (export keeps all its frames this way, SPEC §7)
    frameBlob: function (id, n, size) {
      return fetch(frameUrl(id, n, size)).then(check).then(function (r) { return r.blob(); });
    },
    frameUrl: function (id, n, size) { return Promise.resolve(frameUrl(id, n, size)); },
    live: function (focus) {
      return fetch('/api/live?focus=' + (focus ? 1 : 0), { cache: 'no-store' }).then(check).then(function (r) {
        var info = {
          live: r.headers.get('X-Live') === '1',
          focus: Number(r.headers.get('X-Focus') || 0),
          mean: Number(r.headers.get('X-Mean') || 0)
        };
        return r.blob().then(function (b) {
          var url = URL.createObjectURL(b);
          return loadImage(url).then(function (img) {
            URL.revokeObjectURL(url);
            info.img = img;
            return info;
          });
        });
      });
    }
  };
})();
