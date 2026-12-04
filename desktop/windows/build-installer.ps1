[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Iscc,
    [Parameter(Mandatory)][string]$Stage,
    [Parameter(Mandatory)][string]$Output
)

$ErrorActionPreference = 'Stop'
$compiler = (Resolve-Path -LiteralPath $Iscc).Path
$stagePath = (Resolve-Path -LiteralPath $Stage).Path
foreach ($required in 'turzx-dashboard.exe', 'Qt6Core.dll', 'msvcp140.dll', 'vcruntime140.dll') {
    if (!(Test-Path -LiteralPath (Join-Path $stagePath "bin/$required") -PathType Leaf)) {
        throw "The staged Windows application is missing bin/$required."
    }
}
$outputPath = (New-Item -ItemType Directory -Force -Path $Output).FullName
$project = Join-Path $PSScriptRoot '../../CMakeLists.txt'
$version = [regex]::Match((Get-Content -LiteralPath $project -Raw),
    '(?m)^project\(TurzxDashboard VERSION (\d+\.\d+\.\d+) ').Groups[1].Value
if (!$version) { throw 'Could not read the TURZX version from CMakeLists.txt.' }

$definition = Join-Path $PSScriptRoot 'TurzxDashboard.iss'
& $compiler "/DStageDir=$stagePath" "/DOutputFolder=$outputPath" "/DAppVersion=$version" $definition
if ($LASTEXITCODE) { exit $LASTEXITCODE }

$installer = Join-Path $outputPath 'TURZX-Dashboard-Setup-x64.exe'
if (!(Test-Path -LiteralPath $installer -PathType Leaf)) { throw 'Inno Setup produced no installer.' }
Get-Item -LiteralPath $installer
