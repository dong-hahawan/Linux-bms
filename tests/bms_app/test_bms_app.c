/* SPDX-License-Identifier: MIT */
#include "bms_app.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                     \
    do {                                                                     \
        if (!(condition)) {                                                  \
            (void)fprintf(stderr, "FAIL %s:%d: %s\n",                          \
                          __func__, __LINE__, #condition);                    \
            return 1;                                                        \
        }                                                                    \
    } while (0)

typedef struct {
    uint32_t calls;
    unsigned int fail_next;
    size_t last_length;
    uint8_t last_line[BMS_APP_LINE_CAPACITY];
    int saw_invalid_buffer;
} fake_uart_t;

/**
 * fake_write - 记录端口调用并按测试开关模拟一次发送失败
 * @context: 指向有效 fake_uart_t 的测试上下文。
 * @data: 本次只读发送缓冲，仅在回调期间使用。
 * @length: 待记录字节数，必须小于 last_line 容量且大于零。
 *
 * 返回：成功为 0；模拟故障或越界请求为 -1。
 * 前提/限制：单线程 PC 测试；复制后不保留调用者指针，不验证真实串口电气时序。
 * 基本用法：把本函数与 fake_uart_t 地址放入应用配置。
 */
static int fake_write(void *context, const uint8_t *data, size_t length)
{
    fake_uart_t *fake = (fake_uart_t *)context;

    ++fake->calls;
    if (data == NULL || length == 0u ||
        length >= sizeof(fake->last_line)) {
        fake->saw_invalid_buffer = 1;
        return -1;
    }
    (void)memcpy(fake->last_line, data, length);
    fake->last_line[length] = '\0';
    fake->last_length = length;
    if (fake->fail_next != 0u) {
        --fake->fail_next;
        return -1;
    }
    return 0;
}

/**
 * null_context_write - 验证接口允许 context 为 NULL
 * @context: 本用例要求为 NULL。
 * @data: 有效只读输出缓冲。
 * @length: 本次非零输出长度。
 *
 * 返回：符合端口契约时为 0，参数异常时为 -1。
 * 限制：测试用空接收器，不实际发送或保存文本。
 * 基本用法：config.context = NULL，config.write = null_context_write。
 */
static int null_context_write(void *context, const uint8_t *data, size_t length)
{
    return (context == NULL && data != NULL && length != 0u) ? 0 : -1;
}

/**
 * test_boot_and_schedule - 检查启动文本、周期边界与迟到不追赶
 *
 * 参数：无。
 * 返回：0 通过，1 失败；失败时输出具体断言。
 * 前提/限制：使用假端口，只证明应用调度和文本，不代表 MCU/HAL 测试通过。
 * 基本用法：由 main() 顺序调用。
 */
static int test_boot_and_schedule(void)
{
    fake_uart_t fake = {0};
    bms_app_t app = {0};
    const bms_app_config_t config = {fake_write, &fake, 1000u};

    CHECK(bms_app_init(&app, &config, 100u) == BMS_APP_OK);
    CHECK(fake.calls == 1u);
    CHECK(strcmp((const char *)fake.last_line,
                 "\r\nBMS boot: UART application ready\r\n") == 0);
    CHECK(bms_app_tick(&app, 100u) == BMS_APP_OK);
    CHECK(bms_app_tick(&app, 1099u) == BMS_APP_OK);
    CHECK(fake.calls == 1u);
    CHECK(bms_app_tick(&app, 1100u) == BMS_APP_OK);
    CHECK(fake.calls == 2u);
    CHECK(strcmp((const char *)fake.last_line,
                 "\r\nBMS heartbeat seq=1 tick_ms=1100\r\n") == 0);
    CHECK(app.heartbeat_attempts == 1u && app.heartbeats_sent == 1u);
    CHECK(bms_app_tick(&app, 8100u) == BMS_APP_OK);
    CHECK(fake.calls == 3u);
    CHECK(app.heartbeat_attempts == 2u);
    CHECK(bms_app_tick(&app, 8101u) == BMS_APP_OK);
    CHECK(fake.calls == 3u);
    CHECK(fake.saw_invalid_buffer == 0);
    return 0;
}

/**
 * test_invalid_parameters_preserve_state - 检查非法配置不覆盖已有状态
 *
 * 参数：无。
 * 返回：0 通过，1 失败。
 * 前提/限制：检查公开 API 契约与字节级状态保留；不依赖结构体填充字节内容。
 * 基本用法：由 main() 顺序调用。
 */
static int test_invalid_parameters_preserve_state(void)
{
    fake_uart_t fake = {0};
    bms_app_t app = {0};
    bms_app_t not_ready = {0};
    bms_app_config_t config = {fake_write, &fake, 1000u};
    unsigned char before[sizeof(app)];

    CHECK(bms_app_tick(NULL, 0u) == BMS_APP_E_ARGUMENT);
    CHECK(bms_app_tick(&not_ready, 0u) == BMS_APP_E_NOT_READY);
    CHECK(bms_app_init(NULL, &config, 0u) == BMS_APP_E_ARGUMENT);
    CHECK(bms_app_init(&app, &config, 7u) == BMS_APP_OK);
    (void)memcpy(before, &app, sizeof(app));
    CHECK(bms_app_init(&app, NULL, 8u) == BMS_APP_E_ARGUMENT);
    CHECK(memcmp(before, &app, sizeof(app)) == 0);

    config.write = NULL;
    CHECK(bms_app_init(&app, &config, 8u) == BMS_APP_E_ARGUMENT);
    CHECK(memcmp(before, &app, sizeof(app)) == 0);
    config.write = fake_write;
    config.heartbeat_period_ms = 0u;
    CHECK(bms_app_init(&app, &config, 8u) == BMS_APP_E_ARGUMENT);
    CHECK(memcmp(before, &app, sizeof(app)) == 0);
    config.heartbeat_period_ms = UINT32_C(0x80000000);
    CHECK(bms_app_init(&app, &config, 8u) == BMS_APP_E_ARGUMENT);
    CHECK(memcmp(before, &app, sizeof(app)) == 0);
    CHECK(fake.calls == 1u);
    return 0;
}

/**
 * test_boot_failure_recovers - 检查启动发送失败后仍可按周期恢复
 *
 * 参数：无。
 * 返回：0 通过，1 失败。
 * 前提/限制：模拟端口一次失败；应用不假设失败时线上一个字节都没有发出。
 * 基本用法：由 main() 顺序调用。
 */
static int test_boot_failure_recovers(void)
{
    fake_uart_t fake = {0};
    bms_app_t app = {0};
    const bms_app_config_t config = {fake_write, &fake, 100u};

    fake.fail_next = 1u;
    CHECK(bms_app_init(&app, &config, 10u) == BMS_APP_E_IO);
    CHECK(app.write_errors == 1u);
    CHECK(bms_app_tick(&app, 11u) == BMS_APP_OK);
    CHECK(fake.calls == 1u);
    CHECK(bms_app_tick(&app, 110u) == BMS_APP_OK);
    CHECK(fake.calls == 2u);
    CHECK(app.heartbeats_sent == 1u && app.write_errors == 1u);
    return 0;
}

/**
 * test_heartbeat_failure_is_rate_limited - 检查故障不触发主循环忙重试
 *
 * 参数：无。
 * 返回：0 通过，1 失败。
 * 前提/限制：以 1 ms 间隔调用应用，模拟端口两次失败后恢复。
 * 基本用法：由 main() 顺序调用。
 */
static int test_heartbeat_failure_is_rate_limited(void)
{
    fake_uart_t fake = {0};
    bms_app_t app = {0};
    const bms_app_config_t config = {fake_write, &fake, 100u};
    uint32_t tick;

    CHECK(bms_app_init(&app, &config, 0u) == BMS_APP_OK);
    fake.fail_next = 2u;
    CHECK(bms_app_tick(&app, 100u) == BMS_APP_E_IO);
    for (tick = 101u; tick < 200u; ++tick) {
        CHECK(bms_app_tick(&app, tick) == BMS_APP_OK);
    }
    CHECK(fake.calls == 2u);
    CHECK(bms_app_tick(&app, 200u) == BMS_APP_E_IO);
    CHECK(bms_app_tick(&app, 300u) == BMS_APP_OK);
    CHECK(fake.calls == 4u);
    CHECK(app.heartbeat_attempts == 3u);
    CHECK(app.heartbeats_sent == 1u);
    CHECK(app.write_errors == 2u);
    CHECK(strcmp((const char *)fake.last_line,
                 "\r\nBMS heartbeat seq=3 tick_ms=300\r\n") == 0);
    return 0;
}

/**
 * test_tick_wrap_and_output_bounds - 检查时基回绕和最大数字文本的长度
 *
 * 参数：无。
 * 返回：0 通过，1 失败。
 * 前提/限制：人工传入边界计数，覆盖单次合法 32 位时基回绕。
 * 基本用法：由 main() 顺序调用。
 */
static int test_tick_wrap_and_output_bounds(void)
{
    fake_uart_t fake = {0};
    bms_app_t app = {0};
    const bms_app_config_t config = {fake_write, &fake, 20u};

    CHECK(bms_app_init(&app, &config, UINT32_MAX - 9u) == BMS_APP_OK);
    CHECK(bms_app_tick(&app, 9u) == BMS_APP_OK);
    CHECK(fake.calls == 1u);
    CHECK(bms_app_tick(&app, 10u) == BMS_APP_OK);
    CHECK(fake.calls == 2u);
    CHECK(strcmp((const char *)fake.last_line,
                 "\r\nBMS heartbeat seq=1 tick_ms=10\r\n") == 0);

    CHECK(bms_app_init(&app, &config, UINT32_MAX - 20u) == BMS_APP_OK);
    app.heartbeat_attempts = UINT32_MAX - 1u;
    CHECK(bms_app_tick(&app, UINT32_MAX) == BMS_APP_OK);
    CHECK(strcmp((const char *)fake.last_line,
                 "\r\nBMS heartbeat seq=4294967295 tick_ms=4294967295\r\n") == 0);
    CHECK(fake.last_length < BMS_APP_LINE_CAPACITY);
    CHECK(fake.saw_invalid_buffer == 0);
    CHECK(bms_app_tick(&app, 19u) == BMS_APP_OK);
    CHECK(app.heartbeat_attempts == 0u);
    return 0;
}

/**
 * test_allowed_config_boundaries - 检查最小/最大合法周期和空用户上下文
 *
 * 参数：无。
 * 返回：0 通过，1 失败。
 * 前提/限制：空上下文由测试端口主动支持，不意味着所有 HAL 端口都接受 NULL。
 * 基本用法：由 main() 顺序调用。
 */
static int test_allowed_config_boundaries(void)
{
    bms_app_t app = {0};
    bms_app_config_t config = {null_context_write, NULL, 1u};

    CHECK(bms_app_init(&app, &config, 0u) == BMS_APP_OK);
    CHECK(bms_app_tick(&app, 1u) == BMS_APP_OK);
    CHECK(app.heartbeats_sent == 1u);
    config.heartbeat_period_ms = UINT32_C(0x7fffffff);
    CHECK(bms_app_init(&app, &config, 0u) == BMS_APP_OK);
    CHECK(bms_app_tick(&app, UINT32_C(0x7ffffffe)) == BMS_APP_OK);
    CHECK(app.heartbeat_attempts == 0u);
    CHECK(bms_app_tick(&app, UINT32_C(0x7fffffff)) == BMS_APP_OK);
    CHECK(app.heartbeats_sent == 1u);
    return 0;
}

/**
 * main - 运行 BMS app 应用的全部 PC 测试
 *
 * 参数：无。
 * 返回：0 表示 6 组用例全部通过；非零表示至少一项失败。
 * 前提/限制：在主机编译运行，不能代替 Cortex-M4 编译、HAL 实机或电气验收。
 * 基本用法：编译 test_bms_app.c 与 bms_app.c 后运行测试程序。
 */
int main(void)
{
    int failures = 0;

    failures += test_boot_and_schedule();
    failures += test_invalid_parameters_preserve_state();
    failures += test_boot_failure_recovers();
    failures += test_heartbeat_failure_is_rate_limited();
    failures += test_tick_wrap_and_output_bounds();
    failures += test_allowed_config_boundaries();
    if (failures != 0) {
        (void)fprintf(stderr, "BMS app: %d test group(s) failed.\n", failures);
        return 1;
    }
    (void)printf("BMS app: all 6 test groups passed.\n");
    return 0;
}
