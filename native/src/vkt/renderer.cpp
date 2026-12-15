// renderer.cpp — v7.1 hibrit Vulkan arazi motoru (bkz. renderer.h).
#include "renderer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "../cull.h"
#include "../gfx/vk_loader.h"
#include "cache.h"
#include "pack.h"
#include "shaders_spv.h"  // derleme sırasında glslangValidator ile üretilir (CMake)

namespace hybrid::vkt {

namespace {

constexpr std::uint32_t kRecWords = 32;
constexpr std::uint32_t kRecFlags = 3, kRecPalette = 4, kRecRanges = 5;
constexpr VkDeviceSize kStagingBytes = 8U * 1024U * 1024U;  // kare başına
constexpr std::uint32_t kUboBytes = 512;
constexpr std::uint32_t kCounts = 8;

struct alignas(16) FrameUbo {  // common.glsl Frame (std140)
    float mvp[16];
    float prevMvp[16];
    std::int32_t camInt[4];
    float camFrac[4];
    float fogColor[4];
    float fog[4];
    float shrink[4];
    float shade[8];
    float planes[24];
    std::uint32_t info[4];
    float hizSize[4];
};
static_assert(sizeof(FrameUbo) <= kUboBytes, "ubo");

void set_why(Status& st, int code, const char* why) {
    st.code = code;
    std::snprintf(st.why, sizeof(st.why), "%s", why);
}

bool has_ext(const std::vector<VkExtensionProperties>& v, const char* name) {
    for (const auto& e : v)
        if (std::strcmp(e.extensionName, name) == 0) return true;
    return false;
}

void mat_mul(const double a[16], const double b[16], double out[16]) {  // sütun öncelikli: out = a * b
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r) {
            double s = 0;
            for (int k = 0; k < 4; ++k) s += a[k * 4 + r] * b[c * 4 + k];
            out[c * 4 + r] = s;
        }
}

#ifdef _WIN32
constexpr const char* kExtMem = VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME;
constexpr const char* kExtSem = VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME;
#else
constexpr const char* kExtMem = VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME;
constexpr const char* kExtSem = VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME;
#endif

} // namespace

const char* init_code_text(int c) {
    switch (c) {
        case kOk: return "ok";
        case kErrNoLoader: return "Vulkan yukleyicisi yok";
        case kErrInstance: return "Vulkan 1.2 instance acilamadi";
        case kErrNoDevice: return "uygun Vulkan cihazi yok";
        case kErrNoInterop: return "GL-Vulkan paylasimi desteklenmiyor";
        case kErrDevice: return "Vulkan cihazi olusturulamadi";
        case kErrMemory: return "GPU bellegi ayrilamadi";
        case kErrPipeline: return "shader/pipeline olusturulamadi";
        case kErrState: return "gecersiz durum";
        case kErrDeviceLost: return "cihaz kaybedildi";
        case kErrArgs: return "gecersiz veri";
        default: return "?";
    }
}

void frustum_planes(const float m[16], float out[24]) {
    // Satır i = m[i], m[4+i], m[8+i], m[12+i] (sütun öncelikli).
    auto row = [&](int i, float r[4]) {
        for (int c = 0; c < 4; ++c) r[c] = m[c * 4 + i];
    };
    float r0[4], r1[4], r2[4], r3[4];
    row(0, r0), row(1, r1), row(2, r2), row(3, r3);
    const float* rows[3] = {r0, r1, r2};
    for (int i = 0; i < 3; ++i)
        for (int s = 0; s < 2; ++s) {
            float* p = out + (i * 2 + s) * 4;
            for (int c = 0; c < 4; ++c) p[c] = r3[c] + (s == 0 ? rows[i][c] : -rows[i][c]);
            const float len = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
            if (len > 0)
                for (int c = 0; c < 4; ++c) p[c] /= len;
        }
}

// ---------------------------------------------------------------- yükleme / cihaz

bool Renderer::load_instance_fns() {
#define HVKT_LOAD(n) f_.n = reinterpret_cast<PFN_##n>(f_.vkGetInstanceProcAddr(instance_, #n));
    HVKT_INSTANCE_FNS(HVKT_LOAD)
#undef HVKT_LOAD
    return f_.vkDestroyInstance && f_.vkEnumeratePhysicalDevices && f_.vkGetPhysicalDeviceProperties2 &&
           f_.vkGetPhysicalDeviceFeatures2 && f_.vkCreateDevice && f_.vkGetDeviceProcAddr &&
           f_.vkGetPhysicalDeviceQueueFamilyProperties && f_.vkGetPhysicalDeviceMemoryProperties &&
           f_.vkEnumerateDeviceExtensionProperties && f_.vkGetPhysicalDeviceProperties;
}

bool Renderer::load_device_fns() {
    bool ok = true;
#define HVKT_LOAD(n)                                                                   \
    f_.n = reinterpret_cast<PFN_##n>(f_.vkGetDeviceProcAddr(device_, #n));             \
    ok = ok && f_.n != nullptr;
    HVKT_DEVICE_FNS(HVKT_LOAD)
#undef HVKT_LOAD
#ifdef _WIN32
    f_.vkGetMemoryWin32HandleKHR =
        reinterpret_cast<PFN_vkGetMemoryWin32HandleKHR>(f_.vkGetDeviceProcAddr(device_, "vkGetMemoryWin32HandleKHR"));
    f_.vkGetSemaphoreWin32HandleKHR = reinterpret_cast<PFN_vkGetSemaphoreWin32HandleKHR>(
        f_.vkGetDeviceProcAddr(device_, "vkGetSemaphoreWin32HandleKHR"));
    if (cfg_.exportImages) ok = ok && f_.vkGetMemoryWin32HandleKHR;
    if (cfg_.exportSemaphores) ok = ok && f_.vkGetSemaphoreWin32HandleKHR;
#else
    f_.vkGetMemoryFdKHR = reinterpret_cast<PFN_vkGetMemoryFdKHR>(f_.vkGetDeviceProcAddr(device_, "vkGetMemoryFdKHR"));
    f_.vkGetSemaphoreFdKHR =
        reinterpret_cast<PFN_vkGetSemaphoreFdKHR>(f_.vkGetDeviceProcAddr(device_, "vkGetSemaphoreFdKHR"));
    if (cfg_.exportImages) ok = ok && f_.vkGetMemoryFdKHR;
    if (cfg_.exportSemaphores) ok = ok && f_.vkGetSemaphoreFdKHR;
#endif
    return ok;
}

bool Renderer::pick_device(const Config& cfg, Status& st) {
    VkPhysicalDevice devs[16];
    std::uint32_t n = 16;
    const VkResult er = f_.vkEnumeratePhysicalDevices(instance_, &n, devs);
    if ((er != VK_SUCCESS && er != VK_INCOMPLETE) || n == 0) {
        set_why(st, kErrNoDevice, "Vulkan cihazi yok");
        return false;
    }
    int bestRank = -1;
    char reason[320] = "uygun cihaz yok";
    for (std::uint32_t i = 0; i < n && i < 16; ++i) {
        VkPhysicalDeviceIDProperties idp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
        VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &idp};
        f_.vkGetPhysicalDeviceProperties2(devs[i], &p2);
        const auto& pr = p2.properties;
        if (VK_API_VERSION_MINOR(pr.apiVersion) < 2 && VK_API_VERSION_MAJOR(pr.apiVersion) == 1) {
            std::snprintf(reason, sizeof(reason), "%s: Vulkan 1.2 yok", pr.deviceName);
            continue;
        }
        if (cfg.deviceUuid && std::memcmp(idp.deviceUUID, cfg.deviceUuid, VK_UUID_SIZE) != 0) {
            std::snprintf(reason, sizeof(reason), "%s: GL ile ayni GPU degil", pr.deviceName);
            continue;
        }
        const bool cpu = pr.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
        if (cpu && !cfg.preferSoftware && !cfg.deviceUuid) {
            std::snprintf(reason, sizeof(reason), "%s: yazilim surucusu", pr.deviceName);
            continue;
        }
        VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
        VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f11};
        VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12};
        f_.vkGetPhysicalDeviceFeatures2(devs[i], &f2);
        if (!f12.drawIndirectCount || !f11.shaderDrawParameters || !f2.features.multiDrawIndirect) {
            std::snprintf(reason, sizeof(reason), "%s: drawIndirectCount/shaderDrawParameters yok", pr.deviceName);
            continue;
        }
        if (cfg.exportImages || cfg.exportSemaphores) {
            std::uint32_t en = 0;
            f_.vkEnumerateDeviceExtensionProperties(devs[i], nullptr, &en, nullptr);
            std::vector<VkExtensionProperties> ext(en);
            f_.vkEnumerateDeviceExtensionProperties(devs[i], nullptr, &en, ext.data());
            if ((cfg.exportImages && !has_ext(ext, kExtMem)) || (cfg.exportSemaphores && !has_ext(ext, kExtSem))) {
                std::snprintf(reason, sizeof(reason), "%s: dis bellek/semafor uzantisi yok", pr.deviceName);
                st.code = kErrNoInterop;
                continue;
            }
        }
        int rank = pr.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 4
                 : pr.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 3
                 : pr.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU ? 2
                 : cpu ? 0 : 1;
        if (rank > bestRank) {
            bestRank = rank;
            phys_ = devs[i];
            st.api = pr.apiVersion, st.vendor = pr.vendorID, st.deviceId = pr.deviceID;
            st.driverVersion = pr.driverVersion, st.software = cpu;
            std::snprintf(st.device, sizeof(st.device), "%s", pr.deviceName);
        }
    }
    if (!phys_) {
        set_why(st, st.code == kErrNoInterop ? kErrNoInterop : kErrNoDevice, reason);
        return false;
    }
    return true;
}

