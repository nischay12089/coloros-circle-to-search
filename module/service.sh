#!/system/bin/sh
MODDIR=${0%/*}
[ "$MODDIR" = /data/adb/modules/coloros_cts_redirect ] || exit 1
[ -f "$MODDIR/disable" ] && exit 0
[ -f "$MODDIR/remove" ] && exit 0
umask 077
# Persisted dynamic type names can be cached as unlabeled before KernelSU adds
# their types on a later boot. Force a known stock SID before the custom labels;
# setting the same raw xattr again may otherwise leave that stale SID in place.
chcon -R u:object_r:adb_data_file:s0 "$MODDIR" || exit 1
# KernelSU loads sepolicy.rule before module boot scripts. Labels are reapplied
# here after any restorecon and before selecting the custom execution domain.
chcon u:object_r:cts_redirect_file:s0 "$MODDIR" "$MODDIR/bin" "$MODDIR/lib" \
    "$MODDIR/cts.rc" "$MODDIR/lib/libcts_hook.so" || exit 1
chcon u:object_r:cts_redirect_exec:s0 "$MODDIR/bin/cts-launcher" \
    "$MODDIR/bin/cts-daemon" "$MODDIR/bin/AndKittyInjector" || exit 1
mkdir -p "$MODDIR/state" || exit 1
chmod 0700 "$MODDIR/state"
chown 0:0 "$MODDIR/state"
chcon -R u:object_r:cts_redirect_file:s0 "$MODDIR/state" || exit 1

# A primary-user UID filter prevents the watcher from inspecting unrelated
# process cmdlines. Resolve the exact package, never a substring match.
TARGET_UID=
COUNT=0
while [ "$COUNT" -lt 60 ]; do
    TARGET_UID=$(cmd package list packages -U com.android.systemui 2>/dev/null |
        sed -n 's/^package:com\.android\.systemui uid:\([0-9][0-9]*\)$/\1/p')
    case "$TARGET_UID" in
        ''|*[!0-9]*) ;;
        *) break ;;
    esac
    COUNT=$((COUNT + 1))
    sleep 2
done
case "$TARGET_UID" in ''|*[!0-9]*) exit 1 ;; esac
printf '%s\n' "$TARGET_UID" > "$MODDIR/state/target-uid"
chown 0:0 "$MODDIR/state/target-uid"
chmod 0600 "$MODDIR/state/target-uid"
chcon u:object_r:cts_redirect_file:s0 "$MODDIR/state/target-uid" || exit 1

printf '1000\n' > "$MODDIR/state/settings-uid"
chown 0:0 "$MODDIR/state/settings-uid"
chmod 0600 "$MODDIR/state/settings-uid"
chcon u:object_r:cts_redirect_file:s0 "$MODDIR/state/settings-uid" || exit 1

# Bound disk usage across boots. The daemon performs at most two injections per
# process lifetime and otherwise stays quiet while polling.
if [ -f "$MODDIR/state/daemon.log" ]; then
    mv -f "$MODDIR/state/daemon.log" "$MODDIR/state/daemon.previous.log"
fi
: > "$MODDIR/state/daemon.log"
chcon u:object_r:cts_redirect_file:s0 "$MODDIR/state/daemon.log" || exit 1
if [ -f "$MODDIR/use-native-init" ]; then
    # Opt in only after provisioning and rebooting with early-boot/init*.rc.
    NATIVE_STATE=$(getprop init.svc.cts_redirect)
    case "$NATIVE_STATE" in
        stopped|running|restarting) setprop sys.cts_redirect.ready 1 ;;
        *) printf '%s\n' 'PID 1 service missing; refusing native-init mode' >> "$MODDIR/state/daemon.log"; exit 1 ;;
    esac
else
    "$MODDIR/bin/cts-launcher" --rc "$MODDIR/cts.rc" </dev/null >>"$MODDIR/state/daemon.log" 2>&1 &
fi
