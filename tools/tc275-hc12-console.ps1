param([string]$PortName,[string]$UsbPort,[switch]$LiftedTest,[switch]$WirelessOnly,
    [switch]$MeasureMotion,[switch]$AutoTrial,[switch]$AutoContinuous,[ValidateRange(500,3000)][int]$DurationMs=2000)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'hc12-protocol.ps1')
. (Join-Path $PSScriptRoot 'motion-measurement.ps1')
if(([int][bool]$MeasureMotion + [int][bool]$AutoTrial + [int][bool]$AutoContinuous + [int][bool]$LiftedTest) -gt 1) {throw 'Choose one: -MeasureMotion, -AutoTrial, -AutoContinuous, or -LiftedTest.'}
if($AutoContinuous -and $PSBoundParameters.ContainsKey('DurationMs')) {throw '-DurationMs cannot be used with -AutoContinuous.'}
$automatic=[bool]($AutoTrial -or $AutoContinuous)
$measurement=$null
if($MeasureMotion -or $automatic) {
    $measurement=New-MotionMeasurement $DurationMs -Automatic:$automatic -Continuous:$AutoContinuous;$measurement.Saved=0
    $measurementDirectory=Join-Path $PSScriptRoot $(if($automatic){'../output/ai-floor-trials'}else{'../output/motion-measurement'})
    $null=[IO.Directory]::CreateDirectory($measurementDirectory)
}
function Save-MeasurementRecords {
    if(-not $measurement) {return}
    while($measurement.Saved -lt $measurement.Records.Count) {
        $record=$measurement.Records[$measurement.Saved]
        $path=Join-Path $measurementDirectory ($record.trial_id+'.json')
        [IO.File]::WriteAllText($path,($record|ConvertTo-Json -Depth 5),[Text.UTF8Encoding]::new($false))
        Write-Host ('Measurement record: '+[IO.Path]::GetFullPath($path))
        $measurement.Saved++
    }
}
Write-Host ('Available ports: '+(([IO.Ports.SerialPort]::GetPortNames()|Sort-Object)-join ', '))
if(-not $WirelessOnly -and -not $UsbPort) {$UsbPort=Read-Host 'TC275 USB COM port (grant radio ownership)'}
if(-not $PortName) {$PortName=Read-Host 'PL2303TA + HC-12 COM port (9600 baud)'}
if(-not $WirelessOnly -and $PortName -eq $UsbPort) {throw 'USB and HC-12 ports must be different.'}
if([Console]::IsInputRedirected) {throw 'Use an interactive PowerShell console.'}

if(-not $WirelessOnly) {
    # Explicit USB grant while stopped. This never sends ARM or a motion command.
    $usb=[IO.Ports.SerialPort]::new($UsbPort,115200)
    $usb.WriteTimeout=150;$usb.ReadTimeout=150;$usb.DtrEnable=$false;$usb.RtsEnable=$false
    try {
        $usb.Open();$usb.DiscardInBuffer();$usb.Write("`nLINK USB`nSTOP`n")
        $wait=[Diagnostics.Stopwatch]::StartNew();$buffer='';$stopped=$false
        while($wait.ElapsedMilliseconds -lt 3000 -and -not $stopped) {
            $buffer+=$usb.ReadExisting()
            if($buffer -match '(?m)^M(?:ALL|AB|RL|RR|RB|A|B) D0 A0 E0\r?$') {$stopped=$true}
            if($buffer.Length -gt 4096) {throw 'USB reply overflow.'}
            Start-Sleep -Milliseconds 10
        }
        if(-not $stopped) {throw 'USB STOP confirmation missing. Check firmware/RUN and close the other console.'}
        $usb.Write("LINK RADIO`n");$buffer='';$wait.Restart();$granted=$false
        while($wait.ElapsedMilliseconds -lt 3000 -and -not $granted) {
            $buffer+=$usb.ReadExisting()
            if($buffer -match '(?m)^LINK R1 E0\r?$') {$granted=$true}
            if($buffer.Length -gt 4096) {throw 'USB reply overflow.'}
            Start-Sleep -Milliseconds 10
        }
        if(-not $granted) {throw 'Radio ownership grant missing. Check new firmware and radio_ready.'}
    } finally {
        if($usb.IsOpen) {$usb.Close()};$usb.Dispose()
    }
}

