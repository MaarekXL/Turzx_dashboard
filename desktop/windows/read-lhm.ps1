param(
    [Parameter(Mandatory = $true)][string]$Library,
    [Parameter(Mandatory = $true)][int]$ParentId
)

$ErrorActionPreference = 'Stop'
$parent = [System.Diagnostics.Process]::GetProcessById($ParentId)
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = [Security.Principal.WindowsPrincipal]::new($identity)
if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { exit 0 }

$folder = Split-Path -LiteralPath $Library
$hid = Join-Path $folder 'HidSharp.dll'
if (Test-Path -LiteralPath $hid) { [void][Reflection.Assembly]::LoadFrom($hid) }
[void][Reflection.Assembly]::LoadFrom($Library)
$machine = [LibreHardwareMonitor.Hardware.Computer]::new()
$machine.IsCpuEnabled = $true
$machine.IsMotherboardEnabled = $true
$machine.IsControllerEnabled = $true

function Get-HardwareSensors($Hardware) {
    $Hardware.Update()
    $Hardware.Sensors
    foreach ($child in $Hardware.SubHardware) { Get-HardwareSensors $child }
}

try {
    $machine.Open()
    do {
        $cpu = @($machine.Hardware | Where-Object { $_.HardwareType -eq 'Cpu' } |
            ForEach-Object { Get-HardwareSensors $_ })
        $board = @($machine.Hardware | Where-Object { $_.HardwareType -ne 'Cpu' } |
            ForEach-Object { Get-HardwareSensors $_ })
        $result = @{}
        foreach ($kind in @{
            cpu_temp  = @('Temperature', 'CPU Package|Tctl|Tdie|Core Max')
            cpu_power = @('Power', 'CPU Package|Package Power|PPT')
            cpu_clock = @('Clock', '^CPU Core #\d|^Core #\d')
            cpu_fan   = @('Fan', 'CPU')
        }.GetEnumerator()) {
            $type, $pattern = $kind.Value
            $source = if ($type -eq 'Fan') { $board } else { $cpu }
            $values = @($source | Where-Object {
                $_.SensorType -eq $type -and $_.Name -match $pattern -and $null -ne $_.Value
            } | ForEach-Object { [double]$_.Value })
            if ($values.Count -gt 0) {
                $result[$kind.Key] = if ($type -eq 'Clock') {
                    ($values | Measure-Object -Average).Average / 1000
                } else { $values[0] }
            }
        }
        [Console]::WriteLine(($result | ConvertTo-Json -Compress))
    } while (!$parent.WaitForExit(1000))
} finally {
    $machine.Close()
}
