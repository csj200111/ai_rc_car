#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "CanBenchProtocol.h"
#include "WiredProtocol.h"
typedef uint32_t uint32;
typedef int boolean;
typedef int IfxMultican_MsgObjId;
typedef int IfxMultican_Can_MsgObj;
typedef struct { unsigned extendedFrame,matchingId,messageLen; } Control;
typedef struct { unsigned acceptanceMask,frame,messageId; int msgObjId; Control control; } IfxMultican_Can_MsgObjConfig;
typedef struct { uint32 id,data[2]; unsigned lengthCode; } IfxMultican_Message;
typedef unsigned IfxMultican_Status;
enum { FALSE=0, TRUE=1, IfxMultican_Frame_receive=0, IfxMultican_DataLengthCode_8=8,
       IfxMultican_DataLengthCode_0=0, IfxMultican_Status_ok=0, IfxMultican_Status_newData=256 };
static uint32 ticks,tc275_stm_hz=1000,can_bench_link_ok;
static int MODULE_STM0,MODULE_ASCLIN0,canBenchNode,wiredReady=1;
static WiredProtocol wiredProtocol;
static unsigned have[5],readStatus[5],txFill;
static IfxMultican_Message frames[5];
static char uartText[17];
static void IfxMultican_Can_MsgObj_initConfig(IfxMultican_Can_MsgObjConfig *c,int *n) { (void)n; memset(c,0,sizeof(*c)); }
static unsigned IfxMultican_Can_MsgObj_init(int *o,const IfxMultican_Can_MsgObjConfig *c)
{ assert(c->msgObjId>=2 && c->msgObjId<=4 && c->messageId==0x330U+(unsigned)c->msgObjId-2 && c->acceptanceMask==0x7FFU && c->control.matchingId && !c->control.extendedFrame); *o=c->msgObjId; return 0; }
static int IfxMultican_Can_MsgObj_isRxPending(int *o) { return have[*o]; }
static void IfxMultican_Message_init(IfxMultican_Message *m,uint32 id,uint32 lo,uint32 hi,unsigned len)
{ *m=(IfxMultican_Message){id,{lo,hi},len}; }
static unsigned IfxMultican_Can_MsgObj_readMessage(int *o,IfxMultican_Message *m)
{ assert(have[*o]); have[*o]=0; *m=frames[*o]; return readStatus[*o]; }
static uint32 IfxStm_getLower(int *p) { (void)p; return ticks; }
static unsigned IfxAsclin_getTxFifoFillLevel(int *p) { (void)p; return txFill; }
static void IfxAsclin_writeTxData(int *p,uint32 b) { (void)p; assert(txFill<16); uartText[txFill++]=(char)b; uartText[txFill]=0; }
#include "SensorCanTc275.h"
#include "ObstacleTc275.h"
static uint32 can_bench_ready,can_bench_bus_off,motor_gpio_fault_latched,tc275_sync_timeout;
static int pwmTestReady=1,wiredReplyPending;
#include "BenchDriveTc275.h"
static void incoming(unsigned c, unsigned q, unsigned raw, unsigned filtered, unsigned status)
{
    SensorCanTx s={0}; uint8_t d[8];
    s.sequence=(uint16_t)q; s.raw=(uint16_t)raw; s.filtered=(uint16_t)filtered;
    s.status=status; s.ready=status==1;
    SC_Encode(&s,d); IfxMultican_Message_init(&frames[c+2],SC_BASE_ID+c,CB_Pack(d),CB_Pack(d+4),8);
    have[c+2]=1; readStatus[c+2]=256;
}
int main(void)
{
    assert(SensorCan_InitRx());
    for(unsigned c=0;c<3;++c) incoming(c,100,300+c,300+c,1);
    SensorCan_Service(); /* No heartbeat: drain/discard sensor buffers. */
    for(unsigned c=0;c<3;++c) assert(!have[c+2] && !sensor_can_valid[c] && sensor_can_reason[c]==SC_LINK_DOWN);
    can_bench_link_ok=1; SensorCan_Service(); assert(sensor_can_reason[0]==SC_NOT_SEEN);
    for(unsigned c=0;c<3;++c) incoming(c,101,300+c,300+c,1);
    ticks=100; SensorCan_Service();
    for(unsigned c=0;c<3;++c) assert(sensor_can_valid[c] && sensor_can_raw[c]==300+c && sensor_can_rx_count[c]==1);
    ++wiredProtocol.sensor_status_count;
    txFill=16; SensorCan_Report(); assert(sensorCanReportLine==0);
    const char *expected[]={"US R300 F300\n","US S1 V1 E0\n","US Q101\n","IL R301 F301\n","IL S1 V1 E0\n","IL Q101\n","IR R302 F302\n","IR S1 V1 E0\n","IR Q101\n"};
    /* Snapshot remains internally consistent as new measurements arrive. */
    incoming(0,102,350,330,1); SensorCan_Service();
    for(unsigned line=0;line<9;++line) { txFill=0; uartText[0]=0; SensorCan_Report(); assert(!strcmp(uartText,expected[line])); }
    txFill=0; SensorCan_Report(); assert(!txFill);
    ticks=600; SensorCan_Service(); /* CAN remains healthy, measurements expire. */
    assert(can_bench_link_ok && !sensor_can_valid[0] && sensor_can_reason[0]==SC_STALE && !sensor_can_raw[0]);
    incoming(0,102,350,330,1); SensorCan_Service(); assert(sensor_can_reason[0]==SC_STALE);
    incoming(1,102,0,0,3); SensorCan_Service();
    assert(sensor_can_reason[1]==SC_SENSOR_ERROR && sensor_can_status[1]==3 && !sensor_can_raw[1]);
    incoming(2,102,500,500,1); readStatus[4]=384; SensorCan_Service(); assert(sensor_can_reason[2]==SC_BAD_FRAME);
    can_bench_link_ok=0; SensorCan_Service();
    can_bench_link_ok=1; incoming(0,1,4000,4000,1); incoming(1,1,4095,4095,1); incoming(2,1,4095,4095,1); SensorCan_Service();
    assert(sensor_can_valid[0] && sensor_can_sequence[0]==1);
    ++wiredProtocol.sensor_status_count;
    for(unsigned line=0;line<9;++line) { txFill=0; SensorCan_Report(); assert(txFill>0 && txFill<16); }
    WP_Init(&wiredProtocol,1000,250); const char *q="SENSORS\n";
    while(*q) WP_Byte(&wiredProtocol,(unsigned char)*q++,200);
    assert(wiredProtocol.sensor_status_count==1 && !wiredProtocol.armed && wiredProtocol.last_command==0);
    puts("PASS TC275 sensor RX/config/report: three IDs, link/reset gating, independent freshness, error masking, coherent snapshot, UART capacity, query does not arm");

    memset(sensorCanRx,0,sizeof(sensorCanRx));
    ticks=1000; can_bench_link_ok=1;
    for(unsigned q=10;q<13;++q) {
        ticks+=100;
        incoming(0,q,400,400,1); incoming(1,q,640,640,1); incoming(2,q,705,705,1);
        SensorCan_Service(); Obstacle_Service();
    }
    for(unsigned c=0;c<3;++c) assert(obstacle_state[c]==OM_FAR);
    unsigned lease=wiredProtocol.last_command;
    const char *obs="OBSTACLE\n";
    while(*obs) WP_Byte(&wiredProtocol,(unsigned char)*obs++,ticks);
    assert(wiredProtocol.obstacle_status_count==1 && !wiredProtocol.armed && !wiredProtocol.duty && wiredProtocol.last_command==lease);
    txFill=16; Obstacle_Report(); assert(obstacleReportLine==0);
    incoming(0,13,150,150,1); incoming(1,13,837,837,1); incoming(2,13,951,951,1);
    SensorCan_Service(); Obstacle_Service();
    for(unsigned c=0;c<3;++c) assert(obstacle_state[c]==OM_NEAR);
    /* Pending report is the original coherent FAR snapshot despite new NEAR data. */
    const char *farReport[]={"OBS US F E0\n","OBS IL F E0\n","OBS IR F E0\n"};
    for(unsigned c=0;c<3;++c) { txFill=0; Obstacle_Report(); assert(!strcmp(uartText,farReport[c])); }
    ticks+=500; SensorCan_Service(); Obstacle_Service();
    for(unsigned c=0;c<3;++c) assert(obstacle_state[c]==OM_UNKNOWN && obstacle_reason[c]==OM_SENSOR);
    incoming(0,14,400,400,1); SensorCan_Service(); Obstacle_Service();
    for(unsigned i=0;i<1000;++i) Obstacle_Service();
    assert(obstacle_state[0]==OM_UNKNOWN && obstacleState[0].farCount==1);
    for(unsigned q=15;q<17;++q) { incoming(0,q,400,400,1); SensorCan_Service(); Obstacle_Service(); }
    assert(obstacle_state[0]==OM_FAR && obstacle_state[1]==OM_UNKNOWN);
    incoming(0,17,0,0,3); SensorCan_Service(); Obstacle_Service(); assert(obstacle_state[0]==OM_UNKNOWN);
    can_bench_link_ok=0; SensorCan_Service(); Obstacle_Service();
    for(unsigned c=0;c<3;++c) assert(obstacle_state[c]==OM_UNKNOWN);
    can_bench_link_ok=1;
    for(unsigned q=1;q<4;++q) { incoming(0,q,400,400,1); SensorCan_Service(); Obstacle_Service(); }
    assert(obstacle_state[0]==OM_FAR);
    ++wiredProtocol.obstacle_status_count;
    const char *mixed[]={"OBS US F E0\n","OBS IL U E1\n","OBS IR U E1\n"};
    for(unsigned c=0;c<3;++c) { txFill=5; Obstacle_Report(); assert(txFill==5); txFill=0; Obstacle_Report(); assert(!strcmp(uartText,mixed[c])); }
    puts("PASS actual sensor-to-obstacle service: stale/error/link loss/reset, independent recovery, query without ARM/lease, coherent report and FIFO bound");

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

    return 0;
}
