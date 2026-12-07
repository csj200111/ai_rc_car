#ifndef OBSTACLE_TC275_H
#define OBSTACLE_TC275_H
#include "ObstacleMonitor.h"

/* CPU0 main-loop ownership; no new ISR, pin, timer or motor write. */
static ObstacleState obstacleState[SC_COUNT];
volatile uint32 obstacle_state[SC_COUNT], obstacle_reason[SC_COUNT];
static uint32 obstacleReportRequest;
static unsigned int obstacleReportLine = SC_COUNT;
static unsigned int obstacleSnapshotState[SC_COUNT], obstacleSnapshotReason[SC_COUNT];

static void Obstacle_Service(void)
{
    unsigned int i;
    for (i = 0; i < SC_COUNT; ++i) {
        OM_Step(&obstacleState[i], &obstacleConfig[i], sensor_can_valid[i],
                sensor_can_raw[i], sensor_can_filtered[i], (uint16_t)sensor_can_sequence[i]);
        obstacle_state[i] = obstacleState[i].state;
        obstacle_reason[i] = obstacleState[i].reason;
    }
}

static void Obstacle_Report(void)
{
    static const char * const names[SC_COUNT] = {"US", "IL", "IR"};
    static const char states[] = "UNF";
    char response[16];
    unsigned int i, channel;
    int length;
    if (!wiredReady) return;
    if (obstacleReportRequest != wiredProtocol.obstacle_status_count) {
        obstacleReportRequest = wiredProtocol.obstacle_status_count;
        for (i = 0; i < SC_COUNT; ++i) {
            obstacleSnapshotState[i] = obstacle_state[i];
            obstacleSnapshotReason[i] = obstacle_reason[i];
        }
        obstacleReportLine = 0;
    }
    if (obstacleReportLine >= SC_COUNT) return;
    channel = obstacleReportLine;
    length = snprintf(response, sizeof(response), "OBS %s %c E%u\n", names[channel],
                      states[obstacleSnapshotState[channel]], obstacleSnapshotReason[channel]);
    if (length <= 0 || length >= (int)sizeof(response) ||
        (unsigned int)length > 16U - IfxAsclin_getTxFifoFillLevel(&MODULE_ASCLIN0)) return;
    for (i = 0; i < (unsigned int)length; ++i)
        IfxAsclin_writeTxData(&MODULE_ASCLIN0, (uint32)response[i]);
    ++obstacleReportLine;
}
#endif
