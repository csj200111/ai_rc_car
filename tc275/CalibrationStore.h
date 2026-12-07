#ifndef CALIBRATION_STORE_H
#define CALIBRATION_STORE_H

#include <stdint.h>
#include <string.h>
#include "DriveControl.h"

/* Two independent logical sectors. 7 body pages followed by one commit page.
 * Erased TC2xx DFlash reads ZERO. No C structure layout is stored on flash. */
#define CS_WORDS 16U
#define CS_MAGIC UINT32_C(0x43414C31)
#define CS_COMMIT UINT32_C(0x53415645)
enum { CS_OK=0, CS_EMPTY=1, CS_BUSY=2, CS_INVALID=3, CS_IO=4, CS_TIMEOUT=5 };
typedef struct {
    int (*read)(unsigned slot, uint32_t *words);
    int (*erase)(unsigned slot);
    int (*verifyErase)(unsigned slot);
    int (*write)(unsigned slot, unsigned page, const uint32_t *words);
    int (*poll)(void); /* 0=ready, 1=busy, -1=operation error */
} CS_IOps;
typedef struct {
    uint32_t image[CS_WORDS], generation, started;
    DriveCalibration saved;
    unsigned valid, slot, target, state, page, error;
} CalibrationStore;

static uint32_t CS_Crc(const uint32_t *words, unsigned count)
{
    uint32_t crc=UINT32_C(0xffffffff);
    unsigned i,j,k;
    for(i=0;i<count;++i) for(j=0;j<4;++j) {
        crc^=(words[i]>>(j*8U))&255U;
        for(k=0;k<8;++k) crc=(crc>>1)^((crc&1U)?UINT32_C(0xedb88320):0U);
    }
    return ~crc;
}
static int CS_ValidCalibration(const DriveCalibration *c)
{
    unsigned i;
    for(i=0;i<4;++i) if(!Drive_CalibrationValid(c->minimum[i],c->gain[i])) return 0;
    return 1;
}
static int CS_Equal(const DriveCalibration *a, const DriveCalibration *b)
{
    unsigned i;
    for(i=0;i<4;++i) if(a->minimum[i]!=b->minimum[i] || a->gain[i]!=b->gain[i]) return 0;
    return 1;
}
static int CS_Decode(const uint32_t *w, DriveCalibration *c)
{
    unsigned i;
    if(w[0]!=CS_MAGIC || w[1]!=1U || w[3]!=8U ||
       w[12]!=CS_Crc(w,12) || w[13]!=~w[12] ||
       w[14]!=CS_COMMIT || w[15]!=~w[2]) return 0;
    for(i=0;i<4;++i) { c->minimum[i]=w[4+i*2];c->gain[i]=w[5+i*2]; }
    return CS_ValidCalibration(c);
}
static void CS_Load(CalibrationStore *s, const CS_IOps *io, DriveCalibration *ram)
{
    unsigned i;
    uint32_t w[CS_WORDS],delta;
    DriveCalibration c;
    memset(s,0,sizeof(*s));Drive_CalibrationInit(ram);s->error=CS_EMPTY;
    for(i=0;i<2;++i) if(io->read(i,w) && CS_Decode(w,&c)) {
        delta=w[2]-s->generation;
        if(!s->valid || (delta && delta<UINT32_C(0x80000000))) {
            s->valid=1;s->slot=i;s->generation=w[2];s->saved=c;*ram=c;s->error=CS_OK;
        }
    }
}
static void CS_Fail(CalibrationStore *s, unsigned error) { s->state=0;s->error=error; }
static void CS_Begin(CalibrationStore *s, const CS_IOps *io,
                     const DriveCalibration *ram, uint32_t now)
{
    unsigned i;
    uint32_t *w=s->image;
    if(s->state || s->error==CS_TIMEOUT) return;
    if(!CS_ValidCalibration(ram)) { s->error=CS_INVALID;return; }
    if(s->valid && CS_Equal(ram,&s->saved)) { s->error=CS_OK;return; }
    w[0]=CS_MAGIC;w[1]=1;w[2]=s->generation+1U;w[3]=8;
    for(i=0;i<4;++i) { w[4+i*2]=ram->minimum[i];w[5+i*2]=ram->gain[i]; }
    w[12]=CS_Crc(w,12);w[13]=~w[12];w[14]=CS_COMMIT;w[15]=~w[2];
    s->target=s->valid?(s->slot^1U):0U;s->page=0;s->started=now;
    if(!io->erase(s->target)) { CS_Fail(s,CS_IO);return; }
    s->state=1;s->error=CS_BUSY;
}
/* One bounded state transition per main-loop iteration; no waiting for erase. */
static void CS_Poll(CalibrationStore *s, const CS_IOps *io, uint32_t now, uint32_t timeout)
{
    uint32_t check[CS_WORDS];
    DriveCalibration c;
    int status;
    if(!s->state) return;
    status=io->poll();
    if(status>0) {
        if((uint32_t)(now-s->started)>=timeout) CS_Fail(s,CS_TIMEOUT);
        return;
    }
    if(status<0) { CS_Fail(s,CS_IO);return; }
    if(s->state==1) {
        if(!io->verifyErase(s->target)) { CS_Fail(s,CS_IO);return; }
        s->state=2;
    } else if(s->state==2) {
        if(!io->write(s->target,s->page,&s->image[s->page*2])) { CS_Fail(s,CS_IO);return; }
        s->state=3;
    } else if(s->page<6U) { ++s->page;s->state=2; }
    else if(s->page==6U) {
        /* Verify every body byte BEFORE writing the separate commit page. */
        if(!io->read(s->target,check) || memcmp(check,s->image,14U*sizeof(uint32_t))) {
            CS_Fail(s,CS_IO);return;
        }
        s->page=7;s->state=2;
    } else {
        if(!io->read(s->target,check) || memcmp(check,s->image,sizeof(check)) || !CS_Decode(check,&c)) {
            CS_Fail(s,CS_IO);return;
        }
        s->saved=c;s->generation=check[2];s->slot=s->target;s->valid=1;
        s->state=0;s->error=CS_OK;
    }
    s->started=now;
}
#endif
