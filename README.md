# kaiDockPerf

A [kaiHEN](https://github.com/ouncebrew/kaihen) plugin that gives Switch 2 games docked performance
and quality in handheld play while the console is plugged in: it holds the docked clocks and tells
the game it is docked. Unplug, and the game is told handheld again and the clocks go back.

**Unofficial.** Not part of kaiHEN or made by its authors, and not affiliated with or endorsed by
the console's maker or any game's publisher.

## Disclaimer

**Read this before installing. You use kaiDockPerf entirely at your own risk.**

kaiDockPerf runs inside kaiHEN, an unofficial homebrew environment for the Switch 2, as a kaiHEN
plugin and as a module loaded into games. Neither is supported by the console's maker, and kaiHEN
itself is still unstable.

- **Crashes.** kaiHEN, the plugin or the module can crash a game, kaiHEN or the console. A game
  that crashes may lose unsaved progress, and a crash while it writes a save can corrupt it. Back
  up your saves.
- **Bricking.** kaiDockPerf writes only files on the SD card and clock rates the console itself
  uses when docked, so it is not expected to damage the system. But it depends on kaiHEN, whose
  risks it cannot remove: a mistake in kaiHEN's setup, or in `kaihen.ini` (for example loading the
  module into the game that starts Kaihen), can leave the console unable to start Kaihen or a game,
  and running unofficial software always carries some risk of a console that no longer works.
- **Heat and hardware.** It holds docked clocks while the console is handheld, which makes it
  hotter than handheld play normally is. The backend gives the clocks back above `soc_limit_c`
  (75 °C by default), but long play has not been tested. Play plugged in, keep the vents clear, and
  stop if the console gets hot.
- **Online use and bans.** Using homebrew or modified games online may break the console maker's terms and
  lead to a ban of the console or account. kaiDockPerf does nothing to prevent that.
- **Experimental.** Tested on one console, with one game (Stellar Blade through KaiVesper).

The software is provided "as is", without warranty of any kind (see [LICENSE](LICENSE)). The
authors are not liable for any damage to your console, games, saves or account. If you are not
prepared to accept these risks, do not install it.

