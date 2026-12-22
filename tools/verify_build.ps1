<#
.SYNOPSIS
    使用 Keil UV4 命令行编译工程，并校验“0 Error / 0 Warning”与产物是否生成。

.DESCRIPTION
    该脚本用于复现交付验证，不修改源码。默认按工程目录相对路径定位 USER\pro.uvprojx，
    并输出 OBJ\pro.axf 与 OBJ\pro.hex 的存在性。适合在交付前或答疑时直接运行。

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\tools\verify_build.ps1
#>
[CmdletBinding()]
param(
    [string]$Uv4Path = 'D:\Program Files\app_keil\UV4\UV4.exe',
    [string]$ProjectPath = (Join-Path $PSScriptRoot '..\USER\pro.uvprojx'),
    [string]$LogPath = (Join-Path $PSScriptRoot '..\build_log.txt')
)

$ErrorActionPreference = 'Stop'

if (-not (Test-Path -LiteralPath $Uv4Path))
{
    throw "Keil UV4 not found: $Uv4Path"
}

if (-not (Test-Path -LiteralPath $ProjectPath))
{
    throw "Keil project not found: $ProjectPath"
}

$project = (Resolve-Path -LiteralPath $ProjectPath).Path
$logDir = Split-Path -Parent $LogPath

if (-not (Test-Path -LiteralPath $logDir))
{
    New-Item -ItemType Directory -Path $logDir -Force | Out-Null
}

Write-Host "Building: $project"

$proc = Start-Process -FilePath $Uv4Path `
    -ArgumentList @('-b', $project, '-o', $LogPath) `
    -PassThru -Wait -WindowStyle Hidden

$exitCode = $proc.ExitCode

if (-not (Test-Path -LiteralPath $LogPath))
{
    throw "Build log was not generated: $LogPath"
}

$content = Get-Content -LiteralPath $LogPath -Raw
$summary = [regex]::Match($content, '\d+ Error\(s\), \d+ Warning\(s\)')

Write-Host ("UV4 exit code: {0}" -f $exitCode)
if ($summary.Success)
{
    Write-Host ("Keil summary: {0}" -f $summary.Value)
}

$objDir = Join-Path (Split-Path -Parent $project) '..\OBJ'
$axf = Join-Path $objDir 'pro.axf'
$hex = Join-Path $objDir 'pro.hex'

$axfExists = Test-Path -LiteralPath $axf
$hexExists = Test-Path -LiteralPath $hex

Write-Host ("AXF exists: {0}" -f $axfExists)
Write-Host ("HEX exists: {0}" -f $hexExists)

if ($exitCode -eq 0 -and
    $content -match '0 Error\(s\), 0 Warning\(s\)' -and
    $axfExists -and $hexExists)
{
    Write-Host 'BUILD VERIFY: PASS' -ForegroundColor Green
    exit 0
}

Write-Host 'BUILD VERIFY: FAIL' -ForegroundColor Red
exit 1
