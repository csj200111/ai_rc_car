static void storage_cases(void) {
    reset();mockClear();Calibration_Load();
    assert(!calibrationStore.valid && !wiredProtocol.armed);
    send("BENCH ON\nARM\nPWM 50\n");unsigned before=flashErases;
    send("CAL SAVE\n");stopped();assert(wiredProtocol.reason==WP_BAD_COMMAND && flashErases==before);
    send("CAL SAVE\n");assert(!wiredProtocol.nvm_pending); /* Bench ON still rejects. */
    send("BENCH OFF\nCAL FL 40 100\nCAL FR 40 100\nCAL RL 40 100\nCAL RR 45 100\n");
    DriveCalibration saved=wiredProtocol.calibration;
    send("CAL SAVE\nARM\nBENCH ON\nAUTO START\nCAL FL 50 50\n");
    assert(wiredProtocol.nvm_pending && !wiredProtocol.armed && !wiredProtocol.bench_enabled);
    assert(CS_Equal(&saved,&wiredProtocol.calibration));stopped();
    /* Keep main-loop services running during flash busy; no motor output. */
    flashBusy=1;
    for(unsigned i=0;i<10;++i) {send("STATUS\nNVM\nCAL\nSTOP\n");stopped();}
    flashBusy=0;
    for(unsigned i=0;i<40 && wiredProtocol.nvm_pending;++i) {txFill=16;iteration();stopped();}
    assert(!wiredProtocol.nvm_pending && calibrationStore.valid && calibrationStore.error==0);
    nvmReported=wiredProtocol.nvm_status_count-1;txFill=0;Calibration_NvmReport();
    assert(!strcmp(txText,"NVM V1 D0 E0\n"));
    reset();Calibration_Load();stopped();assert(CS_Equal(&saved,&wiredProtocol.calibration));
    send("NVM\n");assert(!wiredProtocol.armed);
    /* Non-owner USB cannot save; radio allowlist still rejects storage mutation. */
    controlRouter.owner=1;strcpy(controlRouter.usb_line,"CAL SAVE");
    CR_UsbLine(&controlRouter,&wiredProtocol,ticks,1);assert(!wiredProtocol.nvm_pending);
    controlRouter.owner=0;send("CAL FL 45 100\nCAL SAVE\n");flashBusy=1;ticks+=2000;
    iteration();assert(calibrationStore.error==CS_TIMEOUT && wiredProtocol.nvm_pending);
    send("STOP\nARM\nBENCH ON\n");stopped();assert(wiredProtocol.nvm_pending);
    flashBusy=0;reset();Calibration_Load();assert(CS_Equal(&saved,&wiredProtocol.calibration));
    reset();mockClear();Calibration_Load();
    puts("PASS B8 real main loop: stopped-only save, batch/ARM lock, FIFO retries, boot load without motion, ownership, timeout lock until reboot");
}
