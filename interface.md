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
   coreliquid -M <mode> startd         (root, my_msi_driver.service)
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

Installing the driver creates the group. Joining it is up to the user:

```bash
sudo usermod -aG coreliquid $USER
# log out and back in — group membership is only picked up at login
```

If the group does not exist **when the daemon starts**, it logs
`No coreliquid group, control socket restricted to root`. A daemon with `CAPS`
looks for the group again every 30 s and on `systemctl reload`; an older one
must be restarted. Detect this case and print the fix rather than a generic
error.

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

The socket exists only while the daemon runs. `coreliquid -M 2` without
`startd` sets the mode once and exits without ever creating a socket.

```bash
sudo systemctl daemon-reload
sudo systemctl enable --now my_msi_driver.service
```

`make install` and the Arch package of the driver install that unit. `coreliquid --version`
prints the version of the driver and its protocol, without touching the cooler. Version
1.0.0 is the first with protocol 4.

`RuntimeDirectory=coreliquid` in the unit makes systemd create `/run/coreliquid`
at start and remove it at stop. The daemon also `mkdir`s it itself, so it works
when launched by hand as root. Units installed by hand from older versions don't have
this line, and override the installed one: remove them from `/etc/systemd/system`.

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
| Request | one line ending in `\n`, at most 255 bytes with it |
| Max answer | < 256 bytes, always one line ending in `\n` |
| Time for the whole request | 200 ms after `accept()` |

Rules that follow from that, and that a client **must** respect:

1. **One command per connection.** Connect → write the command → read until EOF
   → close. Do not keep a session open or pipeline commands: the daemon closes
   the socket after the first answer, and a second write gets `EPIPE`.
2. **Send the command immediately after connecting.** The daemon waits at most
   200 ms for the whole request, because it isn't reading the temperature
   meanwhile. It may arrive in several pieces, but a single `write()` is simplest.
   Later than that, the connection is closed with no answer.
3. **End the request with a newline.** `\n` and `\r\n` both work, and anything after
   the first line is ignored. Without a newline the daemon can't tell a whole
   request from one that was cut off, so it executes nothing and answers
   `ERR incomplete request`. A line that is too long is refused as well, with
   `ERR request too long`. Daemons before version 4 also accepted a request
   without its newline.
