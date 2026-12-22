# tools/pruebas/brave_fps.py (brave-traza.sh): rAF of the page over 10 s, idle or scrolling, or a burst of 6 new tabs, by CDP.
# argv: port case out.json pestanas.py (its WS client is reused, not its main)
import sys, json, time, importlib.util
spec = importlib.util.spec_from_file_location("p", sys.argv[4]); src = open(sys.argv[4]).read()
src = src.split("port, nseq", 1)[0] + "\nport = int(sys.argv[1])\n" + src.split('NEWTAB = "chrome://newtab/"', 1)[1].split("def open_tab", 1)[0]
g = {"__name__": "p"}; exec(src, g)
port, case, out = int(sys.argv[1]), sys.argv[2], sys.argv[3]
URL = "https://theformidable.github.io/xnu-nvg/"
RAF = """new Promise(r => { const g = []; let last = performance.now(); const t0 = last; const sc = %s;
  const f = () => { const t = performance.now(); g.push(t - last); last = t;
    if (sc) { window.scrollBy(0, 6); if (window.scrollY + innerHeight >= document.body.scrollHeight - 2) window.scrollTo(0, 0); }
    t - t0 < 10000 ? requestAnimationFrame(f) : (() => { const s = g.slice(1).sort((a, b) => a - b);
      r(JSON.stringify({frames: g.length, fps: +(g.length / 10).toFixed(1), p50: +s[s.length >> 1].toFixed(1),
        p90: +s[Math.floor(s.length * .9)].toFixed(1), max: +s[s.length - 1].toFixed(1),
        over50: s.filter(x => x > 50).length, over100: s.filter(x => x > 100).length})); })(); };
  requestAnimationFrame(f); })"""
br = g["WS"](g["j"]("/json/version")["webSocketDebuggerUrl"])
res = {"case": case}
if case in ("idle", "scroll"):
    tid = br.call("Target.createTarget", url=URL).get("targetId"); time.sleep(4)
    p = g["WS"](g["page_ws"](tid)); p.call("Page.bringToFront"); time.sleep(1)
    res["t0"] = time.time(); res["raf"] = json.loads(p.ev(RAF % ("true" if case == "scroll" else "false"), True) or "{}"); res["t1"] = time.time()
elif case == "muestra":   # starts 10 s of scrolling and returns at once, so the caller can sample the GPU process meanwhile
    tid = br.call("Target.createTarget", url=URL).get("targetId"); time.sleep(4)
    p = g["WS"](g["page_ws"](tid)); p.call("Page.bringToFront"); time.sleep(1)
    res["t0"] = time.time(); p.ev(RAF % "true", False)
elif case == "newtab":
    res["t0"] = time.time(); last = None
    for i in range(6):
        last = br.call("Target.createTarget", url="chrome://newtab/").get("targetId"); time.sleep(1.5)
    res["t1"] = time.time()
json.dump(res, open(out, "w")); print(json.dumps(res))
