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
| The backend, `kaihen/plugins/dockperf/dockperf.nso` | Loaded when Kaihen starts; kaiHEN also restarts it on request (`henRunPluginAction`, the frontend's Plugins page) and on a HEN reload | No: restart it on the Plugins page |
| `kaihen/plugins/dockperf/exceptions.txt` | Read at every game launch | No |
| `kaihen/config/kaihen.ini` | Read when HEN starts, and at a HEN reload | No: reload HEN on the Plugins page |
| The in-game module, `kaihen/plugins/dockperf/core.nso` | Read from the SD card at every game launch | No: start the game again |
| Mods in `kaihen/contents/`, `exefs_patches/` | Read at every game launch | No |
| `dockperf.ini` | Read again by the backend at every sample | No. Editing it by hand means closing the game first, so in practice it applies at the next launch |
| The frontend, `dockperf-ui.nro` | Started from hbmenu each time | No |

Sources: kaiHEN's `layeredfs/codefs_mount.cpp` (checks `AttachModulePath` at every game mount),
`layeredfs/README.md`, the settings section of `hen/README.md`, and `libkaihen/PLUGINS.md`
("Starting, stopping and restarting").

### The rules that follow

1. **Restart rather than reboot.** The backend can be replaced and restarted on the Plugins page, so a
   problem found in testing is fixed in the code, not worked around with a setting.
2. **What can live in the module, does.** Replacing the module only needs the game started
   again. The backend still tells the module how to behave in its `ModuleRegister` reply.
3. **No test switches in a release.** Versions before 0.5.0 had a `[test]` section in `dockperf.ini`
   that chose between alternatives; the first console tests needed none of them.
4. **Changes to the games apply without a reboot.** Which games load the module is in a file kaiHEN
   reads at every launch, not in `kaihen.ini`.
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
| `dockperf-hook` | A module in the game (subsdk), `core.nso` in the plugin's folder. While the backend runs, LayeredFS adds it to games after kaiHEN's attach module, except those in `exceptions.txt`. Built as attach is: no startup files, entered through `DT_INIT`, no exported symbols. | Before the game's `main`, rewrites import slots so `nn::oe`'s mode queries return what the backend says, and adds the system notifications when the mode changes. |
| `dockperf-ui` | NRO started from hbmenu. | Shows the state, edits the default and each game's exception, shows and edits which games load the module, shows the log. Edits the settings file itself when the backend is not running. |
| `dockperf.ovl` | Ultrahand overlay (libultrahand), loaded by nx-ovlloader over a game. | Shows the mode the game gets and why, the hold and the clocks; switches the game's mode and `enabled`; starts the backend. |
| `common/dockperf/protocol.h` | Shared header | IPC commands, structures, the mailbox layout and version numbers, shared by all. |
| `common/dockperf/mode.h` | Shared header | The game's mode and the reason, worked out from `GetStatus`. |

Files on the SD card:

| File | Path |
|---|---|
| Backend | `sdmc:/kaihen/plugins/dockperf/dockperf.nso`, with `toolbox.json` |
| Module | `sdmc:/kaihen/plugins/dockperf/core.nso` |
| Games it stays out of | `sdmc:/kaihen/plugins/dockperf/exceptions.txt` |
| Frontend | `sdmc:/switch/dockperf-ui.nro` |
| Overlay | `sdmc:/switch/.overlays/dockperf.ovl` |
| Settings | `sdmc:/kaihen/config/dockperf.ini` |
| Games seen | `sdmc:/kaihen/config/dockperf-seen.ini` |
| Log | `sdmc:/kaihen/logs/dockperf.log` |

## Part 1: the backend, `dockperf`

### Identifying games

A game is identified by **the build ID of its `main` module**; the program ID only helps.

| Identifier | From | Used for |
|---|---|---|
| Build ID | The backend asks `ldr:dmnt`'s `GetProcessModuleInfo` for the game's modules and takes the first 16 bytes of `main`'s (the module at the lowest address). If that fails, the module reads `main`'s GNU build-id note and sends it in `ModuleRegister`. | Main identifier. Differs for every game and version, works for normal launches and KaiVesper, needs no module. |
| Program ID | HEN, which tells every plugin what runs (`pluginRunningApplication`) | When no build ID is found. Under KaiVesper it names the host, not the game. |

The process ID comes from HEN's launch status (`henGetApplicationLaunchStatus`), else from the module's
registration. The backend keeps no `pm:dmnt` session: before 0.6.0 it did, and Ultrahand's overlay, which
needs one, then found neither the game nor HOME and showed black behind its menu. `pm:dmnt` is asked only
when HEN knows a program but not its process (it started before HEN did), a few times at most, and the
session is closed at once.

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
| 1 | `GetStatus` | — | Program and build ID in focus, power, real and reported modes, CPU/GPU/memory rates, SoC temperature, hold state, whether the module registered and hooks the mode queries, what it tells the game now, whether kaiHEN took the module folder | Frontend, overlay |
| 2 | `GetProfile` | A key (kind and value, below); kind 0 is `[default]` | Profile (below) | Frontend |
| 3 | `SetProfile` | Profile | Result | Frontend |
| 4 | `DeleteProfile` | Key | Result | Frontend |
| 5 | `GetProfileAt` | Index | Key, or NotFound past the end | Frontend |
| 6, 7 | `GetGlobal`, `SetGlobal` | Global settings | Global settings, or result | Frontend |
| 8 | `GetClockRange` | Clock (CPU, GPU, memory) | Minimum, maximum, allowed cap | Frontend |
| 9 | `GetLogInfo` | — | Log size, whether on, lines lost | Frontend |
| 32 | `ModuleRegister` | Module version, mailbox address, `main`'s build ID (fallback; the backend asks `ldr:dmnt` first) | Protocol version, the effective `mode`, initial report | Module |
| 33 | `ModuleReport` | Hooks found, installed and failed, those written through `kaihenWriteCode`, module count, slots rewritten, last error | — | Module, once at the end of initialization |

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

One file on the SD card for every game, `core.nso` in the plugin's own folder. The backend opens a HEN
session and gives kaiHEN that folder (`henAddGameModules`, new in kaiHEN 1.0.0). While the session is
open, LayeredFS adds `core.nso` to every game that gets kaiHEN's own attach module, in the subsdk slot
after it. That is every 64-bit game of both consoles, unless `kaihen.ini` turns `attach` off.

`exceptions.txt` in the same folder names the games it stays out of, one `X<program ID>` to a line.
kaiHEN reads it at every launch.

**The game that starts Kaihen must be in it** (Civilization VII, for CivSwitchFS). On 2026-12-03 the
module of DockPerf 0.2, then in the place of kaiHEN's, crashed Civilization when CivSwitchFS started
Kaihen. On 2026-12-31 Kaihen started from it with kaiHEN 1.0.0's own attach module in the game,
`attach` at its default and DockPerf's module kept out by this line. So before it gives kaiHEN the
folder, the backend checks for the line and adds it when it is missing; when it cannot, it does not give
kaiHEN the folder, and tries again at the next sample.

Until 0.4.0 `kaihen.ini` was a whitelist (`[modules] attach = 0`, `attach = 1` per game), because the
module stood in the place of kaiHEN's and had no other way to stay out of a game. Such a file still
works, and limits the module to its games. DockPerf shows what it says and does not change it.

| Topic | Detail |
|---|---|
| kaiHEN's attach module | Stays in place, and does its own work for cheat engines and other plugins. DockPerf's module binds an `ldr:ro` session of its own as well: it needs one for the HEN session and for `kaihenWriteCode`. |
| Core load and frame rate | Not DockPerf's. Before 0.5.0 the module kept the core sampler and frame counter of kaiHEN 94ad64a5's attach for older versions of Status Monitor. With kaiHEN 1.0.0 a plugin reads the idle ticks itself, and the frame rate comes from a plugin's own game module (Lite Salt). |
| Installing | Copying the plugin's folder. The backend adds it at its first sample and tries again at each later one until kaiHEN takes it (just after a restart HEN may still hold the last run's). |
| Removing | Stopping the plugin is enough: its session closes, and games started from then on do not get the module. |
| After a kaiHEN update | Nothing to do: `bin/attach/subsdk` is kaiHEN's. |
| Updating from 0.4.0 or earlier | Those put their module in the place of `bin/attach/subsdk` and kept kaiHEN's as `subsdk.kaihen`. The frontend knows such a module by the plugin's name, `dockperf`, which stands uncompressed in it, and Restore puts kaiHEN's back. **Left in place, it would load beside `core.nso`, and each would hook the other's imports**, so that a game could go on reading docked after unplugging. The backend therefore refuses its registration (protocol 1): it only attaches the game. |
| The list's grain | Program IDs. A game run by KaiVesper has its host's ID, so a line for a host stands for every game it runs. In a game whose mode is `system` the module loads but installs no hooks. |

