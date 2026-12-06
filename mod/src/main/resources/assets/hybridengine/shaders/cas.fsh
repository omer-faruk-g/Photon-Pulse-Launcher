#version 150
// 6.4: olcekli dunya -> ana hedef. Bilinear buyutme + CAS keskinlestirme (5 orneklik capraz komsuluk).
// Algoritma: AMD FidelityFX Contrast Adaptive Sharpening (CAS), MIT Lisansi,
// Copyright (c) 2020 Advanced Micro Devices, Inc. Bu dosya onun sadelestirilmis kendi GLSL portudur.
// uSharp < 0: CAS kapali (yalnizca bilinear). FP32: masaustu GLSL'de mediump etkisizdir. (Yorumlar ASCII.)
in vec2 uv;
out vec4 color;

uniform sampler2D uSrc;
uniform vec2 uTexel;   // 1 / kaynak boyutu
uniform float uSharp;  // 0..1

void main() {
    vec3 e = texture(uSrc, uv).rgb;
    if (uSharp < 0.0) {
        color = vec4(e, 1.0);
        return;
    }
    vec3 b = texture(uSrc, uv + vec2(0.0, -uTexel.y)).rgb;
    vec3 d = texture(uSrc, uv + vec2(-uTexel.x, 0.0)).rgb;
    vec3 f = texture(uSrc, uv + vec2(uTexel.x, 0.0)).rgb;
    vec3 h = texture(uSrc, uv + vec2(0.0, uTexel.y)).rgb;
    vec3 mn = min(e, min(min(b, d), min(f, h)));
    vec3 mx = max(e, max(max(b, d), max(f, h)));
    // Yerel kontrast dusukse daha cok, yuksekse daha az keskinlestir (halka olusmaz).
    vec3 amp = sqrt(clamp(min(mn, 1.0 - mx) / max(mx, vec3(1e-5)), 0.0, 1.0));
    vec3 w = amp * (-1.0 / mix(8.0, 5.0, uSharp));
    vec3 c = ((b + d + f + h) * w + e) / (1.0 + 4.0 * w);
    color = vec4(clamp(c, 0.0, 1.0), 1.0);
}
