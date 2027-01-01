# The Visual Studio developer environment (the MSVC libraries, the Windows SDK and dumpbin), then
# the tools setup.ps1 installed. Dot-source it:  . (Join-Path $PSScriptRoot 'dev-shell.ps1')
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'no Visual Studio with the C++ tools' }
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
# After the developer shell, so that setup.ps1's clang and lld-link come first on PATH.
. (Join-Path $HOME 'tools\env.ps1')
