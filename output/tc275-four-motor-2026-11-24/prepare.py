from pathlib import Path
import difflib

out = Path(__file__).resolve().parent
root = out.parents[1]
target = root.parent / 'TC275_test'
previous = root / 'output/tc275-d2-dual-2026-11-24'

def original(path):
    backup = out / (path.name + '.before')
    if not backup.exists():
        backup.write_bytes(path.read_bytes())
    return backup.read_bytes().decode('utf-8').replace('\r\n', '\n')

def save(name, before, after):
    assert before != after, name
    newline = '\r\n' if b'\r\n' in (out / (name + '.before')).read_bytes() else '\n'
    (out / name).write_bytes(after.replace('\n', newline).encode('utf-8'))
    (out / (name + '.diff')).write_text(''.join(difflib.unified_diff(
        before.splitlines(True), after.splitlines(True), fromfile=name+'.before', tofile=name)), encoding='utf-8')

old = original(target / 'WiredProtocol.h')
s = old.replace('WP_MOTOR_RB = 5, WP_MOTOR_COUNT = 6',
                'WP_MOTOR_RB = 5,\n       WP_MOTOR_ALL = 6, WP_MOTOR_COUNT = 7')
s = s.replace('(RB = both rear).', '(RB = both rear); ALL = four motors.')
s = s.replace('!strcmp(p->line, "MOTOR RB"))',
              '!strcmp(p->line, "MOTOR RB") ||\n                 !strcmp(p->line, "MOTOR ALL"))', 1)
s = s.replace('            if (!strcmp(p->line, "MOTOR RB")) p->motor = WP_MOTOR_RB;',
'''            if (!strcmp(p->line, "MOTOR ALL")) p->motor = WP_MOTOR_ALL;
            else if (!strcmp(p->line, "MOTOR RB")) p->motor = WP_MOTOR_RB;''')
save('WiredProtocol.h', old, s)

old = original(target / 'Cpu0_Main.c')
s = old.replace('D1 A/B/AB and D2 RL/RR/RB bench test.', 'D1/D2 individual, paired and ALL bench test.')
s = s.replace('Each pair can run together.', 'ALL runs all four motors together.')
s = s.replace('RB=0x50; idle=0.', 'RB=0x50, ALL=0x55; idle=0.')
s = s.replace('/* WP_MOTOR_A/B/AB/RL/RR/RB */', '/* WP_MOTOR_A/B/AB/RL/RR/RB/ALL */')
s = s.replace('    if (selection == WP_MOTOR_RB) return 12U;',
'''    if (selection == WP_MOTOR_RB) return 12U;
    if (selection == WP_MOTOR_ALL) return 15U;''')
s = s.replace('in a paired mode.', 'in a multi-motor mode.')
s = s.replace('Both run concurrently in AB/RB modes;', 'Selected motors run concurrently in AB/RB/ALL modes;')
s = s.replace('                      wiredProtocol.motor == WP_MOTOR_RB ? "RB" :',
'''                      wiredProtocol.motor == WP_MOTOR_ALL ? "ALL" :
                      wiredProtocol.motor == WP_MOTOR_RB ? "RB" :''')
save('Cpu0_Main.c', old, s)

old = original(root / 'tools/tc275-d1-console.ps1')
s = old.replace('D1 A/B/AB + D2 RL/RR/RB bench test. Raise wheels. AB=front pair, RB=rear pair.',
                'D1/D2 four-motor bench test. Raise wheels. AB=front pair, RB=rear pair, ALL=four motors.')
s = s.replace('H=both rear', 'H=both rear  F=all four')
s = s.replace('MA/MB/MAB/MRL/MRR/MRB=selected motor(s)', 'MA/MB/MAB/MRL/MRR/MRB/MALL=selected motor(s)')
s = s.replace("{ $_ -in 'A', 'B', 'D', 'L', 'R', 'H' }", "{ $_ -in 'A', 'B', 'D', 'L', 'R', 'H', 'F' }")
s = s.replace("                        'H' { 'RB' }", "                        'H' { 'RB' }\n                        'F' { 'ALL' }")
s = s.replace('select A, B, D, L, R or H again.', 'select A, B, D, L, R, H or F again.')
s = s.replace('^M(AB|RL|RR|RB|A|B)', '^M(ALL|AB|RL|RR|RB|A|B)')
save('tc275-d1-console.ps1', old, s)

s = (previous / 'test_motor.py').read_text(encoding='utf-8')
s = s.replace('{1,2,3,4,8,12}', '{1,2,3,4,8,12,15}')
s = s.replace('{1,4,5,16,64,80}', '{1,4,5,16,64,80,85}')
s = s.replace('m < 6', 'm < 7').replace('m<6', 'm<7')
s = s.replace('from<6', 'from<7').replace('to<6', 'to<7')
s = s.replace('pwm_test_request_motor=6;', 'pwm_test_request_motor=7;')
s = s.replace('"MOTOR RB\\n"};', '"MOTOR RB\\n", "MOTOR ALL\\n"};')
s = s.replace('"MRB D50 A1 E0\\n"};', '"MRB D50 A1 E0\\n", "MALL D50 A1 E0\\n"};')
s = s.replace('    puts("PASS all 36 selection transitions', r'''    reset(); send("MOTOR ALL\nARM\nPWM 50\n"); running(6,50);
    send("MOTOR ALLL\n"); stopped(); assert(wiredProtocol.reason == WP_BAD_COMMAND);
    send("MOTOR ALL\nARM\nPWM 50\nMOTOR AL"); ticks=250; iteration(); stopped();
    send("L\nPWM 50\n"); stopped();
    reset(); send("MOTOR ALL\nARM\nPWM 50\n");
    pwmTestReady=FALSE; iteration(); stopped();
    reset(); send("MOTOR ALL\nARM\nPWM 50\n");
    WP_Byte(&wiredProtocol,0,ticks); iteration(); stopped();
    reset(); send("MOTOR ALL\nARM\nPWM 50\n");
    txFill=16; wiredReplyPending=TRUE; dropped=wired_tx_dropped; Wired_Report();
    assert(wired_tx_dropped == dropped+1 && !wiredReplyPending);
    ticks=1000; iteration(); stopped(); assert(wiredProtocol.reason == WP_TIMEOUT);
    txFill=0; txText[0]=0; wiredReplyPending=TRUE; Wired_Report();
    assert(strcmp(txText,"MALL D0 A0 E1\n") == 0);
    puts("PASS all 49 selection transitions''')
(out / 'test_motor.py').write_text(s, encoding='utf-8')

s = (previous / 'test_console.ps1').read_text(encoding='utf-8')
s = s.replace("@('H','RB')", "@('H','RB'),@('F','ALL')")
s = s.replace('A/B/AB/RL/RR/RB,', 'A/B/AB/RL/RR/RB/ALL,')
(out / 'test_console.ps1').write_text(s, encoding='utf-8')
print('Prepared ALL mode (F / MOTOR ALL). Live files not yet replaced.')
