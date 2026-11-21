# Linux BMS｜Day 04：SPI 端点与清晰的主线

唯一 MCU 主工程为 **firmware/stm32_bms**，每天在同一工程增量修改，通过 Git 提交/标签区分。当前是软件参考基线，实际开发板、Linux 内核和引脚仍未查清。

## 直接使用

- [Keil 主工程](firmware/stm32_bms/MDK-ARM/stm32_bms.uvprojx)
- [CubeMX 配置](firmware/stm32_bms/stm32_bms.ioc)
- [第四天操作](docs/day04-guide.md)
- [框架与一次请求的调用顺序](docs/code-framework.md)
- [App 源码逐函数导读（6 个文件、24 个函数）](docs/app-code-walkthrough.md)
- [本日验证记录](docs/day04-verification.md)
- [v3 冻结字节表](docs/spi-protocol-v3.md)
- [实际接线核对](docs/wiring.md)、[平台缺项](docs/platform-lock.md)

本次将 main 的自编逻辑收拢为 runtime init/poll，保留 CubeMX 原来的 main/while；删掉与 sample 重复的独立 heartbeat 模块。协议 CRC/长度/会话/有效位/超时继续保留，v3 字节表与黄金帧不变。

## 当前功能

- STM32F401RCT6，HSI 16 MHz；USART2 PA2/PA3，115200 8N1；SWD PA13/PA14。
- ADC1/PA0 每 100 ms 尝试采集，轮询超时 5 ms；3300 mV 名义参考，尚未校准。
- SPI2 Mode0、8 位、MSB first、硬件 NSS：PB12 CS、PB13 SCK、PB14 MISO、PB15 MOSI。
- PB0 REQ_READY、PB1 RESP_READY；仅在对应 HAL RX/TX 装载成功后拉高。
- 单一收发流程：收请求 → 等 CS 释放 → 编码响应 → 等主机读取 → 重新接收。
- SPI IRQ 仅通知完成/错误，协议和采样在主循环；500 ms 超时及 NSS 高时恢复。
- Linux host/spi_probe：spidev + GPIO v2，显式指定设备/offset，HELLO 后读取快照并输出原始帧。

以上是芯片参考映射，不能当作已核对的排针。Linux GPIO v2 要求内核 >=5.10；旧 BSP 需核对后适配，没有预设当前 i.MX6ULL 一定兼容。

## 构建与重生成

在仓库根目录执行：

~~~
python tools/verify_stm32.py
python tools/build.py --all
python tools/build_spi_probe.py
~~~

产物在 build/current。主机工具的 Windows 版本只做内存自检；可用 --arm --zig 显式指定 Zig 来真实交叉编译 ARM Linux 静态 ELF。实际 Linux/供应商 SDK 也可在 host/spi_probe 中执行 make。编译命令不烧录或打开硬件。

修改外设/引脚/时钟需改 .ioc 后实际生成：

~~~
python tools/regenerate_stm32.py --cubemx-dir D:/STM32CubeMX --fw-root D:/实际SDK/STM32Cube_FW_F4_V1.28.3
python tools/update_driver_manifest.py --fw-root D:/实际SDK/STM32Cube_FW_F4_V1.28.3
python tools/verify_stm32.py
python tools/build.py --all
~~~

路径须替换成实际目录。本机完整 SDK 缓存在 .build-tools，不进 Git/ZIP；工程内已有所需 HAL/CMSIS。集成工具只同步 Keil 文件列表与相对路径，不再提供旧 Day 01 的用户区模板注入。

## 固定环境

CubeMX 6.18.1-RC2（.ioc 6.18.1，DB.6.0.181）、CubeF4 V1.28.3/HAL 1.8.5、Keil uVision 5.34/ARM Compiler 6.16。PC GCC 8.1.0，Python 实测 3.14.2。ARM Linux 工具本次实测 Zig 0.15.2。

详情见 docs/toolchain-lock.json、docs/host-toolchain-lock.json。另一台电脑安装版本未核验；器件包请求 Keil.STM32F4xx_DFP.3.1.1。编译器、完整 SDK、缓存不上传。

## 源码位置

| 目录/文件 | 用途 |
| --- | --- |
| Core/Src/main.c | 仅接入 runtime，保留 CubeMX 结构 |
| App/Src/bms_runtime.c | 应用初始化和轮询顺序 |
| App/Src/bms_spi_link.c | 唯一 SPI 收发状态机 |
| App/Src/bms_measurement.c、bms_adc_port.c | 采集及 HAL 接口 |
| App/Src/bms_service.c、bms_protocol.c | 三种请求、会话、编码/CRC |
| Core、Drivers、MDK-ARM | 真实生成初始化、85 个库/许可文件、Keil 工程 |
| host/spi_probe | Linux 诊断工具，协议源码复用 MCU 文件 |
| tests | 协议、采集、ADC、SPI/runtime 假 HAL 测试 |
| artifacts/day04 | 本日小型构建、再生成和工具验证证据 |
| kernel/tutorial/day01_hello | 后续核对实际内核时使用的原最小模块 |

## 验证范围

已执行：Keil 完整编译、协议 10 组（10 个黄金帧、2048 次单比特改变）、采集 5 组（4096 ADC 码）、ADC 8 种场景、SPI/runtime 4 组、主机无硬件自检与 ARM ELF 交叉编译、实际 CubeMX 生成/保留检查。

未执行：实际烧录、串口、ADC 参考工具对照、SPI/READY 物理时序与 100 轮、Linux .ko 编译/加载。主循环 NSS 观察与 HAL 固定计数不能证明发现所有额外时钟/短 CS 脉冲；Day 05 需实测补齐。G0/B02/B03 保持待验收。

## 许可

自编 C/Python 为 MIT，Linux 教学模块与 shell 为 GPL-2.0-only；原厂代码保留其许可证。来源见 THIRD_PARTY.md 与 docs/stm32-driver-manifest.json。历史阶段见 Git 标签，不保留第二套有效 MCU 主工程。
