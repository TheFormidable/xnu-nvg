#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""What OpenGL version may NVGGL (Zink over the proprietary Vulkan ICD) claim, from the driver data we have.

  python3 -I gl/caps/check_gl_claims.py            print the table; exit 1 if gl-claims-620.70.06.json is stale
  python3 -I gl/caps/check_gl_claims.py --write    regenerate gl-claims-620.70.06.json

Inputs: gl-requirements.json (Zink's gate per GL version), and metal/caps/ (caps-620.70.06-decoded.json,
features-620.70.06.txt, formats-620.70.06.json), the measurements nvg_caps_dump made on the RTX 5050.
Each requirement is yes, no or unmeasured (the data does not hold it: VkPhysicalDeviceLimits, feature structs the dump
does not read). Rules: nothing is 'unmeasured -> yes'; a GL level is 'unmet' when any requirement is 'no',
'pending' when none is 'no' but some are unmeasured, 'data-ok' when all are yes. Every GL claim stays state 'pending'
(never 'on') until a GPU test with evidence says otherwise: this file bounds what may be claimed, it proves nothing."""
import json
import pathlib
import re
import sys

HERE = pathlib.Path(__file__).resolve().parent
CAPS = HERE.parent.parent / "metal" / "caps"
OUT = HERE / "gl-claims-620.70.06.json"
FEAT_BITS = {"SAMPLED_IMAGE": 0x1, "STORAGE_IMAGE": 0x2, "COLOR_ATTACHMENT": 0x80, "DEPTH_STENCIL_ATTACHMENT": 0x200,
             "UNIFORM_TEXEL_BUFFER": 0x8, "VERTEX_BUFFER": 0x40}
FMT_COL = {"optimal": 1, "buffer": 2}


def load_data(caps=CAPS):
    d = json.loads((caps / "caps-620.70.06-decoded.json").read_text())
    fm = json.loads((caps / "formats-620.70.06.json").read_text())["formats"]
    core, off = set(), set()
    for line in (caps / "features-620.70.06.txt").read_text().splitlines():
        m = re.match(r"VkPhysicalDeviceFeatures (on|off)\(\d+\): (.*)", line)
        if m:
            (core if m.group(1) == "on" else off).update(m.group(2).split())
    api = tuple(int(x) for x in d["device"]["api"].split(".")[:2])
    return {"api": api, "ext": set(d["device_extensions"]), "core_on": core, "core_off": off,
            "sfeat": d["features_decoded"], "fmt": fm}


def anyof(vals):
    return "yes" if "yes" in vals else ("unmeasured" if "unmeasured" in vals else "no")


def ev(req, D):
    kind, _, rest = req.partition(":")
    if kind == "core":
        return "yes" if D["api"] >= tuple(int(x) for x in rest.split(".")) else "no"
    if kind == "feat":
        return "yes" if rest in D["core_on"] else ("no" if rest in D["core_off"] else "unmeasured")
    if kind == "ext":
        vals = []
        for alt in rest.split("|"):
            if alt.startswith("core"):
                vals.append("yes" if D["api"] >= tuple(int(x) for x in alt[4:].split(".")) else "no")
            elif alt.startswith("prop:"):
                vals.append("unmeasured")
            else:
                vals.append("yes" if alt in D["ext"] else "no")
        return anyof(vals)
    if kind == "sfeat":
        vals = []
        for alt in rest.split("|"):
            st, _, name = alt.partition(".")
            s = D["sfeat"].get(st)
            vals.append("unmeasured" if s is None or name not in s else ("yes" if s[name] else "no"))
        return anyof(vals)
    if kind == "fmt":
        name, col, bits = rest.split(":")
        f = D["fmt"].get(name)
        if f is None:
            return "unmeasured"
        word = f[FMT_COL[col]]
        return "yes" if all(word & FEAT_BITS[b] for b in bits.split(",")) else "no"
    if kind in ("limit", "prop"):
        return "unmeasured"
    raise ValueError("unknown requirement kind: " + req)


def evaluate(reqs, D):
    levels, cum = [], "data-ok"
    for lv in reqs["levels"]:
        rows = [(r, ev(r, D)) for r in lv["requires"]]
        st = "unmet" if any(v == "no" for _, v in rows) else ("pending" if any(v == "unmeasured" for _, v in rows) else "data-ok")
        # a GL version needs every level below it
        cum = "unmet" if "unmet" in (cum, st) else ("pending" if "pending" in (cum, st) else "data-ok")
        levels.append({"gl": lv["gl"], "level": st, "with_lower_levels": cum, "state": "pending", "evidence": None,
                       "no": [r for r, v in rows if v == "no"], "unmeasured": [r for r, v in rows if v == "unmeasured"]})
    ok = [lv["gl"] for lv in levels if lv["with_lower_levels"] == "data-ok"]
    cand = [lv["gl"] for lv in levels if lv["with_lower_levels"] != "unmet"]
    return {"schema": 1, "driver": "620.70.06", "claims_on": [],
            "max_data_ok": ok[-1] if ok else None, "max_candidate": cand[-1] if cand else None, "levels": levels}


def main(argv):
    D = load_data()
    res = evaluate(json.loads((HERE / "gl-requirements.json").read_text()), D)
    text = json.dumps(res, indent=1) + "\n"
    for lv in res["levels"]:
        print("GL %-4s %-8s lower+this: %-8s no=%d unmeasured=%d" % (lv["gl"], lv["level"], lv["with_lower_levels"], len(lv["no"]), len(lv["unmeasured"])))
        for r in lv["no"]:
            print("    NO         " + r)
    print("max GL with every requirement measured:", res["max_data_ok"], "| max candidate (nothing refuted):", res["max_candidate"],
          "| claims on:", len(res["claims_on"]))
    if "--write" in argv:
        OUT.write_text(text)
        return 0
    if not OUT.exists() or OUT.read_text() != text:
        print("gl-claims-620.70.06.json is stale: run check_gl_claims.py --write")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
