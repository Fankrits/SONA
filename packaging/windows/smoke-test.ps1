# Installs with the setup program, starts the app, and checks that after a few seconds it is still
# running and shows a window at the top of the screen. SHOT.png gets the screen. Meant for a throwaway machine such as a CI runner.
#   packaging/windows/smoke-test.ps1 -Setup SETUP.exe -Shot SHOT.png
param(
    [Parameter(Mandatory)][string]$Setup,
    [Parameter(Mandatory)][string]$Shot
)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force (Split-Path $Shot) | Out-Null

# The visible top-level windows of a process, which PowerShell cannot list by itself.
Add-Type @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

public static class ProcessWindows {
    [StructLayout(LayoutKind.Sequential)]
    public struct Rect { public int Left, Top, Right, Bottom; }

    delegate bool Callback(IntPtr window, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumWindows(Callback callback, IntPtr data);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out int process);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr window, out Rect rect);

    public static List<Rect> Of(int process) {
        var found = new List<Rect>();
        EnumWindows((window, data) => {
            int owner;
            Rect rect;
            GetWindowThreadProcessId(window, out owner);
            if (owner == process && IsWindowVisible(window) && GetWindowRect(window, out rect)) {
                found.Add(rect);
            }
            return true;
        }, IntPtr.Zero);
        return found;
    }
}
'@

$install = Start-Process $Setup -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait -PassThru
if ($install.ExitCode -ne 0) { throw "setup failed ($($install.ExitCode))" }

$exe = "$env:LOCALAPPDATA\Programs\SONA\SONA.exe"
$out = New-TemporaryFile
$err = New-TemporaryFile
$app = Start-Process $exe -PassThru -RedirectStandardOutput $out -RedirectStandardError $err
Start-Sleep -Seconds 10
if ($app.HasExited) {
    Get-Content $out, $err
    throw "SONA exited with $($app.ExitCode)"
}
$windows = [ProcessWindows]::Of($app.Id)
$windows | ForEach-Object { Write-Host "window: left $($_.Left) top $($_.Top) right $($_.Right) bottom $($_.Bottom)" }
if (-not ($windows | Where-Object { $_.Top -eq 0 })) {
    throw 'SONA has no window at the top of the screen'
}

# What the app costs while idle: the private working set, Task Manager's "Memory", of it and of the
# processes it started.
try {
    $processes = Get-CimInstance Win32_PerfFormattedData_PerfProc_Process
    $family = @($app.Id)
    do {
        $started = @($processes | Where-Object {
            $family -contains $_.CreatingProcessID -and $family -notcontains $_.IDProcess })
        $family += @($started | ForEach-Object { $_.IDProcess })
    } while ($started)
    $processes | Where-Object { $family -contains $_.IDProcess } |
        ForEach-Object { Write-Host ('memory: {0:N1} MB {1}' -f ($_.WorkingSetPrivate / 1MB), $_.Name) }
} catch {
    Write-Warning "could not read the app's memory: $_"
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
Write-Host "SONA is running"
