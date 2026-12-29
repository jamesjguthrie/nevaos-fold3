# 05 — qccsyshal HAL never started, retry loop (~10,000 times/hour)

**Severity:** Medium. Same cost as 04. The Qualcomm GPS-assist daemon (`xtra-daemon`) also can't use the HAL.

## Symptom / evidence
```
W HidlServiceManagement: Waited one second for vendor.qti.hardware.qccsyshal@1.0::IQccsyshal/qccsyshal
I hwservicemanager: Since vendor.qti.hardware.qccsyshal@1.0::IQccsyshal/qccsyshal is not registered,
   trying to start it as a lazy HAL ...
E init: Control message: Could not find 'vendor.qti.hardware.qccsyshal@1.0::IQccsyshal/qccsyshal'
   for ctl.interface_start from pid: ... (/system/system_ext/bin/hwservicemanager)
```
That's about 10,000 per 72 minutes. The requests come from `xtra-daemon`.

## Root cause
The binary ships in the ROM with the correct SELinux exec label:
```
-rwxr-xr-x root shell u:object_r:vendor_qccsyshal_qti_exec:s0  /system_ext/bin/qccsyshal@1.2-service
```
But **no init `.rc` file starts it**, either as a normal service or as a lazy `interface` service.
hwservicemanager asks init to start it on demand, init has no service that declares the interface, and the loop
repeats forever.

## Fix (tested)
The Magisk module `attachments/nevaos-fold3-halfix.zip` starts it at late_start from `service.sh`
(`attachments/halfix-service.sh`). It runs as user `system` in the HAL's own domain:
```
busybox setuidgid system /system/bin/runcon u:r:vendor_qccsyshal_qti:s0 /system_ext/bin/qccsyshal@1.2-service
```
It retries 3 times and leaves the service alone if something else already started it. It needs a small rule so
Magisk's domain can transition into the HAL's domain (`attachments/halfix-sepolicy.rule`).

Result: zero retries. The service runs as `u:r:vendor_qccsyshal_qti:s0` and registers `IQccsyshal/qccsyshal`.

## Suggested ROM fix
Add an init rc in `/system_ext/etc/init/`. The service and interface names here are inferred from the log above,
so check them against the binary:
```
service vendor.qccsyshal-1-2 /system_ext/bin/qccsyshal@1.2-service
    class hal
    user system
    group system
    interface vendor.qti.hardware.qccsyshal@1.0::IQccsyshal qccsyshal
```
Also add the matching interface versions (1.0–1.2) to the interface list and the VINTF manifest, if they're not
already there.
