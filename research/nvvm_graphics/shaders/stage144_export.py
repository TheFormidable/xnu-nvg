#!/usr/bin/env python3
"""Write the Stage 144 shaders (main branch spirv_asm.py) as s144_*.spv for the CPU harness."""
import sys, importlib.util
from pathlib import Path
src, out = Path(sys.argv[1]), Path(sys.argv[2])
spec = importlib.util.spec_from_file_location('spirv_asm', src / 'spirv_asm.py')
m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
TRI = [(0.0, -0.6, 0.0, 1.0), (0.6, 0.6, 0.0, 1.0), (-0.6, 0.6, 0.0, 1.0)]
shaders = {
    's144_triangle.vert': m.vertex_triangle(TRI, [(1, 0, 0, 1), (0, 1, 0, 1), (0, 0, 1, 1)]),
    's144_passthrough.frag': m.fragment_passthrough(),
    's144_mvp_tint.vert': m.vertex_mvp_tint(),
    's144_quad_uv.vert': m.vertex_quad_uv((-0.5, -0.5, 0.5, 0.5)),
    's144_texture.frag': m.fragment_texture(),
    's144_instanced_lit.vert': m.vertex_instanced_lit(),
    's144_scale_add.comp': m.compute_scale_add(),
    's144_pbr.vert': m.vertex_pbr(),
    's144_pbr.frag': m.fragment_pbr(),
}
for name, blob in shaders.items():
    (out / (name + '.spv')).write_bytes(bytes(blob))
    print(name, len(blob))
