#!/usr/bin/env python3
"""Helper CLI to authenticate SonixBridge-YTM (OAuth auto-refresh or Browser headers)."""

from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_OAUTH = os.path.join(HERE, "oauth.json")
DEFAULT_CLIENT = os.path.join(HERE, "oauth_client.json")


def _load_saved_client(path: str) -> tuple[str, str]:
    if not os.path.isfile(path):
        return "", ""
    try:
        with open(path, "r", encoding="utf-8") as f:
            data = json.load(f)
        node = data.get("installed") if isinstance(data.get("installed"), dict) else data
        return str(node.get("client_id") or "").strip(), str(node.get("client_secret") or "").strip()
    except Exception:
        return "", ""


def _save_client(path: str, client_id: str, client_secret: str) -> None:
    payload = {"client_id": client_id, "client_secret": client_secret}
    with open(path, "w", encoding="utf-8") as f:
        json.dump(payload, f, indent=2)
    try:
        os.chmod(path, 0o600)
    except OSError:
        pass


def _setup_oauth(client_file: str, oauth_file: str) -> int:
    from ytmusicapi import YTMusic
    from ytmusicapi.auth.oauth import OAuthCredentials
    from ytmusicapi.setup import setup_oauth

    cid, csec = _load_saved_client(client_file)
    if cid and csec:
        print(f"Found saved OAuth client credentials in: {client_file}")
    else:
        print("Paste credentials from Google Cloud Console (OAuth 2.0 Client ID -> TVs and Limited Input devices):")
        cid = input("Client ID: ").strip()
        csec = input("Client Secret: ").strip()
        if not cid or not csec:
            print("ERROR: Both Client ID and Client Secret are required.", file=sys.stderr)
            return 2
        _save_client(client_file, cid, csec)
        print(f"Saved OAuth client credentials (git-ignored) -> {client_file}")

    print("\nFollow the code prompt below at https://www.google.com/device ...")
    setup_oauth(client_id=cid, client_secret=csec, filepath=oauth_file, open_browser=False)
    try:
        os.chmod(oauth_file, 0o600)
    except OSError:
        pass

    print("\nVerifying OAuth token against YouTube Music...")
    ytm = YTMusic(oauth_file, oauth_credentials=OAuthCredentials(client_id=cid, client_secret=csec))
    pls = ytm.get_library_playlists(limit=1)
    print(f"SUCCESS! Verified {len(pls)} library playlist(s). Token auto-refreshes automatically.")
    print(f"\nCopy BOTH files to Termux (~/sonix-ytm-bridge/) if running on your phone:")
    print(f"  - {oauth_file}")
    print(f"  - {client_file}")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Set up YouTube Music authentication for SonixBridge-YTM")
    parser.add_argument(
        "mode",
        nargs="?",
        default="oauth",
        choices=("oauth", "browser"),
        help="oauth = TV & Limited-Input Device flow (auto-refreshing oauth.json); browser = pasted headers (browser.json)",
    )
    parser.add_argument("--oauth-file", default=DEFAULT_OAUTH, help="Output path for oauth.json")
    parser.add_argument("--client-file", default=DEFAULT_CLIENT, help="Path for oauth_client.json")
    args = parser.parse_args()

    print(f"=== SonixBridge-YTM Auth Setup ({args.mode}) ===")
    if args.mode == "oauth":
        return _setup_oauth(args.client_file, args.oauth_file)
    print("Generates `browser.json` from pasted music.youtube.com request headers.")
    return subprocess.call([sys.executable, "-m", "ytmusicapi", "browser"])


if __name__ == "__main__":
    raise SystemExit(main())
