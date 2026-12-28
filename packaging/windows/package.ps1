# Packages the built Windows program as a per-user installer and a portable zip.
#   packaging/windows/package.ps1 -Exe PATH -Version X.Y.Z -Notices DIR -OutDir DIR
# NOTICES is the directory packaging/ci/notices.sh wrote. Run in a Visual Studio developer
# shell (for dumpbin), with Inno Setup 6 installed.
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Version,
    [Parameter(Mandatory)][string]$Notices,
    [Parameter(Mandatory)][string]$OutDir
)
$ErrorActionPreference = 'Stop'

New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$stage = Join-Path ([IO.Path]::GetTempPath()) "blood-island-$([Guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Force (Join-Path $stage 'licenses') | Out-Null
Copy-Item $Exe (Join-Path $stage 'BloodIsland.exe')
Copy-Item (Join-Path $Notices '*') (Join-Path $stage 'licenses')

# Any Visual C++ runtime DLL the program needs ships beside it, so a fresh Windows can run it.
$runtime = dumpbin /nologo /dependents $Exe |
    ForEach-Object { $_.Trim() } |
    Where-Object { $_ -match '^(vcruntime|msvcp)\w*\.dll$' }
if ($LASTEXITCODE -ne 0) { throw "dumpbin failed ($LASTEXITCODE)" }
foreach ($dll in $runtime) {
    $source = Get-Item "$env:VCToolsRedistDir\x64\Microsoft.VC*.CRT\$dll" | Select-Object -First 1
    if (-not $source) { throw "no redistributable copy of $dll" }
    Copy-Item $source $stage
    Write-Host "bundled $dll"
}

$zip = Join-Path $OutDir "blood-island-$Version-windows-x64-portable.zip"
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip -Force

$iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
& $iscc /Qp "/DAppVersion=$Version" "/DStageDir=$stage" "/O$OutDir" (Join-Path $PSScriptRoot 'installer.iss')
if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed ($LASTEXITCODE)" }
Remove-Item -Recurse -Force $stage
