/* SPDX-License-Identifier: MIT */
#ifndef BMS_SPI_LINK_H
#define BMS_SPI_LINK_H
#include "bms_measurement.h"

/**
 * bms_spi_link_init - 初始化单一 SPI2 请求/响应状态机与无会话协议对象。
 * 参数：无，使用 CubeMX 生成的 hspi2 和 PB0/PB1 READY 参考引脚。
 * 返回：无；上电先将两个 READY 拉低，poll 在 NSS 为高时准备首次 RX。
 * 限制：MX_SPI2_Init/MX_GPIO_Init 必须先完成；主循环调用，不从 ISR 调用。
 * 用法：bms_runtime_init() 中调用一次；重新 init 会清除会话，不代表已实机通信。
 */
void bms_spi_link_init(void);

/**
 * bms_spi_link_poll - 推进“收请求 → 发响应 → 重新接收”，统一处理故障恢复。
 * @measurement: 已初始化且调用期间保持一致的采集对象，只读；不保留它的地址。
 * @now_ms: HAL_GetTick 的 uint32 毫秒数；相邻调用间隔须小于 2^31 ms。
 * 返回：1 表示空闲等待首字节，可做 ADC/UART 后台工作；0 表示有活动或恢复中。
 * 作用：只有 HAL 已装入 128 字节 RX/TX 后才置对应 READY；响应待取期限 500 ms。
 * 限制：主循环独占；IRQ 只报完成/错误。NSS 持续低时保持 READY=0，等主机释放。
 *   HAL 按 128 字节计数，仍需 Day 05 实测 CS 边界/额外时钟，不能据软件测试宣称通过。
 * 用法：主循环高频调用；本函数负责协议/CRC，HAL 回调只报事件，UART/ADC 由 runtime 安排。
 */
int bms_spi_link_poll(const bms_measurement_t *measurement, uint32_t now_ms);
#endif
