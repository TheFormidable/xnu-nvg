#version 450
#extension GL_EXT_mesh_shader : require
// pb35: g.frag plus the primitive id and gmp.mesh's per-primitive word (both 0): the same (x + 64*y)*3 + 1
layout(location = 0) out uint o;
layout(location = 1) perprimitiveEXT flat in uint pk;
void main() {
    uvec2 p = uvec2(gl_FragCoord.xy);
    o = (p.x + 64u * p.y) * 3u + 1u + uint(gl_PrimitiveID) + pk;
}
