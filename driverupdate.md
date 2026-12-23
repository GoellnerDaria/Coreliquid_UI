# Driver changes requested by the UI project

Written by the `Coreliquid_UI` side after reading `src/my_msi_driver.c` in
full. Every claim below cites the line it comes from.

The UI is a Qt 6 tray application that polls `STATUS` every 2 s and sends
`MODE n`. It works against the driver as it exists today — nothing here is
required for it to function. These changes remove workarounds the UI currently
has to carry, and Phase 3 unlocks a feature the hardware supports but the
driver refuses.

Implement in phases. **Phases 0 and 1 are safe, mechanical, and independently
useful. Phase 2 is discovery. Phase 3 depends on what Phase 2 finds.**

## Ground rules (do not break these)

These are load-bearing for existing clients, including the UI's mock daemon:

1. **One command per connection.** Client connects, writes once, reads to EOF.
   The daemon answers and closes (`control_serve()`, line 144). Do not add
   sessions or pipelining.
2. **Answers stay single-line, `< 256` bytes, first token `OK` or `ERR`.**
3. **`STATUS` keeps `mode=<n>` and `temp=<n>`.** Clients parse permissively by
   regex, so *adding* fields is safe; renaming or reordering is not.
4. **Keep the 200 ms recv timeout** (lines 156–159) and the 2 s service cadence.
   The UI's timeouts are built around them.
5. **Unknown commands must keep answering `ERR unknown command`** (line 135).
   The UI uses exactly this to detect an old daemon — see `CAPS` in Phase 1.

---

## Phase 0 — two outright bugs

### 0.1 Silent exit when no CPU sensor is found

`monitor_cpu_temperature()` (line 218) walks libsensors chips looking for
`coretemp`/`k10temp` with a `temp1` input. If none matches, every loop falls
through, the function returns, and `main()` continues to `exit(0)` (line 371).

Consequences: systemd sees a **clean** exit, so `Restart=on-failure` never
fires; the unit shows as inactive with no error, and the UI sees the socket
disappear with nothing to tell the user.

Fix: if no usable sensor was found, log to stderr and exit non-zero.

```c
fprintf(stderr, "No supported CPU temperature sensor found "
                "(need coretemp or k10temp with temp1)\n");
```

Return a status `main()` can turn into `exit(1)`.

### 0.2 Duplicated condition

Line 244 tests `!strcmp(chip->prefix, "k10temp")` **three times**:

```c
if (!strcmp(chip->prefix, "coretemp") || !strcmp(chip->prefix, "k10temp") ||
    !strcmp(chip->prefix, "k10temp")  || !strcmp(chip->prefix, "k10temp")) {
```

Harmless, but it looks like two other chip prefixes were intended and lost.
Reduce to the two real ones. If Intel hybrid or other platforms should be
covered, this is the place to add them deliberately.

---

## Phase 1 — no reverse engineering required

Roughly 60 lines of C plus a unit-file change. All low risk.

### 1.1 Persist the cooling mode across restarts

**Problem.** `current_mode` (line 40) lives only in memory. `main()`
unconditionally applies `-M` at startup (line 352), and the shipped unit passes
`-M 2`. So every daemon restart, and every reboot, silently discards the user's
choice.

Today the UI has to work around this by re-sending `MODE n` whenever the daemon
reappears. That is a workaround for a daemon-side problem, and it cannot help
at all when the UI is not running.

**Fix.** Persist the mode to a state file and prefer it at startup.

- Path: `/var/lib/coreliquid/mode`. Contents: the mode as decimal ASCII plus a
  newline. Create the directory with `mkdir(..., 0755)` if missing, so a
  hand-launched daemon works too.
- **Write atomically**: write `mode.tmp`, `fsync()`, then `rename()` over
  `mode`. A truncated state file on power loss must not brick startup.
- **Only write when the value actually changes.** A UI doing temperature-based
  auto-switching could otherwise rewrite this file every few seconds.
- **Validate on read.** Anything that is not one of `0,1,2,4,5` is ignored and
  the file treated as absent — never feed a bad value to `set_fan_mode()`.

**Precedence rule** (this is the part to get right):

> `-M` is the **fallback default, used only when no valid state file exists.**
> A persisted mode wins over `-M`.

This is what makes the unit's `-M 2` a first-boot default rather than something
that overrides the user on every restart. Document the change in the README,
because it alters the meaning of an existing flag.

