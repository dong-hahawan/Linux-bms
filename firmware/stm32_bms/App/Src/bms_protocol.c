/* SPDX-License-Identifier: MIT */
#include "bms_protocol.h"
#include <string.h>

int bms_protocol_crc16(const uint8_t *data, size_t length, uint16_t *out_crc)
{
    uint16_t crc = UINT16_C(0xffff);
    if (out_crc == NULL || (data == NULL && length != 0u)) {
        return BMS_PROTO_E_ARGUMENT;
    }
    for (size_t i = 0u; i < length; ++i) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (unsigned int bit = 0u; bit < 8u; ++bit) {
            /* 先观察最高位，再左移并按生成多项式取模；转回 uint16_t 截去进位。 */
            crc = (uint16_t)((uint32_t)crc << 1 ^
                            ((crc & UINT16_C(0x8000)) != 0u ? UINT32_C(0x1021) : 0u));
        }
    }
    *out_crc = crc;
    return BMS_PROTO_OK;
}

int bms_protocol_encode(const bms_frame_t *frame, uint8_t *wire, size_t capacity)
{
    uint8_t next[BMS_FRAME_SIZE] = {0};
    uint16_t crc;
    size_t crc_offset;
    if (frame == NULL || wire == NULL) {
        return BMS_PROTO_E_ARGUMENT;
    }
    if (capacity < BMS_FRAME_SIZE || frame->payload_len > BMS_MAX_PAYLOAD) {
        return BMS_PROTO_E_SIZE;
    }
    next[0] = 0x42u;
    next[1] = 0x4du;
    next[2] = BMS_PROTOCOL_VERSION;
    next[3] = frame->type;
    bms_wire_put_u16(next + 4, frame->status);
    bms_wire_put_u16(next + 6, frame->payload_len);
    bms_wire_put_u32(next + 8, frame->request_seq);
    bms_wire_put_u32(next + 12, frame->session_id);
    /* memcpy 只复制逻辑 payload；其余由零初始化保证 reserved/padding 为零。 */
    (void)memcpy(next + BMS_HEADER_SIZE, frame->payload, frame->payload_len);
    crc_offset = BMS_HEADER_SIZE + (size_t)frame->payload_len;
    /* next 和 crc 都有效，长度已验证，本次 CRC 调用不可能参数失败。 */
    (void)bms_protocol_crc16(next, crc_offset, &crc);
    bms_wire_put_u16(next + crc_offset, crc);
    /* 局部帧完整后再发布，失败路径不会让调用者拿到半帧。 */
    (void)memcpy(wire, next, sizeof next);
    return BMS_PROTO_OK;
}

int bms_protocol_decode(const uint8_t *wire, size_t length, bms_frame_t *frame)
{
    bms_frame_t next = {0};
    uint16_t crc;
    size_t crc_offset;
    if (wire == NULL || frame == NULL) {
        return BMS_PROTO_E_ARGUMENT;
    }
    if (length != BMS_FRAME_SIZE) {
        return BMS_PROTO_E_SIZE;
    }
    next.payload_len = bms_wire_get_u16(wire + 6);
    if (next.payload_len > BMS_MAX_PAYLOAD) {
        return BMS_PROTO_E_SIZE;
    }
    if (wire[0] != 0x42u || wire[1] != 0x4du || bms_wire_get_u32(wire + 16) != 0u) {
        return BMS_PROTO_E_HEADER;
    }
    if (wire[2] != BMS_PROTOCOL_VERSION) {
        return BMS_PROTO_E_VERSION;
    }
    crc_offset = BMS_HEADER_SIZE + (size_t)next.payload_len;
    (void)bms_protocol_crc16(wire, crc_offset, &crc);
    if (crc != bms_wire_get_u16(wire + crc_offset)) {
        return BMS_PROTO_E_CRC;
    }
    for (size_t i = crc_offset + 2u; i < BMS_FRAME_SIZE; ++i) {
        if (wire[i] != 0u) {
            return BMS_PROTO_E_PADDING;
        }
    }
    next.type = wire[3];
    next.status = bms_wire_get_u16(wire + 4);
    next.request_seq = bms_wire_get_u32(wire + 8);
    next.session_id = bms_wire_get_u32(wire + 12);
    (void)memcpy(next.payload, wire + BMS_HEADER_SIZE, next.payload_len);
    /* C 结构赋值发布内存表示；它不是把结构体原样发到线上。 */
    *frame = next;
    return BMS_PROTO_OK;
}

int bms_protocol_seq_after(uint32_t candidate, uint32_t reference)
{
    uint32_t distance = candidate - reference;
    return distance != 0u && distance < UINT32_C(0x80000000);
}

int bms_protocol_match_response(const bms_frame_t *request, const bms_frame_t *response)
{
    uint16_t expected_length;
    if (request == NULL || response == NULL) {
        return BMS_PROTO_E_ARGUMENT;
    }
    if (request->request_seq != response->request_seq || request->session_id != response->session_id) {
        return BMS_PROTO_E_MATCH;
    }
    if (request->status != 0u || request->payload_len != 0u) {
        return BMS_PROTO_E_HEADER;
    }
    if (response->type == BMS_MSG_ERROR) {
        return response->payload_len == 4u && response->status >= BMS_STATUS_BAD_LENGTH &&
               response->status <= BMS_STATUS_BAD_STATUS && response->payload[0] == request->type &&
               response->payload[1] == 0u && bms_wire_get_u16(response->payload + 2) == response->status
               ? BMS_PROTO_OK : BMS_PROTO_E_HEADER;
    }
    if (request->type == BMS_MSG_HELLO) {
        expected_length = 16u;
    } else if (request->type == BMS_MSG_SNAPSHOT || request->type == BMS_MSG_STATUS) {
        expected_length = 32u;
    } else {
        return BMS_PROTO_E_HEADER;
    }
    if (response->type != (uint8_t)(request->type | BMS_RESPONSE_BIT) ||
        response->status != 0u || response->payload_len != expected_length) {
        return BMS_PROTO_E_HEADER;
    }
    if (request->type == BMS_MSG_HELLO) {
        /* v3 的能力位仅 bit0，source 为 0/1，minor 固定 0，物理帧长度必须 128。 */
        if (bms_wire_get_u16(response->payload + 8) != BMS_FRAME_SIZE ||
            response->payload[11] != 0u || response->payload[10] > 1u ||
            (bms_wire_get_u32(response->payload + 4) & ~UINT32_C(1)) != 0u) {
            return BMS_PROTO_E_HEADER;
        }
    } else if (request->type == BMS_MSG_SNAPSHOT) {
        /* 保留位不作隐式扩展：未来新增字段/能力须同步协议版本和双方测试。 */
        if (bms_wire_get_u16(response->payload + 22) != 0u || response->payload[0] > 1u ||
            (response->payload[1] & 0xfcu) != 0u ||
            (bms_wire_get_u32(response->payload + 4) & ~UINT32_C(1)) != 0u) {
            return BMS_PROTO_E_HEADER;
        }
    }
    return BMS_PROTO_OK;
}
