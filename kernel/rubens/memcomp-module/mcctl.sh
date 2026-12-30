#!/system/bin/sh
set -efu
export PATH=/system/bin:/system/xbin
umask 077
state=/data/adb/Aurora_Add_on
config_v3=$state/policy-v3
config_v4=$state/policy-v4
defaults_v4='4 1 667 600 250 200 150 0 512 850 900 950 800 600 2 2'
ledger=$state/quota-v3
file=/data/unencrypted/mc-ufs-r2/swapfile
mc=/sys/kernel/mm/memcomp
lru=/sys/kernel/mm/lru_gen/enabled
fail() { echo "$*" >&2; exit 1; }
read_value() { cat "$1" 2>/dev/null || printf 'unknown\n'; }
swap_row() { awk -v p="$file" '$1==p {print $3,$4,$5}' /proc/swaps; }
active() { awk -v p="$file" '$1==p && $2=="file" && $3==4194300{ok=1} END{exit !ok}' /proc/swaps; }
save_result() { printf '%s %s\n' "$(date '+%m-%d %H:%M')" "$1" > "$state/result"; }

# A single root-only record: epoch day (UTC+8), Unix timestamp, charged bytes.
# The kernel can raise its accounting floor, but never subtract used quota.
quota_snapshot() {
    snapshot=$(awk '$1=="day" {if (NF!=2 || ++days>1) exit 1; d=$2}
        $1=="charged_bytes" {if (NF!=2 || ++charges>1) exit 1; b=$2}
        END {if (days!=1 || charges!=1) exit 1; print d,b}' "$mc/wb_stats") || return 1
    set -- $snapshot
    [ "$#" -eq 2 ] || return 1
    qday=$1; qbytes=$2
    uint "$qday" 1 9999999 || return 1
    case "$qbytes" in ''|*[!0-9]*|0?*|????????????????*) return 1;; esac
    [ $((qbytes % 4096)) -eq 0 ]
}
quota_sync() {
    [ -e "$mc/wb_restore" ] || return 0
    quota_snapshot || return 1
    if [ -e "$ledger" ]; then
        read_record "$ledger" 63 || return 1
        record=$saved
        set -- $record
        [ "$#" -eq 3 ] && [ "$record" = "$*" ] || return 1
        uint "$1" 1 9999999 || return 1
        case "$2" in ''|*[!0-9]*|0?*|?????????????*) return 1;; esac
        case "$3" in ''|*[!0-9]*|0?*|????????????????*) return 1;; esac
        [ $(( $3 % 4096 )) -eq 0 ] || return 1
        [ "$1" -le "$qday" ] || return 1
        if [ "$1" -eq "$qday" ] && [ "$3" -ge "$qbytes" ]; then
            if [ "$3" -gt "$qbytes" ]; then
                pages=$(( $3 / 4096 ))
                [ "$pages" -le 268435456 ] || pages=268435456
                printf '%s %s\n' "$qday" "$pages" > "$mc/wb_restore" || return 1
                restored_day=$qday
                quota_snapshot && [ "$qday" = "$restored_day" ] && [ "$qbytes" -ge "$((pages * 4096))" ] || return 1
            fi
            return 0
        fi
    fi
    now=$(date +%s) || return 1
    tmpq=$(mktemp "$state/.quota.XXXXXX") || return 1
    if printf '%s %s %s\n' "$qday" "$now" "$qbytes" > "$tmpq" && mv -f "$tmpq" "$ledger"; then return 0; fi
    rm -f "$tmpq"
    return 1
}

