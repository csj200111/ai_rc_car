/* Exercise real parser, mixer, GPIO adapter and report with RAM profiles. */
static void cal_line(const char *expected) {
    txFill=0;txText[0]=0;Calibration_Report();assert(!strcmp(txText,expected));
}
static void calibration_cases(void) {
    unsigned out[4], lease;
    DriveCalibration c;
    Drive_CalibrationInit(&c);
    for(unsigned m=0;m<=51;++m) for(unsigned g=0;g<=101;++g) {
        c.minimum[0]=m;c.gain[0]=g;
        int valid=(m==0 || (m>=25 && m<=50)) && g>=50 && g<=100;
        assert(Drive_MixCalibrated(DRIVE_LEFT,50,15,&c,out)==valid);
        for(unsigned w=0;w<4;++w) assert(out[w]<=50 && (valid || out[w]==0));
        if(valid) {
            assert(out[0]==0 && out[1]==50 && out[2]==0 && out[3]==50);
            assert(Drive_MixCalibrated(DRIVE_RIGHT,50,15,&c,out));
            unsigned expected=(50*g+50)/100; if(expected<m) expected=m;
            assert(out[0]==expected && out[1]==0 && out[2]==50 && out[3]==0);
            assert(Drive_MixCalibrated(DRIVE_STOP,0,15,&c,out));
            for(unsigned w=0;w<4;++w) assert(out[w]==0);
            assert(Drive_MixCalibrated(DRIVE_FORWARD,50,2,&c,out));
            assert(out[0]==0 && out[1]==50 && out[2]==0 && out[3]==0);
        }
    }
    reset();
    for(unsigned w=0;w<4;++w) assert(wiredProtocol.calibration.minimum[w]==0 && wiredProtocol.calibration.gain[w]==100);
    send("CAL FL 40 100\nCAL FR 25 90\nCAL RL 45 100\nCAL RR 50 100\n");stopped();
    c=wiredProtocol.calibration;
    assert(c.minimum[0]==40 && c.minimum[1]==25 && c.minimum[2]==45 && c.minimum[3]==50 && c.gain[1]==90);
    const char *bad[]={"CAL XX 40 100\n","CAL FL 24 100\n","CAL FL 51 100\n","CAL FL 40 49\n",
        "CAL FL 40 101\n","CAL FL +40 90\n","CAL FL 40 90x\n","CAL FL 40\n","CAL FL 40 90 \n",
        "CAL FL 4000 90\n","CAL FL 40 -90\n","CAL FL 40  90\n"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);++i) {
        send(bad[i]);stopped();assert(wiredProtocol.reason==WP_BAD_COMMAND);
        assert(!memcmp(&c,&wiredProtocol.calibration,sizeof c));
    }
    send("BENCH ON\nARM\n");assert(wiredProtocol.armed && !wiredProtocol.duty);
    send("CAL RESET\n");stopped();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    assert(!memcmp(&c,&wiredProtocol.calibration,sizeof c));
    send("ARM\nDRIVE F 50\n");running(WP_MOTOR_ALL,50);
    assert(drive_applied_duty[0]==50 && drive_applied_duty[1]==45 && drive_applied_duty[2]==50 && drive_applied_duty[3]==50);
    /* Same base/action/motor must still refresh outputs when switching raw/calibrated. */
    send("PWM 50\n");for(unsigned w=0;w<4;++w) assert(drive_applied_duty[w]==50);
    send("DRIVE F 50\n");assert(drive_applied_duty[1]==45);
    send("DRIVE L 50\n");assert(drive_applied_duty[0]==0 && drive_applied_duty[1]==45 && drive_applied_duty[2]==0 && drive_applied_duty[3]==50);
    lease=wiredProtocol.last_command;ticks+=100;send("CAL\n");assert(wiredProtocol.last_command==lease);
    send("CAL FL 35 100\n");stopped();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    assert(!memcmp(&c,&wiredProtocol.calibration,sizeof c));
    const char *select[]={"MOTOR A\n","MOTOR B\n","MOTOR RL\n","MOTOR RR\n"};
    for(unsigned w=0;w<4;++w) for(unsigned duty=25;duty<=50;duty+=5) {
        char command[16];send(select[w]);snprintf(command,sizeof command,"ARM\nPWM %u\n",duty);send(command);
        for(unsigned j=0;j<4;++j) assert(drive_applied_duty[j]==(w==j?duty:0));
        send("STOP\n");stopped();
    }
    /* Nonzero minima must never create output on a safety stop or recovery. */
    const char *actions[]={"DRIVE F 50\n","DRIVE L 50\n","DRIVE R 50\n"};
    for(unsigned a=0;a<3;++a) for(unsigned fault=0;fault<17;++fault) {
        reset();send("CAL FL 40 100\nCAL FR 45 90\nCAL RL 45 100\nCAL RR 50 100\nBENCH ON\nARM\n");send(actions[a]);
        if(fault<9) {
            unsigned s=fault/3, kind=fault%3;
            if(kind==0) sensor_can_valid[s]=0;
            if(kind==1) obstacle_state[s]=OM_UNKNOWN;
            if(kind==2) obstacle_state[s]=OM_NEAR;
        } else if(fault==9) can_bench_ready=0;
        else if(fault==10) can_bench_link_ok=0;
        else if(fault==11) can_bench_bus_off=1;
        else if(fault==12) ticks+=1000;
        else if(fault==13) WP_Fault(&wiredProtocol,WP_UART_ERROR);
        else if(fault==14) send("STOP\n");
        else if(fault==15) send("BENCH OFF\n");
        else MODULE_P33.forceHigh=2;
        iteration();stopped();for(unsigned w=0;w<4;++w) assert(drive_applied_duty[w]==0);
        healthy();iteration();stopped();send(actions[a]);stopped();
    }
    reset();send("CAL FL 40 100\nBENCH OFF\nSTOP\n");assert(wiredProtocol.calibration.minimum[0]==40);
    lease=wiredProtocol.last_command;ticks+=50;send("CAL FL 45 95\n");assert(wiredProtocol.last_command==lease);stopped();
    /* Snapshot stays coherent while settings change and TX is full. */
    calibrationReportLine=4;calibrationReportedRequest=wiredProtocol.calibration_status_count;
    ++wiredProtocol.calibration_status_count;txFill=16;Calibration_Report();assert(calibrationReportLine==0 && txFill==16);
    wiredProtocol.calibration.minimum[0]=50;++wiredProtocol.calibration_status_count;
    cal_line("CAL FL 45 95\n");cal_line("CAL FR 0 100\n");cal_line("CAL RL 0 100\n");cal_line("CAL RR 0 100\n");
    cal_line("CAL FL 50 95\n");cal_line("CAL FR 0 100\n");cal_line("CAL RL 0 100\n");cal_line("CAL RR 0 100\n");
    send("CAL RESET\n");stopped();
    for(unsigned w=0;w<4;++w) assert(wiredProtocol.calibration.minimum[w]==0 && wiredProtocol.calibration.gain[w]==100);
    puts("PASS RAM calibration: bounds, strict parsing, stopped-only settings, unchanged rejected profiles, raw steps, calibrated PWM, all safety stops/no restart, lease, coherent FIFO reports");
}
