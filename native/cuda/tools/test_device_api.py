#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Every function NVIDIA's toolkit declares for the card, compiled with the tree's nvcc: one kernel for each form of each one.

An engine may call any of them, and clang does not give them all: what it lacks is in compat/nvg_cuda_clang_fix.h. None may
be unknown, nor end in a call to a function that nobody gives the card, and an atomic one is atomic for whom its name says:
the card, unless it is _system or _block. The list is read from the toolkit's own headers, so a newer toolkit brings its own.
With the real clang, after tools/xnvg-cuda setup; no GPU needed. test_device_api.py [ARCH...], 75 and 120 by default."""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.path.join(os.environ.get("NVG_VENDOR_ROOT") or os.path.join(HERE, "../../../vendor-local"), "cuda-sdk")
NVCC = os.path.join(SDK, "bin/nvcc")
# what a program is not meant to call: how NVIDIA's headers are made inside, with the names old Mac headers had for isnan and the like
INTERNAL = re.compile(r"_impl$|^__nvvm_|^__u128Atomic|^__f[24]Atomic|^(_U|operator|__cuda.*|cuda[A-Z].*|__signbit|__tanhf|__pow_helper|__cmath_power|__nv_associate\w*|__isfinitef|__isinfd|__isnand|__libcpp_isinf|__libcpp_isnan)$|^(new|delete)$")
# what the card's system gives: NVIDIA's compiler resolves these itself
SYSTEM = re.compile(r"^(vprintf|malloc|free|__assertfail|__cuda_syscall_\w+)$")
# for cards before sm_70 alone: NVIDIA's own compiler ends in error with these in any later one
OLD = {"all", "any", "ballot"}
# what still does not compile, and why it is left so
KNOWN = {"tex2Dgather(cudaTextureObject_t, float, float, bool*, int)": "clang has no gather that says which texels are in memory"}
TYPES = {"int", "char", "long", "short", "unsigned", "float", "double", "half", "bool"}


def run(*args):
    return subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True)


def plain(t):
    """The type of an argument, with no name, const or the like."""
    t = re.sub(r" ?= ?.*$", "", t).replace("[]", "*")
    t = re.sub(r"\b(const|volatile|enum)\b", "", t)
    t = re.sub(r" ?\* ?", "*", re.sub(r"\s+", " ", t)).strip()
    m = re.match(r"^(.*[\w*>])[ ]([A-Za-z_]\w*)$", t) or re.match(r"^(.*\*)([A-Za-z_]\w*)$", t)
    return m.group(1).strip() if m and m.group(2) not in TYPES else t


def declared(arch):
    """(name, argument types, result, whether it is a template) of what the headers declare, as NVIDIA's compiler reads them."""
    p = run(NVCC, "-x", "c++", "-E", "-P", "-D__NVCC__", "-D__CUDACC__", "-D__CUDA_ARCH__=%d0" % arch, "-D__CUDACC_VER_MAJOR__=12",
            "-D__CUDACC_VER_MINOR__=9", "-D__NV_NO_HOST_COMPILER_CHECK=1", "-include", "cuda_runtime.h", "/dev/null")
    text = re.sub(r"\s+", " ", re.sub(r"(?m)^#.*$", "", p.stdout))
    word = r"(?:extern|static|inline|__inline__|__inline|__forceinline__|constexpr|__attribute__ ?\(\((?:[^()]|\([^()]*\))*\)\))(?: |(?<=\)))"
    found = {}
    for m in re.finditer(r"((?:%s)+)([A-Za-z_][\w: ]*[ *])([A-Za-z_]\w*) ?\(([^(){};]*)\)" % word, text):
        quals, result, name, args = m.groups()
        args = [] if args.strip() in ("", "void") else [plain(a) for a in args.split(",")]
        if "((device))" not in quals.replace(" ", "") or INTERNAL.search(name) or "..." in args or "long double" in args:
            continue
        result = plain(result)
        if re.match(r"^(return|else|(.* )?operator|__inline__|constexpr)$", result) or any(a.startswith("std::") for a in args):
            continue
        found[(name, tuple(args))] = result
    return [(n, a, r) for (n, a), r in sorted(found.items())]


