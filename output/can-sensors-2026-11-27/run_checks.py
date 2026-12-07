from pathlib import Path
import subprocess

out=Path(__file__).resolve().parent
root=out.parents[1]
old=root/'output/tc275-can-bench-2026-11-24'
gcc=r'C:\msys64\ucrt64\bin\gcc.exe'
logs=[]
def run(args):
    r=subprocess.run(args,capture_output=True,text=True)
    print(r.stdout,end=''); print(r.stderr,end='')
    r.check_returncode(); logs.append(r.stdout+r.stderr)

common=[gcc,'-std=c99','-Wall','-Wextra','-Werror','-Wno-unused-function','-I',str(out)]
for name in ['test_sensors','test_tc']:
    run(common+[str(out/(name+'.c')),'-o',str(out/(name+'.exe'))])
    run([str(out/(name+'.exe'))])

# Exercise the existing real motor loop/stop paths with B3 sensor calls present.
(out/'test_protocol.c').write_bytes((old/'test_protocol.c').read_bytes())
motor=(old/'test_motor.py').read_text(encoding='utf-8')
motor=motor.replace('static void CanBench_Report(void) {}',
                    'static void CanBench_Report(void) {}\\nstatic void SensorCan_Service(void) {}\\nstatic void SensorCan_Report(void) {}')
(out/'test_motor.py').write_text(motor,encoding='utf-8')
run([r'C:\Python313\python.exe',str(out/'test_motor.py')])

# Keep real HAL/CMSIS declarations for the STM32 service test and syntax check.
stmflags=['-O1','-Wno-pointer-to-int-cast','-Wno-int-to-pointer-cast','-DSTM32F103xB','-DUSE_HAL_DRIVER',
          '-IC:/stm32/RC_Car_F103RB/Core/Inc',
          '-IC:/stm32/RC_Car_F103RB/Drivers/STM32F1xx_HAL_Driver/Inc',
          '-IC:/stm32/RC_Car_F103RB/Drivers/CMSIS/Device/ST/STM32F1xx/Include',
          '-IC:/stm32/RC_Car_F103RB/Drivers/CMSIS/Include']
run(common+stmflags+['-fsyntax-only',str(out/'stm32-main.c')])
stm=(old/'test_stm_adapter.c').read_text(encoding='utf-8')
stm=stm.replace('static unsigned int haveRx;', 'static unsigned int haveRx;\nstatic unsigned sensorSends[3];\nstatic uint8_t sensorData[3][8];')
stm=stm.replace('(void)h; assert(tx->StdId==CB_HEARTBEAT_ID',
'''(void)h;
    if (tx->StdId >= SC_BASE_ID && tx->StdId < SC_BASE_ID+SC_COUNT) {
        assert(freeMailboxes==3 && tx->DLC==8 && tx->IDE==CAN_ID_STD && tx->RTR==CAN_RTR_DATA);
        unsigned c=tx->StdId-SC_BASE_ID;
        ++sensorSends[c]; memcpy(sensorData[c],d,8); *mailbox=CAN_TX_MAILBOX0; freeMailboxes=2; return HAL_OK;
    }
    assert(tx->StdId==CB_HEARTBEAT_ID''')
stm=stm.replace('++sends; return HAL_OK;', '++sends; freeMailboxes=2; return HAL_OK;')
stm=stm.replace('memcpy(rxData,txData,8); haveRx=1;', 'memcpy(rxData,txData,8); haveRx=1; freeMailboxes=3;')
stm=stm.replace('haveRx=0; freeMailboxes=3; sends=0; aborts=0;',
'''haveRx=0; freeMailboxes=3; sends=0; aborts=0;
    memset(sensorCanTx,0,sizeof(sensorCanTx)); memset(sensorSends,0,sizeof(sensorSends));
    sensorCanNext=0;''')
stm=stm.replace('    puts("PASS STM32 actual CAN service',r'''
    reset();
    for (unsigned c=0;c<3;++c) for (unsigned n=0;n<3;++n)
        SensorCan_Publish(c,1,300+c+n,n*10);
    fakeNow=20; CANBench_Service();
    assert(sends==1 && !sensorSends[0]); /* Heartbeat gets the first mailbox. */
    for (unsigned c=0;c<3;++c) {
        freeMailboxes=3; ++fakeNow; CANBench_Service();
        assert(sensorSends[c]==1);
        SensorCanRx received={0};
        assert(SC_Receive(&received,c,SC_BASE_ID+c,8,sensorData[c],fakeNow));
        assert(received.raw==302+c && received.filtered==301+c && received.sequence==3 && received.ready);
    }
    freeMailboxes=3; ++fakeNow; CANBench_Service();
    assert(sensorSends[0]==1 && sensorSends[1]==1 && sensorSends[2]==1); /* No stale resend. */
    SensorCan_Publish(0,1,500,fakeNow); stm_can_tx_enabled=0;
    ++fakeNow; CANBench_Service(); assert(sensorSends[0]==1);
    stm_can_tx_enabled=1; fakeNow+=250; freeMailboxes=3;
    CANBench_Service(); freeMailboxes=3; ++fakeNow; CANBench_Service();
    assert(sensorSends[0]==1 && stm_sensor_tx_dropped[0]==1); /* Old pending sample discarded. */
    SensorCan_Publish(0,3,9999,fakeNow); freeMailboxes=3;
    ++fakeNow; CANBench_Service(); assert(sensorSends[0]==2 && sensorData[0][1]==3);
    assert(sensorData[0][4]==0 && sensorData[0][6]==0);
    puts("PASS STM32 sensor transport: heartbeat priority, three independent samples, median data, no stale resend, age discard, invalid result");
    puts("PASS STM32 actual CAN service''')
(out/'test_stm_generated.c').write_text(stm,encoding='utf-8')
run(common+stmflags+[str(out/'test_stm_generated.c'),'-o',str(out/'test_stm.exe')])
run([str(out/'test_stm.exe')])

console=(old/'test_console.ps1').read_text(encoding='utf-8')
console=console.replace("$key='K'; . $handleKey",'''$key='V'; . $handleKey
Assert-Test ($serialLink.Sent[$serialLink.Sent.Count-1] -eq "SENSORS`n" -and $command -eq 'STOP') 'V must only query.'
$reply='US S1 V1 E0'; . $handleReply
Assert-Test ($selectedMotor -eq 'ALL' -and $command -eq 'STOP') 'Sensor reply must not arm.'
$key='K'; . $handleKey''')
console=console.replace('K status query,','K/V status queries,')
(out/'test_console.ps1').write_text(console,encoding='utf-8')
run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(out/'test_console.ps1')])
(out/'checks.log').write_text(''.join(logs),encoding='utf-8')
print('All host checks passed. No ADS/CubeIDE target build or board execution.')
