# -- Windows portable package: remove what windeployqt adds but the app never loads, then check PE imports --

param(
    [Parameter(Mandatory = $true)] [string] $Dir,
    [Parameter(Mandatory = $true)] [string] $Readobj
)

$ErrorActionPreference = 'Stop'

$unusedDirs = @(
    'qml\QtQuick\Controls\FluentWinUI3',
    'qml\QtQuick\Controls\Windows',
    'qml\QtQuick\Controls\Material',
    'qml\QtQuick\Controls\Imagine',
    'qml\QtQuick\Controls\Universal',
    'qml\QtQuick\Controls\Fusion',
    'qml\QtQuick\NativeStyle',
    'qml\QtQuick\Dialogs\quickimpl\qml'
)
$unusedFiles = @(
    'Qt6QuickControls2Fusion.dll', 'Qt6QuickControls2FusionStyleImpl.dll',
    'Qt6QuickControls2Imagine.dll', 'Qt6QuickControls2ImagineStyleImpl.dll',
    'Qt6QuickControls2Material.dll', 'Qt6QuickControls2MaterialStyleImpl.dll',
    'Qt6QuickControls2Universal.dll', 'Qt6QuickControls2UniversalStyleImpl.dll',
    'Qt6QuickControls2FluentWinUI3StyleImpl.dll', 'Qt6QuickControls2WindowsStyleImpl.dll'
)
$mustStay = @('opengl32sw.dll', 'Qt6LabsFolderListModel.dll', 'Qt6ShaderTools.dll', 'Qt6QuickControls2Basic.dll')

# -- Remove --

$Dir = (Resolve-Path $Dir).Path
$removedFiles = 0
$removedBytes = 0
foreach ($rel in $unusedDirs + $unusedFiles) {
    $path = Join-Path $Dir $rel
    if (-not (Test-Path $path)) { Write-Host "   not present: $rel"; continue }
    $items = @(Get-ChildItem $path -Recurse -File -Force -ErrorAction SilentlyContinue)
    if ((Get-Item $path).PSIsContainer -eq $false) { $items = @(Get-Item $path) }
    $removedFiles += $items.Count
    $removedBytes += ($items | Measure-Object Length -Sum).Sum
    Remove-Item $path -Recurse -Force
}
Write-Host ("==> Removed {0} files, {1:N1} MB" -f $removedFiles, ($removedBytes / 1MB))

foreach ($name in $mustStay) {
    if (-not (Test-Path (Join-Path $Dir $name))) { throw "$name is missing from $Dir" }
}
$pdb = @(Get-ChildItem $Dir -Recurse -File -Filter '*.pdb')
if ($pdb.Count -gt 0) { throw "debug symbols must not ship: $($pdb.FullName -join ', ')" }

# -- Every import of every EXE/DLL resolves in the package or in Windows --

$local = @{}
Get-ChildItem $Dir -File | ForEach-Object { $local[$_.Name.ToLowerInvariant()] = $true }
$system32 = Join-Path $env:SystemRoot 'System32'
$pe = @(Get-ChildItem $Dir -Recurse -File | Where-Object { $_.Extension -in '.exe', '.dll' })
$missing = New-Object System.Collections.Generic.List[string]
$checked = 0
for ($i = 0; $i -lt $pe.Count; $i += 64) {
    $batch = $pe[$i..([Math]::Min($i + 63, $pe.Count - 1))]
    $current = $null
    foreach ($line in (& $Readobj --coff-imports ($batch | ForEach-Object { $_.FullName }))) {
        if ($line -match '^File:\s*(.+)$') { $current = $Matches[1].Trim(); $checked++; continue }
        if ($line -notmatch '^\s*Name:\s*(\S+\.dll)\s*$') { continue }
        $dll = $Matches[1]
        $key = $dll.ToLowerInvariant()
        if ($local.ContainsKey($key) -or $key -match '^(api|ext)-ms-' -or (Test-Path (Join-Path $system32 $dll))) { continue }
        $missing.Add("$($current.Substring($Dir.Length + 1)) -> $dll")
    }
    if ($LASTEXITCODE -ne 0) { throw "llvm-readobj failed on $($batch[0].FullName)" }
}
if ($missing.Count -gt 0) {
    $missing | Sort-Object -Unique | ForEach-Object { Write-Host "   unresolved: $_" }
    throw "$($missing.Count) unresolved imports"
}
$all = @(Get-ChildItem $Dir -Recurse -File)
Write-Host ("==> Imports of {0} EXE/DLL files resolve; package: {1} files, {2:N1} MB" -f $checked, $all.Count, (($all | Measure-Object Length -Sum).Sum / 1MB))
