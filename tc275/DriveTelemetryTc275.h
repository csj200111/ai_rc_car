#ifndef DRIVE_TELEMETRY_TC275_H
#define DRIVE_TELEMETRY_TC275_H

/* CPU0-only applied-output snapshot. Five bounded lines; never blocks control. */
static uint32 driveReportedRequest;
static unsigned int driveReportLine = 5U;
static unsigned int driveReportAction = 99U, driveReportPercent;
static unsigned int driveReportDuty[DRIVE_WHEEL_COUNT];

static void Drive_Report(void)
{
    static const char * const wheel[] = {"FL", "FR", "RL", "RR"};
    static const char action[] = "SFLR";
    char response[16];
    unsigned int i, changed;
    int length;
    if (!wiredReady) return;
    if (driveReportLine == 5U) {
        changed = driveReportedRequest != wiredProtocol.drive_status_count ||
                  driveReportAction != drive_applied_action ||
                  driveReportPercent != pwm_test_applied_percent;
        for (i = 0; i < DRIVE_WHEEL_COUNT; ++i)
            if (driveReportDuty[i] != drive_applied_duty[i]) changed = 1U;
        if (!changed) return;
        driveReportedRequest = wiredProtocol.drive_status_count;
        driveReportAction = drive_applied_action;
        driveReportPercent = pwm_test_applied_percent;
        for (i = 0; i < DRIVE_WHEEL_COUNT; ++i) driveReportDuty[i] = drive_applied_duty[i];
        driveReportLine = 0;
    }
    if (driveReportLine == 0U)
        length = snprintf(response, sizeof(response), "DRV %c D%u\n",
                          driveReportAction <= DRIVE_RIGHT ? action[driveReportAction] : '?',
                          driveReportPercent);
    else
        length = snprintf(response, sizeof(response), "OUT %s D%u\n",
                          wheel[driveReportLine - 1U], driveReportDuty[driveReportLine - 1U]);
    if (length <= 0 || length >= (int)sizeof(response) ||
        (unsigned int)length > 16U - IfxAsclin_getTxFifoFillLevel(&MODULE_ASCLIN0)) return;
    for (i = 0; i < (unsigned int)length; ++i)
        IfxAsclin_writeTxData(&MODULE_ASCLIN0, (uint32)response[i]);
    ++driveReportLine;
}
#endif
