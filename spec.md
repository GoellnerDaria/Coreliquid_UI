# CoreLiquid v1 specification

Covers two repositories:

- **Driver**: `coreliquid_driver`, a C daemon running as root
- **UI**: `Coreliquid_UI`, this repository, a Qt 6 tray application

`interface.md` is the protocol reference. It describes the current protocol until
the changes in section 3 are built, and must be updated together with them.
Features left out of v1 are in `v2.md`.

Items marked **(assumed)** were not discussed. They are details filled in while
writing, collected in section 9 for review.

---

## 1. Goals and scope

Control an MSI MEG CoreLiquid S360 on Linux from a light, fast desktop app: see
what the cooler is doing, switch profiles, and create custom fan curves.

**In scope**

- Live CPU temperature, pump speed and fan speeds
- The five built-in modes: Silent, Balance, Game, Default, Smart
- Custom profiles with their own curves: create, edit, save, duplicate, rename, delete
- Tray use, and quitting entirely
- Errors explained in the app, with the fix
- Installation by other S360 owners, not only the author

**Out of scope for v1**: other coolers, RGB, the cooler's display, automatic
profile switching, history graphs, translations.

### Principles

1. **The daemon does all the cooling.** Cooling never depends on the UI running.
2. **Minimal coupling.** The UI only uses the control socket and systemd. It knows
   nothing about HID, zones or state files.
3. **The daemon stays light.** One thread, one 2-second loop, no new library
   dependencies.
4. **Fail loud, not quiet.** When something is unknown, prefer more cooling and
   report the problem.

### Who owns what

| Data | Owner |
| --- | --- |
| Active mode or custom profile, applied and restored after a reboot | Daemon |
| Last built-in mode selected | Daemon |
| Safety limits on curves | Daemon. The UI mirrors them for editing. |
| Library of custom profiles and their names | UI |
| Unsaved edits, window and tray settings | UI |

---

## 2. Current state

**Driver.** These exist as uncommitted changes in the driver repository: the saved
mode, `CAPS`, speed readings, `systemctl reload`, group retry, exit with an error
when no sensor is found, and curves behind `-DENABLE_CURVES`. Commit them as the
baseline before starting.

**UI.** The app works, with tested logic in `src/core/`. It keeps that code and
Qt Widgets. The window is redesigned.

**Unknown.** The curve format comes from liquidctl's MPG K360 driver and has not
been confirmed on the S360. Section 4 is the gate for it.

**Found on the author's S360 (2026-12-24).** The speed request works. The pump, `fan1`
and the waterblock fan report live speeds, but `fan2` and `fan3` always read 0 while
all three radiator fans spin. The cooler most likely reports one speed for the
radiator fans, so a single stopped radiator fan may go unnoticed.

---

## 3. Driver changes

### 3.1 One command to apply a custom profile

Replaces `CURVE`, `GETCURVE` and `MODE 3`, which are removed. `MODE 3` answers
`ERR unsupported mode 3`.

```
→ PROFILE <id> <radiator> <waterblock> <pump>
← OK

→ GETPROFILE
← OK id=<id> radiator=<curve> waterblock=<curve> pump=<curve>
← ERR no profile configured
```

- `<curve>` is seven `temperature:duty` points joined by commas, e.g.
  `30:60,40:70,50:75,60:85,70:100,75:100,80:100`.
- `<id>` is 1 to 36 characters from `A-Z a-z 0-9 _ -`. The daemon stores and
  reports it but gives it no meaning. The UI uses its existing UUIDs.
- The radiator curve drives all three radiator fans.
- The longest valid request and answer both stay under the 255-byte limit.
- Both commands answer `ERR curves unsupported` while curves are disabled.

**All or nothing.** The daemon parses and checks all three curves before changing
anything. On any error, the previous mode or profile stays active and saved.

**Limits**, unchanged and checked by the daemon for every client:

- exactly seven points, temperatures strictly ascending within 0–100 °C
- pump at least 60 %, fans at least 20 %, nothing above 100 %
- the last point is 100 % at 85 °C or below

**Order of work** for both `PROFILE` and `MODE` **(assumed)**:

1. Validate.
2. Write to the cooler. If that fails, answer `ERR cooler not connected`. The
   previous choice stays current and is re-applied on reconnection.
3. Save to disk. If that fails, the change is still active, so answer
   `OK saved=0`. The UI warns that it will be lost on restart.

### 3.2 Saved state

- One file, `/var/lib/coreliquid/state`, replaces `mode` and `curves`
  **(assumed)**. It holds the active mode, the last built-in mode, and the custom
  profile with its ID.
- One file means one atomic replacement, so the parts can never disagree. Keep the
  existing temporary file, `fsync`, `rename` approach.
