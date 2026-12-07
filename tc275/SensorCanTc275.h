#ifndef SENSOR_CAN_TC275_H
#define SENSOR_CAN_TC275_H
#include "SensorCanProtocol.h"

static IfxMultican_Can_MsgObj sensorCanObjects[SC_COUNT];
static SensorCanRx sensorCanRx[SC_COUNT];
static unsigned int sensorCanReady;
/* 0=ultrasonic mm, 1=left IR ADC counts, 2=right IR ADC counts. */
volatile uint32 sensor_can_raw[SC_COUNT], sensor_can_filtered[SC_COUNT];
volatile uint32 sensor_can_status[SC_COUNT], sensor_can_valid[SC_COUNT];
volatile uint32 sensor_can_reason[SC_COUNT], sensor_can_sequence[SC_COUNT];
volatile uint32 sensor_can_rx_count[SC_COUNT];
static uint32 sensorCanReportRequest;
static unsigned int sensorCanReportLine = 9U;
typedef struct { uint32 raw, filtered, status, valid, reason, sequence; } SensorCanSnapshot;
static SensorCanSnapshot sensorCanSnapshot[SC_COUNT];

static boolean SensorCan_InitRx(void)
{
    unsigned int i;
    IfxMultican_Can_MsgObjConfig config;
    IfxMultican_Can_MsgObj_initConfig(&config, &canBenchNode);
    config.acceptanceMask = 0x7FFU;
    config.frame = IfxMultican_Frame_receive;
    config.control.extendedFrame = FALSE;
    config.control.matchingId = TRUE;
    config.control.messageLen = IfxMultican_DataLengthCode_8;
    for (i = 0; i < SC_COUNT; ++i)
    {
        config.msgObjId = (IfxMultican_MsgObjId)(2U + i); /* 0/1 are heartbeat/ACK. */
        config.messageId = SC_BASE_ID + i;
        if (IfxMultican_Can_MsgObj_init(&sensorCanObjects[i], &config) != IfxMultican_Status_ok) return FALSE;
    }
    sensorCanReady = 1;
    return TRUE;
}

static void SensorCan_Service(void)
{
    unsigned int i, reason;
    uint32 now = IfxStm_getLower(&MODULE_STM0);
    IfxMultican_Message message;
    IfxMultican_Status status;
    uint8_t data[8];
    for (i = 0; i < SC_COUNT; ++i)
    {
        /* Discard old sensor epochs on missing heartbeat, peer boot or bus-off. */
        if (!can_bench_link_ok) memset(&sensorCanRx[i], 0, sizeof(sensorCanRx[i]));
        if (sensorCanReady && IfxMultican_Can_MsgObj_isRxPending(&sensorCanObjects[i]))
        {
            IfxMultican_Message_init(&message, 0, 0, 0, IfxMultican_DataLengthCode_0);
            status = IfxMultican_Can_MsgObj_readMessage(&sensorCanObjects[i], &message);
            if (can_bench_link_ok)
            {
                if (status != IfxMultican_Status_newData)
                {
                    sensorCanRx[i].bad = 1;
                    ++sensorCanRx[i].rejected;
                }
                else
                {
                    CB_Unpack(message.data[0], data); CB_Unpack(message.data[1], data + 4);
                    if (SC_Receive(&sensorCanRx[i], i, message.id, (unsigned int)message.lengthCode, data, now))
                        ++sensor_can_rx_count[i];
                }
            }
        }
        reason = SC_Reason(&sensorCanRx[i], now, tc275_stm_hz / 2U, can_bench_link_ok);
        sensor_can_reason[i] = reason;
        sensor_can_valid[i] = reason == SC_OK;
        sensor_can_status[i] = sensorCanRx[i].status;
        sensor_can_sequence[i] = sensorCanRx[i].sequence;
        sensor_can_raw[i] = (reason == SC_OK || reason == SC_WARMING) ? sensorCanRx[i].raw : 0;
        sensor_can_filtered[i] = reason == SC_OK ? sensorCanRx[i].filtered : 0;
    }
}

static void SensorCan_Report(void)
{
    static const char * const names[SC_COUNT] = {"US", "IL", "IR"};
    unsigned int i, channel;
    char response[16];
    int length;
    SensorCanSnapshot *s;
    if (!wiredReady) return;
    if (sensorCanReportRequest != wiredProtocol.sensor_status_count)
    {
        sensorCanReportRequest = wiredProtocol.sensor_status_count;
        for (i = 0; i < SC_COUNT; ++i)
        {
            sensorCanSnapshot[i].raw = sensor_can_raw[i];
            sensorCanSnapshot[i].filtered = sensor_can_filtered[i];
            sensorCanSnapshot[i].status = sensor_can_status[i];
            sensorCanSnapshot[i].valid = sensor_can_valid[i];
            sensorCanSnapshot[i].reason = sensor_can_reason[i];
            sensorCanSnapshot[i].sequence = sensor_can_sequence[i];
        }
        sensorCanReportLine = 0;
    }
    if (sensorCanReportLine >= 9U) return;
    channel = sensorCanReportLine / 3U;
    s = &sensorCanSnapshot[channel];
    if (sensorCanReportLine % 3U == 0U)
        length = snprintf(response, sizeof(response), "%s R%u F%u\n", names[channel],
                          (unsigned int)s->raw, (unsigned int)s->filtered);
    else if (sensorCanReportLine % 3U == 1U)
        length = snprintf(response, sizeof(response), "%s S%u V%u E%u\n", names[channel],
                          (unsigned int)s->status, (unsigned int)s->valid, (unsigned int)s->reason);
    else
        length = snprintf(response, sizeof(response), "%s Q%u\n", names[channel], (unsigned int)s->sequence);
    if (length <= 0 || length >= (int)sizeof(response) ||
        (unsigned int)length > 16U - IfxAsclin_getTxFifoFillLevel(&MODULE_ASCLIN0)) return;
    for (i = 0; i < (unsigned int)length; ++i) IfxAsclin_writeTxData(&MODULE_ASCLIN0, (uint32)response[i]);
    ++sensorCanReportLine;
}
#endif
