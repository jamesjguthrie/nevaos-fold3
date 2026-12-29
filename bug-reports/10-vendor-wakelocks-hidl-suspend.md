# 10 — Vendor wakelocks always fail: VNDK v30 libraries need the removed HIDL ISystemSuspend

**Severity:** Medium. rild, the sensors HAL and other vendor services never hold a wakelock. The phone can suspend
while rild is handling a modem event (incoming SMS, call, network change), which can delay notifications.

## Symptom / evidence
In 3.3 hours of logcat:
```
E power   : ISystemSuspend::getService() failed.
```
| Process | Failures |
|---|---|
| `android.hardware.sensors@2.1-service.multihal` | 76 |
| `rild` | 40 |
| `emservice` | 9 |
| `vendor.samsung.hardware.security.drk@2.0-service` | 2 |

`dumpsys suspend_control_internal` has no `radio-interface` wakelock (RIL's main wakelock on stock firmware) and no
native wakelock from any of these processes. The kernel's modem IPC wakeup source (`qrtr_ws`) is only held for the
moment a packet arrives: 27 ms in total over 39,227 events. After that, nothing keeps the phone awake while rild
handles the message.

## Root cause
The Fold3 vendor partition is Android 11. Its services load the Android 11 copies of
`/apex/com.android.vndk.v30/lib64/libhardware_legacy.so` (rild, netmgr, sound trigger, mutualex, composer, …) and
`/apex/com.android.vndk.v30/lib64/libpower.so` (sensors HAL). In both, `acquire_wake_lock()` does:
```
static sp<ISystemSuspend> suspendService = android::system::suspend::V1_0::ISystemSuspend::getService();
if (!suspendService) { LOG(ERROR) << "ISystemSuspend::getService() failed."; return -1; }
```
That HIDL service was replaced by AIDL `android.system.suspend.ISystemSuspend` in Android 13. NevaOS's Android 17
system serves only the AIDL one (`service list` has it; `lshal` has no `android.system.suspend`), so every call
fails and no wakelock is taken. The failure is cached, so it never recovers.

The kernel's legacy interface is still there and still allowed for most of these services:

| | rild | sensors HAL | netmgrd | mutualex | emservice | drk / audio HAL |
|---|---|---|---|---|---|---|
| SELinux `sysfs_wake_lock` write | yes (`hal_telephony_server`) | yes | yes | yes | yes | no |
| `block_suspend` capability | yes | yes | yes | yes | yes | no |
| DAC (`radio:wakelock 0660`) | yes (uid radio) | yes (group wakelock) | – | – | no | – |

## Local fix
Magisk module `attachments/nevaos-wlshim-v1.1.zip` (v1.1 also carries the fix for report 11). At post-fs-data it bind-mounts two replacements over the v30
libraries. They take the same wakelocks by writing the name to `/sys/power/wake_lock` and `/sys/power/wake_unlock`.
Source: `attachments/wlshim/wlshim.c`; build: `attachments/wlshim/build.sh` (LLVM clang + lld, linked against the
phone's own `libc.so` and `liblog.so`, no NDK needed).

- Exports match the originals: `acquire_wake_lock`, `release_wake_lock`, the C++ `android::wakelock::WakeLock` class,
  and (in `libhardware_legacy.so` only) the `uevent_*` functions, ported from AOSP `uevent.cpp` with the same data
  layout. The display composer imports `uevent_init` and `uevent_next_event`. Only the libc++ template
  instantiations are left out; nothing on `/vendor` or in the v30 APEX imports them.
- Semantics match Android 11 libpower: one kernel wakelock per name, not reference counted; 0 on success and -1 on
  failure. One difference: releasing a name that is already released returns 0, because the kernel keeps inactive
  wakelocks.
- Timing: every user of these libraries starts at least 1.4 s after `magiskd` (whose post-fs-data stage blocks init),
  so all of them load the replacements.
- The installer refuses unless both originals have the exact NevaOS 20261113 sha256. The post-fs-data script only
  mounts over a library that still links `android.system.suspend@1.0.so`.
- Services that can't use the sysfs interface (emservice, drk, audio HAL) still fail, exactly as before.

### Tests on the device
1. **Throwaway process** (test library loaded with `LD_PRELOAD` into `/system/bin/true`, root):
   - `acquire_wake_lock(1, "wlshim_test")` returned 0, and `/sys/power/wake_lock` listed `wlshim_test`.
   - `release_wake_lock` returned 0, and the lock was gone.
   - `uevent_init` returned 1, and `uevent_next_event` received a real `change@…/power_supply/battery` event.
     A registered native handler was called once; removing it returned 0, then -1.
   - The same wakelock tests passed for `libpower.so`.
2. **Live rild:** bind-mounted the replacement `libhardware_legacy.so` and ran `setprop ctl.restart ril-daemon`.
   - The new rild mapped the 10,016-byte replacement and logged `wlshim: using /sys/power/wake_lock`.
   - Within 30 s the kernel showed a `radio-interface` wakelock (16 activations, 507 ms). Before, it didn't exist.
   - rild stayed up, with no crash or tombstone.
   - Limit: the phone had no SIM, so SMS and call delivery while suspended weren't tested.

3. **Full boot with the module installed** (Magisk `--install-module`, reboot):
   - `wlshim.log`: both libraries mounted at post-fs-data.
   - Every user maps the replacement (checked by mapped file size): rild, display composer, ipacm and
     wpa_supplicant map the 10,016-byte `libhardware_legacy.so`; the sensors HAL maps the 7,504-byte `libpower.so`.
   - Zero `ISystemSuspend::getService() failed` lines. emservice now logs a single
     `wlshim: cannot open /sys/power/wake_lock` (no DAC access, as expected).
   - `radio-interface`: 21 activations in the first minute.
   - Display works. The composer's `HWC_UeventThread` is waiting in `poll` on its uevent netlink socket.
   - All 50 sensors are running.
   - No crashes or new tombstones.

## Suggested fix in the ROM
Either:
- Serve HIDL `android.system.suspend@1.0::ISystemSuspend` from the system side, as a small shim that forwards to the
  AIDL service. This fixes every vendor process, including those without sysfs access.
- Or ship a VNDK v30 APEX whose `libhardware_legacy.so`/`libpower.so` use AIDL ISystemSuspend (vendor processes
  would need `binder_call` to `system_suspend_server` and find on `system_suspend_service`), or use the sysfs
  fallback as this module does.
