
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "WiredProtocol.h"
typedef uint32_t uint32;
typedef int IfxMultican_Can;
typedef struct { struct { struct { unsigned TEC,REC; } B; } ECNT;
                 struct { struct { unsigned BOFF; } B; } SR; } NodeRegs;
typedef struct { NodeRegs *node; } IfxMultican_Can_Node;
typedef int IfxMultican_Can_MsgObj;
typedef unsigned IfxMultican_Status;
typedef struct { uint32 id, data[2]; unsigned lengthCode; } IfxMultican_Message;
enum { TRUE=1, IfxMultican_DataLengthCode_0=0, IfxMultican_DataLengthCode_8=8,
       IfxMultican_Status_ok=0, IfxMultican_Status_newData=256 };
static unsigned ticks, haveRx, sends, readStatus=256, sendStatus, standby;
static unsigned txFill;
static char uartText[17];
static int MODULE_STM0, MODULE_P20, MODULE_ASCLIN0;
static WiredProtocol wiredProtocol;
static int wiredReady=1, wiredReplyPending;
static IfxMultican_Message nextRx, lastAck;
static uint32 IfxStm_getLower(int *p) { (void)p; return ticks; }
static void IfxPort_setPinHigh(int *p, unsigned pin) { (void)p; assert(pin==6); standby=1; }
static int IfxMultican_Can_MsgObj_isRxPending(IfxMultican_Can_MsgObj *p) { (void)p; return haveRx; }
static void IfxMultican_Message_init(IfxMultican_Message *p,uint32 id,uint32 lo,uint32 hi,unsigned len)
{ *p=(IfxMultican_Message){id,{lo,hi},len}; }
static unsigned IfxMultican_Can_MsgObj_readMessage(IfxMultican_Can_MsgObj *p,IfxMultican_Message *m)
{ (void)p; assert(haveRx); *m=nextRx; haveRx=0; return readStatus; }
static unsigned IfxMultican_Can_MsgObj_sendMessage(IfxMultican_Can_MsgObj *p,IfxMultican_Message *m)
{ (void)p; ++sends; lastAck=*m; return sendStatus; }
static unsigned IfxAsclin_getTxFifoFillLevel(int *p) { (void)p; return txFill; }
static void IfxAsclin_writeTxData(int *p,uint32 c)
{ (void)p; assert(txFill<16); uartText[txFill++]=(char)c; uartText[txFill]=0; }
#ifndef CAN_BENCH_TC275_H
#define CAN_BENCH_TC275_H


#include "CanBenchProtocol.h"

/* CPU0 main-loop ownership only, no CAN interrupts. Init is called with motors stopped. */
static IfxMultican_Can canBenchModule;
static IfxMultican_Can_Node canBenchNode;
static IfxMultican_Can_MsgObj canBenchRx, canBenchTx;
static CanBenchWatch canBenchWatch;
volatile uint32 can_bench_ready = 0;
volatile uint32 can_bench_link_ok = 0;
volatile uint32 can_bench_reason = CB_WAITING;
volatile uint32 can_bench_rx_count = 0;
volatile uint32 can_bench_last_sequence = 0;
volatile uint32 can_bench_bad_frames = 0;
volatile uint32 can_bench_ack_queued = 0; /* Queue success is NOT peer receipt. */
volatile uint32 can_bench_ack_dropped = 0;
volatile uint32 can_bench_tec = 0, can_bench_rec = 0;
volatile uint32 can_bench_bus_off = 0;
static unsigned int canBenchReportedReason = 99U;
static unsigned int canBenchReportedLink = 99U;
static uint32 canBenchReportedRequest;

static void CanBench_Service(void)
{
    uint32 now = IfxStm_getLower(&MODULE_STM0);
    IfxMultican_Message message;
    IfxMultican_Status status;
    uint8_t data[8];
    if (can_bench_ready)
    {
        /* Names/fields from the project's IfxCan_regdef.h; read-only snapshots. */
        can_bench_tec = canBenchNode.node->ECNT.B.TEC;
        can_bench_rec = canBenchNode.node->ECNT.B.REC;
        if (canBenchNode.node->SR.B.BOFF) can_bench_bus_off = 1;
        if (can_bench_bus_off)
        {
            CB_Fault(&canBenchWatch, CB_BUS_OFF); /* Restart board to recover. */
            IfxPort_setPinHigh(&MODULE_P20, 6);
        }
        else
        {
            CB_Poll(&canBenchWatch, now);
            /* One receive object / bounded read: never wait for a CAN peer. */
            if (IfxMultican_Can_MsgObj_isRxPending(&canBenchRx))
            {
                IfxMultican_Message_init(&message, 0, 0, 0, IfxMultican_DataLengthCode_0);
                status = IfxMultican_Can_MsgObj_readMessage(&canBenchRx, &message);
                if (status != IfxMultican_Status_newData)
                {
                    ++can_bench_bad_frames;
                    CB_Fault(&canBenchWatch, CB_BAD_FRAME);
                }
                else
                {
                    CB_Unpack(message.data[0], data);
                    CB_Unpack(message.data[1], data + 4);
                    /* Receive object accepts only the matching standard data frame. */
                    if (!CB_Valid(message.id, CB_HEARTBEAT_ID, (unsigned int)message.lengthCode, 0, 0, data))
                    {
                        ++can_bench_bad_frames;
                        CB_Fault(&canBenchWatch, CB_BAD_FRAME);
                    }
                    else if (CB_Accept(&canBenchWatch, data, now))
                    {
                        ++can_bench_rx_count;
                        can_bench_last_sequence = CB_Sequence(data);
                        IfxMultican_Message_init(&message, CB_ACK_ID, CB_Pack(data), CB_Pack(data + 4),
                                                 IfxMultican_DataLengthCode_8);
                        if (IfxMultican_Can_MsgObj_sendMessage(&canBenchTx, &message) == IfxMultican_Status_ok)
                            ++can_bench_ack_queued;
                        else ++can_bench_ack_dropped;
                    }
                }
            }
        }
    }
    can_bench_link_ok = canBenchWatch.healthy;
    can_bench_reason = canBenchWatch.reason;
}

