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
  risks it cannot remove: a mistake in kaiHEN's setup, or in `exceptions.txt` (for example loading the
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
| In-game module | `hook/build/core.nso` | `sdmc:/kaihen/plugins/dockperf/core.nso` |
| Frontend | `ui/build/dockperf-ui.nro` | `sdmc:/switch/dockperf-ui.nro` |
| Ultrahand overlay (optional) | `overlay/dockperf.ovl` | `sdmc:/switch/.overlays/dockperf.ovl` |

While the backend runs, kaiHEN adds the module to games beside its own attach module
(`henAddGameModules`, new in kaiHEN 1.0.0). DockPerf replaces none of kaiHEN's files, so updating
kaiHEN leaves it working, and stopping the plugin keeps the module out of the games started after.

kaiHEN adds the module to every game, of both consoles, except those that `exceptions.txt` in the
plugin's folder keeps it out of. In a game whose mode is `system`, the default, it installs no hooks.
**The game that starts Kaihen must not load it** (Civilization VII for CivSwitchFS): with DockPerf's
module in it, Civilization crashed when Kaihen started. The backend writes the line for Civilization
itself, and does not add the module to any game without it. If another game starts your Kaihen, exclude
that one on the frontend's Module page before you use DockPerf.

`kaihen.ini` needs nothing for DockPerf. Where it turns `attach` off, for every game or for one, the
module does not load either.

The design is in [docs/DESIGN.md](docs/DESIGN.md) ([繁體中文](docs/DESIGN.zh-TW.md)); the on-console test steps are in
[docs/TESTING.md](docs/TESTING.md).

## Requirements

kaiDockPerf is not standalone: it adds to a working kaiHEN setup. Before installing it you need:

- **kaiHEN 1.0.0 or later** on the SD card (`sdmc:/kaihen/`), set up as kaiHEN's own instructions
  say.
- **A way to start Kaihen**, such as CivSwitchFS, that you have already run successfully.
- **hbmenu** once Kaihen runs, to open the frontend.
- **[Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay) 2.7.1 or later**, only for the overlay.
- **A game that has a docked mode** to use it with. Games run through KaiVesper work too (see Install).

If you cannot yet start Kaihen and reach hbmenu, set that up first: this project does not cover it.

## Build