- Write only when something changed.
- A damaged file is ignored as a whole, and the daemon falls back to `-M`.
- `-M` stays the default for when nothing is saved.

### 3.3 Honest status

```
→ STATUS
← OK mode=3 temp=47 aio=1 sensor=1 profile=<id> pump=1694 fan1=1180 fan2=1176 fan3=1181 wbfan=589
```

| Field | Meaning |
| --- | --- |
| `aio` | `1` if the cooler is connected and accepting writes, otherwise `0` |
| `sensor` | `1` if the CPU temperature is being read, otherwise `0` |
| `profile` | ID of the active custom profile, present only when `mode=3` |
| `temp` | The real temperature, never the smoothed one. `0` when there is none. |
| speeds | Left out when the cooler doesn't report them. `fan2` and `fan3` read 0 on the author's S360 even though the fans spin. |

`CAPS` reports `version=4`.

### 3.4 Cooler disconnected

- Check the result of every write to the cooler. A failed write sets `aio=0`.
- Try to reopen it every 10 seconds **(assumed)**, then re-apply the active mode or
  profile.
- A missing cooler at startup no longer ends the daemon. It starts with `aio=0` and
  keeps trying, so the UI can say what is wrong **(assumed)**.

### 3.5 Sensor failure

- After three failed readings in a row, about 6 seconds, set `sensor=0` and send
  100 °C to the cooler until readings return **(assumed: count and value)**.
- With no supported sensor at startup, do the same and look again every 30 seconds
  instead of exiting **(assumed)**. With the restart rule in 3.8, exiting would
  loop forever.

### 3.6 Smoothing for custom profiles

- A rise in temperature is passed on immediately.
- A fall is passed on by at most 1 °C per 2-second cycle **(assumed: rate, to be
  tuned by ear)**.
- Built-in modes always get the real temperature.

### 3.7 Sleep and wake

Re-apply the active mode or profile after the computer wakes. Detect it inside the
existing loop: `CLOCK_BOOTTIME` advances during sleep and `CLOCK_MONOTONIC` doesn't,
so a jump in their difference means the system slept. No new dependency.

### 3.8 Stopping and crashing

**Normal stop**

- With a custom profile active, switch the cooler to the last built-in mode the user
  selected, or the `-M` mode if there was none.
- With a built-in mode active, keep it.
- The saved state is not changed, so the custom profile returns on the next start.
- If test T4 shows that built-in modes depend on the temperature the daemon sends,
  also send 100 °C as the last action, so the cooler isn't left slow.

**Crash.** The service file uses `Restart=always`, `RestartSec=2` and
`StartLimitIntervalSec=0`. The daemon then restores the active profile.
`systemctl stop` still works normally.

### 3.9 Build and install

- A `Makefile` with `make`, `make install` and `make uninstall`, honouring `PREFIX`
  and `DESTDIR`. It installs the daemon, `coreliquidctl`, the fish completions and
  the service file with the correct path filled in.
- A `sysusers.d` file that creates the `coreliquid` group.
- An Arch `PKGBUILD`.

### 3.10 `coreliquidctl`

- `status` also shows the custom profile ID and any cooler or sensor problem.
- Remove references to `CURVE` and `GETCURVE` from the completions and README.

---

## 4. Hardware test gate

Curves stay behind `-DENABLE_CURVES` until this passes on the author's S360. Then
the flag is removed and curves are always on.

A guided script, extending `tools/aio_probe.py`, runs each test, shows the readings
and asks for confirmation.

**Safety rules**

- Idle CPU only, with the temperature shown throughout. Abort above 70 °C
  **(assumed)**.
- Confirm that Smart can be restored before changing anything.
- Set all zones to a raised baseline of 70 %, then only raise speeds from there. One
  zone at a time, pump last.
- Always restore Smart at the end, including on error or Ctrl-C.

| Test | Passes when |
| --- | --- |
| T1 Readings | Plausible speeds are reported for the pump, `fan1` and the waterblock fan. `fan2` and `fan3` may read 0 if the fans are seen spinning. |
| T2 Zones | Raising the radiator, waterblock or pump duty speeds up that group only. Also records whether the three radiator zones act separately or together, checked by eye and ear where no speed is reported. Either result passes. |
| T3 Temperatures | Sending a higher simulated temperature moves a zone to the duty its curve gives for it |
| T4 Mode after stop | Records whether a built-in mode speeds up with a simulated high temperature and holds that speed once updates stop. This decides the last step in 3.8. |
| T5 Reconnect | After sleep, the active profile is running again. If the USB cable is accessible, also after replugging it. |

**If T1, T2 or T3 fails**, stop. Curves stay disabled, `CAPS` reports `curves=0`, and
whether to release without them is a new decision.

