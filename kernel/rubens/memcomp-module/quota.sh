#!/system/bin/sh
set -eu
umask 077
export PATH=/system/bin:/system/xbin
moddir=${0%/*}
dir=/data/adb/memcomp-webui
[ -d "$dir" ] && [ ! -L "$dir" ] && [ "$(stat -c '%u:%a' "$dir")" = '0:700' ] || exit 1
[ ! -L "$dir/checkpoint.lock" ] || exit 1
checkpoint_loop() {
    flock -n 8 || exit 0
    while [ -r "$moddir/mcctl.sh" ] && [ ! -e "$moddir/disable" ] && [ ! -e "$moddir/remove" ] && [ -r /sys/kernel/mm/memcomp/wb_stats ]; do
        /system/bin/sh "$moddir/mcctl.sh" tick || :
        sleep 180
    done
}
checkpoint_loop 8>>"$dir/checkpoint.lock"