bool Renderer::create_device(const Config& cfg, Status& st) {
    std::uint32_t qn = 0;
    f_.vkGetPhysicalDeviceQueueFamilyProperties(phys_, &qn, nullptr);
    std::vector<VkQueueFamilyProperties> q(qn);
    f_.vkGetPhysicalDeviceQueueFamilyProperties(phys_, &qn, q.data());
    bool found = false;
    for (std::uint32_t i = 0; i < qn; ++i)
        if ((q[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (q[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) {
            family_ = i, found = true;
            timestamps_ = q[i].timestampValidBits > 0;
            break;
        }
    if (!found) {
        set_why(st, kErrNoDevice, "grafik+compute kuyrugu yok");
        return false;
    }
    // Ayrı Transfer kuyruğu: yalnızca transfer (DMA) olan aile tercih edilir.
    xferFamily_ = family_;
    for (std::uint32_t i = 0; i < qn; ++i)
        if (i != family_ && (q[i].queueFlags & VK_QUEUE_TRANSFER_BIT) && !(q[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) {
            xferFamily_ = i;
            if (!(q[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) break;
        }

    std::uint32_t en = 0;
    f_.vkEnumerateDeviceExtensionProperties(phys_, nullptr, &en, nullptr);
    std::vector<VkExtensionProperties> ext(en);
    f_.vkEnumerateDeviceExtensionProperties(phys_, nullptr, &en, ext.data());
    std::vector<const char*> want;
    if (cfg.exportImages) want.push_back(kExtMem);
    if (cfg.exportSemaphores) want.push_back(kExtSem);
    st.memoryBudget = has_ext(ext, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    if (st.memoryBudget) want.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);

    VkPhysicalDeviceVulkan12Features have12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceFeatures2 have{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &have12};
    f_.vkGetPhysicalDeviceFeatures2(phys_, &have);
    if (xferFamily_ != family_ && !have12.timelineSemaphore) xferFamily_ = family_;  // zaman çizelgesi olmadan tek kuyruk

    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    f11.shaderDrawParameters = VK_TRUE;
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f11};
    f12.drawIndirectCount = VK_TRUE;
    f12.timelineSemaphore = have12.timelineSemaphore;
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12};
    f2.features.multiDrawIndirect = VK_TRUE;

    const float prio = 1.0F;
    VkDeviceQueueCreateInfo qci[2] = {};
    qci[0] = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, family_, 1, &prio};
    qci[1] = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, xferFamily_, 1, &prio};
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2};
    dci.queueCreateInfoCount = xferFamily_ != family_ ? 2U : 1U;
    dci.pQueueCreateInfos = qci;
    dci.enabledExtensionCount = static_cast<std::uint32_t>(want.size());
    dci.ppEnabledExtensionNames = want.data();
    if (f_.vkCreateDevice(phys_, &dci, nullptr, &device_) != VK_SUCCESS) {
        device_ = VK_NULL_HANDLE;
        set_why(st, kErrDevice, "vkCreateDevice basarisiz");
        return false;
    }
    if (!load_device_fns()) {
        set_why(st, kErrDevice, "cihaz fonksiyonlari eksik");
        return false;
    }
    f_.vkGetDeviceQueue(device_, family_, 0, &queue_);
    f_.vkGetDeviceQueue(device_, xferFamily_, 0, &xferQueue_);
    st.transferQueue = xferFamily_ != family_;
    st.semaphores = cfg.exportSemaphores;
    f_.vkGetPhysicalDeviceMemoryProperties(phys_, &memProps_);
    VkPhysicalDeviceProperties pr{};
    f_.vkGetPhysicalDeviceProperties(phys_, &pr);
    timestampPeriod_ = pr.limits.timestampPeriod;
    timestamps_ = timestamps_ && pr.limits.timestampComputeAndGraphics;
    maxDraws_ = std::min<std::uint32_t>(std::min<std::uint32_t>(cfg.maxSlots * 6U, 1U << 18),
                                        pr.limits.maxDrawIndirectCount);
    return true;
}

void Renderer::read_budget(Status& st) const {
    if (!st.memoryBudget || !f_.vkGetPhysicalDeviceMemoryProperties2) return;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT b{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
    VkPhysicalDeviceMemoryProperties2 m{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, &b};
    f_.vkGetPhysicalDeviceMemoryProperties2(phys_, &m);
    st.vramBudget = st.vramUsage = 0;
    for (std::uint32_t i = 0; i < m.memoryProperties.memoryHeapCount; ++i)
        if (m.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) {
            st.vramBudget += b.heapBudget[i];
            st.vramUsage += b.heapUsage[i];
        }
}

std::int32_t Renderer::memory_type(std::uint32_t bits, VkMemoryPropertyFlags props) const {
    for (std::uint32_t i = 0; i < memProps_.memoryTypeCount; ++i)
        if ((bits & (1U << i)) && (memProps_.memoryTypes[i].propertyFlags & props) == props) return static_cast<std::int32_t>(i);
    return -1;
}

bool Renderer::create_buffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props,
                             bool concurrent) {
    VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    ci.size = size;
    ci.usage = usage;
    const std::uint32_t fams[2] = {family_, xferFamily_};
    if (concurrent && xferFamily_ != family_) {
        ci.sharingMode = VK_SHARING_MODE_CONCURRENT;
        ci.queueFamilyIndexCount = 2;
        ci.pQueueFamilyIndices = fams;
    }
    if (f_.vkCreateBuffer(device_, &ci, nullptr, &b.buf) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    f_.vkGetBufferMemoryRequirements(device_, b.buf, &req);
    std::int32_t type = memory_type(req.memoryTypeBits, props);
    if (type < 0 && (props & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))  // tümleşik/eski kart: yerel olmayan bellek
        type = memory_type(req.memoryTypeBits, props & ~VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type < 0) return false;
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size, static_cast<std::uint32_t>(type)};
    if (f_.vkAllocateMemory(device_, &ai, nullptr, &b.mem) != VK_SUCCESS) return false;
    f_.vkBindBufferMemory(device_, b.buf, b.mem, 0);
    b.size = size;
    if (props & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
        if (f_.vkMapMemory(device_, b.mem, 0, VK_WHOLE_SIZE, 0, &b.map) != VK_SUCCESS) return false;
    return true;
}

void Renderer::destroy_buffer(Buffer& b) {
    if (!device_) return;
    if (b.map) f_.vkUnmapMemory(device_, b.mem);
    if (b.buf) f_.vkDestroyBuffer(device_, b.buf, nullptr);
    if (b.mem) f_.vkFreeMemory(device_, b.mem, nullptr);
    b = Buffer{};
}

bool Renderer::create_image(Image& im, int w, int h, int levels, VkFormat fmt, VkImageUsageFlags usage,
                            bool external, VkImageAspectFlags aspect) {
    destroy_image(im);
    VkExternalMemoryImageCreateInfo ext{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO};
    ext.handleTypes = memHandle_;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, external ? &ext : nullptr};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = fmt;
    ci.extent = {static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h), 1};
    ci.mipLevels = static_cast<std::uint32_t>(levels);
    ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = usage;
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (f_.vkCreateImage(device_, &ci, nullptr, &im.img) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    f_.vkGetImageMemoryRequirements(device_, im.img, &req);
    const std::int32_t type = memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type < 0) return false;
    VkMemoryDedicatedAllocateInfo ded{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
    ded.image = im.img;
    VkExportMemoryAllocateInfo exp{VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, &ded};
    exp.handleTypes = memHandle_;
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, external ? &exp : nullptr, req.size,
                            static_cast<std::uint32_t>(type)};
    if (f_.vkAllocateMemory(device_, &ai, nullptr, &im.mem) != VK_SUCCESS) return false;
    f_.vkBindImageMemory(device_, im.img, im.mem, 0);
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = im.img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = fmt;
    vi.subresourceRange = {aspect, 0, static_cast<std::uint32_t>(levels), 0, 1};
    if (f_.vkCreateImageView(device_, &vi, nullptr, &im.view) != VK_SUCCESS) return false;
    im.memSize = req.size;
    im.w = w, im.h = h, im.levels = levels, im.format = fmt, im.external = external;
    im.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    return true;
}

void Renderer::destroy_image(Image& im) {
    if (!device_) return;
    for (VkImageView v : im.mipViews) f_.vkDestroyImageView(device_, v, nullptr);
    if (im.view) f_.vkDestroyImageView(device_, im.view, nullptr);
    if (im.img) f_.vkDestroyImage(device_, im.img, nullptr);
    if (im.mem) f_.vkFreeMemory(device_, im.mem, nullptr);
    im = Image{};
}

// ---------------------------------------------------------------- init / kapatma

int Renderer::init(const Config& cfg, Status& st) {
    shutdown();
    st = Status{};
    cfg_ = cfg;
#ifdef _WIN32
    memHandle_ = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
    semHandle_ = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_WIN32_BIT;
#else
    memHandle_ = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
    semHandle_ = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT;
#endif
    auto* loader = new gfx::VkLoader();
    loaderLib_ = loader;
    f_.vkGetInstanceProcAddr = cfg.gipa;
    if (!f_.vkGetInstanceProcAddr) {
        if (!loader->open()) {
            set_why(st, kErrNoLoader, "vulkan-1.dll / libvulkan.so.1 yok");
            status_ = st;
            return st.code;
        }
        f_.vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(loader->entry());
    }
    f_.vkCreateInstance = reinterpret_cast<PFN_vkCreateInstance>(f_.vkGetInstanceProcAddr(nullptr, "vkCreateInstance"));
    f_.vkEnumerateInstanceVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
        f_.vkGetInstanceProcAddr(nullptr, "vkEnumerateInstanceVersion"));
    std::uint32_t iv = VK_API_VERSION_1_0;
    if (f_.vkEnumerateInstanceVersion) f_.vkEnumerateInstanceVersion(&iv);
    if (!f_.vkCreateInstance || VK_API_VERSION_MINOR(iv) < 2) {
        set_why(st, kErrInstance, "Vulkan 1.2 yukleyici yok");
        status_ = st;
        return st.code;
    }
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "HybridEngine hybrid terrain";
    app.pEngineName = "HybridEngine";
    app.engineVersion = cfg.engineVersion;
    app.apiVersion = VK_API_VERSION_1_2;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    if (f_.vkCreateInstance(&ici, nullptr, &instance_) != VK_SUCCESS) {
        instance_ = VK_NULL_HANDLE;
        set_why(st, kErrInstance, "vkCreateInstance basarisiz");
        status_ = st;
        return st.code;
    }
    if (!load_instance_fns()) {
        set_why(st, kErrInstance, "instance fonksiyonlari eksik");
        status_ = st;
        shutdown();
        return st.code;
    }
    if (!pick_device(cfg, st) || !create_device(cfg, st)) {
        const Status keep = st;
        shutdown();
        status_ = st = keep;
        return st.code;
    }
    read_budget(st);
    // Yüz havuzu: VRAM bütçesinin 1/8'i, 32-256 MB (bütçe bilinmiyorsa 128 MB).
    std::uint64_t poolBytes = cfg.poolBytes;
    if (!poolBytes) {
        poolBytes = st.vramBudget ? st.vramBudget / 8 : 128ULL << 20;
        poolBytes = std::clamp<std::uint64_t>(poolBytes, 32ULL << 20, 256ULL << 20);
    }
    arena_.reset(static_cast<std::uint32_t>(poolBytes / kUnitBytes));
    st.poolBytes = arena_.capacity() * kUnitBytes;
    status_ = st;
    if (!create_static_resources()) {
        set_why(st, kErrMemory, "GPU tamponlari ayrilamadi");
        shutdown();
        status_ = st;
        return st.code;
    }
    if (!create_pipelines(st)) {
        if (st.code == kOk) set_why(st, kErrPipeline, "pipeline olusturulamadi");
        const Status keep = st;
        shutdown();
        status_ = st = keep;
        return st.code;
    }
    st.code = kOk;
    std::snprintf(st.why, sizeof(st.why), "ok");
    status_ = st;
    write_descriptors();
    return kOk;
}

void Renderer::save_cache() {
    if (!device_ || !pcache_ || !cfg_.cacheDir) return;
    std::size_t n = 0;
    if (f_.vkGetPipelineCacheData(device_, pcache_, &n, nullptr) != VK_SUCCESS || n == 0 || n > kCacheMaxBytes) return;
    std::vector<std::uint8_t> data(n);
    if (f_.vkGetPipelineCacheData(device_, pcache_, &n, data.data()) != VK_SUCCESS) return;
    CacheKey k;
    VkPhysicalDeviceProperties pr{};
    f_.vkGetPhysicalDeviceProperties(phys_, &pr);
    k.vendor = pr.vendorID, k.device = pr.deviceID, k.driverVersion = pr.driverVersion;
    k.engineVersion = cfg_.engineVersion;
    std::memcpy(k.uuid, pr.pipelineCacheUUID, 16);
    cache_store(cfg_.cacheDir, k, data.data(), n);
}

void Renderer::shutdown() {
    if (device_) {
        f_.vkDeviceWaitIdle(device_);
        save_cache();
        for (auto& fr : frames_) {
            destroy_buffer(fr.ubo), destroy_buffer(fr.readback), destroy_buffer(fr.staging), destroy_buffer(fr.cpuDraws);
            for (auto& b : fr.overflow) destroy_buffer(b);
            if (fr.query) f_.vkDestroyQueryPool(device_, fr.query, nullptr);
            if (fr.fence) f_.vkDestroyFence(device_, fr.fence, nullptr);
            if (fr.pool) f_.vkDestroyCommandPool(device_, fr.pool, nullptr);
            if (fr.xferPool) f_.vkDestroyCommandPool(device_, fr.xferPool, nullptr);
            fr = Frame{};
        }
        for (Buffer* b : {&pool_, &records_, &sprites_, &index_, &cmdC_, &cmdW_, &slotC_, &slotW_, &counts_})
            destroy_buffer(*b);
        for (Image* im : {&color_, &depthOut_, &depth_, &hiz_, &atlas_, &light_}) destroy_image(*im);
        for (VkPipeline p : {pipeCompact_, pipeWide_, pipeCull_, pipeHiz_})
            if (p) f_.vkDestroyPipeline(device_, p, nullptr);
        if (fb_) f_.vkDestroyFramebuffer(device_, fb_, nullptr);
        if (pass_) f_.vkDestroyRenderPass(device_, pass_, nullptr);
        if (layout_) f_.vkDestroyPipelineLayout(device_, layout_, nullptr);
        if (hizPipeLayout_) f_.vkDestroyPipelineLayout(device_, hizPipeLayout_, nullptr);
        if (setLayout_) f_.vkDestroyDescriptorSetLayout(device_, setLayout_, nullptr);
        if (hizLayout_) f_.vkDestroyDescriptorSetLayout(device_, hizLayout_, nullptr);
        if (descPool_) f_.vkDestroyDescriptorPool(device_, descPool_, nullptr);
        if (hizPool_) f_.vkDestroyDescriptorPool(device_, hizPool_, nullptr);
        for (VkSampler s : {atlasSampler_, lightSampler_, pointSampler_})
            if (s) f_.vkDestroySampler(device_, s, nullptr);
        for (VkSemaphore s : {glReady_, vkDone_, xferTimeline_})
            if (s) f_.vkDestroySemaphore(device_, s, nullptr);
        if (pcache_) f_.vkDestroyPipelineCache(device_, pcache_, nullptr);
        f_.vkDestroyDevice(device_, nullptr);
    }
    if (instance_ && f_.vkDestroyInstance) f_.vkDestroyInstance(instance_, nullptr);
    delete static_cast<gfx::VkLoader*>(loaderLib_);
    loaderLib_ = nullptr;
    const Config keepCfg = cfg_;
    f_ = Fns{};
    instance_ = VK_NULL_HANDLE, phys_ = VK_NULL_HANDLE, device_ = VK_NULL_HANDLE;
    queue_ = xferQueue_ = VK_NULL_HANDLE;
    pcache_ = VK_NULL_HANDLE, setLayout_ = hizLayout_ = VK_NULL_HANDLE, layout_ = hizPipeLayout_ = VK_NULL_HANDLE;
    pipeCompact_ = pipeWide_ = pipeCull_ = pipeHiz_ = VK_NULL_HANDLE;
    pass_ = VK_NULL_HANDLE, fb_ = VK_NULL_HANDLE, descPool_ = hizPool_ = VK_NULL_HANDLE;
    hizSets_.clear();
    atlasSampler_ = lightSampler_ = pointSampler_ = VK_NULL_HANDLE;
    glReady_ = vkDone_ = xferTimeline_ = VK_NULL_HANDLE;
    xferValue_ = 0;
    sections_.clear(), freeSlots_.clear(), recMirror_.clear();
    poolCopies_.clear(), recWrites_.clear(), pendingFreeBlocks_.clear(), pendingFreeSlots_.clear();
    slotHigh_ = 0, spriteCount_ = 0, facesC_ = facesW_ = 0, stagingUsed_ = 0, cur_ = 0;
    hizValid_ = prevValid_ = false;
    stats_ = FrameStats{};
    frameNo_ = 0;
    cfg_ = keepCfg;
}

bool Renderer::create_static_resources() {
    const auto local = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    const auto host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    const VkDeviceSize poolBytes = static_cast<VkDeviceSize>(arena_.capacity()) * kUnitBytes;
    const VkDeviceSize drawBytes = static_cast<VkDeviceSize>(maxDraws_) * 20U;
    const VkDeviceSize slotBytes = static_cast<VkDeviceSize>(maxDraws_) * 4U;
    const auto ssbo = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    if (!create_buffer(pool_, poolBytes, ssbo, local, true) ||
        !create_buffer(records_, static_cast<VkDeviceSize>(cfg_.maxSlots) * kRecWords * 4U, ssbo, local) ||
        !create_buffer(sprites_, static_cast<VkDeviceSize>(kMaxSprites) * 16U, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, host) ||
        !create_buffer(index_, 64, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, host) ||
        !create_buffer(cmdC_, drawBytes, ssbo | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, local) ||
        !create_buffer(cmdW_, drawBytes, ssbo | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, local) ||
        !create_buffer(slotC_, slotBytes, ssbo, local) || !create_buffer(slotW_, slotBytes, ssbo, local) ||
        !create_buffer(counts_, kCounts * 4U, ssbo | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, local))
        return false;
    const std::uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
    std::memcpy(index_.map, idx, sizeof(idx));
    std::memset(sprites_.map, 0, static_cast<std::size_t>(sprites_.size));
    recMirror_.assign(static_cast<std::size_t>(cfg_.maxSlots) * kRecWords, 0);

    for (auto& fr : frames_) {
        VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pci.queueFamilyIndex = family_;
        if (f_.vkCreateCommandPool(device_, &pci, nullptr, &fr.pool) != VK_SUCCESS) return false;
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, fr.pool,
                                       VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        if (f_.vkAllocateCommandBuffers(device_, &ai, &fr.cmd) != VK_SUCCESS) return false;
        if (xferFamily_ != family_) {
            pci.queueFamilyIndex = xferFamily_;
            if (f_.vkCreateCommandPool(device_, &pci, nullptr, &fr.xferPool) != VK_SUCCESS) return false;
            ai.commandPool = fr.xferPool;
            if (f_.vkAllocateCommandBuffers(device_, &ai, &fr.xferCmd) != VK_SUCCESS) return false;
        }
        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (f_.vkCreateFence(device_, &fci, nullptr, &fr.fence) != VK_SUCCESS) return false;
        if (!create_buffer(fr.ubo, kUboBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, host) ||
            !create_buffer(fr.readback, kCounts * 4U, VK_BUFFER_USAGE_TRANSFER_DST_BIT, host) ||
            !create_buffer(fr.staging, kStagingBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, host, true))
            return false;
        std::memset(fr.readback.map, 0, kCounts * 4U);
        if (timestamps_) {
            VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
            qi.queryCount = 2;
            if (f_.vkCreateQueryPool(device_, &qi, nullptr, &fr.query) != VK_SUCCESS) fr.query = VK_NULL_HANDLE;
        }
    }

    // Semaforlar: GL <-> VK (dışa aktarılabilir ikili) ve Transfer kuyruğu zaman çizelgesi.
    if (cfg_.exportSemaphores) {
        VkExportSemaphoreCreateInfo es{VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO};
        es.handleTypes = semHandle_;
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &es};
        if (f_.vkCreateSemaphore(device_, &si, nullptr, &glReady_) != VK_SUCCESS ||
            f_.vkCreateSemaphore(device_, &si, nullptr, &vkDone_) != VK_SUCCESS)
            return false;
    }
    if (xferFamily_ != family_) {
        VkSemaphoreTypeCreateInfo ti{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
        ti.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &ti};
        if (f_.vkCreateSemaphore(device_, &si, nullptr, &xferTimeline_) != VK_SUCCESS) return false;
    }

    VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    s.magFilter = VK_FILTER_NEAREST, s.minFilter = VK_FILTER_NEAREST;
    s.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;  // GL_NEAREST_MIPMAP_LINEAR (Minecraft blok atlası)
    s.addressModeU = s.addressModeV = s.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    s.maxLod = 16.0F;
    if (f_.vkCreateSampler(device_, &s, nullptr, &atlasSampler_) != VK_SUCCESS) return false;
    s.magFilter = s.minFilter = VK_FILTER_LINEAR;
    s.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    s.maxLod = 0.0F;
    if (f_.vkCreateSampler(device_, &s, nullptr, &lightSampler_) != VK_SUCCESS) return false;
    s.magFilter = s.minFilter = VK_FILTER_NEAREST;
    s.maxLod = 16.0F;
    if (f_.vkCreateSampler(device_, &s, nullptr, &pointSampler_) != VK_SUCCESS) return false;

    const VkImageUsageFlags texUse = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!create_image(light_, 16, 16, 1, VK_FORMAT_R8G8B8A8_UNORM, texUse, cfg_.exportImages, VK_IMAGE_ASPECT_COLOR_BIT))
        return false;
    if (ensure_atlas(16, 16, 1) < 0) return false;
    return ensure_targets(16, 16) >= 0;
}

