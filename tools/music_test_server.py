#!/usr/bin/env python3
"""music_test_server.py — v7.3 Müzik Merkezi testi için yerel ICY radyo sunucusu (yalnızca 127.0.0.1).
Verilen MP3'ü döngüde, Icecast gibi icy-metaint ile yayınlar. İlk 3 sn başlık "PPL Test - Ilk Sarki", sonra
"PPL Test - Ikinci Sarki". Kullanım: music_test_server.py <dosya.mp3> <port>"""
import http.server, sys, time

METAINT = 8192
MP3 = open(sys.argv[1], "rb").read()
PORT = int(sys.argv[2])


def meta(title):
    m = ("StreamTitle='%s';" % title).encode()
    n = (len(m) + 15) // 16
    return bytes([n]) + m.ljust(n * 16, b"\0")


class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"

    def log_message(self, *a):
        pass

    def do_GET(self):
        if self.path != "/stream":
            self.send_error(404)
            return
        icy = self.headers.get("Icy-MetaData") == "1"
        self.send_response(200)
        self.send_header("Content-Type", "audio/mpeg")
        if icy:
            self.send_header("icy-metaint", str(METAINT))
        self.end_headers()
        t0, pos = time.time(), 0
        try:
            while True:
                chunk = bytearray()
                while len(chunk) < METAINT:
                    k = min(METAINT - len(chunk), len(MP3) - pos)
                    chunk += MP3[pos:pos + k]
                    pos = (pos + k) % len(MP3)
                self.wfile.write(chunk)
                if icy:
                    self.wfile.write(meta("PPL Test - " + ("Ilk Sarki" if time.time() - t0 < 3 else "Ikinci Sarki")))
                time.sleep(0.2)  # ~40 KB/s: 128 kbps'nin üstünde, kuyruk dolunca TCP bekletir
        except (BrokenPipeError, ConnectionResetError):
            pass


http.server.ThreadingHTTPServer(("127.0.0.1", PORT), H).serve_forever()
