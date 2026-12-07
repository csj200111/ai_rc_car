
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
enum { FALSE=0, TRUE=1, IfxGtm_Tom_Ch_12=12, IfxGtm_Tom_Ch_13=13,
       IfxPort_OutputMode_pushPull=0, IfxPort_OutputIdx_general=0,
       IfxPort_PadDriver_cmosAutomotiveSpeed1=0 };
static int muxPwm[2], outputEnabled[2], channelEnabled[2];
static unsigned directionChanges;
static int active(int i) { return muxPwm[i] && outputEnabled[i] && channelEnabled[i]; }
static int anyActive(void) { return active(0) || active(1); }
static unsigned idx(int ch) { assert(ch == 12 || ch == 13); return (unsigned)(ch-12); }
static void IfxPort_setPinLow(Ifx_P *p, unsigned pin) {
    if (p == &MODULE_P33 && (p->value & (1U << pin))) {
        assert(!anyActive()); ++directionChanges;
    }
    p->value &= ~(1U << pin);
}
static void IfxPort_setPinHigh(Ifx_P *p, unsigned pin) {
    assert(p == &MODULE_P33 && (pin == 0 || pin == 2) && !anyActive());
    p->value |= 1U << pin; ++directionChanges;
}
static void IfxPort_setPinModeOutput(Ifx_P *p, unsigned pin, int mode, int index) {
    (void)mode; (void)index;
    assert(p == &MODULE_P02 && (pin == 4 || pin == 5));
    assert(!(p->value & (1U << pin))); muxPwm[pin-4] = 0;
}
static int IfxPort_getPinState(Ifx_P *p, unsigned pin) {
    uint32 v = p->value;
    if (p == &MODULE_P02) {
        if (active(0)) v |= 1U << 4;
        if (active(1)) v |= 1U << 5;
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
    (void)p; (void)idx(ch); assert(!anyActive() && duty > 0 && duty < period);
}
static void IfxGtm_Tom_Tgc_setChannelForceUpdate(Ifx_GTM_TOM_TGC *p, int ch, int a, int b) {
    (void)p; (void)idx(ch); (void)a; (void)b; assert(!anyActive());
}
static void IfxGtm_Tom_Tgc_trigger(Ifx_GTM_TOM_TGC *p) { (void)p; assert(!anyActive()); }
static void IfxGtm_PinMap_setTomTout(IfxGtm_Tom_ToutMap *pin, int mode, int pad) {
    unsigned i = (unsigned)*pin;
    (void)mode; (void)pad;
    assert(i < 2 && !anyActive());
    assert(MODULE_P33.value == (1U << (2*i)) && channelEnabled[i] && outputEnabled[i]);
    muxPwm[i] = 1;
}
/* CPU0-only diagnostics for the USB-controlled D1 A/B selectable bench test.
 * state: 0 = starting, 1 = running, 2 = invalid STM clock, 3 = PWM init error, 4 = UART init error.
 * P02.4/P02.5 drive D1 ENA/ENB; only one motor may run at a time.
 * P33.0/P33.1 and P33.2/P33.3 select one fixed electrical direction per motor.
 * Wheels must be raised. CAN/sensor supervision is not implemented. */
volatile uint32 tc275_test_state = 0;
volatile uint32 tc275_heartbeat = 0;
volatile uint32 tc275_stm_hz = 0;
volatile boolean tc275_sync_timeout = FALSE;

/* ready means GPIO configuration finished, not permission to drive motors.
 * Input masks: EN bits 0..3 = FL, FR, RL, RR;
 * direction bits 0..7 = FL IN1/IN2, FR IN3/IN4, RL IN1/IN2, RR IN3/IN4.
 * fault_latched combines EN bits 0..3 and direction bits 4..11.
 * Only the active motor's EN bit is excluded from faults during PWM.
 * Expected direction: A = 0x01, B = 0x04, stopped = 0x00. */
volatile uint32 motor_gpio_ready = 0;
volatile uint32 motor_en_high_mask = 0;
volatile uint32 motor_dir_high_mask = 0;
volatile uint32 motor_gpio_fault_latched = 0;

/* Serial control owns pwm_test_request_percent; do not edit it in Watch.
 * Actual measured frequency is NOT implied by pwm_test_frequency_hz.
 * error: 0 = OK, 1 = invalid request, 2 = clock/range error,
 *        3 = GPIO fault or CPU synchronization timeout. */
volatile uint32 pwm_test_request_percent = 0;
volatile uint32 pwm_test_request_motor = 0; /* 0 = A, 1 = B */
volatile uint32 pwm_test_applied_motor = 0; /* meaningful when duty > 0 */
volatile uint32 pwm_test_applied_percent = 0;
volatile uint32 pwm_test_ready = 0;
volatile uint32 pwm_test_error = 0;
volatile uint32 pwm_test_clock_hz = 0;
volatile uint32 pwm_test_period_ticks = 0;
volatile uint32 pwm_test_frequency_hz = 0;

#define PWM_TEST_HZ (1000U)
#define PWM_TEST_MOTOR_COUNT (2U)
static const IfxGtm_Tom_Ch pwmTestChannels[PWM_TEST_MOTOR_COUNT] =
    {IfxGtm_Tom_Ch_12, IfxGtm_Tom_Ch_13};
static IfxGtm_Tom_ToutMap * const pwmTestPins[PWM_TEST_MOTOR_COUNT] =
    {&IfxGtm_TOM0_12_TOUT4_P02_4_OUT, &IfxGtm_TOM0_13_TOUT5_P02_5_OUT};
static Ifx_GTM_TOM_TGC *pwmTestTgc;
static uint16 pwmTestPeriod;
static uint32 pwmTestApplied;
static uint32 pwmTestMotor;
static boolean pwmTestReady = FALSE;

#define MOTOR_EN_COUNT  (4U)
#define MOTOR_DIR_COUNT (8U)

/* TC275 Lite Kit V1.1, manual v1.2, schematic sheets 3 and 4.
 * EN: X304-8, X304-7, X303-1, X303-2 (future TOM0 CH12..15).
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
    /* EN is now physically selected as GPIO LOW before direction changes. */
    Motor_StopAllGpio();
    pwmTestApplied = 0;
    pwm_test_applied_percent = 0;
}
static void PwmTest_ApplyRequest(void)
{
    uint32 requested = pwm_test_request_percent; /* CPU0 serial-owned request. */
    uint32 motor = pwm_test_request_motor;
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
    if ((motor >= PWM_TEST_MOTOR_COUNT) ||
        ((requested != 0U) && (requested != 25U) && (requested != 50U)))
    {
        PwmTest_Stop();
        pwm_test_error = 1;
        return;
    }
    pwm_test_error = 0;
    if ((requested == pwmTestApplied) && (motor == pwmTestMotor))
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
    dutyTicks = (uint16)(((uint32)pwmTestPeriod * requested + 50U) / 100U);
    IfxGtm_Tom_Ch_setCompareShadow(&MODULE_GTM.TOM[0], pwmTestChannels[motor],
                                 pwmTestPeriod, dutyTicks);
    IfxGtm_Tom_Tgc_setChannelForceUpdate(pwmTestTgc, pwmTestChannels[motor], TRUE, TRUE);
    IfxGtm_Tom_Tgc_trigger(pwmTestTgc);
    IfxGtm_Tom_Tgc_setChannelForceUpdate(pwmTestTgc, pwmTestChannels[motor], FALSE, FALSE);
    /* Selected motor: first IN HIGH, second IN LOW before connecting PWM.
     * PwmTest_Stop above has already disabled EN and cleared all directions. */
    IfxPort_setPinHigh(motorDirPins[2U * motor].port,
                       motorDirPins[2U * motor].pinIndex);
    IfxGtm_Tom_Tgc_enableChannel(pwmTestTgc, pwmTestChannels[motor], TRUE, TRUE);
    IfxGtm_Tom_Tgc_enableChannelOutput(pwmTestTgc, pwmTestChannels[motor], TRUE, TRUE);
    IfxGtm_PinMap_setTomTout(pwmTestPins[motor],
                           IfxPort_OutputMode_pushPull, IfxPort_PadDriver_cmosAutomotiveSpeed1);
    pwmTestApplied = requested;
    pwm_test_applied_percent = requested;
}
static void Motor_ReadPinLevels(void)
{
    uint32 i;
    uint32 enHigh = 0;
    uint32 dirHigh = 0;
    uint32 expectedDir = (pwmTestApplied != 0U) ? (1UL << (2U * pwmTestMotor)) : 0U;
    uint32 activeEn = (pwmTestApplied != 0U) ? (1UL << pwmTestMotor) : 0U;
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
static void Wired_Report(void) {}
static void IfxStm_waitTicks(int *p, uint32 n) { (void)p; (void)n; }

static void iteration(void) {

        Wired_Service();
        if (!wiredReady || !pwmTestReady || motor_gpio_fault_latched || tc275_sync_timeout)
        {
            WP_Stop(&wiredProtocol, WP_HARDWARE_ERROR);
        }
        /* Only validated serial commands own the requested duty. */
        pwm_test_request_motor = (uint32)wiredProtocol.motor;
        pwm_test_request_percent = (uint32)wiredProtocol.duty;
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
        tc275_heartbeat++;
        /* Keep CPU running: a halted CPU cannot service the serial lease. */
    
}

static void send(const char *s) {
    while (*s) WP_Byte(&wiredProtocol, (unsigned char)*s++, ticks);
    iteration();
}
static void stopped(void) {
    assert(!anyActive() && !pwmTestApplied && !pwm_test_applied_percent);
    assert(!muxPwm[0] && !muxPwm[1] && !outputEnabled[0] && !outputEnabled[1]);
    assert(MODULE_P33.value == 0 && MODULE_P02.value == 0);
}
static void running(unsigned m, unsigned duty) {
    assert(active(m) && !active(1-m) && pwmTestApplied == duty && pwmTestMotor == m);
    assert(motor_dir_high_mask == (1U << (2*m)) && !motor_gpio_fault_latched);
}
static void reset(void) {
    PwmTest_Stop();
    MODULE_P02 = (Ifx_P){0}; MODULE_P33 = (Ifx_P){0};
    motor_gpio_fault_latched = 0; tc275_sync_timeout = FALSE;
    pwm_test_error = 0; ticks = 0; pwmTestReady = TRUE;
    pwmTestPeriod = 1000; wiredReady = TRUE;
    WP_Init(&wiredProtocol, 1000, 250); iteration(); stopped();
}
int main(void) {
    for (unsigned m=0; m<2; ++m) {
        const char *select = m ? "MOTOR B\n" : "MOTOR A\n";
        reset(); send(select); stopped(); assert(!wiredProtocol.armed);
        send("PWM 25\n"); stopped(); assert(wiredProtocol.reason == WP_NOT_ARMED);
        send("ARM\n"); stopped();
        send("PWM 25\n"); running(m,25);
        unsigned count = directionChanges;
        for (int i=0; i<100; ++i) iteration();
        assert(directionChanges == count);
        send("PWM 50\n"); running(m,50);
        send("STOP\n"); stopped(); assert(!wiredProtocol.armed);
        send("PWM 50\n"); stopped();
        send("ARM\nPWM 50\n"); ticks=1000; iteration(); stopped();
        assert(wiredProtocol.reason == WP_TIMEOUT);
        send("PWM 50\n"); stopped();
        send("ARM\nPWM 50\nMOTOR C\n"); stopped();
        send("ARM\nPWM 50\n"); WP_Fault(&wiredProtocol,WP_UART_ERROR); iteration(); stopped();
        reset(); send(select); send("ARM\nPWM 50\n");
        send(select); stopped(); assert(!wiredProtocol.armed);
        send("PWM 50\n"); stopped();
        reset(); send(select); send("ARM\nPWM 50\n");
        MODULE_P33.forceLow=1U << (2*m); iteration(); stopped();
        assert(motor_gpio_fault_latched == (1U << (4+2*m)));
        MODULE_P33.forceLow=0; send("ARM\nPWM 50\n"); stopped();
        assert(wiredProtocol.reason == WP_HARDWARE_ERROR);
        reset(); send(select); send("ARM\nPWM 50\n");
        MODULE_P33.forceHigh=1U << (2*m+1); iteration(); stopped();
        reset(); send(select); send("ARM\nPWM 50\n");
        MODULE_P02.forceHigh=1U << (4+(1-m)); iteration(); stopped();
        assert(motor_gpio_fault_latched == (1U << (1-m)));
        reset(); send(select); send("ARM\nPWM 50\n");
        tc275_sync_timeout=TRUE; iteration(); stopped();
        reset(); send(select); send("ARM\nPWM 50\n");
        wiredReady=FALSE; iteration(); stopped();
        printf("PASS motor %c: drive/STOP/timeout/no restart/selection/UART/direction/unused EN/readiness\n", 'A'+m);
    }
    reset(); send("ARM\nPWM 50\n"); running(0,50);
    send("MOTOR B\n"); stopped();
    send("PWM 50\n"); stopped();
    send("ARM\nPWM 50\n"); running(1,50);
    send("MOTOR A\nARM\nPWM 50\n"); running(0,50);
    send("MOTOR B\nARM\nPWM 50\n"); running(1,50);
    /* Same duty + different target must stop old output before changing direction. */
    pwm_test_request_motor=0; PwmTest_ApplyRequest(); Motor_ReadPinLevels(); running(0,50);
    pwm_test_request_motor=2; PwmTest_ApplyRequest(); stopped();
    reset(); send("ARM\nPWM 50\n"); pwm_test_request_percent=99; PwmTest_ApplyRequest(); stopped();
    for (unsigned i=0;i<4;++i) {
        reset(); MODULE_P02.forceHigh=1U << (4+i); iteration(); stopped();
        assert(motor_gpio_fault_latched == (1U << i));
    }
    puts("PASS A/B transitions, invalid index/duty, all stopped EN faults, EN-before-direction ordering");
    return 0;
}
