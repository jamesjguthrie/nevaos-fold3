#!/system/bin/sh
# Starts the Qualcomm qccsyshal HIDL service that the ROM ships but never launches.
MODDIR=${0%/*}
BIN=/system_ext/bin/qccsyshal@1.2-service
CTX=u:r:vendor_qccsyshal_qti:s0
LOG=$MODDIR/qccsyshal.log
BB=/data/adb/magisk/busybox

[ -x "$BIN" ] || { echo "$(date) $BIN missing, skipping" > "$LOG"; exit 0; }

# Wait for hwservicemanager
until [ "$(getprop init.svc.hwservicemanager)" = "running" ]; do sleep 1; done

echo "$(date) starting $BIN" > "$LOG"
tries=0
while [ $tries -lt 3 ]; do
  # Already running (e.g. a ROM update added an .rc)? Leave it alone.
  if $BB pidof qccsyshal@1.2-service >/dev/null 2>&1; then
    echo "$(date) already running, done" >> "$LOG"; exit 0
  fi
  tries=$((tries + 1))
  # setuidgid first (root), then runcon into the HAL's own SELinux domain
  $BB setuidgid system /system/bin/runcon "$CTX" "$BIN" >> "$LOG" 2>&1
  echo "$(date) exited with $? (attempt $tries)" >> "$LOG"
  sleep $((tries * 10))
done
echo "$(date) giving up after $tries attempts" >> "$LOG"
