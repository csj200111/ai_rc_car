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

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
typedef enum
{
  ULTRA_NOT_READY = 0,
  ULTRA_OK = 1,
  ULTRA_ECHO_HIGH = 2,
  ULTRA_NO_RISE = 3,
  ULTRA_NO_FALL = 4,
  ULTRA_BAD_EDGES = 5,
  ULTRA_OUT_OF_RANGE = 6
} UltraStatus;

typedef struct
{
  UltraStatus status;
  uint32_t echo_us;
  uint32_t distance_mm;
} UltraResult;
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define ULTRA_TIMEOUT_MS 30U
#define ULTRA_INTERVAL_MS 100U
#define ULTRA_CAPTURE_FLAGS (TIM_FLAG_CC1 | TIM_FLAG_CC2 | TIM_FLAG_CC1OF | TIM_FLAG_CC2OF)
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
TIM_HandleTypeDef htim4;

/* USER CODE BEGIN PV */
/* Main-loop writer only. Observe after Ultra_Publish(), or use Live Expressions.
 * An invalid sample always has distance_mm = 0; zero is NOT a valid distance. */
volatile UltraStatus ultra_status = ULTRA_NOT_READY;
volatile uint32_t ultra_echo_us = 0U;
volatile uint32_t ultra_distance_mm = 0U;
volatile uint32_t ultra_sample_count = 0U;
volatile uint32_t ultra_valid_count = 0U;
volatile uint32_t ultra_timeout_count = 0U;
volatile uint32_t ultra_updated_ms = 0U;
volatile uint32_t ultra_fatal_error = 0U;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_TIM4_Init(void);
/* USER CODE BEGIN PFP */
static UltraResult Ultra_Measure(void);
static void Ultra_Publish(UltraResult result);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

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
  MX_TIM4_Init();
  /* USER CODE BEGIN 2 */
  /* HSI 8 MHz / (PSC + 1 = 8) gives one timer tick per microsecond. */
  if ((HAL_RCC_GetHCLKFreq() != 8000000U) ||
      (HAL_RCC_GetPCLK1Freq() != 8000000U))
  {
    Error_Handler();
  }
  __HAL_AFIO_REMAP_TIM4_DISABLE(); /* PB6 = TI1, no PB7 connection required. */
  __HAL_DBGMCU_FREEZE_TIM4();
  if ((HAL_TIM_IC_Start(&htim4, TIM_CHANNEL_1) != HAL_OK) ||
      (HAL_TIM_IC_Start(&htim4, TIM_CHANNEL_2) != HAL_OK))
  {
    Error_Handler();
  }
  HAL_Delay(100U);
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    Ultra_Publish(Ultra_Measure());
    /* A breakpoint on this line observes a completed, consistent sample.
     * Do not single-step while the trigger or Echo pulse is in progress. */
    HAL_Delay(ULTRA_INTERVAL_MS);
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

