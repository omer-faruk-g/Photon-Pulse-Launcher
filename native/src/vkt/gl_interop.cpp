// gl_interop.cpp — bkz. gl_interop.h. GL başlıklarına bağımlılık yok: gereken türler ve sabitler burada.
#include "gl_interop.h"

#include <cstdio>
#include <cstring>

#ifdef _WIN32
#define HGL_API __stdcall
#else
#define HGL_API
#endif

namespace hybrid::vkt {

namespace {

using GLenum = unsigned int;
using GLuint = unsigned int;
using GLint = int;
using GLsizei = int;
using GLboolean = unsigned char;
using GLuint64 = std::uint64_t;
using GLchar = char;

constexpr GLenum GL_TEXTURE_2D = 0x0DE1, GL_TEXTURE0 = 0x84C0, GL_TEXTURE_BINDING_2D = 0x8069;
constexpr GLenum GL_ACTIVE_TEXTURE = 0x84E0, GL_CURRENT_PROGRAM = 0x8B8D, GL_VERTEX_ARRAY_BINDING = 0x85B5;
constexpr GLenum GL_DEPTH_TEST = 0x0B71, GL_BLEND = 0x0BE2, GL_CULL_FACE = 0x0B44, GL_SCISSOR_TEST = 0x0C11;
constexpr GLenum GL_STENCIL_TEST = 0x0B90, GL_DEPTH_FUNC = 0x0B74, GL_DEPTH_WRITEMASK = 0x0B72;
constexpr GLenum GL_COLOR_WRITEMASK = 0x0C23, GL_LEQUAL = 0x0203, GL_TRIANGLES = 0x0004;
constexpr GLenum GL_SAMPLER_BINDING = 0x8919, GL_TEXTURE_MIN_FILTER = 0x2801, GL_TEXTURE_MAG_FILTER = 0x2800;
constexpr GLenum GL_NEAREST = 0x2600, GL_VERTEX_SHADER = 0x8B31, GL_FRAGMENT_SHADER = 0x8B30;
constexpr GLenum GL_COMPILE_STATUS = 0x8B81, GL_LINK_STATUS = 0x8B82, GL_EXTENSIONS = 0x1F03;
constexpr GLenum GL_NUM_EXTENSIONS = 0x821D, GL_RGBA8 = 0x8058, GL_R32F = 0x822E;
constexpr GLenum GL_TEXTURE_TILING_EXT = 0x9580, GL_OPTIMAL_TILING_EXT = 0x9584;
constexpr GLenum GL_DEDICATED_MEMORY_OBJECT_EXT = 0x9581, GL_DEVICE_UUID_EXT = 0x9597;
constexpr GLenum GL_HANDLE_TYPE_OPAQUE_FD_EXT = 0x9586, GL_HANDLE_TYPE_OPAQUE_WIN32_EXT = 0x9587;
constexpr GLenum GL_LAYOUT_SHADER_READ_ONLY_EXT = 0x9591, GL_LAYOUT_GENERAL_EXT = 0x958D;
constexpr GLenum GL_TEXTURE_MAX_LEVEL = 0x813D, GL_TEXTURE_BASE_LEVEL = 0x813C;

const char* kVs = R"(#version 330 core
out vec2 uv;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";
const char* kFs = R"(#version 330 core
uniform sampler2D uColor;
uniform sampler2D uDepth;
in vec2 uv;
out vec4 fragColor;
void main() {
    float z = texture(uDepth, uv).r;
    if (z >= 1.0) discard;
    fragColor = texture(uColor, uv);
    gl_FragDepth = z;
}
)";

} // namespace