If you want an escape hatch for scripted use, add `--force-mode <n>`, which
applies *and* persists `<n>`, ignoring the state file.

**Which changes persist?** A mode set over the socket (`control_execute()`,
line 126) persists. Applying the startup default does not need to write.

### 1.2 Handle SIGHUP instead of dying from it

**Problem.** `main()` installs handlers for SIGTERM and SIGPIPE only
(lines 356–358). The installed unit has:

```
ExecReload=/bin/kill -HUP $MAINPID
```

SIGHUP's default action is terminate, so **`systemctl reload` kills the
daemon**. It comes back via `Restart=on-failure`, but the socket disappears and
reappears, and a stale socket window opens. The UI documentation currently has
to warn "never use `systemctl reload`", which should not be necessary.

**Fix.** Add a `reload` flag set by a SIGHUP handler, mirroring the existing
`stopit()` pattern (line 310) — the handler must only set the flag, nothing
else (async-signal-safety).

Check the flag in the main loop and, when set:

1. re-read the state file and apply the mode if it changed,
2. re-run the group ownership fix from 1.3,
3. clear the flag.

`control_poll()` already tolerates `EINTR` correctly (line 202), so the flag is
noticed within one poll iteration rather than after the full 2 s.

### 1.3 Recover when the `coreliquid` group is created late

**Problem.** `control_open()` calls `getgrnam(CONTROL_GROUP)` exactly once
(line 96). If the group does not exist at that moment, it logs
`No coreliquid group, control socket restricted to root` (line 102) and the
socket stays root-owned **for the entire lifetime of the process**. Creating
the group afterwards does nothing.

This is not hypothetical — it is the current state on the development machine:

```
Sep 09 13:40:19 coreliquid[16359]: No coreliquid group, control socket restricted to root
```

The group now exists (gid 948) but that daemon instance will never pick it up.
A user who follows the README in order — install, start, *then* `groupadd` —
lands here every time, and gets an unexplained `EACCES`.

**Fix.** Extract the ownership logic into its own function:

```c
/* Returns 0 if the socket is now group-owned, -1 if the group is still absent. */
int control_apply_group(void);
```

Call it from `control_open()` (replacing lines 96–104), from the SIGHUP reload,
and **retry it from the main loop while it has never succeeded** — every ~30 s
is plenty. Stop retrying once it succeeds, and log once when it does:

```
coreliquid group appeared, control socket is now group-accessible
```

Do not log the failure every 30 s; log it once at startup as it does now.

### 1.4 Unit file corrections

The unit in the repo has `ExecStart=/where/you/put/my_msi_driver`, which
produces this on any user who copies it as-is:

```
Failed at step EXEC spawning /where/you/put/my_msi_driver: No such file or directory
my_msi_driver.service: Start request repeated too quickly.
```

Keep the placeholder if it is deliberate, but the README should say plainly
that the path **must** be edited before the first `systemctl start`.

Additions worth making:

```ini
RuntimeDirectory=coreliquid
RuntimeDirectoryMode=0750
StateDirectory=coreliquid
```

- `RuntimeDirectory=` makes systemd remove `/run/coreliquid` on stop, which
  closes the stale-socket window. Right now a daemon killed with SIGKILL leaves
  the socket file behind and clients get `ECONNREFUSED` instead of `ENOENT` —
  two different UI error states for what is really one situation.
- `StateDirectory=` creates `/var/lib/coreliquid` for 1.1.

The daemon still needs its own `mkdir`/`chown` for hand-launched runs; systemd
creating the directory first is compatible with that (`mkdir` returning
`EEXIST` is already handled, line 67).

### 1.5 Add a capability query

**Problem.** There is no way for a client to ask what the daemon supports
(noted as a gap in `docs/UI_INTEGRATION.md`). The UI must either assume the
newest protocol and handle failures, or assume the oldest and never use new
features. Neither is good once Phase 3 lands.

**Fix.** Add one command to `control_execute()`:

```
→ CAPS
← OK version=2 modes=0,1,2,4,5 persist=1 curves=0 rpm=0
```

- `version` — integer, bumped when the command set changes.
- `modes` — comma-separated settable modes. Becomes `0,1,2,3,4,5` once Phase 3
  lands, which is how the UI learns to show the curve editor.
- Feature flags, `0` or `1`.

An old daemon answers `ERR unknown command`, which the UI reads as "version 1,
mode switching only". **That fallback only works if rule 5 above is kept.**

Keep the answer under 256 bytes as flags accumulate.

