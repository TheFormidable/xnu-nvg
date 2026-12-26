#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-3.0-only
# Mide abrir «Nueva pestaña» en un Chromium (Brave) arrancado con --remote-debugging-port=PORT, por CDP, sin mirar.
# Fases: SEQ pestañas una a una (espera a que cada una cargue) y RAFAGA pestañas a la vez. Por pestaña: retraso hasta
# que el renderer empieza (timeOrigin - momento de la orden), FCP, load y DOMContentLoaded. Por fase: tiempo de CPU de
# cada tipo de proceso (browser/GPU/renderer, SystemInfo.getProcessInfo) y fluidez de la pestaña final (rAF 3 s:
# cuadros, hueco máximo, cuadros > 50 ms). Escribe JSON en OUT.json y un resumen en la salida.
# uso: pestanas.py PORT SEQ RAFAGA OUT
import sys, json, socket, base64, os, struct, time, urllib.request

port, nseq, nburst, out = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
NEWTAB = "chrome://newtab/"

class WS:
    def __init__(self, u):
        hp, path = u[len("ws://"):].split("/", 1)
        self.s = socket.create_connection(tuple([hp.split(":")[0], int(hp.split(":")[1])]), timeout=60)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall((f"GET /{path} HTTP/1.1\r\nHost: {hp}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                        f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
        b = b""
        while b"\r\n\r\n" not in b: b += self.s.recv(4096)
        if b" 101 " not in b.split(b"\r\n")[0]: raise SystemExit("ws: " + b[:200].decode())
        self.rest = b.split(b"\r\n\r\n", 1)[1]; self.id = 0
    def send(self, o):
        d = json.dumps(o).encode(); m = os.urandom(4); n = len(d)
        h = bytes([0x81]) + (bytes([0x80 | n]) if n < 126 else bytes([0xfe]) + struct.pack(">H", n) if n < 65536
                             else bytes([0xff]) + struct.pack(">Q", n))
        self.s.sendall(h + m + bytes(x ^ m[i % 4] for i, x in enumerate(d)))
    def _r(self, n):
        while len(self.rest) < n:
            c = self.s.recv(1 << 16)
            if not c: raise EOFError
            self.rest += c
        r, self.rest = self.rest[:n], self.rest[n:]; return r
    def recv(self):
        msg = b""
        while True:
            b0, b1 = self._r(2); n = b1 & 0x7f
            if n == 126: n = struct.unpack(">H", self._r(2))[0]
            elif n == 127: n = struct.unpack(">Q", self._r(8))[0]
            msg += self._r(n)
            if b0 & 0x80: return json.loads(msg) if (b0 & 0x0f) in (0, 1) else None
    def call(self, method, **p):
        self.id += 1; i = self.id; self.send({"id": i, "method": method, "params": p})
        while True:
            r = self.recv()
            if r and r.get("id") == i: return r.get("result", r)
    def ev(self, expr, aw=False):
        r = self.call("Runtime.evaluate", expression=expr, returnByValue=True, awaitPromise=aw)
        return r.get("result", {}).get("value")

def j(path):
    for _ in range(120):
        try: return json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}{path}"))
        except Exception: time.sleep(0.5)
    raise SystemExit("sin CDP en el puerto %d" % port)

def cpu(br):
    r = br.call("SystemInfo.getProcessInfo").get("processInfo", [])
    o = {}
    for p in r: o[p["type"]] = o.get(p["type"], 0.0) + p.get("cpuTime", 0.0)
    return o

def pid_de(br, tipo):
    for p in br.call("SystemInfo.getProcessInfo").get("processInfo", []):
        if p["type"] == tipo: return p["id"]
    return 0

def page_ws(tid):
    for t in j("/json"):
        if t.get("id") == tid: return t["webSocketDebuggerUrl"]

METR = """(() => { const n = performance.getEntriesByType('navigation')[0] || {}; const f = {};
  for (const e of performance.getEntriesByType('paint')) f[e.name] = e.startTime;
  return JSON.stringify({origin: performance.timeOrigin, fcp: f['first-contentful-paint'] ?? null, fp: f['first-paint'] ?? null,
    dcl: n.domContentLoadedEventEnd ?? null, load: n.loadEventEnd ?? null, ready: document.readyState, url: location.href}); })()"""
RAF = """new Promise(r => { const g = []; let last = performance.now(); const t0 = last;
  const f = () => { const t = performance.now(); g.push(t - last); last = t;
    t - t0 < 3000 ? requestAnimationFrame(f) : r(JSON.stringify({frames: g.length, max_ms: Math.max(...g),
      over50: g.filter(x => x > 50).length, over100: g.filter(x => x > 100).length})); }; requestAnimationFrame(f); })"""

def open_tab(br):
    t = time.time() * 1000.0
    tid = br.call("Target.createTarget", url=NEWTAB).get("targetId")
    return tid, t

def measure(tid, t_order, wait_load=True):
    u = None
    for _ in range(100):
        u = page_ws(tid)
        if u: break
        time.sleep(0.05)
    if not u: return {"error": "sin pestaña"}
    p = WS(u); m = {}
    for _ in range(300):  # hasta 15 s
        m = json.loads(p.ev(METR) or "{}")
        if not wait_load or (m.get("ready") == "complete" and m.get("load")): break
        time.sleep(0.05)
    m["inicio_ms"] = round(m.get("origin", t_order) - t_order, 1)
    for k in ("fcp", "fp", "dcl", "load"):
        if m.get(k) is not None: m[k] = round(m[k] + m["inicio_ms"], 1)   # desde la orden
    m.pop("origin", None); p.s.close(); return m

def raf(tid):
    p = WS(page_ws(tid)); p.call("Page.bringToFront"); r = json.loads(p.ev(RAF, True) or "{}"); p.s.close(); return r

def pct(v, q):
    v = sorted(x for x in v if x is not None)
    return round(v[min(len(v) - 1, int(q * len(v)))], 1) if v else None

def resumen(nombre, tabs, c0, c1, dt, fl):
    out = {"fase": nombre, "pestanas": tabs, "wall_s": round(dt, 2), "fluidez": fl,
           "cpu_s": {k: round(c1.get(k, 0) - c0.get(k, 0), 2) for k in set(c0) | set(c1)}}
    for k in ("inicio_ms", "fcp", "load"):
        v = [t.get(k) for t in tabs]
        out[k] = {"p50": pct(v, .5), "p90": pct(v, .9), "max": pct(v, 1.0)}
    print(f"{nombre}: {len(tabs)} pestañas en {out['wall_s']} s | inicio p50 {out['inicio_ms']['p50']} ms | "
          f"FCP p50 {out['fcp']['p50']} p90 {out['fcp']['p90']} max {out['fcp']['max']} ms | load p50 {out['load']['p50']} ms")
    print(f"  CPU s {out['cpu_s']} | rAF 3 s {fl}")
    return out

v = j("/json/version"); br = WS(v["webSocketDebuggerUrl"])
res = {"browser": v.get("Browser"), "gpu_pid": pid_de(br, "GPU"), "browser_pid": pid_de(br, "browser")}
gi = br.call("SystemInfo.getInfo").get("gpu", {})
res["gpu"] = {"devices": gi.get("devices"), "driverBugWorkarounds": len(gi.get("driverBugWorkarounds", [])),
              "feature": gi.get("featureStatus") or {}, "aux": {k: gi.get("auxAttributes", {}).get(k) for k in
              ("glRenderer", "glVersion", "skiaBackendType", "displayType")}}
print("GPU", json.dumps(res["gpu"]["aux"], ensure_ascii=False), "| GPU pid", res["gpu_pid"])
time.sleep(2)
fases = []
# calentamiento: una pestaña que no cuenta (primer arranque del renderer de newtab, cachés)
tid, t = open_tab(br); measure(tid, t); br.call("Target.closeTarget", targetId=tid); time.sleep(1)

c0 = cpu(br); t0 = time.time(); tabs = []; ids = []
for _ in range(nseq):
    tid, t = open_tab(br); tabs.append(measure(tid, t)); ids.append(tid)
dt = time.time() - t0; fl = raf(ids[-1]) if ids else {}; c1 = cpu(br)
fases.append(resumen("SEQ", tabs, c0, c1, dt, fl))
for i in ids: br.call("Target.closeTarget", targetId=i)
time.sleep(2)

open(out + ".tmp", "w").write(f"{pid_de(br, 'GPU')} {res['browser_pid']}"); os.rename(out + ".tmp", out + ".rafaga_ini")  # pids para sample
time.sleep(0.3)
c0 = cpu(br); t0 = time.time(); orders = [open_tab(br) for _ in range(nburst)]
tabs = [measure(tid, t) for tid, t in orders]
dt = time.time() - t0; fl = raf(orders[-1][0]) if orders else {}; c1 = cpu(br)
fases.append(resumen("RAFAGA", tabs, c0, c1, dt, fl))
for tid, _ in orders: br.call("Target.closeTarget", targetId=tid)
res["fases"] = fases
json.dump(res, open(out + ".json", "w"), indent=1, ensure_ascii=False)
