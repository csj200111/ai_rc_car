#include "CalibrationStore.h"
static uint32_t flashMemory[2][CS_WORDS];
static unsigned flashErases,flashWrites;
static int flashBusy,flashError,flashReadError;
static int mockRead(unsigned slot,uint32_t *w) {
    assert(!flashBusy && slot<2);
    if(flashReadError & (1<<(int)slot)) return 0;
    memcpy(w,flashMemory[slot],sizeof(flashMemory[slot]));return 1;
}
static int mockErase(unsigned slot) {
    assert(slot<2);++flashErases;memset(flashMemory[slot],0,sizeof(flashMemory[slot]));return 1;
}
static int mockVerify(unsigned slot) {
    assert(slot<2);for(unsigned i=0;i<CS_WORDS;++i) assert(!flashMemory[slot][i]);return 1;
}
static int mockWrite(unsigned slot,unsigned page,const uint32_t *w) {
    assert(slot<2 && page<8 && !flashMemory[slot][page*2] && !flashMemory[slot][page*2+1]);
    ++flashWrites;memcpy(&flashMemory[slot][page*2],w,8);return 1;
}
static int mockPoll(void) { return flashBusy?1:flashError?-1:0; }
static const CS_IOps calibrationFlashOps={mockRead,mockErase,mockVerify,mockWrite,mockPoll};
static void mockClear(void) {
    memset(flashMemory,0,sizeof(flashMemory));flashErases=flashWrites=0;
    flashBusy=flashError=flashReadError=0;
}
