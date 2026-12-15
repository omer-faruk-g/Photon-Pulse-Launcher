// vk_terrain_test — v7.1 hibrit Vulkan arazi çizicisi uçtan uca (GL'siz, görüntü geri okunur). lavapipe (CPU Vulkan)
// ya da gerçek sürücüyle çalışır; Vulkan 1.2 cihazı yoksa ATLANDI yazar ve 0 döner.
//  [1] zemin çizilir (sarım/ön yüz yönü doğru), arka plan boş, derinlik GL pencere derinliğiyle aynı
//  [2] satır/sütun yönü GL ile aynı (satır 0 = alt), sprite UV ve renk paleti
//  [3] geniş paket: köşe başına ışık
//  [4] CPU (SIMD) eleme ile GPU (compute) eleme aynı çizim listesini ve aynı görüntüyü verir
//  [5] frustum: kamera arkasındaki bölümler elenir
//  [6] Hi-Z: duvar arkasındaki bölümler elenir, görüntü değişmez
//  [7] bölüm sil/yeniden yükle: havuz sızdırmaz; geçersiz paket reddedilir
//  [8] pipeline önbelleği ikinci açılışta diskten yüklenir; dışa aktarım (GL paylaşımı) tutamacı üretilir
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>
#include <set>
#include <tuple>
#include <vector>

#include "vkt/cache.h"
#include "vkt/pack.h"
#include "vkt/renderer.h"

using namespace hybrid::vkt;

static int g_fail = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c);    \
            ++g_fail;                                                    \
        }                                                                \
    } while (0)

constexpr int W = 64, H = 64;

// ---- GL tarzı matrisler (sütun öncelikli)
struct M4 { float m[16]; };
static M4 mul(const M4& a, const M4& b) {
    M4 r{};
    for (int c = 0; c < 4; ++c)
        for (int rr = 0; rr < 4; ++rr) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
            r.m[c * 4 + rr] = s;
        }
    return r;
}
static M4 perspective(float fovDeg, float aspect, float n, float f) {
    const float t = 1.0F / std::tan(fovDeg * 3.14159265F / 360.0F);
    M4 r{};
    r.m[0] = t / aspect, r.m[5] = t, r.m[10] = (f + n) / (n - f), r.m[11] = -1, r.m[14] = 2 * f * n / (n - f);
    return r;
}
// Kamera-göreli görünüm (konum çıkarılmış: shader zaten kamera-göreli koordinat verir).
static M4 look(const float fwd[3], const float up[3]) {
    float f[3] = {fwd[0], fwd[1], fwd[2]};
    float fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (float& v : f) v /= fl;
    float s[3] = {f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0]};
    float sl = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    for (float& v : s) v /= sl;
    const float u[3] = {s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0]};
    M4 r{};
    r.m[0] = s[0], r.m[4] = s[1], r.m[8] = s[2];
    r.m[1] = u[0], r.m[5] = u[1], r.m[9] = u[2];
    r.m[2] = -f[0], r.m[6] = -f[1], r.m[10] = -f[2];
    r.m[15] = 1;
    return r;
}
static FrameParams frame(const double cam[3], const float fwd[3], const float up[3], float fov) {
    FrameParams p;
    const M4 mvp = mul(perspective(fov, 1.0F, 0.05F, 1000.0F), look(fwd, up));
    std::memcpy(p.mvp, mvp.m, sizeof(p.mvp));
    for (int a = 0; a < 3; ++a) p.cam[a] = cam[a];
    p.fog[0] = p.fog[2] = 10000, p.fog[1] = p.fog[3] = 20000;  // sis yok
    p.width = W, p.height = H;
    for (float& s : p.shade) s = 1.0F;
    return p;
}
// Kamera-göreli noktanın GL pencere derinliği
static float window_depth(const FrameParams& p, const float rel[3]) {
    float c[4];
    for (int r = 0; r < 4; ++r) c[r] = p.mvp[r] * rel[0] + p.mvp[4 + r] * rel[1] + p.mvp[8 + r] * rel[2] + p.mvp[12 + r];
    return (c[2] / c[3] + 1.0F) * 0.5F;
}

