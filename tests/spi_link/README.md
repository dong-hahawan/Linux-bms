# SPI 与运行入口的同接口测试

`python tools/build.py --host` 编译实际的 `bms_spi_link.c` 和 `bms_runtime.c`，链接假 HAL。Day 05 共六组，新增首字节预装超时和零字节片选恢复，以及放弃一次应答后用同一会话完成 100 次快照。既有测试继续检查 READY 发布、TX 冻结、短帧、错误回调、坏 CRC 和周期采样。

从 init/poll 接口、外部电平和假外设记录观察结果，不读取模块私有 state。模型不验证真实 GPIO 采样、HAL IRQ 内部耗时或所有额外时钟；实际 CS/NSS/READY/BSY 恢复仍需实测。旧独立心跳实现和重复测试已删除。
