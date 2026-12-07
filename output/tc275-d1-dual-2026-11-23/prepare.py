from pathlib import Path
import difflib

out = Path(__file__).resolve().parent
root = out.parents[1]
target = root.parent / 'TC275_test'

def original(path):
    backup = out / (path.name + '.before')
    if not backup.exists():
        backup.write_bytes(path.read_bytes())
    return backup.read_bytes().decode('utf-8').replace('\r\n', '\n')

def save(name, before, after):
    newline = '\r\n' if b'\r\n' in (out / (name + '.before')).read_bytes() else '\n'
    (out / name).write_bytes(after.replace('\n', newline).encode('utf-8'))
    (out / (name + '.diff')).write_text(''.join(difflib.unified_diff(
        before.splitlines(True), after.splitlines(True), fromfile=name+'.before', tofile=name)), encoding='utf-8')

old = original(target / 'WiredProtocol.h')
s = old.replace('typedef struct\n', '''enum { WP_MOTOR_A = 0, WP_MOTOR_B = 1, WP_MOTOR_AB = 2, WP_MOTOR_COUNT = 3 };
typedef struct
''', 1)
s = s.replace('0 = D1 A, 1 = D1 B; one motor at a time.', 'WP_MOTOR_A/B/AB; AB uses the same duty for both.')
s = s.replace('else if (!strcmp(p->line, "MOTOR A") || !strcmp(p->line, "MOTOR B"))',
'''else if (!strcmp(p->line, "MOTOR A") || !strcmp(p->line, "MOTOR B") ||
                 !strcmp(p->line, "MOTOR AB"))''')
s = s.replace("p->motor = p->line[6] == 'A' ? 0U : 1U;", '''p->motor = !strcmp(p->line, "MOTOR AB") ? WP_MOTOR_AB :
                       (p->line[6] == 'A' ? WP_MOTOR_A : WP_MOTOR_B);''')
save('WiredProtocol.h', old, s)

old = original(target / 'Cpu0_Main.c')
s = old.replace('D1 A/B selectable bench test.', 'D1 A/B/AB selectable bench test.')
s = s.replace('P02.4/P02.5 drive D1 ENA/ENB; only one motor may run at a time.',
              'P02.4/P02.5 drive D1 ENA/ENB separately or together at the same duty.')
s = s.replace("Only the active motor's EN bit is excluded from faults during PWM.",
              'Only active EN bits are excluded from faults during PWM.')
s = s.replace('Expected direction: A = 0x01, B = 0x04, stopped = 0x00.',
              'Expected direction: A = 0x01, B = 0x04, AB = 0x05, stopped = 0x00.')
s = s.replace('/* 0 = A, 1 = B */', '/* WP_MOTOR_A/B/AB */')
marker = 'static void PwmTest_ApplyRequest(void)'
s = s.replace(marker, '''/* Selection is separate from physical motor index (0=A, 1=B). */
static uint32 PwmTest_MotorMask(uint32 selection)
{
    if (selection == WP_MOTOR_A) return 1U;
    if (selection == WP_MOTOR_B) return 2U;
    if (selection == WP_MOTOR_AB) return 3U;
    return 0U;
}

''' + marker)
s = s.replace('    uint32 motor = pwm_test_request_motor;\n',
'''    uint32 motor = pwm_test_request_motor;
    uint32 selectedMask = PwmTest_MotorMask(motor);
    uint32 i;
''')
s = s.replace('(motor >= PWM_TEST_MOTOR_COUNT)', '(selectedMask == 0U)')
start = s.index('    IfxGtm_Tom_Ch_setCompareShadow(', s.index(marker))
end = s.index('    pwmTestApplied = requested;', start)
s = s[:start] + '''    /* Prepare every selected channel and direction while BOTH EN pins are LOW.
     * Do not change direction after enabling the first motor in AB mode. */
    for (i = 0; i < PWM_TEST_MOTOR_COUNT; ++i)
    {
        if ((selectedMask & (1UL << i)) == 0U) continue;
        IfxGtm_Tom_Ch_setCompareShadow(&MODULE_GTM.TOM[0], pwmTestChannels[i],
                                     pwmTestPeriod, dutyTicks);
        IfxGtm_Tom_Tgc_setChannelForceUpdate(pwmTestTgc, pwmTestChannels[i], TRUE, TRUE);
        IfxGtm_Tom_Tgc_trigger(pwmTestTgc);
        IfxGtm_Tom_Tgc_setChannelForceUpdate(pwmTestTgc, pwmTestChannels[i], FALSE, FALSE);
        IfxPort_setPinHigh(motorDirPins[2U * i].port, motorDirPins[2U * i].pinIndex);
    }
    /* Both run concurrently in AB mode; phase-aligned edges are not required. */
    for (i = 0; i < PWM_TEST_MOTOR_COUNT; ++i)
    {
        if ((selectedMask & (1UL << i)) == 0U) continue;
        IfxGtm_Tom_Tgc_enableChannel(pwmTestTgc, pwmTestChannels[i], TRUE, TRUE);
        IfxGtm_Tom_Tgc_enableChannelOutput(pwmTestTgc, pwmTestChannels[i], TRUE, TRUE);
        IfxGtm_PinMap_setTomTout(pwmTestPins[i],
                               IfxPort_OutputMode_pushPull, IfxPort_PadDriver_cmosAutomotiveSpeed1);
    }
''' + s[end:]
s = s.replace('"M%c D%u A%u E%u\\n",\n                      wiredProtocol.motor == 0U ? \'A\' : \'B\',',
'''"M%s D%u A%u E%u\\n",
                      wiredProtocol.motor == WP_MOTOR_AB ? "AB" :
                      (wiredProtocol.motor == WP_MOTOR_A ? "A" : "B"),''')
s = s.replace('''    uint32 expectedDir = (pwmTestApplied != 0U) ? (1UL << (2U * pwmTestMotor)) : 0U;
    uint32 activeEn = (pwmTestApplied != 0U) ? (1UL << pwmTestMotor) : 0U;''',
'''    uint32 activeEn = (pwmTestApplied != 0U) ? PwmTest_MotorMask(pwmTestMotor) : 0U;
    uint32 expectedDir = (activeEn & 1U) | ((activeEn & 2U) << 1U);''')
assert 'pwmTestChannels[motor]' not in s
assert '1UL << (2U * pwmTestMotor)' not in s
save('Cpu0_Main.c', old, s)

old = original(root / 'tools/tc275-d1-console.ps1')
s = old.replace('D1 A/B bench test. Raise wheels. Only one motor runs at a time.',
                'D1 A/B/AB bench test. Raise wheels. AB runs both motors at the same duty.')
s = s.replace('A=left/A  B=right/B (selection stops both;',
              'A=left/A  B=right/B  D=both/AB (selection stops both;')
s = s.replace('MA/MB=selected motor', 'MA/MB/MAB=selected motor(s)')
s = s.replace("{ $_ -in 'A', 'B' } {\n                    $selectedMotor = $key", 
'''{ $_ -in 'A', 'B', 'D' } {
                    $selectedMotor = if ($key -eq 'D') { 'AB' } else { $key }''')
s = s.replace('Check MA/MB firmware reply; press A or B again.',
              'Check MA/MB/MAB firmware reply; press A, B or D again.')
s = s.replace("'^M([AB]) D(0|25|50) A([01]) E([0-5])$'", "'^M(AB|A|B) D(0|25|50) A([01]) E([0-5])$'")
save('tc275-d1-console.ps1', old, s)
print('Prepared A/B/AB firmware and console; live files not yet replaced.')
