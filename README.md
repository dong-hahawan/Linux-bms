# Linux BMS｜Day 03 协议 v3，唯一 CubeMX 主工程

**MCU 主工程固定为 firmware/stm32_bms。** Day 01 及后续阶段都在这套工程中增量修改，通过 Git 提交/阶段标签区分。

用户指定 STM32F401RCT6、i.MX6ULL；具体开发板型号、排针、下载器与 Linux 内核仍需实物核对。

当前阶段为 **Day 03 协议软件基线**：在同一个工程增加 v3 编解码、HELLO/GET_SNAPSHOT/GET_STATUS 服务、会话和过期检查，保留 ADC1/PA0 与 UART 心跳。G0、B02 和 SPI 实机验收尚未完成。历史阶段通过 Git 标签查看；不复制第二套 MCU 工程。

## 直接打开

- [CubeMX 配置](firmware/stm32_bms/stm32_bms.ioc)
- [Keil 工程](firmware/stm32_bms/MDK-ARM/stm32_bms.uvprojx)
- [Day 03 操作与读代码说明](docs/day03-guide.md)
- [冻结的协议字节表](docs/spi-protocol-v3.md)
- [Day 02 采集说明](docs/day02-guide.md)
- [测量来源、换算和参考电压](docs/measurement.md)
- [Linux 构建及三次加载/卸载](docs/build-linux.md)
- [双机开发约定](docs/development-workflow.md)
- [Day 03 实际验证记录](docs/day03-verification.md)

应用、源文件列表和头文件路径已经集成。打开同一份 Keil 工程即可编译，不需要手动复制参考代码或逐个添加 .c。

## 本次实际生成

已在当前执行环境运行 D:/STM32CubeMX 的真实 CubeMX 命令行生成：.ioc、Core 初始化代码、项目内 Drivers、启动文件和 Keil 工程。外设初始化和时钟代码来自 CubeMX，自编接入只位于 USER CODE 区域；App 放在独立目录。

固定版本见 [toolchain-lock.json](docs/toolchain-lock.json)：

| 工具/依赖 | 本机已验证版本 |
| --- | --- |
| CubeMX 程序 | 6.18.1-RC2，.ioc 标识 6.18.1 |
| CubeMX 数据库 | DB.6.0.181 |
| STM32CubeF4 | V1.28.3，官方固定提交 |
| HAL | 1.8.5，属于该 CubeF4 版本 |
| ARM Compiler | 6.16，按实际 AXF producer 验证 |
| Keil uVision | 5.34 |
| Python | 实测 3.14.2；脚本要求 >=3.10 |
| PC 测试 GCC | MinGW 8.1.0 |

另一台电脑的安装情况尚未核验。它需要相同的生成器/固件包/编译器版本；编译已有主工程使用项目内 Drivers，重新生成才需要完整 CubeF4 软件包。

## 当前功能与参考配置

- HSI 内部 16 MHz，无外部晶振/PLL 依赖。
- USART2：PA2 TX、PA3 RX，115200、8N1、无流控。
- SWD：PA13/PA14；实际排针和占用按板卡原理图核对。
- 复位后输出启动文本，主循环约每秒一次心跳。
- 有限 UART 发送超时、发送错误计数、失败按周期继续尝试。
- ADC1/PA0：12 位、单次软件触发，APB2/4、480 周期采样；默认每 100 ms 尝试一次，轮询超时 5 ms。
- 每秒输出最新样本的来源、有效位、尝试序号、尝试开始 tick、原始值、估算 mV 和错误码。
- 参考电压暂按 3300 mV，输出 ref=nominal；失败立即清有效位，绝不把旧值当新样本。
- 调试器可用 g_bms_adc_port.force_timeout 注入软件超时并检查恢复。
- v3 固定 128 字节帧，小端编码、CCITT-FALSE CRC、严格长度/保留位/零填充验证。
- HELLO 非零会话、最新快照和诊断计数；响应匹配区分编号/会话、线上 ERROR 与本地错误。
- 上电执行独立 RAM 协议自检；尚未启用 SPI/READY。
- 一个完整 MCU 主工程；Linux 最小外置模块用于独立的平台预检。

