#version 150
// 6.4: tam ekran ucgen (tepe tamponu yok; gl_VertexID 0..2).
out vec2 uv;

void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
