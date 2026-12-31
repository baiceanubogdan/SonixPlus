#!/usr/bin/env python3
"""Comprehensive automated verification suite for SonixBridge-YTM v1.1.2."""

import http.client
import json
import threading
import unittest
import urllib.error
import urllib.request

import bridge

_NO_PROXY_OPENER = urllib.request.build_opener(urllib.request.ProxyHandler({}))


class BridgeTestCase(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.state = bridge.BridgeState(mock=True, bearer_token="secret123")
        cls.server = bridge.ReuseHTTPServer(("127.0.0.1", 0), bridge.make_handler(cls.state))
        cls.port = cls.server.server_address[1]
        cls.base = f"http://127.0.0.1:{cls.port}"
        cls.thread = threading.Thread(target=cls.server.serve_forever, daemon=True)
        cls.thread.start()

    @classmethod
    def tearDownClass(cls) -> None:
        cls.server.shutdown()
        cls.server.server_close()

    def _get(self, path: str, auth: bool = True, extra_headers=None):
        headers = {"Authorization": "Bearer secret123"} if auth else {}
        if extra_headers:
            headers.update(extra_headers)
        req = urllib.request.Request(self.base + path, headers=headers)
        with _NO_PROXY_OPENER.open(req, timeout=5) as resp:
            return resp.status, dict(resp.headers), resp.read()

    def _head(self, path: str, auth: bool = True):
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
        headers = {"Authorization": "Bearer secret123"} if auth else {}
        conn.request("HEAD", path, headers=headers)
        resp = conn.getresponse()
        resp.read()
        hdrs = dict(resp.getheaders())
        conn.close()
        return resp.status, hdrs

    def _post(self, path: str, payload: dict, auth: bool = True):
        headers = {"Content-Type": "application/json"}
        if auth:
            headers["Authorization"] = "Bearer secret123"
        data = json.dumps(payload).encode("utf-8")
        req = urllib.request.Request(self.base + path, data=data, headers=headers, method="POST")
        with _NO_PROXY_OPENER.open(req, timeout=5) as resp:
            return resp.status, json.loads(resp.read().decode("utf-8"))

    def test_health_open_and_metadata(self) -> None:
        status, _, body = self._get("/health", auth=False)
        self.assertEqual(status, 200)
        data = json.loads(body.decode("utf-8"))
        self.assertTrue(data["ok"])
        self.assertTrue(data["token_required"])
        self.assertEqual(data["version"], bridge.VERSION)
        self.assertEqual(data["default_fmt"], "m4a")

    def test_bearer_header_and_query_token(self) -> None:
        with self.assertRaises(urllib.error.HTTPError) as ctx:
            self._get("/home", auth=False)
        self.assertEqual(ctx.exception.code, 401)
        status, _, _ = self._get("/home?limit=1&token=secret123", auth=False)
        self.assertEqual(status, 200)

    def test_home_compact_schema(self) -> None:
        status, _, body = self._get("/home?limit=3")
        self.assertEqual(status, 200)
        data = json.loads(body.decode("utf-8"))
        self.assertEqual(len(data["items"]), 3)
        for key in ("id", "title", "artist", "album", "duration", "liked"):
            self.assertIn(key, data["items"][0])

    def test_playlists_and_pagination(self) -> None:
        _, _, body = self._get("/playlists")
        pls = json.loads(body.decode("utf-8"))
        self.assertEqual(pls["items"][0]["id"], "LM")
        _, _, pbody = self._get("/playlist?id=LM&offset=0&limit=2")
        page = json.loads(pbody.decode("utf-8"))
        self.assertEqual(len(page["items"]), 2)
        self.assertTrue(page["more"])

    def test_radio_search_and_like(self) -> None:
        _, _, rbody = self._get("/radio?id=dQw4w9WgXcQ&limit=4")
        self.assertEqual(len(json.loads(rbody.decode("utf-8"))["items"]), 4)
        _, _, ebody = self._get("/radio?id=dQw4w9WgXcQ&limit=5&exclude=dQw4w9WgXcQ,kJQP7kiw5Fk")
        eids = {x["id"] for x in json.loads(ebody.decode("utf-8"))["items"]}
        self.assertNotIn("dQw4w9WgXcQ", eids)
        self.assertNotIn("kJQP7kiw5Fk", eids)
        _, _, sbody = self._get("/search?q=Midnight&type=songs&limit=5")
        self.assertGreaterEqual(len(json.loads(sbody.decode("utf-8"))["items"]), 1)
        status, r1 = self._post("/rate", {"id": "kJQP7kiw5Fk", "like": True})
        self.assertEqual(status, 200)
        self.assertTrue(r1["liked"])
        status, r2 = self._post("/rate", {"id": "kJQP7kiw5Fk", "like": False})
        self.assertFalse(r2["liked"])

    def test_stream_range_and_head(self) -> None:
        status, hdrs, body = self._get("/stream/dQw4w9WgXcQ?fmt=m4a")
        self.assertEqual(status, 200)
        self.assertTrue(body.startswith(b"RIFF"))
        self.assertEqual(hdrs.get("Accept-Ranges"), "bytes")

        # Partial Range 206
        status, rhdrs, rbody = self._get("/stream/dQw4w9WgXcQ?fmt=m4a", extra_headers={"Range": "bytes=0-11"})
        self.assertEqual(status, 206)
        self.assertEqual(len(rbody), 12)
        self.assertTrue(rbody.startswith(b"RIFF"))
        self.assertIn("bytes 0-11/", rhdrs.get("Content-Range", ""))

        # Invalid Range 416
        with self.assertRaises(urllib.error.HTTPError) as ctx:
            self._get("/stream/dQw4w9WgXcQ?fmt=m4a", extra_headers={"Range": "bytes=9999-10000"})
        self.assertEqual(ctx.exception.code, 416)

        # HEAD support
        hstatus, hhdrs = self._head("/stream/dQw4w9WgXcQ?fmt=m4a")
        self.assertEqual(hstatus, 200)
        self.assertEqual(hhdrs.get("X-Sonix-Ext"), "wav")

    def test_thumb_etag_304(self) -> None:
        status, hdrs, body = self._get("/thumb/dQw4w9WgXcQ")
        self.assertEqual(status, 200)
        self.assertTrue(body.startswith(b"\xff\xd8"))
        etag = hdrs.get("ETag")
        self.assertTrue(etag)

        # Conditional GET -> 304 Not Modified (saves Wi-Fi & battery on DAP!)
        with self.assertRaises(urllib.error.HTTPError) as ctx:
            self._get("/thumb/dQw4w9WgXcQ", extra_headers={"If-None-Match": etag})
        self.assertEqual(ctx.exception.code, 304)

    def test_invalid_ids_rejected(self) -> None:
        for bad in ("/stream/../etc/passwd", "/radio?id=bad!", "/playlist?id=a;b", "/thumb/x"):
            with self.assertRaises(urllib.error.HTTPError) as ctx:
                self._get(bad)
            self.assertIn(ctx.exception.code, (400, 404))

    def test_thumb_px_clamped_and_limit_capped(self) -> None:
        status, hdrs, body = self._get("/thumb/dQw4w9WgXcQ?px=9999")
        self.assertEqual(status, 200)
        self.assertEqual(hdrs.get("X-Sonix-Thumb-Px"), "240")
        self.assertLessEqual(len(body), 64 * 1024)

        status, hdrs2, _ = self._get("/thumb/dQw4w9WgXcQ?px=16")
        self.assertEqual(status, 200)
        self.assertEqual(hdrs2.get("X-Sonix-Thumb-Px"), "64")

        # Hard cap prevents huge JSON payloads from OOMing 64 MB DAP
        _, _, hbody = self._get("/home?limit=500")
        self.assertLessEqual(len(json.loads(hbody.decode("utf-8"))["items"]), 30)
        self.assertLessEqual(len(hbody), 16 * 1024)

    def test_require_token_flag_and_rate_limit(self) -> None:
        # --require-token must refuse to start without a token
        rc = bridge.main(["--require-token", "--token", ""])
        self.assertEqual(rc, 2)

        # Fresh server instance to test 401 brute-force rate limit (429 after 20 hits)
        st = bridge.BridgeState(mock=True, bearer_token="strongtok")
        srv = bridge.ReuseHTTPServer(("127.0.0.1", 0), bridge.make_handler(st))
        p = srv.server_address[1]
        th = threading.Thread(target=srv.serve_forever, daemon=True)
        th.start()
        try:
            codes = []
            for _ in range(25):
                try:
                    _NO_PROXY_OPENER.open(f"http://127.0.0.1:{p}/home", timeout=3)
                except urllib.error.HTTPError as e:
                    codes.append(e.code)
            self.assertIn(401, codes)
            self.assertIn(429, codes)
        finally:
            srv.shutdown()
            srv.server_close()

    def test_aborted_range_connections_survive(self) -> None:
        # Simulate 10 rapid track skips dropping sockets mid-transfer on Range 206
        for _ in range(10):
            conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=3)
            conn.request(
                "GET",
                "/stream/dQw4w9WgXcQ?fmt=m4a",
                headers={"Authorization": "Bearer secret123", "Range": "bytes=0-31"},
            )
            resp = conn.getresponse()
            self.assertEqual(resp.status, 206)
            _ = resp.read(4)  # abruptly drop socket after 4 bytes
            conn.close()
        # Server must remain completely healthy after aborted transfers
        status, _, body = self._get("/health", auth=False)
        self.assertEqual(status, 200)
        self.assertTrue(json.loads(body.decode("utf-8"))["ok"])

    def test_expired_auth_returns_401_not_502(self) -> None:
        class ExpiredYTM:
            def get_liked_songs(self, limit=100):
                raise KeyError(
                    "Unable to find 'twoColumnBrowseResultsRenderer' ... 'Sign in to listen to your liked tracks'"
                )

            def get_library_playlists(self, limit=50):
                raise KeyError("Please sign in to view your library")

        st = bridge.BridgeState(mock=True, bearer_token="tok")
        st.mock = False
        st.authenticated = True
        st._ytm = ExpiredYTM()
        srv = bridge.ReuseHTTPServer(("127.0.0.1", 0), bridge.make_handler(st))
        p = srv.server_address[1]
        th = threading.Thread(target=srv.serve_forever, daemon=True)
        th.start()
        try:
            req = urllib.request.Request(
                f"http://127.0.0.1:{p}/playlist?id=LM&limit=10",
                headers={"Authorization": "Bearer tok"},
            )
            with self.assertRaises(urllib.error.HTTPError) as ctx:
                _NO_PROXY_OPENER.open(req, timeout=3)
            self.assertEqual(ctx.exception.code, 401)
            self.assertFalse(st.authenticated)

            # /health must now accurately report auth=False
            with _NO_PROXY_OPENER.open(f"http://127.0.0.1:{p}/health", timeout=3) as resp:
                h = json.loads(resp.read().decode("utf-8"))
                self.assertFalse(h["auth"])
                self.assertIn("session expired", h["auth_error"].lower())

            # /playlists must also return 401 instead of a fake LM entry
            req2 = urllib.request.Request(
                f"http://127.0.0.1:{p}/playlists",
                headers={"Authorization": "Bearer tok"},
            )
            with self.assertRaises(urllib.error.HTTPError) as ctx2:
                _NO_PROXY_OPENER.open(req2, timeout=3)
            self.assertEqual(ctx2.exception.code, 401)
        finally:
            srv.shutdown()
            srv.server_close()

    def test_home_filters_live_and_prioritizes_atv(self) -> None:
        class FakeHomeYTM:
            def get_home(self, limit=6):
                return [
                    {
                        "title": "Listen together",
                        "contents": [
                            {"videoId": "1fz60gNnSdU", "title": "Live TV", "artists": [{"name": "Band"}]}
                        ],
                    },
                    {
                        "title": "Covers and remixes",
                        "contents": [
                            {
                                "videoId": "vidOMV00001",
                                "title": "Video Clip",
                                "artists": [{"name": "Artist"}],
                                "videoType": "MUSIC_VIDEO_TYPE_OMV",
                            },
                            {
                                "videoId": "vidATV00001",
                                "title": "Official Audio",
                                "artists": [{"name": "Artist"}],
                                "videoType": "MUSIC_VIDEO_TYPE_ATV",
                            },
                        ],
                    },
                ]

        st = bridge.BridgeState(mock=True)
        st.mock = False
        st._ytm = FakeHomeYTM()
        res = st.get_home(10)
        ids = [x["id"] for x in res["items"]]
        self.assertNotIn("1fz60gNnSdU", ids)
        self.assertEqual(ids[0], "vidATV00001")
        self.assertIn("vidOMV00001", ids)

    def test_oauth_credentials_loading_and_refresh_no_churn(self) -> None:
        import os
        import tempfile
        import time
        from unittest import mock

        with tempfile.TemporaryDirectory() as td:
            oauth_path = os.path.join(td, "oauth.json")
            client_path = os.path.join(td, "oauth_client.json")
            tok_data = {
                "scope": "https://www.googleapis.com/auth/youtube",
                "token_type": "Bearer",
                "access_token": "acc_1",
                "refresh_token": "ref_same",
                "expires_at": int(time.time()) + 3600,
                "expires_in": 3600,
            }
            with open(oauth_path, "w", encoding="utf-8") as f:
                json.dump(tok_data, f)

            # Without oauth_client.json -> clear error, no crash (even without ytmusicapi installed).
            with mock.patch.object(bridge, "YTMusic", return_value=object()), mock.patch.object(
                bridge, "OAuthCredentials"
            ):
                st_missing = bridge.BridgeState(auth_file=oauth_path)
            self.assertFalse(st_missing.authenticated)
            self.assertIn("oauth_client.json", st_missing.auth_error)

            # Google Cloud downloaded "installed" format works automatically.
            with open(client_path, "w", encoding="utf-8") as f:
                json.dump({"installed": {"client_id": "cid123", "client_secret": "csec456"}}, f)

            fake_ytm = object()
            with mock.patch.object(bridge, "YTMusic", return_value=fake_ytm) as m_ytm, mock.patch.object(
                bridge, "OAuthCredentials"
            ) as m_creds:
                st = bridge.BridgeState(auth_file=oauth_path)
                self.assertTrue(st.authenticated)
                self.assertEqual(st.auth_mode, "oauth")
                self.assertEqual(st.health()["auth_mode"], "oauth")
                m_creds.assert_called_once_with(client_id="cid123", client_secret="csec456")
                self.assertEqual(m_ytm.call_count, 1)

                # Simulate RefreshingToken rewriting oauth.json with updated access_token
                # but the SAME refresh_token -> must NOT tear down/recreate YTMusic.
                tok_data["access_token"] = "acc_2"
                with open(oauth_path, "w", encoding="utf-8") as f:
                    json.dump(tok_data, f)
                os.utime(oauth_path, (time.time() + 10, time.time() + 10))
                st._reload_auth_if_changed()
                self.assertEqual(m_ytm.call_count, 1)

                # Brand-new refresh_token (user re-authed) -> MUST reload YTMusic.
                tok_data["refresh_token"] = "ref_new"
                with open(oauth_path, "w", encoding="utf-8") as f:
                    json.dump(tok_data, f)
                os.utime(oauth_path, (time.time() + 20, time.time() + 20))
                st._reload_auth_if_changed()
                self.assertEqual(m_ytm.call_count, 2)

    def test_radio_filters_unplayable_live_and_long_tracks(self) -> None:
        class FakeRadioYTM:
            def get_watch_playlist(self, videoId, limit=25, radio=True):
                return {
                    "tracks": [
                        {"videoId": "liveTrack01", "title": "Live Radio", "isLive": True},
                        {"videoId": "unavailTrk1", "title": "Unavailable", "isAvailable": False},
                        {"videoId": "tooLongTrk1", "title": "2h Mix", "duration": "120:00"},
                        {"videoId": "goodTrack01", "title": "Good Song", "duration": "3:15"},
                    ]
                }

        st = bridge.BridgeState(mock=True)
        st.mock = False
        st._ytm = FakeRadioYTM()
        res = st.get_radio("dQw4w9WgXcQ", limit=10)
        ids = [x["id"] for x in res["items"]]
        self.assertEqual(ids, ["goodTrack01"])

    def test_audio_cache_eviction_skips_active_streams(self) -> None:
        import os

        st = bridge.BridgeState(mock=True, audio_cache_max=2)
        p1 = os.path.join(st._audio_dir, "trk1.m4a")
        p2 = os.path.join(st._audio_dir, "trk2.m4a")
        p3 = os.path.join(st._audio_dir, "trk3.m4a")
        for p in (p1, p2, p3):
            with open(p, "wb") as f:
                f.write(b"x" * 2048)

        with st._audio_cache_lock:
            st._audio_cache["trk1:m4a"] = (p1, "audio/mp4", "m4a")
            st._audio_cache["trk2:m4a"] = (p2, "audio/mp4", "m4a")
            st._audio_in_use["trk1:m4a"] = 1
            st._audio_cache["trk3:m4a"] = (p3, "audio/mp4", "m4a")
            st._evict_audio_cache_locked()

        # trk1 is leased by an active stream so trk2 must be evicted instead!
        self.assertTrue(os.path.isfile(p1))
        self.assertFalse(os.path.isfile(p2))
        self.assertTrue(os.path.isfile(p3))

        # Lease trk3 too while trk4 is added -> cache exceeds max (3 > 2), so trk1
        # cannot be evicted until its stream lease is released.
        p4 = os.path.join(st._audio_dir, "trk4.m4a")
        with open(p4, "wb") as f:
            f.write(b"y" * 2048)
        with st._audio_cache_lock:
            st._audio_in_use["trk3:m4a"] = 1
            st._audio_cache["trk4:m4a"] = (p4, "audio/mp4", "m4a")
            st._audio_in_use["trk4:m4a"] = 1
            st._evict_audio_cache_locked()
        self.assertTrue(os.path.isfile(p1))

        st.release_audio_file("trk1:m4a")
        self.assertFalse(os.path.isfile(p1))

    def test_download_concurrency_limit_returns_503(self) -> None:
        from unittest import mock

        st = bridge.BridgeState(mock=True, bearer_token="tok", max_downloads=1, download_wait_secs=0.05)
        st.mock = False
        st.ffmpeg_path = ""
        entered = threading.Event()
        release = threading.Event()

        def fake_dl(vid, raw_path, sel, fb):
            entered.set()
            release.wait(timeout=2)
            with open(raw_path, "wb") as f:
                f.write(b"a" * 2048)

        srv = bridge.ReuseHTTPServer(("127.0.0.1", 0), bridge.make_handler(st))
        p = srv.server_address[1]
        th = threading.Thread(target=srv.serve_forever, daemon=True)
        th.start()
        try:
            with mock.patch.object(st, "_download_audio_ytdlp", side_effect=bridge.DownloadBusyError("busy")):
                req = urllib.request.Request(
                    f"http://127.0.0.1:{p}/stream/dQw4w9WgXcQ?fmt=m4a",
                    headers={"Authorization": "Bearer tok"},
                )
                with self.assertRaises(urllib.error.HTTPError) as ctx:
                    _NO_PROXY_OPENER.open(req, timeout=3)
                self.assertEqual(ctx.exception.code, 503)

            # Verify semaphore actually rejects when saturated.
            self.assertTrue(st.download_sem.acquire(timeout=0.1))
            try:
                with mock.patch.object(bridge, "yt_dlp", object()):
                    with self.assertRaises(bridge.DownloadBusyError):
                        st._download_audio_ytdlp("dQw4w9WgXcQ", "/tmp/unused.m4a", "140", "bestaudio")
            finally:
                st.download_sem.release()
        finally:
            release.set()
            srv.shutdown()
            srv.server_close()

    def test_audio_key_lock_refcounted(self) -> None:
        st = bridge.BridgeState(mock=True)
        lk1 = st._audio_key_lock("abc:m4a")
        lk2 = st._audio_key_lock("abc:m4a")
        self.assertIs(lk1, lk2)
        st._release_audio_key_lock("abc:m4a")
        self.assertIn("abc:m4a", st._audio_inflight)
        st._release_audio_key_lock("abc:m4a")
        self.assertNotIn("abc:m4a", st._audio_inflight)


if __name__ == "__main__":
    unittest.main(verbosity=2)
