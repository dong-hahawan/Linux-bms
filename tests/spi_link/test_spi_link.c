/* SPDX-License-Identifier: MIT */
#include "bms_spi_link.h"
#include "bms_runtime.h"
#include "bms_service.h"
#include "spi.h"
#include "gpio.h"
#include "usart.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { (void)fprintf(stderr,"%s:%d: %s\n",__func__,__LINE__,#x); return 1; } } while(0)
SPI_HandleTypeDef hspi2;
UART_HandleTypeDef huart2;
ADC_HandleTypeDef hadc1;
static uint8_t *armed_rx, *armed_tx;
static int cs_low, req, resp, arm_failure, invalid_arm;
static int irq_enabled, pending_error, inject_error;
static int hold_txe;
static uint32_t spi_arms;
static uint32_t ticks, adc_calls, uart_calls;
static char uart_line[192];

void fake_spi_reset(void) { hspi2.flags=0u; hspi2.RxXferCount=0u; armed_rx=NULL; armed_tx=NULL; }
void HAL_NVIC_DisableIRQ(int irq) { (void)irq; irq_enabled=0; }
void HAL_NVIC_EnableIRQ(int irq)
{
    (void)irq; irq_enabled=1;
    if(pending_error) {pending_error=0; HAL_SPI_ErrorCallback(&hspi2);}
    if(!hold_txe && armed_tx!=NULL && hspi2.TxXferCount==128u) {
        if(req || resp) {invalid_arm=1;}
        hspi2.TxXferCount=127u; /* 模拟 TXE 在 READY 前预装首字节。 */
    }
}
void HAL_NVIC_ClearPendingIRQ(int irq) { (void)irq; pending_error=0; }
void MX_SPI2_Init(void) { hspi2.State=1u; HAL_NVIC_EnableIRQ(SPI2_IRQn); }
HAL_StatusTypeDef HAL_SPI_TransmitReceive_IT(SPI_HandleTypeDef *h,uint8_t *tx,uint8_t *rx,uint16_t size)
{
    ++spi_arms;
    if(req || resp || size!=128u) { invalid_arm=1; }
    if(arm_failure) { return HAL_ERROR; }
    armed_tx=tx; armed_rx=rx; h->RxXferCount=size; h->TxXferCount=size;
    if(inject_error) {
        inject_error=0;
        if(irq_enabled) {HAL_SPI_ErrorCallback(h);} else {pending_error=1;}
    }
    return HAL_OK;
}
void HAL_GPIO_WritePin(void *port,uint16_t pin,GPIO_PinState value)
{ (void)port; if(pin==GPIO_PIN_0) {req=value!=0;} else {resp=value!=0;} }
GPIO_PinState HAL_GPIO_ReadPin(void *port,uint16_t pin)
{ (void)port; (void)pin; return cs_low ? GPIO_PIN_RESET : GPIO_PIN_SET; }
uint32_t HAL_GetTick(void) { return ticks; }
HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef *h,const uint8_t *data,uint16_t length,uint32_t timeout)
{
    (void)h; (void)timeout; ++uart_calls;
    if(length>=sizeof uart_line) {return HAL_ERROR;}
    /* memcpy 复制精确字节数，额外补零只用于测试字符串检查。 */
    (void)memcpy(uart_line,data,length); uart_line[length]='\0'; return HAL_OK;
}
HAL_StatusTypeDef HAL_ADC_Start(ADC_HandleTypeDef *h) { (void)h; ++adc_calls; return HAL_OK; }
HAL_StatusTypeDef HAL_ADC_PollForConversion(ADC_HandleTypeDef *h,uint32_t timeout)
{ (void)h; (void)timeout; return HAL_OK; }
uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *h) { (void)h; return 2048u; }
HAL_StatusTypeDef HAL_ADC_Stop(ADC_HandleTypeDef *h) { (void)h; return HAL_OK; }

/** reset_test - 重置假外设和应用端点。无参数、无返回；无实际 GPIO/SPI 访问。
 * memset 清测试句柄；真实模块仍通过同一个 init/poll 接口运行。
 */
static void reset_test(void)
{
    (void)memset(&hspi2,0,sizeof hspi2); cs_low=0; req=0; resp=0;
    arm_failure=0; invalid_arm=0; irq_enabled=0; pending_error=0; inject_error=0;
    hold_txe=0; spi_arms=0u;
    ticks=0u; adc_calls=0u; uart_calls=0u;
    bms_spi_link_init();
}

