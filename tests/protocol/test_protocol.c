/* SPDX-License-Identifier: MIT */
#include "bms_service.h"
#include "golden_v3.h"
#include <stdio.h>
#include <string.h>

/* 标准库用法说明：memcpy(dst,src,n) 复制不重叠的 n 字节；memset(dst,v,n)
 * 填入哨兵字节；memcmp(a,b,n)==0 表示 n 字节完全相同，不依赖字符串结尾。
 * fprintf(stderr,...) 把失败条件写到错误流；puts(text) 输出通过摘要并自动换行。 */

/* CHECK 失败报告所在函数/行；返回当前用例失败，不访问硬件。 */
#define CHECK(x) do { if (!(x)) { (void)fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #x); return 1; } } while (0)

/**
 * measurement_fixture - 准备明确标为测试数据的采集对象，供服务序列化测试。
 * @m: 非空可写对象；测试替身，不调用 ADC，不放入固件有效采集路径。
 * 返回：无；填入可独立复算的序号/时间/电压及成功/失败计数。
 * 用法：每个独立服务用例前调用，禁止将本函数结果当作实测证据。
 */
static void measurement_fixture(bms_measurement_t *m)
{
    bms_measurement_t next = {0};
    next.initialized = 1u;
    next.config.period_ms = 100u;
    next.successes = 7u;
    next.errors = 2u;
    next.latest.source = BMS_SOURCE_ADC1_PA0;
    next.latest.flags = BMS_FLAG_NOMINAL_REFERENCE;
    next.latest.valid_bits = BMS_VALID_VOLTAGE;
    next.latest.sample_seq = UINT32_MAX;
    next.latest.sampled_ms = UINT32_MAX - 40u;
    next.latest.raw = 2048u;
    next.latest.millivolts = 1650u;
    next.latest.reference_mv = 3300u;
    *m = next;
}

/** 检查 CRC 已知值与不对齐小端访问。无参数；返回 0 通过、1 失败。
 * 用标准 check 值独立验证算法，不以编码后解码作为唯一依据；由 main 调用。
 */
static int test_crc_and_endian(void)
{
    const uint8_t text[] = "123456789";
    uint16_t crc = 77u;
    uint8_t buffer[7] = {0};
    CHECK(bms_protocol_crc16(text, 9u, &crc) == BMS_PROTO_OK && crc == 0x29b1u);
    CHECK(bms_protocol_crc16(NULL, 0u, &crc) == BMS_PROTO_OK && crc == 0xffffu);
    crc = 77u;
    CHECK(bms_protocol_crc16(NULL, 1u, &crc) == BMS_PROTO_E_ARGUMENT && crc == 77u);
    CHECK(bms_protocol_crc16(text, 9u, NULL) == BMS_PROTO_E_ARGUMENT);
    bms_wire_put_u32(buffer + 1, UINT32_C(0x89abcdef));
    CHECK(buffer[1] == 0xefu && buffer[2] == 0xcdu && buffer[3] == 0xabu && buffer[4] == 0x89u);
    CHECK(bms_wire_get_u32(buffer + 1) == UINT32_C(0x89abcdef));
    bms_wire_put_u16(buffer + 1, UINT16_C(0x1234));
    CHECK(buffer[1] == 0x34u && buffer[2] == 0x12u);
    CHECK(bms_wire_get_u16(buffer + 1) == 0x1234u);
    return 0;
}

/** 检查独立 Python 生成的十帧与 C 双向编解码。无参数；返回 0/1。
 * 额外手工构造 HELLO 和最大 payload，防止只有互相抵消错误的回环测试。
 */
