#version 450
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 o;
layout(set = 0, binding = 0) uniform sampler2D t;
void main() {
    vec4 acc = vec4(0.0);
    int n = int(uv.x * 8.0);
    for (int i = 0; i < n; ++i) {
        if ((i & 1) == 0) acc += texture(t, uv + vec2(float(i) * 0.01, 0.0));
        else acc -= vec4(0.01);
    }
    if (acc.a < 0.0) discard;
    o = acc / max(float(n), 1.0);
}
