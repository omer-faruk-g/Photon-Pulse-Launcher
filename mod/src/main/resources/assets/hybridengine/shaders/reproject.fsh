#version 150
// 6.2 yalnizca donus reprojeksiyonu. uFinal = son gercek karenin tam goruntusu (GUI + el dahil),
// uWorld = ayni karenin GUI'siz dunya rengi. Iki doku farkliysa piksel GUI/el'dir: bukulmeden basilir.
// Degilse dunya, uH homografisiyle (P * R0 * R1^-1 * P^-1) onceki karenin gorusunden okunur; ekran
// disina dusen kaynak kenardan uzatilir (delik yok). (Yorumlar ASCII.)
in vec2 uv;
out vec4 color;

uniform sampler2D uWorld;
uniform sampler2D uFinal;
uniform mat4 uH;

void main() {
    ivec2 px = ivec2(gl_FragCoord.xy);
    vec4 f = texelFetch(uFinal, px, 0);
    if (any(notEqual(f, texelFetch(uWorld, px, 0)))) {
        color = f;
        return;
    }
    vec4 q = uH * vec4(uv * 2.0 - 1.0, 0.5, 1.0);
    vec2 s = clamp(q.xy / q.w * 0.5 + 0.5, vec2(0.0), vec2(1.0));
    color = vec4(texture(uWorld, s).rgb, 1.0);
}