/** fixture - 构造“尚未采样”对象。@m: 非空输出；无返回；不是模拟有效实测。
 * 用于只测握手/协议流程，禁止当作实际 ADC 结果。
 */
static void fixture(bms_measurement_t *m)
{
    bms_measurement_t next={0}; next.initialized=1u; next.config.period_ms=100u;
    next.latest.result=BMS_MEASURE_E_NOT_READY; *m=next;
}

/** advance - 模拟主循环连续两次推进。@m: 只读样本；@now: 测试 tick；无返回。
 * 不读私有状态，只给 IRQ 预装与随后 READY 发布各一次轮询机会。
 */
static void advance(const bms_measurement_t *m,uint32_t now)
{
    (void)bms_spi_link_poll(m,now);
    (void)bms_spi_link_poll(m,now);
}

/** clock_bytes - 模拟传入 n 个时钟字节。@wire: 至少 n 字节，@n: 0..128。
 * 无返回；更新 HAL 剩余计数，恰收满时触发真实模块定义的 HAL 完成回调。
 */
static void clock_bytes(const uint8_t *wire,uint16_t n)
{
    (void)memcpy(armed_rx,wire,n); hspi2.RxXferCount=(uint16_t)(128u-n);
    if(n==128u) { HAL_SPI_TxRxCpltCallback(&hspi2); }
}

/** test_roundtrip - 端到端 HELLO，验证完整 RX 装载后 READY 才高、响应冻结和二阶段。
 * 无参数；返回 0 通过/1 失败；fake HAL 不验证真实 CS/IRQ 时序。
 */
static int test_roundtrip(void)
{
    bms_measurement_t m; bms_frame_t f={0},reply; uint8_t wire[128],saved[128];
    fixture(&m); reset_test();
    CHECK(req==0 && resp==0);
    CHECK(bms_spi_link_poll(&m,0u)==0 && req==0 && resp==0 && armed_rx!=NULL);
    CHECK(bms_spi_link_poll(&m,0u)==1 && req==1 && resp==0);
    CHECK(bms_spi_link_poll(&m,60000u)==1 && req==1); /* 空闲不因长时间无请求超时。 */
    f.type=1u; f.session_id=123u; f.request_seq=1u;
    CHECK(bms_protocol_encode(&f,wire,128u)==0);
    cs_low=1; advance(&m,60001u); CHECK(req==0 && resp==0);
    clock_bytes(wire,128u); advance(&m,60002u); CHECK(resp==0); /* CS 未释放。 */
    cs_low=0; advance(&m,60003u); CHECK(req==0 && resp==1);
    CHECK(bms_protocol_decode(armed_tx,128u,&reply)==0 && reply.type==0x81u);
    (void)memcpy(saved,armed_tx,128u); m.latest.sample_seq=77u;
    advance(&m,60004u); CHECK(memcmp(saved,armed_tx,128u)==0);
    cs_low=1; clock_bytes(wire,128u); cs_low=0;
    advance(&m,60005u); CHECK(req==1 && resp==0 && invalid_arm==0);
    return 0;
}

/** test_recovery - 检查短帧、超时、CS 持续低、错误回调、装载失败及恢复。
 * 无参数；返回 0/1。只通过输入事件、READY 与响应观察结果，不窥探私有 state。
 */
static int test_recovery(void)
{
    bms_measurement_t m; bms_frame_t f={0}; uint8_t wire[128];
    fixture(&m); f.type=1u; f.session_id=1u; CHECK(bms_protocol_encode(&f,wire,128u)==0);
    reset_test(); advance(&m,0u); cs_low=1;
    advance(&m,1u); clock_bytes(wire,10u); cs_low=0;
    advance(&m,2u); CHECK(req==0 && resp==0);
    advance(&m,3u); CHECK(req==1);
    cs_low=1; advance(&m,4u);
    advance(&m,504u); CHECK(req==0 && resp==0);
    advance(&m,900u); CHECK(req==0); /* 未释放 CS 不重装。 */
    cs_low=0; advance(&m,901u); CHECK(req==1);
    HAL_SPI_ErrorCallback(&hspi2); CHECK(req==0);
    advance(&m,902u); advance(&m,903u); CHECK(req==1);
    reset_test(); arm_failure=1; advance(&m,0u); CHECK(req==0 && resp==0);
    arm_failure=0; advance(&m,1u); CHECK(req==1);
    reset_test(); inject_error=1;
    advance(&m,0u); CHECK(req==0 && resp==0); /* IRQ 在装载期到达，不误报 READY。 */
    advance(&m,1u); advance(&m,2u); CHECK(req==1);
    clock_bytes(wire,128u); advance(&m,UINT32_MAX-100u); CHECK(resp==1);
    advance(&m,398u); CHECK(resp==1);
    advance(&m,399u); CHECK(resp==0 && req==0);
    advance(&m,400u); CHECK(req==1);
    return 0;
}

