# SPDX-License-Identifier: MIT
# Linux 原生/供应商 SDK 构建；不下载、不绑定设备、不自动运行。
CC ?= cc
APP := ../../firmware/stm32_bms/App
CFLAGS ?= -O2
CFLAGS += -std=c11 -Wall -Wextra -Werror -Wpedantic
.PHONY: all clean
all: spi_probe
spi_probe: spi_probe.c $(APP)/Src/bms_protocol.c $(APP)/Src/bms_service.c
	$(CC) $(CFLAGS) -I$(APP)/Inc $^ -o $@
clean:
	rm -f spi_probe
