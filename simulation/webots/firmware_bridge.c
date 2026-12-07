/* Host-only wrapper around actual project headers; never linked into firmware. */
#include <stdlib.h>
#include "SensorCanProtocol.h"
#include "AvoidancePolicy.h"
#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API
#endif
typedef struct {
    SensorCanTx tx[3];
    SensorCanRx rx[3];
    ObstacleState obstacle[3];
    AvoidanceInput input;
    unsigned profile;
} Bridge;
API void *SB_Create(void) { return calloc(1, sizeof(Bridge)); }
API void SB_Destroy(void *p) { free(p); }
API void SB_Reset(void *p) { memset(p, 0, sizeof(Bridge)); }
API void SB_Publish(void *p, unsigned ch, unsigned status, unsigned raw, uint32_t now)
{
    Bridge *b=p; uint8_t frame[8];
    if(ch>=3U) return;
    SC_Publish(&b->tx[ch],ch,status,raw,now);
    SC_Encode(&b->tx[ch],frame);
    SC_Receive(&b->rx[ch],ch,SC_BASE_ID+ch,8,frame,now);
}
/* Seven integers per channel: raw, filtered, valid, state, OM reason, SC reason, seq. */
API void SB_Read(void *p, uint32_t now, unsigned link, unsigned *out)
{
    Bridge *b=p; unsigned i, reason, raw, filtered, valid;
    for(i=0;i<3U;++i) {
        if(!link) memset(&b->rx[i],0,sizeof(b->rx[i]));
        reason=SC_Reason(&b->rx[i],now,SC_TIMEOUT_MS,link);
        valid=reason==SC_OK;
        raw=(valid || reason==SC_WARMING) ? b->rx[i].raw : 0U;
        filtered=valid ? b->rx[i].filtered : 0U;
        ObstacleConfig config=obstacleConfig[i];
        if(b->profile==2U && i>0U) config.maximum=4094U;
        OM_Step(&b->obstacle[i],&config,valid,raw,filtered,b->rx[i].sequence);
        b->input.value[i]=filtered; b->input.valid[i]=valid;
        b->input.state[i]=b->obstacle[i].state; b->input.reason[i]=b->obstacle[i].reason;
        out[7*i]=raw; out[7*i+1]=filtered; out[7*i+2]=valid;
        out[7*i+3]=b->obstacle[i].state; out[7*i+4]=b->obstacle[i].reason;
        out[7*i+5]=reason; out[7*i+6]=b->rx[i].sequence;
    }
}
API void SB_ReadProfile(void *p, uint32_t now, unsigned link, unsigned *out, unsigned profile)
{
    ((Bridge*)p)->profile=profile;
    SB_Read(p,now,link,out);
}
API unsigned SB_Guard(void *p, unsigned action) { return AP_Guard(&((Bridge*)p)->input,action); }
/* Simulation-only experiment, never compiled into either MCU firmware.
 * Keep AP_Guard validation and unconditional near-stop checks. Only the
 * forward decision threshold changes: 450 -> 300 mm with both IR FAR. */
API unsigned SB_GuardProfile(void *p, unsigned action, unsigned profile)
{
    AvoidanceInput *in=&((Bridge*)p)->input;
    unsigned reason=AP_Guard(in,action);
    if(profile==0U) return reason;
    if(profile==2U) {
        unsigned i;
        for(i=0;i<3U;++i) {
            if(!in->valid[i] || in->value[i]<obstacleConfig[i].minimum ||
               in->value[i]>(i ? 4094U : 4000U) || in->state[i]==OM_UNKNOWN)
                return AP_SENSOR;
        }
        /* Host-only: US20cm, IR ~15cm on the assumed preview response.
         * No directional veto or turn timer; invalid data remain faults. */
        if(in->value[0]<=200U || in->value[1]>=1008U || in->value[2]>=1121U) return AP_BLOCKED;
        return action<=DRIVE_RIGHT ? AP_OK : AP_BLOCKED;
    }
    if(profile!=1U) return AP_BLOCKED;
    if(reason==AP_BLOCKED && action==DRIVE_FORWARD &&
       AP_Guard(in,DRIVE_STOP)==AP_OK && in->value[0]>300U &&
       in->state[1]==OM_FAR && in->state[2]==OM_FAR) return AP_OK;
    return reason;
}
API unsigned SB_Select(void *p, unsigned previous) { return AP_Select(&((Bridge*)p)->input,previous).action; }
API unsigned SB_SettleMs(void) { return AP_SETTLE_MS; }
API unsigned SB_TurnLimitMs(void) { return AP_TURN_LIMIT_MS; }
