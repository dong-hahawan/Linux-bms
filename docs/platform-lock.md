# 当前平台与版本登记

更新：2026-11-16（北京时间）。

| 项目 | 当前事实 |
| --- | --- |
| MCU | 用户指定 STM32F401RCT6，工程宏 STM32F401xC |
| MCU 主工程 | firmware/stm32_bms，唯一维护入口 |
| Flash / SRAM | 256 KiB / 64 KiB |
| 参考时钟/串口 | HSI 16 MHz，USART2 PA2/PA3，115200 8N1 |
| 电压采集 | 用户选定 ADC1/PA0；12 位单次采集，100 ms 周期；3300 mV 名义参考，未实测 |
| 协议/传输 | v3.0 保持；SPI2 PB12..PB15、PB0/PB1 READY 参考配置已生成，未实机验证 |
| IRQ 优先级 | 当前裸机 SysTick=0、SPI2=1；RTOS 阶段须重新设计 |
| Linux 工具接口 | GPIO character device v2，要求内核 >=5.10；实际 BSP 未查清 |
| 调试接口 | .ioc 配置 SWD，实际下载器/排针待核对 |
| Linux SoC | 用户指定 i.MX6ULL |
| 具体开发板/版本 | 两块板的实物型号仍待登记 |
| Linux 内核/镜像/DTB/SDK | 尚未提供，不能预设 KDIR 或工具链前缀 |
| 当前 CubeMX | 实际执行 6.18.1-RC2，.ioc 6.18.1，数据库 DB.6.0.181 |
| CubeF4 | V1.28.3，HAL 1.8.5，官方固定提交 |
| ARM Compiler | 6.16，AXF producer 已核对 |
| uVision | 5.34 |
| PC 测试 | MinGW GCC 8.1.0 |
| Python | 实测 3.14.2；要求 >=3.10 |
| 另一台电脑 | 工具安装及版本尚未核验 |
| MCU 下载/串口 | 本次未执行 |
| Linux .ko 编译/加载 | 本次未执行 |

精确锁定数据见 toolchain-lock.json；第三方源文件摘要见 stm32-driver-manifest.json。已在当前执行环境实际启动 CubeMX，因此本机可生成；不据此认定另一台电脑也已准备好。

实际板卡确认后继续补：板卡厂商/硬件修订、下载器、供电、引脚占用、UART 连接、镜像/内核 commit、配置、DTB、工具链和恢复办法。