4. **Exact syntax.** Single spaces between the parts, none before or after, and
   nothing extra. `" STATUS"` and `"STATUS now"` are unknown commands.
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
← OK mode=5 temp=42 aio=1 sensor=1
```

- `mode` — the currently active cooling mode, `0`–`5` (see [§5](#5-cooling-modes)).
- `temp` — the last CPU temperature in whole °C that the daemon read. It is **`0`
  while there is none**, which goes with `sensor=0`, and never the value the cooler is
  sent instead. An older daemon can also send `temp=0`. Render it as "—", not as "0 °C".
- `aio` — `1` while the cooler is connected and takes writes, otherwise `0`. See
  [Cooler disconnected](#cooler-disconnected). Daemons that don't send it only ran
  with a cooler, so treat a missing field as `1`.
- `sensor` — `1` while the CPU temperature is being read, otherwise `0`. See
  [Sensor failed](#sensor-failed). Daemons that don't send it exited without a sensor, so
  treat a missing field as `1`.

Parse permissively — match `mode=(\d+)` and `temp=(-?\d+)` rather than splitting
on fixed positions, so added fields don't break your client.

Once the AIO has answered a speed request, the answer also carries RPM readings:

```
← OK mode=5 temp=42 aio=1 sensor=1 pump=1694 fan1=1180 fan2=1176 fan3=1181 wbfan=589
```

While a custom profile is active, `mode` is `3` and `profile` carries its ID. The
field is absent in every other mode:

```
← OK mode=3 temp=42 aio=1 sensor=1 profile=3f2b8c1e-9d4a-4f6b-8e7c-0123456789ab pump=1694 …
```

The speed fields are left out entirely while no reading is available, which includes
the whole time the cooler is disconnected. `pump=0` is a real reading and means the
pump is stopped. A single one can be a glitch: the UI raises the alarm after three in a
row. The daemon asks the cooler once per cycle, so polls closer together than that can show
the same reading again and shouldn't be counted separately.

The value is refreshed every 2 seconds by the daemon's own loop. Polling faster
gains you nothing; **1–2 s is the right UI cadence** while the readings are on screen, and
about 10 s is enough while they aren't.

#### Cooler disconnected

Any write that the cooler doesn't take, the temperature every 2 seconds included, sets
`aio=0`. The daemon also starts without a cooler, with `aio=0`. It keeps reading the
temperature and answering, and tries to open the cooler again: on the next cycle at
first, then every 10 seconds, or every 2 seconds in the first half minute after the
computer slept. `aio` is `1` again only after the cooler has taken the
active mode or profile, so one that is found but refuses writes stays at `0`.

Until then `mode` and `profile` name what will run once the cooler is back. `MODE` and
`PROFILE` are answered with `ERR cooler not connected`, change nothing and aren't made
up for later. A failed write can be a passing fault. After it `aio` may be `1` again on
the next poll, even though the request that hit it was refused.

#### Sensor failed

After three failed readings in a row, about 6 seconds, the daemon answers
`temp=0 sensor=0` and tells the cooler 100 °C, in every mode, so that it cools as if the
CPU were hot. A reading below 1 °C or above 150 °C counts as failed. During the first two
failures `STATUS` still reports the last good reading with `sensor=1`, and the cooler is
sent the same. If there is no usable reading at startup, the daemon doesn't wait:
its first answer already says `sensor=0`.

Meanwhile it tries the sensor it knows every 2 seconds, and searches for a supported one
every 30 seconds. The first good reading ends it: `sensor=1`, with the real temperature.
`MODE` and `PROFILE` work as usual, and so does everything about the cooler: `aio` and
`sensor` are independent, and both can be `0`.

With a custom profile, the cooler then cools down from 100 °C by 1 °C every 2 seconds, so
it can stay loud for up to two minutes after `sensor` is `1` again.

### `MODE <n>`

```
→ MODE 0
← OK

→ MODE 3
← ERR unsupported mode 3

→ MODE 9
← ERR unsupported mode 9

