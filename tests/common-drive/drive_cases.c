
static void check_drive(unsigned action, unsigned left, unsigned right) {
    assert(wiredProtocol.motor == WP_MOTOR_ALL && wiredProtocol.action == action);
    running(WP_MOTOR_ALL,50);
    assert(drive_applied_action == action);
    for(unsigned i=0;i<4;++i) {
        unsigned expected=(i==0 || i==2)?left:right;
        assert(drive_applied_duty[i]==expected && (!expected || compareDuty[i]==expected*10));
    }
}
static void check_stop_action(void) {
    stopped();assert(wiredProtocol.action==DRIVE_STOP && drive_applied_action==DRIVE_STOP);
    for(unsigned i=0;i<4;++i) assert(drive_applied_duty[i]==0);
}
static void telemetry_line(const char *expected) {
    txFill=0;txText[0]=0;Drive_Report();assert(!strcmp(txText,expected));
}
/* Check the new preset after reboot and with the saved measured minima. */
static void raised_drive_cases(void) {
    const char *commands[]={"DRIVE F 60\n","DRIVE L 60\n","DRIVE R 60\n"};
    for(unsigned profile=0;profile<2;++profile) for(unsigned a=0;a<3;++a) {
        reset();
        if(profile) send("CAL FL 40 100\nCAL FR 40 100\nCAL RL 40 100\nCAL RR 45 100\n");
        send("BENCH ON\nARM\n");send(commands[a]);running(WP_MOTOR_ALL,60);
        for(unsigned w=0;w<4;++w) {
            unsigned inner=(a==1 && (w==0 || w==2)) || (a==2 && (w==1 || w==3));
            unsigned expected=inner?0:60;
            assert(drive_applied_duty[w]==expected && (!expected || compareDuty[w]==expected*10));
        }
        send("STOP\n");check_stop_action();
        send(commands[a]);check_stop_action(); /* Explicit ARM still required. */
    }
    /* Change F/L/R directly with nonzero minima: stopped sides must stay GPIO LOW. */
    for(unsigned from=0;from<3;++from) for(unsigned to=0;to<3;++to) {
        reset();send("CAL FL 50 100\nCAL FR 50 100\nCAL RL 50 100\nCAL RR 50 100\nBENCH ON\nARM\n");
        send(commands[from]);send(commands[to]);running(WP_MOTOR_ALL,60);
        for(unsigned w=0;w<4;++w) {
            unsigned inner=(to==1 && (w==0 || w==2)) || (to==2 && (w==1 || w==3));
            assert(drive_applied_duty[w]==(inner?0:60));
        }
        send("STOP\n");check_stop_action();
    }
    reset();send("BENCH ON\nARM\nDRIVE F 60\n");running(WP_MOTOR_ALL,60);
    send("DRIVE F 61\n");check_stop_action();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    send("ARM\nDRIVE F 65\n");check_stop_action();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    send("ARM\nDRIVE L 60\n");driveReportLine=5;driveReportAction=99;
    telemetry_line("DRV L D60\n");telemetry_line("OUT FL D0\n");telemetry_line("OUT FR D60\n");
    telemetry_line("OUT RL D0\n");telemetry_line("OUT RR D60\n");
    send("STOP\n");check_stop_action();
    /* Inactive side EN or direction HIGH must still latch a hardware fault. */
    for(unsigned side=1;side<=2;++side) for(unsigned pinFault=0;pinFault<2;++pinFault) {
        reset();send("BENCH ON\nARM\n");send(commands[side]);running(WP_MOTOR_ALL,60);
        unsigned wheel=side==1?0:1;
        if(pinFault==0) MODULE_P02.forceHigh=1U<<(4+wheel);
        else MODULE_P33.forceHigh=1U<<(2*wheel);
        iteration();check_stop_action();assert(motor_gpio_fault_latched && wiredProtocol.reason==WP_HARDWARE_ERROR);
    }
    puts("PASS raised drive preset: 60/0 actual PWM with unset/saved calibration, strict upper bound, explicit ARM, STOP, applied telemetry");
}
int main(void) {
    storage_cases();
    radio_cases();
    auto_cases();
    calibration_cases();
    legacy_cases();
    raised_drive_cases();
    unsigned out[4];
    for(unsigned action=0;action<=4;++action) for(unsigned p=0;p<=100;++p) {
        int ok=Drive_Mix(action,p,15,out);
        if(action>DRIVE_RIGHT || p>60 || (action==DRIVE_STOP && p)) {
            assert(!ok);for(unsigned i=0;i<4;++i) assert(out[i]==0);
        } else {
            assert(ok);for(unsigned i=0;i<4;++i) assert(out[i]<=60);
        }
    }
    assert(!Drive_Mix(DRIVE_LEFT,50,3,out));
    assert(!Drive_Mix(DRIVE_FORWARD,50,16,out));
    assert(!Drive_Mix(DRIVE_FORWARD,50,0,out));
    assert(!Drive_Mix(DRIVE_RIGHT,~0U,15,out));
    const char *commands[]={"DRIVE F 50\n","DRIVE L 50\n","DRIVE R 50\n"};
    for(unsigned action=DRIVE_FORWARD;action<=DRIVE_RIGHT;++action) {
        const char *command=commands[action-1];
        reset();send(command);check_stop_action();assert(wiredProtocol.reason==WP_NOT_ARMED);
        send("ARM\n");check_stop_action();assert(wiredProtocol.reason==WP_BENCH_LOCKED);
        send(command);check_stop_action();assert(wiredProtocol.reason==WP_NOT_ARMED);
        send("BENCH ON\nARM\n");send(command);
        check_drive(action,action==DRIVE_LEFT?0:50,action==DRIVE_RIGHT?0:50);
        unsigned changes=directionChanges;
        send(command);assert(directionChanges==changes); /* Repeats do not remux PWM. */
        unsigned lease=wiredProtocol.last_command;
        ticks+=100;send("DRIVE\n");assert(wiredProtocol.last_command==lease);
        for(unsigned sensor=0;sensor<3;++sensor) for(unsigned fault=0;fault<3;++fault) {
            healthy();send("ARM\n");send(command);
            if(fault==0) sensor_can_valid[sensor]=0;
            if(fault==1) obstacle_state[sensor]=OM_UNKNOWN;
            if(fault==2) obstacle_state[sensor]=OM_NEAR;
            txFill=16;iteration();check_stop_action();
            assert(wiredProtocol.reason==(fault==2?WP_OBSTACLE:WP_SENSOR_NOT_READY));
            healthy();send(command);check_stop_action(); /* No restart on healthy data. */
        }
        for(unsigned fault=0;fault<3;++fault) {
            healthy();send("ARM\n");send(command);
            if(fault==0) can_bench_link_ok=0;
            if(fault==1) can_bench_ready=0;
            if(fault==2) can_bench_bus_off=1;
            iteration();check_stop_action();assert(wiredProtocol.reason==WP_CAN_ERROR);
            healthy();send(command);check_stop_action();
        }
        send("ARM\n");send(command);ticks+=1000;iteration();check_stop_action();
        assert(wiredProtocol.reason==WP_TIMEOUT);send(command);check_stop_action();
        send("ARM\n");send(command);WP_Fault(&wiredProtocol,WP_UART_ERROR);iteration();check_stop_action();
        send("\nARM\n");send(command);send("STOP\n");check_stop_action();
        send("ARM\n");send(command);send("BENCH OFF\n");check_stop_action();
        send("BENCH ON\n");send(command);check_stop_action();
        send("ARM\n");send(command);MODULE_P33.forceHigh=2;iteration();check_stop_action();
        assert(wiredProtocol.reason==WP_HARDWARE_ERROR);
    }
    reset();send("BENCH ON\nARM\nDRIVE F 50\n");check_drive(DRIVE_FORWARD,50,50);
    send("DRIVE L 50\n");check_drive(DRIVE_LEFT,0,50);
    send("DRIVE R 50\n");check_drive(DRIVE_RIGHT,50,0);
    send("PWM 25\n");running(WP_MOTOR_ALL,25);assert(drive_applied_action==DRIVE_FORWARD);
    for(unsigned i=0;i<4;++i) assert(compareDuty[i]==250 && drive_applied_duty[i]==25);
    send("MOTOR A\n");check_stop_action();send("ARM\nPWM 50\n");running(WP_MOTOR_A,50);
    for(unsigned i=0;i<4;++i) assert(drive_applied_duty[i]==(i==0?50:0));
    const char *bad[]={"DRIVE L 51\n","DRIVE R 25\n","DRIVE S 50\n","DRIVE F 050\n","DRIVE L 50x\n"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);++i) {
        send("ARM\nDRIVE F 50\n");send(bad[i]);check_stop_action();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    }
    send("ARM\nDRIVE L 50\n");
    driveReportLine=5;driveReportAction=99;
    txFill=16;Drive_Report();assert(driveReportLine==0); /* Full FIFO retains snapshot. */
    telemetry_line("DRV L D50\n");
    WP_Stop(&wiredProtocol,WP_TIMEOUT);pwm_test_request_percent=0;drive_request_action=DRIVE_STOP;PwmTest_ApplyRequest();
    telemetry_line("OUT FL D0\n");telemetry_line("OUT FR D50\n");
    telemetry_line("OUT RL D0\n");telemetry_line("OUT RR D50\n");
    telemetry_line("DRV S D0\n");
    telemetry_line("OUT FL D0\n");telemetry_line("OUT FR D0\n");
    telemetry_line("OUT RL D0\n");telemetry_line("OUT RR D0\n");
    ++wiredProtocol.drive_status_count;telemetry_line("DRV S D0\n");
    puts("PASS current drive: F/L/R wheel mixing, legacy selections, STOP and every safety gate, no rearm, malformed commands, bounded coherent applied telemetry");
    return 0;
}
