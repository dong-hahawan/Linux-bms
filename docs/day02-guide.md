# Day 02｜一个带错误状态的电压样本

> 当前 Day 04 已把应用配置/串口报告迁到 App/Src/bms_runtime.c，main 只保留运行入口。本文保留 Day 02 背景，当前操作以 day04-guide.md 为准。

本次直接修改 firmware/stm32_bms，没有另建 MCU 工程。打开 firmware/stm32_bms/MDK-ARM/stm32_bms.uvprojx 即可编译；.ioc、生成的 ADC 初始化、库文件和所有 App 源文件已经集成。

## 今天新增了什么

- ADC1_IN0 / PA0：12 位、软件触发、单次转换、480 周期采样，ADC 时钟 4 MHz。
- 100 ms 尝试一次，HAL 转换轮询最多等待 5 ms；失败后下一个周期再试。
- 每秒诊断输出，保留第一天的 boot / heartbeat。
- source、valid_bits、sample_seq、sampled_ms、raw、millivolts 和错误状态。
- 默认 3300 mV 未校准参考；调试器软件超时注入和恢复。

Linux 具体开发板、内核、KDIR 仍未定。本次交付模块构建/循环脚本及操作说明，尚未完成 G0。

## 1. 先编译这一个工程

在仓库根目录：

~~~
python tools/verify_stm32.py
python tools/build.py --all
~~~

输出在 build/current。若 Keil/编译器安装位置不同，用 --keil 和 --arm-tool-dir 指定，使用记录中的 ARM Compiler 6.16。编译命令不会烧录。

当前 .uvprojx 请求的器件支持包为 Keil.STM32F4xx_DFP.3.1.1（沿用本地已有设置）；另一台电脑若提示缺包，需准备相同支持包。HAL/CMSIS 源文件已经在工程内，器件支持包与编译器安装不放入源码包。

参考时钟、UART 和 SWD 延续 Day 01：HSI 16 MHz，USART2 PA2/PA3，115200 8N1，PA13/PA14 调试。

## 2. 接线后观察

先按实际开发板原理图确认 PA0 和 GND 排针及板上占用。PA0 是芯片信号名，不是板上排针编号。

1. 使用板卡正常供电，信号源和 MCU 共地。先将 PA0 接 GND，检查接近零的 ADC 码。
2. 再使用与板上模拟电源相容的电位器/受控低压源，输入范围保持在 0..实际 VREF+。不要将电池包、负电压或超过该范围的电压直接接 PA0。
3. 按已确认的下载器配置手动烧录；串口设为 115200 8N1，复位后保存 boot、heartbeat 和 sample 文本。
4. 用参考表实测 PA0 对 GND 的电压，同时记录实际 VDDA/VREF+，填写 measurement.md 的 B02 记录模板。

以下是说明格式的例子，不是实机采集结果：

~~~
BMS sample src=adc1_pa0 seq=1 tick_ms=0 raw=2048 mv=1650 valid=1 rc=0 ref_mv=3300 ref=nominal
~~~

程序实际时间戳和采样序号可能不同。sample_seq 包括失败尝试，heartbeat 的 seq 是独立的发送尝试编号。raw=0、mv=0 只有在 valid=1 时才表示有效近零读数。

## 3. 检查一次失败和恢复

在 Keil 调试器中找到 g_bms_adc_port.force_timeout，默认是 0：

1. 置为 1，让固件保持运行，观察后续 sample 显示 valid=0、rc=-4，raw/mv 清零。
2. 置回 0，观察采集恢复后 valid=1、rc=0。
3. 保存两段串口日志，记录这是“软件注入超时”，不能记成真实 ADC 电气超时。

不要用悬空 PA0 作为超时测试：ADC 仍然可以完成转换，悬空读数不能证明可信输入。调试器若停住 CPU，也会影响时基和采样间隔，不作时序测量。

## 4. 按顺序读代码

1. App/Inc/bms_measurement.h：字段、有效位、序号、时间戳和接口限制。
2. App/Src/bms_measurement.c：调度、完整状态更新、换算、错误后清有效位。
3. App/Inc/bms_adc_port.h / Src/bms_adc_port.c：HAL Start → Poll → Get → Stop，失败清理。
4. Core/Src/adc.c：CubeMX 生成配置；修改外设参数时编辑 .ioc 后生成。
5. Core/Src/main.c 的 USER CODE：初始化、每轮采集和一秒输出。

栈预留通过 .ioc 增加到 4096 B，给诊断格式化留余量；实际峰值仍需板上观测。自编代码不调用 malloc。

## 5. Linux 与本日验收

按 build-linux.md 准备匹配内核构建产物并编译原有 day01_hello 模块，在真实 i.MX6ULL 上重复加载/卸载 3 次，保存日志。模块仍使用同一份代码，不每天复制一个“hello”模块。

- [ ] MCU 实际下载、复位和 UART 已验证。
- [ ] PA0/GND/参考电源及排针已确认。
- [ ] 保存一个受控输入与参考工具的对照；未校准和误差来源写清。
- [ ] 软件注入失败后无有效旧值；解除注入后恢复。
- [ ] Linux .ko 对应实际目标内核，加载/卸载 3 次并检查日志。

这些是实机待验收项，不随 PC 测试自动勾选。当前软件验证记录见 day02-verification.md。
