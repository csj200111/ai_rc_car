#ifndef CAN_BENCH_PROTOCOL_H
#define CAN_BENCH_PROTOCOL_H

#include <stdint.h>
#include <string.h>

/* B2 diagnostic protocol only. These packets NEVER contain valid sensors. */
#define CB_HEARTBEAT_ID 0x321U
#define CB_ACK_ID 0x322U
#define CB_TIMEOUT_MS 500U
#define CB_PERIOD_MS 100U
enum { CB_OK = 0, CB_INIT_ERROR = 1, CB_WAITING = 2, CB_STALE = 3,
       CB_BAD_FRAME = 4, CB_BUS_OFF = 5, CB_PEER_BOOT = 6 };

typedef struct
{
    uint32_t sequence, updated, timeout;
    uint32_t accepted, invalid, duplicates, restarts, timeouts;
    unsigned int seen, streak, healthy, reason;
} CanBenchWatch;

static inline void CB_Init(CanBenchWatch *w, uint32_t timeout)
{
    memset(w, 0, sizeof(*w));
    w->timeout = timeout;
    w->reason = CB_WAITING;
}

static inline void CB_Fault(CanBenchWatch *w, unsigned int reason)
{
    w->healthy = 0;
    w->streak = 0;
    w->reason = reason;
}

static inline void CB_Poll(CanBenchWatch *w, uint32_t now)
{
    if (w->seen && (uint32_t)(now - w->updated) >= w->timeout)
    {
        if (w->reason != CB_STALE) ++w->timeouts;
        CB_Fault(w, CB_STALE);
    }
}

static inline void CB_Encode(uint8_t data[8], uint32_t sequence, unsigned int boot)
{
    data[0] = 0xB2U;
    data[1] = boot ? 3U : 1U; /* bit0 = TEST, bit1 = startup; NO sensor-valid bit. */
    data[2] = (uint8_t)sequence;
    data[3] = (uint8_t)(sequence >> 8);
    data[4] = (uint8_t)(sequence >> 16);
    data[5] = (uint8_t)(sequence >> 24);
    data[6] = 0x5AU;
    data[7] = 0xA5U;
}

static inline uint32_t CB_Sequence(const uint8_t data[8])
{
    return (uint32_t)data[2] | ((uint32_t)data[3] << 8) |
           ((uint32_t)data[4] << 16) | ((uint32_t)data[5] << 24);
}

static inline int CB_Valid(uint32_t id, uint32_t expectedId, unsigned int length,
                           unsigned int extended, unsigned int remote, const uint8_t data[8])
{
    return id == expectedId && length == 8U && !extended && !remote &&
           data[0] == 0xB2U && (data[1] == 1U || data[1] == 3U) &&
           data[6] == 0x5AU && data[7] == 0xA5U;
}

/* Returns 1 only for a newly accepted packet, suitable for application ACK.
 * Repeated sequence numbers never extend the lease, even after expiry. */
static inline int CB_Accept(CanBenchWatch *w, const uint8_t data[8], uint32_t now)
{
    uint32_t sequence = CB_Sequence(data);
    uint32_t delta = sequence - w->sequence;
    CB_Poll(w, now);
    if (w->seen && delta == 0U)
    {
        ++w->duplicates;
        return 0;
    }
    if (data[1] & 2U)
    {
        if (w->reason != CB_PEER_BOOT) ++w->restarts;
        w->seen = 1;
        w->sequence = sequence;
        w->updated = now;
        ++w->accepted;
        CB_Fault(w, CB_PEER_BOOT);
        return 1;
    }
    if (w->seen && delta >= 0x80000000UL)
    {
        ++w->restarts;
        CB_Fault(w, CB_WAITING);
    }
    w->sequence = sequence;
    w->updated = now;
    w->seen = 1;
    if (w->streak < 2U) ++w->streak;
    w->healthy = w->streak >= 2U;
    w->reason = w->healthy ? CB_OK : CB_WAITING;
    ++w->accepted;
    return 1;
}

static inline uint32_t CB_Pack(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static inline void CB_Unpack(uint32_t word, uint8_t *data)
{
    unsigned int i;
    for (i = 0; i < 4U; ++i) data[i] = (uint8_t)(word >> (8U * i));
}
#endif
