$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../tools/hc12-protocol.ps1')
. (Join-Path $PSScriptRoot '../../tools/motion-measurement.ps1')
function Check($ok,$why) {if(-not $ok){throw $why}}
foreach($file in 'motion-measurement.ps1','tc275-hc12-console.ps1') {
    $tokens=$null;$errors=$null
    $null=[Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot "../../tools/$file"),[ref]$tokens,[ref]$errors)
    Check ($errors.Count -eq 0) "Parse $file"
}
$start=[Diagnostics.ProcessStartInfo]::new()
$start.FileName=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../output/hc12-2026-12-01/radio_sim.exe'))
$start.UseShellExecute=$false;$start.CreateNoWindow=$true
$start.RedirectStandardInput=$true;$start.RedirectStandardOutput=$true
$sim=[Diagnostics.Process]::Start($start)
function Exchange([string]$line,[long]$now) {
    $sim.StandardInput.WriteLine("$now|$line");$sim.StandardInput.Flush()
    $read=$sim.StandardOutput.ReadLineAsync()
    if(-not $read.Wait(2000)){throw 'Simulator did not respond'}
    return $read.Result
}
function Pump($c,$m,[long]$now) {
    Update-MotionMeasurement $m $c $now
    Update-Hc12Client $c '' $now
    Update-MotionMeasurement $m $c $now
    while($c.Outbox.Count) {
        $packets=@($c.Outbox);$c.Outbox.Clear()
        foreach($packet in $packets) {
            if(-not (Register-MotionMeasurementWrite $m $c $packet $now)){continue}
            foreach($line in $packet.Split("`n")) {
                if(-not $line){continue}
                $response=Exchange $line $now
                if($response -ne 'NONE') {
                    Register-MotionMeasurementReply $m $c $response $now
                    Update-Hc12Client $c $response $now
                }
            }
        }
    }
}
try {
    $c=New-Hc12Client $true 0;$m=New-MotionMeasurement 2000
    for($t=0;$t -le 1200;$t+=50){Pump $c $m $t}
    Check ($c.State -eq 'Ready' -and $m.Phase -eq 'Idle') 'Stopped readiness'
    foreach($key in 'A','T'){Set-MotionMeasurementKey $m $c $key 1250}
    Check ($c.Desired -eq 'STOP' -and -not $c.Silent) 'No AUTO/silence in timed mode'
    Set-MotionMeasurementKey $m $c W 1300
    for($t=1300;$t -le 3400;$t+=50){
        if($t -eq 2000){Set-MotionMeasurementKey $m $c J $t}
        Pump $c $m $t
    }
    Check ($m.Phase -eq 'Running' -and $m.Trial.command -eq 'DRIVE F 60') 'Repeated/different motion key cannot restart timer or direction'
    Check ($m.Trial.first_drive_write_ms -eq 1500 -and $null -ne $m.Trial.drive_ack_ms) 'Timer starts on actual first DRIVE write hook, not ARM/key'
    Pump $c $m 3500
    Check ($m.Phase -eq 'Finished' -and $m.Records.Count -eq 1) 'Exactly one completed record'
    $r=$m.Records[0]
    Check ($r.result -eq 'timed_stop_confirmed' -and $r.stop_write_ms-$r.first_drive_write_ms -eq 2000) 'C firmware confirmed automatic timed STOP'
    Check ($c.State -eq 'Fault' -and $c.Desired -eq 'STOP') 'STOP revokes session'
    Set-MotionMeasurementKey $m $c E 3550;Pump $c $m 3600
    Check ($c.Desired -eq 'STOP' -and $m.Records.Count -eq 1) 'No automatic restart or next-trial motion'
    Set-MotionMeasurementKey $m $c H 3700
    for($t=3700;$t -le 4900;$t+=50){Pump $c $m $t}
    Check ($m.Phase -eq 'Idle' -and $c.State -eq 'Ready' -and $c.Desired -eq 'STOP') 'H reconnects stopped'
    Set-MotionMeasurementKey $m $c J 5000
    for($t=5000;$t -le 5600;$t+=50){Pump $c $m $t}
    Set-MotionMeasurementKey $m $c S 5650;Pump $c $m 5650
    Check ($m.Records[1].result -eq 'aborted_stop_confirmed') 'Manual stop invalidates timed measurement'
    Set-MotionMeasurementKey $m $c H 5800
    for($t=5800;$t -le 7000;$t+=50){Pump $c $m $t}
    Set-MotionMeasurementKey $m $c E 7100
    for($t=7100;$t -le 7700;$t+=50){Pump $c $m $t}
    $reply=Exchange '!SENSOR' 7750
    Register-MotionMeasurementReply $m $c $reply 7750;Update-Hc12Client $c $reply 7750
    Pump $c $m 7750
    Check ($m.Records[2].result -eq 'aborted_stop_confirmed' -and $m.Records[2].stop_reason -eq 'client_fault') 'Real sensor refusal aborts measurement'
    Write-Output 'PASS timed trials with actual C firmware: F/L/R, deadline STOP, explicit H, manual/sensor aborts'
} finally {
    $sim.StandardInput.Close()
    if(-not $sim.WaitForExit(2000)){$sim.Kill();throw 'Simulator shutdown failed'}
    Check ($sim.ExitCode -eq 0) 'Firmware simulator failed';$sim.Dispose()
}
# A delayed PC loop must discard a queued DRIVE, send STOP, and never extend the window.
$c=New-Hc12Client $true 0;$c.Outbox.Clear();$c.State='Ready';$c.Session=42
$m=New-MotionMeasurement 500;Set-MotionMeasurementKey $m $c W 0
$c.Sequence=6;$c.Pending='DRIVE F 60'
Check (Register-MotionMeasurementWrite $m $c (New-Hc12Frame 42 6 'DRIVE F 60') 100) 'First transmit'
Register-MotionMeasurementReply $m $c (New-Hc12Frame 42 6 'MALL D60 A1 E0').Trim() 500
$c.Sequence=7
Check (-not (Register-MotionMeasurementWrite $m $c (New-Hc12Frame 42 7 'DRIVE F 60') 800)) 'Late-loop queued drive discarded'
Check ($m.Trial.stop_sequence -eq 6) 'STOP expects last transmitted sequence, not discarded queued sequence'
Check ($c.Outbox.Count -eq 1 -and $c.Outbox[0].Trim() -eq 'STOP') 'STOP queued immediately'
$null=Register-MotionMeasurementWrite $m $c "`nSTOP`n" 800
Register-MotionMeasurementReply $m $c (New-Hc12Frame 43 6 'MALL D0 A0 E0').Trim() 850
Register-MotionMeasurementReply $m $c (New-Hc12Frame 42 5 'MALL D0 A0 E0').Trim() 900
Check ($m.Phase -eq 'Stopping') 'Wrong-session/old-sequence STOP reply cannot confirm trial'
Update-MotionMeasurement $m $c 2300
Check ($m.Records[0].result -eq 'stop_unconfirmed') 'Missing STOP reply never reported as success'
# No DRIVE ACK, early H/Q, and start timeout all invalidate measurements.
foreach($key in 'H','Q') {
    $c=New-Hc12Client $true 0;$c.Outbox.Clear();$c.State='Ready';$c.Session=1
    $m=New-MotionMeasurement 500;Set-MotionMeasurementKey $m $c W 0
    Set-MotionMeasurementKey $m $c $key 100
    Check ($m.Phase -eq 'Stopping' -and $c.State -eq 'Fault') 'H/Q during trial must stop, not reconnect'
}
$c=New-Hc12Client $true 0;$c.Outbox.Clear();$c.State='Ready';$c.Session=1
$m=New-MotionMeasurement 500;Set-MotionMeasurementKey $m $c W 0
Update-MotionMeasurement $m $c 3000
Check ($m.Trial.stop_reason -eq 'start_timeout' -and $c.Desired -eq 'STOP') 'Bounded start wait'
$c=New-Hc12Client $false 0;$c.Outbox.Clear();$c.State='Ready';$c.Session=1
$m=New-MotionMeasurement 500;Set-MotionMeasurementKey $m $c W 0
Check ($m.Phase -eq 'Idle' -and $c.Desired -eq 'STOP') 'Monitor client remains locked'
Write-Output 'PASS delayed-loop and reply freshness checks; no serial port opened'
