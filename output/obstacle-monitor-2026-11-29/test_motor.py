from pathlib import Path
import subprocess

out = Path(__file__).resolve().parent
root = out.parents[1]
# Reuse the proven hardware stubs and extract the new actual main-loop/guard.
old_test = root / 'output/tc275-four-motor-2026-11-24/test_motor.py'
ns = {'__file__': str(out / 'test_motor.py')}
source = old_test.read_text(encoding='utf-8').split('generated = stub+decls+functions+driver')[0]
exec(source, ns)
header = (out / 'CanBenchTc275.h').read_text(encoding='utf-8')
guard = header[header.index('static void CanBench_EnforceStop(void)'):header.index('static void CanBench_Report(void)')]
tests = r'''
static void send(const char *s) {
    while (*s) WP_Byte(&wiredProtocol, (unsigned char)*s++, ticks);
    iteration();
}
static void stopped(void) {
    assert(!anyActive() && !pwmTestApplied && !pwm_test_applied_percent);
    assert(!wiredProtocol.armed && !wiredProtocol.duty);
    assert(MODULE_P33.value == 0 && MODULE_P02.value == 0);
}
static void reset(void) {
    PwmTest_Stop(); MODULE_P02 = (Ifx_P){0}; MODULE_P33 = (Ifx_P){0};
    motor_gpio_fault_latched = 0; tc275_sync_timeout = FALSE;
    pwm_test_error = 0; ticks = 0; pwmTestReady = TRUE;
    pwmTestPeriod = 1000; wiredReady = TRUE; txFill=0;
    WP_Init(&wiredProtocol, 1000, 250); iteration(); stopped();
}
int main(void) {
    const char *selects[] = {"MOTOR A\n","MOTOR B\n","MOTOR AB\n","MOTOR RL\n","MOTOR RR\n","MOTOR RB\n","MOTOR ALL\n"};
    for (unsigned link=0;link<2;++link) for (unsigned m=0;m<7;++m) {
        can_bench_link_ok=link; reset(); send(selects[m]);
        /* The UART parser may accept ARM + PWM in one iteration; gate must win. */
        send("ARM\nPWM 50\n"); stopped();
        assert(wiredProtocol.reason == (link ? WP_SENSOR_NOT_READY : WP_CAN_ERROR));
        send("ARM\nPWM 25\n"); stopped();
        send("PWM 50\n"); stopped();
        send("STOP\n"); stopped(); assert(wiredProtocol.reason == WP_OK);
        /* Inject pre-existing drive, then prove a CAN fault cuts EVERY active pin. */
        pwm_test_request_motor=m; pwm_test_request_percent=50;
        PwmTest_ApplyRequest(); assert(anyActive());
        wiredProtocol.armed=1; wiredProtocol.duty=50;
        can_bench_link_ok=0; iteration(); stopped();
        can_bench_link_ok=1; send("PWM 50\n"); stopped();
        send("ARM\nPWM 50\n"); stopped(); assert(wiredProtocol.reason == WP_SENSOR_NOT_READY);
    }
    reset(); send("MOTOR ALL\nARM\nPWM 50\n");
    txFill=0; txText[0]=0; wiredReplyPending=TRUE; Wired_Report();
    assert(!strcmp(txText,"MALL D0 A0 E7\n"));
    txFill=16; send("ARM\nPWM 50\n"); stopped();
    unsigned lease=wiredProtocol.last_command;
    send("STATUS\n"); assert(wiredProtocol.status_count == 1 && wiredProtocol.last_command == lease);
    puts("PASS actual TC275 main-loop/guard: all 7 motor selections locked, both link states, active output fault stop, no rearm, UART status/FIFO");
    return 0;
}
'''
driver = ns['driver'] + '\nstatic unsigned can_bench_link_ok;\nstatic void CanBench_Service(void) {}\nstatic void CanBench_Report(void) {}\nstatic void SensorCan_Service(void) {}\nstatic void SensorCan_Report(void) {}\nstatic void Obstacle_Service(void) {}\nstatic void Obstacle_Report(void) {}\n' + guard
loop = ns['loop']
generated = ns['stub'] + ns['decls'] + ns['functions'] + driver + ns['block']('static void Wired_Report(void)')
generated += '\nstatic void iteration(void) {\n'+loop[loop.index('{')+1:-1]+'\n}\n'+tests
(out / 'test_motor_generated.c').write_text(generated, encoding='utf-8')
gcc = r'C:\msys64\ucrt64\bin\gcc.exe'
logs = []
for src, name in [(out/'test_protocol.c','test_can_protocol'), (out/'test_motor_generated.c','test_motor'),
                  (root/'tests/wired-control/test_protocol.c','test_wired_protocol')]:
    subprocess.run([gcc, '-std=c99', '-Wall', '-Wextra', '-Werror', '-I',str(out),str(src),'-o',str(out/(name+'.exe'))],check=True)
    result = subprocess.run([str(out/(name+'.exe'))], capture_output=True, text=True)
    print(result.stdout, end=''); print(result.stderr, end=''); result.check_returncode()
    logs.append(result.stdout)
(out / 'host-test.log').write_text(''.join(logs), encoding='utf-8')