$radio=[IO.Ports.SerialPort]::new($PortName,9600)
$radio.WriteTimeout=150;$radio.ReadTimeout=150;$radio.DtrEnable=$false;$radio.RtsEnable=$false
$clock=[Diagnostics.Stopwatch]::StartNew();$client=New-Hc12Client ([bool]($LiftedTest -or $MeasureMotion -or $automatic)) 0 ([bool]$WirelessOnly)
$buffer='';$done=$false
try {
    $radio.Open();$radio.DiscardInBuffer()
    if($WirelessOnly) {
        Write-Host 'Wireless-only startup: requesting a stopped radio session; no TC275 USB port is opened.'
        Write-Host 'B8 firmware restores valid board Flash calibration at boot; without a valid copy it uses defaults. PC profiles are not loaded automatically.'
    } else { Write-Host 'USB ownership granted to HC-12. Calibration uses current RAM values (including any boot restore from board Flash).' }
    if($AutoContinuous) {
        Write-Host 'Continuous floor AUTO trial: confirm firmware ai_mode=2. A starts; no duration STOP. S/0 stops, H reconnects stopped, Q stops and quits. W/J/E/T disabled.'
    } elseif($AutoTrial) {
        Write-Host 'Timed floor AUTO trial: confirm firmware ai_mode=2. A starts, S/0 stops, H reconnects stopped. W/J/E/T disabled.'
        Write-Host ('PC command window: '+$DurationMs+' ms from AUTO START write; not physical motor-on time.')
    } elseif($MeasureMotion) {
        Write-Host 'Timed floor measurement: W=forward J=left E=right, 60% driven wheels. S/0=STOP. H reconnects stopped between trials. A/T disabled.'
        Write-Host ('PC command window: '+$DurationMs+' ms. Radio delay and coast time are not measured motor-on time.')
    } else {Write-Host 'Raised-wheel test only. S/0=emergency stop; H=new stopped session after S/fault. No automatic restart.'}
    while(-not $done) {
        if([Console]::KeyAvailable) {
            $key=[Console]::ReadKey($true).KeyChar.ToString().ToUpperInvariant()
            if($measurement) {Set-MotionMeasurementKey $measurement $client $key $clock.ElapsedMilliseconds}
            elseif($key -ne 'Q') {Set-Hc12Key $client $key $clock.ElapsedMilliseconds}
            if($key -eq 'Q') {$done=$true;break}
        }
        $buffer+=$radio.ReadExisting()
        if($buffer.Length -gt 2048) {throw 'Radio RX overflow.'}
        while($buffer.Contains("`n")) {
            $end=$buffer.IndexOf("`n");$line=$buffer.Substring(0,$end).TrimEnd("`r")
            $buffer=$buffer.Substring($end+1)
            if($measurement) {Register-MotionMeasurementReply $measurement $client $line $clock.ElapsedMilliseconds}
            Update-Hc12Client $client $line $clock.ElapsedMilliseconds
        }
        if($measurement) {Update-MotionMeasurement $measurement $client $clock.ElapsedMilliseconds}
        Update-Hc12Client $client '' $clock.ElapsedMilliseconds
        if($measurement) {Update-MotionMeasurement $measurement $client $clock.ElapsedMilliseconds}
        while($client.Outbox.Count) {
            $packets=@($client.Outbox);$client.Outbox.Clear()
            foreach($packet in $packets) {
                if($measurement -and -not (Register-MotionMeasurementWrite $measurement $client $packet $clock.ElapsedMilliseconds)) {continue}
                $radio.Write($packet)
            }
        }
        Save-MeasurementRecords
        foreach($message in $client.Messages) {
            if($AutoContinuous -and $message.StartsWith('Ready.')) {Write-Host 'Ready. AUTO CONTINUOUS A=start avoidance, S=STOP, H=new stopped session, Q=quit.'}
            elseif($AutoTrial -and $message.StartsWith('Ready.')) {Write-Host 'Ready. AUTO TRIAL A=start timed avoidance, S=STOP, H=new stopped session, Q=quit.'}
            elseif($MeasureMotion -and $message.StartsWith('Ready.')) {Write-Host 'Ready. MEASURE W=forward J=left E=right; automatic STOP, H=new stopped session, S=STOP, Q=quit.'}
            else {Write-Host $message}
        };$client.Messages.Clear()
        Start-Sleep -Milliseconds 10
    }
} finally {
    if($radio.IsOpen) {
        try {
            if($measurement -and $measurement.Phase -in 'Starting','Running') {Stop-MotionMeasurement $measurement $client 'console_exit' $clock.ElapsedMilliseconds}
            if($measurement) {$null=Register-MotionMeasurementWrite $measurement $client "`nSTOP`n" $clock.ElapsedMilliseconds}
            $radio.Write("`nSTOP`n")
            if($measurement -and $measurement.Phase -eq 'Stopping') {
                while($measurement.Phase -eq 'Stopping') {
                    $buffer+=$radio.ReadExisting()
                    if($buffer.Length -gt 2048) {throw 'Radio RX overflow during STOP.'}
                    while($buffer.Contains("`n")) {
                        $end=$buffer.IndexOf("`n");$line=$buffer.Substring(0,$end).TrimEnd("`r");$buffer=$buffer.Substring($end+1)
                        Register-MotionMeasurementReply $measurement $client $line $clock.ElapsedMilliseconds
                    }
                    Update-MotionMeasurement $measurement $client $clock.ElapsedMilliseconds
                    $stopPackets=@($client.Outbox);$client.Outbox.Clear()
                    foreach($packet in $stopPackets) {
                        if(Register-MotionMeasurementWrite $measurement $client $packet $clock.ElapsedMilliseconds) {$radio.Write($packet)}
                    }
                    Start-Sleep -Milliseconds 10
                }
            } else {Start-Sleep -Milliseconds 40}
        } catch {Write-Warning 'STOP unconfirmed; firmware lease must stop output.'}
        $radio.Close()
    }
    $radio.Dispose()
    if($measurement -and $measurement.Phase -in 'Starting','Running','Stopping') {
        Complete-MotionMeasurement $measurement $client 'io_error_stop_unconfirmed' $clock.ElapsedMilliseconds
    }
    Save-MeasurementRecords
}
