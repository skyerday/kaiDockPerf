# On-console test

Prepare the SD card as in the README's Install, or update it from 0.4.0, with the games to test
listed in `kaihen.ini` and `[modules] attach = 0` written out (kaiHEN's default is on). Set the games
to `docked`. Reboot once; the steps below need no other reboot.

1. **Start.** Kaihen starts (the game that starts it loaded no module), and
   `sdmc:/kaihen/plugin-status.txt` lists `dockperf` as running. `dockperf.log` begins with
   `module_file=1`, and has `service=game_modules rc=0x00000000`.
2. **An older module left in place** (only when updating from 0.4.0, before Restore). DockPerf's menu
   says an older module is in the place of kaiHEN's. Start a game plugged in, then unplug: one
   `module_event=registered` with `module_version=3`, docked quality, then handheld after unplugging.
3. **Restore**, on the Module page: it says `bin/attach/subsdk in place`, and the menu's notice is gone.
4. **Stellar Blade through KaiVesper**, handheld, plugged in.
   - `module_event=registered`, `module_event=hooks` with `done` covering at least bits 0 and 1,
     `report_op=1 report_perf=1` from the start, and docked quality in game.
   - `hold_event=start` about 3 s after the game settles at GPU 561 MHz (at once when it comes back from
     HOME or sleep, or is plugged in again).
   - Unplug: `release_ineligible`, `report_op=255`, `game_injected` rises, handheld quality.
   - Plug in: once the clocks are held, `report_op=1` again. In the dock: `release_docked`.
5. **Another game**: the same.
6. **Stop and restart**, on the **Plugins** page, the game closed.
   - X stops `dockperf`: "dockperf stopped." (not "still closing"), and the log ends with
     `plugin_event=exit`. A game started now runs without DockPerf's module, in handheld quality.
   - A starts it: `service=game_modules rc=0x00000000` again, at the latest a sample or two later. A game
     started now registers the module.
7. **HEN reload**, on the Plugins page: A twice on Reload HEN, then close the software from HOME. Open
   DockPerf again: the backend runs, the Module page says kaiHEN adds the module, and a whitelist
   change made before the reload applies at the game's next launch.

Copy `sdmc:/kaihen/logs/dockperf.log` and `dockperf.ini` off with OunceShell before rebooting: the log is
emptied at each boot and plugin start.
