#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""NVGGL GL3a: the context dispatch table, generated from the public OpenGL headers of the SDK and nothing else.

  python3 -I gl/gld/gen_dispatch.py --headers DIR --out OUTDIR
  DIR holds gliDispatch.h and CGLMacro.h (the SDK's OpenGL.framework/Headers: `xcrun --show-sdk-path`).

gliDispatch.h declares every member of GLIFunctionDispatch with its signature (each takes the GLIContext first);
CGLMacro.h names the GL entry point that reaches each member (`#define glAccum(op,v) (cgl_ctx->disp.accum)(cgl_ctx->rend, op, v)`).
Nothing is read from a framework binary and no private offset is used: the table's layout is the compiler's, from the header.

Writes OUTDIR/dispatch-map.json (member, GL names, return type, parameters, how each name was found, and the members no
name reaches) and OUTDIR/nvggl_dispatch.inc: one thunk per served member that drops the context argument and calls the
GL vendor's procedure of the same GL name (looked up once with the caller's resolver: NVIDIA's GL through
nvg_egl_resolve in gl/egl, Zink only as the fallback route), plus nvggl_fill_dispatch().
A member no resolved name reaches is NOT filled and is reported: this file never invents an entry, and what the adapter does
with such a member is its policy (gl/docs, GL3b), not a default here.

