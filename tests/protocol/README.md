# v3 协议软件验收：B01 与 B14 的软件部分

执行 python tools/build.py --host，或独立执行 python tests/protocol/reference_vectors.py 只检查冻结数据。固件不编译测试夹具，PC 与 Keil 都使用同一份 bms_protocol.c / bms_service.c。

十组 C 用例覆盖：CRC/小端、十份独立黄金帧、全部 0..127 截短点与 129 字节拒绝、两个帧全部 2048 个单比特改变、明确错误类别、三种服务应答黄金对照、HELLO 幂等/新会话/复位和请求错误、999/1000 ms 过期与回绕、服务失败不回包/计数回绕/收发别名、主机匹配与半范围比较。启动 RAM 自检同样在 PC 调用。

黄金数据由标准库 struct/binascii 独立产生，不调用项目 C。golden_v3.h 供 C 比较，golden_v3.json 供人逐字节查看；reference_vectors.py 默认只检查，--write 仅用于字节表/版本已明确修订的场合。提交前保留冻结字节的评审，不自动覆写预期。

故障输出用哨兵比较确保未被部分发布；最大 payload 106、所有截短点、全帧逐位损坏和回绕均有边界输入。不声称覆盖所有多位 CRC 碰撞或所有内存错误。B14 的计时软件向量不代替实机时间精度/物理时序。

本目录不验证 SPI/NSS/READY、控制器超时、实际烧录、真实传感器或 Linux 模块加载。测试数据仅在 tests 与独立 RAM 自检中使用，不进入正式采集输出。
