/* SPDX-License-Identifier: MIT */
#ifndef BMS_RUNTIME_H
#define BMS_RUNTIME_H
/**
 * bms_runtime_init - 初始化采样、协议 RAM 自检和 SPI 端点，输出一条启动说明。
 * 参数：无，CubeMX 的 GPIO/UART/ADC/SPI 初始化须先完成。
 * 返回：0 成功；-1 为配置或协议自检失败，调用者进入 Error_Handler。
 * 限制：单一主循环调用一次；UART 启动打印失败只计数，不伪装硬件验收通过。
 * 用法：main 的 USER CODE 2 中调用。
 */
int bms_runtime_init(void);
/**
 * bms_runtime_poll - 先推进 SPI，再周期采样、空闲时打印，最后再次检查 SPI。
 * 参数：无，内部用 HAL_GetTick；返回无。串口只保留 sample，移除重复心跳。
 * 限制：单线程主循环，不在 ISR 调用；HAL_Delay 仍由 main 保留为 1 ms。
 * 用法：main 的 while(1) 中调用，不需要向外暴露十余个全局应用状态。
 */
void bms_runtime_poll(void);
#endif
