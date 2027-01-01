# Installs SONA with its setup program and tries every feature on it (packaging/features), with a
# Python of its own. Run setup.ps1 first, for clang. Meant for a throwaway machine such as a CI
# runner: it installs SONA and, while it runs, changes what opens web addresses.
#   packaging\windows\feature-test.ps1 -Setup SETUP.exe -Shots FOLDER
param(
    [Parameter(Mandatory)][string]$Setup,
    [Parameter(Mandatory)][string]$Shots
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

$pythonVersion = '3.15.3'
$pythonSha256 = 'eab0df8436d8edef599d8fabdc24364698441c26e066aa8428d29dba0c6de7b4'

$root = Split-Path (Split-Path $PSScriptRoot)
$work = Join-Path ([System.IO.Path]::GetTempPath()) 'sona-feature-test'
New-Item -ItemType Directory -Force $work, $Shots | Out-Null

# Python for Windows from NuGet, its zip checked as setup.ps1 checks its downloads.
$package = Join-Path $work 'python.zip'
$url = "https://api.nuget.org/v3-flatcontainer/python/$pythonVersion/python.$pythonVersion.nupkg"
Invoke-WebRequest -Uri $url -OutFile $package -UseBasicParsing
$actual = (Get-FileHash $package -Algorithm SHA256).Hash
if ($actual -ne $pythonSha256) { throw "$url has SHA-256 $actual, not $pythonSha256" }
Expand-Archive $package (Join-Path $work 'python') -Force
$python = Join-Path $work 'python\tools\python.exe'

# The programs SONA runs by name must be .exe files, so their stand-in is one.
. (Join-Path $PSScriptRoot 'dev-shell.ps1')
$env:SONA_TEST_LAUNCHER = Join-Path $work 'launcher.exe'
& clang -O2 -Wall -o $env:SONA_TEST_LAUNCHER (Join-Path $root 'packaging\features\standins\windows\launcher.c') '-Wl,/SUBSYSTEM:WINDOWS'
if ($LASTEXITCODE -ne 0) { throw "clang failed ($LASTEXITCODE)" }

$install = Start-Process $Setup -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait -PassThru
if ($install.ExitCode -ne 0) { throw "setup failed ($($install.ExitCode))" }

$arguments = (Join-Path $root 'packaging\features\run.py'), "$env:LOCALAPPDATA\Programs\SONA\SONA.exe",
    '--shots', (Resolve-Path $Shots)
$test = Start-Process $python -ArgumentList ($arguments | ForEach-Object { "`"$_`"" }) -NoNewWindow -PassThru
$null = $test.Handle # without it, PowerShell loses the exit code
if (-not $test.WaitForExit(45 * 60 * 1000)) {
    $test.Kill()
    throw 'the feature test ran for more than 45 minutes'
}
exit $test.ExitCode
