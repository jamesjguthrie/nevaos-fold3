#!/system/bin/sh
# Cover-screen gamma flashing fix (bug report 11).
# The Fold5 SurfaceFlinger stores the main screen's HFR mode in persist.sys.sf.hs_mode and the
# cover screen's in persist.sys.sf.hs_mode_sub, but the Fold3 display composer only reads
# persist.sys.sf.hs_mode and applies it to both panels. At boot the main screen's value is 1 (HS),
# so the cover panel idles in 60HS and swaps gamma tables on every 60<->120 Hz switch (flashing).
# With 3 the cover uses 60PHS (no gamma swap); the main panel has no PHS modes and falls back to HS.
# Keep the property at 3: set it, then sleep in resetprop -w until something changes it again.
MODDIR=${0%/*}
LOG=$MODDIR/hsmode.log
PROP=persist.sys.sf.hs_mode
WANT=3
echo "$(date '+%F %T') service start: $PROP=$(getprop $PROP)" > "$LOG"
n=0
while true; do
  CUR=$(getprop $PROP)
  if [ "$CUR" != "$WANT" ]; then
    setprop $PROP $WANT
    n=$((n + 1))
    [ $n -le 100 ] && echo "$(date '+%T') $PROP $CUR -> $WANT" >> "$LOG"
  fi
  T0=$(date +%s)
  resetprop -w $PROP $WANT
  # Guard against a wait that returns at once without a change (would spin the CPU)
  [ "$(getprop $PROP)" = "$WANT" ] && [ $(( $(date +%s) - T0 )) -lt 1 ] && sleep 5
done
