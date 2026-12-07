from pathlib import Path
import hashlib
import json
import shutil
import difflib

stage = Path(__file__).resolve().parent
root = stage / 'project'
vendor = Path('C:/Users/csj20/STM32Cube/Repository/STM32Cube_FW_F1_V1.8.7/Drivers/STM32F1xx_HAL_Driver')
modified = ['Core/Src/main.c', 'Core/Src/stm32f1xx_hal_msp.c',
            'Core/Inc/stm32f1xx_hal_conf.h', 'RC_Car_F103RB.ioc',
            'Debug/Drivers/STM32F1xx_HAL_Driver/Src/subdir.mk', 'Debug/objects.list']
added = ['Drivers/STM32F1xx_HAL_Driver/' + name for name in
         ['Inc/stm32f1xx_hal_adc.h', 'Inc/stm32f1xx_hal_adc_ex.h',
          'Src/stm32f1xx_hal_adc.c', 'Src/stm32f1xx_hal_adc_ex.c']]
originals = {name: (root / name).read_bytes() for name in modified}
manifest = {name: hashlib.sha256(data).hexdigest() for name, data in originals.items()}
manifest.update({name: None for name in added})
(stage / 'original-hashes.json').write_text(json.dumps(manifest, indent=2))

def read(name):
    return (root / name).read_bytes().decode('utf-8').replace('\r\n', '\n')

def write(name, text):
    (root / name).write_bytes(text.replace('\n', '\r\n').encode('utf-8'))

def replace_once(text, old, new):
    assert text.count(old) == 1, old
    return text.replace(old, new, 1)

main = read('Core/Src/main.c')
main = replace_once(main, '/* USER CODE END PTD */', '''typedef enum
{
  IR_LEFT_NOT_READY = 0,
  IR_LEFT_ADC_OK = 1,
  IR_LEFT_START_ERROR = 2,
  IR_LEFT_TIMEOUT = 3,
  IR_LEFT_ADC_ERROR = 4,
  IR_LEFT_STOP_ERROR = 5,
  IR_LEFT_INIT_ERROR = 6,
  IR_LEFT_CALIBRATION_ERROR = 7
} IrLeftStatus;
/* USER CODE END PTD */''')
main = replace_once(main, '/* USER CODE END PD */', '''/* Nominal VDDA, not a measured/calibrated reference voltage. */
#define IR_ADC_REFERENCE_MV 3300U
#define IR_ADC_FULL_SCALE 4095U
#define IR_ADC_TIMEOUT_MS 10U
/* USER CODE END PD */''')
main = replace_once(main, 'TIM_HandleTypeDef htim4;', 'ADC_HandleTypeDef hadc1;\nTIM_HandleTypeDef htim4;')
main = replace_once(main, '/* USER CODE END PV */', '''/* ADC_OK means conversion succeeded, not that a distance is valid.
 * Single main-loop writer; no ADC IRQ or DMA. */
volatile IrLeftStatus ir_left_status = IR_LEFT_NOT_READY;
volatile uint32_t ir_left_raw = 0U;
volatile uint32_t ir_left_adc_mv = 0U;
volatile uint32_t ir_left_sensor_mv = 0U;
volatile uint32_t ir_left_sample_count = 0U;
volatile uint32_t ir_left_error_count = 0U;
volatile uint32_t ir_left_updated_ms = 0U;
/* USER CODE END PV */''')
main = replace_once(main, 'static void MX_GPIO_Init(void);', 'static void MX_GPIO_Init(void);\nstatic void MX_ADC1_Init(void);')
main = replace_once(main, '/* USER CODE END PFP */', 'static void IR_Left_Sample(void);\n/* USER CODE END PFP */')
main = replace_once(main, '  MX_TIM4_Init();', '  MX_TIM4_Init();\n  MX_ADC1_Init();')
main = replace_once(main, '  /* USER CODE BEGIN 2 */', '''  /* USER CODE BEGIN 2 */
  /* Calibration precedes the first conversion. HAL handles the ADC startup
   * delay internally; this is ADC self-calibration, not distance calibration. */
  if (HAL_ADCEx_Calibration_Start(&hadc1) != HAL_OK)
  {
    ir_left_status = IR_LEFT_CALIBRATION_ERROR;
    Error_Handler();
  }
  ir_left_status = IR_LEFT_NOT_READY;''')
main = replace_once(main, '    Ultra_Publish(Ultra_Measure());', '    Ultra_Publish(Ultra_Measure());\n    IR_Left_Sample();')
main = main.replace('A breakpoint on this line observes a completed, consistent sample.',
                    'Break on HAL_Delay below to inspect both completed sensor samples.')
