# Tessellation evaluation oracle (CPU only)

`tri.ll` is a hand-written AIR post-tessellation vertex function, `[[patch(triangle, 3)]]`, reading three control
points, `[[position_in_patch]]` (float3) and `[[patch_id]]`. `t.tese` is the same shader in GLSL. NVIDIA's own
lowering of `t.tese` on the CPU (harness/probe_stages, STAGES=lower,glvc, model 2) is the oracle:

    glslangValidator -V --target-env vulkan1.3 -o t.spv t.tese
    NOTRACE=1 COPY='creq:8<out:20' STAGES=lower,glvc GLVCOUT=t.glvc probe_stages3 L 3 in:0=@t.spv in:70=smain in:78=d2 creq:10=d1200 in:48=L2:700
    air2nvvm tri.ll --link 'generated(5colorDv4_f)=0' -o tri.bc --reflect tri.json
    air2glvc.py tri.bc tri.json tri.glvc --tess NVTessSpacingEqual,NVVertexOrderCCW

Both spliced with the dp/cgopts/opt of the n7 capture 080 and compiled (STAGES=reload,compile) give the same 39
instructions, register numbering aside. The driver's lowering reads gl_TessCoord as attribute (0, 16) xy and computes
z = 1 - x - y; gl_PrimitiveID is attribute (2, 2); epi mode is 4 for triangles. `q.tese` (quads, fractional odd
spacing, cw) and its fractional-even variant gave the epi names NVTessSpacingFractionalOdd/Even and NVVertexOrderCW.