struct GlInterop::Fn {
#define HGL_FNS(X)                                                                                          \
    X(void, glGetIntegerv, (GLenum, GLint*))                                                                \
    X(void, glGetBooleanv, (GLenum, GLboolean*))                                                            \
    X(GLboolean, glIsEnabled, (GLenum))                                                                     \
    X(void, glEnable, (GLenum))                                                                             \
    X(void, glDisable, (GLenum))                                                                            \
    X(void, glDepthFunc, (GLenum))                                                                          \
    X(void, glDepthMask, (GLboolean))                                                                       \
    X(void, glColorMask, (GLboolean, GLboolean, GLboolean, GLboolean))                                      \
    X(const unsigned char*, glGetStringi, (GLenum, GLuint))                                                 \
    X(void, glGenTextures, (GLsizei, GLuint*))                                                              \
    X(void, glDeleteTextures, (GLsizei, const GLuint*))                                                     \
    X(void, glBindTexture, (GLenum, GLuint))                                                                \
    X(void, glActiveTexture, (GLenum))                                                                      \
    X(void, glTexParameteri, (GLenum, GLenum, GLint))                                                       \
    X(void, glBindSampler, (GLuint, GLuint))                                                                \
    X(void, glCopyImageSubData, (GLuint, GLenum, GLint, GLint, GLint, GLint, GLuint, GLenum, GLint, GLint,  \
                                 GLint, GLint, GLsizei, GLsizei, GLsizei))                                  \
    X(GLuint, glCreateShader, (GLenum))                                                                     \
    X(void, glShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*))                          \
    X(void, glCompileShader, (GLuint))                                                                      \
    X(void, glGetShaderiv, (GLuint, GLenum, GLint*))                                                        \
    X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*))                                       \
    X(void, glDeleteShader, (GLuint))                                                                       \
    X(GLuint, glCreateProgram, ())                                                                          \
    X(void, glAttachShader, (GLuint, GLuint))                                                               \
    X(void, glLinkProgram, (GLuint))                                                                        \
    X(void, glGetProgramiv, (GLuint, GLenum, GLint*))                                                       \
    X(void, glDeleteProgram, (GLuint))                                                                      \
    X(void, glUseProgram, (GLuint))                                                                         \
    X(GLint, glGetUniformLocation, (GLuint, const GLchar*))                                                 \
    X(void, glUniform1i, (GLint, GLint))                                                                    \
    X(void, glGenVertexArrays, (GLsizei, GLuint*))                                                          \
    X(void, glDeleteVertexArrays, (GLsizei, const GLuint*))                                                 \
    X(void, glBindVertexArray, (GLuint))                                                                    \
    X(void, glDrawArrays, (GLenum, GLint, GLsizei))                                                         \
    X(void, glFinish, ())                                                                                   \
    X(void, glCreateMemoryObjectsEXT, (GLsizei, GLuint*))                                                   \
    X(void, glDeleteMemoryObjectsEXT, (GLsizei, const GLuint*))                                             \
    X(void, glMemoryObjectParameterivEXT, (GLuint, GLenum, const GLint*))                                   \
    X(void, glTexStorageMem2DEXT, (GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLuint, GLuint64))            \
    X(void, glGetUnsignedBytei_vEXT, (GLenum, GLuint, unsigned char*))
#define HGL_SEM_FNS(X)                                                                                      \
    X(void, glGenSemaphoresEXT, (GLsizei, GLuint*))                                                         \
    X(void, glDeleteSemaphoresEXT, (GLsizei, const GLuint*))                                                \
    X(void, glSignalSemaphoreEXT, (GLuint, GLuint, const GLuint*, GLuint, const GLuint*, const GLenum*))    \
    X(void, glWaitSemaphoreEXT, (GLuint, GLuint, const GLuint*, GLuint, const GLuint*, const GLenum*))
#define HGL_DECL(ret, name, args) ret(HGL_API* name) args = nullptr;
    HGL_FNS(HGL_DECL)
    HGL_SEM_FNS(HGL_DECL)
#ifdef _WIN32
    void(HGL_API* glImportMemoryWin32HandleEXT)(GLuint, GLuint64, GLenum, void*) = nullptr;
    void(HGL_API* glImportSemaphoreWin32HandleEXT)(GLuint, GLenum, void*) = nullptr;
#else
    void(HGL_API* glImportMemoryFdEXT)(GLuint, GLuint64, GLenum, GLint) = nullptr;
    void(HGL_API* glImportSemaphoreFdEXT)(GLuint, GLenum, GLint) = nullptr;
