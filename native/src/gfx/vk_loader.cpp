// vk_loader.cpp — LoadLibraryW / dlopen ile Vulkan loader'ı.
#include "vk_loader.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <cstring>
#include <initializer_list>

namespace hybrid::gfx {

namespace {

void* lib_open(const char* path) {
#ifdef _WIN32
    // Yalnızca sistem klasöründen ve uygulama klasöründen: çalışma klasöründeki sahte dll yüklenmesin.
    wchar_t w[512];
    const int n = MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 512);
    if (n <= 0) return nullptr;
    const bool bare = std::strchr(path, '\\') == nullptr && std::strchr(path, '/') == nullptr;
    return reinterpret_cast<void*>(
        LoadLibraryExW(w, nullptr, bare ? LOAD_LIBRARY_SEARCH_SYSTEM32 : LOAD_LIBRARY_SEARCH_DEFAULT_DIRS));
#else
    return dlopen(path, RTLD_NOW | RTLD_LOCAL);
#endif
}

void lib_close(void* lib) {
#ifdef _WIN32
    FreeLibrary(reinterpret_cast<HMODULE>(lib));
#else
    dlclose(lib);
#endif
}

void* lib_sym(void* lib, const char* name) {
#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(lib), name));
#else
    return dlsym(lib, name);
#endif
}

} // namespace

bool VkLoader::open(const char* path) {
    close();
    missingEntry_ = false;
    if (path) {
        lib_ = lib_open(path);
    } else {
#if defined(_WIN32)
        lib_ = lib_open("vulkan-1.dll");
#elif defined(__ANDROID__)
        lib_ = lib_open("libvulkan.so");
#elif defined(__APPLE__)
        // v7.0 macOS: Vulkan yalnızca MoltenVK ile. Önce Vulkan loader'ı (LunarG SDK / Homebrew), yoksa doğrudan
        // MoltenVK (kendi vkGetInstanceProcAddr'ı var). Hiçbiri yoksa OpenGL 4.1 kalır.
        for (const char* p : {"libvulkan.1.dylib", "/usr/local/lib/libvulkan.1.dylib", "/opt/homebrew/lib/libvulkan.1.dylib",
                              "libMoltenVK.dylib", "/usr/local/lib/libMoltenVK.dylib", "/opt/homebrew/lib/libMoltenVK.dylib"})
            if ((lib_ = lib_open(p))) break;
#else
        lib_ = lib_open("libvulkan.so.1");
        if (!lib_) lib_ = lib_open("libvulkan.so");
#endif
    }
    if (!lib_) return false;
    void* s = lib_sym(lib_, "vkGetInstanceProcAddr");
    std::memcpy(&gipa_, &s, sizeof(gipa_));
    if (!gipa_) {
        close();
        missingEntry_ = true;
        return false;
    }
    return true;
}

void VkLoader::close() {
    if (lib_) lib_close(lib_);
    lib_ = nullptr;
    gipa_ = nullptr;
}

} // namespace hybrid::gfx
