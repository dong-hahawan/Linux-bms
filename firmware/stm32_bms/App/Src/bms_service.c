/* SPDX-License-Identifier: MIT */
#include "bms_service.h"

/**
 * fill_snapshot - 把一致的采集副本转换成固定 32 字节 payload。
 * @frame: 非空可写响应对象，payload 已零初始化；只更新 payload 与 payload_len。
 * @measurement: 有效只读采集对象，本次调用期间不能被其他任务/ISR 修改。
 * @now_ms: 当前同源 tick；无采样/年龄超半范围时 age 输出 UINT32_MAX。
 * 返回：无；失败/过期数据清 raw/mV/valid，保留序号和错误，避免旧值伪装成新值。
 * 限制：年龄阈值 1000 ms；不执行 ADC，不修改原采集对象。
 * 基本用法：服务通过 session 检查后填充 GET_SNAPSHOT 应答。
 */
static void fill_snapshot(bms_frame_t *frame, const bms_measurement_t *measurement,
                          uint32_t now_ms)
{
    const bms_sample_t *sample = &measurement->latest;
    uint32_t age = now_ms - sample->sampled_ms;
    uint32_t valid = sample->valid_bits & BMS_VALID_VOLTAGE;
    uint8_t flags = (uint8_t)(sample->flags & BMS_FLAG_NOMINAL_REFERENCE);
    if (sample->result == BMS_MEASURE_E_NOT_READY || age >= UINT32_C(0x80000000)) {
        age = UINT32_MAX;
    }
    if (age >= BMS_STALE_MS) {
        valid = 0u;
        flags |= BMS_SNAPSHOT_FLAG_STALE;
    }
    if (sample->result != BMS_MEASURE_OK) {
        valid = 0u;
    }
    frame->payload_len = 32u;
    frame->payload[0] = (uint8_t)sample->source;
    frame->payload[1] = flags;
    /* 负值转无符号按模 2^16，线上明确规定二进制补码，避免发送枚举的内存布局。 */
    bms_wire_put_u16(frame->payload + 2, (uint16_t)sample->result);
    bms_wire_put_u32(frame->payload + 4, valid);
    bms_wire_put_u32(frame->payload + 8, sample->sample_seq);
    bms_wire_put_u32(frame->payload + 12, age);
    bms_wire_put_u32(frame->payload + 16, valid != 0u ? sample->millivolts : 0u);
    bms_wire_put_u16(frame->payload + 20, valid != 0u ? sample->raw : 0u);
    bms_wire_put_u32(frame->payload + 24, sample->reference_mv);
    bms_wire_put_u32(frame->payload + 28, sample->sampled_ms);
}

int bms_service_init(bms_service_t *service)
{
    bms_service_t next = {0};
    if (service == NULL) {
        return BMS_PROTO_E_ARGUMENT;
    }
    next.initialized = 1u;
    *service = next;
    return BMS_PROTO_OK;
}