static Face face(int x, int y, int z, int dir, int sprite, int tint, int light = 240) {
    Face f{};
    f.x = x, f.y = y, f.z = z, f.dir = dir, f.sprite = sprite, f.tint = tint;
    for (int k = 0; k < 4; ++k) f.block[k] = light, f.sky[k] = light;
    return f;
}

struct Px { int r, g, b, a; };
static Px px(const std::vector<std::uint8_t>& img, int col, int row) {
    const std::uint8_t* p = &img[(static_cast<std::size_t>(row) * W + col) * 4];
    return {p[0], p[1], p[2], p[3]};
}

static bool setup(Renderer& r, bool brightLight = true) {
    // Atlas 32x16: sprite 0 = sol yarı kırmızı, sprite 1 = sağ yarı yeşil.
    const float uv[8] = {0, 0, 0.5F, 1, 0.5F, 0, 1, 1};
    if (r.set_sprites(uv, 2, 0, 0) != kOk) return false;
    if (r.ensure_atlas(32, 16, 1) < 0) return false;
    std::vector<std::uint8_t> atlas(32 * 16 * 4);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 32; ++x) {
            std::uint8_t* p = &atlas[(y * 32 + x) * 4];
            p[0] = x < 16 ? 255 : 0, p[1] = x < 16 ? 0 : 255, p[2] = 0, p[3] = 255;
        }
    if (r.upload_atlas(0, atlas.data()) != kOk) return false;
    // Işık haritası: u = blok ışığı. brightLight: hepsi beyaz; değilse parlaklık = blok seviyesi * 17.
    std::uint8_t light[16 * 16 * 4];
    for (int v = 0; v < 16; ++v)
        for (int u = 0; u < 16; ++u) {
            const std::uint8_t c = brightLight ? 255 : static_cast<std::uint8_t>(u * 17);
            std::uint8_t* p = &light[(v * 16 + u) * 4];
            p[0] = p[1] = p[2] = c, p[3] = 255;
        }
    if (r.upload_lightmap(light) != kOk) return false;
    return r.ensure_targets(W, H) >= 0;
}

static int upload(Renderer& r, std::uint64_t key, int ox, int oy, int oz, const std::vector<Face>& faces,
                  const std::vector<std::uint32_t>& pal, bool wide = false) {
    std::vector<std::uint64_t> c, w;
    for (const Face& f : faces) {
        if (wide) {
            std::uint64_t q[2];
            encode_wide(f, q);
            w.push_back(q[0]), w.push_back(q[1]);
        } else {
            c.push_back(encode_compact(f));
        }
    }
    return r.upload_section(key, ox, oy, oz, pal.data(), static_cast<std::uint32_t>(pal.size()), c.data(),
                            static_cast<std::uint32_t>(c.size()), w.data(), static_cast<std::uint32_t>(w.size() / 2));
}

static void random_scene(Renderer& r, std::mt19937& rng, int sections, int spread, std::uint64_t keyBase,
                         std::vector<std::uint64_t>* keys = nullptr) {
    std::set<std::tuple<int, int, int>> used;
    int made = 0;
    while (made < sections) {
        const int sx = static_cast<int>(rng() % spread) - spread / 2, sy = static_cast<int>(rng() % 4) - 1,
                  sz = static_cast<int>(rng() % spread) - spread / 2;
        if (!used.insert({sx, sy, sz}).second) continue;
        std::set<std::tuple<int, int, int, int>> fs;
        std::vector<Face> faces;
        const int n = 20 + static_cast<int>(rng() % 300);
        for (int i = 0; i < n; ++i) {
            Face f = face(rng() & 15, rng() & 15, rng() & 15, rng() % 6, rng() & 1, rng() % 3);
            f.orient = rng() & 7;
            for (int k = 0; k < 4; ++k) f.ao[k] = rng() % 5;
            if (fs.insert({f.x, f.y, f.z, f.dir}).second) faces.push_back(f);
        }
        const std::uint64_t key = keyBase + static_cast<std::uint64_t>(made);
        if (upload(r, key, sx * 16, sy * 16, sz * 16, faces, {0xFFFFFFFFU, 0xFF808080U, 0xFF40C0FFU}) == kOk) {
            if (keys) keys->push_back(key);
        }
        ++made;
    }
}