---

## Phase 2 — find out whether the AIO reports fan RPM

**Do this before Phase 3.** It is cheap, it is read-only, and it determines
whether Phase 3 is a measurable engineering task or blind trial and error.

The driver only ever calls `hid_write()` — never `hid_read()`. So we do not
know whether the device reports anything back. If it reports RPM:

- curve changes in Phase 3 become **verifiable**, instead of judged by ear;
- the UI can display real pump and fan speeds, which is the single most
  requested thing missing from it;
- a stalled pump becomes detectable, which matters (see the Phase 3 warning).

**Method.** After the existing temperature push (`hid_write` at line 265), try
a read with a short timeout:

```c
unsigned char in[65];
int n = hid_read_timeout(handle, in, sizeof(in), 100);
```

Log the raw bytes as hex for a few cycles and look for two things: values that
plausibly scale with fan speed (roughly 300–2200, likely little-endian 16-bit
pairs), and values that change when you switch between SILENT and GAME while
the CPU is loaded.

MSI's protocol commonly mirrors the request opcode in the reply's second byte,
so also try writing a bare status request — `0xD0 0x31`, `0xD0 0x32`, `0xD0 0x71`
are worth probing — and reading the response. Probing *read* opcodes is safe;
they do not change device state.

**If RPM readback is found**, expose it:

```
→ STATUS
← OK mode=5 temp=42 pump=1694 fan1=1180 fan2=1176 fan3=1181
```

Additional fields on `STATUS` are backward-compatible under rule 3. Set
`rpm=1` in `CAPS`. Omit the fields entirely — do not send `pump=0` — when no
reading is available yet, mirroring how `temp=0` already means "no reading".

**If nothing is found**, document that clearly in `docs/UI_INTEGRATION.md` so
this is not re-investigated later, and treat Phase 3 as higher risk.

---

## Phase 3 — custom fan curves (mode 3)

### The opportunity

`CUSTOMIZE = 3` is rejected in exactly two places, both software:

- `control_execute()`, line 122: `(mode == CUSTOMIZE)` → `ERR unsupported mode 3`
- the `-M` parser, line 329: same test

The README says mode 3 "is not allowed, as the 5 others should do the job" —
a deliberate v1 decision, not a hardware limit. And `pictures/custom.png`, which
is already in this repo, is an MSI Center screenshot of Customize mode showing
**three independently editable duty-vs-temperature curves** (waterblock fan,
pump, radiator fans) with draggable points across 0–100 °C. The firmware
supports this.

### The hypothesis

From `set_fan_mode()` (line 289):

```c
buf[0] = 0xD0;          /* report id                      */
buf[1] = 0x40;          /* then repeated with 0x41        */
buf[2]  = fan_mode;
buf[10] = fan_mode;
buf[18] = fan_mode;
buf[26] = fan_mode;
buf[34] = fan_mode;
```

Five slots at a **stride of 8**, starting immediately after the two header
bytes. That partitions the payload into five 8-byte blocks:

```
buf[2..9]   zone 0     each block:  [0] mode byte
buf[10..17] zone 1                  [1..7] 7 data bytes, currently zero
buf[18..25] zone 2
buf[26..33] zone 3
buf[34..41] zone 4
```

Five zones matches the S360 exactly: three radiator fans, the pump, and the
waterblock fan. Seven trailing bytes per zone is the right shape for seven
curve points. The whole layout is currently zeroed by the `memset` at line 293,
which is consistent with "unused because mode != 3".

**Working hypothesis: to set a custom curve, write `3` into a zone's mode byte
and seven duty percentages into the seven bytes that follow, then send `0x40`
and `0x41` as the existing code already does.**

This is a well-supported guess, not a fact. The unknowns are: the temperature
each of the seven points corresponds to, whether the values are percent
(0–100) or raw (0–255), and which zone index is which physical fan.

### Safety — read before touching the hardware

**One of these five zones is almost certainly the pump.** A pump driven to a
low duty cycle under CPU load is a genuine thermal risk to the CPU, not merely
a noise problem. There is no RPM readback unless Phase 2 found one, so a
stalled pump can be silent and invisible.

Rules for probing:

1. **Probe upward, never downward.** Verify a guess by making a zone spin
   *faster* (set the curve high and listen), never by making it quieter. Being
   wrong in the loud direction is harmless; being wrong in the quiet direction
   is not.
