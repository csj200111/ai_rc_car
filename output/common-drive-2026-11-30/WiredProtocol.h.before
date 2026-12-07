#ifndef WIRED_PROTOCOL_H
#define WIRED_PROTOCOL_H

/* Hardware-independent, CPU0-owned protocol. Time is unsigned STM ticks.
 * STOP/invalid input/timeout disarm; only a new ARM permits PWM again. */
#include <stdint.h>
#include <string.h>

enum { WP_OK = 0, WP_TIMEOUT = 1, WP_BAD_COMMAND = 2,
       WP_UART_ERROR = 3, WP_NOT_ARMED = 4, WP_HARDWARE_ERROR = 5,
       WP_CAN_ERROR = 6, WP_SENSOR_NOT_READY = 7,
       WP_BENCH_LOCKED = 8, WP_OBSTACLE = 9 };
enum { WP_MOTOR_A = 0, WP_MOTOR_B = 1, WP_MOTOR_AB = 2,
       WP_MOTOR_RL = 3, WP_MOTOR_RR = 4, WP_MOTOR_RB = 5,
       WP_MOTOR_ALL = 6, WP_MOTOR_COUNT = 7 };
typedef struct
{
    uint32_t timeout_ticks, partial_ticks, last_command, partial_start;
    uint32_t valid_count, invalid_count, timeout_count, status_count, sensor_status_count, obstacle_status_count;
    unsigned int duty, armed, reason, length, discard, bench_enabled;
    unsigned int motor; /* A/B/AB = D1; RL/RR/RB = D2 (RB = both rear); ALL = four motors. */
    char line[16];
} WiredProtocol;

static void WP_Stop(WiredProtocol *p, unsigned int reason)
{
    p->duty = 0;
    p->armed = 0;
    p->reason = reason;
}

static void WP_Init(WiredProtocol *p, uint32_t timeout, uint32_t partial)
{
    memset(p, 0, sizeof(*p));
    p->timeout_ticks = timeout;
    p->partial_ticks = partial;
}

static void WP_Fault(WiredProtocol *p, unsigned int reason)
{
    WP_Stop(p, reason);
    p->length = 0;
    p->discard = 1; /* Never interpret a corrupt packet suffix as a command. */
    ++p->invalid_count;
}

static int WP_Poll(WiredProtocol *p, uint32_t now)
{
    int changed = 0;
    if (p->armed && (uint32_t)(now - p->last_command) >= p->timeout_ticks)
    {
        WP_Stop(p, WP_TIMEOUT);
        ++p->timeout_count;
        changed = 1;
    }
    if (p->length && (uint32_t)(now - p->partial_start) >= p->partial_ticks)
    {
        WP_Fault(p, WP_BAD_COMMAND);
        changed = 1;
    }
    return changed;
}

static int WP_Byte(WiredProtocol *p, unsigned char byte, uint32_t now)
{
    int changed = WP_Poll(p, now);
    unsigned int duty;
    if (p->discard)
    {
        if (byte == '\n' || byte == '\r') p->discard = 0;
        return changed;
    }
    if (byte == '\n' || byte == '\r')
    {
        if (p->length == 0) return changed; /* CRLF and empty lines. */
        p->line[p->length] = '\0';
        p->length = 0;
        if (!strcmp(p->line, "STOP") || !strcmp(p->line, "PWM 0"))
        {
            WP_Stop(p, WP_OK);
            ++p->valid_count;
        }
        else if (!strcmp(p->line, "MOTOR A") || !strcmp(p->line, "MOTOR B") ||
                 !strcmp(p->line, "MOTOR AB") || !strcmp(p->line, "MOTOR RL") ||
                 !strcmp(p->line, "MOTOR RR") || !strcmp(p->line, "MOTOR RB") ||
                 !strcmp(p->line, "MOTOR ALL"))
        {
            /* Selection always stops/disarms, even if the motor is unchanged. */
            WP_Stop(p, WP_OK);
            if (!strcmp(p->line, "MOTOR ALL")) p->motor = WP_MOTOR_ALL;
            else if (!strcmp(p->line, "MOTOR RB")) p->motor = WP_MOTOR_RB;
            else if (!strcmp(p->line, "MOTOR RL")) p->motor = WP_MOTOR_RL;
            else if (!strcmp(p->line, "MOTOR RR")) p->motor = WP_MOTOR_RR;
            else if (!strcmp(p->line, "MOTOR AB")) p->motor = WP_MOTOR_AB;
            else p->motor = p->line[6] == 'A' ? WP_MOTOR_A : WP_MOTOR_B;
            ++p->valid_count;
        }
        else if (!strcmp(p->line, "BENCH ON") || !strcmp(p->line, "BENCH OFF"))
        {
            WP_Stop(p, WP_OK); /* Mode changes always stop; never ARM/renew lease. */
            p->bench_enabled = !strcmp(p->line, "BENCH ON");
            ++p->status_count;
        }
        else if (!strcmp(p->line, "ARM"))
        {
            WP_Stop(p, WP_OK); /* ARM itself never produces PWM. */
            p->armed = 1;
            p->last_command = now;
            ++p->valid_count;
        }
        else if (!strcmp(p->line, "STATUS"))
        {
            /* Does not refresh the control lease. Also requests CAN diagnostics. */
            ++p->status_count;
        }
        else if (!strcmp(p->line, "OBSTACLE"))
        {
            ++p->obstacle_status_count; /* Query only: no ARM or lease renewal. */
        }
        else if (!strcmp(p->line, "SENSORS"))
        {
            ++p->sensor_status_count; /* Query only: never refreshes ARM/command lease. */
        }
        else if (!strcmp(p->line, "PWM 25") || !strcmp(p->line, "PWM 50"))
        {
            duty = p->line[4] == '2' ? 25U : 50U;
            if (!p->armed)
            {
                WP_Stop(p, WP_NOT_ARMED);
                ++p->invalid_count;
            }
            else
            {
                p->duty = duty;
                p->last_command = now;
                p->reason = WP_OK;
                ++p->valid_count;
            }
        }
        else
        {
            WP_Stop(p, WP_BAD_COMMAND);
            ++p->invalid_count;
        }
        return 1;
    }
    if (byte < 32 || byte > 126 || p->length >= sizeof(p->line) - 1U)
    {
        WP_Fault(p, WP_BAD_COMMAND);
        return 1;
    }
    if (p->length == 0) p->partial_start = now;
    p->line[p->length++] = (char)byte;
    return changed;
}
#endif
