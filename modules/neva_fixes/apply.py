#!/usr/bin/env python3
"""
NevaOS bug-report fixes.

Builds into the ROM the fixes that were first tested on a NevaOS 20261113 phone as Magisk
modules and a boot image overlay. Each block names its report in bug-reports/.

  01  apexd.config.use_fiemap=false, so Google Play system updates can stage
  03  netd loads the active Tethering module's DNS resolver (and its DoH libraries)
  04  libsec_semAidl.so -> HIDL client, ending the ISehSem retry loop
  05  start the qccsyshal HAL that nothing started, ending its retry loop
  06  stop the neva_bootlog debug logger once boot completes
  10  wakelock shims over the VNDK v30 libhardware_legacy.so / libpower.so
  11  keep persist.sys.sf.hs_mode at 3 so the cover screen stops flashing

Fix 02 (nevabpf loader) and fix 07 (init "$?" syntax) are in modules/core_boot.

The init actions are appended to init.rc, where the tested overlay ended up too (Magisk appends
overlay.d scripts to init.rc). init.rc is parsed before /system/etc/init/*.rc, so the
load-bpf-programs mounts (03) run before netbpfload.rc starts netd, and the post-fs-data mounts
(10) run before any HAL that loads the VNDK v30 libraries.
"""

import shutil
from pathlib import Path

BEGIN = "# >>> NEVA bug-report fixes (modules/neva_fixes) >>>"
END = "# <<< NEVA bug-report fixes <<<"

TETHERING_LIB64 = "/apex/com.android.tethering/lib64"
RESOLV_LIBS = ("libnetd_resolv.so", "libresolvrs_doh_ffi.so", "libresolvrs_doh_ffi_q24.so")
# Empty placeholders: a bind mount needs an existing target on read-only /system. On the built-in
# Tethering module the DoH libraries don't exist, so those mounts fail harmlessly.
DOH_PLACEHOLDERS = RESOLV_LIBS[1:]

VNDK30_LIB64 = "/apex/com.android.vndk.v30/lib64"
WLSHIM_DIR = "/system/lib64/neva_wlshim"
WLSHIM_LIBS = ("libhardware_legacy.so", "libpower.so")

QCCSYSHAL_BIN = "system_ext/bin/qccsyshal@1.2-service"


def init_rc_block():
    resolv_mounts = "".join(
        f"    mount none {TETHERING_LIB64}/{lib} /system/lib64/{lib} bind\n" for lib in RESOLV_LIBS
    )
    wlshim_mounts = "".join(
        f"    mount none {WLSHIM_DIR}/{lib} {VNDK30_LIB64}/{lib} bind\n" for lib in WLSHIM_LIBS
    )
    hs_mode = "".join(
        f"on property:persist.sys.sf.hs_mode={v}\n    setprop persist.sys.sf.hs_mode 3\n\n" for v in (0, 1, 2)
    )
    return (
        f"{BEGIN}\n"
        "# 01: /data is mounted directly on the raw userdata partition (no device-mapper layer), so\n"
        "#     apexd's default fiemap/dm-linear staging can't claim it and Google Play system updates\n"
        "#     fail. Use loop devices. Must be set before apexd starts, so staging and boot\n"
        "#     activation use the same mode.\n"
        "on early-init\n"
        "    setprop apexd.config.use_fiemap false\n"
        "\n"
        "# 03: netd loads the DNS resolver from /system/lib64, a copy of the built-in Tethering\n"
        "#     module's. Use the active module's resolver and DoH libraries instead, so they match\n"
        "#     system_server after a Play system update. Runs before netbpfload.rc starts netd.\n"
        "on load-bpf-programs\n"
        f"{resolv_mounts}"
        "\n"
        "# 06: the boot logger exists to debug boots that fail; stop it once boot succeeds.\n"
        "on property:sys.boot_completed=1\n"
        "    stop neva_bootlog\n"
        "\n"
        "# 10: the Fold3's Android 11 vendor services take wakelocks through HIDL ISystemSuspend,\n"
        "#     which Android 17 doesn't serve, so rild, the sensors HAL and others never hold one.\n"
        "#     These shims take the same wakelocks through /sys/power/wake_lock.\n"
        "on post-fs-data\n"
        f"{wlshim_mounts}"
        "\n"
        "# 11: the Fold3 display composer applies hs_mode to both panels. With the main screen's\n"
        "#     value (1, HS) the cover idles in 60HS and swaps gamma tables on every refresh-rate\n"
        "#     change. 3 (PHS) stops that; the main panel has no PHS modes and stays on HS.\n"
        f"{hs_mode}"
        f"{END}\n"
    )


