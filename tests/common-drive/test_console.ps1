$ErrorActionPreference='Stop'
$tokens=$null; $errors=$null
$ast=[Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot '../../tools/tc275-d1-console.ps1'),[ref]$tokens,[ref]$errors)
if ($errors.Count) {throw ($errors|Out-String)}
$keys=$ast.Find({param($n) $n -is [Management.Automation.Language.SwitchStatementAst]},$true)
$replies=$ast.Find({param($n) $n -is [Management.Automation.Language.IfStatementAst] -and $n.Clauses[0].Item1.Extent.Text.Contains("`$reply -match '^M(")},$true)
$handleKey=[scriptblock]::Create($keys.Extent.Text)
$handleReply=[scriptblock]::Create($replies.Extent.Text)
$calReply=$ast.Find({param($n) $n -is [Management.Automation.Language.IfStatementAst] -and $n.Clauses[0].Item1.Extent.Text.Contains("`$reply -match '^CAL ")},$true)
$handleCalReply=[scriptblock]::Create($calReply.Extent.Text)
$testDuty=35;$motorStopped=$false;$calibration=@{};$calibrationPending=$null
$wheelNames=@{ A='FL'; B='FR'; RL='RL'; RR='RR' }
$serialLink=[pscustomobject]@{Sent=[Collections.Generic.List[string]]::new()}
$serialLink|Add-Member ScriptMethod Write {param($s) $this.Sent.Add([string]$s)}
$serialLink|Add-Member ScriptMethod DiscardInBuffer {}
function Assert-Test($c,$s) {if(-not $c){throw $s}}
$LiftedTest=$false;$motorConfirmed=$true;$command='STOP';$quiet=$false
$key='5';. $handleKey
Assert-Test ($serialLink.Sent.Count -eq 0 -and $command -eq 'STOP') 'Default console must never send ARM'
$LiftedTest=$true;$key='F';. $handleKey
$reply='MALL D0 A0 E0';. $handleReply
Assert-Test ($motorConfirmed -and $selectedMotor -eq 'ALL') 'Stopped selection must confirm'
$key='5';. $handleKey
Assert-Test ($serialLink.Sent[-1] -eq "`nARM`n" -and $command -eq 'PWM 50' -and -not $quiet) 'Explicit start failed'
foreach($e in 6,7,8,9,1,3) {
    $quiet=$false;$reply="MALL D0 A0 E$e";. $handleReply
    Assert-Test $quiet "E$e must suspend repeats"
    $reply='GATE B1 R1 E0';. $handleReply
    Assert-Test $quiet 'Gate recovery must never resume repeats'
}
$count=$serialLink.Sent.Count;$key='C';. $handleKey
Assert-Test (-not $quiet -and $serialLink.Sent.Count -eq $count) 'C must not ARM'
foreach($k in 'O','V','K','G') {$key=$k;. $handleKey}
Assert-Test (($serialLink.Sent|Select-Object -Last 4) -notcontains "`nARM`n") 'Query must not ARM'
$key='S';. $handleKey
Assert-Test ($command -eq 'STOP' -and -not $quiet) 'STOP must override drive'
$key='B';. $handleKey
Assert-Test (-not $motorConfirmed -and $command -eq 'STOP') 'Selection must stop and await confirmation'
# New drive keys must retain explicit opt-in and ALL-selection confirmation.
$LiftedTest=$false;$motorConfirmed=$true;$selectedMotor='ALL';$command='STOP'
foreach($k in 'W','J','E') {
    $count=$serialLink.Sent.Count;$key=$k;. $handleKey
    Assert-Test ($serialLink.Sent.Count -eq $count -and $command -eq 'STOP') 'Drive key bypassed default lock'
}
$LiftedTest=$true;$motorConfirmed=$false
$key='W';$count=$serialLink.Sent.Count;. $handleKey
Assert-Test ($serialLink.Sent.Count -eq $count) 'Unconfirmed ALL must not start'
$motorConfirmed=$true;$selectedMotor='A';$key='J';. $handleKey
Assert-Test ($serialLink.Sent.Count -eq $count) 'Individual selection must not start a drive action'
$selectedMotor='ALL'
foreach($pair in @(@('W','F'),@('J','L'),@('E','R'))) {
    $key=$pair[0];. $handleKey
    Assert-Test ($command -eq ('DRIVE '+$pair[1]+' 60') -and -not $quiet -and $serialLink.Sent[-1] -eq "`nARM`n") 'Drive mapping or explicit ARM incorrect'
    $reply='MALL D0 A0 E9';. $handleReply
    Assert-Test $quiet 'Obstacle must suspend drive repeats'
    $reply='GATE B1 R1 E0';. $handleReply
    Assert-Test $quiet 'Gate recovery restarted drive'
    $count=$serialLink.Sent.Count;$key='C';. $handleKey
    Assert-Test ($serialLink.Sent.Count -eq $count -and $command -eq ('DRIVE '+$pair[1]+' 60')) 'C must repeat drive without ARM'
    $count=$serialLink.Sent.Count;$key='P';. $handleKey
    Assert-Test ($serialLink.Sent.Count -eq $count+1 -and $serialLink.Sent[-1] -eq "DRIVE`n") 'P must only query applied outputs'
    $key='S';. $handleKey
    Assert-Test ($command -eq 'STOP' -and -not $quiet) 'S must cancel drive repeats'
}
Write-Output 'PASS drive console: W/J/E mapping, mode and selection locks, P query, fault suspension, C without ARM, S override'
# Execute the actual startup write/mode branch and finally block with a fake port.
$startup=$ast.FindAll({param($n) ($n -is [Management.Automation.Language.InvokeMemberExpressionAst] -and $n.Extent.Text -like '*BENCH OFF*MOTOR A*') -or ($n -is [Management.Automation.Language.IfStatementAst] -and $n.Extent.Text -like '*BENCH ON*' -and $n.Clauses[0].Item1.Extent.Text -eq '$LiftedTest')},$true)
foreach($mode in $false,$true) {
    $serialLink.Sent.Clear();$LiftedTest=$mode
    foreach($node in $startup) {& ([scriptblock]::Create($node.Extent.Text))}
    Assert-Test ($serialLink.Sent[0] -eq "`nSTOP`nBENCH OFF`nMOTOR A`nSTATUS`n") 'Startup must disarm and lock before enabling'
    Assert-Test (($serialLink.Sent -contains "BENCH ON`nSTATUS`n") -eq $mode) 'Startup mode mismatch'
}
$try=$ast.Find({param($n) $n -is [Management.Automation.Language.TryStatementAst]},$true)
$serialLink|Add-Member NoteProperty IsOpen $true
$serialLink|Add-Member ScriptMethod Close {$this.IsOpen=$false}
$serialLink|Add-Member ScriptMethod Dispose {}
& ([scriptblock]::Create($try.Finally.Extent.Text.TrimStart('{').TrimEnd('}')))
Assert-Test (-not $serialLink.IsOpen -and $serialLink.Sent[-1] -eq "`nSTOP`nBENCH OFF`n") 'Exit must STOP and disable bench'
Write-Output 'PASS actual console handlers/startup/exit: default lock, explicit start, fault pauses, no restart on gate recovery, STOP/selection, queries and close disable. No real serial port opened.'