Needs Docker and the `ounce-devkit` image, built from
[ouncebrew/ounce-devkit](https://github.com/ouncebrew/ounce-devkit) and tagged
`ounce-devkit:latest`. The kaiHEN headers come
from the `third_party/kaihen` submodule, pinned to kaiHEN 1.0.0, and the overlay is built with the
`third_party/libultrahand` submodule, pinned to 2.7.0. The backend links the devkit's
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
for d in backend hook ui overlay; do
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
   the `dockperf/` folder (backend and in-game module) in `sdmc:/kaihen/plugins/` and `dockperf-ui.nro` in `sdmc:/switch/`.
   `sd/switch/.overlays/` is a hidden folder: `cp -R sd/switch/*` skips it, `cp -R sd/. <SD card>/` does not.
2. Reboot and run Kaihen, for the backend to start.
3. Set DockPerf up with the frontend: see [First use](#first-use).
4. To see and switch the mode in a game, [install the Ultrahand overlay](#install-the-ultrahand-overlay) (optional).

## Migrating to 0.6.0

For anyone who has DockPerf 0.5.0. From 0.4.0 or earlier, do [Migrating to 0.5.0](#migrating-to-050) with this
release's files, then [install the overlay](#install-the-ultrahand-overlay). Your settings (`dockperf.ini`), the
list of games seen and `exceptions.txt` are kept.

### What is new

| | 0.5.0 | 0.6.0 |
|---|---|---|
| In a game | Nothing to see or change | [An Ultrahand overlay](#in-a-game-the-ultrahand-overlay): the mode the game gets, and switches for it (optional) |
| With Ultrahand | The screen behind its menu is black while DockPerf runs | The game or HOME shows behind it |
| In-game module (`core.nso`) | | The same: 0.5.0's goes on working |

### From 0.5.0

1. Close the game. Copy the contents of the release zip's `sd/` folder to the root of the SD card, over the old
   files. To go without the overlay, leave `sd/switch/.overlays/` out.
2. Restart the backend: open DockPerf from hbmenu and, on the **Plugins** page, press A on `dockperf`. No reboot
   is needed if you copied the files over FTP. If you took the SD card out, start the console and Kaihen as usual.
3. The **Status** page now says `Backend version 4`.

### Install the Ultrahand overlay

The overlay is one file, opened from the menu of
[Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay), which is a separate project.

1. **Ultrahand 2.7.1 or later**, if you do not have it: download `sdout-ounce.zip`, the Switch 2 package, from its
   [releases](https://github.com/ppkantorski/Ultrahand-Overlay/releases/latest) and extract it to the root of the SD
   card. `sdout.zip` is for Switch 1 and does not work.
2. **DockPerf's overlay**: `sd/switch/.overlays/dockperf.ovl` from this release goes to
   `sdmc:/switch/.overlays/dockperf.ovl`. Step 1 of the section above has already put it there if the hidden
   folder was copied too.
3. **Check the hidden folder.** `.overlays` begins with a dot, so file managers may hide it and `cp -R sd/switch/*`
   skips it. Use `cp -R sd/. <SD card>/`, or press Cmd+Shift+. in macOS's Finder to see it. Both files must be there:

   ```
   sdmc:/switch/.overlays/ovlmenu.ovl     Ultrahand's menu
   sdmc:/switch/.overlays/dockperf.ovl    DockPerf's overlay
   ```
4. **Start Ultrahand's loader**, if you have just installed it: restart the console and start Kaihen, as Ultrahand's
   instructions say. With Ultrahand already running, `dockperf.ovl` needs no restart.
5. Hold **C** for half a second (or press ZL + ZR + Down) to open Ultrahand, and choose **DockPerf**.

| If | Then |
|---|---|
| Holding C does nothing | `ovlmenu.ovl` is missing (step 3), or `nx-ovlloader` does not run: see DockPerf's **Plugins** page. |
| DockPerf is not in the list | `dockperf.ovl` is missing (step 3). |
| It says "Update DockPerf's plugin" | The old backend still runs: restart `dockperf` on the **Plugins** page. If it still says so, `dockperf.nso` was not replaced. |
| It says "DockPerf is not running" | Press A on the first row, "Start DockPerf". |

### Going back to 0.5.0

Copy 0.5.0's `sd/` folder over these files, delete `sdmc:/switch/.overlays/dockperf.ovl` and restart `dockperf` on the
Plugins page. `dockperf.ini` works with both.

## Migrating to 0.5.0

For anyone who has DockPerf 0.4.0 or earlier on the SD card. Your settings (`dockperf.ini`) and the list of games
seen are kept. From 0.5.0, see [Migrating to 0.6.0](#migrating-to-060) instead.

### What is different

| | 0.4.0 and earlier | 0.5.0 |
|---|---|---|
| In-game module | In the place of kaiHEN's own `kaihen/bin/attach/subsdk` | `core.nso` in the plugin's folder, beside kaiHEN's |
| Which games load it | Those `kaihen.ini` lists, with `[modules] attach = 0` | All but those in `exceptions.txt` |
| After a kaiHEN update | Install the module again | Nothing |
| `kaihen.ini` | Edited by the frontend | Only shown |

**You do not need to** make `exceptions.txt` (the backend writes it, with the line for Civilization VII), or
to change or delete `kaihen.ini`: its whitelist goes on working, for the games it lists.

### From 0.4.0

1. **Back up** `sdmc:/kaihen/` (its `contents/` folder can be left out) and `sdmc:/switch/`.
2. Copy the contents of the release zip's `sd/` folder to the root of the SD card.
3. Reboot fully and start Kaihen.
4. Open DockPerf and, on the **Module** page, choose **Restore** once. It puts kaiHEN's own
   `bin/attach/subsdk` back, and the page then says `bin/attach/subsdk in place`. Until then games still
   run right: the backend ignores the old module. If Restore finds no `subsdk.kaihen`, copy
   `kaihen/bin/attach/subsdk` from kaiHEN's release.
5. If a game other than Civilization VII starts your Kaihen, exclude it on the Module page.

### Letting every game load the module (optional)

With `[modules] attach = 0` still in `sdmc:/kaihen/config/kaihen.ini`, a game it does not list shows
`off in kaihen.ini` on the Module page. To need no list any more:

1. **Finish the steps above first**, Restore and step 5 above all. The old module must not load in the game
   that starts Kaihen: it can keep Kaihen from starting. The Module page says when `attach = 0` can go.
2. Take `attach = 0` out of `[modules]`. The `[game.<program ID>]` sections with `attach = 1` then change
   nothing, and can go too. A file with nothing else in it can be deleted.
3. Reload HEN on the Plugins page, or reboot and start Kaihen.

### From 0.2.1

0.2.1 was made for kaiHEN 20261201.1. This version needs kaiHEN 1.0.0, so update both. Follow
[From 0.4.0](#from-040), and before its step 3 also:

- **Set `[modules] attach = 0` in `sdmc:/kaihen/config/kaihen.ini`, before the first boot of the new
  kaiHEN.** kaiHEN's default was off and is now on: without that line an old module still in place would
  load in every game, the one that starts Kaihen too. It can go again as the section above says.
- Install kaiHEN 1.0.0 over the old one, as its own instructions say. If you start Kaihen with
  CivSwitchFS, `bootstrap.bin` also goes to `sdmc:/kaihen/bin/bootstrap.bin`. That puts kaiHEN's own
  attach module back, so there is nothing to Restore.
- Delete the old plugin, `sdmc:/kaihen/plugins/dockperf.nso`. The plugin now has a folder of its own,
  and at boot kaiHEN would move the old file into it, over the new one.

### Removed

- The `[test]` section and `diag` in `dockperf.ini`: what a file still has of them is ignored.
- The frame rate and core load counters for versions of Status Monitor from before kaiHEN 1.0.0.

### Going back to 0.4.0

**Before the next reboot, put `[modules] attach = 0` and your games' `[game.<program ID>]` sections back in
`kaihen.ini`**: 0.4.0's module does not follow `exceptions.txt`. Then copy 0.4.0's files over these, delete
`core.nso`, reboot, start Kaihen, and choose Install on the Module and whitelist page.

## Set up with the frontend

`dockperf-ui.nro`, started from hbmenu while no game runs, is the way to set DockPerf up: it
edits each game's settings and which games load the module.

### First use

1. Start the game once, so DockPerf sees it, then close it.
2. Open DockPerf from hbmenu. **Games:** open the game, set Mode to `docked` and choose Save. Its Module
   line should say `loads`; if not, the **Module** page says why.
3. Start the game plugged in: it runs as docked. Unplug, and it goes back to handheld; plug in
   again, and it is docked again. **Status** and **Log** show whether the clocks are held.

**Default settings** changes every game without settings of its own, Switch 1 games too. Leave it at
`system` and set games one by one unless you mean that.

### Controls

Also shown at the bottom of each page.

| Button | Does |
|---|---|
| Up / Down | Move between rows; scroll on the Module and Log pages. |
| A | Open a page or game; on a settings row, the next value; on Save or Remove, do it; on Module, keep the module out of a game or let it in; on Plugins, start or restart the plugin, or (pressed twice) reload HEN. |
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
| A game | Its own settings, saved as `[build.<build ID>]`: mode, notify and each clock, or "default" to use `[default]`'s. Clocks offer only rates read on the console (CPU 1523.2 / 1702.4 MHz, GPU 1007.25 MHz, memory 3200 MHz) or `system`. It also shows whether the module loads in the game. |
| Default settings | `[default]`. |
| Module | Shows whether `core.nso` is there and kaiHEN adds it to games, whether `bin/attach/subsdk` is kaiHEN's (with Restore where a DockPerf before 0.5.0 replaced it), and what `kaihen.ini` says of `attach`, which DockPerf only reads. Lists the games seen, named in either file or installed, and KaiVesper's hosts, each with whether the module loads and why not. A keeps the module out of a game or lets it in again. |
| Plugins | kaiHEN's plugins (`sdmc:/kaihen/plugins`) in start order, each with its state from HEN, whether it starts at boot, a new `.nso` waiting, and its `plugin-status.txt` line. Starts, stops, restarts (with the `.nso` on the SD card now) and force-stops a plugin, switches its `flags/manual.flag`, and reloads HEN: kaiHEN's files in `/kaihen/bin`, `kaihen.ini` and every plugin, without a reboot. |
| Log | The end of `dockperf.log`. |

With the backend running, every change goes through its IPC and the backend writes
`dockperf.ini`. Without it, the app edits `dockperf.ini` itself. If the backend speaks another
protocol, the app only reads.

## In a game: the Ultrahand overlay

With [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay) installed, open its menu over a game and
choose **DockPerf** ([how to install it](#install-the-ultrahand-overlay)). For Switch 2 only. It is in Traditional Chinese when Ultrahand's language is `zh-tw`, else in English.

| Shown | Means |
|---|---|
| **DOCKED** / **HANDHELD** | What the game reads now when it asks for its mode; without a game, the console's own mode. Some games ask only when they start. |
| The line below it | Whether DockPerf or the console sets that, or why the game does not get the mode you chose: not plugged in, too hot, restart the game, ... |
| This game's mode | A changes it: System, Docked, Handheld. Saved as the game's own `mode`; its other settings stay. |
| DockPerf | A turns `[global] enabled` on or off. Off gives the clocks back and tells games nothing. |
| Status | The hold, the clocks, the SoC temperature and the in-game module. |

A game that started as `system` has no hooks, so it needs a restart to become docked or handheld. If the
backend does not run, the first row starts it. Clocks are set in the frontend.

## Set up by hand

The frontend writes all of this. Edit the files yourself only when you cannot use it, or for what
it does not offer: `[global]` in `dockperf.ini`.

### `exceptions.txt`

`sdmc:/kaihen/plugins/dockperf/exceptions.txt`: the games kaiHEN keeps the module out of, one to a line.
The frontend's Module page edits it, and the backend adds the first line below when it is missing.

```
X0100C3601518C000 Civilization VII (starts Kaihen)
X<program ID> a note, or nothing
```

- The `X` comes first on the line, with the 16 hex digits right after it. **Without the `X` the module
  still loads.** Save the file as plain text (UTF-8).
- Under KaiVesper the program ID is the host's: it stands for every game the host runs.
- kaiHEN's own attach module is not affected.

### `kaihen.ini`

Nothing is needed. DockPerf follows what `sdmc:/kaihen/config/kaihen.ini` says and never writes it:

```ini
[modules]
attach = 1              ; kaiHEN's default. 0: only games with attach = 1 of their own load modules

[game.<program ID>]     ; 16 hex digits
attach = 0              ; no module in this game, kaiHEN's included
```

### `dockperf.ini`

`sdmc:/kaihen/config/dockperf.ini`: the frontend's Games and Default settings pages write it. Rates
are in Hz; 0 leaves the clock to the system.

```ini
[global]
enabled = 1          ; 0: the backend gives every clock back and tells games nothing
log = 1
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

### When changes apply

| Change | Needs |
|---|---|
| `dockperf.ini` | Nothing for `[global]` and the profiles (read every sample). A profile's `mode` reaches a running game too, unless the game started as `system` (or with `enabled = 0`): then at its **next launch**. |
| The module (`core.nso`) | Closing and starting the game again. |
| The backend (`dockperf.nso`) | Restarting it on the frontend's Plugins page (or another tool that runs kaiHEN's `henRunPluginAction`), a HEN reload, or a reboot and a Kaihen run. On a stop or restart the backend gives the clocks back and sets the game to report the real mode before it exits. |
| `exceptions.txt` | Starting the game again. |
| `kaihen.ini` | A HEN reload (the frontend's Plugins page), or a reboot and a Kaihen run: HEN reads it when it starts. |

## Uninstall and troubleshooting

To go back: remove the `sdmc:/kaihen/plugins/dockperf/` folder and `sdmc:/switch/.overlays/dockperf.ovl`, and reboot. To turn it off for now, stop
the plugin on the frontend's **Plugins** page.

If a game does not start or crashes at start with the module in place, set its mode to
`system` and start it again: the module then loads but hooks nothing. If it still fails, stop the
plugin, or keep the module out of the game on the Module page. If the game that starts Kaihen crashes
when Kaihen starts, check from a PC that `exceptions.txt` has its line, and that
`kaihen/bin/attach/subsdk` is kaiHEN's own. If both are right, keep every module out of that game with
`[game.<its program ID>]` and `attach = 0` in `kaihen.ini`.

## Log

`sdmc:/kaihen/logs/dockperf.log`, emptied at each boot and restarted past 16 MiB. Lines to look for:

| Line has | Means |
|---|---|
| `module_file=1` | `core.nso` is in the plugin's folder. |
| `service=game_modules rc=0x00000000` | kaiHEN adds the module to games. Another value is why not (an I/O error: `exceptions.txt` could not be read or written); the backend tries again. |
| `config=loaded ...` | The settings read, at start and on every change. |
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
  attach module, whose way of building and loading the module follows.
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

- [libultrahand](https://github.com/ppkantorski/libultrahand) by ppkantorski (GPL-2.0; its `libultra` part also
  under CC-BY-4.0), built on libtesla by WerWolv: the overlay is made with it, unchanged.

## License

GPL-2.0, as kaiHEN, whose plugin library the backend links, and libultrahand, which the overlay links. See
[LICENSE](LICENSE).
