$ErrorActionPreference = 'Stop'
$scriptTokens = $null
$scriptErrors = $null
$consoleAst = [System.Management.Automation.Language.Parser]::ParseFile(
    (Join-Path $PSScriptRoot 'tc275-d1-console.ps1'), [ref]$scriptTokens, [ref]$scriptErrors)
if ($scriptErrors.Count) { throw ($scriptErrors | Out-String) }
$keyAst = $consoleAst.Find({ param($n) $n -is [System.Management.Automation.Language.SwitchStatementAst] }, $true)
$replyAst = $consoleAst.Find({ param($n)
    $n -is [System.Management.Automation.Language.IfStatementAst] -and
    $n.Clauses[0].Item1.Extent.Text -like '$reply -match*'
}, $true)
if (-not $keyAst -or -not $replyAst) { throw 'Console handler not found.' }
$handleKey = [scriptblock]::Create($keyAst.Extent.Text)
$handleReply = [scriptblock]::Create($replyAst.Extent.Text)
$serialLink = [pscustomobject]@{ Sent = [System.Collections.Generic.List[string]]::new() }
$serialLink | Add-Member ScriptMethod Write { param($s) $this.Sent.Add([string]$s) }
$serialLink | Add-Member ScriptMethod DiscardInBuffer {}
function Assert-Console($condition, $message) { if (-not $condition) { throw $message } }
$key = 'D'; . $handleKey
Assert-Console ($selectedMotor -eq 'AB' -and -not $motorConfirmed -and $command -eq 'STOP') 'D must stop and select AB.'
Assert-Console ($serialLink.Sent[0] -eq "`nSTOP`nMOTOR AB`nSTATUS`n") 'AB command mismatch.'
$sentCount = $serialLink.Sent.Count
$key = '5'; . $handleKey
Assert-Console ($serialLink.Sent.Count -eq $sentCount) 'Must not ARM before confirmation.'
$reply = 'MA D0 A0 E2'; . $handleReply
Assert-Console (-not $motorConfirmed -and $command -eq 'STOP') 'Old firmware reply must not confirm AB.'
$reply = 'MAB D50 A1 E0'; . $handleReply
Assert-Console (-not $motorConfirmed) 'Running reply must not confirm stopped selection.'
$reply = 'MAB D0 A0 E0'; . $handleReply
Assert-Console $motorConfirmed 'AB stopped acknowledgement not accepted.'
$key = '5'; . $handleKey
Assert-Console ($serialLink.Sent[$serialLink.Sent.Count-1] -eq "`nARM`n" -and $command -eq 'PWM 50') '5 must ARM and request 50%.'
$key = 'T'; . $handleKey
Assert-Console $quiet 'T must silence.'
$sentCount = $serialLink.Sent.Count
$key = 'C'; . $handleKey
Assert-Console (-not $quiet -and $command -eq 'PWM 50' -and $serialLink.Sent.Count -eq $sentCount) 'C must resume WITHOUT ARM.'
$key = 'S'; . $handleKey
Assert-Console ($command -eq 'STOP') 'S must stop both.'
foreach ($single in @('A','B')) {
    $key = $single; . $handleKey
    Assert-Console ($selectedMotor -eq $single -and -not $motorConfirmed -and $command -eq 'STOP') 'Single selection regression.'
    $reply = "M$single D0 A0 E0"; . $handleReply
    Assert-Console $motorConfirmed 'Single acknowledgement regression.'
}
foreach ($rear in @(@('L','RL'),@('R','RR'),@('H','RB'),@('F','ALL'))) {
    $key = $rear[0]; . $handleKey
    Assert-Console ($selectedMotor -eq $rear[1] -and -not $motorConfirmed -and $command -eq 'STOP') 'Rear selection failed.'
    Assert-Console ($serialLink.Sent[$serialLink.Sent.Count-1] -eq "`nSTOP`nMOTOR $($rear[1])`nSTATUS`n") 'Rear command mismatch.'
    $reply = 'MA D0 A0 E2'; . $handleReply
    $sentCount = $serialLink.Sent.Count
    $key = '5'; . $handleKey
    Assert-Console (-not $motorConfirmed -and $serialLink.Sent.Count -eq $sentCount) 'Old firmware must not arm a rear request.'
    $reply = "M$($rear[1]) D0 A0 E0"; . $handleReply
    Assert-Console $motorConfirmed 'Rear acknowledgement failed.'
    $key = '5'; . $handleKey
    Assert-Console ($command -eq 'PWM 50') 'Rear drive request failed.'
    $key = 'T'; . $handleKey
    $sentCount = $serialLink.Sent.Count
    $key = 'C'; . $handleKey
    Assert-Console (-not $quiet -and $serialLink.Sent.Count -eq $sentCount) 'Rear C must not ARM.'
    $key = 'S'; . $handleKey
    Assert-Console ($command -eq 'STOP') 'Rear STOP failed.'
}
'PASS actual console handlers: A/B/AB/RL/RR/RB/ALL, old-firmware rejection, acknowledgement, drive, T/C/S'
