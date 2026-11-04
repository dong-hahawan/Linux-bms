# Day 02 实际验证记录

日期：2026-11-04（北京时间）。唯一 MCU 主工程 firmware/stm32_bms。用户确认 ADC1/PA0，Linux 平台细节未定；本次只做本地开发，由用户自行上传 GitHub。

## 已执行的软件验证

| 项目 | 本次结果 |
| --- | --- |
| CubeMX | 实际执行固定 6.18.1-RC2 / CubeF4 V1.28.3，生成 ADC1/PA0 初始化与库 |
| 同配置再次生成 | 107 个用户区、6 个 App 文件保留；13 个 Core C/H 骨架无变化 |
| 工程集成 | 27 个唯一源文件引用，包含 ADC、ADC Ex 和两个新增 App .c；工程内相对路径 |
| 原厂库 | 82 个 Drivers/许可文件逐字节与固定官方源码对应 |
| 原心跳测试 | 6 组通过 |
| 采集模块测试 | 5 组通过，包括全部 4096 个 ADC 码与独立参考公式比较 |
| ADC 端口测试 | 8 种场景通过；假 HAL 验证清理、超时/IO/越界、注入与恢复 |
| 完整 Keil 重建 | ARM Compiler 6.16，0 Error(s), 0 Warning(s) |
| Linux shell | 3 个脚本语法/帮助及新增脚本 4 个无效参数拒绝检查通过；未加载模块 |
| Python 工具 | 编译语法检查通过 |

Keil 本次构建 Code=8668 B、RO-data=620 B、RW-data=20 B、ZI-data=4972 B；ROM=9308 B，RW=4992 B，在 STM32F401RC 的容量范围内。通过 .ioc 将启动栈预留改为 4096 B；这不是实测栈峰值。

纯软件测试证明采集状态、边界与错误路径行为；不证明真实 ADC 电气、校准精度、轮询时长或板上串口已通过。

## 证据和交付

小型原始证据保存在 artifacts/day02，包括构建/测试日志、Keil 文本日志、真实再生成日志、用户区保留及项目完整性报告。来源清单在 docs/stm32-driver-manifest.json。

代码包由同一干净 Git 提交生成，包含唯一主工程、所需库、脚本、文档、测试及预编译 AXF/HEX/BIN/map；不含完整 SDK、编译器、备份或 .git。outputs 下的压缩包校验报告记录 CRC、文件摘要、向量/HEX/BIN 一致性；解压重建结果另存 extracted-verification.json，以实际报告为准。

本地阶段标签 day02-software-baseline 不包含实机通过的含义。旧工程和执行前 Keil 设置备份在 backups/before-day02-20261104-141403，不进入有效源码或代码包。

## 尚未执行

- MCU 实机下载、复位、UART 采样和注入恢复记录。
- 具体板卡 PA0/VREF+/VDDA 核对及参考仪表对照，B02 尚未通过。
- 实际 i.MX6ULL 内核 .ko 编译、三次加载/卸载和日志检查，G0 尚未通过。
- 第二台电脑的构建/生成器版本一致性验证。
- GitHub 上传；按用户要求没有 push。
