#include <assert.h>
#include <stdio.h>
#include "flash_mock.h"
static void finish(CalibrationStore *s) {
    for(unsigned n=0;n<40 && s->state;++n) CS_Poll(s,&calibrationFlashOps,n,2000);
    assert(!s->state && s->error==CS_OK);
}
int main(void) {
    CalibrationStore s,boot;
    DriveCalibration ram,old,newer,loaded;
    uint32_t baseline[2][CS_WORDS],complete[2][CS_WORDS];
    mockClear();CS_Load(&s,&calibrationFlashOps,&ram);
    assert(!s.valid && s.error==CS_EMPTY && ram.minimum[0]==0 && ram.gain[3]==100);
    old=ram;for(unsigned i=0;i<4;++i) old.minimum[i]=i==3?45:40;
    CS_Begin(&s,&calibrationFlashOps,&old,0);finish(&s);
    assert(s.valid && s.slot==0 && flashErases==1 && flashWrites==8);
    CS_Load(&boot,&calibrationFlashOps,&loaded);assert(CS_Equal(&old,&loaded));
    CS_Begin(&s,&calibrationFlashOps,&old,0);assert(!s.state && flashErases==1);
    memcpy(baseline,flashMemory,sizeof(baseline));newer=old;newer.gain[2]=85;
    CS_Begin(&s,&calibrationFlashOps,&newer,0);finish(&s);
    assert(s.slot==1 && s.generation==2);memcpy(complete,flashMemory,sizeof(complete));
    /* Power loss at EVERY state transition (erase, verify, body pages, commit). */
    for(unsigned cut=0;cut<30;++cut) {
        memcpy(flashMemory,baseline,sizeof(baseline));CS_Load(&s,&calibrationFlashOps,&ram);
        CS_Begin(&s,&calibrationFlashOps,&newer,0);
        for(unsigned j=0;j<cut && s.state;++j) CS_Poll(&s,&calibrationFlashOps,j,2000);
        CS_Load(&boot,&calibrationFlashOps,&loaded);
        assert(boot.valid && (CS_Equal(&loaded,&old)||CS_Equal(&loaded,&newer)));
        assert(!memcmp(flashMemory[0],baseline[0],sizeof(baseline[0])));
        if(flashMemory[1][14]!=CS_COMMIT) assert(CS_Equal(&loaded,&old));
    }
    /* Partial erase/program, including every bit of commit and body corruption. */
    for(unsigned word=0;word<CS_WORDS;++word) for(unsigned bit=0;bit<32;++bit) {
        memcpy(flashMemory,complete,sizeof(complete));flashMemory[1][word]^=UINT32_C(1)<<bit;
        CS_Load(&boot,&calibrationFlashOps,&loaded);assert(boot.valid && CS_Equal(&loaded,&old));
    }
    for(unsigned page=0;page<8;++page) for(unsigned bit=0;bit<32;++bit) {
        memcpy(flashMemory,baseline,sizeof(baseline));
        memcpy(flashMemory[1],complete[1],page*8U);
        flashMemory[1][page*2]=complete[1][page*2] & (UINT32_C(1)<<bit);
        CS_Load(&boot,&calibrationFlashOps,&loaded);assert(CS_Equal(&loaded,&old));
    }
    memcpy(flashMemory,complete,sizeof(complete));flashReadError=2;
    CS_Load(&boot,&calibrationFlashOps,&loaded);assert(CS_Equal(&loaded,&old));
    flashReadError=3;CS_Load(&boot,&calibrationFlashOps,&loaded);assert(!boot.valid && loaded.minimum[0]==0);
    flashReadError=0;
    /* Version/range checks remain mandatory even when CRC and commit are valid. */
    for(unsigned kind=0;kind<3;++kind) {
        memcpy(flashMemory,complete,sizeof(complete));
        flashMemory[1][kind==0?1:kind==1?4:5]=kind==0?2:kind==1?60:101;
        flashMemory[1][12]=CS_Crc(flashMemory[1],12);flashMemory[1][13]=~flashMemory[1][12];
        CS_Load(&boot,&calibrationFlashOps,&loaded);assert(CS_Equal(&loaded,&old));
    }
    memcpy(flashMemory,baseline,sizeof(baseline));CS_Load(&s,&calibrationFlashOps,&ram);
    ram.minimum[0]=61;unsigned count=flashErases;CS_Begin(&s,&calibrationFlashOps,&ram,0);
    assert(s.error==CS_INVALID && flashErases==count);
    CS_Begin(&s,&calibrationFlashOps,&newer,UINT32_MAX-10);flashBusy=1;
    CS_Poll(&s,&calibrationFlashOps,9,20);assert(s.error==CS_TIMEOUT && !s.state);
    count=flashErases;CS_Begin(&s,&calibrationFlashOps,&newer,0);assert(flashErases==count);
    flashBusy=0;CS_Load(&boot,&calibrationFlashOps,&loaded);assert(CS_Equal(&loaded,&old));
    /* Every operation error leaves the old copy available. */
    for(unsigned cut=0;cut<25;++cut) {
        memcpy(flashMemory,baseline,sizeof(baseline));CS_Load(&s,&calibrationFlashOps,&ram);
        CS_Begin(&s,&calibrationFlashOps,&newer,0);
        for(unsigned j=0;j<cut && s.state;++j) CS_Poll(&s,&calibrationFlashOps,j,2000);
        if(s.state) { flashError=1;CS_Poll(&s,&calibrationFlashOps,50,2000);assert(s.error==CS_IO);flashError=0; }
        assert(!memcmp(flashMemory[0],baseline[0],sizeof(baseline[0])));
    }
    /* Generation wrap: 0 is newer than UINT32_MAX. */
    memcpy(flashMemory,complete,sizeof(complete));
    for(unsigned i=0;i<2;++i) {
        flashMemory[i][2]=i?0:UINT32_MAX;flashMemory[i][15]=~flashMemory[i][2];
        flashMemory[i][12]=CS_Crc(flashMemory[i],12);flashMemory[i][13]=~flashMemory[i][12];
    }
    CS_Load(&boot,&calibrationFlashOps,&loaded);assert(boot.slot==1 && CS_Equal(&loaded,&newer));
    puts("PASS B8 storage: reboot, unchanged/no erase, every power-cut step, 512 bit corruptions, partial pages, ECC fallback, version/range/CRC/commit, errors, timeout, generation wrap");
}