A game has ten subsdk slots for its own modules, its mod's, kaiHEN's and the plugins'. Stellar Blade
has three of its own.

Only kaiHEN's own LayeredFS (1.0.0 and later) is supported. KaiVesper's older FS switching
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

Rewriting jump slots (data) instead of code is the least risky. A slot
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
| A game | Each key either "default" or its own value: mode (system / docked / handheld), CPU/GPU/memory rate, `notify`; and whether the module loads. Clocks offer only rates read on the console (CPU 1523.2 and 1702.4 MHz, GPU 1007.25 MHz, memory 3200 MHz) or `system`, so the hold's read-back check finds the rate it wrote. |
| Module | Whether `core.nso` is there and kaiHEN adds it to games; whether `bin/attach/subsdk` is kaiHEN's, and Restore for one an older DockPerf replaced; `kaihen.ini`'s `attach`, read only; the games seen, named in either file, installed, and KaiVesper's hosts, each with whether the module loads and why not, toggled in `exceptions.txt`. The game that starts Kaihen cannot be toggled. |
| Plugins | kaiHEN's plugin folders in start order with each one's state (`henGetPluginProcess`) and `plugin-status.txt` line; start, stop, restart, force stop (`henRunPluginAction`, followed with `henGetPluginActionStatus`); `flags/manual.flag`; HEN reload (`henReloadFromApplication`). Acting on DockPerf itself closes the frontend's backend session first and opens it again after. After a HEN reload every session of the app is gone, so it only asks to be closed from HOME. |
| Log | The end of the log. |

