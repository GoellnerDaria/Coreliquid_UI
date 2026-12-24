# Coreliquid UI

Qt 6 front-end for the `coreliquid_driver` daemon that drives an
MSI MEG CoreLiquid S360 AIO.

A tray application showing live temperature and fan speeds, switching between
the cooler's built-in modes and saved custom fan curves, and explaining in the
window itself whatever is wrong with the driver.

The window shows the live readings on top, the profiles on the left and the selected
one beside them. `✓` marks the active profile. A reading the driver doesn't have
shows as “—”. The radiator shows one speed if the cooler reports only one, as the S360
does, and all three otherwise. The `⋯` button renames or deletes a profile, and the
gear button holds “Keep running in the tray”, “Start at login” and the versions.

The curves of a custom profile are edited in one large chart. Radiator, Waterblock and
Pump choose the curve, and the other two stay visible as dashed lines. A vertical line
marks the current CPU temperature. A point moves

- by dragging it,
- with the arrow keys, one step at a time or five with Shift. Page Up, Page Down, Home
  and End choose another point,
- by typing its temperature and speed below the chart. A value counts on Enter or when
  you leave the field, and becomes the nearest one possible.

Changes stay unsaved until you decide, and nothing is stored or sent meanwhile. A `•` in
the list marks a profile with unsaved changes. They are kept while you look at another
profile or close the window to the tray.

- **Save** stores them, and also applies the profile if it is the active one.
- **Discard** goes back to the saved version at once.
- **Save and apply** is what Apply becomes with unsaved changes. A double click in the
  list does the same as this button.
- The tray menu shows no curves, so it applies the saved version, says so in the entry,
  and leaves the changes unsaved. **Apply saved version** in the window does that too.
- **Duplicate** copies the curves as shown, including unsaved changes.

Silent, Balance and Game show their curves too, only to look at. They are approximate:
the cooler doesn't report them, so they are traced from pictures of MSI's own software.
**Duplicate** makes a custom profile out of them, which is selected but not applied. The
copy is raised where custom profiles need more speed: a fan never stops, the pump runs at
60 % or more, and everything is at full speed by 85 °C. Default and Smart have no known
curves, so they show only a description and can't be copied.

If a profile was saved but couldn't be applied, the window says that it isn't running
yet. The active profile can't be deleted until another one is applied.

Quitting with unsaved changes asks whether to save or discard them. Logging out never
asks and never saves: unsaved changes are lost then, and the profiles stay as they were.

Light and dark colours follow the desktop, also while the app runs. Everything can be
reached with Tab, the arrow keys and Space.

The daemon decides what is active. The app shows what it reports, whoever changed
it, and changes the cooling only when you ask.

The app needs a driver with protocol 4 or newer. With an older one it still shows
the readings, but asks for an update and can't switch profiles. Custom curves also
need a driver built with curve support. Without it the built-in modes still work, and
custom profiles can be looked at but not changed, with the reason in the window.

## When something is wrong

Every problem is shown at the top of the window for as long as it lasts, with its fix:

