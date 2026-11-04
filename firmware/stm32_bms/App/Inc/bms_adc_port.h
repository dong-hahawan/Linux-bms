/* SPDX-License-Identifier: MIT */
#ifndef BMS_ADC_PORT_H
#define BMS_ADC_PORT_H

#include "adc.h"
#include "bms_measurement.h"

typedef struct {
    ADC_HandleTypeDef *adc;
    /** 调试器置 1 注入软件超时，置 0 恢复；默认 0，不伪造正常样本。 */
    volatile uint32_t force_timeout;
} bms_adc_port_t;

/**
 * bms_adc_read - 用 CubeMX 初始化的 HAL ADC 进行一次有界单次转换。
 * @context: 有效 bms_adc_port_t，adc 指向已初始化、由本调用路径独占的 hadc1。
 * @timeout_ms: HAL 转换轮询上限 1..10 ms，常用 5；时基中断必须运行。
 * @raw: 成功写入 12 位 ADC 读数；所有失败路径保持调用者原值。
 * 返回：OK、E_TIMEOUT、E_IO、E_RANGE 或 E_ARGUMENT。
 * 限制：只允许主循环调用；每次 Start/Poll 后调用 Stop，Stop 失败不发布值。
 *   force_timeout=1 直接返回软件注入超时，不代表测得物理 ADC 超时。
 *   超时约束针对 HAL 轮询，不保证主循环硬实时，也不检测输入线是否悬空。
 * 基本用法：bms_adc_port_t port = {&hadc1, 0u}，config.read=bms_adc_read。
 */
bms_measure_result_t bms_adc_read(void *context, uint32_t timeout_ms, uint16_t *raw);

#endif