/**
  * @brief TIM4 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM4_Init(void)
{
  /* USER CODE BEGIN TIM4_Init 0 */
  /* USER CODE END TIM4_Init 0 */
  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};
  /* USER CODE BEGIN TIM4_Init 1 */
  /* USER CODE END TIM4_Init 1 */

  htim4.Instance = TIM4;
  htim4.Init.Prescaler = 7;
  htim4.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim4.Init.Period = 65535;
  htim4.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim4.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim4) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim4, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim4, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM4_Init 2 */
  /* Both captures use PB6/TI1: CH1 rising (direct), CH2 falling (indirect).
   * Hardware latches both edges; there is no polarity-switch ISR race.
   * CubeMX owns the base timer; this USER section owns input capture. */
  TIM_IC_InitTypeDef capture = {0};
  if (HAL_TIM_IC_Init(&htim4) != HAL_OK)
  {
    Error_Handler();
  }
  capture.ICPolarity = TIM_INPUTCHANNELPOLARITY_RISING;
  capture.ICSelection = TIM_ICSELECTION_DIRECTTI;
  capture.ICPrescaler = TIM_ICPSC_DIV1;
  capture.ICFilter = 0;
  if (HAL_TIM_IC_ConfigChannel(&htim4, &capture, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  capture.ICPolarity = TIM_INPUTCHANNELPOLARITY_FALLING;
  capture.ICSelection = TIM_ICSELECTION_INDIRECTTI;
  if (HAL_TIM_IC_ConfigChannel(&htim4, &capture, TIM_CHANNEL_2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE END TIM4_Init 2 */
}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /* Keep Trigger low before switching PB5 to output. */
  HAL_GPIO_WritePin(GPIOB, ULTRA_TRIG_Pin, GPIO_PIN_RESET);
  GPIO_InitStruct.Pin = ULTRA_TRIG_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* STM32F1 timer input capture uses the GPIO input configuration. */
  GPIO_InitStruct.Pin = ULTRA_ECHO_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* IR signals may remain connected, but ADC measurement is a later step. */
  GPIO_InitStruct.Pin = GPIO_PIN_0 | GPIO_PIN_1;
  GPIO_InitStruct.Mode = GPIO_MODE_ANALOG;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */
static UltraResult Ultra_Measure(void)
{
  UltraResult result = {ULTRA_NOT_READY, 0U, 0U};
  uint32_t started_ms;
  uint16_t trigger_start;
  uint16_t rise;
  uint16_t fall;

  if (HAL_GPIO_ReadPin(GPIOB, ULTRA_ECHO_Pin) != GPIO_PIN_RESET)
  {
    result.status = ULTRA_ECHO_HIGH;
    return result;
  }

  __HAL_TIM_CLEAR_FLAG(&htim4, ULTRA_CAPTURE_FLAGS);
  started_ms = HAL_GetTick();
  HAL_GPIO_WritePin(GPIOB, ULTRA_TRIG_Pin, GPIO_PIN_SET);
  trigger_start = (uint16_t)__HAL_TIM_GET_COUNTER(&htim4);
  while ((uint16_t)((uint16_t)__HAL_TIM_GET_COUNTER(&htim4) - trigger_start) < 12U)
  {
    /* At least 10 us High; interrupts may only lengthen this pulse. */
  }
  HAL_GPIO_WritePin(GPIOB, ULTRA_TRIG_Pin, GPIO_PIN_RESET);

  while (__HAL_TIM_GET_FLAG(&htim4, TIM_FLAG_CC1) == RESET)
  {
    if ((HAL_GetTick() - started_ms) >= ULTRA_TIMEOUT_MS)
    {
      result.status = ULTRA_NO_RISE;
      return result;
    }
  }
  rise = (uint16_t)HAL_TIM_ReadCapturedValue(&htim4, TIM_CHANNEL_1);

  while (__HAL_TIM_GET_FLAG(&htim4, TIM_FLAG_CC2) == RESET)
  {
    if ((HAL_GetTick() - started_ms) >= ULTRA_TIMEOUT_MS)
    {
      result.status = ULTRA_NO_FALL;
      return result;
    }
  }
  fall = (uint16_t)HAL_TIM_ReadCapturedValue(&htim4, TIM_CHANNEL_2);
  if ((__HAL_TIM_GET_FLAG(&htim4, TIM_FLAG_CC1) != RESET) ||
      (__HAL_TIM_GET_FLAG(&htim4, TIM_FLAG_CC1OF) != RESET) ||
      (__HAL_TIM_GET_FLAG(&htim4, TIM_FLAG_CC2OF) != RESET) ||
      (HAL_GPIO_ReadPin(GPIOB, ULTRA_ECHO_Pin) != GPIO_PIN_RESET))
  {
    result.status = ULTRA_BAD_EDGES;
    return result;
  }

  /* Unsigned 16-bit subtraction also handles one counter wrap. */
  result.echo_us = (uint16_t)(fall - rise);
  if ((result.echo_us < 116U) || (result.echo_us > 23200U))
  {
    result.status = ULTRA_OUT_OF_RANGE;
    return result;
  }
  /* HC-SR04 nominal conversion: us / 58 = cm. No temperature correction. */
  result.distance_mm = (result.echo_us * 10U + 29U) / 58U;
  result.status = ULTRA_OK;
  return result;
}

static void Ultra_Publish(UltraResult result)
{
  ultra_status = result.status;
  ultra_echo_us = result.echo_us;
  ultra_distance_mm = result.distance_mm;
  if (result.status == ULTRA_OK)
  {
    ultra_valid_count++;
  }
  if ((result.status == ULTRA_NO_RISE) || (result.status == ULTRA_NO_FALL))
  {
    ultra_timeout_count++;
  }
  ultra_updated_ms = HAL_GetTick();
  ultra_sample_count++;
}
/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  ultra_fatal_error = 1U;
  __HAL_RCC_GPIOB_CLK_ENABLE();
  HAL_GPIO_WritePin(GPIOB, ULTRA_TRIG_Pin, GPIO_PIN_RESET);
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
