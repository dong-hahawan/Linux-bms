/* SPDX-License-Identifier: MIT */
#include "bms_adc_port.h"

bms_measure_result_t bms_adc_read(void *context, uint32_t timeout_ms, uint16_t *raw)
{
    bms_adc_port_t *port = (bms_adc_port_t *)context;
    HAL_StatusTypeDef status;
    HAL_StatusTypeDef stopped;
    uint32_t value = 0u;
    if (port == NULL || port->adc == NULL || raw == NULL || timeout_ms == 0u ||
        timeout_ms > BMS_MEASUREMENT_MAX_TIMEOUT_MS) {
        return BMS_MEASURE_E_ARGUMENT;
    }
    if (port->force_timeout != 0u) {
        return BMS_MEASURE_E_TIMEOUT;
    }
    /* HAL_ADC_Start 启用 ADC 并触发本次软件转换；句柄配置来自 CubeMX 的 adc.c。 */
    status = HAL_ADC_Start(port->adc);
    if (status != HAL_OK) {
        /* 启动失败也尝试停止；本次已经失败，不发布 raw，不用 Stop 结果覆盖原错误。 */
        (void)HAL_ADC_Stop(port->adc);
        return BMS_MEASURE_E_IO;
    }
    /* PollForConversion 等待转换结束或有限毫秒超时，不能传 HAL_MAX_DELAY。 */
    status = HAL_ADC_PollForConversion(port->adc, timeout_ms);
    if (status == HAL_OK) {
        /* GetValue 读转换结果寄存器；仅在 Poll 成功后读，避免把旧寄存器值当新值。 */
        value = HAL_ADC_GetValue(port->adc);
    }
    /* Stop 结束单次采集并释放 ADC 运行状态；停止失败时本次读数仍不可信。 */
    stopped = HAL_ADC_Stop(port->adc);
    if (stopped != HAL_OK) {
        return BMS_MEASURE_E_IO;
    }
    if (status != HAL_OK) {
        return status == HAL_TIMEOUT ? BMS_MEASURE_E_TIMEOUT : BMS_MEASURE_E_IO;
    }
    if (value > BMS_ADC_MAX_RAW) {
        return BMS_MEASURE_E_RANGE;
    }
    *raw = (uint16_t)value;
    return BMS_MEASURE_OK;
}
