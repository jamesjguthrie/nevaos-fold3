# 12 — Battery health collector reads `batt_main_vchg` / `batt_sub_vchg`, which the Fold3 kernel doesn't have

**Severity:** Low. Only while charging: two failed sysfs opens and two error log lines per second in system_server,
and the charging-voltage column of Samsung's battery-health data is always empty.

## Symptom / evidence
In 6 minutes of logcat, with the phone charging over USB, the `BSOHChargingDataCollector` thread in system_server
logged 720 errors, one for each file every second:
```
E BSOHChargingDataCollector: Failed to read double from /sys/class/power_supply/battery/batt_main_vchg :
   /sys/class/power_supply/battery/batt_main_vchg: open failed: ENOENT (No such file or directory)
E BSOHChargingDataCollector: Failed to read double from /sys/class/power_supply/battery/batt_sub_vchg :
   /sys/class/power_supply/battery/batt_sub_vchg: open failed: ENOENT (No such file or directory)
```
Rate per minute for `batt_main_vchg`: 60, 60, 60, 59, 60 (the same for `batt_sub_vchg`).

The rest of the sample works. The other nodes it reads exist and return values:
```
/sys/class/power_supply/battery/batt_main_voltage     4160
/sys/class/power_supply/battery/batt_sub_voltage      4111
/sys/class/power_supply/battery/batt_main_current_ma  951
/sys/class/power_supply/battery/batt_sub_current_ma   654
/sys/class/power_supply/battery/batt_main_vchg        missing
/sys/class/power_supply/battery/batt_sub_vchg         missing
```
and the collector stores its batches normally (`Bulk inserted 60 records`).

## Root cause
`services.jar` (Fold5 system), package `com.android.server.bsoh`:

- `BSOHChargingDataCollector` starts only when `/sys/class/power_supply/battery/status` says charging
  (`"No need to start service as Device is not charging."` otherwise). Then it samples every battery once a second
  and writes batches of 60 to `BsohProvider`.
- `MainBattery.sample()` and `SubBattery.sample()` read voltage, current, capacity, temperature, status and
  **`batt_main_vchg` / `batt_sub_vchg`** (`voltageChg`, charging voltage).
- `FileIO.readDouble` catches the `IOException`, logs `Failed to read double from …` and returns `null`.

The Fold5 kernel exposes `batt_*_vchg`; the Fold3 kernel (5.4.274-qgki, F926BXXSJJZH3) doesn't. So every sample
fails one open per battery and stores `voltageChg = null`. Nothing else breaks.

## Local fix
None tested, and none really needed. Options:
- Silence the log: `setprop log.tag.BSOHChargingDataCollector S` (tag used by the `L` helper; not tested). This hides
  the log lines but the failed `open()` calls still happen.
- Creating the nodes isn't possible: sysfs files can't be created from userspace, and a bind mount needs an existing
  target file.

## Suggested fix in the ROM
Any one of:
- In `MainBattery` / `SubBattery`, read `*_vchg` only if the file exists (check once, at construction).
- Make `FileIO.readDouble` log a missing file once instead of on every sample.
- For the Fold3 port, remove `voltageChg` from the sample, or fall back to `batt_*_voltage` while charging if Samsung's
  health model accepts that.
