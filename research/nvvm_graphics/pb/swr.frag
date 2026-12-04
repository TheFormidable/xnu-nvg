#version 450
// pb32 (P17): reads only o1 and the y of o2 (the vertex stage's dead outputs follow from it)
layout(location = 1) in vec4 o1;
layout(location = 2) in vec4 o2;
layout(location = 0) out vec4 c0;
void main() { c0 = o1 + o2.y; }
