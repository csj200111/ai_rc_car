$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../tools/sensor-calibration-common.ps1')
function Assert-Check($Condition, $Message) { if (-not $Condition) { throw $Message } }
function New-FakeLink([string[]]$Lines) {
    $fake = [pscustomobject]@{ Lines = [Collections.Generic.Queue[string]]::new(); Sent = [Collections.Generic.List[string]]::new() }
    foreach ($line in $Lines) { $fake.Lines.Enqueue($line) }
    $fake | Add-Member ScriptMethod Write { param($Text) $this.Sent.Add($Text) }
    $fake | Add-Member ScriptMethod ReadLine {
        if ($this.Lines.Count) { return $this.Lines.Dequeue() }
        throw [TimeoutException]::new('Simulated serial timeout')
    }
    return $fake
}
function Assert-Fails($Action, $Pattern) {
    $caught = $false
    try { & $Action | Out-Null } catch {
        if ($_.Exception.Message -notlike "*$Pattern*") { throw }
        $caught = $true
    }
    Assert-Check $caught "Expected failure: $Pattern"
}
$good = @('US R36 F36','US S1 V1 E0','US Q3878',
          'IL R628 F612','IL S1 V1 E0','IL Q3878',
          'IR R565 F565','IR S1 V1 E0','IR Q3878')
