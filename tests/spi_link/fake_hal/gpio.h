/* SPDX-License-Identifier: MIT */
#ifndef FAKE_GPIO_H
#define FAKE_GPIO_H
#include <stdint.h>
#define GPIOB ((void *)(uintptr_t)1u)
#define GPIO_PIN_0 1u
#define GPIO_PIN_1 2u
#define GPIO_PIN_12 4096u
#define REQ_READY_GPIO_Port GPIOB
#define REQ_READY_Pin GPIO_PIN_0
#define RESP_READY_GPIO_Port GPIOB
#define RESP_READY_Pin GPIO_PIN_1
#define BMS_NSS_GPIO_Port GPIOB
#define BMS_NSS_Pin GPIO_PIN_12
typedef enum { GPIO_PIN_RESET = 0, GPIO_PIN_SET = 1 } GPIO_PinState;
/** 假 GPIO：port 为 GPIOB，pin 为对应位，state 为 0/1；记录 READY，无返回。 */
void HAL_GPIO_WritePin(void *port, uint16_t pin, GPIO_PinState state);
/** 假 GPIO 输入：port/pin 为参考 NSS；返回测试设置的 CS 电平，不访问硬件。 */
GPIO_PinState HAL_GPIO_ReadPin(void *port, uint16_t pin);
#endif
