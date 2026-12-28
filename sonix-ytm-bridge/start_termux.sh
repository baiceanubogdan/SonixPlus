#!/data/data/com.termux/files/usr/bin/bash
set -euo pipefail

# Starts SonixBridge-YTM on Android Termux with wake-lock ONLY while running.
# Run `bash stop_termux.sh` when done to stop the server and release wake-lock.

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$DIR"

PORT="${SONIX_YTM_PORT:-8765}"
LOG_DIR="$DIR/logs"
PID_FILE="$LOG_DIR/bridge.pid"
LOG_FILE="$LOG_DIR/bridge.log"
TOKEN_FILE="$DIR/.bridge_token"

mkdir -p "$LOG_DIR"

# Prevent duplicate instances.
if [ -f "$PID_FILE" ]; then
    OLD_PID="$(cat "$PID_FILE" 2>/dev/null || true)"
    if [ -n "$OLD_PID" ] && kill -0 "$OLD_PID" 2>/dev/null; then
        echo "SonixBridge-YTM is already running (PID=$OLD_PID)."
        echo "Run: bash stop_termux.sh"
        exit 0
    fi
fi

# Ensure a strong token exists.
if [ ! -s "$TOKEN_FILE" ]; then
    python -c "import secrets; print(secrets.token_hex(32), end='')" > "$TOKEN_FILE"
    chmod 600 "$TOKEN_FILE"
fi
TOKEN="$(tr -d '\r\n' < "$TOKEN_FILE")"

# Keep Android from sleeping Python when the screen turns off.
if command -v termux-wake-lock >/dev/null 2>&1; then
    termux-wake-lock || true
fi

# Simple 2 MB log rotation to keep phone storage tidy.
if [ -f "$LOG_FILE" ] && [ "$(wc -c < "$LOG_FILE")" -ge 2097152 ]; then
    mv -f "$LOG_FILE" "$LOG_FILE.1"
fi

nohup python "$DIR/bridge.py" \
    --host 0.0.0.0 \
    --port "$PORT" \
    --token "$TOKEN" \
    --require-token \
    >> "$LOG_FILE" 2>&1 &
NEW_PID=$!
echo "$NEW_PID" > "$PID_FILE"

sleep 1
if ! kill -0 "$NEW_PID" 2>/dev/null; then
    echo "ERROR: bridge.py failed to start. Last log lines:"
    tail -n 20 "$LOG_FILE" 2>/dev/null || true
    if command -v termux-wake-unlock >/dev/null 2>&1; then
        termux-wake-unlock || true
    fi
    exit 1
fi

# Detect local Hotspot / Wi-Fi IPv4 addresses cleanly (ifconfig works on Android 11+ where ip netlink is blocked).
IPS="$(python -c "
import subprocess, re
found = []
for cmd in (['ifconfig'], ['ip', '-4', 'addr']):
    try:
        out = subprocess.check_output(cmd, stderr=subprocess.DEVNULL).decode(errors='ignore')
        for m in re.finditer(r'inet (?:addr:)?(\d+\.\d+\.\d+\.\d+)', out):
            ip = m.group(1)
            if not ip.startswith('127.') and ip not in found:
                found.append(ip)
        if found:
            break
    except Exception:
        pass
print(' '.join(found) if found else '<PHONE-HOTSPOT-IP>')
" 2>/dev/null || echo "<PHONE-HOTSPOT-IP>")"

echo "=== SonixBridge-YTM RUNNING (PID=$NEW_PID) ==="
echo "On HiBy R1 -> Streaming -> yt music -> Bridge Setup:"
for ip in $IPS; do
    echo "  Bridge URL: http://$ip:$PORT"
done
echo "  Token file: $TOKEN_FILE"
echo "  Token:      $TOKEN"
echo ""
echo "Log file: $LOG_FILE"
echo "To stop (and release wake-lock): bash stop_termux.sh"