static int test_golden_frames(void)
{
    const uint8_t *vectors[] = {golden_hello_request, golden_hello_response,
        golden_snapshot_request, golden_snapshot_response, golden_snapshot_failure_response,
        golden_status_request, golden_status_response, golden_unknown_request,
        golden_unknown_response, golden_maximum_payload};
    const uint8_t kinds[] = {1u, 0x81u, 2u, 0x82u, 0x82u, 3u, 0x83u, 0x7eu, 0xffu, 0x7fu};
    const uint16_t lengths[] = {0u, 16u, 0u, 32u, 32u, 0u, 32u, 0u, 4u, 106u};
    uint8_t output[BMS_FRAME_SIZE];
    bms_frame_t f = {0};
    for (size_t i = 0u; i < sizeof vectors / sizeof vectors[0]; ++i) {
        CHECK(bms_protocol_decode(vectors[i], BMS_FRAME_SIZE, &f) == BMS_PROTO_OK);
        CHECK(f.type == kinds[i] && f.payload_len == lengths[i]);
        CHECK(f.status == (i == 8u ? 4u : 0u));
        /* memcmp 对照冻结字节；比较长度固定，不依赖 C 字符串的零终止。 */
        CHECK(memcmp(f.payload, vectors[i] + 20, f.payload_len) == 0);
        CHECK(bms_protocol_encode(&f, output, sizeof output) == BMS_PROTO_OK);
        CHECK(memcmp(output, vectors[i], sizeof output) == 0);
    }
    f = (bms_frame_t){0};
    f.type = 1u; f.request_seq = UINT32_C(0x01020304); f.session_id = UINT32_C(0x11223344);
    CHECK(bms_protocol_encode(&f, output, sizeof output) == BMS_PROTO_OK);
    CHECK(memcmp(output, golden_hello_request, sizeof output) == 0);
    f.type = 0x7fu; f.request_seq = UINT32_C(0x89abcdef); f.session_id = UINT32_C(0x10203040);
    f.payload_len = 106u;
    for (size_t i = 0u; i < 106u; ++i) { f.payload[i] = (uint8_t)i; }
    CHECK(bms_protocol_encode(&f, output, sizeof output) == BMS_PROTO_OK);
    CHECK(memcmp(output, golden_maximum_payload, sizeof output) == 0);
    return 0;
}

/** 检查所有截短点、越长输入和编码容量。无参数；返回 0/1。
 * 哨兵对象验证失败不发布半帧；这里只验证 API 边界，不访问 SPI。
 */
static int test_length_and_arguments(void)
{
    bms_frame_t out, original;
    bms_frame_t f = {0};
    uint8_t wire[BMS_FRAME_SIZE + 1u];
    uint8_t before[sizeof wire];
    /* memset 填固定哨兵字节；仅用于输出保持性检查，不是构造有效帧。 */
    (void)memset(&out, 0xa5, sizeof out);
    (void)memcpy(&original, &out, sizeof out);
    (void)memset(wire, 0xa5, sizeof wire);
    (void)memcpy(before, wire, sizeof wire);
    for (size_t length = 0u; length < 128u; ++length) {
        CHECK(bms_protocol_decode(golden_hello_request, length, &out) == BMS_PROTO_E_SIZE);
        CHECK(memcmp(&out, &original, sizeof out) == 0);
        CHECK(bms_protocol_encode(&f, wire, length) == BMS_PROTO_E_SIZE);
        CHECK(memcmp(wire, before, sizeof wire) == 0);
    }
    CHECK(bms_protocol_decode(wire, sizeof wire, &out) == BMS_PROTO_E_SIZE);
    CHECK(bms_protocol_decode(NULL, 128u, &out) == BMS_PROTO_E_ARGUMENT);
    CHECK(bms_protocol_decode(wire, 128u, NULL) == BMS_PROTO_E_ARGUMENT);
    CHECK(bms_protocol_encode(NULL, wire, sizeof wire) == BMS_PROTO_E_ARGUMENT);
    CHECK(bms_protocol_encode(&f, NULL, 128u) == BMS_PROTO_E_ARGUMENT);
    f.payload_len = 107u;
    CHECK(bms_protocol_encode(&f, wire, sizeof wire) == BMS_PROTO_E_SIZE);
    CHECK(memcmp(wire, before, sizeof wire) == 0);
    f.payload_len = 0u;
    CHECK(bms_protocol_encode(&f, wire, sizeof wire) == BMS_PROTO_OK);
    CHECK(wire[128] == 0xa5u);
    return 0;
}

/** 对两帧全部 1024 位逐一翻转；校验头、CRC、padding 与失败输出保持。
 * 无参数；返回 0/1。不声明覆盖所有多位错误；每次只改变一位。
 */
static int test_single_bit_corruption(void)
{
    const uint8_t *vectors[] = {golden_hello_request, golden_maximum_payload};
    uint8_t wire[BMS_FRAME_SIZE];
    bms_frame_t out, original;
    (void)memset(&out, 0xa5, sizeof out);
    (void)memcpy(&original, &out, sizeof out);
    for (size_t v = 0u; v < 2u; ++v) {
        for (size_t bit = 0u; bit < 1024u; ++bit) {
            (void)memcpy(wire, vectors[v], sizeof wire);
            wire[bit / 8u] ^= (uint8_t)(1u << (bit % 8u));
            CHECK(bms_protocol_decode(wire, sizeof wire, &out) != BMS_PROTO_OK);
            CHECK(memcmp(&out, &original, sizeof out) == 0);
        }
    }
    return 0;
}

