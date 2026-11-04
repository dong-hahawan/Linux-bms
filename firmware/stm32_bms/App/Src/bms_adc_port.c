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
    status = HAL_ADC_Start(port->adc);
    if (status != HAL_OK) {
        (void)HAL_ADC_Stop(port->adc);
        return BMS_MEASURE_E_IO;
    }
    status = HAL_ADC_PollForConversion(port->adc, timeout_ms);
    if (status == HAL_OK) {
        value = HAL_ADC_GetValue(port->adc);
    }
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
