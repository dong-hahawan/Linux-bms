/* SPDX-License-Identifier: MIT */
#include "bms_app.h"

#define BMS_APP_INITIALIZED 0xa5u
#define BMS_APP_MAX_PERIOD_MS UINT32_C(0x7fffffff)

/**
 * append_text - 将固定文本附加到调用者提供的有界缓冲区
 * @buffer: 可写输出数组，容量必须为 BMS_APP_LINE_CAPACITY。
 * @used: 已用字节数的输入/输出指针，初始值必须小于容量。
 * @text: 以零字符结束的固定只读文本。
 *
 * 返回：无；内部固定文本均经容量预算，不截断合法输出。
 * 前提/限制：仅供本模块构造心跳，调用者必须保证总长度不超过容量减一。
 * 基本用法：append_text(line, &used, "seq=")。
 */
static void append_text(uint8_t *buffer, size_t *used, const char *text)
{
    while (*text != '\0') {
        buffer[*used] = (uint8_t)*text;
        ++(*used);
        ++text;
    }
}

/**
 * append_u32 - 把一个无符号 32 位整数转为十进制并附加
 * @buffer: 可写输出数组，容量必须为 BMS_APP_LINE_CAPACITY。
 * @used: 已用长度的输入/输出指针，后方至少还可容纳 10 字节。
 * @value: 待打印值，范围为 0..UINT32_MAX。
 *
 * 返回：无；不附加零字符，也不分配动态内存。
 * 前提/限制：仅供本模块内部调用；调用者预留最多 10 位数字的空间。
 * 基本用法：append_u32(line, &used, now_ms)。
 */
static void append_u32(uint8_t *buffer, size_t *used, uint32_t value)
{
    uint8_t reversed[10];
    size_t digits = 0u;

    /* 即使 value 为 0，也必须输出一位数字。 */
    do {
        reversed[digits] = (uint8_t)('0' + (value % 10u));
        ++digits;
        value /= 10u;
    } while (value != 0u);

    while (digits != 0u) {
        --digits;
        buffer[*used] = reversed[digits];
        ++(*used);
    }
}

/* 固定部分 33 字节 + 两个最多 10 位的数 + 末尾零字符，共不超过 54。 */
_Static_assert(BMS_APP_LINE_CAPACITY >= 54u,
               "heartbeat output buffer is too small");

bms_app_result_t bms_app_init(bms_app_t *app,
                                   const bms_app_config_t *config,
                                   uint32_t now_ms)
{
    static const uint8_t boot_line[] = "\r\nBMS boot: UART application ready\r\n";
    bms_app_t next = {0};

    /* 所有参数先校验，再一次提交；无效配置不会破坏已有运行状态。 */
    if (app == NULL || config == NULL || config->write == NULL ||
        config->heartbeat_period_ms == 0u ||
        config->heartbeat_period_ms > BMS_APP_MAX_PERIOD_MS) {
        return BMS_APP_E_ARGUMENT;
    }

    next.write = config->write;
    next.context = config->context;
    next.heartbeat_period_ms = config->heartbeat_period_ms;
    next.last_attempt_ms = now_ms;
    next.init_cookie = BMS_APP_INITIALIZED;
    *app = next;

    if (app->write(app->context, boot_line, sizeof(boot_line) - 1u) != 0) {
        app->write_errors = 1u;
        return BMS_APP_E_IO;
    }
    return BMS_APP_OK;
}

bms_app_result_t bms_app_tick(bms_app_t *app, uint32_t now_ms)
{
    uint8_t line[BMS_APP_LINE_CAPACITY];
    size_t used = 0u;

    if (app == NULL) {
        return BMS_APP_E_ARGUMENT;
    }
    if (app->init_cookie != BMS_APP_INITIALIZED) {
        return BMS_APP_E_NOT_READY;
    }

    /*
     * 无符号减法按模 2^32 计算，因此一次正常的计数回绕不影响间隔判断。
     * 约定调用间隔上限，避免把多次回绕误认成短时间。
     */
    if ((uint32_t)(now_ms - app->last_attempt_ms) <
        app->heartbeat_period_ms) {
        return BMS_APP_OK;
    }

    /* 先记本次尝试时刻，端口失败也不会触发主循环连续重试。 */
    app->last_attempt_ms = now_ms;
    ++app->heartbeat_attempts;

    append_text(line, &used, "\r\nBMS heartbeat seq=");
    append_u32(line, &used, app->heartbeat_attempts);
    append_text(line, &used, " tick_ms=");
    append_u32(line, &used, now_ms);
    append_text(line, &used, "\r\n");
    line[used] = '\0';

    if (app->write(app->context, line, used) != 0) {
        ++app->write_errors;
        return BMS_APP_E_IO;
    }
    ++app->heartbeats_sent;
    return BMS_APP_OK;
}