/** 检查明确错误类别。无参数；返回 0/1；固定检查次序按文档冻结。 */
static int test_error_categories(void)
{
    uint8_t wire[128];
    bms_frame_t out;
    (void)memcpy(wire, golden_hello_request, sizeof wire);
    wire[0] = 0u;
    CHECK(bms_protocol_decode(wire, sizeof wire, &out) == BMS_PROTO_E_HEADER);
    (void)memcpy(wire, golden_hello_request, sizeof wire); wire[16] = 1u;
    CHECK(bms_protocol_decode(wire, sizeof wire, &out) == BMS_PROTO_E_HEADER);
    (void)memcpy(wire, golden_hello_request, sizeof wire); wire[2] = 2u;
    CHECK(bms_protocol_decode(wire, sizeof wire, &out) == BMS_PROTO_E_VERSION);
    (void)memcpy(wire, golden_hello_request, sizeof wire); wire[6] = 107u;
    CHECK(bms_protocol_decode(wire, sizeof wire, &out) == BMS_PROTO_E_SIZE);
    (void)memcpy(wire, golden_hello_request, sizeof wire); wire[20] ^= 1u;
    CHECK(bms_protocol_decode(wire, sizeof wire, &out) == BMS_PROTO_E_CRC);
    (void)memcpy(wire, golden_hello_request, sizeof wire); wire[127] = 1u;
    CHECK(bms_protocol_decode(wire, sizeof wire, &out) == BMS_PROTO_E_PADDING);
    return 0;
}

/** 对三个真实服务响应进行独立黄金比较。无参数；返回 0/1。
 * 验证序列、payload 字段及状态查询不清零已有计数。
 */
static int test_service_golden(void)
{
    bms_service_t s;
    bms_measurement_t m;
    bms_measurement_t before;
    uint8_t wire[128];
    measurement_fixture(&m); before = m;
    CHECK(bms_service_init(&s) == BMS_PROTO_OK);
    CHECK(bms_service_handle(&s, golden_hello_request, 128u, &m, 0u, wire, sizeof wire) == BMS_PROTO_OK);
    CHECK(memcmp(wire, golden_hello_response, sizeof wire) == 0);
    CHECK(bms_service_handle(&s, golden_snapshot_request, 128u, &m, UINT32_MAX - 15u, wire, sizeof wire) == BMS_PROTO_OK);
    CHECK(memcmp(wire, golden_snapshot_response, sizeof wire) == 0);
    CHECK(bms_service_handle(&s, golden_status_request, 128u, &m, 21u, wire, sizeof wire) == BMS_PROTO_OK);
    CHECK(memcmp(wire, golden_status_response, sizeof wire) == 0);
    CHECK(s.rx_total == 3u && s.responses_encoded == 3u && s.request_errors == 0u);
    CHECK(memcmp(&m, &before, sizeof m) == 0);
    return 0;
}

/** 检查 HELLO 幂等、新会话替换、复位拒绝和已验证错误应答。
 * 无参数；返回 0/1。用 decode 检查字段，未知类型还对照独立错误黄金帧。
 */
