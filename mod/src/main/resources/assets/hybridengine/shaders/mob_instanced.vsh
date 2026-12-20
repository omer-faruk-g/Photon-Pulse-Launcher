#version 150
// 7.8 mob instancing: govde modeli tek cizimde. Her kosenin parca numarasi var; parca matrisi (mat3x4, uc satir)
// doku tamponundan (uMats) okunur: texel = iMeta.x + parca * 3. Golgelendirme vanilla entity.vsh ile ayni (iki yonlu
// isik, isik haritasi, sis); renk beyaz, overlay yok (hasar/beyaz yanip sonen moblar vanilla yolda). (Yorumlar ASCII.)
layout(std140) uniform Projection {
    mat4 ProjMat;
};

layout(std140) uniform Lighting {
    vec3 Light0_Direction;
    vec3 Light1_Direction;
};

in vec3 Position;
in vec2 UV0;
in vec3 Normal;
in float Part;
in vec4 iMeta;   // x = texel tabani, y = blok isigi, z = gok isigi

uniform mat4 uModelView;
uniform sampler2D Sampler2;
uniform samplerBuffer uMats;

out float sphericalVertexDistance;
out float cylindricalVertexDistance;
out vec4 vertexColor;
out vec4 lightMapColor;
out vec2 texCoord0;

void main() {
    int t = int(iMeta.x + 0.5) + int(Part + 0.5) * 3;
    vec4 r0 = texelFetch(uMats, t);
    vec4 r1 = texelFetch(uMats, t + 1);
    vec4 r2 = texelFetch(uMats, t + 2);
    vec4 p4 = vec4(Position, 1.0);
    vec3 p = vec3(dot(r0, p4), dot(r1, p4), dot(r2, p4));
    vec3 n = vec3(dot(r0.xyz, Normal), dot(r1.xyz, Normal), dot(r2.xyz, Normal));
    float nl = length(n);
    n = nl > 0.0 ? n / nl : vec3(0.0, 1.0, 0.0);
    gl_Position = ProjMat * uModelView * vec4(p, 1.0);
    sphericalVertexDistance = length(p);
    cylindricalVertexDistance = max(length(p.xz), abs(p.y));
    float l0 = max(0.0, dot(Light0_Direction, n));
    float l1 = max(0.0, dot(Light1_Direction, n));
    float acc = min(1.0, (l0 + l1) * 0.6 + 0.4);
    vertexColor = vec4(vec3(acc), 1.0);
    lightMapColor = texelFetch(Sampler2, ivec2(iMeta.yz) / 16, 0);
    texCoord0 = UV0;
}
