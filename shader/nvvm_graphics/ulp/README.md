# ULP probe: Metal math precision through air2nvvm and NVIDIA's compiler

> **Nota (24-dic-2026):** la refactorización movió ficheros. `air2nvvm.cpp` se troceó en `shader/nvvm_graphics/air2nvvm/src/`, las carpetas `s145`–`s148` se retiraron (lo vivo en `native/ngx/`, `native/inproc/cubin/`, `tools/cuinit/`) y las sondas Python de la raíz se borraron. Las rutas antiguas que siguen aquí son historia.

> `s145/` se retiró el 23-dic-2026 (está en el historial antes de `1296b7e3`); las órdenes `s145/...` de estas notas son registro, no se ejecutan.

Metal fixes the accuracy of its math functions (Metal Shading Language 4.1, section 8.4). Table 8.1 covers precise
float, table 8.2 fast float and table 8.3 half. MetalTest builds with `-fno-fast-math`
(`air.compile.fast_math_disable`), so its shaders use the precise table. This probe measures what air2nvvm emits
against those bounds:

- on the CPU, the error of the formulas alone;
- with NVIDIA's compiler in the cloud, the SASS (`nvdisasm`, approved only in the cloud);
- on the RTX 5050, the real error (`ulp-gpu-run.sh`, Mac only).

## Pieces

| file | what |
|---|---|
| `gen_probe.py` | AIR probe: one kernel per (function, f32/f16, precise/fast), `d[3n+g] = fn(d[g], d[n+g], d[2n+g])` |
| `ulp_cases.h`, `ulp_eval.h` | input domains (exhaustive for unary half), double reference, Metal's bound per function |
| `cpu_exec.py` | turns air2nvvm's NVVM output into an x86 object (ABI glue and MUFU hooks only; see its header) |
| `cpu_run.c` | runs the CPU objects; `--inputs` writes the GPU inputs; `--eval` judges GPU outputs with the same code |
| `build.sh` | probe → air2nvvm → CPU objects, plus NVuc and SASS in `nv/` (Metal precision) and `nva/` (`--math approx`) |
| `run_cpu.sh`, `show.py` | the CPU table |
| `make_blobs.sh`, `blobs.tgz` | compute pipeline binaries of every NVuc (pb5/pb6 format: x1's state, local size 64, no GLVC) |
| `gpu_run.c`, `ulp-gpu-run.sh` | the RTX 5050 run: one process per kernel, from its pipeline binary, under `pb/guard.sh` |

air2nvvm's side of this is `../air2nvvm/mathlib/`: `metal_math.c` (the library, compiled to the embedded bitcode
`metal_math_bc.inc` by `build_bc.sh`), `test_math.c` (its CPU verification: the MUFU approximations are perturbed
by -4..+4 ulp; sqrt, rsqrt and recip are checked exhaustively on [1,4) / [1,2), and every unary half function is
checked exhaustively), and `fit_poly.py` (the polynomial coefficients).

## Reproduce

Cloud (needs `vendor-cpu/nv-620.70.06-cpu.tgz` from the project files, never committed):

    air2nvvm/build.sh
    NVDISASM=<nv>/bin/nvdisasm ulp/build.sh air2nvvm/air2nvvm <nv>/bin/probe_stages3 <nv>/L <pb3>/hook-d /tmp/ulp
    ulp/run_cpu.sh /tmp/ulp
    ulp/make_blobs.sh /tmp/ulp /tmp/blobs && (cd /tmp/blobs && tar -czf <repo>/shader/nvvm_graphics/ulp/blobs.tgz *)

Mac (RTX 5050, `build/libnvg_vulkan.dylib` built):

    shader/nvvm_graphics/ulp/ulp-gpu-run.sh u1 60

The script writes `ulp/runs/u1/{env.txt,gpu.log,gpu.jsonl,table.txt}`. `gpu.log` has `ms_per_dispatch` for every
kernel: a cost comparison between `u_<fn>_<ty>_<mode>` (Metal precision) and `..._a` (bare MUFU). Exit 10 means the
guard saw a fault-counter or WindowServer change.

