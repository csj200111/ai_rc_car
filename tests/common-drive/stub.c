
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
