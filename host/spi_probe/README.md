# spi_probe：一个明确的两阶段请求

后端为 spidev + Linux GPIO character device v2，要求内核 >=5.10、相应 UAPI 头文件和可用 GPIO。不依赖 libgpiod；实际 i.MX6ULL BSP 未确认，旧内核不适用。

构建：make；交叉构建：make CC=/实际SDK/bin/实际gcc。保持仓库结构，直接编译 MCU 的 bms_protocol.c 和 bms_service.c，不复制协议代码。

--help 查看参数，--selftest 仅内存模型，不打开设备，不输出有效电压。真实运行必须显式给 --spi、--gpiochip、--req-line、--resp-line；两条 GPIO 以输入租约请求。

正常路径：REQ=1/RESP=0 → 128 字节请求事务 → REQ=0/RESP=1 → 独立 128 字节响应事务 → CRC/会话/编号/状态匹配 → 等重新接收。请求阶段收到的数据和读取响应时发出的零字节均为全双工 dummy。

原始帧写 stdout，错误写 stderr，重定向到新日志文件即可保留证据。valid=0 的无效样本与通讯失败不同；协议“编码应答”计数也不是物理传输成功数。

500 ms 是用户态等待总期限，不能强制取消卡住的同步 ioctl，仍依赖目标控制器超时/恢复。[Linux spidev](https://docs.kernel.org/spi/spidev.html)、[GPIO v2](https://docs.kernel.org/userspace-api/gpio/chardev.html)。
