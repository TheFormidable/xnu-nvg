#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Census of how macOS registers VideoToolbox codecs (read-only, no sudo): every bundle in the codec plug-in
# directories with its CMClassImplementations (copyright strings left out), as JSON on stdout.
#   python3 -I census.py > plugins.json
import json, os, plistlib, sys

DIRS = ["/System/Library/Video/Plug-Ins", "/Library/Video/Plug-Ins",
        "/Library/Video/Professional Video Workflow Plug-Ins"]
out = {"os_build": os.popen("sw_vers -buildVersion").read().strip(), "dirs": {}}
for d in DIRS:
    rows = []
    if os.path.isdir(d):
        for b in sorted(os.listdir(d)):
            p = os.path.join(d, b, "Contents", "Info.plist")
            if not os.path.isfile(p):
                rows.append({"bundle": b, "info_plist": None}); continue
            with open(p, "rb") as f:
                j = plistlib.load(f)
            impls = [{k: v for k, v in c.items() if k != "CMCopyright"} for c in j.get("CMClassImplementations", [])]
            rows.append({"bundle": b, "identifier": j.get("CFBundleIdentifier"), "executable": j.get("CFBundleExecutable"),
                         "version": j.get("CFBundleShortVersionString"), "implementations": impls,
                         "other_vt_keys": sorted(k for k in j if k.startswith(("VT", "CM")) and k != "CMClassImplementations")})
    out["dirs"][d] = rows
json.dump(out, sys.stdout, indent=1, sort_keys=True, default=str)
print()