def kernels(arch):
    """(what it checks, the body of a kernel that calls it)"""
    out = []
    for name, args, result in declared(arch):
        what = "%s(%s)" % (name, ", ".join(args))
        given = []
        for i, a in enumerate(args, 1):
            if a == "cudaRoundMode":
                given.append("cudaRoundNearest")
            elif a == "cudaSurfaceBoundaryMode":
                given.append("cudaBoundaryModeTrap")
            elif name in ("nan", "nanf"):
                given.append('""')
            elif name == "__prof_trigger":
                given.append("3")
            elif a.endswith("*"):
                given.append("(%s)(mem + %d)" % (a, 64 * i))
            else:
                given.append("in<%s>(%d)" % (a, i))
        given = ", ".join(given)
        if name in OLD:
            continue
        if name in ("malloc", "free", "memcpy", "memset", "isnan", "isinf", "isfinite", "signbit", "printf"):
            continue   # the C library's, below
        if result == "T":
            for t in ("float4", "uchar4") if "gather" in name else ("float", "float4", "uchar4", "int2", "short", "unsigned"):
                out.append((what, "out<%s>(%s<%s>(%s));" % (t, name, t, given)))
                if name.startswith("surf"):
                    out.append((what.replace("read", "write"), "%s(in<%s>(9), %s);" % (name.replace("read", "write"), t, given)))
        else:
            out.append((what, "%s(%s);" % (name, given) if result == "void" else "out<%s>(%s(%s));" % (result, name, given)))
    for t in ("float", "double"):
        out += [("%s(%s)" % (f, t), "out<int>(%s(in<%s>(1)));" % (f, t)) for f in ("isnan", "isinf", "isfinite", "signbit")]
    out += [("printf", 'printf("%d %f\\n", in<int>(1), in<float>(2));'), ("malloc, free", "void *p = malloc(16); out<void*>(p); free(p);"),
            ("new, delete", "int *p = new int[4]; out<int*>(p); delete[] p;"), ("memcpy, memset", "memcpy(mem, mem + 512, in<int>(1)); memset(mem, 0, in<int>(2));"),
            ("pow(float, int)", "out<float>(pow(in<float>(1), 2) + pow(in<float>(1), in<float>(2)));"),
            ("std:: maths", "out<float>(std::pow(in<float>(1), 2.f) + std::sqrt(in<float>(2)) + std::abs(in<float>(3)) + std::fmod(in<float>(4), 3.f));")]
    if arch >= 90:
        for s in ("", "_block", "_system"):
            for t in ("pair", "unsigned __int128"):
                out.append(("atomicCAS%s(%s)" % (s, t), "out<%s>(atomicCAS%s((%s*)mem, in<%s>(1), in<%s>(2)));" % (t, s, t, t, t)))
                out.append(("atomicExch%s(%s)" % (s, t), "out<%s>(atomicExch%s((%s*)mem, in<%s>(1)));" % (t, s, t, t)))
    return out


def check(arch, folder):
    wrong = {}
    lines = ["#include <cuda_runtime.h>", "#include <cmath>", "#include <cstdio>", "#include <cstring>", "__device__ char mem[4096];",
             "struct alignas(16) pair { unsigned long long a, b; };",
             "template <class T> __device__ T in(int i) { return *(T *)(mem + 64 * i); }",
             "template <class T> __device__ void out(T v) { *(T *)(mem + 2048) = v; }"]
    first = len(lines) + 1
    todo = kernels(arch)
    lines += ["__global__ void k%d() { %s }" % (i, body) for i, (_, body) in enumerate(todo)]
    source, ptx = os.path.join(folder, "k.cu"), os.path.join(folder, "k.ptx")
    for _ in range(5):   # what does not compile is noted and taken out, until the rest does
        with open(source, "w") as f:
            f.write("\n".join(lines) + "\n")
        p = run(NVCC, "-arch=sm_%d" % arch, "-ferror-limit=0", "-ptx", source, "-o", ptx)
        if p.returncode == 0:
            break
        bad = set()
        for e in re.split(r"(?m)^(?=.*error: )", p.stderr)[1:]:   # an error, and the notes that say what asked for it
            at = re.search(r"k\.cu:(\d+):", e)
            if at and int(at.group(1)) >= first and int(at.group(1)) not in bad:
                bad.add(int(at.group(1)))
                wrong[todo[int(at.group(1)) - first][0]] = re.search(r"error: (.*)", e).group(1)[:110]
        if not bad:
            sys.exit("FAIL sm_%d: %s" % (arch, p.stderr[:600]))
        for n in bad:
            lines[n - 1] = ""
    text = open(ptx).read()
    nobody = [f for f in set(re.findall(r"\.extern \.func\s+(?:\([^)]*\)\s*)?([\w$]+)", text)) if not SYSTEM.match(f)]
    for i, body in re.findall(r"(?s)\.entry _Z\d+k(\d+)v\(\s*\)?(.*?)\n\}", text):
        what = todo[int(i)][0]
        for f in nobody:
            if re.search(r"\b%s\b" % re.escape(f), body):
                wrong[what] = "calls %s, which nobody gives the card" % f
        if re.search("atomic", what, re.I):
            want = "sys" if "_system" in what else "cta" if "_block" in what else "gpu"
            got = {(re.findall(r"\.(cta|cluster|gpu|sys)\b", a) or ["gpu"])[0] for a in re.findall(r"\batom\.\S+", body)}   # gpu when it does not say
            if got != {want}:
                wrong[what] = "atomic for %s, and nvcc makes it so for %s" % (", ".join(sorted(got)) or "nobody", want)
    p = run(os.path.join(SDK, "bin/ptxas"), "-m64", "--gpu-name=sm_%d" % arch, ptx, "-o", os.path.join(folder, "k.cubin"))
    if p.returncode and not set(wrong) - set(KNOWN):
        wrong["all of it"] = "NVIDIA's compiler does not take it: " + (p.stderr + p.stdout)[:300]
    return len({w for w, _ in todo}), wrong


failed = 0
for arch in [int(a) for a in sys.argv[1:]] or [75, 120]:
    with tempfile.TemporaryDirectory() as folder:
        total, wrong = check(arch, folder)
    for what in sorted(set(KNOWN) - set(wrong)):
        wrong[what] = "compiles now: take it out of KNOWN and of the guide"
    new = {w: m for w, m in wrong.items() if KNOWN.get(w) is None or "compiles now" in m}
    for what in sorted(new):
        print("FAIL sm_%d %s: %s" % (arch, what, new[what]))
    failed += len(new)
    print("sm_%d: %d functions for the card, %d wrong, %d known" % (arch, total, len(new), len(set(wrong) & set(KNOWN))))
print("DEVICE_API %s" % ("FAIL %d" % failed if failed else "PASS"))
sys.exit(1 if failed else 0)
