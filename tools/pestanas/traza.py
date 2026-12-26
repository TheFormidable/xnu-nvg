#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-3.0-only
# Cuadros por segundo de una página en un Chromium con --remote-debugging-port=PORT y, a la vez, su traza (CDP Tracing):
# qué paso de cada cuadro tarda, en qué proceso e hilo. Escribe OUT.json.gz (traza entera) y en la salida el resumen.
# uso: traza.py PORT URL OUT [segundos=8]
import sys, json, socket, base64, os, struct, time, urllib.request, gzip, collections

port, url, out = int(sys.argv[1]), sys.argv[2], sys.argv[3]
secs = float(sys.argv[4]) if len(sys.argv) > 4 else 8.0
CATS = "toplevel,gpu,gpu.angle,viz,cc,benchmark,graphics.pipeline,ui,disabled-by-default-gpu.service"

class WS:
    def __init__(self, u):
        hp, path = u[5:].split("/", 1); h, p = hp.split(":")
        self.s = socket.create_connection((h, int(p)), timeout=120); key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall((f"GET /{path} HTTP/1.1\r\nHost: {hp}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                        f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
        b = b""
        while b"\r\n\r\n" not in b: b += self.s.recv(4096)
        self.buf = bytearray(b.split(b"\r\n\r\n", 1)[1]); self.id = 0; self.events = []
    def send(self, o):
        d = json.dumps(o).encode(); m = os.urandom(4); n = len(d)
        h = bytes([0x81]) + (bytes([0x80 | n]) if n < 126 else bytes([0xfe]) + struct.pack(">H", n) if n < 65536
                             else bytes([0xff]) + struct.pack(">Q", n))
        self.s.sendall(h + m + bytes(x ^ m[i % 4] for i, x in enumerate(d)))
    def _r(self, n):
        while len(self.buf) < n:
            c = self.s.recv(1 << 18)
            if not c: raise EOFError
            self.buf += c
        r = bytes(self.buf[:n]); del self.buf[:n]; return r
    def recv(self):
        parts = []
        while True:
            b0, b1 = self._r(2); n = b1 & 0x7f
            if n == 126: n = struct.unpack(">H", self._r(2))[0]
            elif n == 127: n = struct.unpack(">Q", self._r(8))[0]
            parts.append(self._r(n))
            if b0 & 0x80: return json.loads(b"".join(parts))
    def call(self, method, **p):
        self.id += 1; i = self.id; self.send({"id": i, "method": method, "params": p})
        while True:
            r = self.recv()
            if r.get("id") == i: return r.get("result", r)
            self.events.append(r)
    def wait(self, method):
        while True:
            for e in self.events:
                if e.get("method") == method: self.events.remove(e); return e["params"]
            self.events.append(self.recv())
    def ev(self, expr, aw=False):
        return self.call("Runtime.evaluate", expression=expr, returnByValue=True, awaitPromise=aw).get("result", {}).get("value")

def j(path):
    for _ in range(60):
        try: return json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}{path}"))
        except Exception: time.sleep(0.5)
    raise SystemExit("sin CDP")

RAF = """new Promise(r => { const g = []; let last = performance.now(); const t0 = last;
  const f = () => { const t = performance.now(); g.push(t - last); last = t;
    if (SCROLL) scrollBy(0, (scrollY + innerHeight >= document.body.scrollHeight) ? -1e6 : 6);
    t - t0 < MS ? requestAnimationFrame(f) : (g.sort((a, b) => a - b), r(JSON.stringify({fps: +(g.length / (t - t0) * 1000).toFixed(1),
      p50_ms: +g[g.length >> 1].toFixed(1), max_ms: +g[g.length - 1].toFixed(1)}))); }; requestAnimationFrame(f); })"""

br = WS(j("/json/version")["webSocketDebuggerUrl"])
page = WS(next(t for t in j("/json") if t["type"] == "page")["webSocketDebuggerUrl"])
page.call("Page.bringToFront"); page.call("Page.navigate", url=url); time.sleep(5)
for scroll in (0, 1):
    print(("scroll" if scroll else "quieta"), page.ev(RAF.replace("SCROLL", str(scroll)).replace("MS", str(int(secs * 1000))), True))
# aparte, 3 s con traza (la traza cuesta: no se mezcla con los fps)
br.call("Tracing.start", transferMode="ReturnAsStream", traceConfig={"includedCategories": CATS.split(","), "recordMode": "recordAsMuchAsPossible"})
print("con traza", page.ev(RAF.replace("SCROLL", "0").replace("MS", "3000"), True))
br.call("Tracing.end"); h = br.wait("Tracing.tracingComplete")["stream"]
data = []
while True:
    r = br.call("IO.read", handle=h, size=1 << 20)
    data.append(base64.b64decode(r["data"]) if r.get("base64Encoded") else r.get("data", "").encode())
    if r.get("eof"): break
data = b"".join(data)
with gzip.open(out + ".json.gz", "wb", 5) as f: f.write(data)
tr = json.loads(data); ev = tr["traceEvents"] if isinstance(tr, dict) else tr
pname, tname = {}, {}
for e in ev:
    if e.get("name") == "process_name": pname[e["pid"]] = e["args"]["name"]
    elif e.get("name") == "thread_name": tname[(e["pid"], e["tid"])] = e["args"]["name"]
agg = collections.defaultdict(list); open_b = collections.defaultdict(list); asy = {}
for e in sorted((e for e in ev if "ts" in e), key=lambda e: e["ts"]):
    ph = e.get("ph"); t = (e.get("pid"), e.get("tid"))
    if ph == "X": agg[(t, e["name"])].append(e.get("dur", 0))
    elif ph == "B": open_b[t].append(e)
    elif ph == "E" and open_b[t]: b = open_b[t].pop(); agg[(t, b["name"])].append(e["ts"] - b["ts"])
    elif ph in "bS": asy[(e.get("pid"), e.get("cat"), str(e.get("id", e.get("id2"))), e["name"])] = e["ts"]
    elif ph in "eF":
        s = asy.pop((e.get("pid"), e.get("cat"), str(e.get("id", e.get("id2"))), e["name"]), None)
        if s is not None: agg[((e.get("pid"), "async"), e["name"])].append(e["ts"] - s)
def who(t): return f"{pname.get(t[0], t[0])}/{'async' if t[1] == 'async' else tname.get(t, t[1])}"
skip = ("RunLoop", "ThreadControllerImpl::RunTask", "Looper", "MessagePump")
rows = sorted(((sum(v), len(v), max(v), who(t), n) for (t, n), v in agg.items() if not n.startswith(skip)), reverse=True)
with open(out + ".resumen.txt", "w") as f:
    f.write("total_ms  veces  media_ms  max_ms  proceso/hilo  paso\n")
    for s, c, m, w, n in rows[:150]: f.write(f"{s/1000:9.1f} {c:6d} {s/c/1000:8.2f} {m/1000:8.1f}  {w}  {n}\n")
print("pasos de la GPU y del compositor (3 s de traza; media >= 3 ms):")
for s, c, m, w, n in [r for r in rows if r[0] / r[1] >= 3000 and r[1] >= 5 and ("GPU" in r[3] or "Compositor" in r[3] or "async" in r[3])][:25]:
    print(f"  {s/c/1000:7.1f} ms x{c:<4d} max {m/1000:6.1f}  {w}  {n}")
