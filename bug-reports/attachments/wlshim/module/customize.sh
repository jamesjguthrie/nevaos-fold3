# Only for the Fold3 (q2q) running NevaOS; ro.product.vendor.device is spoofed, use the bootloader model
MODEL="$(getprop ro.boot.em.model)"
case "$MODEL" in
  SM-F926*) ui_print "- Model: $MODEL (Z Fold3) OK" ;;
  *)        abort "! This module is only for the Z Fold3 (SM-F926x); found '$MODEL'" ;;
esac
# The shims replace these exact VNDK v30 libraries (NevaOS 20261113). Refuse anything else.
V30=/apex/com.android.vndk.v30/lib64
check() { # $1 = file, $2 = expected sha256 of the original
  FOUND="$(sha256sum "$V30/$1" 2>/dev/null | cut -d' ' -f1)"
  [ "$FOUND" = "$2" ] && return 0
  # already replaced by this module (reinstall/update)?
  [ "$FOUND" = "$(sha256sum "$MODPATH/lib/$1" | cut -d' ' -f1)" ] && return 0
  abort "! $V30/$1 is not the library this module was built for (found ${FOUND:-none}); not installing"
}
check libhardware_legacy.so 2cfec112cc35cbc6ce40717ed0034e819aa166edca0b82ff9eef1e7e0c73ef7d
check libpower.so           faf9394d211544f650621178618768d6ae6ccfe9e7d3f86134ddf1084bc58015
[ -e /sys/power/wake_lock ] || abort "! Kernel has no /sys/power/wake_lock; this fix can't work"
ui_print "- VNDK v30 libraries recognised; installing wakelock shims"
set_perm_recursive $MODPATH 0 0 0755 0644
# Same owner/label as the originals they are bind-mounted over
set_perm $MODPATH/lib/libhardware_legacy.so 0 0 0644 u:object_r:system_lib_file:s0
set_perm $MODPATH/lib/libpower.so           0 0 0644 u:object_r:system_lib_file:s0
set_perm $MODPATH/post-fs-data.sh 0 0 0755
set_perm $MODPATH/service.sh 0 0 0755
