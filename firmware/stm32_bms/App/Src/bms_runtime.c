/* SPDX-License-Identifier: MIT */
#include "bms_runtime.h"
#include "bms_adc_port.h"
#include "bms_service.h"
#include "bms_spi_link.h"
#include "usart.h"

static bms_measurement_t measurement;
/* 调试器仍可将 force_timeout 置 1 注入软件采集错误，置 0 恢复。 */
static bms_adc_port_t g_bms_adc_port = {&hadc1, 0u};
static uint32_t last_report_ms;
static volatile uint32_t report_errors;

/** write_text - 有界发送一段诊断文本。
 * @text: 本次调用期间可读的字节区；@length: 1..191，不包含零终止符。
 * 返回：无，HAL_UART_Transmit 非 HAL_OK 时增加 report_errors，最多等待 100 ms。
 * 限制：仅在主循环调用，HAL 时基需运行；先检查空闲再打印，主机可能随后开始，SPI IRQ 仍可抢占。
 * 用法：格式化长度验证后 write_text(line,n)。
 */
static void write_text(const void *text, size_t length)
{
    if (length > 0u && length < BMS_MEASUREMENT_LINE_CAPACITY &&
        HAL_UART_Transmit(&huart2, (const uint8_t *)text, (uint16_t)length, 100u) != HAL_OK) {
        ++report_errors;
    }
}

int bms_runtime_init(void)
{
    const bms_measure_config_t config = {bms_adc_read, &g_bms_adc_port, 100u, 5u, 3300u, 0u};
    static const char boot[] = "\r\nBMS Day04: protocol selftest OK; SPI2 reference pins\r\n";
    if (bms_measurement_init(&measurement, &config, HAL_GetTick()) != BMS_MEASURE_OK ||
        bms_service_selftest() != BMS_PROTO_OK) {
        return -1;
    }
    bms_spi_link_init();
    last_report_ms = HAL_GetTick() - 1000u;
    write_text(boot, sizeof boot - 1u); /* sizeof-1 去掉结尾零字节。 */
    return 0;
}

void bms_runtime_poll(void)
{
    uint32_t now_ms = HAL_GetTick(); /* uint32 毫秒 tick，用无符号差值处理正常回绕。 */
    int idle = bms_spi_link_poll(&measurement, now_ms);
    (void)bms_measurement_tick(&measurement, now_ms); /* ADC 最多等待 5 ms，SPI IRQ 仍能运行。 */
    if (idle) {
        if ((uint32_t)(now_ms - last_report_ms) >= 1000u) {
            char line[BMS_MEASUREMENT_LINE_CAPACITY];
            int length;
            last_report_ms = now_ms;
            length = bms_measurement_format(&measurement.latest, line, sizeof line);
            if (length > 0) { write_text(line, (size_t)length); }
        }
    }
    (void)bms_spi_link_poll(&measurement, HAL_GetTick());
}
