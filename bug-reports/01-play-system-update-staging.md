# 01 — Google Play system updates can't stage ("updates temporarily unavailable")

**Severity:** High. No mainline (Google Play system) updates can install, so security fixes in modules are lost.

## Symptom
Settings → Security → Google Play system update downloads the train, then fails with
"updates temporarily unavailable". This had been happening for at least a week.

## Evidence
`pm get-stagedsessions` shows every attempt failing in apexd verification:
```
mainline_train_primary  isFailed = true
errorMsg = apexd verification failed : Couldn't create dm-device for name=com.android.extservices_0.apex
```
(The same error appears for `tzdata`, `resolv`, `rkpd`, `conscrypt` and others, depending on the train.)

## Root cause
On Android 17, apexd defaults to `apexd.config.use_fiemap=true`. In that mode it maps staged APEX files with
dm-linear over the raw userdata block device (via fiemap), instead of using loop devices.

On this device `/data` is mounted **directly** on `/dev/block/sda36` (f2fs), with no device-mapper layer in between.
The kernel therefore won't let apexd claim the block device for dm-linear (`EBUSY`), and dm-device creation fails.
Stock Fold5 has `/data` on dm-default-key, so it never hits this.

The setting must also be the same at **staging** and at **boot activation**. If you set it only at runtime,
staging succeeds (files go to `/data/app-staging/session_*`). But at boot apexd reads the default (fiemap) mode,
looks in `/data/apex/images`, and fails with `APEX activation failed. Error: No apex found in session`.

## Fix (tested)
Set the property before apexd starts, for example in an init `.rc`:
```
on early-init
    setprop apexd.config.use_fiemap false
```
Locally this is in `attachments/neva-fixes.rc`, added as a Magisk `overlay.d` file in the boot image.
In the ROM it belongs in an init file or `build.prop`/`vendor.prop`. The property has the SELinux label
`apexd_config_prop`, and `setprop` from shell silently fails, so init or a prop file is required.

After the fix: staging succeeds (`markStagedSessionReady`, Finsky `STAGED_READY`). Activation uses the same loop
mode, and train 373588000 applied successfully once 02 and 03 were also fixed.

## Note
Fixing only this one makes things **worse**: Play can then stage trains, and each one bootloops until apexd rolls it
back (see 02 and 03). Ship 01, 02 and 03 together.
