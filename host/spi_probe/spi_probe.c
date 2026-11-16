/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "bms_service.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/gpio.h>
#include <linux/spi/spidev.h>
#endif

typedef struct {
    int spi_fd, lines_fd, selftest, phase;
    uint32_t speed;
    bms_service_t simulated_service;
    bms_measurement_t simulated_measurement;
    uint8_t simulated_response[128];
} probe_io_t;

/** now_ms - 读取单调毫秒。无参数，返回毫秒数。
 * Linux 用 clock_gettime(CLOCK_MONOTONIC)，失败立即退出；Windows 仅用于无设备自检。
 * 用法：给整个两阶段交换建立一次期限，不因每次轮询重新计时。
 */
static uint64_t now_ms(void)
{
#ifndef _WIN32
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) { perror("clock_gettime"); exit(1); }
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
#else
    return (uint64_t)clock() * 1000u / CLOCKS_PER_SEC;
#endif
}

/** pause_ms - Linux 轮询等待。@ms: 毫秒数；无返回。
 * nanosleep 被信号中断时续等余下时间；Windows 自检不等待，不用于硬件计时。
 * 用法：GPIO 轮询每次暂停 1 ms；循环之间暂停 200 ms。
 */
static void pause_ms(uint32_t ms)
{
#ifndef _WIN32
    struct timespec delay = {(time_t)(ms / 1000u), (long)(ms % 1000u) * 1000000L};
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR) { }
#else
    (void)ms;
#endif
}

/** levels - 一次读取两个 READY，避免依赖必须观察到短下降沿。
 * @io: 已打开的上下文；@req/@resp: 非空输出指针。返回 0 成功，-1 IO 错误。
 * 自检返回内存模拟电平；真实设备用 GPIO v2 GET_VALUES，保持输入独占租约。
 */
