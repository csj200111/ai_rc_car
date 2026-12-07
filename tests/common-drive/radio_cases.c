static void routed(const char *s,unsigned radio) {
    while(*s) CR_Byte(&controlRouter,&wiredProtocol,radio,(unsigned char)*s++,ticks,1);
    txFill=0;iteration();
}
static void wireless(const char *payload) {
    char frame[40];assert(RP_Encode(frame,controlRouter.epoch,controlRouter.sequence+1,payload));routed(frame,1);
}
static void radio_start(void) {
    reset();routed("CAL FL 40 100\nCAL FR 40 100\nCAL RL 40 100\nCAL RR 45 100\nLINK RADIO\n",0);
    assert(controlRouter.owner && !wiredProtocol.bench_enabled && !controlRouter.active);
    routed("HELLO\n",1);assert(controlRouter.active && !wiredProtocol.armed);
    wireless("MOTOR ALL");wireless("BENCH ON");wireless("ARM");wireless("DRIVE L 60");running(WP_MOTOR_ALL,60);
    assert(drive_applied_duty[0]==0 && drive_applied_duty[1]==60 && drive_applied_duty[2]==0 && drive_applied_duty[3]==60);
}
static void wireless_boot_cases(void) {
    reset();routed("HELLO RADIO\n",1);stopped();
    assert(controlRouter.owner && controlRouter.active && controlRouter.ready_reply && controlRouter.epoch);
    assert(!wiredProtocol.bench_enabled && !wiredProtocol.auto_mode);
    for(unsigned i=0;i<4;++i) assert(wiredProtocol.calibration.minimum[i]==0);
    wireless("BENCH ON");wireless("ARM");wireless("DRIVE F 60");running(WP_MOTOR_ALL,60);
    uint32_t old=controlRouter.epoch;
    routed("HELLO RADIO\n",1);stopped();assert(controlRouter.epoch!=old && !wiredProtocol.bench_enabled);
    char frame[40];RP_Encode(frame,old,99,"DRIVE F 60");routed(frame,1);stopped();assert(!controlRouter.active);
    /* An idle but bench-enabled USB owner and an armed USB owner both refuse. */
    reset();routed("BENCH ON\n",0);unsigned rejected=controlRouter.rejected;
    routed("HELLO RADIO\n",1);stopped();assert(!controlRouter.owner && controlRouter.rejected==rejected+1);
    routed("ARM\nPWM 50\n",0);running(WP_MOTOR_A,50);unsigned lease=wiredProtocol.last_command;
    routed("HELLO RADIO\n",1);running(WP_MOTOR_A,50);
    assert(!controlRouter.owner && wiredProtocol.last_command==lease);
    routed("STOP\nBENCH OFF\n",0);routed("HELLO RADIO\n",1);stopped();assert(controlRouter.owner);
    reset();routed("HELLO RADIX\nHELLO\nLINK RADIO\n",1);stopped();assert(!controlRouter.owner);
    const char *s="HELLO RADIO\n";
    while(*s) CR_Byte(&controlRouter,&wiredProtocol,1,(unsigned char)*s++,ticks,0);
    assert(!controlRouter.owner && !controlRouter.active);
    reset();puts("PASS wireless-only boot: stopped claim, explicit start, stopped reconnect/new epoch, no stale replay, busy USB refusal, no init/malformed grant");
}
static void radio_cases(void) {
    wireless_boot_cases();
    char f[40],copy[40],*payload;uint32_t epoch;unsigned seq;
    assert(RP_Crc("123456789",9)==0x29B1);
    assert(RP_Encode(f,0x12345678,1,"ARM"));strcpy(copy,f);copy[strlen(copy)-1]=0;
    assert(RP_Decode(copy,&epoch,&seq,&payload) && epoch==0x12345678 && seq==1 && !strcmp(payload,"ARM"));
    FILE *gold=fopen("output/hc12-2026-12-01/golden-frame.txt","wb");assert(gold);fputs(f,gold);fclose(gold);
    assert(!RP_Encode(f,1,65536,"ARM"));
    reset();routed("LINK RADIO\n",0);assert(controlRouter.owner);routed("LINK USB\n",0);assert(!controlRouter.owner);
    routed("BENCH ON\nARM\nPWM 40\n",0);running(WP_MOTOR_A,40);
    routed("LINK RADIO\n",0);stopped();assert(!controlRouter.owner && wiredProtocol.reason==WP_BAD_COMMAND);
    routed("LINK RADIO\nHELLO\n",1);assert(!controlRouter.owner); /* Radio cannot grant itself control. */
    for(unsigned fault=0;fault<18;++fault) {
        radio_start();unsigned lease=wiredProtocol.last_command;
        ticks+=100;routed("ARM\nPWM 50\nCAL RR 25 50\nBENCH ON\nSTATUS\n",0);
        assert(wiredProtocol.last_command==lease && wiredProtocol.calibration.minimum[3]==45);
        running(WP_MOTOR_ALL,60);
        if(fault<9) {
            unsigned sensor=fault/3,kind=fault%3;
            if(kind==0) sensor_can_valid[sensor]=0;
            if(kind==1) obstacle_state[sensor]=OM_UNKNOWN;
            if(kind==2) obstacle_state[sensor]=OM_NEAR;
        } else if(fault==9) can_bench_ready=0;
        else if(fault==10) can_bench_link_ok=0;
        else if(fault==11) can_bench_bus_off=1;
        else if(fault==12) ticks+=1000;
        else if(fault==13) CR_Fault(&controlRouter,&wiredProtocol,WP_UART_ERROR);
        else if(fault==14) MODULE_P33.forceHigh=2;
        else if(fault==15) routed("STOP\n",0);
        else if(fault==16) routed("STOP\n",1);
        else {RP_Encode(f,controlRouter.epoch,controlRouter.sequence+1,"ARM");f[16]='Z';routed(f,1);}
        iteration();stopped();assert(!controlRouter.active);
        healthy();iteration();stopped();wireless("ARM");wireless("DRIVE F 60");stopped();
    }
    radio_start();unsigned lease=wiredProtocol.last_command;
    RP_Encode(f,controlRouter.epoch,controlRouter.sequence,"DRIVE F 60");ticks+=50;routed(f,1);
    stopped();assert(wiredProtocol.last_command==lease && !controlRouter.active);
    uint32_t old=controlRouter.epoch;routed("HELLO\n",1);assert(controlRouter.epoch!=old);
    RP_Encode(f,old,60000,"ARM");routed(f,1);stopped();assert(!controlRouter.active);
    radio_start();routed("LINK USB\n",0);stopped();assert(!controlRouter.owner && !wiredProtocol.bench_enabled);
    wireless("ARM");stopped();routed("BENCH ON\nARM\nPWM 40\n",0);running(WP_MOTOR_ALL,40);
    radio_start();routed("@1234",1);ticks+=250;iteration();stopped();assert(!controlRouter.active);
    radio_start();routed("AR",0);ticks+=250;iteration();running(WP_MOTOR_ALL,60); /* Non-owner partial input cannot refresh/ARM. */
    routed("M\n",1);stopped();assert(!controlRouter.active); /* Separate buffers cannot splice commands. */
    reset();routed("BENCH ON\nAR",0);ticks+=250;iteration();stopped();
    routed("M\nPWM 50\n",0);stopped();
    radio_start();routed("@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@\n",1);stopped();assert(!controlRouter.active);
    radio_start();controlRouter.sequence=65534;wireless("STATUS");assert(controlRouter.sequence==65535);
    RP_Encode(f,controlRouter.epoch,0,"ARM");routed(f,1);stopped();
    /* STOP CHECK is correlated even when the last movement frame was lost.
     * It revokes motion, never renews the lease, and duplicate checks are safe. */
    radio_start();lease=wiredProtocol.last_command;
    unsigned stopSeq=controlRouter.sequence+2; /* skipped frame never reached board */
    routed("STOP\n",1);RP_Encode(f,controlRouter.epoch,stopSeq,"STOP CHECK");
    ticks+=100;routed(f,1);stopped();
    assert(!controlRouter.active && controlRouter.reply_sequence==stopSeq && wiredProtocol.reason==WP_OK);
    assert(wiredProtocol.last_command==lease);
    ticks+=100;routed(f,1);stopped();assert(wiredProtocol.reason==WP_OK && controlRouter.reply_sequence==stopSeq);
    wireless("ARM");stopped();assert(!controlRouter.active);
    RP_Encode(f,controlRouter.epoch,stopSeq-1,"STOP CHECK");routed(f,1);
    assert(wiredProtocol.reason==WP_BAD_COMMAND && controlRouter.reply_sequence==stopSeq);
    old=controlRouter.epoch;routed("HELLO\n",1);
    RP_Encode(f,old,stopSeq+1,"STOP CHECK");routed(f,1);stopped();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    radio_start();lease=wiredProtocol.last_command;wireless("STOP CHECK");stopped();
    assert(!controlRouter.active && wiredProtocol.last_command==lease); /* raw STOP lost */
    radio_start();routed("LINK USB\n",0);unsigned replies=controlRouter.reply_count;
    wireless("STOP CHECK");assert(!controlRouter.owner && controlRouter.reply_count==replies);
    reset();puts("PASS radio route + actual motor loop: CRC/session/sequence, explicit USB ownership, per-source buffering, calibrated actions, every safety stop, no replay/rearm, overflow/partial/sequence exhaustion");
}
