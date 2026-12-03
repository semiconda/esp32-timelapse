// Minimal test harness for headless Edge: results are written into the page, read back with --dump-dom.
var T = (function () {
  var pass = 0, fail = 0, out = [];
  function log(ok, name, detail) {
    if (ok) pass++; else fail++;
    out.push((ok ? 'PASS ' : 'FAIL ') + name + (detail ? '  [' + detail + ']' : ''));
  }
  function ok(cond, name, detail) { log(!!cond, name, detail); }
  function near(a, b, tol, name) { log(Math.abs(a - b) <= tol, name, 'got ' + a + ', want ' + b + ' ± ' + tol); }
  function eq(a, b, name) {
    var A = JSON.stringify(a), B = JSON.stringify(b);
    log(A === B, name, 'got ' + A + ', want ' + B);
  }
  function note(text) { out.push('NOTE ' + text); }
  function done() {
    var pre = document.createElement('pre');
    pre.id = 'results';
    pre.textContent = out.join('\n') + '\nSUMMARY pass=' + pass + ' fail=' + fail + '\n';
    document.body.appendChild(pre);
    document.title = fail ? 'FAIL' : 'PASS';
  }
  return { ok: ok, near: near, eq: eq, note: note, done: done };
})();
