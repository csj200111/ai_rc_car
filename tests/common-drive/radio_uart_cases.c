int main(void) {
    char frame[40],stream[120]={0},copy[40],*payload;uint32_t session;unsigned seq;
    CR_Init(&controlRouter);WP_Init(&wiredProtocol,1000,250);radioReady=TRUE;
    receive(&MODULE_ASCLIN0,"LINK RADIO\n");Wired_Service();assert(controlRouter.owner);
    MODULE_ASCLIN0.tn=16;Radio_LinkReport();assert(radioReportedLink==0);
    MODULE_ASCLIN0.tn=0;Radio_LinkReport();assert(!strcmp(MODULE_ASCLIN0.tx,"LINK R1 E0\n"));
    receive(&MODULE_ASCLIN1,"HELLO\n");Radio_Service();assert(controlRouter.active && controlRouter.ready_reply);
    MODULE_ASCLIN1.tn=16;Radio_Report();assert(radioTxOffset==0 && radioTxLength>16);
    for(unsigned i=0;i<4;++i){MODULE_ASCLIN1.tn=0;Radio_Report();if(MODULE_ASCLIN1.tn)strcat(stream,MODULE_ASCLIN1.tx);}
    assert(strlen(stream)==radioTxLength);strcpy(copy,stream);copy[strlen(copy)-1]=0;
    assert(RP_Decode(copy,&session,&seq,&payload) && !strcmp(payload,"READY") && seq==0);
    RP_Encode(frame,controlRouter.epoch,1,"BENCH ON");
    char a[12];memcpy(a,frame,11);a[11]=0;receive(&MODULE_ASCLIN1,a);Radio_Service();
    assert(!wiredProtocol.bench_enabled);receive(&MODULE_ASCLIN1,frame+11);Radio_Service();assert(wiredProtocol.bench_enabled);
    RP_Encode(frame,controlRouter.epoch,2,"ARM");receive(&MODULE_ASCLIN1,frame);Radio_Service();assert(wiredProtocol.armed);
    MODULE_ASCLIN0.FLAGS.B.FE=1;Wired_Service();assert(wiredProtocol.armed && wired_frame_errors==1 && wired_uart_errors==1);
    /* Unconnected/non-owner USB noise cannot renew or cancel the radio lease. */
    MODULE_ASCLIN1.FLAGS.B.RFO=1;Radio_Service();assert(!wiredProtocol.armed && !controlRouter.active && radio_uart_errors==1);
    assert(wiredProtocol.reason==WP_UART_ERROR && !MODULE_ASCLIN1.FLAGS.U);
    receive(&MODULE_ASCLIN1,"\nHELLO\n");Radio_Service();assert(controlRouter.active);
    RP_Encode(frame,controlRouter.epoch,1,"BENCH ON");receive(&MODULE_ASCLIN1,frame);Radio_Service();
    RP_Encode(frame,controlRouter.epoch,2,"ARM");receive(&MODULE_ASCLIN1,frame);Radio_Service();
    RP_Encode(frame,controlRouter.epoch,3,"DRIVE F 50");receive(&MODULE_ASCLIN1,frame);Radio_Service();
    if(IfxAsclin_getRxFifoFillLevel(&MODULE_ASCLIN1)) Radio_Service();
    assert(wiredProtocol.duty==50);pwmTestApplied=50;
    /* TX congestion must not delay lease expiry or session revocation. */
    MODULE_ASCLIN1.tn=16;clockTicks=1000;Radio_Service();CR_Observe(&controlRouter,&wiredProtocol);Radio_Report();
    assert(wiredProtocol.reason==WP_TIMEOUT && !wiredProtocol.armed && !controlRouter.active);
    receive(&MODULE_ASCLIN0,"\nLINK USB\n");Wired_Service();assert(!controlRouter.owner && !wiredProtocol.bench_enabled);
    radioReady=FALSE;receive(&MODULE_ASCLIN0,"LINK RADIO\n");Wired_Service();assert(!controlRouter.owner && wiredProtocol.reason==WP_BAD_COMMAND);
    /* The real FIFO reporter must frame the new applied automatic action. */
    radioReady=TRUE;wiredProtocol.auto_mode=1;wiredProtocol.armed=1;wiredProtocol.reason=WP_OK;
    pwmTestApplied=60;drive_applied_action=DRIVE_LEFT;controlRouter.ready_reply=0;
    ++controlRouter.reply_count;radioTxOffset=radioTxLength=0;stream[0]=0;
    for(unsigned i=0;i<4;++i){MODULE_ASCLIN1.tn=0;Radio_Report();if(MODULE_ASCLIN1.tn)strcat(stream,MODULE_ASCLIN1.tx);}
    strcpy(copy,stream);copy[strlen(copy)-1]=0;
    assert(RP_Decode(copy,&session,&seq,&payload) && !strcmp(payload,"AL D60 A1 E0"));
    puts("PASS actual UART service/report bodies: fragmented RX, 32-byte budget, error snapshot/flush, owner isolation, FIFO-sized TX chunks, link status, timeout despite full TX, init failure refuses radio");
    return 0;
}
