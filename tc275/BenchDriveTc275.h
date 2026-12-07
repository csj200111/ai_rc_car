#ifndef BENCH_DRIVE_TC275_H
#define BENCH_DRIVE_TC275_H

/* Lifted-wheel manual/B7 integration test only.
 * All reads/writes occur on CPU0 after sensor/obstacle service, before PWM apply. */
volatile uint32 bench_drive_ready;
volatile uint32 bench_drive_reason = WP_BENCH_LOCKED;
static unsigned int benchDriveReportedEnable = 99U, benchDriveReportedReady = 99U;
static unsigned int benchDriveReportedReason = 99U;
static uint32 benchDriveReportedRequest;

static unsigned int BenchDrive_Reason(void)
{
    unsigned int i;
    if (!wiredProtocol.bench_enabled) return WP_BENCH_LOCKED;
    if (!wiredReady || !pwmTestReady || motor_gpio_fault_latched || tc275_sync_timeout)
        return WP_HARDWARE_ERROR;
    if (!can_bench_ready || !can_bench_link_ok || can_bench_bus_off) return WP_CAN_ERROR;
    for (i = 0; i < SC_COUNT; ++i)
        if (!sensor_can_valid[i] || obstacle_state[i] == OM_UNKNOWN)
            return WP_SENSOR_NOT_READY;
    if (wiredProtocol.auto_mode && wiredProtocol.auto_active) return AutoDrive_Guard();
    for (i = 0; i < SC_COUNT; ++i)
        if (obstacle_state[i] == OM_NEAR) return WP_OBSTACLE;
    for (i = 0; i < SC_COUNT; ++i)
        if (obstacle_state[i] != OM_FAR || obstacle_reason[i] != OM_OK)
            return WP_SENSOR_NOT_READY;
    return WP_OK;
}

static void BenchDrive_Service(void)
{
    bench_drive_reason = BenchDrive_Reason();
    bench_drive_ready = bench_drive_reason == WP_OK;
    if (!bench_drive_ready && (wiredProtocol.armed || wiredProtocol.duty)) {
        WP_Stop(&wiredProtocol, bench_drive_reason);
        wiredReplyPending = TRUE;
    }
    /* Never ARM here: recovery only restores eligibility for a NEW serial ARM. */
}

static void BenchDrive_Report(void)
{
    char response[16];
    int length;
    unsigned int i;
    if (!wiredReady) return;
    if (benchDriveReportedEnable == wiredProtocol.bench_enabled &&
        benchDriveReportedReady == bench_drive_ready &&
        benchDriveReportedReason == bench_drive_reason &&
        benchDriveReportedRequest == wiredProtocol.status_count) return;
    length = snprintf(response, sizeof(response), "GATE B%u R%u E%u\n",
                      wiredProtocol.bench_enabled, (unsigned int)bench_drive_ready,
                      (unsigned int)bench_drive_reason);
    if (length <= 0 || length >= (int)sizeof(response) ||
        (unsigned int)length > 16U - IfxAsclin_getTxFifoFillLevel(&MODULE_ASCLIN0)) return;
    for (i = 0; i < (unsigned int)length; ++i)
        IfxAsclin_writeTxData(&MODULE_ASCLIN0, (uint32)response[i]);
    benchDriveReportedEnable = wiredProtocol.bench_enabled;
    benchDriveReportedReady = bench_drive_ready;
    benchDriveReportedReason = bench_drive_reason;
    benchDriveReportedRequest = wiredProtocol.status_count;
}
#endif
