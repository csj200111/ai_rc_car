$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../tools/hc12-protocol.ps1')
. (Join-Path $PSScriptRoot '../../tools/motion-measurement.ps1')
function Check($ok,$why) {if(-not $ok){throw $why}}
$start=[Diagnostics.ProcessStartInfo]::new()
$start.FileName=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../output/ai-floor-2026-12-07/radio_ai_sim.exe'))
$start.UseShellExecute=$false;$start.CreateNoWindow=$true
$start.RedirectStandardInput=$true;$start.RedirectStandardOutput=$true
$sim=[Diagnostics.Process]::Start($start)
function Exchange([string]$line,[long]$now) {
    $sim.StandardInput.WriteLine("$now|$line");$sim.StandardInput.Flush()
    $read=$sim.StandardOutput.ReadLineAsync()
    if(-not $read.Wait(2000)){throw 'Simulator did not respond'}
    return $read.Result
}
function Receive($c,$m,[string]$line,[long]$now) {
    if($line -eq 'NONE'){return}
    Register-MotionMeasurementReply $m $c $line $now
    Update-Hc12Client $c $line $now
}
function Pump($c,$m,[long]$now) {
    Update-MotionMeasurement $m $c $now;Update-Hc12Client $c '' $now;Update-MotionMeasurement $m $c $now
    while($c.Outbox.Count) {
        $packets=@($c.Outbox);$c.Outbox.Clear()
        foreach($packet in $packets) {
            if(-not (Register-MotionMeasurementWrite $m $c $packet $now)){continue}
            foreach($line in $packet.Split("`n")) {
                if($line){Receive $c $m (Exchange $line $now) $now}
            }
        }
    }
}
try {
    $c=New-Hc12Client $true 0;$m=New-MotionMeasurement 1000 -Automatic
    for($t=0;$t -le 1200;$t+=50){Pump $c $m $t}
    Check ($c.State -eq 'Ready' -and $c.Desired -eq 'STOP') 'Stopped ready'
    foreach($key in 'W','J','E','T'){Set-MotionMeasurementKey $m $c $key 1250}
    Check ($c.Queue.Count -eq 0 -and -not $c.Silent -and $m.Phase -eq 'Idle') 'AUTO trial blocks manual and silence keys'
    Set-MotionMeasurementKey $m $c A 1300
    for($t=1300;$t -le 2450;$t+=50){
        if($t -eq 1900){Set-MotionMeasurementKey $m $c A $t}
        Pump $c $m $t
    }
    Check ($m.Phase -eq 'Running' -and $m.Trial.first_drive_write_ms -eq 1500) 'Timer starts at AUTO START, repeated A cannot extend'
    Check ($null -ne $m.Trial.drive_ack_ms -and $m.Trial.command -eq 'AUTO START') 'Actual AUTO armed ACK captured'
    Pump $c $m 2500
    if($m.Phase -ne 'Finished') {Write-Output ($m.Trial|ConvertTo-Json -Depth 5);Write-Output ($c.Messages -join "`n")}
    Check ($m.Records.Count -eq 1 -and $m.Records[0].result -eq 'timed_stop_confirmed') 'AI firmware confirms deadline STOP'
    Check ($m.Records[0].stop_write_ms-$m.Records[0].first_drive_write_ms -eq 1000) '1000ms write window'
    Check (@($m.Records[0].board_replies|Where-Object {$_.payload -eq 'AF D60 A1 E0'}).Count -gt 0) 'Actual AI forward output, not only arming'
    Set-MotionMeasurementKey $m $c A 2600;Pump $c $m 2600
    Check ($c.Desired -eq 'STOP' -and $c.State -eq 'Fault') 'Completion cannot restart'
    $now=3000
    foreach($fault in '!SENSOR','!INVALID','S','H','Q') {
        $null=Exchange '!HEALTHY' $now
        Set-MotionMeasurementKey $m $c H $now
        for($t=$now;$t -le $now+1200;$t+=50){Pump $c $m $t}
        Check ($c.State -eq 'Ready' -and $c.Desired -eq 'STOP') 'H reconnects stopped'
        Set-MotionMeasurementKey $m $c A ($now+1300)
        for($t=$now+1300;$t -le $now+1900;$t+=50){Pump $c $m $t}
        Check ($m.Phase -eq 'Running') 'Fault trial running'
        if($fault.StartsWith('!')) {Receive $c $m (Exchange $fault ($now+1950)) ($now+1950)}
        else {Set-MotionMeasurementKey $m $c $fault ($now+1950)}
        Pump $c $m ($now+1950)
        $r=$m.Records[$m.Records.Count-1]
        Check ($r.result -eq 'aborted_stop_confirmed' -and $c.Desired -eq 'STOP') "Abort and stop: $fault"
        if($fault.StartsWith('!')) {
            $code=if($fault -eq '!SENSOR'){'E9$'}else{'E7$'}
            Check (@($r.board_replies|Where-Object {$_.payload -match $code}).Count -gt 0) 'Fault code retained in trial record'
        }
        Set-MotionMeasurementKey $m $c A ($now+2000)
        Check ($c.Desired -eq 'STOP') 'No restart after fault'
        $now+=3000
    }
    Write-Output 'PASS actual AI C + PC AUTO trial: armed/applied replies, deadline STOP, no restart, E9/E7 records, manual S/H/Q aborts'

    # Continuous mode runs beyond the old limit but retains every stop path.
    foreach($fault in 'S','0','H','Q','!SENSOR','!INVALID','TIMEOUT') {
        $null=Exchange '!STRAIGHT' $now
        $m=New-MotionMeasurement -Automatic -Continuous
        Set-MotionMeasurementKey $m $c H $now
        for($t=$now;$t -le $now+1200;$t+=50){Pump $c $m $t}
        Check ($c.State -eq 'Ready' -and $c.Desired -eq 'STOP') 'Continuous startup remains stopped'
        foreach($key in 'W','J','E','T'){Set-MotionMeasurementKey $m $c $key ($now+1250)}
        Check ($c.Queue.Count -eq 0 -and -not $c.Silent) 'Continuous mode rejects manual/silence keys'
        Set-MotionMeasurementKey $m $c A ($now+1300)
        $end=$now+$(if($fault -eq 'S'){16500}else{5500})
        for($t=$now+1300;$t -le $end;$t+=50){
            if($t -eq $now+4500){Set-MotionMeasurementKey $m $c A $t}
            Pump $c $m $t
        }
        Check ($m.Phase -eq 'Running' -and $null -eq $m.Trial.stop_reason -and $c.Desired -eq 'AUTO KEEP') 'Continuous AUTO survives old 3-second limit'
        Check ($m.Trial.first_drive_write_ms -eq $now+1500 -and $null -eq $m.Trial.requested_window_ms -and $m.Trial.continuous) 'Continuous timing metadata and repeated A'
        if($fault -eq 'S') {Check ($m.Trial.board_replies_dropped -gt 0 -and $m.Trial.board_replies.Count -eq 64) 'Long-run telemetry stays bounded'}
        if($fault -eq 'TIMEOUT') {
            # Send a KEEP but lose its reply: normal client timeout must still stop.
            Update-Hc12Client $c '' ($end+200)
            $packets=@($c.Outbox);$c.Outbox.Clear()
            foreach($packet in $packets) {
                Check (Register-MotionMeasurementWrite $m $c $packet ($end+200)) 'Continuous KEEP write'
                foreach($line in $packet.Split("`n")){if($line){$null=Exchange $line ($end+200)}}
            }
            Check ($c.Pending -eq 'AUTO KEEP') 'Unacknowledged KEEP pending'
            $end+=900
        } elseif($fault.StartsWith('!')) {Receive $c $m (Exchange $fault ($end+50)) ($end+50)}
        else {Set-MotionMeasurementKey $m $c $fault ($end+50)}
        Pump $c $m ($end+50)
        $r=$m.Records[$m.Records.Count-1]
        $expected=if($fault -in 'S','0','Q'){'manual_stop_confirmed'}else{'aborted_stop_confirmed'}
        Check ($m.Phase -eq 'Finished' -and $r.result -eq $expected -and $c.Desired -eq 'STOP') "Continuous stop: $fault"
        Check ($r.board_replies[-1].payload -eq 'AS D0 A0 E0') 'Last STOP retained even after telemetry cap'
        if($fault.StartsWith('!')) {
            $code=if($fault -eq '!SENSOR'){'E9$'}else{'E7$'}
            Check (@($r.board_replies|Where-Object {$_.payload -match $code}).Count -gt 0) 'Continuous safety fault retained'
        }
        Set-MotionMeasurementKey $m $c A ($end+100)
        Check ($c.Desired -eq 'STOP') 'Continuous mode cannot restart after stop/fault'
        $now=$end+1000
    }
    Write-Output 'PASS continuous AI: beyond 3 seconds, bounded recent telemetry, S/0/H/Q, E9/E7, radio timeout, no restart'


    # Last KEEP is written by the PC but lost before the board: reproduce N/N-1.
    foreach($loss in 'keep','raw_stop','probe','probe_reply','all_replies') {
        $null=Exchange '!STRAIGHT' $now
        $m=New-MotionMeasurement -Automatic -Continuous
        Set-MotionMeasurementKey $m $c H $now
        for($t=$now;$t -le $now+1200;$t+=50){Pump $c $m $t}
        Set-MotionMeasurementKey $m $c A ($now+1300)
        for($t=$now+1300;$t -le $now+1900;$t+=50){Pump $c $m $t}
        Check ($m.Phase -eq 'Running') 'Lost-frame scenario starts normally'
        Update-Hc12Client $c '' ($now+2100)
        $packet=$c.Outbox[0];$c.Outbox.Clear()
        Check (Register-MotionMeasurementWrite $m $c $packet ($now+2100)) 'Lost KEEP recorded as written'
        Check ((Read-Hc12Frame $packet.Trim()).Payload -eq 'AUTO KEEP') 'Only KEEP is lost'
        $lastAccepted=$m.Trial.last_write_sequence-1
        $rawObserved=$false;$probes=0
        for($t=$now+2800;$t -le $now+4400;$t+=50) {
            Update-Hc12Client $c '' $t;Update-MotionMeasurement $m $c $t
            $packets=@($c.Outbox);$c.Outbox.Clear()
            foreach($packet in $packets) {
                if(-not (Register-MotionMeasurementWrite $m $c $packet $t)){continue}
                $raw=$packet.Trim() -eq 'STOP'
                if(-not $raw) {
                    $f=Read-Hc12Frame $packet.Trim()
                    Check ($f.Payload -eq 'STOP CHECK') 'After timeout, no motion/rearm may be transmitted'
                    $probes++
                }
                if(($raw -and $loss -eq 'raw_stop') -or (-not $raw -and $loss -eq 'probe' -and $probes -eq 1)){continue}
                foreach($line in $packet.Split("`n")) {
                    if(-not $line){continue}
                    $reply=Exchange $line $t
                    if($reply -eq 'NONE'){continue}
                    if($raw){
                        Check ((Read-Hc12Frame $reply).Sequence -eq $lastAccepted) 'Raw STOP reports board N-1, not last PC write N'
                        $rawObserved=$true
                    }
                    if($loss -eq 'all_replies' -or (-not $raw -and $loss -eq 'probe_reply' -and $probes -eq 1)){continue}
                    Receive $c $m $reply $t
                    if($raw){Check ($m.Phase -eq 'Stopping') 'Older raw STOP response must not confirm last write'}
                }
            }
        }
        $r=$m.Records[0]
        Check ($r.stop_fault_detail -eq 'Radio acknowledgement timeout.') 'Original failure retained'
        if($loss -eq 'all_replies') {
            Check ($r.result -eq 'stop_unconfirmed' -and $r.stop_probe_attempts -eq 3) 'Probe retries bounded; no ACK means no confirmation'
        } else {
            Check ($r.result -eq 'aborted_stop_confirmed' -and $r.stop_ack_method -eq 'sequenced_stop') "Correlated stop despite loss: $loss"
            Check ($r.stop_probe_sequence -eq $r.last_write_sequence+1) 'STOP probe has a fresh sequence'
            if($loss -in 'probe','probe_reply'){Check ($probes -eq 2) 'Lost STOP probe/reply recovered by STOP-only retry'}
        }
        Check ($probes -le 3 -and $c.State -eq 'Fault' -and $c.Desired -eq 'STOP') 'Confirmation cannot restart motion'
        Set-MotionMeasurementKey $m $c A ($now+4500)
        Check ($c.Desired -eq 'STOP') 'Explicit H still required after STOP CHECK'
        $now+=5000
    }
    Write-Output 'PASS lost KEEP N/N-1 reproduction, lost raw STOP/probe/reply recovery, bounded retries, retained fault, no motion restart'

} finally {
    $sim.StandardInput.Close()
    if(-not $sim.WaitForExit(2000)){$sim.Kill();throw 'Simulator shutdown failed'}
    Check ($sim.ExitCode -eq 0) 'Firmware simulator failed';$sim.Dispose()
}
# Deadline must win over queued KEEP packets, without falsely using their sequence for STOP.
$c=New-Hc12Client $true 0;$c.Outbox.Clear();$c.State='Ready';$c.Session=42
$m=New-MotionMeasurement 500 -Automatic;Set-MotionMeasurementKey $m $c A 0
$c.Sequence=6;$c.Pending='AUTO START'
Check (Register-MotionMeasurementWrite $m $c (New-Hc12Frame 42 6 'AUTO START') 100) 'First AUTO start'
Register-MotionMeasurementReply $m $c (New-Hc12Frame 42 6 'AS D0 A1 E0').Trim() 150
$c.Sequence=7;$c.Pending='AUTO KEEP'
Check (-not (Register-MotionMeasurementWrite $m $c (New-Hc12Frame 42 7 'AUTO KEEP') 800)) 'Late KEEP dropped'
Check ($m.Trial.stop_sequence -eq 6 -and $c.Desired -eq 'STOP') 'STOP uses last sent sequence'
$null=Register-MotionMeasurementWrite $m $c "`nSTOP`n" 800
foreach($reply in (New-Hc12Frame 43 6 'MALL D0 A0 E0'),(New-Hc12Frame 42 5 'MALL D0 A0 E0')) {
    Register-MotionMeasurementReply $m $c $reply.Trim() 850
}
Check ($m.Phase -eq 'Stopping') 'Wrong session/stale sequence cannot confirm STOP'
Update-MotionMeasurement $m $c 2300
Check ($m.Records[0].result -eq 'stop_unconfirmed') 'Missing STOP acknowledgement is never a pass'
# No automatic start in monitor mode; finite start wait; invalid AUTO ACK cannot pass.
$c=New-Hc12Client $false 0;$c.Outbox.Clear();$c.State='Ready';$c.Session=1
$m=New-MotionMeasurement 500 -Automatic;Set-MotionMeasurementKey $m $c A 0
Check ($m.Phase -eq 'Idle') 'Monitor lock maintained'
$c.Lifted=$true;Set-MotionMeasurementKey $m $c A 0
Update-MotionMeasurement $m $c 3000
Check ($m.Trial.stop_reason -eq 'start_timeout') 'Start bounded before AUTO START write'
$c=New-Hc12Client $true 0;$c.Outbox.Clear();$c.State='Ready';$c.Session=42
$m=New-MotionMeasurement 500 -Automatic;Set-MotionMeasurementKey $m $c A 0
$c.Sequence=6;$c.Pending='AUTO START'
$null=Register-MotionMeasurementWrite $m $c (New-Hc12Frame 42 6 'AUTO START') 100
Register-MotionMeasurementReply $m $c (New-Hc12Frame 42 6 'AF D60 A0 E0').Trim() 150
Check ($null -eq $m.Trial.drive_ack_ms) 'Unarmed AUTO response cannot validate trial'
Update-MotionMeasurement $m $c 600
$null=Register-MotionMeasurementWrite $m $c "`nSTOP`n" 600
Register-MotionMeasurementReply $m $c (New-Hc12Frame 42 6 'MALL D0 A0 E0').Trim() 650
Check ($m.Records[0].result -eq 'aborted_stop_confirmed') 'No valid AUTO acknowledgement, no successful timed trial'
# Conflicting CLI modes fail before port discovery/opening.
$console=Join-Path $PSScriptRoot '../../tools/tc275-hc12-console.ps1'
foreach($flags in @(@('-AutoTrial','-MeasureMotion'),@('-AutoTrial','-LiftedTest'))) {
    $rejected=$false
    try {if($flags[1] -eq '-MeasureMotion'){& $console -AutoTrial -MeasureMotion}else{& $console -AutoTrial -LiftedTest}}
    catch {$rejected=$_.Exception.Message -like 'Choose one:*'}
    Check $rejected 'Conflicting modes rejected before port access'
}
Write-Output 'PASS AUTO trial: late KEEP, STOP freshness/timeout, monitor lock, startup timeout, missing ACK, conflicting modes; no serial port opened'

