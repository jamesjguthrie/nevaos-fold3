# 16 — Battery deterioration warning can never fire: BatteryService reads `/efs/FactoryApp/bsoh`, which the Fold3 doesn't have

**Severity:** Low. The phone works normally, but the "battery deteriorated" popup can never appear, however worn the
battery gets. system_server also logs a 16-line stack trace on every battery update.

## Symptom / evidence
Every `ACTION_BATTERY_CHANGED` (each level or status change) is followed by:
```
D BatteryService: Sending ACTION_BATTERY_CHANGED: level:77, status:3, health:2, ...
E [SS]BattUtils: [readNode]Exception - path:/efs/FactoryApp/bsoh
E [SS]BattUtils: java.io.FileNotFoundException: /efs/FactoryApp/bsoh: open failed: ENOENT (No such file or directory)
E [SS]BattUtils:    at libcore.io.IoBridge.open(IoBridge.java:571)
   ...
E [SS]BattUtils:    at com.android.server.battery.BattUtils.readNode(...)
E [SS]BattUtils:    at com.android.server.battery.BattUtils.readNodeAsDouble(...)
E [SS]BattUtils:    at com.android.server.BatteryService.sendDeteriorationIntentLocked(...)
E [SS]BattUtils:    at com.android.server.BatteryService.processValuesLocked(...)
E [SS]BattUtils:    at com.android.server.health.HealthHalCallbackHidl.onTransact(...)
```
32 times in about 2 hours of normal use (battery 77% → 70%), about 500 log lines.

The file isn't on the Fold3. Its `/efs/FactoryApp/` has the older battery-health value `asoc` (94) instead:
```
$ su -c 'ls -la /efs/FactoryApp/ | grep -iE "soh|asoc"'
-rw-rw----  1 system  log  4 2024-08-28 08:51 asoc
```
The kernel's fuel gauge reports `fg_asoc` = 99 and `battery_cycle` = 322.

## Root cause
`services.jar` (Fold5 system), `com.android.server.BatteryService.sendDeteriorationIntentLocked(boolean)` has two
paths:

1. **Legacy path** (what the Fold3 used): take the deterioration level from bits 16–19 of the kernel's
   `mSehHealthInfo.batteryEvent`, and send `ACTION_POPUP_BATTERY_DETERIORATION` to Device Care when it becomes 15.
2. **Galaxy Diagnostics path**, used when `Build.DEVICE` is one of `r0q,r0s,g0q,g0s,b0q,b0s` **or** the floating
   feature `SEC_FLOATING_FEATURE_BATTERY_SUPPORT_BSOH_GALAXYDIAGNOSTICS` is true:
   ```java
   int bsoh = (int) BattUtils.readNodeAsDouble();      // reads /efs/FactoryApp/bsoh
   if (bsoh >= 55 || bsoh < 0) level = 1;              // healthy (or unreadable)
   else                        level = 15;             // deteriorated -> popup
   ```

The floating feature is set only in the system copy of the file, which comes from the Fold5:
```
$ grep -l BSOH_GALAXYDIAGNOSTICS /system/etc/floating_feature.xml /vendor/etc/floating_feature.xml
/system/etc/floating_feature.xml
```
So NevaOS takes path 2. On the Fold3 the file is missing, `readNodeAsDouble` returns a negative value after logging
the exception, and the code treats that as healthy (level 1). The popup can never be sent, and the legacy path that
would have worked from the kernel's battery event is skipped.

`dumpsys battery` also reads this file for its `mSavedBatteryBsoh` line, so that line is missing too.

## Local fix
None tested. Options:
- Silence the log: `setprop log.tag.[SS]BattUtils S` (not tested; tags with brackets may not be accepted). This only
  hides the stack trace; the popup still can't fire.
- Remove `SEC_FLOATING_FEATURE_BATTERY_SUPPORT_BSOH_GALAXYDIAGNOSTICS` from `/system/etc/floating_feature.xml` with a
  Magisk overlay, so `BatteryService` falls back to the legacy kernel path. Not tested: other Samsung apps (Device
  Care, Samsung Members diagnostics) read the same flag and might lose battery-health features.
- Writing a `bsoh` file into `/efs` isn't a good idea: `/efs` holds factory calibration data and a wrong value could
  trigger a false "deteriorated" popup.

## Suggested fix in the ROM
Any one of:
- For the Fold3 port, set `SEC_FLOATING_FEATURE_BATTERY_SUPPORT_BSOH_GALAXYDIAGNOSTICS` to false (or drop it) in the
  system `floating_feature.xml`, matching the Fold3 vendor copy.
- In `sendDeteriorationIntentLocked`, use the Galaxy Diagnostics path only when `/efs/FactoryApp/bsoh` exists, and
  otherwise fall back to the `batteryEvent` bits.
- In `BattUtils.readNode`, log a missing file once instead of a full stack trace on every battery update.

Related: [12](12-bsoh-missing-vchg-nodes.md) is another Fold5 battery-health path that expects a file the Fold3
doesn't have.
