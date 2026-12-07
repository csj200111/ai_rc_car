param([string]$PlanName='plan.json')
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..')).TrimEnd('\')
$prefix=$root+'\'
if($PlanName -notmatch '^plan(?:-postcheck)?\.json$'){throw 'Unexpected plan name'}
$plan=Get-Content -LiteralPath (Join-Path $PSScriptRoot $PlanName) -Raw | ConvertFrom-Json
if([IO.Path]::GetFullPath($plan.root).TrimEnd('\') -ne $root){throw 'Plan root mismatch'}
$checked=@{}
$targets=@()
foreach($entry in $plan.files) {
    $path=[IO.Path]::GetFullPath((Join-Path $root $entry.path))
    if(-not $path.StartsWith($prefix,[StringComparison]::OrdinalIgnoreCase)){throw "Outside workspace: $path"}
    $item=Get-Item -LiteralPath $path -Force
    if($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)){throw "Not a regular file: $path"}
    $parent=$item.Directory
    while($parent -and $parent.FullName -ne $root) {
        if($checked.ContainsKey($parent.FullName)){break}
        if($parent.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Reparse ancestor: $($parent.FullName)"}
        $checked[$parent.FullName]=$true;$parent=$parent.Parent
    }
    if($item.Length -ne $entry.bytes -or (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $entry.sha256){throw "File changed since review: $path"}
    $targets+= [pscustomobject]@{absolute=$path;entry=$entry}
}
# Every file is reviewed before the first deletion. No recursive deletion or shell handoff.
$deleted=[Collections.Generic.List[object]]::new()
$manifest=Join-Path $PSScriptRoot ($PlanName.Replace('plan','deleted'))
try {
    foreach($target in $targets) {
        Remove-Item -LiteralPath $target.absolute -Force
        $deleted.Add($target.entry)
    }
} finally {
    [IO.File]::WriteAllText($manifest,($deleted | ConvertTo-Json -Depth 5),[Text.UTF8Encoding]::new($false))
}
$bytes=($deleted | Measure-Object bytes -Sum).Sum
Write-Output ("Removed {0} files; {1:N2} MiB" -f $deleted.Count,($bytes/1MB))
