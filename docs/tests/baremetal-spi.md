# Day 05 裸机 SPI 联调记录

2026-12-04。目标是一次 HELLO 建立会话，然后在约 100 kHz 下用两个独立片选完成每次快照。每阶段 128 字节，连续读取 100 轮。启用放弃测试时，先观察应答就绪，再保持片选释放，等待 STM32 放弃应答并重新接收。

## 代码变化

- 固件在 HAL 未及时预装首字节时等待最多 500 ms，随后在 NSS 高时重新装载。请求一旦观察到片选开始，提前释放且没有完成事件也会重装，包括只拉低 NSS 而没有 SCK 的情况。成功发布 READY 后，等待第一条请求可以保持空闲。 [固件状态机](../../firmware/stm32_bms/App/Src/bms_spi_link.c#L87)
- 主机端 `--abandon-once` 在同一会话内验证应答超时后的恢复。之后读取 `--count` 次快照，记录收到的轮数和有效样本数，最后读取 GET_STATUS 的累计计数。 [主机工具](../../host/spi_probe/spi_probe.c#L167)
- 普通交换从等 REQ_READY 到等待下次接收，共用 500 ms 软件期限。主动放弃分支看到 RESP_READY 后另给恢复最多 1500 ms。同步 SPI ioctl 仍取决于控制器驱动能否按时返回。

## 本机结果

| 检查 | 结果 |
| --- | --- |
| 固件假 HAL | 6 组通过。涵盖 499/500 ms 期限边界、零字节片选、短帧和故障恢复，放弃一次响应后原会话连续 100 个有效模拟快照 |
| 主机内存模型 | 100/100 帧通过，`valid=0`。发送 103 次请求，读取 102 次应答，有意放弃第 2 个请求的应答。虚拟时钟观察等待 500 ms |
| 协议和采样 | 10 份独立黄金帧、10 组协议测试与 2048 次单比特损坏测试通过，采样 5 组及 ADC 端口 8 种场景通过 |
| 构建 | ARM Compiler 6.16 构建固件 0 错误、0 警告，Zig 交叉编译得到 ARM Linux 静态 ELF |
| 实机 | 板卡和 BSP 仍待确认。实机 SPI 轮次、恢复耗时及波形尚无记录，B03 待验收 |

两种软件模型用途不同。固件测试运行实际 SPI 状态机，假 HAL 提供片选和 IRQ 事件。主机自检运行实际命令流程，虚拟端点生成协议应答并模拟 READY，不读取实际 ADC。

### 本机复查命令

```powershell
python tools/verify_stm32.py
python tools/build.py --all
python tools/build_spi_probe.py --arm
```

主机模型全量日志在 `build/current/spi-probe-burst.log`。三行关键输出如下，`wait_ms` 为虚拟时钟，`valid=0` 表示模型没有实际传感器。

```text
abandon recovered seq=2 wait_ms=500
status rx_total=103 decode_errors=0 request_errors=0 responses_encoded=103
summary snapshots=100/100 valid=0 result=ok
```

## 实机操作与记录

先按实际板卡确认电平、片选、SPI 设备和 READY 输入偏移。工具需要支持 GPIO v2 的 Linux，当前参考配置目标为 Linux 5.10 或更新的内核。先烧录同一版本的 MCU 固件，再用下面的模板记录正常跑和放弃跑，替换全部设备及偏移变量。 [接线说明](../wiring.md) · [主机工具说明](../../host/spi_probe/README.md)

```sh
./spi_probe --spi "$SPI_DEVICE" --gpiochip "$GPIO_CHIP" \
  --req-line "$REQ_OFFSET" --resp-line "$RESP_OFFSET" --speed 100000 \
  --count 100 > spi-normal.log 2>&1

./spi_probe --spi "$SPI_DEVICE" --gpiochip "$GPIO_CHIP" \
  --req-line "$REQ_OFFSET" --resp-line "$RESP_OFFSET" --speed 100000 \
  --count 100 --abandon-once > spi-abandon.log 2>&1
```

每次运行记录工具退出码。正常跑检查 100/100、CRC/会话/编号、有效样本数和状态计数。放弃跑再检查 `abandon recovered`，并核对之后的快照仍使用原会话。若有逻辑分析仪，观察请求和读响应各有一个独立 CS 脉冲，放弃那轮只有请求 CS 脉冲。100 kHz 下两阶段纯线时约 20.48 ms，READY 等待、调度和日志都会计入实际用时。NSS 仍由主循环采样，极短脉冲和额外时钟的识别范围要根据实际波形确认。

| 项目 | 实机记录 |
| --- | --- |
| MCU 板型、i.MX6ULL 板型、内核与接线版本 | 待填 |
| 固件及主机工具 Git 提交 | 待填 |
| 正常跑完成数、有效样本数、状态计数、退出码 | 待填 |
| 放弃请求编号、恢复毫秒数、之后完成数、退出码 | 待填 |
| CS/SCK/READY 波形文件、采样率及仪器条件 | 待填 |
| 结论及失败复现条件 | 待填 |
