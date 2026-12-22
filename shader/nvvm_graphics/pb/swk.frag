#version 450
// pb32 (P17): discards
layout(location = 0) in vec4 o0;
layout(location = 0) out vec4 c0;
void main() { if (o0.x > 0.5) discard; c0 = o0; }
