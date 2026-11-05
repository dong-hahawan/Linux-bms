# Day 03｜读懂并验证每一个协议字节

本日使用原来的 firmware/stm32_bms 主工程，不复制工程目录。MCU 芯片、HSI、UART、ADC 接线和编译器版本延续 Day 02。Linux 板卡/内核仍未定，G0/B02 未自动通过。

## 今日代码入口

- App/Inc/bms_protocol.h：小端工具、帧结构、CRC、编解码、编号比较和响应匹配；每个接口都说明参数、返回、前提与用法。
- App/Src/bms_protocol.c：先验证/构建局部对象，成功后发布，避免半帧与失败输出污染。
- App/Inc/bms_service.h、Src/bms_service.c：HELLO 会话、最新样本应答、状态计数、合法错误响应和启动自检。
- Core/Src/main.c：USER CODE 内初始化真实服务，并调用独立 RAM 自检；保留 ADC 采集和 UART 输出。
- tests/protocol：独立十帧、C 测试和只读默认的黄金数据检查脚本。

先读 spi-protocol-v3.md 的字节表，再看头文件、实现、测试。只有偏移/宽度确定后才写编码，不把 C 结构体大小当报文大小。

## 编译和测试

在仓库根目录执行：

~~~
python tools/verify_stm32.py
python tools/build.py --all
~~~

PC 测试使用与 MCU 相同的 App 源码。构建输出为 build/current；Keil 入口仍是 firmware/stm32_bms/MDK-ARM/stm32_bms.uvprojx。库、源文件列表和 Include Paths 已集成。

重生成保留检查：

~~~
python tools/regenerate_stm32.py --expect-stable
~~~

该命令需固定的本机 CubeMX/CubeF4。没有新增外设配置，Day 03 不需要另外接 SPI 引脚。

## 板上可以观察什么

手动编译下载后，预期 UART 新增一行：

~~~
BMS protocol v3 selftest OK (RAM only)
~~~

这是预期格式，本次没有实机采集该行。自检验证 CRC 已知值、HELLO 编解码和服务调用，不连接 SPI；真实 g_bms_service 仍保持 session_id=0，需未来真实主机 HELLO。启动自检失败会保留 g_bms_protocol_result 并进入原 Error_Handler。

原 boot、heartbeat、sample 继续输出。Day 02 的超时注入 g_bms_adc_port.force_timeout 也保留；测量仍为 3300 mV 名义参考，尚未做参考工具对照。

## 关键库函数怎样读

| 调用 | 本项目中的用途及参数 |
| --- | --- |
| memcpy(dst, src, n) | 复制确切 n 字节，不自动补零；只用于不重叠区域，帧发送不是整结构复制 |
| memset(dst, value, n) | PC 测试填哨兵，检查失败后输出仍完整；不构造假有效测量 |
| memcmp(a, b, n) | 返回 0 才代表 n 字节完全相同；用于冻结黄金帧对照 |
| snprintf(buffer, cap, fmt, ...) | 诊断文本格式化，仍须检查返回值是否负数或 >=cap；不承担线协议编码 |
| HAL_GetTick() | 返回 uint32 毫秒计数；协议年龄差用无符号运算，不是 UTC |
| HAL_UART_Transmit(handle, data, length, timeout) | 有限超时阻塞发送，只有 HAL_OK 表示整段完成；失败可能已有部分字节上线 |
| HAL_ADC_Start/PollForConversion/GetValue/Stop | 启动、有限等待、成功读结果、停止；ADC 端口中的注释解释错误清理 |
| HAL_Delay(ms) | 主循环最短等待，依赖 SysTick；不保证精确采样周期 |

这些说明也补到了相应自编代码调用处。CubeMX 原始生成区与 ST 库保留原始内容，自编说明位于 USER CODE 或 App。

## 四小时学习建议

1. 45 分钟逐字节解释 HELLO 黄金请求，特别是 CRC 位置与字节序。
2. 75 分钟看 encode/decode 的长度检查、局部缓冲发布和零填充检查。
3. 60 分钟看会话、ERROR 与快照过期路径，运行已有测试并定位断言。
4. 60 分钟对照回绕和损坏用例，保存实际编译结果；具备硬件条件后手动验证启动行。

G0/B02 实机项未完成时仍要继续补齐，不把协议 PC 测试代替 MCU 下载、测量精度、Linux .ko 或 SPI 联调验收。
