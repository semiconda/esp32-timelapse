"""PC side of the esp32-timelapse serial console. Run with PlatformIO's Python (it has pyserial):
    ~/.platformio/penv/Scripts/python.exe serial_console.py ports
    ... serial_console.py mon COM5 20                 # print everything for 20 s (reconnects after a reboot)
    ... serial_console.py cmd COM5 "status"           # one command; BEGIN/END dumps are saved to ./out/
    ... serial_console.py cmd COM5 "frame s0001 3 prev" --timeout 30
The port is opened with DTR and RTS low and never toggled, so opening it does not reset the board.
"""
import base64
import os
import sys
import time

import serial
import serial.tools.list_ports

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "out")
B64 = set("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=")


def open_port(port, wait=15.0):
    t0 = time.time()
    while True:
        try:
            s = serial.Serial()
            s.port = port
            s.baudrate = 115200
            s.timeout = 0.2
            s.dtr = False
            s.rts = False
            s.open()
            return s
        except serial.SerialException:
            if time.time() - t0 > wait:
                raise
            time.sleep(0.3)


def read_lines(s, port, deadline, on_line):
    """Calls on_line(text) for each line until deadline or on_line returns True. Reconnects if the port drops."""
    buf = b""
    while time.time() < deadline:
        try:
            chunk = s.read(4096)
        except serial.SerialException:
            s.close()
            print("[tl] port lost, reconnecting...", flush=True)
            s = open_port(port, wait=max(1.0, deadline - time.time()))
            print("[tl] reconnected", flush=True)
            continue
        if not chunk:
            continue
        buf += chunk
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            if on_line(line.decode("utf-8", "replace").rstrip("\r")):
                return s
    return s


def cmd(port, command, timeout):
    os.makedirs(OUT, exist_ok=True)
    s = open_port(port)
    s.reset_input_buffer()
    s.write((command + "\n").encode())
    state = {"started": False, "blob": None, "name": None, "size": 0, "code": None}
    saved = []

    def on_line(line):
        if not state["started"]:
            if line.startswith(">>> "):
                state["started"] = True
            else:
                print("[log] " + line, flush=True)  # output of other tasks before our answer
            return False
        if state["blob"] is not None:
            if line == "END":
                data = base64.b64decode("".join(state["blob"]))
                path = os.path.join(OUT, state["name"])
                with open(path, "wb") as f:
                    f.write(data)
                ok = "OK" if len(data) == state["size"] else "SIZE MISMATCH %d != %d" % (len(data), state["size"])
                print("[saved] %s (%d bytes, %s)" % (path, len(data), ok), flush=True)
                saved.append(path)
                state["blob"] = None
            elif line and set(line) <= B64:
                state["blob"].append(line)
            else:
                print("[log] " + line, flush=True)  # interleaved log line from another task
            return False
        if line.startswith("BEGIN "):
            _, name, size = line.split(" ", 2)
            state.update(blob=[], name=name, size=int(size))
            return False
        if line.startswith("<<< "):
            state["code"] = line[4:]
            print(line, flush=True)
            return True
        print(line, flush=True)
        return False

    s = read_lines(s, port, time.time() + timeout, on_line)
    s.close()
    if state["code"] is None:
        print("[tl] no answer within %.0f s" % timeout)
        return 2
    return 0 if state["code"] == "200" else 1


def mon(port, seconds):
    s = open_port(port)
    read_lines(s, port, time.time() + seconds, lambda line: print(line, flush=True) and False)
    s.close()


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    a = sys.argv[1:]
    if not a or a[0] == "ports":
        for p in serial.tools.list_ports.comports():
            print(p.device, "|", p.description, "|", p.hwid)
        return 0
    if a[0] == "mon":
        mon(a[1], float(a[2]) if len(a) > 2 else 15)
        return 0
    if a[0] == "cmd":
        timeout = 20.0
        if "--timeout" in a:
            i = a.index("--timeout")
            timeout = float(a[i + 1])
            del a[i:i + 2]
        return cmd(a[1], a[2], timeout)
    print(__doc__)
    return 1


if __name__ == "__main__":
    sys.exit(main())
