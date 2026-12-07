from pathlib import Path
import hashlib
import difflib
import json

stage = Path(__file__).resolve().parent
p = stage / 'project/Core/Src/main.c'
original = p.read_bytes()
assert b'\n' not in original.replace(b'\r\n', b'')
(stage / 'original-hashes.json').write_text(json.dumps({'Core/Src/main.c': hashlib.sha256(original).hexdigest()}, indent=2))
s = original.decode('utf-8').replace('\r\n', '\n')

def once(old, new):
    global s
    assert s.count(old) == 1, old
    s = s.replace(old, new, 1)

# Both physical channels use the same ADC and identical error semantics.
s = s.replace('IrLeftStatus', 'IrStatus').replace('IR_LEFT_', 'IR_')
once('  IR_CALIBRATION_ERROR = 7', '  IR_CALIBRATION_ERROR = 7,\n  IR_CONFIG_ERROR = 8')
once('} IrStatus;', '''} IrStatus;

typedef struct
{
  IrStatus status;
  uint32_t raw;
  uint32_t adc_mv;
} IrResult;''')
once('/* USER CODE END PV */', '''volatile IrStatus ir_right_status = IR_NOT_READY;
volatile uint32_t ir_right_raw = 0U;
volatile uint32_t ir_right_adc_mv = 0U;
volatile uint32_t ir_right_sensor_mv = 0U;
volatile uint32_t ir_right_sample_count = 0U;
volatile uint32_t ir_right_error_count = 0U;
volatile uint32_t ir_right_updated_ms = 0U;
/* USER CODE END PV */''')
once('static void IR_Left_Sample(void);', '''static IrResult IR_ReadChannel(uint32_t channel);
static void IR_SampleBoth(void);''')
once('    IR_Left_Sample();', '    IR_SampleBoth();')
once('inspect both completed sensor samples.', 'inspect the completed ultrasonic and both IR samples.')
once('    ir_left_status = IR_CALIBRATION_ERROR;', '    ir_left_status = IR_CALIBRATION_ERROR;\n    ir_right_status = IR_CALIBRATION_ERROR;')
once('  ir_left_status = IR_NOT_READY;', '  ir_left_status = IR_NOT_READY;\n  ir_right_status = IR_NOT_READY;')
s = s.replace('ir_left_status = IR_INIT_ERROR;', 'ir_left_status = IR_INIT_ERROR;\n  ir_right_status = IR_INIT_ERROR;')
# Preserve surrounding indentation at the clock-error site.
s = s.replace('    ir_left_status = IR_INIT_ERROR;\n  ir_right_status',
              '    ir_left_status = IR_INIT_ERROR;\n    ir_right_status')
once('@brief ADC1 Initialization Function (left IR, PA0 / ADC1_IN0).',
     '@brief ADC1 single-conversion setup; IR_ReadChannel selects PA0 or PA1.')
once('/* Right IR stays analog but is not sampled in this test. PA0 is in ADC MSP. */',
     '/* PA1 / ADC1_IN1 is selected at runtime. PA0 is configured in ADC MSP. */')
start = s.index('static void IR_Left_Sample(void)\n{')
end = s.index('/* USER CODE END 4 */', start)
s = s[:start] + '''static IrResult IR_ReadChannel(uint32_t channel)
{
  IrResult result = {IR_ADC_OK, 0U, 0U};
  ADC_ChannelConfTypeDef config = {0};
  HAL_StatusTypeDef hal_status;

  /* One conversion at rank 1, scan disabled. Stop before changing the mux,
   * including the first sample after calibration or a previous failure. */
  if (HAL_ADC_Stop(&hadc1) != HAL_OK)
  {
    result.status = IR_STOP_ERROR;
    return result;
  }
  config.Channel = channel;
  config.Rank = ADC_REGULAR_RANK_1;
  config.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
  if (HAL_ADC_ConfigChannel(&hadc1, &config) != HAL_OK)
  {
    result.status = IR_CONFIG_ERROR;
    return result;
  }

  hal_status = HAL_ADC_Start(&hadc1);
  if (hal_status != HAL_OK)
  {
    result.status = IR_START_ERROR;
  }
  else
  {
    hal_status = HAL_ADC_PollForConversion(&hadc1, IR_ADC_TIMEOUT_MS);
    if (hal_status == HAL_OK)
    {
      result.raw = HAL_ADC_GetValue(&hadc1);
      if (result.raw > IR_ADC_FULL_SCALE)
      {
        result.status = IR_ADC_ERROR;
      }
    }
    else
    {
      result.status = (hal_status == HAL_TIMEOUT) ? IR_TIMEOUT : IR_ADC_ERROR;
    }
  }

  /* Stop even on failure. A late conversion must not leak into the next side. */
  if (HAL_ADC_Stop(&hadc1) != HAL_OK)
  {
    result.status = IR_STOP_ERROR;
  }
  if (result.status == IR_ADC_OK)
  {
    result.adc_mv = (result.raw * IR_ADC_REFERENCE_MV + IR_ADC_FULL_SCALE / 2U) / IR_ADC_FULL_SCALE;
  }
  else
  {
    result.raw = 0U;
  }
  return result;
}

static void IR_SampleBoth(void)
{
  IrResult left = IR_ReadChannel(ADC_CHANNEL_0);  /* PA0 / CN7-28 */
  uint32_t left_ms = HAL_GetTick();
  IrResult right = IR_ReadChannel(ADC_CHANNEL_1); /* PA1 / CN7-30 */
  uint32_t right_ms = HAL_GetTick();

  /* Sequential, not simultaneous samples. Main is the only writer. */
  ir_left_raw = left.raw;
  ir_left_adc_mv = left.adc_mv;
  ir_left_sensor_mv = left.adc_mv * 2U;
  ir_left_status = left.status;
  ir_left_updated_ms = left_ms;
  if (left.status != IR_ADC_OK)
  {
    ir_left_error_count++;
  }
  ir_left_sample_count++;

  ir_right_raw = right.raw;
  ir_right_adc_mv = right.adc_mv;
  ir_right_sensor_mv = right.adc_mv * 2U;
  ir_right_status = right.status;
  ir_right_updated_ms = right_ms;
  if (right.status != IR_ADC_OK)
  {
    ir_right_error_count++;
  }
  ir_right_sample_count++;
}
''' + s[end:]
p.write_bytes(s.replace('\n', '\r\n').encode('utf-8'))
diff = ''.join(difflib.unified_diff(original.decode('utf-8').splitlines(True),
                                  p.read_bytes().decode('utf-8').splitlines(True),
                                  fromfile='before/Core/Src/main.c', tofile='after/Core/Src/main.c'))
(stage / 'changes.diff').write_text(diff, encoding='utf-8')
print('Prepared main.c: shared single-channel reader, distinct left/right results.')
