#ifndef OBSTACLE_MONITOR_H
#define OBSTACLE_MONITOR_H
#include <stdint.h>
#include <string.h>

/* Diagnostic classifications only. FAR is never drive permission. */
enum { OM_UNKNOWN = 0, OM_NEAR = 1, OM_FAR = 2 };
enum { OM_OK = 0, OM_SENSOR = 1, OM_RANGE = 2, OM_CONFIRM = 3,
       OM_BAND = 4, OM_SEQUENCE = 5 };
#define OM_RELEASE_SAMPLES 3U
typedef struct {
    unsigned int minimum, maximum, nearAt, farAt, highIsNear;
} ObstacleConfig;
/* US in mm; IR in ADC counts. Bounds started from post-100uF observations.
 * Right IR lower bound: provisional 200 after a valid empty-view sample of 252
 * (2026-12-01). Left IR also uses provisional 200 per user request (2026-12-03).
 * Values below 200, including the observed 155, remain UNKNOWN.
 * IR upper bounds cover non-saturated 12-bit ADC values. High readings are
 * classified NEAR, not evidence of a sensor fault or calibrated distance.
 * Raw zero/full-scale and filtered out-of-range readings still fail closed.
 * The lower margin is not a measured sensor/disconnection limit.
 * These are not physical range/disconnection detection or certified distances. */
static const ObstacleConfig obstacleConfig[3] = {
    {20U, 4000U, 200U, 300U, 0U},
    {200U, 4094U, 750U, 700U, 1U},
    {200U, 4094U, 850U, 800U, 1U}
};
typedef struct {
    unsigned int state, reason, farCount, seen;
    uint16_t sequence;
} ObstacleState;

static void OM_Unknown(ObstacleState *s, unsigned int reason)
{
    memset(s, 0, sizeof(*s));
    s->reason = reason;
}
static void OM_Step(ObstacleState *s, const ObstacleConfig *c,
                    unsigned int valid, unsigned int raw, unsigned int filtered,
                    uint16_t sequence)
{
    uint16_t delta;
    unsigned int near, far;
    if (!valid) { OM_Unknown(s, OM_SENSOR); return; }
    /* An ADC rail is not evidence of free space, even when ADC conversion worked. */
    if (filtered < c->minimum || filtered > c->maximum ||
        (c->highIsNear && (raw == 0U || raw >= 4095U)))
    { OM_Unknown(s, OM_RANGE); return; }
    if (s->seen) {
        delta = (uint16_t)(sequence - s->sequence);
        if (delta == 0U) return; /* Main-loop iterations cannot confirm release. */
        if (delta >= 0x8000U) { OM_Unknown(s, OM_SEQUENCE); return; }
    }
    s->seen = 1;
    s->sequence = sequence;
    near = c->highIsNear ? filtered >= c->nearAt : filtered <= c->nearAt;
    far = c->highIsNear ? filtered <= c->farAt : filtered >= c->farAt;
    if (near) {
        s->state = OM_NEAR; s->reason = OM_OK; s->farCount = 0;
    } else if (far) {
        if (s->state == OM_FAR) { s->reason = OM_OK; return; }
        if (s->farCount < OM_RELEASE_SAMPLES) ++s->farCount;
        if (s->farCount >= OM_RELEASE_SAMPLES) { s->state = OM_FAR; s->reason = OM_OK; }
        else s->reason = OM_CONFIRM;
    } else {
        s->farCount = 0;
        /* Startup/recovery inside the hysteresis band is conservatively NEAR.
         * Preserve established states; only fresh FAR samples can clear NEAR. */
        if (s->state == OM_UNKNOWN) s->state = OM_NEAR;
        s->reason = OM_OK;
    }
}
#endif