## u1 (RTX 5050, 2026-12-04, guard clean)

130 of 145 kernels ran; 15 crashed creating the pipeline (rc=139, eglcore +0xc930a1, the stack-overrun crash of
pb7/pb13-pb17 that a tail-less blob without trailing bytes hits in about one process in ten). They were the blobs
`make_blobs.sh` wrote without NVG_S3_PAD; it now adds the 4096 zero bytes, and only the 15 need to run again:

    shader/nvvm_graphics/ulp/ulp-gpu-run.sh u1b 60 '^u_(tan_f32_p_a|tan_f16_p_a|log_f32_p_a|pow_f32_f_a|powr_f32_p_a|rsqrt_f32_p|rsqrt_f32_p_a|div_f32_f|div_f32_f_a|recip_f32_f_a|fma_f32_p_a|fma_f32_f|acos_f16_p|atan_f32_f|fract_f32_p_a) '

Every Metal-precision kernel that ran (`u_<fn>_<ty>_p`, and the fast-mode ones going through the library) is within
Metal's bound on every input, the same as on the CPU: sin/cos f32 at most 1.54 ulp up to 2^60, log/log2 under 1 ulp,
every half function under 1 ulp. The only failures outside `_a` are fast-mode log2 f32 (5 of 524288 inputs over
2 ulp outside [0.5,2]), the bare MUFU.LG2 that the `_a` kernel and the driver have too. The `_a` kernels (the bare
MUFU lowering, as before) fail the precise bounds by up to millions of ulp: MUFU.SIN/COS lose all relative accuracy
near 0 and outside [-pi,pi], and lg2 near 1. `gpu.jsonl` now also keeps the input furthest over its bound
(`worst_fail`).

Time per dispatch (1M inputs; the f16 kernels run 64K) is the memory traffic for almost every function: Metal
precision costs the same as the bare MUFU to within 7%. The exceptions are the functions with a loop or a slow path
on this probe's wide input ranges: div f32 13.5 ms against 1.28 (operands outside [2^-50, 2^50] take the normalized
path), fmod 18.5 against 1.27 (integer long division over the exponent difference), and half fma 1.15 against 0.11
(round-to-odd emulation).

## Optimization round 2 (Isaac 2026-12-04: Metal precision by default; recover speed only by real optimization)

u2 measured MetalTest's fractal scene at 113.4 FPS with Metal precision against 317.9 with the bare MUFU lowering;
u3 (`ulp-keepcr`, div/sqrt/rsqrt/recip on MUFU) gave 149.2 FPS but misses Metal's bounds and stays a reference only.
Changes, every one within Metal's bounds (`test_math`, CPU probe 120/120, NVIDIA compile 57/57):

- rounding to an integer with one FFMA against 1.5 * 2^23 and the integer read from the mantissa bits (no FRND, no
  F2I) in sin/cos/tan, exp, exp2, exp10 and pow; the exponent scaling without clamping where the range is known;
- correctly rounded division: q or its neighbour on the remainder's side, whichever has the smaller exact remainder
  (replaces the ulp/midpoint arithmetic; `test_math divhard`: 13 M quotients within 2^-25 ulp of a midpoint, none
  wrong, with the MUFU seed perturbed by -4..+4 ulp);
- rsqrt without normalization for x in [2^-96, 2^96];
- log2 as one FFMA over e + the small terms (< 1.6 ulp), also in fast mode, where the bare MUFU.LG2 missed 2 ulp
  just outside [0.5, 2] (u1: 5 of 524288);
- shorter polynomials where the bound leaves room: sin/cos degree 2 in z (<= 0.25 ulp), atan and asin degree 4;
- pow with a constant integer exponent 2..16 (MetalTest: 3 and 7) as the binary powering chain, at most (n-1)/2 ulp
  against 16.

sceneFragment: 10048 -> 8616 instructions (approx 1992, driver 2592); probe kernels: div 129 -> 104, recip 102 -> 77,
exp 61 -> 56, sinh 115 -> 106. `interpose/payload/ulp-metal2/` and `ulp-metal2.map` are n18l's 54 shaders with this
library, for the next FPS window; `blobs.tgz` holds the probe built with it, for the next ULP run on the GPU.

