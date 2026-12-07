#include <assert.h>
#include <stdio.h>
#include "main.h"
#include "CanBenchStm32.h"

static CAN_TypeDef fakeCan;
static uint32_t fakeNow, freeMailboxes=3, aborts, sends;
static uint8_t txData[8], rxData[8];
static unsigned int haveRx;
static CAN_RxHeaderTypeDef rxHeader;

uint32_t HAL_GetTick(void) { return fakeNow; }
void HAL_Delay(uint32_t ms) { fakeNow += ms; }
uint32_t HAL_CAN_GetRxFifoFillLevel(const CAN_HandleTypeDef *h, uint32_t fifo)
{ (void)h; assert(fifo==CAN_RX_FIFO0); return haveRx; }
HAL_StatusTypeDef HAL_CAN_GetRxMessage(CAN_HandleTypeDef *h, uint32_t fifo, CAN_RxHeaderTypeDef *rx, uint8_t *d)
{ (void)h; (void)fifo; assert(haveRx); *rx=rxHeader; memcpy(d,rxData,8); haveRx=0; return HAL_OK; }
uint32_t HAL_CAN_GetTxMailboxesFreeLevel(const CAN_HandleTypeDef *h)
{ (void)h; return freeMailboxes; }
HAL_StatusTypeDef HAL_CAN_AbortTxRequest(CAN_HandleTypeDef *h, uint32_t mailboxes)
{ (void)h; assert(mailboxes==(CAN_TX_MAILBOX0|CAN_TX_MAILBOX1|CAN_TX_MAILBOX2)); ++aborts; freeMailboxes=3; return HAL_OK; }
HAL_StatusTypeDef HAL_CAN_AddTxMessage(CAN_HandleTypeDef *h, const CAN_TxHeaderTypeDef *tx, const uint8_t *d, uint32_t *mailbox)
{
    (void)h; assert(tx->StdId==CB_HEARTBEAT_ID && tx->DLC==8 && tx->IDE==CAN_ID_STD && tx->RTR==CAN_RTR_DATA);
    memcpy(txData,d,8); *mailbox=CAN_TX_MAILBOX0; ++sends; return HAL_OK;
}
static void reply(void)
{
    rxHeader=(CAN_RxHeaderTypeDef){0}; rxHeader.StdId=CB_ACK_ID;
    rxHeader.IDE=CAN_ID_STD; rxHeader.RTR=CAN_RTR_DATA; rxHeader.DLC=8;
    memcpy(rxData,txData,8); haveRx=1;
}
static void reset(void)
{
    memset(&fakeCan,0,sizeof(fakeCan)); canBenchBus.Instance=&fakeCan;
    CB_Init(&canBenchAck,500); stm_can_ready=1; stm_can_bus_off=0;
    stm_can_tx_enabled=1; canBenchLastTx=0U-100U; fakeNow=0;
    canBenchNextSequence=0; canBenchPending=0; canBenchBootRemaining=3;
    stm_can_ack_count=0; stm_can_ack_ok=0; stm_can_rx_bad=0;
    haveRx=0; freeMailboxes=3; sends=0; aborts=0;
}
int main(void)
{
    reset();
    for (unsigned i=0;i<5;++i) {
        fakeNow=i*100; CANBench_Service(); assert(sends==i+1);
        assert(CB_Sequence(txData)==i && txData[1]==(i<3?3:1));
        reply(); fakeNow++; CANBench_Service(); assert(stm_can_ack_count==i+1);
        assert(!!stm_can_ack_ok==(i>=4));
    }
    /* Late/duplicate or mutated echo cannot refresh an existing healthy lease. */
    unsigned last=canBenchAck.updated;
    reply(); CANBench_Service(); assert(stm_can_rx_bad==1 && canBenchAck.updated==last);
    fakeNow=500; CANBench_Service(); reply(); rxData[2] ^= 1; CANBench_Service();
    assert(stm_can_rx_bad==2 && canBenchAck.updated==last);
    reply(); rxHeader.IDE=CAN_ID_EXT; CANBench_Service(); assert(stm_can_rx_bad==3);
    reply(); rxHeader.RTR=CAN_RTR_REMOTE; CANBench_Service(); assert(stm_can_rx_bad==4);
    reply(); rxHeader.DLC=7; CANBench_Service(); assert(stm_can_rx_bad==5);
    stm_can_tx_enabled=0; fakeNow=last+499; CANBench_Service(); assert(stm_can_ack_ok);
    fakeNow++; CANBench_Service(); assert(!stm_can_ack_ok && stm_can_ack_reason==CB_STALE);
    unsigned before=sends; CANBench_Wait(250); assert(sends==before);
    /* A previously queued response is rejected after its own 500 ms window. */
    reply(); CANBench_Service(); assert(!stm_can_ack_ok);
    reset(); CANBench_Service(); freeMailboxes=2; fakeNow=500;
    CANBench_Service(); assert(aborts==1 && !canBenchPending);
    reset(); CANBench_Service(); fakeCan.ESR=CAN_ESR_BOFF; CANBench_Service();
    assert(stm_can_ack_reason==CB_BUS_OFF && !stm_can_ack_ok);
    fakeCan.ESR=0; fakeNow=1000; CANBench_Service(); assert(sends==1 && stm_can_bus_off);
    puts("PASS STM32 actual CAN service with real HAL types: startup/echo, stale or malformed ACK, TX pause, bounded busy abort, latched bus-off");
    return 0;
}