static int test_session_and_errors(void)
{
    bms_service_t s;
    bms_measurement_t m;
    bms_frame_t request = {0}, reply;
    uint8_t rx[128], tx[128];
    measurement_fixture(&m);
    CHECK(bms_service_init(&s) == BMS_PROTO_OK);
    CHECK(bms_service_handle(&s, golden_snapshot_request, 128u, &m, 0u, tx, sizeof tx) == BMS_PROTO_OK);
    CHECK(bms_protocol_decode(tx, sizeof tx, &reply) == BMS_PROTO_OK);
    CHECK(reply.type == 0xffu && reply.status == BMS_STATUS_NEED_HELLO);
    CHECK(s.session_id == 0u);
    for (unsigned int i = 0u; i < 2u; ++i) {
        CHECK(bms_service_handle(&s, golden_hello_request, 128u, &m, 0u, tx, sizeof tx) == BMS_PROTO_OK);
        CHECK(memcmp(tx, golden_hello_response, sizeof tx) == 0);
    }
    request.type = BMS_MSG_HELLO; request.session_id = 99u;
    CHECK(bms_protocol_encode(&request, rx, sizeof rx) == BMS_PROTO_OK);
    CHECK(bms_service_handle(&s, rx, sizeof rx, &m, 0u, tx, sizeof tx) == BMS_PROTO_OK && s.session_id == 99u);
    CHECK(bms_service_handle(&s, golden_snapshot_request, 128u, &m, 0u, tx, sizeof tx) == BMS_PROTO_OK);
    CHECK(bms_protocol_decode(tx, sizeof tx, &reply) == BMS_PROTO_OK && reply.status == BMS_STATUS_BAD_SESSION);
    CHECK(reply.session_id == UINT32_C(0x11223344));
    CHECK(bms_service_handle(&s, golden_unknown_request, 128u, &m, 0u, tx, sizeof tx) == BMS_PROTO_OK);
    CHECK(memcmp(tx, golden_unknown_response, sizeof tx) == 0);
    request.session_id = 0u;
    CHECK(bms_protocol_encode(&request, rx, sizeof rx) == BMS_PROTO_OK);
    CHECK(bms_service_handle(&s, rx, sizeof rx, &m, 0u, tx, sizeof tx) == BMS_PROTO_OK);
    CHECK(bms_protocol_decode(tx, sizeof tx, &reply) == BMS_PROTO_OK && reply.status == BMS_STATUS_BAD_SESSION);
    request.session_id = 99u; request.payload_len = 1u;
    CHECK(bms_protocol_encode(&request, rx, sizeof rx) == BMS_PROTO_OK);
    CHECK(bms_service_handle(&s, rx, sizeof rx, &m, 0u, tx, sizeof tx) == BMS_PROTO_OK);
    CHECK(bms_protocol_decode(tx, sizeof tx, &reply) == BMS_PROTO_OK && reply.status == BMS_STATUS_BAD_LENGTH);
    request.payload_len = 0u; request.status = 1u;
    CHECK(bms_protocol_encode(&request, rx, sizeof rx) == BMS_PROTO_OK);
    CHECK(bms_service_handle(&s, rx, sizeof rx, &m, 0u, tx, sizeof tx) == BMS_PROTO_OK);
    CHECK(bms_protocol_decode(tx, sizeof tx, &reply) == BMS_PROTO_OK && reply.status == BMS_STATUS_BAD_STATUS);
    CHECK(s.session_id == 99u);
    CHECK(bms_service_init(&s) == BMS_PROTO_OK && s.session_id == 0u && s.rx_total == 0u);
    return 0;
}

/** 验证陈旧边界、无数据哨兵、采集失败及 tick 回绕。无参数；返回 0/1。
 * m 为可控测试副本，不用延时或实际传感器；原 m 不应被服务修改。
 */
