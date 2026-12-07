from pathlib import Path
import difflib
root = Path(__file__).resolve().parents[2]
out = Path(__file__).resolve().parent

def edit(relative, replacements):
    p = root / relative
    original = p.read_bytes()
    (out / (p.name + '.before')).write_bytes(original)
    text = original.decode('utf-8').replace('\r\n', '\n')
    before = text
    for old, new in replacements:
        assert text.count(old) == 1, (relative, old, text.count(old))
        text = text.replace(old, new, 1)
    (out / (p.name + '.diff')).write_text(''.join(difflib.unified_diff(
        before.splitlines(True), text.splitlines(True), fromfile=p.name+'.before', tofile=p.name)), encoding='utf-8')
    if b'\r\n' in original: text = text.replace('\n', '\r\n')
    p.write_bytes(text.encode('utf-8'))

edit('tc275/WiredProtocol.h', [
    ('#include <string.h>', '#include <string.h>\n#include "DriveControl.h"'),
    ('    unsigned int duty, armed, reason, length, discard, bench_enabled;',
     '    uint32_t drive_status_count;\n    unsigned int action;\n    unsigned int duty, armed, reason, length, discard, bench_enabled;'),
    ('    p->duty = 0;', '    p->action = DRIVE_STOP;\n    p->duty = 0;'),
    ('        else if (!strcmp(p->line, "PWM 25")', '''        else if (!strcmp(p->line, "DRIVE"))
        {
            ++p->drive_status_count; /* Query only: no ARM or lease refresh. */
        }
        else if (!strcmp(p->line, "DRIVE F 50") || !strcmp(p->line, "DRIVE L 50") ||
                 !strcmp(p->line, "DRIVE R 50"))
        {
            if (!p->armed)
            {
                WP_Stop(p, WP_NOT_ARMED);
                ++p->invalid_count;
            }
            else
            {
                p->motor = WP_MOTOR_ALL;
                p->action = p->line[6] == 'F' ? DRIVE_FORWARD :
                            (p->line[6] == 'L' ? DRIVE_LEFT : DRIVE_RIGHT);
                p->duty = 50U;
                p->last_command = now;
                p->reason = WP_OK;
                ++p->valid_count;
            }
        }
        else if (!strcmp(p->line, "PWM 25")'''),
    ('                p->duty = duty;', '                p->action = DRIVE_FORWARD;\n                p->duty = duty;'),
])
edit('tc275/Cpu0_Main.c', [
    ('volatile uint32 pwm_test_applied_percent = 0;', '''volatile uint32 pwm_test_applied_percent = 0;
volatile uint32 drive_request_action = DRIVE_STOP;
volatile uint32 drive_applied_action = DRIVE_STOP;
volatile uint32 drive_applied_duty[DRIVE_WHEEL_COUNT]; /* FL, FR, RL, RR */'''),
    ('    pwmTestApplied = 0;\n    pwm_test_applied_percent = 0;', '''    pwmTestApplied = 0;
    pwm_test_applied_percent = 0;
    drive_applied_action = DRIVE_STOP;
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i) drive_applied_duty[i] = 0;'''),
    ('    uint32 i;\n    uint16 dutyTicks;', '    uint32 i;\n    unsigned int wheelDuty[DRIVE_WHEEL_COUNT];\n    uint32 action = drive_request_action;\n    uint16 dutyTicks;'),
    ('((requested != 0U) && (requested != 25U) && (requested != 50U)))',
     '((requested != 0U) && (requested != 25U) && (requested != 50U)) ||\n        !Drive_Mix(action, requested, selectedMask, wheelDuty))'),
    ('if ((requested == pwmTestApplied) && (motor == pwmTestMotor))',
     'if ((requested == pwmTestApplied) && (motor == pwmTestMotor) &&\n        (action == drive_applied_action))'),
    ('    dutyTicks = (uint16)(((uint32)pwmTestPeriod * requested + 50U) / 100U);\n', ''),
    ('        IfxGtm_Tom_Ch_setCompareShadow(&MODULE_GTM.TOM[0], pwmTestChannels[i],\n                                     pwmTestPeriod, dutyTicks);',
     '        dutyTicks = (uint16)(((uint32)pwmTestPeriod * wheelDuty[i] + 50U) / 100U);\n        IfxGtm_Tom_Ch_setCompareShadow(&MODULE_GTM.TOM[0], pwmTestChannels[i],\n                                     pwmTestPeriod, dutyTicks);'),
    ('    pwmTestApplied = requested;\n    pwm_test_applied_percent = requested;',
     '    pwmTestApplied = requested;\n    pwm_test_applied_percent = requested;\n    drive_applied_action = action;\n    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i) drive_applied_duty[i] = wheelDuty[i];'),
    ('#include "BenchDriveTc275.h"', '#include "BenchDriveTc275.h"\n#include "DriveTelemetryTc275.h"'),
    ('        pwm_test_request_percent = (uint32)wiredProtocol.duty;',
     '        pwm_test_request_percent = (uint32)wiredProtocol.duty;\n        drive_request_action = (uint32)wiredProtocol.action;'),
    ('        BenchDrive_Report();', '        BenchDrive_Report();\n        Drive_Report();'),
])
edit('tools/tc275-d1-console.ps1', [
    ("    Write-Host 'Selection stops ALL motors.",
     "    Write-Host 'After F confirms ALL: W=forward J=left E=right (50% outer / 35% inner). P=applied wheel outputs. Raised wheels only.'\n    Write-Host 'Selection stops ALL motors."),
    ("                { $_ -in '0', 'S' }", '''                { $_ -in 'W', 'J', 'E' } {
                    if (-not $LiftedTest) {
                        Write-Warning 'Motor mode locked. Use -LiftedTest with all wheels raised.'
                    } elseif (-not $motorConfirmed -or $selectedMotor -ne 'ALL') {
                        Write-Warning 'Press F and wait for ALL stopped confirmation before a drive command.'
                    } else {
                        $action = switch ($key) { 'W' { 'F' } 'J' { 'L' } 'E' { 'R' } }
                        $serialLink.Write("`nARM`n")
                        $command = "DRIVE $action 50"
                        $quiet = $false
                        $nextSendMs = 0
                        Write-Host "Drive $action request: outer 50%, turning inner 35%."
                    }
                }
                'P' { $serialLink.Write("DRIVE`n"); Write-Host 'Applied PWM snapshot: DRV S/F/L/R, OUT FL/FR/RL/RR. Percentages are not measured speeds.' }
                { $_ -in '0', 'S' }'''),
    ('then press 2/5 to start explicitly.', 'then press 2/5 or W/J/E to start explicitly.'),
])
for name in ['DriveControl.h','DriveTelemetryTc275.h']:
    p = root/'tc275'/name
    p.write_bytes(p.read_bytes().replace(b'\r\n',b'\n').replace(b'\n',b'\r\n'))
print('Updated common drive mixing, parser, PWM adapter, telemetry and console; no target build.')
