#!/usr/bin/env python3
"""spotify_fake_server.py — v7.6 Spotify Connect testi için yerel sahte Spotify (yalnızca 127.0.0.1).
accounts.spotify.com (/authorize, /api/token; PKCE S256 doğrulaması) ve api.spotify.com/v1 (/me/player...) taklidi.
/authorize tarayıcıya yönlendirme yerine 200 + gövdede geri dönüş adresini verir (testteki "tarayıcı" onu çağırır).
Kullanım: spotify_fake_server.py <port>"""
import base64, hashlib, http.server, json, secrets, sys, time, urllib.parse

PORT = int(sys.argv[1])
CLIENT = "0123456789abcdef0123456789abcdef"
codes = {}      # code -> (challenge, redirect)
access = {}     # token -> expires
refresh = set()
kill_next_access = {"on": False}
TRACKS = [("spotify:track:1", "Ilk Sarki", [{"name": "PPL"}], "Album A", 200000),
          ("spotify:track:2", "Ikinci Sarki", [{"name": "PPL"}, {"name": "Konuk"}], "Album B", 180000)]
state = {"has": False, "playing": False, "track": 0, "progress": 0, "shuffle": False, "repeat": "off",
         "device": None, "volume": 50}
DEVICES = [{"id": "pc1", "name": "OYUN-PC", "type": "Computer", "is_restricted": False, "supports_volume": True},
           {"id": "tel1", "name": "Telefon", "type": "Smartphone", "is_restricted": False, "supports_volume": False}]
log = []


