/* SPDX-License-Identifier: MIT */
#include "bms_measurement.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

bms_measure_result_t bms_measurement_init(bms_measurement_t *measurement,
                                        const bms_measure_config_t *config,
                                        uint32_t now_ms)
{
    bms_measurement_t next = {0};
    if (measurement == NULL || config == NULL || config->read == NULL ||
        config->period_ms == 0u || config->period_ms > UINT32_C(0x7fffffff) ||
        config->timeout_ms == 0u || config->timeout_ms > BMS_MEASUREMENT_MAX_TIMEOUT_MS ||
        config->reference_mv == 0u || config->reference_mv > 3600u ||
        config->reference_measured > 1u) {
        return BMS_MEASURE_E_ARGUMENT;
    }
    next.config = *config;
    next.last_attempt_ms = now_ms - config->period_ms;
    next.latest.source = BMS_SOURCE_ADC1_PA0;
    next.latest.reference_mv = config->reference_mv;
    next.latest.flags = config->reference_measured ? 0u : BMS_FLAG_NOMINAL_REFERENCE;
    next.latest.result = BMS_MEASURE_E_NOT_READY;
    next.initialized = 1u;
    *measurement = next;
    return BMS_MEASURE_OK;
}

bms_measure_result_t bms_measurement_tick(bms_measurement_t *measurement,
                                        uint32_t now_ms)
{
    uint16_t raw = 0u;
    bms_measure_result_t result;
    bms_sample_t next = {0};
    if (measurement == NULL) {
        return BMS_MEASURE_E_ARGUMENT;
    }
    if (measurement->initialized != 1u) {
        return BMS_MEASURE_E_NOT_READY;
    }
    if ((uint32_t)(now_ms - measurement->last_attempt_ms) < measurement->config.period_ms) {
        return BMS_MEASURE_SKIPPED;
    }
    measurement->last_attempt_ms = now_ms;
    next.source = BMS_SOURCE_ADC1_PA0;
    next.reference_mv = measurement->config.reference_mv;
    next.flags = measurement->config.reference_measured ? 0u : BMS_FLAG_NOMINAL_REFERENCE;
    next.sample_seq = measurement->latest.sample_seq + 1u;
    next.sampled_ms = now_ms;
    result = measurement->config.read(measurement->config.context,
                                       measurement->config.timeout_ms, &raw);
    if (result == BMS_MEASURE_OK && raw > BMS_ADC_MAX_RAW) {
        result = BMS_MEASURE_E_RANGE;
    } else if (result != BMS_MEASURE_OK && result != BMS_MEASURE_E_TIMEOUT &&
               result != BMS_MEASURE_E_IO && result != BMS_MEASURE_E_RANGE) {
        result = BMS_MEASURE_E_IO;
    }
    next.result = result;
    if (result == BMS_MEASURE_OK) {
        next.raw = raw;
        next.millivolts = ((uint32_t)raw * next.reference_mv + BMS_ADC_MAX_RAW / 2u) /
                          BMS_ADC_MAX_RAW;
        next.valid_bits = BMS_VALID_VOLTAGE;
        ++measurement->successes;
    } else {
        ++measurement->errors;
    }
    measurement->latest = next;
    return result;
}

int bms_measurement_format(const bms_sample_t *sample, char *buffer, size_t capacity)
{
    char line[BMS_MEASUREMENT_LINE_CAPACITY];
    int length;
    if (sample == NULL || buffer == NULL || capacity == 0u) {
        return BMS_MEASURE_E_ARGUMENT;
    }
    /* snprintf 最多写 sizeof(line)-1 个文本字节并补零；返回“本来需要”的长度，
     * 所以下面仍要判断负值和 >=容量。PRIu32 让 uint32_t 在 PC/ARM 上格式匹配。 */
    length = snprintf(line, sizeof line,
                      "\r\nBMS sample src=%s seq=%" PRIu32 " tick_ms=%" PRIu32
                      " raw=%u mv=%" PRIu32 " valid=%" PRIu32 " rc=%d ref_mv=%" PRIu32
                      " ref=%s\r\n",
                      sample->source == BMS_SOURCE_ADC1_PA0 ? "adc1_pa0" : "none",
                      sample->sample_seq, sample->sampled_ms, (unsigned int)sample->raw,
                      sample->millivolts, sample->valid_bits, (int)sample->result,
                      sample->reference_mv,
                      sample->flags & BMS_FLAG_NOMINAL_REFERENCE ? "nominal" : "measured");
    if (length < 0 || (size_t)length >= sizeof line || (size_t)length >= capacity) {
        buffer[0] = '\0';
        return BMS_MEASURE_E_BUFFER;
    }
    /* memcpy 复制已验证长度及结尾零字节；这里两个数组独立，不存在重叠。 */
    (void)memcpy(buffer, line, (size_t)length + 1u);
    return length;
}