$LiftedTest=$true;$key='A';. $handleKey
$reply='MA D0 A0 E0';. $handleReply
$reply='CAL FL 0 100';. $handleCalReply
$testDuty=35;$key='N';. $handleKey
Assert-Test ($command -eq 'PWM 35' -and -not $motorStopped) 'N must explicitly start selected raw duty'
$count=$serialLink.Sent.Count;$key='M';. $handleKey
Assert-Test ($serialLink.Sent.Count -eq $count -and -not $calibrationPending) 'Setting while running must be blocked'
$key='S';. $handleKey;$key='M';. $handleKey
Assert-Test ($serialLink.Sent.Count -eq $count) 'STOP key alone is not board confirmation'
$reply='MA D0 A0 E0';. $handleReply
$key='+';. $handleKey
Assert-Test ($testDuty -eq 40 -and $command -eq 'STOP') 'Duty adjustment must not start motion'
$key='N';. $handleKey;$reply='MA D40 A1 E0';. $handleReply
Assert-Test (-not $motorStopped -and $command -eq 'PWM 40') 'New duty reply must clear stopped state'
$key='S';. $handleKey;$reply='MA D0 A0 E0';. $handleReply
$key='M';. $handleKey
Assert-Test ($serialLink.Sent[-1] -eq "CAL FL 40 100`n" -and $calibrationPending -and $calibration.FL.Minimum -eq 0) 'Save must await board value'
$count=$serialLink.Sent.Count
foreach($k in 'N','5','M',']') {$key=$k;. $handleKey}
Assert-Test ($serialLink.Sent.Count -eq $count -and $command -eq 'STOP') 'Pending write must block motion and additional settings'
$reply='CAL FL 0 100';. $handleCalReply
Assert-Test ($null -ne $calibrationPending) 'Old report must not confirm new setting'
$reply='CAL FL 40 100';. $handleCalReply
Assert-Test (-not $calibrationPending -and $calibration.FL.Minimum -eq 40) 'Matching echo must confirm profile'
$key='[';. $handleKey
Assert-Test ($serialLink.Sent[-1] -eq "CAL FL 40 95`n") 'Gain must preserve actual minimum'
$reply='CAL FL 40 95';. $handleCalReply
$key='Y';. $handleKey
Assert-Test ($serialLink.Sent[-1] -eq "CAL`n" -and $command -eq 'STOP') 'Y must only query'
foreach($k in @('-')*20) {$key=$k;. $handleKey}
Assert-Test ($testDuty -eq 25) 'Raw duty lower bound'
foreach($k in @('+')*20) {$key=$k;. $handleKey}
Assert-Test ($testDuty -eq 50) 'Raw duty upper bound'
$key='M';. $handleKey;$reply='MA D0 A0 E2';. $handleReply
Assert-Test (-not $calibrationPending -and $calibration.FL.Minimum -eq 40 -and $quiet) 'Rejected write must not change cached values'
$LiftedTest=$false;$count=$serialLink.Sent.Count;$key='N';. $handleKey
Assert-Test ($serialLink.Sent.Count -eq $count) 'N must respect default lock'
$LiftedTest=$true;$selectedMotor='ALL';$motorConfirmed=$true;$key='N';. $handleKey
Assert-Test ($serialLink.Sent.Count -eq $count) 'N must test a single wheel'
$key='A';. $handleKey;$reply='MA D0 A0 E0';. $handleReply
Assert-Test ($testDuty -eq 35) 'Selecting another single wheel must restore initial test duty'
$key='M';. $handleKey
Assert-Test ($null -ne $calibrationPending) 'Expected pending calibration'
$key='S';. $handleKey
Assert-Test (-not $calibrationPending -and $calibration.Count -eq 0 -and $command -eq 'STOP' -and $serialLink.Sent[-1] -eq "`nSTOP`nCAL`n") 'S must safely cancel a lost acknowledgement and query actual state'
$count=$serialLink.Sent.Count;$key='M';. $handleKey
Assert-Test ($serialLink.Sent.Count -eq $count) 'Cancelled wait still requires fresh stop confirmation'
Write-Output 'PASS calibration console: bounded raw steps, single-wheel/mode locks, stopped confirmation, board echo, pending/rejected writes, query and gain adjustment. No real port opened.'