预期格式如下；它不是本次实机采集结果：

~~~
BMS boot: UART application ready
BMS protocol v3 selftest OK (RAM only)
BMS heartbeat seq=1 tick_ms=1000
BMS heartbeat seq=2 tick_ms=2000
BMS sample src=adc1_pa0 seq=21 tick_ms=2000 raw=2048 mv=1650 valid=1 rc=0 ref_mv=3300 ref=nominal
~~~

实际 tick_ms 可能有调度和发送偏差。Flash 为 256 KiB、SRAM 为 64 KiB，默认从内部 Flash 0x08000000 独立复位启动；没有配置任意 Bootloader 偏移。

## 构建与重新生成

在仓库根目录执行：

~~~
python tools/build.py --host
python tools/build.py --all --keil D:/keil5/UV4/UV4.exe --arm-tool-dir D:/keil5/ARM/ARMCLANG/bin
~~~

当前构建输出在 build/current；不会连接下载器、烧录或加载 Linux 模块。原 build_day01.py 仅为兼容入口，也构建当前版本。

修改 .ioc 后，运行真实 CubeMX 并自动检查用户代码、同步 Keil：

~~~
python tools/regenerate_stm32.py --cubemx-dir D:/STM32CubeMX --fw-root D:/SDK/STM32Cube_FW_F4_V1.28.3
python tools/update_driver_manifest.py --fw-root D:/SDK/STM32Cube_FW_F4_V1.28.3
python tools/verify_stm32.py
python tools/build.py --all
~~~

上面的 SDK 路径是示意，请填写完整官方固件包的实际位置。本机已在 .build-tools/STM32Cube_FW_F4_V1.28.3 准备固定官方源码，工具默认可使用它；该完整仓库不进入 Git 或交付 ZIP。

重新生成工具先比较 USER CODE，再更新 Keil 文件，避免重新注入代码掩盖丢失。新增 App/Src 下的 .c 会自动加入 App 分组；Include Paths 同步使用相对路径。

## 目录

~~~
firmware/stm32_bms/
  stm32_bms.ioc
  Core/Inc、Core/Src/          CubeMX 原始结构，保留 main 和 while(1)
  Drivers/                    CubeMX 复制的本工程 HAL/CMSIS 与许可证
  App/Inc/bms_app.h
  App/Src/bms_app.c
  App/Inc/bms_measurement.h、bms_adc_port.h
  App/Src/bms_measurement.c、bms_adc_port.c
  App/Inc/bms_protocol.h、bms_service.h
  App/Src/bms_protocol.c、bms_service.c
  MDK-ARM/stm32_bms.uvprojx
  MDK-ARM/startup_stm32f401xc.s
kernel/tutorial/day01_hello/  Linux 最小模块
tests/bms_app/                同一 App 的 PC 测试
tests/measurement/            换算、错误、调度和回绕测试
tests/adc_port/               实际端口代码的假 HAL 测试
tests/protocol/               独立黄金帧、边界、会话、回绕和匹配测试
tools/                       构建、真实重生成、集成、校验与打包
docs/                        版本、接线、流程、来源和证据
artifacts/day01/、day02/、day03/  各阶段小型真实构建/再生成证据
backups/                     旧工程本地备份，不属于有效源码、不进 Git
~~~

## 验证状态

已执行：真实 CubeMX 再生成保留检查、Keil 完整构建、协议 10 组（10 份独立黄金帧、2048 次单比特改变）、心跳 6 组、采集 5 组、ADC 端口 8 种场景，以及项目路径/库文件校验。详细记录见 docs/day03-verification.md。

待实机：MCU 下载/复位与串口输出；i.MX6ULL 内核目录匹配、.ko 编译、加载/卸载。Linux SoC 名称不决定具体 BSP 和工具链，当前没有生成假定通用的 .ko。

## 许可与来源

自编 App、USER CODE、PC 测试和 Python 工具按 MIT；自编 Linux 示例按 GPL-2.0-only。生成文件和 Drivers 保留 ST/Arm 原始声明及完整许可证。来源见 THIRD_PARTY.md、docs/stm32-driver-manifest.json。编译器、完整 SDK、下载缓存及个人调试状态不上传。
