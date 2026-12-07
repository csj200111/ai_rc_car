/* Host-only hardware boundary. The real TC27D register definitions are included
 * by test_flash_adapter.c; names/bitfields are not redefined in this mock. */
#include <stdint.h>
typedef uint32_t uint32;
typedef unsigned char uint8;
typedef unsigned char boolean;
#define IFXFLASH_DFLASH_PAGE_LENGTH 8U
typedef struct { uint32 start,end; } IfxFlash_flashSector;
static const IfxFlash_flashSector IfxFlash_dFlashTableEepLog[2]={
    {0xaf000000U,0xaf001fffU},{0xaf002000U,0xaf003fffU}
};
static volatile Ifx_FLASH_FSR FLASH0_FSR;
static volatile Ifx_FLASH_MARD FLASH0_MARD;
static unsigned irqEnabled=1,erases,programs,verifyCount,badPageMode;
static uint32 injectedEcc,loadedWords[2];
static boolean IfxCpu_disableInterrupts(void) { boolean b=(boolean)irqEnabled;irqEnabled=0;return b; }
static void IfxCpu_restoreInterrupts(boolean b) { irqEnabled=b; }
static void __dsync(void) { if(FLASH0_MARD.B.TRAPDIS) FLASH0_FSR.U|=injectedEcc; }
static void IfxFlash_clearStatus(uint32 flash) { assert(!irqEnabled && flash==0);FLASH0_FSR.U=0; }
static void IfxFlash_eraseSector(uint32 address) {
    assert(!irqEnabled && (address==0xaf000000U || address==0xaf002000U));
    memset((void *)(uintptr_t)address,0,8192);++erases;FLASH0_FSR.B.D0BUSY=1;
}
static void IfxFlash_eraseVerifySector(uint32 address) {
    assert(!irqEnabled && (address==0xaf000000U || address==0xaf002000U));
    for(unsigned i=0;i<8192;++i) assert(!((unsigned char *)(uintptr_t)address)[i]);
    ++verifyCount;FLASH0_FSR.B.D0BUSY=1;
}
static uint8 IfxFlash_enterPageMode(uint32 address) {
    assert(!irqEnabled && address>=0xaf000000U && address<0xaf004000U);
    FLASH0_FSR.B.DFPAGE=!badPageMode;return 0;
}
static void IfxFlash_loadPage2X32(uint32 address,uint32 low,uint32 high) {
    (void)address;assert(!irqEnabled && FLASH0_FSR.B.DFPAGE);loadedWords[0]=low;loadedWords[1]=high;
}
static void IfxFlash_writePage(uint32 address) {
    uint32 *w=(uint32 *)(uintptr_t)address;
    assert(!irqEnabled && address%8==0 && !w[0] && !w[1]);
    memcpy(w,loadedWords,8);++programs;FLASH0_FSR.B.DFPAGE=0;FLASH0_FSR.B.D0BUSY=1;
}
static void IfxFlash_resetToRead(uint32 flash) { assert(!irqEnabled && flash==0);FLASH0_FSR.B.DFPAGE=0; }