$nvmReply=$ast.Find({param($n) $n -is [Management.Automation.Language.IfStatementAst] -and $n.Clauses[0].Item1.Extent.Text.Contains("`$reply -match '^NVM ")},$true)
$handleNvmReply=[scriptblock]::Create($nvmReply.Extent.Text)
$LiftedTest=$true;$motorStopped=$true;$calibrationPending=$null;$profileRestoreBlocked=$false;$nvmPending=$false
$count=$serialLink.Sent.Count;$key='Z';. $handleKey
Assert-Test ($serialLink.Sent.Count -eq $count) 'Flash save must refuse lifted mode'
$LiftedTest=$false;$motorStopped=$false;. $handleKey
Assert-Test ($serialLink.Sent.Count -eq $count) 'Flash save requires confirmed stop'
$motorStopped=$true;$profileRestoreBlocked=$true;. $handleKey
Assert-Test ($serialLink.Sent.Count -eq $count) 'Flash save must refuse partial RAM restore'
$profileRestoreBlocked=$false;. $handleKey
Assert-Test ($nvmPending -and $quiet -and $command -eq 'STOP' -and $serialLink.Sent[-1] -eq "CAL SAVE`n") 'Explicit stopped save request'
$count=$serialLink.Sent.Count
foreach($k in 'Z','U','W','N','M','F') {$key=$k;. $handleKey}
Assert-Test ($serialLink.Sent.Count -eq $count) 'Pending save must block changes and retries'
$reply='NVM V0 D1 E2';. $handleNvmReply
Assert-Test $nvmPending 'Busy is not success'
$key='9';. $handleKey
Assert-Test ($serialLink.Sent[-1] -eq "NVM`n") '9 must only query'
$reply='NVM V1 D0 E0';. $handleNvmReply
Assert-Test (-not $nvmPending -and $command -eq 'STOP') 'Completion must not start motors'
$nvmPending=$true;$reply='NVM V1 D1 E5';. $handleNvmReply
Assert-Test $nvmPending 'Flash timeout must keep console locked'
$reply='NVM V1 D1 E4';. $handleNvmReply
Assert-Test (-not $nvmPending) 'Reported completed failure can allow explicit retry'
Write-Output 'PASS B8 console: monitor/stop/partial-restore guards, explicit save, pending lock, query, completion remains stopped, timeout stays locked'
