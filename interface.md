# Control socket interface

Everything a front-end needs to talk to the `coreliquid_driver` daemon: the
transport, the wire protocol byte for byte, the permission model, every failure
mode, ready-to-copy client code, and a mock daemon to develop against without
the hardware.

No knowledge of the driver's C source is required, but every statement here is
derived from `src/my_msi_driver.c`; [§12](#12-where-this-is-implemented) points
at the exact functions if you need to extend the protocol.

---

## 1. Architecture

```
   your UI (unprivileged, member of group "coreliquid")
        │
        │  AF_UNIX / SOCK_STREAM — one line of ASCII per connection
        ▼
   /run/coreliquid/control.sock        (srw-rw---- root:coreliquid)
        │
   my_msi_driver -M <mode> startd      (root, systemd service)
        │  ├─ every 2 s: read CPU temp via libsensors → push to AIO via HID
        │  └─ in between: accept() a client, answer it, close
        ▼
   MSI MEG CoreLiquid S360   (USB HID, VID 0x0db0, PID 0x6a05)
```

The daemon owns the HID device exclusively. Your UI never touches HID or
libsensors — it only sends text commands over the socket.

There is **no push channel**. The daemon never sends anything unsolicited; a UI
that wants live temperature polls `STATUS`.

---

## 2. Prerequisites

### 2.1 The `coreliquid` group

The socket is `root:coreliquid` mode `0660`, inside a directory that is
`root:coreliquid` mode `0750`. A process that is neither root nor in the group
gets `EACCES` on `connect()` — and on the directory too, so it cannot even
`stat()` the socket.

```bash
sudo groupadd -f coreliquid
sudo usermod -aG coreliquid $USER
# log out and back in — group membership is only picked up at login
```

If the group does not exist **when the daemon starts**, it logs
`No coreliquid group, control socket restricted to root` and the socket stays
root-only. Creating the group afterwards does not fix a running daemon; it must
be restarted. A UI running as a normal user will otherwise never connect, so
detect this case and print the fix rather than a generic error.

Checking membership from the UI, without connecting:

```python
import os, grp

def in_control_group() -> bool:
    try:
        gid = grp.getgrnam("coreliquid").gr_gid
    except KeyError:
        return False            # group does not exist at all
    return gid in os.getgroups() or os.geteuid() == 0
```

Note the subtlety worth its own message: `usermod -aG` succeeded but the user
has not logged out yet → `getgrnam` finds the group, `os.getgroups()` does not
contain it. That is the "please log out and back in" state.

### 2.2 The daemon must be running with `startd`

The socket exists only while the daemon runs. `my_msi_driver -M 2` without
`startd` sets the mode once and exits without ever creating a socket.

```bash
sudo cp my_msi_driver.service /etc/systemd/system/   # edit ExecStart path first
sudo systemctl daemon-reload
sudo systemctl enable --now my_msi_driver.service
```

`RuntimeDirectory=coreliquid` in the unit makes systemd create `/run/coreliquid`
at start and remove it at stop. The daemon also `mkdir`s it itself, so it works
when launched by hand as root.

---

## 3. Transport semantics

| Property | Value |
| --- | --- |
| Address family | `AF_UNIX` |
| Socket type | `SOCK_STREAM` |
| Path | `/run/coreliquid/control.sock` |
| Listen backlog | 4 |
| Requests per connection | **exactly one** |
| Who closes the connection | the daemon, right after sending the answer |
| Encoding | ASCII, case-sensitive |
| Max request read | 255 bytes, in a **single** `recv()` |
| Max answer | < 256 bytes, always one line ending in `\n` |
| Daemon-side recv/send timeout | 200 ms, armed after `accept()` |

Rules that follow from that, and that a client **must** respect:

1. **One command per connection.** Connect → write the command → read until EOF
   → close. Do not keep a session open or pipeline commands: the daemon closes
   the socket after the first answer, and a second write gets `EPIPE`.
2. **Send the command in a single `write()`, immediately after connecting.**
   The daemon does one `recv()` with a 200 ms timeout. A command split across
   two writes, or delayed by more than 200 ms, is silently dropped and the
   connection is closed with no answer.
3. **A trailing newline is optional.** The request is truncated at the first
   `\r` or `\n`; `"STATUS\n"` and `"STATUS"` are equivalent, and anything after
   the first line is ignored.
4. **No leading whitespace.** `" STATUS"` is not `STATUS` — it is an unknown
   command.
5. **Serialize your requests.** The daemon handles clients one at a time. With a
   backlog of 4, a burst of concurrent connections from a UI can hit the limit.
   A single request queue in the UI avoids the whole question.

### Latency and timeouts

The daemon spends nearly all of its time inside `poll()` on the listening
socket, so a connection is normally accepted and answered within a few
milliseconds. It can serve several clients within one 2 s window. The exception
is the instant it is reading the sensor and writing the HID report; your
connection then waits in the backlog until it returns to `poll()`.

**Use a 2-second timeout on connect, write and read.** That covers one cycle of
the temperature loop with margin. On timeout, treat the daemon as unhealthy and
back off rather than retrying tightly.

---

## 4. Command reference

Every answer is a single line: `OK` (optionally followed by data) or `ERR`
followed by a human-readable reason, terminated by `\n`.

### `PING`

```
→ PING
← OK
```

Liveness check. Use it to tell "socket file exists but nothing is listening"
(stale) apart from a healthy daemon.

### `STATUS`

```
→ STATUS
← OK mode=5 temp=42
```

- `mode` — the currently active cooling mode, `0`–`5` (see [§5](#5-cooling-modes)).
- `temp` — the last CPU temperature in whole °C that the daemon read and pushed
  to the AIO. It is **`0` until the first sensor read completes**, so a UI that
  connects right after service start can legitimately see `temp=0`. Render that
  as "—", not as "0 °C".

Parse permissively — match `mode=(\d+)` and `temp=(-?\d+)` rather than splitting
on fixed positions, so added fields don't break your client.

The value is refreshed every 2 seconds by the daemon's own loop. Polling faster
gains you nothing; **1–2 s is the right UI cadence**.

### `MODE <n>`

```
→ MODE 0
← OK

→ MODE 3
← ERR unsupported mode 3

→ MODE 9
← ERR unsupported mode 9

→ MODE
← ERR unknown command
```

Applies the cooling mode immediately (HID reports `0x40` then `0x41`) and
updates the value reported by `STATUS`. Accepted values: `0, 1, 2, 4, 5`.
`3` (CUSTOMIZE) and anything outside `0–5` are rejected.

The parser is `sscanf(cmd, "MODE %d")`, so:

- the separator is *any* run of whitespace, **including none**: `MODE 2`,
  `MODE  2`, `MODE\t2` and even `MODE2` all set mode 2;
- an explicit sign is accepted: `MODE -1` → `ERR unsupported mode -1`;
- trailing junk after the number is ignored (`MODE 2 please` → `OK`);
- the keyword is case-sensitive (`mode 2` → `ERR unknown command`), and any
  other character between the keyword and the number breaks the match
  (`MODEX 1` → `ERR unknown command`);
- a missing or non-numeric argument makes the whole command unrecognised, which
  is why `MODE` alone answers `ERR unknown command` rather than a mode error.

Send the canonical `MODE <n>` form; the tolerant cases are documented so you can
recognise them, not so you rely on them.

**`OK` means "sent", not "applied".** The return value of `hid_write()` is not
checked, so an unplugged or wedged AIO still answers `OK`. Reconcile against the
next `STATUS` and, if it matters, against whether the service is still alive.

### Anything else

```
→ HELLO
← ERR unknown command
```

### Answer grammar

```
answer   = "OK" [ SP data ] LF
         | "ERR" SP reason LF
data     = "mode=" 1*DIGIT SP "temp=" 1*DIGIT       ; STATUS only
reason   = "unsupported mode " [ "-" ] 1*DIGIT
         | "unknown command"
```

Treat any line starting with `OK` as success and anything else as failure. Do
not hard-code the reason strings beyond showing them to the user.

---

## 5. Cooling modes

| Value | Name | Notes |
| --- | --- | --- |
| 0 | SILENT | quietest curve |
| 1 | BALANCE | |
| 2 | GAME | |
| 3 | CUSTOMIZE | **rejected by the driver** — hide it, or show it disabled |
| 4 | DEFAULT | constant speed |
| 5 | SMART | default of the shipped service unit |

The temperature→speed curves for SILENT, BALANCE and GAME are MSI's, reproduced
in `pictures/silent.png`, `pictures/balance.png` and `pictures/game.png`. They
make good tooltips or a detail panel.

The curves live in the AIO firmware, not in the driver, so the UI can neither
read nor edit them. There is no per-fan or per-RPM control in this protocol.

---

## 6. Failure modes to handle

Map each of these to a distinct UI state — they need different user actions.

| Symptom at the socket | Meaning | What to tell the user |
| --- | --- | --- |
| `ENOENT` on connect | daemon not running, or running without `startd` | "Driver service is not running" + offer to start it |
| `EACCES` on connect or on the directory | not in the `coreliquid` group, or the group didn't exist when the daemon started | show the `groupadd`/`usermod` commands; check the "not logged in again yet" case |
| `ECONNREFUSED` | socket file left behind, no listener | daemon was killed; suggest restarting the service |
| connect/read timeout | daemon wedged, or backlog full | "not responding"; stop polling, back off |
| EOF with no data | your command arrived later than 200 ms after connect, or was empty | client bug — send the command in one write straight after connect |
| `ERR unsupported mode n` | mode 3, or out of range | should not reach the daemon; validate in the UI |
| socket disappears while running | service stopped, or daemon exited on its own (below) | fall back to the "not running" state, retry periodically |

**Stale sockets are real.** Only `SIGTERM` is handled (and shutdown takes up to
2 s, until the current sleep ends). A daemon killed with `SIGINT` (Ctrl-C when
run by hand), `SIGHUP` or `SIGKILL` leaves the socket file behind, and clients
then get `ECONNREFUSED` instead of `ENOENT`. Under systemd this window is short:
`RuntimeDirectory=` removes the directory on stop and `Restart=on-failure`
brings the daemon back.

**The daemon can exit by itself.** Its main loop only starts if libsensors
exposes a `coretemp` or `k10temp` chip with a `temp1` input. On a machine where
it doesn't, the daemon sets the mode, finds no sensor, unlinks the socket and
exits — your UI sees a successful start followed by `ENOENT`. If
`systemctl is-active` reports the service inactive right after starting it,
surface "no supported CPU temperature sensor found".

---

## 7. Reference client (Python)

Dependency-free, stdlib only. This is the whole protocol.

```python
import os
import re
import socket

SOCKET_PATH = os.environ.get("CORELIQUID_SOCKET", "/run/coreliquid/control.sock")
TIMEOUT = 2.0

MODES = {0: "Silent", 1: "Balance", 2: "Game", 4: "Default", 5: "Smart"}


class DriverError(Exception):
    """The daemon answered ERR, or could not be reached."""


class CoreLiquid:
    def __init__(self, path: str = SOCKET_PATH, timeout: float = TIMEOUT):
        self.path = path
        self.timeout = timeout

    def _request(self, command: str) -> str:
        """Send one command, return the answer line without its newline."""
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
            s.settimeout(self.timeout)
            try:
                s.connect(self.path)
                s.sendall(command.encode("ascii") + b"\n")   # single write
                chunks = []
                while True:                                  # read until EOF
                    chunk = s.recv(256)
                    if not chunk:
                        break
                    chunks.append(chunk)
            except FileNotFoundError:
                raise DriverError("driver daemon is not running") from None
            except PermissionError:
                raise DriverError("not a member of the 'coreliquid' group") from None
            except ConnectionRefusedError:
                raise DriverError("stale socket, daemon is not listening") from None
            except socket.timeout:
                raise DriverError("driver daemon is not responding") from None

        answer = b"".join(chunks).decode("ascii", "replace").strip()
        if not answer:
            raise DriverError("no answer from driver daemon")
        if not answer.startswith("OK"):
            raise DriverError(answer[4:] if answer.startswith("ERR ") else answer)
        return answer

    def ping(self) -> bool:
        try:
            self._request("PING")
            return True
        except DriverError:
            return False

    def status(self) -> dict:
        answer = self._request("STATUS")
        mode = re.search(r"mode=(\d+)", answer)
        temp = re.search(r"temp=(-?\d+)", answer)
        return {
            "mode": int(mode.group(1)) if mode else None,
            # temp is 0 until the first sensor read; treat that as "unknown"
            "temp": int(temp.group(1)) if temp else None,
        }

    def set_mode(self, mode: int) -> None:
        if mode not in MODES:
            raise ValueError(f"unsupported mode {mode}")
        self._request(f"MODE {mode}")


if __name__ == "__main__":
    aio = CoreLiquid()
    print(aio.status())
    aio.set_mode(5)
```

### Polling loop for a GUI

Do the socket I/O off the UI thread — `connect()` can block for the whole
timeout.

```python
import threading, time

def poll(aio, on_update, on_error, stop_event, interval=2.0):
    while not stop_event.is_set():
        try:
            on_update(aio.status())
            delay = interval
        except DriverError as e:
            on_error(str(e))
            delay = 5.0          # back off while the daemon is down
        if stop_event.wait(delay):
            return
```

`on_update` / `on_error` must marshal back to the toolkit's main thread
(`GLib.idle_add`, `QMetaObject.invokeMethod`, `root.after`, …).

---

## 8. Reference client (TypeScript / Node, for Electron or Tauri)

```ts
import { createConnection } from "node:net";

const SOCKET_PATH = process.env.CORELIQUID_SOCKET ?? "/run/coreliquid/control.sock";
const TIMEOUT = 2000;

export function request(command: string): Promise<string> {
  return new Promise((resolve, reject) => {
    const sock = createConnection(SOCKET_PATH);
    const chunks: Buffer[] = [];
    sock.setTimeout(TIMEOUT);
    sock.on("connect", () => sock.end(command + "\n"));  // write + half-close
    sock.on("data", (c) => chunks.push(c));
    sock.on("timeout", () => { sock.destroy(); reject(new Error("timeout")); });
    sock.on("error", (e: NodeJS.ErrnoException) => {
      reject(new Error(
        e.code === "ENOENT" ? "driver daemon is not running" :
        e.code === "EACCES" ? "not a member of the 'coreliquid' group" :
        e.code === "ECONNREFUSED" ? "stale socket, daemon is not listening" :
        e.message));
    });
    sock.on("close", () => {
      const answer = Buffer.concat(chunks).toString("ascii").trim();
      if (!answer) reject(new Error("no answer from driver daemon"));
      else if (!answer.startsWith("OK")) reject(new Error(answer));
      else resolve(answer);
    });
  });
}

export async function status() {
  const a = await request("STATUS");
  return {
    mode: Number(a.match(/mode=(\d+)/)?.[1] ?? NaN),
    temp: Number(a.match(/temp=(-?\d+)/)?.[1] ?? NaN),
  };
}

export const setMode = (m: number) => request(`MODE ${m}`);
```

`sock.end(data)` writes and half-closes; the daemon still answers on the other
half of the connection, and `close` fires when it hangs up. In Electron, run
this in the main process and expose it over IPC — the renderer has no socket
access.

---

## 9. Reference client (C, for a GTK/Qt native UI)

```c
#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define CONTROL_SOCK "/run/coreliquid/control.sock"

/* Sends one command, stores the answer line in buf.
   Returns 0 on success, -errno on failure. */
int cl_request(const char *cmd, char *buf, size_t size)
{
    int fd, ret = 0;
    ssize_t n;
    struct sockaddr_un addr;
    struct timeval tv = { .tv_sec = 2, .tv_usec = 0 };

    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return -errno;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, CONTROL_SOCK, sizeof(addr.sun_path) - 1);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        ret = -errno;               /* ENOENT / EACCES / ECONNREFUSED */
        close(fd);
        return ret;
    }
    /* One write, straight after connect: the daemon reads once, 200 ms timeout */
    if (write(fd, cmd, strlen(cmd)) < 0) {
        ret = -errno;
        close(fd);
        return ret;
    }
    n = read(fd, buf, size - 1);
    close(fd);
    if (n <= 0)
        return n < 0 ? -errno : -ENODATA;
    buf[n] = '\0';
    buf[strcspn(buf, "\r\n")] = '\0';
    return strncmp(buf, "OK", 2) == 0 ? 0 : -EPROTO;
}
```

Never call this from the paint/event thread; use a worker thread, or your
toolkit's async I/O (`GSocketClient`, `QLocalSocket`) with the same rules.

---

## 10. Shell, for scripts and quick checks

```bash
echo MODE 0 | nc -U /run/coreliquid/control.sock        # openbsd-netcat
echo STATUS | socat - UNIX-CONNECT:/run/coreliquid/control.sock
```

Bash has no `/dev/tcp` equivalent for Unix sockets, so without `socat` or `nc`:

```bash
python3 -c 'import socket,sys
s=socket.socket(socket.AF_UNIX);s.connect("/run/coreliquid/control.sock")
s.sendall(sys.argv[1].encode());print(s.recv(256).decode().strip())' STATUS
```

---

## 11. Things the protocol does not do

### 11.1 Controlling the service itself

There is no start/stop/restart command — that is systemd's job, and it needs
privileges the socket deliberately does not grant.

Read-only state needs no privileges:

```bash
systemctl is-active my_msi_driver.service     # active | inactive | failed
systemctl show -p ActiveState,SubState --value my_msi_driver.service
journalctl -u my_msi_driver.service -n 50 --no-pager
```

Start/stop/restart requires authorization. Options, best first:

1. **Ask polkit.** `systemctl start my_msi_driver.service` from a desktop
   session triggers the standard authentication dialog. Nothing to install; the
   user types their password. From code, call the systemd D-Bus API
   (`org.freedesktop.systemd1.Manager.StartUnit`) so the polkit agent prompt is
   wired up correctly.
2. **Ship a polkit rule** letting the `coreliquid` group manage exactly that one
   unit, if the UI should start/stop without a password:

   ```javascript
   /* /etc/polkit-1/rules.d/50-coreliquid.rules */
   polkit.addRule(function (action, subject) {
       if (action.id == "org.freedesktop.systemd1.manage-units" &&
           action.lookup("unit") == "my_msi_driver.service" &&
           subject.isInGroup("coreliquid")) {
           return polkit.Result.YES;
       }
   });
   ```
3. **Don't.** A UI that reports "the service is not running, run
   `sudo systemctl start my_msi_driver`" is a perfectly reasonable v1.

Do **not** use `systemctl reload`: the unit's `ExecReload` sends `SIGHUP`, which
the daemon does not handle, so it dies (and leaves a stale socket behind, until
`Restart=on-failure` brings it back). `restart` is the only safe form.

### 11.2 Persisting the mode

**A mode set over the socket is not persisted.** It lives in the daemon's
memory; on restart the daemon reverts to the `-M` value in
`ExecStart=/…/my_msi_driver -M 5 startd`.

Two ways to make a UI's choice stick:

- **Re-apply on login** (recommended, no root): store the choice in the UI's own
  config and send `MODE n` at startup / from an autostart entry, retrying while
  the socket is not there yet.
- **Edit the unit** (needs root): rewrite the `-M` argument. Prefer a drop-in
  over editing the shipped file —
  `/etc/systemd/system/my_msi_driver.service.d/mode.conf` with an empty
  `ExecStart=` line followed by the new one — then `daemon-reload` + `restart`.
  This restarts the daemon, so the socket disappears for a moment and your
  reconnect logic must cope.

### 11.3 Not available at all

No fan/pump RPM readback, no custom curves (mode 3 is rejected), no display or
RGB control, no per-fan control, no event/subscription push, no protocol
version or capability query, and no authentication beyond Unix file permissions.
Any client that can reach the socket can change the mode.

---

## 12. Where this is implemented

All in `src/my_msi_driver.c`:

| Function | Role |
| --- | --- |
| `control_open()` | creates `/run/coreliquid`, binds and `listen()`s, chowns to the `coreliquid` group, sets `0750`/`0660` |
| `control_execute()` | **the command parser** — add new commands here |
| `control_serve()` | one `accept` → 200 ms `recv` → answer → `close` |
| `control_poll()` | serves clients during the 2 s gap between temperature reads |
| `monitor_cpu_temperature()` | the daemon loop; updates `current_temp`, pushes it to the AIO |
| `set_fan_mode()` | HID reports `0x40`/`0x41` that apply a mode |

Constants worth knowing: `CONTROL_DIR`, `CONTROL_SOCK` and `CONTROL_GROUP` at
the top of the file.

Adding a command is a single `else if` in `control_execute()`, writing its
answer into `answer` with `snprintf`. Keep `OK`/`ERR` as the first token so
existing clients keep working, and keep answers on one line under 256 bytes.

---

## 13. Developing without the hardware

This mock speaks the exact protocol, including one-command-per-connection and
the 200 ms read timeout.

```python
#!/usr/bin/env python3
"""Fake coreliquid daemon. Run: python3 mock_daemon.py [socket_path]"""
import os, random, re, socket, sys, threading, time

PATH = sys.argv[1] if len(sys.argv) > 1 else "/tmp/coreliquid-mock.sock"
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

if os.path.exists(PATH):
    os.unlink(PATH)
srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
srv.bind(PATH)
os.chmod(PATH, 0o660)
srv.listen(4)
threading.Thread(target=sensors, daemon=True).start()
print(f"mock daemon listening on {PATH}")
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
finally:
    os.unlink(PATH)
```

Point your client at `/tmp/coreliquid-mock.sock` — make the path a constructor
argument or an env var (`CORELIQUID_SOCKET`) so switching between mock and real
daemon needs no code change.

To exercise the error paths: kill the mock (→ `ENOENT`), `chmod 000` the socket
(→ `EACCES`), or `touch` a plain file at the path (→ `ECONNREFUSED`).

---

## 14. UI checklist

- [ ] Five selectable modes; mode 3 absent, or disabled with a reason.
- [ ] Live temperature from `STATUS`, polled every 1–2 s, on a worker thread.
- [ ] `temp=0` rendered as "—" (no reading yet), not as 0 °C.
- [ ] Optimistic mode switch, reconciled against the next `STATUS` — the daemon
      is authoritative, and another client or a restart can change the mode.
- [ ] Distinct states for: not running / not permitted / not responding /
      healthy, each with the concrete command that fixes it.
- [ ] The "in the group but not logged in again yet" case called out separately.
- [ ] Reconnect with backoff while the daemon is down; never a tight retry loop.
- [ ] Requests serialized through one queue; never concurrent connections.
- [ ] Socket path configurable, for the mock and for non-standard installs.
- [ ] Curve pictures from `pictures/` as tooltips or a detail panel.
- [ ] Optional: re-apply the saved mode at login, since the daemon does not
      persist it.