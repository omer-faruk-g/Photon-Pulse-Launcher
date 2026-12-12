// vk_loader.h — Vulkan loader'ını çalışma anında yükler (bağlantı zamanı bağımlılığı yok).
// Windows: vulkan-1.dll, Linux: libvulkan.so.1 (yoksa libvulkan.so), Android: libvulkan.so.
// Loader yoksa yalnızca "yok" döner; hiçbir Vulkan sembolüne dokunulmaz, oyun çökmez.
#pragma once
#include "vk_min.h"

namespace hybrid::gfx {

class VkLoader {
public:
    VkLoader() = default;
    ~VkLoader() { close(); }
    VkLoader(const VkLoader&) = delete;
    VkLoader& operator=(const VkLoader&) = delete;

    // path == nullptr: platformun varsayılan adları denenir. Test için belirli bir yol verilebilir.
    bool open(const char* path = nullptr);
    void close();
    bool loaded() const { return lib_ != nullptr; }
    bool missing_entry() const { return missingEntry_; }  // kütüphane var ama vkGetInstanceProcAddr yok
    vk::PFN_GetInstanceProcAddr entry() const { return gipa_; }

private:
    void* lib_ = nullptr;
    vk::PFN_GetInstanceProcAddr gipa_ = nullptr;
    bool missingEntry_ = false;
};

} // namespace hybrid::gfx
