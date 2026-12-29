# 14 — 32 charger wakeup sources have no `sysfs_wakeup` label, so the suspend service can't read their stats

**Severity:** Low. Nothing breaks. These wakeup sources (wireless charger, wired charger, fuel gauge, limiters) are
missing from wakeup-source statistics, which makes charging-related battery drain harder to diagnose. Probably also
present on stock Fold3 firmware, since the vendor policy and the kernel are stock.

## Symptom / evidence
At boot, `android.system.suspend-service` logs about 320 errors, 10 per wakeup source for 32 sources, plus a few more
later:
```
E android.system.suspend-service: Error opening wakeup16/name for wakeup16: Permission denied
E android.system.suspend-service: Error opening wakeup16/wakeup_count for wakeup16: Permission denied
E android.system.suspend-service: Error opening wakeup16/total_time_ms for wakeup16: Permission denied
...
```
Of 210 entries in `/sys/class/wakeup`, 175 are labelled `sysfs_wakeup`, 3 have other specific labels
(`sysfs_battery`, `sysfs_rtc`, `sysfs_usb`), and **32 are plain `sysfs`**. All 32 are charging hardware:

| Device path | Wakeup sources |
|---|---|
| `/sys/devices/platform/i2c@50/i2c-50/50-003b/` (wireless charger) | `wpc_ws`, `wpc_det_ws`, `wpc_rx_ws`, `wpc_tx_ws`, `wpc_update_ws`, `wpc_opfq_ws`, `wpc_tx_duty_min_ws`, `wpc_afc_vout_ws`, `wpc_vout_mode_ws`, `wpc_rx_det_ws`, `wpc_tx_phm_ws`, `wpc_tx_id_ws`, `wpc_pdrc_ws`, `wpc_cs100_ws`, `mfc-charger`, `50-003b` |
| `/sys/devices/platform/soc/99c000.i2c/i2c-59/59-0066/` (max77705) | `muic-irq`, `muic-afc-retry`, `max77705-fuelgauge`, `fuel_alerted`, `charger-aicl`, `charger->wc-current`, `charger->otg`, `charger->wc-chg-current`, `max77705-charger`, `max77705-otg`, `max77705-sysovlo` |
| `/sys/devices/platform/soc/99c000.i2c/i2c-59/59-0063/` | `sm5451-charger` |
| `/sys/devices/platform/soc/984000.i2c/i2c-56/56-0038/`, `a84000.i2c/i2c-61/61-0039/` | `s2asl01-limiter-main`, `s2asl01-limiter-sub` |
| `/sys/devices/platform/i2c@51/…/51-0059/`, `i2c@52/…/52-0059/` | `51-0059`, `52-0059` |

## Root cause
sysfs labels come from `genfscon` rules in the vendor SELinux policy, which match by full device path.
`/vendor/etc/selinux/vendor_sepolicy.cil` has 171 `sysfs_wakeup` rules, and they cover these same chips, but only
under other bus numbers and paths. For example:

- max77705: `99c000.i2c/i2c-25`, `-26`, `-27`, `-29`, `-34` … `-40`, but not `i2c-59`
- `mfc-charger`: `samsung_mobile_device:i2c@0/i2c-21`, `i2c-24`, `soc:i2c@22/i2c-3`, `platform/i2c@30/i2c-30`, but
  not `platform/i2c@50/i2c-50`
- none for `i2c@50`, `i2c@51`, `i2c@52`, `984000.i2c/i2c-56` or `a84000.i2c/i2c-61`

So the shared Samsung policy lists the paths of other devices, not the ones this Fold3 kernel creates. Both the vendor
image and the kernel are stock F926BXXSJJZH3, so this is most likely a Samsung vendor bug rather than something
NevaOS introduced.

## Local fix
Not needed. Untested option: a Magisk `sepolicy.rule` with `genfscon sysfs <path> u:object_r:sysfs_wakeup:s0` for each
of the device paths above. Magisk applies the rules before init loads the policy, so the labels should take effect
from boot. It isn't worth a reboot test for a statistics-only problem.

## Suggested fix in the ROM
If NevaOS ships its own vendor policy additions for the Fold3, add `genfscon` rules labelling the wakeup directories
above as `sysfs_wakeup`.
