param([string]$PortName, [switch]$ListPorts, [switch]$LiftedTest,
    [string]$CalibrationFile = (Join-Path $PSScriptRoot '../output/motor-calibration/profile.json'))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'motor-calibration-profile.ps1')
$availablePorts = @([System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object)
Write-Host ('Available serial ports: ' + ($availablePorts -join ', '))
if ($ListPorts) { return }
if (-not $PortName) { $PortName = Read-Host 'TC275 COM port (example COM7)' }
if ($PortName -notin $availablePorts) { throw 'The selected COM port is not present.' }
if ([Console]::IsInputRedirected) { throw 'Run this script in an interactive PowerShell console.' }

$serialLink = [System.IO.Ports.SerialPort]::new($PortName, 115200,
    [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
$serialLink.Handshake = [System.IO.Ports.Handshake]::None
$serialLink.DtrEnable = $false
$serialLink.RtsEnable = $false
$serialLink.WriteTimeout = 100
$serialLink.ReadTimeout = 100
$serialLink.Encoding = [System.Text.Encoding]::ASCII
$timer = [System.Diagnostics.Stopwatch]::StartNew()
$selectedMotor = 'A'
$motorConfirmed = $false
$motorStopped = $false
$testDuty = 35
$calibration = @{}
$calibrationPending = $null
$profileJob = $null
$profileRestoreBlocked = $false
$nvmPending = $false
$wheelNames = @{ A='FL'; B='FR'; RL='RL'; RR='RR' }
$command = 'STOP'
$quiet = $false
$done = $false
$nextSendMs = 0L
$received = ''
$lastReply = ''
try {
    $serialLink.Open()
    $serialLink.DiscardInBuffer()
    $serialLink.DiscardOutBuffer()
    $serialLink.Write("`nLINK USB`n") # Explicit takeover stops/disarms before wired commands.
    $serialLink.Write("`nSTOP`nBENCH OFF`nMOTOR A`nSTATUS`n")
    $serialLink.Write("CAL`nNVM`n")
    if ($LiftedTest) { $serialLink.Write("BENCH ON`nSTATUS`n") }
    if ($LiftedTest) {
        Write-Host 'LIFTED-WHEEL TEST ONLY. Secure the chassis with all wheels clear. GATE R1 + explicit 2/5 permits motion.'
    } else { Write-Host 'Monitor only. Motor mode locked. Use -LiftedTest only for secured, raised wheels.' }
    Write-Host 'A=front left  B=front right  D=both front  L=rear left  R=rear right  H=both rear  F=all four'
    Write-Host 'After F confirms ALL: W=forward J=left E=right (W=all 60%; J=right only; E=left only; wheel calibration applies). P=applied PWM, not speed.'
    Write-Host 'Calibration: +/- select raw test PWM 25..50% (initial 35); N=start single wheel; S=stop, wait for D0 A0, M=save selected minimum.'
    Write-Host 'Y=query RAM minimum/gain; [/]=reduce/increase selected gain by 5% (50..100). Settings require confirmed STOP; boot restores saved Flash values.'
    Write-Host 'Z=save RAM calibration to board Flash (monitor mode only); 9=query NVM. V=valid saved copy, D=RAM differs, E=0 OK/1 empty/2 busy/3 invalid/4 flash error/5 timeout.'
    Write-Host "I=save fresh board values to PC; U=restore PC file to RAM, with verification. No automatic restore. File: $CalibrationFile"
    Write-Host 'Selection stops ALL motors. G queries eligibility. E6=CAN E7=sensor unknown E8=bench locked E9=near obstacle.'
    Write-Host 'G=drive eligibility  O=obstacle snapshot  K=CAN status  V=sensor snapshot  2/5=25/50% start  0/S=STOP  T=silence  C=resume WITHOUT ARM  X=bad command  Q=quit'
    Write-Host 'Commands repeat every 200 ms. MA/MB/MAB/MRL/MRR/MRB/MALL=selected motor(s), D=duty, A=armed, E=reason.'
    while (-not $done) {
        if ([Console]::KeyAvailable) {
            $key = [Console]::ReadKey($true).KeyChar.ToString().ToUpperInvariant()
            switch ($key) {
                { $nvmPending -and $_ -notin 'S','0','Q','9','Y' } {
                    Write-Warning 'Flash save is unconfirmed. Wait for NVM E0; 9 queries, S stops, Q exits.'
                    break
                }
                { $profileJob -and $_ -notin 'S','0','Q' } {
                    Write-Warning 'Profile operation pending. S cancels and stops; Q exits.'
                    break
                }
                { $_ -in 'A', 'B', 'D', 'L', 'R', 'H', 'F' } {
                    $selectedMotor = switch ($key) {
                        'D' { 'AB' }
                        'L' { 'RL' }
                        'R' { 'RR' }
                        'H' { 'RB' }
                        'F' { 'ALL' }
                        default { $key }
                    }
                    $motorConfirmed = $false
                    $motorStopped = $false
                    if ($wheelNames.ContainsKey($selectedMotor)) { $testDuty = 35 }
                    $command = 'STOP'
                    $quiet = $false
                    $nextSendMs = 0
                    $serialLink.DiscardInBuffer()
                    $received = ''
                    $serialLink.Write("`nSTOP`nMOTOR $selectedMotor`nSTATUS`n")
                    Write-Host "Select $selectedMotor; waiting for stopped confirmation."
                }
                '9' { $serialLink.Write("NVM`n") }
                'Z' {
                    if ($LiftedTest -or -not $motorStopped -or $calibrationPending -or $profileRestoreBlocked) {
                        Write-Warning 'Save requires monitor mode (without -LiftedTest), confirmed D0 A0, and confirmed calibration. Use U to restore the PC profile first if needed.'
                    } else {
                        $nvmPending = $true; $quiet = $true; $command = 'STOP'
                        $serialLink.Write("CAL SAVE`n")
                        Write-Host 'Explicit Flash save requested. Wait for NVM V1 D0 E0. No automatic retry.'
                    }
                }
                { $_ -in '2', '5', 'N' } {
                    if (-not $LiftedTest) {
                        Write-Warning 'Motor mode locked. Start this script with -LiftedTest for raised-wheel testing.'
                    } elseif (-not $motorConfirmed) {
                        Write-Warning 'Selection not confirmed. Check selected motor in firmware reply; select A, B, D, L, R, H or F again.'
                    } elseif ($calibrationPending -or $profileRestoreBlocked) {
                        Write-Warning 'Calibration is unconfirmed. Query Y for a manual setting; retry U after an incomplete restore. Motion remains blocked.'
                    } elseif ($key -eq 'N' -and -not $wheelNames.ContainsKey($selectedMotor)) {
                        Write-Warning 'N tests one wheel. Select A, B, L or R first.'
                    } else {
                        $duty = if ($key -eq '2') { 25 } elseif ($key -eq '5') { 50 } else { $testDuty }
                        $testDuty = $duty
                        $motorStopped = $false
                        $serialLink.Write("`nARM`n")
                        $command = "PWM $duty"
                        $quiet = $false
                        $nextSendMs = 0
                        Write-Host "Motor $selectedMotor request $duty%"
                    }
                }
                { $_ -in 'W', 'J', 'E' } {
                    if (-not $LiftedTest) {
                        Write-Warning 'Motor mode locked. Use -LiftedTest with all wheels raised.'
                    } elseif (-not $motorConfirmed -or $selectedMotor -ne 'ALL') {
                        Write-Warning 'Press F and wait for ALL stopped confirmation before a drive command.'
                    } elseif ($calibrationPending -or $profileRestoreBlocked) {
                        Write-Warning 'Calibration is unconfirmed. Query Y for a manual setting; retry U after an incomplete restore. Motion remains blocked.'
                    } else {
                        $action = switch ($key) { 'W' { 'F' } 'J' { 'L' } 'E' { 'R' } }
                        $serialLink.Write("`nARM`n")
                        $motorStopped = $false
                        $command = "DRIVE $action 60"
                        $quiet = $false
                        $nextSendMs = 0
                        Write-Host "Drive $action request: driven wheels 60%, turning inside wheels OFF, with wheel calibration. P shows applied PWM."
                    }
                }
                { $_ -in '+', '=', '-' } {
                    $step = if ($key -eq '-') { -5 } else { 5 }
                    $testDuty = [Math]::Max(25, [Math]::Min(50, $testDuty + $step))
                    Write-Host "Selected raw test PWM: $testDuty%. N starts it; current output is unchanged."
                }
                'Y' { $serialLink.Write("CAL`n"); Write-Host 'RAM calibration: CAL wheel minimum gain. Minimum 0=unset; gain 100=unchanged. Reboot clears settings.' }
                { $_ -in 'I', 'U' } {
                    if (-not $motorConfirmed -or -not $motorStopped -or $command -ne 'STOP' -or $calibrationPending) {
                        Write-Warning 'Press S and wait for D0 A0; finish any manual setting before saving/restoring.'
                    } elseif ($key -eq 'I' -and $profileRestoreBlocked) {
                        Write-Warning 'Incomplete restore: retry U before overwriting the saved profile.'
                    } else {
                        try {
                            $mode = if ($key -eq 'I') { 'Save' } else { 'Restore' }
                            $profileJob = New-MotorProfileJob $mode $CalibrationFile $selectedMotor $timer.ElapsedMilliseconds
                            if ($mode -eq 'Restore') { $profileRestoreBlocked = $true }
                            $serialLink.DiscardInBuffer(); $received = ''
                            $motorStopped = $false; $quiet = $false; $nextSendMs = 0
                            Write-Host "$mode requested; waiting for fresh STOP and CAL replies. S cancels."
                        } catch {
                            $profileJob = $null
                            Write-Warning ('Profile operation could not start: ' + $_.Exception.Message)
                        }
                    }
                }
                { $_ -in 'M', '[', ']' } {
                    if (-not $motorConfirmed -or -not $motorStopped -or $command -ne 'STOP') {
                        Write-Warning 'Press S and wait for the selected motor D0 A0 reply before changing calibration.'
                    } elseif ($calibrationPending) {
                        Write-Warning 'Previous setting awaits board confirmation. Press Y to query again.'
                    } elseif (-not $wheelNames.ContainsKey($selectedMotor)) {
                        Write-Warning 'Select a single wheel: A, B, L or R.'
                    } else {
                        $wheel = $wheelNames[$selectedMotor]
                        if (-not $calibration.ContainsKey($wheel)) {
                            $serialLink.Write("CAL`n")
                            Write-Warning 'Waiting for board calibration values. Retry after CAL replies.'
                        } else {
                            $minimum = $calibration[$wheel].Minimum
                            $gain = $calibration[$wheel].Gain
                            if ($key -eq 'M') { $minimum = $testDuty }
                            else { $step = if ($key -eq '[') { -5 } else { 5 }; $gain = [Math]::Max(50, [Math]::Min(100, $gain + $step)) }
                            $calibrationPending = @{ Wheel=$wheel; Minimum=$minimum; Gain=$gain }
                            $serialLink.Write("CAL $wheel $minimum $gain`n")
                            Write-Host "Requested $wheel minimum=$minimum%, gain=$gain%; waiting for board confirmation."
                        }
                    }
                }
                'P' { $serialLink.Write("DRIVE`n"); Write-Host 'Applied PWM snapshot: DRV S/F/L/R, OUT FL/FR/RL/RR. Percentages are not measured speeds.' }
                { $_ -in '0', 'S' } {
                    if ($profileJob) { Stop-MotorProfileJob $profileJob 'Cancelled by STOP; applied RAM values may be partial.' }
                    $motorStopped = $false; $command = 'STOP'; $quiet = $false; $nextSendMs = 0
                    if ($calibrationPending) {
                        $calibrationPending = $null; $calibration = @{}
                        $serialLink.Write("`nSTOP`nCAL`n")
                        Write-Host 'Cancelled setting confirmation wait; querying actual RAM values.'
                    }
                    Write-Host 'STOP all; wait for D0 A0 before calibration.'
                }
                'G' { $serialLink.Write("STATUS`n"); Write-Host 'GATE B=bench mode R=eligible E=block reason. R1 never starts motors by itself.' }
                'O' { $serialLink.Write("OBSTACLE`n"); Write-Host 'Obstacle snapshot: N=near, F=far, U=unknown. E0=stable E1=sensor E2=range E3=confirm E4=band E5=sequence. N/U blocks motion; F alone is not permission.' }
                'V' { $serialLink.Write("SENSORS`n"); Write-Host 'Sensor snapshot: US=mm, IL/IR=ADC counts. R=raw, F=median, S=status, V=valid sample/filter, E=health, Q=sequence.' }
                'K' { $serialLink.Write("STATUS`n"); Write-Host 'Request CAN status (CAN L1 E0 = fresh heartbeat; use G for drive eligibility).' }
                'T' { $quiet = $true; Write-Host 'Silent: output must stop after 1 second. Then C tests no automatic restart.' }
                'C' { $quiet = $false; $nextSendMs = 0; Write-Host 'Repeating previous command WITHOUT ARM.' }
                'X' { $serialLink.Write("PWM 99`n"); $quiet = $true; Write-Host 'Invalid command sent: output must stop.' }
                'Q' { $done = $true }
            }
        }
        if ($done) { break }
        if (-not $quiet -and $timer.ElapsedMilliseconds -ge $nextSendMs) {
            $serialLink.Write($command + "`n")
            $nextSendMs = $timer.ElapsedMilliseconds + 200
        }
        if ($serialLink.BytesToRead -gt 0) {
            $received += $serialLink.ReadExisting()
            if ($received.Length -gt 2048) { throw 'RX line overflow. Closing console with STOP.' }
            while ($received.Contains("`n")) {
                $end = $received.IndexOf("`n")
                $reply = $received.Substring(0, $end).Trim()
                $received = $received.Substring($end + 1)
                if ($profileJob) { Update-MotorProfileJob $profileJob $reply $timer.ElapsedMilliseconds }
                if ($reply -match '^NVM V([01]) D([01]) E([0-5])$') {
                    if ($Matches[3] -notin '2','5') { $nvmPending = $false }
                    if ($Matches[3] -eq '0' -and $Matches[1] -eq '1' -and $Matches[2] -eq '0') {
                        Write-Host 'Board Flash verified; saved values match RAM.'
                    } elseif ($Matches[3] -in '3','4','5') {
                        Write-Warning ('Flash operation failed: E' + $Matches[3] + '. Previous valid copy is retained; E5 requires reboot.')
                    }
                }
                if ($reply -match '^M(ALL|AB|RL|RR|RB|A|B) D(0|25|30|35|40|45|50|60) A([01]) E([0-9])$') {
                    $motorStopped = $Matches[1] -eq $selectedMotor -and $Matches[2] -eq '0' -and $Matches[3] -eq '0'
                    if ($Matches[4] -ne '0') {
                        $quiet = $true
                        if ($Matches[4] -eq '2' -and $calibrationPending) {
                            $calibrationPending = $null
                            Write-Warning 'Calibration rejected. Query Y and confirm actual values before retrying.'
                        }
                        Write-Warning ('Motor stopped/rejected: E' + $Matches[4] + '. Repeats paused. Restore the cause, check G, then press 2/5 or W/J/E to start explicitly.')
                    }
                    if ($Matches[1] -ne $selectedMotor) {
                        $motorConfirmed = $false
                        $command = 'STOP'; $quiet = $false; $nextSendMs = 0
                    } elseif (-not $motorConfirmed -and $Matches[2] -eq '0' -and
                              $Matches[3] -eq '0' -and $Matches[4] -eq '0') {
                        $motorConfirmed = $true
                        Write-Host "Motor $selectedMotor selected and stopped."
                    }
                }
                if ($reply -match '^CAL (FL|FR|RL|RR) ([0-9]{1,2}) ([0-9]{2,3})$') {
                    $wheel = $Matches[1]; $minimum = [int]$Matches[2]; $gain = [int]$Matches[3]
                    if (($minimum -eq 0 -or ($minimum -ge 25 -and $minimum -le 50)) -and $gain -ge 50 -and $gain -le 100) {
                        $calibration[$wheel] = @{ Minimum=$minimum; Gain=$gain }
                        if ($calibrationPending -and $calibrationPending.Wheel -eq $wheel -and
                            $calibrationPending.Minimum -eq $minimum -and $calibrationPending.Gain -eq $gain) {
                            $calibrationPending = $null
                            Write-Host "Confirmed RAM setting: $wheel minimum=$minimum%, gain=$gain%."
                        }
                    }
                }
                if ($reply -and $reply -ne $lastReply) { Write-Host ('Board: ' + $reply); $lastReply = $reply }
            }
        }
        if ($profileJob) {
            Update-MotorProfileJob $profileJob '' $timer.ElapsedMilliseconds
            foreach ($packet in $profileJob.Outbox) { $serialLink.Write($packet) }
            $profileJob.Outbox.Clear()
            if ($profileJob.Status -ne 'Pending') {
                if ($profileJob.Status -eq 'Done') {
                    if ($profileJob.Mode -eq 'Restore') { $profileRestoreBlocked = $false }
                    Write-Host $profileJob.Message
                } else {
                    Write-Warning $profileJob.Message
                    if ($profileRestoreBlocked) { Write-Warning 'Restore incomplete: RAM may contain partial settings. Keep stopped and retry U; do not bypass by restarting the console.' }
                }
                $profileJob = $null; $command = 'STOP'; $quiet = $false; $nextSendMs = 0
            }
        }
        Start-Sleep -Milliseconds 10
    }
}
finally {
    if ($serialLink.IsOpen) {
        try { $serialLink.Write("`nSTOP`nBENCH OFF`n"); Start-Sleep -Milliseconds 30 } catch { Write-Warning 'STOP delivery unconfirmed; firmware timeout must stop output.' }
        $serialLink.Close()
    }
    $serialLink.Dispose()
}