# Only canonical decimal tokens, including for data read back from disk/sysfs.
uint() {
    case "$1" in ''|*[!0-9]*|0?*|????????*) return 1;; esac
    [ "$1" -ge "$2" ] && [ "$1" -le "$3" ]
}
valid_v3() {
    [ "$#" = 9 ] || return 1
    case "$9" in zstd|lz4) ;; *) return 1;; esac
    for n in "$1" "$2" "$3" "$4" "$5"; do uint "$n" 1 1000 || return 1; done
    [ "$2" -lt "$1" ] && [ "$4" -lt "$3" ] && uint "$6" 0 1048576 && uint "$7" 0 3 && uint "$8" 1 512
}
valid_v4() {
    [ "$#" -eq 17 ] && [ "$1" = 4 ] && uint "$2" 0 1 || return 1
    valid_v3 "$3" "$4" "$5" "$6" "$7" "$8" "${16}" "$9" "${17}" || return 1
    uint "${16}" 1 3 && uint "${15}" 1 3 && uint "${14}" 100 1000 || return 1
    for n in "${10}" "${11}" "${12}" "${13}"; do uint "$n" 1 999 || return 1; done
    [ "${13}" -lt "${10}" ] && [ "${10}" -lt "${11}" ] && [ "${11}" -lt "${12}" ]
}
parse_line() {
    # Globbing is off. Split data on whitespace, then require an exact round trip.
    parser=$1; line=$2
    set -- $line
    [ "$*" = "$line" ] && "$parser" "$@"
}
present() { [ -e "$1" ] || [ -L "$1" ]; }
safe_record() {
    [ ! -L "$1" ] && [ -f "$1" ] && [ "$(stat -c '%u:%a:%h' "$1")" = 0:600:1 ]
}
read_node() {
    node_text=$(cat "$1" 2>/dev/null && printf '.') || return 1
    case "$node_text" in
        *'
'.) node_text=${node_text%'
'.};;
        *) return 1;;
    esac
    case "$node_text" in *'
