
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "WiredProtocol.h"
typedef uint32_t uint32;
typedef uint16_t uint16;
typedef int boolean;
typedef int IfxGtm_Tom_Ch;
typedef struct { uint32 value, forceHigh, forceLow; } Ifx_P;
typedef struct { Ifx_P *port; unsigned int pinIndex; } IfxPort_Pin;
typedef int Ifx_GTM_TOM_TGC;
typedef int IfxGtm_Tom_ToutMap;
static Ifx_P MODULE_P02, MODULE_P33;
static struct { int TOM[1]; } MODULE_GTM;
static IfxGtm_Tom_ToutMap IfxGtm_TOM0_12_TOUT4_P02_4_OUT = 0;
static IfxGtm_Tom_ToutMap IfxGtm_TOM0_13_TOUT5_P02_5_OUT = 1;
static IfxGtm_Tom_ToutMap IfxGtm_TOM0_14_TOUT6_P02_6_OUT = 2;
static IfxGtm_Tom_ToutMap IfxGtm_TOM0_15_TOUT7_P02_7_OUT = 3;
enum { FALSE=0, TRUE=1, IfxGtm_Tom_Ch_12=12, IfxGtm_Tom_Ch_13=13,
       IfxGtm_Tom_Ch_14=14, IfxGtm_Tom_Ch_15=15,
       IfxPort_OutputMode_pushPull=0, IfxPort_OutputIdx_general=0,
       IfxPort_PadDriver_cmosAutomotiveSpeed1=0 };
static int muxPwm[4], outputEnabled[4], channelEnabled[4];
static uint16 compareDuty[4];
static unsigned directionChanges;
static int active(int i) { return muxPwm[i] && outputEnabled[i] && channelEnabled[i]; }
static int anyActive(void) { return active(0) || active(1) || active(2) || active(3); }
static unsigned idx(int ch) { assert(ch >= 12 && ch <= 15); return (unsigned)(ch-12); }
static void IfxPort_setPinLow(Ifx_P *p, unsigned pin) {
    if (p == &MODULE_P33 && (p->value & (1U << pin))) {
        assert(!anyActive()); ++directionChanges;
    }
    p->value &= ~(1U << pin);
}
static void IfxPort_setPinHigh(Ifx_P *p, unsigned pin) {
    assert(p == &MODULE_P33 && (pin == 0 || pin == 2 || pin == 4 || pin == 6) && !anyActive());
    p->value |= 1U << pin; ++directionChanges;
}
static void IfxPort_setPinModeOutput(Ifx_P *p, unsigned pin, int mode, int index) {
    (void)mode; (void)index;
    assert(p == &MODULE_P02 && pin >= 4 && pin <= 7);
    assert(!(p->value & (1U << pin))); muxPwm[pin-4] = 0;
}
static int IfxPort_getPinState(Ifx_P *p, unsigned pin) {
    uint32 v = p->value;
    if (p == &MODULE_P02) {
        for (unsigned i=0;i<4;++i) if (active(i)) v |= 1U << (4+i);
    }
    return (((v | p->forceHigh) & ~p->forceLow) >> pin) & 1U;
}
static void IfxGtm_Tom_Tgc_enableChannelOutput(Ifx_GTM_TOM_TGC *p, int ch, int on, int now) {
    (void)p; (void)now; outputEnabled[idx(ch)] = on;
}
static void IfxGtm_Tom_Tgc_enableChannel(Ifx_GTM_TOM_TGC *p, int ch, int on, int now) {
    (void)p; (void)now; channelEnabled[idx(ch)] = on;
}
static void IfxGtm_Tom_Ch_setCompareShadow(int *p, int ch, uint16 period, uint16 duty) {
    (void)p; assert(!anyActive() && duty > 0 && duty < period);
    compareDuty[idx(ch)] = duty;
}
static void IfxGtm_Tom_Tgc_setChannelForceUpdate(Ifx_GTM_TOM_TGC *p, int ch, int a, int b) {
    (void)p; (void)idx(ch); (void)a; (void)b; assert(!anyActive());
}
static void IfxGtm_Tom_Tgc_trigger(Ifx_GTM_TOM_TGC *p) { (void)p; assert(!anyActive()); }
static void IfxGtm_PinMap_setTomTout(IfxGtm_Tom_ToutMap *pin, int mode, int pad) {
    unsigned i = (unsigned)*pin;
    (void)mode; (void)pad;
    assert(i < 4 && !active(i));
    assert((MODULE_P33.value & (1U << (2*i))) && channelEnabled[i] && outputEnabled[i]);
    assert((MODULE_P33.value & ~0x55U) == 0);
    muxPwm[i] = 1;
}
/* CPU0-only diagnostics for the USB-controlled D1/D2 individual, paired and ALL bench test.
 * state: 0 = starting, 1 = running, 2 = invalid STM clock, 3 = PWM init error, 4 = UART init error.
 * P02.4/P02.5 drive D1; P02.6/P02.7 drive D2. ALL runs all four motors together.
 * P33.0..P33.7 select one fixed electrical direction per motor.
 * Lifted-wheel bench only: explicit mode + ARM + healthy sensors authorize output. */
volatile uint32 tc275_test_state = 0;
volatile uint32 tc275_heartbeat = 0;
volatile uint32 tc275_stm_hz = 0;
volatile boolean tc275_sync_timeout = FALSE;

/* ready means GPIO configuration finished, not permission to drive motors.
 * Input masks: EN bits 0..3 = FL, FR, RL, RR;
 * direction bits 0..7 = FL IN1/IN2, FR IN3/IN4, RL IN1/IN2, RR IN3/IN4.
 * fault_latched combines EN bits 0..3 and direction bits 4..11.
 * Only active EN bits are excluded from faults during PWM.
 * Expected direction: A=0x01, B=0x04, AB=0x05, RL=0x10, RR=0x40, RB=0x50, ALL=0x55; idle=0. */
volatile uint32 motor_gpio_ready = 0;
volatile uint32 motor_en_high_mask = 0;
volatile uint32 motor_dir_high_mask = 0;
volatile uint32 motor_gpio_fault_latched = 0;

/* Serial control owns pwm_test_request_percent; do not edit it in Watch.
 * Actual measured frequency is NOT implied by pwm_test_frequency_hz.
 * error: 0 = OK, 1 = invalid request, 2 = clock/range error,
 *        3 = GPIO fault or CPU synchronization timeout. */
volatile uint32 pwm_test_request_percent = 0;
volatile uint32 pwm_test_request_motor = 0; /* WP_MOTOR_A/B/AB/RL/RR/RB/ALL */
volatile uint32 pwm_test_applied_motor = 0; /* meaningful when duty > 0 */
volatile uint32 pwm_test_applied_percent = 0;
volatile uint32 drive_request_action = DRIVE_STOP;
static DriveCalibration driveCalibration;
static unsigned int driveUseCalibration;
volatile uint32 drive_applied_action = DRIVE_STOP;
volatile uint32 drive_applied_duty[DRIVE_WHEEL_COUNT]; /* FL, FR, RL, RR */
volatile uint32 pwm_test_ready = 0;
volatile uint32 pwm_test_error = 0;
volatile uint32 pwm_test_clock_hz = 0;
volatile uint32 pwm_test_period_ticks = 0;
volatile uint32 pwm_test_frequency_hz = 0;

#define PWM_TEST_HZ (1000U)
#define PWM_TEST_MOTOR_COUNT (4U)
static const IfxGtm_Tom_Ch pwmTestChannels[PWM_TEST_MOTOR_COUNT] =
    {IfxGtm_Tom_Ch_12, IfxGtm_Tom_Ch_13, IfxGtm_Tom_Ch_14, IfxGtm_Tom_Ch_15};
static IfxGtm_Tom_ToutMap * const pwmTestPins[PWM_TEST_MOTOR_COUNT] =
    {&IfxGtm_TOM0_12_TOUT4_P02_4_OUT, &IfxGtm_TOM0_13_TOUT5_P02_5_OUT,
     &IfxGtm_TOM0_14_TOUT6_P02_6_OUT, &IfxGtm_TOM0_15_TOUT7_P02_7_OUT};
static Ifx_GTM_TOM_TGC *pwmTestTgc;
static uint16 pwmTestPeriod;
static uint32 pwmTestApplied;
static uint32 pwmTestMotor;
static boolean pwmTestReady = FALSE;

