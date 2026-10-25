#!/system/bin/sh
MODDIR=${0%/*}
if [ -f "$MODDIR/use-native-init" ]; then
    setprop ctl.stop cts_redirect 2>/dev/null
fi
PID=$(cat "$MODDIR/state/daemon.lock" 2>/dev/null)
case "$PID" in
    ''|*[!0-9]*) ;;
    *)
        DOMAIN=$(tr -d '\000\n' < "/proc/$PID/attr/current" 2>/dev/null)
        COMMAND=$(tr '\000' '\n' < "/proc/$PID/cmdline" 2>/dev/null | head -n 1)
        if [ "$DOMAIN" = u:r:cts_redirect:s0 ] && \
           [ "$COMMAND" = /data/adb/modules/coloros_cts_redirect/bin/cts-daemon ]; then
            kill -TERM "$PID" 2>/dev/null
        fi
        ;;
esac
# Existing in-process hooks are not unsafely unloaded. They disappear when the
# ColorDirectService process exits; reboot completes removal and resets policy.
