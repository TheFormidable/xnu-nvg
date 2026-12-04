#version 450
#extension GL_EXT_nonuniform_qualifier : require
layout(location = 0) in vec2 uv;
layout(location = 1) flat in uint idx;
layout(location = 0) out vec4 o;
layout(set = 0, binding = 0) uniform texture2D texs[];
layout(set = 1, binding = 0) uniform sampler smp;
layout(set = 1, binding = 1, std430) readonly buffer M { vec4 m[]; } mats;
layout(set = 1, binding = 2) uniform samplerBuffer tb;
layout(set = 1, binding = 3, rgba8) uniform writeonly image2D img;
void main() {
    vec4 c = texture(sampler2D(texs[nonuniformEXT(idx)], smp), uv);
    c *= mats.m[idx] + texelFetch(tb, int(idx));
    imageStore(img, ivec2(gl_FragCoord.xy), c);
    o = c;
}
