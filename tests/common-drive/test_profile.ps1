$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../tools/motor-calibration-profile.ps1')
function Check($condition,$message) { if(-not $condition) { throw $message } }
function Reject($action) { $caught=$false; try { & $action } catch {$caught=$true}; Check $caught 'Expected rejection' }
$out=Join-Path $PSScriptRoot '../../output/pc-calibration-2026-12-01'
$null=New-Item -ItemType Directory -Force -Path $out
$path=Join-Path $out ('test-profile-'+[Guid]::NewGuid().ToString('N')+'.json')
$expected=[ordered]@{FL=@{Minimum=40;Gain=100};FR=@{Minimum=40;Gain=100};RL=@{Minimum=40;Gain=100};RR=@{Minimum=45;Gain=100}}
function Report($job,$values) {
    foreach($w in 'FL','FR','RL','RR') { Update-MotorProfileJob $job "CAL $w $($values[$w].Minimum) $($values[$w].Gain)" 10 }
}
$zero=[ordered]@{FL=@{Minimum=0;Gain=100};FR=@{Minimum=0;Gain=100};RL=@{Minimum=0;Gain=100};RR=@{Minimum=0;Gain=100}}
$job=New-MotorProfileJob Save $path A 0
Report $job $expected
Check (-not (Test-Path -LiteralPath $path)) 'No save before STOP'
Update-MotorProfileJob $job 'MA D0 A0 E0' 1
Report $job $zero
Check ($job.Phase -eq 'Read' -and -not (Test-Path -LiteralPath $path)) 'Discard pre-query snapshot'
Report $job $expected
Check ($job.Status -eq 'Done') 'Save must complete on fresh four-wheel snapshot'
$read=Read-MotorProfile $path
Check ($read.FL.Minimum -eq 40 -and $read.RR.Minimum -eq 45 -and $read.FR.Gain -eq 100) 'File round trip'
Check (($job.Outbox -join '') -notmatch 'ARM|PWM|DRIVE') 'Save never starts motors'
$original=[IO.File]::ReadAllText([IO.Path]::GetFullPath($path))
Write-MotorProfile $path $zero
Check ([IO.File]::ReadAllText([IO.Path]::GetFullPath($path+'.bak')) -eq $original) 'Atomic replacement keeps old backup'
Write-MotorProfile $path $expected
$original=[IO.File]::ReadAllText([IO.Path]::GetFullPath($path))
$job=New-MotorProfileJob Save $path A 0
Update-MotorProfileJob $job 'MA D0 A0 E0' 1
Report $job $zero
Update-MotorProfileJob $job 'CAL FL 0 100' 10
Update-MotorProfileJob $job '' 6000
Check ($job.Status -eq 'Failed' -and [IO.File]::ReadAllText([IO.Path]::GetFullPath($path)) -eq $original) 'Incomplete snapshot must preserve file'

$job=New-MotorProfileJob Restore $path A 0
Update-MotorProfileJob $job 'MA D0 A0 E0' 1
Report $job $zero; Report $job $zero
Check ($job.Outbox[-1] -eq "CAL FL 40 100`n") 'First restore command'
$applied=[ordered]@{FL=@{Minimum=0;Gain=100};FR=@{Minimum=0;Gain=100};RL=@{Minimum=0;Gain=100};RR=@{Minimum=0;Gain=100}}
foreach($w in 'FL','FR','RL','RR') {
    Check ($job.Outbox[-1] -eq "CAL $w $($expected[$w].Minimum) 100`n") 'Sequential restore mapping'
    $applied[$w]=$expected[$w]; Report $job $applied
}
Check ($job.Status -eq 'Done' -and ($job.Outbox -join '') -notmatch 'ARM|PWM|DRIVE') 'Verified restore without motion'

