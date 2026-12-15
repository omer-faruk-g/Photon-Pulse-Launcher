// vk_backend.cpp — VulkanBackend: dinamik yüklenen loader ile yüzeysiz yoklama ve Vulkan özellik kapıları.
// Yoklama oyunun Vulkan cihazına, kuyruğuna ya da swapchain'ine dokunmaz; kendi kısa ömürlü instance'ını açıp kapatır.
#include "backend_impl.h"
#include "vk_loader.h"

#include <cstdio>
#include <cstring>

namespace hybrid::gfx {

const char* driver_id_name(std::uint32_t id) {
    switch (id) {
    case 1: return "AMD";
    case 2: return "AMDVLK";
    case 3: return "Mesa RADV";
    case 4: return "NVIDIA";
    case 5: return "Intel";
    case 6: return "Mesa ANV";
    case 7: return "PowerVR";
    case 8: return "Adreno";
    case 9: return "Mali";
    case 10: return "SwiftShader";
    case 12: return "Broadcom";
    case 13: return "Mesa lavapipe";
    case 14: return "MoltenVK";
    case 18: return "Mesa Turnip";
    case 19: return "Mesa V3DV";
    case 20: return "Mesa PanVK";
    case 21: return "Samsung Xclipse";
    case 22: return "Mesa Venus";
    case 23: return "Mesa Dozen";
    case 24: return "Mesa NVK";
    default: return "Vulkan";
    }
}

bool is_software(const DeviceInfo& d) { return d.type == 4 || d.driverId == 10 || d.driverId == 13; }

bool is_mobile_gpu(const DeviceInfo& d) {
    switch (d.driverId) {
    case 7: case 8: case 9: case 18: case 20: case 21: return true;
    default: break;
    }
    // 1.0 sürücüler driverId vermez: PCI satıcı kimliğine bak (Qualcomm 0x5143, ARM 0x13B5, Imagination 0x1010).
    return d.vendor == 0x5143 || d.vendor == 0x13B5 || d.vendor == 0x1010;
}

namespace {

int type_rank(std::uint32_t t) {  // harici > tümleşik > sanal > diğer > CPU
    switch (t) {
    case 2: return 4;
    case 1: return 3;
    case 3: return 2;
    case 0: return 1;
    default: return 0;
    }
}

template <class F>
F load(vk::PFN_GetInstanceProcAddr gipa, vk::Instance inst, const char* name) {
    vk::VoidFn v = gipa(inst, name);
    F f;
    static_assert(sizeof(f) == sizeof(v), "fn ptr");
    std::memcpy(&f, &v, sizeof(f));
    return f;
}

bool has_ext(const vk::ExtensionProperties* e, std::uint32_t n, const char* name) {
    for (std::uint32_t i = 0; i < n; ++i)
        if (std::strncmp(e[i].extensionName, name, sizeof(e[i].extensionName)) == 0) return true;
    return false;
}

constexpr std::uint32_t kMaxDevices = 16, kMaxExts = 512, kMaxQueues = 32;

void read_device(vk::PFN_GetInstanceProcAddr gipa, vk::Instance inst, vk::PhysicalDevice pd, bool props2,
                 DeviceInfo& out) {
    out = DeviceInfo{};
    vk::Properties2 p2{};
    vk::DriverProperties drv{};
    auto getProps2 = props2 ? load<vk::PFN_GetPhysicalDeviceProperties2>(gipa, inst, "vkGetPhysicalDeviceProperties2")
                            : nullptr;
    if (getProps2) {
        p2.sType = vk::kStypePhysicalDeviceProperties2;
        drv.sType = vk::kStypePhysicalDeviceDriverProperties;
        p2.pNext = &drv;
        getProps2(pd, &p2);
    } else {
        load<vk::PFN_GetPhysicalDeviceProperties>(gipa, inst, "vkGetPhysicalDeviceProperties")(pd, &p2.properties);
    }
    const vk::PropsHead& h = p2.properties.head;
    out.api = h.apiVersion, out.vendor = h.vendorID, out.device = h.deviceID;
    out.driverVersion = h.driverVersion, out.type = h.deviceType;
    std::memcpy(out.name, h.deviceName, sizeof(out.name) - 1);
    // Sürücü bilgisi yalnızca cihaz 1.2+ ise dolu sayılır (1.1 sürücüler zinciri yok sayar, alan sıfır kalır).
    if (getProps2 && drv.driverID != 0) {
        out.driverId = drv.driverID;
        std::memcpy(out.driverName, drv.driverName, sizeof(out.driverName) - 1);
        std::memcpy(out.driverInfo, drv.driverInfo, sizeof(out.driverInfo) - 1);
    }

    std::uint32_t c = kCapPresent;
    const std::uint32_t maj = vk::version_major(out.api), min = vk::version_minor(out.api);
    if (maj > 1 || min >= 2) c |= kCapVk12;
    if (maj > 1 || min >= 3) c |= kCapVk13 | kCapTimeline | kCapDynRendering;

    static vk::ExtensionProperties exts[kMaxExts];  // yalnızca yoklama thread'i (açılışta bir kez) kullanır
    std::uint32_t n = kMaxExts;
    auto enumExt = load<vk::PFN_EnumerateDeviceExtensionProperties>(gipa, inst, "vkEnumerateDeviceExtensionProperties");
    if (enumExt && enumExt(pd, nullptr, &n, exts) >= vk::kSuccess) {
        if (has_ext(exts, n, "VK_KHR_timeline_semaphore")) c |= kCapTimeline;
        if (has_ext(exts, n, "VK_KHR_dynamic_rendering")) c |= kCapDynRendering;
        if (has_ext(exts, n, "VK_KHR_swapchain")) c |= kCapSwapchain;
#ifdef _WIN32
        if (has_ext(exts, n, "VK_KHR_external_memory_win32")) out.hybrid |= kHybExtMemory;
        if (has_ext(exts, n, "VK_KHR_external_semaphore_win32")) out.hybrid |= kHybExtSemaphore;
#else
        if (has_ext(exts, n, "VK_KHR_external_memory_fd")) out.hybrid |= kHybExtMemory;
        if (has_ext(exts, n, "VK_KHR_external_semaphore_fd")) out.hybrid |= kHybExtSemaphore;
#endif
        if (has_ext(exts, n, "VK_KHR_draw_indirect_count")) out.hybrid |= kHybIndirectCount;
    }
    if (maj > 1 || min >= 2) out.hybrid |= kHybVk12 | kHybIndirectCount;  // 1.2 çekirdeği (özellik oyunda denetlenir)
    vk::QueueFamilyProperties q[kMaxQueues];
    std::uint32_t qn = kMaxQueues;
    auto qfp = load<vk::PFN_GetPhysicalDeviceQueueFamilyProperties>(gipa, inst,
                                                                     "vkGetPhysicalDeviceQueueFamilyProperties");
    if (qfp) {
        qfp(pd, &qn, q);
        for (std::uint32_t i = 0; i < qn && i < kMaxQueues; ++i) {
            if (q[i].queueFlags & 2U) c |= kCapCompute;
            if ((q[i].queueFlags & 4U) && !(q[i].queueFlags & 3U)) out.hybrid |= kHybTransferQueue;  // yalnız transfer
        }
    }
    if (is_software(out)) c |= kCapSoftware;
    if (is_mobile_gpu(out)) c |= kCapMobile;
    out.caps = c;
}

} // namespace

ProbeResult vk_probe(vk::PFN_GetInstanceProcAddr gipa, const char* libPath) {
    ProbeResult r;
    VkLoader loader;
    if (!gipa) {
        if (!loader.open(libPath)) {
            r.status = loader.missing_entry() ? kProbeNoEntry : kProbeNoLoader;
            return r;
        }
        gipa = loader.entry();
    }
    auto create = load<vk::PFN_CreateInstance>(gipa, nullptr, "vkCreateInstance");
    if (!create) {
        r.status = kProbeBadFunctions;
        return r;
    }
    // 1.0 loader'da vkEnumerateInstanceVersion yoktur: instance 1.0 kabul edilir.
    std::uint32_t instApi = vk::make_version(1, 0, 0);
    if (auto ev = load<vk::PFN_EnumerateInstanceVersion>(gipa, nullptr, "vkEnumerateInstanceVersion")) ev(&instApi);
    r.instanceApi = instApi;
    const bool v11 = vk::version_major(instApi) > 1 || vk::version_minor(instApi) >= 1;

    vk::ApplicationInfo app{};
    app.sType = vk::kStypeApplicationInfo;
    app.pApplicationName = "HybridEngine gfx probe";
    app.pEngineName = "HybridEngine";
    app.engineVersion = vk::make_version(5, 0, 0);
    app.apiVersion = v11 ? vk::make_version(1, 3, 0) : vk::make_version(1, 0, 0);
    vk::InstanceCreateInfo ci{};
    ci.sType = vk::kStypeInstanceCreateInfo;
    ci.pApplicationInfo = &app;
#ifdef __APPLE__
    // v7.0 macOS: MoltenVK bir "portability" sürücüsüdür; loader 1.3.216+ onu yalnızca bu bayrak ve uzantıyla listeler.
    static const char* const kPortability[] = {"VK_KHR_portability_enumeration"};
    ci.flags = 0x00000001;  // VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR
    ci.enabledExtensionCount = 1;
    ci.ppEnabledExtensionNames = kPortability;
#endif
    vk::Instance inst = nullptr;
    vk::Result made = create(&ci, nullptr, &inst);
#ifdef __APPLE__
    if (made != vk::kSuccess) {  // eski loader / doğrudan libMoltenVK: uzantı yok, bayraksız dene
        ci.flags = 0, ci.enabledExtensionCount = 0, ci.ppEnabledExtensionNames = nullptr;
        made = create(&ci, nullptr, &inst);
    }
#endif
    if (made != vk::kSuccess || !inst) {
        r.status = kProbeNoInstance;
        return r;
    }
    auto destroy = load<vk::PFN_DestroyInstance>(gipa, inst, "vkDestroyInstance");
    auto enumDev = load<vk::PFN_EnumeratePhysicalDevices>(gipa, inst, "vkEnumeratePhysicalDevices");
    if (!destroy || !enumDev) {
        if (destroy) destroy(inst, nullptr);
        r.status = kProbeBadFunctions;
        return r;
    }
    vk::PhysicalDevice devs[kMaxDevices] = {};
    std::uint32_t n = kMaxDevices;
    const vk::Result er = enumDev(inst, &n, devs);
    if ((er != vk::kSuccess && er != vk::kIncomplete) || n == 0) {
        destroy(inst, nullptr);
        r.status = kProbeNoDevice;
        return r;
    }
    if (n > kMaxDevices) n = kMaxDevices;
    r.deviceCount = static_cast<int>(n);
    int bestRank = -1;
    for (std::uint32_t i = 0; i < n; ++i) {
        DeviceInfo d;
        read_device(gipa, inst, devs[i], v11, d);
        const int rank = type_rank(d.type);
        if (rank > bestRank) bestRank = rank, r.best = d;
    }
    destroy(inst, nullptr);
    r.status = kProbeOk;
    return r;
}

const char* probe_status_text(int s) {
    switch (s) {
    case kProbeOk: return "ok";
    case kProbeNoLoader: return "Vulkan loader yok";
    case kProbeNoEntry: return "vkGetInstanceProcAddr yok";
    case kProbeNoInstance: return "Vulkan instance acilamadi";
    case kProbeNoDevice: return "Vulkan cihazi yok";
    case kProbeBadFunctions: return "Vulkan fonksiyonlari eksik";
    default: return "bilinmeyen";
    }
}

VulkanBackend::VulkanBackend(Kind kind, const ProbeResult& probe, const char* deviceName)
    : kind_(kind), caps_(probe.status == kProbeOk ? probe.best.caps : 0) {
    if (kind_ == Kind::VulkanMod) {
        std::snprintf(detail_, sizeof(detail_), "VulkanMod");
    } else if (probe.status == kProbeOk && probe.best.driverId) {
        std::snprintf(detail_, sizeof(detail_), "%s", driver_id_name(probe.best.driverId));
    }
    // Oyun bir yazılım cihazında çalışıyorsa (yoklama yapılamasa da) adından tanınır.
    if (deviceName && (contains_ci(deviceName, "llvmpipe") || contains_ci(deviceName, "lavapipe") ||
                       contains_ci(deviceName, "swiftshader")))
        caps_ |= kCapSoftware;
}

std::uint32_t VulkanBackend::allowed(std::uint32_t req, char* why, std::size_t cap) const {
    std::uint32_t ok = req;
    auto off = [&](std::uint32_t f, const char* reason) {
        if (!(ok & f)) return;
        ok &= ~f;
        append_reason(why, cap, feature_name(f), reason);
    };
    if (kind_ == Kind::VulkanMod) {
        const char* r = "VulkanMod kendi cizicisini kullaniyor";
        off(kFeatRenderScale, r), off(kFeatCas, r), off(kFeatFrameGen, r), off(kFeatHiZ, r);
        return ok;
    }
    off(kFeatFrameGen, "Vulkan'da henuz yok (v5.2 arastirmasi)");
    off(kFeatHiZ, "Vulkan'da henuz yok (v5.1)");
    if (caps_ & kCapSoftware) {
        off(kFeatRenderScale, "yazilim Vulkan surucusu");
        off(kFeatCas, "yazilim Vulkan surucusu");
    }
    return ok;
}

} // namespace hybrid::gfx
