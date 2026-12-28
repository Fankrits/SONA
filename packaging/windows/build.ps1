# Checks, tests and builds the app on Windows, then packages it into dist\packages. Run setup.ps1
# first.
#   packaging\windows\build.ps1     (from the repository root)
$ErrorActionPreference = 'Stop'

# The Visual Studio developer environment: the MSVC libraries, the Windows SDK and dumpbin.
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'no Visual Studio with the C++ tools' }
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
# After the developer shell, so that setup.ps1's clang and lld-link come first on PATH.
. (Join-Path $HOME 'tools\env.ps1')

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
Invoke-Checked blood build island.main -o dist/bin/blood-island.exe

$headers = Invoke-Checked dumpbin /nologo /headers dist\bin\blood-island.exe
if (-not ($headers -match 'subsystem \(Windows GUI\)')) { throw 'not a windowless (GUI) program' }

$bash = "$env:ProgramFiles\Git\bin\bash.exe"
Invoke-Checked $bash packaging/ci/notices.sh dist/notices
$version = Invoke-Checked $bash packaging/ci/version.sh
.\packaging\windows\package.ps1 -Exe dist\bin\blood-island.exe -Version $version -Notices dist\notices -OutDir dist\packages
