// gfx_test.cpp — v5.0 çift grafik arka ucu: loader yokken, sahte Vulkan fonksiyon tablosuyla (eksik fonksiyon,
// instance hatası, cihaz yok, karışık cihazlar, eksik uzantı) ve varsa gerçek sürücüyle (Mesa lavapipe) yoklama;
// OpenGL/Vulkan/VulkanMod özellik kapıları ve JSON raporları. Çökme yok, her yol bir durum kodu döndürmeli.
#include "../src/gfx/backend_impl.h"

#include <cstdio>
#include <cstring>
#include <string_view>

using namespace hybrid::gfx;
namespace vk = hybrid::vk;

static int g_fail = 0, g_pass = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (c) ++g_pass;                                                 \
        else { ++g_fail; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } \
    } while (0)

// ---- sahte Vulkan ----
namespace fake {
enum Mode { kNoCreate, kCreateFails, kNoDevices, kMixed };
Mode mode = kMixed;
int destroyed = 0;
vk::InstanceT* const kInst = reinterpret_cast<vk::InstanceT*>(0x1000);
vk::PhysicalDeviceT* const kDev0 = reinterpret_cast<vk::PhysicalDeviceT*>(0x2000);  // tümleşik 1.0, uzantısız
vk::PhysicalDeviceT* const kDev1 = reinterpret_cast<vk::PhysicalDeviceT*>(0x3000);  // harici 1.2 + timeline

vk::Result HVK_CALL create(const vk::InstanceCreateInfo* ci, const void*, vk::Instance* out) {
    if (!ci || ci->sType != vk::kStypeInstanceCreateInfo || !ci->pApplicationInfo) return -3;
    if (mode == kCreateFails) return -9;  // VK_ERROR_INCOMPATIBLE_DRIVER
    *out = kInst;
    return vk::kSuccess;
}
void HVK_CALL destroy(vk::Instance, const void*) { ++destroyed; }
vk::Result HVK_CALL version(std::uint32_t* v) { *v = vk::make_version(1, 3, 280); return vk::kSuccess; }
vk::Result HVK_CALL enumDev(vk::Instance, std::uint32_t* n, vk::PhysicalDevice* d) {
    if (mode == kNoDevices) { *n = 0; return vk::kSuccess; }
    if (*n < 2) return -1;
    d[0] = kDev0, d[1] = kDev1, *n = 2;
    return vk::kSuccess;
}
void fill(vk::PhysicalDevice pd, vk::PropsBuf* p) {
    std::memset(p, 0, sizeof(*p));
    if (pd == kDev0) {
        p->head.apiVersion = vk::make_version(1, 0, 61), p->head.deviceType = 1, p->head.vendorID = 0x8086;
        std::snprintf(p->head.deviceName, 256, "Eski Tumlesik");
    } else {
        p->head.apiVersion = vk::make_version(1, 2, 200), p->head.deviceType = 2, p->head.vendorID = 0x10DE;
        std::snprintf(p->head.deviceName, 256, "Sahte GeForce");
    }
}
void HVK_CALL props(vk::PhysicalDevice pd, vk::PropsBuf* p) { fill(pd, p); }
void HVK_CALL props2(vk::PhysicalDevice pd, vk::Properties2* p) {
    fill(pd, &p->properties);
    auto* drv = static_cast<vk::DriverProperties*>(p->pNext);
    if (pd == kDev1 && drv && drv->sType == vk::kStypePhysicalDeviceDriverProperties) {
        drv->driverID = 4;
        std::snprintf(drv->driverName, 256, "NVIDIA");
        std::snprintf(drv->driverInfo, 256, "999.99");
    }
}
vk::Result HVK_CALL exts(vk::PhysicalDevice pd, const char*, std::uint32_t* n, vk::ExtensionProperties* e) {
    if (pd == kDev0) { *n = 0; return vk::kSuccess; }
    std::snprintf(e[0].extensionName, 256, "VK_KHR_swapchain");
    std::snprintf(e[1].extensionName, 256, "VK_KHR_timeline_semaphore");
    *n = 2;
    return vk::kSuccess;
}
void HVK_CALL queues(vk::PhysicalDevice pd, std::uint32_t* n, vk::QueueFamilyProperties* q) {
    if (!q) { *n = 1; return; }
    q[0] = vk::QueueFamilyProperties{};
    q[0].queueFlags = pd == kDev1 ? 3U : 1U;  // harici: grafik + compute
    *n = 1;
}

template <class F> vk::VoidFn as(F f) {
    vk::VoidFn v;
    std::memcpy(&v, &f, sizeof(v));
    return v;
}
vk::VoidFn HVK_CALL gipa(vk::Instance, const char* name) {
    const std::string_view s(name);
    if (s == "vkCreateInstance") return mode == kNoCreate ? nullptr : as(&create);
    if (s == "vkEnumerateInstanceVersion") return as(&version);
    if (s == "vkDestroyInstance") return as(&destroy);
    if (s == "vkEnumeratePhysicalDevices") return as(&enumDev);
    if (s == "vkGetPhysicalDeviceProperties") return as(&props);
    if (s == "vkGetPhysicalDeviceProperties2") return as(&props2);
    if (s == "vkEnumerateDeviceExtensionProperties") return as(&exts);
    if (s == "vkGetPhysicalDeviceQueueFamilyProperties") return as(&queues);
    return nullptr;
}
} // namespace fake

