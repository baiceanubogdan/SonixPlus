#!/data/data/com.termux/files/usr/bin/bash
set -euo pipefail

# Cleanly stops SonixBridge-YTM and releases Termux wake-lock (zero battery drain).

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PID_FILE="$DIR/logs/bridge.pid"

if [ -f "$PID_FILE" ]; then
    PID="$(cat "$PID_FILE" 2>/dev/null || true)"
    if [ -n "$PID" ] && kill -0 "$PID" 2>/dev/null; then
        kill "$PID" 2>/dev/null || true
        for _ in 1 2 3 4 5; do
            if ! kill -0 "$PID" 2>/dev/null; then
                break
            fi
            sleep 0.3
        done
        kill -9 "$PID" 2>/dev/null || true
        echo "Stopped SonixBridge-YTM (PID=$PID)."
    else
        echo "SonixBridge-YTM was not running."
    fi
    rm -f "$PID_FILE"
else
    echo "No PID file found (already stopped)."
fi

if command -v termux-wake-unlock >/dev/null 2>&1; then
    termux-wake-unlock || true
fi
echo "Wake-lock released. Battery usage back to normal."
