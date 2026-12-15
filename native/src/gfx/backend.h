// backend.h — v5.0 çift grafik arka ucu: arka uç türleri, yetenek bitleri, özellik kapıları.
// Native motor oyunun çizimine dokunmaz: arka ucu tanır, sürücüyü yoklar ve hangi çizim özelliğinin güvenle
// açılabileceğine karar verir. Kararı Java tarafı (FeatureGate) uygular. İstisna yok, her yol hata kodu döndürür.
#pragma once
#include <cstddef>
#include <cstdint>

namespace hybrid::gfx {

// Oyunun gerçekte kullandığı çizici (Java'daki GraphicsBackendDetector ile aynı sayılar).
enum class Kind : int { Unknown = 0, OpenGL = 1, Vulkan = 2, VulkanMod = 3 };

// Yetenek bitleri (yoklama + GL bilgisinden).
enum Cap : std::uint32_t {
    kCapPresent = 1U << 0,         // Vulkan loader + en az bir cihaz
    kCapVk12 = 1U << 1,
    kCapVk13 = 1U << 2,
    kCapTimeline = 1U << 3,        // timeline semaphore (1.3 çekirdek ya da VK_KHR_timeline_semaphore)
    kCapDynRendering = 1U << 4,    // dynamic rendering (1.3 çekirdek ya da VK_KHR_dynamic_rendering)
    kCapCompute = 1U << 5,         // compute destekli kuyruk ailesi
    kCapSoftware = 1U << 6,        // CPU/yazılım sürücü (lavapipe, llvmpipe, SwiftShader)
    kCapSwapchain = 1U << 7,       // VK_KHR_swapchain
    kCapGl30 = 1U << 8,            // OpenGL 3.0+ (FBO blit)
    kCapGl43 = 1U << 9,            // OpenGL 4.3+ (compute, SSBO)
    kCapZink = 1U << 10,           // OpenGL, Vulkan üstünde Zink ile
    kCapMobile = 1U << 11,         // Adreno/Mali/PowerVR/Turnip/Panfrost sınıfı
    kCapGlCopyImage = 1U << 12,    // GL 4.3 öncesi: ARB_copy_image + ARB_texture_storage (kare üretimi yeter)
    kCapGlCompute = 1U << 13,      // GL 4.3 öncesi: ARB_compute_shader + ARB_shader_storage_buffer_object (Hi-Z)
};

// HybridEngine çizim özellikleri (Java FeatureGate.F_* ile aynı).
enum Feature : std::uint32_t {
    kFeatRenderScale = 1U << 0,
    kFeatCas = 1U << 1,
    kFeatFrameGen = 1U << 2,
    kFeatHiZ = 1U << 3,
    kFeatPlayerCull = 1U << 4,
    kFeatZoom = 1U << 5,
};
constexpr std::uint32_t kAllFeatures = 0x3FU;

// Sürücü kimliği (VkDriverId) için okunur ad; bilinmeyen için "Vulkan".
const char* driver_id_name(std::uint32_t id);

struct DeviceInfo {
    std::uint32_t api = 0;          // VK_MAKE_VERSION biçiminde
    std::uint32_t vendor = 0;
    std::uint32_t device = 0;
    std::uint32_t driverId = 0;     // 0 = bilinmiyor (Vulkan 1.0 sürücü)
    std::uint32_t driverVersion = 0;
    std::uint32_t type = 0;         // VkPhysicalDeviceType
    std::uint32_t caps = 0;
    std::uint32_t hybrid = 0;       // v7.1 hibrit Vulkan arazi hattı ön koşulları (kHyb*)
    char name[256] = {};
    char driverName[256] = {};
    char driverInfo[256] = {};
};

// v7.1 hibrit Vulkan arazi hattı için cihaz bitleri (yoklama; asıl kapı oyunda GL eşleşmesiyle verilir).
constexpr std::uint32_t kHybVk12 = 1U, kHybExtMemory = 2U, kHybExtSemaphore = 4U, kHybTransferQueue = 8U,
                        kHybIndirectCount = 16U;
constexpr std::uint32_t kHybRequired = kHybVk12 | kHybExtMemory;  // semafor yoksa CPU çiti (yavaş) ile çalışır
const char* hybrid_text(std::uint32_t bits);  // "hazir" ya da eksik olanın Türkçe adı

enum ProbeStatus : int {
    kProbeOk = 0,
    kProbeNoLoader = 1,      // vulkan-1.dll / libvulkan.so.1 yok
    kProbeNoEntry = 2,       // vkGetInstanceProcAddr yok
    kProbeNoInstance = 3,    // vkCreateInstance başarısız (sürücü yok ya da bozuk)
    kProbeNoDevice = 4,      // cihaz yok
    kProbeBadFunctions = 5,  // zorunlu fonksiyon alınamadı
};
const char* probe_status_text(int status);

struct ProbeResult {
    int status = kProbeNoLoader;
    std::uint32_t instanceApi = 0;
    int deviceCount = 0;
    DeviceInfo best;          // en uygun cihaz: harici > tümleşik > sanal > diğer > CPU
};

// GL tarafının bildirdiği bilgi (Java glGetString ile okur; native GL çağrısı yapmaz).
struct GlInfo {
    int major = 0, minor = 0;
    const char* renderer = "";  // GL_RENDERER
    const char* vendor = "";    // GL_VENDOR
    std::uint32_t extra = 0;    // Java'nın uzantılardan bulduğu ek bitler (ör. ARB compute + SSBO -> kCapGl43)
};

// Arka uç arayüzü: yetenekler + istenen özelliklerden izin verilenleri seçer, kapatılanlar için neden yazar.
class IGraphicsBackend {
public:
    virtual ~IGraphicsBackend() = default;
    virtual Kind kind() const = 0;
    virtual const char* name() const = 0;   // "Vulkan" ya da "OpenGL"
    virtual const char* detail() const = 0; // "VulkanMod", "Zink", sürücü adı ya da ""
    virtual std::uint32_t caps() const = 0;
    // requested: adaptörün sunduğu özellikler. Dönüş: izin verilenler. why: kapatılan her özellik için
    // "özellik: neden" satırları ('\n' ayrımlı), sığmazsa kırpılır.
    virtual std::uint32_t allowed(std::uint32_t requested, char* why, std::size_t whyCap) const = 0;
};

// Yardımcı: neden satırı ekler (sığmazsa kırpar, her zaman sıfır sonlu).
void append_reason(char* why, std::size_t cap, const char* feature, const char* reason);
const char* feature_name(std::uint32_t feature);

// GL dizilerinden yetenek bitleri: "4.6.0 NVIDIA ..." sürümü Java ayrıştırır; burada renderer/vendor bakılır.
std::uint32_t gl_caps(const GlInfo& gl);
// Cihaz bilgisinden yetenek bitleri (uzantı listesi ayrı verilir).
bool is_software(const DeviceInfo& d);
bool is_mobile_gpu(const DeviceInfo& d);

} // namespace hybrid::gfx
