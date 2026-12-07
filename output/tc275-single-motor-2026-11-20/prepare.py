from pathlib import Path
import difflib

root = Path(__file__).resolve().parents[2]
out = Path(__file__).resolve().parent
target = root.parent / 'TC275_test'
before = (target / 'Cpu0_Main.c').read_bytes()
source = before

def replace(old, new):
    global source
    old = old.replace('\n', '\r\n').encode('ascii')
    new = new.replace('\n', '\r\n').encode('ascii')
    assert source.count(old) == 1, old
    source = source.replace(old, new)

replace('/* CPU0-only diagnostics for the B1 USB serial / unloaded PWM test.',
        '/* CPU0-only diagnostics for the USB-controlled D1 A single-motor bench test.')
replace(' * Only P02.4 may output PWM. Keep all motor drivers disconnected. */',
        ' * Only P02.4 may output PWM; P33.0/P33.1 select one fixed direction.\n'
        ' * Wheels must be raised. CAN/sensor supervision is not implemented. */')
replace(' * EN bit 0 is sampled but excluded from faults while PWM is active. */',
        ' * EN bit 0 is sampled but excluded from faults while PWM is active.\n'
        ' * Direction bits are checked against 0x01 when running, 0x00 when stopped. */')
replace('    pwmTestApplied = 0;\n    pwm_test_applied_percent = 0;',
        '    /* EN is now physically selected as GPIO LOW before direction changes. */\n'
        '    Motor_StopAllGpio();\n'
        '    pwmTestApplied = 0;\n    pwm_test_applied_percent = 0;')
replace('    uint32 requested = pwm_test_request_percent; /* One debugger-shared read. */',
        '    uint32 requested = pwm_test_request_percent; /* CPU0 serial-owned request. */')
replace('    IfxGtm_Tom_Tgc_enableChannel(pwmTestTgc, PWM_TEST_CHANNEL, TRUE, TRUE);',
        '    /* D1 A only: IN1 HIGH, IN2 LOW. Set direction before connecting PWM.\n'
        '     * PwmTest_Stop above has already disabled EN and cleared all directions. */\n'
        '    IfxPort_setPinHigh(&MODULE_P33, 0);\n'
        '    IfxGtm_Tom_Tgc_enableChannel(pwmTestTgc, PWM_TEST_CHANNEL, TRUE, TRUE);')
replace('    uint32 dirHigh = 0;',
        '    uint32 dirHigh = 0;\n'
        '    uint32 expectedDir = (pwmTestApplied != 0U) ? 1U : 0U;')
replace('                                | (dirHigh << MOTOR_EN_COUNT);',
        '                                | ((dirHigh ^ expectedDir) << MOTOR_EN_COUNT);')
replace('        Motor_StopAllGpio(); /* Does not override the active GTM alternate output. */\n', '')

(out / 'Cpu0_Main.before.c').write_bytes(before)
(out / 'Cpu0_Main.c').write_bytes(source)
(out / 'WiredProtocol.h').write_bytes((target / 'WiredProtocol.h').read_bytes())
(out / 'changes.diff').write_text(''.join(difflib.unified_diff(
    before.decode().splitlines(True), source.decode().splitlines(True),
    fromfile='TC275_test/Cpu0_Main.c (before)', tofile='TC275_test/Cpu0_Main.c (single motor)')),
    encoding='utf-8', newline='')
console = (root / 'tools/tc275-wired-console.ps1').read_bytes()
old = b'Unloaded P02.4 test only. Disconnect L298N and motor battery.'
assert console.count(old) == 1
console = console.replace(old, b'D1 A single-motor bench test. Raise wheels. Start with 25%, then S to stop. No CAN/sensor stop.')
(root / 'tools/tc275-motor-console.ps1').write_bytes(console)
print('Prepared Cpu0_Main.c, original backup, diff and motor console; target not changed yet.')