static int test_freshness_and_failure(void)
{
    bms_service_t s;
    bms_measurement_t m;
    bms_frame_t reply, request = {0};
    uint8_t wire[128], rx[128];
    measurement_fixture(&m);
    CHECK(bms_service_init(&s) == BMS_PROTO_OK);
    CHECK(bms_service_handle(&s, golden_hello_request, 128u, &m, 0u, wire, sizeof wire) == BMS_PROTO_OK);
    m.latest.sampled_ms = UINT32_MAX - 40u;
    CHECK(bms_service_handle(&s, golden_snapshot_request, 128u, &m, 958u, wire, sizeof wire) == BMS_PROTO_OK);
    CHECK(bms_protocol_decode(wire, sizeof wire, &reply) == BMS_PROTO_OK);
    CHECK(bms_wire_get_u32(reply.payload + 12) == 999u && bms_wire_get_u32(reply.payload + 4) == 1u);
    CHECK(bms_service_handle(&s, golden_snapshot_request, 128u, &m, 959u, wire, sizeof wire) == BMS_PROTO_OK);
    CHECK(bms_protocol_decode(wire, sizeof wire, &reply) == BMS_PROTO_OK);
    CHECK(bms_wire_get_u32(reply.payload + 12) == 1000u && bms_wire_get_u32(reply.payload + 4) == 0u);
    CHECK((reply.payload[1] & 2u) != 0u && bms_wire_get_u32(reply.payload + 16) == 0u);
    CHECK(bms_wire_get_u16(reply.payload + 20) == 0u && m.latest.valid_bits == 1u);
    m.latest.result = BMS_MEASURE_E_NOT_READY;
    CHECK(bms_service_handle(&s, golden_snapshot_request, 128u, &m, 0u, wire, sizeof wire) == BMS_PROTO_OK);
    CHECK(bms_protocol_decode(wire, sizeof wire, &reply) == BMS_PROTO_OK);
    CHECK(bms_wire_get_u32(reply.payload + 12) == UINT32_MAX && bms_wire_get_u32(reply.payload + 4) == 0u);
    m.latest.sample_seq = 0u; m.latest.sampled_ms = 0u; m.latest.result = BMS_MEASURE_E_TIMEOUT;
    request.type = BMS_MSG_SNAPSHOT; request.session_id = UINT32_C(0x11223344);
    CHECK(bms_protocol_encode(&request, rx, sizeof rx) == BMS_PROTO_OK);
    CHECK(bms_service_handle(&s, rx, sizeof rx, &m, 0u, wire, sizeof wire) == BMS_PROTO_OK);
    CHECK(memcmp(wire, golden_snapshot_failure_response, sizeof wire) == 0);
    m.latest.result = BMS_MEASURE_OK;
    CHECK(bms_service_handle(&s, rx, sizeof rx, &m, UINT32_C(0x80000000), wire, sizeof wire) == BMS_PROTO_OK);
    CHECK(bms_protocol_decode(wire, sizeof wire, &reply) == BMS_PROTO_OK);
    CHECK(bms_wire_get_u32(reply.payload + 12) == UINT32_MAX);
    return 0;
}

/** 验证服务本地拒绝不回包、计数回绕及收发缓冲别名。无参数；返回 0/1。 */
static int test_service_boundaries(void)
{
    bms_service_t s, before;
    bms_measurement_t m;
    bms_frame_t reply;
    uint8_t wire[128], saved[128];
    measurement_fixture(&m);
    CHECK(bms_service_init(NULL) == BMS_PROTO_E_ARGUMENT);
    CHECK(bms_service_init(&s) == BMS_PROTO_OK); before = s;
    (void)memset(wire, 0xa5, sizeof wire); (void)memcpy(saved, wire, sizeof wire);
    CHECK(bms_service_handle(&s, golden_hello_request, 128u, &m, 0u, wire, 127u) == BMS_PROTO_E_SIZE);
    CHECK(memcmp(&s, &before, sizeof s) == 0 && memcmp(wire, saved, sizeof wire) == 0);
    CHECK(bms_service_handle(NULL, golden_hello_request, 128u, &m, 0u, wire, 128u) == BMS_PROTO_E_ARGUMENT);
    CHECK(bms_service_handle(&s, NULL, 128u, &m, 0u, wire, 128u) == BMS_PROTO_E_ARGUMENT);
    CHECK(bms_service_handle(&s, golden_hello_request, 128u, NULL, 0u, wire, 128u) == BMS_PROTO_E_ARGUMENT);
    CHECK(bms_service_handle(&s, golden_hello_request, 128u, &m, 0u, NULL, 128u) == BMS_PROTO_E_ARGUMENT);
    CHECK(bms_service_handle(&s, golden_hello_request, 127u, &m, 0u, wire, 128u) == BMS_PROTO_E_SIZE);
    CHECK(s.decode_errors == 1u && s.rx_total == 1u && s.responses_encoded == 0u);
    CHECK(memcmp(wire, saved, sizeof wire) == 0 && s.session_id == 0u);
    (void)memcpy(wire, golden_hello_request, sizeof wire); wire[20] ^= 1u;
    CHECK(bms_service_handle(&s, wire, 128u, &m, 0u, saved, 128u) == BMS_PROTO_E_CRC);
    CHECK(s.session_id == 0u && s.decode_errors == 2u);
    (void)memcpy(wire, golden_hello_request, sizeof wire);
    CHECK(bms_service_handle(&s, wire, sizeof wire, &m, 0u, wire, sizeof wire) == BMS_PROTO_OK);
    CHECK(memcmp(wire, golden_hello_response, sizeof wire) == 0);
    s.rx_total = UINT32_MAX; s.responses_encoded = UINT32_MAX;
    CHECK(bms_service_handle(&s, golden_status_request, 128u, &m, 0u, wire, 128u) == BMS_PROTO_OK);
    CHECK(bms_protocol_decode(wire, sizeof wire, &reply) == BMS_PROTO_OK);
    CHECK(s.rx_total == 0u && s.responses_encoded == 0u);
    CHECK(bms_wire_get_u32(reply.payload) == 0u && bms_wire_get_u32(reply.payload + 12) == 0u);
    return 0;
}

