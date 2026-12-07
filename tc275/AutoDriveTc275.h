#ifndef AUTO_DRIVE_TC275_H
#define AUTO_DRIVE_TC275_H
#include "AvoidancePolicy.h"
#include "AiDriveTc275.h"

/* CPU0 only; no ISR writers. Policy updates NEVER refresh the PC command lease. */
static AvoidanceState autoDriveState;
static uint32 autoDriveGeneration;
volatile uint32 auto_drive_active, auto_drive_action, auto_drive_reason;

static AvoidanceInput AutoDrive_Input(void)
{
    AvoidanceInput in;
    unsigned int i;
    for(i=0;i<3U;++i) {
        in.value[i]=sensor_can_filtered[i];in.valid[i]=sensor_can_valid[i];
        in.state[i]=obstacle_state[i];in.reason[i]=obstacle_reason[i];
    }
    return in;
}
static unsigned int AutoDrive_MapReason(unsigned int reason)
{
    return reason==AP_OK ? WP_OK : reason==AP_SENSOR ? WP_SENSOR_NOT_READY : WP_OBSTACLE;
}
static unsigned int AutoDrive_Guard(void)
{
    AvoidanceInput in=AutoDrive_Input();
    return AutoDrive_MapReason(AP_Guard(&in,wiredProtocol.action));
}
static void AutoDrive_Service(void)
{
    AvoidanceInput in;
    AvoidanceDecision d;
    ai_mode=AI_DRIVE_MODE;
    auto_drive_active=wiredProtocol.auto_active;
#if AI_DRIVE_MODE == 1
    in=AutoDrive_Input();
    (void)AiDrive_Update(&in,drive_applied_action);
#endif
    if(!wiredProtocol.auto_active || !wiredProtocol.armed) {
        memset(&autoDriveState,0,sizeof(autoDriveState));
        autoDriveGeneration=0;auto_drive_active=0;auto_drive_action=DRIVE_STOP;
#if AI_DRIVE_MODE == 2
        AiDrive_Reset();
#endif
        return;
    }
    if(tc275_stm_hz<1000U) { WP_Stop(&wiredProtocol,WP_HARDWARE_ERROR);return; }
    if(autoDriveGeneration!=wiredProtocol.auto_generation) {
        memset(&autoDriveState,0,sizeof(autoDriveState));
        autoDriveGeneration=wiredProtocol.auto_generation;
#if AI_DRIVE_MODE == 2
        AiDrive_Reset();
#endif
    }
    in=AutoDrive_Input();
    #if AI_DRIVE_MODE == 2
    if(!AiDrive_Update(&in,drive_applied_action)) {
        WP_Stop(&wiredProtocol,WP_HARDWARE_ERROR);auto_drive_active=0;wiredReplyPending=TRUE;return;
    }
    /* Recheck the command lease after inference before any output can change. */
    if(WP_Poll(&wiredProtocol,IfxStm_getLower(&MODULE_STM0))) wiredReplyPending=TRUE;
    if(!wiredProtocol.auto_active || !wiredProtocol.armed) { auto_drive_active=0;return; }
    d=AI_Step(&autoDriveState,&in,ai_requested_action,IfxStm_getLower(&MODULE_STM0),
              (tc275_stm_hz/1000U)*AP_SETTLE_MS,(tc275_stm_hz/1000U)*AP_TURN_LIMIT_MS);
#else
    d=AP_Step(&autoDriveState,&in,IfxStm_getLower(&MODULE_STM0),
              (tc275_stm_hz/1000U)*AP_SETTLE_MS,(tc275_stm_hz/1000U)*AP_TURN_LIMIT_MS);
#endif
    auto_drive_action=d.action;auto_drive_reason=d.reason;
    if(d.reason!=AP_OK) {
        WP_Stop(&wiredProtocol,AutoDrive_MapReason(d.reason));
        auto_drive_active=0;wiredReplyPending=TRUE;return;
    }
    wiredProtocol.motor=WP_MOTOR_ALL;
    wiredProtocol.action=d.action;
    wiredProtocol.duty=d.action==DRIVE_STOP ? 0U : DRIVE_MAX_PERCENT;
    wiredProtocol.apply_calibration=1U;
}
#endif
