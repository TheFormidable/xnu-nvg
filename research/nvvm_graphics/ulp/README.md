# ULP probe: Metal math precision through air2nvvm and NVIDIA's compiler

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
    ulp/make_blobs.sh /tmp/ulp /tmp/blobs && (cd /tmp/blobs && tar -czf <repo>/research/nvvm_graphics/ulp/blobs.tgz *)

Mac (RTX 5050, `build/libnvg_vulkan.dylib` built):

    research/nvvm_graphics/ulp/ulp-gpu-run.sh u1 60

The script writes `ulp/runs/u1/{env.txt,gpu.log,gpu.jsonl,table.txt}`. `gpu.log` has `ms_per_dispatch` for every
kernel: a cost comparison between `u_<fn>_<ty>_<mode>` (Metal precision) and `..._a` (bare MUFU). Exit 10 means the
guard saw a fault-counter or WindowServer change.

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