static void test_loader_missing() {
    ProbeResult r = vk_probe(nullptr, "/yok/libvulkan-olmayan.so");
    CHECK(r.status == kProbeNoLoader);
#ifndef _WIN32
#ifdef __APPLE__
    r = vk_probe(nullptr, "/usr/lib/libSystem.B.dylib");  // yüklenir ama vkGetInstanceProcAddr yok
#else
    r = vk_probe(nullptr, "libm.so.6");  // yüklenir ama vkGetInstanceProcAddr yok
#endif
    CHECK(r.status == kProbeNoEntry);
#endif
}

static void test_fake() {
    fake::mode = fake::kNoCreate;
    CHECK(vk_probe(&fake::gipa).status == kProbeBadFunctions);
    fake::mode = fake::kCreateFails;
    CHECK(vk_probe(&fake::gipa).status == kProbeNoInstance);
    fake::mode = fake::kNoDevices;
    fake::destroyed = 0;
    CHECK(vk_probe(&fake::gipa).status == kProbeNoDevice);
    CHECK(fake::destroyed == 1);  // hata yolunda da instance kapatılır
    fake::mode = fake::kMixed;
    fake::destroyed = 0;
    const ProbeResult r = vk_probe(&fake::gipa);
    CHECK(r.status == kProbeOk);
    CHECK(fake::destroyed == 1);
    CHECK(r.deviceCount == 2);
    CHECK(std::strcmp(r.best.name, "Sahte GeForce") == 0);  // harici seçilir
    CHECK(r.best.driverId == 4);
    CHECK(std::strcmp(driver_id_name(r.best.driverId), "NVIDIA") == 0);
    CHECK(r.best.caps & kCapVk12);
    CHECK(!(r.best.caps & kCapVk13));
    CHECK(r.best.caps & kCapTimeline);       // uzantıdan
    CHECK(!(r.best.caps & kCapDynRendering)); // 1.2 + uzantı yok
    CHECK(r.best.caps & kCapSwapchain);
    CHECK(r.best.caps & kCapCompute);
    CHECK(!(r.best.caps & kCapSoftware));
    char js[1024];
    CHECK(probe_json(r, js, sizeof(js)) > 0);
    CHECK(std::strstr(js, "\"device\":\"Sahte GeForce\"") != nullptr);
    CHECK(std::strstr(js, "\"api\":\"1.2.200\"") != nullptr);
    CHECK(probe_json(r, js, 20) == -1 && js[0] == 0);  // sığmazsa boş + -1
}

static void test_real() {
    const ProbeResult r = vk_probe(nullptr);
    char js[2048];
    probe_json(r, js, sizeof(js));
    std::printf("gercek yoklama: %s\n", js);
    CHECK(r.status >= kProbeOk && r.status <= kProbeBadFunctions);
    if (r.status == kProbeOk && std::strstr(r.best.name, "llvmpipe")) CHECK(r.best.caps & kCapSoftware);
}

