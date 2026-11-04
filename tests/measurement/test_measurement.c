/* SPDX-License-Identifier: MIT */
#include "bms_measurement.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { (void)fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #x); return 1; } } while (0)

typedef struct {
    uint16_t raw;
    bms_measure_result_t result;
    uint32_t calls;
    uint32_t timeout;
} fake_adc_t;

/** 假采集端口：context 为 fake_adc_t；记录 timeout 并写 raw；返回所设结果。
 * 仅供单线程 PC 测试，不模拟 ADC 电气；用作 config.read。
 */
static bms_measure_result_t fake_read(void *context, uint32_t timeout_ms, uint16_t *raw)
{
    fake_adc_t *fake = (fake_adc_t *)context;
    ++fake->calls;
    fake->timeout = timeout_ms;
    *raw = fake->raw;
    return fake->result;
}

/** 检查调度与全部 4096 个 ADC 码。无参数；返回 0 通过、1 失败。
 * 使用独立双精度参考公式，不验证硬件精度；由 main 调用。
 */
static int test_conversion_and_schedule(void)
{
    fake_adc_t fake = {0};
    bms_measurement_t m = {0};
    const bms_measure_config_t config = {fake_read, &fake, 100u, 5u, 3300u, 0u};
    CHECK(bms_measurement_init(&m, &config, 0u) == BMS_MEASURE_OK);
    CHECK(fake.calls == 0u && m.latest.valid_bits == 0u);
    for (uint32_t value = 0u; value <= BMS_ADC_MAX_RAW; ++value) {
        fake.raw = (uint16_t)value;
        CHECK(bms_measurement_tick(&m, value * 100u) == BMS_MEASURE_OK);
        CHECK(m.latest.raw == value);
        CHECK(m.latest.millivolts == (uint32_t)((double)value * 3300.0 / 4095.0 + 0.5));
        CHECK(m.latest.valid_bits == BMS_VALID_VOLTAGE);
        CHECK(m.latest.flags == BMS_FLAG_NOMINAL_REFERENCE);
        CHECK(m.latest.sample_seq == value + 1u);
        CHECK(m.latest.sampled_ms == value * 100u);
        CHECK(m.latest.source == BMS_SOURCE_ADC1_PA0 && fake.timeout == 5u);
        CHECK(bms_measurement_tick(&m, value * 100u + 99u) == BMS_MEASURE_SKIPPED);
    }
    CHECK(fake.calls == 4096u && m.successes == 4096u && m.errors == 0u);
    CHECK(bms_measurement_tick(&m, 900000u) == BMS_MEASURE_OK);
    CHECK(fake.calls == 4097u);
    CHECK(bms_measurement_tick(&m, 900000u) == BMS_MEASURE_SKIPPED);
    return 0;
}

/** 检查错误清有效位、周期限速及恢复。无参数；返回 0/1。
 * 假数据仅在测试端口内生成；由 main 调用，不代表实机错误注入。
 */
static int test_failure_recovery(void)
{
    fake_adc_t fake = {2048u, BMS_MEASURE_OK, 0u, 0u};
    bms_measurement_t m = {0};
    const bms_measure_config_t config = {fake_read, &fake, 100u, 5u, 3290u, 1u};
    CHECK(bms_measurement_init(&m, &config, 0u) == BMS_MEASURE_OK);
    CHECK(bms_measurement_tick(&m, 0u) == BMS_MEASURE_OK);
    CHECK(m.latest.flags == 0u);
    fake.result = BMS_MEASURE_E_TIMEOUT;
    CHECK(bms_measurement_tick(&m, 100u) == BMS_MEASURE_E_TIMEOUT);
    CHECK(m.latest.valid_bits == 0u && m.latest.raw == 0u && m.latest.millivolts == 0u);
    CHECK(m.latest.sample_seq == 2u && m.latest.sampled_ms == 100u);
    CHECK(m.errors == 1u && m.successes == 1u);
    CHECK(bms_measurement_tick(&m, 199u) == BMS_MEASURE_SKIPPED);
    CHECK(fake.calls == 2u);
    fake.result = BMS_MEASURE_E_IO;
    CHECK(bms_measurement_tick(&m, 200u) == BMS_MEASURE_E_IO);
    fake.result = BMS_MEASURE_OK;
    fake.raw = UINT16_MAX;
    CHECK(bms_measurement_tick(&m, 300u) == BMS_MEASURE_E_RANGE);
    CHECK(m.latest.valid_bits == 0u);
    fake.result = BMS_MEASURE_SKIPPED; /* 非法端口返回必须映射为错误。 */
    CHECK(bms_measurement_tick(&m, 400u) == BMS_MEASURE_E_IO);
    fake.result = BMS_MEASURE_OK;
    fake.raw = 0u;
    CHECK(bms_measurement_tick(&m, 500u) == BMS_MEASURE_OK);
    CHECK(m.latest.raw == 0u && m.latest.valid_bits == BMS_VALID_VOLTAGE);
    CHECK(m.latest.sample_seq == 6u && m.errors == 4u && m.successes == 2u);
    return 0;
}

/** 检查参数错误不改变既有对象。无参数；返回 0/1。
 * 单线程 PC 接口契约验证；由 main 调用。
 */
