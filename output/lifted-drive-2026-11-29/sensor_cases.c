    /* Real CAN RX -> obstacle -> bench gate -> serial command path. */
    memset(sensorCanRx,0,sizeof(sensorCanRx));memset(obstacleState,0,sizeof(obstacleState));
    WP_Init(&wiredProtocol,1000,250);can_bench_ready=1;can_bench_bus_off=0;
    can_bench_link_ok=1;ticks=5000;
    const char *enable="BENCH ON\n";
    while(*enable) WP_Byte(&wiredProtocol,(unsigned char)*enable++,ticks);
    for(unsigned q=20;q<23;++q) {
        ticks+=100;incoming(0,q,400,400,1);incoming(1,q,640,640,1);incoming(2,q,705,705,1);
        SensorCan_Service();Obstacle_Service();BenchDrive_Service();
        assert(bench_drive_ready==(q==22));
    }
    const char *start="ARM\nPWM 50\n";
    while(*start) WP_Byte(&wiredProtocol,(unsigned char)*start++,ticks);
    BenchDrive_Service();assert(wiredProtocol.armed && wiredProtocol.duty==50);
    ticks+=499;SensorCan_Service();Obstacle_Service();BenchDrive_Service();assert(wiredProtocol.duty==50);
    ++ticks;SensorCan_Service();Obstacle_Service();BenchDrive_Service();
    assert(!wiredProtocol.armed && !wiredProtocol.duty && bench_drive_reason==WP_SENSOR_NOT_READY);
    /* Measurement recovery with continued heartbeat must NOT restart. */
    for(unsigned q=23;q<26;++q) {
        ticks+=100;incoming(0,q,400,400,1);incoming(1,q,640,640,1);incoming(2,q,705,705,1);
        SensorCan_Service();Obstacle_Service();BenchDrive_Service();
        assert(!wiredProtocol.armed && !wiredProtocol.duty);
    }
    assert(bench_drive_ready);
    start="PWM 50\n";while(*start) WP_Byte(&wiredProtocol,(unsigned char)*start++,ticks);
    BenchDrive_Service();assert(!wiredProtocol.duty);
    start="ARM\nPWM 50\n";while(*start) WP_Byte(&wiredProtocol,(unsigned char)*start++,ticks);
    BenchDrive_Service();assert(wiredProtocol.duty==50);
    incoming(1,26,836,836,1);SensorCan_Service();Obstacle_Service();BenchDrive_Service();
    assert(bench_drive_reason==WP_OBSTACLE && !wiredProtocol.armed && !wiredProtocol.duty);
    incoming(1,27,1000,1000,1);SensorCan_Service();Obstacle_Service();BenchDrive_Service();
    assert(obstacle_state[1]==OM_UNKNOWN && bench_drive_reason==WP_SENSOR_NOT_READY);
    can_bench_link_ok=0;SensorCan_Service();Obstacle_Service();BenchDrive_Service();
    assert(bench_drive_reason==WP_CAN_ERROR);
    puts("PASS actual CAN measurement/obstacle/gate pipeline: 500ms expiry, no rearm on fresh data, near and out-of-envelope stop, link loss");
