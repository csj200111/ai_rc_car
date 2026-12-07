#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef uint32_t uint32;
static uint32 tc275_stm_hz=1000U, clock_now, clock_increment;
static int MODULE_STM0;
static uint32 IfxStm_getLower(int *module) {
    uint32 result=clock_now;(void)module;clock_now+=clock_increment;return result;
}
#include "AiDriveTc275.h"
int main(void) {
    AvoidanceInput in={{2000,250,250},{1,1,1},{OM_FAR,OM_FAR,OM_FAR},{0,0,0}};
    AiDrive_Reset();clock_increment=6;
    assert(!AiDrive_Update(&in,0) && ai_inference_error && ai_requested_action==0);
    assert(ai_inference_ticks==6 && ai_inference_max_ticks==6);
    /* Exact deadline is accepted; longer than deadline must fail closed. */
    AiDrive_Reset();clock_increment=5;assert(AiDrive_Update(&in,0));
    AiDrive_Reset();clock_increment=0;clock_now=UINT32_MAX-100;
    assert(AiDrive_Update(&in,0));unsigned int count=ai_inference_count;
    clock_now=122;assert(AiDrive_Update(&in,0) && ai_inference_count==count);
    clock_now=123;assert(AiDrive_Update(&in,0) && ai_inference_count==count+1);
    tc275_stm_hz=0;assert(!AiDrive_Update(&in,0));
    puts("PASS AI timing: deadline, fail-closed error, unsigned tick wrap and cadence");
    return 0;
}
