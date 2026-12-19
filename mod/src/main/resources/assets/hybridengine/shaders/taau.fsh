#version 150
// 7.5 temporal upscale (TAAU) cozumu. Dusuk cozunurlukte, her karede alt piksel kaydirmali (jitter) cizilen dunya,
// onceki karelerin birikimiyle (gecmis) tam cozunurluge buyutulur. Adimlar:
//  1) Bu karenin rengi: cikis pikselinin dusuk cozunurlukteki yerine en yakin 3x3 ornekten Gauss agirlikli yeniden
//     yapilandirma (jitter hesaba katilir) + ayni komsulukta YCoCg ortalama/sapma (gecmis kirpma icin).
//  2) Gecmis: derinlikten (3x3 icindeki en yakin derinlik, kenar genisletme) kamera hareketiyle bir onceki karedeki
//     yer bulunur (uReproj = P_once * V_once * T(kamera farki) * (P * V)^-1, jittersiz), Catmull-Rom ile okunur.
//  3) Gecmis, komsuluk dagiliminin kutusuna (ortalama +- 1.25 sapma) dogru kirpilir: hareket eden entity'ler ve
//     acilan alanlarda hayalet kalmaz. Karisim orani gercek ornegin cikis pikseline yakinligina gore 0.05-0.25.
//  4) Ekran disindan gelen ya da gecmisi olmayan piksel dogrudan bu karenin rengidir.
// Isik patlamalarinin titremesi icin parlaklik agirlikli (1 / (1 + luma)) karisim. (Yorumlar ASCII.)
in vec2 uv;
out vec4 color;

uniform sampler2D uCur;     // dusuk cozunurluk renk (jitterli)
uniform sampler2D uDepth;   // dusuk cozunurluk derinlik
uniform sampler2D uHist;    // tam cozunurluk gecmis (RGBA16F)
uniform vec2 uCurSize;      // dusuk cozunurluk boyutu (piksel)
uniform vec2 uHistSize;     // tam cozunurluk boyutu (piksel)
uniform vec2 uJitter;       // bu karenin jitter'i, dusuk cozunurluk pikseli cinsinden (-0.5..0.5)
uniform mat4 uReproj;
uniform float uValid;       // 0: gecmis yok (ilk kare, boyut ya da sahne degisti)

vec3 toYCoCg(vec3 c) {
    return vec3(0.25 * c.r + 0.5 * c.g + 0.25 * c.b, 0.5 * c.r - 0.5 * c.b, -0.25 * c.r + 0.5 * c.g - 0.25 * c.b);
}

vec3 fromYCoCg(vec3 c) {
    return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z);
}

// 5 bilinear ornekli Catmull-Rom (kenar koselerini atlayan yaklasik surum).
vec3 historyCatmullRom(vec2 p) {
    vec2 pos = p * uHistSize;
    vec2 c = floor(pos - 0.5) + 0.5;
    vec2 f = pos - c;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2;
    vec2 t0 = (c - 1.0) / uHistSize;
    vec2 t3 = (c + 2.0) / uHistSize;
    vec2 t12 = (c + w2 / w12) / uHistSize;
    vec3 r = texture(uHist, vec2(t12.x, t0.y)).rgb * (w12.x * w0.y)
           + texture(uHist, vec2(t0.x, t12.y)).rgb * (w0.x * w12.y)
           + texture(uHist, vec2(t12.x, t12.y)).rgb * (w12.x * w12.y)
           + texture(uHist, vec2(t3.x, t12.y)).rgb * (w3.x * w12.y)
           + texture(uHist, vec2(t12.x, t3.y)).rgb * (w12.x * w3.y);
    float wsum = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return max(r / wsum, vec3(0.0));
}

void main() {
    // Cikis pikselinin merkezi, dusuk cozunurluk piksel uzayinda (jitter: sahne bu kare uJitter kadar kaydi).
    vec2 p = uv * uCurSize + uJitter - 0.5;
    ivec2 base = ivec2(floor(p + 0.5));
    ivec2 maxPx = ivec2(uCurSize) - 1;

    vec3 sum = vec3(0.0), m1 = vec3(0.0), m2 = vec3(0.0);
    float wsum = 0.0, nearW = 0.0, depth = 1.0;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            ivec2 q = clamp(base + ivec2(x, y), ivec2(0), maxPx);
            vec3 c = texelFetch(uCur, q, 0).rgb;
            vec2 d = vec2(q) - p;
            float w = exp(-2.29 * dot(d, d));
            sum += c * w;
            wsum += w;
            nearW = max(nearW, w);
            vec3 y3 = toYCoCg(c);
            m1 += y3;
            m2 += y3 * y3;
            depth = min(depth, texelFetch(uDepth, q, 0).r);
        }
    }
    vec3 cur = sum / max(wsum, 1e-5);

    vec4 prev = uReproj * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec2 puv = prev.xy / prev.w * 0.5 + 0.5;
    if (uValid < 0.5 || prev.w <= 0.0 || any(lessThan(puv, vec2(0.0))) || any(greaterThan(puv, vec2(1.0)))) {
        color = vec4(cur, 1.0);
        return;
    }

    vec3 mean = m1 / 9.0;
    vec3 sigma = sqrt(max(m2 / 9.0 - mean * mean, vec3(0.0)));
    vec3 lo = mean - 1.25 * sigma, hi = mean + 1.25 * sigma;
    vec3 h = toYCoCg(historyCatmullRom(puv));
    // Kutuya kirpma (merkeze dogru): kenara yapisan kirpmadan daha az renk kaymasi.
    vec3 center = 0.5 * (hi + lo), ext = max(0.5 * (hi - lo), vec3(1e-4));
    vec3 v = h - center;
    vec3 a = abs(v / ext);
    float m = max(a.x, max(a.y, a.z));
    if (m > 1.0) h = center + v / m;
    vec3 hist = fromYCoCg(h);

    float alpha = mix(0.05, 0.25, nearW);
    float wc = alpha / (1.0 + dot(cur, vec3(0.299, 0.587, 0.114)));
    float wh = (1.0 - alpha) / (1.0 + dot(hist, vec3(0.299, 0.587, 0.114)));
    color = vec4(max((cur * wc + hist * wh) / (wc + wh), vec3(0.0)), 1.0);
}
