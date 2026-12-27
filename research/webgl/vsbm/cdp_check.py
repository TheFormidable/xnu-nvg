#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-3.0-only
# G4 check without eyes: on a Chromium browser started with --remote-debugging-port=PORT, open URL, wait WAIT_S, then
# print the WebGL 1/2 renderer (WEBGL_debug_renderer_info), the page's text (VSBM shows its fps there), how many frames
# the page drew in 5 s (requestAnimationFrame), and save a screenshot (CDP draws it from the compositor: no screen
# recording permission) to OUT.png with the share of non-black pixels (every 4th pixel and row).
# usage: cdp_check.py PORT URL WAIT_S OUT
import sys, json, socket, base64, os, struct, time, urllib.request, zlib

port, url, wait, out = int(sys.argv[1]), sys.argv[2], float(sys.argv[3]), sys.argv[4]

def ws_connect(wsurl):
    hostport, path = wsurl[len("ws://"):].split("/", 1)
    host, p = hostport.split(":")
    s = socket.create_connection((host, int(p)))
    key = base64.b64encode(os.urandom(16)).decode()
    s.sendall((f"GET /{path} HTTP/1.1\r\nHost: {hostport}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
               f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
    buf = b""
    while b"\r\n\r\n" not in buf: buf += s.recv(4096)
    if b" 101 " not in buf.split(b"\r\n")[0]: raise SystemExit("ws handshake failed: " + buf[:200].decode())
    return s, buf.split(b"\r\n\r\n", 1)[1]

class WS:
    def __init__(self, u): self.s, self.rest = ws_connect(u); self.id = 0
    def send(self, obj):
        d = json.dumps(obj).encode(); m = os.urandom(4)
        h = bytes([0x81]) + (bytes([0x80 | len(d)]) if len(d) < 126 else bytes([0x80 | 126]) + struct.pack(">H", len(d)) if len(d) < 65536 else bytes([0x80 | 127]) + struct.pack(">Q", len(d)))
        self.s.sendall(h + m + bytes(b ^ m[i % 4] for i, b in enumerate(d)))
    def _read(self, n):
        while len(self.rest) < n:
            c = self.s.recv(1 << 16)
            if not c: raise EOFError
            self.rest += c
        r, self.rest = self.rest[:n], self.rest[n:]; return r
    def recv(self):
        msg = b""
        while True:
            b0, b1 = self._read(2); n = b1 & 0x7f
            if n == 126: n = struct.unpack(">H", self._read(2))[0]
            elif n == 127: n = struct.unpack(">Q", self._read(8))[0]
            msg += self._read(n)
            if b0 & 0x80: return json.loads(msg) if (b0 & 0x0f) in (0, 1) else None
    def call(self, method, **params):
        self.id += 1; i = self.id; self.send({"id": i, "method": method, "params": params})
        while True:
            r = self.recv()
            if r and r.get("id") == i: return r


def png_nonblack(data):
    """share of pixels with any channel > 24 in an 8-bit RGB/RGBA non-interlaced PNG"""
    if data[:8] != b"\x89PNG\r\n\x1a\n": return -1
    i, idat, w = 8, b"", 0
    while i < len(data):
        n = struct.unpack(">I", data[i:i + 4])[0]; t = data[i + 4:i + 8]; c = data[i + 8:i + 8 + n]
        if t == b"IHDR": w, h, bd, ct = struct.unpack(">IIBB", c[:10]); bpp = {2: 3, 6: 4}.get(ct, 0)
        elif t == b"IDAT": idat += c
        i += 12 + n
    if not bpp or bd != 8: return -1
    raw = zlib.decompress(idat); st = w * bpp; prev = bytearray(st); lit = tot = 0; o = 0
    for y in range(h):
        f = raw[o]; line = bytearray(raw[o + 1:o + 1 + st]); o += 1 + st
        for x in range(st):
            a = line[x - bpp] if x >= bpp else 0; b = prev[x]; cc = prev[x - bpp] if x >= bpp else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - cc; pa, pb, pc = abs(p - a), abs(p - b), abs(p - cc)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else cc)) & 255
        prev = line
        if y % 4: continue
        for x in range(0, w, 4):
            tot += 1; lit += max(line[x * bpp:x * bpp + 3]) > 24
    return lit / tot if tot else -1

for _ in range(60):
    try:
        tabs = json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}/json")); break
    except Exception: time.sleep(0.5)
page = next(t for t in tabs if t.get("type") == "page")
ws = WS(page["webSocketDebuggerUrl"])
ws.call("Page.enable")
ws.call("Page.navigate", url=url)
time.sleep(wait)
def ev(expr, await_promise=False):
    r = ws.call("Runtime.evaluate", expression=expr, returnByValue=True, awaitPromise=await_promise)
    return r["result"]["result"].get("value")
REN = """(() => { const o = {}; for (const k of ['webgl', 'webgl2']) { const g = document.createElement('canvas').getContext(k);
  if (!g) { o[k] = null; continue; } const e = g.getExtension('WEBGL_debug_renderer_info');
  o[k] = e ? g.getParameter(e.UNMASKED_VENDOR_WEBGL) + ' | ' + g.getParameter(e.UNMASKED_RENDERER_WEBGL) : g.getParameter(g.RENDERER); }
  return JSON.stringify(o); })()"""
print("G4 renderer", ev(REN))
print("G4 raf_5s", ev("new Promise(r => { let n = 0; const t0 = performance.now(); const f = () => { n++; "
                      "performance.now() - t0 < 5000 ? requestAnimationFrame(f) : r(n); }; requestAnimationFrame(f); })", True))
txt = (ev("document.body ? document.body.innerText : ''") or "").replace("\n", " | ")
print("G4 text", txt[:400])
shot = ws.call("Page.captureScreenshot", format="png")["result"].get("data")
if shot:
    d = base64.b64decode(shot); open(out + ".png", "wb").write(d)
    print("G4 screenshot", out + ".png", len(d), "bytes, non-black %.3f" % png_nonblack(d))
else:
    print("G4 screenshot none")
