// perf_args.cpp — v7.1 bkz. perf_args.h
#include "perf_args.h"

#include <algorithm>
#include <cstdlib>
#include <thread>

#include "platform.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace hl {

int perf_bg_threads(int cores) {
    if (cores <= 0) return 0;
    // render thread + Sodium derleyicileri + ses/ağ için yer: çekirdeklerin yarısı, 1-8 arası (vanilla: çekirdek-1, en çok 255).
    return std::clamp(cores / 2, 1, 8);
}

std::vector<std::string> perf_jvm_args(const Config& c, int cores) {
    std::vector<std::string> a;
    a.push_back("-Dhybridengine.vkcache=" + U(data_dir() / "vk_shader_cache"));
    if (cores < 0) cores = static_cast<int>(std::thread::hardware_concurrency());
    if (const int bg = perf_bg_threads(cores); bg > 0) {
        a.push_back("-Dmax.bg.threads=" + std::to_string(bg));
        // GC iş parçacıkları da oyunla yarışmasın (G1/ZGC ikisi de okur).
        a.push_back("-XX:ParallelGCThreads=" + std::to_string(std::clamp(cores / 2, 2, 8)));
        a.push_back("-XX:ConcGCThreads=" + std::to_string(std::clamp(cores / 4, 1, 4)));
    }
    (void)c;
    return a;
}

std::string perf_apply_gpu_preference(const Config& c, const std::string& javaPath) {
    if (!c.gpuHigh) return "";
#ifdef _WIN32
    if (javaPath.empty()) return "";
    const std::wstring name = P(javaPath).wstring(), data = L"GpuPreference=2;";  // 2 = yüksek performans
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\DirectX\\UserGpuPreferences", 0, nullptr, 0,
                        KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return "";
    wchar_t cur[64] = {};
    DWORD sz = sizeof(cur), type = 0;
    const bool same = RegQueryValueExW(k, name.c_str(), nullptr, &type, reinterpret_cast<BYTE*>(cur), &sz) == ERROR_SUCCESS &&
                      type == REG_SZ && data == cur;
    bool ok = same || RegSetValueExW(k, name.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(data.c_str()),
                                     static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    RegCloseKey(k);
    return ok && !same ? "Çift GPU: Java yüksek performanslı ekran kartında açılacak (Windows grafik tercihi)" : "";
#elif defined(__APPLE__)
    (void)javaPath;
    return "";  // macOS otomatik GPU geçişi sistemde
#else
    (void)javaPath;
    std::error_code ec;
    // NVIDIA PRIME render offload (sürücü varsa), yoksa Mesa DRI_PRIME (ikinci GPU).
    if (fs::exists("/proc/driver/nvidia/version", ec)) {
        setenv("__NV_PRIME_RENDER_OFFLOAD", "1", 0);
        setenv("__GLX_VENDOR_LIBRARY_NAME", "nvidia", 0);
        setenv("__VK_LAYER_NV_optimus", "NVIDIA_only", 0);
        return "Çift GPU: NVIDIA PRIME render offload açık";
    }
    int cards = 0;
    for (int i = 0; i < 4; ++i) cards += fs::exists("/sys/class/drm/card" + std::to_string(i) + "/device", ec) ? 1 : 0;
    if (cards >= 2) {
        setenv("DRI_PRIME", "1", 0);
        return "Çift GPU: DRI_PRIME=1 (ikinci ekran kartı)";
    }
    return "";
#endif
}

} // namespace hl
