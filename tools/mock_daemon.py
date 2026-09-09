#!/usr/bin/env python3
"""Fake coreliquid daemon - speaks the exact control protocol, no hardware needed.

    python3 tools/mock_daemon.py [socket_path]      # default /tmp/coreliquid-mock.sock
    CORELIQUID_SOCKET=/tmp/coreliquid-mock.sock ./build/debug/src/coreliquid-ui

Reproduces the quirks a client has to survive: one command per connection, the
200 ms read timeout, temp=0 until the first "sensor" read, and mode 3 rejected.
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

PATH = sys.argv[1] if len(sys.argv) > 1 else os.environ.get(
    "CORELIQUID_SOCKET", "/tmp/coreliquid-mock.sock")
state = {"mode": 5, "temp": 0}


def sensors():
    while True:                      # the real daemon updates every 2 s
        state["temp"] = random.randint(35, 75)
        time.sleep(2)


def execute(cmd):
    m = re.fullmatch(r"MODE\s*([+-]?\d+).*", cmd)   # sscanf: separator may be empty
    if m:
        mode = int(m.group(1))
        if mode < 0 or mode > 5 or mode == 3:
            return f"ERR unsupported mode {mode}\n"
        state["mode"] = mode
        return "OK\n"
    if cmd == "STATUS":
        return "OK mode={mode} temp={temp}\n".format(**state)
    if cmd == "PING":
        return "OK\n"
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
