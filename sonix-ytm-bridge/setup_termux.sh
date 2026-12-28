#!/data/data/com.termux/files/usr/bin/bash
set -euo pipefail

# One-time setup for running SonixBridge-YTM on Android (Termux).
# Usage: bash setup_termux.sh

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$DIR"

echo "=== [1/4] Updating Termux packages & installing python + ffmpeg ==="
pkg update -y
pkg install -y python ffmpeg openssl-tool

echo "=== [2/4] Installing Python dependencies (ytmusicapi + yt-dlp) ==="
pip install --upgrade pip
pip install --no-cache-dir -r "$DIR/requirements.txt"

echo "=== [3/4] Generating local 256-bit Bearer token (if missing) ==="
if [ ! -s "$DIR/.bridge_token" ]; then
    openssl rand -hex 32 > "$DIR/.bridge_token"
    chmod 600 "$DIR/.bridge_token"
    echo "Created $DIR/.bridge_token"
else
    echo "Keeping existing $DIR/.bridge_token"
fi

echo "=== [4/4] Setting permissions & installing 1-tap shortcuts ==="
chmod +x "$DIR/start_termux.sh" "$DIR/stop_termux.sh" "$DIR/update_termux.sh" "$DIR/install_shortcuts.sh" 2>/dev/null || true
bash "$DIR/install_shortcuts.sh"

echo ""
echo "Setup complete! From now on just type:"
echo "  ytm     -> start (+ shows IP & token)"
echo "  ytmoff  -> stop (0% battery drain)"
echo "  ytmup   -> update yt-dlp"
echo "Or add the Termux:Widget to your home screen for 1-tap YTM ON / YTM OFF buttons!"