'*) return 1;; esac
    printf '%s\n' "$node_text"
}
read_record() {
    safe_record "$1" || return 1
    size=$(stat -c %s "$1") || return 1
    [ "$size" -le "$2" ] || return 1
    saved=$(read_node "$1") || return 1
    [ "$size" -eq "$((${#saved}+1))" ]
}
expand_v3() {
    # Legacy mode maps into enable + strength. Off retains the chosen strength.
    enabled=1; strength=$7
    if [ "$7" = 0 ]; then enabled=0; strength=${16}; fi
    printf '4 %s %s %s %s %s %s %s %s %s %s %s %s %s %s %s %s\n' \
        "$enabled" "$1" "$2" "$3" "$4" "$5" "$6" "$8" "${10}" "${11}" "${12}" "${13}" "${14}" "${15}" "$strength" "$9"
}
read_saved() {
    saved=none; saved_source=none
    if [ "$abi" = 4 ] && present "$config_v4"; then
        saved_source=policy-v4
        read_record "$config_v4" 128 && parse_line valid_v4 "$saved" || return 1
    elif present "$config_v3"; then
        saved_source=policy-v3
        read_record "$config_v3" 80 && parse_line valid_v3 "$saved" || return 1
        if [ "$abi" = 4 ]; then
            saved=$(expand_v3 $saved 850 900 950 800 600 2 2) || return 1
        fi
    fi
}
detect_abi() {
    codec=$(read_node "$mc/compressor") || codec=unknown
    abi=unknown
    [ -r "$mc/stat" ] || return 0
    if present "$mc/policy_v4" || present "$mc/policy" || present "$mc/wb_stats"; then
        policy=$(read_node "$mc/policy") || return 0
        [ -r "$mc/wb_stats" ] && [ -e "$mc/wb_restore" ] && parse_line valid_v3 "$policy $codec" || return 0
        if present "$mc/policy_v4"; then
            policy_v4=$(read_node "$mc/policy_v4") || return 0
            parse_line valid_v4 "$policy_v4 $codec" || return 0
            awk '$1=="abi" {if (NF!=2 || $2!~/^4$/ || ++n>1) exit 1} END {if (n!=1) exit 1}' "$mc/wb_stats" || return 0
            abi=4
        else
            awk '$1=="abi" {exit 1}' "$mc/wb_stats" || return 0
            abi=3
        fi
    elif [ "$codec" = zstd ]; then
        abi=2
    fi
}
check_base() {
    [ "$(getprop ro.product.device)" = rubens ] || fail '仅支持 rubens'
    [ "$(getconf PAGESIZE 2>/dev/null || getconf PAGE_SIZE)" = 4096 ] || fail '仅支持 4 KiB 页'
    detect_abi
    [ "$abi" != unknown ] || fail '未检测到完整的 R2 / R3 / R4 memcomp 接口'
    [ -r "$lru" ] || fail 'MGLRU 接口不可用'
}
swap_magic_ok() {
    [ "$(dd if="$file" bs=1 skip=4086 count=10 2>/dev/null)" = SWAPSPACE2 ]
}
ensure_swapfile() {
    swap_dir=/data/unencrypted/mc-ufs-r2
    [ -d /data/unencrypted ] && [ ! -L /data/unencrypted ] && [ "$(stat -c '%u:%g:%a' /data/unencrypted)" = 0:0:700 ] || fail '交换目录校验失败'
    if [ ! -e "$swap_dir" ]; then
        mkdir -p "$swap_dir" || fail '无法创建交换目录'
        chown 0:0 "$swap_dir" && chmod 700 "$swap_dir" || fail '无法设置交换目录权限'
    fi
    [ -d "$swap_dir" ] && [ ! -L "$swap_dir" ] && [ "$(stat -c '%u:%g:%a' "$swap_dir")" = 0:0:700 ] || fail '交换目录校验失败'
    if [ ! -e "$file" ]; then
        avail_kb=$(df -k /data | awk 'NR==2 {print $4}')
        [ -n "$avail_kb" ] && [ "$avail_kb" -gt 6291456 ] || fail 'userdata 剩余空间不足（需保留至少 6 GiB）'
        tmpfile=$swap_dir/.swapfile.init
        rm -f "$tmpfile"
        if command -v chattr >/dev/null 2>&1; then
            touch "$tmpfile" && chattr +C "$tmpfile" 2>/dev/null || true
        fi
        dd if=/dev/zero of="$tmpfile" bs=1048576 count=4096 2>/dev/null || { rm -f "$tmpfile"; fail '无法预分配 4 GiB 交换文件'; }
        chown 0:0 "$tmpfile" && chmod 600 "$tmpfile" || { rm -f "$tmpfile"; fail '无法设置交换文件权限'; }
        /system/bin/mkswap "$tmpfile" >/dev/null 2>&1 || { rm -f "$tmpfile"; fail '初始化 swapfile 失败'; }
        mv -f "$tmpfile" "$file" || { rm -f "$tmpfile"; fail '无法就位交换文件'; }
    fi
}
check_file() {
    check_base
    for dir in /data/unencrypted /data/unencrypted/mc-ufs-r2; do
        [ -d "$dir" ] && [ ! -L "$dir" ] && [ "$(stat -c '%u:%g:%a' "$dir")" = 0:0:700 ] || fail '交换目录校验失败'
    done
    [ -f "$file" ] && [ ! -L "$file" ] || fail '缺少专用文件'
    [ "$(stat -c '%u:%g:%a:%s:%h' "$file")" = 0:0:600:4294967296:1 ] || fail '文件身份或权限不匹配'
    [ "$(stat -c %b "$file")" -ge 8388608 ] || fail '专用空间未完整分配'
    [ "$(stat -c %d "$file")" = "$(stat -c %d /data)" ] || fail '文件不在 userdata'
    device=$(readlink -f /dev/block/mapper/userdata) || fail '无法识别 userdata'
    [ -n "$device" ] && [ "$(awk '$2=="/data"&&$3=="f2fs"{print $1}' /proc/mounts)" = "$device" ] || fail '未检测到预期的 F2FS userdata'
}
status() {
    detect_abi
    printf 'abi=%s\ncodec=%s\nstat=%s\nlru=%s\n' "$abi" "$codec" "$(read_value "$mc/stat")" "$(read_value "$lru")"
    if [ "$abi" = 3 ] || [ "$abi" = 4 ]; then
        printf 'policy=%s\n' "$policy"
        if [ "$abi" = 4 ]; then printf 'policy_v4=%s\n' "$policy_v4"; fi
        awk 'NF==2 && $1~/^[a-z_]+$/ && $2~/^(0|[1-9][0-9]*)$/ {print "wb_"$1"="$2}' "$mc/wb_stats"
    fi
    if ! read_saved; then saved=invalid; fi
    printf 'saved=%s\nsaved_source=%s\n' "$saved" "$saved_source"
    printf 'swap=%s\n' "$(swap_row)"
    awk -v p="$file" 'NR>1 && $1!=p{n++} END{print "others=" n+0}' /proc/swaps
    awk '/^(MemTotal|MemFree|MemAvailable|Buffers|Cached|SwapCached|Active|Inactive|Active\(anon\)|Inactive\(anon\)|Active\(file\)|Inactive\(file\)|Unevictable|Mlocked|SwapTotal|SwapFree|Dirty|Writeback|AnonPages|Mapped|Shmem|KReclaimable|Slab|SReclaimable|SUnreclaim|KernelStack|ShadowCallStack|PageTables|SecPageTables|NFS_Unstable|Bounce|WritebackTmp|CommitLimit|Committed_AS|VmallocTotal|VmallocUsed|VmallocChunk|Percpu|AnonHugePages|ShmemHugePages|ShmemPmdMapped|FileHugePages|FilePmdMapped|CmaTotal|CmaFree):/{sub(":","",$1);print $1"="$2}' /proc/meminfo
    awk '$1~/^(pswpout|pswpin|oom_kill|pgscan_kswapd|pgsteal_kswapd|pgmajfault)$/{print $1"="$2}' /proc/vmstat
    awk '$1=="some" || $1=="full" {split($2,a,"=");print "psi_"$1"="a[2]}' /proc/pressure/memory
    printf 'swappiness=%s\ncluster=%s\n' "$(read_value /proc/sys/vm/swappiness)" "$(read_value /proc/sys/vm/page-cluster)"
    printf 'zram=%s\n' "$(if [ -e /sys/block/zram0 ]; then echo 1; else echo 0; fi)"
    printf 'autostart=%s\n' "$(if [ -e "$state/paused" ]; then echo 0; else echo 1; fi)"
    printf 'last=%s\n' "$(read_value "$state/result")"
}

