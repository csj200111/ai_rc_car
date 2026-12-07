$ErrorActionPreference='Stop'
$tokens=$null; $errors=$null
$ast=[Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot 'tc275-d1-console.ps1'),[ref]$tokens,[ref]$errors)
if ($errors.Count) {throw ($errors|Out-String)}
$keys=$ast.Find({param($n) $n -is [Management.Automation.Language.SwitchStatementAst]},$true)
$replies=$ast.Find({param($n) $n -is [Management.Automation.Language.IfStatementAst] -and $n.Clauses[0].Item1.Extent.Text -like '$reply -match*'},$true)
$handleKey=[scriptblock]::Create($keys.Extent.Text)
$handleReply=[scriptblock]::Create($replies.Extent.Text)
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
