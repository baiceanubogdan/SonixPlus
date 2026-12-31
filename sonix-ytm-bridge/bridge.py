#!/usr/bin/env python3
"""
SonixBridge-YTM — Production-grade, ultra-lightweight YouTube Music companion
for SONIX Player (HiBy R1 & HiBy R3 Pro II).

Design goals:
- Pure Python stdlib HTTP server (< 25 MB RAM idle, zero FastAPI/Flask bloat).
- Flat, predictable JSON responses tailored for SONIX's C parser (json.c).
- Authenticated mode (`oauth.json` or `browser.json`) unlocks real personalized
  recommendations (Quick Picks, Supermix, Liked Music, Up Next Radio).
- Unauthenticated mode degrades gracefully to public search & charts.
- Streams native M4A/AAC (itag 140 — direct playback on HiBy R1 via mp4.c +
  libfdk-aac) or lossless-remuxed Ogg/Opus (itag 251 -> ffmpeg -c copy -> ogg).
- Full HTTP Range (206 Partial Content), HEAD, ETag/304 thumbnails, graceful
  disconnect handling (no traceback spam on track skip), and SO_REUSEADDR.
"""

from __future__ import annotations

import argparse
import collections
import hashlib
import hmac
import http.server
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
from typing import Any, Dict, List, Optional, Tuple

VERSION = "1.1.2"
VIDEO_ID_RE = re.compile(r"^[A-Za-z0-9_-]{6,32}$")
BROWSE_ID_RE = re.compile(r"^[A-Za-z0-9_=-]{2,128}$")
RANGE_RE = re.compile(r"^bytes=(\d*)-(\d*)$")
MAX_TRACK_DURATION_SECS = 1200


class DownloadBusyError(RuntimeError):
    """Raised when the global yt-dlp download limit is saturated."""

_AUTH_ERR_MARKERS = (
    "sign in",
    "looking for what you",
    "login_required",
    "unauthenticated",
    "authentication required",
    "please sign in",
    "account required",
)


def _is_auth_error(exc: Exception) -> bool:
    msg = str(exc).lower()
    if any(m in msg for m in _AUTH_ERR_MARKERS):
        return True
    if isinstance(exc, KeyError) and "twocolumnbrowseresultsrenderer" in msg and "liked" in msg:
        return True
    return False


def _is_likely_live_home_item(section_title: str, entry: Dict[str, Any]) -> bool:
    sec_l = section_title.lower()
    if "listen together" in sec_l or "live now" in sec_l or "live streams" in sec_l:
        return True
    vtype = str(entry.get("videoType") or "")
    if vtype == "MUSIC_VIDEO_TYPE_ATV":
        return False
    if entry.get("isLive") is True or str(entry.get("duration") or "").upper() == "LIVE":
        return True
    return False


def _is_unplayable_track(entry: Dict[str, Any], max_duration: int = 0) -> bool:
    if entry.get("isAvailable") is False:
        return True
    if entry.get("isLive") is True or str(entry.get("duration") or "").upper() == "LIVE":
        return True
    if max_duration > 0:
        dur = _parse_duration_sec(entry.get("duration_seconds") or entry.get("duration") or entry.get("length"))
        if dur > max_duration:
            return True
    return False

try:
    from ytmusicapi import YTMusic  # type: ignore
    from ytmusicapi.auth.oauth import OAuthCredentials  # type: ignore
except Exception:
    YTMusic = None  # type: ignore
    OAuthCredentials = None  # type: ignore

try:
    import yt_dlp  # type: ignore
except Exception:
    yt_dlp = None  # type: ignore


def _best_thumb(thumbs: Any, target_px: int = 480) -> str:
    if not isinstance(thumbs, list) or not thumbs:
        return ""
    best_url = ""
    best_score = 10**9
    for item in thumbs:
        if not isinstance(item, dict):
            continue
        url = str(item.get("url") or "")
        if not url:
            continue
        w = int(item.get("width") or 0)
        score = abs(w - target_px) if w > 0 else 500
        if score < best_score:
            best_score = score
            best_url = url
    return best_url


def _join_artists(artists: Any) -> str:
    if isinstance(artists, str):
        return artists.strip()
    if not isinstance(artists, list):
        return ""
    names = []
    for a in artists:
        if isinstance(a, dict):
            n = str(a.get("name") or "").strip()
            if n:
                names.append(n)
        elif isinstance(a, str) and a.strip():
            names.append(a.strip())
    return ", ".join(names)


def _parse_duration_sec(val: Any) -> int:
    if isinstance(val, (int, float)):
        return max(0, int(val))
    if isinstance(val, str):
        parts = val.strip().split(":")
        try:
            if len(parts) == 2:
                return int(parts[0]) * 60 + int(parts[1])
            if len(parts) == 3:
                return int(parts[0]) * 3600 + int(parts[1]) * 60 + int(parts[2])
        except ValueError:
            return 0
    return 0


def _norm_track(raw: Dict[str, Any]) -> Optional[Dict[str, Any]]:
    vid = str(raw.get("videoId") or raw.get("id") or "").strip()
    if not vid or not VIDEO_ID_RE.match(vid):
        return None
    title = str(raw.get("title") or "Unknown Title").strip()
    artist = _join_artists(raw.get("artists") or raw.get("byline") or raw.get("author"))
    album_obj = raw.get("album")
    album = ""
    if isinstance(album_obj, dict):
        album = str(album_obj.get("name") or "").strip()
    elif isinstance(album_obj, str):
        album = album_obj.strip()
    dur = _parse_duration_sec(raw.get("duration_seconds") or raw.get("duration") or raw.get("length"))
    like_status = str(raw.get("likeStatus") or "")
    return {
        "id": vid,
        "title": title[:150],
        "artist": artist[:120],
        "album": album[:120],
        "duration": dur,
        "liked": like_status == "LIKE",
    }


def _norm_playlist(raw: Dict[str, Any]) -> Optional[Dict[str, Any]]:
    pid = str(raw.get("playlistId") or raw.get("browseId") or raw.get("id") or "").strip()
    if not pid:
        return None
    pid_clean = pid[2:] if pid.startswith("VL") else pid
    if not BROWSE_ID_RE.match(pid_clean):
        return None
    title = str(raw.get("title") or "Untitled Playlist").strip()
    count = 0
    raw_count = raw.get("count")
    if isinstance(raw_count, int):
        count = raw_count
    elif isinstance(raw_count, str):
        m = re.search(r"\d+", raw_count)
        if m:
            count = int(m.group(0))
    return {
        "id": pid_clean[:80],
        "title": title[:120],
        "subtitle": str(raw.get("description") or raw.get("subtitle") or "").strip()[:120],
        "count": count,
    }


def _parse_range_header(range_hdr: str, total_len: int) -> Optional[Tuple[int, int]]:
    """Parses HTTP Range: bytes=start-end; returns (start, end) inclusive or None."""
    if not range_hdr or total_len <= 0:
        return None
    m = RANGE_RE.match(range_hdr.strip())
    if not m:
        return None
    s_raw, e_raw = m.group(1), m.group(2)
    if not s_raw and not e_raw:
        return None
    if not s_raw:
        suffix = int(e_raw)
        if suffix <= 0:
            return None
        start = max(0, total_len - suffix)
        return (start, total_len - 1)
    start = int(s_raw)
    end = int(e_raw) if e_raw else total_len - 1
    if start >= total_len or end < start:
        return None
    return (start, min(end, total_len - 1))


