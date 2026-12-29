# 09 — Cover-screen touch: framework writes `/sys/class/sec/tsp2/enabled`, which the Fold3 kernel doesn't have

**Severity:** Low (cosmetic). The cover touchscreen still turns off and on correctly. The failed writes only add log
noise: about 160 error lines an hour while AOD is on, plus one extra HAL call on each AOD tick.

## Symptom / evidence
In 3.3 hours of logcat (phone folded, AOD on) the sysinput HAL failed 520 times, once for every cover-screen display
state change:
```
D SemInputDevice:TSP_SUB: ActivateTask: 3,0
E FileReal: Write:165, /sys/class/sec/tsp2/enabled, failed: 2, No such file or directory
D SysinputHAL_V1_3(V1_2): setTspEnable(TSP_SUB(2)),3,true ret=-1
```
Breakdown of `ActivateTask` states (1 = OFF, 2 = ON, 3 = DOZE, 4 = DOZE_SUSPEND; each sent once EARLY and once LATE):

| State | Count |
|---|---|
| DOZE_SUSPEND (4) | 126 × 2 |
| DOZE (3) | 125 × 2 |
| ON (2) | 5 × 2 |
| OFF (1) | 4 × 2 |

Almost all of them are AOD ticks: the clock wakes the cover display once a minute (DOZE_SUSPEND → DOZE → DOZE_SUSPEND).

The node really is missing. The main panel has it; the cover panel only has the generic input node:
```
/sys/class/sec/tsp1/enabled                 exists  (stm_ts_spi, spi1.0, main screen)
/sys/class/sec/tsp2/enabled                 missing (stm_ts, i2c 66-0049, cover screen)
/sys/class/sec/tsp2/input/enabled           exists
```

## Root cause
Two different mechanisms tell the touch controllers about the display state, one from each half of the ROM:

1. **Fold3 vendor (this one works).** `vendor.samsung.hardware.miscpower@2.0-service` writes `input/enabled` on every
   screen on/off, and the Fold3 kernel moves the cover touch IC into and out of low-power mode:
   ```
   Sec MiscPowerHAL: !@sysfs_write +: /sys/class/sec/tsp2/input/enabled: 0
   stm_ts 66-0049: [sec_input] stm_ts_set_lowpowermode: ENTER(24)
   ...
   stm_ts 66-0049: [sec_input] stm_ts_set_lowpowermode: EXIT(24)
   ```
   ENTER/EXIT pairs line up with every screen off/on in the log.
2. **Fold5 system (this one fails).** `secinputdev-service.jar`
   (`SemInputDeviceManagerService.setDisplayStateToDevice`) sends every display state of every touch panel to the
   sysinput HAL (`ISehSysInputDev.setTspEnable`). The HAL writes `"<state>,<early>"` to `/sys/class/sec/tspN/enabled`.
   On the Fold5 kernel the cover panel has that node; on the Fold3 kernel only the main panel does. There's no
   feature flag to turn this off: `supportActivate()` is hard-coded `true` for `Touch`, and the only bypass is
   `IS_JDM_PROJECT`, which would turn it off for both panels.

So the cover touch power state is managed correctly by path 1. Path 2 is a Fold5 interface with nothing behind it on
this kernel, and its failure is ignored (the framework only logs the return value).

Checked and ruled out: the cover touch IC is **not** left powered while the cover screen is off (see the
`ENTER(24)` lines above), and no other `FileReal` error appears in the log.

## Local fix
No functional fix is needed. To silence the error, hide the HAL's `FileReal` log tag:
```sh
adb shell su -c 'setprop log.tag.FileReal S'          # until next reboot
```
Tested on the device: after setting it, four cover-screen state changes produced the usual
`setTspEnable(TSP_SUB(2)),… ret=-1` debug lines and no `FileReal` errors. To keep it across reboots, add
`log.tag.FileReal=S` to a Magisk module's `system.prop` (for example the halfix module from 04/05).

Trade-off: `FileReal` is the HAL's generic file I/O error tag, so this also hides any future sysfs read/write failure
from the sysinput HAL. In this boot `tsp2/enabled` was its only message.

Not done, because the risk is too high for a cosmetic issue:
- Creating the node: sysfs files can't be created from userspace. Replacing `/sys/class/sec` or the `tsp2` device
  directory with a tmpfs copy would affect every Samsung input/sensor client.
- Patching `secinputdev-service.jar` to skip `TSP_SUB`: needs a modified system_server jar, which invalidates its
  prebuilt odex.
- Patching the HAL path string: the same `/sys/class/sec/tsp2/` prefix is used for all cover-touch nodes
  (`cmd`, `aod_active_area`, `ear_detect_enable`, …).

## Suggested fix in the ROM
Any one of:
- In `SemInputDeviceManagerService.setDisplayStateToDevice`, skip a panel after its first `setTspEnable` returns -1
  (ENOENT), or check that `/sys/class/sec/tsp<N>/enabled` exists when the device is registered.
- Ship a sysinput HAL (or HAL wrapper) that falls back to `/sys/class/sec/tsp2/input/enabled`, or returns success,
  when `enabled` is missing. MiscPowerHAL already drives that node, so a no-op is enough.
- Add `log.tag.FileReal=S` to the vendor or product build props.