/** 验证主机严格匹配与半范围序号规则。无参数；返回 0/1。
 * 匹配不等于远端测量有效，ERROR 匹配后仍需检查状态。
 */
static int test_match_and_wrap(void)
{
    bms_frame_t request, response;
    CHECK(bms_protocol_decode(golden_hello_request, 128u, &request) == BMS_PROTO_OK);
    CHECK(bms_protocol_decode(golden_hello_response, 128u, &response) == BMS_PROTO_OK);
    CHECK(bms_protocol_match_response(&request, &response) == BMS_PROTO_OK);
    ++response.request_seq;
    CHECK(bms_protocol_match_response(&request, &response) == BMS_PROTO_E_MATCH);
    response.request_seq = request.request_seq; ++response.session_id;
    CHECK(bms_protocol_match_response(&request, &response) == BMS_PROTO_E_MATCH);
    response.session_id = request.session_id; response.type = 0x82u;
    CHECK(bms_protocol_match_response(&request, &response) == BMS_PROTO_E_HEADER);
    response.type = 0x81u; response.payload_len = 15u;
    CHECK(bms_protocol_match_response(&request, &response) == BMS_PROTO_E_HEADER);
    response.payload_len = 16u; response.payload[11] = 1u;
    CHECK(bms_protocol_match_response(&request, &response) == BMS_PROTO_E_HEADER);
    CHECK(bms_protocol_decode(golden_snapshot_request, 128u, &request) == BMS_PROTO_OK);
    CHECK(bms_protocol_decode(golden_snapshot_response, 128u, &response) == BMS_PROTO_OK);
    CHECK(bms_protocol_match_response(&request, &response) == BMS_PROTO_OK);
    response.payload[22] = 1u;
    CHECK(bms_protocol_match_response(&request, &response) == BMS_PROTO_E_HEADER);
    response.payload[22] = 0u; response.payload[1] = 4u;
    CHECK(bms_protocol_match_response(&request, &response) == BMS_PROTO_E_HEADER);
    CHECK(bms_protocol_match_response(NULL, &response) == BMS_PROTO_E_ARGUMENT);
    CHECK(bms_protocol_match_response(&request, NULL) == BMS_PROTO_E_ARGUMENT);
    CHECK(bms_protocol_decode(golden_unknown_request, 128u, &request) == BMS_PROTO_OK);
    CHECK(bms_protocol_decode(golden_unknown_response, 128u, &response) == BMS_PROTO_OK);
    CHECK(bms_protocol_match_response(&request, &response) == BMS_PROTO_OK && response.status == 4u);
    response.payload[1] = 1u;
    CHECK(bms_protocol_match_response(&request, &response) == BMS_PROTO_E_HEADER);
    CHECK(bms_protocol_seq_after(0u, UINT32_MAX) == 1);
    CHECK(bms_protocol_seq_after(UINT32_MAX, 0u) == 0);
    CHECK(bms_protocol_seq_after(7u, 7u) == 0);
    CHECK(bms_protocol_seq_after(UINT32_C(0x7fffffff), 0u) == 1);
    CHECK(bms_protocol_seq_after(UINT32_C(0x80000000), 0u) == 0);
    CHECK(bms_protocol_seq_after(0u, UINT32_C(0x80000000)) == 0);
    return 0;
}

/** PC 协议测试入口。无参数；10 组及启动自检全通过返回 0，任一失败返回 1。
 * 用法：tools/build.py --host；此文件不进入 Keil，不生成实机通过结论。
 */
int main(void)
{
    if (test_crc_and_endian() || test_golden_frames() || test_length_and_arguments() ||
        test_single_bit_corruption() || test_error_categories() || test_service_golden() ||
        test_session_and_errors() || test_freshness_and_failure() || test_service_boundaries() ||
        test_match_and_wrap() || bms_service_selftest() != BMS_PROTO_OK) {
        return 1;
    }
    (void)puts("Protocol v3: all 10 groups passed (10 golden frames, 2048 bit flips).");
    return 0;
}
