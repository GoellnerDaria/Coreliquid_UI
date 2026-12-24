#!/usr/bin/env python3
"""Fake coreliquid daemon - speaks the exact control protocol, no hardware needed.

    python3 tools/mock_daemon.py [socket_path] [--old] [--no-curves] [--unsaved]
    CORELIQUID_SOCKET=/tmp/coreliquid-mock.sock ./build/debug/src/coreliquid-ui

Reproduces the quirks a client has to survive: one command per connection, the
200 ms a request may take, and temp=0 until the first "sensor" read. Refuses the
requests the daemon refuses, in the same words.

--old        a daemon that predates CAPS and curves
--no-curves  a current daemon built without curve support
--unsaved    a daemon that can't save: every change answers "OK saved=0"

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
SAVED = "OK\n" if OLD or "--unsaved" not in FLAGS else "OK saved=0\n"
PATH = ARGS[0] if ARGS else os.environ.get("CORELIQUID_SOCKET", "/tmp/coreliquid-mock.sock")

MODES = (0, 1, 2, 4, 5)
GROUPS = ("radiator", "waterblock", "pump")
REQUEST_MAX = 255                    # including the newline
REQUEST_TIMEOUT = 0.2
state = {"mode": 5, "temp": 0}
profile = {}                         # id and curves of the last PROFILE


def sensors():
    time.sleep(2)                    # temp=0 until the first read
    while True:                      # the real daemon updates every 2 s
        state["temp"] = random.randint(35, 75)
        time.sleep(2)


def curve_problem(group, points):
    minimum = 60 if group == "pump" else 20
    for i, (temp, duty) in enumerate(points):
        if temp > 100:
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


def set_profile(args):
    if not CURVES:
        return "ERR curves unsupported\n"
    profile_id, *texts = args.split(" ")
    if not re.fullmatch(r"[A-Za-z0-9_-]{1,36}", profile_id):
        return "ERR bad id\n"
    curves = {}
    for group, text in zip(GROUPS, texts):
        if not re.fullmatch(r"[0-9]{1,3}:[0-9]{1,3}(,[0-9]{1,3}:[0-9]{1,3}){6}", text):
            return f"ERR bad {group} curve expected 7 temp:duty points\n"
        points = [tuple(map(int, point.split(":"))) for point in text.split(",")]
        problem = curve_problem(group, points)
        if problem:
            return f"ERR bad {group} curve {problem}\n"
        curves[group] = ",".join(f"{t}:{d}" for t, d in points)
    if len(texts) != len(GROUPS):
        return "ERR bad profile expected an id and 3 curves\n"
    profile.update(curves, id=profile_id)
    state["mode"] = 3
    return SAVED


def get_profile():
    if not CURVES:
        return "ERR curves unsupported\n"
    if not profile:
        return "ERR no profile configured\n"
    return "OK id={id} radiator={radiator} waterblock={waterblock} pump={pump}\n".format(**profile)


def set_mode(args):
    if not re.fullmatch(r"[0-9]{1,3}", args):
        return "ERR bad mode\n"
    mode = int(args)
    if mode not in MODES:
        return f"ERR unsupported mode {mode}\n"
    state["mode"] = mode
    return SAVED


def status():
    line = "OK mode={mode} temp={temp}".format(**state)
    if state["mode"] == 3:
        line += f" profile={profile['id']}"
    if not OLD:
        base = 500 + state["temp"] * 15
        line += f" pump={base + 900} fan1={base} fan2={base + 4} fan3={base - 3} wbfan={base // 2}"
    return line + "\n"


def execute(cmd):
    if cmd.startswith("MODE "):
        return set_mode(cmd[5:])
    if cmd == "STATUS":
        return status()
    if cmd == "PING":
        return "OK\n"
    if OLD:
        return "ERR unknown command\n"
    if cmd == "CAPS":
        return f"OK version=4 modes=0,1,2,4,5 persist=1 curves={int(CURVES)} rpm=1\n"
    if cmd == "PROFILE" or cmd.startswith("PROFILE "):
        return set_profile(cmd[8:])
    if cmd == "GETPROFILE":
        return get_profile()
    return "ERR unknown command\n"


def read_request(conn):
    """The request line, or the ERR answer to one that is cut off or too long."""
    deadline = time.monotonic() + REQUEST_TIMEOUT
    data = b""
    try:
        while b"\n" not in data:
            conn.settimeout(max(deadline - time.monotonic(), 0.001))
            chunk = conn.recv(4096)
            if not chunk:
                break
            data += chunk
    except socket.timeout:
        pass
    line, newline, _ = data.partition(b"\n")
    if len(line) >= REQUEST_MAX:
        return None, "ERR request too long\n"
    if not newline:
        return None, "ERR incomplete request\n" if data else ""
    if b"\0" in line:
        return None, "ERR unknown command\n"
    return line.removesuffix(b"\r").decode("latin-1"), ""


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
            try:
                cmd, answer = read_request(conn)
                conn.sendall((answer if cmd is None else execute(cmd)).encode())
            except OSError:
                pass                 # the client hung up
            conn.close()
    except KeyboardInterrupt:
        pass
    finally:
        srv.close()
        if os.path.exists(PATH):
            os.unlink(PATH)


if __name__ == "__main__":
    main()
