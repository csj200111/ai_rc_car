#ifndef AVOIDANCE_POLICY_H
#define AVOIDANCE_POLICY_H
#include "DriveControl.h"
#include "ObstacleMonitor.h"

/* Shared AUTO guard and rule fallback; distances are sensor readings,
 * not a guarantee of physical clearance. Manual bench guards remain separate. */
#define AP_STOP_AT_MM 100U
#define AP_TURN_AT_MM 450U
#define AP_FORWARD_AT_MM 550U
#define AP_SETTLE_MS 150U
#define AP_TURN_LIMIT_MS 5000U
enum { AP_OK=0, AP_SENSOR=1, AP_BLOCKED=2, AP_TURN_LIMIT=3 };
typedef struct {
    unsigned int value[3], valid[3], state[3], reason[3];
} AvoidanceInput;
typedef struct { unsigned int action, reason; } AvoidanceDecision;
typedef struct {
    unsigned int target, waiting, turning;
    uint32_t changed_at, turn_at;
} AvoidanceState;

static unsigned int AP_Guard(const AvoidanceInput *in, unsigned int action)
{
    unsigned int i;
    for(i=0;i<3U;++i) {
        if(!in->valid[i] || in->value[i]<obstacleConfig[i].minimum ||
           in->value[i]>obstacleConfig[i].maximum ||
           (in->state[i]!=OM_NEAR && in->state[i]!=OM_FAR) ||
           (in->reason[i]!=OM_OK && !(in->state[i]==OM_NEAR && in->reason[i]==OM_CONFIRM)))
            return AP_SENSOR;
    }
    /* Keep the original NEAR/FAR encoding for the learned model. AUTO uses
     * its own 10 cm hard stop; two near sides permit straight corridor travel
     * only while the front remains beyond the 45 cm forward threshold. */
    if(in->value[0]<=AP_STOP_AT_MM ||
       (in->state[1]==OM_NEAR && in->state[2]==OM_NEAR &&
        in->value[0]<=AP_TURN_AT_MM)) return AP_BLOCKED;
    if(action>DRIVE_RIGHT) return AP_BLOCKED;
    if(action==DRIVE_FORWARD && (in->value[0]<=AP_TURN_AT_MM ||
       in->state[1]!=in->state[2])) return AP_BLOCKED;
    if(action==DRIVE_LEFT && in->state[1]!=OM_FAR) return AP_BLOCKED;
    if(action==DRIVE_RIGHT && in->state[2]!=OM_FAR) return AP_BLOCKED;
    return AP_OK;
}

static AvoidanceDecision AP_Select(const AvoidanceInput *in, unsigned int previous)
{
    AvoidanceDecision d={DRIVE_STOP,AP_OK};
    unsigned int left, right;
    d.reason=AP_Guard(in,DRIVE_STOP);
    if(d.reason!=AP_OK) return d;
    if(in->state[1]==OM_NEAR && in->state[2]==OM_NEAR) d.action=DRIVE_FORWARD;
    else if(in->state[1]==OM_NEAR) d.action=DRIVE_RIGHT;
    else if(in->state[2]==OM_NEAR) d.action=DRIVE_LEFT;
    else if(in->value[0]<=AP_TURN_AT_MM ||
            ((previous==DRIVE_LEFT || previous==DRIVE_RIGHT) && in->value[0]<AP_FORWARD_AT_MM)) {
        if(previous==DRIVE_LEFT || previous==DRIVE_RIGHT) d.action=previous;
        else {
            /* Compare normalized ADC position in each calibrated FAR band.
             * This is only a tie-break heuristic, not an IR distance estimate. */
            left=(in->value[1]-obstacleConfig[1].minimum)*
                 (obstacleConfig[2].farAt-obstacleConfig[2].minimum);
            right=(in->value[2]-obstacleConfig[2].minimum)*
                  (obstacleConfig[1].farAt-obstacleConfig[1].minimum);
            d.action=left<=right ? DRIVE_LEFT : DRIVE_RIGHT;
        }
    } else d.action=DRIVE_FORWARD;
    d.reason=AP_Guard(in,d.action);
    if(d.reason!=AP_OK) d.action=DRIVE_STOP;
    return d;
}

static AvoidanceDecision AP_Step(AvoidanceState *s, const AvoidanceInput *in,
                                uint32_t now, uint32_t settle, uint32_t turnLimit)
{
    AvoidanceDecision d=AP_Select(in,s->target);
    if(d.reason!=AP_OK) return d;
    if(!settle || !turnLimit) { d.action=DRIVE_STOP;d.reason=AP_BLOCKED;return d; }
    if(d.action==DRIVE_LEFT || d.action==DRIVE_RIGHT) {
        if(!s->turning) { s->turning=1;s->turn_at=now; }
    }
    /* Switching left/right or waiting for a new direction cannot reset the budget. */
    if(s->turning && (uint32_t)(now-s->turn_at)>=turnLimit) {
        d.action=DRIVE_STOP;d.reason=AP_TURN_LIMIT;return d;
    }
    if(d.action!=s->target) { s->target=d.action;s->changed_at=now;s->waiting=1; }
    if(s->waiting && (uint32_t)(now-s->changed_at)<settle) d.action=DRIVE_STOP;
    else {
        s->waiting=0;
        if(d.action==DRIVE_FORWARD) s->turning=0;
    }
    return d;
}
#endif
