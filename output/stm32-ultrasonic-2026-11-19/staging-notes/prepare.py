from pathlib import Path
import hashlib
import json
import re

root = Path(__file__).parent / 'project'
files = ['Core/Src/main.c', 'Core/Src/stm32f1xx_hal_msp.c',
         'Core/Inc/main.h', 'RC_Car_F103RB.ioc']
manifest = {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in files}
(root.parent / 'original-hashes.json').write_text(json.dumps(manifest, indent=2))

def read(name):
    return (root / name).read_bytes().decode('utf-8').replace('\r\n', '\n')

def write(name, content):
    (root / name).write_bytes(content.replace('\n', '\r\n').encode('utf-8'))

def user(text, section, content):
    pattern = r'(/\* USER CODE BEGIN ' + re.escape(section) + r' \*/).*?(/\* USER CODE END ' + re.escape(section) + r' \*/)'
    text, count = re.subn(pattern, lambda m: m[1] + '\n' + content.strip('\n') + '\n  ' + m[2] if section in ['2', '3', 'TIM4_Init 2', 'Error_Handler_Debug'] else m[1] + '\n' + content.strip('\n') + '\n' + m[2], text, flags=re.S)
    assert count == 1, section
    return text

main = read('Core/Src/main.c').replace('htim3', 'htim4').replace('TIM3', 'TIM4')
main = user(main, 'PTD', '''typedef enum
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
} UltraResult;''')
main = user(main, 'PD', '''#define ULTRA_TIMEOUT_MS 30U
#define ULTRA_INTERVAL_MS 100U
#define ULTRA_CAPTURE_FLAGS (TIM_FLAG_CC1 | TIM_FLAG_CC2 | TIM_FLAG_CC1OF | TIM_FLAG_CC2OF)''')
main = user(main, 'PV', '''/* Main-loop writer only. Observe after Ultra_Publish(), or use Live Expressions.
 * An invalid sample always has distance_mm = 0; zero is NOT a valid distance. */
volatile UltraStatus ultra_status = ULTRA_NOT_READY;
volatile uint32_t ultra_echo_us = 0U;
volatile uint32_t ultra_distance_mm = 0U;
volatile uint32_t ultra_sample_count = 0U;
volatile uint32_t ultra_valid_count = 0U;
volatile uint32_t ultra_timeout_count = 0U;
volatile uint32_t ultra_updated_ms = 0U;
volatile uint32_t ultra_fatal_error = 0U;''')
main = user(main, 'PFP', '''static UltraResult Ultra_Measure(void);
static void Ultra_Publish(UltraResult result);''')
main = user(main, '2', '''  /* HSI 8 MHz / (PSC + 1 = 8) gives one timer tick per microsecond. */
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
  HAL_Delay(100U);''')
main = user(main, '3', '''    Ultra_Publish(Ultra_Measure());
    /* A breakpoint on this line observes a completed, consistent sample.
     * Do not single-step while the trigger or Echo pulse is in progress. */
    HAL_Delay(ULTRA_INTERVAL_MS);
  }''')
start = main.index('static void MX_TIM4_Init(void)\n{')
end = main.index('/**\n  * @brief GPIO Initialization Function', start)
main = main[:start] + '''static void MX_TIM4_Init(void)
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

''' + main[end:]
start = main.index('  /* GPIO Ports Clock Enable */', main.index('static void MX_GPIO_Init(void)\n{'))
end = main.index('  /* USER CODE BEGIN MX_GPIO_Init_2 */', start)
main = main[:start] + '''  /* GPIO Ports Clock Enable */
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

''' + main[end:]
main = user(main, '4', '''static UltraResult Ultra_Measure(void)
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
}''')
main = user(main, 'Error_Handler_Debug', '''  ultra_fatal_error = 1U;
  __HAL_RCC_GPIOB_CLK_ENABLE();
  HAL_GPIO_WritePin(GPIOB, ULTRA_TRIG_Pin, GPIO_PIN_RESET);
  __disable_irq();
  while (1)
  {
  }''')
assert 'PWM' not in main and 'MOTOR_IN' not in main and 'TIM3' not in main
write('Core/Src/main.c', main)

msp = read('Core/Src/stm32f1xx_hal_msp.c').replace('TIM3', 'TIM4')
msp = msp.replace('void HAL_TIM_MspPostInit(TIM_HandleTypeDef *htim);\n', '')
start = msp.index('void HAL_TIM_MspPostInit(TIM_HandleTypeDef* htim)')
end = msp.index('/**\n  * @brief TIM_Base MSP De-Initialization', start)
msp = msp[:start] + msp[end:]
write('Core/Src/stm32f1xx_hal_msp.c', msp)

header = read('Core/Inc/main.h')
header = header.replace('void HAL_TIM_MspPostInit(TIM_HandleTypeDef *htim);\n', '')
header = re.sub(r'#define MOTOR_IN1_Pin.*?#define MOTOR_IN2_GPIO_Port GPIOC', '''#define ULTRA_TRIG_Pin GPIO_PIN_5
#define ULTRA_TRIG_GPIO_Port GPIOB
#define ULTRA_ECHO_Pin GPIO_PIN_6
#define ULTRA_ECHO_GPIO_Port GPIOB''', header, flags=re.S)
write('Core/Inc/main.h', header)

ioc = read('RC_Car_F103RB.ioc')
lines = [line for line in ioc.splitlines() if not re.match(r'(Mcu\.Pin\d+=|Mcu\.PinsNb=|PA6\.|PC[23]\.|SH\.S_TIM3|TIM3\.)', line)]
ioc = '\n'.join(lines) + '\n'
ioc = ioc.replace('TIM3', 'TIM4')
insert = '''Mcu.Pin0=PA0
Mcu.Pin1=PA1
Mcu.Pin2=PA13
Mcu.Pin3=PA14
Mcu.Pin4=PB5
Mcu.Pin5=PB6
Mcu.Pin6=VP_SYS_VS_Systick
Mcu.Pin7=VP_TIM4_VS_ClockSourceINT
Mcu.PinsNb=8
'''
ioc = ioc.replace('Mcu.ThirdPartyNb=0\n', insert + 'Mcu.ThirdPartyNb=0\n')
ioc += '''PA0.Signal=GPIO_Analog
PA1.Signal=GPIO_Analog
PB5.GPIOParameters=GPIO_Label
PB5.GPIO_Label=ULTRA_TRIG
PB5.Locked=true
PB5.Signal=GPIO_Output
PB6.GPIOParameters=GPIO_Label
PB6.GPIO_Label=ULTRA_ECHO
PB6.Locked=true
PB6.Signal=GPIO_Input
TIM4.IPParameters=Prescaler,Period
TIM4.Period=65535
TIM4.Prescaler=7
'''
write('RC_Car_F103RB.ioc', ioc)
print('Prepared:', ', '.join(files))
