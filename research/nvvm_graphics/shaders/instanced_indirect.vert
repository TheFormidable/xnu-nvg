#version 460
layout(location = 0) in vec3 pos;
layout(location = 1) in vec3 nrm;
layout(location = 2) in vec4 inst_offset_scale;
layout(set = 0, binding = 0) uniform UBO { mat4 vp; vec4 light; } u;
layout(push_constant) uniform PC { vec4 tint; } pc;
layout(location = 0) out vec3 color;
void main() {
    vec3 p = pos * inst_offset_scale.w + inst_offset_scale.xyz;
    gl_Position = u.vp * vec4(p, 1.0);
    float l = max(dot(normalize(nrm), normalize(u.light.xyz)), 0.0);
    color = pc.tint.rgb * (0.2 + 0.8 * l) * (1.0 + 0.01 * float(gl_InstanceIndex + gl_DrawID + gl_BaseInstance));
}