| Problem | What the window offers |
| --- | --- |
| Driver not installed, or too old | A link to the [installation instructions](https://github.com/GoellnerDaria/coreliquid_driver_controll_sockets#readme) |
| Driver not running | **Start service**, or `sudo systemctl start my_msi_driver` |
| Driver failed, not responding, or gone without cleaning up | **Restart service**, or a command to copy |
| You are not in the `coreliquid` group | The command to copy, `sudo usermod -aG coreliquid $USER`. Log out and back in afterwards. |
| The group doesn't exist | `sudo groupadd -f coreliquid && sudo usermod -aG coreliquid $USER`, then log out and back in |
| In the group, but not logged in again | Log out and back in. If that isn't enough, restart the computer. |
| Cooler disconnected | Check its USB cable. The driver keeps trying. |
| CPU temperature can't be read | The reason why the cooler is loud |
| **Pump stopped** | Shut down and check the cooler. This one comes before all others. |
| Profile not applied, or not saved by the driver | The reason |

The app never runs as root. Starting the service asks for your password through the desktop.

The pump counts as stopped after three readings of 0 in a row, which takes about 6 seconds
with the window open and up to 30 seconds otherwise.

While there is a problem with the driver or the cooler, the tray icon carries a warning
sign and its tooltip names the problem. A desktop notification comes only when the driver is
lost, the cooler is disconnected, the CPU temperature can't be read, the pump has stopped or
a profile couldn't be applied, and only once each time that happens. The driver counts as
lost when it hasn't answered for about 10 seconds, so a restart or an update of it stays quiet.

## In the background

Closing the window leaves the app in the tray, unless “Keep running in the tray” is off or
the desktop has no tray. “Start at login” is off at first. It starts the app hidden in the
tray, and opens the window only if there is still no tray after 10 seconds. The login entry
is `~/.config/autostart/coreliquid-ui.desktop` and names the program that was running when
you switched it on, so switch it off and on again after moving or installing the app.
Starting the app a second time shows the window.

The driver is asked every 2 seconds while the window can be seen, every 10 seconds while it
is closed or minimised, and at once when it opens.

---

## Install

You need the [driver](https://github.com/GoellnerDaria/coreliquid_driver_controll_sockets#readme)
first, version 1.0.0 or newer. Its README covers the installation, the `coreliquid` group and
starting the service. In short, on any distribution:

1. Install the driver.
2. Join the group with `sudo usermod -aG coreliquid $USER`, then log out and back in.
3. Start the driver with `sudo systemctl enable --now my_msi_driver`.
4. Install this app as below, and start **CoreLiquid** from the application menu.

If something is missing, the app says what and how to fix it.

### Arch Linux

With the package of the driver installed:

```bash
sudo pacman -S --needed base-devel git
git clone https://github.com/GoellnerDaria/Coreliquid_UI.git
cd Coreliquid_UI/packaging/arch
makepkg -si
```

This builds the last commit of the clone, without uncommitted changes. To update, run
`git pull` and `makepkg -si` again.

The package requires `coreliquid-driver` 1.0.0 or newer, so a driver that was installed with
`make install` isn't enough for pacman. Building the package works without the driver. To
remove the app: `sudo pacman -R coreliquid-ui`.

This repository has no licence yet, so don't pass the package on.

### Other distributions

The app needs Qt 6.5 or newer. Debian 13, Ubuntu 26.04 and Fedora 44 have that. Debian 12
and Ubuntu 24.04 don't. `./dependency.sh` installs these packages:

| Distribution | Packages |
| --- | --- |
| Arch | `base-devel cmake ninja git qt6-base qt6-svg qt6-tools` |
| Debian, Ubuntu | `build-essential cmake ninja-build git qt6-base-dev qt6-svg-plugins qt6-tools-dev qt6-tools-dev-tools libgl1-mesa-dev` |
| Fedora | `gcc-c++ cmake ninja-build git qt6-qtbase-devel qt6-qtsvg qt6-qttools-devel` |

Without the SVG package the app builds and runs, but has no icon, not even in the tray.

```bash
git clone https://github.com/GoellnerDaria/Coreliquid_UI.git
cd Coreliquid_UI
./dependency.sh
./build.sh --release --install      # to /usr/local, asks for your password
```

`--install /some/prefix` installs elsewhere. The source isn't needed afterwards, but the build
directory knows what was installed, for removing it again:

```bash
sudo xargs -d '\n' rm -v < build/release/install_manifest.txt
```

Neither way of removing the app touches your profiles in `~/.config/coreliquid`, nor the login
entry: switch off “Start at login” first, or delete
`~/.config/autostart/coreliquid-ui.desktop`.

---

## Quick start for developers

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
| Qt | ≥ 6.5 — Core, Gui, Widgets, Network, DBus; Test for the tests; the SVG plugin at run time, for the icon |
| Runtime | membership in the `coreliquid` group, and the driver 1.0.0 or newer (protocol 4), running as a service |

Widgets, not QML: the goal is a lightweight, fast-starting tray app, and this
UI is a handful of controls with no need for a QML engine in the process.

## Layout

```
CMakeLists.txt        top level: options, Qt lookup, install rules
CMakePresets.json     debug / release / relwithdebinfo presets (CLion reads these)
build.sh              configure + build + test + run wrapper
dependency.sh         installs system packages, checks group + service state
src/
  main.cpp            wires everything together
  core/               no widgets, unit-testable
    Protocol          modes, socket path, timeouts, answer parsers
    Curve             fan curves, their limits, and what moving a point does
    BuiltinCurves     the traced curves of Silent, Balance and Game, and their copies
    DriverClient      one QLocalSocket request per connection, through a single queue
    DriverState       polls STATUS, learns CAPS, works out health
    Diagnostics       socket failure -> what is wrong and how to fix it
    Problems          what is wrong with the cooling while the driver answers, and what is news
    Readings          the live readings as text, “—” for a missing one
    ServiceControl    systemd over D-Bus, so polkit prompts correctly
    ProfileStore      built-in and custom profiles, in QSettings
    ProfileDrafts     unsaved changes to custom profiles, only in memory
    ProfileController saves and applies profiles, names what the daemon reports as active
    Session           waits for the tray at login, knows whether the session is ending
    SingleInstance    a second launch shows the first window
    Autostart         the start-at-login entry
  ui/
    MainWindow        puts the parts below together
    ProblemArea       what is wrong right now, one ErrorBanner each
    ErrorBanner       one problem, the fix, the buttons to copy, start or restart
    StatusStrip       live readings and the active profile
    ActiveNote        the running profile is unknown, or not as saved
    ProfileList       the profiles to choose from
    ProfilePage       the selected profile, its curves, Discard, Save, Apply
    CurveEditor       edits three curves, reports each finished edit, stores nothing
    CurveChart        the chart in it: draws the curves, moves points by mouse and keys
    ProfileActions    the dialogs to create, copy, rename and delete
    Outcomes          what came of applying a profile, as text
    QuitController    the one way out: asks about unsaved changes, waits for the driver
    SettingsButton    the gear menu: tray, start at login, versions
    Theme             all colours and control styles, light and dark
    Glyph             the few symbols, drawn in the current colours
    ElidedLabel       a name that ends in “…” where there is no room
    TrayController    tray icon, quick switch, notifications
    TrayIcon          the icon with a warning sign over it
tests/                QtTest; one executable per test file
tools/
  mock_daemon.py      fake daemon speaking the real protocol
resources/            icon, .qrc, .desktop entry
packaging/arch/       PKGBUILD
interface.md          THE protocol reference - read it before writing a client
goals.txt             what this app is for
```

Keep `core/` free of widgets — that is what makes it testable without a display.

## Protocol constraints that shape the UI

All of this comes from `interface.md`; these are the ones that change the
design rather than just the code:

- **One command per connection**, one line sent straight after `connect()`. The daemon answers once and hangs up. Never pipeline, never keep
  a session open, never open concurrent connections.
- **No push channel.** Live temperature means polling `STATUS` every 2 s, and every 10 s
  while nobody can see it. `MainWindow` tells `DriverState` which it is. Polling faster
  gains nothing — the daemon only reads the sensor every 2 s.
- **Never block the UI thread on the socket.** `QLocalSocket` is used
  asynchronously, so no worker thread is needed.
- **`temp=0` means "no reading"**, not 0 °C. Render it as "—".
- **`OK` means the cooler took it**, and `OK saved=0` that the driver will forget it
  on a restart, which the UI warns about.
- **A custom profile is one `PROFILE` command**, all or nothing. `curves=1` in `CAPS`
  is what enables the curve editor, which is read-only otherwise; validate before sending.
- **The daemon is authoritative.** It keeps its own mode or profile across restarts,
  so the UI stores no "active profile" and never sends one unasked. A change made
  outside the app is shown, never fought.
- **`STATUS` names the custom profile, not its curves.** While a saved profile is
  active, the UI also reads `GETPROFILE` with every poll and says if the curves differ.
- **Below `version=4` in `CAPS`, or without `CAPS`, switching is disabled.** The UI
  keeps asking such a daemon, so an update is noticed without restarting the app.
- **Failure modes are distinct UI states**, each with a different fix:
  not running (`ENOENT`) / not permitted (`EACCES`) / stale socket
  (`ECONNREFUSED`) / not responding (timeout). The "added to the group but not
  logged in again yet" case gets its own message.

- **`aio=0` means the cooler is disconnected**, while the driver itself is fine. The
  window says so for as long as it lasts, with one notification per occurrence.
  Applying is disabled meanwhile, because the daemon would refuse it, and it resumes
  the active profile by itself.
- **`sensor=0` means the CPU temperature can't be read.** The daemon then runs the
  cooler as if the CPU were hot, and the window explains why it is loud, again with one
  notification per occurrence. Applying still works.
- **`pump=0` is a real reading**, and three in a row mean that the pump has stopped. Extra
  polls, as after applying a profile, can show the same reading again, so polls less than
  1.5 seconds apart count as one. `fan1=0` and `wbfan=0` raise no alarm.

`interface.md` section 14 is the acceptance checklist for the UI.

## Profiles

The five built-in profiles are the firmware modes and can't be changed. The curves shown
for three of them are in `BuiltinCurves`, with how they were measured. The shaded area in
the chart is a rule for custom profiles, so it is left out there. A custom
profile holds three curves of seven points: radiator fans, waterblock fan, pump.
Edits are drafts in memory (`ProfileDrafts`) until they are saved. A draft equal to the
saved curves is none, and a write that fails changes nothing and keeps the draft. While
the running curves differ from the saved ones, the window says so and offers to apply
the saved version.

Every way to quit goes through `QuitController`. Saving there applies the active profile
too, and the app waits up to 5 seconds for the driver's answer. If that fails, it says so
and asks again. KDE closes all windows on logout, which looks like the user doing it, so
the app asks KDE's session manager before it shows a question.

A custom profile that was applied by something else shows as "Unknown custom
profile". **Add to my profiles** saves it under the ID it already has.

The limits (pump at least 60 %, fans at least 20 %, 100 % by 85 °C) are enforced
by the daemon for every client, and by the editor so a bad curve can't be drawn.

## Developing without the hardware

```bash
python3 tools/mock_daemon.py /tmp/coreliquid-mock.sock
CORELIQUID_SOCKET=/tmp/coreliquid-mock.sock ./build/debug/src/coreliquid-ui
```

`./build.sh --run --mock` does both. The mock reproduces the quirks that matter:
one command per connection, the 200 ms limit on a request, `temp=0` before the first
read, the curve limits. `--old` acts like a daemon without `CAPS`, `--v3` like the
last one before `PROFILE`, with `version=3` in `CAPS`, `--no-curves`
like one built without curve support, and `--unsaved` like one that can't save a
change. `--no-cooler` starts with the cooler disconnected, `--no-sensor`
without a CPU temperature, and `--no-pump` with a stopped pump. To change these while the
mock runs:

```bash
echo MOCK aio=0 | nc -U /tmp/coreliquid-mock.sock       # aio=1 to plug it in
echo MOCK sensor=0 | nc -U /tmp/coreliquid-mock.sock    # sensor=1 to repair it
echo MOCK pump=0 | nc -U /tmp/coreliquid-mock.sock      # pump=1 to start it again
```

To exercise the error paths: kill it (→ `ENOENT`),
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
- Colours come from `Theme` only. List a new text and background pair in `tst_theme`,
  which checks the contrast. Red and amber are for problems, with an icon or text.
- User-visible strings go through `tr()`; Qt LinguistTools is already wired up
  for when translations start.
