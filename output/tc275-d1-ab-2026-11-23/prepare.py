from pathlib import Path
import difflib

out = Path(__file__).resolve().parent
root = out.parents[1]
target = root.parent / 'TC275_test'

def read(name):
    backup = out / (name + '.before')
    if backup.exists():
        data = backup.read_bytes()
    else:
        data = (target / name).read_bytes()
        backup.write_bytes(data)
    return data.decode('utf-8').replace('\r\n', '\n')

def save(name, old, new):
    (out / name).write_bytes(new.replace('\n', '\r\n').encode('utf-8'))
    (out / (name + '.diff')).write_text(''.join(difflib.unified_diff(
        old.splitlines(True), new.splitlines(True), fromfile=name+'.before', tofile=name)), encoding='utf-8')

old = read('WiredProtocol.h')
s = old.replace('unsigned int duty, armed, reason, length, discard;',
                'unsigned int duty, armed, reason, length, discard;\n    unsigned int motor; /* 0 = D1 A, 1 = D1 B; one motor at a time. */')
s = s.replace('        else if (!strcmp(p->line, "ARM"))', '''        else if (!strcmp(p->line, "MOTOR A") || !strcmp(p->line, "MOTOR B"))
        {
            /* Selection always stops/disarms, even if the motor is unchanged. */
            WP_Stop(p, WP_OK);
            p->motor = p->line[6] == 'A' ? 0U : 1U;
            ++p->valid_count;
        }
        else if (!strcmp(p->line, "ARM"))''')
save('WiredProtocol.h', old, s)

old = read('Cpu0_Main.c')
s = old.replace('D1 A single-motor bench test.', 'D1 A/B selectable bench test.')
s = s.replace(' * Only P02.4 may output PWM; P33.0/P33.1 select one fixed direction.',
''' * P02.4/P02.5 drive D1 ENA/ENB; only one motor may run at a time.
 * P33.0/P33.1 and P33.2/P33.3 select one fixed electrical direction per motor.''')
s = s.replace(' * EN bit 0 is sampled but excluded from faults while PWM is active.\n * Direction bits are checked against 0x01 when running, 0x00 when stopped.',
''' * Only the active motor's EN bit is excluded from faults during PWM.
 * Expected direction: A = 0x01, B = 0x04, stopped = 0x00.''')
s = s.replace('volatile uint32 pwm_test_request_percent = 0;',
'''volatile uint32 pwm_test_request_percent = 0;
volatile uint32 pwm_test_request_motor = 0; /* 0 = A, 1 = B */
volatile uint32 pwm_test_applied_motor = 0; /* meaningful when duty > 0 */''')
s = s.replace('#define PWM_TEST_CHANNEL IfxGtm_Tom_Ch_12', '''#define PWM_TEST_MOTOR_COUNT (2U)
static const IfxGtm_Tom_Ch pwmTestChannels[PWM_TEST_MOTOR_COUNT] =
    {IfxGtm_Tom_Ch_12, IfxGtm_Tom_Ch_13};
static IfxGtm_Tom_ToutMap * const pwmTestPins[PWM_TEST_MOTOR_COUNT] =
    {&IfxGtm_TOM0_12_TOUT4_P02_4_OUT, &IfxGtm_TOM0_13_TOUT5_P02_5_OUT};''')
