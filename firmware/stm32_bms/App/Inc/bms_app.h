/* SPDX-License-Identifier: MIT */
#ifndef BMS_APP_H
#define BMS_APP_H

#include <stddef.h>
#include <stdint.h>

/** 心跳文本的最大长度（含结尾零字符），发送长度不包含该零字符。 */
#define BMS_APP_LINE_CAPACITY 80u

/** 初始化及周期处理的返回码。 */
typedef enum {
    BMS_APP_OK = 0,
    BMS_APP_E_ARGUMENT = -1,
    BMS_APP_E_NOT_READY = -2,
    BMS_APP_E_IO = -3
} bms_app_result_t;

/**
 * bms_app_write_fn - 在有限时间内发送一整段 UART 文本
 * @context: 用户端口对象，可为 NULL；应用层不解引用。
 * @data: 仅在回调期间有效的只读字节，不保证以零字符结束。
 * @length: 待发送字节数，范围为 1..BMS_APP_LINE_CAPACITY-1。
 *
 * 返回：整段发送成功时为 0；超时、忙或其他失败返回非 0。
 * 前提：端口必须设置有限超时，不得保留 data 指针，不得重入本应用对象。
 * 限制：失败时硬件可能已经发送部分字节；回调无法撤回，应用也不立即重发。
 * 基本用法：将 HAL_UART_Transmit() 的 HAL_OK 映射为 0，其他结果映射为 -1。
 */
typedef int (*bms_app_write_fn)(void *context,
                                  const uint8_t *data,
                                  size_t length);

/** 初始化配置；config 本身在初始化返回后即可销毁。 */
typedef struct {
    bms_app_write_fn write;
    void *context;
    uint32_t heartbeat_period_ms;
} bms_app_config_t;

/**
 * 应用对象，建议使用 bms_app_t app = {0} 定义。
 * 全部时间和计数为无符号 32 位；计数自然按模 2^32 回绕。
 * context 指向的端口对象必须比 app 的使用期更长。
 * init_cookie 仅供模块检查状态，调用者不要修改其值。
 */
typedef struct {
    bms_app_write_fn write;
    void *context;
    uint32_t heartbeat_period_ms;
    uint32_t last_attempt_ms;
    uint32_t heartbeat_attempts;
    uint32_t heartbeats_sent;
    uint32_t write_errors;
    uint8_t init_cookie;
} bms_app_t;

/**
 * bms_app_init - 初始化应用并尝试发送一次启动行
 * @app: 输出/更新对象，必须指向有效内存；首次使用建议先零初始化。
 * @config: 只读配置；write 非 NULL，周期为 1..0x7fffffff 毫秒。
 * @now_ms: 当前系统毫秒计数，例如 HAL_GetTick()；允许 32 位回绕。
 *
 * 返回：OK 为初始化及启动行发送成功；E_ARGUMENT 为参数错误且 app 完全不变；
 *       E_IO 为初始化已经完成，但启动行发送失败，此后仍可调用 tick。
 * 前提：线程/裸机主循环上下文，端口已初始化；禁止在 ISR 或并发路径中调用。
 * 限制：启动行只尝试一次；重新调用 init 会重置计数并重新发送启动行。
 * 基本用法：
 *   bms_app_t app = {0};
 *   bms_app_config_t config = {uart_write, &huart2, 1000u};
 *   result = bms_app_init(&app, &config, HAL_GetTick());
 *   // E_IO 可记录并继续周期处理；参数错误应先修正配置。
 */
bms_app_result_t bms_app_init(bms_app_t *app,
                                   const bms_app_config_t *config,
                                   uint32_t now_ms);

/**
 * bms_app_tick - 到期后最多尝试一次心跳发送
 * @app: 已初始化对象，或用全零初始化但尚未 init 的对象。
 * @now_ms: 与 init 相同来源的单调毫秒计数，允许从 UINT32_MAX 回绕到 0。
 *
 * 返回：未到期或发送成功为 OK；NULL 为 E_ARGUMENT；
 *       未初始化为 E_NOT_READY；本次发送失败为 E_IO。
 * 前提：单一主循环调用；相邻调用的实际间隔不超过 0x7fffffff 毫秒。
 * 限制：采用“本次尝试时刻 + 周期”调度，迟到不追赶；失败也等待下一个周期，
 *       因此不会在每轮 while 中忙重试；不保证精确实时周期。
 * 基本用法：在 while (1) 中调用 bms_app_tick(&app, HAL_GetTick())。
 * 说明：每条输出以 CRLF 起始并结尾，可让上次部分发送后的后续行重新对齐。
 */
bms_app_result_t bms_app_tick(bms_app_t *app, uint32_t now_ms);

#endif
