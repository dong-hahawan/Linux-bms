#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
#
# 用途：在调用目标内核 Kbuild 前检查显式目录及关键构建产物。
# 参数：第一个参数为 KDIR；--help 打印帮助。目录可为绝对或相对路径。
# 返回：0 表示列出的必要条件通过；1 表示构建条件缺失；2 表示参数用法错误。
# 前提与限制：只读文件存在性/配置检查，不能证明目标镜像与源码一致。
# 基本用法：由 make check KDIR=/actual/kernel-build 调用；
#   也可手工执行 sh check-kbuild.sh /actual/kernel-build。
# 不编译、不安装、不加载模块，不修改内核源码或配置。

set -eu

if [ "$#" -eq 1 ] && [ "$1" = '--help' ]; then
    printf '%s\n' \
        'Day 01 最小外置内核模块' \
        '原生构建：make KDIR=/实际匹配的内核构建目录' \
        '交叉构建：make KDIR=/实际构建目录 ARCH=arm CROSS_COMPILE=/实际工具链/bin/实际前缀-' \
        '只做路径/配置预检：make check KDIR=/实际构建目录' \
        '清除本模块生成文件：make clean KDIR=/实际构建目录' \
        '注意：先把示例中的路径换成真实值；不会自动安装或加载模块。'
    exit 0
fi

if [ "$#" -ne 1 ]; then
    printf '%s\n' '错误：只接收一个 KDIR 参数；用 --help 查看帮助。' >&2
    exit 2
fi

kdir=$1
if [ -z "$kdir" ]; then
    printf '%s\n' '错误：请显式设置 KDIR，禁止默认使用构建主机内核。' >&2
    exit 1
fi

for file in Makefile .config include/generated/autoconf.h include/config/kernel.release; do
    if [ ! -f "$kdir/$file" ]; then
        printf '错误：KDIR 缺少 %s；请准备匹配目标内核的构建产物。\n' "$file" >&2
        exit 1
    fi
done

if ! grep -q '^CONFIG_MODULES=y$' "$kdir/.config"; then
    printf '%s\n' '错误：目标内核未启用 CONFIG_MODULES=y。' >&2
    exit 1
fi

if grep -q '^CONFIG_MODVERSIONS=y$' "$kdir/.config" && [ ! -s "$kdir/Module.symvers" ]; then
    printf '%s\n' '错误：CONFIG_MODVERSIONS=y，但缺少非空 Module.symvers；modules_prepare 本身不会生成它。' >&2
    exit 1
fi

printf '%s\n' 'Kbuild 文件/配置预检通过；尚未编译或验证目标镜像匹配性。'