The frontend changes settings only through IPC; the backend is the settings file's only writer.
Without the backend, the frontend edits `dockperf.ini` itself. If the backend speaks another
protocol version, the frontend only reads.

## Part 4: the overlay, `dockperf.ovl`

An NRO cannot run beside a game; an overlay can. It reaches the backend as the frontend does, through the
`ldr:ro` session nx-ovlloader gives it, reads `GetStatus` twice a second, and closes its session on exit, as
the process is the loader's and goes on.

`report_op` is what the backend wants the game to be told, not what the game is told: the module may not be
loaded, a game that started as `system` has no hooks, and a write to the mailbox can fail. So the status also
has `game_op`, the module's reply at registration or the last command written to its mailbox, and passthrough
when it hooks no mode query. With passthrough the game reads the console's own mode. `mode.h` turns this into the
mode and, when that is not the profile's, the first reason that applies: disabled, no module, restart needed, no
mode query in the game, too hot, hold failed, not plugged in, on its way.

These came with backend version 4 in fields that were reserved, so the protocol stays 2 and an older `core.nso`
still works. The overlay asks for backend 4 or later.

## Verified on the console

The first console test checked these (S1–S6) in log-only mode, with a module
in place of `bin/attach/subsdk`; each had its fallback built in. None was needed, and 0.5.0 removed them.

| # | Check | Fallback |
|---|---|---|
| S1 | The module is added to the game and initializes, both for a game run by KaiVesper and a normally started one. | Each game's `exefs/subsdk9`; else LayeredFS or IPS32. |
| S2 | The module opens `ldr:ro`, gets a HEN session and reaches the backend with `henOpenPlugin`. Under KaiVesper the permissions are the host's `main.npdm`'s, so the real host is tested. | The backend finds the mailbox by its magic in game memory, without IPC registration (a module change only). |
| S3 | `main`'s jump slots are writable and rtld's lazy binding does not overwrite them. | Every slot through `kaihenWriteCode`, still used for read-only pages. |
| S4 | The backend reads and writes the mailbox through `ro:dmnt`. | The module asks over IPC. |
| S5 | `main`'s build ID from `ldr:dmnt` matches the header of the dump's `exefs/main` (offset 0x40), on any host. | The module's build ID, still used when `ldr:dmnt` fails. |
| S6 | The real `GetOperationMode` and `GetPerformanceMode` values handheld, on power and docked, and calls per hook. | Data only. |

With Stellar Blade through KaiVesper, the original game files (no quality mod) give the console
quality profile when played handheld on power, switch to handheld quality on unplugging and back
on plugging in. The hold has run 19 minutes at up to 49.6 °C; longer play is still to be tested.
See [TESTING.md](TESTING.md) for the test steps.

## Later (each needs its own test)

- **Hotkeys in game:** the module hooks `nn::hid::GetNpadState` and tells the backend to switch
  mode on a button combination, without opening the overlay.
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
| An error in the module crashes the game. | The game that starts Kaihen crashed with it once (Civilization for CivSwitchFS). | `exceptions.txt` always keeps it out of that game. The module only rewrites jump slots, and its hooks do no IPC; without the backend or HEN, or with `system`, it installs no hooks. Keep it out of one game on the Module page, or stop the plugin for all. |
| `docked` as the default for every game. | Some games misbehave docked. | The first default is `system`; once turned on, exceptions turn off games with problems. |
| A KaiVesper host without `ldr:ro` permission. | The module cannot reach the backend: no quality override, the clocks still change. | Tested with the real host; use a host with full permissions (KaiVesper's Hosts page shows them). |
| Frontend and backend on different protocol versions. | Wrong settings. | `GetVersion` and the mailbox carry versions; on a mismatch the frontend only reads. |
| Docked clocks held for a long time in handheld play. | Heat, power. | The temperature limit; 19 minutes measured at up to 49.6 °C. Longer play not tested yet. |
