#version 450
// terrain.frag — Sodium block_layer_opaque.fsh ile aynı renk/sis/alfa kesme; ek çıktı: GL bindirmesi için derinlik.
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(set = 0, binding = 8) uniform sampler2D atlas;

layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vUv;
layout(location = 2) flat in uint vMat;
layout(location = 3) in vec2 vDist;

layout(location = 0) out vec4 outColor;
layout(location = 1) out float outDepth;

const float ALPHA_CUTOFF[4] = float[4](0.0, 0.1, 0.1, 1.0);

float linearFog(float d, float start, float end) {
    if (d <= start) return 0.0;
    if (d >= end) return 1.0;
    return (d - start) / (end - start);
}

void main() {
    vec4 color = ((vMat & 1u) != 0u) ? texture(atlas, vUv) : textureLod(atlas, vUv, 0.0);
    color *= vColor;
    if (color.a < ALPHA_CUTOFF[(vMat >> 1u) & 3u]) discard;
    float f = max(linearFog(vDist.y, F.fog.x, F.fog.y), linearFog(vDist.x, F.fog.z, F.fog.w));
    outColor = vec4(mix(color.rgb, F.fogColor.rgb, f * F.fogColor.a), color.a);
    outDepth = gl_FragCoord.z;
}
