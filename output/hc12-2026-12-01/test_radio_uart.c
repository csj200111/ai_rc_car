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
static boolean radioReady;
volatile uint32 radio_ready, radio_baud_hz, radio_uart_errors;
volatile uint32 radio_owner, radio_session_active, radio_rejected;
static char radioTx[40];
static unsigned int radioTxLength, radioTxOffset;
static uint32 radioReportedRequest, radioReportedLink;
static void Radio_Service(void)
{
    unsigned int budget=32U;
    Ifx_ASCLIN_FLAGS flags;
    if(!radioReady) return;
    CR_Poll(&controlRouter,&wiredProtocol,IfxStm_getLower(&MODULE_STM0));
    flags.U=MODULE_ASCLIN1.FLAGS.U;
    if(flags.B.FE || flags.B.PE || flags.B.RFO) {
        ++radio_uart_errors;
        if(controlRouter.owner) CR_Fault(&controlRouter,&wiredProtocol,WP_UART_ERROR);
        controlRouter.radio_length=0;controlRouter.radio_discard=1;
        IfxAsclin_flushRxFifo(&MODULE_ASCLIN1);IfxAsclin_clearAllFlags(&MODULE_ASCLIN1);
        return;
    }
    while(budget-- && IfxAsclin_getRxFifoFillLevel(&MODULE_ASCLIN1)) {
        CR_Byte(&controlRouter,&wiredProtocol,1U,(unsigned char)IfxAsclin_readRxData(&MODULE_ASCLIN1),
                IfxStm_getLower(&MODULE_STM0),radioReady);
        wiredReplyPending=TRUE;
    }
}

static void Radio_Report(void)
{
    unsigned int budget=16U;
    char payload[16];
    int n;
    radio_owner=controlRouter.owner;radio_session_active=controlRouter.active;radio_rejected=controlRouter.rejected;
    if(!radioReady) return;
    if(radioTxOffset==radioTxLength && radioReportedRequest!=controlRouter.reply_count) {
        radioReportedRequest=controlRouter.reply_count;
        if(controlRouter.ready_reply) strcpy(payload,"READY");
        else {
            n=RP_Status(payload,sizeof(payload),&wiredProtocol,
                        (unsigned int)pwmTestApplied,(unsigned int)drive_applied_action);
            if(n<=0 || n>=(int)sizeof(payload)) return;
        }
        radioTxLength=(unsigned int)RP_Encode(radioTx,controlRouter.epoch,controlRouter.reply_sequence,payload);
        radioTxOffset=0;
    }
    while(budget-- && radioTxOffset<radioTxLength && IfxAsclin_getTxFifoFillLevel(&MODULE_ASCLIN1)<16U)
        IfxAsclin_writeTxData(&MODULE_ASCLIN1,(uint32)radioTx[radioTxOffset++]);
}