main = replace_once(main, '  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};', '  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};\n  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};')
clock_end = '''  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK)
  {
    Error_Handler();
  }
}'''
main = replace_once(main, clock_end, clock_end[:-1] + '''
  /* APB2 = 8 MHz, ADC = APB2 / 2 = 4 MHz. */
  PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_ADC;
  PeriphClkInit.AdcClockSelection = RCC_ADCPCLK2_DIV2;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
  {
    ir_left_status = IR_LEFT_INIT_ERROR;
    Error_Handler();
  }
}''')
adc_init = '''/**
  * @brief ADC1 Initialization Function (left IR, PA0 / ADC1_IN0).
  */
static void MX_ADC1_Init(void)
{
  /* USER CODE BEGIN ADC1_Init 0 */
  /* USER CODE END ADC1_Init 0 */
  ADC_ChannelConfTypeDef sConfig = {0};
  /* USER CODE BEGIN ADC1_Init 1 */
  ir_left_status = IR_LEFT_INIT_ERROR;
  /* USER CODE END ADC1_Init 1 */

  hadc1.Instance = ADC1;
  hadc1.Init.ScanConvMode = ADC_SCAN_DISABLE;
  hadc1.Init.ContinuousConvMode = DISABLE;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
  hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc1.Init.NbrOfConversion = 1;
  if (HAL_ADC_Init(&hadc1) != HAL_OK)
  {
    Error_Handler();
  }
  sConfig.Channel = ADC_CHANNEL_0;
  sConfig.Rank = ADC_REGULAR_RANK_1;
  sConfig.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN ADC1_Init 2 */
  /* Long acquisition time for the 10k/10k divider and 100 nF filter.
   * (239.5 + 12.5) / 4 MHz = 63 us per conversion. */
  if (HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_ADC) != 4000000U)
  {
    Error_Handler();
  }
  /* USER CODE END ADC1_Init 2 */
}

'''
main = replace_once(main, '/**\n  * @brief TIM4 Initialization Function', adc_init + '/**\n  * @brief TIM4 Initialization Function')
main = replace_once(main, '  /* IR signals may remain connected, but ADC measurement is a later step. */\n  GPIO_InitStruct.Pin = GPIO_PIN_0 | GPIO_PIN_1;',
                    '  /* Right IR stays analog but is not sampled in this test. PA0 is in ADC MSP. */\n  GPIO_InitStruct.Pin = GPIO_PIN_1;')
main = replace_once(main, '/* USER CODE END 4 */', '''static void IR_Left_Sample(void)
{
  IrLeftStatus status = IR_LEFT_ADC_OK;
  HAL_StatusTypeDef hal_status;
  uint32_t raw = 0U;
  uint32_t adc_mv = 0U;

  hal_status = HAL_ADC_Start(&hadc1);
  if (hal_status != HAL_OK)
  {
    status = IR_LEFT_START_ERROR;
  }
  else
  {
    hal_status = HAL_ADC_PollForConversion(&hadc1, IR_ADC_TIMEOUT_MS);
    if (hal_status == HAL_OK)
    {
      raw = HAL_ADC_GetValue(&hadc1);
      if (raw > IR_ADC_FULL_SCALE)
      {
        status = IR_LEFT_ADC_ERROR;
      }
    }
    else
    {
      status = (hal_status == HAL_TIMEOUT) ? IR_LEFT_TIMEOUT : IR_LEFT_ADC_ERROR;
    }
  }

  /* Stop after success or failure, so a timed-out conversion cannot become
   * a stale sample on the next attempt. */
  if (HAL_ADC_Stop(&hadc1) != HAL_OK)
  {
    status = IR_LEFT_STOP_ERROR;
  }
  if (status == IR_LEFT_ADC_OK)
  {
    adc_mv = (raw * IR_ADC_REFERENCE_MV + IR_ADC_FULL_SCALE / 2U) / IR_ADC_FULL_SCALE;
  }
  else
  {
    raw = 0U;
    ir_left_error_count++;
  }
  ir_left_raw = raw;
  ir_left_adc_mv = adc_mv;
  /* Equal 10k resistors give V_ADC = V_sensor / 2 (nominal). */
  ir_left_sensor_mv = adc_mv * 2U;
  ir_left_status = status;
  ir_left_updated_ms = HAL_GetTick();
  ir_left_sample_count++;
}
/* USER CODE END 4 */''')
write('Core/Src/main.c', main)

