from pathlib import Path
import difflib
root=Path(__file__).resolve().parents[2]
out=Path(__file__).resolve().parent
def edit(path,replacements):
    p=root/path;b=p.read_bytes();backup=out/(p.name+'.before')
    assert not backup.exists(), backup
    backup.write_bytes(b)
    old=b.decode().replace('\r\n','\n');text=old
    for a,z in replacements:
        assert text.count(a)==1,(path,a,text.count(a))
        text=text.replace(a,z,1)
    (out/(p.name+'.diff')).write_text(''.join(difflib.unified_diff(old.splitlines(True),text.splitlines(True),fromfile=p.name+'.before',tofile=p.name)),encoding='utf-8')
    p.write_bytes(text.replace('\n','\r\n').encode() if b'\r\n' in b else text.encode())

edit('tc275/DriveControl.h',[
('#endif', '''/* RAM calibration: minimum 0 means unset; gain reduces output, never boosts.
 * Applied only to DRIVE requests, not raw bench PWM measurements. */
typedef struct {
    unsigned int minimum[DRIVE_WHEEL_COUNT], gain[DRIVE_WHEEL_COUNT];
} DriveCalibration;

static void Drive_CalibrationInit(DriveCalibration *c)
{
    unsigned int i;
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i) { c->minimum[i] = 0U; c->gain[i] = 100U; }
}

static int Drive_CalibrationValid(unsigned int minimum, unsigned int gain)
{
    return (minimum == 0U || (minimum >= 25U && minimum <= DRIVE_MAX_PERCENT)) &&
           gain >= 50U && gain <= 100U;
}

static int Drive_MixCalibrated(unsigned int action, unsigned int percent,
                               unsigned int mask, const DriveCalibration *c,
                               unsigned int output[DRIVE_WHEEL_COUNT])
{
    unsigned int i, value;
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i) output[i] = 0U;
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i)
        if (!Drive_CalibrationValid(c->minimum[i], c->gain[i])) return 0;
    if (!Drive_Mix(action, percent, mask, output)) return 0;
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i) {
        if (!output[i]) continue; /* Minimum must never energize stopped/unselected wheels. */
        value = (output[i] * c->gain[i] + 50U) / 100U;
        if (value < c->minimum[i]) value = c->minimum[i];
        output[i] = value > DRIVE_MAX_PERCENT ? DRIVE_MAX_PERCENT : value;
    }
    return 1;
}
#endif''')])
edit('tc275/WiredProtocol.h',[
('    uint32_t drive_status_count;', '    uint32_t drive_status_count, calibration_status_count;\n    DriveCalibration calibration;\n    unsigned int apply_calibration;'),
('    p->action = DRIVE_STOP;', '    p->apply_calibration = 0U;\n    p->action = DRIVE_STOP;'),
('    p->timeout_ticks = timeout;', '    Drive_CalibrationInit(&p->calibration);\n    p->timeout_ticks = timeout;'),
('static int WP_Byte(', '''/* Strict decimal token, bounded before arithmetic. No signs or trailing bytes. */
static int WP_CalNumber(const char **text, unsigned int *value)
{
    const char *s = *text;
    unsigned int n = 0U, count = 0U;
    while (*s >= '0' && *s <= '9') {
        if (++count > 3U) return 0;
        n = n * 10U + (unsigned int)(*s++ - '0');
    }
    if (!count || n > 100U) return 0;
    *text = s; *value = n;
    return 1;
}

static int WP_CalSet(WiredProtocol *p)
{
    const char *s;
    unsigned int wheel, minimum, gain;
    if (strlen(p->line) < 10U || p->line[6] != ' ') return 0;
    if (!strncmp(p->line + 4, "FL", 2)) wheel = 0;
    else if (!strncmp(p->line + 4, "FR", 2)) wheel = 1;
    else if (!strncmp(p->line + 4, "RL", 2)) wheel = 2;
    else if (!strncmp(p->line + 4, "RR", 2)) wheel = 3;
    else return 0;
    s = p->line + 7;
    if (!WP_CalNumber(&s, &minimum) || *s++ != ' ' ||
        !WP_CalNumber(&s, &gain) || *s != '\\0' ||
        !Drive_CalibrationValid(minimum, gain)) return 0;
    p->calibration.minimum[wheel] = minimum;
    p->calibration.gain[wheel] = gain;
    return 1;
}

static int WP_Byte('''),
('        else if (!strcmp(p->line, "ARM"))', '''        else if (!strcmp(p->line, "CAL"))
        {
            ++p->calibration_status_count; /* Query never renews command lease. */
        }
        else if (!strncmp(p->line, "CAL ", 4))
        {
            /* Reject settings while armed/running; reject also stops and disarms.
             * A separate STOP confirmation is required before the console writes. */
            if (p->armed || p->duty) {
                WP_Stop(p, WP_BAD_COMMAND);
                ++p->invalid_count;
            } else if (!strcmp(p->line, "CAL RESET")) {
                Drive_CalibrationInit(&p->calibration);
                WP_Stop(p, WP_OK); ++p->valid_count;
            } else if (WP_CalSet(p)) {
                WP_Stop(p, WP_OK); ++p->valid_count;
            } else {
                WP_Stop(p, WP_BAD_COMMAND); ++p->invalid_count;
            }
            ++p->calibration_status_count;
        }
        else if (!strcmp(p->line, "ARM"))'''),
('                p->motor = WP_MOTOR_ALL;', '                p->apply_calibration = 1U;\n                p->motor = WP_MOTOR_ALL;'),
('        else if (!strcmp(p->line, "PWM 25") || !strcmp(p->line, "PWM 50"))',
 '''        else if (!strcmp(p->line, "PWM 25") || !strcmp(p->line, "PWM 30") ||
                 !strcmp(p->line, "PWM 35") || !strcmp(p->line, "PWM 40") ||
                 !strcmp(p->line, "PWM 45") || !strcmp(p->line, "PWM 50"))'''),
("            duty = p->line[4] == '2' ? 25U : 50U;", "            duty = (unsigned int)(p->line[4] - '0') * 10U + (unsigned int)(p->line[5] - '0');"),
('                p->action = DRIVE_FORWARD;', '                p->apply_calibration = 0U; /* Raw bench PWM for minimum-output measurement. */\n                p->action = DRIVE_FORWARD;'),
])
edit('tc275/Cpu0_Main.c',[
('volatile uint32 drive_request_action = DRIVE_STOP;', '''volatile uint32 drive_request_action = DRIVE_STOP;
static DriveCalibration driveCalibration;
static unsigned int driveUseCalibration;'''),
('    uint32 i;\n    unsigned int wheelDuty', '    uint32 i;\n    unsigned int unchanged;\n    unsigned int wheelDuty'),
('((requested != 0U) && (requested != 25U) && (requested != 50U)) ||\n        !Drive_Mix(action, requested, selectedMask, wheelDuty)',
 '''((requested != 0U) && (requested < 25U || requested > DRIVE_MAX_PERCENT || requested % 5U)) ||
        !(driveUseCalibration ? Drive_MixCalibrated(action, requested, selectedMask, &driveCalibration, wheelDuty)
                              : Drive_Mix(action, requested, selectedMask, wheelDuty))'''),
('    if ((requested == pwmTestApplied) && (motor == pwmTestMotor) &&\n        (action == drive_applied_action))',
 '''    unchanged = (requested == pwmTestApplied) && (motor == pwmTestMotor) &&
                (action == drive_applied_action);
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i)
        if (drive_applied_duty[i] != wheelDuty[i]) unchanged = 0U;
    if (unchanged)'''),
('#include "DriveTelemetryTc275.h"', '#include "DriveTelemetryTc275.h"\n#include "MotorCalibrationTc275.h"'),
('        drive_request_action = (uint32)wiredProtocol.action;',
 '''        drive_request_action = (uint32)wiredProtocol.action;
        driveUseCalibration = wiredProtocol.apply_calibration;
        driveCalibration = wiredProtocol.calibration; /* Coherent CPU0-owned copy, no ISR writer. */'''),
('        Drive_Report();', '        Drive_Report();\n        Calibration_Report();'),
])
p=root/'tc275/MotorCalibrationTc275.h';p.write_bytes(p.read_bytes().replace(b'\r\n',b'\n').replace(b'\n',b'\r\n'))
print('RAM calibration core and bounded PWM steps added; no target build.')