#endif
#undef HGL_DECL
};

bool GlInterop::init(GetProcFn getProc, std::uint8_t deviceUuid[16], bool& semaphores, char* why, std::size_t cap) {
    shutdown();
    semaphores = false;
    if (!getProc) {
        std::snprintf(why, cap, "GL fonksiyon yukleyicisi yok");
        return false;
    }
    gl_ = new Fn();
    Fn& g = *gl_;
    bool ok = true;
#define HGL_LOAD(ret, name, args)                                         \
    g.name = reinterpret_cast<ret(HGL_API*) args>(getProc(#name));         \
    if (!g.name) {                                                         \
        ok = false;                                                        \
        std::snprintf(why, cap, "GL fonksiyonu yok: %s", #name);           \
    }
    HGL_FNS(HGL_LOAD)
#undef HGL_LOAD
#ifdef _WIN32
    g.glImportMemoryWin32HandleEXT = reinterpret_cast<void(HGL_API*)(GLuint, GLuint64, GLenum, void*)>(
        getProc("glImportMemoryWin32HandleEXT"));
    g.glImportSemaphoreWin32HandleEXT =
        reinterpret_cast<void(HGL_API*)(GLuint, GLenum, void*)>(getProc("glImportSemaphoreWin32HandleEXT"));
    const bool memImport = g.glImportMemoryWin32HandleEXT != nullptr;
    const bool semImport = g.glImportSemaphoreWin32HandleEXT != nullptr;
    const char* memExt = "GL_EXT_memory_object_win32";
    const char* semExt = "GL_EXT_semaphore_win32";
#else
    g.glImportMemoryFdEXT =
        reinterpret_cast<void(HGL_API*)(GLuint, GLuint64, GLenum, GLint)>(getProc("glImportMemoryFdEXT"));
    g.glImportSemaphoreFdEXT = reinterpret_cast<void(HGL_API*)(GLuint, GLenum, GLint)>(getProc("glImportSemaphoreFdEXT"));
    const bool memImport = g.glImportMemoryFdEXT != nullptr;
    const bool semImport = g.glImportSemaphoreFdEXT != nullptr;
    const char* memExt = "GL_EXT_memory_object_fd";
    const char* semExt = "GL_EXT_semaphore_fd";
#endif
    if (!ok || !memImport) {
        if (ok) std::snprintf(why, cap, "%s yok", memExt);
        shutdown();
        return false;
    }
    // Uzantı listesi (fonksiyon işaretçisi her sürücüde güvenilir değil: adı da listede olmalı).
    GLint n = 0;
    g.glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    bool hasMem = false, hasMemPlat = false, hasSem = false, hasSemPlat = false, hasCopy = false;
    for (GLint i = 0; i < n; ++i) {
        const char* e = reinterpret_cast<const char*>(g.glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
        if (!e) continue;
        hasMem |= std::strcmp(e, "GL_EXT_memory_object") == 0;
        hasMemPlat |= std::strcmp(e, memExt) == 0;
        hasSem |= std::strcmp(e, "GL_EXT_semaphore") == 0;
        hasSemPlat |= std::strcmp(e, semExt) == 0;
        hasCopy |= std::strcmp(e, "GL_ARB_copy_image") == 0;
    }
    GLint major = 0;
    g.glGetIntegerv(0x821B /*GL_MAJOR_VERSION*/, &major);
    GLint minor = 0;
    g.glGetIntegerv(0x821C /*GL_MINOR_VERSION*/, &minor);
    hasCopy |= major > 4 || (major == 4 && minor >= 3);
    if (!hasMem || !hasMemPlat || !hasCopy) {
        std::snprintf(why, cap, "%s", !hasCopy ? "GL_ARB_copy_image yok" : "GL_EXT_memory_object yok");
        shutdown();
        return false;
    }
    if (hasSem && hasSemPlat && semImport) {
#define HGL_LOAD2(ret, name, args)                                 \
    g.name = reinterpret_cast<ret(HGL_API*) args>(getProc(#name)); \
    semaphores = semaphores && g.name != nullptr;
        semaphores = true;
        HGL_SEM_FNS(HGL_LOAD2)
#undef HGL_LOAD2
    }
    semaphores_ = semaphores;
    std::memset(deviceUuid, 0, 16);
    g.glGetUnsignedBytei_vEXT(GL_DEVICE_UUID_EXT, 0, deviceUuid);  // GL'nin çalıştığı ilk (tek) cihaz

    // Bindirme programı.
    auto compile = [&](GLenum type, const char* src) -> GLuint {
        const GLuint s = g.glCreateShader(type);
        g.glShaderSource(s, 1, &src, nullptr);
        g.glCompileShader(s);
        GLint okc = 0;
        g.glGetShaderiv(s, GL_COMPILE_STATUS, &okc);
        if (!okc) {
            char log[256] = {};
            g.glGetShaderInfoLog(s, sizeof(log) - 1, nullptr, log);
            std::snprintf(why, cap, "bindirme shader'i derlenmedi: %s", log);
            g.glDeleteShader(s);
            return 0;
        }
        return s;
    };
    GLint prevProgram = 0;
    g.glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
    const GLuint vs = compile(GL_VERTEX_SHADER, kVs), fs = compile(GL_FRAGMENT_SHADER, kFs);
    if (!vs || !fs) {
        if (vs) g.glDeleteShader(vs);
        if (fs) g.glDeleteShader(fs);
        shutdown();
        return false;
    }
    program_ = g.glCreateProgram();
    g.glAttachShader(program_, vs);
    g.glAttachShader(program_, fs);
    g.glLinkProgram(program_);
    g.glDeleteShader(vs);
    g.glDeleteShader(fs);
    GLint linked = 0;
    g.glGetProgramiv(program_, GL_LINK_STATUS, &linked);
    if (!linked) {
        std::snprintf(why, cap, "bindirme programi baglanamadi");
        shutdown();
        return false;
    }
    locColor_ = g.glGetUniformLocation(program_, "uColor");
    locDepth_ = g.glGetUniformLocation(program_, "uDepth");
    g.glUseProgram(program_);
    g.glUniform1i(locColor_, 0);
    g.glUniform1i(locDepth_, 1);
    g.glUseProgram(static_cast<GLuint>(prevProgram));
    GLint prevVao = 0;
    g.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);
    g.glGenVertexArrays(1, &vao_);
    std::snprintf(why, cap, "ok");
    return true;
}

void GlInterop::release_image(std::uint32_t& mem, std::uint32_t& tex) {
    if (!gl_) return;
    if (tex) gl_->glDeleteTextures(1, &tex);
    if (mem) gl_->glDeleteMemoryObjectsEXT(1, &mem);
    mem = tex = 0;
}

void GlInterop::shutdown() {
    if (gl_) {
        Fn& g = *gl_;
        release_image(memColor_, texColor_);
        release_image(memDepth_, texDepth_);
        release_image(memAtlas_, texAtlas_);
        release_image(memLight_, texLight_);
        if (semaphores_ && g.glDeleteSemaphoresEXT) {
            if (semReady_) g.glDeleteSemaphoresEXT(1, &semReady_);
            if (semDone_) g.glDeleteSemaphoresEXT(1, &semDone_);
        }
        if (program_) g.glDeleteProgram(program_);
        if (vao_) g.glDeleteVertexArrays(1, &vao_);
        delete gl_;
    }
    gl_ = nullptr;
    semaphores_ = false;
    program_ = vao_ = 0;
    semReady_ = semDone_ = 0;
    atlasW_ = atlasH_ = atlasLevels_ = 0;
}

bool GlInterop::import_one(Renderer& r, int which, std::uint32_t& mem, std::uint32_t& tex, char* why,
                           std::size_t cap) {
    Fn& g = *gl_;
    release_image(mem, tex);
    SharedImage si;
    if (r.export_image(which, si) != kOk) {
        std::snprintf(why, cap, "Vulkan goruntusu disa aktarilamadi (%d)", which);
        return false;
    }
    g.glCreateMemoryObjectsEXT(1, &mem);
    const GLint dedicated = 1;
    g.glMemoryObjectParameterivEXT(mem, GL_DEDICATED_MEMORY_OBJECT_EXT, &dedicated);
#ifdef _WIN32
    void* h = reinterpret_cast<void*>(static_cast<std::intptr_t>(si.handle));
    g.glImportMemoryWin32HandleEXT(mem, si.size, GL_HANDLE_TYPE_OPAQUE_WIN32_EXT, h);
    CloseHandle(h);  // GL tutamacın sahibi değil (OPAQUE_WIN32): içe aktarınca kapatılır
#else
    g.glImportMemoryFdEXT(mem, si.size, GL_HANDLE_TYPE_OPAQUE_FD_EXT, static_cast<GLint>(si.handle));  // fd'yi GL alır
#endif
    GLint prevTex = 0, prevActive = 0;
    g.glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActive);
    g.glActiveTexture(GL_TEXTURE0);
    g.glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);
    g.glGenTextures(1, &tex);
    g.glBindTexture(GL_TEXTURE_2D, tex);
    g.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_TILING_EXT, static_cast<GLint>(GL_OPTIMAL_TILING_EXT));
    g.glTexStorageMem2DEXT(GL_TEXTURE_2D, si.levels, si.format == 1 ? GL_R32F : GL_RGBA8, si.width, si.height, mem, 0);
    g.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_NEAREST));
    g.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_NEAREST));
    g.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    g.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, si.levels - 1);
    g.glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTex));
    g.glActiveTexture(static_cast<GLenum>(prevActive));
    if (which == 2) atlasW_ = si.width, atlasH_ = si.height, atlasLevels_ = si.levels;
    return true;
}