→ MODE two
← ERR bad mode
```

Applies the cooling mode immediately (HID reports `0x40` then `0x41`), updates
the value reported by `STATUS` and saves it. Accepted values: `0, 1, 2, 4, 5`.
Mode `3` can't be set this way, it is entered with [`PROFILE`](#profile-id-radiator-waterblock-pump).

The number is one to three digits without a sign. Anything else after `MODE `,
trailing junk included, is `ERR bad mode`. The keyword is case-sensitive, and
`MODE` alone is an unknown command.

#### Answers to a change

`MODE` and `PROFILE` validate the request, write to the cooler, then save, in that
order. The answer says how far that got:

| Answer | Meaning |
| --- | --- |
| `OK` | active, and kept across restarts and reboots |
| `OK saved=0` | active, but it couldn't be saved, so a restart brings back the previous choice. Sending the request again retries. |
| `ERR cooler not connected` | the cooler is disconnected or didn't take it. The previous mode or profile stays active and saved, and is what runs once the cooler is back. |
| any other `ERR` | the request is invalid. Nothing has changed, in memory or on disk. |

"Active" means that the USB writes succeeded. The cooler itself doesn't confirm a
mode.

### `CAPS`

```
→ CAPS
← OK version=4 modes=0,1,2,4,5 persist=1 curves=0 rpm=1
```

What this daemon supports. `version` goes up when the command set changes. `modes`
lists what `MODE` accepts. `curves=1` means that `PROFILE` works, and `rpm=1` that
speed readings are currently arriving. A daemon that answers `ERR unknown command`
predates this command.

The UI needs version 4. For anything older, or an `OK` without a readable `version`,
it asks for an update and doesn't offer to switch profiles. No answer at all, such as
a timeout, says nothing about the version. Ask again on every reconnect, and after every
restart: the daemon may be another build then, an older one too.

A restart can fall between two polls, so that none of them fails. To notice it without a
request of its own, look at who answers: `getsockopt(SO_PEERCRED)` on the connected socket
gives the daemon's PID, which is another one after a restart. `ERR curves unsupported` from
a daemon that said `curves=1` also means that its `CAPS` are out of date.

### `PROFILE <id> <radiator> <waterblock> <pump>`

```
→ PROFILE 3f2b8c1e-9d4a-4f6b-8e7c-0123456789ab 30:25,40:35,50:45,60:60,70:75,75:85,80:100 30:30,40:40,50:50,60:60,70:75,75:85,80:100 30:60,40:70,50:75,60:85,70:100,75:100,80:100
← OK
```

Applies a custom profile, one line for all of it, and saves it. The longest valid
request fits the 255-byte limit. See [Answers to a change](#answers-to-a-change).

- `<id>` is 1 to 36 characters from `A-Z a-z 0-9 _ -`. The daemon stores and reports
  it but gives it no meaning, so use whatever identifies the profile to you.
- Each curve is exactly seven `temperature:duty` points joined by commas, in °C and
  percent, as numbers of one to three digits.
- The radiator curve drives all three radiator fans.

While a profile is active, the cooler is told a rise in temperature at once, but a fall
by at most 1 °C every 2 seconds. The fans can therefore run faster than the curve gives
for the `temp` in `STATUS`, which is always the real one.

The daemon enforces for every client: temperatures strictly ascending within 0–100,
pump at least 60 %, fans at least 20 %, nothing above 100 %, and a last point of
100 % at 85 °C or below.

It is all or nothing: if any part is invalid, the previous mode or profile stays
active and saved. The reasons are `ERR bad id`, `ERR bad <group> curve <reason>` with
`radiator`, `waterblock` or `pump` as the group, and
`ERR bad profile expected an id and 3 curves`. A daemon built without curves answers
`ERR curves unsupported`.

### `GETPROFILE`

```
→ GETPROFILE
← OK id=3f2b8c1e-9d4a-4f6b-8e7c-0123456789ab radiator=30:25,… waterblock=30:30,… pump=30:60,…
```

The last custom profile that was applied, in the form `PROFILE` takes. It is kept
while a built-in mode is active, so check `mode` in `STATUS` to know whether it is
running. `STATUS` looks the same when an ID is applied again with other curves, so
this is the only way to notice that. The UI doesn't ask along with every poll: it compares
on connecting, after a restart and when another profile becomes active. The profile can
also change between a `STATUS` and this request, so check `id`. `ERR no profile configured`
until there is one, and `ERR curves unsupported` from a daemon built without curves.

### Anything else

```
→ HELLO
← ERR unknown command
```

### Answer grammar

```
answer   = "OK" [ SP data ] LF
         | "ERR" SP reason LF
data     = *( key "=" value SP )                    ; STATUS, CAPS, GETPROFILE, saved=0
reason   = "unsupported mode " 1*3DIGIT
         | "bad mode"
         | "bad id"
         | "bad " ( "radiator" | "waterblock" | "pump" ) " curve " text
         | "bad profile " text
         | "cooler not connected"
         | "no profile configured"
         | "curves unsupported"
         | "unknown command"
         | "incomplete request"
         | "request too long"
