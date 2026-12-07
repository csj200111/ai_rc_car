static void auto_start(unsigned int action) {
    reset();
    if(action==DRIVE_LEFT) { obstacle_state[2]=OM_NEAR;sensor_can_filtered[2]=850; }
    if(action==DRIVE_RIGHT) { obstacle_state[1]=OM_NEAR;sensor_can_filtered[1]=750; }
    send("BENCH ON\nAUTO ON\nAUTO START\n");
    assert(wiredProtocol.auto_mode && wiredProtocol.auto_active && wiredProtocol.armed);
    assert(!anyActive() && !wiredProtocol.duty); /* Settling cannot energize a motor. */
    ticks+=150;iteration();running(WP_MOTOR_ALL,60);
    assert(drive_applied_action==action);
}
static void auto_cases(void) {
    AvoidanceInput in={{700,400,500},{1,1,1},{OM_FAR,OM_FAR,OM_FAR},{0,0,0}};
    AvoidanceState state={0};
    AvoidanceDecision d;
    char reply[16];
    for(unsigned l=0;l<3;++l) for(unsigned r=0;r<3;++r) {
        in.state[1]=l;in.state[2]=r;d=AP_Select(&in,DRIVE_STOP);
        if(l==OM_UNKNOWN || r==OM_UNKNOWN) assert(d.reason==AP_SENSOR && d.action==DRIVE_STOP);
        else if(l==OM_NEAR && r==OM_NEAR) assert(d.reason==AP_OK && d.action==DRIVE_FORWARD);
        else assert(d.reason==AP_OK && d.action==(l==OM_NEAR?DRIVE_RIGHT:r==OM_NEAR?DRIVE_LEFT:DRIVE_FORWARD));
    }
    in.state[1]=in.state[2]=OM_FAR;
    in.value[0]=450;d=AP_Select(&in,DRIVE_STOP);assert(d.action==DRIVE_LEFT);
    in.value[1]=600;in.value[2]=250;d=AP_Select(&in,DRIVE_STOP);assert(d.action==DRIVE_RIGHT);
    in.value[0]=549;d=AP_Select(&in,DRIVE_LEFT);assert(d.action==DRIVE_LEFT);
    in.value[0]=550;d=AP_Select(&in,DRIVE_LEFT);assert(d.action==DRIVE_FORWARD);
    in.value[0]=100;d=AP_Select(&in,DRIVE_STOP);assert(d.reason==AP_BLOCKED);
    in.value[0]=700;in.value[1]=199;d=AP_Select(&in,DRIVE_STOP);assert(d.reason==AP_SENSOR);
    in.value[1]=200;d=AP_Select(&in,DRIVE_STOP);assert(d.action==DRIVE_FORWARD);
    in.reason[1]=OM_RANGE;d=AP_Select(&in,DRIVE_STOP);assert(d.reason==AP_SENSOR);in.reason[1]=0;
    assert(AP_Guard(&in,99)==AP_BLOCKED);
    in.state[1]=OM_NEAR;assert(AP_Guard(&in,DRIVE_LEFT)==AP_BLOCKED);
    assert(AP_Guard(&in,DRIVE_RIGHT)==AP_OK);in.state[1]=OM_FAR;
    /* Unsigned clock wrap and exact transition/turn limits. */
    in.value[0]=400;d=AP_Step(&state,&in,UINT32_MAX-100,150,5000);assert(d.action==DRIVE_STOP);
    d=AP_Step(&state,&in,48,150,5000);assert(d.action==DRIVE_STOP);
    d=AP_Step(&state,&in,49,150,5000);assert(d.action==DRIVE_LEFT);
    d=AP_Step(&state,&in,4899,150,5000);assert(d.reason==AP_TURN_LIMIT && d.action==DRIVE_STOP);

    for(unsigned action=DRIVE_FORWARD;action<=DRIVE_RIGHT;++action) {
        auto_start(action);
        RP_Status(reply,sizeof reply,&wiredProtocol,pwmTestApplied,drive_applied_action);
        assert(reply[0]=='A' && reply[1]=="SFLR"[action]);
        unsigned lease=wiredProtocol.last_command;
        ticks+=100;send("STATUS\nDRIVE\nSENSORS\n");assert(wiredProtocol.last_command==lease);
        send("AUTO KEEP\n");assert(wiredProtocol.last_command==ticks);
        send("STOP\n");stopped();assert(!wiredProtocol.auto_active);
        healthy();iteration();stopped();send("AUTO KEEP\n");stopped();
    }
    /* Perception changes select new actions without a new manual drive command. */
    auto_start(DRIVE_FORWARD);sensor_can_filtered[0]=400;
    ticks=200;iteration();assert(!anyActive() && wiredProtocol.armed);
    ticks=349;iteration();assert(!anyActive());
    ticks=350;iteration();running(WP_MOTOR_ALL,60);assert(drive_applied_action==DRIVE_LEFT);
    sensor_can_filtered[0]=549;ticks=400;iteration();assert(drive_applied_action==DRIVE_LEFT);
    sensor_can_filtered[0]=550;ticks=450;iteration();assert(!anyActive());
    ticks=600;iteration();assert(drive_applied_action==DRIVE_FORWARD);running(WP_MOTOR_ALL,60);
    /* A left/right flip cannot reset the overall turn deadline. KEEP is only a lease. */
    auto_start(DRIVE_LEFT);
    for(unsigned t=200;t<5000;t+=200) {
        ticks=t;healthy();obstacle_state[(t/200)%2?1:2]=OM_NEAR;send("AUTO KEEP\n");
    }
    ticks=5000;send("AUTO KEEP\n");stopped();assert(auto_drive_reason==AP_TURN_LIMIT);

    for(unsigned action=DRIVE_FORWARD;action<=DRIVE_RIGHT;++action) for(unsigned fault=0;fault<16;++fault) {
        auto_start(action);
        if(fault<3) sensor_can_valid[fault]=0;
        else if(fault<6) obstacle_state[fault-3]=OM_UNKNOWN;
        else if(fault==6) {obstacle_state[0]=OM_NEAR;sensor_can_filtered[0]=100;}
        else if(fault==7) {obstacle_state[1]=obstacle_state[2]=OM_NEAR;sensor_can_filtered[0]=400;}
        else if(fault==8) can_bench_ready=0;
        else if(fault==9) can_bench_link_ok=0;
        else if(fault==10) can_bench_bus_off=1;
        else if(fault==11) ticks=1000;
        else if(fault==12) WP_Fault(&wiredProtocol,WP_UART_ERROR);
        else if(fault==13) MODULE_P33.forceHigh=2;
        else if(fault==14) send("BENCH OFF\n");
        else tc275_stm_hz=0;
        txFill=16;iteration();stopped();assert(!wiredProtocol.auto_active);
        healthy();iteration();stopped();send("AUTO KEEP\n");stopped();
    }
    /* Mode transitions require confirmed stop; manual packets cannot override AUTO. */
    const char *bad[]={"AUTO OFF\n","AUTO ON\n","AUTO START\n","ARM\n","DRIVE F 60\n","PWM 50\n"};
    for(unsigned i=0;i<sizeof bad/sizeof bad[0];++i) {
        auto_start(DRIVE_FORWARD);send(bad[i]);stopped();assert(wiredProtocol.reason==WP_BAD_COMMAND);
    }
    reset();send("AUTO START\n");stopped();send("AUTO ON\nAUTO START\n");stopped();
    reset();send("BENCH ON\nARM\nDRIVE F 60\nAUTO ON\n");stopped();assert(!wiredProtocol.auto_mode);
    /* Explicit STOP + START in one UART batch must start a new settling interval. */
    auto_start(DRIVE_FORWARD);ticks=200;send("STOP\nAUTO START\n");assert(!anyActive() && wiredProtocol.armed);
    ticks=350;iteration();running(WP_MOTOR_ALL,60);
    /* Radio ownership, HELLO reset and missing KEEP have the same stop semantics. */
    reset();routed("LINK RADIO\n",0);routed("HELLO\n",1);
    wireless("BENCH ON");wireless("AUTO ON");wireless("AUTO START");
    ticks=150;iteration();running(WP_MOTOR_ALL,60);
    routed("AUTO KEEP\n",0);assert(wiredProtocol.last_command==0); /* Non-owner cannot renew. */
    ticks=1000;iteration();stopped();assert(!controlRouter.active);
    healthy();routed("HELLO\n",1);stopped();assert(!wiredProtocol.auto_mode && !wiredProtocol.auto_active);
    wireless("AUTO KEEP");stopped();assert(!controlRouter.active);
    reset();
    puts("PASS B7 avoidance: policy boundaries, side guards, hysteresis, settling, turn budget/wrap, real PWM, all faults, modes, lease, no restart, radio ownership");
}
