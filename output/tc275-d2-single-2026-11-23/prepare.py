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
s = old.replace('WP_MOTOR_AB = 2, WP_MOTOR_COUNT = 3',
                'WP_MOTOR_AB = 2,\n       WP_MOTOR_RL = 3, WP_MOTOR_RR = 4, WP_MOTOR_COUNT = 5')
s = s.replace('WP_MOTOR_A/B/AB; AB uses the same duty for both.',
              'A/B/AB = D1; RL/RR = individual D2 motors.')
s = s.replace('!strcmp(p->line, "MOTOR AB"))',
'''!strcmp(p->line, "MOTOR AB") || !strcmp(p->line, "MOTOR RL") ||
                 !strcmp(p->line, "MOTOR RR"))''', 1)
s = s.replace('''            p->motor = !strcmp(p->line, "MOTOR AB") ? WP_MOTOR_AB :
                       (p->line[6] == 'A' ? WP_MOTOR_A : WP_MOTOR_B);''',
'''            if (!strcmp(p->line, "MOTOR RL")) p->motor = WP_MOTOR_RL;
            else if (!strcmp(p->line, "MOTOR RR")) p->motor = WP_MOTOR_RR;
            else if (!strcmp(p->line, "MOTOR AB")) p->motor = WP_MOTOR_AB;
            else p->motor = p->line[6] == 'A' ? WP_MOTOR_A : WP_MOTOR_B;''')
save('WiredProtocol.h', old, s)

old = original(target / 'Cpu0_Main.c')
s = old.replace('D1 A/B/AB selectable bench test.', 'D1 A/B/AB and D2 RL/RR bench test.')
s = s.replace(' * P02.4/P02.5 drive D1 ENA/ENB separately or together at the same duty.\n * P33.0/P33.1 and P33.2/P33.3 select one fixed electrical direction per motor.',
''' * P02.4/P02.5 drive D1 separately or together; P02.6/P02.7 drive D2 individually.
 * P33.0..P33.7 select one fixed electrical direction per motor.''')
s = s.replace('Expected direction: A = 0x01, B = 0x04, AB = 0x05, stopped = 0x00.',
              'Expected direction: A=0x01, B=0x04, AB=0x05, RL=0x10, RR=0x40; idle=0.')
s = s.replace('/* WP_MOTOR_A/B/AB */', '/* WP_MOTOR_A/B/AB/RL/RR */')
s = s.replace('#define PWM_TEST_MOTOR_COUNT (2U)', '#define PWM_TEST_MOTOR_COUNT (4U)')
s = s.replace('{IfxGtm_Tom_Ch_12, IfxGtm_Tom_Ch_13};',
              '{IfxGtm_Tom_Ch_12, IfxGtm_Tom_Ch_13, IfxGtm_Tom_Ch_14, IfxGtm_Tom_Ch_15};')
s = s.replace('{&IfxGtm_TOM0_12_TOUT4_P02_4_OUT, &IfxGtm_TOM0_13_TOUT5_P02_5_OUT};',
'''{&IfxGtm_TOM0_12_TOUT4_P02_4_OUT, &IfxGtm_TOM0_13_TOUT5_P02_5_OUT,
     &IfxGtm_TOM0_14_TOUT6_P02_6_OUT, &IfxGtm_TOM0_15_TOUT7_P02_7_OUT};''')
s = s.replace('(future TOM0 CH12..15)', '(TOM0 CH12..15)')
s = s.replace('Disconnect BOTH PWM pins', 'Disconnect ALL PWM pins')
s = s.replace('/* P02.4/P02.5 remain GPIO LOW', '/* P02.4..P02.7 remain GPIO LOW')
s = s.replace('(0=A, 1=B).', '(0=FL, 1=FR, 2=RL, 3=RR).')
s = s.replace('    if (selection == WP_MOTOR_AB) return 3U;',
'''    if (selection == WP_MOTOR_AB) return 3U;
    if (selection == WP_MOTOR_RL) return 4U;
    if (selection == WP_MOTOR_RR) return 8U;''')
s = s.replace('while BOTH EN pins are LOW.', 'while ALL EN pins are LOW.')
s = s.replace('''                      wiredProtocol.motor == WP_MOTOR_AB ? "AB" :
                      (wiredProtocol.motor == WP_MOTOR_A ? "A" : "B"),''',
'''                      wiredProtocol.motor == WP_MOTOR_RL ? "RL" :
                      wiredProtocol.motor == WP_MOTOR_RR ? "RR" :
                      wiredProtocol.motor == WP_MOTOR_AB ? "AB" :
                      (wiredProtocol.motor == WP_MOTOR_A ? "A" : "B"),''')
s = s.replace('    uint32 expectedDir = (activeEn & 1U) | ((activeEn & 2U) << 1U);',
'''    uint32 expectedDir = 0;
    for (i = 0; i < PWM_TEST_MOTOR_COUNT; ++i)
    {
        if (activeEn & (1UL << i)) expectedDir |= 1UL << (2U * i);
    }''')
save('Cpu0_Main.c', old, s)

old = original(root / 'tools/tc275-d1-console.ps1')
s = old.replace('D1 A/B/AB bench test. Raise wheels. AB runs both motors at the same duty.',
                'D1 A/B/AB + D2 RL/RR bench test. Raise wheels. Rear motors run individually.')
s = s.replace("Write-Host 'A=left/A  B=right/B  D=both/AB (selection stops both; wait for confirmation, then press 5)'",
'''Write-Host 'A=front left  B=front right  D=both front  L=rear left  R=rear right'
    Write-Host 'Selection stops ALL motors. Wait for stopped confirmation, then press 5.' ''').replace("then press 5.' \n", "then press 5.'\n")
s = s.replace('MA/MB/MAB=selected motor(s)', 'MA/MB/MAB/MRL/MRR=selected motor(s)')
s = s.replace("{ $_ -in 'A', 'B', 'D' } {\n                    $selectedMotor = if ($key -eq 'D') { 'AB' } else { $key }",
'''{ $_ -in 'A', 'B', 'D', 'L', 'R' } {
                    $selectedMotor = switch ($key) {
                        'D' { 'AB' }
                        'L' { 'RL' }
                        'R' { 'RR' }
                        default { $key }
                    }''')
s = s.replace('Check MA/MB/MAB firmware reply; press A, B or D again.',
              'Check selected motor in firmware reply; select A, B, D, L or R again.')
s = s.replace("Write-Host 'STOP both'", "Write-Host 'STOP all'")
s = s.replace("'^M(AB|A|B) D(0|25|50) A([01]) E([0-5])$'", "'^M(AB|RL|RR|A|B) D(0|25|50) A([01]) E([0-5])$'")
save('tc275-d1-console.ps1', old, s)
print('Prepared D2 individual control; live files not yet replaced.')
