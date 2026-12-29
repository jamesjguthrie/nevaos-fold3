#!/system/bin/sh
# Runs before init starts the HALs and rild (they start ~1.5 s after magiskd on this phone),
# so every process that loads these libraries gets the shim.
MODDIR=${0%/*}
LOG=$MODDIR/wlshim.log
V30=/apex/com.android.vndk.v30/lib64
echo "$(date '+%F %T') post-fs-data" > "$LOG"
for LIB in libhardware_legacy.so libpower.so; do
  SRC=$MODDIR/lib/$LIB
  DST=$V30/$LIB
  if [ ! -f "$DST" ]; then
    echo "$LIB: $DST missing (VNDK v30 APEX not mounted?); skipped" >> "$LOG"
    continue
  fi
  # Only cover the original: never stack mounts, never replace a different library
  if ! grep -q 'android.system.suspend@1.0.so' "$DST" 2>/dev/null; then
    echo "$LIB: $DST doesn't use HIDL ISystemSuspend (already mounted or different build); skipped" >> "$LOG"
    continue
  fi
  if mount -o bind "$SRC" "$DST"; then
    echo "$LIB: mounted ($(sha256sum "$DST" | cut -c1-16))" >> "$LOG"
  else
    echo "$LIB: mount failed" >> "$LOG"
  fi
done