class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def send(self, code, obj=None, raw=None):
        body = b"" if obj is None and raw is None else (raw if raw is not None else json.dumps(obj).encode())
        self.send_response(code)
        if body:
            self.send_header("Content-Type", "application/json" if raw is None else "text/plain")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        if body:
            self.wfile.write(body)

    def body(self):
        n = int(self.headers.get("Content-Length") or 0)
        return self.rfile.read(n).decode() if n else ""

    def authed(self):
        h = self.headers.get("Authorization", "")
        t = h[7:] if h.startswith("Bearer ") else ""
        if kill_next_access["on"] and t in access:
            kill_next_access["on"] = False
            del access[t]
        if t not in access or access[t] < time.time():
            self.send(401, {"error": {"status": 401, "message": "The access token expired"}})
            return False
        return True

    def do_GET(self):
        u = urllib.parse.urlparse(self.path)
        q = dict(urllib.parse.parse_qsl(u.query))
        if u.path == "/authorize":
            ok = (q.get("client_id") == CLIENT and q.get("response_type") == "code" and q.get("code_challenge_method") == "S256"
                  and q.get("redirect_uri", "").startswith("http://127.0.0.1:") and q.get("redirect_uri", "").endswith("/callback")
                  and "user-modify-playback-state" in q.get("scope", ""))
            if not ok:
                return self.send(400, raw=b"bad authorize request")
            code = secrets.token_hex(8)
            codes[code] = (q["code_challenge"], q["redirect_uri"])
            target = q["redirect_uri"] + "?" + urllib.parse.urlencode({"code": code, "state": q["state"]})
            return self.send(200, raw=target.encode())
        if u.path == "/v1/me/player":
            if not self.authed():
                return
            log.append("GET player")
            if not state["has"]:
                return self.send(204)
            uri, name, artists, album, dur = TRACKS[state["track"]]
            dev = dict(next(d for d in DEVICES if d["id"] == state["device"]))
            dev["is_active"] = True
            dev["volume_percent"] = state["volume"] if dev["supports_volume"] else None
            return self.send(200, {"is_playing": state["playing"], "shuffle_state": state["shuffle"], "repeat_state": state["repeat"],
                                   "progress_ms": state["progress"], "currently_playing_type": "track", "device": dev,
                                   "item": {"type": "track", "uri": uri, "name": name, "duration_ms": dur, "artists": artists,
                                            "album": {"name": album}}})
        if u.path == "/v1/me/player/devices":
            if not self.authed():
                return
            out = []
            for d in DEVICES:
                x = dict(d)
                x["is_active"] = state["has"] and state["device"] == d["id"]
                x["volume_percent"] = state["volume"] if d["supports_volume"] else None
                out.append(x)
            return self.send(200, {"devices": out})
        if u.path == "/reset":  # her test çalıştırması temiz durumla başlar
            state.update(has=False, playing=False, track=0, progress=0, shuffle=False, repeat="off", device=None, volume=50)
            log.clear()
            return self.send(200, raw=b"ok")
        if u.path == "/kill":  # bir sonraki istekte erişim belirteci düşsün (401 -> yenile -> yeniden dene)
            kill_next_access["on"] = True
            return self.send(200, raw=b"ok")
        if u.path == "/log":
            return self.send(200, log)
        self.send(404, {"error": {"status": 404, "message": "not found"}})

    def do_POST(self):
        u = urllib.parse.urlparse(self.path)
        b = self.body()
        if u.path == "/api/token":
            f = dict(urllib.parse.parse_qsl(b))
            if f.get("client_id") != CLIENT:
                return self.send(400, {"error": "invalid_client"})
            if f.get("grant_type") == "authorization_code":
                c = codes.pop(f.get("code", ""), None)
                if not c:
                    return self.send(400, {"error": "invalid_grant", "error_description": "Invalid authorization code"})
                ch = base64.urlsafe_b64encode(hashlib.sha256(f.get("code_verifier", "").encode()).digest()).rstrip(b"=").decode()
                if ch != c[0] or f.get("redirect_uri") != c[1]:
                    return self.send(400, {"error": "invalid_grant", "error_description": "code_verifier/redirect mismatch"})
                r = secrets.token_hex(8)
                refresh.add(r)
            elif f.get("grant_type") == "refresh_token":
                if f.get("refresh_token") not in refresh:
                    return self.send(400, {"error": "invalid_grant", "error_description": "Refresh token revoked"})
                r = None  # Spotify yenilemede bazen yeni refresh token vermez
                log.append("refresh")
            else:
                return self.send(400, {"error": "unsupported_grant_type"})
            a = secrets.token_hex(8)
            access[a] = time.time() + 3600
            out = {"access_token": a, "token_type": "Bearer", "expires_in": 3600, "scope": "x"}
            if r:
                out["refresh_token"] = r
            return self.send(200, out)
        if not self.authed():
            return
        if u.path in ("/v1/me/player/next", "/v1/me/player/previous"):
            if not state["has"]:
                return self.send(404, {"error": {"status": 404, "message": "Player command failed: No active device found", "reason": "NO_ACTIVE_DEVICE"}})
            state["track"] = (state["track"] + 1) % 2
            state["progress"] = 0
            log.append(u.path)
            return self.send(204)
        self.send(404, {"error": {"status": 404, "message": "not found"}})

    def do_PUT(self):
        u = urllib.parse.urlparse(self.path)
        q = dict(urllib.parse.parse_qsl(u.query))
        b = self.body()
        if not self.authed():
            return
        log.append("PUT " + u.path + ("?" + u.query if u.query else "") + (" " + b if b else ""))
        if u.path == "/v1/me/player" and b:
            ids = json.loads(b).get("device_ids", [])
            if not ids or ids[0] not in [d["id"] for d in DEVICES]:
                return self.send(404, {"error": {"status": 404, "message": "Device not found"}})
            state.update(has=True, device=ids[0], playing=bool(json.loads(b).get("play")))
            return self.send(204)
        if not state["has"]:
            return self.send(404, {"error": {"status": 404, "message": "Player command failed: No active device found", "reason": "NO_ACTIVE_DEVICE"}})
        if u.path == "/v1/me/player/play":
            state["playing"] = True
        elif u.path == "/v1/me/player/pause":
            state["playing"] = False
        elif u.path == "/v1/me/player/volume":
            state["volume"] = int(q["volume_percent"])
        elif u.path == "/v1/me/player/shuffle":
            state["shuffle"] = q["state"] == "true"
        elif u.path == "/v1/me/player/repeat":
            state["repeat"] = q["state"]
        elif u.path == "/v1/me/player/seek":
            if q["position_ms"] == "66600":
                return self.send(403, {"error": {"status": 403, "message": "Player command failed: Premium required", "reason": "PREMIUM_REQUIRED"}})
            state["progress"] = int(q["position_ms"])
        else:
            return self.send(404, {"error": {"status": 404, "message": "not found"}})
        self.send(204)


http.server.ThreadingHTTPServer(("127.0.0.1", PORT), H).serve_forever()
