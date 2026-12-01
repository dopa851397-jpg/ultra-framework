#!/usr/bin/env python3
# Ultra net اختبارات — خادم اختبار محلي: HTTP + HTTPS + WS + WSS على 127.0.0.1 بمنافذ عشوائية.
# يولّد CA + شهادات خادم (localhost + 127.0.0.1 SAN + شهادة باسم مضيف خاطئ للاختبار السلبي).
# يطبع سطر PORTS واحدًا على stdout ثم يخدم حتى يُقتل. stdout هو قناة الاكتشاف للاختبار.
import base64
import hashlib
import json
import os
import secrets
import socket
import ssl
import struct
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

TMP = sys.argv[1]
CA = os.path.join(TMP, "ca.pem")
CA_KEY = os.path.join(TMP, "ca.key")
SRV = os.path.join(TMP, "server.pem")       # CN=localhost, SAN: DNS:localhost, IP:127.0.0.1
SRV_KEY = os.path.join(TMP, "server.key")
WRONG = os.path.join(TMP, "wrong.pem")      # CN=wrong.example.com — للتحقق من فشل اسم المضيف
WRONG_KEY = os.path.join(TMP, "wrong.key")

def openssl(*args):
    subprocess.run(["openssl", *args], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

# CA ذاتية التوقيع ثم شهادات خادم موقعة منها (سلسلة حقيقية، قابلة للتحقق)
openssl("req", "-x509", "-newkey", "rsa:2048", "-keyout", CA_KEY, "-out", CA,
        "-days", "2", "-nodes", "-subj", "/CN=UltraTestCA")
for name, subj, san, key, crt in [
    ("server", "/CN=localhost", "DNS:localhost,IP:127.0.0.1", SRV_KEY, SRV),
    ("wrong", "/CN=wrong.example.com", "DNS:wrong.example.com", WRONG_KEY, WRONG),
]:
    csr = os.path.join(TMP, name + ".csr")
    ext = os.path.join(TMP, name + ".ext")
    openssl("req", "-newkey", "rsa:2048", "-keyout", key, "-out", csr, "-nodes", "-subj", subj)
    with open(ext, "w") as f:
        f.write(f"subjectAltName={san}\n")
    openssl("x509", "-req", "-in", csr, "-CA", CA, "-CAkey", CA_KEY, "-CAcreateserial",
            "-out", crt, "-days", "2", "-extfile", ext)

BIG_BODY = (b"A" * (1024 * 1024))  # 1 MB
CHUNKED = b"chunk-onechunk-twochunk-three"

class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):  # هادئ — CI لا يحتاج ضجيج
        pass

    def _send(self, code, body=b"", ctype="text/plain", extra=None, cors="star"):
        # cors: star ⇒ ACAO:* (افتراضي — كل الاستجابات القديمة تبقى صالحة تحت فرض CORS)
        # none ⇒ بلا ترويسة؛ null ⇒ ACAO:null (لطلبات origin=null)؛ mismatch ⇒ أصل أجنبي؛
        # credentials ⇒ ACAO:null + ACAC:true (للاختبارات مع credentials:'include')
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        if cors == "star":
            self.send_header("Access-Control-Allow-Origin", "*")
        elif cors == "null":
            self.send_header("Access-Control-Allow-Origin", "null")
        elif cors == "mismatch":
            self.send_header("Access-Control-Allow-Origin", "http://example-not-us.com")
        elif cors == "credentials":
            self.send_header("Access-Control-Allow-Origin", "null")
            self.send_header("Access-Control-Allow-Credentials", "true")
        for k, v in (extra or []):
            self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    _preflight_lock = threading.Lock()

    _p2_lock = threading.Lock()
    _p2_counts = {}

    def _phase2(self):
        """Adversarial endpoints on the REAL loopback HTTP/TLS servers, not mocks."""
        path = self.path.split("?", 1)[0]
        if not path.startswith("/p2/"):
            return False
        with self._p2_lock:
            key = self.command + " " + path
            self._p2_counts[key] = self._p2_counts.get(key, 0) + 1
        if path == "/p2/counts":
            with self._p2_lock:
                body = json.dumps(self._p2_counts).encode()
            self._send(200, body)
            return True
        origin = self.headers.get("Origin", "null")
        if self.command == "OPTIONS":
            headers = [("Access-Control-Allow-Origin", origin),
                       ("Access-Control-Allow-Credentials", "true"),
                       ("Access-Control-Allow-Methods", self.headers.get("Access-Control-Request-Method", "GET")),
                       ("Access-Control-Allow-Headers", self.headers.get("Access-Control-Request-Headers", "x-probe")),
                       ("Access-Control-Max-Age", "600"), ("Vary", "Origin")]
            if path == "/p2/no-acac":
                headers = [(k, v) for k, v in headers if k != "Access-Control-Allow-Credentials"]
            for key, value in {
                "/p2/star-creds": {"Access-Control-Allow-Methods": "*", "Access-Control-Allow-Headers": "*"},
                "/p2/substr": {"Access-Control-Allow-Methods": "GET*", "Access-Control-Allow-Headers": "x-*"},
                "/p2/lower-method": {"Access-Control-Allow-Methods": "put"},
                "/p2/auth-star": {"Access-Control-Allow-Headers": "*"},
                "/p2/vary-star": {"Vary": "*"},
                "/p2/bad-age": {"Access-Control-Max-Age": "1garbage"},
                "/p2/zero-age": {"Access-Control-Max-Age": "0"},
            }.get(path, {}).items():
                headers = [(k, value if k == key else v) for k, v in headers]
            self._send(204, extra=headers, cors="none")
            return True
        malformed = {
            "/p2/raw-status": b"NOTHTTP 200 OK\r\nContent-Length: 0\r\n\r\n",
            "/p2/raw-length": b"HTTP/1.1 200 OK\r\nContent-Length: 0\r\nContent-Length: 1\r\n\r\nx",
            "/p2/raw-te-cl": b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Length: 0\r\n\r\n0\r\n\r\n",
            "/p2/raw-name": b"HTTP/1.1 200 OK\r\nBad Name: 1\r\nContent-Length: 0\r\n\r\n",
            "/p2/raw-nul": b"HTTP/1.1 200 OK\r\nX-Test: a\x00b\r\nContent-Length: 0\r\n\r\n",
            "/p2/raw-fold": b"HTTP/1.1 200 OK\r\nX-Test: a\r\n folded\r\nContent-Length: 0\r\n\r\n",
            "/p2/raw-chunk": b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nffffffffffffffffffffffff\r\n",
            "/p2/raw-acao": b"HTTP/1.1 200 OK\r\nAccess-Control-Allow-Origin: *\r\nAccess-Control-Allow-Origin: *\r\nContent-Length: 0\r\n\r\n",
            "/p2/raw-limit": b"HTTP/1.1 200 OK\r\nX-Large: " + b"a"*65536 + b"\r\n\r\n",
        }
        if path in malformed:
            self.connection.sendall(malformed[path])
            self.close_connection = True
            return True
        length = int(self.headers.get("Content-Length", "0"))
        if length:
            self.rfile.read(length)
        headers = [("Access-Control-Allow-Origin", origin), ("Access-Control-Allow-Credentials", "true"),
                   ("Vary", "Origin"), ("Access-Control-Expose-Headers", "x-visible"),
                   ("X-Visible", "shown"), ("X-Secret", "hidden")]
        status, body = 200, b"phase2-ok"
        if path in ("/p2/no-cors", "/p2/redirect-no-cors"):
            headers = []
        if path == "/p2/wildcard-creds":
            headers = [(k, "*" if k == "Access-Control-Allow-Origin" else v) for k, v in headers]
        if path == "/p2/redirect-no-cors":
            status = 302
            headers.append(("Location", "/p2/must-not-hit"))
        if path == "/p2/redirect-final-denied":
            status = 302
            headers.append(("Location", "/p2/no-cors"))
        if path == "/p2/redirect-peer":
            status = 302
            headers.append(("Location", f"http://127.0.0.1:{http_peer_port}/p2/auth-echo"))
        if path == "/p2/auth-echo":
            body = ("authorization=" + self.headers.get("Authorization", "") + "\ncookie=" + self.headers.get("Cookie", "")).encode()
        if path == "/p2/slow":
            time.sleep(0.5)
        if path == "/p2/echo-origin":
            body = origin.encode()
        try:
            self._send(status, body, extra=headers, cors="none")
        except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
            pass  # cancellation is intentional; client assertions verify it
        return True

    def do_OPTIONS(self):
        if self._phase2():
            return
        # preflight CORS — يسجّل في ملف العداد ثم يجيب 204 مع ما طُلب
        try:
            with self._preflight_lock:
                cnt = 0
                cpath = os.path.join(TMP, "preflight-count")
                try:
                    cnt = int(open(cpath).read().strip() or "0")
                except Exception:
                    cnt = 0
                with open(cpath, "w") as f:
                    f.write(str(cnt + 1))
        except Exception:
            pass
        path = self.path.split("?", 1)[0]
        # مسارات خاصة لاختبار فشل الـ preflight (حتمي — لا تخمين):
        #  /cors-none       ⇒ لا ACAO في الـ preflight
        #  /cors-mismatch   ⇒ ACAO أجنبي في الـ preflight
        #  /cors-credentials⇒ ACAO:null + ACAC:true (preflight مع credentials='include')
        if path == "/cors-none":
            self.send_response(204)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if path == "/cors-mismatch":
            self.send_response(204)
            self.send_header("Access-Control-Allow-Origin", "http://example-not-us.com")
            self.send_header("Access-Control-Allow-Methods",
                             self.headers.get("Access-Control-Request-Method", "*"))
            self.send_header("Access-Control-Allow-Headers",
                             self.headers.get("Access-Control-Request-Headers", "*"))
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        self.send_response(204)
        if path == "/cors-credentials":
            self.send_header("Access-Control-Allow-Origin", "null")
            self.send_header("Access-Control-Allow-Credentials", "true")
        else:
            self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods",
                         self.headers.get("Access-Control-Request-Method", "*"))
        self.send_header("Access-Control-Allow-Headers",
                         self.headers.get("Access-Control-Request-Headers", "*"))
        self.send_header("Access-Control-Max-Age", "60")
        self.send_header("Content-Length", "0")
        self.end_headers()

    def do_GET(self):
        if self._phase2():
            return
        p = self.path
        if p == "/get":
            self._send(200, b"hello-ultra-http")
        elif p == "/status/404":
            self._send(404, b"not found")
        elif p == "/echo-auth":
            body = "\n".join(k.lower() + "=" + (self.headers.get(k) or "")
                             for k in ("Authorization", "Cookie", "Cookie2", "Proxy-Authorization", "X-Probe")) + "\n"
            self._send(200, body.encode())
        elif p.startswith("/redirect-auth-"):
            kind = p[len("/redirect-auth-"):]
            locations = {
                "same": "/echo-auth",
                "host": f"http://localhost:{http_port}/echo-auth",
                "port": f"http://127.0.0.1:{http_peer_port}/echo-auth",
                "tls": f"https://localhost:{https_port}/echo-auth",
                "userinfo": f"http://injected:credential@127.0.0.1:{http_port}/echo-auth",
                "scheme": f"ws://127.0.0.1:{http_port}/echo-auth",
            }
            self._send(302, b"", extra=[("Location", locations[kind])])
        elif p == "/redirect":
            self._send(302, b"", extra=[("Location", "/get")])
        elif p == "/redirect-loop":
            self._send(302, b"", extra=[("Location", "/redirect-loop")])
        elif p == "/redirect-chain":
            self._send(302, b"", extra=[("Location", "/redirect")])
        elif p == "/big":
            self._send(200, BIG_BODY, ctype="application/octet-stream")
        elif p == "/chunked":
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            for piece in (b"chunk-one", b"chunk-two", b"chunk-three"):
                self.wfile.write(b"%x\r\n%s\r\n" % (len(piece), piece))
            self.wfile.write(b"0\r\n\r\n")
        elif p == "/slow":
            time.sleep(5)
            self._send(200, b"slow-done")
        elif p == "/cors-none":
            self._send(200, b"hello-ultra-http", cors="none")
        elif p == "/cors-null":
            self._send(200, b"hello-ultra-http", cors="null")
        elif p == "/cors-mismatch":
            self._send(200, b"hello-ultra-http", cors="mismatch")
        elif p == "/cors-credentials":
            self._send(200, b"hello-ultra-http", cors="credentials")
        elif p == "/set-cookie":
            self._send(200, b"cookies-set", extra=[("Set-Cookie", "session=ultra-123; Path=/; HttpOnly"),
                                                   ("Set-Cookie", "theme=dark; Path=/")], cors="credentials")
        elif p == "/set-secure-cookie":
            self._send(200, b"secure-cookie-set", extra=[("Set-Cookie", "securepart=s3cret; Path=/; Secure")], cors="credentials")
        elif p == "/clear-cookies":
            self._send(200, b"cookies-cleared", extra=[("Set-Cookie", "session=; Path=/; Max-Age=0"),
                                                        ("Set-Cookie", "theme=; Path=/; Max-Age=0"),
                                                        ("Set-Cookie", "securepart=; Path=/; Max-Age=0")], cors="credentials")
        elif p == "/echo-cookie":
            body = ("cookie=%s\n" % (self.headers.get("Cookie") or "")).encode()
            self._send(200, body, cors="credentials")
        elif p == "/preflight-count":
            try:
                cnt = open(os.path.join(TMP, "preflight-count")).read().strip()
            except Exception:
                cnt = "0"
            self._send(200, cnt.encode())
        elif p == "/headers":
            body = ("host=%s\ncontent-type=%s\nuser-agent=%s\nconnection=%s\n" % (
                self.headers.get("Host"), self.headers.get("Content-Type"),
                self.headers.get("User-Agent"), self.headers.get("Connection"))).encode()
            self._send(200, body)
        else:
            self._send(404, b"unknown path")

    def do_HEAD(self):
        self._send(200, b"", )

    def do_POST(self):
        self._do_echo()

    def do_PUT(self):
        self._do_echo()

    def _do_echo(self):
        if self._phase2():
            return
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length) if length else b""
        if self.path == "/echo":
            out = ("method=%s\ncontent-type=%s\nbody=" % (self.command,
                     self.headers.get("Content-Type"))).encode() + body
            self._send(200, out, ctype="application/octet-stream")
        elif self.path == "/cors-credentials":
            self._send(200, b"hello-ultra-http", cors="credentials")
        else:
            self._send(404, b"unknown post path")