#define MOTOR_EN_COUNT  (4U)
#define MOTOR_DIR_COUNT (8U)

/* TC275 Lite Kit V1.1, manual v1.2, schematic sheets 3 and 4.
 * EN: X304-8, X304-7, X303-1, X303-2 (TOM0 CH12..15).
 * DIR: X2-28 through X2-35, in that order. */
static const IfxPort_Pin motorEnPins[MOTOR_EN_COUNT] =
{
    {&MODULE_P02, 4}, {&MODULE_P02, 5},
    {&MODULE_P02, 6}, {&MODULE_P02, 7}
};
static const IfxPort_Pin motorDirPins[MOTOR_DIR_COUNT] =
{
    {&MODULE_P33, 0}, {&MODULE_P33, 1},
    {&MODULE_P33, 2}, {&MODULE_P33, 3},
    {&MODULE_P33, 4}, {&MODULE_P33, 5},
    {&MODULE_P33, 6}, {&MODULE_P33, 7}
};

static uint32 PwmTest_MotorMask(uint32 selection)
{
    if (selection == WP_MOTOR_A) return 1U;
    if (selection == WP_MOTOR_B) return 2U;
    if (selection == WP_MOTOR_AB) return 3U;
    if (selection == WP_MOTOR_RL) return 4U;
    if (selection == WP_MOTOR_RR) return 8U;
    if (selection == WP_MOTOR_RB) return 12U;
    if (selection == WP_MOTOR_ALL) return 15U;
    return 0U;
}
static void Motor_StopAllGpio(void)
{
    uint32 i;
    for (i = 0; i < MOTOR_EN_COUNT; ++i)
    {
        IfxPort_setPinLow(motorEnPins[i].port, motorEnPins[i].pinIndex);
    }
    for (i = 0; i < MOTOR_DIR_COUNT; ++i)
    {
        IfxPort_setPinLow(motorDirPins[i].port, motorDirPins[i].pinIndex);
    }
}
static void PwmTest_Stop(void)
{
    uint32 i;
    /* Disconnect ALL PWM pins before changing any direction output. */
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
    /* EN is now physically selected as GPIO LOW before direction changes. */
    Motor_StopAllGpio();
    pwmTestApplied = 0;
    pwm_test_applied_percent = 0;
    drive_applied_action = DRIVE_STOP;
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i) drive_applied_duty[i] = 0;
}
static void PwmTest_ApplyRequest(void)
{
    uint32 requested = pwm_test_request_percent; /* CPU0 serial-owned request. */
    uint32 motor = pwm_test_request_motor;
    uint32 selectedMask = PwmTest_MotorMask(motor);
    uint32 i;
    unsigned int unchanged;
    unsigned int wheelDuty[DRIVE_WHEEL_COUNT];
    uint32 action = drive_request_action;
    uint16 dutyTicks;
    if (!pwmTestReady)
    {
        PwmTest_Stop();
        return;
    }
    if ((motor_gpio_fault_latched != 0U) || tc275_sync_timeout)
    {
        PwmTest_Stop();
        pwm_test_error = 3;
        return;
    }
    if ((selectedMask == 0U) ||
        ((requested != 0U) && (requested < 25U || requested > DRIVE_MAX_PERCENT || requested % 5U)) ||
        !(driveUseCalibration ? Drive_MixCalibrated(action, requested, selectedMask, &driveCalibration, wheelDuty)
                              : Drive_Mix(action, requested, selectedMask, wheelDuty)))
    {
        PwmTest_Stop();
        pwm_test_error = 1;
        return;
    }
    pwm_test_error = 0;
    unchanged = (requested == pwmTestApplied) && (motor == pwmTestMotor) &&
                (action == drive_applied_action);
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i)
        if (drive_applied_duty[i] != wheelDuty[i]) unchanged = 0U;
    if (unchanged)
    {
        return;
    }
    PwmTest_Stop();
    pwmTestMotor = motor;
    pwm_test_applied_motor = motor;
    if (requested == 0U)
    {
        return;
    }
    /* Zero-duty wheels stay disabled with EN and both direction pins GPIO LOW.
     * Prepare every driven channel and direction while ALL EN pins are LOW.
     * Do not change direction after enabling the first motor in a multi-motor mode. */
    for (i = 0; i < PWM_TEST_MOTOR_COUNT; ++i)
    {
        if ((selectedMask & (1UL << i)) == 0U || wheelDuty[i] == 0U) continue;
        dutyTicks = (uint16)(((uint32)pwmTestPeriod * wheelDuty[i] + 50U) / 100U);
        IfxGtm_Tom_Ch_setCompareShadow(&MODULE_GTM.TOM[0], pwmTestChannels[i],
                                     pwmTestPeriod, dutyTicks);
        IfxGtm_Tom_Tgc_setChannelForceUpdate(pwmTestTgc, pwmTestChannels[i], TRUE, TRUE);
        IfxGtm_Tom_Tgc_trigger(pwmTestTgc);
        IfxGtm_Tom_Tgc_setChannelForceUpdate(pwmTestTgc, pwmTestChannels[i], FALSE, FALSE);
        IfxPort_setPinHigh(motorDirPins[2U * i].port, motorDirPins[2U * i].pinIndex);
    }
    /* Only nonzero-duty motors run; phase-aligned edges are not required. */
    for (i = 0; i < PWM_TEST_MOTOR_COUNT; ++i)
    {
        if ((selectedMask & (1UL << i)) == 0U || wheelDuty[i] == 0U) continue;
        IfxGtm_Tom_Tgc_enableChannel(pwmTestTgc, pwmTestChannels[i], TRUE, TRUE);
        IfxGtm_Tom_Tgc_enableChannelOutput(pwmTestTgc, pwmTestChannels[i], TRUE, TRUE);
        IfxGtm_PinMap_setTomTout(pwmTestPins[i],
                               IfxPort_OutputMode_pushPull, IfxPort_PadDriver_cmosAutomotiveSpeed1);
    }
    pwmTestApplied = requested;
    pwm_test_applied_percent = requested;
    drive_applied_action = action;
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i) drive_applied_duty[i] = wheelDuty[i];
}
static void Motor_ReadPinLevels(void)
{
    uint32 i;
    uint32 enHigh = 0;
    uint32 dirHigh = 0;
    uint32 activeEn = (pwmTestApplied != 0U) ? PwmTest_MotorMask(pwmTestMotor) : 0U;
    uint32 expectedDir = 0;
    for (i = 0; i < PWM_TEST_MOTOR_COUNT; ++i)
    {
        /* ALL selection may drive only one side during a turn. */
        if (drive_applied_duty[i] == 0U) activeEn &= ~(1UL << i);
        if (activeEn & (1UL << i)) expectedDir |= 1UL << (2U * i);
    }
    for (i = 0; i < MOTOR_EN_COUNT; ++i)
    {
        if (IfxPort_getPinState(motorEnPins[i].port, motorEnPins[i].pinIndex))
        {
            enHigh |= (1UL << i);
        }
    }
    for (i = 0; i < MOTOR_DIR_COUNT; ++i)
    {
        if (IfxPort_getPinState(motorDirPins[i].port, motorDirPins[i].pinIndex))
        {
            dirHigh |= (1UL << i);
        }
    }
    motor_en_high_mask = enHigh;
    motor_dir_high_mask = dirHigh;
    motor_gpio_fault_latched |= (enHigh & (0xFU & ~activeEn))
                                | ((dirHigh ^ expectedDir) << MOTOR_EN_COUNT);
}
static WiredProtocol wiredProtocol;
#include "RadioProtocol.h"
static ControlRouter controlRouter;
static boolean wiredReady = TRUE;
static unsigned ticks;
static int MODULE_STM0;
static uint32 IfxStm_getLower(int *p) { (void)p;return ticks; }
static uint32 intervalTicks = 1;
static void Wired_Service(void) { WP_Poll(&wiredProtocol, ticks); }
static void Radio_Service(void) { CR_Poll(&controlRouter,&wiredProtocol,ticks); }
static void Radio_Report(void) {}
static void Radio_LinkReport(void) {}
static unsigned wired_armed, wired_reason, wired_valid_count, wired_invalid_count;
static unsigned wired_timeout_count, wired_tx_dropped;
static boolean wiredReplyPending;
static int MODULE_ASCLIN0;
static unsigned txFill;
static char txText[17];
static unsigned IfxAsclin_getTxFifoFillLevel(int *p) { (void)p; return txFill; }
static void IfxAsclin_writeTxData(int *p, uint32 byte) {
    (void)p; assert(txFill < 16); txText[txFill++] = (char)byte; txText[txFill] = 0;
}
static void IfxStm_waitTicks(int *p, uint32 n) { (void)p; (void)n; }

