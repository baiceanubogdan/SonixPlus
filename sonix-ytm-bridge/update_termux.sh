#!/data/data/com.termux/files/usr/bin/bash
set -euo pipefail

# Updates yt-dlp and ytmusicapi whenever YouTube changes its backend.
pip install --no-cache-dir --upgrade yt-dlp ytmusicapi
echo "Updated yt-dlp and ytmusicapi. Restart bridge if running:"
echo "  bash stop_termux.sh && bash start_termux.sh"
