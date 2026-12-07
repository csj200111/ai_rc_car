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
'PASS actual console handlers: AB selection, old-firmware rejection, stopped acknowledgement, drive, T/C/S, A/B'