# Sysfs takes a single complete line per write. Never rewrite unchanged values.
set_node() {
    current=$(read_node "$1") || return 1
    [ "$current" = "$2" ] || printf '%s\n' "$2" > "$1" || return 1
    [ "$(read_node "$1")" = "$2" ]
}
restore_node() {
    if current=$(read_node "$1") && [ "$current" = "$2" ]; then return 0; fi
    printf '%s\n' "$2" > "$1" && [ "$(read_node "$1")" = "$2" ]
}
apply_policy() {
    persist=$1; shift
    if [ "$abi" = 4 ]; then
        valid_v4 "$@" || fail 'R4 策略参数无效，请检查水位、范围与算法'
        node=$mc/policy_v4; old_policy=$policy_v4; config=$config_v4; new_codec=${17}
    else
        valid_v3 "$@" || fail 'R3 策略参数无效，请检查水位、范围与算法'
        node=$mc/policy; old_policy=$policy; config=$config_v3; new_codec=$9
    fi
    new_record="$*"
    new_policy=${new_record% *}
    staged=
    if [ "$persist" = 1 ]; then
        if present "$config"; then safe_record "$config" || fail '策略文件身份或权限异常'; fi
        staged=$(mktemp "$state/.policy.XXXXXX") || fail '无法暂存策略'
        if ! { printf '%s\n' "$new_policy $new_codec" > "$staged" &&
            read_record "$staged" 128 && [ "$saved" = "$new_policy $new_codec" ]; }; then
            rm -f "$staged"
            fail '无法保存策略'
        fi
    fi
    if set_node "$mc/compressor" "$new_codec" && set_node "$node" "$new_policy" &&
       { [ -z "$staged" ] || mv -f "$staged" "$config"; }; then
        return 0
    fi
    [ -z "$staged" ] || rm -f "$staged"
    restore=1
    restore_node "$node" "$old_policy" || restore=0
    restore_node "$mc/compressor" "$codec" || restore=0
    [ "$restore" = 1 ] || fail '策略更新失败，未能完整恢复，请刷新核对'
    fail '策略更新失败，原参数已恢复'
}
enable_swap() {
    if [ "$action" = boot ] && [ -e "$state/paused" ]; then save_result '自动启用已暂停'; exit 0; fi
    trap 'save_result "启动检查失败"' EXIT
    check_base
    if [ "$action" = enable ]; then
        ensure_swapfile
    fi
    check_file
    awk -v p="$file" 'NR>1 && $1!=p{exit 1}' /proc/swaps || fail '有其他交换设备，未作改动'
    if ! active; then
        [ -z "$(swap_row)" ] || fail '交换区大小异常'
        swap_magic_ok || fail '交换区头校验失败'
    fi
    startup_policy=; startup_persist=0
    if [ "$abi" = 3 ] || [ "$abi" = 4 ]; then
        quota_sync || fail '配额记录异常，请核对日期和记录'
        read_saved || fail '已保存的策略无效，请重新应用并保存'
        if [ "$abi" = 4 ] && [ "$saved_source" != policy-v4 ]; then
            startup_persist=1
            if [ "$saved" = none ]; then saved="$defaults_v4 zstd"; fi
        fi
        if [ "$saved" != none ]; then startup_policy=$saved; fi
    fi
    if ! active; then
        /system/bin/swapon -p 10 "$file" || fail '启用交换区失败'
        active || fail '内核没有接受专用交换区'
    fi
    mask=$(cat "$lru")
    if [ $((mask & 1)) -eq 0 ]; then
        echo $((mask | 1)) > "$lru" || fail '无法启用 MGLRU 核心位'
    fi
    mask=$(cat "$lru"); [ $((mask & 1)) -eq 1 ] || fail 'MGLRU 核心位未生效'
    if [ -n "$startup_policy" ]; then apply_policy "$startup_persist" $startup_policy; fi
    if [ "$action" = enable ] && [ -f "$state/paused" ]; then rm -f "$state/paused"; fi
    trap - EXIT
    save_result '独立交换区已就绪'
}
run_locked() {
    flock -n 9 || fail '已有操作正在进行'
    case "$action" in
    tick) quota_sync || fail '配额快照未更新'; return 0;;
    boot|enable) enable_swap;;
    disable)
        check_file
        if active; then
            used=$(awk -v f="$file" '$1==f{print $4}' /proc/swaps)
            avail=$(awk '/^MemAvailable:/{print $2}' /proc/meminfo)
            [ "$used" -eq 0 ] && [ "$avail" -gt 1048576 ] || fail '交换区仍有占用或内存不足，请使用暂停下次启动'
            /system/bin/swapoff "$file" || fail '停用失败'
        fi
        [ -z "$(swap_row)" ] || fail '仍处于启用状态'
        : > "$state/paused"
        save_result '已停用，保留原文件';;
    pause) : > "$state/paused"; save_result '已暂停下次启动';;
    vm)
        uint "$2" 0 200 && uint "$3" 0 7 || fail '系统参数超出范围'
        check_base
        a=/proc/sys/vm/swappiness; b=/proc/sys/vm/page-cluster
        x=$(cat "$a"); y=$(cat "$b")
        if ! { set_node "$a" "$2" && set_node "$b" "$3"; }; then
            set_node "$a" "$x" || :; set_node "$b" "$y" || :; fail '参数写入失败，已尝试恢复'
        fi
        save_result '本次启动的 VM 参数已更新';;
    apply|apply-v4)
        check_base
        [ "$abi" = 3 ] || [ "$abi" = 4 ] || fail '策略和算法切换需要 R3 或 R4 内核'
        shift
        if [ "$action" = apply-v4 ]; then
            [ "$abi" = 4 ] || fail '完整 R4 策略需要 R4 内核'
            valid_v4 "$@" || fail 'R4 策略参数无效'
        else
            valid_v3 "$@" || fail 'R3 策略参数无效'
            if [ "$abi" = 4 ]; then
                read_saved || fail '已存策略无效，请提交完整 R4 策略'
                set -- $(expand_legacy_live "$policy_v4" "$@")
            fi
        fi
        quota_sync || fail '配额记录异常，请核对日期和记录'
        apply_policy 1 "$@"
        save_result '策略已应用并保存';;
    esac
    status
}