foreach($failure in 'mismatch','reset','timeout','motor','malformed','cancel','finalMismatch') {
    $job=New-MotorProfileJob Restore $path A 0
    Update-MotorProfileJob $job 'MA D0 A0 E0' 1
    Report $job $zero;Report $job $zero
    switch($failure) {
        'mismatch' { Report $job $zero }
        'reset' { Update-MotorProfileJob $job 'MA D0 A0 E8' 20 }
        'timeout' { Update-MotorProfileJob $job '' 6000 }
        'motor' { Update-MotorProfileJob $job 'MA D40 A1 E0' 20 }
        'malformed' { Update-MotorProfileJob $job 'CAL FL 99 100' 20 }
        'cancel' { Stop-MotorProfileJob $job 'User STOP' }
        'finalMismatch' {
            Report $job $expected;Report $job $expected;Report $job $expected
            $bad=[ordered]@{FL=$zero.FL;FR=$expected.FR;RL=$expected.RL;RR=$expected.RR}
            Report $job $bad
        }
    }
    Check ($job.Status -eq 'Failed' -and $job.Outbox.Count -eq 1 -and $job.Outbox[0] -eq "`nSTOP`n") "Failure must discard pending writes and stop: $failure"
    Check ([IO.File]::ReadAllText([IO.Path]::GetFullPath($path)) -eq $original) 'Restore never changes saved file'
}
$invalid=Join-Path $out 'invalid-profile.json'
foreach($json in @('null','[]','{','{"SchemaVersion":2,"Wheels":{}}',
    '{"SchemaVersion":1,"Wheels":{"FL":{"Minimum":40,"Gain":100}}}')) {
    [IO.File]::WriteAllText([IO.Path]::GetFullPath($invalid),$json)
    Reject { New-MotorProfileJob Restore $invalid A 0 }
}
foreach($badValue in '40',24,51,-1,40.5) {
    $obj=$original|ConvertFrom-Json;$obj.Wheels.FL.Minimum=$badValue
    $obj|ConvertTo-Json -Depth 5|Set-Content -LiteralPath $invalid
    Reject {Read-MotorProfile $invalid}
}
$obj=$original|ConvertFrom-Json;$obj.Wheels.RR.Gain=101
$obj|ConvertTo-Json -Depth 5|Set-Content -LiteralPath $invalid
Reject {Read-MotorProfile $invalid}
[IO.File]::WriteAllText([IO.Path]::GetFullPath($invalid),('x'*16385));Reject {Read-MotorProfile $invalid}
Reject {New-MotorProfileJob Restore ($path+'.missing') A 0}
# A destination directory makes save fail, without claiming success.
$job=New-MotorProfileJob Save $out A 0;Update-MotorProfileJob $job 'MA D0 A0 E0' 1
Report $job $expected;Report $job $expected
Check ($job.Status -eq 'Failed') 'IO error must not claim a saved file'
Write-Output 'PASS profile engine: fresh snapshots, JSON validation, atomic backup, file errors, sequential verified restore, partial/mismatch/reset/timeout/cancel stops, no ARM'

# Run the actual console switch and completion handler with a fake serial link.
$tokens=$null;$errors=$null
$ast=[Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot '../../tools/tc275-d1-console.ps1'),[ref]$tokens,[ref]$errors)
Check ($errors.Count -eq 0) 'Console parse'
$keys=$ast.Find({param($n) $n -is [Management.Automation.Language.SwitchStatementAst]},$true)
$handleKey=[scriptblock]::Create($keys.Extent.Text)
$node=$ast.Find({param($n) $n -is [Management.Automation.Language.IfStatementAst] -and $n.Clauses[0].Item1.Extent.Text -eq '$profileJob' -and $n.Extent.Text.Contains('$profileJob.Outbox.Clear()')},$true)
$finish=[scriptblock]::Create($node.Extent.Text)
$serialLink=[pscustomobject]@{Sent=[Collections.Generic.List[string]]::new()}
$serialLink|Add-Member ScriptMethod Write {param($s) $this.Sent.Add([string]$s)}
$serialLink|Add-Member ScriptMethod DiscardInBuffer {}
$timer=[pscustomobject]@{ElapsedMilliseconds=0L};$CalibrationFile=$path
$LiftedTest=$true;$selectedMotor='A';$motorConfirmed=$true;$motorStopped=$false;$command='STOP'
$calibrationPending=$null;$profileJob=$null;$profileRestoreBlocked=$false
$key='I';. $handleKey
Check (-not $profileJob) 'Save requires stopped confirmation'
$motorStopped=$true;$key='I';. $handleKey;. $finish
Check ($profileJob.Mode -eq 'Save') 'I starts a fresh save query'
Update-MotorProfileJob $profileJob 'MA D0 A0 E0' 1
Report $profileJob $zero;Report $profileJob $expected;. $finish
Check (-not $profileJob -and (Read-MotorProfile $path).RR.Minimum -eq 45) 'I saves actual reply values'
$motorStopped=$false
$key='U';. $handleKey
Check (-not $profileJob) 'Restore requires stopped confirmation'
$motorStopped=$true;$key='U';. $handleKey;. $finish
Check ($profileJob -and $profileRestoreBlocked -and $serialLink.Sent[-1] -eq "`nSTOP`nSTATUS`n") 'Restore begins with fresh STOP'
$count=$serialLink.Sent.Count
foreach($key in '5','W','A','M','Y','I','U','C') { . $handleKey }
Check ($serialLink.Sent.Count -eq $count -and $command -eq 'STOP') 'Pending operation blocks conflicting keys'
$key='S';. $handleKey;. $finish
Check (-not $profileJob -and $profileRestoreBlocked -and $command -eq 'STOP') 'Cancel preserves restore motion lock'
$count=$serialLink.Sent.Count;$motorStopped=$true;$key='5';. $handleKey
Check ($serialLink.Sent.Count -eq $count) 'Incomplete restore must block explicit ARM'
$key='I';. $handleKey
Check (-not $profileJob) 'Incomplete restore must not overwrite saved good profile'
$key='U';. $handleKey;. $finish
Update-MotorProfileJob $profileJob 'MA D0 A0 E0' 1
Report $profileJob $zero;Report $profileJob $zero
foreach($w in 'FL','FR','RL','RR') { Report $profileJob $expected }
. $finish
Check (-not $profileJob -and -not $profileRestoreBlocked -and $command -eq 'STOP') 'Successful verification clears lock but never starts'
Check (($serialLink.Sent -join '') -notmatch 'ARM|PWM|DRIVE') 'Console save/restore never starts motion'
Write-Output 'PASS actual console profile keys: stopped guard, pending key lock, cancel and retry, partial-restore ARM lock, success remains stopped'