foreach($other in 'AutoTrial','MeasureMotion','LiftedTest','DurationMs') {
    $flags=@{AutoContinuous=$true};$flags[$other]=$(if($other -eq 'DurationMs'){1000}else{$true})
    $rejected=$false
    try {& $console @flags} catch {$rejected=$_.Exception.Message -like 'Choose one:*' -or $_.Exception.Message -eq '-DurationMs cannot be used with -AutoContinuous.'}
    Check $rejected "Continuous conflicting option rejected before port access: $other"
}
$c=New-Hc12Client $false 0;$c.Outbox.Clear();$c.State='Ready';$c.Session=42
$m=New-MotionMeasurement -Automatic -Continuous
Set-MotionMeasurementKey $m $c A 0
Check ($m.Phase -eq 'Idle') 'Continuous monitor lock'
$c.Lifted=$true;Set-MotionMeasurementKey $m $c A 0
Update-MotionMeasurement $m $c 3000
Check ($m.Trial.stop_reason -eq 'start_timeout') 'Continuous start timeout retained'
Update-MotionMeasurement $m $c 4500
Check ($m.Records[0].result -eq 'stop_unconfirmed') 'Continuous missing STOP ACK is not success'
Write-Output 'PASS continuous option conflicts, monitor lock, startup timeout and missing STOP ACK; no serial port opened'

