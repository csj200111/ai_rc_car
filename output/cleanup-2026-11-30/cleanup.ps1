$ErrorActionPreference = 'Stop'
$workspacePath = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..')).TrimEnd('\')
$workspacePrefix = $workspacePath + '\'
function Assert-WorkspacePath([string]$path) {
    $full = [IO.Path]::GetFullPath($path)
    if (-not $full.StartsWith($workspacePrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Target outside workspace: $full"
    }
    $full
}
function Get-TreeFiles([string]$path) {
    $item = Get-Item -LiteralPath $path -Force
    $items = @($item)
    if ($item.PSIsContainer) { $items += @(Get-ChildItem -LiteralPath $path -Recurse -Force) }
    foreach ($child in $items) {
        $null = Assert-WorkspacePath $child.FullName
        if ($child.Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Refusing reparse point: $($child.FullName)"
        }
        if (-not $child.PSIsContainer) { $child }
    }
}

$legacyNames = @('.ads', '.settings', '.project', '.cproject', 'Configurations',
    'Libraries', 'Cpu0_Main.c', 'Cpu1_Main.c', 'Cpu2_Main.c',
    'Lcf_Gnuc_Tricore_Tc.lsl', 'Lcf_Tasking_Tricore_Tc.lsl')
$targets = @($legacyNames + @('TriCore Debug (TASKING)', 'tmp',
    'output\ir-calibration-test-5d3657494bfb434e85a599f59453fbaa')) |
    ForEach-Object { Assert-WorkspacePath (Join-Path $workspacePath $_) }
$executables = @(Get-ChildItem -LiteralPath (Join-Path $workspacePath 'output') -Filter 'test_*.exe' -File -Recurse)
foreach ($exe in $executables) {
    $sourceCandidates = @([IO.Path]::ChangeExtension($exe.FullName, '.c'),
        (Join-Path $exe.DirectoryName ($exe.BaseName + '_generated.c')))
    if ($exe.BaseName -eq 'test_can_protocol') { $sourceCandidates += Join-Path $exe.DirectoryName 'test_protocol.c' }
    if ($exe.BaseName -in @('test_wired_protocol','test_protocol')) { $sourceCandidates += Join-Path $workspacePath 'tests\wired-control\test_protocol.c' }
    if (-not @($sourceCandidates | Where-Object { Test-Path -LiteralPath $_ }).Count) {
        throw "No C source for generated executable: $($exe.FullName)"
    }
    $targets += Assert-WorkspacePath $exe.FullName
}
# Resolve and validate every deletion target and child before any deletion.
$deletedFiles = foreach ($target in $targets) {
    foreach ($file in @(Get-TreeFiles $target)) {
        [pscustomobject]@{ path = $file.FullName; bytes = $file.Length;
            sha256 = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash }
    }
}
$protected = foreach ($name in @('tc275','stm32','tools','tests','docs','.agents',
    'output\ir-calibration','output\reports')) {
    foreach ($file in @(Get-TreeFiles (Join-Path $workspacePath $name))) {
        [pscustomobject]@{ path = $file.FullName;
            sha256 = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash }
    }
}
$protected | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $PSScriptRoot 'protected-files.json') -Encoding utf8

