#!/data/data/com.termux/files/usr/bin/bash
set -euo pipefail

# Adds 1-word terminal commands (`ytm`, `ytmoff`, `ytmup`, `ytmip`)
# AND creates 1-tap home-screen buttons in ~/.shortcuts (for Termux:Widget).

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# 1. Add short aliases to ~/.bashrc (idempotent).
touch "$HOME/.bashrc"
if ! grep -q "# SonixBridge-YTM shortcuts" "$HOME/.bashrc" 2>/dev/null; then
    cat >> "$HOME/.bashrc" <<EOF

# SonixBridge-YTM shortcuts
alias ytm="bash '$DIR/start_termux.sh'"
alias ytmoff="bash '$DIR/stop_termux.sh'"
alias ytmup="bash '$DIR/update_termux.sh'"
alias ytmip="ifconfig 2>/dev/null | grep 'inet ' | grep -v '127.0.0.1'"
EOF
    echo "Added aliases: ytm, ytmoff, ytmup, ytmip"
else
    echo "Aliases already present in ~/.bashrc"
fi

# 2. Create 1-tap widget shortcuts in ~/.shortcuts (works with Termux:Widget from F-Droid).
mkdir -p "$HOME/.shortcuts"

cat > "$HOME/.shortcuts/YTM ON" <<EOF
#!/data/data/com.termux/files/usr/bin/bash
bash "$DIR/start_termux.sh"
echo ""
read -r -p "Press Enter to close..." _
EOF

cat > "$HOME/.shortcuts/YTM OFF" <<EOF
#!/data/data/com.termux/files/usr/bin/bash
bash "$DIR/stop_termux.sh"
sleep 1
EOF

cat > "$HOME/.shortcuts/YTM Update" <<EOF
#!/data/data/com.termux/files/usr/bin/bash
bash "$DIR/update_termux.sh"
read -r -p "Press Enter to close..." _
EOF

chmod +x "$HOME/.shortcuts/YTM ON" "$HOME/.shortcuts/YTM OFF" "$HOME/.shortcuts/YTM Update"
echo "Created 1-tap shortcuts in ~/.shortcuts: YTM ON, YTM OFF, YTM Update"
echo ""
echo "Reload terminal (or run: source ~/.bashrc) and then just type:"
echo "  ytm     -> start"
echo "  ytmoff  -> stop"
echo "  ytmip   -> show IP"
echo "  ytmup   -> update yt-dlp"
