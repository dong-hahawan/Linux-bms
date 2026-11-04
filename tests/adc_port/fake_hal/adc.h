/* SPDX-License-Identifier: MIT */
#ifndef TEST_FAKE_ADC_H
#define TEST_FAKE_ADC_H
#include <stdint.h>
/* 仅用于 PC 链接替身；Keil 不引用此目录，不能作为固件 HAL。 */
typedef struct { uint32_t unused; } ADC_HandleTypeDef;
typedef enum { HAL_OK = 0, HAL_ERROR = 1, HAL_BUSY = 2, HAL_TIMEOUT = 3 } HAL_StatusTypeDef;
/** 假 Start：adc 为非空测试句柄；返回测试设定状态；无实机副作用。 */
HAL_StatusTypeDef HAL_ADC_Start(ADC_HandleTypeDef *adc);
/** 假 Poll：adc 为测试句柄，timeout 为有限等待值；只记录参数并返回设定状态。 */
HAL_StatusTypeDef HAL_ADC_PollForConversion(ADC_HandleTypeDef *adc, uint32_t timeout);
/** 假 Get：adc 为测试句柄；返回设定原始值；不访问硬件。 */
uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *adc);
/** 假 Stop：adc 为测试句柄；记录清理次数并返回设定状态。 */
HAL_StatusTypeDef HAL_ADC_Stop(ADC_HandleTypeDef *adc);
#endif
