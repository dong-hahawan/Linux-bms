# 主工程 App 软件测试

测试直接编译 firmware/stm32_bms/App/Src/bms_app.c，并包含同一份 App/Inc/bms_app.h。

运行：python tools/build_day01.py --host。

6 组用例覆盖启动输出/周期边界、参数错误保持状态、启动发送失败恢复、发送失败按周期限速、tick 回绕/数字长度，以及配置边界和未初始化对象行为。假发送端只验证应用契约，不代表 MCU UART 实机通过，也不代表 Linux 模块已编译。

测试 main 是 PC 测试入口，不是第二份 MCU 工程。全部自编函数保留中文参数/返回值/限制/基本用法说明。
