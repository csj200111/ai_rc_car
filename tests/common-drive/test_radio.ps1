$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../tools/hc12-protocol.ps1')
function Check($ok,$message) {if(-not $ok){throw $message}}
Check ((Get-Hc12Crc '123456789') -eq 10673) 'CRC known vector'
$gold=[IO.File]::ReadAllText((Join-Path $PSScriptRoot '../../output/hc12-2026-12-01/golden-frame.txt'))
Check ((New-Hc12Frame 0x12345678 1 'ARM') -ceq $gold) 'C/PowerShell exact frame mismatch'
foreach($name in 'hc12-protocol.ps1','tc275-hc12-console.ps1') {
    $tok=$null;$err=$null;$null=[Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot "../../tools/$name"),[ref]$tok,[ref]$err)
    Check ($err.Count -eq 0) "Parse $name"
}
# Execute only the real guarded USB branch with WirelessOnly enabled.
# The nonexistent port must never be constructed/opened; the radio loop is not run.
$scriptPath=Join-Path $PSScriptRoot '../../tools/tc275-hc12-console.ps1'
$tok=$null;$err=$null
$ast=[Management.Automation.Language.Parser]::ParseFile($scriptPath,[ref]$tok,[ref]$err)
$grant=$ast.Find({param($n) $n -is [Management.Automation.Language.IfStatementAst] -and $n.Extent.Text.StartsWith('if(-not $WirelessOnly) {')},$true)
Check ($null -ne $grant -and $grant.Extent.Text.Contains('$usb.Open()')) 'USB grant must be guarded by WirelessOnly'
$WirelessOnly=$true;$UsbPort='COM_DOES_NOT_EXIST';$usb='not-created'
. ([scriptblock]::Create($grant.Extent.Text))
Check ($usb -eq 'not-created') 'Wireless-only must not construct/open the TC275 USB port'
Write-Output 'PASS wireless-only console: actual USB branch skipped with nonexistent COM port'
$start=[Diagnostics.ProcessStartInfo]::new()
$start.FileName=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../output/hc12-2026-12-01/radio_sim.exe'))
$start.WorkingDirectory=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$start.UseShellExecute=$false;$start.CreateNoWindow=$true;$start.RedirectStandardInput=$true;$start.RedirectStandardOutput=$true
$sim=[Diagnostics.Process]::Start($start)
function Exchange([string]$line,[long]$now) {
    $sim.StandardInput.WriteLine("$now|$line");$sim.StandardInput.Flush()
    $read=$sim.StandardOutput.ReadLineAsync()
    if(-not $read.Wait(2000)){throw 'Simulator did not respond.'}
    return $read.Result
}
function Pump($c,[long]$now) {
    Update-Hc12Client $c '' $now
    $packets=@($c.Outbox);$c.Outbox.Clear()
    foreach($packet in $packets) {
        foreach($line in $packet.Split("`n")) {
            if(-not $line){continue}
            $response=Exchange $line $now
            if($response -ne 'NONE') {Update-Hc12Client $c $response $now}
        }
    }
}
try {
    $c=New-Hc12Client $true 0
    for($time=0;$time -le 1200;$time+=100){Pump $c $time}
    Check ($c.State -eq 'Ready' -and $c.Desired -eq 'STOP') 'Startup must stay stopped'
    Set-Hc12Key $c W 1300
    for($time=1300;$time -le 2100;$time+=100){Pump $c $time}
    Check ($c.State -eq 'Ready' -and $c.Desired -eq 'DRIVE F 60' -and ($c.Messages -contains 'Board: MALL D60 A1 E0')) 'Actual firmware drive ACK'
    Set-Hc12Key $c S 2150;Pump $c 2150
    Check ($c.State -eq 'Fault' -and $c.Desired -eq 'STOP') 'S must revoke motion immediately'
    $reply=Exchange '!POLL' 2200;Check ($reply -eq 'NONE') 'Stopped simulator stable'
    Set-Hc12Key $c H 2300
    for($time=2300;$time -le 3500;$time+=100){Pump $c $time}
    Check ($c.State -eq 'Ready' -and $c.Desired -eq 'STOP') 'Reconnect must not resume old drive'
    Set-Hc12Key $c J 3600
    for($time=3600;$time -le 4200;$time+=100){Pump $c $time}
    $reply=Exchange '!SENSOR' 4250;Update-Hc12Client $c $reply 4250
    Check ($c.State -eq 'Fault') 'Asynchronous sensor stop must latch client fault'
    $null=Exchange '!HEALTHY' 4300;Pump $c 4300
    Check ($c.State -eq 'Fault' -and $c.Desired -eq 'STOP') 'Recovery cannot ARM'
    Set-Hc12Key $c H 4400
    for($time=4400;$time -le 5600;$time+=100){Pump $c $time}
    Set-Hc12Key $c E 5700
    for($time=5700;$time -le 6300;$time+=100){Pump $c $time}
    Set-Hc12Key $c T 6350
    $reply=Exchange '!POLL' 7400
    $decoded=Read-Hc12Frame $reply
    Check ($decoded.Payload -eq 'MALL D0 A0 E1') 'Actual board lease must expire after silence'
    Update-Hc12Client $c $reply 7400;Check ($c.State -eq 'Fault') 'Timeout requires explicit reconnect'
    # Monitor mode stays unarmed even with W/J/E keys.
    $c=New-Hc12Client $false 7500
    for($time=7500;$time -le 8700;$time+=100){Pump $c $time}
    foreach($key in 'W','J','E','A'){Set-Hc12Key $c $key 8800}
    Check ($c.State -eq 'Ready' -and $c.Queue.Count -eq 0 -and $c.Desired -eq 'STOP') 'Default motor lock'
    # Actual C policy + PowerShell AUTO session, not a mocked automatic ACK.
    $c=New-Hc12Client $true 9000
    for($time=9000;$time -le 10200;$time+=100){Pump $c $time}
    Set-Hc12Key $c A 10300
    for($time=10300;$time -le 11200;$time+=100){Pump $c $time}
    Check ($c.State -eq 'Ready' -and $c.Desired -eq 'AUTO KEEP' -and ($c.Messages -contains 'Board: AF D60 A1 E0')) 'Automatic forward after explicit A'
    $c.Messages.Clear();$null=Exchange '!FRONT' 11300
    for($time=11300;$time -le 11800;$time+=100){Pump $c $time}
    Check (($c.Messages -contains 'Board: AS D0 A1 E0') -and ($c.Messages -contains 'Board: AL D60 A1 E0')) 'Real policy settling then left turn'
    $c.Messages.Clear();$null=Exchange '!HEALTHY' 11900
    for($time=11900;$time -le 12700;$time+=100){Pump $c $time}
    Check ($c.Messages -contains 'Board: AF D60 A1 E0') 'Clear path returns to forward'
    Set-Hc12Key $c W 12710
    Check ($c.Desired -eq 'AUTO KEEP' -and $c.Queue.Count -eq 0) 'Manual key cannot change AUTO mode while running'
    Set-Hc12Key $c T 12800
    $reply=Exchange '!POLL' 13900
    Check ((Read-Hc12Frame $reply).Payload -eq 'AS D0 A0 E1') 'AUTO keepalive silence expires actual board lease'
    Update-Hc12Client $c $reply 13900;Check ($c.State -eq 'Fault') 'AUTO timeout latches client fault'
    Set-Hc12Key $c H 14000
    for($time=14000;$time -le 15200;$time+=100){Pump $c $time}
    Check ($c.State -eq 'Ready' -and $c.Desired -eq 'STOP') 'AUTO reconnect remains stopped/manual'
    Set-Hc12Key $c A 15300
    for($time=15300;$time -le 15800;$time+=100){Pump $c $time}
    $reply=Exchange '!SENSOR' 15850
    Check ((Read-Hc12Frame $reply).Payload -eq 'AS D0 A0 E9') 'Front danger stops automatic mode'
    Update-Hc12Client $c $reply 15850
    $null=Exchange '!HEALTHY' 15900;Pump $c 15900
    Check ($c.State -eq 'Fault' -and $c.Desired -eq 'STOP') 'Sensor recovery cannot restart AUTO'
    Write-Output 'PASS B7 actual C + PowerShell: explicit A, AF/AL/AS applied ACK, settling, clear-path return, manual-mode guard, T timeout, H stopped, front danger stop/no restart'
    # Real cold boot without LINK RADIO over USB; RAM calibration is unset.
    $null=Exchange '!BOOT' 16000
    $c=New-Hc12Client $true 16000 $true
    Check ($c.Outbox[0] -eq "`nHELLO RADIO`n") 'Wireless startup must not preempt USB with STOP'
    for($time=16000;$time -le 17200;$time+=100){Pump $c $time}
    Check ($c.State -eq 'Ready' -and $c.Desired -eq 'STOP') 'Wireless-only cold boot setup remains stopped'
    Set-Hc12Key $c W 17300
    for($time=17300;$time -le 17900;$time+=100){Pump $c $time}
    Check ($c.Messages -contains 'Board: MALL D60 A1 E0') 'Wireless-only explicit manual drive'
    Set-Hc12Key $c S 18000;Pump $c 18000
    Set-Hc12Key $c H 18100
    Check ($c.WirelessOnly -and $c.Outbox[0] -eq "`nHELLO RADIO`n") 'H preserves wireless-only startup'
    for($time=18100;$time -le 19300;$time+=100){Pump $c $time}
    Check ($c.State -eq 'Ready' -and $c.Desired -eq 'STOP') 'Wireless-only H never resumes'
    Set-Hc12Key $c A 19400
    for($time=19400;$time -le 20100;$time+=100){Pump $c $time}
    Check ($c.Messages -contains 'Board: AF D60 A1 E0') 'Wireless-only automatic drive'
    Set-Hc12Key $c T 20200
    $reply=Exchange '!POLL' 21300;Update-Hc12Client $c $reply 21300
    Check ($c.State -eq 'Fault' -and (Read-Hc12Frame $reply).Payload -eq 'AS D0 A0 E1') 'Wireless-only T stop'
    $null=Exchange '!BOOT' 21400
    $c=New-Hc12Client $false 21400 $true
    for($time=21400;$time -le 22600;$time+=100){Pump $c $time}
    foreach($key in 'W','J','E','A'){Set-Hc12Key $c $key 22700}
    Check ($c.State -eq 'Ready' -and $c.Desired -eq 'STOP' -and $c.Queue.Count -eq 0) 'Wireless-only default motor lock'
    $null=Exchange '!WIRED_BUSY' 23000
    $c=New-Hc12Client $true 23000 $true
    for($time=23000;$time -le 25700;$time+=100){Pump $c $time}
    Check ($c.State -eq 'Fault' -and $c.Desired -eq 'STOP') 'Busy USB owner cannot be claimed by wireless startup'
    Write-Output 'PASS wireless-only C + PowerShell: cold boot without USB grant, manual/AUTO, H stopped, T timeout, monitor lock, wired-owner refusal'
} finally {
    $sim.StandardInput.Close()
    if(-not $sim.WaitForExit(2000)){$sim.Kill();throw 'Simulator shutdown failed'}
    Check ($sim.ExitCode -eq 0) 'Firmware simulator failed';$sim.Dispose()
}
# A stale 50% drive acknowledgement must not satisfy a new 60% request.
$c=New-Hc12Client $true 0;$c.State='Ready';$c.Session=1;$c.Sequence=1;$c.Pending='DRIVE F 60';$c.Deadline=700
Update-Hc12Client $c (New-Hc12Frame 1 1 'MALL D50 A1 E0').Trim() 1
Check ($c.State -eq 'Fault' -and $c.Desired -eq 'STOP') 'Old drive ACK must fail closed'
# A manual ACK cannot acknowledge an automatic start (e.g. mismatched firmware).
$c=New-Hc12Client $true 0;$c.State='Ready';$c.Session=1;$c.Sequence=1;$c.Pending='AUTO START';$c.Deadline=700
Update-Hc12Client $c (New-Hc12Frame 1 1 'MALL D60 A1 E0').Trim() 1
Check ($c.State -eq 'Fault') 'AUTO start requires applied automatic-mode ACK'
# Lost ACK, corrupt RX and rollover cannot cause retry/ARM.
$c=New-Hc12Client $true 0;Update-Hc12Client $c (New-Hc12Frame 1 0 'READY').Trim() 1
$c.Outbox.Clear();Update-Hc12Client $c '' 800
Check ($c.State -eq 'Fault' -and $c.Outbox[0] -eq "`nSTOP`n") 'Lost ACK must stop, not retry ARM'
$c=New-Hc12Client $true 0;Update-Hc12Client $c '@garbage' 1
Check ($c.State -eq 'Fault') 'Corrupt reply must stop'
$c=New-Hc12Client $true 0;$c.State='Ready';$c.Sequence=65535;$c.Desired='DRIVE F 60';$c.Outbox.Clear()
Update-Hc12Client $c '' 1
Check ($c.State -eq 'Fault') 'Sequence rollover must stop'
Write-Output 'PASS real C firmware + PowerShell radio client: exact CRC frames, stopped handshake/setup, calibrated drive, STOP/reconnect, sensor/lease stop, no auto restart, default lock, missing ACK/corrupt reply/sequence exhaustion. No hardware port opened.'
