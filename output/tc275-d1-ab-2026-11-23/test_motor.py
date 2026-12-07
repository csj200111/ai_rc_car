from pathlib import Path
import subprocess

out = Path(__file__).resolve().parent
root = out.parents[1]
source = (out / 'Cpu0_Main.c').read_text()

def block(marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth, end = 1, opening + 1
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
'''
decls = source[source.index('/* CPU0-only diagnostics'):source.index('/* Writes LOW latches')]
functions = '\n'.join(block('static void '+name+'(void)') for name in
                      ['Motor_StopAllGpio', 'PwmTest_Stop', 'PwmTest_ApplyRequest', 'Motor_ReadPinLevels'])
loop = block('    while(1)')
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
'''
generated = stub+decls+functions+driver+'\nstatic void iteration(void) {\n'+loop[loop.index('{')+1:-1]+'\n}\n'+tests
(out/'test_motor_generated.c').write_text(generated, encoding='utf-8')
gcc = r'C:\msys64\ucrt64\bin\gcc.exe'
logs = []
for src, name in [(out/'test_motor_generated.c','test_motor'),
                  (root/'tests/wired-control/test_protocol.c','test_protocol')]:
    subprocess.run([gcc,'-std=c99','-Wall','-Wextra','-Werror','-I',str(out),str(src),'-o',str(out/(name+'.exe'))],check=True)
    result = subprocess.run([str(out/(name+'.exe'))],check=True,capture_output=True,text=True)
    logs.append(result.stdout)
    print(result.stdout,end='')
(out/'host-test.log').write_text(''.join(logs),encoding='utf-8')
print('Actual functions/main loop + protocol tested with mocked GPIO/GTM; not a target build.')
