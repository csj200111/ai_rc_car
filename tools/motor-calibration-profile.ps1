# PC-only profile storage and nonblocking CAL transaction. No port is opened here.
function ConvertTo-MotorProfileWheels($Value) {
    $names = @('FL','FR','RL','RR')
    if ($null -eq $Value -or (@($Value.PSObject.Properties.Name | Sort-Object) -join ',') -cne 'FL,FR,RL,RR') {
        throw 'Profile must contain exactly FL, FR, RL and RR.'
    }
    $result = [ordered]@{}
    foreach ($name in $names) {
        $entry = $Value.$name
        if ($null -eq $entry -or (@($entry.PSObject.Properties.Name | Sort-Object) -join ',') -cne 'Gain,Minimum') {
            throw "Invalid profile fields for $name."
        }
        $m = $entry.Minimum; $g = $entry.Gain
        if (($m -isnot [int] -and $m -isnot [long]) -or ($g -isnot [int] -and $g -isnot [long]) -or
            ($m -ne 0 -and ($m -lt 25 -or $m -gt 50)) -or $g -lt 50 -or $g -gt 100) {
            throw "Invalid calibration range/type for $name."
        }
        $result[$name] = @{ Minimum=[int]$m; Gain=[int]$g }
    }
    return $result
}

function Read-MotorProfile([string]$Path) {
    $file = Get-Item -LiteralPath $Path -ErrorAction Stop
    if ($file.PSIsContainer -or $file.Length -gt 16384) { throw 'Invalid or oversized profile file.' }
    $value = [IO.File]::ReadAllText($file.FullName) | ConvertFrom-Json -ErrorAction Stop
    if (($value.SchemaVersion -isnot [int] -and $value.SchemaVersion -isnot [long]) -or $value.SchemaVersion -ne 1) {
        throw 'Unsupported profile schema.'
    }
    return ConvertTo-MotorProfileWheels $value.Wheels
}

function Write-MotorProfile([string]$Path, $Wheels) {
    $value = [ordered]@{ SchemaVersion=1; SavedAtUtc=[DateTime]::UtcNow.ToString('o'); Wheels=$Wheels }
    $json = $value | ConvertTo-Json -Depth 5
    # Validate the exact representation to be written, before touching the old file.
    $null = ConvertTo-MotorProfileWheels (($json | ConvertFrom-Json).Wheels)
    $full = [IO.Path]::GetFullPath($Path)
    $directory = [IO.Path]::GetDirectoryName($full)
    $null = [IO.Directory]::CreateDirectory($directory)
    $temporary = Join-Path $directory ('.calibration-' + [Guid]::NewGuid().ToString('N') + '.tmp')
    try {
        [IO.File]::WriteAllText($temporary, $json + "`n", [Text.UTF8Encoding]::new($false))
        if ([IO.File]::Exists($full)) { [IO.File]::Replace($temporary, $full, $full + '.bak') }
        else { [IO.File]::Move($temporary, $full) }
    } finally {
        if ([IO.File]::Exists($temporary)) { Remove-Item -LiteralPath $temporary -ErrorAction SilentlyContinue }
    }
}

function New-MotorProfileJob([string]$Mode, [string]$Path, [string]$Motor, [long]$Now) {
    if ($Mode -notin 'Save','Restore') { throw 'Invalid profile operation.' }
    $target = if ($Mode -eq 'Restore') { Read-MotorProfile $Path } else { $null }
    $job = @{
        Mode=$Mode; Path=[IO.Path]::GetFullPath($Path); Motor=$Motor; Target=$target
        Phase='Stop'; Deadline=($Now+5000); Index=0; Snapshot=[ordered]@{}; WheelIndex=0
        Outbox=[Collections.Generic.List[string]]::new(); Status='Pending'; Message=''
    }
    $job.Outbox.Add("`nSTOP`nSTATUS`n")
    return $job
}

function Stop-MotorProfileJob($Job, [string]$Reason) {
    if ($Job.Status -ne 'Pending') { return }
    $Job.Status='Failed'; $Job.Message=$Reason
    $Job.Outbox.Clear(); $Job.Outbox.Add("`nSTOP`n")
}