2. **One zone at a time.** Hold the other four at a known-good firmware mode.
3. **Idle CPU only.** Never probe under load.
4. **Clamp minimums in code**, not just in the UI. Reject any curve point below
   a floor (30 % is a reasonable starting figure) at the `control_execute()`
   level, so a malformed command from any client cannot stall a fan.
5. **Keep the recovery path one command away**: `MODE 5` re-applies a firmware
   curve and undoes everything. Verify that works *before* starting.
6. Watch `sensors` output throughout. Rising idle temperature means stop.

### How to establish the layout

In rough order of cost:

1. **USBPcap/Wireshark capture of MSI Center on Windows.** Drag one curve
   point, capture, diff the reports. This settles the entire format in an
   afternoon and removes essentially all risk. If a Windows install is
   available at all, do this and skip the rest.
2. **OpenRGB's MSI source.** It drives MSI AIO devices and may already document
   these opcodes. Note that liquidctl does *not* support this device — per this
   repo's own README, that is why the driver exists — so it is not a source.
3. **Empirical probing**, under the rules above. Slowest, and the only option
   without a Windows box.

### Protocol additions once the format is known

```
→ CURVE <zone> <p1> <p2> <p3> <p4> <p5> <p6> <p7>
← OK
← ERR bad zone <n>            /* outside 0..4                    */
← ERR bad duty <n>            /* outside the clamped range       */
← ERR curves unsupported      /* format never established        */

→ GETCURVE <zone>
← OK zone=1 curve=30,35,40,55,70,85,100
```

Notes for the implementation:

- **Keep `MODE 3` rejected until curves are actually configured.** Entering
  Customize with all-zero curve data is exactly the dangerous case. Either have
  `MODE 3` fail with `ERR no curve configured` until at least one `CURVE`
  command has been accepted, or have `CURVE` implicitly switch to mode 3.
  Prefer the explicit form.
- **Persist curves** alongside the mode from 1.1 —
  `/var/lib/coreliquid/curves`, same atomic-write discipline. A custom curve
  that vanishes on reboot is worse than no custom curve.
- Set `curves=1` and add `3` to `modes` in `CAPS` only when the format is
  confirmed working, since that is the flag the UI keys its editor off.
- Update the `-M` parser (line 329) consistently with whatever rule `MODE 3`
  ends up following.

---

## Documentation to update

`docs/UI_INTEGRATION.md` and `interface.md` are the contract the UI is built
against, and both currently contain statements these changes falsify:

- "*A mode set over the socket is not persisted*" — false after 1.1. Rewrite
  §11.2 including the new `-M` precedence rule.
- "*Do not use `systemctl reload`*" — false after 1.2.
- "*no protocol version or capability query*" (§11.3) — false after 1.5.
- "*no custom curves (mode 3 is rejected)*" and "*no fan/pump RPM readback*"
  (§11.3) — revisit after Phases 2 and 3.
- `interface.md` §3 describes `RuntimeDirectory=coreliquid` as already present
  in the unit. It is not in the installed unit. Either add it (1.4) or correct
  the document.
- Add every new command to the §4 command reference and the answer grammar.

Please also **bump `CAPS` `version=`** for any protocol change, so the UI has a
single value to branch on.

## Acceptance criteria

Phase 0/1, all verifiable without hardware changes:

- [ ] `systemctl restart my_msi_driver` preserves a mode set over the socket.
- [ ] Reboot preserves it too.
- [ ] A corrupt or empty `/var/lib/coreliquid/mode` falls back to `-M` and does
      not crash.
- [ ] `systemctl reload my_msi_driver` leaves the daemon running, with the same
      PID, and the socket uninterrupted.
- [ ] Starting the daemon with no `coreliquid` group, then creating it, yields a
      group-accessible socket within ~30 s and no restart.
- [ ] With no supported sensor, the daemon exits non-zero and logs why.
- [ ] `CAPS` answers on the new daemon; `ERR unknown command` on the old one.
- [ ] `STATUS`, `MODE n` and `PING` answer byte-for-byte as before.

Phase 2/3:

- [ ] Findings written down either way — including a negative result for RPM.
- [ ] `MODE 5` reliably recovers the device from any custom-curve state.
- [ ] Curve minimums clamped in the daemon, not only in the UI.
- [ ] Curves survive a reboot.

## Cross-repo note

The UI ships `tools/mock_daemon.py`, which reimplements this protocol for
development without hardware. Any command added here must be mirrored there.
That is the UI project's job — just flag which phases landed and the UI side
will follow.