// ---------------------------------------------------------------- pipeline'lar

bool Renderer::create_pipelines(Status& st) {
    // Pipeline önbelleği (diskten, doğrulanmış).
    VkPhysicalDeviceProperties pr{};
    f_.vkGetPhysicalDeviceProperties(phys_, &pr);
    CacheKey key;
    key.vendor = pr.vendorID, key.device = pr.deviceID, key.driverVersion = pr.driverVersion;
    key.engineVersion = cfg_.engineVersion;
    std::memcpy(key.uuid, pr.pipelineCacheUUID, 16);
    std::vector<std::uint8_t> blob;
    st.cacheStatus = cfg_.cacheDir ? cache_load(cfg_.cacheDir, key, blob) : kCacheMissing;
    VkPipelineCacheCreateInfo pci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    pci.initialDataSize = blob.size();
    pci.pInitialData = blob.empty() ? nullptr : blob.data();
    if (f_.vkCreatePipelineCache(device_, &pci, nullptr, &pcache_) != VK_SUCCESS) {
        pci.initialDataSize = 0, pci.pInitialData = nullptr;  // sürücü veriyi reddetti: boş önbellek
        st.cacheStatus = kCacheBadHeader;
        if (f_.vkCreatePipelineCache(device_, &pci, nullptr, &pcache_) != VK_SUCCESS) pcache_ = VK_NULL_HANDLE;
    }
    const auto t0 = std::chrono::steady_clock::now();

    // Ana tanımlayıcı düzeni (common.glsl / cull.comp bağlamaları).
    VkDescriptorSetLayoutBinding b[16] = {};
    for (std::uint32_t i = 0; i < 16; ++i) {
        b[i].binding = i;
        b[i].descriptorCount = 1;
        b[i].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;
        b[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    }
    b[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    b[8].descriptorType = b[9].descriptorType = b[15].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 16;
    li.pBindings = b;
    if (f_.vkCreateDescriptorSetLayout(device_, &li, nullptr, &setLayout_) != VK_SUCCESS) return false;
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &setLayout_;
    if (f_.vkCreatePipelineLayout(device_, &pli, nullptr, &layout_) != VK_SUCCESS) return false;

    VkDescriptorSetLayoutBinding hb[2] = {};
    hb[0] = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    hb[1] = {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    li.bindingCount = 2;
    li.pBindings = hb;
    if (f_.vkCreateDescriptorSetLayout(device_, &li, nullptr, &hizLayout_) != VK_SUCCESS) return false;
    VkPushConstantRange pcr{VK_SHADER_STAGE_COMPUTE_BIT, 0, 20};
    pli.pSetLayouts = &hizLayout_;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    if (f_.vkCreatePipelineLayout(device_, &pli, nullptr, &hizPipeLayout_) != VK_SUCCESS) return false;

    VkDescriptorPoolSize ps[4] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kFrames},
                                  {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 12U * kFrames},
                                  {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3U * kFrames},
                                  {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1}};
    VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.maxSets = kFrames;
    dpi.poolSizeCount = 3;
    dpi.pPoolSizes = ps;
    if (f_.vkCreateDescriptorPool(device_, &dpi, nullptr, &descPool_) != VK_SUCCESS) return false;
    for (auto& fr : frames_) {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, descPool_, 1, &setLayout_};
        if (f_.vkAllocateDescriptorSets(device_, &ai, &fr.set) != VK_SUCCESS) return false;
    }

    // Render pass: 0 renk (RGBA8), 1 derinlik kopyası (R32F, GL bindirmesi), 2 derinlik (D32, Hi-Z kaynağı).
    VkAttachmentDescription at[3] = {};
    for (int i = 0; i < 3; ++i) {
        at[i].samples = VK_SAMPLE_COUNT_1_BIT;
        at[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        at[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        at[i].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        at[i].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    }
    at[0].format = VK_FORMAT_R8G8B8A8_UNORM;
    at[1].format = VK_FORMAT_R32_SFLOAT;
    at[2].format = VK_FORMAT_D32_SFLOAT;
    at[0].initialLayout = at[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    at[1].initialLayout = at[1].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    at[2].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    at[2].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkAttachmentReference cref[2] = {{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
                                     {1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}};
    VkAttachmentReference dref{2, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 2;
    sub.pColorAttachments = cref;
    sub.pDepthStencilAttachment = &dref;
    VkSubpassDependency dep[2] = {};
    dep[0] = {VK_SUBPASS_EXTERNAL, 0,
              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                  VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,
              VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
              VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
              VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0};
    dep[1] = {0, VK_SUBPASS_EXTERNAL,
              VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
              VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
              VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT, 0};
    VkRenderPassCreateInfo rpi{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rpi.attachmentCount = 3;
    rpi.pAttachments = at;
    rpi.subpassCount = 1;
    rpi.pSubpasses = &sub;
    rpi.dependencyCount = 2;
    rpi.pDependencies = dep;
    if (f_.vkCreateRenderPass(device_, &rpi, nullptr, &pass_) != VK_SUCCESS) return false;

    auto module = [&](const std::uint32_t* code, std::size_t bytes) {
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mi.codeSize = bytes;
        mi.pCode = code;
        VkShaderModule m = VK_NULL_HANDLE;
        if (f_.vkCreateShaderModule(device_, &mi, nullptr, &m) != VK_SUCCESS) m = VK_NULL_HANDLE;
        return m;
    };
    VkShaderModule vC = module(kSpvTerrainVert, sizeof(kSpvTerrainVert));
    VkShaderModule vW = module(kSpvTerrainVertWide, sizeof(kSpvTerrainVertWide));
    VkShaderModule fr = module(kSpvTerrainFrag, sizeof(kSpvTerrainFrag));
    VkShaderModule cu = module(kSpvCull, sizeof(kSpvCull));
    VkShaderModule hz = module(kSpvHiz, sizeof(kSpvHiz));
    bool ok = vC && vW && fr && cu && hz;

    VkPipelineShaderStageCreateInfo stages[2] = {};
    stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vC, "main", nullptr};
    stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fr, "main", nullptr};
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    // Görüntü GL dokusu olarak okunduğu için Y çevrilmez; GL'de saat yönü tersi olan ön yüz burada saat yönündedir.
    rs.cullMode = VK_CULL_MODE_BACK_BIT;
    rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
    rs.lineWidth = 1.0F;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState cb[2] = {};
    cb[0].colorWriteMask = 0xF;
    cb[1].colorWriteMask = VK_COLOR_COMPONENT_R_BIT;
    VkPipelineColorBlendStateCreateInfo cbs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cbs.attachmentCount = 2;
    cbs.pAttachments = cb;
    const VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dys{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dys.dynamicStateCount = 2;
    dys.pDynamicStates = dyn;
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vin;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pDepthStencilState = &ds;
    gp.pColorBlendState = &cbs;
    gp.pDynamicState = &dys;
    gp.layout = layout_;
    gp.renderPass = pass_;
    if (ok) ok = f_.vkCreateGraphicsPipelines(device_, pcache_, 1, &gp, nullptr, &pipeCompact_) == VK_SUCCESS;
    stages[0].module = vW;
    if (ok) ok = f_.vkCreateGraphicsPipelines(device_, pcache_, 1, &gp, nullptr, &pipeWide_) == VK_SUCCESS;
    VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    cp.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, cu, "main", nullptr};
    cp.layout = layout_;
    if (ok) ok = f_.vkCreateComputePipelines(device_, pcache_, 1, &cp, nullptr, &pipeCull_) == VK_SUCCESS;
    cp.stage.module = hz;
    cp.layout = hizPipeLayout_;
    if (ok) ok = f_.vkCreateComputePipelines(device_, pcache_, 1, &cp, nullptr, &pipeHiz_) == VK_SUCCESS;
    for (VkShaderModule m : {vC, vW, fr, cu, hz})
        if (m) f_.vkDestroyShaderModule(device_, m, nullptr);
    st.pipelineMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (!ok) return false;
    // Hedefler pipeline'lardan önce 16x16 kuruldu: çerçeve tamponu ve Hi-Z setleri şimdi bağlanır.
    const int w = color_.w, h = color_.h;
    color_.w = 0;
    return ensure_targets(w, h) >= 0;
}

// ---------------------------------------------------------------- görüntüler ve tanımlayıcılar

int Renderer::ensure_atlas(int w, int h, int levels) {
    if (!device_) return -kErrState;
    if (w <= 0 || h <= 0 || levels <= 0 || levels > 16 || w > 16384 || h > 16384) return -kErrArgs;
    if (atlas_.img && atlas_.w == w && atlas_.h == h && atlas_.levels == levels) return 0;
    f_.vkDeviceWaitIdle(device_);
    if (!create_image(atlas_, w, h, levels, VK_FORMAT_R8G8B8A8_UNORM,
                      VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, cfg_.exportImages,
                      VK_IMAGE_ASPECT_COLOR_BIT))
        return -kErrMemory;
    if (descPool_) write_descriptors();
    return 1;
}

int Renderer::ensure_targets(int w, int h) {
    if (!device_) return -kErrState;
    if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return -kErrArgs;
    if (color_.img && color_.w == w && color_.h == h && fb_) return 0;
    f_.vkDeviceWaitIdle(device_);
    const VkImageUsageFlags out = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                  VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (!create_image(color_, w, h, 1, VK_FORMAT_R8G8B8A8_UNORM, out, cfg_.exportImages, VK_IMAGE_ASPECT_COLOR_BIT) ||
        !create_image(depthOut_, w, h, 1, VK_FORMAT_R32_SFLOAT, out, cfg_.exportImages, VK_IMAGE_ASPECT_COLOR_BIT) ||
        !create_image(depth_, w, h, 1, VK_FORMAT_D32_SFLOAT,
                      VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, false,
                      VK_IMAGE_ASPECT_DEPTH_BIT))
        return -kErrMemory;
    int levels = 1;
    while ((std::max(w, h) >> levels) > 0) ++levels;
    if (!create_image(hiz_, w, h, levels, VK_FORMAT_R32_SFLOAT, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                      false, VK_IMAGE_ASPECT_COLOR_BIT))
        return -kErrMemory;
    for (int i = 0; i < levels; ++i) {
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = hiz_.img;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = VK_FORMAT_R32_SFLOAT;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, static_cast<std::uint32_t>(i), 1, 0, 1};
        VkImageView v = VK_NULL_HANDLE;
        if (f_.vkCreateImageView(device_, &vi, nullptr, &v) != VK_SUCCESS) return -kErrMemory;
        hiz_.mipViews.push_back(v);
    }
    hizValid_ = false;
    if (fb_) f_.vkDestroyFramebuffer(device_, fb_, nullptr);
    fb_ = VK_NULL_HANDLE;
    if (!pass_) return 1;  // pipeline'lar henüz yok (init sırası)
    VkImageView views[3] = {color_.view, depthOut_.view, depth_.view};
    VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fi.renderPass = pass_;
    fi.attachmentCount = 3;
    fi.pAttachments = views;
    fi.width = static_cast<std::uint32_t>(w), fi.height = static_cast<std::uint32_t>(h);
    fi.layers = 1;
    if (f_.vkCreateFramebuffer(device_, &fi, nullptr, &fb_) != VK_SUCCESS) return -kErrMemory;

    // Hi-Z tanımlayıcıları: mip başına bir set.
    if (hizPool_) f_.vkDestroyDescriptorPool(device_, hizPool_, nullptr);
    hizSets_.assign(static_cast<std::size_t>(levels), VK_NULL_HANDLE);
    VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, static_cast<std::uint32_t>(levels)},
                                  {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, static_cast<std::uint32_t>(levels)}};
    VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.maxSets = static_cast<std::uint32_t>(levels);
    dpi.poolSizeCount = 2;
    dpi.pPoolSizes = ps;
    if (f_.vkCreateDescriptorPool(device_, &dpi, nullptr, &hizPool_) != VK_SUCCESS) return -kErrMemory;
    for (int i = 0; i < levels; ++i) {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, hizPool_, 1, &hizLayout_};
        if (f_.vkAllocateDescriptorSets(device_, &ai, &hizSets_[static_cast<std::size_t>(i)]) != VK_SUCCESS) return -kErrMemory;
        VkDescriptorImageInfo src{pointSampler_, i == 0 ? depth_.view : hiz_.mipViews[static_cast<std::size_t>(i - 1)],
                                  i == 0 ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL};
        VkDescriptorImageInfo dst{VK_NULL_HANDLE, hiz_.mipViews[static_cast<std::size_t>(i)], VK_IMAGE_LAYOUT_GENERAL};
        VkWriteDescriptorSet w2[2] = {};
        w2[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, hizSets_[static_cast<std::size_t>(i)], 0, 0, 1,
                 VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &src, nullptr, nullptr};
        w2[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, hizSets_[static_cast<std::size_t>(i)], 1, 0, 1,
                 VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &dst, nullptr, nullptr};
        f_.vkUpdateDescriptorSets(device_, 2, w2, 0, nullptr);
    }
    if (descPool_) write_descriptors();
    return 1;
}

