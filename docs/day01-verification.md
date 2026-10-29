# Day 01 实际验证记录：CubeMX 唯一主工程

日期：2026-10-29（北京时间）。对象为 firmware/stm32_bms；旧独立参考工程已备份并移出有效源码。以下实测属于生成/构建/软件测试，不表示板上烧录通过。

## 已执行

| 项目 | 实际结果 |
| --- | --- |
| 真正运行 CubeMX | 本机 6.18.1-RC2，数据库 DB.6.0.181 |
| 使用的固件包 | ST 官方 CubeF4 V1.28.3，HAL 1.8.5，对应固定子模块 |
| 完整生成 | .ioc、Core、Drivers、MDK-ARM 工程与启动文件实际产生 |
| 单一主工程 | firmware 下恰好一个 .ioc、一个 .uvprojx、一个 main.c |
| Keil 集成 | 22 个唯一源文件引用，全部在项目内；Include Paths 为相对路径 |
| 完整重建 | 0 Error(s), 0 Warning(s) |
| 编译器 | AXF producer 证实 armclang/armasm/armlink 均为 ARM Compiler 6.16 |
| PC 测试 | MinGW GCC 8.1.0，严格 C11，6 组全部通过 |
| 再生成保留 | 补充 Keil 配置之前核对 93 个用户区、2 个 App 文件，全部保留 |
| Keil App 条目 | CubeMX 再生成后仍保留，脚本进一步规范配置和相对路径 |
| 原始生成区域 | 11 个 Core C/H 骨架与真实生成基线一致，无用户区外自编改动 |
| 库来源 | 77 个复制的 Drivers/许可文件逐字节对应官方源文件 |
| ZIP 交付 | 从同一干净 Git 阶段打包，并检查内容/CRC/固件文件；报告位于 outputs |

6 组软件测试覆盖启动与周期边界、无效参数保持对象、启动失败恢复、发送失败限速、tick 回绕/长度以及配置边界。假端口不验证串口电气，也不表示测试覆盖率为 100%。

## 内存与产物

Keil map 报告 Code 5244 B、RO Data 512 B、RW Data 12 B、ZI Data 1748 B；ROM 总量 5768 B，RW 总量 1760 B，在 256 KiB Flash / 64 KiB SRAM 范围内。构建尺寸不是运行栈峰值；原厂启动文件预留栈/堆不代表 App 动态分配。

产物在 build/day01/stm32_bms.axf、.hex、.bin、.map。HEX 包含地址；BIN 工具需明确内部 Flash 0x08000000。代码包可附带同一次构建的产物，不会自动烧录。

uVision 的旧模板日志标题可能保留 V5 描述；脚本核对的是 AXF 中三种实际工具的 6.16 producer，而不是仅凭标题认定编译器。项目显式选择 ARM Compiler 6。

## 证据位置

- artifacts/day01/all-build-tests.log：应用测试与实际 Keil 构建。
- artifacts/day01/keil-build.log：本次文本构建日志。
- artifacts/day01/cubemx-regenerate.log：真实 CubeMX 再生成日志。
- artifacts/day01/regeneration-verification.json：93 个用户区及 App 保留结果。
- artifacts/day01/project-verification.json：唯一工程、路径、库和配置检查。
- docs/cubemx-generated-skeletons.json：真实生成的 Core 骨架基线。
- docs/stm32-driver-manifest.json：固定来源及 Drivers 摘要。
- outputs/Linux_BMS_Day01_CubeMX_Main.verification.json：当前 Git 版本的压缩包校验。

生成工具先核对用户代码，再同步工程配置；没有用重新注入模板来掩盖代码丢失。主工程的自编接入只在 USER CODE，时钟/引脚/外设代码由 .ioc 再生成。

## 仍待实机与环境确认

- 实际开发板/下载器/排针/电平核对。
- MCU 手动烧录、复位和真实 UART 启动/心跳记录。
- i.MX6ULL 镜像、内核源码/配置/DTB、SDK 和构建目录核对。
- 真实 .ko 编译及目标板加载/卸载。
- 另一台电脑的 CubeMX/CubeF4/编译器版本一致性。
- 远程 Git 地址尚未配置，本次没有 push 或让另一台电脑 pull。
