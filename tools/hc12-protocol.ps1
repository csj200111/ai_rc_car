# Matches tc275/RadioProtocol.h. These functions never open a serial port.
function Get-Hc12Crc([string]$Text) {
    $crc=65535
    foreach($b in [Text.Encoding]::ASCII.GetBytes($Text)) {
        $crc=$crc -bxor ([int]$b -shl 8)
        for($i=0;$i -lt 8;$i++) {
            if($crc -band 32768) {$crc=(($crc -shl 1) -bxor 4129) -band 65535}
            else {$crc=($crc -shl 1) -band 65535}
        }
    }
    return $crc
}
function New-Hc12Frame([uint32]$Session,[int]$Sequence,[string]$Payload) {
    if($Sequence -lt 0 -or $Sequence -gt 65535 -or $Payload -notmatch '^[ -)+-~]{1,15}$') {throw 'Invalid radio frame payload/sequence.'}
    $body='{0:X8}:{1:X4}:{2}' -f $Session,$Sequence,$Payload
    return ('@'+$body+('*{0:X4}' -f (Get-Hc12Crc $body))+"`n")
}
function Read-Hc12Frame([string]$Line) {
    if($Line -cnotmatch '^@([0-9A-F]{8}):([0-9A-F]{4}):([ -)+-~]{1,15})\*([0-9A-F]{4})$') {throw 'Malformed radio reply.'}
    $session=[Convert]::ToUInt32($Matches[1],16);$seq=[Convert]::ToInt32($Matches[2],16);$payload=$Matches[3]
    $crc=[Convert]::ToInt32($Matches[4],16)
    if((Get-Hc12Crc $Line.Substring(1,$Line.Length-6)) -ne $crc) {throw 'Radio reply CRC mismatch.'}
    return @{Session=$session;Sequence=$seq;Payload=$payload}
}
function New-Hc12Client([bool]$Lifted,[long]$Now,[bool]$WirelessOnly=$false) {
    $c=@{Lifted=$Lifted;WirelessOnly=$WirelessOnly;State='Hello';Session=[uint32]0;Sequence=0;Pending=$null;Deadline=($Now+2500)
        Desired='STOP';Silent=$false;FaultReason=$null;NextSend=$Now;Queue=[Collections.Generic.List[string]]::new()
        Outbox=[Collections.Generic.List[string]]::new();Messages=[Collections.Generic.List[string]]::new()}
    if($WirelessOnly) {$c.Outbox.Add("`nHELLO RADIO`n")}
    else {$c.Outbox.Add("`nSTOP`nHELLO`n")}
    return $c
}
function Stop-Hc12Client($Client,[string]$Reason) {
    $Client.FaultReason=$Reason
    $Client.State='Fault';$Client.Pending=$null;$Client.Desired='STOP';$Client.Queue.Clear()
    $Client.Outbox.Clear();$Client.Outbox.Add("`nSTOP`n");$Client.Messages.Add($Reason+' STOP requested; H starts a new stopped session.')
}
function Restart-Hc12Client($Client,[long]$Now) {
    $fresh=New-Hc12Client $Client.Lifted $Now ([bool]$Client.WirelessOnly)
    foreach($k in @($fresh.Keys)) {$Client[$k]=$fresh[$k]}
}
function Set-Hc12Key($Client,[string]$Key,[long]$Now) {
    if($Key -in 'S','0') {
        # Emergency STOP bypasses the request queue and revokes the old session.
        Stop-Hc12Client $Client 'STOP requested.';return
    }
    if($Key -eq 'H') {Restart-Hc12Client $Client $Now;return}
    if($Key -eq 'T') {$Client.Silent=$true;$Client.Queue.Clear();$Client.Messages.Add('Silent test: board command lease must stop motion within 1 second.');return}
    if($Key -notin 'W','J','E','G','A') {return}
    if($Client.State -ne 'Ready' -or $Client.Pending -or $Client.Queue.Count) {
        $Client.Messages.Add('Wait for Ready/acknowledgement, or press H after a stop/fault.');return
    }
    if($Key -eq 'G') {$Client.Queue.Add('STATUS');return}
    if(-not $Client.Lifted) {$Client.Messages.Add('Motor mode locked. Restart with -LiftedTest and raised wheels.');return}
    if($Key -eq 'A') {
        if($Client.Desired -ne 'STOP') {$Client.Messages.Add('Press S then H and wait for Ready before changing mode.');return}
        $Client.Silent=$false;$Client.Desired='AUTO KEEP'
        $Client.Queue.Add('AUTO ON');$Client.Queue.Add('AUTO START')
        $Client.Messages.Add('Explicit automatic avoidance start (policy selected by firmware). AF=forward AL=left AR=right AS=stopped. S stops; H never restarts.')
        return
    }
    if($Client.Desired -eq 'AUTO KEEP') {$Client.Messages.Add('Press S then H before returning to manual drive.');return}
    $action=switch($Key) {'W'{'F'} 'J'{'L'} 'E'{'R'}}
    $Client.Silent=$false;$Client.Desired="DRIVE $action 60"
    $Client.Queue.Add('ARM');$Client.Queue.Add($Client.Desired)
    $Client.Messages.Add("Explicit $action start requested: driven wheels 60%, turning inside wheels OFF, with stored RAM calibration.")
}
function Update-Hc12Client($Client,[string]$Line,[long]$Now) {
    if($Client.State -eq 'Fault') {return}
    if(($Client.State -eq 'Hello' -or $Client.Pending) -and $Now -ge $Client.Deadline) {
        Stop-Hc12Client $Client 'Radio acknowledgement timeout.';return
    }
    if($Line) {
        try {$frame=Read-Hc12Frame $Line} catch {Stop-Hc12Client $Client $_.Exception.Message;return}
        if($Client.State -eq 'Hello') {
            if($frame.Payload -ne 'READY' -or $frame.Sequence -ne 0 -or $frame.Session -eq 0) {return}
            $Client.Session=$frame.Session;$Client.State='Setup';$Client.Sequence=0
            $Client.Queue.Add('STOP');$Client.Queue.Add('MOTOR ALL')
            if($Client.Lifted) {$Client.Queue.Add('BENCH ON')} else {$Client.Queue.Add('BENCH OFF')}
            $Client.Queue.Add('STATUS');$Client.Messages.Add('Radio session established; confirming stopped configuration.')
        } elseif($frame.Session -eq $Client.Session) {
            if($frame.Payload -notmatch '^(M(?:ALL|A)|A[SFLR]) D(0|60) A([01]) E([0-9])$') {
                Stop-Hc12Client $Client 'Unexpected radio acknowledgement.';return
            }
            $Client.Messages.Add('Board: '+$frame.Payload)
            if($Matches[4] -ne '0') {Stop-Hc12Client $Client ('Board stopped/rejected: E'+$Matches[4]);return}
            if($Client.Pending -and $frame.Sequence -eq $Client.Sequence) {
                $command=$Client.Pending
                $automatic=$command -in 'AUTO START','AUTO KEEP'
                if(($command -eq 'AUTO ON' -and ($Matches[1] -ne 'AS' -or $Matches[2] -ne '0' -or $Matches[3] -ne '0')) -or
                   ($command -eq 'AUTO OFF' -and ($Matches[1] -ne 'MALL' -or $Matches[2] -ne '0' -or $Matches[3] -ne '0')) -or
                   ($automatic -and ($Matches[1] -notin 'AS','AF','AL','AR' -or $Matches[3] -ne '1' -or
                       ($Matches[1] -eq 'AS' -and $Matches[2] -ne '0') -or
                       ($Matches[1] -ne 'AS' -and $Matches[2] -ne '60'))) -or
                   ($command -eq 'ARM'  -and ($Matches[2] -ne '0' -or $Matches[3] -ne '1')) -or
                   ($command.StartsWith('DRIVE ') -and ($Matches[1] -ne 'MALL' -or $Matches[2] -ne '60' -or $Matches[3] -ne '1')) -or
                   ($command -in 'STOP','MOTOR ALL','BENCH ON','BENCH OFF' -and ($Matches[2] -ne '0' -or $Matches[3] -ne '0'))) {
                    Stop-Hc12Client $Client 'Applied state does not match the command.';return
                }
                $Client.Pending=$null
                if($Client.State -eq 'Setup' -and $Client.Queue.Count -eq 0) {
                    $Client.State='Ready';$Client.Messages.Add('Ready. A=automatic avoidance; W=forward J=left E=right; S=STOP, H=reconnect stopped, T=silence, G=status, Q=quit.')
                }
            }
        }
    }
    if($Client.State -in 'Setup','Ready' -and -not $Client.Pending -and -not $Client.Silent -and $Now -ge $Client.NextSend) {
        $command=$null
        if($Client.Queue.Count) {$command=$Client.Queue[0];$Client.Queue.RemoveAt(0)}
        elseif($Client.State -eq 'Ready' -and $Client.Desired -ne 'STOP') {$command=$Client.Desired}
        if($command) {
            if($Client.Sequence -ge 65535) {Stop-Hc12Client $Client 'Radio sequence exhausted.';return}
            $Client.Sequence++;$Client.Pending=$command;$Client.Deadline=$Now+700;$Client.NextSend=$Now+200
            $Client.Outbox.Add((New-Hc12Frame $Client.Session $Client.Sequence $command))
        }
    }
}
