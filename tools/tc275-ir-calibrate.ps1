param(
    [string]$PortName,
    [ValidateSet('IL', 'IR')][string]$Channel,
    [ValidateRange(1, 200)][int]$DistanceCm,
    [ValidateRange(5, 100)][int]$SampleCount = 20
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'sensor-calibration-common.ps1')
$ports = @([IO.Ports.SerialPort]::GetPortNames() | Sort-Object)
Write-Host ('Available serial ports: ' + ($ports -join ', '))
if (-not $PortName) { $PortName = Read-Host 'TC275 COM port (close the other console first)' }
if ($PortName -notin $ports) { throw 'The selected COM port is not present.' }
if (-not $Channel) { $Channel = (Read-Host 'Target IR sensor: IL=left / IR=right').Trim().ToUpperInvariant() }
if ($Channel -notin @('IL', 'IR')) { throw 'Channel must be IL or IR.' }
if (-not $DistanceCm) {
    $inputDistance = Read-Host 'Measured distance from target sensor face, in cm (example 20)'
    if (-not [int]::TryParse($inputDistance, [ref]$DistanceCm)) { throw 'Distance must be a whole number in cm.' }
}
if ($DistanceCm -lt 1 -or $DistanceCm -gt 200) { throw 'Distance must be 1..200 cm. This label does not establish sensor validity.' }
Write-Host 'Motor battery OFF. Both MCUs running; stm_can_tx_enabled=1 and stm_sensor_measure_enabled=1.'
Write-Host "Keep a flat target fixed at $DistanceCm cm in front of $Channel. No ARM/PWM commands are sent."
[void](Read-Host 'Press Enter when the target is stationary')

$outputDir = Join-Path (Split-Path $PSScriptRoot -Parent) 'output/ir-calibration'
[void][IO.Directory]::CreateDirectory($outputDir)
$stamp = [DateTimeOffset]::Now.ToString('yyyyMMdd-HHmmss-fff')
$csvPath = Join-Path $outputDir ("{0}-{1}-{2}cm-{3}.csv" -f $stamp, $Channel, $DistanceCm, [Guid]::NewGuid().ToString('N').Substring(0,8))
$link = [IO.Ports.SerialPort]::new($PortName, 115200, [IO.Ports.Parity]::None, 8, [IO.Ports.StopBits]::One)
$link.Handshake = [IO.Ports.Handshake]::None
$link.DtrEnable = $false; $link.RtsEnable = $false
$link.ReadTimeout = 100; $link.WriteTimeout = 100
$link.Encoding = [Text.Encoding]::ASCII
$previous = $null
$values = [Collections.Generic.List[int]]::new()
$written = $false
try {
    $link.Open()
    $link.Write("`nSTOP`n")
    Start-Sleep -Milliseconds 300
    $link.DiscardInBuffer()
    for ($attempt = 1; $attempt -le $SampleCount * 3 -and $values.Count -lt $SampleCount; $attempt++) {
        $snapshot = Read-CalibrationSnapshot -Link $link
        $sample = $snapshot[$Channel]
        $reason = Get-CalibrationRejection -Sample $sample -PreviousSequence $previous
        $row = [ordered]@{
            captured_at = [DateTimeOffset]::Now.ToString('o')
            target_channel = $Channel; reference_cm = $DistanceCm; attempt = $attempt
            accepted = ($reason -eq ''); rejection = $reason
        }
        foreach ($name in @('US', 'IL', 'IR')) {
            foreach ($field in @('R', 'F', 'S', 'V', 'E', 'Q')) { $row["${name}_${field}"] = $snapshot[$name][$field] }
        }
        [pscustomobject]$row | Export-Csv -LiteralPath $csvPath -NoTypeInformation -Encoding UTF8 -Append:$written
        $written = $true
        if ($reason -eq 'sequence_restart_or_backward') { throw 'Sequence restarted/backtracked. Keep both boards running and repeat this position.' }
        if ($reason -eq '') {
            $previous = $sample.Q
            $values.Add([int]$sample.F)
            Write-Host ("{0}/{1} {2}: R={3} F={4} Q={5}" -f $values.Count, $SampleCount, $Channel, $sample.R, $sample.F, $sample.Q)
        } else { Write-Host "Skipped: $reason (S$($sample.S) V$($sample.V) E$($sample.E) Q$($sample.Q))" }
        if ($sample.E -eq 6) { throw 'CAN link is unavailable. Restore the link before repeating this position.' }
        Start-Sleep -Milliseconds 250
    }
    if ($values.Count -lt $SampleCount) { throw "Only $($values.Count)/$SampleCount samples accepted. This position is incomplete." }
    $summary = Get-CalibrationSummary -Values $values.ToArray()
    Write-Host ("RESULT {0} {1}cm: N={2} F_min={3} F_median={4} F_max={5} spread={6}" -f $Channel, $DistanceCm, $summary.Count, $summary.Min, $summary.Median, $summary.Max, $summary.Spread)
    Write-Host 'ADC statistics only; no distance threshold or drive permission has been applied.'
}
finally {
    if ($link.IsOpen) {
        try { $link.Write("`nSTOP`n") } catch { Write-Warning 'STOP delivery unconfirmed.' }
        $link.Close()
    }
    $link.Dispose()
    if ($written) { Write-Host "CSV: $csvPath" }
}
