#ifndef AI_DRIVE_TC275_H
#define AI_DRIVE_TC275_H
#include "AiPolicy.h"

/* 0=B7 only, 1=shadow (default), 2=AI through existing leased AUTO commands.
 * Start with shadow on the board. Changing this setting requires a target build.
 * No relaxed simulation guard or automatic motor arming is imported. */
#ifndef AI_DRIVE_MODE
#define AI_DRIVE_MODE 1
#endif
#if AI_DRIVE_MODE < 0 || AI_DRIVE_MODE > 2
#error Invalid AI_DRIVE_MODE
#endif
#define AI_MAX_INFERENCE_MS 5U
static AiWorkspace aiWorkspace;
static uint32 aiLastDecision;
static unsigned int aiDecisionSeen;
volatile uint32 ai_mode=AI_DRIVE_MODE, ai_requested_action, ai_guard_reason;
volatile uint32 ai_inference_count, ai_inference_ticks, ai_inference_max_ticks, ai_inference_error;
volatile uint32 ai_weight_bytes=AI_WEIGHT_BYTES, ai_workspace_bytes=sizeof(AiWorkspace);

static void AiDrive_Reset(void)
{
    aiDecisionSeen=0U;ai_requested_action=DRIVE_STOP; /* Keep the last fault visible while stopped. */
}

static int AiDrive_Update(const AvoidanceInput *in, unsigned int applied)
{
    uint32 start,elapsed,period;
    unsigned int action;
    if(tc275_stm_hz<1000U) { ai_inference_error=1U;return 0; }
    start=IfxStm_getLower(&MODULE_STM0);
    period=(tc275_stm_hz/1000U)*AI_ACTION_INTERVAL_MS;
    if(aiDecisionSeen && (uint32)(start-aiLastDecision)<period) return !ai_inference_error;
    AI_Observation(in,applied,aiWorkspace.observation);
    if(!AI_Predict(&aiWorkspace,&action)) { ai_inference_error=1U;ai_requested_action=DRIVE_STOP;return 0; }
    elapsed=IfxStm_getLower(&MODULE_STM0)-start;
    ai_inference_ticks=elapsed;
    if(elapsed>ai_inference_max_ticks) ai_inference_max_ticks=elapsed;
    ++ai_inference_count;
    aiLastDecision=start;aiDecisionSeen=1U;
    ai_requested_action=action;ai_guard_reason=AP_Guard(in,action);
    ai_inference_error=elapsed>(tc275_stm_hz/1000U)*AI_MAX_INFERENCE_MS;
    if(ai_inference_error) ai_requested_action=DRIVE_STOP;
    return !ai_inference_error;
}
#endif