/** test_bad_frames - 坏 CRC 不生成响应，额外 RXNE/OVR 导向恢复。
 * 无参数；返回 0/1。无法模拟 HAL 内部吞掉额外时钟，物理过长帧仍待实测。
 */
static int test_bad_frames(void)
{
    bms_measurement_t m; bms_frame_t f={0}; uint8_t wire[128];
    fixture(&m); reset_test(); f.type=1u; f.session_id=1u;
    CHECK(bms_protocol_encode(&f,wire,128u)==0);
    wire[20]^=1u; advance(&m,0u); clock_bytes(wire,128u);
    advance(&m,1u); CHECK(req==1 && resp==0);
    wire[20]^=1u; clock_bytes(wire,128u); hspi2.flags=SPI_FLAG_RXNE;
    advance(&m,2u); CHECK(req==0 && resp==0);
    advance(&m,3u); CHECK(req==1);
    return 0;
}

/** test_unclocked_request - 验证首字节预装超时与零字节片选的恢复。
 * 无参数。返回 0 通过、1 失败。TXE 和 NSS 由假 HAL 驱动，时间为测试 tick。
 * 用法：从 main 运行，观察 READY 和重新装载次数。
 */
static int test_unclocked_request(void)
{
    bms_measurement_t measurement;
    fixture(&measurement);
    reset_test();
    hold_txe = 1;
    advance(&measurement, 0u);
    advance(&measurement, 499u);
    CHECK(spi_arms == 1u && req == 0 && resp == 0);
    advance(&measurement, 500u);
    CHECK(spi_arms == 2u && req == 0 && resp == 0);
    hold_txe = 0;
    HAL_NVIC_EnableIRQ(SPI2_IRQn);
    advance(&measurement, 501u);
    CHECK(req == 1 && resp == 0);

    /* 主机拉低再释放片选，中间没有给 SCK。MCU 已在一次 poll 中看到低电平。 */
    cs_low = 1;
    advance(&measurement, 502u);
    CHECK(req == 0 && resp == 0);
    cs_low = 0;
    advance(&measurement, 503u);
    advance(&measurement, 504u);
    CHECK(spi_arms == 3u && req == 1 && resp == 0);
    return 0;
}

/** model_request - 模拟一次请求片选并停在已装载、未读取的应答阶段。
 * @measurement: 当前只读采样状态。@request: 待编码请求。@now: 模型内毫秒数。
 * 返回 0 已观察到 RESP_READY、1 检查失败。要求入口 REQ_READY，调用者决定是否读回。
 * 用法：构造 HELLO 或 SNAPSHOT 后调用，随后可读取 armed_tx 或推进超时。
 */
static int model_request(const bms_measurement_t *measurement, const bms_frame_t *request, uint32_t now)
{
    uint8_t wire[BMS_FRAME_SIZE];
    CHECK(req == 1 && resp == 0);
    CHECK(bms_protocol_encode(request, wire, sizeof wire) == BMS_PROTO_OK);
    cs_low = 1;
    advance(measurement, now);
    clock_bytes(wire, BMS_FRAME_SIZE);
    cs_low = 0;
    advance(measurement, now);
    CHECK(req == 0 && resp == 1);
    return 0;
}

/** model_read - 模拟另一次片选读取应答并检查完整帧。
 * @measurement: 当前采样状态。@request: 用来核对编号与会话的原请求。
 * @reply: 解码输出。@now: 模型毫秒数。返回 0 正常、1 失败。
 * 用法：model_request 成功后调用，模拟主机用 128 个零字节提供读响应时钟。
 */