static void test_gates() {
    const std::uint32_t all = kAllFeatures;
    GlInfo gl;
    gl.major = 4, gl.minor = 6, gl.renderer = "NVIDIA GeForce RTX 3060/PCIe/SSE2";
    Selection s = select_backend(Kind::OpenGL, all, gl, nullptr, nullptr);
    CHECK(s.allowed == all && s.why[0] == 0 && std::strcmp(s.name, "OpenGL") == 0);

    gl.major = 3, gl.minor = 3;
    s = select_backend(Kind::OpenGL, all, gl, nullptr, nullptr);
    CHECK((s.allowed & kFeatRenderScale) && !(s.allowed & kFeatFrameGen) && !(s.allowed & kFeatHiZ));
    CHECK(std::strstr(s.why, "kare uretimi: OpenGL 4.3") != nullptr);
    gl.extra = kCapGlCopyImage;  // yalnızca ARB_copy_image: kare üretimi açılır, Hi-Z kapalı kalır
    s = select_backend(Kind::OpenGL, all, gl, nullptr, nullptr);
    CHECK((s.allowed & kFeatFrameGen) && !(s.allowed & kFeatHiZ));
    gl.extra = kCapGlCopyImage | kCapGlCompute;  // ARB uzantıları Java'da bulundu
    s = select_backend(Kind::OpenGL, all, gl, nullptr, nullptr);
    CHECK(s.allowed == all);

    gl = GlInfo{};
    gl.major = 4, gl.minor = 5, gl.renderer = "llvmpipe (LLVM 17.0.6, 256 bits)";
    s = select_backend(Kind::OpenGL, all, gl, nullptr, nullptr);
    CHECK((s.caps & kCapSoftware) && (s.allowed & kFeatRenderScale) && !(s.allowed & kFeatHiZ));

    gl.renderer = "zink Vulkan 1.3(Adreno (TM) 740 (QUALCOMM_PROPRIETARY))";
    s = select_backend(Kind::OpenGL, all, gl, nullptr, nullptr);
    CHECK((s.caps & kCapZink) && (s.caps & kCapMobile) && std::strcmp(s.detail, "Zink") == 0);

    gl = GlInfo{};  // GL 2.1
    gl.major = 2, gl.minor = 1;
    s = select_backend(Kind::OpenGL, kFeatRenderScale | kFeatZoom, gl, nullptr, nullptr);
    CHECK(s.allowed == kFeatZoom);

    fake::mode = fake::kMixed;
    const ProbeResult p = vk_probe(&fake::gipa);
    s = select_backend(Kind::Vulkan, all, gl, &p, "Sahte GeForce");
    CHECK(std::strcmp(s.name, "Vulkan") == 0 && std::strcmp(s.detail, "NVIDIA") == 0);
    CHECK((s.allowed & kFeatRenderScale) && (s.allowed & kFeatCas) && (s.allowed & kFeatZoom));
    CHECK(!(s.allowed & kFeatFrameGen) && !(s.allowed & kFeatHiZ));
    s = select_backend(Kind::Vulkan, all, gl, nullptr, "llvmpipe (LLVM 17)");  // yoklamasız, yazılım cihaz
    CHECK(!(s.allowed & kFeatRenderScale) && (s.allowed & kFeatZoom));
    s = select_backend(Kind::VulkanMod, all, gl, nullptr, nullptr);
    CHECK(s.allowed == (kFeatPlayerCull | kFeatZoom) && std::strcmp(s.detail, "VulkanMod") == 0);
    s = select_backend(Kind::Unknown, all, gl, nullptr, nullptr);
    CHECK(s.allowed == (kFeatPlayerCull | kFeatZoom));

    char js[2048];
    s = select_backend(Kind::VulkanMod, all, gl, nullptr, nullptr);
    CHECK(selection_json(s, js, sizeof(js)) > 0);
    CHECK(std::strstr(js, "\"backend\":\"Vulkan\",\"kind\":3,\"detail\":\"VulkanMod\"") != nullptr);
    CHECK(std::strstr(js, "\"disabled\":[\"render olcegi: VulkanMod") != nullptr);
    CHECK(selection_json(s, js, 30) == -1);

    char why[24] = {};  // neden tamponu küçükse kırpılır, taşmaz
    append_reason(why, sizeof(why), "uzun ozellik adi", "cok uzun bir neden metni");
    CHECK(std::strlen(why) == sizeof(why) - 1);
}

int main() {
    test_loader_missing();
    test_fake();
    test_real();
    test_gates();
    std::printf("gfx_test: %d gecti, %d basarisiz\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
