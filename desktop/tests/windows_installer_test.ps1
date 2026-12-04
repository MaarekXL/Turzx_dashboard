[CmdletBinding()]
param([Parameter(Mandatory)][string]$Installer)

$ErrorActionPreference = 'Stop'
$installerPath = (Resolve-Path -LiteralPath $Installer).Path
$work = Join-Path ([System.IO.Path]::GetTempPath()) ('turzx-setup-test-' + [guid]::NewGuid().ToString('N'))

foreach ($language in 'fr', 'en') {
    $target = Join-Path $work $language
    $setupLog = Join-Path $work "setup-$language.log"
    New-Item -ItemType Directory -Force -Path $target | Out-Null
    $arguments = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/NOICONS',
        "/LANG=$language", ('/DIR="{0}"' -f $target), ('/LOG="{0}"' -f $setupLog))
    try {
        $process = Start-Process -FilePath $installerPath -ArgumentList $arguments -WindowStyle Hidden -Wait -PassThru
        if ($process.ExitCode) { throw "Setup ($language) exited with $($process.ExitCode). See $setupLog." }
        $app = Join-Path $target 'bin/turzx-dashboard.exe'
        $check = @('--self-test', '--expect-language', $language)
        $program = Start-Process -FilePath $app -ArgumentList $check -WindowStyle Hidden -Wait -PassThru
        if ($program.ExitCode) { throw "Installed application ($language) exited with $($program.ExitCode)." }
    } finally {
        $uninstaller = Join-Path $target 'unins000.exe'
        if (Test-Path -LiteralPath $uninstaller) {
            $removed = Start-Process -FilePath $uninstaller -ArgumentList @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART') -WindowStyle Hidden -Wait -PassThru
            if ($removed.ExitCode) { throw "Uninstall ($language) exited with $($removed.ExitCode)." }
        }
    }
    if (Test-Path -LiteralPath (Join-Path $target 'bin/turzx-dashboard.exe')) { throw "Uninstall ($language) left the application behind." }
    if (Test-Path -LiteralPath (Join-Path $target 'bin/setup-language.ini')) { throw "Uninstall ($language) left the setup locale behind." }
    Write-Output "Installer, $language application startup, and uninstall passed."
}
