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
        OM_Step(&b->obstacle[i],&obstacleConfig[i],valid,raw,filtered,b->rx[i].sequence);
        b->input.value[i]=filtered; b->input.valid[i]=valid;
        b->input.state[i]=b->obstacle[i].state; b->input.reason[i]=b->obstacle[i].reason;
        out[7*i]=raw; out[7*i+1]=filtered; out[7*i+2]=valid;
        out[7*i+3]=b->obstacle[i].state; out[7*i+4]=b->obstacle[i].reason;
        out[7*i+5]=reason; out[7*i+6]=b->rx[i].sequence;
    }
}
API unsigned SB_Guard(void *p, unsigned action) { return AP_Guard(&((Bridge*)p)->input,action); }
API unsigned SB_Select(void *p, unsigned previous) { return AP_Select(&((Bridge*)p)->input,previous).action; }
API unsigned SB_SettleMs(void) { return AP_SETTLE_MS; }
API unsigned SB_TurnLimitMs(void) { return AP_TURN_LIMIT_MS; }
