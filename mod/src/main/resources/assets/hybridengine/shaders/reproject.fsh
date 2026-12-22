#version 150
// 6.2 yalnizca donus reprojeksiyonu. uFinal = son gercek karenin tam goruntusu (GUI + el dahil),
// uWorld = ayni karenin GUI'siz dunya rengi. Iki doku farkliysa piksel GUI/el'dir: bukulmeden basilir.
// Vanilla vignette tum ekrani karartir (final = dunya * (1 - doku * renk)): beklenen karartma hesaba katilir, yoksa
// her piksel "GUI" sayilir ve ek kare kopya kalir. uVigColor = 0: vignette cizilmedi.
// Degilse dunya, uH homografisiyle (P * R0 * R1^-1 * P^-1) onceki karenin gorusunden okunur; ekran
// disina dusen kaynak kenardan uzatilir (delik yok). (Yorumlar ASCII.)
in vec2 uv;
out vec4 color;

uniform sampler2D uWorld;
uniform sampler2D uFinal;
uniform mat4 uH;
uniform sampler2D uVig;
uniform vec3 uVigColor;
uniform vec2 uVigScale;
uniform float uTol;

void main() {
    ivec2 px = ivec2(gl_FragCoord.xy);
    vec4 f = texelFetch(uFinal, px, 0);
    vec3 dim = 1.0 - texture(uVig, vec2(uv.x, 1.0 - uv.y) * uVigScale).rgb * uVigColor;
    if (any(greaterThan(abs(f.rgb - texelFetch(uWorld, px, 0).rgb * dim), vec3(uTol)))) {
        color = f;
        return;
    }
    vec4 q = uH * vec4(uv * 2.0 - 1.0, 0.5, 1.0);
    vec2 s = clamp(q.xy / q.w * 0.5 + 0.5, vec2(0.0), vec2(1.0));
    color = vec4(texture(uWorld, s).rgb * dim, 1.0);
}
