<#
.SYNOPSIS
    Starts SonixBridge-YTM unattended with watchdog, keep-awake, rotating logs,
    mandatory Bearer token, and optional Cloudflare HTTPS tunnel.

.EXAMPLE
    .\start_bridge_unattended.ps1
    .\start_bridge_unattended.ps1 -Port 8765 -BindHost 0.0.0.0
    .\start_bridge_unattended.ps1 -Tunnel cloudflared
    .\start_bridge_unattended.ps1 -Mock -MaxLogBytes 1024  # testing only
#>
param(
    [int]$Port = 8765,
    [string]$BindHost = "0.0.0.0",
    [string]$Tunnel = "none", # "none" (recommended with Tailscale/LAN) or "cloudflared"
    [int]$HealthIntervalSec = 15,
    [int]$MaxHealthFails = 3,
    [long]$MaxLogBytes = 5242880, # 5 MB
    [switch]$Mock
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $Root

$LogDir = Join-Path $Root "logs"
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
$LogFile = Join-Path $LogDir "bridge.log"
$StopFlag = Join-Path $LogDir "stop.flag"
$WatchdogPidFile = Join-Path $LogDir "watchdog.pid"
$BridgePidFile = Join-Path $LogDir "bridge.pid"
$TunnelPidFile = Join-Path $LogDir "tunnel.pid"
$TokenFile = Join-Path $Root ".bridge_token"

if (Test-Path $StopFlag) { Remove-Item $StopFlag -Force }

# Bind to loopback automatically when exposing through a tunnel.
if ($Tunnel -eq "cloudflared" -and $BindHost -eq "0.0.0.0") {
    $BindHost = "127.0.0.1"
}

# Load or generate a 256-bit random Bearer token (never hardcoded in repo).
if (-not (Test-Path $TokenFile) -or [string]::IsNullOrWhiteSpace((Get-Content $TokenFile -Raw))) {
    $bytes = New-Object byte[] 32
    $rng = [System.Security.Cryptography.RandomNumberGenerator]::Create()
    $rng.GetBytes($bytes)
    $rng.Dispose()
    $tok = ([BitConverter]::ToString($bytes) -replace "-", "").ToLowerInvariant()
    Set-Content -Path $TokenFile -Value $tok -NoNewline -Encoding ASCII
}
$Token = (Get-Content $TokenFile -Raw).Trim()

$PythonExe = Join-Path $Root ".venv\Scripts\python.exe"
if (-not (Test-Path $PythonExe)) {
    $PythonExe = "py"
}

function Write-RotatedLog {
    param([string]$Message)
    $line = "[{0}] {1}" -f (Get-Date -Format "yyyy-MM-dd HH:mm:ss"), $Message
    try {
        if ((Test-Path $LogFile) -and ((Get-Item $LogFile).Length -ge $MaxLogBytes)) {
            $bak = "$LogFile.1"
            if (Test-Path $bak) { Remove-Item $bak -Force -ErrorAction SilentlyContinue }
            Move-Item -Path $LogFile -Destination $bak -Force -ErrorAction SilentlyContinue
        }
        Add-Content -Path $LogFile -Value $line -Encoding UTF8
    } catch {}
    Write-Host $line
}

# Prevent Windows Sleep while this watchdog runs (screen can still turn off!).
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class SonixKeepAwake {
    [DllImport("kernel32.dll", CharSet = CharSet.Auto, SetLastError = true)]
    public static extern uint SetThreadExecutionState(uint esFlags);
    public const uint ES_CONTINUOUS = 0x80000000;
    public const uint ES_SYSTEM_REQUIRED = 0x00000001;
}
"@ -ErrorAction SilentlyContinue

Set-Content -Path $WatchdogPidFile -Value $PID -NoNewline -Encoding ASCII

$Backoff = @(2, 5, 15, 60)
$Attempt = 0
$BridgeProc = $null
$TunnelProc = $null

function Start-BridgeProcess {
    $argsList = @(
        (Join-Path $Root "bridge.py"),
        "--host", $BindHost,
        "--port", "$Port",
        "--token", $Token,
        "--require-token"
    )
    if ($Mock) { $argsList += "--mock" }
    $psi = @{
        FilePath = $PythonExe
        ArgumentList = $argsList
        WorkingDirectory = $Root
        NoNewWindow = $true
        PassThru = $true
        RedirectStandardOutput = (Join-Path $LogDir "bridge_stdout.log")
        RedirectStandardError = (Join-Path $LogDir "bridge_stderr.log")
    }
    $p = Start-Process @psi
    Set-Content -Path $BridgePidFile -Value $p.Id -NoNewline -Encoding ASCII
    Write-RotatedLog "Started bridge.py (PID=$($p.Id), bind=$BindHost`:$Port, mock=$Mock, token=configured)"
    return $p
}

function Rotate-ChildLogs {
    foreach ($f in @((Join-Path $LogDir "bridge_stdout.log"), (Join-Path $LogDir "bridge_stderr.log"))) {
        if ((Test-Path $f) -and ((Get-Item $f).Length -ge $MaxLogBytes)) {
            $bak = "$f.1"
            if (Test-Path $bak) { Remove-Item $bak -Force -ErrorAction SilentlyContinue }
            Copy-Item -Path $f -Destination $bak -Force -ErrorAction SilentlyContinue
            Clear-Content -Path $f -ErrorAction SilentlyContinue
        }
    }
}

try {
    [void][SonixKeepAwake]::SetThreadExecutionState(
        [SonixKeepAwake]::ES_CONTINUOUS -bor [SonixKeepAwake]::ES_SYSTEM_REQUIRED
    )
    Write-RotatedLog "Watchdog started (PID=$PID). Keep-awake ACTIVE (screen may turn off). Token file: $TokenFile"

    if ($Tunnel -eq "cloudflared") {
        $cf = Get-Command cloudflared -ErrorAction SilentlyContinue
        if (-not $cf) {
            Write-RotatedLog "ERROR: cloudflared not found on PATH. Install it or run with -Tunnel none (Tailscale)."
        } else {
            $cfLog = Join-Path $LogDir "cloudflared.log"
            $TunnelProc = Start-Process -FilePath $cf.Source `
                -ArgumentList @("tunnel", "--no-autoupdate", "--url", "http://127.0.0.1:$Port") `
                -PassThru -NoNewWindow -RedirectStandardError $cfLog
            Set-Content -Path $TunnelPidFile -Value $TunnelProc.Id -NoNewline -Encoding ASCII
            Write-RotatedLog "Started cloudflared tunnel (PID=$($TunnelProc.Id)). Check $cfLog for https://*.trycloudflare.com URL."
        }
    }

    $BridgeProc = Start-BridgeProcess
    $HealthFails = 0
    $LastCheck = [DateTime]::UtcNow

    while (-not (Test-Path $StopFlag)) {
        Start-Sleep -Seconds 1
        Rotate-ChildLogs

        if ($BridgeProc -eq $null -or $BridgeProc.HasExited) {
            $code = if ($BridgeProc) { $BridgeProc.ExitCode } else { -1 }
            $waitSec = $Backoff[[Math]::Min($Attempt, $Backoff.Length - 1)]
            $Attempt++
            Write-RotatedLog "WARN: bridge.py exited (code=$code). Restarting in ${waitSec}s (attempt #$Attempt)..."
            for ($s = 0; $s -lt $waitSec; $s++) {
                if (Test-Path $StopFlag) { break }
                Start-Sleep -Seconds 1
            }
            if (Test-Path $StopFlag) { break }
            $BridgeProc = Start-BridgeProcess
            $HealthFails = 0
            $LastCheck = [DateTime]::UtcNow
            continue
        }

        if ((([DateTime]::UtcNow) - $LastCheck).TotalSeconds -ge $HealthIntervalSec) {
            $LastCheck = [DateTime]::UtcNow
            try {
                $resp = Invoke-RestMethod -Uri "http://127.0.0.1:$Port/health" -TimeoutSec 4
                if ($resp.ok -eq $true) {
                    $HealthFails = 0
                    $Attempt = 0
                } else {
                    $HealthFails++
                }
            } catch {
                $HealthFails++
                Write-RotatedLog "WARN: /health check failed ($HealthFails/$MaxHealthFails): $($_.Exception.Message)"
            }

            if ($HealthFails -ge $MaxHealthFails) {
                Write-RotatedLog "ERROR: /health failed $MaxHealthFails times. Restarting hung bridge.py (PID=$($BridgeProc.Id))..."
                Stop-Process -Id $BridgeProc.Id -Force -ErrorAction SilentlyContinue
                $BridgeProc.WaitForExit(3000) | Out-Null
                $HealthFails = 0
            }
        }
    }
} finally {
    Write-RotatedLog "Stopping watchdog and child processes..."
    if ($BridgeProc -and -not $BridgeProc.HasExited) {
        Stop-Process -Id $BridgeProc.Id -Force -ErrorAction SilentlyContinue
    }
    if ($TunnelProc -and -not $TunnelProc.HasExited) {
        Stop-Process -Id $TunnelProc.Id -Force -ErrorAction SilentlyContinue
    }
    foreach ($pf in @($WatchdogPidFile, $BridgePidFile, $TunnelPidFile, $StopFlag)) {
        if (Test-Path $pf) { Remove-Item $pf -Force -ErrorAction SilentlyContinue }
    }
    # Restore default Windows power/sleep behavior immediately.
    [void][SonixKeepAwake]::SetThreadExecutionState([SonixKeepAwake]::ES_CONTINUOUS)
    Write-RotatedLog "Stopped cleanly. Windows sleep policy restored."
}