```

Treat any line starting with `OK` as success and anything else as failure. Two reasons are
part of the protocol, and keep their exact wording, so a client can compare with them:

| Answer | What the UI does with it |
| --- | --- |
| `ERR cooler not connected` | tells about the missing cooler only once |
| `ERR curves unsupported` | reads `CAPS` again |

The driver's tests pin both. Do not hard-code any other reason beyond showing it to the user.

---

## 5. Cooling modes

| Value | Name | Notes |
| --- | --- | --- |
| 0 | SILENT | quietest curve |
| 1 | BALANCE | |
| 2 | GAME | |
| 3 | CUSTOMIZE | a custom profile, entered with `PROFILE` when `CAPS` says `curves=1` |
| 4 | DEFAULT | constant speed |
| 5 | SMART | default of the shipped service unit |

The temperature→speed curves for SILENT, BALANCE and GAME are MSI's, reproduced
in `pictures/silent.png`, `pictures/balance.png` and `pictures/game.png`. They
make good tooltips or a detail panel.

Those curves live in the AIO firmware, so the UI can neither read nor edit them.
Custom curves are a separate set, sent through `PROFILE`.

Wire format of custom curves: report `0xD0 0x40` carries duties and `0xD0 0x41`
temperatures, in five 8-byte blocks (mode, then seven values) starting at byte 2.
The AIO only picks a duty when given a temperature (`0xD0 0x85`). Speeds come
from `0xD0 0x31`. This is taken from liquidctl's MPG K360 driver and needs
confirming on the S360; the steps are in the driver's README.

---

## 6. Failure modes to handle

Map each of these to a distinct UI state — they need different user actions.

| Symptom at the socket | Meaning | What to tell the user |
| --- | --- | --- |
| `ENOENT` on connect | daemon not running, or running without `startd` | "Driver service is not running" + offer to start it |
| `EACCES` on connect or on the directory | not in the `coreliquid` group, or the group didn't exist when the daemon started | show the `groupadd`/`usermod` commands; check the "not logged in again yet" case |
| `ECONNREFUSED` | socket file left behind, no listener | daemon was killed; suggest restarting the service |
| connect/read timeout | daemon wedged, or backlog full | "not responding"; stop polling, back off |
| EOF with no data | nothing arrived within 200 ms after connect | client bug — send the command straight after connect |
| `ERR incomplete request` | the newline was missing or late | client bug — end the command with `\n` |
| `aio=0` in `STATUS` | the cooler is disconnected or refuses writes; the daemon keeps retrying | check the USB connection, for as long as it lasts |
| `pump=0` in `STATUS`, three times in a row | the pump is stopped | urgent: shut down and check the cooler |
| `ERR cooler not connected` | the same, noticed by a change; the previous choice stays | check the USB connection |
| `sensor=0` in `STATUS` | the CPU temperature can't be read; the cooler runs as if the CPU were hot, and the daemon keeps trying | explain why it is loud, for as long as it lasts |
| `OK saved=0` | the change is active but will be lost on restart | say so; the daemon's log has the reason, often a full disk |
| `ERR unsupported mode n` | mode 3, or out of range | should not reach the daemon; validate in the UI |
| socket disappears while running | service stopped, or an older daemon exited on its own (below) | fall back to the "not running" state, retry periodically |

**Stale sockets are real.** Only `SIGTERM` stops the daemon cleanly (and shutdown
takes up to 2 s, until the current sleep ends). A daemon killed with `SIGINT`
(Ctrl-C when run by hand) or `SIGKILL` leaves the socket file behind, and clients
then get `ECONNREFUSED` instead of `ENOENT`. Under systemd this window is short:
`RuntimeDirectory=` removes the directory on stop and `Restart=on-failure`
brings the daemon back.

**The daemon doesn't exit by itself.** Neither a missing cooler nor a missing sensor
ends it, `STATUS` reports them instead. A unit in the failed state means that it crashed
or couldn't be started, for instance because of a wrong path in `ExecStart`. Only older
daemons end without hardware: those without `sensor` in `STATUS` need a `coretemp` or
`k10temp` chip with a `temp1` input, and those without `aio` also a cooler.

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
        mode = re.search(r" mode=(\d+)", answer)
        temp = re.search(r" temp=(-?\d+)", answer)
        aio = re.search(r" aio=(\d+)", answer)
        sensor = re.search(r" sensor=(\d+)", answer)
        profile = re.search(r" profile=(\S+)", answer)
        return {
            "mode": int(mode.group(1)) if mode else None,
            # temp is 0 while there is no reading; treat that as "unknown"
            "temp": int(temp.group(1)) if temp else None,
            # absent from older daemons, which only ran with a cooler
            "cooler": aio is None or aio.group(1) != "0",
            # absent from older daemons, which exited without a sensor
            "sensor": sensor is None or sensor.group(1) != "0",
            # only while a custom profile is active
            "profile": profile.group(1) if profile else None,
        }

    def set_mode(self, mode: int) -> bool:
        """Returns False if the mode is active but will be lost on a restart."""
        if mode not in MODES:
            raise ValueError(f"unsupported mode {mode}")
        return "saved=0" not in self._request(f"MODE {mode}")

    def set_profile(self, profile_id: str, radiator: str, waterblock: str, pump: str) -> bool:
        """Curves are "30:60,40:70,..." strings. Returns the same as set_mode()."""
        answer = self._request(f"PROFILE {profile_id} {radiator} {waterblock} {pump}")
        return "saved=0" not in answer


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
    cooler: a.match(/ aio=(\d+)/)?.[1] !== "0",
    sensor: a.match(/ sensor=(\d+)/)?.[1] !== "0",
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

/* Sends one command, which must end with a newline, and stores the answer line
   in buf.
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
    /* Straight after connect: the daemon waits 200 ms for the whole line */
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
s.sendall(sys.argv[1].encode()+b"\n");print(s.recv(256).decode().strip())' STATUS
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

`systemctl reload` is safe on a daemon with `CAPS`: it re-reads the saved state
and retries the group handover, with the same PID and socket. An older daemon
dies from it, so use `restart` there.

### 11.2 Persisting the choice

A daemon with `persist=1` in `CAPS` saves whatever `MODE` or `PROFILE` made active
and restores it at startup. `-M` is only the fallback used when nothing usable is
saved. It all lives in one file, `/var/lib/coreliquid/state`: the mode, the last
built-in mode selected, and the last custom profile. That file belongs to the
daemon, don't read or write it. Daemons before version 4 used the files `mode` and
`curves` next to it, which are ignored now.

One saved choice isn't restored: a daemon built without curves can't run a custom profile. It
starts in the last built-in mode instead, or that of `-M` if there was none, and says so in
its log. The profile stays saved until a mode is chosen, for a daemon with curves.

So a UI never sends its last choice again when the daemon reappears. It shows what
`STATUS` reports and changes the cooling only when the user asks.

### 11.3 Not available at all

No display or RGB control, no event/subscription push, and no authentication
beyond Unix file permissions. Any client that can reach the socket can change
the mode.

---

## 12. Where this is implemented

All in `src/my_msi_driver.c`:

| Function | Role |
| --- | --- |
| `control_open()` | creates `/run/coreliquid`, binds and `listen()`s, chowns to the `coreliquid` group, sets `0750`/`0660` |
| `control_execute()` | **the command parser** — add new commands here |
| `control_read_request()` | reads one whole line within 200 ms, or refuses it |
| `control_serve()` | one `accept` → request → answer → `close` |
| `profile_parse()`, `curve_check()` | everything a custom profile must satisfy |
| `change_choice()` | writes a mode or profile to the AIO, or puts the previous one back |
| `aio_write()` | every write to the AIO; one that fails sets `aio=0` |
| `aio_connect()`, `aio_retry()` | open the AIO, re-apply the current choice, and only then set `aio=1` |
| `state_save()`, `state_load()` | the saved state |
| `control_poll()` | serves clients during the 2 s gap between temperature reads |
| `read_cpu_temperature()` | updates `current_temp`; decides when a failing sensor counts as failed |
| `sensor_find()` | the search for a supported sensor, at startup and every 30 s while there is no reading |
| `cooler_temperature()` | what the AIO is sent: the reading, or 100 °C without one, smoothed for custom profiles |
| `update_cooler_temperature()` | the smoothing, once per cycle |
| `has_slept()`, `restore_after_sleep()` | notice that the computer slept, and apply the current choice again |
| `monitor_cpu_temperature()` | the daemon loop: serve clients, read, restore after sleep, retry, push to the AIO |
| `set_fan_mode()`, `apply_curves()` | HID reports `0x40`/`0x41` that apply a mode or profile |

Constants worth knowing: `CONTROL_DIR`, `CONTROL_SOCK` and `CONTROL_GROUP` at
the top of the file.

Adding a command is a single `else if` in `control_execute()`, writing its
answer into `answer` with `snprintf`. Keep `OK`/`ERR` as the first token so
existing clients keep working, and keep answers on one line under 256 bytes.

---

## 13. Developing without the hardware

`tools/mock_daemon.py` speaks the exact protocol, including one-command-per-connection,
the 200 ms limit on a request and the curve limits. Run it with `--old` to act like a
daemon without `CAPS`, `--v3` for the last one before `PROFILE`, which answers `CAPS`
with `version=3`, `--no-curves` for one built without curve support, or
`--unsaved` for one that can't save and answers every change with `OK saved=0`.

`--no-cooler` starts it with the cooler disconnected, and `--no-sensor` without a CPU
temperature, and `--no-pump` with a stopped pump, `pump=0`. To change that while the mock
runs, send it `MOCK aio=0`, `MOCK sensor=0` or `MOCK pump=0`, and the same with `1` to repair
it. Only the mock knows this command. It reports `sensor=0` at once, where the daemon first
takes three failed readings.

Point your client at `/tmp/coreliquid-mock.sock` — make the path a constructor
argument or an env var (`CORELIQUID_SOCKET`) so switching between mock and real
daemon needs no code change.

To exercise the error paths: kill the mock (→ `ENOENT`), `chmod 000` the socket
(→ `EACCES`), or `touch` a plain file at the path (→ `ECONNREFUSED`).

---

## 14. UI checklist

- [ ] Five selectable modes; mode 3 only through a custom profile, when `CAPS` allows it.
- [ ] Live temperature from `STATUS`, polled every 1–2 s, on a worker thread.
- [ ] `temp=0` rendered as "—" (no reading), not as 0 °C.
- [ ] What is active comes from the daemon only: `mode` and `profile` in `STATUS`, or
      its `OK` to a change. Another client can change it at any time.
- [ ] A mode or profile is sent only when the user asks, never on a reconnect.
- [ ] An unknown `profile` ID is named as such, and can be saved through `GETPROFILE`.
- [ ] Running curves that differ from the saved ones are pointed out.
- [ ] Below `version=4`: "Please update the driver", and no switching.
- [ ] Distinct states for: not running / not permitted / not responding /
      healthy, each with the concrete command that fixes it.
- [ ] The "in the group but not logged in again yet" case called out separately.
- [ ] Reconnect with backoff while the daemon is down; never a tight retry loop.
- [ ] `aio=0` shown for as long as it lasts, with one notification per occurrence.
- [ ] `sensor=0` shown the same way, with the reason why the cooler is loud.
- [ ] Three `pump=0` in a row, from different cycles, shown as urgent and above all else.
- [ ] Fewer polls while nobody can see the readings, and one at once when that changes.
- [ ] `OK saved=0` shown as a warning: the change is active but will be lost on a restart.
      It stays until a later change is saved, the daemon has restarted, or something else is
      active.
- [ ] A custom profile can't be deleted while it is active, nor any before the first `STATUS`.
- [ ] Requests serialized through one queue; never concurrent connections.
- [ ] Socket path configurable, for the mock and for non-standard installs.
- [ ] Curve pictures from `pictures/` as tooltips or a detail panel.