msp = read('Core/Src/stm32f1xx_hal_msp.c')
msp = replace_once(msp, '/**\n  * @brief TIM_Base MSP Initialization', '''void HAL_ADC_MspInit(ADC_HandleTypeDef* hadc)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  if (hadc->Instance == ADC1)
  {
    /* USER CODE BEGIN ADC1_MspInit 0 */
    /* USER CODE END ADC1_MspInit 0 */
    __HAL_RCC_ADC1_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    GPIO_InitStruct.Pin = GPIO_PIN_0;
    GPIO_InitStruct.Mode = GPIO_MODE_ANALOG;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);
    /* USER CODE BEGIN ADC1_MspInit 1 */
    /* USER CODE END ADC1_MspInit 1 */
  }
}

void HAL_ADC_MspDeInit(ADC_HandleTypeDef* hadc)
{
  if (hadc->Instance == ADC1)
  {
    /* USER CODE BEGIN ADC1_MspDeInit 0 */
    /* USER CODE END ADC1_MspDeInit 0 */
    __HAL_RCC_ADC1_CLK_DISABLE();
    HAL_GPIO_DeInit(GPIOA, GPIO_PIN_0);
    /* USER CODE BEGIN ADC1_MspDeInit 1 */
    /* USER CODE END ADC1_MspDeInit 1 */
  }
}

/**
  * @brief TIM_Base MSP Initialization''')
write('Core/Src/stm32f1xx_hal_msp.c', msp)
conf = read('Core/Inc/stm32f1xx_hal_conf.h')
conf = replace_once(conf, '  /*#define HAL_ADC_MODULE_ENABLED   */', '#define HAL_ADC_MODULE_ENABLED')
write('Core/Inc/stm32f1xx_hal_conf.h', conf)

ioc = read('RC_Car_F103RB.ioc')
ioc = replace_once(ioc, 'Mcu.IPNb=4', 'Mcu.IP4=ADC1\nMcu.IPNb=5')
ioc = replace_once(ioc, 'Mcu.Pin0=PA0\n', 'Mcu.Pin0=PA0-WKUP\n')
ioc = replace_once(ioc, 'PA0.Signal=GPIO_Analog', 'PA0-WKUP.Mode=IN0\nPA0-WKUP.Signal=ADCx_IN0')
ioc = replace_once(ioc, '3-MX_TIM4_Init-TIM4-false-HAL-true', '3-MX_TIM4_Init-TIM4-false-HAL-true,4-MX_ADC1_Init-ADC1-false-HAL-true')
ioc = replace_once(ioc, 'RCC.IPParameters=', 'RCC.IPParameters=ADCFreqValue,ADCPresc,')
ioc += r'''ADC1.Channel-0\#ChannelRegularConversion=ADC_CHANNEL_0
ADC1.Rank-0\#ChannelRegularConversion=1
ADC1.SamplingTime-0\#ChannelRegularConversion=ADC_SAMPLETIME_239CYCLES_5
ADC1.master=1
ADC1.IPParameters=Rank-0\#ChannelRegularConversion,SamplingTime-0\#ChannelRegularConversion,Channel-0\#ChannelRegularConversion,master
RCC.ADCFreqValue=4000000
RCC.ADCPresc=RCC_ADCPCLK2_DIV2
SH.ADCx_IN0.0=ADC1_IN0,IN0
SH.ADCx_IN0.ConfNb=1
'''
write('RC_Car_F103RB.ioc', ioc)

for name in added:
    assert not (root / name).exists()
    shutil.copy2(vendor / Path(name).relative_to('Drivers/STM32F1xx_HAL_Driver'), root / name)

# Keep the existing CubeIDE makefile pattern rules. CubeIDE also discovers
# these sources on Refresh because Drivers is an unfiltered source entry.
mk = read('Debug/Drivers/STM32F1xx_HAL_Driver/Src/subdir.mk')
for ext in ['c', 'o', 'd']:
    prefix = '../' if ext == 'c' else './'
    line = prefix + 'Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal.' + ext + ' \\\n'
    extra = ''.join(prefix + 'Drivers/STM32F1xx_HAL_Driver/Src/' + stem + '.' + ext + ' \\\n'
                    for stem in ['stm32f1xx_hal_adc', 'stm32f1xx_hal_adc_ex'])
    mk = replace_once(mk, line, line + extra)
# Extend the generated clean list too (the clean target is not executed here).
line = '\t-$(RM) '
extra = ' '.join('./Drivers/STM32F1xx_HAL_Driver/Src/' + stem + '.' + ext
                 for stem in ['stm32f1xx_hal_adc', 'stm32f1xx_hal_adc_ex']
                 for ext in ['cyclo', 'd', 'o', 'su']) + ' '
mk = replace_once(mk, line, line + extra)
write('Debug/Drivers/STM32F1xx_HAL_Driver/Src/subdir.mk', mk)
objects = read('Debug/objects.list')
objects += '"./Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_adc.o"\n'
objects += '"./Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_adc_ex.o"\n'
write('Debug/objects.list', objects)

diff = []
for name in modified:
    old = originals[name].decode('utf-8').splitlines(True)
    new = (root / name).read_bytes().decode('utf-8').splitlines(True)
    diff.extend(difflib.unified_diff(old, new, fromfile='before/' + name, tofile='after/' + name))
(stage / 'changes.diff').write_text(''.join(diff), encoding='utf-8')
print('Prepared', len(modified), 'modified files and', len(added), 'unmodified vendor ADC driver files.')
