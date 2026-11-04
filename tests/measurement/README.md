# Day 02 软件测试

执行 python tools/build.py --host，同时回归原心跳、采集逻辑和 ADC HAL 端口。

- test_measurement.c：全部 4096 个 ADC 码与独立双精度参考式比较；调度、超时/IO/越界后清有效位、限速和恢复、参数不破坏对象、tick/序号回绕、输出黄金文本及容量边界。
- ../adc_port/test_adc_port.c：对实际 bms_adc_port.c 链接假 HAL，检查成功、参数、Start/Poll/Stop 失败、越界、软件注入和恢复；错误路径不发布输出，停止操作有检查。
- ../bms_app：原有 6 组心跳测试继续通过。

fake_hal/adc.h 只进入 PC 编译命令，不进入 Keil Include Paths。假端口和理想公式不证明输入电气、测量精度、实际超时长短或板上恢复已验证。
