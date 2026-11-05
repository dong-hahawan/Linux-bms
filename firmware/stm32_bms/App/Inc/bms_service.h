/* SPDX-License-Identifier: MIT */
#ifndef BMS_SERVICE_H
#define BMS_SERVICE_H

#include "bms_measurement.h"
#include "bms_protocol.h"

#define BMS_FIRMWARE_VERSION UINT32_C(0x00000300) /* major.minor.patch = 0.3.0 */
#define BMS_STALE_MS UINT32_C(1000)
#define BMS_SNAPSHOT_FLAG_STALE 2u

/** 服务状态由主循环/后续唯一通信任务独占；不能从 ISR 并发修改。
 * rx_total: handle 收到非空且满足输出容量要求的调用次数，包含坏帧。
 * decode_errors: 结构/版本/CRC/padding 拒绝；request_errors: 合法帧的语义拒绝。
 * responses_encoded: 已编码成功的应答数，不代表 SPI 已发送/被主机收到。
 * 所有计数自然按 uint32_t 回绕；init 清零，会话 HELLO 不清零这些计数。
 */
typedef struct {
    uint32_t session_id;
    uint32_t rx_total;
    uint32_t decode_errors;
    uint32_t request_errors;
    uint32_t responses_encoded;
    uint8_t initialized;
} bms_service_t;

/**
 * bms_service_init - 创建无会话的协议服务，模拟上电/复位后的初态。
 * @service: 非空可写服务对象；可重新初始化，重新初始化会丢弃旧会话和诊断计数。
 * 返回：OK；NULL 时 E_ARGUMENT，不访问任何硬件。
 * 限制：不能在其他上下文 handle 正在执行时调用；session_id=0 表示必须先 HELLO。
 * 基本用法：MCU 外设初始化后 bms_service_init(&g_bms_service)。
 */
int bms_service_init(bms_service_t *service);

/**
 * bms_service_handle - 把一个完整请求变成一个完整应答，处理三种只读消息。
 * @service: 已 init 且由本上下文独占的对象；会话/计数可能按规则更新。
 * @request: 请求字节区；非空且实际至少 request_size 字节。
 * @request_size: 实际接收长度，只有 128 才能通过解码；不能把短帧补齐后传入。
 * @measurement: 已初始化的采集对象；整个调用期间保持一致，不会被本函数修改。
 * @now_ms: 与 sampled_ms 同来源的当前 HAL tick；真实样本年龄须小于 2^31 ms。
 * @response: 非空应答输出区；仅成功时写前 128 字节，允许与 request 重叠，
 *   不得覆盖 service/measurement 对象。
 * @response_capacity: 实际可写容量，必须 >=128；容量不足时不更新服务计数。
 * 返回：OK 表示已生成应答，包括线上 ERROR；负值表示本地拒绝，没有应答可发送。
 * 作用：统一会话、错误响应、快照新鲜度和状态序列化，不把结构体直接发到线上。
 * 限制：无 SPI/READY/超时调度；坏结构/CRC/版本/padding 直接丢弃，不回显不可信编号。
 *   GET_STATUS 不清零计数，但这次请求/编码自然计入流量计数；重复请求不缓存旧应答。
 * 基本用法：传输完成后 handle(&s, rx, received, &m, now, tx, sizeof tx)，成功再启动 TX。
 */
int bms_service_handle(bms_service_t *service, const uint8_t *request, size_t request_size,
                       const bms_measurement_t *measurement, uint32_t now_ms,
                       uint8_t *response, size_t response_capacity);

/**
 * bms_service_selftest - 在 RAM 中检查已知 CRC 和 HELLO 编解码/服务处理链路。
 * 参数：无；内部创建临时服务和“尚未采样”的元数据，不产生伪造有效电压。
 * 返回：OK 通过；其他负值失败，应由调用者记录，不能称作 SPI 实机测试通过。
 * 限制：不访问 HAL、不更改真实服务会话；只做启动冒烟检查，完整边界测试在 tests。
 * 基本用法：启动时调用，成功后用 UART 输出 RAM selftest OK；失败保留错误码。
 */
int bms_service_selftest(void);

#endif
