# SonixBridge-YTM (v1.1.2)

Ultra-lightweight, **100% free** YouTube Music companion bridge for **SONIX Player** (`HiBy R1` & `HiBy R3 Pro II`).

Full setup, hosting, authentication (`browser.json` / `oauth.json`), architecture, and bug post-mortem live in the **[SonixPlus Wiki → YouTube Music](https://github.com/baiceanubogdan/SonixPlus/blob/main/wiki/YouTube-Music.md)**.

## Why a bridge?
HiBy R1 has **64 MB total RAM** and runs `MIPS32r2 / glibc 2.22`. Running Python, `yt-dlp`, JS signature extraction, and `ffmpeg` directly on the player would trigger the OOM killer. This pure-stdlib Python bridge (`< 30 MB` RAM idle) offloads extraction and lossless remuxing so updates take 1 second with **zero firmware reflashes**.

## Quick Start

### Android Phone (Termux + Hotspot)
```bash
bash setup_termux.sh
bash install_shortcuts.sh
source ~/.bashrc
ffmpeg -version | head -n 3   # if broken: pkg update && pkg upgrade -y && dpkg --configure -a
# copy browser.json (or oauth.json + oauth_client.json) here, then:
ytm      # start (enables wake-lock, prints IP & Token)
ytmoff   # stop  (releases wake-lock)
ytmip    # show current IP via ifconfig
ytmup    # update yt-dlp & ytmusicapi
```

### Windows PC (Unattended Watchdog)
```powershell
py -m venv .venv
.\.venv\Scripts\pip install -r requirements.txt
powershell -ExecutionPolicy Bypass -File .\start_bridge_unattended.ps1
# Stop cleanly:
powershell -ExecutionPolicy Bypass -File .\stop_bridge.ps1
```

### Docker / Linux
```bash
docker build -t sonix-ytm-bridge .
docker run -d --name sonix-ytm --restart unless-stopped -p 8765:8765 \
  -e SONIX_YTM_TOKEN="your-long-random-token" \
  -v "$(pwd)/browser.json:/app/browser.json:ro" \
  sonix-ytm-bridge
```

## Connect from HiBy R1
1. Open **Streaming → YT Music → Connect Bridge**.
2. Type **only the IP** (e.g. `192.168.1.138` or `192.168.43.1`) — `http://` and `:8765` are added automatically.
3. Optional: switch to **Token (opt)** and enter the Bearer token printed by the bridge.
4. Tap **OK** (saved as a 1-tap green `Connect <ip>` chip).

## Audio Formats
- **`AAC 128` (`fmt=m4a`, default):** YouTube `itag 140` losslessly remuxed (`ffmpeg -c:a copy -movflags +faststart -f ipod`, 0% re-encoding) into standard non-fragmented M4A.
- **`Opus 160` (`fmt=opus`):** YouTube `itag 251` losslessly remuxed into Ogg/Opus (statically linked inside `sonix_player`, zero external `.so` dependency).

## Run Tests
```bash
python -m unittest discover -p "test_*.py" -v
```