class StreamUrlCache:
    """Short-lived LRU cache for resolved googlevideo.com URLs."""

    def __init__(self, ttl_secs: int = 1200, max_items: int = 128) -> None:
        self._ttl = ttl_secs
        self._max = max_items
        self._lock = threading.Lock()
        self._data: "collections.OrderedDict[str, Tuple[float, Dict[str, Any]]]" = collections.OrderedDict()

    def get(self, key: str) -> Optional[Dict[str, Any]]:
        now = time.time()
        with self._lock:
            entry = self._data.get(key)
            if not entry:
                return None
            exp, info = entry
            if now >= exp:
                self._data.pop(key, None)
                return None
            self._data.move_to_end(key)
            return dict(info)

    def put(self, key: str, info: Dict[str, Any]) -> None:
        with self._lock:
            self._data[key] = (time.time() + self._ttl, dict(info))
            self._data.move_to_end(key)
            while len(self._data) > self._max:
                self._data.popitem(last=False)


class ThumbCache:
    """Tiny bounded LRU thumbnail cache with precomputed ETags."""

    def __init__(self, max_items: int = 64) -> None:
        self._max = max_items
        self._lock = threading.Lock()
        self._data: "collections.OrderedDict[str, Tuple[bytes, str, str]]" = collections.OrderedDict()

    def get(self, key: str) -> Optional[Tuple[bytes, str, str]]:
        with self._lock:
            val = self._data.get(key)
            if val is None:
                return None
            self._data.move_to_end(key)
            return val

    def put(self, key: str, data: bytes, ctype: str) -> str:
        etag = '"' + hashlib.md5(data).hexdigest() + '"'
        if len(data) > 512 * 1024:
            return etag
        with self._lock:
            self._data[key] = (data, ctype, etag)
            self._data.move_to_end(key)
            while len(self._data) > self._max:
                self._data.popitem(last=False)
        return etag


class RateLimiter:
    """Bounded sliding-window per-IP rate limiter (zero external deps, OOM-safe)."""

    def __init__(self, max_hits: int, window_secs: float = 10.0, max_ips: int = 256) -> None:
        self._max_hits = max_hits
        self._window = window_secs
        self._max_ips = max_ips
        self._lock = threading.Lock()
        self._buckets: "collections.OrderedDict[str, collections.deque[float]]" = collections.OrderedDict()

    def allow(self, ip: str) -> bool:
        now = time.monotonic()
        cutoff = now - self._window
        with self._lock:
            dq = self._buckets.get(ip)
            if dq is None:
                if len(self._buckets) >= self._max_ips:
                    self._buckets.popitem(last=False)
                dq = collections.deque()
                self._buckets[ip] = dq
            else:
                self._buckets.move_to_end(ip)
            while dq and dq[0] < cutoff:
                dq.popleft()
            if len(dq) >= self._max_hits:
                return False
            dq.append(now)
            return True


class ReuseHTTPServer(http.server.ThreadingHTTPServer):
    allow_reuse_address = True
    daemon_threads = True


_OAUTH_TOKEN_KEYS = ("scope", "token_type", "access_token", "refresh_token", "expires_at", "expires_in")


def _is_oauth_file(path: str) -> bool:
    if not path or not os.path.isfile(path):
        return False
    try:
        with open(path, "r", encoding="utf-8") as f:
            data = json.load(f)
        return isinstance(data, dict) and all(k in data for k in _OAUTH_TOKEN_KEYS)
    except Exception:
        return False


def _read_refresh_token(path: str) -> str:
    try:
        with open(path, "r", encoding="utf-8") as f:
            data = json.load(f)
        return str(data.get("refresh_token") or "") if isinstance(data, dict) else ""
    except Exception:
        return ""


def _load_oauth_client(client_file: str = "", client_id: str = "", client_secret: str = "") -> Tuple[str, str]:
    """Resolves OAuth client credentials from args, env vars, or oauth_client.json."""
    cid = (client_id or os.environ.get("SONIX_YTM_CLIENT_ID") or "").strip()
    csec = (client_secret or os.environ.get("SONIX_YTM_CLIENT_SECRET") or "").strip()
    if cid and csec:
        return cid, csec

    candidates = []
    if client_file:
        candidates.append(client_file)
    env_cf = os.environ.get("SONIX_YTM_OAUTH_CLIENT", "").strip()
    if env_cf and env_cf not in candidates:
        candidates.append(env_cf)
    for fallback in ("oauth_client.json", os.path.join(os.path.dirname(os.path.abspath(__file__)), "oauth_client.json")):
        if fallback not in candidates:
            candidates.append(fallback)

    for path in candidates:
        if not path or not os.path.isfile(path):
            continue
        try:
            with open(path, "r", encoding="utf-8") as f:
                data = json.load(f)
            if not isinstance(data, dict):
                continue
            # Also support raw Google Cloud downloaded JSON ({"installed": {...}}).
            node = data.get("installed") if isinstance(data.get("installed"), dict) else data
            file_id = str(node.get("client_id") or "").strip()
            file_sec = str(node.get("client_secret") or "").strip()
            if file_id and file_sec:
                return file_id, file_sec
        except Exception:
            continue
    return cid, csec


