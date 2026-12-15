// gl_interop.h — v7.1 hibrit hattın GL tarafı: Vulkan görüntülerini (GL_EXT_memory_object) ve semaforlarını
// (GL_EXT_semaphore) içe aktarır, oyunun blok atlası + ışık haritasını paylaşılan dokulara kopyalar ve Vulkan'ın
// çizdiği arazi rengini/derinliğini o an bağlı FBO'ya bindirir. GL fonksiyonları oyunun bağlamından alınır
// (glfwGetProcAddress / eglGetProcAddress). Dokunduğu GL durumunu okuyup geri yükler (Blaze3D/GlStateManager
// önbelleği bozulmasın). Yalnızca GL bağlamının iş parçacığından çağrılır.
#pragma once
#include <cstdint>

#include "renderer.h"

namespace hybrid::vkt {

using GetProcFn = void* (*)(const char*);

class GlInterop {
public:
    GlInterop() = default;
    ~GlInterop() { shutdown(); }
    GlInterop(const GlInterop&) = delete;
    GlInterop& operator=(const GlInterop&) = delete;

    // Fonksiyonları yükler, uzantıları denetler, bindirme programını derler. deviceUuid'e GL'nin GPU kimliğini yazar.
    // semaphores: GL_EXT_semaphore(_fd/_win32) var mı. Dönüş true = kullanılabilir.
    bool init(GetProcFn getProc, std::uint8_t deviceUuid[16], bool& semaphores, char* why, std::size_t whyCap);
    void shutdown();

    // Renderer'ın görüntülerini (yeniden) içe aktarır: hedef boyu ya da atlas değişince çağrılır.
    bool import_targets(Renderer& r, char* why, std::size_t whyCap);
    bool import_atlas(Renderer& r, char* why, std::size_t whyCap);
    bool import_semaphores(Renderer& r, char* why, std::size_t whyCap);

    // Kare: oyunun dokularını paylaşılan dokulara kopyalar ve Vulkan'a "hazır" der.
    // copyAtlas: atlas bu karede değiştiyse (animasyonlu doku tick'i ya da yeniden yükleme).
    void before_vulkan(std::uint32_t glAtlas, std::uint32_t glLight, bool copyAtlas);
    // Vulkan bitti semaforunu bekler (GPU tarafında; CPU durmaz) ve bağlı FBO'ya bindirir.
    void after_vulkan_composite();

    bool semaphores() const { return semaphores_; }
    std::uint32_t color_texture() const { return texColor_; }

private:
    bool import_one(Renderer& r, int which, std::uint32_t& mem, std::uint32_t& tex, char* why, std::size_t whyCap);
    void release_image(std::uint32_t& mem, std::uint32_t& tex);

    struct Fn;
    Fn* gl_ = nullptr;
    bool semaphores_ = false;
    std::uint32_t program_ = 0, vao_ = 0;
    int locColor_ = -1, locDepth_ = -1;
    std::uint32_t memColor_ = 0, memDepth_ = 0, memAtlas_ = 0, memLight_ = 0;
    std::uint32_t texColor_ = 0, texDepth_ = 0, texAtlas_ = 0, texLight_ = 0;
    std::uint32_t semReady_ = 0, semDone_ = 0;
    int atlasW_ = 0, atlasH_ = 0, atlasLevels_ = 0;
};

} // namespace hybrid::vkt
