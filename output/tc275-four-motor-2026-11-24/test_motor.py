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
'''
decls = source[source.index('/* CPU0-only diagnostics'):source.index('/* Writes LOW latches')]
functions = block('static uint32 PwmTest_MotorMask(uint32 selection)') + '\n' + '\n'.join(block('static void '+name+'(void)') for name in
                      ['Motor_StopAllGpio', 'PwmTest_Stop', 'PwmTest_ApplyRequest', 'Motor_ReadPinLevels'])
loop = block('    while(1)')
driver = r'''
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
'''
tests = r'''
static void send(const char *s) {
    while (*s) WP_Byte(&wiredProtocol, (unsigned char)*s++, ticks);
    iteration();
}
static void stopped(void) {
    assert(!anyActive() && !pwmTestApplied && !pwm_test_applied_percent);
    for (unsigned i=0;i<4;++i) {
        assert(!muxPwm[i]);
        if (pwmTestReady) assert(!outputEnabled[i] && !channelEnabled[i]);
    }
    assert(MODULE_P33.value == 0 && MODULE_P02.value == 0);
}
static void running(unsigned m, unsigned duty) {
    static const unsigned masks[] = {1,2,3,4,8,12,15}, dirs[] = {1,4,5,16,64,80,85};
    assert(m < 7 && pwmTestApplied == duty && pwmTestMotor == m);
    for (unsigned i=0;i<4;++i) {
        assert(!!active(i) == !!(masks[m] & (1U << i)));
        if (active(i)) assert(compareDuty[i] == duty*10);
    }
    assert(motor_dir_high_mask == dirs[m] && !motor_gpio_fault_latched);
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
    static const char *selects[] = {"MOTOR A\n", "MOTOR B\n", "MOTOR AB\n", "MOTOR RL\n", "MOTOR RR\n", "MOTOR RB\n", "MOTOR ALL\n"};
    static const unsigned masks[] = {1,2,3,4,8,12,15};
    static const char *reports[] = {"MA D50 A1 E0\n", "MB D50 A1 E0\n", "MAB D50 A1 E0\n", "MRL D50 A1 E0\n", "MRR D50 A1 E0\n", "MRB D50 A1 E0\n", "MALL D50 A1 E0\n"};
    for (unsigned m=0; m<7; ++m) {
        const char *select = selects[m];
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
        /* A missing direction on any running motor must stop ALL outputs. */
        for (unsigned i=0;i<4;++i) {
            if (!(masks[m] & (1U << i))) continue;
            reset(); send(select); send("ARM\nPWM 50\n");
            MODULE_P33.forceLow=1U << (2*i); iteration(); stopped();
            assert(motor_gpio_fault_latched == (1U << (4+2*i)));
            MODULE_P33.forceLow=0; send("ARM\nPWM 50\n"); stopped();
            assert(wiredProtocol.reason == WP_HARDWARE_ERROR);
        }
        reset(); send(select); send("ARM\nPWM 50\n");
        MODULE_P33.forceHigh=2U; iteration(); stopped();
        for (unsigned unused=0;unused<4;++unused) {
            if (masks[m] & (1U << unused)) continue;
            reset(); send(select); send("ARM\nPWM 50\n");
            MODULE_P02.forceHigh=1U << (4+unused); iteration(); stopped();
            assert(motor_gpio_fault_latched == (1U << unused));
        }
        reset(); send(select); send("ARM\nPWM 50\n");
        tc275_sync_timeout=TRUE; iteration(); stopped();
        reset(); send(select); send("ARM\nPWM 50\n");
        wiredReady=FALSE; iteration(); stopped();
        reset(); send(select); send("ARM\nPWM 50\n");
        txFill=0; txText[0]=0; wiredReplyPending=TRUE; Wired_Report();
        assert(strcmp(txText,reports[m]) == 0);
        WP_Init(&wiredProtocol,1000,250); iteration(); stopped();
        assert(wiredProtocol.motor == WP_MOTOR_A && !wiredProtocol.armed);
        printf("PASS selection %u: drive/STOP/timeout/no restart/selection/UART/direction/unused EN/readiness\n", m);
    }
    reset(); send("ARM\nPWM 50\n"); running(0,50);
    send("MOTOR B\n"); stopped();
    send("PWM 50\n"); stopped();
    send("ARM\nPWM 50\n"); running(1,50);
    send("MOTOR A\nARM\nPWM 50\n"); running(0,50);
    send("MOTOR B\nARM\nPWM 50\n"); running(1,50);
    /* Same duty + different target must stop old output before changing direction. */
    pwm_test_request_motor=0; PwmTest_ApplyRequest(); Motor_ReadPinLevels(); running(0,50);
    pwm_test_request_motor=7; PwmTest_ApplyRequest(); stopped();
    reset(); send("ARM\nPWM 50\n"); pwm_test_request_percent=99; PwmTest_ApplyRequest(); stopped();
    for (unsigned i=0;i<4;++i) {
        reset(); MODULE_P02.forceHigh=1U << (4+i); iteration(); stopped();
        assert(motor_gpio_fault_latched == (1U << i));
    }
    for (unsigned from=0;from<7;++from) for (unsigned to=0;to<7;++to) {
        reset(); send(selects[from]); send("ARM\nPWM 50\n"); running(from,50);
        send(selects[to]); stopped(); assert(!wiredProtocol.armed);
        send("PWM 50\n"); stopped();
        send("ARM\nPWM 50\n"); running(to,50);
    }
    reset(); send("MOTOR AB\nARM\nPWM 50\n"); running(2,50);
    send("MOTOR ABA\n"); stopped(); assert(wiredProtocol.reason == WP_BAD_COMMAND);
    send("MOTOR AB\nARM\nPWM 50\n");
    txFill=0; txText[0]=0; wiredReplyPending=TRUE; Wired_Report();
    assert(strcmp(txText,"MAB D50 A1 E0\n") == 0);
    txFill=16; wiredReplyPending=TRUE; unsigned dropped=wired_tx_dropped; Wired_Report();
    assert(wired_tx_dropped == dropped+1 && !wiredReplyPending);
    send("STOP\n"); stopped();
    /* Hardware readiness and malformed command paths also stop an active pair. */
    send("MOTOR AB\nARM\nPWM 50\n"); pwmTestReady=FALSE; iteration(); stopped();
    reset(); send("MOTOR AB\nARM\nPWM 50\n");
    WP_Byte(&wiredProtocol,0,ticks); iteration(); stopped();
    /* Partial MOTOR AB must not select/arm; expiry cuts both active outputs. */
    reset(); send("MOTOR AB\nARM\nPWM 50\nMOTOR A"); ticks=250; iteration(); stopped();
    assert(wiredProtocol.reason == WP_BAD_COMMAND);
    reset(); send("MOTOR RB\nARM\nPWM 50\n"); running(5,50);
    send("MOTOR RBB\n"); stopped(); assert(wiredProtocol.reason == WP_BAD_COMMAND);
    /* A partial rear-pair command times out and cannot arm from its suffix. */
    send("MOTOR RB\nARM\nPWM 50\nMOTOR R"); ticks=250; iteration(); stopped();
    send("B\nPWM 50\n"); stopped();
    reset(); send("MOTOR ALL\nARM\nPWM 50\n"); running(6,50);
    send("MOTOR ALLL\n"); stopped(); assert(wiredProtocol.reason == WP_BAD_COMMAND);
    send("MOTOR ALL\nARM\nPWM 50\nMOTOR AL"); ticks=250; iteration(); stopped();
    send("L\nPWM 50\n"); stopped();
    reset(); send("MOTOR ALL\nARM\nPWM 50\n");
    pwmTestReady=FALSE; iteration(); stopped();
    reset(); send("MOTOR ALL\nARM\nPWM 50\n");
    WP_Byte(&wiredProtocol,0,ticks); iteration(); stopped();
    reset(); send("MOTOR ALL\nARM\nPWM 50\n");
    txFill=16; wiredReplyPending=TRUE; dropped=wired_tx_dropped; Wired_Report();
    assert(wired_tx_dropped == dropped+1 && !wiredReplyPending);
    ticks=1000; iteration(); stopped(); assert(wiredProtocol.reason == WP_TIMEOUT);
    txFill=0; txText[0]=0; wiredReplyPending=TRUE; Wired_Report();
    assert(strcmp(txText,"MALL D0 A0 E1\n") == 0);
    puts("PASS all 49 selection transitions, invalid input, all-output fault stop, TX response/FIFO, output ordering");
    return 0;
}
'''
generated = stub+decls+functions+driver+block('static void Wired_Report(void)')+'\nstatic void iteration(void) {\n'+loop[loop.index('{')+1:-1]+'\n}\n'+tests
(out/'test_motor_generated.c').write_text(generated, encoding='utf-8')
gcc = r'C:\msys64\ucrt64\bin\gcc.exe'
logs = []
for src, name in [(out/'test_motor_generated.c','test_motor'),
                  (root/'tests/wired-control/test_protocol.c','test_protocol')]:
    subprocess.run([gcc,'-std=c99','-Wall','-Wextra','-Werror','-I',str(out),str(src),'-o',str(out/(name+'.exe'))],check=True)
    result = subprocess.run([str(out/(name+'.exe'))],capture_output=True,text=True)
    if result.returncode:
        print(result.stdout, end='')
        print(result.stderr, end='')
        result.check_returncode()
    logs.append(result.stdout)
    print(result.stdout,end='')
(out/'host-test.log').write_text(''.join(logs),encoding='utf-8')
print('Actual functions/main loop + protocol tested with mocked GPIO/GTM; not a target build.')
