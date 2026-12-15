// gl_interop_test — v7.1 GL <-> Vulkan paylaşımı uçtan uca (Linux, EGL surfaceless; Mesa llvmpipe + lavapipe).
// Oyunun yaptığını taklit eder: GL'de atlas + ışık haritası dokuları ve renk/derinlik FBO'su; sol yarıya "Sodium'un
// daha yakın çizdiği" derinlik (0.5) yazılır. Vulkan zemini çizer, GL bindirir. Beklenen: sağ yarı Vulkan zemini
// (kırmızı) + doğru derinlik; sol yarı dokunulmamış (mavi, derinlik 0.5); GL durumu geri yüklenmiş.
// GL_EXT_memory_object_fd ya da aynı cihaz yoksa ATLANDI (0).
#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "vkt/gl_interop.h"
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

typedef unsigned int GLenum;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef float GLfloat;
typedef unsigned char GLboolean;
#define GLFN(ret, name, args) typedef ret(*PFN_##name) args; static PFN_##name name;
GLFN(void, glGenTextures, (GLsizei, GLuint*))
GLFN(void, glBindTexture, (GLenum, GLuint))
GLFN(void, glTexStorage2D, (GLenum, GLsizei, GLenum, GLsizei, GLsizei))
GLFN(void, glTexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*))
GLFN(void, glGenFramebuffers, (GLsizei, GLuint*))
GLFN(void, glBindFramebuffer, (GLenum, GLuint))
GLFN(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint))
GLFN(GLenum, glCheckFramebufferStatus, (GLenum))
GLFN(void, glViewport, (GLint, GLint, GLsizei, GLsizei))
GLFN(void, glClearColor, (GLfloat, GLfloat, GLfloat, GLfloat))
GLFN(void, glClearDepthf, (GLfloat))
GLFN(void, glClear, (unsigned))
GLFN(void, glEnable, (GLenum))
GLFN(void, glDisable, (GLenum))
GLFN(void, glScissor, (GLint, GLint, GLsizei, GLsizei))
GLFN(void, glDepthFunc, (GLenum))
GLFN(void, glDepthMask, (GLboolean))
GLFN(void, glGetIntegerv, (GLenum, GLint*))
GLFN(GLboolean, glIsEnabled, (GLenum))
GLFN(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*))
GLFN(void, glFinish, ())
GLFN(GLenum, glGetError, ())
GLFN(const unsigned char*, glGetString, (GLenum))

constexpr int W = 64, H = 64;

static void* gp(const char* n) { return reinterpret_cast<void*>(eglGetProcAddress(n)); }

int main() {
    auto getPlatformDisplay =
        reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    EGLDisplay dpy = getPlatformDisplay ? getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr)
                                        : EGL_NO_DISPLAY;
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, nullptr, nullptr)) {
        std::printf("gl_interop_test: ATLANDI (EGL yok)\n");
        return 0;
    }
    eglBindAPI(EGL_OPENGL_API);
    const EGLint ca[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 5, EGL_CONTEXT_OPENGL_PROFILE_MASK,
                         EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, ca);
    if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) {
        std::printf("gl_interop_test: ATLANDI (GL 4.5 baglami yok)\n");
        return 0;
    }