#include "SensorCanProtocol.h"
#include "ObstacleMonitor.h"
static uint32 can_bench_ready,can_bench_link_ok,can_bench_bus_off;
static uint32 sensor_can_valid[3],sensor_can_filtered[3],obstacle_state[3],obstacle_reason[3];
static void CanBench_Service(void) {} static void CanBench_Report(void) {}
static void SensorCan_Service(void) {} static void SensorCan_Report(void) {}
static void Obstacle_Service(void) {} static void Obstacle_Report(void) {}
#include "AutoDriveTc275.h"
#include "BenchDriveTc275.h"
#include "DriveTelemetryTc275.h"
#include "MotorCalibrationTc275.h"
#include "flash_mock.h"
#include "CalibrationPersistenceTc275.h"
static void Wired_Report(void)
{
    char response[16];
    int length, i;
    wired_armed = wiredProtocol.armed;
    wired_reason = wiredProtocol.reason;
    wired_valid_count = wiredProtocol.valid_count;
    wired_invalid_count = wiredProtocol.invalid_count;
    wired_timeout_count = wiredProtocol.timeout_count;
    if (!wiredReady || !wiredReplyPending) return;
    length = snprintf(response, sizeof(response), "M%s D%u A%u E%u\n",
                      wiredProtocol.motor == WP_MOTOR_ALL ? "ALL" :
                      wiredProtocol.motor == WP_MOTOR_RB ? "RB" :
                      wiredProtocol.motor == WP_MOTOR_RL ? "RL" :
                      wiredProtocol.motor == WP_MOTOR_RR ? "RR" :
                      wiredProtocol.motor == WP_MOTOR_AB ? "AB" :
                      (wiredProtocol.motor == WP_MOTOR_A ? "A" : "B"),
                      (unsigned int)pwmTestApplied, wiredProtocol.armed, wiredProtocol.reason);
    if (length > 0 && length < (int)sizeof(response) &&
        (unsigned int)length <= 16U - IfxAsclin_getTxFifoFillLevel(&MODULE_ASCLIN0))
    {
        for (i = 0; i < length; ++i) IfxAsclin_writeTxData(&MODULE_ASCLIN0, (uint32)response[i]);
    }
    else ++wired_tx_dropped;
    wiredReplyPending = FALSE; /* A full TX FIFO must never delay STOP/timeout. */
}
static void iteration(void) {

        Wired_Service();
        Radio_Service();
        Calibration_Service();
        CanBench_Service();
        SensorCan_Service();
        Obstacle_Service();
        AutoDrive_Service();
        BenchDrive_Service();
        if (!wiredReady || !pwmTestReady || motor_gpio_fault_latched || tc275_sync_timeout)
        {
            WP_Stop(&wiredProtocol, WP_HARDWARE_ERROR);
        }
        /* Manual commands or an explicitly started, leased AUTO session own duty. */
        pwm_test_request_motor = (uint32)wiredProtocol.motor;
        pwm_test_request_percent = (uint32)wiredProtocol.duty;
        drive_request_action = (uint32)wiredProtocol.action;
        driveUseCalibration = wiredProtocol.apply_calibration;
        driveCalibration = wiredProtocol.calibration; /* Coherent CPU0-owned copy, no ISR writer. */
        PwmTest_ApplyRequest();
        IfxStm_waitTicks(&MODULE_STM0, (uint32)intervalTicks);
        Motor_ReadPinLevels();
        if (motor_gpio_fault_latched != 0U)
        {
            PwmTest_Stop();
            pwm_test_error = 3;
            pwm_test_request_percent = 0;
            WP_Stop(&wiredProtocol, WP_HARDWARE_ERROR);
        }
        CR_Observe(&controlRouter, &wiredProtocol);
        Radio_Report();
        Radio_LinkReport();
        Wired_Report();
        CanBench_Report();
        SensorCan_Report();
        Obstacle_Report();
        BenchDrive_Report();
        Drive_Report();
        Calibration_Report();
        Calibration_NvmReport();
        tc275_heartbeat++;
        /* Keep CPU running: a halted CPU cannot service the serial lease. */
    
}
static void send(const char *s) {
    while(*s) WP_Byte(&wiredProtocol,(unsigned char)*s++,ticks);
    txFill=0; iteration();
}
static void stopped(void) {
    assert(!anyActive() && !pwmTestApplied && !pwm_test_applied_percent);
    assert(!wiredProtocol.armed && !wiredProtocol.duty);
    assert(MODULE_P02.value==0 && MODULE_P33.value==0);
}
static void healthy(void) {
    sensor_can_filtered[0]=700;sensor_can_filtered[1]=400;sensor_can_filtered[2]=500;
    can_bench_ready=can_bench_link_ok=1; can_bench_bus_off=0;
    for(unsigned c=0;c<3;++c) {sensor_can_valid[c]=1;obstacle_state[c]=OM_FAR;obstacle_reason[c]=OM_OK;}
}
static void reset(void) {
    CR_Init(&controlRouter);
    PwmTest_Stop(); MODULE_P02=(Ifx_P){0}; MODULE_P33=(Ifx_P){0};
    motor_gpio_fault_latched=0;tc275_sync_timeout=FALSE;pwm_test_error=0;
    ticks=0;tc275_stm_hz=1000;pwmTestReady=TRUE;pwmTestPeriod=1000;wiredReady=TRUE;txFill=0;
    healthy(); WP_Init(&wiredProtocol,1000,250);iteration();stopped();
    assert(!wiredProtocol.bench_enabled && !bench_drive_ready);
}
static void running(unsigned m,unsigned duty) {
    static const unsigned masks[]={1,2,3,4,8,12,15};
    assert(wiredProtocol.armed && wiredProtocol.duty==duty && bench_drive_ready);
    assert(pwmTestApplied==duty && pwmTestMotor==m);
    unsigned mask=masks[m];
    if(wiredProtocol.action==DRIVE_LEFT) mask &= 10U;
    if(wiredProtocol.action==DRIVE_RIGHT) mask &= 5U;
    for(unsigned c=0;c<4;++c) {
        assert(!!active(c)==!!(mask&(1U<<c)));
        if(!(mask&(1U<<c))) {
            assert(!muxPwm[c] && !channelEnabled[c] && !outputEnabled[c]);
            assert(!(MODULE_P02.value & (1U<<(4+c))));
            assert(!(MODULE_P33.value & (3U<<(2*c))));
        }
    }
}
static int legacy_cases(void) {
    const char *selects[]={"MOTOR A\n","MOTOR B\n","MOTOR AB\n","MOTOR RL\n","MOTOR RR\n","MOTOR RB\n","MOTOR ALL\n"};
    for(unsigned m=0;m<7;++m) {
        reset();send(selects[m]);
        send("ARM\nPWM 50\n");stopped();assert(wiredProtocol.reason==WP_BENCH_LOCKED);
        send("BENCH ON\n");stopped();assert(bench_drive_ready);
        send("PWM 50\n");stopped();
        send("ARM\nPWM 25\n");running(m,25);
        send("PWM 50\n");running(m,50);
        send("STOP\n");stopped();send("PWM 50\n");stopped();
        send("ARM\nPWM 50\n");running(m,50);
        send("BENCH OFF\n");stopped();assert(!bench_drive_ready);
        send("BENCH ON\nPWM 50\n");stopped(); /* Mode enable never arms. */
        for(unsigned c=0;c<3;++c) {
            for(unsigned kind=0;kind<3;++kind) {
                healthy();send("ARM\nPWM 50\n");running(m,50);
                if(kind==0) sensor_can_valid[c]=0;
                if(kind==1) obstacle_state[c]=OM_UNKNOWN;
                if(kind==2) obstacle_state[c]=OM_NEAR;
                txFill=16;iteration();stopped();
                assert(wiredProtocol.reason==(kind==2?WP_OBSTACLE:WP_SENSOR_NOT_READY));
                healthy();iteration();stopped(); /* Recovery alone cannot rearm. */
                send("STATUS\nOBSTACLE\nSENSORS\nPWM 50\n");stopped();
                send("ARM\nPWM 50\n");running(m,50);
            }
        }
        for(unsigned kind=0;kind<3;++kind) {
            healthy();send("ARM\nPWM 50\n");running(m,50);
            if(kind==0) can_bench_ready=0;
            if(kind==1) can_bench_link_ok=0;
            if(kind==2) can_bench_bus_off=1;
            iteration();stopped();assert(wiredProtocol.reason==WP_CAN_ERROR);
            healthy();send("PWM 50\n");stopped();
        }
        send("ARM\nPWM 50\n");running(m,50);
        ticks+=1000;iteration();stopped();assert(wiredProtocol.reason==WP_TIMEOUT);
        send("PWM 50\n");stopped();send("ARM\nPWM 50\n");running(m,50);
        WP_Fault(&wiredProtocol,WP_UART_ERROR);iteration();stopped();
        send("\nPWM 50\n");stopped();send("ARM\nPWM 50\n");running(m,50);
        send("PWM 99\n");stopped();
        send("ARM\nPWM 50\n");running(m,50);
        send(selects[m]);stopped();
        send("ARM\nPWM 50\n");running(m,50);
        MODULE_P33.forceHigh=2U;iteration();stopped();assert(motor_gpio_fault_latched);
        MODULE_P33.forceHigh=0;send("ARM\nPWM 50\n");stopped();
        assert(wiredProtocol.reason==WP_HARDWARE_ERROR);
        reset();send("BENCH ON\n");send(selects[m]);send("ARM\nPWM 50\n");
        tc275_sync_timeout=TRUE;iteration();stopped();
        reset();send("BENCH ON\n");send(selects[m]);send("ARM\nPWM 50\n");
        wiredReady=FALSE;iteration();stopped();
    }
    reset();send("BENCH ON\n");
    txFill=0;BenchDrive_Report(); /* Force a fresh query for exact report check. */
    ++wiredProtocol.status_count;txFill=0;BenchDrive_Report();assert(!strcmp(txText,"GATE B1 R1 E0\n"));
    obstacle_state[1]=OM_NEAR;BenchDrive_Service();
    txFill=16;BenchDrive_Report();assert(txFill==16);
    txFill=0;BenchDrive_Report();assert(!strcmp(txText,"GATE B1 R0 E9\n"));
    reset();send("BENCH ON\n");ticks=UINT32_MAX-500;send("ARM\nPWM 50\n");
    ticks=499;iteration();stopped();assert(wiredProtocol.reason==WP_TIMEOUT);
    puts("PASS actual motor loop: 7 selections/25+50%, default lock, explicit mode+ARM, each sensor N/U/invalid stop, CAN/init/bus-off stop, STOP/UART/timeout/hardware stop, no automatic restart, FIFO and tick wrap");
    return 0;
}
/* Exercise real parser, mixer, GPIO adapter and report with RAM profiles. */
static void cal_line(const char *expected) {
    txFill=0;txText[0]=0;Calibration_Report();assert(!strcmp(txText,expected));
}
static void calibration_cases(void) {
    unsigned out[4], lease;
    DriveCalibration c;
    Drive_CalibrationInit(&c);
    for(unsigned m=0;m<=51;++m) for(unsigned g=0;g<=101;++g) {
        c.minimum[0]=m;c.gain[0]=g;
        int valid=(m==0 || (m>=25 && m<=50)) && g>=50 && g<=100;
        assert(Drive_MixCalibrated(DRIVE_LEFT,50,15,&c,out)==valid);
        for(unsigned w=0;w<4;++w) assert(out[w]<=50 && (valid || out[w]==0));
        if(valid) {
            assert(out[0]==0 && out[1]==50 && out[2]==0 && out[3]==50);
            assert(Drive_MixCalibrated(DRIVE_RIGHT,50,15,&c,out));
            unsigned expected=(50*g+50)/100; if(expected<m) expected=m;
            assert(out[0]==expected && out[1]==0 && out[2]==50 && out[3]==0);
            assert(Drive_MixCalibrated(DRIVE_STOP,0,15,&c,out));
            for(unsigned w=0;w<4;++w) assert(out[w]==0);
            assert(Drive_MixCalibrated(DRIVE_FORWARD,50,2,&c,out));
            assert(out[0]==0 && out[1]==50 && out[2]==0 && out[3]==0);
        }
    }
    reset();
    for(unsigned w=0;w<4;++w) assert(wiredProtocol.calibration.minimum[w]==0 && wiredProtocol.calibration.gain[w]==100);
    send("CAL FL 40 100\nCAL FR 25 90\nCAL RL 45 100\nCAL RR 50 100\n");stopped();
    c=wiredProtocol.calibration;
    assert(c.minimum[0]==40 && c.minimum[1]==25 && c.minimum[2]==45 && c.minimum[3]==50 && c.gain[1]==90);
    const char *bad[]={"CAL XX 40 100\n","CAL FL 24 100\n","CAL FL 51 100\n","CAL FL 40 49\n",
        "CAL FL 40 101\n","CAL FL +40 90\n","CAL FL 40 90x\n","CAL FL 40\n","CAL FL 40 90 \n",
        "CAL FL 4000 90\n","CAL FL 40 -90\n","CAL FL 40  90\n"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);++i) {
        send(bad[i]);stopped();assert(wiredProtocol.reason==WP_BAD_COMMAND);
        assert(!memcmp(&c,&wiredProtocol.calibration,sizeof c));
    }
    send("BENCH ON\nARM\n");assert(wiredProtocol.armed && !wiredProtocol.duty);
    send("CAL RESET\n");stopped();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    assert(!memcmp(&c,&wiredProtocol.calibration,sizeof c));
    send("ARM\nDRIVE F 50\n");running(WP_MOTOR_ALL,50);
    assert(drive_applied_duty[0]==50 && drive_applied_duty[1]==45 && drive_applied_duty[2]==50 && drive_applied_duty[3]==50);
    /* Same base/action/motor must still refresh outputs when switching raw/calibrated. */
    send("PWM 50\n");for(unsigned w=0;w<4;++w) assert(drive_applied_duty[w]==50);
    send("DRIVE F 50\n");assert(drive_applied_duty[1]==45);
    send("DRIVE L 50\n");assert(drive_applied_duty[0]==0 && drive_applied_duty[1]==45 && drive_applied_duty[2]==0 && drive_applied_duty[3]==50);
    lease=wiredProtocol.last_command;ticks+=100;send("CAL\n");assert(wiredProtocol.last_command==lease);
    send("CAL FL 35 100\n");stopped();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    assert(!memcmp(&c,&wiredProtocol.calibration,sizeof c));
    const char *select[]={"MOTOR A\n","MOTOR B\n","MOTOR RL\n","MOTOR RR\n"};
    for(unsigned w=0;w<4;++w) for(unsigned duty=25;duty<=50;duty+=5) {
        char command[16];send(select[w]);snprintf(command,sizeof command,"ARM\nPWM %u\n",duty);send(command);
        for(unsigned j=0;j<4;++j) assert(drive_applied_duty[j]==(w==j?duty:0));
        send("STOP\n");stopped();
    }
    /* Nonzero minima must never create output on a safety stop or recovery. */
    const char *actions[]={"DRIVE F 50\n","DRIVE L 50\n","DRIVE R 50\n"};
    for(unsigned a=0;a<3;++a) for(unsigned fault=0;fault<17;++fault) {
        reset();send("CAL FL 40 100\nCAL FR 45 90\nCAL RL 45 100\nCAL RR 50 100\nBENCH ON\nARM\n");send(actions[a]);
        if(fault<9) {
            unsigned s=fault/3, kind=fault%3;
            if(kind==0) sensor_can_valid[s]=0;
            if(kind==1) obstacle_state[s]=OM_UNKNOWN;
            if(kind==2) obstacle_state[s]=OM_NEAR;
        } else if(fault==9) can_bench_ready=0;
        else if(fault==10) can_bench_link_ok=0;
        else if(fault==11) can_bench_bus_off=1;
        else if(fault==12) ticks+=1000;
        else if(fault==13) WP_Fault(&wiredProtocol,WP_UART_ERROR);
        else if(fault==14) send("STOP\n");
        else if(fault==15) send("BENCH OFF\n");
        else MODULE_P33.forceHigh=2;
        iteration();stopped();for(unsigned w=0;w<4;++w) assert(drive_applied_duty[w]==0);
        healthy();iteration();stopped();send(actions[a]);stopped();
    }
    reset();send("CAL FL 40 100\nBENCH OFF\nSTOP\n");assert(wiredProtocol.calibration.minimum[0]==40);
    lease=wiredProtocol.last_command;ticks+=50;send("CAL FL 45 95\n");assert(wiredProtocol.last_command==lease);stopped();
    /* Snapshot stays coherent while settings change and TX is full. */
    calibrationReportLine=4;calibrationReportedRequest=wiredProtocol.calibration_status_count;
    ++wiredProtocol.calibration_status_count;txFill=16;Calibration_Report();assert(calibrationReportLine==0 && txFill==16);
    wiredProtocol.calibration.minimum[0]=50;++wiredProtocol.calibration_status_count;
    cal_line("CAL FL 45 95\n");cal_line("CAL FR 0 100\n");cal_line("CAL RL 0 100\n");cal_line("CAL RR 0 100\n");
    cal_line("CAL FL 50 95\n");cal_line("CAL FR 0 100\n");cal_line("CAL RL 0 100\n");cal_line("CAL RR 0 100\n");
    send("CAL RESET\n");stopped();
    for(unsigned w=0;w<4;++w) assert(wiredProtocol.calibration.minimum[w]==0 && wiredProtocol.calibration.gain[w]==100);
    puts("PASS RAM calibration: bounds, strict parsing, stopped-only settings, unchanged rejected profiles, raw steps, calibrated PWM, all safety stops/no restart, lease, coherent FIFO reports");
}
static void routed(const char *s,unsigned radio) {
    while(*s) CR_Byte(&controlRouter,&wiredProtocol,radio,(unsigned char)*s++,ticks,1);
    txFill=0;iteration();
}
static void wireless(const char *payload) {
    char frame[40];assert(RP_Encode(frame,controlRouter.epoch,controlRouter.sequence+1,payload));routed(frame,1);
}
static void radio_start(void) {
    reset();routed("CAL FL 40 100\nCAL FR 40 100\nCAL RL 40 100\nCAL RR 45 100\nLINK RADIO\n",0);
    assert(controlRouter.owner && !wiredProtocol.bench_enabled && !controlRouter.active);
    routed("HELLO\n",1);assert(controlRouter.active && !wiredProtocol.armed);
    wireless("MOTOR ALL");wireless("BENCH ON");wireless("ARM");wireless("DRIVE L 60");running(WP_MOTOR_ALL,60);
    assert(drive_applied_duty[0]==0 && drive_applied_duty[1]==60 && drive_applied_duty[2]==0 && drive_applied_duty[3]==60);
}
static void wireless_boot_cases(void) {
    reset();routed("HELLO RADIO\n",1);stopped();
    assert(controlRouter.owner && controlRouter.active && controlRouter.ready_reply && controlRouter.epoch);
    assert(!wiredProtocol.bench_enabled && !wiredProtocol.auto_mode);
    for(unsigned i=0;i<4;++i) assert(wiredProtocol.calibration.minimum[i]==0);
    wireless("BENCH ON");wireless("ARM");wireless("DRIVE F 60");running(WP_MOTOR_ALL,60);
    uint32_t old=controlRouter.epoch;
    routed("HELLO RADIO\n",1);stopped();assert(controlRouter.epoch!=old && !wiredProtocol.bench_enabled);
    char frame[40];RP_Encode(frame,old,99,"DRIVE F 60");routed(frame,1);stopped();assert(!controlRouter.active);
    /* An idle but bench-enabled USB owner and an armed USB owner both refuse. */
    reset();routed("BENCH ON\n",0);unsigned rejected=controlRouter.rejected;
    routed("HELLO RADIO\n",1);stopped();assert(!controlRouter.owner && controlRouter.rejected==rejected+1);
    routed("ARM\nPWM 50\n",0);running(WP_MOTOR_A,50);unsigned lease=wiredProtocol.last_command;
    routed("HELLO RADIO\n",1);running(WP_MOTOR_A,50);
    assert(!controlRouter.owner && wiredProtocol.last_command==lease);
    routed("STOP\nBENCH OFF\n",0);routed("HELLO RADIO\n",1);stopped();assert(controlRouter.owner);
    reset();routed("HELLO RADIX\nHELLO\nLINK RADIO\n",1);stopped();assert(!controlRouter.owner);
    const char *s="HELLO RADIO\n";
    while(*s) CR_Byte(&controlRouter,&wiredProtocol,1,(unsigned char)*s++,ticks,0);
    assert(!controlRouter.owner && !controlRouter.active);
    reset();puts("PASS wireless-only boot: stopped claim, explicit start, stopped reconnect/new epoch, no stale replay, busy USB refusal, no init/malformed grant");
}
static void radio_cases(void) {
    wireless_boot_cases();
    char f[40],copy[40],*payload;uint32_t epoch;unsigned seq;
    assert(RP_Crc("123456789",9)==0x29B1);
    assert(RP_Encode(f,0x12345678,1,"ARM"));strcpy(copy,f);copy[strlen(copy)-1]=0;
    assert(RP_Decode(copy,&epoch,&seq,&payload) && epoch==0x12345678 && seq==1 && !strcmp(payload,"ARM"));
    FILE *gold=fopen("output/hc12-2026-12-01/golden-frame.txt","wb");assert(gold);fputs(f,gold);fclose(gold);
    assert(!RP_Encode(f,1,65536,"ARM"));
    reset();routed("LINK RADIO\n",0);assert(controlRouter.owner);routed("LINK USB\n",0);assert(!controlRouter.owner);
    routed("BENCH ON\nARM\nPWM 40\n",0);running(WP_MOTOR_A,40);
    routed("LINK RADIO\n",0);stopped();assert(!controlRouter.owner && wiredProtocol.reason==WP_BAD_COMMAND);
    routed("LINK RADIO\nHELLO\n",1);assert(!controlRouter.owner); /* Radio cannot grant itself control. */
    for(unsigned fault=0;fault<18;++fault) {
        radio_start();unsigned lease=wiredProtocol.last_command;
        ticks+=100;routed("ARM\nPWM 50\nCAL RR 25 50\nBENCH ON\nSTATUS\n",0);
        assert(wiredProtocol.last_command==lease && wiredProtocol.calibration.minimum[3]==45);
        running(WP_MOTOR_ALL,60);
        if(fault<9) {
            unsigned sensor=fault/3,kind=fault%3;
            if(kind==0) sensor_can_valid[sensor]=0;
            if(kind==1) obstacle_state[sensor]=OM_UNKNOWN;
            if(kind==2) obstacle_state[sensor]=OM_NEAR;
        } else if(fault==9) can_bench_ready=0;
        else if(fault==10) can_bench_link_ok=0;
        else if(fault==11) can_bench_bus_off=1;
        else if(fault==12) ticks+=1000;
        else if(fault==13) CR_Fault(&controlRouter,&wiredProtocol,WP_UART_ERROR);
        else if(fault==14) MODULE_P33.forceHigh=2;
        else if(fault==15) routed("STOP\n",0);
        else if(fault==16) routed("STOP\n",1);
        else {RP_Encode(f,controlRouter.epoch,controlRouter.sequence+1,"ARM");f[16]='Z';routed(f,1);}
        iteration();stopped();assert(!controlRouter.active);
        healthy();iteration();stopped();wireless("ARM");wireless("DRIVE F 60");stopped();
    }
    radio_start();unsigned lease=wiredProtocol.last_command;
    RP_Encode(f,controlRouter.epoch,controlRouter.sequence,"DRIVE F 60");ticks+=50;routed(f,1);
    stopped();assert(wiredProtocol.last_command==lease && !controlRouter.active);
    uint32_t old=controlRouter.epoch;routed("HELLO\n",1);assert(controlRouter.epoch!=old);
    RP_Encode(f,old,60000,"ARM");routed(f,1);stopped();assert(!controlRouter.active);
    radio_start();routed("LINK USB\n",0);stopped();assert(!controlRouter.owner && !wiredProtocol.bench_enabled);
    wireless("ARM");stopped();routed("BENCH ON\nARM\nPWM 40\n",0);running(WP_MOTOR_ALL,40);
    radio_start();routed("@1234",1);ticks+=250;iteration();stopped();assert(!controlRouter.active);
    radio_start();routed("AR",0);ticks+=250;iteration();running(WP_MOTOR_ALL,60); /* Non-owner partial input cannot refresh/ARM. */
    routed("M\n",1);stopped();assert(!controlRouter.active); /* Separate buffers cannot splice commands. */
    reset();routed("BENCH ON\nAR",0);ticks+=250;iteration();stopped();
    routed("M\nPWM 50\n",0);stopped();
    radio_start();routed("@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@\n",1);stopped();assert(!controlRouter.active);
    radio_start();controlRouter.sequence=65534;wireless("STATUS");assert(controlRouter.sequence==65535);
    RP_Encode(f,controlRouter.epoch,0,"ARM");routed(f,1);stopped();
    /* STOP CHECK is correlated even when the last movement frame was lost.
     * It revokes motion, never renews the lease, and duplicate checks are safe. */
    radio_start();lease=wiredProtocol.last_command;
    unsigned stopSeq=controlRouter.sequence+2; /* skipped frame never reached board */
    routed("STOP\n",1);RP_Encode(f,controlRouter.epoch,stopSeq,"STOP CHECK");
    ticks+=100;routed(f,1);stopped();
    assert(!controlRouter.active && controlRouter.reply_sequence==stopSeq && wiredProtocol.reason==WP_OK);
    assert(wiredProtocol.last_command==lease);
    ticks+=100;routed(f,1);stopped();assert(wiredProtocol.reason==WP_OK && controlRouter.reply_sequence==stopSeq);
    wireless("ARM");stopped();assert(!controlRouter.active);
    RP_Encode(f,controlRouter.epoch,stopSeq-1,"STOP CHECK");routed(f,1);
    assert(wiredProtocol.reason==WP_BAD_COMMAND && controlRouter.reply_sequence==stopSeq);
    old=controlRouter.epoch;routed("HELLO\n",1);
    RP_Encode(f,old,stopSeq+1,"STOP CHECK");routed(f,1);stopped();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    radio_start();lease=wiredProtocol.last_command;wireless("STOP CHECK");stopped();
    assert(!controlRouter.active && wiredProtocol.last_command==lease); /* raw STOP lost */
    radio_start();routed("LINK USB\n",0);unsigned replies=controlRouter.reply_count;
    wireless("STOP CHECK");assert(!controlRouter.owner && controlRouter.reply_count==replies);
    reset();puts("PASS radio route + actual motor loop: CRC/session/sequence, explicit USB ownership, per-source buffering, calibrated actions, every safety stop, no replay/rearm, overflow/partial/sequence exhaustion");
}
static void auto_start(unsigned int action) {
    reset();
    if(action==DRIVE_LEFT) { obstacle_state[2]=OM_NEAR;sensor_can_filtered[2]=850; }
    if(action==DRIVE_RIGHT) { obstacle_state[1]=OM_NEAR;sensor_can_filtered[1]=750; }
    send("BENCH ON\nAUTO ON\nAUTO START\n");
    assert(wiredProtocol.auto_mode && wiredProtocol.auto_active && wiredProtocol.armed);
    assert(!anyActive() && !wiredProtocol.duty); /* Settling cannot energize a motor. */
    ticks+=150;iteration();running(WP_MOTOR_ALL,60);
    assert(drive_applied_action==action);
}
static void auto_cases(void) {
    AvoidanceInput in={{700,400,500},{1,1,1},{OM_FAR,OM_FAR,OM_FAR},{0,0,0}};
    AvoidanceState state={0};
    AvoidanceDecision d;
    char reply[16];
    for(unsigned l=0;l<3;++l) for(unsigned r=0;r<3;++r) {
        in.state[1]=l;in.state[2]=r;d=AP_Select(&in,DRIVE_STOP);
        if(l==OM_UNKNOWN || r==OM_UNKNOWN) assert(d.reason==AP_SENSOR && d.action==DRIVE_STOP);
        else if(l==OM_NEAR && r==OM_NEAR) assert(d.reason==AP_BLOCKED && d.action==DRIVE_STOP);
        else assert(d.reason==AP_OK && d.action==(l==OM_NEAR?DRIVE_RIGHT:r==OM_NEAR?DRIVE_LEFT:DRIVE_FORWARD));
    }
    in.state[1]=in.state[2]=OM_FAR;
    in.value[0]=450;d=AP_Select(&in,DRIVE_STOP);assert(d.action==DRIVE_LEFT);
    in.value[1]=600;in.value[2]=250;d=AP_Select(&in,DRIVE_STOP);assert(d.action==DRIVE_RIGHT);
    in.value[0]=549;d=AP_Select(&in,DRIVE_LEFT);assert(d.action==DRIVE_LEFT);
    in.value[0]=550;d=AP_Select(&in,DRIVE_LEFT);assert(d.action==DRIVE_FORWARD);
    in.value[0]=200;d=AP_Select(&in,DRIVE_STOP);assert(d.reason==AP_BLOCKED);
    in.value[0]=700;in.value[1]=199;d=AP_Select(&in,DRIVE_STOP);assert(d.reason==AP_SENSOR);
    in.value[1]=200;d=AP_Select(&in,DRIVE_STOP);assert(d.action==DRIVE_FORWARD);
    in.reason[1]=OM_RANGE;d=AP_Select(&in,DRIVE_STOP);assert(d.reason==AP_SENSOR);in.reason[1]=0;
    assert(AP_Guard(&in,99)==AP_BLOCKED);
    in.state[1]=OM_NEAR;assert(AP_Guard(&in,DRIVE_LEFT)==AP_BLOCKED);
    assert(AP_Guard(&in,DRIVE_RIGHT)==AP_OK);in.state[1]=OM_FAR;
    /* Unsigned clock wrap and exact transition/turn limits. */
    in.value[0]=400;d=AP_Step(&state,&in,UINT32_MAX-100,150,1500);assert(d.action==DRIVE_STOP);
    d=AP_Step(&state,&in,48,150,1500);assert(d.action==DRIVE_STOP);
    d=AP_Step(&state,&in,49,150,1500);assert(d.action==DRIVE_LEFT);
    d=AP_Step(&state,&in,1399,150,1500);assert(d.reason==AP_TURN_LIMIT && d.action==DRIVE_STOP);

    for(unsigned action=DRIVE_FORWARD;action<=DRIVE_RIGHT;++action) {
        auto_start(action);
        RP_Status(reply,sizeof reply,&wiredProtocol,pwmTestApplied,drive_applied_action);
        assert(reply[0]=='A' && reply[1]=="SFLR"[action]);
        unsigned lease=wiredProtocol.last_command;
        ticks+=100;send("STATUS\nDRIVE\nSENSORS\n");assert(wiredProtocol.last_command==lease);
        send("AUTO KEEP\n");assert(wiredProtocol.last_command==ticks);
        send("STOP\n");stopped();assert(!wiredProtocol.auto_active);
        healthy();iteration();stopped();send("AUTO KEEP\n");stopped();
    }
    /* Perception changes select new actions without a new manual drive command. */
    auto_start(DRIVE_FORWARD);sensor_can_filtered[0]=400;
    ticks=200;iteration();assert(!anyActive() && wiredProtocol.armed);
    ticks=349;iteration();assert(!anyActive());
    ticks=350;iteration();running(WP_MOTOR_ALL,60);assert(drive_applied_action==DRIVE_LEFT);
    sensor_can_filtered[0]=549;ticks=400;iteration();assert(drive_applied_action==DRIVE_LEFT);
    sensor_can_filtered[0]=550;ticks=450;iteration();assert(!anyActive());
    ticks=600;iteration();assert(drive_applied_action==DRIVE_FORWARD);running(WP_MOTOR_ALL,60);
    /* A left/right flip cannot reset the overall turn deadline. KEEP is only a lease. */
    auto_start(DRIVE_LEFT);
    for(unsigned t=200;t<1500;t+=200) {
        ticks=t;healthy();obstacle_state[(t/200)%2?1:2]=OM_NEAR;send("AUTO KEEP\n");
    }
    ticks=1500;send("AUTO KEEP\n");stopped();assert(auto_drive_reason==AP_TURN_LIMIT);

    for(unsigned action=DRIVE_FORWARD;action<=DRIVE_RIGHT;++action) for(unsigned fault=0;fault<16;++fault) {
        auto_start(action);
        if(fault<3) sensor_can_valid[fault]=0;
        else if(fault<6) obstacle_state[fault-3]=OM_UNKNOWN;
        else if(fault==6) {obstacle_state[0]=OM_NEAR;sensor_can_filtered[0]=180;}
        else if(fault==7) obstacle_state[1]=obstacle_state[2]=OM_NEAR;
        else if(fault==8) can_bench_ready=0;
        else if(fault==9) can_bench_link_ok=0;
        else if(fault==10) can_bench_bus_off=1;
        else if(fault==11) ticks=1000;
        else if(fault==12) WP_Fault(&wiredProtocol,WP_UART_ERROR);
        else if(fault==13) MODULE_P33.forceHigh=2;
        else if(fault==14) send("BENCH OFF\n");
        else tc275_stm_hz=0;
        txFill=16;iteration();stopped();assert(!wiredProtocol.auto_active);
        healthy();iteration();stopped();send("AUTO KEEP\n");stopped();
    }
    /* Mode transitions require confirmed stop; manual packets cannot override AUTO. */
    const char *bad[]={"AUTO OFF\n","AUTO ON\n","AUTO START\n","ARM\n","DRIVE F 60\n","PWM 50\n"};
    for(unsigned i=0;i<sizeof bad/sizeof bad[0];++i) {
        auto_start(DRIVE_FORWARD);send(bad[i]);stopped();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    }
    reset();send("AUTO START\n");stopped();send("AUTO ON\nAUTO START\n");stopped();
    reset();send("BENCH ON\nARM\nDRIVE F 60\nAUTO ON\n");stopped();assert(!wiredProtocol.auto_mode);
    /* Explicit STOP + START in one UART batch must start a new settling interval. */
    auto_start(DRIVE_FORWARD);ticks=200;send("STOP\nAUTO START\n");assert(!anyActive() && wiredProtocol.armed);
    ticks=350;iteration();running(WP_MOTOR_ALL,60);
    /* Radio ownership, HELLO reset and missing KEEP have the same stop semantics. */
    reset();routed("LINK RADIO\n",0);routed("HELLO\n",1);
    wireless("BENCH ON");wireless("AUTO ON");wireless("AUTO START");
    ticks=150;iteration();running(WP_MOTOR_ALL,60);
    routed("AUTO KEEP\n",0);assert(wiredProtocol.last_command==0); /* Non-owner cannot renew. */
    ticks=1000;iteration();stopped();assert(!controlRouter.active);
    healthy();routed("HELLO\n",1);stopped();assert(!wiredProtocol.auto_mode && !wiredProtocol.auto_active);
    wireless("AUTO KEEP");stopped();assert(!controlRouter.active);
    reset();
    puts("PASS B7 avoidance: policy boundaries, side guards, hysteresis, settling, turn budget/wrap, real PWM, all faults, modes, lease, no restart, radio ownership");
}
static void storage_cases(void) {
    reset();mockClear();Calibration_Load();
    assert(!calibrationStore.valid && !wiredProtocol.armed);
    send("BENCH ON\nARM\nPWM 50\n");unsigned before=flashErases;
    send("CAL SAVE\n");stopped();assert(wiredProtocol.reason==WP_BAD_COMMAND && flashErases==before);
    send("CAL SAVE\n");assert(!wiredProtocol.nvm_pending); /* Bench ON still rejects. */
    send("BENCH OFF\nCAL FL 40 100\nCAL FR 40 100\nCAL RL 40 100\nCAL RR 45 100\n");
    DriveCalibration saved=wiredProtocol.calibration;
    send("CAL SAVE\nARM\nBENCH ON\nAUTO START\nCAL FL 50 50\n");
    assert(wiredProtocol.nvm_pending && !wiredProtocol.armed && !wiredProtocol.bench_enabled);
    assert(CS_Equal(&saved,&wiredProtocol.calibration));stopped();
    /* Keep main-loop services running during flash busy; no motor output. */
    flashBusy=1;
    for(unsigned i=0;i<10;++i) {send("STATUS\nNVM\nCAL\nSTOP\n");stopped();}
    flashBusy=0;
    for(unsigned i=0;i<40 && wiredProtocol.nvm_pending;++i) {txFill=16;iteration();stopped();}
    assert(!wiredProtocol.nvm_pending && calibrationStore.valid && calibrationStore.error==0);
    nvmReported=wiredProtocol.nvm_status_count-1;txFill=0;Calibration_NvmReport();
    assert(!strcmp(txText,"NVM V1 D0 E0\n"));
    reset();Calibration_Load();stopped();assert(CS_Equal(&saved,&wiredProtocol.calibration));
    send("NVM\n");assert(!wiredProtocol.armed);
    /* Non-owner USB cannot save; radio allowlist still rejects storage mutation. */
    controlRouter.owner=1;strcpy(controlRouter.usb_line,"CAL SAVE");
    CR_UsbLine(&controlRouter,&wiredProtocol,ticks,1);assert(!wiredProtocol.nvm_pending);
    controlRouter.owner=0;send("CAL FL 45 100\nCAL SAVE\n");flashBusy=1;ticks+=2000;
    iteration();assert(calibrationStore.error==CS_TIMEOUT && wiredProtocol.nvm_pending);
    send("STOP\nARM\nBENCH ON\n");stopped();assert(wiredProtocol.nvm_pending);
    flashBusy=0;reset();Calibration_Load();assert(CS_Equal(&saved,&wiredProtocol.calibration));
    reset();mockClear();Calibration_Load();
    puts("PASS B8 real main loop: stopped-only save, batch/ARM lock, FIFO retries, boot load without motion, ownership, timeout lock until reboot");
}

