#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# 用途：在实际 Linux 目标板重复加载/卸载同一个 day01_hello 模块，并保存真实记录。
# 参数：--module 真实 .ko 路径、--output 新证据目录必填；--cycles 1..10，默认 3。
# 返回：0 全部循环及日志读取成功；1 运行失败；2 参数/环境不适用。
# 限制：需 root、kmod 工具及 dmesg 权限；不编译、不签名、不强制卸载，不自动 sudo。
#   仅处理启动时未加载且本次成功 insmod 的模块；失败/退出时尝试正常清理。
# 用法：在板上 sh tools/linux/day02_module_cycle.sh --module /home/user/day01_hello.ko --output /home/user/evidence/day02-run1
set -eu
module=''
output=''
cycles=3
while [ "$#" -gt 0 ]; do
    case "$1" in
        --help|-h)
            printf '%s\n' '用法：day02_module_cycle.sh --module FILE.ko --output NEW_DIR [--cycles 1..10]'
            printf '%s\n' '仅在真实 Linux 目标板以 root 运行；会加载/卸载 day01_hello，记录结果。'
            exit 0 ;;
        --module|--output|--cycles)
            if [ "$#" -lt 2 ] || [ -z "$2" ]; then
                printf '%s\n' '错误：参数缺少非空值。' >&2; exit 2
            fi
            case "$1" in
                --module) module=$2 ;;
                --output) output=$2 ;;
                --cycles) cycles=$2 ;;
            esac
            shift 2 ;;
        *) printf '%s\n' "错误：未知参数 $1" >&2; exit 2 ;;
    esac
done
case "$cycles" in 1|2|3|4|5|6|7|8|9|10) ;; *) printf '%s\n' '错误：cycles 必须为 1..10。' >&2; exit 2 ;; esac
if [ -z "$module" ] || [ -z "$output" ]; then
    printf '%s\n' '错误：必须指定 --module 和 --output。' >&2; exit 2
fi
if [ "$(uname -s)" != Linux ] || [ "$(id -u)" != 0 ]; then
    printf '%s\n' '错误：请在真实 Linux 目标板以 root 执行。' >&2; exit 2
fi
for tool in insmod rmmod modinfo dmesg tail date; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        printf '错误：缺少工具 %s\n' "$tool" >&2; exit 2
    fi
done
if [ ! -f "$module" ] || [ -e "$output" ]; then
    printf '%s\n' '错误：模块不存在，或证据目录已存在；请指定新目录。' >&2; exit 2
fi
name=$(modinfo -F name "$module")
if [ "$name" != day01_hello ]; then
    printf '%s\n' '错误：仅接受本项目的 day01_hello 模块。' >&2; exit 2
fi
if [ -d /sys/module/day01_hello ]; then
    printf '%s\n' '错误：模块已经加载，请先核对已有模块。' >&2; exit 2
fi
vermagic=$(modinfo -F vermagic "$module")
case "$vermagic" in "$(uname -r) "*) ;; *) printf '%s\n' '错误：vermagic 的 release 与目标内核不一致。' >&2; exit 2 ;; esac
# release 一致只是必要条件，符号/配置/签名仍由真实 insmod 验证。
mkdir -p "$output"
uname -a > "$output/uname.txt"
modinfo "$module" > "$output/modinfo.txt"
# 分两步读取，避免管道尾端成功掩盖 dmesg 权限错误。
dmesg > "$output/dmesg-latest.raw.log"
tail -n 200 "$output/dmesg-latest.raw.log" > "$output/dmesg-before.log"
printf 'cycle,loaded,unloaded\n' > "$output/cycles.csv"
loaded=0

# cleanup：无参数，保留原退出码；仅清理本脚本成功加载且尚未卸载的模块。
# 失败不强制卸载，提示人工检查；由 EXIT/中断路径调用。
cleanup()
{
    result=$?
    trap - 0
    if [ "$loaded" -eq 1 ]; then
        if ! rmmod day01_hello; then
            printf '%s\n' '清理失败：请检查 day01_hello 模块状态。' >&2
            result=1
        fi
    fi
    exit "$result"
}
trap cleanup 0
trap 'exit 130' INT
trap 'exit 143' TERM
i=1
while [ "$i" -le "$cycles" ]; do
    insmod "$module" > "$output/insmod-$i.log" 2>&1
    loaded=1
    if [ ! -d /sys/module/day01_hello ]; then
        printf '%s\n' '错误：insmod 后未发现模块状态。' >&2; exit 1
    fi
    dmesg > "$output/dmesg-latest.raw.log"
    tail -n 200 "$output/dmesg-latest.raw.log" > "$output/dmesg-loaded-$i.log"
    rmmod day01_hello > "$output/rmmod-$i.log" 2>&1
    loaded=0
    if [ -d /sys/module/day01_hello ]; then
        printf '%s\n' '错误：rmmod 后模块仍存在。' >&2; exit 1
    fi
    dmesg > "$output/dmesg-latest.raw.log"
    tail -n 200 "$output/dmesg-latest.raw.log" > "$output/dmesg-unloaded-$i.log"
    printf '%s,yes,yes\n' "$i" >> "$output/cycles.csv"
    i=$((i + 1))
done
date -u '+%Y-%m-%dT%H:%M:%SZ' > "$output/completed-utc.txt"
printf '模块加载/卸载 %s 次完成；还需人工检查对应日志，证据：%s\n' "$cycles" "$output"