static int diff_pixels(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    int n = 0;
    for (std::size_t i = 0; i < a.size(); i += 4)
        for (int c = 0; c < 4; ++c)
            if (std::abs(a[i + c] - b[i + c]) > 2) { ++n; break; }
    return n;
}

static std::vector<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>> sorted(
    const std::vector<Renderer::Draw>& d) {
    std::vector<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>> v;
    for (const auto& x : d) v.emplace_back(x.stream, x.slot, x.first, x.count);
    std::sort(v.begin(), v.end());
    return v;
}

int main() {
    Renderer r;
    Status st;
    Config cfg;
    cfg.preferSoftware = true;
    const int rc = r.init(cfg, st);
    if (rc == kErrNoLoader || rc == kErrInstance || rc == kErrNoDevice) {
        std::printf("vk_terrain_test: ATLANDI (Vulkan 1.2 cihazi yok: %s)\n", st.why);
        return 0;
    }
    std::printf("cihaz: %s (api %u.%u, transfer kuyrugu %s, havuz %u MB, pipeline %.1f ms)\n", st.device,
                VK_API_VERSION_MAJOR(st.api), VK_API_VERSION_MINOR(st.api), st.transferQueue ? "ayri" : "ortak",
                st.poolBytes >> 20U, st.pipelineMs);
    if (rc != kOk) {
        std::printf("init basarisiz: %d %s\n", rc, st.why);
        return 1;
    }
    if (!setup(r)) {
        std::printf("kurulum basarisiz\n");
        return 1;
    }
    std::vector<std::uint8_t> img, img2;
    std::vector<float> depth;
    const float down[3] = {0, -1, 0}, upZ[3] = {0, 0, -1}, fwdZ[3] = {0, 0, 1}, upY[3] = {0, 1, 0};

    std::printf("[1] zemin: sarim, arka plan, derinlik\n");
    {
        // 16x16 +Y yüzü (y=0 bloklarının üstü = dünya y 1). x>=8 sprite 0 (kırmızı), x<8 sprite 1 (yeşil);
        // z>=8 palet 1 (yarı parlak).
        std::vector<Face> fl;
        for (int x = 0; x < 16; ++x)
            for (int z = 0; z < 16; ++z) fl.push_back(face(x, 0, z, 1, x >= 8 ? 0 : 1, z >= 8 ? 1 : 0));
        CHECK(upload(r, 1, 0, 0, 0, fl, {0xFFFFFFFFU, 0xFF808080U}) == kOk);
        const double cam[3] = {8.0, 10.0, 8.0};
        FrameParams p = frame(cam, down, upZ, 90.0F);
        p.gpuCull = false;
        CHECK(r.render(p) == kOk);
        CHECK(r.read_back(img, &depth) == kOk);
        const FrameStats s = r.stats();
        CHECK(s.sections == 1 && s.visible == 1 && s.drawsCompact == 1);
        // merkez: zemin (sarım yanlışsa arka yüz sayılır ve hiçbir şey çizilmez)
        const Px c = px(img, W / 2 + 4, H / 2 + 4);
        std::printf("  merkez piksel %d %d %d %d, derinlik %.6f\n", c.r, c.g, c.b, c.a, depth[(H / 2) * W + W / 2]);
        CHECK(c.a == 255);
        // köşe: zeminin dışı (kamera 9 blok yukarıda, 90°: görüş ±9 > ±8)
        const Px bg = px(img, 0, 0);
        CHECK(bg.a == 0 && bg.r == 0);
        CHECK(depth[0] == 1.0F);
        const float rel[3] = {0, -9, 0};
        const float want = window_depth(p, rel);
        CHECK(std::fabs(depth[(H / 2) * W + W / 2] - want) < 2e-4F);

        std::printf("[2] yon: sag = +X kirmizi, sol = yesil, alt satirlar = +Z yari parlak\n");
        const Px rightTop = px(img, W / 2 + 10, H / 2 + 10), leftTop = px(img, W / 2 - 10, H / 2 + 10);
        const Px rightBottom = px(img, W / 2 + 10, H / 2 - 10);
        std::printf("  sag-ust %d,%d,%d  sol-ust %d,%d,%d  sag-alt %d,%d,%d\n", rightTop.r, rightTop.g, rightTop.b,
                    leftTop.r, leftTop.g, leftTop.b, rightBottom.r, rightBottom.g, rightBottom.b);
        CHECK(rightTop.r > 240 && rightTop.g < 10);
        CHECK(leftTop.g > 240 && leftTop.r < 10);
        CHECK(rightBottom.r > 120 && rightBottom.r < 136);  // palet 0xFF808080 = 128/255
        // GPU eleme yolu aynı görüntüyü verir
        p.gpuCull = true, p.hiz = false;
        CHECK(r.render(p) == kOk);
        CHECK(r.read_back(img2, nullptr) == kOk);
        CHECK(diff_pixels(img, img2) == 0);
        // kameranın altından bakınca üst yüz görünmez (yön eleme + arka yüz)
        const double below[3] = {8.0, -10.0, 8.0};
        const float upDir[3] = {0, 1, 0};
        FrameParams q = frame(below, upDir, upZ, 90.0F);
        q.gpuCull = false;
        CHECK(r.render(q) == kOk);
        CHECK(r.read_back(img2, nullptr) == kOk);
        CHECK(px(img2, W / 2, H / 2).a == 0);
        CHECK(r.remove_section(1));
    }

    std::printf("[3] genis paket: kose basina isik\n");
    {
        Renderer r3;
        Status s3;
        CHECK(r3.init(cfg, s3) == kOk);
        CHECK(setup(r3, false));
        Face f = face(8, 0, 8, 1, 0, 0);
        // +Y: V = +X; köşe 2,3 (t=1) x+1 tarafı karanlık
        f.block[0] = f.block[1] = 240, f.block[2] = f.block[3] = 16;
        f.sky[0] = f.sky[1] = f.sky[2] = f.sky[3] = 0;
        CHECK(upload(r3, 7, 0, 0, 0, {f}, {0xFFFFFFFFU}, true) == kOk);
        const double cam[3] = {8.5, 1.6, 8.5};
        FrameParams p = frame(cam, down, upZ, 90.0F);
        p.gpuCull = false;
        CHECK(r3.render(p) == kOk);
        CHECK(r3.read_back(img, nullptr) == kOk);
        CHECK(r3.stats().drawsWide == 1 && r3.stats().drawsCompact == 0);
        const Px left = px(img, W / 2 - 20, H / 2), right = px(img, W / 2 + 20, H / 2);
        std::printf("  sol %d sag %d\n", left.r, right.r);
        CHECK(left.a == 255 && right.a == 255);
        CHECK(left.r > right.r + 60);
        r3.shutdown();
    }

    std::printf("[4] CPU (SIMD) ve GPU (compute) eleme ayni\n");
    {
        std::mt19937 rng(71);
        std::vector<std::uint64_t> keys;
        random_scene(r, rng, 600, 24, 1000, &keys);
        CHECK(keys.size() == 600);
        const double cams[3][3] = {{3.5, 20.2, -7.25}, {-40.0, 5.0, 33.0}, {100.0, 60.0, 100.0}};
        const float fwds[3][3] = {{0.3F, -0.4F, 1.0F}, {1.0F, -0.1F, -0.6F}, {-1.0F, -0.7F, -1.0F}};
        for (int i = 0; i < 3; ++i) {
            FrameParams p = frame(cams[i], fwds[i], upY, 70.0F);
            p.gpuCull = false;
            CHECK(r.render(p) == kOk);
            CHECK(r.read_back(img, nullptr) == kOk);
            std::vector<Renderer::Draw> cpu, gpu;
            CHECK(r.read_draws(cpu) == kOk);
            const FrameStats sc = r.stats();
            p.gpuCull = true, p.hiz = false;
            CHECK(r.render(p) == kOk);
            CHECK(r.read_back(img2, nullptr) == kOk);
            CHECK(r.read_draws(gpu) == kOk);
            const FrameStats sg = r.stats();
            const int d = diff_pixels(img, img2);
            std::printf("  kamera %d: cizim cpu %zu gpu %zu, gorunur %u/%u, elenen %u/%u, farkli piksel %d\n", i,
                        cpu.size(), gpu.size(), sc.visible, sg.visible, sc.frustumCulled, sg.frustumCulled, d);
            CHECK(!cpu.empty());
            CHECK(sorted(cpu) == sorted(gpu));
            CHECK(sc.visible == sg.visible && sc.frustumCulled == sg.frustumCulled);
            CHECK(d == 0);
        }

        std::printf("[5] frustum: arkadaki bolumler elenir\n");
        const double cam[3] = {0, 8, -300};
        const float back[3] = {0, 0, -1};
        FrameParams p = frame(cam, back, upY, 70.0F);  // sahneye sırtı dönük
        for (int g = 0; g < 2; ++g) {
            p.gpuCull = g == 1;
            CHECK(r.render(p) == kOk);
            r.finish();
            std::vector<Renderer::Draw> d;
            CHECK(r.read_draws(d) == kOk);
            CHECK(d.empty());
            CHECK(r.stats().visible == 0 && r.stats().frustumCulled == 600);
        }
        for (std::uint64_t k : keys) CHECK(r.remove_section(k));
    }

    std::printf("[6] Hi-Z: duvar arkasi elenir, goruntu ayni\n");
    {
        // z=0 düzleminde 5x5 bölümlük kesintisiz -Z duvarı (yüzler z=0), arkasında (z>=32) rastgele bölümler.
        std::vector<Face> wall;
        for (int x = 0; x < 16; ++x)
            for (int y = 0; y < 16; ++y) wall.push_back(face(x, y, 0, 2, 0, 0));
        int k = 0;
        for (int sx = -2; sx <= 2; ++sx)
            for (int sy = -2; sy <= 2; ++sy) CHECK(upload(r, 5000 + (k++), sx * 16, sy * 16, 0, wall, {0xFFFFFFFFU}) == kOk);
        std::mt19937 rng(5);
        std::vector<std::uint64_t> keys;
        std::vector<Face> cube;
        for (int i = 0; i < 6; ++i)
            for (int a = 0; a < 16; ++a)
                for (int b = 0; b < 16; ++b) {
                    int x = a, y = b, z = 0;
                    if (i < 2) x = a, y = i ? 15 : 0, z = b;
                    else if (i < 4) x = a, y = b, z = i == 3 ? 15 : 0;
                    else x = i == 5 ? 15 : 0, y = a, z = b;
                    cube.push_back(face(x, y, z, i, 1, 0));
                }
        for (int sx = -2; sx <= 2; ++sx)
            for (int sy = -2; sy <= 1; ++sy)
                for (int sz = 2; sz <= 4; ++sz) {
                    const std::uint64_t key = 9000 + keys.size();
                    CHECK(upload(r, key, sx * 16, sy * 16, sz * 16, cube, {0xFFFFFFFFU}) == kOk);
                    keys.push_back(key);
                }
        const double cam[3] = {8.0, 8.0, -12.0};
        FrameParams p = frame(cam, fwdZ, upY, 70.0F);
        p.gpuCull = true, p.hiz = false;
        CHECK(r.render(p) == kOk);
        CHECK(r.read_back(img, nullptr) == kOk);
        CHECK(r.stats().hizCulled == 0);
        const std::uint32_t visNoHiz = r.stats().visible;
        p.hiz = true;
        for (int f = 0; f < 3; ++f) CHECK(r.render(p) == kOk);  // 1. kare piramidi kurar, sonrakiler kullanır
        CHECK(r.read_back(img2, nullptr) == kOk);
        const FrameStats s = r.stats();
        std::printf("  Hi-Z kapali gorunur %u, acik gorunur %u, Hi-Z elenen %u, farkli piksel %d\n", visNoHiz,
                    s.visible, s.hizCulled, diff_pixels(img, img2));
        CHECK(s.hizCulled >= 40);
        CHECK(diff_pixels(img, img2) == 0);
        // kamera sıçrarsa Hi-Z o kare kullanılmaz (yanlış gizleme yok)
        const double jump[3] = {8.0, 8.0, 90.0};
        FrameParams q = frame(jump, fwdZ, upY, 70.0F);
        q.hiz = true;
        CHECK(r.render(q) == kOk);
        r.finish();
        CHECK(r.stats().hizCulled == 0);
        for (std::uint64_t key : keys) r.remove_section(key);
        for (int i = 0; i < 25; ++i) r.remove_section(5000 + i);
    }

    std::printf("[7] havuz: sil/yukle sizdirmaz, gecersiz paket reddedilir\n");
    {
        const double cam[3] = {0, 0, 0};
        FrameParams p = frame(cam, fwdZ, upY, 70.0F);
        for (int i = 0; i < 3; ++i) CHECK(r.render(p) == kOk);
        r.finish();
        CHECK(r.stats().poolUsedUnits == 0 && r.stats().sections == 0);
        std::mt19937 rng(9);
        for (int round = 0; round < 4; ++round) {
            std::vector<std::uint64_t> keys;
            random_scene(r, rng, 1500, 40, 20000 + round * 5000, &keys);
            // aynı anahtarla yeniden yükleme eskiyi değiştirir
            random_scene(r, rng, 200, 40, 20000 + round * 5000);  // ilk 200 anahtar yeniden yüklenir
            CHECK(r.render(p) == kOk);
            for (std::uint64_t k : keys) r.remove_section(k);
        }
        for (int i = 0; i < 3; ++i) CHECK(r.render(p) == kOk);
        r.finish();
        CHECK(r.stats().poolUsedUnits == 0 && r.stats().sections == 0);
        const auto t0 = std::chrono::steady_clock::now();
        std::vector<Face> one = {face(1, 2, 3, 4, 1, 0)};
        for (int i = 0; i < 50; ++i) CHECK(upload(r, 77, 0, 0, 0, one, {0xFFFFFFFFU}) == kOk);  // değiştirme
        CHECK(r.section_count() == 1);
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 50;
        std::printf("  kucuk bolum yukleme %.1f us\n", us);
        Face bad = face(1, 2, 3, 4, 1, 5);  // palet dışı
        CHECK(upload(r, 78, 0, 0, 0, {bad}, {0xFFFFFFFFU}) == -kErrArgs);
        bad = face(1, 2, 3, 4, 9, 0);       // sprite dışı
        CHECK(upload(r, 78, 0, 0, 0, {bad}, {0xFFFFFFFFU}) == -kErrArgs);
        std::uint64_t evil = encode_compact(face(0, 0, 0, 0, 0, 0)) | (7ULL << 12);  // yön 7
        CHECK(r.upload_section(79, 0, 0, 0, nullptr, 0, &evil, 1, nullptr, 0) == -kErrArgs);
        CHECK(r.section_count() == 1);
        CHECK(r.remove_section(77) && !r.remove_section(77));
    }
    r.shutdown();

    std::printf("[8] pipeline onbellegi + disa aktarim\n");
    {
        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() / "ppl-vkt-cache-test";
        std::error_code ec;
        fs::remove_all(dir, ec);
        const std::string d = dir.string();
        Config c = cfg;
        c.cacheDir = d.c_str();
        {
            Renderer a;
            Status sa;
            CHECK(a.init(c, sa) == kOk);
            CHECK(sa.cacheStatus == kCacheMissing);
            std::printf("  ilk acilis %.1f ms (%s)\n", sa.pipelineMs, cache_status_text(sa.cacheStatus));
        }
        {
            Renderer b;
            Status sb;
            CHECK(b.init(c, sb) == kOk);
            std::printf("  ikinci acilis %.1f ms (%s)\n", sb.pipelineMs, cache_status_text(sb.cacheStatus));
            CHECK(sb.cacheStatus == kCacheOk);
        }
        fs::remove_all(dir, ec);
        Config e = cfg;
        e.exportImages = true;
        Renderer x;
        Status sx;
        const int xr = x.init(e, sx);
        if (xr == kErrNoInterop || xr == kErrNoDevice) {
            std::printf("  disa aktarim yok (%s): atlandi\n", sx.why);
        } else {
            CHECK(xr == kOk);
            CHECK(x.ensure_targets(W, H) >= 0);
            SharedImage si;
            CHECK(x.export_image(0, si) == kOk && si.handle >= 0 && si.size >= W * H * 4U);
            CHECK(x.export_image(1, si) == kOk && si.format == 1);
            std::vector<std::uint8_t> v;
            CHECK(x.read_back(v, nullptr) == -kErrState);  // paylaşımlı görüntüler test okumasına kapalı
#ifndef _WIN32
            // fd'ler GL'ye verilmediği için burada kapatılır
#endif
        }
    }
    std::printf(g_fail ? "vk_terrain_test: %d HATA\n" : "vk_terrain_test: OK\n", g_fail);
    return g_fail ? 1 : 0;
}
