# PC-side timed manual/AUTO and continuous AUTO trials; no serial access here. Uses hc12-protocol.ps1.
function New-MotionMeasurement([ValidateRange(500,3000)][int]$DurationMs=2000,[switch]$Automatic,[switch]$Continuous) {
    if($Continuous -and -not $Automatic) {throw 'Continuous trials require -Automatic.'}
    return @{DurationMs=$DurationMs;Automatic=[bool]$Automatic;Continuous=[bool]$Continuous;Phase='Idle';Trial=$null;Records=[Collections.Generic.List[object]]::new()}
}
function Complete-MotionMeasurement($Test,$Client,[string]$Result,[long]$Now) {
    $Test.Trial.result=$Result;$Test.Trial.finished_ms=$Now
    $Test.Records.Add($Test.Trial.Clone());$Test.Phase='Finished'
    $Client.Messages.Add("MEASURE $Result. Motors remain locked; H then Ready is required for the next trial.")
    if($null -ne $Test.Trial.first_drive_write_ms -and $null -ne $Test.Trial.stop_write_ms) {
        $window=$Test.Trial.stop_write_ms-$Test.Trial.first_drive_write_ms
        $Client.Messages.Add("MEASURE $($Test.Trial.command): PC write window $window ms (not measured wheel motion time).")
    }
}
function Stop-MotionMeasurement($Test,$Client,[string]$Reason,[long]$Now) {
    if($Test.Phase -in 'Starting','Running') {
        $Test.Trial.stop_reason=$Reason;$Test.Trial.stop_requested_ms=$Now
        $Test.Trial.stop_sequence=$Test.Trial.last_write_sequence;$Test.Phase='Stopping'
        if($Reason -eq 'client_fault') {$Test.Trial.stop_fault_detail=$Client.FaultReason}
        if($Test.Trial.last_write_sequence -lt 65535) {$Test.Trial.stop_probe_sequence=$Test.Trial.last_write_sequence+1}
    }
    Stop-Hc12Client $Client $Reason
    # Repeated S/Q clears the outbox; permit a discarded STOP probe to be queued again.
    if($Test.Phase -eq 'Stopping') {$Test.Trial.stop_probe_queued=$false}
}
function Set-MotionMeasurementKey($Test,$Client,[string]$Key,[long]$Now) {
    if($Key -in 'S','0','Q') {Stop-MotionMeasurement $Test $Client 'manual_stop' $Now;return}
    if($Key -eq 'H') {
        if($Test.Phase -in 'Starting','Running','Stopping') {
            if($Test.Phase -ne 'Stopping') {Stop-MotionMeasurement $Test $Client 'cancelled_by_H' $Now}
            return
        }
        $Test.Phase='Idle';$Test.Trial=$null;Set-Hc12Key $Client H $Now;return
    }
    $allowed=if($Test.Automatic){@('A')}else{@('W','J','E')}
    if($Key -notin $allowed) {
        if($Key -in 'A','T','W','J','E') {$Client.Messages.Add('Trial mode accepts only its start key(s); manual/AUTO switching and T are disabled.')}
        elseif($Key -eq 'G' -and $Test.Phase -eq 'Idle') {Set-Hc12Key $Client G $Now}
        return
    }
    if($Test.Phase -ne 'Idle' -or $Client.State -ne 'Ready' -or $Client.Pending -or
       $Client.Queue.Count -or $Client.Desired -ne 'STOP' -or -not $Client.Lifted) {
        $Client.Messages.Add('MEASURE: wait for stopped Ready; H is required after each trial.');return
    }
    Set-Hc12Key $Client $Key $Now
    if($Test.Automatic) {
        if($Client.Desired -ne 'AUTO KEEP') {return}
        $command='AUTO START'
    } else {
        if($Client.Desired -notmatch '^DRIVE [FLR] 60$') {return}
        $command=$Client.Desired
    }
    $Test.Trial=@{schema=1;trial_id=[Guid]::NewGuid().ToString('N');created_utc=[DateTime]::UtcNow.ToString('o')
        mode=$(if($Test.Automatic){'automatic'}else{'manual'});command=$command;continuous=$Test.Continuous;requested_window_ms=$(if($Test.Continuous){$null}else{$Test.DurationMs});key_ms=$Now;session=$Client.Session
        first_drive_write_ms=$null;first_drive_sequence=$null;drive_ack_ms=$null
        last_write_sequence=$Client.Sequence
        stop_requested_ms=$null;stop_write_ms=$null;stop_ack_ms=$null;stop_sequence=$null
        stop_probe_sequence=$null;stop_probe_write_ms=$null;stop_probe_attempts=0;stop_probe_queued=$false
        stop_ack_method=$null;stop_fault_detail=$null
        stop_reason=$null;result=$null;finished_ms=$null;board_replies=@();board_replies_dropped=0
        timing_note='PC write/receive times, not physical motor-on time. No speed is inferred.'}
    $Test.Phase='Starting'
    if($Test.Continuous) {$Client.Messages.Add("MEASURE: $command, continuous trial; S/0 stops, Q stops and quits. No duration STOP.")}
    else {$Client.Messages.Add("MEASURE: $command, automatic STOP $($Test.DurationMs) ms after its first write.")}
}
function Update-MotionMeasurement($Test,$Client,[long]$Now) {
    if($Test.Phase -in 'Starting','Running') {
        if($Client.State -eq 'Fault') {Stop-MotionMeasurement $Test $Client 'client_fault' $Now}
        elseif($Test.Phase -eq 'Starting' -and $Now-$Test.Trial.key_ms -ge 3000) {
            Stop-MotionMeasurement $Test $Client 'start_timeout' $Now
        } elseif(-not $Test.Continuous -and $Test.Phase -eq 'Running' -and $Now-$Test.Trial.first_drive_write_ms -ge $Test.DurationMs) {
            Stop-MotionMeasurement $Test $Client 'duration_elapsed' $Now
        }
    }
    if($Test.Phase -eq 'Stopping' -and $Now-$Test.Trial.stop_requested_ms -ge 1500) {
        Complete-MotionMeasurement $Test $Client 'stop_unconfirmed' $Now
    }
    # A lost command leaves raw STOP replies at the board's older sequence.
    # Probe with a new STOP sequence; retry only STOP, within the original wait.
    if($Test.Phase -eq 'Stopping' -and $null -ne $Test.Trial.stop_write_ms -and
       $null -ne $Test.Trial.stop_probe_sequence -and -not $Test.Trial.stop_probe_queued -and
       $Test.Trial.stop_probe_attempts -lt 3 -and $Now-$Test.Trial.stop_write_ms -ge 250 -and
       ($null -eq $Test.Trial.stop_probe_write_ms -or $Now-$Test.Trial.stop_probe_write_ms -ge 400)) {
        $Test.Trial.stop_probe_queued=$true
        $Client.Outbox.Add(("`n"+(New-Hc12Frame $Test.Trial.session $Test.Trial.stop_probe_sequence 'STOP CHECK')))
    }
}
function Register-MotionMeasurementWrite($Test,$Client,[string]$Packet,[long]$Now) {
    # Called immediately before SerialPort.Write. False drops a superseded frame.
    Update-MotionMeasurement $Test $Client $Now
    if($Packet.Trim() -eq 'STOP') {
        if($Test.Phase -eq 'Stopping' -and $null -eq $Test.Trial.stop_write_ms) {$Test.Trial.stop_write_ms=$Now}
        return $true
    }
    if($Test.Phase -eq 'Stopping') {
        try {$probe=Read-Hc12Frame $Packet.Trim()} catch {return $false}
        if($Test.Trial.stop_probe_queued -and $probe.Payload -eq 'STOP CHECK' -and
           $probe.Session -eq $Test.Trial.session -and $probe.Sequence -eq $Test.Trial.stop_probe_sequence) {
            $Test.Trial.stop_probe_queued=$false;$Test.Trial.stop_probe_write_ms=$Now
            $Test.Trial.stop_probe_attempts++
            return $true
        }
        return $false
    }
    if($Test.Phase -eq 'Finished') {return $false}
    if($Test.Phase -in 'Starting','Running') {
        try {$f=Read-Hc12Frame $Packet.Trim()} catch {return $true}
        $Test.Trial.last_write_sequence=$f.Sequence
        if($Test.Phase -eq 'Starting' -and $f.Payload -eq $Test.Trial.command) {
            $Test.Trial.first_drive_write_ms=$Now;$Test.Trial.first_drive_sequence=$f.Sequence
            $Test.Phase='Running'
        }
    }
    return $true
}
function Register-MotionMeasurementReply($Test,$Client,[string]$Line,[long]$Now) {
    if($Test.Phase -notin 'Starting','Running','Stopping') {return}
    try {$f=Read-Hc12Frame $Line} catch {return}
    if($f.Session -ne $Test.Trial.session) {return}
    # Preserve applied replies/faults for diagnosis; neither a reply nor a KEEP
    # may reset the window measured from the first AUTO START/DRIVE write.
    # Continuous trials retain the latest replies, including late faults and STOP.
    if($Test.Continuous -and $Test.Trial.board_replies.Count -ge 64) {
        $Test.Trial.board_replies=@($Test.Trial.board_replies | Select-Object -Skip 1)
        $Test.Trial.board_replies_dropped++
    }
    if($Test.Trial.board_replies.Count -lt 64) {
        $Test.Trial.board_replies+=@{pc_ms=$Now;sequence=$f.Sequence;payload=$f.Payload}
    }
    $ackOk=if($Test.Automatic) {
        $f.Payload -eq 'AS D0 A1 E0' -or $f.Payload -match '^A[FLR] D60 A1 E0$'
    } else {$f.Payload -eq 'MALL D60 A1 E0'}
    $pendingOk=if($Test.Automatic) {$Client.Pending -in 'AUTO START','AUTO KEEP'}else{$Client.Pending -eq $Test.Trial.command}
    if($Test.Phase -eq 'Running' -and $null -eq $Test.Trial.drive_ack_ms -and
       $f.Sequence -eq $Client.Sequence -and $pendingOk -and $ackOk) {$Test.Trial.drive_ack_ms=$Now}
    if($Test.Phase -eq 'Stopping' -and $f.Payload -match ' E[1-9]$') {
        $Client.Messages.Add('Board while stopping: '+$f.Payload+' (sequence '+$f.Sequence+')')
    }
    $stoppedOk=$f.Payload -eq 'MALL D0 A0 E0' -or ($Test.Automatic -and $f.Payload -eq 'AS D0 A0 E0')
    if($Test.Phase -eq 'Stopping' -and $null -ne $Test.Trial.stop_write_ms -and
       $stoppedOk -and ($f.Sequence -eq $Test.Trial.stop_sequence -or
       ($null -ne $Test.Trial.stop_probe_write_ms -and $f.Sequence -eq $Test.Trial.stop_probe_sequence))) {
        $Test.Trial.stop_ack_method=$(if($f.Sequence -eq $Test.Trial.stop_sequence){'raw_stop'}else{'sequenced_stop'})
        $Test.Trial.stop_ack_ms=$Now
        $result=if($Test.Trial.stop_reason -eq 'duration_elapsed' -and $null -ne $Test.Trial.drive_ack_ms) {'timed_stop_confirmed'} elseif($Test.Continuous -and $Test.Trial.stop_reason -eq 'manual_stop' -and $null -ne $Test.Trial.drive_ack_ms) {'manual_stop_confirmed'} else {'aborted_stop_confirmed'}
        Complete-MotionMeasurement $Test $Client $result $Now
    }
}