static int levels(probe_io_t *io, int *req, int *resp)
{
    if (io->selftest) { *req = io->phase == 0; *resp = io->phase == 1; return 0; }
#ifndef _WIN32
    struct gpio_v2_line_values values = {0};
    values.mask = 3u;
    if (ioctl(io->lines_fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) { return -1; }
    *req = (values.bits & 1u) != 0u;
    *resp = (values.bits & 2u) != 0u;
    return 0;
#else
    return -1;
#endif
}

/** wait_ready - 在同一个总期限内等指定电平组合。
 * @io: 上下文；@req/@resp: 期望的 0/1；@deadline: now_ms 同源绝对毫秒。
 * 返回 0 成功，-1 IO/超时。只轮询电平，不忙重发、不重置期限。
 */
static int wait_ready(probe_io_t *io, int req, int resp, uint64_t deadline)
{
    for (;;) {
        int actual_req, actual_resp;
        if (now_ms() >= deadline) { (void)fprintf(stderr, "READY timeout\n"); return -1; }
        if (levels(io, &actual_req, &actual_resp) != 0) { perror("GPIO GET_VALUES"); return -1; }
        if (actual_req == req && actual_resp == resp) { return 0; }
        pause_ms(1u);
    }
}

/** transfer - 一次 CS 内恰好传输 128 字节，全双工收发。
 * @io: 已配置 Mode0/8bit 的上下文；@tx/@rx: 各 128 字节，调用返回前保持有效。
 * 返回 0 完整成功，-1 失败。SPI_IOC_MESSAGE(1) 为同步 ioctl，CS 在调用间释放。
 * 限制：用户态期限不能强制取消卡住的控制器 ioctl，仍依赖目标控制器超时。
 */
static int transfer(probe_io_t *io, const uint8_t *tx, uint8_t *rx)
{
    if (io->selftest) {
        if (io->phase == 0) {
            if (bms_service_handle(&io->simulated_service, tx, 128u, &io->simulated_measurement,
                                   0u, io->simulated_response, 128u) != BMS_PROTO_OK) { return -1; }
            (void)memset(rx, 0, 128u);
            io->phase = 1;
        } else {
            (void)memcpy(rx, io->simulated_response, 128u);
            io->phase = 0;
        }
        return 0;
    }
#ifndef _WIN32
    struct spi_ioc_transfer tr = {0};
    tr.tx_buf = (uint64_t)(uintptr_t)tx; tr.rx_buf = (uint64_t)(uintptr_t)rx;
    tr.len = 128u; tr.speed_hz = io->speed; tr.bits_per_word = 8u;
    int n = ioctl(io->spi_fd, SPI_IOC_MESSAGE(1), &tr);
    if (n < 0) { perror("SPI_IOC_MESSAGE"); return -1; }
    if (n != 128) { (void)fprintf(stderr, "SPI returned %d bytes, expected 128\n", n); return -1; }
    return 0;
#else
    return -1;
#endif
}

/** dump - 输出原始帧。@label: 固定标签；@wire: 128 字节只读数组；无返回。
 * printf 逐字节输出十六进制，重定向标准输出即可保留真实 TX/RX 证据。
 */
static void dump(const char *label, const uint8_t *wire)
{
    (void)printf("%s", label);
    for (size_t i = 0u; i < 128u; ++i) { (void)printf(" %02x", (unsigned int)wire[i]); }
    (void)putchar('\n');
}

/** exchange - 完成一个请求：等 RX_READY → 发请求 → 等 RESP_READY → 读响应。
 * @io: 已配置上下文；@request: status=0/空 payload 的请求；@reply: 非空输出对象。
 * 返回 0 表示响应匹配且线上 status=0，-1 为任何阶段失败；不自动重放请求。
 * 总期限 500 ms，最后等 MCU 重新接收。解码/匹配复用 MCU 同一份协议代码。
 */
static int exchange(probe_io_t *io, const bms_frame_t *request, bms_frame_t *reply)
{
    uint8_t tx[128], rx[128], dummy[128] = {0};
    uint64_t deadline = now_ms() + 500u;
    if (bms_protocol_encode(request, tx, sizeof tx) != BMS_PROTO_OK ||
        wait_ready(io, 1, 0, deadline) != 0) { return -1; }
    dump("TX request", tx);
    if (transfer(io, tx, rx) != 0) { return -1; }
    dump("RX request-phase ignored", rx);
    if (wait_ready(io, 0, 1, deadline) != 0 || transfer(io, dummy, rx) != 0) { return -1; }
    dump("RX response", rx);
    if (bms_protocol_decode(rx, sizeof rx, reply) != BMS_PROTO_OK ||
        bms_protocol_match_response(request, reply) != BMS_PROTO_OK || reply->status != 0u) {
        (void)fprintf(stderr, "response rejected (CRC/shape/session/sequence/status)\n");
        return -1;
    }
    return wait_ready(io, 1, 0, deadline);
}

/** number - 解析十进制/0x 无符号整数。
 * @text: 非空文本；@max: 最大允许值；@out: 成功输出，失败不改。
 * 返回 0 成功、-1 无效。strtoul 的 end/errno 同时检查，不接受负数和尾随字符。
 */
static int number(const char *text, uint32_t max, uint32_t *out)
{
    char *end;
    unsigned long value;
    if (text[0] == '-' || text[0] == '\0') { return -1; }
    errno = 0;
    value = strtoul(text, &end, 0);
    if (errno != 0 || *end != '\0' || value > max) { return -1; }
    *out = (uint32_t)value;
    return 0;
}

/** open_devices - 打开 Linux spidev 和两条 GPIO v2 输入租约。
 * @io: fd 初值 -1；@spi/@chip: 用户确认的设备路径；@req/@resp: 同 gpiochip 内偏移。
 * 返回 0 成功、-1 失败；已打开的 fd 留给 main 统一关闭，不切换 pinmux/驱动绑定。
 * 仅支持 Linux GPIO v2（内核 >=5.10）；旧 BSP 明确失败，不能假称通用 i.MX6ULL 支持。
 */
static int open_devices(probe_io_t *io, const char *spi, const char *chip, uint32_t req, uint32_t resp)
{
#ifndef _WIN32
    uint32_t mode = 0u;
    uint8_t bits = 8u;
    struct gpio_v2_line_request lines = {0};
    int chip_fd;
    io->spi_fd = open(spi, O_RDWR | O_CLOEXEC);
    if (io->spi_fd < 0) { perror("open spidev"); return -1; }
    if (ioctl(io->spi_fd, SPI_IOC_WR_MODE32, &mode) < 0 ||
        ioctl(io->spi_fd, SPI_IOC_WR_BITS_PER_WORD, &bits) < 0 ||
        ioctl(io->spi_fd, SPI_IOC_WR_MAX_SPEED_HZ, &io->speed) < 0 ||
        ioctl(io->spi_fd, SPI_IOC_RD_MODE32, &mode) < 0 ||
        ioctl(io->spi_fd, SPI_IOC_RD_BITS_PER_WORD, &bits) < 0 || mode != 0u || bits != 8u) {
        (void)fprintf(stderr, "Mode0/8bit configuration failed or readback differs\n"); return -1;
    }
    chip_fd = open(chip, O_RDONLY | O_CLOEXEC);
    if (chip_fd < 0) { perror("open gpiochip"); return -1; }
    lines.offsets[0] = req; lines.offsets[1] = resp; lines.num_lines = 2u;
    lines.config.flags = GPIO_V2_LINE_FLAG_INPUT;
    (void)snprintf(lines.consumer, sizeof lines.consumer, "%s", "bms-spi-probe");
    if (ioctl(chip_fd, GPIO_V2_GET_LINE_IOCTL, &lines) < 0) {
        perror("GPIO v2 request (requires matching BSP, free input lines)");
        (void)close(chip_fd); return -1;
    }
    (void)close(chip_fd); /* lines.fd 仍持有两条输入线的租约。 */
    io->lines_fd = lines.fd;
    return 0;
#else
    (void)io; (void)spi; (void)chip; (void)req; (void)resp;
    (void)fprintf(stderr, "Real device mode requires Linux.\n"); return -1;
#endif
}

/** main - 主机诊断工具入口。
 * @argc/@argv: CLI 参数；--help 列用途，--selftest 仅内存模拟，真实模式必须显式给设备和 GPIO。
 * 返回：0 完成；1 运行失败；2 参数错误。无 sudo、无 GPIO 输出、无驱动绑定修改。
 * 原始帧写 stdout，错误写 stderr；成功响应仍须按 valid_bits 判断测量有效性。
 */
int main(int argc, char **argv)
{
    probe_io_t io = {0};
    const char *spi = NULL, *chip = NULL;
    uint32_t req = UINT32_MAX, resp = UINT32_MAX, count = 1u, session = 0u;
    bms_frame_t request = {0}, reply;
    int result = 1;
    io.spi_fd = -1; io.lines_fd = -1; io.speed = 100000u;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "--help") == 0) {
            (void)puts("spi_probe --spi DEV --gpiochip DEV --req-line N --resp-line N [--count 1..1000] [--speed 10000..100000] [--session NONZERO]\nspi_probe --selftest (RAM only; no device)");
            return 0;
        }
        if (strcmp(arg, "--selftest") == 0 && argc == 2) { io.selftest = 1; break; }
        if (i + 1 >= argc) { return 2; }
        ++i;
        if (strcmp(arg, "--spi") == 0) { spi = argv[i]; }
        else if (strcmp(arg, "--gpiochip") == 0) { chip = argv[i]; }
        else if (strcmp(arg, "--req-line") == 0) { if (number(argv[i], UINT32_MAX - 1u, &req)) { return 2; } }
        else if (strcmp(arg, "--resp-line") == 0) { if (number(argv[i], UINT32_MAX - 1u, &resp)) { return 2; } }
        else if (strcmp(arg, "--count") == 0) { if (number(argv[i], 1000u, &count) || count == 0u) { return 2; } }
        else if (strcmp(arg, "--speed") == 0) { if (number(argv[i], 100000u, &io.speed) || io.speed < 10000u) { return 2; } }
        else if (strcmp(arg, "--session") == 0) { if (number(argv[i], UINT32_MAX, &session) || session == 0u) { return 2; } }
        else { return 2; }
    }
    if (io.selftest) {
        (void)puts("RAM SELFTEST: no SPI/GPIO hardware, sample is NOT_READY");
        (void)bms_service_init(&io.simulated_service);
        io.simulated_measurement.initialized = 1u;
        io.simulated_measurement.config.period_ms = 100u;
        io.simulated_measurement.latest.source = BMS_SOURCE_ADC1_PA0;
        io.simulated_measurement.latest.result = BMS_MEASURE_E_NOT_READY;
        session = UINT32_C(0x11223344);
    } else {
        if (spi == NULL || chip == NULL || req == UINT32_MAX || resp == UINT32_MAX || req == resp) { return 2; }
        if (open_devices(&io, spi, chip, req, resp) != 0) { goto cleanup; }
#ifndef _WIN32
        if (session == 0u) {
            int random_fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
            if (random_fd < 0) { perror("urandom"); goto cleanup; }
            ssize_t n = read(random_fd, &session, sizeof session);
            (void)close(random_fd);
            if (n != (ssize_t)sizeof session) { perror("read session"); goto cleanup; }
            if (session == 0u) { session = 1u; }
        }
#endif
    }
    request.type = BMS_MSG_HELLO; request.request_seq = 1u; request.session_id = session;
    if (exchange(&io, &request, &reply) != 0) { goto cleanup; }
    for (uint32_t i = 0u; i < count; ++i) {
        request.type = BMS_MSG_SNAPSHOT; ++request.request_seq;
        if (exchange(&io, &request, &reply) != 0) { goto cleanup; }
        (void)printf("snapshot valid=%" PRIu32 " seq=%" PRIu32 " age_ms=%" PRIu32 " mv=%" PRIu32 "\n",
                     bms_wire_get_u32(reply.payload + 4), bms_wire_get_u32(reply.payload + 8),
                     bms_wire_get_u32(reply.payload + 12), bms_wire_get_u32(reply.payload + 16));
        if (i + 1u < count) { pause_ms(200u); }
    }
    result = 0;
cleanup:
#ifndef _WIN32
    if (io.lines_fd >= 0) { (void)close(io.lines_fd); }
    if (io.spi_fd >= 0) { (void)close(io.spi_fd); }
#endif
    return result;
}
