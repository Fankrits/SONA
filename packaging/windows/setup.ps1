# Installs what CircleCI's Windows image lacks beyond Visual Studio and Git: the Blood toolchain,
# LLVM (clang and lld-link) and Inno Setup. Writes $HOME\tools\env.ps1, which build.ps1 loads.
#   packaging\windows\setup.ps1     (from the repository root)
$ErrorActionPreference = 'Stop'
# Invoke-WebRequest is many times faster without its progress bar.
$ProgressPreference = 'SilentlyContinue'

$llvmVersion = '23.1.7' # the newest release with a Windows installer
$llvmSha256 = 'cd0b22824b56c238f1049d87d62e849469b1cc8e8101b594e1d96d66d12ddbac'
$innoVersion = '7.1.1'
$innoSha256 = '8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0'

$tools = Join-Path $HOME 'tools'
New-Item -ItemType Directory -Force $tools | Out-Null

function Get-Download([string]$Url, [string]$Sha256, [string]$Name) {
    $path = Join-Path $tools $Name
    Invoke-WebRequest -Uri $Url -OutFile $path -UseBasicParsing
    $actual = (Get-FileHash $path -Algorithm SHA256).Hash
    if ($actual -ne $Sha256) { throw "$Url has SHA-256 $actual, not $Sha256" }
    $path
}

function Invoke-Installer([string]$Program, [string[]]$Arguments) {
    $process = Start-Process $Program -ArgumentList $Arguments -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "$Program failed ($($process.ExitCode))" }
}

$msi = Get-Download "https://github.com/llvm/llvm-project/releases/download/llvmorg-$llvmVersion/LLVM-$llvmVersion-win64.msi" $llvmSha256 'llvm.msi'
Invoke-Installer 'msiexec.exe' '/i', "`"$msi`"", '/qn', '/norestart'
$llvm = "$env:ProgramFiles\LLVM\bin"

$inno = Join-Path $tools 'inno'
$tag = "is-$($innoVersion -replace '\.', '_')"
$installer = Get-Download "https://github.com/jrsoftware/issrc/releases/download/$tag/innosetup-$innoVersion-x64.exe" $innoSha256 'innosetup.exe'
Invoke-Installer $installer '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/ALLUSERS', "/DIR=`"$inno`""

# get-blood.sh checks the archive against the release's checksums. Git for Windows runs it.
$blood = Join-Path $tools 'blood'
& "$env:ProgramFiles\Git\bin\bash.exe" packaging/ci/get-blood.sh $blood
if ($LASTEXITCODE -ne 0) { throw "get-blood.sh failed ($LASTEXITCODE)" }

@"
`$env:PATH = '$blood\bin;$llvm;$inno;' + `$env:PATH
`$env:BLOOD_HOME = '$blood'
`$env:BLOOD_CC = '$llvm\clang.exe'
"@ | Set-Content (Join-Path $tools 'env.ps1')
