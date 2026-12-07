#ifndef AI_POLICY_H
#define AI_POLICY_H
#include <math.h>
#include "AvoidancePolicy.h"
#include "AiPolicyWeights.h"

/* CPU0-owned workspace; no allocation and no interrupt-side inference. */
typedef struct {
    float observation[19], hidden1[32], hidden2[32], logits[4];
} AiWorkspace;

static void AI_Observation(const AvoidanceInput *in, unsigned int applied, float out[19])
{
    unsigned int i, j;
    for(i=0;i<3U;++i) {
        float value=(float)in->value[i]/(i==0U?4000.0f:4095.0f);
        out[i]=value>1.0f?1.0f:value;
        out[3U+i]=in->valid[i]?1.0f:0.0f;
        for(j=0;j<3U;++j) out[6U+3U*i+j]=in->state[i]==j?1.0f:0.0f;
    }
    for(i=0;i<4U;++i) out[15U+i]=applied==i?1.0f:0.0f;
}

static void AI_Dense(const float *input, unsigned int inputs, float *output,
                     unsigned int outputs, const float *weights, const float *bias, unsigned int activate)
{
    unsigned int i,j;
    for(i=0;i<outputs;++i) {
        float value=bias[i];
        for(j=0;j<inputs;++j) value+=input[j]*weights[i*inputs+j];
        output[i]=activate?tanhf(value):value;
    }
}

static int AI_Predict(AiWorkspace *w, unsigned int *action)
{
    unsigned int i, best=0U;
    *action=DRIVE_STOP;
    for(i=0;i<19U;++i) if(!(w->observation[i]>=0.0f && w->observation[i]<=1.0f)) return 0;
    AI_Dense(w->observation,19U,w->hidden1,32U,ai_w1,ai_b1,1U);
    AI_Dense(w->hidden1,32U,w->hidden2,32U,ai_w2,ai_b2,1U);
    AI_Dense(w->hidden2,32U,w->logits,4U,ai_w3,ai_b3,0U);
    for(i=0;i<4U;++i) {
        if(!(w->logits[i]>=-1.0e30f && w->logits[i]<=1.0e30f)) return 0;
        if(w->logits[i]>w->logits[best]) best=i;
    }
    *action=best; /* argmax of raw logits equals deterministic categorical mode. */
    return 1;
}

/* The real vehicle retains AP_Guard, settling and the existing turn deadline.
 * Requested action is held between model decisions; guards run every loop. */
static AvoidanceDecision AI_Step(AvoidanceState *s, const AvoidanceInput *in,
                                 unsigned int requested, uint32_t now, uint32_t settle, uint32_t turnLimit)
{
    AvoidanceDecision d={DRIVE_STOP,AP_OK};
    d.reason=AP_Guard(in,requested);
    /* A blocked model direction need not end a healthy AUTO session.
     * Use the existing guarded rule policy only for valid motion requests.
     * Global proximity/sensor blocks, AI STOP and invalid actions stay intact. */
    if(d.reason==AP_BLOCKED && requested>=DRIVE_FORWARD && requested<=DRIVE_RIGHT &&
       AP_Guard(in,DRIVE_STOP)==AP_OK) {
        d=AP_Select(in,s->target);
        if(d.reason!=AP_OK) { d.action=DRIVE_STOP;return d; }
        requested=d.action;
    }
    if(d.reason!=AP_OK) return d;
    if(!settle || !turnLimit) { d.reason=AP_BLOCKED;return d; }
    d.action=requested;
    if(requested==DRIVE_LEFT || requested==DRIVE_RIGHT) {
        if(!s->turning) { s->turning=1U;s->turn_at=now; }
    }
    if(s->turning && (uint32_t)(now-s->turn_at)>=turnLimit) {
        d.action=DRIVE_STOP;d.reason=AP_TURN_LIMIT;return d;
    }
    if(requested!=s->target) { s->target=requested;s->changed_at=now;s->waiting=1U; }
    if(s->waiting && (uint32_t)(now-s->changed_at)<settle) d.action=DRIVE_STOP;
    else { s->waiting=0U;if(d.action==DRIVE_FORWARD) s->turning=0U; }
    return d;
}
#endif
