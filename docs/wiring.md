# Day 01～04 接线核对（当前参考配置）

配置已保存于 firmware/stm32_bms/stm32_bms.ioc，并由 CubeMX 生成。以下是芯片信号，不能直接当作具体开发板排针编号。

| 信号 | 工程用途 | 参考连接 |
| --- | --- | --- |
| PA2 / USART2_TX / AF7 | Day 01 文本输出 | USB-TTL RX |
| PA3 / USART2_RX / AF7 | 已配置，当前应用不接收 | USB-TTL TX 可选 |
| PA0 / ADC1_IN0 | Day 02 单通道电压 | 0..实际 VREF+ 的受控信号，共地，核对板上占用 |
| PB12 / SPI2_NSS | 硬件 CS 输入，内部上拉 | Linux 实际 SPI CS 输出 |
| PB13 / SPI2_SCK | Mode0 时钟输入 | Linux 实际 SCK |
| PB14 / SPI2_MISO | 数据输出 | Linux 实际 MISO |
| PB15 / SPI2_MOSI | 数据输入 | Linux 实际 MOSI |
| PB0 / REQ_READY | MCU 输出，复位低 | Linux 可用 GPIO 输入 |
| PB1 / RESP_READY | MCU 输出，复位低 | Linux 可用 GPIO 输入，后续需 IRQ |
| GND | 公共逻辑参考 | USB-TTL GND |
| PA13 / SWDIO | SWD 下载/调试 | 实际下载器 SWDIO |
| PA14 / SWCLK | SWD 下载/调试 | 实际下载器 SWCLK |
| NRST | 复位 | 按板卡/下载器连接 |

按实物原理图核对占用、排针、电平和供电。参考 UART 按兼容的 3.3 V 逻辑适配器连接，不使用 RS-232 正负电压接口，不把两路 TX 相接或随意并接电源输出。

终端：115200、8 数据位、无校验、1 停止位、无流控。先打开终端再复位，以观察启动文本。

PA0 在 CubeMX 中显示为 PA0-WKUP，是同一个芯片引脚。本阶段不做分压倍率换算，不能直接接电池包或超范围信号。VREF+/VDDA 必须按板卡核对；软件默认 3300 mV 仅为名义值。详见 measurement.md。

2026-11-16：用户确认具体板型、内核、引脚仍未查清。以上是参考配置，不能直接当成开发板排针编号。Linux SPI 编号、GPIO chip/offset 仍需核对，不能套用 MCU 引脚编号。两块板确认兼容电平/共地后再接线。详细步骤见 day04-guide.md。