bool GlInterop::import_targets(Renderer& r, char* why, std::size_t cap) {
    if (!gl_) return false;
    return import_one(r, 0, memColor_, texColor_, why, cap) && import_one(r, 1, memDepth_, texDepth_, why, cap) &&
           (texLight_ || import_one(r, 3, memLight_, texLight_, why, cap));
}

bool GlInterop::import_atlas(Renderer& r, char* why, std::size_t cap) {
    if (!gl_) return false;
    return import_one(r, 2, memAtlas_, texAtlas_, why, cap);
}

bool GlInterop::import_semaphores(Renderer& r, char* why, std::size_t cap) {
    if (!gl_ || !semaphores_) return false;
    Fn& g = *gl_;
    for (int i = 0; i < 2; ++i) {
        const std::int64_t h = r.export_semaphore(i);
        if (h < 0) {
            std::snprintf(why, cap, "Vulkan semaforu disa aktarilamadi");
            return false;
        }
        GLuint& s = i == 0 ? semReady_ : semDone_;
        g.glGenSemaphoresEXT(1, &s);
#ifdef _WIN32
        void* hh = reinterpret_cast<void*>(static_cast<std::intptr_t>(h));
        g.glImportSemaphoreWin32HandleEXT(s, GL_HANDLE_TYPE_OPAQUE_WIN32_EXT, hh);
        CloseHandle(hh);
#else
        g.glImportSemaphoreFdEXT(s, GL_HANDLE_TYPE_OPAQUE_FD_EXT, static_cast<GLint>(h));
#endif
    }
    return true;
}

