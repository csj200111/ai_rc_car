#include <assert.h>
#include <stdio.h>
#include "CanBenchProtocol.h"

int main(void)
{
    CanBenchWatch w;
    uint8_t data[8], copy[8];
    CB_Init(&w, 500);
    assert(!w.healthy && w.reason == CB_WAITING);
    CB_Encode(data, 0x12345678UL, 0);
    assert(CB_Sequence(data) == 0x12345678UL);
    assert(data[2] == 0x78 && data[5] == 0x12);
    CB_Unpack(CB_Pack(data), copy);
    CB_Unpack(CB_Pack(data + 4), copy + 4);
    assert(!memcmp(data, copy, 8));
    assert(CB_Valid(CB_HEARTBEAT_ID, CB_HEARTBEAT_ID, 8, 0, 0, data));
    assert(!CB_Valid(CB_ACK_ID, CB_HEARTBEAT_ID, 8, 0, 0, data));
    assert(!CB_Valid(CB_HEARTBEAT_ID, CB_HEARTBEAT_ID, 7, 0, 0, data));
    assert(!CB_Valid(CB_HEARTBEAT_ID, CB_HEARTBEAT_ID, 8, 1, 0, data));
    assert(!CB_Valid(CB_HEARTBEAT_ID, CB_HEARTBEAT_ID, 8, 0, 1, data));
    for (unsigned i = 0; i < 256; ++i)
    {
        data[1] = (uint8_t)i;
        assert(!!CB_Valid(CB_HEARTBEAT_ID, CB_HEARTBEAT_ID, 8, 0, 0, data) == (i == 1 || i == 3));
    }
    CB_Encode(data, 0, 1);
    assert(CB_Accept(&w, data, 0) && !w.healthy && w.reason == CB_PEER_BOOT);
    assert(!CB_Accept(&w, data, 499) && w.updated == 0);
    CB_Poll(&w, 500); assert(w.reason == CB_STALE);
    CB_Encode(data, 1, 0); assert(CB_Accept(&w, data, 501) && !w.healthy);
    CB_Encode(data, 2, 0); assert(CB_Accept(&w, data, 601) && w.healthy);
    CB_Poll(&w, 1100); assert(w.healthy);
    assert(!CB_Accept(&w, data, 1101)); assert(!w.healthy && w.reason == CB_STALE);
    CB_Encode(data, 3, 0); assert(CB_Accept(&w, data, 1102) && !w.healthy);
    CB_Encode(data, 4, 0); assert(CB_Accept(&w, data, 1202) && w.healthy);
    /* Reset to zero disarms the link, including a reset with the BOOT packet missed. */
    CB_Encode(data, 0, 0); assert(CB_Accept(&w, data, 1203) && !w.healthy);
    CB_Encode(data, 1, 0); assert(CB_Accept(&w, data, 1303) && w.healthy);
    CB_Encode(data, 0, 1); assert(CB_Accept(&w, data, 1304) && !w.healthy);
    CB_Encode(data, 1, 0); assert(CB_Accept(&w, data, 1404) && !w.healthy);
    CB_Encode(data, 2, 0); assert(CB_Accept(&w, data, 1504) && w.healthy);
    CB_Fault(&w, CB_BAD_FRAME); assert(!w.healthy);
    CB_Encode(data, 3, 0); assert(CB_Accept(&w, data, 1604) && !w.healthy);
    CB_Encode(data, 4, 0); assert(CB_Accept(&w, data, 1704) && w.healthy);
    /* Independent sequence and local timer rollover. */
    CB_Init(&w, 500);
    CB_Encode(data, 0xFFFFFFFFUL, 0); CB_Accept(&w, data, 0xFFFFFF00UL);
    CB_Encode(data, 0, 0); CB_Accept(&w, data, 0xFFFFFF64UL); assert(w.healthy);
    CB_Poll(&w, 343); assert(w.healthy);
    CB_Poll(&w, 344); assert(!w.healthy);
    puts("PASS CAN codec, format rejection, test-only flags, boot/reset, duplicate lease, timeout/recovery, sequence/time rollover");
    return 0;
}