class BridgeState:
    def __init__(
        self,
        auth_file: str = "",
        bearer_token: str = "",
        mock: bool = False,
        cookies_file: str = "",
        oauth_client_file: str = "",
        oauth_client_id: str = "",
        oauth_client_secret: str = "",
        max_downloads: int = 2,
        download_wait_secs: float = 10.0,
        audio_cache_max: int = 4,
    ) -> None:
        self.auth_file = auth_file
        self.cookies_file = cookies_file
        self.oauth_client_file = oauth_client_file
        self.oauth_client_id = oauth_client_id
        self.oauth_client_secret = oauth_client_secret
        self.bearer_token = bearer_token.strip()
        self.mock = mock
        self.started_at = time.time()
        self.ffmpeg_path = self._probe_ffmpeg()
        self.ffmpeg_sem = threading.BoundedSemaphore(2)  # cap concurrent ffmpeg resizes
        self.max_downloads = max(1, int(max_downloads))
        self.download_wait_secs = max(0.0, float(download_wait_secs))
        self.download_sem = threading.BoundedSemaphore(self.max_downloads)
        self._dl_count_lock = threading.Lock()
        self.active_download_count = 0
        self.peak_download_count = 0
        self._thumb_inflight_lock = threading.Lock()
        self._thumb_inflight: Dict[str, threading.Lock] = {}
        self.active_ffmpeg_count = 0
        self.peak_ffmpeg_count = 0
        self._ffmpeg_count_lock = threading.Lock()
        self.stream_cache = StreamUrlCache()
        self.thumb_cache = ThumbCache()
        self._audio_dir = tempfile.mkdtemp(prefix="sonix_ytm_audio_")
        self._audio_cache_max = max(1, int(audio_cache_max))
        self._audio_cache_lock = threading.Lock()
        self._audio_cache: "collections.OrderedDict[str, Tuple[str, str, str]]" = collections.OrderedDict()
        self._audio_in_use: Dict[str, int] = {}
        self._audio_inflight_lock = threading.Lock()
        self._audio_inflight: Dict[str, List[Any]] = {}
        self.rate_ok = RateLimiter(max_hits=120, window_secs=10.0)
        self.rate_auth_fail = RateLimiter(max_hits=20, window_secs=10.0)
        self._auth_mtime: float = 0.0
        self._auth_refresh_tok: str = ""
        self.auth_mode: str = "none"
        self._ytm_lock = threading.Lock()
        self._ytm: Any = None
        self.authenticated = False
        self.auth_error = ""
        self.likes_mock: Dict[str, bool] = {"dQw4w9WgXcQ": True}
        self._init_ytm()

    @staticmethod
    def _probe_ffmpeg() -> str:
        path = shutil.which("ffmpeg") or ""
        if not path:
            return ""
        try:
            proc = subprocess.run(
                [path, "-version"],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.PIPE,
                timeout=5,
                check=False,
            )
            if proc.returncode == 0:
                return path
            err = proc.stderr.decode("utf-8", "replace").strip().splitlines()
            first = err[0][:160] if err else f"exit code {proc.returncode}"
            sys.stderr.write(f"[sonix-ytm-bridge] WARNING: ffmpeg found at {path} but failed to run ({first})\n")
        except Exception as exc:
            sys.stderr.write(f"[sonix-ytm-bridge] WARNING: ffmpeg probe failed ({exc})\n")
        return ""

    def _build_ytm_from_file(self, path: str) -> Tuple[Any, str, str]:
        """Builds a YTMusic instance from oauth.json (with auto-refreshing OAuthCredentials)
        or browser.json. Returns (ytm_instance, auth_mode, refresh_token)."""
        if _is_oauth_file(path):
            if OAuthCredentials is None:
                raise RuntimeError("ytmusicapi OAuthCredentials unavailable — upgrade ytmusicapi")
            # Look for oauth_client.json next to oauth.json too (e.g. Termux/Docker paths).
            cfile = self.oauth_client_file
            if not cfile:
                sibling = os.path.join(os.path.dirname(os.path.abspath(path)), "oauth_client.json")
                if os.path.isfile(sibling):
                    cfile = sibling
            cid, csec = _load_oauth_client(cfile, self.oauth_client_id, self.oauth_client_secret)
            if not (cid and csec):
                raise RuntimeError(
                    "oauth.json requires OAuth client credentials (oauth_client.json or "
                    "SONIX_YTM_CLIENT_ID / SONIX_YTM_CLIENT_SECRET). Run: python auth_cli.py oauth"
                )
            creds = OAuthCredentials(client_id=cid, client_secret=csec)
            return YTMusic(path, oauth_credentials=creds), "oauth", _read_refresh_token(path)
        return YTMusic(path), "browser", ""

    def _reload_auth_if_changed(self) -> None:
        if self.mock or not self.auth_file or not os.path.isfile(self.auth_file):
            return
        try:
            mt = os.path.getmtime(self.auth_file)
            if mt > self._auth_mtime:
                # RefreshingToken rewrites oauth.json on disk during auto-refresh;
                # skip tearing down YTMusic when the refresh_token itself did not change.
                if self.auth_mode == "oauth" and self._auth_refresh_tok:
                    disk_rt = _read_refresh_token(self.auth_file)
                    if disk_rt and disk_rt == self._auth_refresh_tok:
                        self._auth_mtime = mt
                        return
                with self._ytm_lock:
                    ytm_obj, mode, rtok = self._build_ytm_from_file(self.auth_file)
                    self._ytm = ytm_obj
                    self.auth_mode = mode
                    self._auth_refresh_tok = rtok
                    self._auth_mtime = mt
                    self.authenticated = True
                    self.auth_error = ""
                sys.stderr.write(f"[sonix-ytm-bridge] reloaded updated auth file ({mode}): {self.auth_file}\n")
        except Exception as exc:
            self.auth_error = str(exc)
            sys.stderr.write(f"[sonix-ytm-bridge] auth reload failed: {exc}\n")

    def _init_ytm(self) -> None:
        if self.mock:
            self.authenticated = True
            self.auth_mode = "mock"
            return
        if YTMusic is None:
            self.auth_error = "ytmusicapi not installed (pip install -r requirements.txt)"
            return
        try:
            candidates = [self.auth_file] if self.auth_file else []
            for fallback in ("oauth.json", "browser.json"):
                if fallback not in candidates:
                    candidates.append(fallback)
            chosen = next((p for p in candidates if p and os.path.isfile(p)), "")
            if chosen:
                ytm_obj, mode, rtok = self._build_ytm_from_file(chosen)
                self._ytm = ytm_obj
                self.auth_file = chosen
                self.auth_mode = mode
                self._auth_refresh_tok = rtok
                self._auth_mtime = os.path.getmtime(chosen)
                self.authenticated = True
            else:
                self._ytm = YTMusic()
                self.auth_mode = "none"
                self.authenticated = False
        except Exception as exc:
            self.auth_error = str(exc)
            try:
                self._ytm = YTMusic()
            except Exception:
                self._ytm = None
            self.auth_mode = "none"
            self.authenticated = False

    def _resize_thumb(self, raw: bytes, px: int) -> Tuple[bytes, str]:
        if not (self.ffmpeg_path and raw):
            return raw, "image/jpeg"
        with self.ffmpeg_sem:
            with self._ffmpeg_count_lock:
                self.active_ffmpeg_count += 1
                if self.active_ffmpeg_count > self.peak_ffmpeg_count:
                    self.peak_ffmpeg_count = self.active_ffmpeg_count
            try:
                cmd = [
                    self.ffmpeg_path,
                    "-loglevel", "error",
                    "-i", "pipe:0",
                    "-vf", f"scale='min({px},iw)':'min({px},ih)':force_original_aspect_ratio=decrease",
                    "-frames:v", "1",
                    "-q:v", "6",
                    "-f", "image2pipe",
                    "-vcodec", "mjpeg",
                    "pipe:1",
                ]
                proc = subprocess.run(
                    cmd,
                    input=raw,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.DEVNULL,
                    timeout=8,
                    check=False,
                )
                if proc.returncode == 0 and 128 < len(proc.stdout) <= 64 * 1024:
                    return proc.stdout, "image/jpeg"
            except Exception:
                pass
            finally:
                with self._ffmpeg_count_lock:
                    self.active_ffmpeg_count -= 1
        return raw, "image/jpeg"

    def _thumb_key_lock(self, key: str) -> threading.Lock:
        with self._thumb_inflight_lock:
            lk = self._thumb_inflight.get(key)
            if lk is None:
                lk = threading.Lock()
                if len(self._thumb_inflight) > 128:
                    self._thumb_inflight.clear()
                self._thumb_inflight[key] = lk
            return lk

    def ytm(self) -> Any:
        self._reload_auth_if_changed()
        return self._ytm

    def health(self) -> Dict[str, Any]:
        ytdlp_ver = ""
        if yt_dlp is not None:
            ytdlp_ver = str(getattr(getattr(yt_dlp, "version", None), "__version__", "installed"))
        return {
            "ok": True,
            "version": VERSION,
            "uptime_s": int(time.time() - self.started_at),
            "mock": self.mock,
            "auth": self.authenticated,
            "auth_mode": self.auth_mode,
            "auth_error": self.auth_error,
            "token_required": bool(self.bearer_token),
            "ytmusicapi": YTMusic is not None,
            "ytdlp": ytdlp_ver,
            "ffmpeg": bool(self.ffmpeg_path),
            "default_fmt": "m4a",
        }

    def check_bearer(self, header_val: str, query_token: str = "") -> bool:
        if not self.bearer_token:
            return True
        if header_val and header_val.startswith("Bearer "):
            got = header_val[7:].strip()
            if hmac.compare_digest(got, self.bearer_token):
                return True
        if query_token and hmac.compare_digest(query_token.strip(), self.bearer_token):
            return True
        return False

    def _mock_tracks(self, prefix: str = "Mix") -> List[Dict[str, Any]]:
        samples = [
            ("dQw4w9WgXcQ", f"{prefix} Signal", "Midnight Drive", "Neon Echoes", 213),
            ("kJQP7kiw5Fk", f"{prefix} Horizon", "Aura & Kai", "Late Night FM", 198),
            ("9bZkp7q19f0", f"{prefix} Pulse", "Vektor", "Analog Dreams", 241),
            ("fJ9rUzIMcZQ", f"{prefix} Velvet", "Sora Blue", "City Lights", 184),
            ("3JZ_D3ELwOQ", f"{prefix} Drift", "Kova", "Glass Waves", 227),
        ]
        return [
            {
                "id": vid,
                "title": title,
                "artist": artist,
                "album": album,
                "duration": dur,
                "liked": bool(self.likes_mock.get(vid, False)),
            }
            for vid, title, artist, album, dur in samples
        ]

    def _mark_auth_expired(self, exc: Exception) -> PermissionError:
        with self._ytm_lock:
            self.authenticated = False
            self.auth_error = "YouTube Music session expired — refresh browser.json or switch to oauth.json"
        sys.stderr.write(f"[sonix-ytm-bridge] auth expired: {str(exc)[:140]}\n")
        return PermissionError(self.auth_error)

    def get_home(self, limit: int = 20) -> Dict[str, Any]:
        limit = max(1, min(30, limit))
        if self.mock:
            return {
                "auth": True,
                "sections": [
                    {"title": "Quick picks", "items": self._mock_tracks("Quick")[:limit]},
                    {"title": "My Supermix", "items": self._mock_tracks("Supermix")[:limit]},
                ],
                "items": self._mock_tracks("Quick")[:limit],
            }
        ytm = self.ytm()
        if ytm is None:
            raise RuntimeError("ytmusicapi unavailable")
        sections: List[Dict[str, Any]] = []
        atv_items: List[Dict[str, Any]] = []
        other_items: List[Dict[str, Any]] = []
        seen: set[str] = set()
        try:
            with self._ytm_lock:
                raw_home = ytm.get_home(limit=6)
        except Exception as exc:
            if _is_auth_error(exc):
                raise self._mark_auth_expired(exc) from exc
            raise
        for sec in raw_home or []:
            if not isinstance(sec, dict):
                continue
            title = str(sec.get("title") or "Recommended").strip()
            sec_items: List[Dict[str, Any]] = []
            for entry in sec.get("contents") or []:
                if not isinstance(entry, dict):
                    continue
                if _is_likely_live_home_item(title, entry):
                    continue
                if _is_unplayable_track(entry, max_duration=MAX_TRACK_DURATION_SECS):
                    continue
                t = _norm_track(entry)
                if t:
                    sec_items.append(t)
                    if t["id"] not in seen:
                        seen.add(t["id"])
                        if str(entry.get("videoType") or "") == "MUSIC_VIDEO_TYPE_ATV":
                            atv_items.append(t)
                        else:
                            other_items.append(t)
                if len(sec_items) >= limit:
                    break
            if sec_items:
                sections.append({"title": title[:64], "items": sec_items})
        # Always prioritize clean official audio tracks (ATV) over music videos.
        flat_items = (atv_items + other_items)[:limit]
        return {"auth": self.authenticated, "sections": sections[:6], "items": flat_items}

    def get_playlists(self) -> Dict[str, Any]:
        if self.mock:
            return {
                "items": [
                    {"id": "LM", "title": "Liked Music", "subtitle": "Your likes", "count": 5},
                    {"id": "RDTMAK5uy_supermix", "title": "My Supermix", "subtitle": "Personalized mix", "count": 30},
                    {"id": "PL_FOCUS_DEMO", "title": "Late Night Focus", "subtitle": "Ambient & Electronic", "count": 18},
                ]
            }
        ytm = self.ytm()
        if ytm is None:
            raise RuntimeError("ytmusicapi unavailable")
        if not self.authenticated:
            raise PermissionError(self.auth_error or "YouTube Music session expired — refresh browser.json")
        out: List[Dict[str, Any]] = []
        try:
            with self._ytm_lock:
                raw = ytm.get_library_playlists(limit=50)
        except Exception as exc:
            if _is_auth_error(exc):
                raise self._mark_auth_expired(exc) from exc
            raise
        out.append({"id": "LM", "title": "Liked Music", "subtitle": "YouTube Music Likes", "count": 0})
        for p in raw or []:
            if isinstance(p, dict):
                np = _norm_playlist(p)
                if np and np["id"] != "LM":
                    out.append(np)
        return {"items": out}

    def get_playlist_tracks(self, playlist_id: str, offset: int = 0, limit: int = 30) -> Dict[str, Any]:
        offset = max(0, offset)
        limit = max(1, min(30, limit))
        if self.mock:
            all_t = self._mock_tracks("PL")
            chunk = all_t[offset : offset + limit]
            return {
                "title": "Demo Playlist",
                "items": chunk,
                "total": len(all_t),
                "more": offset + len(chunk) < len(all_t),
            }
        ytm = self.ytm()
        if ytm is None:
            raise RuntimeError("ytmusicapi unavailable")
        try:
            with self._ytm_lock:
                if playlist_id == "LM":
                    data = ytm.get_liked_songs(limit=max(100, offset + limit))
                else:
                    data = ytm.get_playlist(playlist_id, limit=max(100, offset + limit))
        except Exception as exc:
            if _is_auth_error(exc):
                raise self._mark_auth_expired(exc) from exc
            raise
        raw_tracks = data.get("tracks") or []
        normed: List[Dict[str, Any]] = []
        for r in raw_tracks:
            if isinstance(r, dict):
                if _is_unplayable_track(r, max_duration=MAX_TRACK_DURATION_SECS):
                    continue
                t = _norm_track(r)
                if t:
                    normed.append(t)
        chunk = normed[offset : offset + limit]
        return {
            "title": str(data.get("title") or playlist_id)[:120],
            "items": chunk,
            "total": len(normed),
            "more": offset + len(chunk) < len(normed),
        }

    def get_radio(self, video_id: str, limit: int = 25, exclude: Optional[set[str]] = None) -> Dict[str, Any]:
        limit = max(1, min(30, limit))
        excl = exclude or set()
        if self.mock:
            items = [t for t in self._mock_tracks("Radio") if t["id"] not in excl]
            if not items:
                items = self._mock_tracks("Radio")
            return {"seed": video_id, "items": items[:limit]}
        ytm = self.ytm()
        if ytm is None:
            raise RuntimeError("ytmusicapi unavailable")
        try:
            with self._ytm_lock:
                data = ytm.get_watch_playlist(videoId=video_id, limit=min(50, limit + len(excl)), radio=True)
        except Exception as exc:
            if _is_auth_error(exc):
                raise self._mark_auth_expired(exc) from exc
            raise
        normed: List[Dict[str, Any]] = []
        for r in data.get("tracks") or []:
            if isinstance(r, dict):
                if _is_unplayable_track(r, max_duration=MAX_TRACK_DURATION_SECS):
                    continue
                t = _norm_track(r)
                if t and t["id"] not in excl:
                    normed.append(t)
                    if len(normed) >= limit:
                        break
        return {"seed": video_id, "items": normed[:limit]}

    def search(self, query: str, search_type: str = "songs", limit: int = 20) -> Dict[str, Any]:
        q = query.strip()
        if not q:
            return {"items": [], "type": search_type}
        limit = max(1, min(30, limit))
        if search_type not in ("songs", "albums", "artists", "playlists"):
            search_type = "songs"
        if self.mock:
            if search_type == "playlists":
                return self.get_playlists()
            tracks = [t for t in self._mock_tracks("Search") if q.lower() in (t["title"] + " " + t["artist"]).lower()]
            if not tracks:
                tracks = self._mock_tracks(q[:12])
            return {"type": search_type, "items": tracks[:limit]}
        ytm = self.ytm()
        if ytm is None:
            raise RuntimeError("ytmusicapi unavailable")
        with self._ytm_lock:
            raw = ytm.search(q, filter=search_type, limit=limit)
        items: List[Dict[str, Any]] = []
        for r in raw or []:
            if not isinstance(r, dict):
                continue
            if search_type == "songs":
                if _is_unplayable_track(r, max_duration=MAX_TRACK_DURATION_SECS):
                    continue
                t = _norm_track(r)
                if t:
                    items.append(t)
            elif search_type == "playlists":
                p = _norm_playlist(r)
                if p:
                    items.append(p)
            elif search_type == "albums":
                bid = str(r.get("browseId") or "").strip()
                if bid:
                    items.append({
                        "id": bid[:80],
                        "title": str(r.get("title") or "").strip()[:120],
                        "artist": _join_artists(r.get("artists"))[:120],
                        "year": int(r.get("year") or 0) if str(r.get("year") or "").isdigit() else 0,
                    })
            elif search_type == "artists":
                bid = str(r.get("browseId") or "").strip()
                if bid:
                    items.append({
                        "id": bid[:80],
                        "title": str(r.get("artist") or r.get("title") or "").strip()[:120],
                    })
        return {"type": search_type, "items": items[:limit]}

    def set_like(self, video_id: str, like: bool) -> Dict[str, Any]:
        if not VIDEO_ID_RE.match(video_id):
            raise ValueError("invalid video id")
        if self.mock:
            self.likes_mock[video_id] = bool(like)
            return {"ok": True, "id": video_id, "liked": bool(like)}
        if not self.authenticated:
            raise PermissionError("authentication required to rate tracks")
        ytm = self.ytm()
        if ytm is None:
            raise RuntimeError("ytmusicapi unavailable")
        try:
            with self._ytm_lock:
                ytm.rate_song(video_id, "LIKE" if like else "INDIFFERENT")
        except Exception as exc:
            if _is_auth_error(exc):
                raise self._mark_auth_expired(exc) from exc
            raise
        return {"ok": True, "id": video_id, "liked": bool(like)}

    def _audio_key_lock(self, key: str) -> threading.Lock:
        with self._audio_inflight_lock:
            entry = self._audio_inflight.get(key)
            if entry is None:
                entry = [threading.Lock(), 0]
                self._audio_inflight[key] = entry
            entry[1] += 1
            return entry[0]

    def _release_audio_key_lock(self, key: str) -> None:
        with self._audio_inflight_lock:
            entry = self._audio_inflight.get(key)
            if entry is not None:
                entry[1] -= 1
                if entry[1] <= 0:
                    self._audio_inflight.pop(key, None)

    def _evict_audio_cache_locked(self) -> None:
        """Evict oldest unreferenced audio cache entries above _audio_cache_max."""
        if len(self._audio_cache) <= self._audio_cache_max:
            return
        to_remove: List[str] = []
        for k in self._audio_cache:
            if len(self._audio_cache) - len(to_remove) <= self._audio_cache_max:
                break
            if self._audio_in_use.get(k, 0) <= 0:
                to_remove.append(k)
        for k in to_remove:
            old = self._audio_cache.pop(k, None)
            if old and os.path.isfile(old[0]):
                try:
                    os.unlink(old[0])
                except OSError:
                    pass

    def release_audio_file(self, key: str) -> None:
        """Release an active stream lease on a cached audio file and retry eviction."""
        if not key:
            return
        with self._audio_cache_lock:
            cur = self._audio_in_use.get(key, 0)
            if cur <= 1:
                self._audio_in_use.pop(key, None)
            else:
                self._audio_in_use[key] = cur - 1
            self._evict_audio_cache_locked()

    def _download_audio_ytdlp(self, video_id: str, raw_path: str, selector: str, fallback_selector: str) -> None:
        if yt_dlp is None:
            raise RuntimeError("yt-dlp is not installed on bridge host")
        if not self.download_sem.acquire(timeout=self.download_wait_secs):
            raise DownloadBusyError("bridge download queue is busy, retry shortly")

        with self._dl_count_lock:
            self.active_download_count += 1
            if self.active_download_count > self.peak_download_count:
                self.peak_download_count = self.active_download_count

        try:
            url = f"https://music.youtube.com/watch?v={video_id}"
            last_err = ""
            ok = False
            selectors = (selector, fallback_selector)

            for attempt in range(2):
                opts: Dict[str, Any] = {
                    "quiet": True,
                    "no_warnings": True,
                    "noprogress": True,
                    "noplaylist": True,
                    "format": selectors[attempt],
                    "outtmpl": raw_path,
                    "overwrites": True,
                    "socket_timeout": 12,
                    "retries": 2,
                    "fragment_retries": 2,
                    "concurrent_fragment_downloads": 1,
                    "match_filter": yt_dlp.utils.match_filter_func(
                        f"!is_live & duration <= {MAX_TRACK_DURATION_SECS}"
                    ),
                }
                if self.cookies_file and os.path.isfile(self.cookies_file):
                    opts["cookiefile"] = self.cookies_file
                try:
                    with yt_dlp.YoutubeDL(opts) as ydl:
                        rc = ydl.download([url])
                    if rc == 0 and os.path.isfile(raw_path) and os.path.getsize(raw_path) > 1024:
                        ok = True
                        break
                    if rc == 0 and not os.path.isfile(raw_path):
                        raise ValueError("Live streams and tracks over 20 min are not supported")
                    last_err = f"yt-dlp returned code {rc}"
                except ValueError:
                    raise
                except Exception as exc:
                    last_err = str(exc).strip()[:180]
                sys.stderr.write(
                    f"[sonix-ytm-bridge] download attempt {attempt + 1}/2 failed for {video_id}: {last_err}\n"
                )
                for tmp in (raw_path, raw_path + ".part"):
                    if os.path.exists(tmp):
                        try:
                            os.unlink(tmp)
                        except OSError:
                            pass
                err_l = last_err.lower()
                if "does not pass filter" in err_l:
                    raise ValueError("Live streams and tracks over 20 min are not supported")
                if any(m in err_l for m in ("private video", "video unavailable", "sign in to confirm")):
                    break
                time.sleep(0.6 if "403" in err_l else 0.3)

            if not ok:
                raise RuntimeError(last_err or "yt-dlp failed to fetch audio")
        finally:
            with self._dl_count_lock:
                self.active_download_count -= 1
            self.download_sem.release()

    def acquire_audio_file(self, video_id: str, fmt: str = "auto") -> Tuple[str, str, str, str]:
        """Returns (path, mime, ext, cache_key) with an active-stream lease so
        eviction cannot delete the file until release_audio_file(cache_key) runs."""
        if not VIDEO_ID_RE.match(video_id):
            raise ValueError("invalid video id")
        want_opus = fmt == "opus" and bool(self.ffmpeg_path)
        key = f"{video_id}:{'ogg' if want_opus else 'm4a'}"

        with self._audio_cache_lock:
            hit = self._audio_cache.get(key)
            if hit and os.path.isfile(hit[0]):
                self._audio_cache.move_to_end(key)
                self._audio_in_use[key] = self._audio_in_use.get(key, 0) + 1
                return hit[0], hit[1], hit[2], key

        key_lock = self._audio_key_lock(key)
        try:
            with key_lock:
                with self._audio_cache_lock:
                    hit = self._audio_cache.get(key)
                    if hit and os.path.isfile(hit[0]):
                        self._audio_cache.move_to_end(key)
                        self._audio_in_use[key] = self._audio_in_use.get(key, 0) + 1
                        return hit[0], hit[1], hit[2], key

                raw_ext = "webm" if want_opus else "m4a"
                out_ext = "ogg" if want_opus else "m4a"
                out_mime = "audio/ogg" if want_opus else "audio/mp4"
                raw_path = os.path.join(self._audio_dir, f"{video_id}.raw.{raw_ext}")
                final_path = os.path.join(self._audio_dir, f"{video_id}.{out_ext}")
                selector = (
                    "251/bestaudio[ext=webm]/140/bestaudio"
                    if want_opus
                    else "140/bestaudio[ext=m4a]/bestaudio[acodec^=mp4a]/bestaudio"
                )
                fallback_selector = "bestaudio/best"

                self._download_audio_ytdlp(video_id, raw_path, selector, fallback_selector)

                # Lossless remux fMP4 -> standard faststart M4A (or WebM -> Ogg) with 0% re-encoding.
                if self.ffmpeg_path:
                    with self.ffmpeg_sem:
                        if want_opus:
                            fcmd = [
                                self.ffmpeg_path, "-y", "-loglevel", "error",
                                "-i", raw_path, "-vn", "-c:a", "copy", "-f", "ogg", final_path,
                            ]
                        else:
                            fcmd = [
                                self.ffmpeg_path, "-y", "-loglevel", "error",
                                "-i", raw_path, "-vn", "-c:a", "copy",
                                "-movflags", "+faststart", "-f", "ipod", final_path,
                            ]
                        fr = subprocess.run(fcmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=20, check=False)
                    if fr.returncode == 0 and os.path.isfile(final_path) and os.path.getsize(final_path) > 1024:
                        try:
                            os.unlink(raw_path)
                        except OSError:
                            pass
                    else:
                        ferr = fr.stderr.decode("utf-8", "replace").strip()[:180]
                        sys.stderr.write(f"[sonix-ytm-bridge] WARNING: ffmpeg remux failed for {video_id}: {ferr}\n")
                        # Fall back to raw file if remux failed.
                        os.replace(raw_path, final_path)
                else:
                    os.replace(raw_path, final_path)

                entry = (final_path, out_mime, out_ext)
                with self._audio_cache_lock:
                    self._audio_cache[key] = entry
                    self._audio_cache.move_to_end(key)
                    self._audio_in_use[key] = self._audio_in_use.get(key, 0) + 1
                    self._evict_audio_cache_locked()
                return entry[0], entry[1], entry[2], key
        finally:
            self._release_audio_key_lock(key)

    def get_audio_file(self, video_id: str, fmt: str = "auto") -> Tuple[str, str, str]:
        """Backwards-compatible wrapper that returns (path, mime, ext) without holding a stream lease."""
        fpath, mime, ext, key = self.acquire_audio_file(video_id, fmt=fmt)
        self.release_audio_file(key)
        return fpath, mime, ext

    def resolve_stream(self, video_id: str, fmt: str = "auto") -> Dict[str, Any]:
        if not VIDEO_ID_RE.match(video_id):
            raise ValueError("invalid video id")
        if fmt not in ("auto", "m4a", "opus"):
            fmt = "auto"
        want_opus = fmt == "opus" and bool(self.ffmpeg_path)
        cache_key = f"{video_id}:{'opus' if want_opus else 'm4a'}"
        cached = self.stream_cache.get(cache_key)
        if cached:
            return cached

        if yt_dlp is None:
            raise RuntimeError("yt-dlp is not installed on bridge host")

        selector = (
            "251/bestaudio[ext=webm]/140/bestaudio"
            if want_opus
            else "140/bestaudio[ext=m4a]/bestaudio[acodec^=mp4a]/bestaudio"
        )
        opts: Dict[str, Any] = {
            "quiet": True,
            "no_warnings": True,
            "noplaylist": True,
            "format": selector,
            "extract_flat": False,
        }
        if self.cookies_file and os.path.isfile(self.cookies_file):
            opts["cookiefile"] = self.cookies_file

        url = f"https://music.youtube.com/watch?v={video_id}"
        with yt_dlp.YoutubeDL(opts) as ydl:
            info = ydl.extract_info(url, download=False)

        stream_url = str(info.get("url") or "")
        ext = str(info.get("ext") or "m4a").lower()
        if not stream_url:
            raise RuntimeError("could not resolve audio stream URL")

        needs_remux = want_opus and ext == "webm"
        result = {
            "url": stream_url,
            "ext": "ogg" if needs_remux else ext,
            "abr": int(info.get("abr") or 128),
            "needs_remux_ogg": needs_remux,
            "mime": "audio/ogg" if needs_remux else ("audio/mp4" if ext in ("m4a", "mp4") else "audio/mpeg"),
            "http_headers": dict(info.get("http_headers") or {}),
        }
        self.stream_cache.put(cache_key, result)
        return result