void Renderer::write_descriptors() {
    for (auto& fr : frames_) {
        if (!fr.set) continue;
        VkDescriptorBufferInfo bi[16] = {};
        bi[0] = {fr.ubo.buf, 0, kUboBytes};
        bi[1] = {records_.buf, 0, VK_WHOLE_SIZE};
        bi[2] = bi[3] = bi[4] = {pool_.buf, 0, VK_WHOLE_SIZE};
        bi[5] = {sprites_.buf, 0, VK_WHOLE_SIZE};
        bi[6] = bi[13] = {slotC_.buf, 0, VK_WHOLE_SIZE};
        bi[7] = bi[14] = {slotW_.buf, 0, VK_WHOLE_SIZE};
        bi[10] = {cmdC_.buf, 0, VK_WHOLE_SIZE};
        bi[11] = {cmdW_.buf, 0, VK_WHOLE_SIZE};
        bi[12] = {counts_.buf, 0, VK_WHOLE_SIZE};
        VkDescriptorImageInfo ii[16] = {};
        ii[8] = {atlasSampler_, atlas_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        ii[9] = {lightSampler_, light_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        ii[15] = {pointSampler_, hiz_.view, VK_IMAGE_LAYOUT_GENERAL};
        VkWriteDescriptorSet w[16] = {};
        for (std::uint32_t i = 0; i < 16; ++i) {
            w[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fr.set, i, 0, 1,
                    VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bi[i], nullptr};
            if (i == 0) w[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            if (i == 8 || i == 9 || i == 15) {
                w[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                w[i].pBufferInfo = nullptr;
                w[i].pImageInfo = &ii[i];
            }
        }
        f_.vkUpdateDescriptorSets(device_, 16, w, 0, nullptr);
    }
}

// ---------------------------------------------------------------- yüklemeler

void Renderer::wait_frame(Frame& f) {
    if (f.submitted) {
        f_.vkWaitForFences(device_, 1, &f.fence, VK_TRUE, UINT64_MAX);
        f_.vkResetFences(device_, 1, &f.fence);
        f.submitted = false;
        // GPU eleme sayaçları ve süre (bu karenin sonuçları).
        const auto* c = static_cast<const std::uint32_t*>(f.readback.map);
        if (lastGpuCull_) {
            stats_.drawsCompact = std::min(c[0], maxDraws_);
            stats_.drawsWide = std::min(c[1], maxDraws_);
            stats_.visible = c[2], stats_.frustumCulled = c[3], stats_.hizCulled = c[4];
        }
        if (f.query && f.timed) {
            std::uint64_t ts[2] = {};
            if (f_.vkGetQueryPoolResults(device_, f.query, 0, 2, sizeof(ts), ts, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS &&
                ts[1] >= ts[0])
                stats_.gpuMs = static_cast<double>(ts[1] - ts[0]) * timestampPeriod_ / 1e6;
        }
        stats_.frame = f.number;
    }
    for (std::uint32_t b : f.freeBlocks) arena_.free(b);
    for (std::uint32_t s : f.freeSlots) freeSlots_.push_back(s);
    f.freeBlocks.clear(), f.freeSlots.clear();
    for (auto& b : f.overflow) destroy_buffer(b);
    f.overflow.clear();
}

void Renderer::finish() {
    if (!device_) return;
    f_.vkDeviceWaitIdle(device_);
    for (int i = 0; i < kFrames; ++i) {  // eskiden yeniye: son gönderilen karenin sayaçları kalır
        Frame& f = frames_[(cur_ + i) % kFrames];
        if (f.submitted) wait_frame(f);
    }
}

void Renderer::begin_upload_frame() {
    Frame& f = frames_[cur_];
    if (f.uploadOpen) return;
    wait_frame(f);
    stagingUsed_ = 0;
    f.uploadOpen = true;
}

bool Renderer::stage(const void* data, VkDeviceSize size, VkBuffer& buf, VkDeviceSize& offset) {
    begin_upload_frame();
    Frame& f = frames_[cur_];
    const VkDeviceSize at = (stagingUsed_ + 15U) & ~VkDeviceSize{15U};
    if (at + size <= f.staging.size) {
        std::memcpy(static_cast<std::uint8_t*>(f.staging.map) + at, data, static_cast<std::size_t>(size));
        stagingUsed_ = at + size;
        buf = f.staging.buf, offset = at;
        return true;
    }
    Buffer ov;  // büyük ani yükleme (ör. dünyaya giriş): bu kareye özel geçici tampon
    if (!create_buffer(ov, std::max<VkDeviceSize>(size, 1U << 20), VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, true)) {
        destroy_buffer(ov);
        return false;
    }
    std::memcpy(ov.map, data, static_cast<std::size_t>(size));
    buf = ov.buf, offset = 0;
    f.overflow.push_back(ov);
    return true;
}

int Renderer::set_sprites(const float* uv4, std::uint32_t count, float shrinkU, float shrinkV) {
    if (!device_) return -kErrState;
    if (!uv4 || count == 0 || count > kMaxSprites) return -kErrArgs;
    for (std::uint32_t i = 0; i < count * 4U; ++i)
        if (!std::isfinite(uv4[i]) || uv4[i] < -0.01F || uv4[i] > 1.01F) return -kErrArgs;
    f_.vkDeviceWaitIdle(device_);  // nadir (kaynak paketi yeniden yüklenince): uçuştaki kareler eski tabloyu okumasın
    std::memcpy(sprites_.map, uv4, count * 16U);
    spriteCount_ = count;
    shrink_[0] = shrinkU, shrink_[1] = shrinkV;
    return kOk;
}

int Renderer::upload_atlas(int level, const std::uint8_t* rgba) {
    if (!device_ || !atlas_.img) return -kErrState;
    if (!rgba || level < 0 || level >= atlas_.levels) return -kErrArgs;
    const int w = std::max(1, atlas_.w >> level), h = std::max(1, atlas_.h >> level);
    VkBuffer b;
    VkDeviceSize off;
    if (!stage(rgba, static_cast<VkDeviceSize>(w) * static_cast<VkDeviceSize>(h) * 4U, b, off)) return -kErrMemory;
    atlasUploads_.push_back({level, nullptr, b, off});
    return kOk;
}

int Renderer::upload_lightmap(const std::uint8_t* rgba16x16) {
    if (!device_) return -kErrState;
    if (!rgba16x16) return -kErrArgs;
    if (!stage(rgba16x16, 16U * 16U * 4U, lightBuf_, lightOff_)) return -kErrMemory;
    lightUpload_ = true;
    return kOk;
}

int Renderer::upload_section(std::uint64_t key, int ox, int oy, int oz, const std::uint32_t* palette,
                             std::uint32_t nPal, const std::uint64_t* compact, std::uint32_t nCompact,
                             const std::uint64_t* wide, std::uint32_t nWide) {
    if (!device_) return -kErrState;
    constexpr std::uint32_t kMaxFaces = 16U * 16U * 16U * 6U;
    if (nPal > kMaxPalette || nCompact + nWide > kMaxFaces || (nPal && !palette) || (nCompact && !compact) ||
        (nWide && !wide) || (ox & 15) || (oy & 15) || (oz & 15))
        return -kErrArgs;
    for (std::uint32_t i = 0; i < nCompact; ++i)
        if (!valid_compact(compact[i], nPal, spriteCount_)) return -kErrArgs;
    for (std::uint32_t i = 0; i < nWide; ++i)
        if (!valid_wide(wide + 2U * i, nPal, spriteCount_)) return -kErrArgs;
    if (nCompact + nWide == 0) {
        remove_section(key);
        return kOk;
    }

    // Yöne göre sırala (sayma sıralaması), tampona: [palet][kompakt][geniş], her parça 16 bayta hizalı.
    std::uint32_t cnt[kStreamCount][kDirCount] = {};
    for (std::uint32_t i = 0; i < nCompact; ++i) ++cnt[0][dir_of(compact[i])];
    for (std::uint32_t i = 0; i < nWide; ++i) ++cnt[1][dir_of(wide[2U * i])];
    const std::uint32_t palBytes = (nPal * 4U + 15U) & ~15U;
    const std::uint32_t cBytes = (nCompact * 8U + 15U) & ~15U;
    const std::uint32_t total = palBytes + cBytes + nWide * 16U;
    scratch_.assign((total + 7U) / 8U, 0);
    auto* bytes = reinterpret_cast<std::uint8_t*>(scratch_.data());
    if (nPal) std::memcpy(bytes, palette, nPal * 4U);
    std::uint32_t at[kStreamCount][kDirCount];
    for (int s = 0; s < kStreamCount; ++s) {
        std::uint32_t run = 0;
        for (int d = 0; d < kDirCount; ++d) at[s][d] = run, run += cnt[s][d];
    }
    auto* outC = reinterpret_cast<std::uint64_t*>(bytes + palBytes);
    auto* outW = reinterpret_cast<std::uint64_t*>(bytes + palBytes + cBytes);
    {
        std::uint32_t pos[kDirCount];
        std::memcpy(pos, at[0], sizeof(pos));
        for (std::uint32_t i = 0; i < nCompact; ++i) outC[pos[dir_of(compact[i])]++] = compact[i];
        std::memcpy(pos, at[1], sizeof(pos));
        for (std::uint32_t i = 0; i < nWide; ++i) {
            const std::uint32_t p = pos[dir_of(wide[2U * i])]++;
            outW[2U * p] = wide[2U * i], outW[2U * p + 1U] = wide[2U * i + 1U];
        }
    }

    begin_upload_frame();
    const std::uint32_t units = (total + kUnitBytes - 1U) / kUnitBytes;
    const std::uint32_t block = arena_.alloc(units);
    if (block == kNoBlock) return -kErrMemory;  // havuz dolu: çağıran bu bölümü Sodium'a bırakır
    VkBuffer sb;
    VkDeviceSize soff;
    if (!stage(bytes, total, sb, soff)) {
        arena_.free(block);
        return -kErrMemory;
    }
    const VkDeviceSize dst = static_cast<VkDeviceSize>(block) * kUnitBytes;
    poolCopies_.push_back({sb, soff, dst, total});

    Section sec;
    auto it = sections_.find(key);
    if (it != sections_.end()) {  // yeniden derleme: aynı yuva, eski blok uçuştaki kareler bitince bırakılır
        sec = it->second;
        if (sec.block != kNoBlock) pendingFreeBlocks_.push_back(sec.block);
        facesC_ -= sec.nCompact, facesW_ -= sec.nWide;
    } else {
        if (!freeSlots_.empty()) {
            sec.slot = freeSlots_.back();
            freeSlots_.pop_back();
        } else if (slotHigh_ < cfg_.maxSlots) {
            sec.slot = slotHigh_++;
        } else {
            arena_.free(block);
            poolCopies_.pop_back();
            return -kErrMemory;
        }
    }
    sec.block = block, sec.ox = ox, sec.oy = oy, sec.oz = oz, sec.nCompact = nCompact, sec.nWide = nWide;
    sections_[key] = sec;
    facesC_ += nCompact, facesW_ += nWide;

    RecWrite rw{};
    rw.slot = sec.slot;
    rw.rec[0] = static_cast<std::uint32_t>(ox), rw.rec[1] = static_cast<std::uint32_t>(oy);
    rw.rec[2] = static_cast<std::uint32_t>(oz), rw.rec[kRecFlags] = 1;
    rw.rec[kRecPalette] = static_cast<std::uint32_t>(dst / 4U);
    const std::uint32_t firstC = static_cast<std::uint32_t>((dst + palBytes) / 8U);
    const std::uint32_t firstW = static_cast<std::uint32_t>((dst + palBytes + cBytes) / 16U);
    for (int d = 0; d < kDirCount; ++d) {
        rw.rec[kRecRanges + 2U * static_cast<std::uint32_t>(d)] = firstC + at[0][d];
        rw.rec[kRecRanges + 2U * static_cast<std::uint32_t>(d) + 1U] = cnt[0][d];
        rw.rec[kRecRanges + 2U * static_cast<std::uint32_t>(6 + d)] = firstW + at[1][d];
        rw.rec[kRecRanges + 2U * static_cast<std::uint32_t>(6 + d) + 1U] = cnt[1][d];
    }
    std::memcpy(&recMirror_[static_cast<std::size_t>(sec.slot) * kRecWords], rw.rec, sizeof(rw.rec));
    recWrites_.push_back(rw);
    return kOk;
}

bool Renderer::remove_section(std::uint64_t key) {
    auto it = sections_.find(key);
    if (it == sections_.end()) return false;
    const Section sec = it->second;
    sections_.erase(it);
    facesC_ -= sec.nCompact, facesW_ -= sec.nWide;
    if (sec.block != kNoBlock) pendingFreeBlocks_.push_back(sec.block);
    pendingFreeSlots_.push_back(sec.slot);
    RecWrite rw{};
    rw.slot = sec.slot;  // bayrak 0: eleme atlar
    std::memset(&recMirror_[static_cast<std::size_t>(sec.slot) * kRecWords], 0, kRecWords * 4U);
    recWrites_.push_back(rw);
    return true;
}

void Renderer::clear_sections() {
    if (!device_) return;
    f_.vkDeviceWaitIdle(device_);
    for (auto& fr : frames_) wait_frame(fr), fr.uploadOpen = false;
    sections_.clear();
    poolCopies_.clear(), recWrites_.clear(), pendingFreeBlocks_.clear(), pendingFreeSlots_.clear();
    freeSlots_.clear();
    slotHigh_ = 0;
    facesC_ = facesW_ = 0;
    arena_.reset(arena_.capacity());
    std::fill(recMirror_.begin(), recMirror_.end(), 0U);
    // Cihazdaki kayıtlar bir sonraki karede sıfırlanır (slotHigh_ = 0: eleme hiçbir yuvayı okumaz).
}

// ---------------------------------------------------------------- kare

void Renderer::barrier_image(VkCommandBuffer cmd, Image& im, VkImageLayout to, VkAccessFlags srcA, VkAccessFlags dstA,
                             VkPipelineStageFlags srcS, VkPipelineStageFlags dstS, std::uint32_t srcQ,
                             std::uint32_t dstQ, VkImageAspectFlags aspect, bool discard) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = srcA, b.dstAccessMask = dstA;
    b.oldLayout = discard ? VK_IMAGE_LAYOUT_UNDEFINED : im.layout;
    b.newLayout = to;
    b.srcQueueFamilyIndex = srcQ, b.dstQueueFamilyIndex = dstQ;
    b.image = im.img;
    b.subresourceRange = {aspect, 0, static_cast<std::uint32_t>(im.levels), 0, 1};
    f_.vkCmdPipelineBarrier(cmd, srcS, dstS, 0, 0, nullptr, 0, nullptr, 1, &b);
    im.layout = to;
}

void Renderer::record_uploads(VkCommandBuffer cmd) {
    // Bölüm kayıtları: aynı yuvaya birden çok yazım varsa yalnızca sonuncusu (çakışan kopya bölgeleri tanımsızdır).
    if (!recWrites_.empty()) {
        std::vector<VkBufferCopy> regions;
        std::vector<std::uint8_t> seen(cfg_.maxSlots, 0);
        VkBuffer lastBuf = VK_NULL_HANDLE;
        for (std::size_t i = recWrites_.size(); i-- > 0;) {
            const RecWrite& w = recWrites_[i];
            if (seen[w.slot]) continue;
            seen[w.slot] = 1;
            VkBuffer b;
            VkDeviceSize off;
            if (!stage(w.rec, sizeof(w.rec), b, off)) continue;
            if (b != lastBuf && !regions.empty()) {
                f_.vkCmdCopyBuffer(cmd, lastBuf, records_.buf, static_cast<std::uint32_t>(regions.size()), regions.data());
                regions.clear();
            }
            lastBuf = b;
            regions.push_back({off, static_cast<VkDeviceSize>(w.slot) * kRecWords * 4U, sizeof(w.rec)});
        }
        if (!regions.empty())
            f_.vkCmdCopyBuffer(cmd, lastBuf, records_.buf, static_cast<std::uint32_t>(regions.size()), regions.data());
        recWrites_.clear();
    }
}

void Renderer::emit_cpu_draws(Frame& f, const FrameParams& p, const float planes[24]) {
    const VkDeviceSize drawBytes = static_cast<VkDeviceSize>(maxDraws_) * 20U, slotBytes = static_cast<VkDeviceSize>(maxDraws_) * 4U;
    const VkDeviceSize need = 2U * drawBytes + 2U * slotBytes + kCounts * 4U;
    if (!f.cpuDraws.buf && !create_buffer(f.cpuDraws, need, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
        return;
    auto* base = static_cast<std::uint8_t*>(f.cpuDraws.map);
    auto* cmdC = reinterpret_cast<std::uint32_t*>(base);
    auto* cmdW = reinterpret_cast<std::uint32_t*>(base + drawBytes);
    auto* slC = reinterpret_cast<std::uint32_t*>(base + 2U * drawBytes);
    auto* slW = reinterpret_cast<std::uint32_t*>(base + 2U * drawBytes + slotBytes);
    auto* counts = reinterpret_cast<std::uint32_t*>(base + 2U * drawBytes + 2U * slotBytes);
    std::memset(counts, 0, kCounts * 4U);

    // SIMD frustum (cull_best: AVX2 / NEON / skaler) kamera-göreli kutular üzerinde.
    const std::uint32_t n = slotHigh_;
    const std::uint32_t padded = (n + 63U) & ~63U;
    std::vector<float> soaStore(static_cast<std::size_t>(padded) * kAxisCount + 16U, 0.0F);
    float* aligned = soaStore.data();
    while (reinterpret_cast<std::uintptr_t>(aligned) & 63U) ++aligned;
    const float* soa[kAxisCount];
    float* axes[kAxisCount];
    for (int a = 0; a < kAxisCount; ++a) axes[a] = aligned + static_cast<std::size_t>(a) * padded, soa[a] = axes[a];
    const int ci[3] = {static_cast<int>(std::floor(p.cam[0])), static_cast<int>(std::floor(p.cam[1])),
                       static_cast<int>(std::floor(p.cam[2]))};
    const float cf[3] = {static_cast<float>(p.cam[0] - ci[0]), static_cast<float>(p.cam[1] - ci[1]),
                         static_cast<float>(p.cam[2] - ci[2])};
    for (std::uint32_t s = 0; s < n; ++s) {
        const std::uint32_t* r = &recMirror_[static_cast<std::size_t>(s) * kRecWords];
        for (int a = 0; a < 3; ++a) {
            const float mn = static_cast<float>(static_cast<std::int32_t>(r[a]) - ci[a]) - cf[a];
            axes[a][s] = mn, axes[3 + a][s] = mn + 16.0F;
        }
    }
    Frustum fr{};
    for (int i = 0; i < 8; ++i) {
        const bool real = i < 6;
        fr.nx[i] = real ? planes[i * 4] : 0.0F, fr.ny[i] = real ? planes[i * 4 + 1] : 0.0F;
        fr.nz[i] = real ? planes[i * 4 + 2] : 0.0F, fr.d[i] = real ? planes[i * 4 + 3] : 1.0F;
    }
    std::vector<std::uint8_t> mask((padded + 7U) / 8U, 0);
    if (n) cull_best()(fr, soa, n, mask.data());

    for (std::uint32_t s = 0; s < n; ++s) {
        const std::uint32_t* r = &recMirror_[static_cast<std::size_t>(s) * kRecWords];
        if (!(r[kRecFlags] & 1U)) continue;
        if (!(mask[s >> 3U] & (1U << (s & 7U)))) {
            ++counts[3];
            continue;
        }
        ++counts[2];
        const int o[3] = {static_cast<std::int32_t>(r[0]), static_cast<std::int32_t>(r[1]), static_cast<std::int32_t>(r[2])};
        const bool vis[6] = {ci[1] < o[1] + 16 + 3, ci[1] > o[1] - 3, ci[2] < o[2] + 16 + 3, ci[2] > o[2] - 3,
                             ci[0] < o[0] + 16 + 3, ci[0] > o[0] - 3};
        for (std::uint32_t st = 0; st < 2; ++st)
            for (std::uint32_t d = 0; d < 6; ++d) {
                const std::uint32_t first = r[kRecRanges + 2U * (st * 6U + d)];
                const std::uint32_t cnt = r[kRecRanges + 2U * (st * 6U + d) + 1U];
                if (!cnt || !vis[d] || counts[st] >= maxDraws_) continue;
                const std::uint32_t at = counts[st]++;
                std::uint32_t* c = (st == 0 ? cmdC : cmdW) + at * 5U;
                c[0] = 6, c[1] = cnt, c[2] = 0, c[3] = 0, c[4] = first;
                (st == 0 ? slC : slW)[at] = s;
            }
    }
    stats_.visible = counts[2], stats_.frustumCulled = counts[3], stats_.hizCulled = 0;
    stats_.drawsCompact = counts[0], stats_.drawsWide = counts[1];

    VkCommandBuffer cmd = f.cmd;
    const VkBufferCopy cc{0, 0, std::max<VkDeviceSize>(20, counts[0] * 20U)};
    const VkBufferCopy cw{drawBytes, 0, std::max<VkDeviceSize>(20, counts[1] * 20U)};
    const VkBufferCopy sc{2U * drawBytes, 0, std::max<VkDeviceSize>(4, counts[0] * 4U)};
    const VkBufferCopy sw{2U * drawBytes + slotBytes, 0, std::max<VkDeviceSize>(4, counts[1] * 4U)};
    const VkBufferCopy cn{2U * drawBytes + 2U * slotBytes, 0, kCounts * 4U};
    f_.vkCmdCopyBuffer(cmd, f.cpuDraws.buf, cmdC_.buf, 1, &cc);
    f_.vkCmdCopyBuffer(cmd, f.cpuDraws.buf, cmdW_.buf, 1, &cw);
    f_.vkCmdCopyBuffer(cmd, f.cpuDraws.buf, slotC_.buf, 1, &sc);
    f_.vkCmdCopyBuffer(cmd, f.cpuDraws.buf, slotW_.buf, 1, &sw);
    f_.vkCmdCopyBuffer(cmd, f.cpuDraws.buf, counts_.buf, 1, &cn);
}

void Renderer::build_hiz(VkCommandBuffer cmd) {
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    f_.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb,
                            0, nullptr, 0, nullptr);
    f_.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeHiz_);
    int sw = hiz_.w, sh = hiz_.h;
    for (int i = 0; i < hiz_.levels; ++i) {
        const int dw = i == 0 ? sw : std::max(1, sw / 2), dh = i == 0 ? sh : std::max(1, sh / 2);
        const std::int32_t pc[5] = {sw, sh, dw, dh, i == 0 ? 1 : 0};
        f_.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, hizPipeLayout_, 0, 1,
                                   &hizSets_[static_cast<std::size_t>(i)], 0, nullptr);
        f_.vkCmdPushConstants(cmd, hizPipeLayout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), pc);
        f_.vkCmdDispatch(cmd, static_cast<std::uint32_t>((dw + 7) / 8), static_cast<std::uint32_t>((dh + 7) / 8), 1);
        f_.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1,
                                &mb, 0, nullptr, 0, nullptr);
        sw = dw, sh = dh;
    }
}

int Renderer::render(const FrameParams& p) {
    if (!device_ || !fb_) return -kErrState;
    if (p.width != color_.w || p.height != color_.h) {
        const int r = ensure_targets(p.width, p.height);
        if (r < 0) return r;
    }
    begin_upload_frame();
    Frame& f = frames_[cur_];
    f.freeBlocks.insert(f.freeBlocks.end(), pendingFreeBlocks_.begin(), pendingFreeBlocks_.end());
    f.freeSlots.insert(f.freeSlots.end(), pendingFreeSlots_.begin(), pendingFreeSlots_.end());
    pendingFreeBlocks_.clear(), pendingFreeSlots_.clear();

    // ---- kare verisi
    FrameUbo u{};
    std::memcpy(u.mvp, p.mvp, sizeof(u.mvp));
    for (int a = 0; a < 3; ++a) {
        u.camInt[a] = static_cast<std::int32_t>(std::floor(p.cam[a]));
        u.camFrac[a] = static_cast<float>(p.cam[a] - u.camInt[a]);
    }
    std::memcpy(u.fogColor, p.fogColor, sizeof(u.fogColor));
    std::memcpy(u.fog, p.fog, sizeof(u.fog));
    u.shrink[0] = shrink_[0], u.shrink[1] = shrink_[1];
    for (int i = 0; i < 6; ++i) u.shade[i] = p.shade[i];
    frustum_planes(p.mvp, u.planes);
    // Hi-Z yalnızca önceki kare geçerliyse ve kamera az hareket ettiyse (ani dönüşte bir karelik yanlış gizlemeyi önler).
    bool useHiz = p.hiz && p.gpuCull && hizValid_ && prevValid_;
    if (useHiz) {
        double moved = 0, rot = 0;
        for (int a = 0; a < 3; ++a) moved += (p.cam[a] - prevCam_[a]) * (p.cam[a] - prevCam_[a]);
        for (int i = 0; i < 16; ++i) rot = std::max(rot, static_cast<double>(std::fabs(p.mvp[i] - prevMvp_[i])));
        if (moved > 4.0 || rot > 0.08) useHiz = false;
    }
    if (useHiz) {  // prevMvp, şimdiki kamera-göreli koordinatlar için: prevMVP * T(cam - prevCam)
        double pm[16], t[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, out[16];
        for (int i = 0; i < 16; ++i) pm[i] = prevMvp_[i];
        for (int a = 0; a < 3; ++a) t[12 + a] = p.cam[a] - prevCam_[a];
        mat_mul(pm, t, out);
        for (int i = 0; i < 16; ++i) u.prevMvp[i] = static_cast<float>(out[i]);
    }
    u.info[0] = slotHigh_;
    u.info[1] = useHiz ? 1U : 0U;
    u.info[2] = static_cast<std::uint32_t>(hiz_.levels);
    u.info[3] = maxDraws_;
    u.hizSize[0] = static_cast<float>(hiz_.w), u.hizSize[1] = static_cast<float>(hiz_.h);
    std::memcpy(f.ubo.map, &u, sizeof(u));

    // ---- ayrı Transfer kuyruğu: havuz kopyaları çizimden bağımsız akar
    bool xferSubmitted = false;
    if (xferFamily_ != family_ && !poolCopies_.empty()) {
        f_.vkResetCommandPool(device_, f.xferPool, 0);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        f_.vkBeginCommandBuffer(f.xferCmd, &bi);
        for (const Copy& c : poolCopies_) {
            const VkBufferCopy r{c.srcOff, c.dst, c.size};
            f_.vkCmdCopyBuffer(f.xferCmd, c.src, pool_.buf, 1, &r);
        }
        f_.vkEndCommandBuffer(f.xferCmd);
        ++xferValue_;
        VkTimelineSemaphoreSubmitInfo ts{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
        ts.signalSemaphoreValueCount = 1;
        ts.pSignalSemaphoreValues = &xferValue_;
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO, &ts};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &f.xferCmd;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &xferTimeline_;
        if (f_.vkQueueSubmit(xferQueue_, 1, &si, VK_NULL_HANDLE) != VK_SUCCESS) return -kErrDeviceLost;
        poolCopies_.clear();
        xferSubmitted = true;
    }

    // ---- grafik komutları
    f_.vkResetCommandPool(device_, f.pool, 0);
    VkCommandBuffer cmd = f.cmd;
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    f_.vkBeginCommandBuffer(cmd, &bi);
    f.timed = f.query != VK_NULL_HANDLE;
    if (f.timed) {
        f_.vkCmdResetQueryPool(cmd, f.query, 0, 2);
        f_.vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, f.query, 0);
    }
    // Önceki karelerin okumaları bitmeden kayıt/havuz üzerine yazılmasın (aynı kuyrukta sıra bariyeri).
    VkMemoryBarrier pre{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    pre.srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_INDIRECT_COMMAND_READ_BIT |
                        VK_ACCESS_TRANSFER_READ_BIT;
    pre.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    f_.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &pre, 0,
                            nullptr, 0, nullptr);
    for (const Copy& c : poolCopies_) {  // tek kuyruk: kopyalar karenin başında
        const VkBufferCopy r{c.srcOff, c.dst, c.size};
        f_.vkCmdCopyBuffer(cmd, c.src, pool_.buf, 1, &r);
    }
    poolCopies_.clear();
    record_uploads(cmd);

    const bool ext = cfg_.exportImages;
    const bool fenceMode = ext && !cfg_.exportSemaphores;
    const VkImageLayout shared = fenceMode ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    const std::uint32_t qExt = ext ? VK_QUEUE_FAMILY_EXTERNAL : VK_QUEUE_FAMILY_IGNORED;
    const std::uint32_t qMine = ext ? family_ : VK_QUEUE_FAMILY_IGNORED;

    // Doku yüklemeleri (headless/test) ya da GL'den gelen dokuların sahipliği.
    const auto frag = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    if (!atlasUploads_.empty() || lightUpload_) {
        if (!atlasUploads_.empty())
            barrier_image(cmd, atlas_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        for (const auto& up : atlasUploads_) {
            VkBufferImageCopy r{};
            r.bufferOffset = up.off;
            r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, static_cast<std::uint32_t>(up.level), 0, 1};
            r.imageExtent = {static_cast<std::uint32_t>(std::max(1, atlas_.w >> up.level)),
                             static_cast<std::uint32_t>(std::max(1, atlas_.h >> up.level)), 1};
            f_.vkCmdCopyBufferToImage(cmd, up.buf, atlas_.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
        }
        if (!atlasUploads_.empty())
            barrier_image(cmd, atlas_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, frag);
        atlasUploads_.clear();
        if (lightUpload_) {
            barrier_image(cmd, light_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_QUEUE_FAMILY_IGNORED,
                          VK_QUEUE_FAMILY_IGNORED, VK_IMAGE_ASPECT_COLOR_BIT, true);
            VkBufferImageCopy r{};
            r.bufferOffset = lightOff_;
            r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            r.imageExtent = {16, 16, 1};
            f_.vkCmdCopyBufferToImage(cmd, lightBuf_, light_.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
            barrier_image(cmd, light_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, frag);
            lightUpload_ = false;
        }
    }
    if (ext) {  // GL'nin yazdığı atlas ve ışık haritası: dış aileden al (GL bunları 'shared' düzeniyle bıraktı)
        for (Image* im : {&atlas_, &light_}) {
            im->layout = shared;
            barrier_image(cmd, *im, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, VK_ACCESS_SHADER_READ_BIT,
                          VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, frag, qExt, qMine);
        }
    } else {
        for (Image* im : {&atlas_, &light_})
            if (im->layout == VK_IMAGE_LAYOUT_UNDEFINED)
                barrier_image(cmd, *im, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, VK_ACCESS_SHADER_READ_BIT,
                              VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, frag);
    }
    for (Image* im : {&color_, &depthOut_})
        barrier_image(cmd, *im, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                      VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, qExt, qMine,
                      VK_IMAGE_ASPECT_COLOR_BIT, true);
    if (hiz_.layout != VK_IMAGE_LAYOUT_GENERAL)
        barrier_image(cmd, hiz_, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                      VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_QUEUE_FAMILY_IGNORED,
                      VK_QUEUE_FAMILY_IGNORED, VK_IMAGE_ASPECT_COLOR_BIT, true);

    // ---- eleme
    lastGpuCull_ = p.gpuCull;
    if (p.gpuCull) {
        f_.vkCmdFillBuffer(cmd, counts_.buf, 0, kCounts * 4U, 0);
        VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        f_.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0,
                                nullptr, 0, nullptr);
        f_.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeCull_);
        f_.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0, 1, &f.set, 0, nullptr);
        if (slotHigh_) f_.vkCmdDispatch(cmd, (slotHigh_ + 63U) / 64U, 1, 1);
        mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_SHADER_READ_BIT;
        f_.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, 0, 1, &mb, 0,
                                nullptr, 0, nullptr);
    } else {
        emit_cpu_draws(f, p, u.planes);
    }
    VkMemoryBarrier tb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    tb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    tb.dstAccessMask = VK_ACCESS_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_SHADER_READ_BIT;
    f_.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
                                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                            0, 1, &tb, 0, nullptr, 0, nullptr);

    // ---- çizim
    VkClearValue clear[3] = {};
    clear[1].color.float32[0] = 1.0F;
    clear[2].depthStencil = {1.0F, 0};
    VkRenderPassBeginInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rp.renderPass = pass_;
    rp.framebuffer = fb_;
    rp.renderArea = {{0, 0}, {static_cast<std::uint32_t>(color_.w), static_cast<std::uint32_t>(color_.h)}};
    rp.clearValueCount = 3;
    rp.pClearValues = clear;
    f_.vkCmdBeginRenderPass(cmd, &rp, VK_SUBPASS_CONTENTS_INLINE);
    const VkViewport vpt{0, 0, static_cast<float>(color_.w), static_cast<float>(color_.h), 0.0F, 1.0F};
    f_.vkCmdSetViewport(cmd, 0, 1, &vpt);
    f_.vkCmdSetScissor(cmd, 0, 1, &rp.renderArea);
    f_.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &f.set, 0, nullptr);
    f_.vkCmdBindIndexBuffer(cmd, index_.buf, 0, VK_INDEX_TYPE_UINT16);
    f_.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeCompact_);
    f_.vkCmdDrawIndexedIndirectCount(cmd, cmdC_.buf, 0, counts_.buf, 0, maxDraws_, 20);
    f_.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeWide_);
    f_.vkCmdDrawIndexedIndirectCount(cmd, cmdW_.buf, 0, counts_.buf, 4, maxDraws_, 20);
    f_.vkCmdEndRenderPass(cmd);
    depth_.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    if (p.hiz && p.gpuCull) {
        build_hiz(cmd);
        hizValid_ = true;
    } else {
        hizValid_ = false;
    }

    // Sayaçlar -> CPU (istatistik; bir sonraki bekleyişte okunur).
    VkMemoryBarrier rb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    rb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    rb.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    f_.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &rb, 0, nullptr, 0, nullptr);
    const VkBufferCopy cr{0, 0, kCounts * 4U};
    f_.vkCmdCopyBuffer(cmd, counts_.buf, f.readback.buf, 1, &cr);

    // ---- çıkışlar: GL'ye bırak ya da geri okuma için hazırla
    if (ext) {
        for (Image* im : {&color_, &depthOut_})
            barrier_image(cmd, *im, shared, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0,
                          VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qMine, qExt);
        for (Image* im : {&atlas_, &light_})
            barrier_image(cmd, *im, shared, 0, 0, frag, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qMine, qExt);
    } else {
        for (Image* im : {&color_, &depthOut_})
            barrier_image(cmd, *im, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                          VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                          VK_PIPELINE_STAGE_TRANSFER_BIT);
    }
    if (f.timed) f_.vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, f.query, 1);
    f_.vkEndCommandBuffer(cmd);

    // ---- gönderim
    VkSemaphore waits[2];
    VkPipelineStageFlags waitStages[2];
    std::uint64_t waitValues[2] = {0, 0};
    std::uint32_t nw = 0;
    if (ext && cfg_.exportSemaphores) waits[nw] = glReady_, waitStages[nw] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, ++nw;
    if (xferSubmitted) {
        waits[nw] = xferTimeline_;
        waitStages[nw] = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
        waitValues[nw] = xferValue_;
        ++nw;
    }
    std::uint64_t signalValue = 0;
    VkTimelineSemaphoreSubmitInfo ts{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
    ts.waitSemaphoreValueCount = nw;
    ts.pWaitSemaphoreValues = waitValues;
    ts.signalSemaphoreValueCount = 1;
    ts.pSignalSemaphoreValues = &signalValue;
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO, xferSubmitted ? &ts : nullptr};
    si.waitSemaphoreCount = nw;
    si.pWaitSemaphores = waits;
    si.pWaitDstStageMask = waitStages;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    if (ext && cfg_.exportSemaphores) {
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &vkDone_;
    } else {
        ts.signalSemaphoreValueCount = 0;
    }
    const VkResult sr = f_.vkQueueSubmit(queue_, 1, &si, f.fence);
    if (sr != VK_SUCCESS) return sr == VK_ERROR_DEVICE_LOST ? -kErrDeviceLost : -kErrMemory;
    f.submitted = true;
    f.uploadOpen = false;
    f.number = ++frameNo_;
    if (fenceMode || !ext) {  // GL semaforu yok (ya da test): GL okumadan önce CPU bekler
        if (f_.vkWaitForFences(device_, 1, &f.fence, VK_TRUE, UINT64_MAX) != VK_SUCCESS) return -kErrDeviceLost;
    }
    std::memcpy(prevMvp_, p.mvp, sizeof(prevMvp_));
    std::memcpy(prevCam_, p.cam, sizeof(prevCam_));
    prevValid_ = true;
    cur_ = (cur_ + 1) % kFrames;
    stats_.sections = static_cast<std::uint32_t>(sections_.size());
    stats_.facesCompact = facesC_, stats_.facesWide = facesW_;
    stats_.poolUsedUnits = arena_.used(), stats_.poolUnits = arena_.capacity();
    return kOk;
}

