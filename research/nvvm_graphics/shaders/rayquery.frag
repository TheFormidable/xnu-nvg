#version 460
#extension GL_EXT_ray_query : require
layout(set = 0, binding = 0) uniform accelerationStructureEXT tlas;
layout(location = 0) in vec3 wp;
layout(location = 0) out vec4 o;
void main() {
    rayQueryEXT q;
    rayQueryInitializeEXT(q, tlas, gl_RayFlagsTerminateOnFirstHitEXT, 0xff, wp, 0.01, vec3(0, 1, 0), 100.0);
    while (rayQueryProceedEXT(q)) {}
    o = vec4(rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.2);
}
