#ifndef CAN_BENCH_TC275_H
#define CAN_BENCH_TC275_H

#include "Multican/Can/IfxMultican_Can.h"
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

#include "SensorCanTc275.h"

static void CanBench_Init(void)
{
    IfxMultican_Can_Config moduleConfig;
    IfxMultican_Can_NodeConfig nodeConfig;
    IfxMultican_Can_MsgObjConfig objectConfig;
    CB_Init(&canBenchWatch, tc275_stm_hz / 2U);
    CB_Fault(&canBenchWatch, CB_INIT_ERROR);
    /* Lite Kit manual v1.2 table 9: P20.6 STB high = standby; low = normal. */
    IfxPort_setPinHigh(&MODULE_P20, 6);
    IfxPort_setPinModeOutput(&MODULE_P20, 6, IfxPort_OutputMode_pushPull, IfxPort_OutputIdx_general);
    IfxMultican_Can_initModuleConfig(&moduleConfig, &MODULE_CAN);
    if (IfxMultican_Can_initModule(&canBenchModule, &moduleConfig) != IfxMultican_Status_ok) return;
    IfxMultican_Can_Node_initConfig(&nodeConfig, &canBenchModule);
    nodeConfig.nodeId = IfxMultican_NodeId_0;
    nodeConfig.baudrate = 250000U;
    nodeConfig.samplePoint = 8750U;
    nodeConfig.synchJumpWidth = 625U;
    nodeConfig.loopBackMode = FALSE;
    nodeConfig.analyzerMode = FALSE;
    nodeConfig.rxPin = &IfxMultican_RXD0B_P20_7_IN;
    nodeConfig.txPin = &IfxMultican_TXD0_P20_8_OUT;
    nodeConfig.rxPinMode = IfxPort_InputMode_pullUp;
    nodeConfig.txPinMode = IfxPort_OutputMode_pushPull;
    if (IfxMultican_Can_Node_init(&canBenchNode, &nodeConfig) != IfxMultican_Status_ok) return;
    IfxMultican_Can_MsgObj_initConfig(&objectConfig, &canBenchNode);
    objectConfig.msgObjId = 0;
    objectConfig.messageId = CB_HEARTBEAT_ID;
    objectConfig.acceptanceMask = 0x7FFU;
    objectConfig.frame = IfxMultican_Frame_receive;
    objectConfig.control.extendedFrame = FALSE;
    objectConfig.control.matchingId = TRUE;
    objectConfig.control.messageLen = IfxMultican_DataLengthCode_8;
    if (IfxMultican_Can_MsgObj_init(&canBenchRx, &objectConfig) != IfxMultican_Status_ok) return;
    objectConfig.msgObjId = 1;
    objectConfig.messageId = CB_ACK_ID;
    objectConfig.frame = IfxMultican_Frame_transmit;
    objectConfig.control.singleTransmitTrial = TRUE;
    if (IfxMultican_Can_MsgObj_init(&canBenchTx, &objectConfig) != IfxMultican_Status_ok) return;
    if (!SensorCan_InitRx()) return;
    can_bench_ready = 1;
    CB_Fault(&canBenchWatch, CB_WAITING);
    IfxPort_setPinLow(&MODULE_P20, 6);
}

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
    /* B3 observes measurements only. Sensor-based drive authorization is not implemented.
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
