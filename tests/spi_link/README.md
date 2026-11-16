# SPI 与运行入口的同接口测试

python tools/build.py --host 编译真实 bms_spi_link.c / bms_runtime.c，链接假 HAL。四组测试检查完整请求/响应、READY 装载顺序、TX 冻结、短帧、超时、NSS 持续低、错误/装载失败恢复、坏 CRC、可观察额外接收标志，以及 runtime 周期采样/单条报告。

从 init/poll 接口、外部电平和假外设记录观察结果，不读取模块私有 state。模型不验证真实 GPIO 采样、HAL IRQ 内部耗时或所有额外时钟；实际 CS/NSS/READY/BSY 恢复仍需实测。旧独立心跳实现和重复测试已删除。
