#!/usr/bin/env python3
"""Fake coreliquid daemon - speaks the exact control protocol, no hardware needed.

    python3 tools/mock_daemon.py [socket_path] [--old] [--no-curves]
    CORELIQUID_SOCKET=/tmp/coreliquid-mock.sock ./build/debug/src/coreliquid-ui

Reproduces the quirks a client has to survive: one command per connection, the
200 ms read timeout, and temp=0 until the first "sensor" read. Validates curves
the way the daemon does. --old behaves like a daemon that predates CAPS and
curves; --no-curves like a current daemon built without curve support.
To exercise the error paths: kill it (-> ENOENT), chmod 000 the socket
(-> EACCES), or touch a plain file at the path (-> ECONNREFUSED).
"""
import os
import random
import re
import socket
import sys
import threading
import time

FLAGS = {a for a in sys.argv[1:] if a.startswith("--")}
ARGS = [a for a in sys.argv[1:] if not a.startswith("--")]
OLD = "--old" in FLAGS
CURVES = not OLD and "--no-curves" not in FLAGS
PATH = ARGS[0] if ARGS else os.environ.get("CORELIQUID_SOCKET", "/tmp/coreliquid-mock.sock")

ZONES = 5
PUMP = 4
state = {"mode": 5, "temp": 0}
curves = {}


def sensors():
    time.sleep(2)                    # temp=0 until the first read
    while True:                      # the real daemon updates every 2 s
        state["temp"] = random.randint(35, 75)
        time.sleep(2)


def curve_problem(zone, points):
    minimum = 60 if zone == PUMP else 20
    for i, (temp, duty) in enumerate(points):
        if temp < 0 or temp > 100:
            return "temperature out of range"
        if i and temp <= points[i - 1][0]:
            return "temperatures not ascending"
        if duty > 100:
            return "duty above 100"
        if duty < minimum:
            return "duty below minimum"
    if points[-1][1] != 100 or points[-1][0] > 85:
        return "last point must be 100 percent at 85 degrees or less"
    return None


def set_curve(args):
    if not CURVES:
        return "ERR curves unsupported\n"
    m = re.match(r"\s*(-?\d+)(.*)", args)
    if not m:
        return "ERR bad zone\n"
    zone = int(m.group(1))
    if not 0 <= zone < ZONES:
        return f"ERR bad zone {zone}\n"
    points = [(int(t), int(d)) for t, d in re.findall(r"(-?\d+):(-?\d+)", m.group(2))]
    if len(points) != 7 or not re.fullmatch(r"(\s*-?\d+:-?\d+){7}\s*", m.group(2)):
        return "ERR bad curve expected 7 temp:duty points\n"
    problem = curve_problem(zone, points)
    if problem:
        return f"ERR bad curve {problem}\n"
    curves[zone] = points
    return "OK\n"


def status():
    line = "OK mode={mode} temp={temp}".format(**state)
    if not OLD:
        base = 500 + state["temp"] * 15
        line += f" pump={base + 900} fan1={base} fan2={base + 4} fan3={base - 3} wbfan={base // 2}"
    return line + "\n"


def execute(cmd):
    m = re.fullmatch(r"MODE\s*([+-]?\d+).*", cmd)   # sscanf: separator may be empty
    if m:
        mode = int(m.group(1))
        if mode < 0 or mode > 5 or (mode == 3 and not CURVES):
            return f"ERR unsupported mode {mode}\n"
        if mode == 3 and len(curves) != ZONES:
            return "ERR no curve configured\n"
        state["mode"] = mode
        return "OK\n"
    if cmd == "STATUS":
        return status()
    if cmd == "PING":
        return "OK\n"
    if OLD:
        return "ERR unknown command\n"
    if cmd == "CAPS":
        modes = "0,1,2,3,4,5" if CURVES else "0,1,2,4,5"
        return f"OK version=3 modes={modes} persist=1 curves={int(CURVES)} rpm=1\n"
    if cmd.startswith("CURVE "):
        return set_curve(cmd[6:])
    m = re.match(r"GETCURVE\s*(-?\d+)", cmd)
    if m:
        if not CURVES:
            return "ERR curves unsupported\n"
        zone = int(m.group(1))
        if not 0 <= zone < ZONES:
            return f"ERR bad zone {zone}\n"
        if zone not in curves:
            return "ERR no curve configured\n"
        points = ",".join(f"{t}:{d}" for t, d in curves[zone])
        return f"OK zone={zone} curve={points}\n"
    return "ERR unknown command\n"


def main():
    if os.path.exists(PATH):
        os.unlink(PATH)
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    srv.bind(PATH)
    os.chmod(PATH, 0o660)
    srv.listen(4)
    threading.Thread(target=sensors, daemon=True).start()
    print(f"mock daemon listening on {PATH}", flush=True)
    try:
        while True:
            conn, _ = srv.accept()
            conn.settimeout(0.2)
            try:
                data = conn.recv(255)
                if data:
                    cmd = data.decode("ascii", "replace").split("\n")[0].split("\r")[0]
                    conn.sendall(execute(cmd).encode())
            except socket.timeout:
                pass
            conn.close()
    except KeyboardInterrupt:
        pass
    finally:
        srv.close()
        if os.path.exists(PATH):
            os.unlink(PATH)


if __name__ == "__main__":
    main()
