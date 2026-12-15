#version 450
// terrain.vert — v7.1 yüz instance'ı başına 4 köşe (vertex pulling). WIDE: 16 baytlık paket (köşe başına ışık).
#extension GL_GOOGLE_include_directive : require
#extension GL_ARB_shader_draw_parameters : require
#include "common.glsl"

#ifdef WIDE
layout(std430, set = 0, binding = 7) readonly buffer Slots { uint slots[]; };   // çizim indisi -> bölüm yuvası
#else
layout(std430, set = 0, binding = 6) readonly buffer Slots { uint slots[]; };
#endif
layout(set = 0, binding = 9) uniform sampler2D lightTex;

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUv;
layout(location = 2) flat out uint vMat;
layout(location = 3) out vec2 vDist;

void main() {
    uint slot = slots[gl_DrawIDARB];
    uint base = slot * REC_WORDS;
    ivec3 origin = ivec3(int(rec[base]), int(rec[base + 1u]), int(rec[base + 2u]));
    uint pal = rec[base + REC_PALETTE];
    uint k = uint(gl_VertexIndex) & 3u;

#ifdef WIDE
    uvec4 q = qw[gl_InstanceIndex];
    uvec2 w = q.xy;
    uint ao = bitsAt(w, 44u + 3u * k, 3u);
    uint lw = (k < 2u) ? q.z : q.w;
    uint lsh = (k & 1u) * 16u;
    float block = float((lw >> lsh) & 0xFFu);
    float sky = float((lw >> (lsh + 8u)) & 0xFFu);
#else
    uvec2 w = qc[gl_InstanceIndex];
    uint ao = bitsAt(w, 52u + 3u * k, 3u);
    float block = float(bitsAt(w, 44u, 4u) * 16u);
    float sky = float(bitsAt(w, 48u, 4u) * 16u);
#endif
    uint x = bitsAt(w, 0u, 4u), y = bitsAt(w, 4u, 4u), z = bitsAt(w, 8u, 4u);
    uint dir = bitsAt(w, 12u, 3u), sprite = bitsAt(w, 15u, 15u), orient = bitsAt(w, 30u, 3u);
    vMat = bitsAt(w, 33u, 3u);
    uint tint = bitsAt(w, 36u, 8u);

    float s = (k == 1u || k == 2u) ? 1.0 : 0.0;
    float t = (k >= 2u) ? 1.0 : 0.0;
    vec3 local = vec3(float(x), float(y), float(z)) + DIR_BASE[dir] + s * DIR_U[dir] + t * DIR_V[dir];
    vec3 rel = vec3(origin - F.camInt.xyz) + local - F.camFrac.xyz;

    vec4 clip = F.mvp * vec4(rel, 1.0);
    clip.z = (clip.z + clip.w) * 0.5;  // GL [-1,1] -> Vulkan [0,1]: pencere derinliği GL ile aynı
    gl_Position = clip;

    vec2 ab = orientUv(orient, k);
    vec4 r = spr[sprite];
    vUv = mix(r.xy, r.zw, ab) + (vec2(1.0) - 2.0 * ab) * F.shrink.xy;  // köşeden merkeze doğru içe çekme

    vec4 c = unpackUnorm4x8(pu[pal + tint]);  // Sodium ABGR: x = R
    c.rgb *= AO_LEVELS[ao] * dirShade(dir);
    vec2 lc = clamp(vec2(block, sky), vec2(8.0), vec2(248.0)) / 256.0;
    vColor = c * textureLod(lightTex, lc, 0.0);
    vDist = vec2(max(length(rel.xz), abs(rel.y)), length(rel));
}
