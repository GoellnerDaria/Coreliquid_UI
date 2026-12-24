#!/usr/bin/env python3
"""Fake coreliquid daemon - speaks the exact control protocol, no hardware needed.

    python3 tools/mock_daemon.py [socket_path] [--old | --v3] [--no-curves] [--unsaved]
                                 [--no-cooler] [--no-sensor] [--no-pump]
    CORELIQUID_SOCKET=/tmp/coreliquid-mock.sock ./build/debug/src/coreliquid-ui

Reproduces the quirks a client has to survive: one command per connection, the
200 ms a request may take, and temp=0 until the first "sensor" read. Refuses the
requests the daemon refuses, in the same words.

--old        the first daemon with a socket: no CAPS, no speeds, nothing saved
--v3         the one before PROFILE: CAPS says version=3, custom curves are set
             zone by zone with CURVE, and STATUS never names a profile
--no-curves  a daemon built without curve support
--unsaved    a daemon that can't save: every change answers "OK saved=0"
--no-cooler  start with the cooler disconnected. Not with --old or --v3, which
             exited without one
--no-sensor  start without a CPU temperature: sensor=0, temp=0, and speeds as if
             the CPU were hot. Not with --old or --v3 either, for the same reason
--no-pump    start with the pump stopped: pump=0 while the fans keep turning. Not
             with --old or --v3 either

These can also be changed while the mock runs, with a request that the real daemon
doesn't have:

    echo MOCK aio=0 | nc -U /tmp/coreliquid-mock.sock       # aio=1 to plug it in
    echo MOCK sensor=0 | nc -U /tmp/coreliquid-mock.sock    # sensor=1 to repair it
    echo MOCK pump=0 | nc -U /tmp/coreliquid-mock.sock      # pump=1 to start it again

The real daemon takes three failed readings, about 6 s, to report sensor=0. The
mock does so at once. pump=0 is a plain reading, and it is up to the client to wait
for a few of them.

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
V3 = "--v3" in FLAGS
CURVES = not OLD and "--no-curves" not in FLAGS
SAVED = "OK\n" if "--unsaved" not in FLAGS else "OK saved=0\n"
UNKNOWN = FLAGS - {"--old", "--v3", "--no-curves", "--unsaved", "--no-cooler", "--no-sensor",
                   "--no-pump"}
if UNKNOWN or (OLD and V3) or (FLAGS & {"--no-cooler", "--no-sensor", "--no-pump"}
                                 and (OLD or V3)):
    sys.exit(__doc__)
PATH = ARGS[0] if ARGS else os.environ.get("CORELIQUID_SOCKET", "/tmp/coreliquid-mock.sock")

MODES = (0, 1, 2, 4, 5)
GROUPS = ("radiator", "waterblock", "pump")
ZONES = 5                            # --v3: radiator 1 to 3, waterblock, pump
REQUEST_MAX = 255                    # including the newline
REQUEST_TIMEOUT = 0.2
state = {"mode": 5, "temp": 0}
hardware = {"aio": int("--no-cooler" not in FLAGS),      # what a MOCK request changes
            "sensor": int("--no-sensor" not in FLAGS),
            "pump": int("--no-pump" not in FLAGS)}
DISCONNECTED = "ERR cooler not connected\n"
profile = {}                         # id and curves of the last PROFILE
zones = {}                           # --v3 only: the curve text of each zone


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
    if not hardware["aio"]:
        return DISCONNECTED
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
    if not hardware["aio"]:
        return DISCONNECTED
    state["mode"] = mode
    return SAVED


def execute_before_v4(cmd):
    """What --old and --v3 answer, or None where they agree with today's daemon."""
    m = re.match(r"MODE\s*([+-]?\d+)", cmd)   # sscanf: loose about spaces and the rest
    if m:
        mode = int(m.group(1))
        if not 0 <= mode <= 5 or (mode == 3 and not (V3 and CURVES)):
            return f"ERR unsupported mode {mode}\n"
        if mode == 3 and len(zones) != ZONES:
            return "ERR no curve configured\n"
        state["mode"] = mode
        return "OK\n"
    if cmd in ("STATUS", "PING"):
        return None
    if V3 and cmd == "CAPS":
        modes = "0,1,2,3,4,5" if CURVES else "0,1,2,4,5"
        return f"OK version=3 modes={modes} persist=1 curves={int(CURVES)} rpm=1\n"
    if V3 and cmd.startswith("CURVE "):
        return set_zone(cmd[6:])
    m = re.match(r"GETCURVE\s*([+-]?\d+)", cmd)
    if V3 and m:
        zone = int(m.group(1))
        if not CURVES:
            return "ERR curves unsupported\n"
        if not 0 <= zone < ZONES:
            return f"ERR bad zone {zone}\n"
        if zone not in zones:
            return "ERR no curve configured\n"
        return f"OK zone={zone} curve={zones[zone]}\n"
    return "ERR unknown command\n"


def set_zone(args):
    if not CURVES:
        return "ERR curves unsupported\n"
    m = re.match(r"\s*([+-]?\d+)", args)
    if not m:
        return "ERR bad zone\n"
    zone = int(m.group(1))
    if not 0 <= zone < ZONES:
        return f"ERR bad zone {zone}\n"
    points = [tuple(map(int, p.split(":"))) for p in args[m.end():].split()
              if re.fullmatch(r"\d+:\d+", p)]
    if len(points) != 7 or len(args[m.end():].split()) != 7:
        return "ERR bad curve expected 7 temp:duty points\n"
    problem = curve_problem("pump" if zone == ZONES - 1 else "fan", points)
    if problem:
        return f"ERR bad curve {problem}\n"
    zones[zone] = ",".join(f"{t}:{d}" for t, d in points)
    return "OK\n"


def status():
    temp = state["temp"] if hardware["sensor"] else 0
    line = f"OK mode={state['mode']} temp={temp}"
    if not OLD and not V3:
        line += " aio={aio} sensor={sensor}".format(**hardware)
    if state["mode"] == 3 and not V3:
        line += f" profile={profile['id']}"
    if not OLD and hardware["aio"]:
        base = 500 + (temp if hardware["sensor"] else 100) * 15
        pump = base + 900 if hardware["pump"] else 0
        line += f" pump={pump} fan1={base} fan2={base + 4} fan3={base - 3} wbfan={base // 2}"
    return line + "\n"


def execute(cmd):
    if OLD or V3:
        answer = execute_before_v4(cmd)
        if answer is not None:
            return answer
    if cmd.startswith("MODE "):
        return set_mode(cmd[5:])
    if cmd == "STATUS":
        return status()
    if cmd == "PING":
        return "OK\n"
    if cmd == "CAPS":
        return f"OK version=4 modes=0,1,2,4,5 persist=1 curves={int(CURVES)} rpm={hardware['aio']}\n"
    if cmd == "PROFILE" or cmd.startswith("PROFILE "):
        return set_profile(cmd[8:])
    if cmd == "GETPROFILE":
        return get_profile()
    m = re.fullmatch(r"MOCK (\w+)=([01])", cmd)
    if m and m.group(1) in hardware and not (OLD or V3):
        hardware[m.group(1)] = int(m.group(2))
        return "OK\n"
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
    if not newline and not (data and (OLD or V3)):   # they took what had arrived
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
