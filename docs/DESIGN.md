# DockPerf design: docked performance in plugged handheld play

English | [繁體中文](DESIGN.zh-TW.md)

DockPerf gives Switch 2 games the performance and quality they have on the dock while the console
is played handheld on power. It has two goals:

1. **A mode override for any game.** Without changing the game's files, the game is told it is
   docked (or handheld). A default applies to every game, and each game can have its own
   exception. The docked override applies only on power, with the game in focus and the clocks
   raised to docked rates.
2. **A backend and a frontend.** A resident kaiHEN plugin does the work; an NRO shows its state and
   edits its settings on the console, so nobody has to edit INI files by hand.


## First rule: as few reboots as possible

kaiHEN is not yet stable. Any change that needs kaiHEN loaded again means a reboot and another
Kaihen run, which often fails and takes a long time. **Every design and test choice puts doing the
most in one reboot first**, before any other concern.

### What needs a reboot

| Change | Applies | Reboot |
|---|---|---|
| The backend, `kaihen/plugins/dockperf/dockperf.nso` | Loaded when Kaihen starts; kaiHEN 94ad64a5+ also restarts it on request (`henRunPluginAction`, the frontend's Plugins page) and on a HEN reload | No with kaiHEN 94ad64a5+: restart it on the Plugins page |
| `kaihen/config/kaihen.ini` (adding a game to the whitelist, for example) | Read when HEN starts, and at a HEN reload (kaiHEN 94ad64a5+) | No with kaiHEN 94ad64a5+: reload HEN on the Plugins page; else **yes** |
| The in-game module, `kaihen/bin/attach/subsdk` | Read from the SD card at every game launch | No: start the game again |
| Mods in `kaihen/contents/`, `exefs_patches/` | Read at every game launch | No |
| `dockperf.ini` | Read again by the backend at every sample | No. Editing it by hand means closing the game first, so in practice it applies at the next launch |
| The frontend, `dockperf-ui.nro` | Started from hbmenu each time | No |

Sources: kaiHEN's `layeredfs/codefs_mount.cpp` (checks `AttachModulePath` at every game mount),
`layeredfs/README.md`, the settings section of `hen/README.md`, and `libkaihen/PLUGINS.md`
("Starting, stopping and restarting").

### The rules that follow

1. **The backend carries everything; settings choose the behavior.** The backend is the only part
   that needs a reboot to replace, so each version carries the features and fallbacks the next
   tests may need, chosen in `dockperf.ini`. A problem found in testing is worked around with a
   setting where possible, not a new backend.
2. **What can live in the module, does.** Replacing the module only needs the game started
   again. The backend still tells the module how to behave in its `ModuleRegister` reply, from
   `dockperf.ini`.
3. **Fallbacks are built in advance**, behind settings, not after a failure.
4. **The first reboot sets up everything.** The backend goes on the SD card and the games to
   test go in `kaihen.ini`'s whitelist, so later tests do not touch `kaihen.ini`.
5. **The backend must never crash**: a crash means a reboot. Host tests cover every setting and
   error path before a console test. A failed service call is logged, not fatal, and no setting
   makes the backend exit (turning it off with `enabled = 0` keeps it running). It exits only
   when kaiHEN asks it to (a stop, a restart or a HEN reload): it accepts the request
   (`pluginServiceAcceptExit`), gives the clocks back, writes the module's command to report the
   real mode, and returns from `main`. Without that, kaiHEN would end it at once and the hold and
   the docked report would outlast it.
6. **One test, one complete log.** Each check writes its result to the log, so reading the log once
   after a test answers every question.
7. **Each console test has its checklist written first**: the settings to change, the steps and
   the log lines expected, all in one boot where possible.

### Test settings

`dockperf.ini` takes a `[test]` section, for tests only. Normal settings leave it out.

```ini
[test]
hook = spoof           ; none: no hooks, the module only attaches
                       ; log: hooks return the real values and count calls
                       ; spoof: report what the policy says
hook_method = auto     ; auto: write the jump slot directly if its page is writable, else
                       ; through kaihenWriteCode; slot: always directly; code: always kaihenWriteCode
spoof_op = 1           ; override GetOperationMode
spoof_perf = 1         ; override GetPerformanceMode
inject = 1             ; add notifications 30/31
mailbox = dmnt         ; dmnt: the backend writes the mailbox through ro:dmnt;
                       ; poll: the module asks over IPC, at most once a second
identify = ldr         ; ldr: the backend reads the build ID through ldr:dmnt; module: the module's
force_mode = none      ; none, docked, handheld: report this whatever the power, to see the game's
                       ; reaction alone. The clocks still follow the power: never raised on battery
```

Each key matches a check or fallback below. A change applies when the game starts again (or at the
next sample), without a reboot.

## Facts the design rests on

From disassembly of the game and kaiHEN's source.

| Fact | Source |
|---|---|
| Stellar Blade imports `nn::oe::GetOperationMode`, `GetPerformanceMode`, `TryPopNotificationMessage` and the switches for the mode-change notifications. It also imports `GetCurrentGraphicsScale` and its notification switch, whose meaning is not confirmed. | `main`'s PLT imports |
| The game chooses its quality profile from `GetPerformanceMode()`: 1 (Boost) takes the docked branch, `SBSageConsoleQuality`; 0 takes the handheld branch, `SBSageHandheldQuality`. Both go through the cvar `dp.Override`. | `0x04529700`, `0x04529810` |
| The game handles system notifications 30 (OperationModeChanged) and 31 (PerformanceModeChanged), so it can change mode while running. | `0x08e1e3b4`, `0x08e1e3bc` |
| HEN's SM proxy serves only homebrew and plugins; games use the system's SM. **A game's applet services cannot be intercepted at the service level**, only hooked inside the game's process. | kaiHEN `hen/README.md`, SM proxy |
| LayeredFS can add a module to a game: `contents/<program ID>/exefs/subsdk9` goes to the next free subsdk slot. rtld runs the module's initializer before the game's `main`. | kaiHEN `layeredfs/README.md`, `attach/README.md` |
| A module in the game can open `ldr:ro` through the SDK's own `nn::sm`, send `kaihenAttachProcess`, and then call `kaihenWriteCode` on its own process and `kaihenOpenHomebrewSession` for a HEN session. | `libkaihen/include/kaihen.h` |
| A HEN session opens any plugin that publishes IPC with `henOpenPlugin`. Each plugin IPC command takes at most 64 bytes in and 64 bytes out. | `libkaihen/PLUGINS.md` |
| A plugin can read and write a game's code and static data (not its heap) through `ro:dmnt`, once the game has an `ldr:ro` session. The module opens one itself, so **`[modules] attach` stays off**. | `libkaihen/include/kaihen.h` |
| An NRO starts only from hbmenu, which replaces the game. **The frontend runs only while the game is closed.** | Use on the console |
| A dumped game played through KaiVesper runs from `contents/<host ID>/` under **the host's program ID**. One host runs different games in turn, so **a program ID does not identify a game**. | KaiVesper's README |
| KaiVesper makes `.stub` files for the unused `subsdk0`–`9` when it replaces `main`. A `.stub` only hides the name from the ExeFS view; the attach module still goes to the lowest free slot, so the module is still added. | KaiVesper `kaihen_lfs.c`; kaiHEN `layeredfs/codefs_view.cpp`, `addCodeFsModule` |
| KaiVesper keeps the host's signed `main.npdm`: **the host's** permissions decide which services the game can use. | KaiVesper's README |
| KaiVesper's IPS32 patches change `FinishStartupLogo` and `MountTemporaryStorage` in `exefs/sdk`, apart from the imports in `main` that DockPerf rewrites. | KaiVesper's README |

## Why a module in the game, not IPS patches

| Approach | For | Against |
|---|---|---|
| IPS32 patches (by build ID) | No code at run time; kaiHEN supports them as they are. | Every game and every version needs disassembly to find where. A patch is static: **it cannot follow the power cable**. A game update breaks it. |
| A module that hooks the SDK's imports | One module for every game that calls `nn::oe`. Switches at run time. No game file changes. | A module running inside games to write and maintain. A game that reads the mode only at start ignores a change while running. |

**Decision:** the module. IPS32 is left for single games the module cannot handle, such as one that
does not ask `nn::oe` for the mode.

## Architecture

```
                  SD card
                  kaihen/config/dockperf.ini   the backend is its only writer
                  kaihen/logs/dockperf.log
                        ▲
                        │ read, write
 dockperf-ui.nro  IPC   │                    ro:dmnt: mailbox
 frontend      ───────▶ dockperf.nso    ─────────────────▶ each game process
 only while no          resident plugin   ◀─────────────────   dockperf-hook
 game runs              clocks, policy,     IPC (register at    hooks nn::oe::*
                        settings, log       launch)
```

| Part | Form | Does |
|---|---|---|
| `dockperf` | kaiHEN plugin NSO publishing IPC with `pluginRuntimeInitializeWithService`. | Reads power, focus, temperature and clocks. Sets the clocks and the reported mode from each game's settings. Owns the settings file and the log. Serves the frontend and the module. |
| `dockperf-hook` | A module in the game (subsdk). It replaces kaiHEN's attach module, and LayeredFS adds it to the Switch 2 games in `kaihen.ini`'s whitelist. Built as attach is: no startup files, entered through `DT_INIT`, no exported symbols. | Does attach's work (the attach, the core sampler and the frame counter for Status Monitor). Before the game's `main`, rewrites import slots so `nn::oe`'s mode queries return what the backend says, and adds the system notifications when the mode changes. |
| `dockperf-ui` | NRO started from hbmenu. | Shows the state, edits the default and each game's exception, installs the module and edits the whitelist, shows the log. Edits the settings file itself when the backend is not running. |
| `common/dockperf/protocol.h` | Shared header | IPC commands, structures, the mailbox layout and version numbers, shared by all three. |

Files on the SD card:

| File | Path |
|---|---|
| Backend | `sdmc:/kaihen/plugins/dockperf/dockperf.nso`, with `toolbox.json` |
| Module | `sdmc:/kaihen/bin/attach/subsdk` (replaces kaiHEN's attach module) |
| Frontend | `sdmc:/switch/dockperf-ui.nro` |
| Settings | `sdmc:/kaihen/config/dockperf.ini` |
| Games seen | `sdmc:/kaihen/config/dockperf-seen.ini` |
| Log | `sdmc:/kaihen/logs/dockperf.log` |

## Part 1: the backend, `dockperf`

### Identifying games

A game is identified by **the build ID of its `main` module**; the program ID only helps.

| Identifier | From | Used for |
|---|---|---|
| Build ID | The backend asks `ldr:dmnt`'s `GetProcessModuleInfo` for the game's modules and takes the first 16 bytes of `main`'s (the module at the lowest address). If that fails, the module reads `main`'s GNU build-id note and sends it in `ModuleRegister`. | Main identifier. Differs for every game and version, works for normal launches and KaiVesper, needs no module. |
| Program ID | `pm:dmnt` | When no build ID is found. Under KaiVesper it names the host, not the game. |

The backend lists each build ID it has seen, with its program ID, launch count and launch order, in
`dockperf-seen.ini`; the frontend lists the games from it. A build ID on another host is the same
game.

The frontend names games, in order:

1. KaiVesper's game folders, by `exefs/main`'s build ID: a game staged for kaiHEN through
   `sdmc:/vesper/kaihen_lfs_<host ID>.cfg` and `sdmc:/kaihen/contents/<host ID>/exefs/main`, others
   under `sdmc:/ns2jb-modloader/contents/*/games/*/`. The name is `vesper.info`'s `title=`, else the
   cfg's `name=`, else the folder's name.
2. Installed games: the system's title for the program ID, except for a KaiVesper host's ID (its
   title is the host's, not the game's).
3. Otherwise the program ID.

### Settings

`sdmc:/kaihen/config/dockperf.ini`. Rates are in Hz; 0 leaves the clock to the system.

```ini
[global]
enabled = 1              ; 0: read the state only; no clocks, no mode override
log = 1
interval_ms = 1000
soc_limit_c = 75         ; at this temperature the clocks go back and the docked override ends
soc_resume_c = 65

[default]                ; every game
mode = docked            ; system | docked | handheld
gpu_hz = 1007250000
mem_hz = 3200000000
cpu_hz = 0
notify = 1               ; 1: add the system notifications on a change while running; 0: apply at launch only

[build.A1B2C3D4E5F60718293A4B5C6D7E8F90]  ; exception: one game, by build ID
notify = 0               ; an exception lists only what differs from [default]

[game.0100ABCD12340000]  ; exception by program ID: for normally installed games
mode = system
```

- `[default]` applies to every game. An exception sets only the keys it lists.
- Precedence: `[build.<build ID>]`, then `[game.<program ID>]`, then `[default]`. The frontend
  writes exceptions by build ID.
- Under KaiVesper, `[game.<program ID>]` applies to **every game that host runs**.
- Without a settings file, `[default]`'s mode is `system`: installed, DockPerf changes nothing
  until it is turned on.
- A game with `mode = system` is left alone: no clock changes, no hooks.
- GPU and memory rates may not exceed the docked rates measured on the console; CPU may not exceed
  what the system reports. A section with a bad value or line is ignored whole, and the log says
  which line.
- `[global] diag = 1` logs every sample (otherwise only events, changes and a heartbeat a minute).

### Policy: when to override, when to raise the clocks

At each sample the backend takes **the game in focus**, its settings (`[default]` plus its
exceptions), and decides two things: whether to raise the clocks, and which mode to report.

| Actual state | `mode = docked` | `mode = handheld` | `mode = system` |
|---|---|---|---|
| Handheld on enough power, temperature normal | Raise to the set rates. Report docked once the clocks read back right. | Report handheld; clocks unchanged. | Leave alone. |
| Handheld on battery | Report the real mode (handheld); give the clocks back. | Report handheld. | Leave alone. |
| Docked | Report the real mode (docked); the system sets the clocks. | Report handheld; the system sets the clocks. | Leave alone. |
| Too hot, or a clock write failed | Report the real mode (handheld); give the clocks back. | Report handheld. | Leave alone. |
| Not in focus (HOME, sleep) | Give the clocks back. The report stays: the game does not read it in the background. | No change. | Leave alone. |

The order of a switch matters:

- **Entering the docked override:** raise the clocks and read them back, then change the report,
  so the game never switches to docked quality while the GPU is still at 561 MHz.
- **Leaving it** (unplugged, too hot): in the same sample, change the report, then give the clocks
  back. On battery a raised GPU clock slows the CPU, so the backend does not wait for the game.
- **Game launch:** many games read the mode only at start, so the module asks the backend while
  it initializes. On power with `docked`, the game is told docked from the start; the clocks are
  raised once the launch boost ends. Slightly lower clocks on the loading screen are acceptable.

### Clocks

The hold: the first hold after a launch waits for the GPU to settle at 561 MHz for 3 s (the end of
the launch boost); later holds, when the game comes back from HOME or sleep or is plugged in again,
start at once. The backend writes the rates again when the system puts them back, releases them
when too hot, and leaves them to the system when docked.

- The CPU is also held only on power. It is not tied to the launch boost's 561 MHz: it is written
  when it reads the system's base rate.
- A failed write or a rate that reads back wrong stops the hold for the rest of the launch and ends
  the docked override.

### IPC commands

The plugin's name is its file name, `dockperf`. Every structure fits in 64 bytes, little endian,
with explicit alignment.

| ID | Command | In | Out | Caller |
|---|---|---|---|---|
| 0 | `GetVersion` | — | Protocol and backend versions | All |
| 1 | `GetStatus` | — | Program and build ID in focus, power, real and reported modes, CPU/GPU/memory rates, SoC temperature, hold state, whether the module registered | Frontend |
| 2 | `GetProfile` | A key (kind and value, below); kind 0 is `[default]` | Profile (below) | Frontend |
| 3 | `SetProfile` | Profile | Result | Frontend |
| 4 | `DeleteProfile` | Key | Result | Frontend |
| 5 | `GetProfileAt` | Index | Key, or NotFound past the end | Frontend |
| 6, 7 | `GetGlobal`, `SetGlobal` | Global settings | Global settings, or result | Frontend |
| 8 | `GetClockRange` | Clock (CPU, GPU, memory) | Minimum, maximum, allowed cap | Frontend |
| 9 | `GetLogInfo` | — | Log size, whether on, lines lost | Frontend |
| 32 | `ModuleRegister` | Module version, mailbox address, `main`'s build ID (fallback; the backend asks `ldr:dmnt` first) | Protocol version, the effective `mode`, initial report, the `[test]` module flags (`hook`, `hook_method`, `spoof_*`, `inject`, `mailbox`) | Module |
| 33 | `ModuleReport` | Hooks found, installed and failed, those written through `kaihenWriteCode`, module count, slots rewritten, last error | — | Module, once at the end of initialization |
| 34 | `ModulePoll` | Process ID | Mailbox command (sequence, report, whether to notify) | Module, with `[test] mailbox = poll`, at most once a second |

The profile (44 bytes):

```c
typedef struct {
    u8  key_kind;    // 0 [default], 1 build ID, 2 program ID
    u8  reserved0[7];
    u8  key[16];     // the build ID's first 16 bytes, or the program ID (first 8 bytes)
    u32 set_mask;    // the keys an exception sets; the others come from [default]
    u8  mode;        // 0 system, 1 docked, 2 handheld
    u8  notify;
    u16 reserved;
    u32 cpu_hz, gpu_hz, mem_hz;  // 0 = the system decides
} DockPerfProfile;
```

`SetProfile` validates first and only then writes the file (a temporary file renamed over it, so
power loss never leaves half a file). A running game picks up the change at the next sample.

## Part 2: the module, `dockperf-hook`

### Install

One file on the SD card for every game: it **replaces kaiHEN's attach module**,
`sdmc:/kaihen/bin/attach/subsdk`, and `kaihen.ini`'s **whitelist** names the games that load it:
`[modules] attach = 0`, and a `[game.<program ID>]` section with `attach = 1` for each game.
LayeredFS adds the module only to whitelisted 64-bit games whose program ID starts with `04`.

```ini
[modules]
attach = 0                  ; no game loads the module unless listed

[game.<program ID, 16 hex digits>]
attach = 1                  ; a game DockPerf handles
```

**Never whitelist the game that starts Kaihen** (Civilization VII, for CivSwitchFS). In a test on
2026-12-03, global `attach = 1` with the DockPerf module crashed Civilization when CivSwitchFS
started Kaihen; kaiHEN's module with `attach = 0` worked. Turning attach on globally also loads a
module into every game (Switch 1 games too since 1.0.0), spreading the risk to all of them, so DockPerf always uses the whitelist.
**kaiHEN 94ad64a5 turned `[modules] attach` on by default** (`hen/source/config.hpp`,
`modules_attach = true`), so the line must be written: the frontend's Module page shows it in red
while it is on or unset, and A writes `attach = 0`.

| Topic | Detail |
|---|---|
| Why it can replace attach | kaiHEN's attach module opens `ldr:ro` and sends `kaihenAttachProcess`, so RO holds the game's process handle. DockPerf's module does that first, whether or not the backend answers, so cheat engines and other plugins that need attach keep working. Its MOD0 has the fields the SDK's own modules have, as attach's since 1.0.0. |
| Core load and frame rate | At 94ad64a5 attach also had a core sampler and a frame counter, whose blocks Status Monitor finds at the start of the module's read-write data (core load at 0, frame rate at 0x100, by magic). kaiHEN 1.0.0 removed both: a plugin now runs on all cores and reads the idle ticks itself, and the frame rate is left to a plugin's own game module (Lite Salt). DockPerf's module keeps its copies from 94ad64a5 (`source/sampler.c`, `source/fps.c`) for the older Status Monitor; `hook.ld` puts `kaihenBlocks` first in `.data`, before the mailbox. |
| Installing | The frontend keeps kaiHEN's `subsdk` as `subsdk.kaihen` and writes the DockPerf module as `subsdk`. It adds the chosen games to the whitelist (global `attach` stays 0). HEN reads `kaihen.ini` when it starts or reloads. HEN keeps up to 64 game sections. |
| Removing | The frontend puts `subsdk.kaihen` back. An install made under 94ad64a5 kept no backup, since that kaiHEN had its own builds beside `subsdk`: then `subsdk_fps` is copied back. When `subsdk` is kaiHEN's already, nothing changes. |
| After a kaiHEN update | kaiHEN's release (and the KaiVesper build of kaiHEN that KaiVesper-Prep makes) overwrites `bin/attach/subsdk`. The frontend tells its builds from kaiHEN's module by the plugin's name, `dockperf`, which stands uncompressed in every DockPerf module (`hook/Makefile` checks it), and offers to install again. That install replaces an older `subsdk.kaihen`, so Restore always gives the module of the kaiHEN that is installed, never one left from an earlier kaiHEN. |
| An alternative since 1.0.0 | `henAddGameModules` lets a running plugin add the modules of its own folder to games, after kaiHEN's, without replacing `subsdk`. Not used yet. |
| The whitelist's grain | Program IDs. A game run by KaiVesper has its host's ID, so whitelisting a host loads the module in every game it runs; a game there that should be left alone takes `[build.<build ID>] mode = system`: the module loads but installs no hooks. A game off the whitelist loads no module, so plugins that need attach do not work in it either. |

Fallback: if replacing attach does not work on a console, the frontend copies the same file to
each game's `contents/<program ID>/exefs/subsdk9`. KaiVesper moves `contents/<host ID>/` whole
when it switches games, so a KaiVesper game takes it in its own folder's `exefs/`.

Only kaiHEN's own LayeredFS (20261201.1 and later) is supported. KaiVesper's older FS switching
(`fs_installer.c`) is a different mechanism, not known to add the attach module.

### Initialization, before the game's `main`

1. Open `ldr:ro` through the SDK's weak imports `nn::sm::Initialize`, `GetServiceHandle` and
   `Finalize`, and send `kaihenAttachProcess`, as kaiHEN's attach module does. Without those
   imports, return: the game runs as usual.
2. Get a HEN session with `kaihenOpenHomebrewSession`, and the backend with
   `henOpenPlugin("dockperf")`. Without the backend, return without hooks.
3. Call `ModuleRegister` for the game's settings. The backend reads the build ID through
   `ldr:dmnt`; the module also sends what it read from `main`'s GNU build-id note. With
   `mode = system`, stop here: the module only attaches.
4. Walk the game's loaded modules (each executable region found with `svcQueryMemory` from the
   module's own address, through its MOD0), look up the functions below in each module's
   `DT_JMPREL`, and point the jump slots at the module's functions, keeping the old values to call
   the originals.
5. Write the initial mode to the mailbox and report the hooks (`ModuleReport`). From then on the
   backend writes the mailbox.

Rewriting jump slots (data) instead of code is the least risky. With `hook_method = auto`, a slot
on a writable page is written directly; on a read-only (RELRO) page, through `kaihenWriteCode`,
which can write its own process's read-only memory. `ModuleReport` says which way each hook went.

The module bounds every read of a module's symbol tables by the memory region and `DT_STRSZ`, and
treats MOD0's offsets as signed.

### Hooks

| SDK function | Does |
|---|---|
| `nn::oe::GetOperationMode()` | Returns the mailbox's value (0 handheld, 1 docked) when it sets one, else calls the original. |
| `nn::oe::GetPerformanceMode()` | The same (0 Normal, 1 Boost). Stellar Blade chooses its quality from this. |
| `nn::oe::TryPopNotificationMessage(u32*)` | When the mailbox's sequence is newer than the last delivered, returns 30 and then 31 first, then calls the original. |
| `nn::oe::PopNotificationMessage()` | The same. It blocks, so the messages go in only at the game's next call; see Risks. |
| `nn::apm::GetPerformanceMode()` | If the game imports it: as `nn::oe`'s. |
| `nn::oe::SetOperationModeChangedNotificationEnabled(bool)`, `SetPerformanceModeChangedNotificationEnabled(bool)` | Records the game's choice and calls the original. Notifications the game turned off are not added. |

`GetDefaultDisplayResolution` and `GetCurrentGraphicsScale` are not hooked: their signatures are not
confirmed, and a wrong guess crashes the game.

Only **imported** slots change: a symbol the module itself defines (the SDK's own references)
stays. The originals are called through the module's own weak imports, not the rewritten slot, so
rtld's lazy binding does not matter.

A hook only reads the mailbox: no IPC, no allocation, no locks. Games may call these every frame.

### Mailbox

A fixed structure in the module's `.data`. The backend writes it with
`kaihenWriteApplicationMemory`, not over IPC, so a change reaches the game within one sample.

```c
typedef struct {
    u32 seq;          // incremented on every change
    u8 report_op;     // 0xFF = the real value, 0 handheld, 1 docked
    u8 report_perf;   // 0xFF = the real value, 0 Normal, 1 Boost
    u8 notify;        // add 30 and 31 when seq changes
    u8 reserved;
} DockPerfMailboxCommand;   // 8 bytes, at offset 8 of the mailbox

typedef struct {
    u32 magic;        // 'DKPF'
    u16 version, size;
    DockPerfMailboxCommand command;   // written by the backend
    // written by the module, read and logged by the backend
    u32 calls[7];                     // calls per hook
    s32 real_op, real_perf;           // the system's last real values, -1 = not called yet
    u32 delivered_seq;                // the sequence whose notifications were added
    u32 injected;                     // messages added
    u32 op_notify, perf_notify;       // the game's last notification switches, 0xFF = never set
} DockPerfMailbox;
```

The command is 8 bytes, aligned to 8: the backend writes it whole and the module reads it in one
64-bit load, so it never sees half a write. The register reply carries the first command and
sequence, so the module reports the right mode from the start.

## Part 3: the frontend, `dockperf-ui`

### Technology

libnx's text console (`consoleInit`) with a menu driven by the buttons: the fewest dependencies,
and supported by ounce-devkit. The console font has only ASCII, so the interface is in English and
game names keep only their ASCII characters. Chinese and other scripts need a framebuffer
interface with a font renderer (for example the system's shared fonts through `pl`, if Switch 2
homebrew can use them), planned for later.

### Pages

| Page | Content |
|---|---|
| Status | Backend version, power, focus, clock rates, temperature, the hold, the module. |
| Default settings | `[default]`'s mode, clocks and `notify`. Most people only need this page. |
| Games | The games seen (`dockperf-seen.ini`), newest first, named as in "Identifying games". |
| A game | Each key either "default" or its own value: mode (system / docked / handheld), CPU/GPU/memory rate, `notify`; and whether the game is on the whitelist. Clocks offer only rates read on the console (CPU 1523.2 and 1702.4 MHz, GPU 1007.25 MHz, memory 3200 MHz) or `system`, so the hold's read-back check finds the rate it wrote. |
| Module and whitelist | Whether `bin/attach/subsdk` is this build's module (by build ID), install, restore kaiHEN's; the whitelist, toggled per game, from the games listed, seen, installed and KaiVesper's hosts. No global switch: global attach on is shown as a warning only. |
| Plugins | kaiHEN's plugin folders in start order with each one's state (`henGetPluginProcess`) and `plugin-status.txt` line; start, stop, restart, force stop (`henRunPluginAction`, followed with `henGetPluginActionStatus`); `flags/manual.flag`; HEN reload (`henReloadFromApplication`). Acting on DockPerf itself closes the frontend's backend session first and opens it again after. After a HEN reload every session of the app is gone, so it only asks to be closed from HOME. |
| Log | The end of the log. |

The frontend changes settings only through IPC; the backend is the settings file's only writer.
Without the backend, the frontend edits `dockperf.ini` itself. If the backend speaks another
protocol version, the frontend only reads.

## Verified on the console

The first console test checked these (S1–S6) with `[test] hook = log`; each had its fallback
built in and chosen by a setting.

| # | Check | Fallback |
|---|---|---|
| S1 | The module replacing `bin/attach/subsdk` is added to the game and initializes, both for a game run by KaiVesper and a normally started one. | Each game's `exefs/subsdk9`; else LayeredFS or IPS32. |
| S2 | The module opens `ldr:ro`, gets a HEN session and reaches the backend with `henOpenPlugin`. Under KaiVesper the permissions are the host's `main.npdm`'s, so the real host is tested. | The backend finds the mailbox by its magic in game memory, without IPC registration (a module change only). |
| S3 | `main`'s jump slots are writable and rtld's lazy binding does not overwrite them. | `hook_method = code`. |
| S4 | The backend reads and writes the mailbox through `ro:dmnt`. | `mailbox = poll`. |
| S5 | `main`'s build ID from `ldr:dmnt` matches the header of the dump's `exefs/main` (offset 0x40), on any host. | `identify = module`. |
| S6 | The real `GetOperationMode` and `GetPerformanceMode` values handheld, on power and docked, and calls per hook. | Data only. |

With Stellar Blade through KaiVesper, the original game files (no quality mod) give the console
quality profile when played handheld on power, switch to handheld quality on unplugging and back
on plugging in. The hold has run 19 minutes at up to 49.6 °C; longer play is still to be tested.
See [TESTING.md](TESTING.md) for the test steps.

## Later (each needs its own test)

- **Hotkeys in game:** the module hooks `nn::hid::GetNpadState` and tells the backend to switch
  mode on a button combination. The only way to change settings while a game runs, as an NRO cannot
  run beside it.
- **Frame rate:** the module hooks `nn::vi::GetLatestFrameNumber` or `ListFrameHistory` and
  reports the frame rate for the log, which DockPerf cannot measure today.
- **Compatibility list:** a PC tool that reads a game's imports and lists the mode functions it
  uses, to predict whether the module works for it.
- **Power debounce:** wait for the power state to settle (about 2 s) before switching, against a
  loose cable.
- **Frontend:** a global settings page, and a framebuffer interface for non-ASCII text.

## Risks

| Risk | Effect | Answer |
|---|---|---|
| A game changes its controls or interface when docked (refuses attached Joy-Con, turns touch off). | Cannot be played with the override. | Test per game; `mode = system` restores it. |
| A game blocks in `PopNotificationMessage` or waits on the notification event instead of polling. | A change while running does not apply at once. | `notify = 0` for that game: it applies at launch only. |
| A game reads the mode only at start. | Docked quality after unplugging, with the clocks already down. | Play such games on power, or accept a lower frame rate unplugged. |
| `GetCurrentGraphicsScale` is a new Switch 2 API of unknown meaning. | Some games may pick their resolution from it. | Not hooked. If a game's quality does not change with the override, disassemble its use. |
| An error in the module crashes the game. | Only whitelisted games. The game that starts Kaihen crashes with the module (seen with Civilization for CivSwitchFS). | The whitelist with global `attach = 0`, never listing the game that starts Kaihen. The module only rewrites jump slots, and its hooks do no IPC; without the backend or HEN, or with `system`, it installs no hooks. Take one game off the whitelist, or put kaiHEN's module back for all. |
| Updating kaiHEN, or rebuilding KaiVesper's kaiHEN, overwrites `bin/attach/subsdk`. | No more quality override; the clocks still change. | The frontend compares build IDs and offers to install again. |
| `docked` as the default for every game. | Some games misbehave docked. | The first default is `system`; once turned on, exceptions turn off games with problems. |
| A KaiVesper host without `ldr:ro` permission. | The module cannot reach the backend: no quality override, the clocks still change. | Tested with the real host; use a host with full permissions (KaiVesper's Hosts page shows them). |
| Frontend and backend on different protocol versions. | Wrong settings. | `GetVersion` and the mailbox carry versions; on a mismatch the frontend only reads. |
| Docked clocks held for a long time in handheld play. | Heat, power. | The temperature limit; 19 minutes measured at up to 49.6 °C. Longer play not tested yet. |
