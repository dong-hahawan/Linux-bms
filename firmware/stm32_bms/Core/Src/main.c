/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "adc.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "bms_app.h"
#include "bms_adc_port.h"
#include "bms_service.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
/* 主循环独占应用对象；调试器可观察最近一次应用结果。 */
static bms_app_t g_bms_app;
static volatile bms_app_result_t g_bms_app_result;
static bms_measurement_t g_bms_measurement;
static bms_adc_port_t g_bms_adc_port = {&hadc1, 0U};
static volatile bms_measure_result_t g_bms_measure_result;
static uint32_t g_bms_last_report_ms;
static volatile uint32_t g_bms_report_errors;
/* 真实服务初始化后仍无会话，Day 04 由唯一 SPI 请求路径调用 handle。 */
static bms_service_t g_bms_service;
static volatile int g_bms_protocol_result;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */
/**
 * bms_uart_write() - 在有限时间内发送一条应用文本。
 * @context: 已初始化的 UART_HandleTypeDef 指针，不转移所有权。
 * @data: 调用期间有效的只读发送缓冲；本函数不会保留指针。
 * @length: 待发送字节数，范围为 1..BMS_MEASUREMENT_LINE_CAPACITY-1。
 * 返回：0 为整条发送成功，-1 为参数错误或 HAL 超时/发送失败。
 * 上下文：主循环，HAL tick 中断必须能够运行；禁止 ISR/关中断区调用。
 * 限制：HAL 失败可能已在线上发送部分字节；每条最多等待约 100 ms。
 * 基本用法：config.write = bms_uart_write; config.context = &huart2。
 */
static int bms_uart_write(void *context, const uint8_t *data, size_t length);
/**
 * bms_report_sample() - 输出最新采集状态，包括失败状态。
 * 参数：无，从主循环独占的 g_bms_measurement 读取完整状态。
 * 返回：0 为成功，-1 为格式化或串口发送失败。
 * 限制：主循环调用，每秒最多一次；文本为诊断格式，不是 SPI 协议。
 * 基本用法：到达报告周期后调用，失败时计数并等待下个周期。
 */
static int bms_report_sample(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static int bms_uart_write(void *context, const uint8_t *data, size_t length)
{
  UART_HandleTypeDef *uart = (UART_HandleTypeDef *)context;

  if (uart == NULL || data == NULL || length == 0U ||
      length >= BMS_MEASUREMENT_LINE_CAPACITY)
  {
    return -1;
  }

  /* HAL_UART_Transmit(handle, bytes, size, timeout_ms)：阻塞发送，100 ms 超时；
   * HAL_OK 才表示整段完成；长度已限制在 192 内，转 uint16_t 不会截断。 */
  return HAL_UART_Transmit(uart, data, (uint16_t)length, 100U) == HAL_OK ? 0 : -1;
}

static int bms_report_sample(void)
{
  char line[BMS_MEASUREMENT_LINE_CAPACITY];
  int length = bms_measurement_format(&g_bms_measurement.latest, line, sizeof line);
  if (length <= 0)
  {
    return -1;
  }
  return bms_uart_write(&huart2, (const uint8_t *)line, (size_t)length);
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */
  /* main(void) 无参数，正常运行不返回；先由下面的 HAL_Init 建立 HAL/SysTick 基础，
   * 再执行 CubeMX 生成的时钟及 GPIO/UART/ADC 初始化。配置仍由 .ioc 管理。 */
  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART2_UART_Init();
  MX_ADC1_Init();
  /* USER CODE BEGIN 2 */
  bms_app_config_t app_config = {bms_uart_write, &huart2, 1000U};
  /* 3300 mV 是暂定参考，未校准；按实际 VREF+/VDDA 核对后修改。 */
  bms_measure_config_t measure_config = {bms_adc_read, &g_bms_adc_port, 100U, 5U, 3300U, 0U};

  g_bms_app_result = bms_app_init(&g_bms_app, &app_config, HAL_GetTick());
  if (g_bms_app_result == BMS_APP_E_ARGUMENT)
  {
    Error_Handler();
  }
  /* 启动文本发送失败时对象仍已初始化，后续按周期继续尝试。 */
  g_bms_measure_result = bms_measurement_init(&g_bms_measurement, &measure_config, HAL_GetTick());
  if (g_bms_measure_result != BMS_MEASURE_OK)
  {
    Error_Handler();
  }
  g_bms_last_report_ms = HAL_GetTick() - 1000U;
  g_bms_protocol_result = bms_service_init(&g_bms_service);
  if (g_bms_protocol_result == BMS_PROTO_OK)
  {
    /* 自检使用独立临时会话，不会给真实服务偷偷建立 HELLO 会话。 */
    g_bms_protocol_result = bms_service_selftest();
  }
  if (g_bms_protocol_result != BMS_PROTO_OK)
  {
    Error_Handler();
  }
  {
    static const uint8_t message[] = "\r\nBMS protocol v3 selftest OK (RAM only)\r\n";
    /* sizeof(message)-1 去掉 C 字符串结尾的零字节，UART 只发送可见文本。 */
    if (bms_uart_write(&huart2, message, sizeof message - 1U) != 0)
    {
      ++g_bms_report_errors;
    }
  }
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    /* HAL_GetTick 返回启动后的 uint32_t 毫秒数；无符号差值处理一次正常回绕。 */
    uint32_t now_ms = HAL_GetTick();
    g_bms_measure_result = bms_measurement_tick(&g_bms_measurement, now_ms);
    if ((uint32_t)(now_ms - g_bms_last_report_ms) >= 1000U)
    {
      g_bms_last_report_ms = now_ms;
      if (bms_report_sample() != 0)
      {
        ++g_bms_report_errors;
      }
    }
    g_bms_app_result = bms_app_tick(&g_bms_app, HAL_GetTick());
    /* HAL_Delay 等待至少约 1 ms，依赖 SysTick 中断；不是精确采样定时器。 */
    HAL_Delay(1U);
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE2);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