def apply(context):
    fs_dir = Path(context["fs_dir"])
    base_dir = Path(context["base_dir"])
    bin_dir = base_dir / "bin"
    logger = context["logger"]

    logger.info("Applying bug-report fixes (bug-reports/)...")

    sys_root = fs_dir / "system" / "system"
    if not sys_root.exists():
        sys_root = fs_dir / "system"
    lib64 = sys_root / "system/lib64"
    ok = True

    # ---------------------------------------------------------------- init.rc (01, 03, 06, 10, 11)
    main_init_rc = sys_root / "system/etc/init/hw/init.rc"
    if main_init_rc.exists():
        text = main_init_rc.read_text(encoding="utf-8", errors="ignore")
        start = text.find(BEGIN)
        if start != -1:
            end = text.find(END, start)
            if end == -1:
                logger.warn("  [!] init.rc has the fixes' start marker but no end marker; not touching it")
                ok = False
                text = None
            else:
                text = text[:start].rstrip("\n") + "\n" + text[end + len(END):].lstrip("\n")
        if text is not None:
            text = text.rstrip("\n") + "\n\n" + init_rc_block()
            main_init_rc.write_text(text, encoding="utf-8")
            logger.success("  [-] Appended fixes 01, 03, 06, 10 and 11 to init.rc")
    else:
        logger.warn("  [!] init.rc not found; fixes 01, 03, 06, 10 and 11 not applied")
        ok = False

    # ---------------------------------------------------------------- 03: DoH placeholders
    if lib64.exists():
        for name in DOH_PLACEHOLDERS:
            p = lib64 / name
            if not p.exists():
                p.write_bytes(b"")
                p.chmod(0o644)
        logger.success("  [-] Added DoH library mount points to /system/lib64 (fix 03)")

    # ---------------------------------------------------------------- 04: ISehSem -> HIDL client
    sem_done = 0
    for sub in ("lib64", "lib"):
        hal = sys_root / "system" / sub / "libsec_semHal.so"
        aidl = sys_root / "system" / sub / "libsec_semAidl.so"
        if hal.exists() and aidl.exists():
            shutil.copyfile(hal, aidl)
            aidl.chmod(0o644)
            sem_done += 1
    if sem_done:
        logger.success(f"  [-] Replaced libsec_semAidl.so with the HIDL client libsec_semHal.so ({sem_done} ABIs, fix 04)")
    else:
        logger.warn("  [!] libsec_semAidl.so / libsec_semHal.so not found; fix 04 not applied")

    # ---------------------------------------------------------------- 05: start qccsyshal
    if (sys_root / QCCSYSHAL_BIN).exists():
        rc = sys_root / "system_ext/etc/init/neva_qccsyshal.rc"
        rc.parent.mkdir(parents=True, exist_ok=True)
        rc.write_text(
            "# Bug report 05: the ROM ships qccsyshal@1.2-service but no init script starts it, so\n"
            "# hwservicemanager asks init to start it ~10,000 times an hour (requests from xtra-daemon).\n"
            "service neva_qccsyshal /system_ext/bin/qccsyshal@1.2-service\n"
            "    class hal\n"
            "    user system\n"
            "    group system\n"
            "    seclabel u:r:vendor_qccsyshal_qti:s0\n"
            "    interface vendor.qti.hardware.qccsyshal@1.0::IQccsyshal qccsyshal\n",
            encoding="utf-8",
        )
        rc.chmod(0o644)
        logger.success("  [-] Added system_ext/etc/init/neva_qccsyshal.rc (fix 05)")
    else:
        logger.warn(f"  [!] /{QCCSYSHAL_BIN} not found; fix 05 not applied")

    # ---------------------------------------------------------------- 10: wakelock shims
    src_dir = bin_dir / "wlshim"
    if all((src_dir / lib).exists() for lib in WLSHIM_LIBS):
        dst_dir = lib64 / "neva_wlshim"
        dst_dir.mkdir(parents=True, exist_ok=True)
        dst_dir.chmod(0o755)
        for lib in WLSHIM_LIBS:
            shutil.copyfile(src_dir / lib, dst_dir / lib)
            (dst_dir / lib).chmod(0o644)
        logger.success("  [-] Installed wakelock shims to /system/lib64/neva_wlshim (fix 10)")
    else:
        logger.warn("  [!] bin/wlshim/ incomplete; fix 10 mounts in init.rc will fail harmlessly")
        ok = False

    return ok
