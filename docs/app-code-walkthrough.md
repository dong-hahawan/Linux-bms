# STM32 App 源码逐函数导读

本导读追踪 Day 05 的源码，覆盖 `firmware/stm32_bms/App/Src` 下 6 个 `.c` 文件中的全部 24 个函数，包括 `static` 函数和两个 HAL 回调。每节的源码链接跳到函数定义。Keil 中可以按同名函数搜索，参数声明在相应的 `App/Inc` 头文件里。 [Day 05 联调步骤](tests/baremetal-spi.md)

## 阅读顺序

| 顺序 | 要解决的问题 | 文件与章节 |
| --- | --- | --- |
| 1 | 上电做什么，每轮主循环怎么走？ | [bms_runtime.c（3 个函数）](#runtime) |
| 2 | 一次 ADC 转换如何落到硬件？ | [bms_adc_port.c（1 个函数）](#adc-port) |
| 3 | 原始 ADC 值怎样变成最新样本和串口文本？ | [bms_measurement.c（3 个函数）](#measurement) |
| 4 | 两次片选事务和 READY 信号怎样配合？ | [bms_spi_link.c（8 个函数）](#spi-link) |
| 5 | HELLO、快照、状态请求分别返回什么？ | [bms_service.c（4 个函数）](#service) |
| 6 | 帧怎样按字节编解码、怎么校验和配对？ | [bms_protocol.c（5 个函数）](#protocol) |

先从 `main` 的 `bms_runtime_init()` 和 `bms_runtime_poll()` 进入。读采样时，把 `measurement.latest` 当作主线。读 SPI 时，每看到一次 `arm()`，先分清这次是装载请求阶段还是响应阶段。 [主程序入口](../firmware/stm32_bms/Core/Src/main.c#L87) · [生成的 SPI2 中断入口](../firmware/stm32_bms/Core/Src/stm32f4xx_it.c#L204)

```mermaid
flowchart TD
    M[main 主循环] --> R[bms_runtime_poll]
    R --> S[bms_spi_link_poll 前后各一次]
    R --> T[bms_measurement_tick]
    T --> A[config.read 指向 bms_adc_read]
    A --> D[HAL ADC 开始 等待 读取 停止]
    T --> L[measurement.latest]
    R --> F[bms_measurement_format]
    L --> F
    F --> U[write_text 通过 USART2 发送]
    S --> H[bms_service_handle]
    H --> P[bms_protocol_decode 和 encode]
    L --> H
    I[SPI2_IRQHandler → HAL_SPI_IRQHandler] --> C[完成或错误回调]
    C -. 关闭 READY 并置事件标志 .-> S
```

三个状态对象值得先认清。`measurement.latest` 保存最近一次采集尝试，失败也会更新。SPI 模块的 `rx`、`tx` 由 HAL 在传输期间使用，应答装载后保持冻结。SPI 模块里的 `service` 持有会话和计数，`bms_service_selftest()` 使用另外一份临时对象。

<a name="runtime"></a>

## 1. `bms_runtime.c` 组织应用启动和每轮工作

这个文件拥有真实的 `measurement`、ADC 端口 `g_bms_adc_port`、报告时间 `last_report_ms` 和串口发送失败计数 `report_errors`。CubeMX 生成的 `main` 完成外设初始化后，只通过两个公开入口使用它。

### `write_text` — 向 USART2 发送一段诊断文本

**参数与返回。** `text` 指向调用期间可读的字节，`length` 是要发的字节数，允许 1～191。它是 `static void`，调用者从 `report_errors` 观察 HAL 发送失败。 [函数源码](../firmware/stm32_bms/App/Src/bms_runtime.c#L20)

1. 通过 `length > 0` 和 `length < BMS_MEASUREMENT_LINE_CAPACITY` 限制长度。因为条件采用 `&&`，长度超界时直接跳过 HAL 调用，计数也不增加。函数内部依赖调用者提供有效文本地址。
2. `HAL_UART_Transmit(&huart2, text, length, 100u)` 是同步发送。`huart2` 选定 USART2，`100u` 给出等待超时毫秒数。长度已小于 192，转为 `uint16_t` 时数值保持完整。
3. HAL 返回非 `HAL_OK` 时增加 `report_errors`。下一次轮询按原调度继续运行。

**调用关系。** `bms_runtime_init()` 用它发启动文本，`bms_runtime_poll()` 在格式化采样成功后用它发诊断行。两处都传实际文本长度，字符串结尾的 `\0` 留在内存里。

### `bms_runtime_init` — 初始化采集、运行协议自检、准备 SPI

**参数与返回。** 无参数。依赖 CubeMX 已初始化 ADC1、USART2、GPIO 和 SPI2。返回 `0` 表示应用初始化成功，配置或 RAM 自检失败返回 `-1`，由 `main()` 调用 `Error_Handler()`。 [函数源码](../firmware/stm32_bms/App/Src/bms_runtime.c#L28)

1. 组装采集配置，读取函数设为 `bms_adc_read`，上下文是指向 `hadc1` 的 `g_bms_adc_port`，周期 `100 ms`、转换轮询超时 `5 ms`，参考电压为名义值 `3300 mV`。`reference_measured=0` 使后续样本带 `nominal` 标记。
2. 用 `HAL_GetTick()` 取得启动以来的毫秒数，调用 `bms_measurement_init()`。`||` 会短路，如果采集配置校验失败，就立即返回 `-1`，跳过协议自检。
3. `bms_service_selftest()` 在 RAM 中验证 CRC 和 HELLO 的编解码。通过后调用 `bms_spi_link_init()`，两根 READY 先拉低。首次请求接收在后面的轮询中装载。
4. 将 `last_report_ms` 设为当前 tick 减 `1000`，首次满足空闲条件时就可以报告。调用 `write_text(boot, sizeof boot - 1u)` 发送启动行。串口发送失败只记数，初始化仍返回 `0`。

**调用关系。** `main()` → `bms_runtime_init()` → `bms_measurement_init()` → `bms_service_selftest()` → `bms_spi_link_init()` → `write_text()`。箭头在这里表示顺序，后四个函数由 `bms_runtime_init()` 各自直接调用。

### `bms_runtime_poll` — 调度 SPI、采样和串口报告

**参数与返回。** 无参数、无返回值，每轮由 `main()` 调用一次。它直接使用本文件的采集对象和报告时间。 [函数源码](../firmware/stm32_bms/App/Src/bms_runtime.c#L42)

1. 取 `now_ms`，先调用 `bms_spi_link_poll(&measurement, now_ms)`。返回的 `idle` 用于决定本轮是否尝试串口报告，例如 SPI 链路正处于响应阶段时会跳过打印。
2. 总是调用一次 `bms_measurement_tick()`。它自己检查 100 ms 周期，没到点迅速返回。到点后同步等待一次 ADC 转换，此时 SPI IRQ 仍可运行。实际采集的结果写入 `measurement.latest.result`，`runtime` 无须另设采样结果变量。
3. 如果第一步观察到空闲，且距上次报告达到 `1000 ms`，先更新 `last_report_ms`，再用 `bms_measurement_format()` 生成文本，长度大于零才发。即使格式化或发送失败，本轮也已更新报告时间。因此一秒是尝试间隔，SPI 长时间繁忙时会推迟，且不会补发错过的报告。
4. 用新的 `HAL_GetTick()` 再轮询一次 SPI，及时处理采样或打印期间出现的 HAL 事件。第一次轮询处理完的请求读取当时已有的样本，第二次轮询才可能用到本轮刚更新的样本。

**调用关系。** `main()` 在每轮末尾还执行 `HAL_Delay(1U)`，它按 SysTick 等待。采样和报告的节拍来自各自的无符号时间差。第一次 SPI 轮询只是一次空闲观察，主机仍可能在随后发送串口文本时开始传输。

<a name="adc-port"></a>

## 2. `bms_adc_port.c` 执行一次真实 ADC 读取

### `bms_adc_read` — 开始、等待、读取并停止 ADC

**参数与返回。** `context` 实际指向 `bms_adc_port_t`，内部 `adc` 指向 `hadc1`，`force_timeout` 可用调试器置位。`timeout_ms` 给 `HAL_ADC_PollForConversion()`，接口接受 1～10 ms。`raw` 指向调用方的 `uint16_t` 输出，只有成功才写入。 [函数源码](../firmware/stm32_bms/App/Src/bms_adc_port.c#L4) · [端口结构和接口声明](../firmware/stm32_bms/App/Inc/bms_adc_port.h#L8)

1. 将通用 `void *context` 转回端口结构指针，依次验证端口、ADC 句柄、输出地址和超时范围。非法参数立即返回 `BMS_MEASURE_E_ARGUMENT`。
2. `force_timeout != 0` 时直接返回 `BMS_MEASURE_E_TIMEOUT`。这个调试分支不会启动转换，用于验证上层会丢弃无效值。
3. `HAL_ADC_Start(port->adc)` 触发软件转换。如果失败，尝试 `HAL_ADC_Stop()` 清理，然后返回 `BMS_MEASURE_E_IO`。
4. `HAL_ADC_PollForConversion(port->adc, timeout_ms)` 等待转换完成。仅在 `HAL_OK` 时用 `HAL_ADC_GetValue()` 读取结果寄存器，先存到局部 `value`。
5. 无论轮询成功与否，都执行 `HAL_ADC_Stop()`。停止失败优先返回 `E_IO`。停止成功后，轮询的 `HAL_TIMEOUT` 映射为 `E_TIMEOUT`，其他轮询失败映射为 `E_IO`。
6. 检查 `value <= 4095`，超界返回 `E_RANGE`。前面的步骤都通过才执行 `*raw = (uint16_t)value` 并返回 `OK`。

**调用关系。** `bms_runtime_init()` 将 `bms_adc_read` 和 `&g_bms_adc_port` 一并装进配置。到点后 `bms_measurement_tick()` 通过 `measurement->config.read(...)` 间接调用它。在这条链上，`raw` 是 `tick()` 的局部变量地址。

<a name="measurement"></a>

## 3. `bms_measurement.c` 维护最近一次样本

`bms_measurement_t` 保存配置、最新样本、上次尝试时间和成功/失败计数。`bms_sample_t` 包含来源、序号、采样开始时间、原始码、电压估计、参考电压、有效位及结果。采集由运行层调度，SPI 快照读取已保存的数据。 [采样和配置结构](../firmware/stm32_bms/App/Inc/bms_measurement.h#L30)

### `bms_measurement_init` — 校验配置并建立初始采样状态

**参数与返回。** `measurement` 是要初始化的对象，`config` 提供读取回调、上下文、周期、超时和参考电压，`now_ms` 是当前毫秒数。成功返回 `BMS_MEASURE_OK`，参数不合法返回 `BMS_MEASURE_E_ARGUMENT`。 [函数源码](../firmware/stm32_bms/App/Src/bms_measurement.c#L8)

1. 创建清零的局部对象 `next`。验证两个指针和读取回调，周期必须在 1～`0x7fffffff` ms，超时在 1～10 ms，参考在 1～3600 mV，`reference_measured` 只接受 0 或 1。参数不合法时原对象保持原值。
2. `next.config = *config` 按值复制配置，所以启动函数里的局部 `config` 离开作用域后仍能使用配置字段。其中的 `context` 是指针，因此它所指的端口必须继续存活。本项目使用静态 `g_bms_adc_port`。
3. 将 `last_attempt_ms` 设为 `now_ms - period_ms`，第一次 `tick()` 可以立即尝试。初始 `latest` 标明 ADC1/PA0、参考电压和参考标记，`result` 为 `E_NOT_READY`，有效位和计数保持零。
4. 设置 `initialized = 1`，执行 `*measurement = next`，整体发布初始化结果。这一步没有访问 ADC。

**调用关系。** `bms_runtime_init()` 调用它。后续 `bms_measurement_tick()` 和 `bms_service_handle()` 都会检查对象是否已经初始化。

### `bms_measurement_tick` — 到期采集一次，提交完整样本

**参数与返回。** `measurement` 是已初始化的采集对象，`now_ms` 是本轮的毫秒数。`SKIPPED=1` 表示尚未到期，`OK=0` 表示取得有效读数。负值表示参数、初始化或采集故障。 [函数源码](../firmware/stm32_bms/App/Src/bms_measurement.c#L31)

1. 空指针返回 `E_ARGUMENT`，未初始化返回 `E_NOT_READY`。随后用 `now_ms - last_attempt_ms` 和周期比较。未到期时不调用 ADC，也不改 `latest` 或计数。无符号减法可跨过正常的 32 位 tick 回绕。
2. 到期时把本次时间写入 `last_attempt_ms`，建立局部 `next`，写入来源、参考值、标记、`上一样本序号 + 1` 和 `sampled_ms=now_ms`。这里记录尝试开始时刻，采样失败也消耗一个序号和一个采样周期。
3. 执行配置中的 `read(context, timeout_ms, &raw)`。端口通常已验证 ADC 码范围，这里再保护回调接口。成功但 `raw > 4095` 变成 `E_RANGE`，非预期返回值归为 `E_IO`。已知超时、IO、范围错误原样保留。
4. 成功时按整数四舍五入近似计算 `mV = (raw × reference_mv + 2047) / 4095`，置 `valid_bits` 的 bit0，增加 `successes`。例如 `raw=2048`、`reference_mv=3300` 得到约 `1650 mV`。
5. 失败时增加 `errors`，新样本的 `raw`、`millivolts`、`valid_bits` 维持初始零值。最后一次性执行 `measurement->latest = next`。这会用失败样本覆盖先前的成功样本，保留失败原因和本次编号。

**调用关系。** `bms_runtime_poll()` 每轮调用 → 通过回调进入 `bms_adc_read()` → 更新 `latest`。之后 `bms_measurement_format()` 可把 `latest` 写成串口文本，`fill_snapshot()` 可把同一对象编码为 SPI 快照。零毫伏也可能是有效读数，阅读结果时先看 `valid_bits`。

### `bms_measurement_format` — 将样本变成一行串口文本

**参数与返回。** `sample` 是只读样本，`buffer` 是调用者的输出数组，`capacity` 包括结尾 `\0` 的可用空间。成功返回文本字节数，不含 `\0`。参数非法返回 `E_ARGUMENT`，格式化或容量失败返回 `E_BUFFER`。 [函数源码](../firmware/stm32_bms/App/Src/bms_measurement.c#L74)

1. 验证两个指针和非零容量，在函数内准备 192 字节的临时文本数组。
2. `snprintf()` 按固定格式写 `src`、`seq`、`tick_ms`、`raw`、`mv`、`valid`、`rc`、`ref_mv` 和 `ref`。`PRIu32` 按平台选择与 `uint32_t` 对应的打印格式。参考标记决定文本是 `nominal` 还是 `measured`。
3. `snprintf()` 的成功返回值是完整文本需要的字符数。若返回负数，或所需长度达到临时数组或目标数组容量，函数把 `buffer[0]` 置为 `\0`，返回 `E_BUFFER`，避免发送截断的诊断行。
4. 通过检查后 `memcpy()` 复制 `length + 1` 字节，连同 `\0` 一起保存。返回 `length`，串口调用按这个长度发送。

**调用关系。** `bms_runtime_poll()` → `bms_measurement_format(&measurement.latest, line, sizeof line)` → `write_text(line, length)`。格式化函数本身只写内存。

<a name="spi-link"></a>

## 4. `bms_spi_link.c` 管理两次 SPI 事务

SPI2 是从机，只有主机压低 NSS 并提供 SCK 才有字节交换。主机先发一个 128 字节请求，再用另一次片选读取 128 字节应答。`rx` 是两个阶段共用的接收缓冲，`tx` 保存完整应答，`dummy` 是请求阶段用的全零发送缓冲。`state`、`request_started`、`started_ms` 由主循环管理，`completed` 与 `failed` 由 HAL 回调通知主循环。跟踪时先区分 HAL 传输状态、NSS 实际电平和应用的 `LINK_*` 状态。

| 观察到的状态 | 两根 READY | 缓冲用途 |
| --- | --- | --- |
| 恢复、处理请求、刚装载或尚未预装首字节 | `0 / 0` | 准备下一阶段或等待 NSS 释放 |
| 请求阶段已就绪 | `1 / 0` | 主机发送请求，MCU 接收进 `rx`，同时发 `dummy` |
| 响应阶段已就绪 | `0 / 1` | MCU 发送冻结的 `tx`，同时收进 `rx` 的数据被忽略 |

表中是可供主机开始事务的就绪电平。请求开始被主循环观察到、完成回调或错误回调发生后会关 READY。观察和物理引脚沿之间可能存在延迟。

### `ready` — 写两根 READY 输出

**参数与返回。** `request` 对应 `REQ_READY`，`response` 对应 `RESP_READY`。`0` 表示低，非零表示高，调用约定是两者不同时为高。无返回值。 [函数源码](../firmware/stm32_bms/App/Src/bms_spi_link.c#L22)

1. 第一次 `HAL_GPIO_WritePin()` 写请求就绪。端口和引脚号取自 CubeMX 生成的 `REQ_READY_GPIO_Port`、`REQ_READY_Pin`。
2. 第二次写响应就绪，用对应的响应宏。每次 HAL 调用通过 GPIO 的 BSRR 设置或复位单个引脚。两个写操作依次发生，调用者通过状态顺序使它们互斥。

**调用关系。** `bms_spi_link_init()`、`arm()`、`bms_spi_link_poll()` 和两个 HAL 回调都调用它。重点看 `ready(0, 0)`，它意味着当前不允许主机发起新的阶段。

### `selected` — 读 NSS，判断主机是否选中从机

**参数与返回。** 无参数，读 `BMS_NSS_GPIO_Port` 和 `BMS_NSS_Pin`。NSS 为低返回 `1`，为高返回 `0`。 [函数源码](../firmware/stm32_bms/App/Src/bms_spi_link.c#L32)

1. `HAL_GPIO_ReadPin()` 读取当前输入电平。
2. 与 `GPIO_PIN_RESET` 比较，转换为“已选中”这个布尔含义。CS 是低有效，看到 `selected()==0` 才表示主机释放了片选。

**调用关系。** `bms_spi_link_poll()` 用它来决定何时可恢复、处理完整请求或发布 READY。这里读取的是引脚的瞬时电平，程序轮询间隙中的极短脉冲可能观察不到。

### `reset_spi` — 清掉上一阶段残留并重建 SPI2 句柄

**参数与返回。** 无参数、无返回值。调用前的约定是两根 READY 都低，NSS 已观测为高，且函数处在主循环上下文。 [函数源码](../firmware/stm32_bms/App/Src/bms_spi_link.c#L42)

1. `HAL_NVIC_DisableIRQ(SPI2_IRQn)` 屏蔽 SPI2 中断。在复位过程中，旧中断不能使用正在重建的句柄。
2. `__HAL_RCC_SPI2_FORCE_RESET()`、`__HAL_RCC_SPI2_RELEASE_RESET()` 通过 RCC 复位再释放 SPI2 外设。然后将 `hspi2.State` 置为 `HAL_SPI_STATE_RESET`，让接下来的 HAL 初始化执行 MSP 初始化路径。
3. 清 `completed` 和 `failed`，`HAL_NVIC_ClearPendingIRQ()` 丢掉旧的待决中断。这样新阶段开始时不会继承上一阶段的完成或错误标志。
4. 调 `MX_SPI2_Init()`，重新应用 CubeMX 生成的模式、引脚及中断配置。这个复位范围是 SPI 外设及相应事件标志，协议 `service.session_id` 和计数由别处管理。

**调用关系。** 只有 `arm()` 调用。它是每次准备新请求或响应之前的清理步骤，`state` 由 `arm()` 和 `poll()` 决定。 [CubeMX 的 SPI2 初始化](../firmware/stm32_bms/Core/Src/spi.c#L30)

### `arm` — 装载下一阶段的 128 字节收发

**参数与返回。** `next` 是 `LINK_REQUEST` 或 `LINK_RESPONSE`，`now_ms` 是用来记录阶段起点的 tick。无返回值，主循环通过 `state` 观察装载结果，失败留在 `LINK_RECOVER`。 [函数源码](../firmware/stm32_bms/App/Src/bms_spi_link.c#L60)

1. 先关两个 READY，再调用 `reset_spi()`。设置 `state=LINK_RECOVER`，清 `request_started` 和 `ready_published`，保存 `started_ms`。这是装载失败时可直接复用的恢复状态。
2. 屏蔽本路 IRQ，将句柄、发送缓冲、接收缓冲 `rx` 和 `128` 传给 `HAL_SPI_TransmitReceive_IT()`。请求阶段从 `dummy` 发送，响应阶段从已经编码好的 `tx` 发送。即使其中一边的数据无业务用途，SPI 仍按全双工处理两个方向。
3. HAL 返回 `HAL_OK` 才把 `state` 改成 `next`，然后重新使能 IRQ。这个 HAL 调用准备传输条件和中断，真正的后续时钟由主机提供。
4. `arm()` 返回时 READY 仍低。TXE 中断可以预装首个发送字节，后续轮询看到 `TxXferCount < 128` 并通过检查才发布 READY。

**调用关系。** `bms_spi_link_poll()` 在恢复时、生成应答后或响应读完后调用它。调用点先确认 NSS 已释放。`tx` 应在 `arm(LINK_RESPONSE, ...)` 前完成构建，传输期间应保持不变。

### `bms_spi_link_init` — 将传输和协议置于上电初始状态

**参数与返回。** 无参数、无返回值。此时 CubeMX 的 GPIO 和 SPI2 已初始化。 [函数源码](../firmware/stm32_bms/App/Src/bms_spi_link.c#L76)

1. 用 `ready(0, 0)` 关闭两个就绪信号。设为 `LINK_RECOVER`，清完成、错误、请求开始及 READY 发布标志。
2. `bms_service_init(&service)` 把这个真实端点的会话和计数置零。上电后的普通请求需要先完成 HELLO。
3. `memset(dummy, 0, sizeof dummy)` 清请求阶段的 128 字节无业务发送数据。首次装载由随后的 `bms_spi_link_poll()` 在观测到 NSS 高时执行。

**调用关系。** 由 `bms_runtime_init()` 调用。普通短帧、超时或传输重新装载走 `arm()` / `reset_spi()`，不会再次执行这里的协议会话初始化。

### `bms_spi_link_poll` — 推进状态机并决定能否做串口报告

**参数与返回。** `measurement` 指向本轮可读的采集对象，`now_ms` 用于超时判断和快照年龄。返回 `1` 表示本轮观察到请求阶段空闲且可供接收，运行层可以尝试打印。返回 `0` 包含刚装载、事务进行中、等待响应或恢复等情况，单凭 `0` 不能判断发生错误。 [函数源码](../firmware/stm32_bms/App/Src/bms_spi_link.c#L87)

按源码的分支顺序读这七步：

1. **恢复。** 先读 NSS。`state == LINK_RECOVER` 时保持两个 READY 低。若 NSS 已高，调用 `arm(LINK_REQUEST, now_ms)`，这一轮直接返回 `0`，让后续轮询发布就绪。
2. **发现请求开始。** 在 `LINK_REQUEST` 中首次观察到 NSS 低，或 `RxXferCount` 已不等于 `128`，便记 `request_started=1`、保存时间并关 READY。请求阶段只有已发布 READY 且尚未观察到请求开始时可以长期空闲。
3. **优先处理错误或超时。** 回调置 `failed` 就转入恢复。请求装载后一直未发布 READY、请求已开始，或响应尚待取时，各自从阶段起点判断 `500 ms` 期限。超时关 READY 并切到 `LINK_RECOVER`。NSS 一直低时，后续轮询继续等待释放，保持两信号低。
4. **等待 NSS 释放。** 再读一次 NSS，低则返回 `0`。即使 `completed` 已置位，也要等这一阶段的片选释放后才处理或重装。
5. **消费完成事件。** `completed` 为真时关 READY，检查可见的 `RXNE` / `OVR`。`RXNE` 表示接收寄存器还有数据，`OVR` 表示接收溢出，观察到任一情况即转恢复。如果是正常请求阶段，就调用 `bms_service_handle(&service, rx, 128, measurement, now_ms, tx, sizeof tx)`。返回 `BMS_PROTO_OK` 表示 `tx` 已构建为完整应答，包括合法的线上 `ERROR`，于是装载 `LINK_RESPONSE`。协议拒绝或响应传输完成时，直接装载下一个 `LINK_REQUEST`。
6. **识别可见短帧。** 完成标志未置位，已经观察到请求开始或 `RxXferCount != 128`，而 NSS 已高时，判定事务未收满。即使只看见片选被主机拉低却没收到任何字节，也会关 READY、进入恢复。
7. **发布就绪。** `TxXferCount < 128` 表示发送数据已经开始预装。短暂屏蔽 SPI2 IRQ，再检查无失败、无完成、NSS 高、接收计数仍为 `128`。条件都满足且 `ready_published=0` 才置对应 READY，设置发布标志后使能 IRQ。这个短临界区避免回调关 READY 后被同一次发布误拉高。只有空闲的请求阶段返回 `1`，响应阶段等待主机读回时仍返回 `0`。

**调用关系。** `bms_runtime_poll()` 前后各调用一次。两个 HAL 回调只提供事件，主循环在这里消费它们并调用 `bms_service_handle()`。请求收到后先产生完整 `tx`，READY 置高以后即使采样更新也不会改写该应答。当前版本以软件轮询电平和 HAL 计数协同工作，极短的 CS 脉冲、额外时钟与恢复波形仍需实板验证。 [Day 04 验证边界](day04-verification.md)

### `HAL_SPI_TxRxCpltCallback` — 发布全双工传输完成事件

**参数与返回。** `hspi` 是 HAL 告知的句柄，无返回值。仅当其地址是 `&hspi2` 时处理。 [函数源码](../firmware/stm32_bms/App/Src/bms_spi_link.c#L147)

1. 过滤其他 SPI 句柄。
2. `ready(0, 0)` 关闭两根 READY，将 `completed` 置为 `1`。
3. 控制返回 HAL，主循环在对应阶段消费这个标志，并单独检查 NSS 是否已释放。

**调用关系。** `SPI2_IRQHandler()` → `HAL_SPI_IRQHandler(&hspi2)` → HAL 的完成路径 → 此回调。MCU 代码从中断得知收发已完成，CRC 校验和协议构造留给 `bms_spi_link_poll()`。

### `HAL_SPI_ErrorCallback` — 发布传输错误事件

**参数与返回。** `hspi` 是 HAL 传入的出错句柄，无返回值。对 `hspi2` 以外的调用保持静默。 [函数源码](../firmware/stm32_bms/App/Src/bms_spi_link.c#L156)

1. 确认是当前模块使用的 SPI2。
2. 关闭 READY，设置 `failed=1`，让主机停止开始新的阶段。
3. 回调返回后，主循环在 `poll()` 中看到 `failed`，进入恢复，等 NSS 高再装载新请求。这里记录的是“本次失败”标志，具体 HAL 错误细节可在调试器查看句柄。

**调用关系。** `SPI2_IRQHandler()` → `HAL_SPI_IRQHandler()` → HAL 的错误路径 → 此回调。复位操作由随后 `poll()` → `arm()` → `reset_spi()` 执行。

<a name="service"></a>

## 5. `bms_service.c` 决定如何回答请求

协议服务读取普通内存中的请求缓冲和采集状态，生成普通内存中的应答缓冲。`service.session_id` 保存当前会话，`rx_total`、`decode_errors`、`request_errors`、`responses_encoded` 分别记录处理尝试、解码失败、请求语义失败和成功编码的应答数。应答数从编码时开始累计，实际 SPI 发送由链路层负责。 [服务结构](../firmware/stm32_bms/App/Inc/bms_service.h#L12) · [应答字段表](spi-protocol-v3.md)

### `fill_snapshot` — 将最新样本转换成 32 字节快照 payload

**参数与返回。** `frame` 是待填充的应答对象，调用方已清零，保留字节因此保持零值。`measurement` 是只读采集对象。`now_ms` 是生成应答时的 tick，应与样本时间使用同一时基。无返回值。 [函数源码](../firmware/stm32_bms/App/Src/bms_service.c#L13)

1. 从 `measurement->latest` 取得样本。用无符号差 `now_ms - sampled_ms` 计算样本年龄，从原有效位中仅取电压 bit0，从原标志中仅取“名义参考”bit0。
2. 未采样（`E_NOT_READY`）或时间差达到半范围 `0x80000000` 时，将年龄设为 `UINT32_MAX`，表示未知。年龄 `>=1000 ms` 时清有效位并设置过期 bit1。采样结果非 `OK` 时也清有效位。失败样本仍可能很新，是否过期和是否采集成功是两个字段。
3. 写入 32 字节 payload。偏移 0、1 存来源和标志，2 存采样结果，4 存有效位，8 存样本编号，12 存年龄，16 存毫伏，20 存原始码，22～23 保留，24 存参考毫伏，28 存采样开始 tick。偏移均从 payload 开始算。
4. 电压无效时，序列化出的毫伏和原始码为零，样本序号与结果仍保留。负采样返回码通过转为 `uint16_t` 后写入二进制补码，例如 `-4` 变成小端 `fc ff`。整个过程只更改应答对象，原采样对象仍保持原样。

**调用关系。** 仅由 `bms_service_handle()` 的快照分支调用。它用 `bms_wire_put_u16/u32()` 写多字节字段。帧头、CRC 和末尾填充由外层 `bms_protocol_encode()` 统一处理。

### `bms_service_init` — 建立无会话、计数为零的服务对象

**参数与返回。** `service` 指向要初始化的服务对象。空指针返回 `BMS_PROTO_E_ARGUMENT`，成功返回 `BMS_PROTO_OK`。 [函数源码](../firmware/stm32_bms/App/Src/bms_service.c#L44)

1. 用 `{0}` 创建空对象，检查输出地址。
2. 设置 `initialized=1`，整份赋值写入目标。`session_id=0` 表示尚未握手，其余累计数归零。

**调用关系。** `bms_spi_link_init()` 用它初始化真实端点，`bms_service_selftest()` 用它初始化栈上的临时对象。前者的会话由主机随后发出的 HELLO 建立，结束一次 SPI 事务不会重新初始化它。

### `bms_service_handle` — 解码、检查会话、构造并编码应答

**参数与返回。** `service` 是可写会话对象。`request` 和 `request_size` 是请求缓冲和实际长度。`measurement` 是已初始化的只读采集对象。`now_ms` 用于年龄或状态 tick。`response` 和 `response_capacity` 是可写输出缓冲和容量，至少 128 字节。负返回值表示没有可发送的帧，`OK` 表示已经编码了一帧，其中也可能是带线上状态码的 `ERROR`。 [函数源码](../firmware/stm32_bms/App/Src/bms_service.c#L55)

1. 校验指针、对象初始化状态及应答容量。这些调用前提失败时直接返回，`rx_total` 也不递增。
2. 先增加 `rx_total`，再执行 `bms_protocol_decode()`。如果帧结构、长度、版本、CRC 或填充错误，增加 `decode_errors` 并原样返回解码错误。例如坏 CRC 不构造 `ERROR`，因为请求头目前没有通过校验。
3. 使用已解析的 `in` 建立应答骨架。`type` 初始设为请求类型与 `0x80` 按位或，原请求 `request_seq` 与 `session_id` 回显。按顺序检查请求状态字段为零、payload 为空、命令类型受支持。HELLO 要求请求会话非零。普通命令先判断是否还没 HELLO，再判断会话是否相同。
4. 依据检查结果填充以下一种应答：

   | 分支 | 填什么 | 需要记住的行为 |
   | --- | --- | --- |
   | 请求语义错误 | `0xff`，线上 `status`，4 字节错误 payload | 增 `request_errors`。携带原命令类型和错误码，回显已验证的编号、会话 |
   | `HELLO` | `0x81`，16 字节能力信息 | 固件版本字段 `0x00000300`、电压能力、128 字节帧、来源、采样周期。新非零会话可以替换旧会话 |
   | `GET_SNAPSHOT` | `0x82`，由 `fill_snapshot()` 写 32 字节 | 读取最近一次采集尝试。过期或失败可以得到命令成功但 `valid=0` 的快照 |
   | `GET_STATUS` | `0x83`，32 字节计数和时间 | `rx_total` 已计入本请求，`responses_encoded + 1` 预计计入这份状态应答。计数保持累计 |

5. `bms_protocol_encode()` 将结构编码到 `response`。成功后才增加 `responses_encoded`，并在成功的 HELLO 分支写入 `session_id`。重复发同一 HELLO 会再次得到应答，原累计数不会清空。这里的成功是生成了应答，主机实际读到数据由第二次片选决定。

**调用关系。** 正常固件由 `bms_spi_link_poll()` 在完整请求结束且 NSS 高后调用。启动自检也会调用它，Linux 主机工具的 `--selftest` 用同一函数作为模拟端点。它依次使用 `decode`、请求分支及 `encode`，SPI 硬件收发留在链路模块。 [Linux 模拟调用点](../host/spi_probe/spi_probe.c#L126)

### `bms_service_selftest` — 在 RAM 中跑一次 HELLO

**参数与返回。** 无参数。通过返回 `BMS_PROTO_OK`。CRC 检查失败返回 `E_CRC`，编解码或服务返回失败时原样返回，响应字段不符返回 `E_HEADER`。 [函数源码](../firmware/stm32_bms/App/Src/bms_service.c#L131)

1. 取字符串 `123456789` 的 9 个 ASCII 字节，排除结尾 `\0`，调用 `bms_protocol_crc16()` 验证结果 `0x29b1`。
2. 初始化临时 `service`，构造仅供自检使用的采集状态，标记尚未采样。再创建 HELLO，请求序号 `0x01020304`，会话 `0x11223344`，payload 为空。
3. `bms_protocol_encode()` 把 HELLO 写进临时 `tx`。`bms_service_handle()` 读这块内存，把应答写进另一个临时缓冲 `rx`。`bms_protocol_decode()` 再将 `rx` 解析为 `reply`。每一步失败都提前返回。
4. 检查应答类型、线上状态、16 字节 payload、回显编号和会话、临时服务中保存的会话，以及 payload 声明的 128 字节帧长。

**调用关系。** `bms_runtime_init()` 启动时调用它，测试程序也会运行它。临时变量均属于本次调用，真实 SPI 端点仍由 `bms_spi_link_init()` 单独初始化，真实 ADC、SPI 和 READY 不参与这次自检。

<a name="protocol"></a>

## 6. `bms_protocol.c` 在内存结构与线帧之间转换

`bms_frame_t` 是内存里的字段集合。真正的 v3 线帧固定 128 字节，由 20 字节头、最多 106 字节 payload、2 字节 CRC 和剩余的零填充组成。所有多字节字段小端，CRC 紧跟有效 payload，位置是 `20 + payload_len`。协议函数只处理内存，服务层解释命令，链路层决定何时收发。 [结构声明](../firmware/stm32_bms/App/Inc/bms_protocol.h#L41) · [协议偏移和黄金帧](spi-protocol-v3.md)

### `bms_protocol_crc16` — 计算 CRC-16/CCITT-FALSE

**参数与返回。** `data` 指向只读字节，`length` 为精确字节数，`out_crc` 接收 `uint16_t` 结果。长度为零时允许 `data=NULL`，结果是初值 `0xffff`。输出指针为空或非零长度却无输入，返回 `E_ARGUMENT`。成功返回 `OK` 并写出 CRC。 [函数源码](../firmware/stm32_bms/App/Src/bms_protocol.c#L5)

1. 将工作值设成 `0xffff`，检查指针组合。
2. 每读一字节就把它左移 8 位，与 CRC 高字节异或。随后做 8 次位更新，每次观察移位前的最高位。为 1 就在左移后异或多项式 `0x1021`，为 0 只左移。转换回 `uint16_t` 留下低 16 位。
3. 所有输入字节跑完后写 `*out_crc`。CRC 参数固定，无反射、无最终异或。对 9 字节 `123456789` 的结果是 `0x29b1`。函数只计算值，写到线上时由 `bms_wire_put_u16()` 转成小端字节。

**调用关系。** `bms_protocol_encode()` 对头和有效 payload 计算 CRC 并写到后面，`bms_protocol_decode()` 用同一段数据重算并比较，`bms_service_selftest()` 用已知值验证函数行为。物理帧尾部的零填充由解码器单独检查。

### `bms_protocol_encode` — 将字段逐一写入 128 字节帧

**参数与返回。** `frame` 是只读内存帧，`wire` 是输出数组，`capacity` 是其可写字节数，至少 128。空指针返回 `E_ARGUMENT`，容量不足或 payload 超过 106 返回 `E_SIZE`。成功返回 `OK`，只写输出的前 128 字节。 [函数源码](../firmware/stm32_bms/App/Src/bms_protocol.c#L23)

1. 创建全零临时数组 `next[128]`，检查指针和大小。错误时不写调用方的输出缓冲。
2. 写 magic `42 4d`、版本 `03`、`type`。通过小端函数写 `status`、`payload_len`、`request_seq`、`session_id`。偏移 16～19 预留为零。
3. `memcpy(next + 20, frame->payload, payload_len)` 只复制声明范围。CRC 覆盖 `next[0]` 到 `next[20 + payload_len - 1]`，计算后紧跟 payload 写两个小端字节，剩余由临时数组零初始化提供填充。
4. 用最后一次 `memcpy()` 把完整 `next` 发布到 `wire`。例如 HELLO 请求的 `payload_len=0`，CRC 就落在偏移 20～21，之后是填充。

**调用关系。** `bms_service_handle()` 用它构造真实应答，自检和 Linux 主机工具也用它构造请求。这个函数接受任意 `type/status` 数值，命令是否合法留给 `bms_service_handle()`，响应是否配对由 `bms_protocol_match_response()` 判断。

### `bms_protocol_decode` — 逐层验证字节后发布内存帧

**参数与返回。** `wire` 是收到的只读字节，`length` 是实际接收长度，必须为 128。`frame` 是输出对象，任何检查失败时保持原值。返回 `OK` 或具体的 `E_ARGUMENT`、`E_SIZE`、`E_HEADER`、`E_VERSION`、`E_CRC`、`E_PADDING`。 [函数源码](../firmware/stm32_bms/App/Src/bms_protocol.c#L53)

1. 先查指针与总长度。通过后从偏移 6 读 payload 长度并要求 `<=106`，从而保证后面的 CRC 偏移落在数组内。
2. 校验 magic 与偏移 16～19 的保留字段，接着检查版本。分别返回 `E_HEADER` 或 `E_VERSION`。
3. 重算头和 payload 的 CRC，与声明位置的小端 CRC 比较。CRC 相同后，从 CRC 后第一个字节开始逐个检查，发现非零填充返回 `E_PADDING`。
4. 将类型、状态、请求编号、会话、payload 写入清零的局部 `next`。执行 `*frame = next` 才公开结果，因此调用方不会收到只解了一半的结构。

**调用关系。** MCU 的 `bms_service_handle()` 用它解请求，启动自检和 Linux 主机工具用它解应答。一次成功解码表明帧通过结构检查，命令语义或响应身份还需由对应调用方核对。

### `bms_protocol_seq_after` — 比较可能回绕的 32 位编号

**参数与返回。** `candidate` 是候选编号，`reference` 是参考编号。先计算无符号 `candidate - reference`，当差在 `1`～`0x7fffffff` 返回 `1`，相等、反向或刚好跨半圈都返回 `0`。 [函数源码](../firmware/stm32_bms/App/Src/bms_protocol.c#L94)

1. 差值按 (2^{32}) 取模。例如 `0 - UINT32_MAX` 的结果是 `1`，所以 `seq_after(0, UINT32_MAX)` 判为较新。
2. 半个编号区间内可以判断先后，恰好半圈方向不明确。调用者要确保是在同一会话、可信的编号窗口内比较。

**调用关系。** 当前阶段在协议测试中验证此工具函数。固件检查普通请求的会话、主机匹配响应的编号和会话时，都使用相等比较。样本年龄采用独立的时间差计算。 [回绕断言](../tests/protocol/test_protocol.c#L340)

### `bms_protocol_match_response` — 核对响应归属和应答形状

**参数与返回。** `request` 是已经发出的请求对象，`response` 是通过 `decode()` 的响应对象。空指针返回 `E_ARGUMENT`，编号或会话不符返回 `E_MATCH`，字段形状错误返回 `E_HEADER`，匹配返回 `OK`。匹配成功的合法 `ERROR` 仍携带远端失败状态。 [函数源码](../firmware/stm32_bms/App/Src/bms_protocol.c#L100)

1. 对 `request_seq` 与 `session_id` 做严格相等比较，防止把其他请求或其他会话的应答当成本次结果。要求原请求自己的 `status` 和 `payload_len` 均为零。
2. 对 `ERROR` 响应，检查 4 字节 payload、已定义的错误状态范围、原请求类型、保留字节为零，以及 payload 内错误码与头部状态相同。这个分支验完即返回。
3. 对普通应答，先按请求类型确定预期长度，HELLO 为 16，快照/状态为 32。检查类型为原类型加响应位、`status=0`、长度恰好相等。
4. HELLO 额外核对物理长度 `128`、版本次字段 `0`、来源 `0/1` 和能力位。快照核对来源、标志保留位、有效位范围以及偏移 22 的保留字段。范围内的电压有效位由上层继续解释。

**调用关系。** 当前正常调用点是 Linux `spi_probe` 的 `exchange()`，顺序为读取 → `decode()` → `match_response()` → 检查 `reply->status`。MCU 的 RAM 自检则直接核对它所构造的 HELLO 字段。 [主机配对调用点](../host/spi_probe/spi_probe.c#L167)

### 读帧时常遇到的 4 个头文件函数

这些内联函数由协议和服务模块直接使用，位于 `App/Inc/bms_protocol.h`。`p` 每次都指向已由调用方核对过长度的字节位置。

| 函数 | 参数、流程与调用示例 |
| --- | --- |
| [bms_wire_get_u16](../firmware/stm32_bms/App/Inc/bms_protocol.h#L57) | `p` 指向 2 个可读字节。将 `p[1]` 左移 8 位并与 `p[0]` 合并，返回 16 位值。解码器用它读取 payload 长度和线上的 CRC。 |
| [bms_wire_get_u32](../firmware/stm32_bms/App/Inc/bms_protocol.h#L69) | `p` 指向 4 个可读字节，按 0、8、16、24 位移位合并，返回 32 位值。用在解码器读编号、会话和保留位。 |
| [bms_wire_put_u16](../firmware/stm32_bms/App/Inc/bms_protocol.h#L82) | `p` 指向 2 个可写字节，`value` 是 16 位值。先写低字节，再写高字节，无返回值。编码器用它写状态、长度和 CRC。 |
| [bms_wire_put_u32](../firmware/stm32_bms/App/Inc/bms_protocol.h#L95) | `p` 指向 4 个可写字节，`value` 是 32 位值。通过移位依次写低到高的四个字节，无返回值。服务模块用它写样本编号、时间和毫伏。 |

## 合上文档前跟三条路径

| 场景 | 在 Keil 中按顺序找 | 观察值 |
| --- | --- | --- |
| 上电首次采集 | `main` → `bms_runtime_init` → `bms_measurement_init` → `bms_runtime_poll` → `bms_measurement_tick` → `bms_adc_read` | `last_attempt_ms` 怎样使第一次立即到期。`sample_seq` 从 0 增到 1，`raw` 和 `valid_bits` 按采集结果更新。 |
| Linux 先 HELLO 再读快照 | `arm(REQUEST)` → 完成回调 → `bms_spi_link_poll` → `bms_service_handle` → `fill_snapshot`（快照时）→ `arm(RESPONSE)` | HELLO 后 `service.session_id` 为主机提出的非零值。第一次 CS 释放后构建 `tx`，第二次 CS 只读已有的应答。 |
| 采集失败或帧损坏 | 采集失败看 `bms_adc_read` → `bms_measurement_tick` → `fill_snapshot`。帧损坏看 `decode` → `handle` → `poll` | 前者仍可产生结构正确的快照，但 `valid=0`。后者解码被拒绝，服务无应答，链路回到接请求。 |

可以对照 [采集测试](../tests/measurement/test_measurement.c)、[协议测试](../tests/protocol/test_protocol.c) 和 [SPI 假 HAL 测试](../tests/spi_link/test_spi_link.c) 走读这些路径。假 HAL 对应软件分支验证，真实波形和板卡验证进度见 [Day 04 验证记录](day04-verification.md)。
