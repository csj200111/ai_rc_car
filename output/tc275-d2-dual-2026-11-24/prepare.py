from pathlib import Path
import difflib

out = Path(__file__).resolve().parent
root = out.parents[1]
target = root.parent / 'TC275_test'

def original(path):
    backup = out / (path.name + '.before')
    if not backup.exists():
        backup.write_bytes(path.read_bytes())
    return backup.read_bytes().decode('utf-8').replace('\r\n', '\n')

def save(name, before, after):
    newline = '\r\n' if b'\r\n' in (out / (name + '.before')).read_bytes() else '\n'
    (out / name).write_bytes(after.replace('\n', newline).encode('utf-8'))
    (out / (name + '.diff')).write_text(''.join(difflib.unified_diff(
        before.splitlines(True), after.splitlines(True), fromfile=name+'.before', tofile=name)), encoding='utf-8')

old = original(target / 'WiredProtocol.h')
s = old.replace('WP_MOTOR_RR = 4, WP_MOTOR_COUNT = 5',
                'WP_MOTOR_RR = 4, WP_MOTOR_RB = 5, WP_MOTOR_COUNT = 6')
s = s.replace('A/B/AB = D1; RL/RR = individual D2 motors.',
              'A/B/AB = D1; RL/RR/RB = D2 (RB = both rear).')
s = s.replace('!strcmp(p->line, "MOTOR RR"))',
              '!strcmp(p->line, "MOTOR RR") || !strcmp(p->line, "MOTOR RB"))', 1)
s = s.replace('            if (!strcmp(p->line, "MOTOR RL")) p->motor = WP_MOTOR_RL;',
'''            if (!strcmp(p->line, "MOTOR RB")) p->motor = WP_MOTOR_RB;
            else if (!strcmp(p->line, "MOTOR RL")) p->motor = WP_MOTOR_RL;''')
save('WiredProtocol.h', old, s)

old = original(target / 'Cpu0_Main.c')
s = old.replace('D1 A/B/AB and D2 RL/RR bench test.', 'D1 A/B/AB and D2 RL/RR/RB bench test.')
s = s.replace('P02.4/P02.5 drive D1 separately or together; P02.6/P02.7 drive D2 individually.',
              'P02.4/P02.5 drive D1; P02.6/P02.7 drive D2. Each pair can run together.')
s = s.replace('RL=0x10, RR=0x40; idle=0.', 'RL=0x10, RR=0x40, RB=0x50; idle=0.')
s = s.replace('/* WP_MOTOR_A/B/AB/RL/RR */', '/* WP_MOTOR_A/B/AB/RL/RR/RB */')
s = s.replace('    if (selection == WP_MOTOR_RR) return 8U;',
'''    if (selection == WP_MOTOR_RR) return 8U;
    if (selection == WP_MOTOR_RB) return 12U;''')
s = s.replace('enabling the first motor in AB mode.', 'enabling the first motor in a paired mode.')
s = s.replace('Both run concurrently in AB mode;', 'Both run concurrently in AB/RB modes;')
s = s.replace('                      wiredProtocol.motor == WP_MOTOR_RL ? "RL" :',
'''                      wiredProtocol.motor == WP_MOTOR_RB ? "RB" :
                      wiredProtocol.motor == WP_MOTOR_RL ? "RL" :''')
save('Cpu0_Main.c', old, s)

old = original(root / 'tools/tc275-d1-console.ps1')
s = old.replace('D1 A/B/AB + D2 RL/RR bench test. Raise wheels. Rear motors run individually.',
                'D1 A/B/AB + D2 RL/RR/RB bench test. Raise wheels. AB=front pair, RB=rear pair.')
s = s.replace('D=both front  L=rear left  R=rear right', 'D=both front  L=rear left  R=rear right  H=both rear')
s = s.replace('MA/MB/MAB/MRL/MRR=selected motor(s)', 'MA/MB/MAB/MRL/MRR/MRB=selected motor(s)')
s = s.replace("{ $_ -in 'A', 'B', 'D', 'L', 'R' }", "{ $_ -in 'A', 'B', 'D', 'L', 'R', 'H' }")
s = s.replace("                        'R' { 'RR' }", "                        'R' { 'RR' }\n                        'H' { 'RB' }")
s = s.replace('select A, B, D, L or R again.', 'select A, B, D, L, R or H again.')
s = s.replace('^M(AB|RL|RR|A|B)', '^M(AB|RL|RR|RB|A|B)')
save('tc275-d1-console.ps1', old, s)
print('Prepared rear-pair mode (H / MOTOR RB). Live files not yet replaced.')
