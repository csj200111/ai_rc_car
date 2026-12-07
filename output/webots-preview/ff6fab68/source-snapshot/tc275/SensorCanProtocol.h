#ifndef SENSOR_CAN_PROTOCOL_H
#define SENSOR_CAN_PROTOCOL_H
#include <stdint.h>
#include <string.h>

#define SC_COUNT 3U
#define SC_BASE_ID 0x330U
#define SC_TX_MAX_AGE_MS 200U
#define SC_TIMEOUT_MS 500U
enum { SC_US = 0, SC_IL = 1, SC_IR = 2 };
enum { SC_OK = 0, SC_NOT_SEEN = 1, SC_STALE = 2, SC_SENSOR_ERROR = 3,
       SC_BAD_FRAME = 4, SC_WARMING = 5, SC_LINK_DOWN = 6 };
typedef struct
{
    uint16_t sequence, raw, filtered, history[3];
    uint32_t updated;
    unsigned int status, ready, count, next, pending;
} SensorCanTx;
typedef struct
{
    uint16_t sequence, raw, filtered;
    uint32_t updated, received, rejected, duplicates;
    unsigned int status, ready, seen, bad;
} SensorCanRx;

static inline int SC_ValueInRange(unsigned int channel, uint32_t value)
{
    return channel == SC_US ? (value >= 20U && value <= 4000U) : value <= 4095U;
}
static inline uint16_t SC_Median(uint16_t a, uint16_t b, uint16_t c)
{
    uint16_t t;
    if (a > b) { t = a; a = b; b = t; }
    if (b > c) { t = b; b = c; c = t; }
    if (a > b) b = a;
    return b;
}
/* Called once per completed acquisition attempt, not once per CAN send. */
static inline void SC_Publish(SensorCanTx *s, unsigned int channel, unsigned int status,
                              uint32_t raw, uint32_t measuredAt)
{
    if (s->count && (uint32_t)(measuredAt - s->updated) >= SC_TIMEOUT_MS)
    {
        s->count = 0;
        s->next = 0;
    }
    ++s->sequence;
    s->updated = measuredAt;
    s->pending = 1;
    s->status = status;
    s->raw = 0;
    s->filtered = 0;
    s->ready = 0;
    if (status != 1U || !SC_ValueInRange(channel, raw))
    {
        if (status == 1U) s->status = channel == SC_US ? 6U : 4U;
        s->count = 0;
        s->next = 0;
        return;
    }
    s->raw = (uint16_t)raw;
    s->history[s->next] = s->raw;
    s->next = (s->next + 1U) % 3U;
    if (s->count < 3U) ++s->count;
    if (s->count == 3U)
    {
        s->ready = 1;
        s->filtered = SC_Median(s->history[0], s->history[1], s->history[2]);
    }
}
static inline void SC_Encode(const SensorCanTx *s, uint8_t data[8])
{
    data[0] = 0xB3U;
    data[1] = (uint8_t)(s->status | (s->ready ? 0x80U : 0U));
    data[2] = (uint8_t)s->sequence;
    data[3] = (uint8_t)(s->sequence >> 8);
    data[4] = (uint8_t)s->raw;
    data[5] = (uint8_t)(s->raw >> 8);
    data[6] = (uint8_t)s->filtered;
    data[7] = (uint8_t)(s->filtered >> 8);
}
static inline uint16_t SC_U16(const uint8_t *data)
{
    return (uint16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8));
}
/* A duplicate or backwards sequence never refreshes the received measurement. */
static inline int SC_Receive(SensorCanRx *s, unsigned int channel, uint32_t id,
                             unsigned int length, const uint8_t data[8], uint32_t now)
{
    unsigned int status = data[1] & 0x7FU;
    unsigned int ready = (data[1] & 0x80U) != 0;
    uint16_t raw = SC_U16(data + 4), filtered = SC_U16(data + 6);
    uint16_t sequence = SC_U16(data + 2), delta = (uint16_t)(sequence - s->sequence);
    if (channel >= SC_COUNT || id != SC_BASE_ID + channel || length != 8U || data[0] != 0xB3U ||
        status > (channel == SC_US ? 6U : 8U) ||
        (status != 1U && (raw != 0U || filtered != 0U || ready)) ||
        (status == 1U && (!SC_ValueInRange(channel, raw) ||
                         (ready && !SC_ValueInRange(channel, filtered)))) ||
        (!ready && filtered != 0U))
    {
        ++s->rejected; s->bad = 1; return 0;
    }
    if (s->seen && delta == 0U) { ++s->duplicates; return 0; }
    if (s->seen && delta >= 0x8000U) { ++s->rejected; s->bad = 1; return 0; }
    s->sequence = sequence; s->raw = raw; s->filtered = filtered;
    s->status = status; s->ready = ready; s->seen = 1; s->bad = 0;
    s->updated = now; ++s->received;
    return 1;
}
static inline unsigned int SC_Reason(const SensorCanRx *s, uint32_t now, uint32_t timeout,
                                      unsigned int link)
{
    if (!link) return SC_LINK_DOWN;
    if (s->bad) return SC_BAD_FRAME;
    if (!s->seen) return SC_NOT_SEEN;
    if ((uint32_t)(now - s->updated) >= timeout) return SC_STALE;
    if (s->status != 1U) return SC_SENSOR_ERROR;
    if (!s->ready) return SC_WARMING;
    return SC_OK;
}
#endif
