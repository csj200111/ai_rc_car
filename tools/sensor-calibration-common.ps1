# Pure parsing/statistics plus bounded snapshot acquisition. No port is opened here.
function Read-CalibrationSnapshot {
    param($Link, [int]$TimeoutMs = 1500)
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $nextStop = 0L
    $index = 0
    $channels = @('US', 'IL', 'IR')
    $result = @{}
    $Link.Write("STOP`nSENSORS`n")
    while ($watch.ElapsedMilliseconds -lt $TimeoutMs) {
        if ($watch.ElapsedMilliseconds -ge $nextStop) {
            $Link.Write("STOP`n")
            $nextStop = $watch.ElapsedMilliseconds + 200
        }
        try { $line = $Link.ReadLine().Trim() }
        catch {
            $cause = $_.Exception
            while ($cause.InnerException) { $cause = $cause.InnerException }
            if ($cause -is [TimeoutException]) { continue }
            throw
        }
        if (-not $line) { continue }
        if ($line -match '^M(ALL|AB|RL|RR|RB|A|B) D(0|25|50) A([01]) E([0-7])$') {
            if ($Matches[2] -ne '0' -or $Matches[3] -ne '0') { throw 'Motor output/ARM reported. Capture stopped.' }
            continue
        }
        if ($line -match '^CAN L[01] E[0-6]$') { continue }
        $channel = $channels[[int][Math]::Floor($index / 3)]
        switch ($index % 3) {
            0 {
                if ($line -notmatch "^$channel R([0-9]{1,4}) F([0-9]{1,4})$") { throw "Unexpected snapshot order/format: $line" }
                $raw = [int]$Matches[1]; $filtered = [int]$Matches[2]
                $limit = if ($channel -eq 'US') { 4000 } else { 4095 }
                if ($raw -gt $limit -or $filtered -gt $limit) { throw "Sensor value out of range: $line" }
                $result[$channel] = @{ R = $raw; F = $filtered }
            }
            1 {
                if ($line -notmatch "^$channel S([0-8]) V([01]) E([0-6])$") { throw "Unexpected snapshot order/format: $line" }
                $result[$channel].S = [int]$Matches[1]
                $result[$channel].V = [int]$Matches[2]
                $result[$channel].E = [int]$Matches[3]
            }
            2 {
                if ($line -notmatch "^$channel Q([0-9]{1,5})$") { throw "Unexpected snapshot order/format: $line" }
                if ([int]$Matches[1] -gt 65535) { throw "Sequence out of range: $line" }
                $result[$channel].Q = [int]$Matches[1]
            }
        }
        $index++
        if ($index -eq 9) { return $result }
    }
    # Never start another query after a partial reply: delayed lines could mix snapshots.
    throw "Sensor snapshot timed out after $index/9 lines. Stop and reopen the capture tool."
}

function Get-CalibrationRejection {
    param($Sample, $PreviousSequence)
    if ($Sample.S -ne 1 -or $Sample.V -ne 1 -or $Sample.E -ne 0) { return 'invalid_or_stale' }
    if ($Sample.R -le 0 -or $Sample.R -ge 4095 -or $Sample.F -le 0 -or $Sample.F -ge 4095) { return 'adc_rail' }
    if ($null -ne $PreviousSequence) {
        $delta = ([int]$Sample.Q - [int]$PreviousSequence + 65536) % 65536
        if ($delta -eq 0) { return 'duplicate' }
        if ($delta -ge 32768) { return 'sequence_restart_or_backward' }
    }
    return ''
}

function Get-CalibrationSummary {
    param([int[]]$Values)
    if ($Values.Count -eq 0) { throw 'No accepted samples.' }
    $sorted = @($Values | Sort-Object)
    $middle = [int][Math]::Floor($sorted.Count / 2)
    $median = if ($sorted.Count % 2) { $sorted[$middle] } else { ($sorted[$middle - 1] + $sorted[$middle]) / 2.0 }
    [pscustomobject]@{ Count = $sorted.Count; Min = $sorted[0]; Median = $median; Max = $sorted[-1]; Spread = $sorted[-1] - $sorted[0] }
}
