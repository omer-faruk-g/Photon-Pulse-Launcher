#version 150
// 6.2 tam ekran ucgen (vertex tamponu yok). (Yorumlar ASCII.)
out vec2 uv;

void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
