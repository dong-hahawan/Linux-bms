/* SPDX-License-Identifier: MIT */
#include "bms_adc_port.h"
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { (void)fprintf(stderr, "%d: %s\n", __LINE__, #x); return 1; } } while (0)
static HAL_StatusTypeDef start_status, poll_status, stop_status;
static uint32_t starts, polls, get_calls, stops, last_timeout, value;

HAL_StatusTypeDef HAL_ADC_Start(ADC_HandleTypeDef *adc)
{ (void)adc; ++starts; return start_status; }
HAL_StatusTypeDef HAL_ADC_PollForConversion(ADC_HandleTypeDef *adc, uint32_t timeout)
{ (void)adc; ++polls; last_timeout = timeout; return poll_status; }
uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *adc)
{ (void)adc; ++get_calls; return value; }
HAL_StatusTypeDef HAL_ADC_Stop(ADC_HandleTypeDef *adc)
{ (void)adc; ++stops; return stop_status; }

/** 重置假 HAL：无参数、无返回；仅 PC 测试使用，下一次调用从成功状态开始。 */
static void reset_fake(void)
{
    start_status = HAL_OK; poll_status = HAL_OK; stop_status = HAL_OK;
    starts = 0u; polls = 0u; get_calls = 0u; stops = 0u; last_timeout = 0u; value = 2048u;
}

/** ADC 端口测试入口：无参数，返回 0 通过、1 失败。
 * 测试成功、参数、启动/轮询/停止失败、越界和注入恢复；替身不证明 ADC 硬件时序。
 * 用法：tools/build.py --host，固件工程不包含本文件。
 */
int main(void)
{
    ADC_HandleTypeDef adc = {0};
    bms_adc_port_t port = {&adc, 0u};
    uint16_t raw = 99u;
    reset_fake();
    CHECK(bms_adc_read(&port, 5u, &raw) == BMS_MEASURE_OK && raw == 2048u);
    CHECK(starts == 1u && polls == 1u && get_calls == 1u && stops == 1u && last_timeout == 5u);
    reset_fake(); raw = 99u;
    CHECK(bms_adc_read(NULL, 5u, &raw) == BMS_MEASURE_E_ARGUMENT);
    CHECK(bms_adc_read(&port, 0u, &raw) == BMS_MEASURE_E_ARGUMENT);
    CHECK(bms_adc_read(&port, 11u, &raw) == BMS_MEASURE_E_ARGUMENT);
    CHECK(bms_adc_read(&port, 5u, NULL) == BMS_MEASURE_E_ARGUMENT);
    port.adc = NULL;
    CHECK(bms_adc_read(&port, 5u, &raw) == BMS_MEASURE_E_ARGUMENT);
    port.adc = &adc;
    CHECK(starts == 0u && stops == 0u && raw == 99u);
    reset_fake(); start_status = HAL_BUSY;
    CHECK(bms_adc_read(&port, 5u, &raw) == BMS_MEASURE_E_IO);
    CHECK(polls == 0u && get_calls == 0u && stops == 1u && raw == 99u);
    reset_fake(); poll_status = HAL_TIMEOUT;
    CHECK(bms_adc_read(&port, 5u, &raw) == BMS_MEASURE_E_TIMEOUT);
    CHECK(stops == 1u && get_calls == 0u && raw == 99u);
    reset_fake(); poll_status = HAL_ERROR;
    CHECK(bms_adc_read(&port, 5u, &raw) == BMS_MEASURE_E_IO && stops == 1u);
    reset_fake(); stop_status = HAL_ERROR;
    CHECK(bms_adc_read(&port, 5u, &raw) == BMS_MEASURE_E_IO && raw == 99u);
    reset_fake(); value = 4096u;
    CHECK(bms_adc_read(&port, 5u, &raw) == BMS_MEASURE_E_RANGE && raw == 99u);
    reset_fake(); port.force_timeout = 1u;
    CHECK(bms_adc_read(&port, 5u, &raw) == BMS_MEASURE_E_TIMEOUT);
    CHECK(starts == 0u && stops == 0u && raw == 99u);
    port.force_timeout = 0u;
    CHECK(bms_adc_read(&port, 5u, &raw) == BMS_MEASURE_OK && raw == 2048u);
    (void)puts("ADC port: all 8 scenarios passed (fake HAL, not hardware).");
    return 0;
}
