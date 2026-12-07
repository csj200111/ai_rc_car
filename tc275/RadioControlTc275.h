#ifndef RADIO_CONTROL_TC275_H
#define RADIO_CONTROL_TC275_H
#include "RadioProtocol.h"
/* CPU0 only. ASCLIN1: mikroBUS TX=P15.0 pin13, RX=P15.1 pin14.
 * Same polled iLLD setup as the verified ASCLIN0 path, at 9600 baud. */
static ControlRouter controlRouter;
static boolean radioReady;
volatile uint32 radio_ready, radio_baud_hz, radio_uart_errors;
volatile uint32 radio_owner, radio_session_active, radio_rejected;
static char radioTx[40];
static unsigned int radioTxLength, radioTxOffset;
static uint32 radioReportedRequest, radioReportedLink;
static boolean Radio_Init(void)
{
    Ifx_ASCLIN *uart = &MODULE_ASCLIN1;
    float32 baud;
    IfxAsclin_enableModule(uart);
    IfxAsclin_setClockSource(uart, IfxAsclin_ClockSource_noClock);
    IfxAsclin_setFrameMode(uart, IfxAsclin_FrameMode_initialise);
    IfxAsclin_setPrescaler(uart, 1);
    IfxAsclin_setClockSource(uart, IfxAsclin_ClockSource_kernelClock);
    /* Sample at the bit center with a finer timing grid. */
    if (!IfxAsclin_setBitTiming(uart, 9600.0f, IfxAsclin_OversamplingFactor_16,
                              IfxAsclin_SamplePointPosition_8, IfxAsclin_SamplesPerBit_one))
    {
        return FALSE;
    }
    IfxAsclin_setClockSource(uart, IfxAsclin_ClockSource_noClock);
    IfxAsclin_enableLoopBackMode(uart, FALSE);
    IfxAsclin_enableParity(uart, FALSE);
    IfxAsclin_setStopBit(uart, IfxAsclin_StopBit_1);
    IfxAsclin_setShiftDirection(uart, IfxAsclin_ShiftDirection_lsbFirst);
    IfxAsclin_setDataLength(uart, IfxAsclin_DataLength_8);
    IfxAsclin_setIdleDelay(uart, IfxAsclin_IdleDelay_0);
    IfxAsclin_setTxFifoInletWidth(uart, IfxAsclin_TxFifoInletWidth_1);
    IfxAsclin_setRxFifoOutletWidth(uart, IfxAsclin_RxFifoOutletWidth_1);
    IfxAsclin_setFrameMode(uart, IfxAsclin_FrameMode_asc);
    /* External 47k/68k divider sets RX levels; an internal pull-up can bias LOW. */
    IfxAsclin_initRxPin(&IfxAsclin1_RXA_P15_1_IN, IfxPort_InputMode_noPullDevice,
                       IfxPort_PadDriver_cmosAutomotiveSpeed1);
    IfxAsclin_initTxPin(&IfxAsclin1_TX_P15_0_OUT, IfxPort_OutputMode_pushPull,
                       IfxPort_PadDriver_cmosAutomotiveSpeed1);
    IfxAsclin_setClockSource(uart, IfxAsclin_ClockSource_kernelClock);
    IfxAsclin_disableAllFlags(uart);
    IfxAsclin_clearAllFlags(uart);
    IfxAsclin_enableFrameErrorFlag(uart, TRUE);
    IfxAsclin_enableParityErrorFlag(uart, TRUE);
    IfxAsclin_enableRxFifoOverflowFlag(uart, TRUE);
    IfxAsclin_enableRxFifoInlet(uart, TRUE);
    IfxAsclin_enableTxFifoOutlet(uart, TRUE);
    IfxAsclin_flushRxFifo(uart);
    IfxAsclin_flushTxFifo(uart);
    baud = IfxAsclin_getShiftFrequency(uart);
    radio_baud_hz = (uint32)baud;
    if (!(baud > 9504.0f && baud < 9696.0f)) return FALSE;
    radioReady = TRUE;
    radio_ready = 1;
    return TRUE;
}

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
#endif
