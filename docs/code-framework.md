# 代码框架：沿着一次工作的顺序读

2026-11-16，Day 04。你对“有些绕”的判断有依据：Day 03 的 main 混合采样、串口、心跳、协议自检和状态对象；同一秒输出 sample 与 heartbeat，也存在重复调度。本次把调度收拢，并删除不再使用的独立心跳模块，历史代码保留在 Git 标签中。

协议的 CRC、长度、会话、有效位和超时有实际用途，本次保留。精简的是入口和重复路径，不降低数据可信度。

## 1. 主程序现在只做两件事

CubeMX 生成的 main/while 结构保留，自编入口相当于：

~~~c
/* 外设已由上面的 CubeMX 代码初始化。 */
if (bms_runtime_init() != 0) { Error_Handler(); }
while (1) {
    bms_runtime_poll();
    HAL_Delay(1U);
}
~~~

这是说明性摘录，实际 USER CODE 标记完整保存在 Core/Src/main.c。main 不再管理一排应用全局状态，也不直接编码报文。

## 2. 每个模块负责什么

| 模块 | 负责的事 | 读代码入口 |
| --- | --- | --- |
| bms_runtime | 统一初始化；安排 SPI、采样、每秒诊断输出 | init / poll 两个公开函数 |
| bms_measurement | 100 ms 周期、换算、失败清有效位、最新样本 | tick 与 latest |
| bms_adc_port | 把读 ADC 接到 HAL，保留软件超时注入 | bms_adc_read |
| bms_spi_link | SPI2 状态、128 字节缓冲、两个 READY | init / poll |
| bms_service | 请求该做什么：HELLO、快照、状态、ERROR | bms_service_handle |
| bms_protocol | 字节序、CRC、编解码、主机响应匹配 | 对应头文件的详细参数说明 |
| Core / Drivers | CubeMX 初始化、IRQ 入口与 HAL/CMSIS | 改配置用 .ioc 后生成 |

```mermaid
flowchart TD
    M[main: init / while] --> R[bms_runtime: 安排顺序]
    R --> A[bms_measurement: 周期采集]
    A --> H[bms_adc_port: HAL ADC]
    R --> S[bms_spi_link: 收发状态]
    S --> B[bms_service: 处理请求]
    B --> P[bms_protocol: 编解码与 CRC]
    B -. 只读最新样本 .-> A
    R --> U[UART: 每秒 sample]
    I[SPI2 IRQ] -. 完成或错误标志 .-> S
```

运行层只保留两个外部入口。ADC 的回调用于实际 HAL 与 PC 替身之间的接口；SPI 直接调用 HAL，PC 用可记录的假 HAL 测试同样的 init/poll 接口，没有额外的通用消息总线或多层回调转发。

## 3. 一次 SPI 请求怎样走完

状态只有三个：

~~~
RECOVER：READY 都低，等 NSS 高，再清外设并装载请求 RX
    ↓
REQUEST：HAL 装载、TXE 预装首字节后 REQ_READY=1，等主机发 128 字节
    ↓ 完成 IRQ 只关 READY 并置标志；主循环等 NSS 高
用 bms_service_handle 生成完整响应
    ↓
RESPONSE：装载冻结 TX、预装首字节后 RESP_READY=1，等主机再给 128 字节时钟
    ↓ 完成且 NSS 高
重新装载 REQUEST
~~~

主机先看到 REQ_READY 才发请求，忽略第一阶段的 MISO 数据。随后等 RESP_READY，再开一个独立 CS 事务读取响应；MCU 忽略第二阶段同时收进来的 dummy。两个阶段不拼在一个 CS 中。

SPI 模块长期持有 RX/TX 缓冲，传输未结束时不重用。响应装好后冻结，采样继续更新也不会改写待取 TX。采样函数与协议处理都在同一个主循环，读取最新对象时不会与另一个任务撕裂。

## 4. 失败路径为什么仍要保留

- 装载失败：READY 不置高，在 NSS 高时重试。
- 只收部分字节后 NSS 已高：丢弃，不拿旧缓冲尾部补齐本次帧。
- 坏 CRC/结构：不生成业务响应，恢复接收；主机本次等待会失败。
- 观察到请求开始后，或响应待取期间达到 500 ms：READY 都低，进入恢复。
- NSS 一直低：保持恢复状态，等主机释放，不在活动时钟中强行重装。

这不是“所有物理异常已解决”的声明：NSS 由主循环读电平，HAL 按 128 字节计数；短脉冲、额外时钟是否全部可见、HAL IRQ 耗时和恢复波形仍需 Day 05 实测。代码拒绝能观察到的额外 RXNE/OVR，不能声称识别所有物理超长事务。

F401RC 对应 ES0222。代码以 NSS 和字节计数推进，不以 BSY 清零作为唯一结束条件；固定 HAL 版本也含从机 BSY 的有界处理。裸机 SysTick 优先级为 0、SPI2 为 1，让 HAL 在 SPI IRQ 中等待时 tick 超时仍能推进。未来 FreeRTOS 阶段须重新设计 HAL 时基和中断优先级。

## 5. Linux 工具与 MCU 走同一条路径

host/spi_probe 的 exchange 顺序为：等接收就绪 → 发请求 → 等响应就绪 → 读响应 → 校验/匹配 → 等重新接收。一个 500 ms 总期限贯穿整次交换，不在每轮 GPIO 轮询刷新。协议 C 源码与 MCU 共用。

工具固定使用 GPIO v2，要求 Linux >=5.10 和相应 UAPI，不依赖 libgpiod。旧 i.MX6ULL BSP 可能不满足，须核对后适配；交叉编译成功不等于目标板运行通过。

建议顺序：main → runtime → spi_link → service → protocol，先追一条正常请求，再看恢复分支。库函数/参数说明均在头文件或调用处，不必一开始记住所有字段。