static void check_drive(unsigned action, unsigned left, unsigned right) {
    assert(wiredProtocol.motor == WP_MOTOR_ALL && wiredProtocol.action == action);
    running(WP_MOTOR_ALL,50);
    assert(drive_applied_action == action);
    for(unsigned i=0;i<4;++i) {
        unsigned expected=(i==0 || i==2)?left:right;
        assert(drive_applied_duty[i]==expected && (!expected || compareDuty[i]==expected*10));
    }
}
static void check_stop_action(void) {
    stopped();assert(wiredProtocol.action==DRIVE_STOP && drive_applied_action==DRIVE_STOP);
    for(unsigned i=0;i<4;++i) assert(drive_applied_duty[i]==0);
}
static void telemetry_line(const char *expected) {
    txFill=0;txText[0]=0;Drive_Report();assert(!strcmp(txText,expected));
}
/* Check the new preset after reboot and with the saved measured minima. */
static void raised_drive_cases(void) {
    const char *commands[]={"DRIVE F 60\n","DRIVE L 60\n","DRIVE R 60\n"};
    for(unsigned profile=0;profile<2;++profile) for(unsigned a=0;a<3;++a) {
        reset();
        if(profile) send("CAL FL 40 100\nCAL FR 40 100\nCAL RL 40 100\nCAL RR 45 100\n");
        send("BENCH ON\nARM\n");send(commands[a]);running(WP_MOTOR_ALL,60);
        for(unsigned w=0;w<4;++w) {
            unsigned inner=(a==1 && (w==0 || w==2)) || (a==2 && (w==1 || w==3));
            unsigned expected=inner?0:60;
            assert(drive_applied_duty[w]==expected && (!expected || compareDuty[w]==expected*10));
        }
        send("STOP\n");check_stop_action();
        send(commands[a]);check_stop_action(); /* Explicit ARM still required. */
    }
    /* Change F/L/R directly with nonzero minima: stopped sides must stay GPIO LOW. */
    for(unsigned from=0;from<3;++from) for(unsigned to=0;to<3;++to) {
        reset();send("CAL FL 50 100\nCAL FR 50 100\nCAL RL 50 100\nCAL RR 50 100\nBENCH ON\nARM\n");
        send(commands[from]);send(commands[to]);running(WP_MOTOR_ALL,60);
        for(unsigned w=0;w<4;++w) {
            unsigned inner=(to==1 && (w==0 || w==2)) || (to==2 && (w==1 || w==3));
            assert(drive_applied_duty[w]==(inner?0:60));
        }
        send("STOP\n");check_stop_action();
    }
    reset();send("BENCH ON\nARM\nDRIVE F 60\n");running(WP_MOTOR_ALL,60);
    send("DRIVE F 61\n");check_stop_action();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    send("ARM\nDRIVE F 65\n");check_stop_action();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    send("ARM\nDRIVE L 60\n");driveReportLine=5;driveReportAction=99;
    telemetry_line("DRV L D60\n");telemetry_line("OUT FL D0\n");telemetry_line("OUT FR D60\n");
    telemetry_line("OUT RL D0\n");telemetry_line("OUT RR D60\n");
    send("STOP\n");check_stop_action();
    /* Inactive side EN or direction HIGH must still latch a hardware fault. */
    for(unsigned side=1;side<=2;++side) for(unsigned pinFault=0;pinFault<2;++pinFault) {
        reset();send("BENCH ON\nARM\n");send(commands[side]);running(WP_MOTOR_ALL,60);
        unsigned wheel=side==1?0:1;
        if(pinFault==0) MODULE_P02.forceHigh=1U<<(4+wheel);
        else MODULE_P33.forceHigh=1U<<(2*wheel);
        iteration();check_stop_action();assert(motor_gpio_fault_latched && wiredProtocol.reason==WP_HARDWARE_ERROR);
    }
    puts("PASS raised drive preset: 60/0 actual PWM with unset/saved calibration, strict upper bound, explicit ARM, STOP, applied telemetry");
}
static void ai_clear(void) {
    healthy();sensor_can_filtered[0]=2000;sensor_can_filtered[1]=250;sensor_can_filtered[2]=250;
}
static void ai_start(void) {
    reset();ai_clear();
    send("BENCH ON\nAUTO ON\nAUTO START\n");
    assert(wiredProtocol.armed && wiredProtocol.auto_active && !anyActive());
    assert(ai_mode==2U);
    assert(ai_requested_action==DRIVE_FORWARD);
    ticks=150;iteration();running(WP_MOTOR_ALL,60);
}
int main(void) {
    AvoidanceInput in={{2000,250,250},{1,1,1},{OM_FAR,OM_FAR,OM_FAR},{0,0,0}};
    AvoidanceState state={0};AvoidanceDecision d;
    /* The controller owns the cadence, each intermediate loop still guards. */
    ai_start();unsigned int calls=ai_inference_count;
    ticks=223;iteration();assert(ai_inference_count==calls);
    ticks=224;iteration();assert(ai_inference_count==calls+1);
    unsigned int lease=wiredProtocol.last_command;
    ticks=448;iteration();assert(wiredProtocol.last_command==lease);
    send("STOP\n");stopped();ai_clear();iteration();stopped();
    for(unsigned int fault=0;fault<15;++fault) {
        ai_start();
        if(fault<3) sensor_can_valid[fault]=0;
        else if(fault<6) obstacle_state[fault-3]=OM_UNKNOWN;
        else if(fault==6) {obstacle_state[0]=OM_NEAR;sensor_can_filtered[0]=180;}
        else if(fault==7) obstacle_state[1]=obstacle_state[2]=OM_NEAR;
        else if(fault==8) can_bench_ready=0;
        else if(fault==9) can_bench_link_ok=0;
        else if(fault==10) can_bench_bus_off=1;
        else if(fault==11) ticks=1000;
        else if(fault==12) WP_Fault(&wiredProtocol,WP_UART_ERROR);
        else if(fault==13) MODULE_P33.forceHigh=2;
        else tc275_stm_hz=0;
        iteration();stopped();assert(!wiredProtocol.auto_active);
        ai_clear();tc275_stm_hz=1000;iteration();stopped();send("AUTO KEEP\n");stopped();
    }
    /* New generation resets the held decision and starts a new settling period. */
    ai_start();ticks=200;send("STOP\nAUTO START\n");assert(!anyActive());
    ticks=349;iteration();assert(!anyActive());ticks=350;iteration();running(WP_MOTOR_ALL,60);
    /* A forward request at 40 cm falls back to a guarded turn, after settling. */
    memset(&state,0,sizeof state);in.value[0]=400;
    d=AI_Step(&state,&in,DRIVE_FORWARD,0,150,1500);
    assert(d.action==DRIVE_STOP && d.reason==AP_OK);
    d=AI_Step(&state,&in,DRIVE_FORWARD,150,150,1500);
    assert(d.action==DRIVE_RIGHT && d.reason==AP_OK && AP_Guard(&in,d.action)==AP_OK);
    d=AI_Step(&state,&in,DRIVE_FORWARD,1500,150,1500);
    assert(d.action==DRIVE_STOP && d.reason==AP_TURN_LIMIT);
    /* Blocked left direction may use free right; no turn into occupied side. */
    memset(&state,0,sizeof state);in.state[1]=OM_NEAR;
    d=AI_Step(&state,&in,DRIVE_LEFT,0,150,1500);
    assert(d.action==DRIVE_STOP && d.reason==AP_OK);
    d=AI_Step(&state,&in,DRIVE_LEFT,150,150,1500);
    assert(d.action==DRIVE_RIGHT && d.reason==AP_OK);
    /* Model STOP is never promoted to motion. */
    memset(&state,0,sizeof state);
    d=AI_Step(&state,&in,DRIVE_STOP,0,150,1500);
    assert(d.action==DRIVE_STOP && d.reason==AP_OK);
    /* Global blocks still terminate, regardless of which motion was requested. */
    for(unsigned int a=1;a<=3;++a) {
        in.state[1]=in.state[2]=OM_FAR;in.value[0]=200;
        d=AI_Step(&state,&in,a,0,150,1500);assert(d.action==0 && d.reason==AP_BLOCKED);
        in.value[0]=400;in.state[1]=in.state[2]=OM_NEAR;
        d=AI_Step(&state,&in,a,0,150,1500);assert(d.action==0 && d.reason==AP_BLOCKED);
        in.state[1]=in.state[2]=OM_FAR;in.valid[1]=0;
        d=AI_Step(&state,&in,a,0,150,1500);assert(d.action==0 && d.reason==AP_SENSOR);
        in.valid[1]=1;
    }
    /* Actual CPU0/PWM: approach 40 cm between model decisions, settle, turn,
     * then report clearance and resume forward. Lease is not refreshed by policy. */
    ai_start();unsigned int approachLease=wiredProtocol.last_command;
    sensor_can_filtered[0]=400;ticks=160;iteration();
    assert(wiredProtocol.armed && wiredProtocol.auto_active && !anyActive());
    assert(auto_drive_reason==AP_OK && autoDriveState.target==DRIVE_RIGHT);
    ticks=310;iteration();
    assert(wiredProtocol.armed && drive_applied_action==DRIVE_RIGHT);
    assert(wiredProtocol.last_command==approachLease);
    sensor_can_filtered[0]=600;sensor_can_filtered[1]=300;sensor_can_filtered[2]=400;
    ticks=550;iteration();ticks=750;iteration();
    assert(wiredProtocol.armed && wiredProtocol.auto_active && drive_applied_action==DRIVE_FORWARD);
    assert(wiredProtocol.last_command==approachLease);
    /* Starting with the obstacle already at 40 cm also keeps the session alive. */
    reset();ai_clear();sensor_can_filtered[0]=400;
    send("BENCH ON\nAUTO ON\nAUTO START\n");
    assert(wiredProtocol.armed && wiredProtocol.auto_active && auto_drive_reason==AP_OK);
    ticks=150;iteration();
    assert(drive_applied_action==DRIVE_LEFT || drive_applied_action==DRIVE_RIGHT);
    in.value[0]=2000;
    in.state[1]=in.state[2]=OM_FAR;memset(&state,0,sizeof state);
    d=AI_Step(&state,&in,2,UINT32_MAX-100,150,1500);assert(d.action==0);
    d=AI_Step(&state,&in,2,49,150,1500);assert(d.action==2);
    d=AI_Step(&state,&in,3,1399,150,1500);assert(d.action==0 && d.reason==AP_TURN_LIMIT);
    d=AI_Step(&state,&in,4,1500,150,1500);assert(d.action==0 && d.reason==AP_BLOCKED);
    puts("PASS AI active: real main loop/PWM, decision cadence, lease, sensor/CAN/UART/GPIO faults, no restart, generation reset, guarded fallback at 40cm and wrapped turn limit");
    return 0;
}
