# Installs with the setup program, starts the app, and checks it is still running after a few
# seconds. SHOT.png gets the screen. Meant for a throwaway machine such as a CI runner.
#   packaging/windows/smoke-test.ps1 -Setup SETUP.exe -Shot SHOT.png
param(
    [Parameter(Mandatory)][string]$Setup,
    [Parameter(Mandatory)][string]$Shot
)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force (Split-Path $Shot) | Out-Null

$install = Start-Process $Setup -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait -PassThru
if ($install.ExitCode -ne 0) { throw "setup failed ($($install.ExitCode))" }

$exe = "$env:LOCALAPPDATA\Programs\Blood Island\BloodIsland.exe"
$out = New-TemporaryFile
$err = New-TemporaryFile
$app = Start-Process $exe -PassThru -RedirectStandardOutput $out -RedirectStandardError $err
Start-Sleep -Seconds 10
if ($app.HasExited) {
    Get-Content $out, $err
    throw "Blood Island exited with $($app.ExitCode)"
}

# A build machine may have no desktop to capture, which is not the app's fault.
try {
    Add-Type -AssemblyName System.Windows.Forms, System.Drawing
    $bounds = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $bitmap = [System.Drawing.Bitmap]::new($bounds.Width, $bounds.Height)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.CopyFromScreen($bounds.Location, [System.Drawing.Point]::Empty, $bounds.Size)
    $bitmap.Save($Shot)
} catch {
    Write-Warning "could not capture the screen: $_"
}
Stop-Process -Id $app.Id
Write-Host "Blood Island is running"
