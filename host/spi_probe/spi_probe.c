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

enum {
    EXCHANGE_TIMEOUT_MS = 500,
    RECOVERY_TIMEOUT_MS = 1500,
    SNAPSHOT_PERIOD_MS = 200,
    SIM_RESPONSE_HOLD_MS = 500
};

typedef struct {
    int spi_fd, lines_fd, selftest, phase;
    uint32_t speed;
    bms_service_t simulated_service;
    bms_measurement_t simulated_measurement;
    uint8_t simulated_response[128];
    uint64_t simulated_ms, simulated_response_ms;
} probe_io_t;

/** now_ms - 读取主机单调毫秒。
 * @io: 当前探针，自检使用进程内的虚拟毫秒数，实机使用 CLOCK_MONOTONIC。
 * 返回毫秒数。Linux 时钟读取失败时退出进程。Windows 只支持虚拟时钟。
 * 用法：传给 deadline 比较或计算两轮采样请求之间的间隔。
 */
static uint64_t now_ms(const probe_io_t *io)
{
    if (io->selftest) {
        return io->simulated_ms;
    }
#ifndef _WIN32
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) { perror("clock_gettime"); exit(1); }
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
#else
    return 0u; /* Windows 实机路径已在 open_devices() 拒绝。 */
#endif
}

/** pause_ms - 让轮询或采样节拍等待指定时间。
 * @io: 当前探针。@ms: 等待毫秒数。无返回值。
 * Linux 的 nanosleep 被信号中断时续等余下时间，自检只推进虚拟时间。
 * 用法：READY 未到时传 1，快照循环传本轮剩余的间隔。
 */
static void pause_ms(probe_io_t *io, uint32_t ms)
{
    if (io->selftest) {
        io->simulated_ms += ms;
        return;
    }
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
    if (io->selftest) {
        /* 软件端点只模拟 READY 电平和待取期限，真实 MCU 的恢复由假 HAL 用例单独验证。 */
        if (io->phase == 1 && now_ms(io) - io->simulated_response_ms >= SIM_RESPONSE_HOLD_MS) {
            io->phase = 0;
        }
        *req = io->phase == 0;
        *resp = io->phase == 1;
        return 0;
    }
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
        if (now_ms(io) >= deadline) {
            (void)fprintf(stderr, "READY timeout waiting for REQ=%d RESP=%d\n", req, resp);
            return -1;
        }
        if (levels(io, &actual_req, &actual_resp) != 0) { perror("GPIO GET_VALUES"); return -1; }
        if (actual_req == req && actual_resp == resp) { return 0; }
        pause_ms(io, 1u);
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
                                   (uint32_t)now_ms(io), io->simulated_response, 128u) != BMS_PROTO_OK) { return -1; }
            (void)memset(rx, 0, 128u);
            io->simulated_response_ms = now_ms(io);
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

/** exchange - 发请求、等待应答就绪，再读取或有意放弃应答。
 * @io: 已配置上下文。@request: status=0、payload 为空的请求。
 * @reply: 普通交换的输出对象。传 NULL 时跳过第二次片选，观察对端超时恢复。
 * 返回 0 表示普通应答通过匹配并恢复接收，或放弃后观察到重新接收。失败返回 -1。
 * 普通流程共用 500 ms 期限。放弃路径在看到 RESP_READY 后额外观察最多 1500 ms。
 * 用法：正常传 &reply，联调验证放弃响应时传 NULL。同步 ioctl 本身由控制器驱动超时。
 */