void GlInterop::before_vulkan(std::uint32_t glAtlas, std::uint32_t glLight, bool copyAtlas) {
    if (!gl_) return;
    Fn& g = *gl_;
    if (copyAtlas && glAtlas && texAtlas_)
        for (int l = 0; l < atlasLevels_; ++l) {
            const int w = atlasW_ >> l > 0 ? atlasW_ >> l : 1, h = atlasH_ >> l > 0 ? atlasH_ >> l : 1;
            g.glCopyImageSubData(glAtlas, GL_TEXTURE_2D, l, 0, 0, 0, texAtlas_, GL_TEXTURE_2D, l, 0, 0, 0, w, h, 1);
        }
    if (glLight && texLight_)
        g.glCopyImageSubData(glLight, GL_TEXTURE_2D, 0, 0, 0, 0, texLight_, GL_TEXTURE_2D, 0, 0, 0, 0, 16, 16, 1);
    if (semaphores_) {
        const GLuint tex[4] = {texAtlas_, texLight_, texColor_, texDepth_};
        const GLenum lay[4] = {GL_LAYOUT_SHADER_READ_ONLY_EXT, GL_LAYOUT_SHADER_READ_ONLY_EXT,
                               GL_LAYOUT_SHADER_READ_ONLY_EXT, GL_LAYOUT_SHADER_READ_ONLY_EXT};
        g.glSignalSemaphoreEXT(semReady_, 0, nullptr, 4, tex, lay);
    } else {
        g.glFinish();  // semafor yok: Vulkan kopyaları görmeden başlamasın (yavaş, yalnızca test/zorlama)
    }
}

