# 04 — ISehSem AIDL HAL retry loop (~10,000 times/hour)

**Severity:** Medium. Constant binder and init activity costs CPU, wakeups and battery, and floods logcat.

## Symptom / evidence
In 72 minutes of logcat there were about 10,000 attempts (2–3 per second):
```
W libbinder.ServiceManagerCppClient: Waited one second for vendor.samsung.hardware.security.sem.ISehSem/default
   (is service started? ...)
E init: Control message: Could not find 'aidl/vendor.samsung.hardware.security.sem.ISehSem/default'
   for ctl.interface_start from pid: ... (/system/bin/servicemanager)
```
`service check vendor.samsung.hardware.security.sem.ISehSem/default` → `not found`.

## Root cause
The Fold5 system ships `/system/lib64/libsec_semAidl.so`, a client for the **AIDL** HAL
`vendor.samsung.hardware.security.sem.ISehSem/default`. The secure-element/eSE stack (`libsec_semTlc.so` and
system_server) calls it through its exported `sem_hidl_loadTa` / `sem_hidl_invokeCmd` / `sem_hidl_unloadTa`
functions.

The Fold3 vendor partition has no AIDL ISehSem. It only provides the older **HIDL**
`vendor.samsung.hardware.security.sem@1.0::ISehSem/default` (a lazy HAL). Every call waits for the AIDL
service, which never appears.

The ROM already contains `/system/lib64/libsec_semHal.so`, the HIDL client, which exports **the same three
`sem_hidl_*` functions**.

## Fix (tested)
Make `libsec_semAidl.so` a byte copy of the ROM's own `libsec_semHal.so`, for both lib64 and lib, so callers go to
the Fold3's HIDL sem@1.0. Done via the Magisk module `attachments/nevaos-fold3-halfix.zip`, labelled
`system_lib_file`. The copy's SONAME still reads `libsec_semHal.so`. That's harmless, because bionic loads by path.

Result: zero ISehSem retries. The HIDL sem@1.0 starts on demand (as designed for a lazy HAL) and registers:
```
I vendor.samsung.hardware.security.sem@1.0-service: Registering HAL: ...ISehSem with name: default
```

## Suggested ROM fix
For the Fold3 port, ship the HIDL client in place of the AIDL one. For example, ship `libsec_semHal.so` under the name
`libsec_semAidl.so`, or point `libsec_semTlc.so`'s dependency at `libsec_semHal.so`.