static int test_arguments(void)
{
    fake_adc_t fake = {0};
    bms_measurement_t m = {0};
    bms_measure_config_t c = {fake_read, &fake, 1u, 1u, 3600u, 0u};
    bms_measurement_t before;
    CHECK(bms_measurement_tick(NULL, 0u) == BMS_MEASURE_E_ARGUMENT);
    CHECK(bms_measurement_tick(&m, 0u) == BMS_MEASURE_E_NOT_READY);
    CHECK(bms_measurement_init(NULL, &c, 0u) == BMS_MEASURE_E_ARGUMENT);
    CHECK(bms_measurement_init(&m, NULL, 0u) == BMS_MEASURE_E_ARGUMENT);
    CHECK(bms_measurement_init(&m, &c, 0u) == BMS_MEASURE_OK);
    before = m;
    for (unsigned int test = 0u; test < 8u; ++test) {
        bms_measure_config_t bad = c;
        switch (test) {
        case 0: bad.read = NULL; break;
        case 1: bad.period_ms = 0u; break;
        case 2: bad.period_ms = UINT32_C(0x80000000); break;
        case 3: bad.timeout_ms = 0u; break;
        case 4: bad.timeout_ms = 11u; break;
        case 5: bad.reference_mv = 0u; break;
        case 6: bad.reference_mv = 3601u; break;
        default: bad.reference_measured = 2u; break;
        }
        CHECK(bms_measurement_init(&m, &bad, 10u) == BMS_MEASURE_E_ARGUMENT);
        CHECK(memcmp(&m, &before, sizeof m) == 0);
    }
    return 0;
}

/** 检查时基、样本序号与计数回绕。无参数；返回 0/1。
 * 只模拟合法的一次回绕，不能验证任意时间停机；由 main 调用。
 */
static int test_wrap(void)
{
    fake_adc_t fake = {0};
    bms_measurement_t m = {0};
    const bms_measure_config_t config = {fake_read, &fake, 100u, 5u, 3300u, 0u};
    CHECK(bms_measurement_init(&m, &config, UINT32_MAX - 40u) == BMS_MEASURE_OK);
    m.latest.sample_seq = UINT32_MAX;
    m.successes = UINT32_MAX;
    CHECK(bms_measurement_tick(&m, UINT32_MAX - 40u) == BMS_MEASURE_OK);
    CHECK(m.latest.sample_seq == 0u && m.successes == 0u);
    CHECK(bms_measurement_tick(&m, 58u) == BMS_MEASURE_SKIPPED);
    CHECK(bms_measurement_tick(&m, 59u) == BMS_MEASURE_OK);
    CHECK(m.latest.sampled_ms == 59u && m.latest.sample_seq == 1u);
    return 0;
}

/** 检查文本黄金样例、终止符与容量边界。无参数；返回 0/1。
 * UART 只检查文本，不实际发送；由 main 调用。
 */
static int test_format(void)
{
    const bms_sample_t sample = {BMS_SOURCE_ADC1_PA0, 1u, 1u, 1u, 0u, 3300u, 1650u, 2048u, BMS_MEASURE_OK};
    const char *expected = "\r\nBMS sample src=adc1_pa0 seq=1 tick_ms=0 raw=2048 mv=1650 valid=1 rc=0 ref_mv=3300 ref=nominal\r\n";
    char line[BMS_MEASUREMENT_LINE_CAPACITY];
    int n = bms_measurement_format(&sample, line, sizeof line);
    CHECK(n == (int)strlen(expected) && strcmp(line, expected) == 0);
    CHECK(bms_measurement_format(&sample, line, (size_t)n) == BMS_MEASURE_E_BUFFER);
    CHECK(line[0] == '\0');
    CHECK(bms_measurement_format(&sample, line, (size_t)n + 1u) == n);
    CHECK(bms_measurement_format(NULL, line, sizeof line) == BMS_MEASURE_E_ARGUMENT);
    CHECK(bms_measurement_format(&sample, NULL, sizeof line) == BMS_MEASURE_E_ARGUMENT);
    CHECK(bms_measurement_format(&sample, line, 0u) == BMS_MEASURE_E_ARGUMENT);
    {
        bms_sample_t edge = {BMS_SOURCE_ADC1_PA0, UINT32_MAX, 0u, UINT32_MAX, UINT32_MAX,
                             UINT32_MAX, UINT32_MAX, UINT16_MAX, BMS_MEASURE_E_TIMEOUT};
        n = bms_measurement_format(&edge, line, sizeof line);
        CHECK(n > 0 && (size_t)n < sizeof line && line[n] == '\0');
        CHECK(strstr(line, "ref=measured") != NULL);
    }
    return 0;
}

/** 软件测试入口：无参数，全部通过返回 0，否则返回 1；不访问真实 HAL/硬件。
 * 用法：由 tools/build.py --host 编译并运行。
 */
int main(void)
{
    if (test_conversion_and_schedule() || test_failure_recovery() ||
        test_arguments() || test_wrap() || test_format()) {
        return 1;
    }
    (void)puts("Measurement: all 5 test groups passed (4096 ADC codes checked).");
    return 0;
}
