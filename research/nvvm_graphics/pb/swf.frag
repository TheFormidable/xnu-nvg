#version 450
// pb32 (P17): reads every varying, writes eight float render targets
layout(location = 0) in vec4 o0;
layout(location = 1) in vec4 o1;
layout(location = 2) in vec4 o2;
layout(location = 3) in vec4 o3;
layout(location = 0) out vec4 c0;
layout(location = 1) out vec4 c1;
layout(location = 2) out vec4 c2;
layout(location = 3) out vec4 c3;
layout(location = 4) out vec4 c4;
layout(location = 5) out vec4 c5;
layout(location = 6) out vec4 c6;
layout(location = 7) out vec4 c7;
void main() {
    vec4 s = o0 + o1 + o2 + o3;
    c0 = s; c1 = s * 2.0; c2 = s * 3.0; c3 = s * 4.0; c4 = s * 5.0; c5 = s * 6.0; c6 = s * 7.0; c7 = s * 8.0;
}