static void Radio_LinkReport(void)
{
    char response[16];int n,i;
    if(!wiredReady || radioReportedLink==controlRouter.link_count) return;
    n=snprintf(response,sizeof(response),"LINK R%u E%u\n",controlRouter.owner,wiredProtocol.reason);
    if(n<=0 || n>=(int)sizeof(response) || (unsigned int)n>16U-IfxAsclin_getTxFifoFillLevel(&MODULE_ASCLIN0)) return;
    for(i=0;i<n;++i) IfxAsclin_writeTxData(&MODULE_ASCLIN0,(uint32)response[i]);
    radioReportedLink=controlRouter.link_count;
}
static void Wired_Service(void)
{
    uint32 budget = 32;
    Ifx_ASCLIN_FLAGS flags;
    Ifx_ASCLIN *uart = &MODULE_ASCLIN0;
    if (!wiredReady) return;
    if (WP_Poll(&wiredProtocol, IfxStm_getLower(&MODULE_STM0))) wiredReplyPending = TRUE;
    CR_Poll(&controlRouter, &wiredProtocol, IfxStm_getLower(&MODULE_STM0));
    if (wiredProtocol.reason != wired_reason) wiredReplyPending = TRUE;
    /* One hardware read: all error decisions/diagnostics use this snapshot. */
    flags.U = uart->FLAGS.U;
    if (flags.B.FE || flags.B.PE || flags.B.RFO)
    {
        if (wired_first_error_flags == 0U) wired_first_error_flags = flags.U;
        wired_last_error_flags = flags.U;
        if (flags.B.FE) ++wired_frame_errors;
        if (flags.B.PE) ++wired_parity_errors;
        if (flags.B.RFO) ++wired_rx_overflows;
        if (!controlRouter.owner) CR_Fault(&controlRouter, &wiredProtocol, WP_UART_ERROR);
        controlRouter.usb_length = 0;
        controlRouter.usb_discard = 1;
        IfxAsclin_flushRxFifo(uart);
        IfxAsclin_clearAllFlags(uart);
        ++wired_uart_errors;
        wiredReplyPending = TRUE;
        return;
    }
    while (budget-- && IfxAsclin_getRxFifoFillLevel(uart))
    {
        unsigned char byte = (unsigned char)IfxAsclin_readRxData(uart);
        ++wired_rx_bytes;
        CR_Byte(&controlRouter, &wiredProtocol, 0U, byte, IfxStm_getLower(&MODULE_STM0), radioReady);
        wiredReplyPending = TRUE;
    }
}int main(void) {
    char frame[40],stream[120]={0},copy[40],*payload;uint32_t session;unsigned seq;
    CR_Init(&controlRouter);WP_Init(&wiredProtocol,1000,250);radioReady=TRUE;
    receive(&MODULE_ASCLIN0,"LINK RADIO\n");Wired_Service();assert(controlRouter.owner);
    MODULE_ASCLIN0.tn=16;Radio_LinkReport();assert(radioReportedLink==0);
    MODULE_ASCLIN0.tn=0;Radio_LinkReport();assert(!strcmp(MODULE_ASCLIN0.tx,"LINK R1 E0\n"));
    receive(&MODULE_ASCLIN1,"HELLO\n");Radio_Service();assert(controlRouter.active && controlRouter.ready_reply);
    MODULE_ASCLIN1.tn=16;Radio_Report();assert(radioTxOffset==0 && radioTxLength>16);
    for(unsigned i=0;i<4;++i){MODULE_ASCLIN1.tn=0;Radio_Report();if(MODULE_ASCLIN1.tn)strcat(stream,MODULE_ASCLIN1.tx);}
    assert(strlen(stream)==radioTxLength);strcpy(copy,stream);copy[strlen(copy)-1]=0;
    assert(RP_Decode(copy,&session,&seq,&payload) && !strcmp(payload,"READY") && seq==0);
    RP_Encode(frame,controlRouter.epoch,1,"BENCH ON");
    char a[12];memcpy(a,frame,11);a[11]=0;receive(&MODULE_ASCLIN1,a);Radio_Service();
    assert(!wiredProtocol.bench_enabled);receive(&MODULE_ASCLIN1,frame+11);Radio_Service();assert(wiredProtocol.bench_enabled);
    RP_Encode(frame,controlRouter.epoch,2,"ARM");receive(&MODULE_ASCLIN1,frame);Radio_Service();assert(wiredProtocol.armed);
    MODULE_ASCLIN0.FLAGS.B.FE=1;Wired_Service();assert(wiredProtocol.armed && wired_frame_errors==1 && wired_uart_errors==1);
    /* Unconnected/non-owner USB noise cannot renew or cancel the radio lease. */
    MODULE_ASCLIN1.FLAGS.B.RFO=1;Radio_Service();assert(!wiredProtocol.armed && !controlRouter.active && radio_uart_errors==1);
    assert(wiredProtocol.reason==WP_UART_ERROR && !MODULE_ASCLIN1.FLAGS.U);
    receive(&MODULE_ASCLIN1,"\nHELLO\n");Radio_Service();assert(controlRouter.active);
    RP_Encode(frame,controlRouter.epoch,1,"BENCH ON");receive(&MODULE_ASCLIN1,frame);Radio_Service();
    RP_Encode(frame,controlRouter.epoch,2,"ARM");receive(&MODULE_ASCLIN1,frame);Radio_Service();
    RP_Encode(frame,controlRouter.epoch,3,"DRIVE F 50");receive(&MODULE_ASCLIN1,frame);Radio_Service();
    if(IfxAsclin_getRxFifoFillLevel(&MODULE_ASCLIN1)) Radio_Service();
    assert(wiredProtocol.duty==50);pwmTestApplied=50;
    /* TX congestion must not delay lease expiry or session revocation. */
    MODULE_ASCLIN1.tn=16;clockTicks=1000;Radio_Service();CR_Observe(&controlRouter,&wiredProtocol);Radio_Report();
    assert(wiredProtocol.reason==WP_TIMEOUT && !wiredProtocol.armed && !controlRouter.active);
    receive(&MODULE_ASCLIN0,"\nLINK USB\n");Wired_Service();assert(!controlRouter.owner && !wiredProtocol.bench_enabled);
    radioReady=FALSE;receive(&MODULE_ASCLIN0,"LINK RADIO\n");Wired_Service();assert(!controlRouter.owner && wiredProtocol.reason==WP_BAD_COMMAND);
    /* The real FIFO reporter must frame the new applied automatic action. */
    radioReady=TRUE;wiredProtocol.auto_mode=1;wiredProtocol.armed=1;wiredProtocol.reason=WP_OK;
    pwmTestApplied=60;drive_applied_action=DRIVE_LEFT;controlRouter.ready_reply=0;
    ++controlRouter.reply_count;radioTxOffset=radioTxLength=0;stream[0]=0;
    for(unsigned i=0;i<4;++i){MODULE_ASCLIN1.tn=0;Radio_Report();if(MODULE_ASCLIN1.tn)strcat(stream,MODULE_ASCLIN1.tx);}
    strcpy(copy,stream);copy[strlen(copy)-1]=0;
    assert(RP_Decode(copy,&session,&seq,&payload) && !strcmp(payload,"AL D60 A1 E0"));
    puts("PASS actual UART service/report bodies: fragmented RX, 32-byte budget, error snapshot/flush, owner isolation, FIFO-sized TX chunks, link status, timeout despite full TX, init failure refuses radio");
    return 0;
}
