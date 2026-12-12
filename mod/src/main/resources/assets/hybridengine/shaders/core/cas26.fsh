#version 330
#extension GL_ARB_separate_shader_objects : require
// 26.4 render olcegi: olcekli dunya -> ana hedef. Bilinear buyutme + CAS (5 orneklik capraz komsuluk).
// Algoritma: AMD FidelityFX Contrast Adaptive Sharpening (CAS), MIT Lisansi,
// Copyright (c) 2020 Advanced Micro Devices, Inc. ../cas.fsh ile ayni hesap (Vulkan ve OpenGL ortak GLSL).
// CAS_SHARP: boru hatti tanimi (0..1).

uniform sampler2D InSampler;

layout(location = 0) in vec2 texCoord;

layout(location = 0) out vec4 fragColor;

void main() {
    vec2 px = 1.0 / vec2(textureSize(InSampler, 0));
    vec3 e = texture(InSampler, texCoord).rgb;
    vec3 b = texture(InSampler, texCoord + vec2(0.0, -px.y)).rgb;
    vec3 d = texture(InSampler, texCoord + vec2(-px.x, 0.0)).rgb;
    vec3 f = texture(InSampler, texCoord + vec2(px.x, 0.0)).rgb;
    vec3 h = texture(InSampler, texCoord + vec2(0.0, px.y)).rgb;
    vec3 mn = min(e, min(min(b, d), min(f, h)));
    vec3 mx = max(e, max(max(b, d), max(f, h)));
    vec3 amp = sqrt(clamp(min(mn, 1.0 - mx) / max(mx, vec3(1e-5)), 0.0, 1.0));
    vec3 w = amp * (-1.0 / mix(8.0, 5.0, CAS_SHARP));
    vec3 c = ((b + d + f + h) * w + e) / (1.0 + 4.0 * w);
    fragColor = vec4(clamp(c, 0.0, 1.0), 1.0);
}