void GlInterop::after_vulkan_composite() {
    if (!gl_ || !program_) return;
    Fn& g = *gl_;
    if (semaphores_) {
        const GLuint tex[4] = {texAtlas_, texLight_, texColor_, texDepth_};
        const GLenum lay[4] = {GL_LAYOUT_SHADER_READ_ONLY_EXT, GL_LAYOUT_SHADER_READ_ONLY_EXT,
                               GL_LAYOUT_SHADER_READ_ONLY_EXT, GL_LAYOUT_SHADER_READ_ONLY_EXT};
        g.glWaitSemaphoreEXT(semDone_, 0, nullptr, 4, tex, lay);
    }
    // Durumu kaydet.
    GLint prog = 0, vao = 0, active = 0, tex0 = 0, tex1 = 0, samp0 = 0, samp1 = 0, depthFunc = 0;
    GLboolean depthMask = 1, colorMask[4] = {1, 1, 1, 1};
    g.glGetIntegerv(GL_CURRENT_PROGRAM, &prog);
    g.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    g.glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    g.glActiveTexture(GL_TEXTURE0);
    g.glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex0);
    g.glGetIntegerv(GL_SAMPLER_BINDING, &samp0);
    g.glActiveTexture(GL_TEXTURE0 + 1);
    g.glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex1);
    g.glGetIntegerv(GL_SAMPLER_BINDING, &samp1);
    g.glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
    g.glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
    g.glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
    const GLenum caps[5] = {GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST};
    GLboolean was[5];
    for (int i = 0; i < 5; ++i) was[i] = g.glIsEnabled(caps[i]);

    // Bindir.
    g.glEnable(GL_DEPTH_TEST);
    g.glDepthFunc(GL_LEQUAL);
    g.glDepthMask(1);
    g.glColorMask(1, 1, 1, 1);
    for (int i = 1; i < 5; ++i) g.glDisable(caps[i]);
    g.glUseProgram(program_);
    g.glBindVertexArray(vao_);
    g.glBindTexture(GL_TEXTURE_2D, texDepth_);  // birim 1 etkin
    g.glBindSampler(1, 0);
    g.glActiveTexture(GL_TEXTURE0);
    g.glBindTexture(GL_TEXTURE_2D, texColor_);
    g.glBindSampler(0, 0);
    g.glDrawArrays(GL_TRIANGLES, 0, 3);

    // Geri yükle.
    g.glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(tex0));
    g.glBindSampler(0, static_cast<GLuint>(samp0));
    g.glActiveTexture(GL_TEXTURE0 + 1);
    g.glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(tex1));
    g.glBindSampler(1, static_cast<GLuint>(samp1));
    g.glActiveTexture(static_cast<GLenum>(active));
    g.glBindVertexArray(static_cast<GLuint>(vao));
    g.glUseProgram(static_cast<GLuint>(prog));
    g.glDepthFunc(static_cast<GLenum>(depthFunc));
    g.glDepthMask(depthMask);
    g.glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
    for (int i = 0; i < 5; ++i) (was[i] ? g.glEnable : g.glDisable)(caps[i]);
}

} // namespace hybrid::vkt
