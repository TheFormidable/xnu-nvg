#!/usr/bin/python3 -I
# Minimal CDP client (stdlib only): hooks WebGL compileShader/linkProgram on a page, navigates, and dumps
# ANGLE's translated shader source (WEBGL_debug_shaders) to OUTDIR/pN.{vert,frag}.metal.
# usage: cdp_shaders.py PORT URL WAIT_S OUTDIR
import sys, json, socket, base64, os, struct, time, urllib.request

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

HOOK = r"""
(() => {
  window.__nvg = {shaders: [], programs: []};
  const wrap = (P) => {
    if (!P) return;
    const cs = P.compileShader, ls = P.linkProgram, as = P.attachShader;
    P.attachShader = function (p, sh) { (p.__nvgsh = p.__nvgsh || []).push(sh); return as.call(this, p, sh); };
    P.compileShader = function (sh) {
      const r = cs.call(this, sh);
      try {
        const e = this.getExtension('WEBGL_debug_shaders');
        sh.__nvgsrc = e ? e.getTranslatedShaderSource(sh) : '(no WEBGL_debug_shaders)';
        sh.__nvgtype = this.getShaderParameter(sh, this.SHADER_TYPE) === this.VERTEX_SHADER ? 'vert' : 'frag';
        sh.__nvgorig = this.getShaderSource(sh);
        window.__nvg.shaders.push({type: sh.__nvgtype, len: sh.__nvgsrc.length});
      } catch (x) { window.__nvg.shaders.push({err: String(x)}); }
      return r;
    };
    P.linkProgram = function (p) {
      const r = ls.call(this, p);
      const pr = {link: !!this.getProgramParameter(p, this.LINK_STATUS)};
      for (const sh of (p.__nvgsh || [])) { pr[sh.__nvgtype] = sh.__nvgsrc; pr[sh.__nvgtype + '_glsl'] = sh.__nvgorig; }
      window.__nvg.programs.push(pr);
      return r;
    };
  };
  wrap(window.WebGLRenderingContext && WebGLRenderingContext.prototype);
  wrap(window.WebGL2RenderingContext && WebGL2RenderingContext.prototype);
})();
"""

for _ in range(60):
    try:
        tabs = json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}/json")); break
    except Exception: time.sleep(0.5)
page = next(t for t in tabs if t.get("type") == "page")
ws = WS(page["webSocketDebuggerUrl"])
ws.call("Page.enable")
ws.call("Page.addScriptToEvaluateOnNewDocument", source=HOOK)
ws.call("Page.navigate", url=url)
time.sleep(wait)
r = ws.call("Runtime.evaluate", expression="JSON.stringify(window.__nvg)", returnByValue=True)
v = json.loads(r["result"]["result"].get("value") or "null")
os.makedirs(out, exist_ok=True)
if not v: raise SystemExit("no __nvg: " + json.dumps(r)[:500])
print("shaders", len(v["shaders"]), "programs", len(v["programs"]))
for n, pr in enumerate(v["programs"]):
    for k in ("vert", "frag"):
        if k in pr:
            open(f"{out}/p{n}.{k}.metal", "w").write(pr[k])
            open(f"{out}/p{n}.{k}.glsl", "w").write(pr.get(k + "_glsl") or "")
    print(f"p{n} link={pr['link']} vert={len(pr.get('vert') or '')} frag={len(pr.get('frag') or '')}")
