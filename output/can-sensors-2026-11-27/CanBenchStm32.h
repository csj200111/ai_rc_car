#ifndef CAN_BENCH_STM32_H
#define CAN_BENCH_STM32_H

#include "CanBenchProtocol.h"

/* Included once by main.c. HAL CAN is polling-only, no added interrupts. */
static CAN_HandleTypeDef canBenchBus;
static CanBenchWatch canBenchAck;
static uint32_t canBenchLastTx, canBenchNextSequence, canBenchPendingSequence;
static uint32_t canBenchPendingSince;
static uint8_t canBenchPendingData[8];
static unsigned int canBenchBootRemaining = 3U, canBenchPending;
volatile uint32_t stm_can_ready = 0;
volatile uint32_t stm_can_tx_enabled = 1; /* Set 0 in Live Expressions for link-loss test. */
volatile uint32_t stm_can_tx_queued = 0, stm_can_tx_busy = 0, stm_can_tx_error = 0;
volatile uint32_t stm_can_rx_bad = 0, stm_can_ack_count = 0;
volatile uint32_t stm_can_ack_sequence = 0, stm_can_ack_ok = 0;
volatile uint32_t stm_can_ack_reason = CB_WAITING;
volatile uint32_t stm_can_esr = 0, stm_can_bus_off = 0;

#include "SensorCanStm32.h"

static void CANBench_Init(void)
{
    CAN_FilterTypeDef filter = {0};
    GPIO_InitTypeDef gpio = {0};
    CB_Init(&canBenchAck, CB_TIMEOUT_MS);
    CB_Fault(&canBenchAck, CB_INIT_ERROR);
    stm_can_ack_reason = CB_INIT_ERROR;
    /* Existing sensor clock remains HSI 8 MHz. CAN PCLK1 must match timing. */
    if (HAL_RCC_GetPCLK1Freq() != 8000000U) return;
    __HAL_RCC_AFIO_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_CAN1_CLK_ENABLE();
    __HAL_AFIO_REMAP_CAN1_1(); /* Project HAL declaration: RX PA11, TX PA12. */
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_12, GPIO_PIN_SET);
    gpio.Pin = GPIO_PIN_12;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &gpio);
    gpio.Pin = GPIO_PIN_11;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOA, &gpio);
    canBenchBus.Instance = CAN1;
    /* 8 MHz / (2 * (1 + 13 + 2)) = 250 kbit/s, sample point 87.5%. */
    canBenchBus.Init.Prescaler = 2;
    canBenchBus.Init.Mode = CAN_MODE_NORMAL;
    canBenchBus.Init.SyncJumpWidth = CAN_SJW_1TQ;
    canBenchBus.Init.TimeSeg1 = CAN_BS1_13TQ;
    canBenchBus.Init.TimeSeg2 = CAN_BS2_2TQ;
    canBenchBus.Init.TimeTriggeredMode = DISABLE;
    canBenchBus.Init.AutoBusOff = DISABLE;
    canBenchBus.Init.AutoWakeUp = DISABLE;
    canBenchBus.Init.AutoRetransmission = DISABLE;
    canBenchBus.Init.ReceiveFifoLocked = ENABLE;
    canBenchBus.Init.TransmitFifoPriority = ENABLE;
    if (HAL_CAN_Init(&canBenchBus) != HAL_OK) return;
    /* 32-bit filter: standard ID in bits 31..21, IDE bit2, RTR bit1. */
    filter.FilterBank = 0;
    filter.FilterMode = CAN_FILTERMODE_IDMASK;
    filter.FilterScale = CAN_FILTERSCALE_32BIT;
    filter.FilterIdHigh = CB_ACK_ID << 5;
    filter.FilterIdLow = 0;
    filter.FilterMaskIdHigh = 0x7FFU << 5;
    filter.FilterMaskIdLow = CAN_ID_EXT | CAN_RTR_REMOTE;
    filter.FilterFIFOAssignment = CAN_RX_FIFO0;
    filter.FilterActivation = ENABLE;
    if (HAL_CAN_ConfigFilter(&canBenchBus, &filter) != HAL_OK) return;
    if (HAL_CAN_Start(&canBenchBus) != HAL_OK) return;
    stm_can_ready = 1;
    CB_Fault(&canBenchAck, CB_WAITING);
    stm_can_ack_reason = CB_WAITING;
    canBenchLastTx = HAL_GetTick() - CB_PERIOD_MS;
}

