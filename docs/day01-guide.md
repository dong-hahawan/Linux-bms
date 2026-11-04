# Day 01｜直接使用同一个主工程

> 本页记录 Day 01 历史步骤，原始代码见 Git 标签 day01-cubemx-baseline。当前 checkout 为 Day 02，请使用 day02-guide.md；构建入口已统一为 tools/build.py，输出 build/current。

## 1. 今天使用的入口

- CubeMX：firmware/stm32_bms/stm32_bms.ioc。
- Keil：firmware/stm32_bms/MDK-ARM/stm32_bms.uvprojx。
- 自编应用：firmware/stm32_bms/App/Inc/bms_app.h、App/Src/bms_app.c。
- 集成位置：Core/Src/main.c 的 USER CODE Includes、PV、PFP、0、2、3。

这些内容已经集成完成。不要另外新建 Day 01 参考工程，也不需要逐个添加源文件。后续继续在 firmware/stm32_bms 修改，以 Git 提交/标签记录阶段。

## 2. 配置与接线

参考配置已通过 .ioc 保存，并由 CubeMX 生成初始化代码：

| 项目 | 配置 |
| --- | --- |
| 芯片 | STM32F401RCT6 / STM32F401xC |
| Flash / SRAM | 0x08000000 起 256 KiB / 0x20000000 起 64 KiB |
| 系统时钟 | 内部 HSI，16 MHz，PLL 关闭 |
| UART | USART2，PA2/PA3，AF7，115200 8N1 |
| SWD | PA13/PA14 |
| 应用周期 | 1000 ms，失败也按周期限速 |
| HAL 时基 | SysTick，1 ms，裸机 |

接线详见 wiring.md。PA2 接 USB-TTL 的 RX，并共地；PA3 是参考 RX，Day 01 没有接收协议。实际排针、复用占用、逻辑电平及供电先查实物原理图。

## 3. 当天四小时建议

1. 30 分钟核对具体板型、下载器、供电、排针与恢复办法，填写 platform-lock.md。
2. 90 分钟打开主工程、编译、手动下载、打开终端并复位观察。
3. 90 分钟验证 Linux 控制台、镜像/内核构建目录，启动最小模块构建。
4. 30 分钟保存日志、版本与失败信息，提交真实进展。

目前只证明本机生成/构建和软件测试通过。下载与串口步骤需在实物上执行，不在看到 PC 测试成功后直接勾选。

## 4. MCU 操作顺序

1. 拉取当前仓库，保持目录结构不变。
2. 在 Keil 打开 MDK-ARM/stm32_bms.uvprojx，使用固定 ARM Compiler 6.16，先编译。
3. 按实际下载器设置本机 Debug/Utilities 与相应 Flash 算法。下载器尚未指定，不能自动假设 ST-Link 或某块板的连接方式。
4. 依据板卡说明手动下载；终端设 115200 8N1、无流控。
5. 打开终端后复位，保存一次启动文本和至少十条心跳。
6. 再复位一次，确认重新输出 boot、心跳尝试序号从 1 开始。
7. 保存固件版本/哈希、串口设置、原始输出和本次实际结论。

预期文本为 BMS boot 和 BMS heartbeat。tick_ms 是毫秒计数，不保证恰为 1000 的整数倍；心跳序号统计发送尝试，失败可能留下缺口。

## 5. 读代码的顺序

先读 bms_app.h 的接口，再读 App/Src/bms_app.c，最后看 main.c 的 USER CODE：

- write 回调把应用与 HAL 发送分离；context 保存串口对象地址。
- bms_app_init 初始化并尝试发送一次启动行；E_IO 表示发送失败但对象仍可使用。
- bms_app_tick 处理周期和计数；无符号差值在头文件规定的调用间隔内处理 32 位 tick 回绕。
- main 中的 bms_uart_write 使用 HAL_UART_Transmit 和有限的 100 ms 超时。
- 主循环保持 CubeMX 原有 while(1)，只在用户区调用 tick/HAL_Delay。
- 时钟、GPIO、串口初始化及 SysTick 都由 .ioc/CubeMX 管理，不在 App 中重复配置。

头文件中每个自编函数说明用途、参数、返回、上下文、限制和基本用法；原厂生成函数保留原结构与声明。

## 6. 修改和重新生成

应用逻辑在 App 修改；外设、引脚、时钟在 .ioc 修改。

推荐一次完成生成与工程集成：

~~~
python tools/regenerate_stm32.py --cubemx-dir D:/STM32CubeMX --fw-root D:/SDK/STM32Cube_FW_F4_V1.28.3
python tools/build_day01.py --all
~~~

--fw-root 必须指实际完整 CubeF4 软件包。编译已有工程时不需要该外部软件包，因为所需库已复制到 Drivers。

如果直接在 CubeMX 界面 Generate Code，随后运行 python tools/integrate_stm32.py，同步 Keil 的 App 源列表、头文件目录和编译器配置；不需要手动添加文件。首次 USER CODE 已在主工程中，日常生成不再使用 --install-user-code。

配置开启 KeepUserCode。生成工具在补充 Keil 配置之前检查用户代码与 App 是否保留；一旦内容丢失即报错，不用模板重新覆盖用户修改。

## 7. Linux 第一天

Linux 模块仍在 kernel/tutorial/day01_hello。它独立验证目标板外置模块构建和加载链路，不占用 MCU 的 SPI。

按该目录 README 填真实 KDIR/CROSS_COMPILE，保存 uname、构建命令与错误信息；目前具体 BSP 未提供。禁止将 x86 软件测试或目录检查当作 i.MX6ULL .ko 已验证。

## 8. 验收

- [ ] 记录实际板型、下载器、供电、接线和恢复办法。
- [ ] 同一个 Keil 主工程编译成功。
- [ ] MCU 实机下载/复位通过。
- [ ] 保存启动行与十条以上心跳。
- [ ] 第二次复位后重新出现启动行与从 1 开始的序号。
- [ ] 保存 Linux 启动日志与实际内核信息。
- [ ] 匹配的内核构建目录/SDK 已登记。
- [ ] 实际构建 .ko；具备条件后手动加载/卸载并保存日志。

未完成的实机项留待核验，不因代码已交付而自动通过。
