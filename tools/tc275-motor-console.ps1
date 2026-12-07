param([string]$PortName, [switch]$ListPorts)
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
    $serialLink.Write("`nSTOP`nSTATUS`n")
    Write-Host 'D1 A single-motor bench test. Raise wheels. Start with 25%, then S to stop. No CAN/sensor stop.'
    Write-Host '2=25%  5=50%  0/S=STOP  T=silence(timeout test)  C=resume without ARM  X=bad command  Q=quit'
    Write-Host 'Commands repeat every 200 ms. D=applied duty, A=armed, E=reason. Q sends STOP before closing.'
    while (-not $done) {
        if ([Console]::KeyAvailable) {
            $key = [Console]::ReadKey($true).KeyChar.ToString().ToUpperInvariant()
            switch ($key) {
                '2' { $serialLink.Write("`nARM`n"); $command = 'PWM 25'; $quiet = $false; $nextSendMs = 0; Write-Host 'Request 25%' }
                '5' { $serialLink.Write("`nARM`n"); $command = 'PWM 50'; $quiet = $false; $nextSendMs = 0; Write-Host 'Request 50%' }
                '0' { $command = 'STOP'; $quiet = $false; $nextSendMs = 0; Write-Host 'STOP' }
                'S' { $command = 'STOP'; $quiet = $false; $nextSendMs = 0; Write-Host 'STOP' }
                'T' { $quiet = $true; Write-Host 'Silent: board must stop after 1 second. Use C to test no automatic restart.' }
                'C' { $quiet = $false; $nextSendMs = 0; Write-Host 'Repeating previous command WITHOUT ARM. After timeout output must remain 0%.' }
                'X' { $serialLink.Write("PWM 99`n"); $quiet = $true; Write-Host 'Invalid command sent: board must stop.' }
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
            if ($received.Length -gt 2048) { $received = ''; Write-Host 'RX line overflow; discarded.' }
            while ($received.Contains("`n")) {
                $end = $received.IndexOf("`n")
                $reply = $received.Substring(0, $end).Trim()
                $received = $received.Substring($end + 1)
                if ($reply -and $reply -ne $lastReply) { Write-Host ('Board: ' + $reply); $lastReply = $reply }
            }
        }
        Start-Sleep -Milliseconds 10
    }
}
finally {
    if ($serialLink.IsOpen) {
        try { $serialLink.Write("`nSTOP`n"); Start-Sleep -Milliseconds 30 } catch { Write-Warning 'STOP delivery unconfirmed; firmware timeout must stop output.' }
        $serialLink.Close()
    }
    $serialLink.Dispose()
}
