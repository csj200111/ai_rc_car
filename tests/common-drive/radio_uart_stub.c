#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "RadioProtocol.h"
typedef uint32_t uint32;
typedef int boolean;
enum {FALSE=0,TRUE=1};
typedef union {uint32 U;struct {unsigned FE:1,PE:1,RFO:1;} B;} Ifx_ASCLIN_FLAGS;
typedef struct {Ifx_ASCLIN_FLAGS FLAGS;char rx[128],tx[17];unsigned ri,rn,tn;} Ifx_ASCLIN;
static Ifx_ASCLIN MODULE_ASCLIN0,MODULE_ASCLIN1;
static unsigned clockTicks;static int MODULE_STM0;
static uint32 IfxStm_getLower(int *p){(void)p;return clockTicks;}
static unsigned IfxAsclin_getRxFifoFillLevel(Ifx_ASCLIN *u){return u->rn-u->ri;}
static unsigned IfxAsclin_readRxData(Ifx_ASCLIN *u){assert(u->ri<u->rn);return (unsigned char)u->rx[u->ri++];}
static unsigned IfxAsclin_getTxFifoFillLevel(Ifx_ASCLIN *u){return u->tn;}
static void IfxAsclin_writeTxData(Ifx_ASCLIN *u,uint32 b){assert(u->tn<16);u->tx[u->tn++]=(char)b;u->tx[u->tn]=0;}
static void IfxAsclin_flushRxFifo(Ifx_ASCLIN *u){u->ri=u->rn=0;}
static void IfxAsclin_clearAllFlags(Ifx_ASCLIN *u){u->FLAGS.U=0;}
static void receive(Ifx_ASCLIN *u,const char *s){assert(strlen(s)<sizeof u->rx);strcpy(u->rx,s);u->ri=0;u->rn=(unsigned)strlen(s);}
static WiredProtocol wiredProtocol;
static ControlRouter controlRouter;
static boolean wiredReady=TRUE,wiredReplyPending;
static unsigned pwmTestApplied,drive_applied_action;
static uint32 wired_reason,wired_first_error_flags,wired_last_error_flags,wired_frame_errors;
static uint32 wired_parity_errors,wired_rx_overflows,wired_uart_errors,wired_rx_bytes;
