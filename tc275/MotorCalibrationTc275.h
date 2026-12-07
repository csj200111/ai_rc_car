#ifndef MOTOR_CALIBRATION_TC275_H
#define MOTOR_CALIBRATION_TC275_H

/* CPU0 snapshot; CAL FL 50 100\n fits the 16-byte hardware TX FIFO. */
static uint32 calibrationReportedRequest;
static unsigned int calibrationReportLine = DRIVE_WHEEL_COUNT;
static DriveCalibration calibrationSnapshot;

static void Calibration_Report(void)
{
    static const char * const names[] = {"FL", "FR", "RL", "RR"};
    char response[16];
    int length;
    unsigned int i;
    if (!wiredReady) return;
    if (calibrationReportLine == DRIVE_WHEEL_COUNT &&
        calibrationReportedRequest != wiredProtocol.calibration_status_count) {
        calibrationSnapshot = wiredProtocol.calibration;
        calibrationReportedRequest = wiredProtocol.calibration_status_count;
        calibrationReportLine = 0;
    }
    if (calibrationReportLine >= DRIVE_WHEEL_COUNT) return;
    i = calibrationReportLine;
    length = snprintf(response, sizeof(response), "CAL %s %u %u\n", names[i],
                      calibrationSnapshot.minimum[i], calibrationSnapshot.gain[i]);
    if (length <= 0 || length >= (int)sizeof(response) ||
        (unsigned int)length > 16U - IfxAsclin_getTxFifoFillLevel(&MODULE_ASCLIN0)) return;
    for (i = 0; i < (unsigned int)length; ++i)
        IfxAsclin_writeTxData(&MODULE_ASCLIN0, (uint32)response[i]);
    ++calibrationReportLine;
}
#endif