# Fresh STOP-check responses cannot acknowledge an unsent probe or another session.
$c=New-Hc12Client $true 0;$c.Outbox.Clear();$c.State='Ready';$c.Session=42
$m=New-MotionMeasurement -Automatic -Continuous;Set-MotionMeasurementKey $m $c A 0
$c.Sequence=26;$c.Pending='AUTO KEEP'
$null=Register-MotionMeasurementWrite $m $c (New-Hc12Frame 42 26 'AUTO START') 100
Stop-MotionMeasurement $m $c 'manual_stop' 200
$null=Register-MotionMeasurementWrite $m $c "`nSTOP`n" 200
Register-MotionMeasurementReply $m $c (New-Hc12Frame 42 27 'AS D0 A0 E0').Trim() 250
Check ($m.Phase -eq 'Stopping') 'Unsent probe response rejected'
Update-MotionMeasurement $m $c 450
Check $m.Trial.stop_probe_queued 'Probe queued after raw STOP grace'
Set-MotionMeasurementKey $m $c S 450
Check (-not $m.Trial.stop_probe_queued -and $m.Trial.stop_requested_ms -eq 200) 'Repeated S discards queued probe without extending wait'
Update-MotionMeasurement $m $c 460
$probe=$c.Outbox[$c.Outbox.Count-1]
Check (Register-MotionMeasurementWrite $m $c $probe 460) 'Discarded probe can be sent after repeated S'
Register-MotionMeasurementReply $m $c (New-Hc12Frame 43 27 'AS D0 A0 E0').Trim() 500
Register-MotionMeasurementReply $m $c (New-Hc12Frame 42 25 'AS D0 A0 E0').Trim() 500
Check ($m.Phase -eq 'Stopping') 'Different session and old board sequence rejected after probe'
Register-MotionMeasurementReply $m $c (New-Hc12Frame 42 27 'AS D0 A0 E0').Trim() 550
Check ($m.Records[0].stop_ack_method -eq 'sequenced_stop') 'Matching actually written probe confirms STOP'
# Sequence exhaustion must not wrap the confirmation token.
$c=New-Hc12Client $true 0;$c.Outbox.Clear();$c.State='Ready';$c.Session=42
$m=New-MotionMeasurement -Automatic -Continuous;Set-MotionMeasurementKey $m $c A 0
$null=Register-MotionMeasurementWrite $m $c (New-Hc12Frame 42 65535 'AUTO START') 100
Stop-MotionMeasurement $m $c 'manual_stop' 200
$null=Register-MotionMeasurementWrite $m $c "`nSTOP`n" 200
$c.Outbox.Clear();Update-MotionMeasurement $m $c 500
Check ($null -eq $m.Trial.stop_probe_sequence -and $c.Outbox.Count -eq 0) 'No wrapped probe sequence'
Write-Output 'PASS STOP-check freshness, repeated S, wrong session/old sequence, sequence exhaustion'