Stops (exit 1) when a header does not have the shape this reads: a member without the GLIContext first parameter, a duplicate
member, or no member at all. It prints the member count so the Mac run can compare it with the SDK."""
import argparse
import json
import pathlib
import re
import sys


def strip_comments(t):
    t = re.sub(r"/\*.*?\*/", " ", t, flags=re.S)
    return re.sub(r"//[^\n]*", " ", t)


def split_params(s):
    s = s.strip()
    if s in ("", "void"):
        return []
    out, depth, cur = [], 0, ""
    for ch in s:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur.strip()); cur = ""
        else:
            cur += ch
    out.append(cur.strip())
    return out


def param_name(p, i):
    """(type, name) of one C parameter; a parameter without a name gets argN."""
    if "(" in p:
        raise ValueError("function-pointer parameter not supported: " + p)
    m = re.match(r"^(.*[\s\*])([A-Za-z_]\w*)\s*(\[\s*\d*\s*\])?$", p.strip())
    if m and m.group(1).replace("const", " ").replace("unsigned", " ").replace("signed", " ").strip() != "":
        return (m.group(1).strip() + (" *" if m.group(3) else "")).strip(), m.group(2)
    return p.strip(), "arg%d" % i


def parse_members(text):
    t = strip_comments(text)
    m = re.search(r"typedef\s+struct\s+_*GLIFunctionDispatchRec\s*\{(.*?)\}\s*GLIFunctionDispatch\s*;", t, re.S)
    if not m:
        raise ValueError("gliDispatch.h: no GLIFunctionDispatchRec struct")
    members, seen = [], set()
    for stmt in m.group(1).split(";"):
        stmt = " ".join(stmt.split())
        if not stmt:
            continue
        mm = re.match(r"^(.*?)\(\s*\*\s*(\w+)\s*\)\s*\((.*)\)$", stmt)
        if not mm:
            raise ValueError("gliDispatch.h: not a function-pointer member: " + stmt)
        ret, name, args = mm.group(1).strip(), mm.group(2), split_params(mm.group(3))
        if not args or not re.match(r"^GLIContext\b", args[0]):
            raise ValueError("gliDispatch.h: member %s does not take GLIContext first" % name)
        if name in seen:
            raise ValueError("gliDispatch.h: duplicate member " + name)
        seen.add(name)
        params = [param_name(a, i) for i, a in enumerate(args[1:])]
        members.append({"member": name, "ret": ret, "params": params})
    if not members:
        raise ValueError("gliDispatch.h: no members")
    return members


def parse_macro_names(text):
    """GL name -> member, from CGLMacro.h's #defines (continuation lines joined). The SDK spells the call
    (*(CGL_MACRO_CONTEXT)->disp.member)(...); the host fixture spells it (cgl_ctx->disp.member)(...);
    glCreateShader and glCreateProgram put casts in front."""
    t = strip_comments(text.replace("\\\n", " "))
    pairs = {}
    for m in re.finditer(r"^\s*#\s*define\s+(gl\w+)\s*\([^)]*\)[^\n]*?\b(?:cgl_ctx|CGL_MACRO_CONTEXT)\s*\)?\s*->\s*disp\s*\.\s*(\w+)\s*\)?\s*\(", t, re.M):
        pairs[m.group(1)] = m.group(2)
    # aliases (#define glBindBufferBase glBindBufferBaseEXT, #define glActiveTextureARB glActiveTexture): a name takes
    # the member of the name it stands for, through chains
    alias = dict(re.findall(r"^\s*#\s*define\s+(gl\w+)\s+(gl\w+)\s*$", t, re.M))
    for name in alias:
        seen, target = {name}, alias[name]
        while target in alias and target not in seen:
            seen.add(target); target = alias[target]
        if name not in pairs and target in pairs:
            pairs[name] = pairs[target]
    return pairs


NAME_HEADERS = ("gl3.h", "gl.h", "glext.h", "gl3ext.h")
VENDOR = ("ARB", "EXT", "APPLE", "NV", "ATI", "OES", "SGIS", "SGIX", "AMD", "INTEL", "KHR", "IBM", "MESA", "SUN", "HP")


def prototype_names(headers):
    """GL entry points the public headers declare (`... glName(`), from gl3.h/gl.h/glext.h/gl3ext.h when present."""
    names = set()
    for h in NAME_HEADERS:
        p = headers / h
        if p.exists():
            for m in re.finditer(r"(?<![\w#])(gl[A-Z]\w*)\s*\(", strip_comments(p.read_text())):
                names.add(m.group(1))
    return names


def norm(s):
    return s.replace("_", "").lower()


def strip_vendor(n):
    for v in VENDOR:
        if n.endswith(v) and len(n) > len(v) + 2:
            return n[:-len(v)]
    return n


def derive(member, names):
    """The GL name a member of the table stands for, from the declared names: the member's name compared without
    underscores and case; failing that, with a vendor suffix dropped from the GL name. Two or more names left is
    ambiguous and yields nothing (never a guess)."""
    want = norm(member)
    exact = {n for n in names if norm(n[2:]) == want}
    if exact:
        return sorted(exact) if len(exact) == 1 else []
    hit = {n for n in names if norm(strip_vendor(n)[2:]) == want}
    return sorted(hit) if len(hit) == 1 else []


def build(headers):
    members = parse_members((headers / "gliDispatch.h").read_text())
    pairs = parse_macro_names((headers / "CGLMacro.h").read_text())
    by = {m["member"]: m for m in members}
    for gl, mem in sorted(pairs.items()):
        if mem not in by:
            raise ValueError("CGLMacro.h: %s names member %s that gliDispatch.h does not declare" % (gl, mem))
    declared = prototype_names(headers)
    for m in members:
        names = sorted(g for g, mem in pairs.items() if mem == m["member"])
        m["gl_names"], m["how"] = names, "CGLMacro.h"
        if not names and declared:
            m["gl_names"] = derive(m["member"], declared)
            m["how"] = "prototype" if m["gl_names"] else "none"
    # a member that carries the vendor suffix itself (bind_vertex_array_ARB) and still has no name: try it without the
    # suffix, and take the exact name only if no other member already has it (inferred, so it is marked as such)
    taken = {g for m in members for g in m["gl_names"]}
    for m in members:
        if m["gl_names"] or not declared:
            continue
        mem = m["member"]
        for v in VENDOR:
            if mem.endswith("_" + v) and len(mem) > len(v) + 2:
                cand = derive(mem[:-len(v) - 1], declared)
                if len(cand) == 1 and cand[0] not in taken and not cand[0].endswith(VENDOR):
                    m["gl_names"], m["how"] = cand, "prototype-suffix-dropped-from-member"
                    taken.add(cand[0])
                break
    unserved = [m["member"] for m in members if not m["gl_names"]]
    return members, unserved


def c_text(members, includes):
    L = ["/* generated by gl/gld/gen_dispatch.py from the SDK's gliDispatch.h and CGLMacro.h: do not edit */"]
    L += ["#include " + (i if i[0] in '<"' else '"%s"' % i) for i in includes]
    L += ["#include <stddef.h>", "typedef void (*nvggl_proc)(void);", "typedef nvggl_proc (*nvggl_resolver)(const char *gl_name);",
          "enum { NVGGL_MEMBERS = %d };" % len(members), "static nvggl_proc nvggl_procs[NVGGL_MEMBERS];",
          "/* NVGGL_THUNK_ENTER(ctx): run first in every thunk with the CGL context's GLIContext (NVGGL keeps the vendor's",
          " * current context on that CGL context's); by default nothing. */",
          "#ifndef NVGGL_THUNK_ENTER", "#define NVGGL_THUNK_ENTER(ctx) ((void)(ctx))", "#endif"]
    served = [(i, m) for i, m in enumerate(members) if m["gl_names"]]
    for i, m in served:
        ps = ", ".join("%s %s" % (t, n) for t, n in m["params"])
        types = ", ".join(t for t, _ in m["params"]) or "void"
        args = ", ".join(n for _, n in m["params"])
        call = "((%s (*)(%s))nvggl_procs[%d])(%s)" % (m["ret"], types, i, args)
        ret = "" if m["ret"].strip() == "void" else "return "
        L.append("static %s nvggl_t_%s(GLIContext ctx%s) { NVGGL_THUNK_ENTER(ctx); %s%s; }" % (m["ret"], m["member"], (", " + ps) if ps else "", ret, call))
    L.append("static const char *const nvggl_member_names[NVGGL_MEMBERS] = {" + ", ".join('"%s"' % m["member"] for m in members) + "};")
    L.append("/* each member's GL names separated by one space (\"\" when none reaches it): which entry points a served slot gives */")
    L.append("static const char *const nvggl_member_gl[NVGGL_MEMBERS] = {" + ", ".join('"%s"' % " ".join(m["gl_names"]) for m in members) + "};")
    L += ["/* Fills the slots whose GL name the resolver knows (the first of the member's names that resolves). Returns how many",
          " * were filled; served[i] (i = member index, the order of dispatch-map.json) tells which. Slots left alone are not ours. */",
          "static int nvggl_fill_dispatch(GLIFunctionDispatch *d, nvggl_resolver resolve, unsigned char served[NVGGL_MEMBERS]) {",
          "    int n = 0;", "    for (int i = 0; i < NVGGL_MEMBERS; i++) served[i] = 0;"]
    for i, m in served:
        names = ", ".join('"%s"' % g for g in m["gl_names"])
        L.append("    { static const char *const nm[] = { %s }; nvggl_proc p = NULL;" % names)
        L.append("      for (size_t k = 0; k < sizeof nm / sizeof *nm && !p; k++) p = resolve(nm[k]);")
        L.append("      if (p) { nvggl_procs[%d] = p; d->%s = nvggl_t_%s; served[%d] = 1; n++; } }" % (i, m["member"], m["member"], i))
    L += ["    return n;", "}", ""]
    return "\n".join(L)


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("--headers", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--include", action="append", help="header the .inc includes first, with its <> or \"\" (default <OpenGL/gliDispatch.h>)")
    a = ap.parse_args(argv)
    try:
        members, unserved = build(pathlib.Path(a.headers))
    except (ValueError, OSError) as e:
        print("STOP: %s" % e)
        return 1
    out = pathlib.Path(a.out); out.mkdir(parents=True, exist_ok=True)
    (out / "dispatch-map.json").write_text(json.dumps({"members": len(members), "unserved": unserved, "map": members}, indent=1) + "\n")
    (out / "nvggl_dispatch.inc").write_text(c_text(members, a.include or ["<OpenGL/gliDispatch.h>"]))
    print("members %d, reached by a GL name %d (%d of them only by a header prototype or a suffix-less twin), no name reaches %d" % (len(members), len(members) - len(unserved), sum(m["how"].startswith("prototype") for m in members), len(unserved)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