// ---------------------------------------------------------------- dışa aktarım ve test okuma

int Renderer::export_image(int which, SharedImage& out) {
    if (!device_ || !cfg_.exportImages) return -kErrState;
    Image* ims[4] = {&color_, &depthOut_, &atlas_, &light_};
    if (which < 0 || which > 3) return -kErrArgs;
    Image& im = *ims[which];
    out.size = im.memSize;
    out.width = im.w, out.height = im.h, out.levels = im.levels;
    out.format = which == 1 ? 1 : 0;
#ifdef _WIN32
    VkMemoryGetWin32HandleInfoKHR gi{VK_STRUCTURE_TYPE_MEMORY_GET_WIN32_HANDLE_INFO_KHR};
    gi.memory = im.mem;
    gi.handleType = memHandle_;
    HANDLE h = nullptr;
    if (f_.vkGetMemoryWin32HandleKHR(device_, &gi, &h) != VK_SUCCESS || !h) return -kErrNoInterop;
    out.handle = static_cast<std::int64_t>(reinterpret_cast<std::intptr_t>(h));
#else
    VkMemoryGetFdInfoKHR gi{VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR};
    gi.memory = im.mem;
    gi.handleType = memHandle_;
    int fd = -1;
    if (f_.vkGetMemoryFdKHR(device_, &gi, &fd) != VK_SUCCESS || fd < 0) return -kErrNoInterop;
    out.handle = fd;
#endif
    return kOk;
}

