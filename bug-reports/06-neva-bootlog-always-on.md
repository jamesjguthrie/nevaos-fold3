# 06 — neva_bootlog debug logger runs forever in user builds

**Severity:** Low–Medium. Constant I/O and CPU in the background, plus logs written to `/cache`.

## Evidence
`/system/etc/init/hw/init.rc` defines `service neva_bootlog` (user shell, oneshot, started early in boot).
It runs `logcat` into `/cache/neva/boot.log` and calls `getprop` every 2 seconds, with no stop condition.
`ro.neva.build_type` is `user`. `/cache/neva/boot.log` grew to several MB per boot.

## Fix (tested)
Stop it as soon as it starts (`attachments/neva-fixes.rc`):
```
on property:init.svc.neva_bootlog=running
    stop neva_bootlog
```
Result: `init.svc.neva_bootlog=stopped` about 5 seconds into boot. I haven't seen any side effects.

## Suggested ROM fix
Only enable `neva_bootlog` in debug builds, or behind a property (e.g. `persist.sys.neva.bootlog=1`), or stop it at
`sys.boot_completed=1`.
