# spi_probe：一个明确的两阶段请求

后端为 spidev + Linux GPIO character device v2，要求内核 >=5.10、相应 UAPI 头文件和可用 GPIO。不依赖 libgpiod；实际 i.MX6ULL BSP 未确认，旧内核不适用。

构建：make；交叉构建：make CC=/实际SDK/bin/实际gcc。保持仓库结构，直接编译 MCU 的 bms_protocol.c 和 bms_service.c，不复制协议代码。

`--help` 查看参数。`--selftest --count 100 --abandon-once` 使用内存模型和虚拟时钟，样本保持 `valid=0`。实机运行请指定 `--spi`、`--gpiochip`、`--req-line`、`--resp-line`，两条 GPIO 以输入租约请求。

正常路径：REQ=1/RESP=0 → 128 字节请求事务 → REQ=0/RESP=1 → 独立 128 字节响应事务 → CRC/会话/编号/状态匹配 → 等重新接收。请求阶段收到的数据和读取响应时发出的零字节均为全双工 dummy。

开启 `--abandon-once` 后，HELLO 结束会额外发一次快照，观察到 `RESP_READY` 后等待 `REQ_READY` 恢复，期间保持片选释放。之后用原会话读取 `--count` 份快照，最后发 GET_STATUS。两次快照请求的发起时间目标间隔为 200 ms，较慢的交换自然拉长间隔。提前失败时退出并报告已完成轮数。

原始帧和汇总写 stdout，错误写 stderr。`summary` 中的 `snapshots` 是通过帧校验和匹配的快照数，`valid` 是有有效电压的样本数。`responses_encoded` 也会统计已生成但被放弃的应答。具体命令见 [联调步骤](../../docs/tests/baremetal-spi.md)。

普通交换采用 500 ms 等待总期限，主动放弃的额外观察窗口为 1500 ms，`wait_ms` 从主机观察到 `RESP_READY` 起算。同步 ioctl 的返回时间取决于目标控制器驱动的超时和恢复。[Linux spidev](https://docs.kernel.org/spi/spidev.html) · [GPIO v2](https://docs.kernel.org/userspace-api/gpio/chardev.html)
