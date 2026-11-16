# 单一主工程与双机开发约定

## 主工程与修改边界

唯一 MCU 工程是 firmware/stm32_bms，阶段通过 Git 提交或标签区分。旧参考工程已备份到 backups/before-cubemx-20261029-224652，退出有效源码目录。

- .ioc 管理外设、引脚、时钟与生成选项。
- Core 生成的 C/H 只在 USER CODE 区域加入自编内容，保留原 main 和 while(1)。
- App 保存自编模块；App/Src 中新增 .c 由集成工具同步至 Keil。
- .ioc 与 .uvprojx 没有 USER CODE 边界，按配置、源文件列表、Include Paths 和编译器需求同步更新。
- Drivers 使用 CubeMX 从固定软件包复制的源码，完整许可证随工程保留。

## 两台电脑固定的环境

实际版本/程序摘要记录在 toolchain-lock.json。本机已验证 CubeMX 6.18.1-RC2、CubeF4 1.28.3、ARM Compiler 6.16、uVision 5.34；另一台电脑尚未核验，不能宣称已同步安装。

已有源码的 Keil 构建只引用工程内 Core/App/Drivers。需要重新生成的电脑还必须具备相同 CubeMX 和完整 CubeF4 软件包；复制本机的精选旧依赖不能替代完整生成包。

CubeF4 本机生成依赖取自 ST 官方 STM32CubeF4 v1.28.3 仓库及对应 HAL/CMSIS Device 子模块。完整源码/下载缓存留在 .build-tools，不进入 Git/ZIP。固件源码、库文件和编译器是不同交付物，编译器安装目录不上传。

中文路径由生成工具自动建立 ASCII 目录联接指向同一份仓库，避免生成器路径解析问题；它不是第二份工程副本。保存的 .ioc 不绑定本机固件仓库绝对路径。

## 日常顺序

1. 笔记本 git pull，先确认没有待处理冲突。
2. 修改 App 或通过 .ioc 修改配置，运行真实 CubeMX 重生成和集成工具。
3. 执行软件测试、Keil 构建，保存实际结果，检查 git diff。
4. git add 选择性暂存，提交后 push。
5. 台式机 pull，打开 firmware/stm32_bms/MDK-ARM/stm32_bms.uvprojx，编译、手动下载和实机验证。
6. 台式机修改源码/工程配置后也提交、push；笔记本下次工作前先 pull。

不要让两台电脑分别维护“参考工程”和“实际工程”。不复制另一个 Day02/Day03 MCU 工程目录。

## 当前 Git 状态的边界

Day 01 交付时尚未配置远程地址；2026-11-04 已检测到 origin，当日按用户要求只保留本地代码。2026-11-05 的 Day 03 已获得上传授权，按本节下方的新记录执行；旧日期的上传限制不作为本日限制。

2026-11-04：用户要求 Day 02 保留本地，由用户自行上传 GitHub。本次只生成本地代码、验证结果及 Git 阶段记录，没有执行 push。当前构建统一使用 tools/build.py，产物在 build/current；旧 build_day01.py 兼容入口也构建当前 checkout。

阶段标签使用 day01-cubemx-baseline 表示代码生成/构建基线；MCU 烧录/串口和 Linux 模块实机验证仍需单独记录。

Day 02 使用 day02-software-baseline，仅表示软件生成/构建基线，不表示 G0/B02 实机验收通过。

2026-11-05：用户授权 Day 03 上传到现有 GitHub origin/main。本次保留同一工程，阶段标签为 day03-protocol-baseline；以远程分支和标签的最终核对结果确认上传，软件基线不表示 SPI/G0 实机已通过。

## Git 保存与忽略

2026-11-16 Day 04 延续详细中文注释、实际编译/测试、同一主工程及 GitHub 上传要求；标签 day04-spi-baseline。main 调度已收拢到 runtime，旧 heartbeat 从当前源码移除，历史通过 Git 查看；没有复制另一套工程。

保存：.ioc、.uvprojx、启动文件、Core、Drivers 与许可证、App、脚本、测试、文档和小型证据。

忽略：完整 SDK、下载缓存、编译器、本地备份、Keil 构建产物、.uvguix/.uvoptx 等本机状态。链接内存布局保存在 Keil 工程；当前默认链接 scatter 由 Keil 根据该布局生成，保留生成启动文件。

新生成或修改配置后，提交前确认工程只引用项目内文件，并由构建测试验证相对路径可用。
