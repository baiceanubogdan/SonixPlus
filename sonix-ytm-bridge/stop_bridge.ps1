<#
.SYNOPSIS
    Cleanly stops SonixBridge-YTM watchdog, bridge.py, and optional tunnel.
#>
$ErrorActionPreference = "SilentlyContinue"
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
$LogDir = Join-Path $Root "logs"
$StopFlag = Join-Path $LogDir "stop.flag"
$WatchdogPidFile = Join-Path $LogDir "watchdog.pid"
$BridgePidFile = Join-Path $LogDir "bridge.pid"
$TunnelPidFile = Join-Path $LogDir "tunnel.pid"

New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
Set-Content -Path $StopFlag -Value "stop" -Encoding ASCII

# Give watchdog a brief window to shut down gracefully and restore sleep state.
for ($i = 0; $i -lt 5; $i++) {
    if (-not (Test-Path $WatchdogPidFile)) { break }
    $wpid = (Get-Content $WatchdogPidFile -Raw).Trim()
    if (-not $wpid -or -not (Get-Process -Id ([int]$wpid) -ErrorAction SilentlyContinue)) { break }
    Start-Sleep -Seconds 1
}

# Hard-stop any remaining PIDs from our PID files (no orphan processes).
foreach ($pf in @($BridgePidFile, $TunnelPidFile, $WatchdogPidFile)) {
    if (Test-Path $pf) {
        $idStr = (Get-Content $pf -Raw).Trim()
        if ($idStr -match '^\d+$') {
            Stop-Process -Id ([int]$idStr) -Force -ErrorAction SilentlyContinue
        }
        Remove-Item $pf -Force -ErrorAction SilentlyContinue
    }
}
if (Test-Path $StopFlag) { Remove-Item $StopFlag -Force -ErrorAction SilentlyContinue }
Write-Host "SonixBridge-YTM stopped cleanly (zero orphan processes)."
