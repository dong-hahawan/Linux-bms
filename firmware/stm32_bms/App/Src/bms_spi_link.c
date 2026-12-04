/* SPDX-License-Identifier: MIT */
#include "bms_spi_link.h"
#include "bms_service.h"
#include "spi.h"
#include "gpio.h"
#include <string.h>

typedef enum { LINK_RECOVER, LINK_REQUEST, LINK_RESPONSE } link_state_t;
enum { SPI_STAGE_TIMEOUT_MS = 500 };
static link_state_t state;
static bms_service_t service;
static uint8_t rx[128], tx[128], dummy[128];
static volatile uint8_t completed, failed;
static uint32_t started_ms;
static uint8_t request_started, ready_published;

/** ready - 一次更新两个握手输出。
 * @request/@response: 0 为低，非零为高；不能同时为高。返回：无。
 * 只由本模块主循环/IRQ 调用，HAL_GPIO_WritePin 通过 BSRR 原子置复位对应位。
 * 用法：ready(0,0) 宣告当前不能接收也不能读取。
 */
static void ready(int request, int response)
{
    HAL_GPIO_WritePin(REQ_READY_GPIO_Port, REQ_READY_Pin, request ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(RESP_READY_GPIO_Port, RESP_READY_Pin, response ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/** selected - 读取硬件 NSS 输入。参数无；返回 1=CS 低，0=CS 高。
 * HAL_GPIO_ReadPin 读取引脚电平；这里不使用可能粘高的 SPI BSY 作为事务结束依据。
 * 用法：恢复/重新装载前必须等待 selected()==0；仅用于参考 PB12 映射。
 */
static int selected(void)
{
    return HAL_GPIO_ReadPin(BMS_NSS_GPIO_Port, BMS_NSS_Pin) == GPIO_PIN_RESET;
}

/** reset_spi - 在 NSS 已高且 READY 已低时清理旧中断和残余数据。
 * 参数无；返回无。禁止在 ISR 或 NSS 低时调用。
 * 使用 RCC 外设复位而非无限等 BSY；再次调用原 CubeMX 初始化，不手写时钟/引脚配置。
 * 用法：每次新事务装载前调用，缓冲区在此之后才可重用。
 */
static void reset_spi(void)
{
    HAL_NVIC_DisableIRQ(SPI2_IRQn);
    __HAL_RCC_SPI2_FORCE_RESET();
    __HAL_RCC_SPI2_RELEASE_RESET();
    hspi2.State = HAL_SPI_STATE_RESET;
    completed = 0u;
    failed = 0u;
    HAL_NVIC_ClearPendingIRQ(SPI2_IRQn);
    MX_SPI2_Init(); /* CubeMX 的 MSP 路径重新使能 SPI2 IRQ。 */
}

/** arm - 在 NSS 高时装载一整个全双工阶段。
 * @next: LINK_REQUEST 使用全零 dummy TX、真实 RX；LINK_RESPONSE 使用冻结 TX、丢弃 RX。
 * @now_ms: 本阶段开始 tick；返回无，装载失败留在 RECOVER，下次 poll 再尝试。
 * HAL_SPI_TransmitReceive_IT 只装载/启用中断，不等待主机时钟；成功后才置 READY。
 * 用法：请求准备好用 arm(LINK_REQUEST,now)，响应编码后用 arm(LINK_RESPONSE,now)。
 */
static void arm(link_state_t next, uint32_t now_ms)
{
    ready(0, 0);
    reset_spi();
    state = LINK_RECOVER;
    request_started = 0u;
    ready_published = 0u;
    started_ms = now_ms;
    /* 先装载，不立即发布 READY；启用 IRQ 后由 TXE 预装第一字节。 */
    HAL_NVIC_DisableIRQ(SPI2_IRQn);
    if (HAL_SPI_TransmitReceive_IT(&hspi2, next == LINK_REQUEST ? dummy : tx, rx, 128u) == HAL_OK) {
        state = next;
    }
    HAL_NVIC_EnableIRQ(SPI2_IRQn);
}

void bms_spi_link_init(void)
{
    ready(0, 0);
    state = LINK_RECOVER;
    completed = 0u; failed = 0u; request_started = 0u;
    ready_published = 0u;
    (void)bms_service_init(&service);
    /* memset 将 dummy 填零；请求阶段 MISO 无业务数据，但仍全双工接收 MOSI。 */
    (void)memset(dummy, 0, sizeof dummy);
}

int bms_spi_link_poll(const bms_measurement_t *measurement, uint32_t now_ms)
{
    int cs_low = selected();
    if (state == LINK_RECOVER) {
        ready(0, 0);
        if (!cs_low) { arm(LINK_REQUEST, now_ms); }
        return 0;
    }
    if (state == LINK_REQUEST && !request_started && (cs_low || hspi2.RxXferCount != 128u)) {
        request_started = 1u;
        started_ms = now_ms;
        ready(0, 0);
    }
    /* 仅已发布 READY 且尚未开始的请求阶段可以无限空闲。
     * 首字节迟迟未预装时也要重装，避免主机一直等不到 REQ_READY。 */
    if (failed || ((state == LINK_RESPONSE || request_started || !ready_published) &&
                   (uint32_t)(now_ms - started_ms) >= SPI_STAGE_TIMEOUT_MS)) {
        ready(0, 0);
        state = LINK_RECOVER;
        return 0;
    }
    if (selected()) { return 0; } /* 重读 NSS，避免用函数入口的旧电平作结束判断。 */
    if (completed) {
        ready(0, 0);
        if (__HAL_SPI_GET_FLAG(&hspi2, SPI_FLAG_RXNE) || __HAL_SPI_GET_FLAG(&hspi2, SPI_FLAG_OVR)) {
            state = LINK_RECOVER; /* 可观察到的额外接收数据，不把它拼入下一个事务。 */
        } else if (state == LINK_REQUEST &&
                   bms_service_handle(&service, rx, 128u, measurement, now_ms, tx, sizeof tx) == BMS_PROTO_OK) {
            arm(LINK_RESPONSE, now_ms);
        } else {
            arm(LINK_REQUEST, now_ms);
        }
        return 0;
    }
    if ((request_started || hspi2.RxXferCount != 128u) && !selected()) {
        /* 已看到片选开始却没有完成事件，释放后丢弃。包括只拉片选而没给时钟。 */
        ready(0, 0);
        state = LINK_RECOVER;
        return 0;
    }
    /* TxXferCount 已递减表示 TXE IRQ 预装了首字节，主机立即给时钟也有数据可读。
     * 仅屏蔽本路 IRQ 的短临界区防止回调关 READY 后又被本路径重新拉高。 */
    if (hspi2.TxXferCount < 128u) {
        int idle;
        HAL_NVIC_DisableIRQ(SPI2_IRQn);
        idle = !failed && !completed && !selected() && hspi2.RxXferCount == 128u;
        if (idle && !ready_published) {
            ready(state == LINK_REQUEST, state == LINK_RESPONSE);
            ready_published = 1u;
        }
        HAL_NVIC_EnableIRQ(SPI2_IRQn);
        return idle && state == LINK_REQUEST;
    }
    return 0;
}

/** HAL_SPI_TxRxCpltCallback - HAL 已完成 128 字节时的 IRQ 通知。
 * @hspi: HAL 传入句柄，仅处理 hspi2；返回无。只关 READY、置标志，不做协议运算。
 * 用法：由原厂 HAL_SPI_IRQHandler 调用，不由主循环手动调用。
 */
void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi == &hspi2) { ready(0, 0); completed = 1u; }
}

/** HAL_SPI_ErrorCallback - IRQ 错误通知。
 * @hspi: HAL 传入句柄，只处理 hspi2；返回无。恢复留给 poll 在 NSS 高时执行。
 * 用法：由 HAL 调用，禁止这里阻塞等待、重置外设或打印串口。
 */
void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi == &hspi2) { ready(0, 0); failed = 1u; }
}