#define LOAD(name) name = reinterpret_cast<PFN_##name>(gp(#name));
    LOAD(glGenTextures) LOAD(glBindTexture) LOAD(glTexStorage2D) LOAD(glTexSubImage2D) LOAD(glGenFramebuffers)
    LOAD(glBindFramebuffer) LOAD(glFramebufferTexture2D) LOAD(glCheckFramebufferStatus) LOAD(glViewport)
    LOAD(glClearColor) LOAD(glClearDepthf) LOAD(glClear) LOAD(glEnable) LOAD(glDisable) LOAD(glScissor)
    LOAD(glDepthFunc) LOAD(glDepthMask) LOAD(glGetIntegerv) LOAD(glIsEnabled) LOAD(glReadPixels) LOAD(glFinish)
    LOAD(glGetError) LOAD(glGetString)
    std::printf("GL: %s / %s\n", glGetString(0x1F01), glGetString(0x1F02));

    GlInterop gi;
    std::uint8_t uuid[16];
    bool sem = false;
    char why[256];
    if (!gi.init(gp, uuid, sem, why, sizeof(why))) {
        std::printf("gl_interop_test: ATLANDI (%s)\n", why);
        return 0;
    }
    std::printf("GL paylasimi hazir, semafor %s\n", sem ? "var" : "yok (cit modu)");
    Renderer r;
    Status st;
    Config cfg;
    cfg.deviceUuid = uuid;
    cfg.exportImages = true;
    cfg.exportSemaphores = false;  // llvmpipe GL'de GL_EXT_semaphore yok: çit modu (oyunda gerçek sürücü semafor kullanır)
    cfg.preferSoftware = true;
    const int rc = r.init(cfg, st);
    if (rc == kErrNoDevice || rc == kErrNoLoader || rc == kErrInstance || rc == kErrNoInterop) {
        std::printf("gl_interop_test: ATLANDI (Vulkan: %s)\n", st.why);
        return 0;
    }
    CHECK(rc == kOk);
    std::printf("Vulkan: %s (GL ile ayni cihaz)\n", st.device);

    // GL dokuları: atlas 32x16 (sol kırmızı, sağ yeşil), ışık haritası 16x16 beyaz.
    GLuint glAtlas = 0, glLight = 0, color = 0, depth = 0, fbo = 0;
    std::vector<std::uint8_t> atlas(32 * 16 * 4);
    for (int i = 0; i < 32 * 16; ++i) {
        const bool left = (i % 32) < 16;
        atlas[i * 4] = left ? 255 : 0, atlas[i * 4 + 1] = left ? 0 : 255, atlas[i * 4 + 2] = 0, atlas[i * 4 + 3] = 255;
    }
    std::vector<std::uint8_t> light(16 * 16 * 4, 255);
    glGenTextures(1, &glAtlas);
    glBindTexture(0x0DE1, glAtlas);
    glTexStorage2D(0x0DE1, 1, 0x8058, 32, 16);
    glTexSubImage2D(0x0DE1, 0, 0, 0, 32, 16, 0x1908, 0x1401, atlas.data());
    glGenTextures(1, &glLight);
    glBindTexture(0x0DE1, glLight);
    glTexStorage2D(0x0DE1, 1, 0x8058, 16, 16);
    glTexSubImage2D(0x0DE1, 0, 0, 0, 16, 16, 0x1908, 0x1401, light.data());
    glGenTextures(1, &color);
    glBindTexture(0x0DE1, color);
    glTexStorage2D(0x0DE1, 1, 0x8058, W, H);
    glGenTextures(1, &depth);
    glBindTexture(0x0DE1, depth);
    glTexStorage2D(0x0DE1, 1, 0x8CAC /*DEPTH_COMPONENT32F*/, W, H);
    glBindTexture(0x0DE1, 0);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(0x8D40, fbo);
    glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, color, 0);
    glFramebufferTexture2D(0x8D40, 0x8D00, 0x0DE1, depth, 0);
    CHECK(glCheckFramebufferStatus(0x8D40) == 0x8CD5);
    glViewport(0, 0, W, H);

    const float uv[8] = {0, 0, 0.5F, 1, 0.5F, 0, 1, 1};
    CHECK(r.set_sprites(uv, 2, 0, 0) == kOk);
    CHECK(r.ensure_atlas(32, 16, 1) == 1);
    CHECK(gi.import_atlas(r, why, sizeof(why)));
    CHECK(r.ensure_targets(W, H) == 1);
    CHECK(gi.import_targets(r, why, sizeof(why)));

    std::vector<std::uint64_t> faces;
    for (int x = 0; x < 16; ++x)
        for (int z = 0; z < 16; ++z) {
            Face f{};
            f.x = x, f.z = z, f.dir = 1, f.sprite = x >= 8 ? 0 : 1;
            for (int k = 0; k < 4; ++k) f.block[k] = f.sky[k] = 240;
            faces.push_back(encode_compact(f));
        }
    const std::uint32_t pal = 0xFFFFFFFFU;
    CHECK(r.upload_section(1, 0, 0, 0, &pal, 1, faces.data(), static_cast<std::uint32_t>(faces.size()), nullptr, 0) == kOk);

    // Kamera 9 blok yukarıda aşağı bakıyor (vk_terrain_test [1] ile aynı), 90°.
    FrameParams p;
    const float t = 1.0F, n = 0.05F, fa = 1000.0F;
    float proj[16] = {t, 0, 0, 0, 0, t, 0, 0, 0, 0, (fa + n) / (n - fa), -1, 0, 0, 2 * fa * n / (n - fa), 0};
    // görünüm: sağ = +X, yukarı = -Z, ileri = -Y  ->  satırlar s=(1,0,0) u=(0,0,-1) -f=(0,1,0)
    const float view[16] = {1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1};
    for (int c = 0; c < 4; ++c)
        for (int rr = 0; rr < 4; ++rr) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += proj[k * 4 + rr] * view[c * 4 + k];
            p.mvp[c * 4 + rr] = s;
        }
    p.cam[0] = 8, p.cam[1] = 10, p.cam[2] = 8;
    p.fog[0] = p.fog[2] = 1e4F, p.fog[1] = p.fog[3] = 2e4F;
    for (float& s : p.shade) s = 1.0F;
    p.width = W, p.height = H;

    for (int frame = 0; frame < 3; ++frame) {
        // "Oyun": arka plan mavi, derinlik 1; sol yarıya Sodium'un daha yakın çizdiği bir şey (derinlik 0.5).
        glDisable(0x0C11);
        glDepthMask(1);
        glClearColor(0, 0, 1, 1);
        glClearDepthf(1.0F);
        glClear(0x4000 | 0x100);
        glEnable(0x0C11);
        glScissor(0, 0, W / 2, H);
        glClearDepthf(0.5F);
        glClear(0x100);
        glDisable(0x0C11);
        // bindirmenin geri yüklemesi gereken durum
        glDepthFunc(0x0204 /*GREATER*/);
        glDepthMask(0);
        glEnable(0x0B44 /*CULL_FACE*/);

        gi.before_vulkan(glAtlas, glLight, frame == 0);
        CHECK(r.render(p) == kOk);
        gi.after_vulkan_composite();
        CHECK(glGetError() == 0);
    }
    GLint df = 0, dm = 0;
    glGetIntegerv(0x0B74, &df);
    glGetIntegerv(0x0B72, &dm);
    CHECK(df == 0x0204 && dm == 0 && glIsEnabled(0x0B44) && !glIsEnabled(0x0B71 /*DEPTH_TEST*/));

    std::vector<std::uint8_t> px(W * H * 4);
    std::vector<float> dz(W * H);
    glReadPixels(0, 0, W, H, 0x1908, 0x1401, px.data());
    glReadPixels(0, 0, W, H, 0x1902, 0x1406, dz.data());
    auto at = [&](int c, int rr) { return &px[(rr * W + c) * 4]; };
    const std::uint8_t* right = at(W / 2 + 10, H / 2 + 10);
    const std::uint8_t* left = at(W / 2 - 10, H / 2 + 10);
    const std::uint8_t* corner = at(W - 1, H - 1);
    std::printf("sag %d,%d,%d derinlik %.5f | sol %d,%d,%d derinlik %.5f | kose %d,%d,%d\n", right[0], right[1],
                right[2], dz[(H / 2 + 10) * W + W / 2 + 10], left[0], left[1], left[2], dz[(H / 2 + 10) * W + W / 2 - 10],
                corner[0], corner[1], corner[2]);
    CHECK(right[0] > 240 && right[1] < 10 && right[2] < 10);      // Vulkan zemini (kırmızı)
    CHECK(left[2] > 240 && left[0] < 10);                          // Sodium'un yakın derinliği korunur
    CHECK(corner[2] > 240 && corner[0] < 10);                      // zemin dışı: oyunun arka planı
    CHECK(std::fabs(dz[(H / 2 + 10) * W + W / 2 + 10] - 0.99449F) < 1e-3F);
    CHECK(std::fabs(dz[(H / 2 + 10) * W + W / 2 - 10] - 0.5F) < 1e-6F);
    CHECK(std::fabs(dz[(H - 1) * W + W - 1] - 1.0F) < 1e-6F);

    gi.shutdown();
    r.shutdown();
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(dpy, ctx);
    eglTerminate(dpy);
    std::printf(g_fail ? "gl_interop_test: %d HATA\n" : "gl_interop_test: OK\n", g_fail);
    return g_fail ? 1 : 0;
}
