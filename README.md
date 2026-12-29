# NevaOS Fold 3
![andr](https://img.shields.io/badge/android-17-orange)
![one](https://img.shields.io/badge/OneUI-9.0-blue)
![boot](https://img.shields.io/badge/status-booting-brightgreen)

Android 17 (One UI 9) ROM porting engine for Samsung Galaxy Z Fold 3 (`SM-F926B`, `q2q`, Linux kernel 5.4) ported from Samsung Galaxy Z Fold 5 (`SM-F946B`, `q5q`).

## About this fork

NevaOS was created by Anh Vinh (@ping2109official), who has since left the project and released the source code.
This repository is an independent fork maintained by James Guthrie (@jamesjguthrie). It's detached from the
original repository: changes are made here only, and nothing is sent upstream.

The history up to commit `97ae658` (13 November 2026) is the original developer's work. That's also the date of the
NevaOS 20261113 release.

## Why?
Well, starting from OneUI 8, Samsung has removed the ability to enable OEM unlocking, which essentially kills Bootloader Unlocking on Samsung devices that run it. Fortunately, Z Fold 3 is the newest Fold to NOT be updated to OneUI 8 officially, which opens the door for countless possibilities for ported OneUI ROMs in the future.

## Fixes from before the fork

Before this fork, we ran the NevaOS 20261113 release on a Fold3 and tracked down 16 problems. The biggest was that
**Google Play system updates never installed**: they failed to stage, and once that was fixed, every update
bootlooped the phone until Android rolled it back.

Each report in [`bug-reports/`](bug-reports/) gives the evidence, the root cause and a fix tested on the phone.
[`bug-reports/INSTALL.md`](bug-reports/INSTALL.md) explains how to install the fixes on a rooted phone.

| # | Problem | Fix |
|---|---|---|
| 01 | Google Play system updates fail with "updates temporarily unavailable" | Boot image overlay |
| 02 | After a Play system update the phone bootloops ("Cannot open ingress discard map") | Replacement BPF loader (Magisk module) |
| 03 | After a Play system update the phone bootloops (old DNS resolver pinned in `/system`) | Boot image overlay + the module from 02 |
| 04 | ISehSem HAL retry loop (~10,000 times an hour) | Magisk module |
| 05 | qccsyshal HAL retry loop (~10,000 times an hour) | Same module as 04 |
| 06 | `neva_bootlog` debug logger never stops | Boot image overlay |
| 08 | Samsung AuthFramework can't install | Workaround: install it as a system app |
| 10 | Vendor services (rild, sensors HAL) can't take wakelocks | Magisk module (wakelock shims) |
| 11 | Cover screen flashes after every boot | Same module as 10 |

Reports 07, 09 and 12–16 describe smaller problems, mostly log noise, with no fix on the phone.

Fixes 01, 02 and 03 only work together. With 01 alone, Play can stage updates, but each one bootloops the phone
about 4 times before Android rolls it back. With all three, Google Play system update train 373588000 installed and
booted normally.

Fixes 01–07, 10 and 11 are now built into the engine, so a ROM built from this repo doesn't need the Magisk
modules or the boot overlay. [`bug-reports/README.md`](bug-reports/README.md#fixes-in-the-engine) says where each
fix lives and how it differs from the tested version. The phone-side fixes in
[`bug-reports/INSTALL.md`](bug-reports/INSTALL.md) are still there for phones on the 20261113 release.

## Firmware base

| | Build | Security patch |
|---|---|---|
| System (Fold 5) | `F946BXXS7HZL2`, Android 17 / One UI 9.0 | 2026-12-05 |
| Vendor and kernel (Fold 3) | `F926BXXSJJZH3`, kernel 5.4.274 | 2026-08-05 |

The 20261113 release used Fold 5 build `F946BTBU7HZIK` (2026-10-05). NevaOS 1.0.1 (build
20261229) was the first ROM on the `F946BXXS7HZL2` base to boot on a Fold3.

Settings shows the system's patch date. Kernel, driver and other vendor fixes newer than August 2026 are **not**
included: they come from the Fold 3 firmware, and Samsung has stopped updating it.

## vbmeta

The ROM needs a `vbmeta` with verification disabled. It isn't flashed by the TWRP zip: on the Fold3 that partition is
write-protected outside Download mode. TWRP needs the same `vbmeta`, so if you installed TWRP with its `vbmeta.img`
you already have it. The installer checks it and warns you if it isn't disabled.

## Requirements

- macOS on Apple Silicon. The build tools in `bin/` are macOS arm64 binaries.
- Python 3.10+
- Homebrew packages: `brew install lz4 erofs-utils libsepol sevenzip openjdk`
- About 40 GB of free disk space, not counting the firmware zips. The Fold 5 `super.img` and its unpacked partitions
  exist side by side for a while.
- A case-sensitive volume is recommended. On a case-insensitive one, Android files such as `libpsi.so` and
  `libPSI.so` collide (the engine warns about this).
- Stock Fold 3 (`SM-F926B`) and Fold 5 (`SM-F946B`) firmware zips in `input/`. The engine finds them by the model
  number in the file name (`F926` and `F946`).

## Quick Start

```bash
# Interactive: resume or clean build, then choose the packaging
./neva.sh

# Non-interactive
./neva.sh --clean --zip      # fresh build, TWRP flashable zip (the default format)
./neva.sh --package          # Odin TAR + TWRP/Fastboot zip
./neva.sh --img              # .img files only
./neva.sh --status           # show which stages are done

# Or run one stage directly with python
python3 port_engine.py --format img --step build_super
```

Output goes to `output/` and intermediate files to `work/`. The engine records each finished stage in
`.neva_checkpoint.json`, so running it again resumes where it stopped. `./neva.sh --help` lists every option.

## Repository layout

| Path | Contents |
|---|---|
| `neva.sh` | Front end: checks dependencies, sets the build date, asks for the build options |
| `port_engine.py` | The porting engine: firmware extraction, patching, repacking, `super.img`, `vendor_boot` and packaging |
| `config.json` | Device definitions, partition sizes and debloat lists |
| `neva_info.json` | ROM name, version, build type, build date and maintainer |
| `modules/` | Patch modules: debloat, props, Fold 3 hardware, signature, core boot, system hooks, bug-report fixes, Bluetooth, Settings |
| `bin/` | Prebuilt tools for the Mac, plus Android binaries for the ROM and its flashable zip |
| `security/` | Signing keys (AOSP test keys) |
| `assets/` | Emoji fonts, and a capability shim that lets Android 17's zygote run on the 5.4 kernel |
| `pull_boot_log.sh` | Pulls and filters a boot log from the phone over adb (in TWRP or during boot) |
| `bug-reports/` | Bug reports and tested fixes from before the fork (see above) |