std::int64_t Renderer::export_semaphore(int which) {
    if (!device_ || !cfg_.exportSemaphores || which < 0 || which > 1) return -1;
    VkSemaphore s = which == 0 ? glReady_ : vkDone_;
#ifdef _WIN32
    VkSemaphoreGetWin32HandleInfoKHR gi{VK_STRUCTURE_TYPE_SEMAPHORE_GET_WIN32_HANDLE_INFO_KHR};
    gi.semaphore = s;
    gi.handleType = semHandle_;
    HANDLE h = nullptr;
    if (f_.vkGetSemaphoreWin32HandleKHR(device_, &gi, &h) != VK_SUCCESS || !h) return -1;
    return static_cast<std::int64_t>(reinterpret_cast<std::intptr_t>(h));
#else
    VkSemaphoreGetFdInfoKHR gi{VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR};
    gi.semaphore = s;
    gi.handleType = semHandle_;
    int fd = -1;
    if (f_.vkGetSemaphoreFdKHR(device_, &gi, &fd) != VK_SUCCESS) return -1;
    return fd;
#endif
}

namespace {
struct OneShot {
    const Fns& f;
    VkDevice dev;
    VkCommandPool pool;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    OneShot(const Fns& fns, VkDevice d, VkCommandPool p) : f(fns), dev(d), pool(p) {
        f.vkResetCommandPool(dev, pool, 0);
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool,
                                       VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        f.vkAllocateCommandBuffers(dev, &ai, &cmd);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        f.vkBeginCommandBuffer(cmd, &bi);
    }
    bool run(VkQueue q) {
        f.vkEndCommandBuffer(cmd);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd;
        const bool ok = f.vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE) == VK_SUCCESS && f.vkQueueWaitIdle(q) == VK_SUCCESS;
        f.vkResetCommandPool(dev, pool, 0);
        return ok;
    }
};
} // namespace

