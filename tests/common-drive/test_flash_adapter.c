#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "IfxFlash_regdef.h"
#include "CalibrationFlashTc275.h"
int main(void) {
    uint32_t words[CS_WORDS];
    CalibrationStore s,boot;
    DriveCalibration c,loaded;
    void *memory=VirtualAlloc((void *)(uintptr_t)0xaf000000U,16384,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    assert(memory==(void *)(uintptr_t)0xaf000000U);
    FLASH0_MARD.B.TRAPDIS=0;CS_Load(&s,&calibrationFlashOps,&c);
    assert(!s.valid && irqEnabled && !FLASH0_MARD.B.TRAPDIS);
    for(unsigned i=0;i<4;++i) c.minimum[i]=i==3?45:40;
    CS_Begin(&s,&calibrationFlashOps,&c,0);
    assert(s.state && erases==1 && CF_Poll()==1 && irqEnabled);
    assert(!CF_Read(0,words) && !CF_Erase(1));
    for(unsigned n=0;n<50 && s.state;++n) {
        FLASH0_FSR.B.D0BUSY=0;CS_Poll(&s,&calibrationFlashOps,n,2000);
        assert(irqEnabled && !FLASH0_MARD.B.TRAPDIS);
    }
    assert(!s.state && s.error==CS_OK && programs==8 && verifyCount==1);
    CS_Load(&boot,&calibrationFlashOps,&loaded);assert(boot.valid && CS_Equal(&loaded,&c));
    /* Real SFR bit definitions: all operation errors must fail, busy must win. */
    Ifx_FLASH_FSR e={0};
    e.B.OPER=1;assert(e.U);FLASH0_FSR=e;assert(CF_Poll()==-1);
    e.U=0;e.B.SQER=1;FLASH0_FSR=e;assert(CF_Poll()==-1);
    e.U=0;e.B.PROER=1;FLASH0_FSR=e;assert(CF_Poll()==-1);
    e.U=0;e.B.PVER=1;FLASH0_FSR=e;assert(CF_Poll()==-1);
    e.U=0;e.B.EVER=1;FLASH0_FSR=e;assert(CF_Poll()==-1);
    FLASH0_FSR.B.D0BUSY=1;assert(CF_Poll()==1);FLASH0_FSR.U=0;
    for(unsigned i=0;i<4;++i) {
        e.U=0;
        if(i==0)e.B.DFSBER=1;else if(i==1)e.B.DFDBER=1;else if(i==2)e.B.DFTBER=1;else e.B.DFMBER=1;
        injectedEcc=e.U;assert(!CF_Read(0,words));assert(!FLASH0_MARD.B.TRAPDIS && irqEnabled);
    }
    injectedEcc=0;FLASH0_FSR.U=0;FLASH0_MARD.B.TRAPDIS=1;irqEnabled=0;
    assert(CF_Read(0,words) && FLASH0_MARD.B.TRAPDIS && !irqEnabled);
    irqEnabled=1;FLASH0_MARD.B.TRAPDIS=0;
    assert(!CF_Read(2,words) && !CF_Erase(2) && !CF_Write(1,8,words));
    badPageMode=1;assert(!CF_Write(1,0,words) && irqEnabled && !FLASH0_FSR.B.DFPAGE);
    assert(VirtualFree(memory,0,MEM_RELEASE));
    puts("PASS B8 actual Flash adapter + real SFR definitions: bounded two sectors/pages, async busy/verify/write, ECC rejection, trap/IRQ restoration, error flags, no physical device");
}
