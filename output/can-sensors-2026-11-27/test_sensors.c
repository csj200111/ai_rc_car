#include <assert.h>
#include <stdio.h>
#include "SensorCanProtocol.h"

static void transfer(SensorCanTx *t, SensorCanRx *r, unsigned c, uint32_t now)
{
    uint8_t d[8]; SC_Encode(t,d); assert(SC_Receive(r,c,SC_BASE_ID+c,8,d,now));
}
int main(void)
{
    SensorCanTx t[3] = {{0}};
    SensorCanRx r[3] = {{0}};
    uint8_t d[8];
    const uint16_t values[3][3]={{300,3900,310},{700,4095,710},{900,0,890}};
    for (unsigned c=0;c<3;++c) {
        assert(SC_Reason(&r[c],0,500,1)==SC_NOT_SEEN);
        for (unsigned n=0;n<3;++n) {
            SC_Publish(&t[c],c,1,values[c][n],n*100);
            transfer(&t[c],&r[c],c,n*100+1);
            assert(r[c].sequence==n+1 && r[c].raw==values[c][n]);
            assert(SC_Reason(&r[c],n*100+1,500,1)==(n<2?SC_WARMING:SC_OK));
        }
    }
    assert(r[0].filtered==310 && r[1].filtered==710 && r[2].filtered==890);
    assert(SC_Reason(&r[0],700,500,1)==SC_OK);
    assert(SC_Reason(&r[0],701,500,1)==SC_STALE);
    assert(SC_Reason(&r[1],202,500,0)==SC_LINK_DOWN);
    SC_Encode(&t[0],d);
    assert(!SC_Receive(&r[0],0,SC_BASE_ID,8,d,701));
    assert(r[0].updated==201 && SC_Reason(&r[0],701,500,1)==SC_STALE);
    /* Resuming after a long acquisition gap restarts the filter. */
    SC_Publish(&t[0],0,1,350,800); transfer(&t[0],&r[0],0,801);
    assert(!r[0].ready && r[0].filtered==0);
    SC_Publish(&t[0],0,1,360,900); transfer(&t[0],&r[0],0,901);
    SC_Publish(&t[0],0,1,370,1000); transfer(&t[0],&r[0],0,1001);
    assert(r[0].filtered==360);
    /* Measurement errors are fresh packets but never usable distances. */
    SC_Publish(&t[0],0,3,9999,1100); transfer(&t[0],&r[0],0,1101);
    assert(!r[0].raw && !r[0].filtered && SC_Reason(&r[0],1101,500,1)==SC_SENSOR_ERROR);
    SC_Publish(&t[0],0,1,10,1200); transfer(&t[0],&r[0],0,1201);
    assert(r[0].status==6 && !r[0].ready);
    SC_Publish(&t[1],1,1,4096,1200); transfer(&t[1],&r[1],1,1201);
    assert(r[1].status==4 && !r[1].raw);
    /* Wire corruption/mismatched ID/unsupported status is fail closed. */
    SC_Encode(&t[2],d);
    assert(!SC_Receive(&r[2],2,SC_BASE_ID,8,d,300));
    assert(SC_Reason(&r[2],300,500,1)==SC_BAD_FRAME);
    d[0]=0xB2; assert(!SC_Receive(&r[2],2,SC_BASE_ID+2,8,d,300));
    SC_Encode(&t[2],d); d[1]=9; assert(!SC_Receive(&r[2],2,SC_BASE_ID+2,8,d,300));
    SC_Encode(&t[2],d); assert(!SC_Receive(&r[2],2,SC_BASE_ID+2,7,d,300));
    d[1]=2; assert(!SC_Receive(&r[2],2,SC_BASE_ID+2,8,d,300));
    SC_Encode(&t[2],d); d[2]=1; assert(!SC_Receive(&r[2],2,SC_BASE_ID+2,8,d,300));
    assert(r[2].updated==201);
    /* Sequence and timer rollover, with separate sensor histories. */
    memset(&r[2],0,sizeof(r[2])); t[2].sequence=65534;
    SC_Publish(&t[2],2,1,800,0xFFFFFF00UL); transfer(&t[2],&r[2],2,0xFFFFFF00UL);
    SC_Publish(&t[2],2,1,810,0xFFFFFF64UL); transfer(&t[2],&r[2],2,0xFFFFFF64UL);
    assert(r[2].sequence==0 && r[2].received==2);
    assert(SC_Reason(&r[2],344,500,1)==SC_STALE);
    puts("PASS sensor codec: independent median filters, error/gap reset, bounds/format rejection, duplicates/backwards order, freshness, sequence/time rollover");
    return 0;
}
