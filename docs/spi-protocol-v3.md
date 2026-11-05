# 电池监测接口协议 v3.0：冻结字节表

冻结日期：2026-11-05。实现为同一 MCU 主工程 App/Inc/bms_protocol.h、bms_service.h 和对应 Src；PC 测试编译同一份 C 源码。本协议是本项目自定义接口，不兼容历史 UART 文本或其他未提供的协议。

Day 03 实现协议层与内存请求服务，尚未配置 SPI/READY。Day 04 才接两阶段物理传输；解析器必须收到传输层报告的真实长度，不能给短帧补零后声明已收满。

## 1. 物理帧与通用头

请求和应答各占一次独立 CS 事务，各固定 128 字节。所有多字节整数都为小端，偏移从 0 起，不包含 C 结构体填充。用逐字段 put/get，不直接 memcpy 整个 C 结构体发送。

| 偏移 | 大小 | 字段 | v3.0 规则 |
| --- | --- | --- | --- |
| 0 | 2 | magic | 固定 42 4D（ASCII BM） |
| 2 | 1 | version | 固定 03，其他版本丢弃、不回包 |
| 3 | 1 | type | 01 HELLO、02 GET_SNAPSHOT、03 GET_STATUS；成功应答为 81/82/83；ERROR=FF |
| 4 | 2 | status | 请求和成功应答为 0；ERROR 使用 1..5 |
| 6 | 2 | payload_len=L | 范围 0..106，不含头、CRC、padding |
| 8 | 4 | request_seq | uint32，请求者分配；应答原样回显，包括 ERROR |
| 12 | 4 | session_id | uint32，由主机提出非零 HELLO 会话；ERROR 回显请求值 |
| 16 | 4 | reserved | 固定全零，非零拒绝 |
| 20 | L | payload | 下表定义，不足物理帧的部分不是 payload |
| 20+L | 2 | crc16 | 小端，覆盖字节 [0,20+L)，不含 CRC/padding |
| 22+L | 106-L | padding | 必须全零；CRC 不覆盖它，但接收方必须检查 |

