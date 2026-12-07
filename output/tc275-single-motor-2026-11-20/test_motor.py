from pathlib import Path
import subprocess

out = Path(__file__).resolve().parent
source = (out / 'Cpu0_Main.c').read_text()

def block(marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

stub = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "WiredProtocol.h"
typedef uint32_t uint32;
typedef uint16_t uint16;
typedef int boolean;
typedef struct { uint32 value, forceHigh, forceLow; } Ifx_P;
typedef struct { Ifx_P *port; unsigned int pinIndex; } IfxPort_Pin;
typedef int Ifx_GTM_TOM_TGC;
static Ifx_P MODULE_P02, MODULE_P33;
static struct { int TOM[1]; } MODULE_GTM;
static int IfxGtm_TOM0_12_TOUT4_P02_4_OUT;
enum { FALSE=0, TRUE=1, IfxGtm_Tom_Ch_12=12,
       IfxPort_OutputMode_pushPull=0, IfxPort_OutputIdx_general=0,
       IfxPort_PadDriver_cmosAutomotiveSpeed1=0 };
static int muxPwm, outputEnabled, channelEnabled;
static unsigned directionChanges;
static int active(void) { return muxPwm && outputEnabled && channelEnabled; }
static void IfxPort_setPinLow(Ifx_P *p, unsigned pin) {
    if (p == &MODULE_P33 && (p->value & (1U << pin))) {
        assert(!active()); ++directionChanges;
    }
    p->value &= ~(1U << pin);
}
static void IfxPort_setPinHigh(Ifx_P *p, unsigned pin) {
    assert(p == &MODULE_P33 && pin == 0 && !active());
    p->value |= 1U << pin; ++directionChanges;
}
static void IfxPort_setPinModeOutput(Ifx_P *p, unsigned pin, int mode, int index) {
    (void)mode; (void)index;
    assert(p == &MODULE_P02 && pin == 4);
    assert(!(p->value & (1U << 4))); muxPwm = 0;
}
static int IfxPort_getPinState(Ifx_P *p, unsigned pin) {
    uint32 v = p->value;
    if (p == &MODULE_P02 && active()) v |= 1U << 4;
    return (((v | p->forceHigh) & ~p->forceLow) >> pin) & 1U;
}
static void IfxGtm_Tom_Tgc_enableChannelOutput(Ifx_GTM_TOM_TGC *p, int ch, int on, int now) {
    (void)p; (void)ch; (void)now; outputEnabled = on;
}
static void IfxGtm_Tom_Tgc_enableChannel(Ifx_GTM_TOM_TGC *p, int ch, int on, int now) {
    (void)p; (void)ch; (void)now; channelEnabled = on;
}
static void IfxGtm_Tom_Ch_setCompareShadow(int *p, int ch, uint16 period, uint16 duty) {
    (void)p; (void)ch; assert(!active() && duty > 0 && duty < period);
}
static void IfxGtm_Tom_Tgc_setChannelForceUpdate(Ifx_GTM_TOM_TGC *p, int ch, int a, int b) {
    (void)p; (void)ch; (void)a; (void)b; assert(!active());
}
static void IfxGtm_Tom_Tgc_trigger(Ifx_GTM_TOM_TGC *p) { (void)p; assert(!active()); }
static void IfxGtm_PinMap_setTomTout(int *pin, int mode, int pad) {
    (void)pin; (void)mode; (void)pad;
    assert(MODULE_P33.value == 1 && channelEnabled && outputEnabled);
    muxPwm = 1;
}
'''

decls = source[source.index('/* CPU0-only diagnostics'):source.index('/* Writes LOW latches')]
functions = '\n'.join(block('static void ' + name + '(void)') for name in
                      ['Motor_StopAllGpio', 'PwmTest_Stop', 'PwmTest_ApplyRequest', 'Motor_ReadPinLevels'])
loop = block('    while(1)')
loop_body = loop[loop.index('{') + 1:-1]
driver = r'''
static WiredProtocol wiredProtocol;
static boolean wiredReady = TRUE;
static unsigned ticks;
static int MODULE_STM0;
static uint32 intervalTicks = 1;
static void Wired_Service(void) { WP_Poll(&wiredProtocol, ticks); }
static void Wired_Report(void) {}
static void IfxStm_waitTicks(int *p, uint32 n) { (void)p; (void)n; }
'''
tests = r'''
static void send(const char *s) {
    while (*s) WP_Byte(&wiredProtocol, (unsigned char)*s++, ticks);
    iteration();
}
static void stopped(void) {
    assert(!active() && !pwmTestApplied && !pwm_test_applied_percent);
    assert(MODULE_P33.value == 0 && MODULE_P02.value == 0);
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
    unsigned count;
    reset();
    send("PWM 25\n"); stopped(); assert(wiredProtocol.reason == WP_NOT_ARMED);
    send("ARM\n"); stopped(); assert(wiredProtocol.armed);
    send("PWM 25\n"); assert(active() && pwmTestApplied == 25);
    assert(motor_dir_high_mask == 1 && motor_gpio_fault_latched == 0);
    count = directionChanges;
    for (int i=0; i<100; ++i) iteration();
    assert(directionChanges == count && MODULE_P33.value == 1);
    send("PWM 50\n"); assert(active() && pwmTestApplied == 50);
    send("STOP\n"); stopped(); assert(!wiredProtocol.armed);
    send("PWM 25\n"); stopped();
    send("ARM\nPWM 25\n"); ticks = 1000; iteration();
    stopped(); assert(wiredProtocol.reason == WP_TIMEOUT);
    send("PWM 25\n"); stopped();
    send("ARM\nPWM 25\nPWM 99\n"); stopped();
    send("ARM\nPWM 25\n"); WP_Fault(&wiredProtocol, WP_UART_ERROR); iteration();
    stopped(); assert(!wiredProtocol.armed);
    puts("PASS startup, ARM, stable direction, 25/50%, STOP, timeout, invalid/UART and restart rules");

    reset(); send("ARM\nPWM 25\n");
    MODULE_P33.forceLow = 1; iteration(); stopped();
    assert(motor_gpio_fault_latched == (1U << 4));
    MODULE_P33.forceLow = 0; send("ARM\nPWM 25\n"); stopped();
    assert(wiredProtocol.reason == WP_HARDWARE_ERROR && !wiredProtocol.armed);
    reset(); send("ARM\nPWM 25\n");
    MODULE_P33.forceHigh = 2; iteration(); stopped();
    assert(motor_gpio_fault_latched == (1U << 5));
    reset(); MODULE_P33.forceHigh = 1; iteration(); stopped();
    assert(motor_gpio_fault_latched == (1U << 4));
    reset(); send("ARM\nPWM 25\n");
    MODULE_P02.forceHigh = 1U << 5; iteration(); stopped();
    assert(motor_gpio_fault_latched == 2);
    reset(); MODULE_P02.forceHigh = 1U << 4; iteration(); stopped();
    assert(motor_gpio_fault_latched == 1);
    puts("PASS missing/unexpected direction, unused EN, stopped EN and latched fault rejection");

    reset(); send("ARM\nPWM 25\n"); tc275_sync_timeout = TRUE; iteration(); stopped();
    reset(); send("ARM\nPWM 25\n"); wiredReady = FALSE; iteration(); stopped();
    reset(); send("ARM\nPWM 25\n"); pwm_test_request_percent = 99; PwmTest_ApplyRequest(); stopped();
    puts("PASS sync/UART readiness/invalid duty stop and EN-before-direction ordering");
}
'''
generated = stub + decls + functions + driver + '\nstatic void iteration(void) {\n' + loop_body + '\n}\n' + tests
(out / 'test_motor_generated.c').write_text(generated, encoding='utf-8')
gcc = r'C:\msys64\ucrt64\bin\gcc.exe'
subprocess.run([gcc, '-std=c99', '-Wall', '-Wextra', '-Werror', str(out / 'test_motor_generated.c'),
                '-o', str(out / 'test_motor.exe')], check=True)
result = subprocess.run([str(out / 'test_motor.exe')], check=True, capture_output=True, text=True)
(out / 'host-test.log').write_text(result.stdout, encoding='utf-8')
print(result.stdout, end='')
print('Actual source functions and main loop tested with simulated GPIO/GTM; not a target build.')
