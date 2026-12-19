"""Copy every photo (and the log) of one session to the PC over the serial console, on one open port.
Run with PlatformIO's Python (it has pyserial):
    ~/.platformio/penv/Scripts/python.exe fetch_session.py COM5 s0020 333 prev photos/
    arguments: port, session ID, number of photos, size ("prev" for the preview or "full" for the photo), folder
Saves log.csv and prev-000001.jpg, prev-000002.jpg, ... in the folder (created if missing).
"""
import base64, os, sys, time
import serial
if len(sys.argv) != 6:
    print(__doc__); sys.exit(1)
port, sid, n, size, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4], sys.argv[5]
os.makedirs(out, exist_ok=True)
B64 = set("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=")
s = serial.Serial(); s.port = port; s.baudrate = 115200; s.timeout = 0.5; s.dtr = False; s.rts = False; s.open()
def run(cmd, path):
    s.reset_input_buffer(); s.write((cmd + "\n").encode())
    buf, blob, t0 = b"", None, time.time()
    while time.time() - t0 < 30:
        buf += s.read(65536)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1); line = line.decode("ascii", "replace").strip()
            if line.startswith("BEGIN "): blob = []
            elif line == "END" and blob is not None:
                open(path, "wb").write(base64.b64decode("".join(blob))); blob = None
            elif blob is not None and line and set(line) <= B64: blob.append(line)
            elif line.startswith("<<< "): return line[4:]
    return "timeout"
t0 = time.time()
print("log", run(f"log {sid}", os.path.join(out, "log.csv")), flush=True)
bad = 0
for i in range(1, n + 1):
    r = run(f"frame {sid} {i} {size}", os.path.join(out, f"{size}-{i:06d}.jpg"))
    if r != "200": bad += 1; print("frame", i, r, flush=True)
print(f"done {n} frames in {time.time()-t0:.0f} s, {bad} failed")
