# PC-side bounded manual trials; no serial access here. Uses hc12-protocol.ps1.
function New-MotionMeasurement([ValidateRange(500,3000)][int]$DurationMs=2000) {
    return @{DurationMs=$DurationMs;Phase='Idle';Trial=$null;Records=[Collections.Generic.List[object]]::new()}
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
    }
    Stop-Hc12Client $Client $Reason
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
    if($Key -notin 'W','J','E') {
        if($Key -in 'A','T') {$Client.Messages.Add('Measurement mode allows only bounded W/J/E trials; A/T disabled.')}
        elseif($Key -eq 'G' -and $Test.Phase -eq 'Idle') {Set-Hc12Key $Client G $Now}
        return
    }
    if($Test.Phase -ne 'Idle' -or $Client.State -ne 'Ready' -or $Client.Pending -or
       $Client.Queue.Count -or $Client.Desired -ne 'STOP' -or -not $Client.Lifted) {
        $Client.Messages.Add('MEASURE: wait for stopped Ready; H is required after each trial.');return
    }
    Set-Hc12Key $Client $Key $Now
    if($Client.Desired -notmatch '^DRIVE [FLR] 60$') {return}
    $Test.Trial=@{schema=1;trial_id=[Guid]::NewGuid().ToString('N');created_utc=[DateTime]::UtcNow.ToString('o')
        command=$Client.Desired;requested_window_ms=$Test.DurationMs;key_ms=$Now;session=$Client.Session
        first_drive_write_ms=$null;first_drive_sequence=$null;drive_ack_ms=$null
        last_write_sequence=$Client.Sequence
        stop_requested_ms=$null;stop_write_ms=$null;stop_ack_ms=$null;stop_sequence=$null
        stop_reason=$null;result=$null;finished_ms=$null
        timing_note='PC write/receive times, not physical motor-on time. No speed is inferred.'}
    $Test.Phase='Starting'
    $Client.Messages.Add("MEASURE: $($Client.Desired), automatic STOP $($Test.DurationMs) ms after first DRIVE write.")
}
function Update-MotionMeasurement($Test,$Client,[long]$Now) {
    if($Test.Phase -in 'Starting','Running') {
        if($Client.State -eq 'Fault') {Stop-MotionMeasurement $Test $Client 'client_fault' $Now}
        elseif($Test.Phase -eq 'Starting' -and $Now-$Test.Trial.key_ms -ge 3000) {
            Stop-MotionMeasurement $Test $Client 'start_timeout' $Now
        } elseif($Test.Phase -eq 'Running' -and $Now-$Test.Trial.first_drive_write_ms -ge $Test.DurationMs) {
            Stop-MotionMeasurement $Test $Client 'duration_elapsed' $Now
        }
    }
    if($Test.Phase -eq 'Stopping' -and $Now-$Test.Trial.stop_requested_ms -ge 1500) {
        Complete-MotionMeasurement $Test $Client 'stop_unconfirmed' $Now
    }
}
function Register-MotionMeasurementWrite($Test,$Client,[string]$Packet,[long]$Now) {
    # Called immediately before SerialPort.Write. False drops a superseded frame.
    Update-MotionMeasurement $Test $Client $Now
    if($Packet.Trim() -eq 'STOP') {
        if($Test.Phase -eq 'Stopping' -and $null -eq $Test.Trial.stop_write_ms) {$Test.Trial.stop_write_ms=$Now}
        return $true
    }
    if($Test.Phase -in 'Stopping','Finished') {return $false}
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
    if($Test.Phase -notin 'Running','Stopping') {return}
    try {$f=Read-Hc12Frame $Line} catch {return}
    if($f.Session -ne $Test.Trial.session) {return}
    if($Test.Phase -eq 'Running' -and $null -eq $Test.Trial.drive_ack_ms -and
       $f.Sequence -eq $Client.Sequence -and $Client.Pending -eq $Test.Trial.command -and
       $f.Payload -eq 'MALL D60 A1 E0') {$Test.Trial.drive_ack_ms=$Now}
    if($Test.Phase -eq 'Stopping' -and $null -ne $Test.Trial.stop_write_ms -and
       $f.Sequence -eq $Test.Trial.stop_sequence -and $f.Payload -eq 'MALL D0 A0 E0') {
        $Test.Trial.stop_ack_ms=$Now
        $result=if($Test.Trial.stop_reason -eq 'duration_elapsed' -and $null -ne $Test.Trial.drive_ack_ms) {'timed_stop_confirmed'} else {'aborted_stop_confirmed'}
        Complete-MotionMeasurement $Test $Client $result $Now
    }
}
