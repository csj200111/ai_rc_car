/* stdin/stdout transport for the actual firmware parser, safety loop and PWM mocks. */
int main(void) {
    char input[160],response[40],payload[16],*sep,*s;
    reset();routed("CAL FL 40 100\nCAL FR 40 100\nCAL RL 40 100\nCAL RR 45 100\nLINK RADIO\n",0);
    while(fgets(input,sizeof input,stdin)) {
        sep=strchr(input,'|');assert(sep);*sep=0;unsigned t=0;assert(sscanf(input,"%u",&t)==1);ticks=t;
        s=sep+1;
        if(!strcmp(s,"!BOOT\n") || !strcmp(s,"!WIRED_BUSY\n")) {
            reset();ticks=t;
            if(!strcmp(s,"!WIRED_BUSY\n")) routed("BENCH ON\nARM\nPWM 50\n",0);
            puts("NONE");fflush(stdout);continue;
        }
        unsigned previous=controlRouter.reply_count;
        if(!strcmp(s,"!SENSOR\n")) {obstacle_state[0]=OM_NEAR;sensor_can_filtered[0]=100;iteration();}
        else if(!strcmp(s,"!FRONT\n")) {sensor_can_filtered[0]=400;iteration();}
        else if(!strcmp(s,"!HEALTHY\n")) {healthy();iteration();}
        else if(!strcmp(s,"!POLL\n")) {iteration();}
        else routed(s,1);
        if(controlRouter.reply_count!=previous) {
            if(controlRouter.ready_reply) strcpy(payload,"READY");
            else RP_Status(payload,sizeof payload,&wiredProtocol,(unsigned)pwmTestApplied,(unsigned)drive_applied_action);
            assert(RP_Encode(response,controlRouter.epoch,controlRouter.reply_sequence,payload));fputs(response,stdout);
        } else puts("NONE");
        fflush(stdout);
    }
    return 0;
}
