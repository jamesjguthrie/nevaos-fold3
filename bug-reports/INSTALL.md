# Installing the fixes on NevaOS 20261113

These fixes make Google Play system updates work on NevaOS for the Fold3, and stop several background
problems that drain the battery. The full analysis of each problem is in [the bug reports](README.md).
This page explains how to install the fixes on a phone that already runs the NevaOS 20261113 release, using Magisk
and a boot image overlay. A ROM built from this repo already includes fixes 01–07, 10 and 11, so it doesn't need
them. If you flash such a build over a phone that has them, remove the Magisk modules (see [Undo](#undo)).

| # | Problem | Fix | Needed? |
|---|---|---|---|
| 01 | Google Play system updates fail with "updates temporarily unavailable" | Boot image overlay | Yes |
| 02 | After a Play system update the phone bootloops ("Cannot open ingress discard map") | Magisk module `nevaos-nevabpf-v1.1.zip` | Yes |
| 03 | After a Play system update the phone bootloops (DNS resolver) | Boot image overlay + the module from 02 | Yes |
| 04 | ISehSem HAL retry loop (~10,000 times/hour) | Magisk module `nevaos-fold3-halfix.zip` | Recommended |
| 05 | qccsyshal HAL retry loop (~10,000 times/hour) | Same module as 04 | Recommended |
| 06 | `neva_bootlog` debug logger never stops | Boot image overlay | Comes with 01 |
| 07 | Broken debug command in `neva_apex_ringbuf_shim.rc` | None (harmless) | No |
| 08 | Samsung AuthFramework can't install | `nevaos-authfw.zip` (not in this repo) | Usually not (see step 6) |
| 09 | Cover-screen touch `tsp2/enabled` write errors (log noise only) | Optional: `setprop log.tag.FileReal S` | No |
| 10 | Vendor services (rild, sensors HAL) can't take wakelocks | Magisk module `nevaos-wlshim-v1.1.zip` | Recommended |
| 11 | Cover screen flashes (gamma/brightness) after every boot | Same module as 10 (v1.1) | Recommended |
| 12 | Battery health collector reads missing `batt_*_vchg` files every second while charging | None | No |
| 13 | NevaOS's camera model spoof fails (photos tagged SM-F946B; camera works) | None | No |
| 14 | Charger wakeup sources can't be read by the suspend service (stats only) | None | No |
| 15 | Short WTF loop in system_server at boot (DropBox not started yet) | None | No |
| 16 | Battery "deteriorated" warning can never appear (Fold5 code reads a battery-health file the Fold3 doesn't have) | None | No |

All files are in [`attachments/`](attachments/), except `nevaos-fold3-halfix.zip` and `nevaos-authfw.zip`. Those contain
Samsung files, so they aren't in this repository.

> **Warning: install 01, 02 and 03 together, in the order below.**
> The overlay alone (01) lets Play stage updates, but without 02 and 03 every update bootloops the phone about
> 4 times before Android rolls it back. Install the Magisk module (step 3) **before** the boot overlay (step 4),
> and don't start a Play system update until step 5.

## 1. Check that this is for you

Everything here was tested on one setup only:

| | |
|---|---|
| Device | Galaxy Z Fold3, SM-F926B |
| ROM | NevaOS, build date 20261113 |
| Root | Magisk 31.1 |

Check your phone (with USB debugging on):

```sh
adb shell getprop ro.boot.em.model          # must start with SM-F926
adb shell getprop ro.neva.build_date        # tested: 20261113
adb shell su -c 'sha256sum /system/bin/bpfloader'
#   tested: d8625fa20505a629c888658f2166f28d9997b8ad837e791b95d17e280168055c
```

If the model doesn't match, stop. If the build date or the `bpfloader` hash is different, your NevaOS build may
already fix these problems or may differ in other ways. Read the bug reports first. The nevabpf module refuses
to install when the hash doesn't match.

You need: Magisk installed, `adb` on your computer, and Samsung's Odin tool for emergency recovery.

## 2. Back up your boot image

Your current boot image is the one Magisk patched. Save a copy before changing it:

```sh
adb shell su -c 'dd if=/dev/block/by-name/boot of=/sdcard/boot-backup.img'
adb pull /sdcard/boot-backup.img
```

Keep `boot-backup.img` on your computer. It's how you undo step 4 (see [Undo](#undo)).

## 3. Install the Magisk modules

In the Magisk app, go to **Modules → Install from storage** and install:

1. `nevaos-nevabpf-v1.1.zip` (fix 02, and the placeholders fix 03 needs). Required.
2. `nevaos-fold3-halfix.zip` (fixes 04 and 05). Optional but recommended.
3. `nevaos-wlshim-v1.1.zip` (fixes 10 and 11). Optional but recommended.

Reboot. Then check that the loader worked:

```sh
adb shell su -c 'cat /data/adb/modules/nevaos_nevabpf/nevabpf.log'
```

Expect a line like `done: 60 maps, 31 programs pinned ... 1 failed`. The one failure is `blocked_ports_map`, and
NevaOS's own loader can't create it either. Check that Wi-Fi and mobile data still work.

If you installed `nevaos-wlshim-v1.1.zip`, check that both shim libraries are mounted and that RIL now holds its
wakelock:

```sh
adb shell su -c 'cat /data/adb/modules/nevaos_wlshim/wlshim.log'                  # both libraries "mounted"
adb shell su -c 'dumpsys suspend_control_internal | grep radio-interface'      # didn't exist before
```

The cover screen should also stop flashing after a reboot (fix 11).

## 4. Add the boot overlay (fixes 01, 03, 06)

`neva-fixes.rc` goes into the boot image's ramdisk as a Magisk `overlay.d` file. Magisk adds it to `init.rc` at boot.
This uses Magisk's own `magiskboot` tool on the phone:

```sh
adb push attachments/neva-fixes.rc /data/local/tmp/
adb shell
su
mkdir -p /data/local/tmp/bootfix && cd /data/local/tmp/bootfix
dd if=/dev/block/by-name/boot of=boot.img
/data/adb/magisk/magiskboot unpack boot.img
/data/adb/magisk/magiskboot cpio ramdisk.cpio \
  "mkdir 0750 overlay.d" \
  "add 0644 overlay.d/neva-fixes.rc /data/local/tmp/neva-fixes.rc"
/data/adb/magisk/magiskboot repack boot.img new-boot.img
dd if=new-boot.img of=/dev/block/by-name/boot
reboot
```

Check each command's output before running the next. In particular, don't run the last `dd` if `unpack` or
`repack` printed an error. (`overlay.d` usually exists already in a Magisk ramdisk; `mkdir` on it is harmless.)

After the reboot:

```sh
adb shell getprop apexd.config.use_fiemap      # false   (fix 01)
adb shell getprop init.svc.neva_bootlog        # stopped (fix 06)
adb shell su -c 'cat /data/adb/modules/nevaos_nevabpf/nevabpf.log'
```

For fix 03, the last part of `nevabpf.log` lists `libnetd_resolv.so`: its `dev`/`inode` should match the
`module:` side, which means it's bind-mounted from the Tethering module. Before your first Play update the two
DoH libraries don't exist in the module, so they show as 0-byte placeholders. That's expected.

**Note:** updating Magisk with "Direct install", re-rooting, or flashing a NevaOS update replaces the boot image
and removes the overlay. Repeat this step afterwards.

## 5. Run the Google Play system update

Go to **Settings → Security → Google Play system update** and install the update. The phone may show
"Optimising apps" once after the reboot; that's normal. Then check:

```sh
adb shell pm get-stagedsessions   # the latest session should show isApplied = true
```

The Google Play system update date in Settings should now be newer. After the update, `nevabpf.log` should show
the DoH libraries with the same `dev`/`inode` as the module.

If the phone reboots several times in a row and the update is then reported as failed, apexd rolled it back
on its own. Check that steps 3 and 4 both verified correctly before trying again.

## 6. Optional: AuthFramework (fix 08)

`nevaos-authfw.zip` installs Samsung's AuthFramework as a system app so Samsung Pass stops failing to install it.
It contains Samsung's own app, so it isn't in this public repo: build the same layout from
[report 08](08-authfw-duplicate-permission.md) if you need it.
**On a rooted phone this has little use:** the Knox fuse is tripped, so Samsung Pass and Wallet still can't
authenticate. Install it only if you have a specific reason. Read its `README.txt` first, and after installing,
reinstall Pass, Pass Autofill and Wallet (`adb install -r`) so they get the `FIDO_CLIENT` permission.

## 7. Check the HAL fixes (04, 05)

If you installed `nevaos-fold3-halfix.zip`, after a few minutes of use:

```sh
adb logcat -d | grep -cE "ISehSem|qccsyshal"   # should stay near 0
```

## 8. Optional: list both maintainers in Settings

This isn't a fix. It renames "NevaOS maintainer" to "NevaOS maintainers" in Settings → NevaOS Settings and lists
James Guthrie (@jamesjguthrie) below Anh Vinh. The module contains Samsung's Settings app, so it isn't in the repo:
build it from your own phone with root over adb, then install it:

```sh
attachments/maintainers/build.sh        # writes maintainers/nevaos-maintainers.zip
adb push attachments/maintainers/nevaos-maintainers.zip /data/local/tmp/
adb shell su -c 'magisk --install-module /data/local/tmp/nevaos-maintainers.zip' && adb reboot
```

The module refuses to install unless `SecSettings.apk` is the NevaOS 20261113 one it was made for. A NevaOS update
with a new Settings app needs the module rebuilt. Don't share the built zip publicly, because it contains Samsung's app.

## Undo

**Magisk modules:** disable or remove them in the Magisk app. If the phone won't boot, start Android in safe mode
(hold Volume Down during boot), which disables all modules. Or, with root over adb:

```sh
adb shell su -c 'touch /data/adb/modules/nevaos_nevabpf/remove' && adb reboot
adb shell su -c 'touch /data/adb/modules/nevaos_fold3_halfix/remove' && adb reboot
adb shell su -c 'touch /data/adb/modules/nevaos_wlshim/remove' && adb reboot
adb shell su -c 'touch /data/adb/modules/nevaos_maintainers/remove' && adb reboot
```

**Boot overlay:** write your backup back:

```sh
adb push boot-backup.img /data/local/tmp/
adb shell su -c 'dd if=/data/local/tmp/boot-backup.img of=/dev/block/by-name/boot' && adb reboot
```

Magisk's "Direct install" also removes the overlay, because it re-patches the boot image from Magisk's stored copy.

If the phone doesn't boot at all, copy `boot-backup.img` to a file named `boot.img`, put it in a tar archive
(`tar -cf boot-backup.tar boot.img`) and flash that in the AP slot with Odin from Download Mode.

## Files

- [`README.md`](README.md): one report per problem with evidence, root cause, the tested fix and a suggested fix for
  the ROM.
- [`attachments/`](attachments/): the Magisk modules, the boot overlay and the source of the replacement BPF
  loader (`nevabpf/`) and the wakelock shims (`wlshim/`), with the tools and test results used to build and check
  them. `maintainers/` has the scripts that build the optional maintainers module (step 8).
