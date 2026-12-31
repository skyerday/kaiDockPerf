# On-console test

Prepare the SD card as in the README's Install, or update it from 0.4.0. When updating, keep the old
`kaihen.ini` until step 3 is done. Set the games to test to `docked`. Reboot once; the steps below need no other reboot.

1. **Start.** Kaihen starts, and
   `sdmc:/kaihen/plugin-status.txt` lists `dockperf` as running. `dockperf.log` begins with
   `module_file=1`, and has `service=game_modules rc=0x00000000`.
2. **An older module left in place** (only when updating from 0.4.0, before Restore). DockPerf's menu
   says an older module is in the place of kaiHEN's. Start a game plugged in, then unplug: one
   `module_event=registered` with `module_version=3`, docked quality, then handheld after unplugging.
3. **Restore**, on the Module page: it says `bin/attach/subsdk in place`, and the menu's notice is gone.
   Then take `kaihen.ini` away, reload HEN and, at the end of the test, reboot once more: Kaihen starts.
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
   DockPerf again: the backend runs, the Module page says kaiHEN adds the module.
8. **`exceptions.txt`.** Delete it and restart `dockperf`: it is back, with Civilization's line. On the Module
   page, A on a game shows `excluded`, and its next launch registers no module; A again, and it does.
   Civilization cannot be toggled.
9. **Ultrahand**, with `dockperf` running: its menu shows HOME, and a game, beside it, not black. With a
   game held (step 4), open and close it: the log has no `exit pid` until the game is closed.
10. **The overlay**, DockPerf in Ultrahand's menu.
   - Without a game: HANDHELD, or DOCKED in the dock, "The console's own mode".
   - A `docked` game, plugged in: DOCKED, "Set by DockPerf", the clocks held. Unplug: HANDHELD and the
     charger line; plug in: DOCKED again.
   - A on the game's mode, to Handheld and back to Docked: the top line follows in a second or two, and in
     `dockperf.ini` only that game's `mode` changes.
   - A `system` game set to Docked while it runs: HANDHELD, "Restart the game to apply"; DOCKED after that.
   - DockPerf off: HANDHELD, "DockPerf is turned off", `release_disabled` in the log; on: as before.
   - Stop `dockperf` on the frontend's Plugins page and open the overlay: it says so, and its first row starts it.
   - All of it again with the `core.nso` of 0.5.0.

Copy `sdmc:/kaihen/logs/dockperf.log` and `dockperf.ini` off with OunceShell before rebooting: the log is
emptied at each boot and plugin start.