_MOCK_WAV = (
    b"RIFF$\x00\x00\x00WAVEfmt \x10\x00\x00\x00\x01\x00\x01\x00"
    b"D\xac\x00\x00\x88X\x01\x00\x02\x00\x10\x00data\x00\x00\x00\x00"
)
_MOCK_JPG = (
    b"\xff\xd8\xff\xe0\x00\x10JFIF\x00\x01\x01\x00\x00\x01\x00\x01\x00\x00"
    b"\xff\xdb\x00C\x00\x08\x06\x06\x07\x06\x05\x08\x07\x07\x07\t\t\x08\n\x0c"
    b"\x14\r\x0c\x0b\x0b\x0c\x19\x12\x13\x0f\x14\x1d\x1a\x1f\x1e\x1d\x1a\x1c"
    b"\x1c $.' \",#\x1c\x1c(7),01444\x1f'9=82<.342\xff\xc0\x00\x0b\x08\x00\x01"
    b"\x00\x01\x01\x01\x11\x00\xff\xc4\x00\x14\x00\x01\x00\x00\x00\x00\x00\x00"
    b"\x00\x00\x00\x00\x00\x00\x00\x00\x00\x08\xff\xc4\x00\x14\x10\x01\x00\x00"
    b"\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\xff\xda\x00\x08"
    b"\x01\x01\x00\x00?\x00\xbf\x00\xff\xd9"
)