CRC-16/CCITT-FALSE（CRC-16/IBM-3740）：poly=0x1021、init=0xffff、refin=false、refout=false、xorout=0；ASCII 123456789 的 check=0x29b1。[CRC 参数目录](https://reveng.sourceforge.io/crc-catalogue/16.htm#crc.cat.crc-16-ibm-3740)

检查顺序固定：非空指针 → 实际长度 128 → L<=106 → magic/reserved → version → CRC → padding。任一失败不发布解析对象、不回显未验证的编号；服务记录 decode_errors。这里只恢复完整事务，不实现 UART 字节流扫描/找帧头。

## 2. 请求、响应与会话

三个请求的 payload_len 都是 0，status 都是 0。request_seq 可以为 0；单一主机同一时刻只保留一个未完成请求。

1. MCU 上电/服务 init 后 session_id=0；快照/状态请求返回 NEED_HELLO。
2. HELLO 提出任意非零 session，成功应答后 MCU 采纳该值。同一 HELLO 重试幂等；诊断计数不清零。
3. 新的非零 HELLO 替换旧会话。之后旧 session 请求返回 BAD_SESSION；非法 HELLO 不改变有效会话。
4. MCU 重启后重新需要 HELLO。主机每次绑定/重连/重新建会话选择新的非零值，不复用仍可能有旧响应的会话。
5. 主机先 decode，再 match_response，严格核对 request_seq、session_id、type、长度及保留位，之后检查 status 和测量有效位。不能用“较新”替代严格相等。
6. 重复的快照/状态请求重新读取当前完整状态，不缓存上一次应答，因此重复编号可能得到更新样本。没有写命令、历史 ACK 或 exactly-once 承诺。

会话标识只用于隔离旧消息，不提供认证。回放完全相同的合法 HELLO 会重新激活该会话，本版本依赖单一有序主机；不用于抗恶意重放。

## 3. HELLO 应答（type=81，status=0，L=16）

以下和后续表中的偏移相对于 payload 开始。

| 偏移 | 类型 | 含义 |
| --- | --- | --- |
| 0 | u32 | firmware_version=0x00000300，按 major<<16 / minor<<8 / patch 表示 0.3.0 |
| 4 | u32 | capabilities：bit0 电压；其余位为零。表示支持能力，不表示当前已有有效值 |
| 8 | u16 | physical_frame_bytes=128 |
| 10 | u8 | source：0 无来源，1 ADC1/PA0；当前实现报告 1 |
| 11 | u8 | minor=0，本版固定值，未来改动须同步版本/测试 |
| 12 | u32 | 采样配置 period_ms，当前 100 |

## 4. GET_SNAPSHOT 应答（82，status=0，L=32）

| 偏移 | 类型 | 含义 |
| --- | --- | --- |
| 0 | u8 | source：0/1，同上；不把 PC 测试数据当成真实采集 |
| 1 | u8 | flags：bit0=参考电压名义值/未实测；bit1=过期或无数据；其余位为零 |
| 2 | i16 | sample_result：二进制补码；0 成功、-2 尚未采集、-3 IO、-4 超时/软件注入、-5 越界 |
| 4 | u32 | valid_bits：bit0=本应答电压可用，其余位为零；不能据此声明测量已校准 |
| 8 | u32 | sample_seq：每次实际尝试加 1，包含失败，允许回绕到零 |
| 12 | u32 | sample_age_ms：服务取帧时 now_tick-sampled_tick；无数据或超半范围为 0xffffffff |
| 16 | u32 | PA0 估计 mV，仅 valid_bits bit0 为 1 才可使用，否则输出 0 |
| 20 | u16 | raw，成功范围 0..4095，无效时输出 0 |
| 22 | u16 | reserved=0，接收方检查 |
| 24 | u32 | reference_mv，当前默认 3300，需配合 flags bit0 解读 |
| 28 | u32 | sampled_tick_ms，采集尝试开始的 HAL tick，不是 UTC |

年龄 >=1000 ms（含边界）清有效位、置过期标志、清响应的 raw/mV；不更改 MCU 原采集对象。尚未采样用 sample_result=-2 判断，不能用 sample_seq=0 判断，因为零也是合法回绕编号。采集失败也清有效位；有效近零电压必须有 valid=1。

过期仅影响本次应答，不伪造采集错误码：原采集成功但过期时 sample_result 仍可为 0，同时 valid=0、flags bit1=1。主机本地缓存还必须另按自己的接收时间过期，不能永远复用一个历史 age。

## 5. GET_STATUS 应答（83，status=0，L=32）

| 偏移 | 类型 | 含义 |
| --- | --- | --- |
| 0 | u32 | rx_total：服务接受的非空/足够输出容量的调用次数，包含坏帧尝试 |
| 4 | u32 | decode_errors：结构/版本/CRC/padding 拒绝计数 |
| 8 | u32 | request_errors：合法帧的请求语义拒绝计数 |
| 12 | u32 | responses_encoded：包括本应答的已编码数量，不是 SPI 发送成功数量 |
| 16 | u32 | measurement.successes |
| 20 | u32 | measurement.errors |
| 24 | u32 | 当前 HAL tick，按 uint32 回绕，不是不会回绕的绝对 uptime |
| 28 | u32 | 当前最新样本序号，含失败尝试 |

查询不清零、不重置会话/采集状态；查询本身的请求与应答自然计入流量计数。因此连续两次状态查询计数不同，不代表发生了后台 SPI 传输。所有计数按模 2^32 回绕。

## 6. ERROR（FF，L=4）及丢弃规则

| header.status | 名称 | 触发条件 |
| --- | --- | --- |
| 1 | BAD_LENGTH | 已验证帧的请求 payload 非空 |
| 2 | NEED_HELLO | 尚无会话就请求快照/状态 |
| 3 | BAD_SESSION | HELLO session=0，或普通请求与当前会话不一致 |
| 4 | UNSUPPORTED | 非 01/02/03 类型，包括将响应类型当请求发送 |
| 5 | BAD_STATUS | 请求 header.status 非零 |

ERROR payload：偏移0=原请求 type(u8)，1=reserved 0，2=同 header.status(u16)。session/seq 均回显本次合法帧；主机匹配通过之后仍须检查错误状态，不能把 API 返回 OK 当作命令成功。

语义检查优先级：BAD_STATUS → BAD_LENGTH → UNSUPPORTED → HELLO 非零 / NEED_HELLO / BAD_SESSION。坏 CRC、短帧、错误版本、头保留位或 padding 非零不生成 ERROR，只返回本地负错误码，由传输层放弃本事务并恢复接收。

本地 BMS_PROTO_E_* 与线上的正状态码是两个命名空间，不能把本地负数直接写 header.status。GET_SNAPSHOT 返回无效样本本身是命令成功，header.status=0，而 sample_result/valid_bits 说明采集状态。

## 7. 回绕和传输层限制

request_seq、sample_seq、tick 和计数都是 uint32。比较较新编号时只有 (candidate-reference) 在 1..0x7fffffff 才为新；相同、较旧和恰好半范围都不是新。跨 session 不比较编号先后。请求编号匹配始终用相等。

样本年龄用无符号差值，要求真实间隔小于 2^31 ms；超出/未来时间戳按未知/过期处理。单个 uint32 时基无法辨别停机多次完整回绕，主机须按有限的本地接收期限失效缓存并重建会话。

Day 04 的 MCU/主机传输各有有界等待：CRC/残帧之后恢复必须在 NSS 释放等安全条件下进行。当前函数只处理内存数据，不实现 NSS/BSY/READY、总线超时或物理恢复，不能将本日测试解释为 SPI 已通。

## 8. 黄金帧与变更规则

HELLO 请求的前 22 字节：

~~~
42 4d 03 01 00 00 00 00 04 03 02 01 44 33 22 11 00 00 00 00 1f df
~~~

request_seq=0x01020304、session=0x11223344、L=0；CRC 数值=0xdf1f，在线字节是 1f df；余下 106 字节全零。

完整十帧见 tests/protocol/golden_v3.json 和 golden_v3.h。独立参考使用 Python struct 的显式小端及 [binascii.crc_hqx](https://docs.python.org/3/library/binascii.html#binascii.crc_hqx)，不调用待测 C；默认检查冻结文件，不自动更新预期。

修改字段、位宽、CRC、长度、保留位或状态时，先修订本文/协议版本，再同步 C 两端和独立黄金数据。不要为了让测试通过而直接让 C 生成预期字节。
