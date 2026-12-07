from pathlib import Path
import subprocess

out = Path(__file__).resolve().parent
source = (out / 'CanBenchTc275.h').read_text(encoding='utf-8')
source = source.replace('#include "Multican/Can/IfxMultican_Can.h"', '')
start = source.index('static void CanBench_Init(void)')
end = source.index('static void CanBench_Service(void)')
source = source[:start] + source[end:]
stub = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "WiredProtocol.h"
typedef uint32_t uint32;
typedef int IfxMultican_Can;
typedef struct { struct { struct { unsigned TEC,REC; } B; } ECNT;
                 struct { struct { unsigned BOFF; } B; } SR; } NodeRegs;
typedef struct { NodeRegs *node; } IfxMultican_Can_Node;
typedef int IfxMultican_Can_MsgObj;
typedef unsigned IfxMultican_Status;
typedef struct { uint32 id, data[2]; unsigned lengthCode; } IfxMultican_Message;
enum { TRUE=1, IfxMultican_DataLengthCode_0=0, IfxMultican_DataLengthCode_8=8,
       IfxMultican_Status_ok=0, IfxMultican_Status_newData=256 };
static unsigned ticks, haveRx, sends, readStatus=256, sendStatus, standby;
static unsigned txFill;
static char uartText[17];
static int MODULE_STM0, MODULE_P20, MODULE_ASCLIN0;
static WiredProtocol wiredProtocol;
static int wiredReady=1, wiredReplyPending;
static IfxMultican_Message nextRx, lastAck;
static uint32 IfxStm_getLower(int *p) { (void)p; return ticks; }
static void IfxPort_setPinHigh(int *p, unsigned pin) { (void)p; assert(pin==6); standby=1; }
static int IfxMultican_Can_MsgObj_isRxPending(IfxMultican_Can_MsgObj *p) { (void)p; return haveRx; }
static void IfxMultican_Message_init(IfxMultican_Message *p,uint32 id,uint32 lo,uint32 hi,unsigned len)
{ *p=(IfxMultican_Message){id,{lo,hi},len}; }
static unsigned IfxMultican_Can_MsgObj_readMessage(IfxMultican_Can_MsgObj *p,IfxMultican_Message *m)
{ (void)p; assert(haveRx); *m=nextRx; haveRx=0; return readStatus; }
static unsigned IfxMultican_Can_MsgObj_sendMessage(IfxMultican_Can_MsgObj *p,IfxMultican_Message *m)
{ (void)p; ++sends; lastAck=*m; return sendStatus; }
static unsigned IfxAsclin_getTxFifoFillLevel(int *p) { (void)p; return txFill; }
static void IfxAsclin_writeTxData(int *p,uint32 c)
{ (void)p; assert(txFill<16); uartText[txFill++]=(char)c; uartText[txFill]=0; }
'''
tests = r'''
static NodeRegs regs;
static void incoming(unsigned sequence,unsigned boot) {
    uint8_t d[8]; CB_Encode(d,sequence,boot);
    IfxMultican_Message_init(&nextRx,CB_HEARTBEAT_ID,CB_Pack(d),CB_Pack(d+4),8); haveRx=1;
}
int main(void) {
    CB_Init(&canBenchWatch,500); can_bench_ready=1; canBenchNode.node=&regs;
    WP_Init(&wiredProtocol,1000,250);
    for (unsigned i=0;i<5;++i) {
        ticks=i*100; incoming(i,i<3); CanBench_Service();
        assert(sends==i+1 && can_bench_rx_count==i+1);
        assert(!!can_bench_link_ok==(i>=4));
        assert(lastAck.id==CB_ACK_ID && lastAck.lengthCode==8);
        assert(lastAck.data[0]==nextRx.data[0] && lastAck.data[1]==nextRx.data[1]);
    }
    CanBench_Report(); assert(!strcmp(uartText,"CAN L1 E0\n"));
    txFill=0; uartText[0]=0; CanBench_Report(); assert(txFill==0);
    ++wiredProtocol.status_count; txFill=16; CanBench_Report();
    txFill=0; CanBench_Report(); assert(!strcmp(uartText,"CAN L1 E0\n"));
    incoming(4,0); ticks=899; CanBench_Service(); assert(can_bench_link_ok && sends==5);
    ticks=900; CanBench_Service(); assert(!can_bench_link_ok && can_bench_reason==CB_STALE);
    incoming(5,0); CanBench_Service(); assert(!can_bench_link_ok);
    incoming(6,0); ticks=1000; CanBench_Service(); assert(can_bench_link_ok);
    incoming(7,0); nextRx.lengthCode=7; CanBench_Service();
    assert(!can_bench_link_ok && can_bench_reason==CB_BAD_FRAME && can_bench_bad_frames==1);
    incoming(8,0); readStatus=384; CanBench_Service();
    assert(can_bench_bad_frames==2); readStatus=256;
    incoming(9,0); sendStatus=32; CanBench_Service(); assert(can_bench_ack_dropped==1);
    sendStatus=0; incoming(10,0); CanBench_Service(); assert(can_bench_link_ok);
    incoming(0,1); CanBench_Service(); assert(!can_bench_link_ok && can_bench_reason==CB_PEER_BOOT);
    regs.ECNT.B.TEC=255; regs.ECNT.B.REC=12; regs.SR.B.BOFF=1; CanBench_Service();
    assert(can_bench_reason==CB_BUS_OFF && can_bench_tec==255 && can_bench_rec==12 && standby);
    regs.SR.B.BOFF=0; incoming(11,0); CanBench_Service(); assert(!can_bench_link_ok && haveRx);
    wiredProtocol.armed=1; wiredProtocol.duty=50; CanBench_EnforceStop();
    assert(!wiredProtocol.armed && !wiredProtocol.duty && wiredProtocol.reason==WP_CAN_ERROR && wiredReplyPending);
    puts("PASS actual TC275 CAN service/report: receive/echo, duplicates/expiry, bad/lost frames, TX busy, peer boot, bus-off latch, bounded UART retry");
    return 0;
}
'''
generated = out / 'test_tc_adapter_generated.c'
generated.write_text(stub+source+tests, encoding='utf-8')
exe = out / 'test_tc_adapter.exe'
subprocess.run([r'C:\msys64\ucrt64\bin\gcc.exe','-std=c99','-Wall','-Wextra','-Werror',
                '-Wno-unused-function','-Wno-unused-variable','-I',str(out),str(generated),'-o',str(exe)],check=True)
r = subprocess.run([str(exe)], capture_output=True, text=True)
print(r.stdout,end=''); print(r.stderr,end=''); r.check_returncode()
(out/'tc-adapter-test.log').write_text(r.stdout, encoding='utf-8')