static void CanBench_EnforceStop(void)
{
    /* B2 has no valid sensor data. A healthy diagnostic link still cannot ARM.
     * Run this AFTER processing UART and BEFORE applying any motor request. */
    if (wiredProtocol.armed || wiredProtocol.duty)
    {
        WP_Stop(&wiredProtocol, can_bench_link_ok ? WP_SENSOR_NOT_READY : WP_CAN_ERROR);
        wiredReplyPending = TRUE;
    }
}

static void CanBench_Report(void)
{
    char response[16];
    int length, i;
    if (!wiredReady) return;
    if (canBenchReportedReason == can_bench_reason && canBenchReportedLink == can_bench_link_ok &&
        canBenchReportedRequest == wiredProtocol.status_count) return;
    length = snprintf(response, sizeof(response), "CAN L%u E%u\n",
                      (unsigned int)can_bench_link_ok, (unsigned int)can_bench_reason);
    if (length <= 0 || length >= (int)sizeof(response) ||
        (unsigned int)length > 16U - IfxAsclin_getTxFifoFillLevel(&MODULE_ASCLIN0)) return;
    for (i = 0; i < length; ++i) IfxAsclin_writeTxData(&MODULE_ASCLIN0, (uint32)response[i]);
    canBenchReportedReason = can_bench_reason;
    canBenchReportedLink = can_bench_link_ok;
    canBenchReportedRequest = wiredProtocol.status_count;
}
#endif

static NodeRegs regs;
static void incoming(unsigned sequence,unsigned boot) {
    uint8_t d[8]; CB_Encode(d,sequence,boot);
    IfxMultican_Message_init(&nextRx,CB_HEARTBEAT_ID,CB_Pack(d),CB_Pack(d+4),8); haveRx=1;
}
int main(void) {
    CB_Init(&canBenchWatch,500); can_bench_ready=1; canBenchNode.node=&regs;
    WP_Init(&wiredProtocol,1000,250);
    for (unsigned i=0;i<5;++i) {
        ticks=i*100; incoming(i,i<3); CanBench_Service();
        assert(sends==i+1 && can_bench_rx_count==i+1);
        assert(!!can_bench_link_ok==(i>=4));
        assert(lastAck.id==CB_ACK_ID && lastAck.lengthCode==8);
        assert(lastAck.data[0]==nextRx.data[0] && lastAck.data[1]==nextRx.data[1]);
    }
    CanBench_Report(); assert(!strcmp(uartText,"CAN L1 E0\n"));
    txFill=0; uartText[0]=0; CanBench_Report(); assert(txFill==0);
    ++wiredProtocol.status_count; txFill=16; CanBench_Report();
    txFill=0; CanBench_Report(); assert(!strcmp(uartText,"CAN L1 E0\n"));
    incoming(4,0); ticks=899; CanBench_Service(); assert(can_bench_link_ok && sends==5);
    ticks=900; CanBench_Service(); assert(!can_bench_link_ok && can_bench_reason==CB_STALE);
    incoming(5,0); CanBench_Service(); assert(!can_bench_link_ok);
    incoming(6,0); ticks=1000; CanBench_Service(); assert(can_bench_link_ok);
    incoming(7,0); nextRx.lengthCode=7; CanBench_Service();
    assert(!can_bench_link_ok && can_bench_reason==CB_BAD_FRAME && can_bench_bad_frames==1);
    incoming(8,0); readStatus=384; CanBench_Service();
    assert(can_bench_bad_frames==2); readStatus=256;
    incoming(9,0); sendStatus=32; CanBench_Service(); assert(can_bench_ack_dropped==1);
    sendStatus=0; incoming(10,0); CanBench_Service(); assert(can_bench_link_ok);
    incoming(0,1); CanBench_Service(); assert(!can_bench_link_ok && can_bench_reason==CB_PEER_BOOT);
    regs.ECNT.B.TEC=255; regs.ECNT.B.REC=12; regs.SR.B.BOFF=1; CanBench_Service();
    assert(can_bench_reason==CB_BUS_OFF && can_bench_tec==255 && can_bench_rec==12 && standby);
    regs.SR.B.BOFF=0; incoming(11,0); CanBench_Service(); assert(!can_bench_link_ok && haveRx);
    wiredProtocol.armed=1; wiredProtocol.duty=50; CanBench_EnforceStop();
    assert(!wiredProtocol.armed && !wiredProtocol.duty && wiredProtocol.reason==WP_CAN_ERROR && wiredReplyPending);
    puts("PASS actual TC275 CAN service/report: receive/echo, duplicates/expiry, bad/lost frames, TX busy, peer boot, bus-off latch, bounded UART retry");
    return 0;
}
