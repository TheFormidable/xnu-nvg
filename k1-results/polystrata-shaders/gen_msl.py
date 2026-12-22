#!/usr/bin/env python3
# Rebuild the MSL text PolyStrata's engine compiles (engine/metal/src/mtl_rt.mm compile_try + engine/msl_libs.h), for the
# build-metal geometry (flash_next: geo::prelude() empty), kq off, f16 off. Only reads the PolyStrata tree.
import os, sys
P = os.path.expanduser('~/xnu-nvg-work/polystrata/engine'); K = P + '/metal/kernels'; E = P + '/metal/src/engine/msl'
GC = P + '/include/strata/quant/strata-quant-common.h'; out = sys.argv[1]
NG = '#define NO_GGML_COMMON 1\n'
libs = {
 'core': (['quant.metal','units.metal','moe.metal','gemv.metal','router.metal','gr.metal','gr2.metal','glue.metal'], ''),
 'gdn': (['gdn.metal'], NG), 'qsa': (['qsa.metal','qsa2.metal'], NG), 'sample': (['sample.metal'], NG),
 'ple': ([E+'/ple.metal'], NG),
 'prompt': (['quant.metal','units.metal','mma.metal','dense_mm.metal','moe_mm.metal','gr.metal','gemv.metal','prompt.metal'], ''),
 'prompt_gdn': (['gdn.metal','gdn_prompt.metal'], NG), 'prompt_qsa': (['qsa.metal','qsa_prompt.metal'], NG),
 'mtp': ([E+'/mtp.metal'], NG), 'mtp_chain': (['quant.metal','units.metal',E+'/mtp_chain.metal'], ''),
 'dflash2': ([E+'/dflash2.metal'], NG), 'coop_probe': (['mm_bench.metal'], NG),
}
for name, (files, pre) in libs.items():
    s = pre + '\n#include <metal_stdlib>\nusing namespace metal;\n'
    if 'NO_GGML_COMMON' not in pre:
        s += '#define GGML_COMMON_DECL_METAL\n#define GGML_COMMON_IMPL_METAL\n' + open(GC).read() + '\n'
    for f in files:
        p = f if f.startswith('/') else K + '/' + f
        s += '#line 1 "' + os.path.basename(f) + '"\n' + open(p).read() + '\n'
    open(f'{out}/{name}.msl', 'w').write(s)
    print(name, len(s))
