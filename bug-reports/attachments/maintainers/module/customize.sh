# Only for the NevaOS 20261113 SecSettings.apk this patch was made from
FOUND="$(sha256sum /system/priv-app/SecSettings/SecSettings.apk | cut -d' ' -f1)"
case "$FOUND" in
  7299b58aeb120ec1de16212f673a80616b403eda08639b094986fab4b95e6359) ui_print "- SecSettings.apk recognised" ;;
  e262bd4c86164e810e7744419132823200c866b00fcfea5e08a18ade3b75fc32) ui_print "- SecSettings.apk already patched (reinstall)" ;;
  *) abort "! SecSettings.apk is not the NevaOS 20261113 build (found $FOUND); not installing" ;;
esac
set_perm_recursive $MODPATH 0 0 0755 0644
set_perm $MODPATH/post-fs-data.sh 0 0 0755