int Renderer::read_back(std::vector<std::uint8_t>& rgba, std::vector<float>* depth) {
    if (!device_ || cfg_.exportImages || color_.layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) return -kErrState;
    finish();
    const VkDeviceSize px = static_cast<VkDeviceSize>(color_.w) * static_cast<VkDeviceSize>(color_.h);
    Buffer hb;
    if (!create_buffer(hb, px * 8U, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
        destroy_buffer(hb);
        return -kErrMemory;
    }
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.queueFamilyIndex = family_;
    VkCommandPool pool = VK_NULL_HANDLE;
    f_.vkCreateCommandPool(device_, &pci, nullptr, &pool);
    {
        OneShot os(f_, device_, pool);
        VkBufferImageCopy r{};
        r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        r.imageExtent = {static_cast<std::uint32_t>(color_.w), static_cast<std::uint32_t>(color_.h), 1};
        f_.vkCmdCopyImageToBuffer(os.cmd, color_.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, hb.buf, 1, &r);
        r.bufferOffset = px * 4U;
        f_.vkCmdCopyImageToBuffer(os.cmd, depthOut_.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, hb.buf, 1, &r);
        os.run(queue_);
    }
    f_.vkDestroyCommandPool(device_, pool, nullptr);
    rgba.assign(static_cast<const std::uint8_t*>(hb.map), static_cast<const std::uint8_t*>(hb.map) + px * 4U);
    if (depth) {
        const auto* d = reinterpret_cast<const float*>(static_cast<const std::uint8_t*>(hb.map) + px * 4U);
        depth->assign(d, d + px);
    }
    destroy_buffer(hb);
    return kOk;
}

int Renderer::read_draws(std::vector<Draw>& out) {
    out.clear();
    if (!device_) return -kErrState;
    finish();
    const VkDeviceSize drawBytes = static_cast<VkDeviceSize>(maxDraws_) * 20U, slotBytes = static_cast<VkDeviceSize>(maxDraws_) * 4U;
    Buffer hb;
    if (!create_buffer(hb, 2U * drawBytes + 2U * slotBytes + kCounts * 4U, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
        destroy_buffer(hb);
        return -kErrMemory;
    }
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.queueFamilyIndex = family_;
    VkCommandPool pool = VK_NULL_HANDLE;
    f_.vkCreateCommandPool(device_, &pci, nullptr, &pool);
    {
        OneShot os(f_, device_, pool);
        VkBufferCopy r{0, 0, drawBytes};
        f_.vkCmdCopyBuffer(os.cmd, cmdC_.buf, hb.buf, 1, &r);
        r.dstOffset = drawBytes;
        f_.vkCmdCopyBuffer(os.cmd, cmdW_.buf, hb.buf, 1, &r);
        r.size = slotBytes, r.dstOffset = 2U * drawBytes;
        f_.vkCmdCopyBuffer(os.cmd, slotC_.buf, hb.buf, 1, &r);
        r.dstOffset = 2U * drawBytes + slotBytes;
        f_.vkCmdCopyBuffer(os.cmd, slotW_.buf, hb.buf, 1, &r);
        r.size = kCounts * 4U, r.dstOffset = 2U * drawBytes + 2U * slotBytes;
        f_.vkCmdCopyBuffer(os.cmd, counts_.buf, hb.buf, 1, &r);
        os.run(queue_);
    }
    f_.vkDestroyCommandPool(device_, pool, nullptr);
    const auto* base = static_cast<const std::uint8_t*>(hb.map);
    const auto* counts = reinterpret_cast<const std::uint32_t*>(base + 2U * drawBytes + 2U * slotBytes);
    for (std::uint32_t st = 0; st < 2; ++st) {
        const auto* c = reinterpret_cast<const std::uint32_t*>(base + st * drawBytes);
        const auto* sl = reinterpret_cast<const std::uint32_t*>(base + 2U * drawBytes + st * slotBytes);
        for (std::uint32_t i = 0; i < std::min(counts[st], maxDraws_); ++i)
            out.push_back({sl[i], st, c[i * 5U + 4U], c[i * 5U + 1U]});
    }
    destroy_buffer(hb);
    return kOk;
}

} // namespace hybrid::vkt
