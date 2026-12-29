NevaOS Fold3 vendor wakelock fix (bug report 10) + cover-screen flashing fix (bug report 11)

What it does
  The Fold3 vendor services load the Android 11 (VNDK v30) libhardware_legacy.so and
  libpower.so, which take wakelocks through the HIDL service
  android.system.suspend@1.0::ISystemSuspend. NevaOS's Android 17 system only serves the
  AIDL version, so every acquire_wake_lock() fails ("ISystemSuspend::getService() failed.")
  and rild, the sensors HAL, netmgrd, etc. never hold a wakelock.
  At post-fs-data this module bind-mounts two small replacements over
    /apex/com.android.vndk.v30/lib64/libhardware_legacy.so
    /apex/com.android.vndk.v30/lib64/libpower.so
  They take the same wakelocks through the kernel's /sys/power/wake_lock instead. The
  uevent_* functions (used by the display composer) are a port of AOSP's uevent.cpp.
  Source: wlshim/wlshim.c and build.sh (shipped alongside these bug reports).

Cover-screen flashing (v1.1, service.sh)
  The Fold5 SurfaceFlinger writes the main screen's HFR mode to persist.sys.sf.hs_mode and the
  cover screen's to persist.sys.sf.hs_mode_sub. The Fold3 display composer only reads hs_mode and
  applies it to both panels, so after boot the cover idles in 60HS and swaps gamma tables on every
  60<->120 Hz switch. service.sh keeps hs_mode at 3: cover uses 60PHS (no gamma swap), the main
  panel has no PHS modes and stays on HS. Log: /data/adb/modules/nevaos_wlshim/hsmode.log

Install refuses unless both originals are the exact NevaOS 20261113 builds (sha256 check).
Nothing on /system or /vendor is modified; removing the module restores the originals.

Verify after reboot:
  adb shell su -c 'cat /data/adb/modules/nevaos_wlshim/wlshim.log'       (both libraries "mounted")
  adb shell su -c 'logcat -d | grep -c "ISystemSuspend::getService() failed"'
      (only emservice, the drk HAL and the audio HAL may still log it: SELinux/DAC don't let
       them use /sys/power/wake_lock, so they fail exactly as before)
  adb shell su -c 'dumpsys suspend_control_internal | grep radio-interface'
      (RIL's wakelock; it didn't exist before)
Undo: disable in Magisk, or boot Android safe mode (hold Vol Down) to disable all modules,
or: adb shell su -c 'touch /data/adb/modules/nevaos_wlshim/remove' && reboot
If the phone doesn't boot to a working display with the module: boot safe mode as above.
