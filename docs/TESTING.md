# On-console test, one boot

Prepare the SD card as in the README's Install, with Stellar Blade's program ID (the KaiVesper host's)
listed in `kaihen.ini`, and this `dockperf.ini`:

```ini
[default]
mode = docked

[test]
hook = log
```

Reboot, run Kaihen, then without rebooting again:

1. **Log only.** Start Stellar Blade through KaiVesper, plugged in, handheld. Play 30 s each:
   plugged, unplugged, plugged, docked, undocked. Close the game.
   - Expect `module_event=registered`, `module_event=hooks` with `done` covering at least bits 0
     and 1, `game_calls` rising, `game_real_op` / `game_real_perf` following the dock.
   - Clocks: `hold_event=start` about 3 s after the game settles at GPU 561 MHz while plugged
     (at once when it comes back from HOME or sleep, or is plugged in again),
     `release_ineligible` on unplugging, `release_docked` on docking.
2. **Spoof.** Change `[test]` to `hook = spoof` (or remove `[test]`). Start the game plugged in.
   - Expect `report_op=1 report_perf=1` from the start and console quality in game.
   - Unplug: `report_op=255`, `game_injected` rises, the game switches to handheld quality.
   - Plug in: after the clocks are held, `report_op=1` again.
3. **If step 1 showed `failed=` bits:** set `hook_method = code`, start the game again.
4. **If `mailbox_write_rc` or `mailbox_read_rc` is not 0:** set `mailbox = poll`, start again.
5. **If `build_id_match=0`, or `ldr_rc` is not 0:** set `identify = module`, start again.
6. **Another game,** started normally (not through KaiVesper): repeat step 2. Its program ID
   must have its `[game.<program ID>] attach = 1` section in `kaihen.ini` before the reboot.
7. **Game reaction only:** `force_mode = docked` with the console on battery shows whether the
   game changes quality from the report alone; the clocks stay low.

Copy `sdmc:/kaihen/logs/dockperf.log` and `dockperf.ini` off with OunceShell before rebooting.
