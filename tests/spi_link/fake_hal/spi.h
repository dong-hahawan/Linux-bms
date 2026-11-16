/* SPDX-License-Identifier: MIT */
#ifndef FAKE_SPI_H
#define FAKE_SPI_H
#include "adc.h"
typedef struct { uint32_t State; volatile uint16_t RxXferCount, TxXferCount; uint32_t flags; } SPI_HandleTypeDef;
extern SPI_HandleTypeDef hspi2;
#define HAL_SPI_STATE_RESET 0u
#define SPI2_IRQn 36
#define SPI_FLAG_RXNE 1u
#define SPI_FLAG_OVR 2u
/** PC 替身：无参数，复位 SPI 数据记录，无硬件副作用；供 RCC 宏调用。 */
void fake_spi_reset(void);
#define __HAL_RCC_SPI2_FORCE_RESET() fake_spi_reset()
#define __HAL_RCC_SPI2_RELEASE_RESET() ((void)0)
#define __HAL_SPI_GET_FLAG(h, f) (((h)->flags & (f)) != 0u)
/** 假 NVIC：参数为中断号，不访问设备，无返回；用于检查相同源文件可编译。 */
void HAL_NVIC_DisableIRQ(int irq);
void HAL_NVIC_EnableIRQ(int irq);
void HAL_NVIC_ClearPendingIRQ(int irq);
/** 假 CubeMX init：无参数，恢复句柄；只用于 PC 测试，不替代真实生成器。 */
void MX_SPI2_Init(void);
/** 假 HAL 装载：h 为句柄，tx/rx 为调用期间及传输完成前有效数组，size 必须 128。
 * 返回测试设定状态；检查 READY 在装载完成前仍为低，不产生真实中断。
 */
HAL_StatusTypeDef HAL_SPI_TransmitReceive_IT(SPI_HandleTypeDef *h, uint8_t *tx, uint8_t *rx, uint16_t size);
/** HAL 回调由待测模块提供；h 为本次句柄；无返回，由测试模拟完整/错误事件。 */
void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *h);
void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *h);
#endif
