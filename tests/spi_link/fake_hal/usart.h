/* SPDX-License-Identifier: MIT */
#ifndef FAKE_USART_H
#define FAKE_USART_H
#include "adc.h"
typedef struct { uint32_t unused; } UART_HandleTypeDef;
extern UART_HandleTypeDef huart2;
extern ADC_HandleTypeDef hadc1;
/** 假 tick：无参数，返回测试毫秒数，不代表硬件时基。 */
uint32_t HAL_GetTick(void);
/** 假 UART：h 句柄、data/length 只读文本、timeout 毫秒；记录后返回 HAL_OK。 */
HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef *h, const uint8_t *data, uint16_t length, uint32_t timeout);
#endif