$fake = New-FakeLink (@('MALL D0 A0 E0','CAN L1 E0') + $good)
$snapshot = Read-CalibrationSnapshot $fake
Assert-Check ($snapshot.US.R -eq 36 -and $snapshot.IL.F -eq 612 -and $snapshot.IR.Q -eq 3878) 'Live log parsing failed'
Assert-Check (($fake.Sent -join '') -notmatch 'ARM|PWM') 'Unexpected motor command'
Assert-Check ((Get-CalibrationRejection $snapshot.IL $null) -eq '') 'Fresh first sample rejected'
Assert-Check ((Get-CalibrationRejection $snapshot.IL 3878) -eq 'duplicate') 'Duplicate accepted'
Assert-Check ((Get-CalibrationRejection $snapshot.IL 4000) -eq 'sequence_restart_or_backward') 'Backward sequence accepted'
$snapshot.IL.Q = 0
Assert-Check ((Get-CalibrationRejection $snapshot.IL 65535) -eq '') '16-bit wrap rejected'
$snapshot.IL.R = 4095
Assert-Check ((Get-CalibrationRejection $snapshot.IL $null) -eq 'adc_rail') 'ADC rail accepted for calibration'
$stale = $good.Clone(); $stale[3] = 'IL R0 F0'; $stale[4] = 'IL S1 V0 E2'
$parsed = Read-CalibrationSnapshot (New-FakeLink $stale)
Assert-Check ((Get-CalibrationRejection $parsed.IL $null) -eq 'invalid_or_stale') 'Stale accepted'
$lost = $good.Clone(); $lost[4] = 'IL S0 V0 E6'
$parsed = Read-CalibrationSnapshot (New-FakeLink $lost)
Assert-Check ((Get-CalibrationRejection $parsed.IL $null) -eq 'invalid_or_stale') 'CAN loss accepted'
$missing = $good[0..3] + $good[5..8]
Assert-Fails { Read-CalibrationSnapshot (New-FakeLink $missing) } 'order/format'
Assert-Fails { Read-CalibrationSnapshot (New-FakeLink ($good[0..2] + $good)) } 'order/format'
Assert-Fails { Read-CalibrationSnapshot (New-FakeLink $good[0..2]) -TimeoutMs 20 } 'timed out'
Assert-Fails { Read-CalibrationSnapshot (New-FakeLink (@('MA D50 A1 E0') + $good)) } 'Motor output/ARM'
$bad = $good.Clone(); $bad[6] = 'IR R9999 F565'
Assert-Fails { Read-CalibrationSnapshot (New-FakeLink $bad) } 'out of range'
$stats = Get-CalibrationSummary @(600, 612, 620, 610)
Assert-Check ($stats.Median -eq 611 -and $stats.Spread -eq 20 -and $stats.Count -eq 4) 'Statistics mismatch'
foreach ($path in @('../tools/tc275-ir-calibrate.ps1','../tools/sensor-calibration-common.ps1')) {
    $tokens = $null; $errors = $null
    $ast = [Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot $path), [ref]$tokens, [ref]$errors)
    Assert-Check ($errors.Count -eq 0) "Syntax errors in $path"
    $writes = $ast.FindAll({ param($n) $n -is [Management.Automation.Language.InvokeMemberExpressionAst] -and $n.Member.Value -eq 'Write' }, $true)
    foreach ($write in $writes) {
        Assert-Check ($write.Arguments.Count -eq 1 -and $write.Arguments[0] -is [Management.Automation.Language.StringConstantExpressionAst]) 'Serial command must be a fixed literal'
        $commands = @($write.Arguments[0].Value.Split("`n") | Where-Object { $_ })
        foreach ($command in $commands) { Assert-Check ($command -in @('STOP','SENSORS')) "Unexpected outgoing command: $command" }
    }
}
# Run the complete capture script with only its port and UI boundaries replaced.
$capturePath = Join-Path $PSScriptRoot '../tools/tc275-ir-calibrate.ps1'
$captureText = [IO.File]::ReadAllText($capturePath)
$testOutput = Join-Path $PSScriptRoot ('../output/ir-calibration-test-' + [Guid]::NewGuid().ToString('N'))
$commonPath = (Resolve-Path (Join-Path $PSScriptRoot '../tools/sensor-calibration-common.ps1')).Path
$captureText = $captureText.Replace('[IO.Ports.SerialPort]::GetPortNames()', "@('TEST')")
$captureText = $captureText.Replace(". (Join-Path `$PSScriptRoot 'sensor-calibration-common.ps1')", ". '$commonPath'")
$captureText = $captureText.Replace("Join-Path (Split-Path `$PSScriptRoot -Parent) 'output/ir-calibration'", "'$testOutput'")
$captureText = $captureText.Replace('[IO.Ports.SerialPort]::new($PortName, 115200, [IO.Ports.Parity]::None, 8, [IO.Ports.StopBits]::One)', '$fakeCapture')
$captureLines = [Collections.Generic.List[string]]::new()
foreach ($sequence in @(100, 100, 101, 102, 103, 104)) {
    foreach ($line in $good) { $captureLines.Add(($line -replace 'Q3878$', "Q$sequence")) }
}
$fakeCapture = New-FakeLink $captureLines.ToArray()
foreach ($property in @('IsOpen','Handshake','DtrEnable','RtsEnable','ReadTimeout','WriteTimeout','Encoding')) {
    $fakeCapture | Add-Member NoteProperty $property $null
}
$fakeCapture | Add-Member ScriptMethod Open { $this.IsOpen = $true }
$fakeCapture | Add-Member ScriptMethod Close { $this.IsOpen = $false }
$fakeCapture | Add-Member ScriptMethod Dispose {}
$fakeCapture | Add-Member ScriptMethod DiscardInBuffer {}
& {
    function Read-Host { param($Prompt) return '' }
    function Start-Sleep { param($Milliseconds) }
    & ([scriptblock]::Create($captureText)) -PortName TEST -Channel IL -DistanceCm 20 -SampleCount 5
}
$csv = @(Get-ChildItem -LiteralPath $testOutput -Filter '*.csv')
Assert-Check ($csv.Count -eq 1) 'Capture did not create one CSV'
$rows = @(Import-Csv -LiteralPath $csv[0].FullName)
Assert-Check ($rows.Count -eq 6 -and @($rows | Where-Object accepted -eq 'True').Count -eq 5) 'Capture accepted duplicate or lost a row'
Assert-Check ($rows[1].rejection -eq 'duplicate' -and $rows[0].target_channel -eq 'IL' -and $rows[0].reference_cm -eq '20' -and $rows[0].IL_F -eq '612') 'CSV metadata/value mismatch'
Assert-Check (-not $fakeCapture.IsOpen -and $fakeCapture.Sent[-1] -eq "`nSTOP`n") 'Capture failed to STOP/close'
Write-Output 'PASS: recorded logs, interleaving, stale/link-loss exclusion, duplicate/backward/wrap sequence, ADC rail, partial/mixed reply rejection, timeout, motor-state rejection, statistics, syntax, STOP/SENSORS-only commands and complete capture/CSV with mocked serial port. No real serial port opened.'