function Send-MotorProfileWheel($Job, [long]$Now) {
    $name = @('FL','FR','RL','RR')[$Job.WheelIndex]
    $entry = $Job.Target[$name]
    $Job.Phase='Verify'; $Job.Deadline=$Now+5000
    $Job.Outbox.Add("CAL $name $($entry.Minimum) $($entry.Gain)`n")
}

function Update-MotorProfileJob($Job, [string]$Reply, [long]$Now) {
    if ($Job.Status -ne 'Pending') { return }
    if ($Now -ge $Job.Deadline) { Stop-MotorProfileJob $Job 'Profile operation timed out; STOP requested.'; return }
    if ($Reply -match '^M(ALL|AB|RL|RR|RB|A|B) D([0-9]+) A([01]) E([0-9])$') {
        if ($Matches[1] -ne $Job.Motor -or $Matches[2] -ne '0' -or $Matches[3] -ne '0' -or $Matches[4] -ne '0') {
            Stop-MotorProfileJob $Job 'Motor is not confirmed stopped/error-free; operation cancelled.'; return
        }
        if ($Job.Phase -eq 'Stop') {
            $Job.Phase='Drain'; $Job.Deadline=$Now+5000; $Job.Outbox.Add("CAL`n")
        }
        return
    }
    if ($Job.Phase -eq 'Stop' -or -not $Reply.StartsWith('CAL ')) { return }
    if ($Reply -notmatch '^CAL (FL|FR|RL|RR) ([0-9]{1,2}) ([0-9]{2,3})$') {
        Stop-MotorProfileJob $Job 'Malformed CAL reply.'; return
    }
    $name=$Matches[1]; $m=[int]$Matches[2]; $g=[int]$Matches[3]
    if (($m -ne 0 -and ($m -lt 25 -or $m -gt 50)) -or $g -lt 50 -or $g -gt 100) {
        Stop-MotorProfileJob $Job 'Out-of-range CAL reply.'; return
    }
    $names=@('FL','FR','RL','RR')
    if ($name -eq 'FL') { $Job.Index=0; $Job.Snapshot=[ordered]@{} }
    if ($name -ne $names[$Job.Index]) { $Job.Index=0; $Job.Snapshot=[ordered]@{}; return }
    $Job.Snapshot[$name]=@{ Minimum=$m; Gain=$g }; $Job.Index++
    if ($Job.Index -ne 4) { return }
    $Job.Index=0
    if ($Job.Phase -eq 'Drain') {
        # The first complete report may have been queued before STOP. Request a fresh one.
        $Job.Phase='Read'; $Job.Deadline=$Now+5000; $Job.Outbox.Add("CAL`n"); return
    }
    if ($Job.Phase -eq 'Read') {
        if ($Job.Mode -eq 'Save') {
            try { Write-MotorProfile $Job.Path $Job.Snapshot }
            catch { Stop-MotorProfileJob $Job ('Save failed: ' + $_.Exception.Message); return }
            $Job.Status='Done'; $Job.Message='Saved board calibration to ' + $Job.Path; return
        }
        Send-MotorProfileWheel $Job $Now; return
    }
    $name=$names[$Job.WheelIndex]
    if ($Job.Snapshot[$name].Minimum -ne $Job.Target[$name].Minimum -or $Job.Snapshot[$name].Gain -ne $Job.Target[$name].Gain) {
        Stop-MotorProfileJob $Job ('Restore verification mismatch: ' + $name); return
    }
    if ($Job.WheelIndex -lt 3) { $Job.WheelIndex++; Send-MotorProfileWheel $Job $Now; return }
    foreach ($name in $names) {
        if ($Job.Snapshot[$name].Minimum -ne $Job.Target[$name].Minimum -or $Job.Snapshot[$name].Gain -ne $Job.Target[$name].Gain) {
            Stop-MotorProfileJob $Job ('Final restore verification mismatch: ' + $name); return
        }
    }
    $Job.Status='Done'; $Job.Message='Restored and verified all four RAM settings. Motors remain stopped.'
}
