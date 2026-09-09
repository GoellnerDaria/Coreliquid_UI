# Coreliquid UI

Qt 6 front-end for the `coreliquid_driver` daemon that drives an
MSI MEG CoreLiquid S360 AIO.

**Status: scaffold.** The build, the tooling and the project layout are in
place; the application itself is not implemented yet. `src/ui/MainWindow.cpp`
is a placeholder window.

---

## Quick start

```bash
./dependency.sh            # install compiler, cmake, ninja, Qt 6  (pacman/apt/dnf/zypper)
./build.sh --debug --test  # configure, build, run the unit tests
./build.sh --run --mock    # run against tools/mock_daemon.py, no hardware needed
```

`./dependency.sh --check` reports what is missing without installing anything;
`--setup-group` also creates the `coreliquid` group and adds you to it.
`./build.sh --help` lists all build options.

## Requirements

| | |
| --- | --- |
| Compiler | anything with C++20 (GCC 13+, Clang 16+) |
| CMake | ≥ 3.21 |
| Qt | ≥ 6.5 — Core, Gui, Widgets, Network; Test and Svg for the extras |
| Runtime | membership in the `coreliquid` group, and the daemon running with `startd` |

Widgets, not QML: the goal is a lightweight, fast-starting tray app, and this
UI is a handful of controls with no need for a QML engine in the process.

## Layout

```
CMakeLists.txt        top level: options, Qt lookup, install rules
CMakePresets.json     debug / release / relwithdebinfo presets (CLion reads these)
build.sh              configure + build + test + run wrapper
dependency.sh         installs system packages, checks group + service state
src/
  main.cpp            QApplication bootstrap
  core/               no widgets, unit-testable
    Protocol.h/.cpp   modes, socket path, timeouts - the protocol vocabulary
  ui/
    MainWindow.h/.cpp placeholder window
tests/
  tst_protocol.cpp    QtTest example; one executable per test file
tools/
  mock_daemon.py      fake daemon speaking the real protocol
resources/            icon, .qrc, .desktop entry
interface.md          THE protocol reference - read it before writing a client
goals.txt             what this app is for
```

## Where things go

The pieces that still need writing, and the layer each belongs to:

| Component | Home | Job |
| --- | --- | --- |
| `DriverClient` | `src/core/` | one `QLocalSocket` request per connection, off the UI thread, requests serialized through a single queue |
| `DriverState` | `src/core/` | poll `STATUS` every 2 s, expose mode/temp/health as signals, back off while the daemon is down |
| `Profile` / `ProfileStore` | `src/core/` | named presets, persisted with `QSettings` under `coreliquid/coreliquid-ui` |
| `ServiceControl` | `src/core/` | read-only `systemctl is-active`; start/restart via systemd's D-Bus API so polkit prompts correctly |
| `MainWindow` | `src/ui/` | mode selector, live temperature, profile editor, inline error banner |
| `TrayController` | `src/ui/` | `QSystemTrayIcon`, close-to-tray vs. quit, quick mode switch |

Keep `core/` free of widgets — that is what makes it testable without a display.

## Protocol constraints that shape the UI

All of this comes from `interface.md`; these are the ones that change the
design rather than just the code:

- **One command per connection**, sent in a single write straight after
  `connect()`. The daemon answers once and hangs up. Never pipeline, never keep
  a session open, never open concurrent connections.
- **No push channel.** Live temperature means polling `STATUS` every 1–2 s.
  Polling faster gains nothing — the daemon only reads the sensor every 2 s.
- **Do socket I/O off the UI thread.** `connect()` can block for the full 2 s
  timeout.
- **`temp=0` means "no reading yet"**, not 0 °C. Render it as "—".
- **`OK` means "sent", not "applied".** Reconcile optimistic mode switches
  against the next `STATUS`; the daemon is authoritative.
- **Mode 3 (Customize) is rejected by the driver.** Hide it or disable it with
  a reason; validate before sending.
- **The daemon does not persist the mode.** A restart reverts to the `-M` value
  in the unit file, so the UI re-applies the user's choice at startup.
- **Failure modes are distinct UI states**, each with a different fix:
  not running (`ENOENT`) / not permitted (`EACCES`) / stale socket
  (`ECONNREFUSED`) / not responding (timeout). The "added to the group but not
  logged in again yet" case gets its own message.

`interface.md` section 14 is the acceptance checklist for the UI.

## Profiles

`goals.txt` asks for custom profiles alongside the built-in Silent / Smart /
Game modes. Worth knowing before designing that screen: **the temperature→speed
curves live in the AIO firmware**, the driver exposes no per-fan or per-RPM
control, and mode 3 (Customize) is rejected. A custom profile therefore cannot
be a custom curve.

What a profile can be, entirely on the UI side:

- a name and icon,
- one of the five settable modes,
- optionally rules the UI enforces itself — apply this profile at login, on AC
  power, or above a temperature threshold, by polling `STATUS` and sending
  `MODE n` when a rule fires.

Anything beyond that needs a new command in the driver's `control_execute()`
(`interface.md` section 12).

## Developing without the hardware

```bash
python3 tools/mock_daemon.py /tmp/coreliquid-mock.sock
CORELIQUID_SOCKET=/tmp/coreliquid-mock.sock ./build/debug/src/coreliquid-ui
```

`./build.sh --run --mock` does both. The mock reproduces the quirks that matter:
one command per connection, the 200 ms read timeout, `temp=0` before the first
read, mode 3 rejected. To exercise the error paths: kill it (→ `ENOENT`),
`chmod 000` the socket (→ `EACCES`), or `touch` a plain file at the path
(→ `ECONNREFUSED`).

The socket path is read from `$CORELIQUID_SOCKET` (see `coreliquid::socketPath()`),
so nothing needs recompiling to switch between mock and real daemon.

## Conventions

- 4 spaces, 100 columns, `.clang-format` at the root:
  `clang-format -i $(git ls-files '*.cpp' '*.h')`.
- Everything lives in `namespace coreliquid`.
- Headers include as `"core/Protocol.h"` — `src/` is the include root.
- `./build.sh -- -DCORELIQUID_WARNINGS_AS_ERRORS=ON` before opening a PR.
- User-visible strings go through `tr()`; Qt LinguistTools is already wired up
  for when translations start.
