# 单通道电压来源与 B02 记录

## 当前测量边界

用户选定 STM32F401RCT6 内部 ADC1 / PA0，软件来源值为 BMS_SOURCE_ADC1_PA0。这里只估算 PA0 对地电压，尚无电池包分压、隔离、电流/温度通道或电量算法。具体开发板、参考仪表和实际接线仍待核对。

ADC 参考配置由 CubeMX .ioc 生成：12 位右对齐，通道 0，单次软件触发，APB2 16 MHz / 4，480 周期采样，无 DMA/转换中断。芯片 ADC 与引脚映射依据 [ST STM32F401xB/xC 数据手册](https://www.st.com/resource/en/datasheet/stm32f401rc.pdf)；开发板接线还须看板卡原理图。

换算：millivolts = round(raw × reference_mv / 4095)。这是一条包含两端点的工程估算式，并不构成精度保证。实际 VREF+/VDDA、ADC 增益/零偏、参考工具、源阻抗和布线都会影响结果。

默认 reference_mv=3300、reference_measured=0，flags bit0=1、文本 ref=nominal。核对实际参考源并实测后，在 main.c 的 USER CODE 配置填写数值、将 reference_measured 置 1，此时文本 ref=measured；它仅说明使用实测参考值，不表示整个 ADC 通道已校准。不得把默认 3300 写成实测结果。

## 字段和错误语义

| 字段 | 当前含义 |
| --- | --- |
| source | 1=ADC1 PA0；0=无来源；PC 测试假端口只存在于 tests |
| valid_bits bit0 | 本次转换和停止成功、原始值在 0..4095，电压换算可用；不是测量精度认证 |
| flags bit0 | 参考电压仍是名义值，未实测确认 |
| sample_seq | uint32，每次到期实际尝试加 1，包括失败；不是成功次数，允许回绕 |
| sampled_ms | uint32，尝试开始时的 HAL_GetTick，不是 UTC 或精确采样沿 |
| raw | 成功为 0..4095；失败清零，同时清 valid_bits |
| millivolts | 仅 PA0 对地电压估计；失败清零，不得脱离 valid_bits 使用 |
| result | 0=成功，-2=未开始，-3=IO/停止失败，-4=转换轮询超时/软件注入，-5=原始值越界 |
| successes/errors | 实际成功/失败尝试计数；自然按 uint32 回绕 |

tick 返回 1 只表示未到期，不更新样本。初始化、参数和格式化错误参见头文件。发送失败只计入报告错误，不伪造新测量；采集仍会继续。

采集周期为 100 ms、默认转换轮询超时 5 ms，失败也限速；HAL 时基中断必须正常运行。每次调用完成后尝试 Stop，Stop 失败同样不发布有效值。主循环并非硬实时调度：串口等待或调试暂停会造成偏差，不补采错过的周期。

## 输入与参考工具

按实际 VREF+ 限制受控输入，先确认共地。建议先测 GND，再选一个范围内稳定电压点，记录参考表读数和 ADC 输出。尚未约定实测误差阈值，本次不填精度、校准通过或 B02 通过。参考来源和误差预算确定后再设验收阈值。

采集错误可用调试器 g_bms_adc_port.force_timeout=1 注入，清零后恢复。这是软件错误路径实验；断开输入导致的悬空读数不能作为转换超时证据。

## B02 待填写记录

| 项目 | 实际记录 |
| --- | --- |
| 日期、固件 Git 提交、HEX/BIN SHA256 | 待实测 |
| 具体板型、原理图版本、PA0 排针 | 待实测 |
| 供电、VREF+/VDDA 接法与实测值 | 待实测 |
| 参考仪表型号、分辨率、校验条件 | 待实测 |
| 受控输入接法与电压范围 | 待实测 |
| 配置 reference_mv 与 reference_measured | 默认 3300 / 0，尚未实测确认 |
| 稳定点 raw、估计 mV、参考 mV、差值 | 待实测，原始行存 docs/tests/B02-measurement-template.csv 的副本 |
| 软件注入失败与解除后的原始 UART 日志 | 待实测，明确写 software injection |
| 误差预算、阈值和结论 | 待制定并实测 |

当前 B02 状态：软件接口/测试已实现，物理输入与参考工具对照未执行。
