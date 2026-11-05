/* SPDX-License-Identifier: MIT */
#ifndef BMS_PROTOCOL_H
#define BMS_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

/* 字节表的唯一书面定义：docs/spi-protocol-v3.md。禁止直接发送 C 结构体。 */
#define BMS_PROTOCOL_VERSION 3u
#define BMS_FRAME_SIZE 128u
#define BMS_HEADER_SIZE 20u
#define BMS_MAX_PAYLOAD 106u
#define BMS_MSG_HELLO 0x01u
#define BMS_MSG_SNAPSHOT 0x02u
#define BMS_MSG_STATUS 0x03u
#define BMS_MSG_ERROR 0xffu
#define BMS_RESPONSE_BIT 0x80u

typedef enum {
    BMS_PROTO_OK = 0,
    BMS_PROTO_E_ARGUMENT = -1,
    BMS_PROTO_E_SIZE = -2,
    BMS_PROTO_E_HEADER = -3,
    BMS_PROTO_E_VERSION = -4,
    BMS_PROTO_E_CRC = -5,
    BMS_PROTO_E_PADDING = -6,
    BMS_PROTO_E_MATCH = -7
} bms_protocol_result_t;

/** 线上 ERROR 应答使用正状态码；与本地 API 的负错误码不同。 */
typedef enum {
    BMS_STATUS_OK = 0,
    BMS_STATUS_BAD_LENGTH = 1,
    BMS_STATUS_NEED_HELLO = 2,
    BMS_STATUS_BAD_SESSION = 3,
    BMS_STATUS_UNSUPPORTED = 4,
    BMS_STATUS_BAD_STATUS = 5
} bms_wire_status_t;

/** 内存表示，与线格式/编译器填充无关；payload_len 之后的 payload 不参与编码。 */
typedef struct {
    uint8_t type;
    uint16_t status;
    uint16_t payload_len;
    uint32_t request_seq;
    uint32_t session_id;
    uint8_t payload[BMS_MAX_PAYLOAD];
} bms_frame_t;

/**
 * bms_wire_get_u16 - 按小端从两个独立字节恢复 16 位无符号数。
 * @p: 至少有两个可读字节的非空地址，可以不对齐；调用者先验证帧长度。
 * 返回：p[0] + 256*p[1]，不改变输入；不执行边界检查或动态分配。
 * 作用：避免把字节指针强转为 uint16_t* 导致对齐/端序问题。
 * 基本用法：长度通过检查后，length = bms_wire_get_u16(frame + 6)。
 */
static inline uint16_t bms_wire_get_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

/**
 * bms_wire_get_u32 - 逐字节恢复小端 32 位数。
 * @p: 至少四个可读字节的非空地址，不要求对齐；调用者负责范围有效。
 * 返回：对应 uint32_t 值；无副作用，不能用来检查输入长度。
 * 作用：在 PC 与 Cortex-M 上得到相同编号，不依赖宿主机字节序。
 * 基本用法：seq = bms_wire_get_u32(frame + 8)。
 */
static inline uint32_t bms_wire_get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/**
 * bms_wire_put_u16 - 把一个值拆成两个小端字节。
 * @p: 至少两个可写字节的非空地址，由调用者先核对容量。
 * @value: 任意 uint16_t 数值。
 * 返回：无；只写 p[0..1]，不检查容量、不写额外终止符。
 * 基本用法：bms_wire_put_u16(buffer + 6, payload_length)。
 */
static inline void bms_wire_put_u16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

/**
 * bms_wire_put_u32 - 把一个值拆成四个小端字节。
 * @p: 至少四个可写字节的非空地址，允许未对齐。
 * @value: 任意 uint32_t 值，包含回绕后的零。
 * 返回：无；只写四字节，调用者负责保证缓冲区足够。
 * 基本用法：bms_wire_put_u32(payload + 8, sample_seq)。
 */
static inline void bms_wire_put_u32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