int bms_service_handle(bms_service_t *service, const uint8_t *request, size_t request_size,
                       const bms_measurement_t *measurement, uint32_t now_ms,
                       uint8_t *response, size_t response_capacity)
{
    bms_frame_t in;
    bms_frame_t out = {0};
    uint16_t status = BMS_STATUS_OK;
    int result;
    if (service == NULL || request == NULL || measurement == NULL || response == NULL ||
        service->initialized != 1u || measurement->initialized != 1u) {
        return BMS_PROTO_E_ARGUMENT;
    }
    if (response_capacity < BMS_FRAME_SIZE) {
        return BMS_PROTO_E_SIZE;
    }
    ++service->rx_total;
    result = bms_protocol_decode(request, request_size, &in);
    if (result != BMS_PROTO_OK) {
        ++service->decode_errors;
        return result;
    }
    out.type = (uint8_t)(in.type | BMS_RESPONSE_BIT);
    out.request_seq = in.request_seq;
    out.session_id = in.session_id; /* 包括 ERROR，也回显此次已验证请求的 session。 */
    if (in.status != 0u) {
        status = BMS_STATUS_BAD_STATUS;
    } else if (in.payload_len != 0u) {
        status = BMS_STATUS_BAD_LENGTH;
    } else if (in.type != BMS_MSG_HELLO && in.type != BMS_MSG_SNAPSHOT && in.type != BMS_MSG_STATUS) {
        status = BMS_STATUS_UNSUPPORTED;
    } else if (in.type == BMS_MSG_HELLO) {
        if (in.session_id == 0u) {
            status = BMS_STATUS_BAD_SESSION;
        }
    } else if (service->session_id == 0u) {
        status = BMS_STATUS_NEED_HELLO;
    } else if (in.session_id != service->session_id) {
        status = BMS_STATUS_BAD_SESSION;
    }
    if (status != BMS_STATUS_OK) {
        out.type = BMS_MSG_ERROR;
        out.status = status;
        out.payload_len = 4u;
        out.payload[0] = in.type;
        bms_wire_put_u16(out.payload + 2, status);
        ++service->request_errors;
    } else if (in.type == BMS_MSG_HELLO) {
        out.payload_len = 16u;
        bms_wire_put_u32(out.payload, BMS_FIRMWARE_VERSION);
        bms_wire_put_u32(out.payload + 4, BMS_VALID_VOLTAGE);
        bms_wire_put_u16(out.payload + 8, BMS_FRAME_SIZE);
        out.payload[10] = BMS_SOURCE_ADC1_PA0;
        bms_wire_put_u32(out.payload + 12, measurement->config.period_ms);
    } else if (in.type == BMS_MSG_SNAPSHOT) {
        fill_snapshot(&out, measurement, now_ms);
    } else {
        out.payload_len = 32u;
        bms_wire_put_u32(out.payload, service->rx_total);
        bms_wire_put_u32(out.payload + 4, service->decode_errors);
        bms_wire_put_u32(out.payload + 8, service->request_errors);
        bms_wire_put_u32(out.payload + 12, service->responses_encoded + 1u);
        bms_wire_put_u32(out.payload + 16, measurement->successes);
        bms_wire_put_u32(out.payload + 20, measurement->errors);
        bms_wire_put_u32(out.payload + 24, now_ms);
        bms_wire_put_u32(out.payload + 28, measurement->latest.sample_seq);
    }
    result = bms_protocol_encode(&out, response, response_capacity);
    if (result == BMS_PROTO_OK) {
        ++service->responses_encoded;
        if (in.type == BMS_MSG_HELLO && status == BMS_STATUS_OK) {
            service->session_id = in.session_id;
        }
    }
    return result;
}

int bms_service_selftest(void)
{
    static const uint8_t check[] = "123456789";
    uint16_t crc = 0u;
    bms_service_t service;
    bms_measurement_t measurement = {0};
    bms_frame_t hello = {0};
    bms_frame_t reply;
    uint8_t tx[BMS_FRAME_SIZE];
    uint8_t rx[BMS_FRAME_SIZE];
    int result = bms_protocol_crc16(check, sizeof check - 1u, &crc);
    if (result != BMS_PROTO_OK || crc != UINT16_C(0x29b1)) {
        return BMS_PROTO_E_CRC;
    }
    (void)bms_service_init(&service);
    measurement.initialized = 1u;
    measurement.config.period_ms = 100u;
    measurement.latest.result = BMS_MEASURE_E_NOT_READY;
    hello.type = BMS_MSG_HELLO;
    hello.request_seq = UINT32_C(0x01020304);
    hello.session_id = UINT32_C(0x11223344);
    result = bms_protocol_encode(&hello, tx, sizeof tx);
    if (result != BMS_PROTO_OK) {
        return result;
    }
    result = bms_service_handle(&service, tx, sizeof tx, &measurement, 0u, rx, sizeof rx);
    if (result != BMS_PROTO_OK) {
        return result;
    }
    result = bms_protocol_decode(rx, sizeof rx, &reply);
    if (result != BMS_PROTO_OK) {
        return result;
    }
    if (reply.type != (BMS_MSG_HELLO | BMS_RESPONSE_BIT) || reply.status != 0u ||
        reply.payload_len != 16u || reply.session_id != hello.session_id ||
        reply.request_seq != hello.request_seq || service.session_id != hello.session_id ||
        bms_wire_get_u16(reply.payload + 8) != BMS_FRAME_SIZE) {
        return BMS_PROTO_E_HEADER;
    }
    return BMS_PROTO_OK;
}