s = s.replace('static uint32 pwmTestApplied;', 'static uint32 pwmTestApplied;\nstatic uint32 pwmTestMotor;')
start = s.index('    IfxPort_setPinLow(&MODULE_P02, 4);', s.index('static void PwmTest_Stop'))
end = s.index('    /* EN is now', start)
s = s[:start] + '''    uint32 i;
    /* Disconnect BOTH PWM pins before changing any direction output. */
    for (i = 0; i < PWM_TEST_MOTOR_COUNT; ++i)
    {
        IfxPort_setPinLow(motorEnPins[i].port, motorEnPins[i].pinIndex);
        IfxPort_setPinModeOutput(motorEnPins[i].port, motorEnPins[i].pinIndex,
                                IfxPort_OutputMode_pushPull, IfxPort_OutputIdx_general);
        if (pwmTestReady)
        {
            IfxGtm_Tom_Tgc_enableChannelOutput(pwmTestTgc, pwmTestChannels[i], FALSE, TRUE);
            IfxGtm_Tom_Tgc_enableChannel(pwmTestTgc, pwmTestChannels[i], FALSE, TRUE);
        }
    }
''' + s[end:]
s = s.replace('    uint32 ticks;\n', '    uint32 ticks, i;\n')
start = s.index('    IfxGtm_Tom_Tgc_enableChannelOutput(', s.index('static boolean PwmTest_Init'))
end = s.index('    /* P02.4 remains', start)
init = s[start:end].replace('PWM_TEST_CHANNEL', 'pwmTestChannels[i]')
s = s[:start] + '    for (i = 0; i < PWM_TEST_MOTOR_COUNT; ++i)\n    {\n' + ''.join('    '+line+'\n' for line in init.splitlines()) + '    }\n' + s[end:]
s = s.replace('/* P02.4 remains GPIO LOW', '/* P02.4/P02.5 remain GPIO LOW')
s = s.replace('    uint16 dutyTicks;\n', '    uint32 motor = pwm_test_request_motor;\n    uint16 dutyTicks;\n')
s = s.replace('    if ((requested != 0U) && (requested != 25U) && (requested != 50U))',
'''    if ((motor >= PWM_TEST_MOTOR_COUNT) ||
        ((requested != 0U) && (requested != 25U) && (requested != 50U)))''')
s = s.replace('if (requested == pwmTestApplied)', 'if ((requested == pwmTestApplied) && (motor == pwmTestMotor))')
s = s.replace('    PwmTest_Stop();\n    if (requested == 0U)',
'''    PwmTest_Stop();
    pwmTestMotor = motor;
    pwm_test_applied_motor = motor;
    if (requested == 0U)''')
s = s.replace('PWM_TEST_CHANNEL', 'pwmTestChannels[motor]')
s = s.replace('/* D1 A only: IN1 HIGH, IN2 LOW. Set direction before connecting PWM.',
              '/* Selected motor: first IN HIGH, second IN LOW before connecting PWM.')
s = s.replace('    IfxPort_setPinHigh(&MODULE_P33, 0);',
'''    IfxPort_setPinHigh(motorDirPins[2U * motor].port,
                       motorDirPins[2U * motor].pinIndex);''')
s = s.replace('IfxGtm_PinMap_setTomTout(&IfxGtm_TOM0_12_TOUT4_P02_4_OUT,',
              'IfxGtm_PinMap_setTomTout(pwmTestPins[motor],')
s = s.replace('"D%u A%u E%u\\n",\n                      (unsigned int)pwmTestApplied, wiredProtocol.armed, wiredProtocol.reason);',
'''"M%c D%u A%u E%u\\n",
                      wiredProtocol.motor == 0U ? 'A' : 'B',
                      (unsigned int)pwmTestApplied, wiredProtocol.armed, wiredProtocol.reason);''')
s = s.replace('uint32 expectedDir = (pwmTestApplied != 0U) ? 1U : 0U;',
'''uint32 expectedDir = (pwmTestApplied != 0U) ? (1UL << (2U * pwmTestMotor)) : 0U;
    uint32 activeEn = (pwmTestApplied != 0U) ? (1UL << pwmTestMotor) : 0U;''')
s = s.replace('(enHigh & ((pwmTestApplied != 0U) ? 0xEU : 0xFU))', '(enHigh & (0xFU & ~activeEn))')
s = s.replace('        pwm_test_request_percent = (uint32)wiredProtocol.duty;',
'''        pwm_test_request_motor = (uint32)wiredProtocol.motor;
        pwm_test_request_percent = (uint32)wiredProtocol.duty;''')
assert 'PWM_TEST_CHANNEL' not in s
save('Cpu0_Main.c', old, s)
print('Prepared D1 A/B sources; target files not yet replaced.')