static int model_read(const bms_measurement_t *measurement, const bms_frame_t *request,
                      bms_frame_t *reply, uint32_t now)
{
    const uint8_t dummy[BMS_FRAME_SIZE] = {0};
    CHECK(req == 0 && resp == 1);
    CHECK(bms_protocol_decode(armed_tx, BMS_FRAME_SIZE, reply) == BMS_PROTO_OK);
    CHECK(bms_protocol_match_response(request, reply) == BMS_PROTO_OK && reply->status == 0u);
    cs_low = 1;
    clock_bytes(dummy, BMS_FRAME_SIZE);
    cs_low = 0;
    advance(measurement, now);
    CHECK(req == 1 && resp == 0);
    return 0;
}

/** test_burst_after_abandon - HELLO 后放弃一个响应，再用同一会话完成 100 个请求。
 * 无参数。返回 0 通过、1 失败。检查期限边界、有效样本和会话/计数连续性。
 * 用法：PC 假 HAL 回归，不连接实际 SPI 外设。
 */
static int test_burst_after_abandon(void)
{
    bms_measurement_t measurement;
    bms_frame_t request = {0}, reply;
    fixture(&measurement);
    reset_test();
    advance(&measurement, 0u);
    request.type = BMS_MSG_HELLO;
    request.request_seq = 1u;
    request.session_id = 123u;
    CHECK(model_request(&measurement, &request, 1u) == 0);
    CHECK(model_read(&measurement, &request, &reply, 2u) == 0);

    request.type = BMS_MSG_SNAPSHOT;
    ++request.request_seq;
    CHECK(model_request(&measurement, &request, 3u) == 0);
    advance(&measurement, 502u);
    CHECK(req == 0 && resp == 1);
    advance(&measurement, 503u);
    advance(&measurement, 504u);
    CHECK(req == 1 && resp == 0);

    measurement.latest.result = BMS_MEASURE_OK;
    measurement.latest.source = BMS_SOURCE_ADC1_PA0;
    measurement.latest.valid_bits = BMS_VALID_VOLTAGE;
    measurement.latest.millivolts = 1650u;
    measurement.latest.raw = 2048u;
    measurement.latest.reference_mv = 3300u;
    for (uint32_t i = 0u; i < 100u; ++i) {
        uint32_t now = 505u + 200u * i;
        ++request.request_seq;
        measurement.latest.sample_seq = i + 1u;
        measurement.latest.sampled_ms = now;
        CHECK(model_request(&measurement, &request, now) == 0);
        CHECK(model_read(&measurement, &request, &reply, now + 1u) == 0);
        CHECK(bms_wire_get_u32(reply.payload + 4) == BMS_VALID_VOLTAGE);
        CHECK(bms_wire_get_u32(reply.payload + 8) == i + 1u);
        CHECK(bms_wire_get_u32(reply.payload + 16) == 1650u);
    }
    request.type = BMS_MSG_STATUS;
    ++request.request_seq;
    CHECK(model_request(&measurement, &request, 20505u) == 0);
    CHECK(model_read(&measurement, &request, &reply, 20506u) == 0);
    /* HELLO + 放弃的一次 + 100 快照 + STATUS。已编码也包含放弃的响应。 */
    CHECK(bms_wire_get_u32(reply.payload) == 103u);
    CHECK(bms_wire_get_u32(reply.payload + 12) == 103u);
    return 0;
}

/** test_runtime - 通过真实运行入口验证启动、采样及单条周期报告，无独立心跳。
 * 无参数；返回 0/1；UART/ADC 为可记录的假外设，不证明硬件正确。
 */
static int test_runtime(void)
{
    reset_test(); CHECK(bms_runtime_init()==0); CHECK(strstr(uart_line,"Day04")!=NULL);
    bms_runtime_poll(); bms_runtime_poll(); CHECK(adc_calls==1u);
    CHECK(strstr(uart_line,"BMS sample")!=NULL && strstr(uart_line,"heartbeat")==NULL);
    ticks=99u; bms_runtime_poll(); CHECK(adc_calls==1u);
    ticks=100u; bms_runtime_poll(); CHECK(adc_calls==2u);
    return 0;
}

/** 测试入口，无参数。六组成功返回 0，否则 1。只运行 PC 软件模型。 */
int main(void)
{
    if (test_roundtrip() || test_recovery() || test_bad_frames() || test_unclocked_request() ||
        test_burst_after_abandon() || test_runtime()) {
        return 1;
    }
    (void)puts("SPI link/runtime: all 6 groups passed (fake HAL, 100 snapshots after abandonment).");
    return 0;
}