# ---------------- WebSocket (stdlib فقط) ----------------
WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

def ws_accept(key):
    return base64.b64encode(hashlib.sha1((key + WS_GUID).encode()).digest()).decode()

def ws_read_frame(rfile):
    hdr = rfile.read(2)
    if len(hdr) < 2:
        return None
    b0, b1 = hdr
    fin = (b0 & 0x80) != 0
    opcode = b0 & 0x0F
    masked = (b1 & 0x80) != 0
    plen = b1 & 0x7F
    if plen == 126:
        plen = struct.unpack(">H", rfile.read(2))[0]
    elif plen == 127:
        plen = struct.unpack(">Q", rfile.read(8))[0]
    mask = rfile.read(4) if masked else b""
    payload = rfile.read(plen) if plen else b""
    if masked:
        payload = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
    return fin, opcode, payload

def ws_write_frame(wfile, opcode, payload, fin=True):
    b0 = (0x80 if fin else 0) | opcode
    n = len(payload)
    if n < 126:
        hdr = bytes([b0, n])
    elif n <= 0xFFFF:
        hdr = bytes([b0, 126]) + struct.pack(">H", n)
    else:
        hdr = bytes([b0, 127]) + struct.pack(">Q", n)
    wfile.write(hdr + payload)
    wfile.flush()