---

## 5. UI behaviour

### 5.1 Talking to the daemon

- One request at a time over the socket, asynchronously, as today.
- Poll `STATUS` every 2 seconds while the window is visible and every 10 seconds
  when it is hidden. Poll at once when the window opens.
- Read `CAPS` on every reconnection. Below `version=4`, or without `CAPS`, show
  "Please update the driver" and disable profile switching.
- Remove the workarounds for older drivers, including re-sending the mode when the
  daemon returns. **The UI only changes cooling when the user asks it to.**
- Applying a custom profile is one `PROFILE` command.

### 5.2 Which profile is active

The daemon decides. The UI shows what `STATUS` reports.

| Reported | Shown |
| --- | --- |
| Built-in mode | That mode |
| Custom ID in the library | That profile |
| Custom ID not in the library | "Unknown custom profile", with **Add to my profiles**, which reads it through `GETPROFILE` **(assumed)** |

On connecting, the UI compares the active curves with its saved copy through
`GETPROFILE`. If they differ, it says so and offers Apply **(assumed)**.

### 5.3 Profiles

- Built-in modes can't be edited, renamed or deleted.
- **New** starts from a safe default curve set.
- **Duplicate** works on custom profiles and on Silent, Balance and Game. Copies of
  built-in modes are approximations, raised to the safety limits where needed.
- **Delete** asks for confirmation. The active profile can't be deleted until another
  one is applied **(assumed)**.

### 5.4 Editing and saving

- Edits are a draft. Nothing is stored or sent while dragging.
- **Save** stores the draft. If that profile is active, it is also applied.
- **Discard** returns to the saved version.
- **Apply** makes the selected profile active. With unsaved changes it reads
  **Save and apply** **(assumed)**.
- Drafts are kept when switching profiles and marked with a dot in the list.
- Quitting with drafts asks whether to save, discard or cancel. Closing to the tray
  doesn't ask, because drafts are kept.
- If saving works but applying fails, the profile stays saved and the UI says it is
  not running yet.

### 5.5 Window and tray

- Closing the window keeps the app in the tray by default. This can be turned off,
  and then closing quits. Without a system tray, closing always quits.
- "Start at login" is off by default. When on, the app starts hidden in the tray.
- A second launch shows the existing window.
- Clicking the tray icon opens the window. Its menu has Show, the profiles with the
  active one checked, and Quit.
- The tooltip shows temperature and active profile. The icon changes when there is a
  problem.

### 5.6 Problems

Each problem is shown in the window for as long as it lasts, in plain language, with
its fix.

| Problem | What the user is offered |
| --- | --- |
| Driver not installed | Installation instructions |
| Driver not running | **Start** button, using the system's password prompt |
| Driver not responding, or stale socket | **Restart** button |
| Not in the `coreliquid` group | The command, with a **Copy** button |
| In the group, but not logged in again | "Log out and back in" |
| Driver too old | "Please update the driver" |
| Cooler disconnected (`aio=0`) | Check the USB connection. The driver keeps retrying. |
| Sensor failed (`sensor=0`) | Explains that the cooler is running as if hot, for safety |
| Pump stopped | Urgent: shut down and check the cooler |
| Profile not applied, or not saved by the driver | The reason |

- **Pump stopped** means three `pump=0` readings in a row. That takes about 6 seconds
  with the window open and up to 30 seconds when hidden.
- **Desktop notifications** are sent only for: driver lost, cooler disconnected,
  sensor failed, pump stopped, and a profile that couldn't be applied. Once per
  occurrence, not repeated while it lasts.
- The app never runs as root.

---

## 6. UI design

### 6.1 Layout

One resizable window. Text fields and dialogs are used only where needed.

```
┌────────────────────────────────────────────────────────────────────┐
│ ⚠ Problem banner: what is wrong, how to fix it          [Restart]  │  only if needed
├────────────────────────────────────────────────────────────────────┤
│  47 °C      Pump       Radiator fans          Waterblock        ⚙  │
│  CPU        2521 rpm   890 rpm                1327 rpm             │
│             Active: Quiet evening                                  │
├──────────────────┬─────────────────────────────────────────────────┤
│ BUILT-IN         │ Quiet evening              [Duplicate] [⋯]      │
│   Silent         │ [ Radiator | Waterblock | Pump ]                │
│   Balance        │                                                 │
│   Game           │ 100%┤                         ●────●            │
│   Default        │     │                    ●                      │
│   Smart          │     │              ●     ┊                      │
│                  │     │        ●           ┊ now 47 °C            │
│ MY PROFILES      │  20%┤▒▒▒▒▒▒▒▒▒▒ not allowed ▒▒▒▒▒▒▒▒▒           │
│ ✓ Quiet evening •│     └───────────────────────────────── °C       │
│   Rendering      │ Point 3:  [ 45 ] °C   [ 40 ] %                  │
│                  │                                                 │
│ [+ New profile]  │                    [Discard] [Save]  [Apply]    │
└──────────────────┴─────────────────────────────────────────────────┘
```

