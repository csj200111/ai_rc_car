static void ai_clear(void) {
    healthy();sensor_can_filtered[0]=2000;sensor_can_filtered[1]=250;sensor_can_filtered[2]=250;
}
static void ai_start(void) {
    reset();ai_clear();
    send("BENCH ON\nAUTO ON\nAUTO START\n");
    assert(wiredProtocol.armed && wiredProtocol.auto_active && !anyActive());
    assert(ai_mode==2U);
    assert(ai_requested_action==DRIVE_FORWARD);
    ticks=150;iteration();running(WP_MOTOR_ALL,60);
}
int main(void) {
    AvoidanceInput in={{2000,250,250},{1,1,1},{OM_FAR,OM_FAR,OM_FAR},{0,0,0}};
    AvoidanceState state={0};AvoidanceDecision d;
    /* The controller owns the cadence, each intermediate loop still guards. */
    ai_start();unsigned int calls=ai_inference_count;
    ticks=223;iteration();assert(ai_inference_count==calls);
    ticks=224;iteration();assert(ai_inference_count==calls+1);
    unsigned int lease=wiredProtocol.last_command;
    ticks=448;iteration();assert(wiredProtocol.last_command==lease);
    send("STOP\n");stopped();ai_clear();iteration();stopped();
    for(unsigned int fault=0;fault<15;++fault) {
        ai_start();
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
        else tc275_stm_hz=0;
        iteration();stopped();assert(!wiredProtocol.auto_active);
        ai_clear();tc275_stm_hz=1000;iteration();stopped();send("AUTO KEEP\n");stopped();
    }
    /* New generation resets the held decision and starts a new settling period. */
    ai_start();ticks=200;send("STOP\nAUTO START\n");assert(!anyActive());
    ticks=349;iteration();assert(!anyActive());ticks=350;iteration();running(WP_MOTOR_ALL,60);
    /* A forward request at 40 cm falls back to a guarded turn, after settling. */
    memset(&state,0,sizeof state);in.value[0]=400;
    d=AI_Step(&state,&in,DRIVE_FORWARD,0,150,5000);
    assert(d.action==DRIVE_STOP && d.reason==AP_OK);
    d=AI_Step(&state,&in,DRIVE_FORWARD,150,150,5000);
    assert(d.action==DRIVE_RIGHT && d.reason==AP_OK && AP_Guard(&in,d.action)==AP_OK);
    d=AI_Step(&state,&in,DRIVE_FORWARD,5000,150,5000);
    assert(d.action==DRIVE_STOP && d.reason==AP_TURN_LIMIT);
    /* Blocked left direction may use free right; no turn into occupied side. */
    memset(&state,0,sizeof state);in.state[1]=OM_NEAR;
    d=AI_Step(&state,&in,DRIVE_LEFT,0,150,5000);
    assert(d.action==DRIVE_STOP && d.reason==AP_OK);
    d=AI_Step(&state,&in,DRIVE_LEFT,150,150,5000);
    assert(d.action==DRIVE_RIGHT && d.reason==AP_OK);
    /* Model STOP is never promoted to motion. */
    memset(&state,0,sizeof state);
    d=AI_Step(&state,&in,DRIVE_STOP,0,150,5000);
    assert(d.action==DRIVE_STOP && d.reason==AP_OK);
    /* Global blocks still terminate, regardless of which motion was requested. */
    for(unsigned int a=1;a<=3;++a) {
        in.state[1]=in.state[2]=OM_FAR;in.value[0]=100;
        d=AI_Step(&state,&in,a,0,150,5000);assert(d.action==0 && d.reason==AP_BLOCKED);
        in.value[0]=400;in.state[1]=in.state[2]=OM_NEAR;
        d=AI_Step(&state,&in,a,0,150,5000);assert(d.action==0 && d.reason==AP_BLOCKED);
        in.state[1]=in.state[2]=OM_FAR;in.valid[1]=0;
        d=AI_Step(&state,&in,a,0,150,5000);assert(d.action==0 && d.reason==AP_SENSOR);
        in.valid[1]=1;
    }
    /* AUTO hard stop is independent of the model's existing 20 cm NEAR bit. */
    in.state[0]=OM_NEAR;in.state[1]=in.state[2]=OM_FAR;
    for(unsigned mm=99;mm<=201;++mm) {
        in.value[0]=mm;
        assert(AP_Guard(&in,DRIVE_STOP)==(mm<=100?AP_BLOCKED:AP_OK));
        assert(AP_Guard(&in,DRIVE_LEFT)==(mm<=100?AP_BLOCKED:AP_OK));
        assert(AP_Guard(&in,DRIVE_FORWARD)==AP_BLOCKED);
    }
    /* Narrow corridor: forward beyond 45 cm, never turn into a near side.
     * A model turn falls back to forward; model STOP remains STOP. */
    in.state[0]=OM_FAR;in.state[1]=in.state[2]=OM_NEAR;
    in.value[1]=800;in.value[2]=900;
    for(unsigned mm=450;mm<=451;++mm) {
        in.value[0]=mm;
        assert(AP_Guard(&in,DRIVE_FORWARD)==(mm==450?AP_BLOCKED:AP_OK));
        assert(AP_Guard(&in,DRIVE_LEFT)==AP_BLOCKED);
        assert(AP_Guard(&in,DRIVE_RIGHT)==AP_BLOCKED);
    }
    memset(&state,0,sizeof state);
    d=AI_Step(&state,&in,DRIVE_LEFT,0,150,5000);assert(d.action==DRIVE_STOP && d.reason==AP_OK);
    d=AI_Step(&state,&in,DRIVE_LEFT,150,150,5000);assert(d.action==DRIVE_FORWARD && d.reason==AP_OK);
    d=AI_Step(&state,&in,DRIVE_STOP,160,150,5000);assert(d.action==DRIVE_STOP && d.reason==AP_OK);
    in.valid[2]=0;assert(AP_Guard(&in,DRIVE_FORWARD)==AP_SENSOR);in.valid[2]=1;
    /* Actual CPU0/PWM: corridor travel continues, but a blocked front stops. */
    ai_start();obstacle_state[1]=obstacle_state[2]=OM_NEAR;
    sensor_can_filtered[0]=700;sensor_can_filtered[1]=800;sensor_can_filtered[2]=900;
    ticks=160;iteration();assert(wiredProtocol.auto_active && drive_applied_action==DRIVE_FORWARD);
    sensor_can_filtered[0]=450;ticks=170;iteration();stopped();assert(wiredProtocol.reason==WP_OBSTACLE);
    /* Actual CPU0: old NEAR threshold permits fallback; exact 10 cm disarms. */
    ai_start();obstacle_state[0]=OM_NEAR;sensor_can_filtered[0]=150;
    ticks=160;iteration();assert(wiredProtocol.armed && wiredProtocol.auto_active && auto_drive_reason==AP_OK);
    sensor_can_filtered[0]=100;ticks=170;iteration();stopped();assert(wiredProtocol.reason==WP_OBSTACLE);
    ai_clear();ticks=180;iteration();stopped();assert(!wiredProtocol.auto_active);
    /* The longer turn budget still stops exactly at five seconds. */
    in.value[0]=400;in.value[1]=in.value[2]=250;
    in.state[0]=in.state[1]=in.state[2]=OM_FAR;memset(&state,0,sizeof state);
    d=AI_Step(&state,&in,DRIVE_RIGHT,0,150,AP_TURN_LIMIT_MS);
    d=AI_Step(&state,&in,DRIVE_RIGHT,4999,150,AP_TURN_LIMIT_MS);assert(d.action==DRIVE_RIGHT && d.reason==AP_OK);
    d=AI_Step(&state,&in,DRIVE_RIGHT,5000,150,AP_TURN_LIMIT_MS);assert(d.action==DRIVE_STOP && d.reason==AP_TURN_LIMIT);
    /* Actual CPU0/PWM: approach 40 cm between model decisions, settle, turn,
     * then report clearance and resume forward. Lease is not refreshed by policy. */
    ai_start();unsigned int approachLease=wiredProtocol.last_command;
    sensor_can_filtered[0]=400;ticks=160;iteration();
    assert(wiredProtocol.armed && wiredProtocol.auto_active && !anyActive());
    assert(auto_drive_reason==AP_OK && autoDriveState.target==DRIVE_RIGHT);
    ticks=310;iteration();
    assert(wiredProtocol.armed && drive_applied_action==DRIVE_RIGHT);
    assert(wiredProtocol.last_command==approachLease);
    sensor_can_filtered[0]=600;sensor_can_filtered[1]=300;sensor_can_filtered[2]=400;
    ticks=550;iteration();ticks=750;iteration();
    assert(wiredProtocol.armed && wiredProtocol.auto_active && drive_applied_action==DRIVE_FORWARD);
    assert(wiredProtocol.last_command==approachLease);
    /* Starting with the obstacle already at 40 cm also keeps the session alive. */
    reset();ai_clear();sensor_can_filtered[0]=400;
    send("BENCH ON\nAUTO ON\nAUTO START\n");
    assert(wiredProtocol.armed && wiredProtocol.auto_active && auto_drive_reason==AP_OK);
    ticks=150;iteration();
    assert(drive_applied_action==DRIVE_LEFT || drive_applied_action==DRIVE_RIGHT);
    in.value[0]=2000;
    in.state[1]=in.state[2]=OM_FAR;memset(&state,0,sizeof state);
    d=AI_Step(&state,&in,2,UINT32_MAX-100,150,5000);assert(d.action==0);
    d=AI_Step(&state,&in,2,49,150,5000);assert(d.action==2);
    d=AI_Step(&state,&in,3,4899,150,5000);assert(d.action==0 && d.reason==AP_TURN_LIMIT);
    d=AI_Step(&state,&in,4,5000,150,5000);assert(d.action==0 && d.reason==AP_BLOCKED);
    puts("PASS AI active: real main loop/PWM, decision cadence, lease, sensor/CAN/UART/GPIO faults, no restart, generation reset, 10cm AUTO stop, 45cm corridor boundary, five-second turn budget, fallback and clock wrap");
    return 0;
}
