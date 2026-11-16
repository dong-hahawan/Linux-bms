# Day 04：SPI 端点与独立主机工具

唯一 MCU 主工程仍是 firmware/stm32_bms，Keil 入口 MDK-ARM/stm32_bms.uvprojx。框架见 code-framework.md。本次实际运行 CubeMX 生成 SPI2、IRQ、READY 配置，App 与 Keil 已集成。

用户本日确认实际板型、内核和引脚仍“未查清”。以下是芯片参考配置，不是已确认的开发板排针。先核对原理图、占用、电平再接线，不预设 Linux SPI 编号或 GPIO offset。

| MCU 信号 | 用途 | 连接到 Linux |
| --- | --- | --- |
| PB12 / SPI2_NSS | 硬件片选输入，内部上拉 | 实际 SPI CS 输出 |
| PB13 / SPI2_SCK | Mode0 时钟输入 | 实际 SCK |
| PB14 / SPI2_MISO | 数据输出 | 实际 MISO |
| PB15 / SPI2_MOSI | 数据输入 | 实际 MOSI |
| PB0 / REQ_READY | MCU 输出，默认低 | 可用 GPIO 输入 |
| PB1 / RESP_READY | MCU 输出，默认低 | 可用 GPIO 输入，后续驱动需支持 IRQ |
| GND | 公共参考 | GND |

PA0 ADC、PA2/PA3 UART、PA13/PA14 SWD 保留。SPI 为从机、Mode0、8 位、MSB first；主机初始 100 kHz。v3 用软件 CRC，未启用硬件 SPI CRC。SysTick/SPI2 的优先级说明见框架文档。

## 本机使用

~~~
python tools/verify_stm32.py
python tools/build.py --all
python tools/build_spi_probe.py
~~~

输出在 build/current。最后一条构建 Windows 上的无硬件自检工具，不会打开设备；自检使用尚未采样的无效数据，不伪造有效电压。

可另执行 python tools/build_spi_probe.py --arm --zig D:/实际目录/zig.exe 交叉编译。实测 Zig 0.15.2，来源与摘要见 host-toolchain-lock.json。编译器/缓存留在 D 盘 .build-tools，不进入 Git/ZIP。

## 目标 Linux 使用

需先确认内核 >=5.10、GPIO v2、实际 SPI/READY 的设备树和引脚。GPIO line offset 是 gpiochip 内编号，不是 STM32 的 PB0/PB1，也不是随便填入的旧 sysfs 全局编号。

仓库放 Linux 原生文件系统，在 host/spi_probe 执行 make，或用供应商 SDK 的 CC 显式构建。未查清 BSP 前，不生成可直接套用的设备树，不自动绑定/解绑驱动。

下面仅为待替换参数示意：

~~~sh
./spi_probe --spi /dev/spidev实际总线.片选 --gpiochip /dev/gpiochip实际编号 --req-line 实际偏移 --resp-line 实际偏移 --count 1 > actual-run.log
~~~

工具先 HELLO，再取快照；--count N 时快照间隔 200 ms。stdout 保留各阶段原始 TX/RX；stderr 报错。设备、GPIO 租约、READY、CRC/匹配错误均失败退出，不自动提权、不改 pinmux 或绑定。

ARM 静态 ELF 仅表示通用 arm-linux-musleabihf/cortex-a7 可编译，实际 BSP 尚未确认。旧于 5.10 的内核不适用当前 GPIO 接口，必须核对后适配，不把自检成功当成可上板运行。

## 简化与验收

main 只调用 runtime 的初始化/轮询。周期采样继续，串口只输出 sample；独立 heartbeat 与旧实现测试已移除，新的运行入口测试覆盖实际流程。第三天协议字节表、CRC、会话与黄金帧不变。

软件结果见 day04-verification.md。本次未执行烧录、两板 SPI/READY、时序或恢复实测；G0/B02/B03 不自动通过。接板后先验证 RX 准备好才拉高 REQ_READY，再完成一次 HELLO/快照；Day 05 收集至少 100 轮和残帧/放弃响应/恢复的真实证据。
