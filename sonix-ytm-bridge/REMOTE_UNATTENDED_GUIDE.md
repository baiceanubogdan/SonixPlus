# Remote & Unattended Setup Guide (Leave Home Safely)

## Why Tailscale is Recommended (Zero Public Exposure)
- **SONIX already includes `tailscale.c`** (`src/system/net/tailscale.c`), and `http.c` automatically routes `100.64.0.0/10`, `*.ts.net`, and single-label MagicDNS names through Tailscale's userspace proxy!
- Zero port forwarding, zero exposed IP, encrypted end-to-end, free personal tier.
- On HiBy R1, just turn on **Wireless → Tailscale**, sign in once, and point **Streaming → yt music → Bridge Setup** to `http://<pc-tailscale-name>:8765` (with your `.bridge_token`).

## Alternative: Cloudflare Quick Tunnel (`https://`)
If you prefer not to run Tailscale on HiBy R1:
1. Install `cloudflared` (free): `winget install Cloudflare.cloudflared`
2. Run: `.\start_bridge_unattended.ps1 -Tunnel cloudflared`
3. Copy the `https://*.trycloudflare.com` URL from `logs\cloudflared.log` into **Bridge Setup → Bridge URL** on HiBy R1.
4. `SONIX`'s `tls.c` supports **TLS 1.2+, full SNI, and hostname verification**.
5. Bridge binds to `127.0.0.1` only and enforces **256-bit Bearer token + per-IP rate limiting** (`429`).

## Optional Windows Firewall Rule (Reversible, Private/Tailscale Only)
Run in an elevated PowerShell **only if LAN/Tailscale is blocked**:
```powershell
New-NetFirewallRule -DisplayName "SonixBridge-YTM (8765)" -Direction Inbound -Protocol TCP -LocalPort 8765 -Profile Private -Action Allow
```
To remove later:
```powershell
Remove-NetFirewallRule -DisplayName "SonixBridge-YTM (8765)"
```

## Optional Auto-Start at Logon (Reversible Task Scheduler)
```powershell
$action = New-ScheduledTaskAction -Execute "powershell.exe" -Argument "-NoProfile -ExecutionPolicy Bypass -WindowStyle Minimized -File `"C:\SONIX\sonix-ytm-bridge\start_bridge_unattended.ps1`""
$trigger = New-ScheduledTaskTrigger -AtLogOn
Register-ScheduledTask -TaskName "SonixBridge-YTM" -Action $action -Trigger $trigger -Description "Unattended YouTube Music bridge for SONIX"
```
To disable/remove later:
```powershell
Unregister-ScheduledTask -TaskName "SonixBridge-YTM" -Confirm:$false
```