/**
 * bms_protocol_crc16 - 计算 CRC-16/CCITT-FALSE（也称 IBM-3740）。
 * @data: 只读字节；length=0 时可为 NULL，非零时须覆盖 length 字节。
 * @length: 字节数；不包含 CRC 本身或零填充；本函数不保留指针。
 * @out_crc: 非空输出指针；成功写入主机数值，失败保持原值。
 * 返回：OK 或 E_ARGUMENT。算法为 poly=0x1021、init=0xffff，无反射、xorout=0。
 * 限制：调用者保证 data 的实际可读长度，时间复杂度 O(length)，不访问外设。
 * 基本用法：crc16((const uint8_t*)"123456789", 9, &crc) 得 0x29b1。
 */
int bms_protocol_crc16(const uint8_t *data, size_t length, uint16_t *out_crc);

/**
 * bms_protocol_encode - 将内存帧编码成固定 128 字节的线帧。
 * @frame: 非空只读帧；payload_len 最大 106；本函数固定填写版本、magic 和保留位。
 * @wire: 至少有 capacity 字节的非空输出区，成功只写前 128 字节。
 * @capacity: 实际可写容量，必须 >=128；失败时 wire 完全保持原值。
 * 返回：OK、E_ARGUMENT 或 E_SIZE；未知 type/status 允许编码，语义由服务端验证。
 * 限制：不发送 SPI、不更新会话；局部缓冲完成后一次复制，允许输入输出地址重叠。
 * 基本用法：先填 HELLO 的 type/session_id/request_seq，再 encode(&f, tx, sizeof tx)。
 */
int bms_protocol_encode(const bms_frame_t *frame, uint8_t *wire, size_t capacity);

/**
 * bms_protocol_decode - 检查完整物理帧，验证后再发布内存对象。
 * @wire: 非空、至少有 length 字节的只读接收缓冲。
 * @length: 本次实际收到的长度，必须恰为 128；禁止将残缺接收补零后冒充完整帧。
 * @frame: 非空输出对象；任一检查失败时整个对象保持不变。
 * 返回：OK 或负错误码，区分长度、头/保留位、版本、CRC 和非零 padding。
 * 限制：检查顺序见协议文档；不判断请求类型、会话和响应匹配，不调用 HAL。
 * 基本用法：先确认传输完成，再 decode(rx, actual_length, &parsed)。
 */
int bms_protocol_decode(const uint8_t *wire, size_t length, bms_frame_t *frame);

/**
 * bms_protocol_seq_after - 在半范围窗口内比较回绕的 32 位编号。
 * @candidate: 待判断是否较新的编号。
 * @reference: 已知编号；双方有效距离必须小于 2^31。
 * 返回：差值在 1..0x7fffffff 为 1；相同、较旧或相差恰好 2^31 为 0。
 * 限制：不能跨不同 session 比较；响应匹配必须用严格相等，不能用此函数替代。
 * 基本用法：after(0, UINT32_MAX)=1，after(7, 7)=0。
 */
int bms_protocol_seq_after(uint32_t candidate, uint32_t reference);

/**
 * bms_protocol_match_response - 检查已解码应答是否属于当前唯一未完成请求。
 * @request: 非空原始请求内存对象；应为 status=0、payload_len=0。
 * @response: 非空、已经 decode 通过的应答对象；本函数不重新验证线上 CRC。
 * 返回：OK 表示编号/会话/类型/长度及 ERROR 结构匹配，ERROR 本身仍须检查 status。
 *   E_MATCH 表示旧编号或旧会话；E_HEADER 表示消息形状不合法；NULL 为 E_ARGUMENT。
 * 限制：严格比较相等，不用“更新”比较代替匹配；不改变两个对象，不建立会话。
 *   HELLO 成功 16 字节、其他成功 32 字节；核对已定义的 payload 保留位，
 *   ERROR 必须有 4 字节一致的错误信息；测量精度仍由应用另行判断。
 * 基本用法：decode 应答后调用，OK 后再判断 response.status 是否为零。
 */
int bms_protocol_match_response(const bms_frame_t *request, const bms_frame_t *response);

#endif
