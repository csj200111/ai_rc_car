#ifndef CALIBRATION_PERSISTENCE_TC275_H
#define CALIBRATION_PERSISTENCE_TC275_H

#include "CalibrationStore.h"
/* calibrationFlashOps is supplied by the target adapter (or host flash mock). */
static CalibrationStore calibrationStore;
static uint32 nvmReported;
static void Calibration_Load(void)
{
    CS_Load(&calibrationStore,&calibrationFlashOps,&wiredProtocol.calibration);
}
static void Calibration_Service(void)
{
    uint32 now=IfxStm_getLower(&MODULE_STM0);
    unsigned i;
    if(!wiredProtocol.nvm_pending) return;
    /* Storage lock also covers commands received in the same UART batch. */
    WP_Stop(&wiredProtocol,wiredProtocol.reason);
    if(calibrationStore.error==CS_TIMEOUT) return;
    if(wiredProtocol.nvm_pending==1U) {
        int stopped=!wiredProtocol.bench_enabled && !pwmTestApplied &&
                    !motor_gpio_fault_latched && !controlRouter.owner;
        for(i=0;i<DRIVE_WHEEL_COUNT;++i) if(drive_applied_duty[i]) stopped=0;
        if(!stopped) calibrationStore.error=CS_INVALID;
        else CS_Begin(&calibrationStore,&calibrationFlashOps,&wiredProtocol.calibration,now);
        wiredProtocol.nvm_pending=2U;
        ++wiredProtocol.nvm_status_count;
    } else CS_Poll(&calibrationStore,&calibrationFlashOps,now,(tc275_stm_hz/1000U)*2000U);
    if(!calibrationStore.state) {
        /* Timeout may leave the peripheral busy. Keep motion locked until reboot. */
        if(calibrationStore.error!=CS_TIMEOUT) wiredProtocol.nvm_pending=0;
        ++wiredProtocol.nvm_status_count;
    }
}
static void Calibration_NvmReport(void)
{
    char response[16];
    unsigned i,dirty=!calibrationStore.valid || !CS_Equal(&calibrationStore.saved,&wiredProtocol.calibration);
    int length;
    if(!wiredReady || nvmReported==wiredProtocol.nvm_status_count) return;
    length=snprintf(response,sizeof(response),"NVM V%u D%u E%u\n",calibrationStore.valid,dirty,calibrationStore.error);
    if(length<=0 || length>=(int)sizeof(response) ||
       (unsigned)length>16U-IfxAsclin_getTxFifoFillLevel(&MODULE_ASCLIN0)) return;
    for(i=0;i<(unsigned)length;++i) IfxAsclin_writeTxData(&MODULE_ASCLIN0,(uint32)response[i]);
    nvmReported=wiredProtocol.nvm_status_count;
}
#endif
