# SPDX-License-Identifier: GPL-2.0-only
# 在 Linux 原生文件系统中执行；KDIR 必须显式指定为目标内核构建目录。
# 本 Makefile 不推断板型、目标架构或工具链前缀，也不安装/加载模块。

.DEFAULT_GOAL := modules

KDIR ?=
MODULE_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
TARGET_ARGS := $(if $(strip $(ARCH)),ARCH="$(ARCH)") $(if $(strip $(CROSS_COMPILE)),CROSS_COMPILE="$(CROSS_COMPILE)")

.PHONY: help check modules clean

help:
	@sh "$(MODULE_DIR)/check-kbuild.sh" --help

check:
	@sh "$(MODULE_DIR)/check-kbuild.sh" "$(KDIR)"

modules: check
	$(MAKE) -C "$(KDIR)" M="$(MODULE_DIR)" $(TARGET_ARGS) modules

clean: check
	$(MAKE) -C "$(KDIR)" M="$(MODULE_DIR)" $(TARGET_ARGS) clean