def ws_handle(conn, rfile, wfile):
    req = b""
    while b"\r\n\r\n" not in req:
        chunk = conn.recv(4096)
        if not chunk:
            return
        req += chunk
    head = req.split(b"\r\n\r\n", 1)[0].decode("latin-1")
    lines = head.split("\r\n")
    path = lines[0].split(" ")[1] if len(lines) > 0 else "/"
    headers = {}
    for line in lines[1:]:
        if ":" in line:
            k, v = line.split(":", 1)
            headers[k.strip().lower()] = v.strip()
    if path == "/bad":  # يرد 200 بدل 101 — لا مصافحة
        body = b"not a websocket"
        resp = ("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: %d\r\n"
                "Connection: close\r\n\r\n" % len(body)).encode() + body
        conn.sendall(resp)
        return
    if path == "/origin-required" and headers.get("origin") != "https://app.test":
        conn.sendall(b"HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\n\r\n")
        return
    key = headers.get("sec-websocket-key", "")
    accept = ws_accept(key)
    resp = ("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            "Sec-WebSocket-Accept: %s\r\n\r\n" % accept).encode()
    if path == "/bad-upgrade-token":
        resp = resp.replace(b"Connection: Upgrade", b"Connection: not-upgrade")
    conn.sendall(resp)
    malformed = {
        "/bad-frame-utf8": b"\x81\x02\xc0\x80",
        "/bad-frame-length": b"\x81\x7e\x00\x01x",
        "/bad-frame-close": b"\x88\x01x",
        "/bad-frame-mask": b"\x81\x81abcdx",
        "/bad-frame-eof": b"",
    }
    if path in malformed:
        conn.sendall(malformed[path])
        return
    # أرسل ping فورًا بعد المصافحة — العميل يجب أن يرد pong تلقائيًا
    ws_write_frame(wfile, 0x9, b"ultra-ping")
    while True:
        frame = ws_read_frame(rfile)
        if frame is None:
            return
        fin, opcode, payload = frame
        if opcode == 0x8:  # close → نظير
            ws_write_frame(wfile, 0x8, payload[:2] if len(payload) >= 2 else b"\x03\xe8")
            return
        if opcode == 0x9:  # ping → pong
            ws_write_frame(wfile, 0xA, payload)
            continue
        if opcode == 0xA:
            continue
        if payload == b"fragment":  # يرسل رسالة مُجزأة من قطعتين نصيتين
            ws_write_frame(wfile, 0x1, b"frag-", fin=False)
            ws_write_frame(wfile, 0x0, b"ment", fin=True)
            continue
        if opcode in (0x1, 0x2):  # echo
            ws_write_frame(wfile, opcode, payload)

def serve_ws(sock, use_tls):
    while True:
        conn, _ = sock.accept()
        conn.settimeout(10)
        rfile = wfile = None
        try:
            if use_tls:
                ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
                ctx.load_cert_chain(SRV, SRV_KEY)
                conn = ctx.wrap_socket(conn, server_side=True)
            rfile = conn.makefile("rb")
            wfile = conn.makefile("wb")
            ws_handle(conn, rfile, wfile)
        except Exception:
            pass
        finally:
            for stream in (rfile, wfile):
                if stream is not None:
                    try:
                        stream.close()
                    except OSError:
                        pass
            try:
                conn.close()
            except Exception:
                pass

httpd = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
httpd.daemon_threads = True
http_port = httpd.server_address[1]
threading.Thread(target=httpd.serve_forever, daemon=True).start()

# Second real HTTP origin (different port) for redirect security regressions.
http_peer = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
http_peer.daemon_threads = True
http_peer_port = http_peer.server_address[1]
threading.Thread(target=http_peer.serve_forever, daemon=True).start()

ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain(SRV, SRV_KEY)
httpsd = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
httpsd.daemon_threads = True
httpsd.socket = ctx.wrap_socket(httpsd.socket, server_side=True)
https_port = httpsd.server_address[1]
threading.Thread(target=httpsd.serve_forever, daemon=True).start()

ctx_wrong = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx_wrong.load_cert_chain(WRONG, WRONG_KEY)
httpsw = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
httpsw.daemon_threads = True
httpsw.socket = ctx_wrong.wrap_socket(httpsw.socket, server_side=True)
https_wrong_port = httpsw.server_address[1]
threading.Thread(target=httpsw.serve_forever, daemon=True).start()

ws_sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
ws_sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
ws_sock.bind(("127.0.0.1", 0))
ws_sock.listen(5)
ws_port = ws_sock.getsockname()[1]
threading.Thread(target=serve_ws, args=(ws_sock, False), daemon=True).start()

wss_sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
wss_sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
wss_sock.bind(("127.0.0.1", 0))
wss_sock.listen(5)
wss_port = wss_sock.getsockname()[1]
threading.Thread(target=serve_ws, args=(wss_sock, True), daemon=True).start()

print("PORTS http=%d https=%d ws=%d wss=%d httpsw=%d ca=%s wrong=%s" % (
    http_port, https_port, ws_port, wss_port, https_wrong_port, CA, WRONG), flush=True)

try:
    while True:
        time.sleep(3600)
except KeyboardInterrupt:
    pass
