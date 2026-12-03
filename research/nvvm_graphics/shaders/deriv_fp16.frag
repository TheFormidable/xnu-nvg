#version 450
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 o;
void main() {
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    float16_t h = float16_t(fwidth(uv.x)) * float16_t(2.0);
    o = vec4(dx.x * 100.0, dy.y * 100.0, float(h), 1.0);
}