- `✓` marks the active profile and `•` unsaved changes.
- `⋯` holds Rename and Delete.
- `⚙` holds "Keep running in the tray", "Start at login" and version information.
- Missing readings show as "—", never as 0.
- The radiator shows one speed when only `fan1` is above 0, and all three when the
  cooler reports them. `fan2` and `fan3` reading 0 is never shown as a stopped fan.

### 6.2 Curve editor

- One large chart, with a switch for Radiator, Waterblock and Pump. The other two
  curves are drawn faintly behind the selected one.
- A vertical line marks the current CPU temperature.
- Seven points, moved by dragging, by arrow keys, or by typing values.
- The area below the minimum is shaded: 60 % for the pump, 20 % for the fans.
- The last point stays at 100 % and can move only in temperature, up to 85 °C.
- Points can't pass each other, so a curve the daemon would refuse can't be drawn.
- If curves are unsupported, custom profiles stay visible but read-only, with the
  reason shown.

### 6.3 Built-in modes

- Silent, Balance and Game show a read-only chart labelled "approximate". The curves
  are traced from the driver's `pictures/`.
- Default and Smart show a description only.

### 6.4 Style

- Flat cards with rounded corners, generous spacing, one accent colour, and a large
  temperature reading.
- Light and dark versions that follow the system, switching while the app runs.
- Red and amber are reserved for problems, and always come with an icon or text.
- Text contrast of at least 4.5:1, visible keyboard focus, and every action reachable
  by keyboard.
- No continuous animation.
- English only, with all text passed through `tr()`.

---

## 7. Release

- Arch packages for the driver and the UI. The UI package requires a driver version
  that has protocol 4.
- Other distributions build from source, with the steps in each README.
- The UI repository has no licence file. **Choose one before publishing.** The driver
  is GPLv3.

---

## 8. Order of work and acceptance

Each step ends in something that works and can be tested.

### Step 1: driver baseline and hardware test

- [ ] The existing uncommitted driver changes are reviewed and committed.
- [ ] The guided script exists, and T1 to T4 are run on the S360 with results written
      down.

### Step 2: driver protocol 4

- [ ] A `PROFILE` with any invalid part changes nothing, in memory or on disk.
- [ ] A custom profile and its ID survive a restart and a reboot.
- [ ] A damaged state file falls back to `-M`.
- [ ] Unplugging the cooler gives `aio=0`, and replugging restores the profile.
- [ ] A failed sensor gives `sensor=0` and a loud cooler.
- [ ] Stopping the service in a custom profile leaves the last built-in mode running.
- [ ] Killing the daemon brings it back with its profile within a few seconds.
- [ ] T5 passes.
- [ ] The daemon's CPU use is measured before and after, with no noticeable rise.
- [ ] `interface.md` and `tools/mock_daemon.py` match the new protocol. The mock can
      simulate `aio=0`, `sensor=0`, a stopped pump and an old driver.

### Step 3: UI logic

- [ ] The UI uses `PROFILE`, and the workarounds for older drivers are gone.
- [ ] Changes made through `coreliquidctl` appear in the UI and are never reverted.
- [ ] Drafts, Save, Discard and quitting behave as in 5.4.
- [ ] Every problem in 5.6 is covered by a test or can be shown with the mock.
- [ ] Polling slows down when the window is hidden.

### Step 4: UI redesign

- [ ] The layout, editor and style match section 6 in light and dark.
- [ ] The editor can't produce a curve that the daemon refuses.
- [ ] Every action works by keyboard.

### Step 5: release

- [ ] `make install` and both Arch packages work on a clean system.
- [ ] Someone following only the README ends up with a working app.

---

## 9. Details to review

These were filled in while writing. Each has a simple default and can be changed
without affecting the rest.

| Section | Choice |
| --- | --- |
| 3.1 | A change that can't reach the cooler is refused. One that can't be saved stays active, with a warning. |
| 3.2 | One state file instead of two |
| 3.4 | Reconnect every 10 seconds, and start even without the cooler |
| 3.5 | Three failed readings, then 100 °C. Keep running without a sensor. |
| 3.6 | Cool down by at most 1 °C per cycle |
| 4 | Abort the hardware test above 70 °C |
| 5.2 | Offer to add an unknown active profile, and point out curves that differ |
| 5.3 | The active profile can't be deleted |
| 5.4 | Apply becomes "Save and apply" with unsaved changes |
