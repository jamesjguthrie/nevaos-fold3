# 11 — Cover screen flashes after every boot: Fold3 composer applies the main screen's hs_mode to the cover panel

**Severity:** Medium. Visible flashing (brightness/gamma jumps) on the cover screen, even when it isn't being touched,
from boot until the phone is unfolded once.

## Symptom / evidence
After a reboot, the cover screen flashes about twice every few seconds while it's on. When idle it flashes each
time the status bar redraws (every ~3 s while charging). The kernel log shows the cover panel (`SDE_1`) switching
between 120 Hz and a real 60 Hz mode, and swapping gamma tables each time:
```
21:38:35.575 SurfaceFlinger: No layers with votes - choose 120.00 Hz
21:38:35.595 [SDE_1] ss_panel_vrr_switch : +++ VRR: 60HS -> 120HS
21:38:35.595 [SDE_1] ss_brightness_gm2_gamma_comp : ORIGINAL 120HS gamma
21:38:35.819 SurfaceFlinger: IdleFps - choose 60.00 Hz
21:38:35.825 [SDE_1] ss_panel_vrr_switch : +++ VRR: 120HS -> 60HS
21:38:35.825 [SDE_1] ss_brightness_gm2_gamma_comp : COMP 60HS gamma [0]
```
The panel has two 60 Hz variants, both exposed by the composer (`dumpsys SurfaceFlinger`):
```
Config Index: 2 Name:832x2268x60x127680cmdHS     <- real 60 Hz, separate compensated gamma (flashes)
Config Index: 3 Name:832x2268x60x127680cmdPHS    <- keeps the 120 Hz gamma (no visible change)
```
In 3.3 hours of logs from a boot after the phone had been unfolded, the cover always used `60PHS` (`hs_mode(3)`).
After every reboot it used `60HS` (`hs_mode(1)`). This was the same with and without the module from report 10:
three reboots were tested, and the library was confirmed loaded or absent in the composer each time. The flashing
stopped one second after the phone was unfolded (`DeviceState TENT` at 21:27:55, then `hs_mode 1 => 3` at 21:27:56).

## Root cause
The HS/PHS choice comes from an `hs_mode` value: 1 = HS, 3 = PHS.
- **Fold5 SurfaceFlinger (system):** the framework calls `notifyHFRmode(display, mode)` for each panel.
  SurfaceFlinger logs `[<display id>] HFR mode : N` and stores the value per panel: the main screen
  (`…154`) in `persist.sys.sf.hs_mode`, the cover screen (`…155`) in `persist.sys.sf.hs_mode_sub`. The values at
  boot are main = 1, cover = 3.
- **Fold3 display composer (vendor, `libsdmcore.so`):** only knows `persist.sys.sf.hs_mode` (`strings` has no
  `hs_mode_sub`). It reads that value for every mode switch on every panel:
  `HWDeviceDRM::SetDisplaySwitchMode: [DispConfigs] check hs_mode N`.

So the cover panel gets the main screen's value. At boot that is 1, which selects `60HS`, and the flashing starts.
Unfolding makes the framework set the main screen to 3, which fixes the cover until the next boot. The main panel
only has HS modes, so it ignores the value: with 3 it logs `found_mode(0)` and uses HS.

## Local fix
Added to the Magisk module from report 10 (`attachments/nevaos-wlshim-v1.1.zip`, `service.sh`). At late start it
sets `persist.sys.sf.hs_mode` to 3. It then waits in `resetprop -w` (event-driven, no polling) and sets 3 again
whenever SurfaceFlinger writes another value. Changes are logged to `/data/adb/modules/nevaos_wlshim/hsmode.log`.

Tested after a reboot with v1.1:
- `hsmode.log`: SurfaceFlinger wrote 1 twice during boot (21:59:33, 21:59:52), and the watcher restored 3 both times.
- Every cover mode switch since boot used `hs_mode(3)`: `60PHS`/`48PHS` at idle, `120HS` when active.
- In 20 s of idle the cover switched refresh rates 20 times with zero gamma swaps (all `ORIGINAL 120HS gamma`).
- Main panel: unaffected (HS modes only).

Limit: between SurfaceFlinger writing 1 and the watcher restoring 3 (milliseconds), one mode switch could still use
HS. In practice the composer's first switch after boot already used 3.

Manual workaround without the module: unfold the phone once after boot, or run
`adb shell su -c 'setprop persist.sys.sf.hs_mode 3'` (lasts until the next reboot).

## Suggested fix in the ROM
Make the Fold3 composer get the per-panel value. Either:
- Have SurfaceFlinger also call the composer's per-display hs_mode path for the cover.
- Or, on this device, write the cover's value (or 3) to `persist.sys.sf.hs_mode`, since the main panel has no PHS
  modes and ignores it.
