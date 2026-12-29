# NevaOS (Galaxy Z Fold3) — bug reports with fixes

These reports were written against the NevaOS 20261113 release, before this fork existed. The fixes are applied
on a rooted phone (Magisk modules and a boot image overlay); [INSTALL.md](INSTALL.md) explains how. Fixes 01–07,
10 and 11 are now also built into the port engine: see [Fixes in the engine](#fixes-in-the-engine).

Environment for every report below:

| | |
|---|---|
| Device | Galaxy Z Fold3, SM-F926B (q2q, Snapdragon 888 / lahaina) |
| ROM | NevaOS, build date 20261113 (`ro.neva.build_date`), system from Z Fold5 F946BTBU7HZIK (Android 17, SDK 37), system SPL 2026-10-05 |
| Vendor / kernel | F926BXXSJJZH3, kernel 5.4.274-qgki, vendor SPL 2026-08-05 |
| Root | Magisk 31.1 |

Every fix has been tested on this device. Each report gives the symptom, the evidence, the root cause, the local fix
and a suggested fix in the ROM itself. Fix files are in `attachments/`.

| # | Report | Severity | Status of local fix |
|---|---|---|---|
| 01 | [Google Play system updates can't stage ("updates temporarily unavailable")](01-play-system-update-staging.md) | High | Fixed (boot overlay) |
| 02 | [After a Tethering update, system_server crashes: bpfloader hard-codes BPF map layouts](02-bpfloader-hardcoded-maps.md) | Critical (bootloop + rollback) | Fixed (replacement loader) |
| 03 | [After a Tethering update, system_server crashes: netd's DNS resolver is pinned in /system](03-netd-resolver-pinned.md) | Critical (bootloop + rollback) | Fixed (bind mounts) |
| 04 | [ISehSem AIDL HAL retry loop (~10,000 times/hour)](04-isehsem-retry-loop.md) | Medium (battery, log spam) | Fixed (Magisk module) |
| 05 | [qccsyshal HAL never started, retry loop (~10,000 times/hour)](05-qccsyshal-retry-loop.md) | Medium (battery, log spam) | Fixed (Magisk module) |
| 06 | [neva_bootlog debug logger runs forever in user builds](06-neva-bootlog-always-on.md) | Low–Medium | Fixed (boot overlay) |
| 07 | [neva_apex_ringbuf_shim.rc: init rejects `$?`, debug step never runs](07-ringbuf-shim-rc-syntax.md) | Low | Not fixed (cosmetic) |
| 08 | [AuthFramework can't install: Settings declares Samsung Pass permission (-112)](08-authfw-duplicate-permission.md) | Low–Medium | Workaround only |
| 09 | [Cover-screen touch: framework writes `tsp2/enabled`, which the Fold3 kernel doesn't have](09-cover-tsp-enabled-missing.md) | Low (log noise) | Not needed (optional log silencing) |
| 10 | [Vendor wakelocks always fail: VNDK v30 libraries need the removed HIDL ISystemSuspend](10-vendor-wakelocks-hidl-suspend.md) | Medium (delayed SMS/calls possible) | Fixed (Magisk module) |
| 11 | [Cover screen flashes after every boot: Fold3 composer applies the main screen's hs_mode to the cover](11-cover-screen-hs-mode-flashing.md) | Medium (visible flashing) | Fixed (same module, v1.1) |
| 12 | [Battery health collector reads `batt_*_vchg`, which the Fold3 kernel doesn't have](12-bsoh-missing-vchg-nodes.md) | Low (only while charging) | Not needed |
| 13 | [NevaOS `SamsungPropsHooks` can't change `Build.MODEL` for the Samsung Camera](13-samsungpropshooks-static-final.md) | Low (EXIF says SM-F946B; camera works) | Not fixed (fix may not be wanted) |
| 14 | [32 charger wakeup sources lack the `sysfs_wakeup` label](14-charger-wakeup-sources-unlabeled.md) | Low (stats only; likely stock vendor bug) | Not needed |
| 15 | [system_server WTF loop at boot while DropBox isn't started yet](15-dropbox-wtf-loop-at-boot.md) | Low (under 1 s per boot) | Not needed |
| 16 | [Battery deterioration popup can never fire: BatteryService reads `/efs/FactoryApp/bsoh`, which the Fold3 doesn't have](16-bsoh-deterioration-efs-missing.md) | Low (no worn-battery warning; log noise) | Not fixed |

With fixes 01–03 in place, Google Play system update train 373588000 (Tethering 373511120) installed and booted
normally. Without them, every train either fails to stage or bootloops and is rolled back by apexd.

## Fixes in the engine

These fixes are built into the ROM. NevaOS 1.0.1 (build 20261229) was tested with them on a Fold3 without the Magisk
modules or the boot overlay. 02, 03, 05, 06, 10 and 11 were confirmed active, and no 04 retry loop was seen. Two gaps:

- 01: the setting is active, but no new Play system update was available to install, so staging one is untested.
- 07: `/cache/neva/shim-cmp.txt` still isn't written. It's only a diagnostic; the shim itself is mounted.

The "Same as tested?" column compares each one with the phone-side version (Magisk module or boot overlay).

| # | Where | What it does | Same as tested? |
|---|---|---|---|
| 01 | `modules/neva_fixes` (appended to `init.rc`) | `setprop apexd.config.use_fiemap false` on early-init | Yes: same lines, same place (Magisk also appended the overlay to `init.rc`) |
| 02 | `modules/core_boot` | Installs `bin/nevabpf` as `/system/bin/bpfloader` instead of `bin/bpffake`. Source and build script: `modules/core_boot/src/nevabpf/` | Yes: same binary as `nevaos-nevabpf-v1.1.zip` (SHA-256 `b3c9d947…`) |
| 03 | `modules/neva_fixes` (appended to `init.rc`) | Bind-mounts the active Tethering module's resolver and DoH libraries over `/system/lib64` on `load-bpf-programs`; adds the two empty DoH mount points | Yes: same lines; the mount points move from the Magisk module into `/system` |
| 04 | `modules/neva_fixes` | Copies `libsec_semHal.so` over `libsec_semAidl.so` (lib64 and lib) | Yes |
| 05 | `modules/neva_fixes` (`/system_ext/etc/init/neva_qccsyshal.rc`) | Starts `qccsyshal@1.2-service` as an init service (`class hal`, user/group system, domain `vendor_qccsyshal_qti`) that declares the `IQccsyshal/qccsyshal` interface | No: the tested fix started it from a Magisk script with `runcon`. Same user and domain, but now init starts and restarts it |
| 06 | `modules/neva_fixes` (appended to `init.rc`) | Stops `neva_bootlog` at `sys.boot_completed=1` | No: the tested overlay stopped it at once. The engine keeps it during boot, so `pull_boot_log.sh` can still debug a boot that fails |
| 07 | `modules/core_boot` | The shim diagnostic uses `&& echo 0 … \|\| echo 1 …` instead of `echo $?` | No, and it still doesn't work: on 1.0.1 the result file isn't written |
| 10 | `modules/neva_fixes` (appended to `init.rc`) | Installs the shims from `bin/wlshim/` to `/system/lib64/neva_wlshim/` and bind-mounts them over the VNDK v30 libraries on post-fs-data. Source: `modules/core_boot/src/wlshim/` | Mostly: same binaries and the same trigger. The Magisk version also checked the originals' SHA-256 before mounting; init can't, so the mounts are unconditional |
| 11 | `modules/neva_fixes` (appended to `init.rc`) | Init property triggers set `persist.sys.sf.hs_mode` back to 3 whenever it becomes 0, 1 or 2 | No: the tested fix was a `resetprop -w` watcher loop. Same effect, but values other than 0–2 aren't caught |

Not built in: 08 (AuthFramework is removed on purpose by the `knox` debloat list in `config.json`, and Samsung
Pass can't authenticate on a tripped Knox fuse anyway), 13 (the fix may not be wanted) and 16 (no tested fix).
09, 12, 14 and 15 need no fix.

## Attachments
- `neva-fixes.rc` — the init overlay used for 01, 03 and 06 (installed as Magisk `overlay.d` in the boot image).
- `nevabpf/` — source of the replacement BPF loader (02), plus the tools used to analyse the original loader
  (`emu_bpfloader.py` runs it in a CPU emulator and logs every syscall; `btfmaps.py` reads BTF `.maps` from BPF objects).
  `nevabpf/neva_bpfloader.original` is NevaOS's own loader (the input to `emu_bpfloader.py`), and
  `nevabpf/test-results/` holds the BPF layout dumps used to validate the replacement.
- `nevaos-nevabpf-v1.1.zip` — Magisk module: the loader plus empty placeholders used by 03.
- `nevaos-fold3-halfix.zip`, `halfix-service.sh`, `halfix-sepolicy.rule` — Magisk module for 04 and 05.
  The zip isn't in this repository because it contains Samsung's `libsec_semHal.so`.
- `nevaos-wlshim-v1.1.zip` — Magisk module for 10 and 11. Source and build script in `wlshim/` (`module/` is the unpacked zip).
