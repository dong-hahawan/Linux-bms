# Linux BMS｜Day 05 裸机 SPI 联调

唯一 MCU 主工程为 **firmware/stm32_bms**，每天在同一工程增量修改，通过 Git 提交/标签区分。当前是软件参考基线，实际开发板、Linux 内核和引脚仍未查清。

## 直接使用

- [Keil 主工程](firmware/stm32_bms/MDK-ARM/stm32_bms.uvprojx)
- [CubeMX 配置](firmware/stm32_bms/stm32_bms.ioc)
- [第五天联调步骤与验收记录](docs/tests/baremetal-spi.md)
- [第四天操作](docs/day04-guide.md)
- [框架与一次请求的调用顺序](docs/code-framework.md)
- [App 源码逐函数导读（6 个文件、24 个函数）](docs/app-code-walkthrough.md)
- [第四天验证记录](docs/day04-verification.md)
- [v3 冻结字节表](docs/spi-protocol-v3.md)
- [实际接线核对](docs/wiring.md)、[平台缺项](docs/platform-lock.md)

Day 05 在现有裸机流程上补齐首字节预装超时和零字节片选恢复。Linux 工具可用 `--count 100 --abandon-once` 在 HELLO 后放弃一次读回，再用原会话读取 100 次快照并输出状态汇总。入口仍是 `main` 调用 `bms_runtime_init()` 和 `bms_runtime_poll()`。

## 当前功能

- STM32F401RCT6，HSI 16 MHz；USART2 PA2/PA3，115200 8N1；SWD PA13/PA14。
- ADC1/PA0 每 100 ms 尝试采集，轮询超时 5 ms；3300 mV 名义参考，尚未校准。
- SPI2 Mode0、8 位、MSB first、硬件 NSS：PB12 CS、PB13 SCK、PB14 MISO、PB15 MOSI。
- PB0 REQ_READY、PB1 RESP_READY；仅在对应 HAL RX/TX 装载成功后拉高。
- 单一收发流程：收请求 → 等 CS 释放 → 编码响应 → 等主机读取 → 重新接收。
- SPI IRQ 仅通知完成/错误，协议和采样在主循环；500 ms 超时及 NSS 高时恢复。
- Linux host/spi_probe 通过 spidev 和 GPIO v2 读 READY，HELLO 后按约 5 Hz 请求快照，最后读取 GET_STATUS。日志包含原始帧、收到的快照数、有效样本数与链路状态。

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
| artifacts/day04 | 第四天构建与 CubeMX 生成记录 |
| kernel/tutorial/day01_hello | 后续核对实际内核时使用的原最小模块 |

## 验证范围

Day 05 已完成 Keil 构建、协议 10 组、采集 5 组、ADC 8 种场景和 SPI/runtime 6 组，还完成主机内存自检与 ARM Linux ELF 交叉编译。固件假 HAL 与主机内存模型分别通过放弃一次响应后连续 100 次快照的检查。

实机 B03 待验收。板卡和内核版本尚待确认，实际烧录、两板 100 轮 SPI 交换、CS/READY 波形、ADC 对照和 Linux 模块加载均未执行。

## 许可

自编 C/Python 为 MIT，Linux 教学模块与 shell 为 GPL-2.0-only；原厂代码保留其许可证。来源见 THIRD_PARTY.md 与 docs/stm32-driver-manifest.json。历史阶段见 Git 标签，不保留第二套有效 MCU 主工程。
