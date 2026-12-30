#!/system/bin/sh
MODDIR=${0%/*}
export PATH=/system/bin:/system/xbin
count=0
while [ "$(getprop sys.boot_completed)" != 1 ]; do
    [ "$count" -lt 90 ] || exit 0
    [ ! -f "$MODDIR/disable" ] && [ ! -f "$MODDIR/remove" ] || exit 0
    sleep 2
    count=$((count+1))
done
[ ! -f "$MODDIR/disable" ] && [ ! -f "$MODDIR/remove" ] || exit 0
/system/bin/sh "$MODDIR/mcctl.sh" boot || exit 1
[ -f /sys/kernel/mm/memcomp/wb_restore ] || exit 0
# KernelSU runs service scripts once at late_start. Keep a single local
# checkpoint job while the quota ABI is present. It never changes swap state.
nohup /system/bin/sh "$MODDIR/quota.sh" </dev/null >/dev/null 2>&1 &