| Part | Built file | Installed as |
|---|---|---|
| Backend plugin | `backend/build/dockperf.nso` | `sdmc:/kaihen/plugins/dockperf/dockperf.nso` (with `toolbox.json`) |
| In-game module | `hook/build/subsdk` | `sdmc:/kaihen/bin/attach/subsdk` (replaces kaiHEN's attach module; the frontend installs it) |
| Frontend | `ui/build/dockperf-ui.nro` | `sdmc:/switch/dockperf-ui.nro` |

The module does the attach module's work first: it gives RO the game's process handle, so cheat
engines and other plugins that use `ro:dmnt` keep working. It also still publishes the game's core
load and frame rate as kaiHEN's module did before 1.0.0, for the versions of Status Monitor that read
them there. (With kaiHEN 1.0.0, a current Status Monitor gets the frame rate from the Lite Salt
plugin instead.)

LayeredFS adds the module only to the games that `kaihen.ini` lets attach. DockPerf needs
`[modules] attach = 0` and lists each game it handles in its own `[game.<program ID>]` section.
**Since kaiHEN 94ad64a5, `[modules] attach` is on when `kaihen.ini` does not set it**, so without
that line every game loads the module, Switch 1 games too since kaiHEN 1.0.0. Never let the game that starts Kaihen load it
(Civilization VII for CivSwitchFS): with the module in it, Civilization crashed when Kaihen
started.

The design is in [docs/DESIGN.md](docs/DESIGN.md) ([繁體中文](docs/DESIGN.zh-TW.md)); the on-console test steps are in
[docs/TESTING.md](docs/TESTING.md).

## Requirements

kaiDockPerf is not standalone: it adds to a working kaiHEN setup. Before installing it you need:

- **kaiHEN 1.0.0 or later** on the SD card (`sdmc:/kaihen/`), set up as kaiHEN's own instructions
  say. This version of DockPerf was tested on the console with it.
- **A way to start Kaihen**, such as CivSwitchFS, that you have already run successfully.
- **hbmenu** once Kaihen runs, to open the frontend.
- **A Switch 2 game** to use it with: DockPerf handles only games whose program ID starts with `04`.
  Games run through KaiVesper work too (see Install).

If you cannot yet start Kaihen and reach hbmenu, set that up first: this project does not cover it.

## Build

Needs Docker and the `ounce-devkit` image, built from
[ouncebrew/ounce-devkit](https://github.com/ouncebrew/ounce-devkit) and tagged
`ounce-devkit:latest`. The kaiHEN headers, and the attach module's frame counter (`fps.c`), come
from the `third_party/kaihen` submodule, pinned to kaiHEN 1.0.0. The backend links the devkit's
`libkaihen_plugin`, which must be the same version as those headers, so the parts are built in
`ounce-devkit:dockperf`: `ounce-devkit:latest` with the submodule's libkaihen installed, which
`tools/devkit-image.sh` builds.

Built with ounce-devkit at commit `707bcc9`, its image built on 2026-11-28. The image's
`install.sh` fetches the newest libounce and ouncevk packages when the image is built, so a newer
image may get newer libraries; if the build fails, that is the first thing to check.

```sh
git clone --recursive https://github.com/skyerday/kaiDockPerf.git   # or: git submodule update --init
cd kaiDockPerf
sh tools/devkit-image.sh    # ounce-devkit:latest + the submodule's libkaihen = ounce-devkit:dockperf
for d in backend hook ui; do    # ui carries hook/build/subsdk: build hook first
  docker run --rm --user $(id -u):$(id -g) -v "$PWD":/work -w /work ounce-devkit:dockperf \
    make -C $d DEVKITPRO=/opt/devkitpro
done
sh tests/run.sh    # host checks (needs a host C compiler): backend logic, frontend file handling
```

`sh tools/release.sh [version]` does the same from a clean build and packs
`dist/kaiDockPerf-<version>.zip`, laid out as the SD card is. Pushing a tag `v*` has GitHub
Actions (`.github/workflows/release.yml`) build the devkit image at commit `707bcc9`, add the
submodule's libkaihen, run it and publish the zip as a release.

## Install

Needs the kaiHEN setup in [Requirements](#requirements).

1. Copy the contents of the release zip's `sd/` folder to the root of the SD card. That puts
   the `dockperf/` folder in `sdmc:/kaihen/plugins/` and `dockperf-ui.nro` in `sdmc:/switch/`.
2. Reboot and run Kaihen, for the backend to start.
3. Set DockPerf up with the frontend, as the next section says.

### Updating from DockPerf 0.2.1

0.2.1 was made for kaiHEN 20261201.1. This version needs kaiHEN 1.0.0, so update both, in this order.
Your settings (`dockperf.ini`), the list of games seen and the whitelist in `kaihen.ini` are kept.

1. **Back up** `sdmc:/kaihen/` (its `contents/` folder can be left out) and `sdmc:/switch/`.
2. **Set `[modules] attach = 0` in `sdmc:/kaihen/config/kaihen.ini`, before the first boot of the new
   kaiHEN.** kaiHEN's default was off and is now on: without that line every game, the one that starts
   Kaihen too, loads the module. Keep your `[game.<program ID>]` sections.
3. Install kaiHEN 1.0.0 over the old one, as its own instructions say. If you start Kaihen with
   CivSwitchFS, `bootstrap.bin` also goes to `sdmc:/kaihen/bin/bootstrap.bin`.
4. Delete the old plugin, `sdmc:/kaihen/plugins/dockperf.nso`. The plugin now has a folder of its own,
   and at boot kaiHEN would move the old file into it, over the new one.
5. Copy the contents of the release zip's `sd/` folder to the root of the SD card.
6. Reboot fully and start Kaihen.
7. Open DockPerf and, in **Module and whitelist**, choose **Install** again: installing kaiHEN put its
   own module back. The page then says `this DockPerf build` and `kept as subsdk.kaihen`, and
   `[modules] attach = 0` is not red.

New since 0.2.1: the **Plugins** page, which restarts plugins and reloads HEN, so a `kaihen.ini`
change or a new plugin no longer needs a reboot.

### Updating from a build for kaiHEN 94ad64a5

The same steps, without step 4. `subsdk_fps` and `subsdk_cpu` in `sdmc:/kaihen/bin/attach/` are no
longer used: delete them once kaiHEN 1.0.0 is installed.

## Set up with the frontend

`dockperf-ui.nro`, started from hbmenu while no game runs, is the way to set DockPerf up: it
installs the in-game module, edits the whitelist in `kaihen.ini` and each game's settings. Use it rather than editing the files by hand.

### First use

1. Start the game once, so DockPerf sees it, then close it.
2. Open DockPerf from hbmenu. **Module and whitelist:** choose Install (kaiHEN's own
   module is kept beside it as `subsdk.kaihen`) and check that the page shows `[modules] attach = 0`; if it
   is red, select it and press A. Then tick the game with A. **Never tick the game that starts
   Kaihen.**
3. **Games:** open the game, set Mode to `docked` and choose Save. Its Module row shows
   `load (kaihen.ini)`: the same whitelist as step 2, so ticking the game in either place is
   enough. To set every game at once, use **Default settings** instead.
4. Reload HEN on the **Plugins** page (then close the software from HOME), or reboot and run
   Kaihen, for `kaihen.ini` to apply.
5. Start the game plugged in: it runs as docked. Unplug, and it goes back to handheld; plug in
   again, and it is docked again. **Status** and **Log** show whether the clocks are held.

### Controls

Also shown at the bottom of each page.

| Button | Does |
|---|---|
| Up / Down | Move between rows; scroll on the Module and Log pages. |
| A | Open a page or game; on a settings row, the next value; on Save or Remove, do it; on the whitelist, tick or untick a game; on Plugins, start or restart the plugin, or (pressed twice) reload HEN. |
| Left / Right | On a settings row, the previous or next value; on Log, shift the text sideways. |
| B | Back. In a settings page, changes not saved are dropped. |
| X | On Log, read the log again; on Plugins, stop the plugin. |
| Y | On Plugins, switch "start at boot" (`flags/manual.flag`). |
| R | On Plugins, end the plugin at once (force stop). |
| + | Exit, from any page (not after a HEN reload: close the software from HOME). |

### Pages

| Page | What it does |
|---|---|
| Status | The backend's version and what it sees now: power, focus, clocks, SoC temperature, the hold, the module. While the app runs, the program shown is the one hbmenu runs in. |
| Games | The games in `dockperf-seen.ini`, newest first. Names come from KaiVesper's folders by `exefs/main`'s build ID and `vesper.info`'s `title=`: a game staged for kaiHEN is found through `sdmc:/vesper/kaihen_lfs_<host ID>.cfg` and `sdmc:/kaihen/contents/<host ID>/exefs/main`, others under `sdmc:/ns2jb-modloader/contents/*/games/*/`; others take the system's title, except a KaiVesper host's program ID (its title is the host's, not the game's), which shows the program ID. |
| A game | Its own settings, saved as `[build.<build ID>]`: mode, notify and each clock, or "default" to use `[default]`'s. Clocks offer only rates read on the console (CPU 1523.2 / 1702.4 MHz, GPU 1007.25 MHz, memory 3200 MHz) or `system`. The Module row adds or removes the game's program ID in `kaihen.ini` (reboot and Kaihen run to apply). |
| Default settings | `[default]`. |
| Module and whitelist | Installs the module the app carries or restores kaiHEN's (the `subsdk.kaihen` the install kept), sets `[modules] attach`, and edits `kaihen.ini`'s whitelist: the listed program IDs, the Switch 2 games seen, then the installed Switch 2 games (named by `ns`) and KaiVesper host folders not played yet, toggled with A. |
| Plugins | kaiHEN's plugins (`sdmc:/kaihen/plugins`) in start order, each with its state from HEN, whether it starts at boot, a new `.nso` waiting, and its `plugin-status.txt` line. Starts, stops, restarts (with the `.nso` on the SD card now) and force-stops a plugin, switches its `flags/manual.flag`, and reloads HEN: kaiHEN's files in `/kaihen/bin`, `kaihen.ini` and every plugin, without a reboot. Needs kaiHEN 94ad64a5 or later. |
| Log | The end of `dockperf.log`. |

With the backend running, every change goes through its IPC and the backend writes
`dockperf.ini`. Without it, the app edits `dockperf.ini` itself. If the backend speaks another
protocol, the app only reads.

## Set up by hand

The frontend writes all of this. Edit the files yourself only when you cannot use it, or for what
it does not offer: `[global]` and `[test]` in `dockperf.ini`.

### The module and `kaihen.ini`

Rename kaiHEN's `sdmc:/kaihen/bin/attach/subsdk` to `subsdk.kaihen`, copy DockPerf's `subsdk` (the
release zip's `module/` folder, or `hook/build/`) in its place, and add the games to `sdmc:/kaihen/config/kaihen.ini`:

```ini
[modules]
attach = 0              ; no game loads the module unless listed below (kaiHEN's default is 1)

[game.<program ID>]     ; a game DockPerf handles, 16 hex digits
attach = 1
```

- Only games whose program ID starts with `04` (Switch 2 games) load the module.
- Under KaiVesper the program ID is the host's: listing a host loads the module in every game it
  runs.
- HEN keeps up to 64 game sections.

### `dockperf.ini`

`sdmc:/kaihen/config/dockperf.ini`: the frontend's Games and Default settings pages write it. Rates
are in Hz; 0 leaves the clock to the system.

```ini
[global]
enabled = 1          ; 0: the backend gives every clock back and tells games nothing
log = 1
diag = 0             ; 1: a log line every sample instead of on events and a heartbeat
interval_ms = 1000
soc_limit_c = 75     ; above this the clocks go back and the game is told handheld
soc_resume_c = 65

[default]            ; every game
mode = system        ; system: DockPerf changes nothing; docked; handheld
notify = 1           ; send OperationModeChanged / PerformanceModeChanged when the report changes
cpu_hz = 0
gpu_hz = 1007250000
mem_hz = 3200000000

[build.A1B2C3D4E5F60718293A4B5C6D7E8F90]   ; one game, by main's build ID (any host)
mode = docked

[game.0400ABCD12340000]                    ; by program ID: under KaiVesper, every game this host runs
mode = docked
```

A profile applies `[default]`, then the matching `[game.*]`, then the matching `[build.*]`.
An exception sets only the keys it lists. A section with a bad line is ignored whole, and the log
says which line. `sdmc:/kaihen/config/dockperf-seen.ini` lists the build IDs of the games
launched; the frontend's Games page edits their `[build.*]` sections.

#### `[test]`: every alternative, without replacing the backend

Leave it out in normal use. Each key changes what the next launch does.

```ini
[test]
hook = spoof          ; none: no hooks (the module only attaches); log: hooks only count calls
                      ; and record the real values; spoof: report what the policy says
hook_method = auto    ; auto: write the jump slot directly if its page is writable, else
                      ; through kaihenWriteCode; slot: always directly; code: always kaihenWriteCode
spoof_op = 1          ; 0: GetOperationMode always reports the real value
spoof_perf = 1        ; 0: GetPerformanceMode (nn::oe and nn::apm) always reports the real value
inject = 1            ; 0: never add messages 30/31
mailbox = dmnt        ; dmnt: the backend writes the module's mailbox through ro:dmnt
                      ; poll: the module asks the backend over IPC, at most once a second
identify = ldr        ; ldr: build ID from ldr:dmnt; module: from the module's read of main's note
force_mode = none     ; docked / handheld: report that mode whatever the power and profile.
                      ; The clocks still follow the profile and the power.
```

### When changes apply

| Change | Needs |
|---|---|
| `dockperf.ini` | Nothing for `[global]` and the profiles (read every sample). `[test]` and a profile's `mode` reach the module at the **next game launch**. |
| The module (`bin/attach/subsdk`) | Closing and starting the game again. |
| The backend (`dockperf.nso`) | Restarting it on the frontend's Plugins page (or another tool that runs kaiHEN's `henRunPluginAction`), a HEN reload, or a reboot and a Kaihen run. On a stop or restart the backend gives the clocks back and sets the game to report the real mode before it exits. |
| `kaihen.ini` (adding or removing a game) | A HEN reload (the frontend's Plugins page), or a reboot and a Kaihen run: HEN reads it when it starts. |

## Uninstall and troubleshooting

To go back: in the frontend's **Module and whitelist** choose Restore (or rename
`subsdk.kaihen` back to `subsdk`), and remove the `sdmc:/kaihen/plugins/dockperf/` folder.

If a game does not start or crashes at start with the module in place, add `[test]` with
`hook = none` to `dockperf.ini` and start it again: the module then only attaches. If it still
fails, restore kaiHEN's module. If the game that starts Kaihen crashes when Kaihen starts,
`kaihen.ini` lets it load the module: check `[modules] attach = 0` and that the game has no
section with `attach = 1`.

## Log

`sdmc:/kaihen/logs/dockperf.log`, emptied at each boot and restarted past 16 MiB. Lines to look for:

| Line has | Means |
|---|---|
| `config=loaded ... test_hook=...` | The settings read, at start and on every change. |
| `launch pid=... ldr_rc=... m0=...@... m1=... build_id=...` | A game started; `m1` is main. |
| `module_event=registered ... module_build_id=... build_id_match=1` | The module reached the backend (S1, S2); both build IDs agree (S5). |
| `module_event=hooks modules=N found=0x.. done=0x.. failed=0x.. via_code=0x.. slots=N last_rc=...` | Hooks installed (S3). Bits: 0 GetOperationMode, 1 GetPerformanceMode, 2 TryPop, 3 Pop, 4 apm, 5/6 the notification switches. |
| `mailbox_write_rc=0x00000000 mailbox_seq=N` | The backend changed what the game is told (S4). |
| `game_real_op=.. game_real_perf=.. game_seq=.. game_injected=.. game_calls=a,b,c,...` | What the module saw: the real values, the last seq delivered, the messages added, calls per hook (S4, S6). |
| `hold_event=start`, `gpu_apply_observed_hz=1007250000` | Clocks raised. |
| `hold_event=release_<reason>` | Clocks given back: `ineligible` (unplugged, HOME), `docked`, `hot`, `exit`, `disabled`, `config_changed`, `plugin_exit`. |
| `plugin_event=exit` | kaiHEN stopped or restarted the plugin (or reloaded HEN): the backend's last line. |
| `report_op=1 report_perf=1` | The game is told docked; `255` means the real value. |

## Credits

- [kaiHEN](https://github.com/ouncebrew/kaihen) (GPL-2.0): the plugin runtime, `ro:dmnt` and the
  attach module whose work the module repeats.
- [ounce-devkit](https://github.com/ouncebrew/ounce-devkit) and libounce (ISC): toolchain and
  system library.
- [SaltyNX](https://github.com/masagrator/SaltyNX)'s ReverseNX code and
  [ReverseNX-RT](https://github.com/masagrator/ReverseNX-RT): the module follows their approach
  on Switch 1, answering `GetOperationMode` / `GetPerformanceMode` with the chosen mode and adding
  the mode-change notifications so the game reads it again. No code is taken from them.
- [KaiKart](https://github.com/6rimson/KaiKart): its console measurements and clock code showed
  that a kaiHEN program can set the clocks through `clkrst`, that the system puts them back after
  HOME and sleep, and that on battery a raised GPU or memory clock halves the CPU's real speed
  while `clkrst` still reads the rate set (why DockPerf holds the clocks only on power). No code
  is taken from it.
- [KaiVesper](https://github.com/Sank-kab/KaiVesper) (GPL-2.0): the frontend reads the folders and
  kaiHEN staging files it writes, to name the games it runs; its `console_titles.c` showed that
  `nsListApplicationTitle2` names Switch 2 titles. No code is taken from it.

## License

GPL-2.0, as kaiHEN, whose plugin library the backend links. See [LICENSE](LICENSE).