# Preserve the old application/configuration for history, but not 521 identical
# library files or build products. This is a historical snapshot, not a build tree.
$historyPath = Assert-WorkspacePath (Join-Path $workspacePath 'output\legacy-root-2026-11-30')
if (Test-Path -LiteralPath $historyPath) { throw "History directory already exists: $historyPath" }
$null = New-Item -ItemType Directory -Path $historyPath
foreach ($name in $legacyNames) {
    if ($name -eq 'Libraries') { continue }
    Copy-Item -LiteralPath (Join-Path $workspacePath $name) -Destination $historyPath -Recurse -Force
}
$null = New-Item -ItemType Directory -Path (Join-Path $historyPath 'Libraries')
Copy-Item -LiteralPath (Join-Path $workspacePath 'Libraries\pinmapper.pincfg') -Destination (Join-Path $historyPath 'Libraries\pinmapper.pincfg')
foreach ($file in @(Get-TreeFiles (Join-Path $workspacePath 'Libraries'))) {
    $relative = $file.FullName.Substring($workspacePrefix.Length)
    $peer = if ($relative -eq 'Libraries\pinmapper.pincfg') { Join-Path $historyPath $relative } else { Join-Path $workspacePath ('tc275\' + $relative) }
    if ((Get-FileHash -LiteralPath $file.FullName).Hash -ne (Get-FileHash -LiteralPath $peer).Hash) {
        throw "Legacy library differs: $relative"
    }
}
foreach ($file in @(Get-TreeFiles $historyPath)) {
    $relative = $file.FullName.Substring($historyPath.Length + 1)
    if ((Get-FileHash -LiteralPath $file.FullName).Hash -ne (Get-FileHash -LiteralPath (Join-Path $workspacePath $relative)).Hash) {
        throw "Historical copy mismatch: $relative"
    }
}

# Preserve unique staging logs and layout source; temporary rendered pages and
# the CAN schematic PDF have retained originals under docs/output.
foreach ($name in @('stm32-ir-left','stm32-ir-pair','stm32-ultrasonic')) {
    $stage = Join-Path $workspacePath ('tmp\' + $name + '-stage')
    $notes = Assert-WorkspacePath (Join-Path $workspacePath ('output\' + $name + '-2026-11-19\staging-notes'))
    if (Test-Path -LiteralPath $notes) { throw "Notes already exist: $notes" }
    $null = New-Item -ItemType Directory -Path $notes
    foreach ($nameInStage in @('build.log','install.py','prepare.py')) {
        $source = Join-Path $stage $nameInStage
        $dest = Join-Path $notes $nameInStage
        Copy-Item -LiteralPath $source -Destination $dest
        if ((Get-FileHash -LiteralPath $source).Hash -ne (Get-FileHash -LiteralPath $dest).Hash) { throw 'Staging copy mismatch' }
    }
}
$layout = Assert-WorkspacePath (Join-Path $workspacePath 'output\pdf\layout-source')
if (Test-Path -LiteralPath $layout) { throw "Layout destination already exists: $layout" }
$null = New-Item -ItemType Directory -Path $layout
foreach ($name in @('rc-car-layout-print.html','rc-layout-preview.html')) {
    $source = Join-Path $workspacePath ('tmp\pdfs\' + $name)
    $dest = Join-Path $layout $name
    Copy-Item -LiteralPath $source -Destination $dest
    if ((Get-FileHash -LiteralPath $source).Hash -ne (Get-FileHash -LiteralPath $dest).Hash) { throw 'Layout copy mismatch' }
}
if ((Get-FileHash -LiteralPath (Join-Path $workspacePath 'tmp\pdfs\can\tye-ct001.pdf')).Hash -ne
    (Get-FileHash -LiteralPath (Join-Path $workspacePath 'docs\SN65HVD230\SN65HVD230-CAN-Board-Schematic.pdf')).Hash) { throw 'CAN PDF differs' }

$deletedFiles | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $PSScriptRoot 'deleted-files.json') -Encoding utf8
foreach ($target in $targets) {
    $null = Assert-WorkspacePath $target
    Remove-Item -LiteralPath $target -Recurse -Force
    if (Test-Path -LiteralPath $target) { throw "Removal failed: $target" }
}
foreach ($entry in $protected) {
    if ((Get-FileHash -LiteralPath $entry.path).Hash -ne $entry.sha256) { throw "Protected file changed: $($entry.path)" }
}
$summary = [pscustomobject]@{
    removedFileCount = @($deletedFiles).Count
    removedMiB = [Math]::Round((($deletedFiles | Measure-Object -Property bytes -Sum).Sum / 1MB), 2)
    protectedFileCount = @($protected).Count
    protectedFilesUnchanged = $true
    buildOrHardwareRun = $false
}
$summary | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $PSScriptRoot 'summary.json') -Encoding utf8
$summary | Format-List
