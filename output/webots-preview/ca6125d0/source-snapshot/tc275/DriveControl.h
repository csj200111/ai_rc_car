#ifndef DRIVE_CONTROL_H
#define DRIVE_CONTROL_H

/* Policy-independent mixing only; caller must enforce ARM/freshness/safety.
 * Wheel order: FL, FR, RL, RR. All directions remain electrically forward.
 * These are PWM percentages, not measured wheel speeds or turning angles. */
enum { DRIVE_STOP = 0, DRIVE_FORWARD = 1, DRIVE_LEFT = 2, DRIVE_RIGHT = 3 };
#define DRIVE_WHEEL_COUNT 4U
#define DRIVE_MAX_PERCENT 60U
/* Raw minimum calibration remains bounded by its 25..50% measurement range. */
#define DRIVE_CAL_MAX_PERCENT 50U

static int Drive_Mix(unsigned int action, unsigned int percent,
                     unsigned int mask, unsigned int output[DRIVE_WHEEL_COUNT])
{
    unsigned int i;
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i) output[i] = 0;
    if (action > DRIVE_RIGHT || percent > DRIVE_MAX_PERCENT || !mask || mask > 15U)
        return 0;
    if ((action == DRIVE_LEFT || action == DRIVE_RIGHT) && mask != 15U) return 0;
    if (action == DRIVE_STOP) return percent == 0U;
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i) {
        if (!(mask & (1U << i))) continue;
        output[i] = percent;
        if ((action == DRIVE_LEFT && (i == 0U || i == 2U)) ||
            (action == DRIVE_RIGHT && (i == 1U || i == 3U)))
            /* Turn using only the opposite side; zero bypasses minimum calibration. */
            output[i] = 0U;
    }
    return 1;
}
/* RAM calibration: minimum 0 means unset; gain reduces output, never boosts.
 * Applied only to DRIVE requests, not raw bench PWM measurements. */
typedef struct {
    unsigned int minimum[DRIVE_WHEEL_COUNT], gain[DRIVE_WHEEL_COUNT];
} DriveCalibration;

static void Drive_CalibrationInit(DriveCalibration *c)
{
    unsigned int i;
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i) { c->minimum[i] = 0U; c->gain[i] = 100U; }
}

static int Drive_CalibrationValid(unsigned int minimum, unsigned int gain)
{
    return (minimum == 0U || (minimum >= 25U && minimum <= DRIVE_CAL_MAX_PERCENT)) &&
           gain >= 50U && gain <= 100U;
}

static int Drive_MixCalibrated(unsigned int action, unsigned int percent,
                               unsigned int mask, const DriveCalibration *c,
                               unsigned int output[DRIVE_WHEEL_COUNT])
{
    unsigned int i, value;
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i) output[i] = 0U;
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i)
        if (!Drive_CalibrationValid(c->minimum[i], c->gain[i])) return 0;
    if (!Drive_Mix(action, percent, mask, output)) return 0;
    for (i = 0; i < DRIVE_WHEEL_COUNT; ++i) {
        if (!output[i]) continue; /* Minimum must never energize stopped/unselected wheels. */
        value = (output[i] * c->gain[i] + 50U) / 100U;
        if (value < c->minimum[i]) value = c->minimum[i];
        output[i] = value > DRIVE_MAX_PERCENT ? DRIVE_MAX_PERCENT : value;
    }
    return 1;
}
#endif