def make_handler(state: BridgeState):
    class Handler(http.server.BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, fmt: str, *args: Any) -> None:
            sys.stderr.write(f"[sonix-ytm-bridge] {self.address_string()} - {fmt % args}\n")

        def _safe_write(self, data: bytes) -> bool:
            try:
                self.wfile.write(data)
                return True
            except (BrokenPipeError, ConnectionResetError, OSError):
                return False

        def _send_json(self, code: int, payload: Dict[str, Any], head_only: bool = False) -> None:
            raw = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(raw)))
            self.send_header("Connection", "close")
            self.end_headers()
            if not head_only:
                self._safe_write(raw)

        def _require_auth(self, path: str, qs: Optional[Dict[str, List[str]]] = None) -> bool:
            ip = self.client_address[0] if self.client_address else "?"
            if not state.rate_ok.allow(ip):
                self._send_json(429, {"ok": False, "error": "rate limit exceeded"})
                return False
            if path == "/health":
                return True
            qtok = (qs.get("token") or [""])[0] if qs else ""
            if state.check_bearer(self.headers.get("Authorization", ""), qtok):
                return True
            if not state.rate_auth_fail.allow(ip):
                self._send_json(429, {"ok": False, "error": "too many unauthorized requests"})
                return False
            self._send_json(401, {"ok": False, "error": "unauthorized"})
            return False

        def _dispatch_read(self, head_only: bool) -> None:
            parsed = urllib.parse.urlparse(self.path)
            path = parsed.path.rstrip("/") or "/"
            qs = urllib.parse.parse_qs(parsed.query)

            if not self._require_auth(path, qs):
                return

            try:
                if path == "/health":
                    self._send_json(200, state.health(), head_only=head_only)
                    return

                if path == "/home":
                    limit = int((qs.get("limit") or ["20"])[0])
                    self._send_json(200, state.get_home(limit=limit), head_only=head_only)
                    return

                if path == "/playlists":
                    self._send_json(200, state.get_playlists(), head_only=head_only)
                    return

                if path == "/playlist":
                    pid = (qs.get("id") or ["LM"])[0].strip()
                    if not BROWSE_ID_RE.match(pid):
                        self._send_json(400, {"ok": False, "error": "invalid playlist id"})
                        return
                    offset = int((qs.get("offset") or ["0"])[0])
                    limit = int((qs.get("limit") or ["30"])[0])
                    self._send_json(200, state.get_playlist_tracks(pid, offset=offset, limit=limit), head_only=head_only)
                    return

                if path == "/radio":
                    vid = (qs.get("id") or [""])[0].strip()
                    if not VIDEO_ID_RE.match(vid):
                        self._send_json(400, {"ok": False, "error": "invalid video id"})
                        return
                    limit = int((qs.get("limit") or ["25"])[0])
                    excl_raw = (qs.get("exclude") or [""])[0]
                    excl_set = {x.strip() for x in excl_raw.split(",") if VIDEO_ID_RE.match(x.strip())}
                    self._send_json(200, state.get_radio(vid, limit=limit, exclude=excl_set), head_only=head_only)
                    return

                if path == "/search":
                    q = (qs.get("q") or [""])[0]
                    stype = (qs.get("type") or ["songs"])[0]
                    limit = int((qs.get("limit") or ["20"])[0])
                    self._send_json(200, state.search(q, search_type=stype, limit=limit), head_only=head_only)
                    return

                if path.startswith("/stream/"):
                    vid = path[len("/stream/") :].strip()
                    if not VIDEO_ID_RE.match(vid):
                        self._send_json(400, {"ok": False, "error": "invalid video id"})
                        return
                    fmt = (qs.get("fmt") or ["auto"])[0]
                    self._handle_stream(vid, fmt, head_only=head_only)
                    return

                if path.startswith("/thumb/"):
                    vid = path[len("/thumb/") :].strip()
                    if not VIDEO_ID_RE.match(vid):
                        self._send_json(400, {"ok": False, "error": "invalid video id"})
                        return
                    px = int((qs.get("px") or ["240"])[0])
                    self._handle_thumb(vid, head_only=head_only, target_px=px)
                    return

                self._send_json(404, {"ok": False, "error": "not found"})
            except DownloadBusyError as exc:
                sys.stderr.write(f"[sonix-ytm-bridge] 503 {path}: {str(exc)[:140]}\n")
                self._send_json(503, {"ok": False, "error": str(exc)})
            except PermissionError as exc:
                sys.stderr.write(f"[sonix-ytm-bridge] 401 {path}: {str(exc)[:140]}\n")
                self._send_json(401, {"ok": False, "error": str(exc)})
            except ValueError as exc:
                sys.stderr.write(f"[sonix-ytm-bridge] 400 {path}: {str(exc)[:140]}\n")
                self._send_json(400, {"ok": False, "error": str(exc)})
            except Exception as exc:
                sys.stderr.write(f"[sonix-ytm-bridge] 502 {path}: {str(exc)[:180]}\n")
                self._send_json(502, {"ok": False, "error": str(exc)[:180]})

        def do_GET(self) -> None:  # noqa: N802
            self._dispatch_read(head_only=False)

        def do_HEAD(self) -> None:  # noqa: N802
            self._dispatch_read(head_only=True)

        def do_POST(self) -> None:  # noqa: N802
            parsed = urllib.parse.urlparse(self.path)
            path = parsed.path.rstrip("/") or "/"
            qs = urllib.parse.parse_qs(parsed.query)
            if not self._require_auth(path, qs):
                return
            try:
                if path == "/rate":
                    clen = min(4096, int(self.headers.get("Content-Length") or "0"))
                    body = self.rfile.read(clen) if clen > 0 else b"{}"
                    data = json.loads(body.decode("utf-8") or "{}")
                    vid = str(data.get("id") or "").strip()
                    liked = bool(data.get("like", True))
                    self._send_json(200, state.set_like(vid, liked))
                    return
                self._send_json(404, {"ok": False, "error": "not found"})
            except DownloadBusyError as exc:
                sys.stderr.write(f"[sonix-ytm-bridge] 503 {path}: {str(exc)[:140]}\n")
                self._send_json(503, {"ok": False, "error": str(exc)})
            except PermissionError as exc:
                sys.stderr.write(f"[sonix-ytm-bridge] 401 {path}: {str(exc)[:140]}\n")
                self._send_json(401, {"ok": False, "error": str(exc)})
            except ValueError as exc:
                sys.stderr.write(f"[sonix-ytm-bridge] 400 {path}: {str(exc)[:140]}\n")
                self._send_json(400, {"ok": False, "error": str(exc)})
            except Exception as exc:
                sys.stderr.write(f"[sonix-ytm-bridge] 502 {path}: {str(exc)[:180]}\n")
                self._send_json(502, {"ok": False, "error": str(exc)[:180]})

        def _handle_thumb(self, vid: str, head_only: bool = False, target_px: int = 240) -> None:
            px = max(64, min(240, int(target_px or 240)))
            cache_key = f"{vid}:{px}"
            if state.mock:
                raw = _MOCK_JPG
                ctype = "image/jpeg"
                etag = '"' + hashlib.md5(raw).hexdigest() + '"'
            else:
                cached = state.thumb_cache.get(cache_key)
                if cached:
                    raw, ctype, etag = cached
                else:
                    # Single-flight per key: 30 simultaneous requests for one cover run ffmpeg ONCE.
                    with state._thumb_key_lock(cache_key):
                        cached = state.thumb_cache.get(cache_key)
                        if cached:
                            raw, ctype, etag = cached
                        else:
                            url = f"https://i.ytimg.com/vi/{vid}/hqdefault.jpg"
                            req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"})
                            with urllib.request.urlopen(req, timeout=10) as resp:
                                raw = resp.read(256 * 1024)
                                ctype = resp.headers.get("Content-Type", "image/jpeg")
                            raw, ctype = state._resize_thumb(raw, px)
                            etag = state.thumb_cache.put(cache_key, raw, ctype)

            if self.headers.get("If-None-Match") == etag:
                self.send_response(304)
                self.send_header("ETag", etag)
                self.send_header("Connection", "close")
                self.end_headers()
                return

            self.send_response(200)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(raw)))
            self.send_header("ETag", etag)
            self.send_header("X-Sonix-Thumb-Px", str(px))
            self.send_header("Cache-Control", "max-age=86400")
            self.send_header("Connection", "close")
            self.end_headers()
            if not head_only:
                self._safe_write(raw)

        def _handle_stream(self, vid: str, fmt: str, head_only: bool = False) -> None:
            if state.mock:
                total = len(_MOCK_WAV)
                rhdr = self.headers.get("Range", "")
                if rhdr:
                    rng = _parse_range_header(rhdr, total)
                    if rng is None:
                        self.send_response(416)
                        self.send_header("Content-Range", f"bytes */{total}")
                        self.send_header("Connection", "close")
                        self.end_headers()
                        return
                    start, end = rng
                    slice_bytes = _MOCK_WAV[start : end + 1]
                    self.send_response(206)
                    self.send_header("Content-Type", "audio/wav")
                    self.send_header("Accept-Ranges", "bytes")
                    self.send_header("Content-Range", f"bytes {start}-{end}/{total}")
                    self.send_header("Content-Length", str(len(slice_bytes)))
                    self.send_header("X-Sonix-Ext", "wav")
                    self.send_header("Connection", "close")
                    self.end_headers()
                    if not head_only:
                        self._safe_write(slice_bytes)
                    return

                self.send_response(200)
                self.send_header("Content-Type", "audio/wav")
                self.send_header("Accept-Ranges", "bytes")
                self.send_header("Content-Length", str(total))
                self.send_header("X-Sonix-Ext", "wav")
                self.send_header("Connection", "close")
                self.end_headers()
                if not head_only:
                    self._safe_write(_MOCK_WAV)
                return

            fpath, ctype, ext, cache_key = state.acquire_audio_file(vid, fmt=fmt)
            try:
                total = os.path.getsize(fpath)
                rhdr = self.headers.get("Range", "")
                if rhdr:
                    rng = _parse_range_header(rhdr, total)
                    if rng is None:
                        self.send_response(416)
                        self.send_header("Content-Range", f"bytes */{total}")
                        self.send_header("Connection", "close")
                        self.end_headers()
                        return
                    start, end = rng
                    length = end - start + 1
                    self.send_response(206)
                    self.send_header("Content-Type", ctype)
                    self.send_header("Accept-Ranges", "bytes")
                    self.send_header("Content-Range", f"bytes {start}-{end}/{total}")
                    self.send_header("Content-Length", str(length))
                    self.send_header("X-Sonix-Ext", ext)
                    self.send_header("Connection", "close")
                    self.end_headers()
                    if not head_only:
                        with open(fpath, "rb") as af:
                            af.seek(start)
                            left = length
                            while left > 0:
                                chunk = af.read(min(32768, left))
                                if not chunk:
                                    break
                                if not self._safe_write(chunk):
                                    break
                                left -= len(chunk)
                    return

                self.send_response(200)
                self.send_header("Content-Type", ctype)
                self.send_header("Accept-Ranges", "bytes")
                self.send_header("Content-Length", str(total))
                self.send_header("X-Sonix-Ext", ext)
                self.send_header("Connection", "close")
                self.end_headers()
                if not head_only:
                    with open(fpath, "rb") as af:
                        while True:
                            chunk = af.read(32768)
                            if not chunk:
                                break
                            if not self._safe_write(chunk):
                                break
            finally:
                state.release_audio_file(cache_key)

    return Handler


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="SonixBridge-YTM companion server for SONIX Player")
    parser.add_argument("--host", default=os.environ.get("SONIX_YTM_HOST", "0.0.0.0"))
    parser.add_argument("--port", type=int, default=int(os.environ.get("SONIX_YTM_PORT", "8765")))
    parser.add_argument("--auth", default=os.environ.get("SONIX_YTM_AUTH", "oauth.json"))
    parser.add_argument("--oauth-client", default=os.environ.get("SONIX_YTM_OAUTH_CLIENT", ""))
    parser.add_argument("--cookies", default=os.environ.get("SONIX_YTM_COOKIES", ""))
    parser.add_argument("--token", default=os.environ.get("SONIX_YTM_TOKEN", ""))
    parser.add_argument("--require-token", action="store_true", help="Refuse to start without a Bearer token")
    parser.add_argument("--mock", action="store_true", default=os.environ.get("SONIX_YTM_MOCK") == "1")
    parser.add_argument("--self-check", action="store_true", help="Print health JSON and exit")
    args = parser.parse_args(argv)

    if args.require_token and not args.token.strip():
        sys.stderr.write("[sonix-ytm-bridge] ERROR: --require-token set but no token provided.\n")
        return 2

    state = BridgeState(
        auth_file=args.auth,
        bearer_token=args.token,
        mock=args.mock,
        cookies_file=args.cookies,
        oauth_client_file=args.oauth_client,
    )
    if args.self_check:
        print(json.dumps(state.health(), indent=2))
        return 0

    server = ReuseHTTPServer((args.host, args.port), make_handler(state))
    print(
        f"SonixBridge-YTM v{VERSION} listening on http://{args.host}:{args.port} "
        f"(auth={state.authenticated}, mock={state.mock}, ffmpeg={bool(state.ffmpeg_path)}, "
        f"token={'on' if state.bearer_token else 'off'})",
        flush=True,
    )
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nShutting down SonixBridge-YTM...", flush=True)
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
