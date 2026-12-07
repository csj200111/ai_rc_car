static void send(const char *s) {
    while(*s) WP_Byte(&wiredProtocol,(unsigned char)*s++,ticks);
    txFill=0; iteration();
}
static void stopped(void) {
    assert(!anyActive() && !pwmTestApplied && !pwm_test_applied_percent);
    assert(!wiredProtocol.armed && !wiredProtocol.duty);
    assert(MODULE_P02.value==0 && MODULE_P33.value==0);
}
static void healthy(void) {
    sensor_can_filtered[0]=700;sensor_can_filtered[1]=400;sensor_can_filtered[2]=500;
    can_bench_ready=can_bench_link_ok=1; can_bench_bus_off=0;
    for(unsigned c=0;c<3;++c) {sensor_can_valid[c]=1;obstacle_state[c]=OM_FAR;obstacle_reason[c]=OM_OK;}
}
static void reset(void) {
    CR_Init(&controlRouter);
    PwmTest_Stop(); MODULE_P02=(Ifx_P){0}; MODULE_P33=(Ifx_P){0};
    motor_gpio_fault_latched=0;tc275_sync_timeout=FALSE;pwm_test_error=0;
    ticks=0;tc275_stm_hz=1000;pwmTestReady=TRUE;pwmTestPeriod=1000;wiredReady=TRUE;txFill=0;
    healthy(); WP_Init(&wiredProtocol,1000,250);iteration();stopped();
    assert(!wiredProtocol.bench_enabled && !bench_drive_ready);
}
static void running(unsigned m,unsigned duty) {
    static const unsigned masks[]={1,2,3,4,8,12,15};
    assert(wiredProtocol.armed && wiredProtocol.duty==duty && bench_drive_ready);
    assert(pwmTestApplied==duty && pwmTestMotor==m);
    unsigned mask=masks[m];
    if(wiredProtocol.action==DRIVE_LEFT) mask &= 10U;
    if(wiredProtocol.action==DRIVE_RIGHT) mask &= 5U;
    for(unsigned c=0;c<4;++c) {
        assert(!!active(c)==!!(mask&(1U<<c)));
        if(!(mask&(1U<<c))) {
            assert(!muxPwm[c] && !channelEnabled[c] && !outputEnabled[c]);
            assert(!(MODULE_P02.value & (1U<<(4+c))));
            assert(!(MODULE_P33.value & (3U<<(2*c))));
        }
    }
}
static int legacy_cases(void) {
    const char *selects[]={"MOTOR A\n","MOTOR B\n","MOTOR AB\n","MOTOR RL\n","MOTOR RR\n","MOTOR RB\n","MOTOR ALL\n"};
    for(unsigned m=0;m<7;++m) {
        reset();send(selects[m]);
        send("ARM\nPWM 50\n");stopped();assert(wiredProtocol.reason==WP_BENCH_LOCKED);
        send("BENCH ON\n");stopped();assert(bench_drive_ready);
        send("PWM 50\n");stopped();
        send("ARM\nPWM 25\n");running(m,25);
        send("PWM 50\n");running(m,50);
        send("STOP\n");stopped();send("PWM 50\n");stopped();
        send("ARM\nPWM 50\n");running(m,50);
        send("BENCH OFF\n");stopped();assert(!bench_drive_ready);
        send("BENCH ON\nPWM 50\n");stopped(); /* Mode enable never arms. */
        for(unsigned c=0;c<3;++c) {
            for(unsigned kind=0;kind<3;++kind) {
                healthy();send("ARM\nPWM 50\n");running(m,50);
                if(kind==0) sensor_can_valid[c]=0;
                if(kind==1) obstacle_state[c]=OM_UNKNOWN;
                if(kind==2) obstacle_state[c]=OM_NEAR;
                txFill=16;iteration();stopped();
                assert(wiredProtocol.reason==(kind==2?WP_OBSTACLE:WP_SENSOR_NOT_READY));
                healthy();iteration();stopped(); /* Recovery alone cannot rearm. */
                send("STATUS\nOBSTACLE\nSENSORS\nPWM 50\n");stopped();
                send("ARM\nPWM 50\n");running(m,50);
            }
        }
        for(unsigned kind=0;kind<3;++kind) {
            healthy();send("ARM\nPWM 50\n");running(m,50);
            if(kind==0) can_bench_ready=0;
            if(kind==1) can_bench_link_ok=0;
            if(kind==2) can_bench_bus_off=1;
            iteration();stopped();assert(wiredProtocol.reason==WP_CAN_ERROR);
            healthy();send("PWM 50\n");stopped();
        }
        send("ARM\nPWM 50\n");running(m,50);
        ticks+=1000;iteration();stopped();assert(wiredProtocol.reason==WP_TIMEOUT);
        send("PWM 50\n");stopped();send("ARM\nPWM 50\n");running(m,50);
        WP_Fault(&wiredProtocol,WP_UART_ERROR);iteration();stopped();
        send("\nPWM 50\n");stopped();send("ARM\nPWM 50\n");running(m,50);
        send("PWM 99\n");stopped();
        send("ARM\nPWM 50\n");running(m,50);
        send(selects[m]);stopped();
        send("ARM\nPWM 50\n");running(m,50);
        MODULE_P33.forceHigh=2U;iteration();stopped();assert(motor_gpio_fault_latched);
        MODULE_P33.forceHigh=0;send("ARM\nPWM 50\n");stopped();
        assert(wiredProtocol.reason==WP_HARDWARE_ERROR);
        reset();send("BENCH ON\n");send(selects[m]);send("ARM\nPWM 50\n");
        tc275_sync_timeout=TRUE;iteration();stopped();
        reset();send("BENCH ON\n");send(selects[m]);send("ARM\nPWM 50\n");
        wiredReady=FALSE;iteration();stopped();
    }
    reset();send("BENCH ON\n");
    txFill=0;BenchDrive_Report(); /* Force a fresh query for exact report check. */
    ++wiredProtocol.status_count;txFill=0;BenchDrive_Report();assert(!strcmp(txText,"GATE B1 R1 E0\n"));
    obstacle_state[1]=OM_NEAR;BenchDrive_Service();
    txFill=16;BenchDrive_Report();assert(txFill==16);
    txFill=0;BenchDrive_Report();assert(!strcmp(txText,"GATE B1 R0 E9\n"));
    reset();send("BENCH ON\n");ticks=UINT32_MAX-500;send("ARM\nPWM 50\n");
    ticks=499;iteration();stopped();assert(wiredProtocol.reason==WP_TIMEOUT);
    puts("PASS actual motor loop: 7 selections/25+50%, default lock, explicit mode+ARM, each sensor N/U/invalid stop, CAN/init/bus-off stop, STOP/UART/timeout/hardware stop, no automatic restart, FIFO and tick wrap");
    return 0;
}
