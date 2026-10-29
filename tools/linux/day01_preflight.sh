#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
#
# 用途：只读收集 Day 01 Linux 主机/目标内核构建条件。
# 参数：--kdir DIR 必填；--arch ARCH、--cross-prefix PREFIX 为可选的显式目标配置。
# 返回：0 表示本脚本检查项通过；1 表示条件缺失；2 表示参数或运行系统不适用。
# 限制：通过不等于 .ko 已编译、已在板上加载，更不等于源码与目标镜像确实一致。
# 基本用法：sh tools/linux/day01_preflight.sh --kdir /actual/kernel-build --arch arm --cross-prefix /actual/toolchain/bin/prefix-
# 本脚本没有 sudo、模块加载、卸载、配置修改、网络下载或文件写入操作。

set -eu

kdir=''
target_arch=''
cross_prefix=''

while [ "$#" -gt 0 ]; do
    case "$1" in
        --kdir|--arch|--cross-prefix)
            if [ "$#" -lt 2 ] || [ -z "$2" ]; then
                printf '%s\n' '错误：选项后必须提供非空值。' >&2
                exit 2
            fi
            case "$1" in
                --kdir) kdir=$2 ;;
                --arch) target_arch=$2 ;;
                --cross-prefix) cross_prefix=$2 ;;
            esac
            shift 2
            ;;
        --help|-h)
            printf '%s\n' \
                '用法：sh tools/linux/day01_preflight.sh --kdir DIR [--arch ARCH] [--cross-prefix PREFIX]' \
                'DIR 必须是与目标镜像匹配的内核构建目录。' \
                '原生构建不必提供 --arch/--cross-prefix；交叉构建请显式填写实际值。' \
                '只读检查，不编译、不安装、不加载、不修改系统。'
            exit 0
            ;;
        *)
            printf '%s\n' "错误：未知参数：$1" >&2
            exit 2
            ;;
    esac
done

if [ -z "$kdir" ]; then
    printf '%s\n' '错误：必须用 --kdir 显式指定目标内核构建目录。' >&2
    exit 2
fi

host_system=$(uname -s)
printf '构建主机系统：%s\n' "$host_system"
printf '构建主机内核：%s\n' "$(uname -r)"
printf '构建主机架构：%s\n' "$(uname -m)"
printf '目标内核构建目录：%s\n' "$kdir"
printf '显式目标 ARCH：%s\n' "${target_arch:-未设置；按原生构建解释}"
printf '显式工具链前缀：%s\n' "${cross_prefix:-未设置；按原生构建解释}"

if [ "$host_system" != 'Linux' ]; then
    printf '%s\n' '错误：请在实际 Linux 构建环境执行；Git Bash/Windows 只能检查脚本语法。' >&2
    exit 2
fi

failed=0
if [ ! -d "$kdir" ]; then
    printf '%s\n' '缺失：指定的内核构建目录不存在。'
    failed=1
else
    for file in Makefile .config include/generated/autoconf.h include/config/kernel.release; do
        if [ -f "$kdir/$file" ]; then
            printf '存在：%s\n' "$file"
        else
            printf '缺失：%s\n' "$file"
            failed=1
        fi
    done
fi

if [ -r "$kdir/include/config/kernel.release" ]; then
    printf '构建目录内核 release：'
    cat "$kdir/include/config/kernel.release"
    printf '\n'
fi

if [ -r "$kdir/.config" ]; then
    for option in CONFIG_MODULES CONFIG_MODULE_UNLOAD CONFIG_MODVERSIONS CONFIG_MODULE_SIG_FORCE; do
        if grep -q "^$option=" "$kdir/.config"; then
            grep "^$option=" "$kdir/.config"
        elif grep -q "^# $option is not set$" "$kdir/.config"; then
            printf '%s=未启用\n' "$option"
        else
            printf '%s=未在此配置中找到；需核对目标版本\n' "$option"
        fi
    done
    if ! grep -q '^CONFIG_MODULES=y$' "$kdir/.config"; then
        printf '%s\n' '缺失：目标内核未配置 CONFIG_MODULES=y。'
        failed=1
    fi
    if ! grep -q '^CONFIG_MODULE_UNLOAD=y$' "$kdir/.config"; then
        printf '%s\n' '缺失：Day 01 加载/卸载验收需要 CONFIG_MODULE_UNLOAD=y。'
        failed=1
    fi
    if grep -q '^CONFIG_MODVERSIONS=y$' "$kdir/.config" && [ ! -s "$kdir/Module.symvers" ]; then
        printf '%s\n' '缺失：CONFIG_MODVERSIONS=y，需要匹配构建的非空 Module.symvers。'
        failed=1
    fi
    if grep -q '^CONFIG_MODULE_SIG_FORCE=y$' "$kdir/.config"; then
        printf '%s\n' '注意：内核强制模块签名；需按板卡既有可信签名流程准备模块。'
    fi
fi

for tool in make grep cat; do
    if command -v "$tool" >/dev/null 2>&1; then
        printf '工具 %s：%s\n' "$tool" "$(command -v "$tool")"
    else
        printf '缺失工具：%s\n' "$tool"
        failed=1
    fi
done

compiler="${cross_prefix}gcc"
if command -v "$compiler" >/dev/null 2>&1; then
    printf 'GCC 路径：%s\n' "$(command -v "$compiler")"
else
    printf '未找到 GCC：%s\n' "$compiler"
    printf '%s\n' '该示例按 GCC 工具链预检；若 BSP 使用 LLVM/其他编译器，按其文档单独验证并记录。'
    failed=1
fi

if [ "$failed" -ne 0 ]; then
    printf '%s\n' '结论：预检未通过；先解决缺失项，再执行模块构建。'
    exit 1
fi

printf '%s\n' \
    '结论：本脚本所列条件通过；尚未执行实际模块编译和目标板加载。' \
    '下一步：手工核对源码/配置/DTB/镜像版本，在 Linux 原生文件系统构建，再在目标板验收。'