expand_legacy_live() {
    live_v4=$1; shift
    legacy_record=$*
    set -- $live_v4
    expand_v3 $legacy_record "${10}" "${11}" "${12}" "${13}" "${14}" "${15}" "${16}"
}

[ "$(id -u)" = 0 ] || fail '需要 root'
action=${1:-}
case "$action:$#" in
    status:1|tick:1|boot:1|enable:1|pause:1|disable:1|vm:3|apply:10|apply-v4:18) ;;
    *) fail '命令或参数数量不正确';;
esac
[ ! -L "$state" ] || fail '状态目录异常'
if [ ! -d "$state" ] && [ "$action" != status ]; then mkdir -p "$state"; fi
if [ -e "$state" ]; then
    [ -d "$state" ] && [ "$(stat -c '%u:%a' "$state")" = 0:700 ] || fail '状态目录权限异常'
    for item in paused result control.lock quota-v3; do
        entry=$state/$item
        [ ! -L "$entry" ] || fail '状态文件异常'
        if [ -e "$entry" ]; then
            [ -f "$entry" ] && [ "$(stat -c '%u:%h' "$entry")" = 0:1 ] || fail '状态文件身份异常'
        fi
    done
fi
if [ "$action" = status ]; then status; exit 0; fi
run_locked "$@" 9>>"$state/control.lock"