static int exchange(probe_io_t *io, const bms_frame_t *request, bms_frame_t *reply)
{
    uint8_t tx[128], rx[128], dummy[128] = {0};
    uint64_t deadline = now_ms(io) + EXCHANGE_TIMEOUT_MS;
    if (bms_protocol_encode(request, tx, sizeof tx) != BMS_PROTO_OK ||
        wait_ready(io, 1, 0, deadline) != 0) { return -1; }
    dump("TX request", tx);
    if (transfer(io, tx, rx) != 0) { return -1; }
    dump("RX request-phase ignored", rx);
    if (wait_ready(io, 0, 1, deadline) != 0) { return -1; }
    if (reply == NULL) {
        uint64_t observed_ms = now_ms(io);
        /* RESP_READY 已经观测到。等 REQ_READY 期间没有 SPI ioctl，也没有读响应的片选。 */
        if (wait_ready(io, 1, 0, observed_ms + RECOVERY_TIMEOUT_MS) != 0) { return -1; }
        (void)printf("abandon recovered seq=%" PRIu32 " wait_ms=%" PRIu64 "\n",
                     request->request_seq, now_ms(io) - observed_ms);
        return 0;
    }
    if (transfer(io, dummy, rx) != 0) { return -1; }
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
 * @argc: 参数数量。@argv: 参数文本；--help 列用途，--selftest 选内存模型，
 *         --abandon-once 在 HELLO 后放弃一次快照，再以原会话完成常规轮次。
 * 返回 0 完成，1 运行失败，2 参数错误。原始帧和汇总写 stdout，错误写 stderr。
 * 用法：spi_probe --selftest --count 100 --abandon-once。实机须提供设备和 GPIO 参数。
 */
int main(int argc, char **argv)
{
    probe_io_t io = {0};
    const char *spi = NULL, *chip = NULL;
    uint32_t req = UINT32_MAX, resp = UINT32_MAX, count = 1u, session = 0u;
    bms_frame_t request = {0}, reply;
    uint32_t completed = 0u, valid_samples = 0u;
    int result = 1, abandon_once = 0;
    io.spi_fd = -1; io.lines_fd = -1; io.speed = 100000u;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "--help") == 0) {
            (void)puts("spi_probe --spi DEV --gpiochip DEV --req-line N --resp-line N [--count 1..1000] [--speed 10000..100000] [--session NONZERO] [--abandon-once]\nspi_probe --selftest [--count 1..1000] [--abandon-once] (RAM only)");
            return 0;
        }
        if (strcmp(arg, "--selftest") == 0) { io.selftest = 1; continue; }
        if (strcmp(arg, "--abandon-once") == 0) { abandon_once = 1; continue; }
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
        if (spi != NULL || chip != NULL || req != UINT32_MAX || resp != UINT32_MAX) { return 2; }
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
    request.type = BMS_MSG_SNAPSHOT;
    if (abandon_once) {
        ++request.request_seq;
        if (exchange(&io, &request, NULL) != 0) { goto cleanup; }
    }
    for (uint32_t i = 0u; i < count; ++i) {
        uint64_t start_ms = now_ms(&io);
        uint32_t valid;
        ++request.request_seq;
        if (exchange(&io, &request, &reply) != 0) { goto cleanup; }
        ++completed;
        valid = bms_wire_get_u32(reply.payload + 4);
        if ((valid & BMS_VALID_VOLTAGE) != 0u) { ++valid_samples; }
        (void)printf("snapshot valid=%" PRIu32 " seq=%" PRIu32 " age_ms=%" PRIu32 " mv=%" PRIu32 "\n",
                     valid, bms_wire_get_u32(reply.payload + 8),
                     bms_wire_get_u32(reply.payload + 12), bms_wire_get_u32(reply.payload + 16));
        uint64_t elapsed_ms = now_ms(&io) - start_ms;
        if (i + 1u < count && elapsed_ms < SNAPSHOT_PERIOD_MS) {
            pause_ms(&io, (uint32_t)(SNAPSHOT_PERIOD_MS - elapsed_ms));
        }
    }
    request.type = BMS_MSG_STATUS;
    ++request.request_seq;
    if (exchange(&io, &request, &reply) != 0) { goto cleanup; }
    (void)printf("status rx_total=%" PRIu32 " decode_errors=%" PRIu32
                 " request_errors=%" PRIu32 " responses_encoded=%" PRIu32 "\n",
                 bms_wire_get_u32(reply.payload), bms_wire_get_u32(reply.payload + 4),
                 bms_wire_get_u32(reply.payload + 8), bms_wire_get_u32(reply.payload + 12));
    result = 0;
cleanup:
    (void)printf("summary snapshots=%" PRIu32 "/%" PRIu32 " valid=%" PRIu32 " result=%s\n",
                 completed, count, valid_samples, result == 0 ? "ok" : "failed");
#ifndef _WIN32
    if (io.lines_fd >= 0) { (void)close(io.lines_fd); }
    if (io.spi_fd >= 0) { (void)close(io.spi_fd); }
#endif
    return result;
}
