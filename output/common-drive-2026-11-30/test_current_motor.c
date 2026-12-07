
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
        ((requested != 0U) && (requested != 25U) && (requested != 50U)) ||
        !Drive_Mix(action, requested, selectedMask, wheelDuty))
    {
        PwmTest_Stop();
        pwm_test_error = 1;
        return;
    }
    pwm_test_error = 0;
    if ((requested == pwmTestApplied) && (motor == pwmTestMotor) &&
        (action == drive_applied_action))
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
    /* Prepare every selected channel and direction while ALL EN pins are LOW.
     * Do not change direction after enabling the first motor in a multi-motor mode. */
    for (i = 0; i < PWM_TEST_MOTOR_COUNT; ++i)
    {
        if ((selectedMask & (1UL << i)) == 0U) continue;
        dutyTicks = (uint16)(((uint32)pwmTestPeriod * wheelDuty[i] + 50U) / 100U);
        IfxGtm_Tom_Ch_setCompareShadow(&MODULE_GTM.TOM[0], pwmTestChannels[i],
                                     pwmTestPeriod, dutyTicks);
        IfxGtm_Tom_Tgc_setChannelForceUpdate(pwmTestTgc, pwmTestChannels[i], TRUE, TRUE);
        IfxGtm_Tom_Tgc_trigger(pwmTestTgc);
        IfxGtm_Tom_Tgc_setChannelForceUpdate(pwmTestTgc, pwmTestChannels[i], FALSE, FALSE);
        IfxPort_setPinHigh(motorDirPins[2U * i].port, motorDirPins[2U * i].pinIndex);
    }
    /* Selected motors run concurrently in AB/RB/ALL modes; phase-aligned edges are not required. */
    for (i = 0; i < PWM_TEST_MOTOR_COUNT; ++i)
    {
        if ((selectedMask & (1UL << i)) == 0U) continue;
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
static boolean wiredReady = TRUE;
static unsigned ticks;
static int MODULE_STM0;
static uint32 intervalTicks = 1;
static void Wired_Service(void) { WP_Poll(&wiredProtocol, ticks); }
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
static uint32 sensor_can_valid[3],obstacle_state[3],obstacle_reason[3];
static void CanBench_Service(void) {} static void CanBench_Report(void) {}
static void SensorCan_Service(void) {} static void SensorCan_Report(void) {}
static void Obstacle_Service(void) {} static void Obstacle_Report(void) {}
#include "BenchDriveTc275.h"
#include "DriveTelemetryTc275.h"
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
        CanBench_Service();
        SensorCan_Service();
        Obstacle_Service();
        BenchDrive_Service();
        if (!wiredReady || !pwmTestReady || motor_gpio_fault_latched || tc275_sync_timeout)
        {
            WP_Stop(&wiredProtocol, WP_HARDWARE_ERROR);
        }
        /* Only validated serial commands own the requested duty. */
        pwm_test_request_motor = (uint32)wiredProtocol.motor;
        pwm_test_request_percent = (uint32)wiredProtocol.duty;
        drive_request_action = (uint32)wiredProtocol.action;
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
        Wired_Report();
        CanBench_Report();
        SensorCan_Report();
        Obstacle_Report();
        BenchDrive_Report();
        Drive_Report();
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
    can_bench_ready=can_bench_link_ok=1; can_bench_bus_off=0;
    for(unsigned c=0;c<3;++c) {sensor_can_valid[c]=1;obstacle_state[c]=OM_FAR;obstacle_reason[c]=OM_OK;}
}
static void reset(void) {
    PwmTest_Stop(); MODULE_P02=(Ifx_P){0}; MODULE_P33=(Ifx_P){0};
    motor_gpio_fault_latched=0;tc275_sync_timeout=FALSE;pwm_test_error=0;
    ticks=0;pwmTestReady=TRUE;pwmTestPeriod=1000;wiredReady=TRUE;txFill=0;
    healthy(); WP_Init(&wiredProtocol,1000,250);iteration();stopped();
    assert(!wiredProtocol.bench_enabled && !bench_drive_ready);
}
static void running(unsigned m,unsigned duty) {
    static const unsigned masks[]={1,2,3,4,8,12,15};
    assert(wiredProtocol.armed && wiredProtocol.duty==duty && bench_drive_ready);
    assert(pwmTestApplied==duty && pwmTestMotor==m);
    for(unsigned c=0;c<4;++c) assert(!!active(c)==!!(masks[m]&(1U<<c)));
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

static void check_drive(unsigned action, unsigned left, unsigned right) {
    assert(wiredProtocol.motor == WP_MOTOR_ALL && wiredProtocol.action == action);
    running(WP_MOTOR_ALL,50);
    assert(drive_applied_action == action);
    for(unsigned i=0;i<4;++i) {
        unsigned expected=(i==0 || i==2)?left:right;
        assert(drive_applied_duty[i]==expected && compareDuty[i]==expected*10);
    }
}
static void check_stop_action(void) {
    stopped();assert(wiredProtocol.action==DRIVE_STOP && drive_applied_action==DRIVE_STOP);
    for(unsigned i=0;i<4;++i) assert(drive_applied_duty[i]==0);
}
static void telemetry_line(const char *expected) {
    txFill=0;txText[0]=0;Drive_Report();assert(!strcmp(txText,expected));
}
int main(void) {
    legacy_cases();
    unsigned out[4];
    for(unsigned action=0;action<=4;++action) for(unsigned p=0;p<=100;++p) {
        int ok=Drive_Mix(action,p,15,out);
        if(action>DRIVE_RIGHT || p>50 || (action==DRIVE_STOP && p)) {
            assert(!ok);for(unsigned i=0;i<4;++i) assert(out[i]==0);
        } else {
            assert(ok);for(unsigned i=0;i<4;++i) assert(out[i]<=50);
        }
    }
    assert(!Drive_Mix(DRIVE_LEFT,50,3,out));
    assert(!Drive_Mix(DRIVE_FORWARD,50,16,out));
    assert(!Drive_Mix(DRIVE_FORWARD,50,0,out));
    assert(!Drive_Mix(DRIVE_RIGHT,~0U,15,out));
    const char *commands[]={"DRIVE F 50\n","DRIVE L 50\n","DRIVE R 50\n"};
    for(unsigned action=DRIVE_FORWARD;action<=DRIVE_RIGHT;++action) {
        const char *command=commands[action-1];
        reset();send(command);check_stop_action();assert(wiredProtocol.reason==WP_NOT_ARMED);
        send("ARM\n");check_stop_action();assert(wiredProtocol.reason==WP_BENCH_LOCKED);
        send(command);check_stop_action();assert(wiredProtocol.reason==WP_NOT_ARMED);
        send("BENCH ON\nARM\n");send(command);
        check_drive(action,action==DRIVE_LEFT?35:50,action==DRIVE_RIGHT?35:50);
        unsigned changes=directionChanges;
        send(command);assert(directionChanges==changes); /* Repeats do not remux PWM. */
        unsigned lease=wiredProtocol.last_command;
        ticks+=100;send("DRIVE\n");assert(wiredProtocol.last_command==lease);
        for(unsigned sensor=0;sensor<3;++sensor) for(unsigned fault=0;fault<3;++fault) {
            healthy();send("ARM\n");send(command);
            if(fault==0) sensor_can_valid[sensor]=0;
            if(fault==1) obstacle_state[sensor]=OM_UNKNOWN;
            if(fault==2) obstacle_state[sensor]=OM_NEAR;
            txFill=16;iteration();check_stop_action();
            assert(wiredProtocol.reason==(fault==2?WP_OBSTACLE:WP_SENSOR_NOT_READY));
            healthy();send(command);check_stop_action(); /* No restart on healthy data. */
        }
        for(unsigned fault=0;fault<3;++fault) {
            healthy();send("ARM\n");send(command);
            if(fault==0) can_bench_link_ok=0;
            if(fault==1) can_bench_ready=0;
            if(fault==2) can_bench_bus_off=1;
            iteration();check_stop_action();assert(wiredProtocol.reason==WP_CAN_ERROR);
            healthy();send(command);check_stop_action();
        }
        send("ARM\n");send(command);ticks+=1000;iteration();check_stop_action();
        assert(wiredProtocol.reason==WP_TIMEOUT);send(command);check_stop_action();
        send("ARM\n");send(command);WP_Fault(&wiredProtocol,WP_UART_ERROR);iteration();check_stop_action();
        send("\nARM\n");send(command);send("STOP\n");check_stop_action();
        send("ARM\n");send(command);send("BENCH OFF\n");check_stop_action();
        send("BENCH ON\n");send(command);check_stop_action();
        send("ARM\n");send(command);MODULE_P33.forceHigh=2;iteration();check_stop_action();
        assert(wiredProtocol.reason==WP_HARDWARE_ERROR);
    }
    reset();send("BENCH ON\nARM\nDRIVE F 50\n");check_drive(DRIVE_FORWARD,50,50);
    send("DRIVE L 50\n");check_drive(DRIVE_LEFT,35,50);
    send("DRIVE R 50\n");check_drive(DRIVE_RIGHT,50,35);
    send("PWM 25\n");running(WP_MOTOR_ALL,25);assert(drive_applied_action==DRIVE_FORWARD);
    for(unsigned i=0;i<4;++i) assert(compareDuty[i]==250 && drive_applied_duty[i]==25);
    send("MOTOR A\n");check_stop_action();send("ARM\nPWM 50\n");running(WP_MOTOR_A,50);
    for(unsigned i=0;i<4;++i) assert(drive_applied_duty[i]==(i==0?50:0));
    const char *bad[]={"DRIVE L 51\n","DRIVE R 25\n","DRIVE S 50\n","DRIVE F 050\n","DRIVE L 50x\n"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);++i) {
        send("ARM\nDRIVE F 50\n");send(bad[i]);check_stop_action();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    }
    send("ARM\nDRIVE L 50\n");
    driveReportLine=5;driveReportAction=99;
    txFill=16;Drive_Report();assert(driveReportLine==0); /* Full FIFO retains snapshot. */
    telemetry_line("DRV L D50\n");
    WP_Stop(&wiredProtocol,WP_TIMEOUT);pwm_test_request_percent=0;drive_request_action=DRIVE_STOP;PwmTest_ApplyRequest();
    telemetry_line("OUT FL D35\n");telemetry_line("OUT FR D50\n");
    telemetry_line("OUT RL D35\n");telemetry_line("OUT RR D50\n");
    telemetry_line("DRV S D0\n");
    telemetry_line("OUT FL D0\n");telemetry_line("OUT FR D0\n");
    telemetry_line("OUT RL D0\n");telemetry_line("OUT RR D0\n");
    ++wiredProtocol.drive_status_count;telemetry_line("DRV S D0\n");
    puts("PASS current drive: F/L/R wheel mixing, legacy selections, STOP and every safety gate, no rearm, malformed commands, bounded coherent applied telemetry");
    return 0;
}
