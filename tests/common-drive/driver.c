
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