`--math approx` and `--math-keep` are experimental, off by default (per application, never the default), and
air2nvvm records them in the manifest notes as not Metal-conformant.

## Optimization round 3 (u5: metal2 144.7 FPS; what the SASS still branched on)

- sqrt: the rounding correction is the integer +-1 of the bits (same exact residual test, both thresholds by
  selects): no divergent branch left on the normal path. Probe kernel 59 -> 50 SASS lines.
- asin/acos: both reductions (|x| <= 1/2 and |x| > 1/2) feed one polynomial through selects; 59 -> 51, 60 -> 55.
- atan2: one exact 2^-e scaling from the exponent bits (e clamped to 126) instead of mantissa + two-step scale;
  82 -> 74.
- div: the [2^-50, 2^50] range test on the bits without short-circuits, one branch; 104 -> 94.
- Errors unchanged (test_math: sqrt/div/recip CR incl. divhard, asin 2.49, acos 1.25, atan2 2.16 ulp; CPU probe
  120/120). sceneFragment 8616 -> 8104 (capture n7). `interpose/payload/ulp-metal3/` + `ulp-metal3.map`; `blobs.tgz`
  rebuilt with this library. Mac: `ulp-gpu-run.sh u6 60` and
  `s145/air2nvvm-run.sh u7 900 --variants ulp-metal3 --splice state,local,layout`.

## Round 3 on the GPU, round 4

u6 (fee54f3): the 75 Metal-precision kernels 0 fails, 145 rc=0. u7: ulp-metal3 150.45 FPS (p50 6.603 ms, p99 8.504,
1% low 110.4, fractal_mrt 6.026 ms, PSNR 47.26 dB, 88 substitutions, 0 FAIL): +4.0 % over metal2.

Round 4: the SASS of the hot functions is close to its minimum (atan2 ~45 instructions on the path, sin ~30). sin/cos/
tan/sincos take inf/NaN inside the large-argument path and log/log2/log10 select their special cases at the end, so
neither branches on the common path. `test_math edge` (new) checks IEEE / C99 Annex F special values and found
sin(-0), tan(-0) and sincos' sin(-0) giving +0, pow(-0, odd) giving +0 and pow(-inf, non-integer) giving NaN: fixed.
sceneFragment 8104 -> 8016. `interpose/payload/ulp-metal4/` + `ulp-metal4.map`; `blobs.tgz` rebuilt. Mac:
`ulp-gpu-run.sh u8 60` and `s145/air2nvvm-run.sh u9 900 --variants ulp-metal4 --splice state,local,layout`.

## air2nvvm switch

`--math metal` (default) sends precise `air.*` math, plain `fdiv` and half `fma`/`rsqrt` through the library.
`--math approx` keeps the earlier lowering. `tools/build_payload.py` takes `A2N_ARGS="--math approx"`, which
reproduces the earlier payload exactly; the 51 MetalTest shaders of capture n7 give the same NVuc sizes and status.

## FPS A/B payloads

`interpose/payload/ulp-metal/` and `interpose/payload/ulp-approx/` hold the same 54 GLVCs as `n18l.map`, rebuilt from
capture n7 by `tools/build_payload.py` (57 shaders ok in both modes, no local-memory section) with air2nvvm's default
`--math metal` and with `A2N_ARGS="--math approx"`, then given their own dp/cgopts by `tools/dp_template.py payload`
(the same step that makes `payload/own`; run on `payload/` it reproduces `payload/own` byte for byte).
`dp_template.py check` on capture n7: 88/88 compiles with the driver's dp and cgopts in both sets. `ulp-approx` equals
`payload/own` except for six GLVCs whose declarations are in a different order (halfOracle, hazardRead, incr,
mathOracle, sampleCompare, samplerModes; same size). Mac:

    NVG_AIR2NVVM_SPLICE=state,local,layout AIR2NVVM_VARIANTS="ulp-metal ulp-approx" s145/air2nvvm-run.sh u2 900 --tests-only

(without `--tests-only` for the n11 scene's FPS).
