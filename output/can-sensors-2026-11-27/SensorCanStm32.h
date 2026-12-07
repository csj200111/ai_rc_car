#ifndef SENSOR_CAN_STM32_H
#define SENSOR_CAN_STM32_H
#include "SensorCanProtocol.h"

/* Included after the CAN handle; all calls and writes are main-loop owned. */
static SensorCanTx sensorCanTx[SC_COUNT];
static unsigned int sensorCanNext;
volatile uint32_t stm_sensor_measure_enabled = 1; /* 0 pauses acquisition, NOT CAN heartbeat. */
volatile uint32_t stm_sensor_tx_count[SC_COUNT];
volatile uint32_t stm_sensor_tx_dropped[SC_COUNT];
volatile uint32_t stm_sensor_filtered[SC_COUNT];
volatile uint32_t stm_sensor_filter_ready[SC_COUNT];

static void SensorCan_Publish(unsigned int channel, unsigned int status, uint32_t value, uint32_t measuredAt)
{
    SC_Publish(&sensorCanTx[channel], channel, status, value, measuredAt);
    stm_sensor_filtered[channel] = sensorCanTx[channel].filtered;
    stm_sensor_filter_ready[channel] = sensorCanTx[channel].ready;
}

static void SensorCan_Send(void)
{
    unsigned int n, channel;
    uint32_t mailbox, now = HAL_GetTick();
    CAN_TxHeaderTypeDef tx = {0};
    uint8_t data[8];
    if (!stm_can_ready || !stm_can_tx_enabled || stm_can_bus_off ||
        HAL_CAN_GetTxMailboxesFreeLevel(&canBenchBus) != 3U) return;
    /* Heartbeat is serviced first. At most ONE sensor frame per service call. */
    for (n = 0; n < SC_COUNT; ++n)
    {
        channel = sensorCanNext;
        sensorCanNext = (sensorCanNext + 1U) % SC_COUNT;
        if (!sensorCanTx[channel].pending) continue;
        sensorCanTx[channel].pending = 0;
        if ((uint32_t)(now - sensorCanTx[channel].updated) >= SC_TX_MAX_AGE_MS)
        {
            ++stm_sensor_tx_dropped[channel];
            continue;
        }
        SC_Encode(&sensorCanTx[channel], data);
        tx.StdId = SC_BASE_ID + channel;
        tx.IDE = CAN_ID_STD; tx.RTR = CAN_RTR_DATA; tx.DLC = 8;
        if (HAL_CAN_AddTxMessage(&canBenchBus, &tx, data, &mailbox) == HAL_OK)
            ++stm_sensor_tx_count[channel];
        else ++stm_sensor_tx_dropped[channel];
        return;
    }
}
#endif
