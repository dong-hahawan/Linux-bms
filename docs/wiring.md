# Day 01～02 接线核对

配置已保存于 firmware/stm32_bms/stm32_bms.ioc，并由 CubeMX 生成。以下是芯片信号，不能直接当作具体开发板排针编号。

| 信号 | 工程用途 | 参考连接 |
| --- | --- | --- |
| PA2 / USART2_TX / AF7 | Day 01 文本输出 | USB-TTL RX |
| PA3 / USART2_RX / AF7 | 已配置，当前应用不接收 | USB-TTL TX 可选 |
| PA0 / ADC1_IN0 | Day 02 单通道电压 | 0..实际 VREF+ 的受控信号，共地，核对板上占用 |
| GND | 公共逻辑参考 | USB-TTL GND |
| PA13 / SWDIO | SWD 下载/调试 | 实际下载器 SWDIO |
| PA14 / SWCLK | SWD 下载/调试 | 实际下载器 SWCLK |
| NRST | 复位 | 按板卡/下载器连接 |

按实物原理图核对占用、排针、电平和供电。参考 UART 按兼容的 3.3 V 逻辑适配器连接，不使用 RS-232 正负电压接口，不把两路 TX 相接或随意并接电源输出。

终端：115200、8 数据位、无校验、1 停止位、无流控。先打开终端再复位，以观察启动文本。

PA0 在 CubeMX 中显示为 PA0-WKUP，是同一个芯片引脚。本阶段不做分压倍率换算，不能直接接电池包或超范围信号。VREF+/VDDA 必须按板卡核对；软件默认 3300 mV 仅为名义值。详见 measurement.md。

本日 MCU 和 Linux 控制台分别建立基线，无需互接 SPI。i.MX6ULL 的控制台排针和默认波特率以具体板卡资料为准，不套用 MCU 串口配置作为已验证事实。
