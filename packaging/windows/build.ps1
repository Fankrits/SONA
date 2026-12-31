# Checks, tests and builds the app on Windows, then packages it into dist\packages. Run setup.ps1
# first.
#   packaging\windows\build.ps1     (from the repository root)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'dev-shell.ps1')

# Runs a program and stops the script if it fails, which PowerShell does not do by itself.
function Invoke-Checked {
    $program = $args[0]
    $arguments = @($args | Select-Object -Skip 1)
    & $program @arguments
    if ($LASTEXITCODE -ne 0) { throw "$args failed ($LASTEXITCODE)" }
}

Invoke-Checked blood pkg fetch
Invoke-Checked blood check
Invoke-Checked blood test
Invoke-Checked blood build island.main -o dist/bin/sona.exe

$headers = Invoke-Checked dumpbin /nologo /headers dist\bin\sona.exe
if (-not ($headers -match 'subsystem \(Windows GUI\)')) { throw 'not a windowless (GUI) program' }

$bash = "$env:ProgramFiles\Git\bin\bash.exe"
Invoke-Checked $bash packaging/ci/notices.sh dist/notices
$version = Invoke-Checked $bash packaging/ci/version.sh
.\packaging\windows\package.ps1 -Exe dist\bin\sona.exe -Version $version -Notices dist\notices -OutDir dist\packages