static void CANBench_Service(void)
{
    uint32_t now = HAL_GetTick(), mailbox;
    unsigned int budget = 3;
    CAN_RxHeaderTypeDef rx;
    CAN_TxHeaderTypeDef tx = {0};
    uint8_t data[8];
    if (!stm_can_ready) return;
    stm_can_esr = canBenchBus.Instance->ESR;
    if (__HAL_CAN_GET_FLAG(&canBenchBus, CAN_FLAG_BOF)) stm_can_bus_off = 1;
    if (stm_can_bus_off)
    {
        CB_Fault(&canBenchAck, CB_BUS_OFF);
        stm_can_ack_ok = 0;
        stm_can_ack_reason = CB_BUS_OFF;
        return; /* No automatic recovery; reset after inspecting wiring. */
    }
    CB_Poll(&canBenchAck, now);
    if (__HAL_CAN_GET_FLAG(&canBenchBus, CAN_FLAG_FOV0))
    {
        __HAL_CAN_CLEAR_FLAG(&canBenchBus, CAN_FLAG_FOV0);
        ++stm_can_rx_bad;
        CB_Fault(&canBenchAck, CB_BAD_FRAME);
    }
    while (budget-- && HAL_CAN_GetRxFifoFillLevel(&canBenchBus, CAN_RX_FIFO0))
    {
        if (HAL_CAN_GetRxMessage(&canBenchBus, CAN_RX_FIFO0, &rx, data) != HAL_OK)
        {
            ++stm_can_rx_bad;
            CB_Fault(&canBenchAck, CB_BAD_FRAME);
            break;
        }
        if (!CB_Valid(rx.StdId, CB_ACK_ID, rx.DLC, rx.IDE != CAN_ID_STD,
                      rx.RTR != CAN_RTR_DATA, data) || !canBenchPending ||
            CB_Sequence(data) != canBenchPendingSequence ||
            memcmp(data, canBenchPendingData, 8) != 0 ||
            (uint32_t)(now - canBenchPendingSince) >= CB_TIMEOUT_MS)
        {
            ++stm_can_rx_bad;
            continue; /* Late/duplicate ACK cannot extend freshness. */
        }
        canBenchPending = 0;
        if (CB_Accept(&canBenchAck, data, now))
        {
            ++stm_can_ack_count;
            stm_can_ack_sequence = CB_Sequence(data);
        }
    }
    if (stm_can_tx_enabled && (uint32_t)(now - canBenchLastTx) >= CB_PERIOD_MS)
    {
        canBenchLastTx = now;
        /* At most one outstanding hardware send. Never block on an absent peer. */
        if (HAL_CAN_GetTxMailboxesFreeLevel(&canBenchBus) != 3U)
        {
            ++stm_can_tx_busy;
            if ((uint32_t)(now - canBenchPendingSince) >= CB_TIMEOUT_MS)
            {
                if (HAL_CAN_AbortTxRequest(&canBenchBus, CAN_TX_MAILBOX0 | CAN_TX_MAILBOX1 | CAN_TX_MAILBOX2) != HAL_OK)
                    ++stm_can_tx_error;
                canBenchPending = 0;
            }
        }
        else
        {
            CB_Encode(data, canBenchNextSequence, canBenchBootRemaining != 0U);
            tx.StdId = CB_HEARTBEAT_ID;
            tx.IDE = CAN_ID_STD;
            tx.RTR = CAN_RTR_DATA;
            tx.DLC = 8;
            tx.TransmitGlobalTime = DISABLE;
            if (HAL_CAN_AddTxMessage(&canBenchBus, &tx, data, &mailbox) == HAL_OK)
            {
                canBenchPendingSequence = canBenchNextSequence++;
                canBenchPendingSince = now;
                memcpy(canBenchPendingData, data, 8);
                canBenchPending = 1;
                if (canBenchBootRemaining) --canBenchBootRemaining;
                ++stm_can_tx_queued;
            }
            else ++stm_can_tx_error;
        }
    }
    SensorCan_Send();
    stm_can_ack_ok = canBenchAck.healthy;
    stm_can_ack_reason = canBenchAck.reason;
}

static void CANBench_Wait(uint32_t duration)
{
    uint32_t start = HAL_GetTick();
    while ((uint32_t)(HAL_GetTick() - start) < duration)
    {
        CANBench_Service();
        HAL_Delay(1U);
    }
}
#endif
