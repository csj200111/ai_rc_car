param([string]$PortName, [switch]$ListPorts, [switch]$LiftedTest)
$ErrorActionPreference = 'Stop'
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
    $serialLink.Write("`nSTOP`nBENCH OFF`nMOTOR A`nSTATUS`n")
    if ($LiftedTest) { $serialLink.Write("BENCH ON`nSTATUS`n") }
    if ($LiftedTest) {
        Write-Host 'LIFTED-WHEEL TEST ONLY. Secure the chassis with all wheels clear. GATE R1 + explicit 2/5 permits motion.'
    } else { Write-Host 'Monitor only. Motor mode locked. Use -LiftedTest only for secured, raised wheels.' }
    Write-Host 'A=front left  B=front right  D=both front  L=rear left  R=rear right  H=both rear  F=all four'
    Write-Host 'Selection stops ALL motors. G queries eligibility. E6=CAN E7=sensor unknown E8=bench locked E9=near obstacle.'
    Write-Host 'G=drive eligibility  O=obstacle snapshot  K=CAN status  V=sensor snapshot  2/5=25/50% start  0/S=STOP  T=silence  C=resume WITHOUT ARM  X=bad command  Q=quit'
    Write-Host 'Commands repeat every 200 ms. MA/MB/MAB/MRL/MRR/MRB/MALL=selected motor(s), D=duty, A=armed, E=reason.'
    while (-not $done) {
        if ([Console]::KeyAvailable) {
            $key = [Console]::ReadKey($true).KeyChar.ToString().ToUpperInvariant()
            switch ($key) {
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
                    $command = 'STOP'
                    $quiet = $false
                    $nextSendMs = 0
                    $serialLink.DiscardInBuffer()
                    $received = ''
                    $serialLink.Write("`nSTOP`nMOTOR $selectedMotor`nSTATUS`n")
                    Write-Host "Select $selectedMotor; waiting for stopped confirmation."
                }
                { $_ -in '2', '5' } {
                    if (-not $LiftedTest) {
                        Write-Warning 'Motor mode locked. Start this script with -LiftedTest for raised-wheel testing.'
                    } elseif (-not $motorConfirmed) {
                        Write-Warning 'Selection not confirmed. Check selected motor in firmware reply; select A, B, D, L, R, H or F again.'
                    } else {
                        $duty = if ($key -eq '2') { 25 } else { 50 }
                        $serialLink.Write("`nARM`n")
                        $command = "PWM $duty"
                        $quiet = $false
                        $nextSendMs = 0
                        Write-Host "Motor $selectedMotor request $duty%"
                    }
                }
                { $_ -in '0', 'S' } { $command = 'STOP'; $quiet = $false; $nextSendMs = 0; Write-Host 'STOP all' }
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
                if ($reply -match '^M(ALL|AB|RL|RR|RB|A|B) D(0|25|50) A([01]) E([0-9])$') {
                    if ($Matches[4] -ne '0') {
                        $quiet = $true
                        Write-Warning ('Motor stopped/rejected: E' + $Matches[4] + '. Repeats paused. Restore the cause, check G, then press 2/5 to start explicitly.')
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
                if ($reply -and $reply -ne $lastReply) { Write-Host ('Board: ' + $reply); $lastReply = $reply }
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
