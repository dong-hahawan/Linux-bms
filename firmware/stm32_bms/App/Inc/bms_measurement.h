/* SPDX-License-Identifier: MIT */
#ifndef BMS_MEASUREMENT_H
#define BMS_MEASUREMENT_H

#include <stddef.h>
#include <stdint.h>

#define BMS_ADC_MAX_RAW 4095u
#define BMS_MEASUREMENT_MAX_TIMEOUT_MS 10u
#define BMS_MEASUREMENT_LINE_CAPACITY 192u
#define BMS_VALID_VOLTAGE UINT32_C(1)
#define BMS_FLAG_NOMINAL_REFERENCE UINT32_C(1)

typedef enum {
    BMS_MEASURE_OK = 0,
    BMS_MEASURE_SKIPPED = 1,
    BMS_MEASURE_E_ARGUMENT = -1,
    BMS_MEASURE_E_NOT_READY = -2,
    BMS_MEASURE_E_IO = -3,
    BMS_MEASURE_E_TIMEOUT = -4,
    BMS_MEASURE_E_RANGE = -5,
    BMS_MEASURE_E_BUFFER = -6
} bms_measure_result_t;

typedef enum {
    BMS_SOURCE_NONE = 0,
    BMS_SOURCE_ADC1_PA0 = 1
} bms_sample_source_t;

/** 最新一次采集尝试。失败时 raw/millivolts/valid_bits 均为零，不能当作有效零电压。
 * sample_seq 每次实际尝试加一（含失败），按 uint32_t 回绕；未尝试时为零。
 * sampled_ms 是尝试开始时的 HAL tick，不是转换完成时刻或 UTC。
 * flags 的 NOMINAL_REFERENCE 表示参考电压未校准；valid_bits 不保证测量精度。
 * 这里只测 PA0 对地电压，不作分压倍率换算，不是 Day 03 的线协议结构。
 */
typedef struct {
    bms_sample_source_t source;
    uint32_t valid_bits;
    uint32_t flags;
    uint32_t sample_seq;
    uint32_t sampled_ms;
    uint32_t reference_mv;
    uint32_t millivolts;
    uint16_t raw;
    bms_measure_result_t result;
} bms_sample_t;

/**
 * bms_adc_read_fn - 在有限时间内读取单个 12 位 ADC 值。
 * @context: 端口上下文；由端口决定是否允许 NULL，存活期覆盖所有 tick 调用。
 * @timeout_ms: 转换等待上限，范围 1..10 ms；端口不可使用 HAL_MAX_DELAY。
 * @raw: 成功时写入 0..4095；失败时应用层忽略此输出。
 * 返回：OK、E_TIMEOUT 或 E_IO；超范围原始值也会被应用层拒绝。
 * 限制：主循环单线程，HAL 时基需正常运行；不重入、不保留 raw 指针。
 * 基本用法：config.read = bms_adc_read，将 HAL 状态映射到这些返回值。
 */
typedef bms_measure_result_t (*bms_adc_read_fn)(void *context,
                                              uint32_t timeout_ms,
                                              uint16_t *raw);

typedef struct {
    bms_adc_read_fn read;
    void *context;
    uint32_t period_ms;
    uint32_t timeout_ms;
    uint32_t reference_mv;
    uint8_t reference_measured;
} bms_measure_config_t;

/** 对象由主循环独占，外部只读 latest；所有计数自然按 2^32 回绕。 */
typedef struct {
    bms_measure_config_t config;
    bms_sample_t latest;
    uint32_t last_attempt_ms;
    uint32_t successes;
    uint32_t errors;
    uint8_t initialized;
} bms_measurement_t;

/**
 * bms_measurement_init - 初始化采样状态，不调用硬件。
 * @measurement: 有效可写对象，建议先全零初始化；无效配置不改变对象。
 * @config: read 非 NULL；period_ms 为 1..0x7fffffff；timeout_ms 为 1..10；
 *   reference_mv 为 1..3600，须填写板上实际 VREF+/VDDA；reference_measured 为 0 或 1。
 * @now_ms: 当前单调毫秒计数，允许 uint32_t 回绕。
 * 返回：OK 或 E_ARGUMENT。
 * 限制：参考电压实测标记由调用者填写，不执行 ADC 校准；首次 tick 立即尝试采集。
 * 基本用法：配置 {bms_adc_read, &port, 100u, 5u, 3300u, 0u} 后初始化。
 */
bms_measure_result_t bms_measurement_init(bms_measurement_t *measurement,
                                        const bms_measure_config_t *config,
                                        uint32_t now_ms);

/**
 * bms_measurement_tick - 到期后最多执行一次采集，更新完整最新状态。
 * @measurement: 已初始化、主循环独占的对象。
 * @now_ms: 与 init 相同来源，实际相邻调用间隔不得超过 0x7fffffff ms。
 * 返回：SKIPPED 表示未到期；OK 表示获得样本；其他负值表示失败。
 * 限制：迟到不补采；失败同样按周期限速，立即清除旧值有效位；序号包括失败。
 *   换算采用 round(raw * reference_mv / 4095)，仅给出 PA0 电压估计。
 * 基本用法：每轮主循环调用，再读取 measurement.latest；valid_bits 必须先检查。
 */
bms_measure_result_t bms_measurement_tick(bms_measurement_t *measurement,
                                        uint32_t now_ms);

/**
 * bms_measurement_format - 将一个完整采样状态转成诊断 UART 文本。
 * @sample: 有效只读样本，通常指向 measurement.latest。
 * @buffer: 调用者可写数组；成功时以零字符结尾，发送时不含该字符。
 * @capacity: 数组容量，建议 BMS_MEASUREMENT_LINE_CAPACITY。
 * 返回：正值为文本字节数；E_ARGUMENT 或 E_BUFFER 为失败。
 * 限制：不发送数据；空间不足时写 buffer[0]=0，不输出半条有效行；非线协议。
 * 基本用法：n = bms_measurement_format(&m.latest, line, sizeof line)，n>0 后发送。
 */
int bms_measurement_format(const bms_sample_t *sample, char *buffer, size_t capacity);

#endif
