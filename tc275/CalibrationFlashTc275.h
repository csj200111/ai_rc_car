#ifndef CALIBRATION_FLASH_TC275_H
#define CALIBRATION_FLASH_TC275_H

#include "Flash/Std/IfxFlash.h"
#include "CalibrationStore.h"

/* Exclusive CPU0 owner; CPU1/2 do not access DFlash. Logical EEPROM sectors 0/1
 * (AF000000..AF003FFF) are reserved for B8. Never erase a physical sector/UCB.
 * Lcf_Tasking_Tricore_Tc.lsl already declares the whole DFlash reserved nvram.
 * TC27x-D UM V2.2: 10.5.4.5, 10.5.5.2, 10.5.6.2, 10.8.5.2.
 * DFlash commands do NOT require opening Safety ENDINIT (PFlash does).
 * Code/constants remain in PFlash; no DFlash access while D0BUSY. */
static uint32 CF_Address(unsigned slot) { return IfxFlash_dFlashTableEepLog[slot].start; }
static int CF_Poll(void)
{
    Ifx_FLASH_FSR status;
    status.U=FLASH0_FSR.U;
    if(status.B.D0BUSY || status.B.FABUSY) return 1;
    return (status.B.OPER || status.B.SQER || status.B.PROER ||
            status.B.PVER || status.B.EVER)?-1:0;
}
static int CF_Read(unsigned slot, uint32_t *words)
{
    unsigned i, trap;
    boolean interrupts;
    Ifx_FLASH_MARD control;
    Ifx_FLASH_FSR status;
    volatile const uint32 *address;
    if(slot>=2U || FLASH0_FSR.B.D0BUSY || FLASH0_FSR.B.FABUSY) return 0;
    interrupts=IfxCpu_disableInterrupts();
    control.U=FLASH0_MARD.U;trap=control.B.TRAPDIS;
    control.B.SPNDERR=0; /* W1C: do not accidentally acknowledge suspend error. */
    control.B.TRAPDIS=1;FLASH0_MARD.U=control.U;__dsync();
    IfxFlash_clearStatus(0);
    address=(volatile const uint32 *)(uintptr_t)CF_Address(slot);
    for(i=0;i<CS_WORDS;++i) words[i]=address[i];
    __dsync();status.U=FLASH0_FSR.U;
    control.B.TRAPDIS=trap;FLASH0_MARD.U=control.U;__dsync();
    IfxCpu_restoreInterrupts(interrupts);
    /* Reject ECC-affected records, including corrected ones; fall back to other slot. */
    return !(status.B.DFSBER || status.B.DFDBER || status.B.DFTBER || status.B.DFMBER);
}
static int CF_Erase(unsigned slot)
{
    boolean interrupts;
    if(slot>=2U || FLASH0_FSR.B.D0BUSY || FLASH0_FSR.B.FABUSY) return 0;
    interrupts=IfxCpu_disableInterrupts();
    IfxFlash_clearStatus(0);IfxFlash_eraseSector(CF_Address(slot));
    IfxCpu_restoreInterrupts(interrupts);return 1;
}
static int CF_VerifyErase(unsigned slot)
{
    boolean interrupts;
    if(slot>=2U || CF_Poll()!=0) return 0;
    interrupts=IfxCpu_disableInterrupts();
    IfxFlash_clearStatus(0);IfxFlash_eraseVerifySector(CF_Address(slot));
    IfxCpu_restoreInterrupts(interrupts);return 1;
}
static int CF_Write(unsigned slot, unsigned page, const uint32_t *words)
{
    uint32 address;
    boolean interrupts;
    int ok;
    if(slot>=2U || page>=8U || CF_Poll()!=0) return 0;
    address=CF_Address(slot)+page*IFXFLASH_DFLASH_PAGE_LENGTH;
    interrupts=IfxCpu_disableInterrupts();IfxFlash_clearStatus(0);
    ok=IfxFlash_enterPageMode(address)==0U;
    __dsync();
    if(ok && FLASH0_FSR.B.DFPAGE) {
        IfxFlash_loadPage2X32(address,words[0],words[1]);
        IfxFlash_writePage(address);
    } else { ok=0;IfxFlash_resetToRead(0); }
    IfxCpu_restoreInterrupts(interrupts);return ok;
}
static const CS_IOps calibrationFlashOps={CF_Read,CF_Erase,CF_VerifyErase,CF_Write,CF_Poll};
#endif
