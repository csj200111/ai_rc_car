$ErrorActionPreference = 'Stop'
$tokens = $null; $errors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile(
    (Join-Path $PSScriptRoot 'tc275-d1-console.ps1'), [ref]$tokens, [ref]$errors)
if ($errors.Count) { throw ($errors | Out-String) }
$keys = $ast.Find({ param($n) $n -is [System.Management.Automation.Language.SwitchStatementAst] }, $true)
$replies = $ast.Find({ param($n) $n -is [System.Management.Automation.Language.IfStatementAst] -and $n.Clauses[0].Item1.Extent.Text -like '$reply -match*' }, $true)
$handleKey = [scriptblock]::Create($keys.Extent.Text)
$handleReply = [scriptblock]::Create($replies.Extent.Text)
$serialLink = [pscustomobject]@{ Sent = [System.Collections.Generic.List[string]]::new() }
$serialLink | Add-Member ScriptMethod Write { param($s) $this.Sent.Add([string]$s) }
$serialLink | Add-Member ScriptMethod DiscardInBuffer {}
function Assert-Test($condition, $message) { if (-not $condition) { throw $message } }
$key='F'; . $handleKey
Assert-Test ($selectedMotor -eq 'ALL' -and $command -eq 'STOP' -and -not $motorConfirmed) 'Selection must stop.'
$reply='MALL D0 A0 E0'; . $handleReply
Assert-Test $motorConfirmed 'Selection confirmation failed.'
$key='O'; . $handleKey
Assert-Test ($serialLink.Sent[$serialLink.Sent.Count-1] -eq "OBSTACLE`n" -and $command -eq 'STOP') 'O must only query.'
$reply='OBS IL F E0'; . $handleReply
Assert-Test ($selectedMotor -eq 'ALL' -and $command -eq 'STOP') 'Obstacle report must not arm.'
$key='V'; . $handleKey
Assert-Test ($serialLink.Sent[$serialLink.Sent.Count-1] -eq "SENSORS`n" -and $command -eq 'STOP') 'V must only query.'
$reply='US S1 V1 E0'; . $handleReply
Assert-Test ($selectedMotor -eq 'ALL' -and $command -eq 'STOP') 'Sensor reply must not arm.'
$key='K'; . $handleKey
Assert-Test ($serialLink.Sent[$serialLink.Sent.Count-1] -eq "STATUS`n" -and $command -eq 'STOP') 'K must only query.'
$reply='CAN L1 E0'; . $handleReply
Assert-Test ($selectedMotor -eq 'ALL' -and $command -eq 'STOP') 'CAN status must not change motor state.'
$key='5'; . $handleKey
Assert-Test ($command -eq 'PWM 50') 'Rejection test must request PWM.'
$reply='MALL D0 A0 E7'; . $handleReply
$reply='MALL D0 A0 E6'; . $handleReply
$reply='MB D0 A0 E6'; . $handleReply
Assert-Test (-not $motorConfirmed -and $command -eq 'STOP') 'E6 motor mismatch must stop.'
$sent=$serialLink.Sent.Count
$key='5'; . $handleKey
Assert-Test ($serialLink.Sent.Count -eq $sent) 'Unconfirmed selection must not arm.'
$key='S'; . $handleKey
Assert-Test ($command -eq 'STOP') 'STOP failed.'
'PASS actual console handlers: K/V status queries, CAN/motor report distinction, E6/E7 parsing, selection confirmation, STOP'
