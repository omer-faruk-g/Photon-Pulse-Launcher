// renderer.h — v7.1 hibrit Vulkan arazi motoru: kendi Vulkan cihazımızda tam küp yüzlerini (8/16 baytlık paketler)
// instanced + indirect çizer; görünürlüğü GPU'da (compute: frustum + önceki karenin Hi-Z'si) ya da CPU'da (SIMD)
// hesaplar. Sonuç renk + derinlik görüntüsüdür; GL tarafı (gl_interop) bunları paylaşılan bellekten okuyup oyunun
// karesine bindirir. Testlerde GL olmadan (headless) çalışır ve görüntü geri okunur.
//
// İş parçacığı: tüm çağrılar tek bir iş parçacığından (oyunda render thread'i). İstisna yok; hatalar kod döner.
#pragma once
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "arena.h"
#include "vkfn.h"

namespace hybrid::vkt {

enum InitCode : int {
    kOk = 0,
    kErrNoLoader = 1,
    kErrInstance = 2,      // Vulkan 1.2 instance yok
    kErrNoDevice = 3,      // uygun cihaz yok (1.2, drawIndirectCount, shaderDrawParameters, GL UUID eşleşmesi)
    kErrNoInterop = 4,     // dış bellek/semafor uzantıları yok
    kErrDevice = 5,        // vkCreateDevice başarısız
    kErrMemory = 6,        // tampon/görüntü ayrılamadı
    kErrPipeline = 7,      // shader/pipeline oluşturulamadı
    kErrState = 8,         // yanlış sırada çağrı
    kErrDeviceLost = 9,
    kErrArgs = 10,
};
const char* init_code_text(int c);

struct Config {
    PFN_vkGetInstanceProcAddr gipa = nullptr;  // nullptr: sistem loader'ı
    const char* cacheDir = nullptr;            // VkPipelineCache klasörü (nullptr: önbelleksiz)
    const std::uint8_t* deviceUuid = nullptr;  // GL'nin GL_DEVICE_UUID_EXT'i (16 bayt) ya da nullptr = herhangi
    bool exportImages = false;                 // GL paylaşımı için dışa aktarılabilir görüntüler
    bool exportSemaphores = false;             // false: CPU çiti ile eşzamanlama (yalnızca test/zorlama)
    std::uint32_t poolBytes = 0;               // yüz havuzu; 0 = VRAM bütçesine göre (32-256 MB)
    std::uint32_t maxSlots = 65536;            // en fazla bölüm
    std::uint32_t engineVersion = 0;
    bool preferSoftware = false;               // testler: CPU sürücüsüne de izin ver
};

struct Status {
    int code = kErrState;
    char why[256] = {};
    char device[256] = {};
    std::uint32_t api = 0, vendor = 0, deviceId = 0, driverVersion = 0;
    bool transferQueue = false;   // ayrı Transfer kuyruğu kullanılıyor
    bool semaphores = false;      // GPU semaforlarıyla eşzamanlama
    bool memoryBudget = false;
    bool software = false;
    std::uint64_t vramBudget = 0, vramUsage = 0;  // cihaz yerel yığın (bayt), bütçe uzantısı yoksa 0
    int cacheStatus = 0;          // cache.h kCache*
    double pipelineMs = 0;        // pipeline oluşturma süresi (önbellekle ikinci açılışta düşer)
    std::uint32_t poolBytes = 0;
};

struct FrameParams {
    float mvp[16] = {};            // sütun öncelikli (JOML / GL)
    double cam[3] = {};            // kamera dünya konumu
    float fogColor[4] = {};
    float fog[4] = {};             // çevresel başlangıç/bitiş, görüş mesafesi başlangıç/bitiş
    float shade[6] = {0.5F, 1.0F, 0.8F, 0.8F, 0.6F, 0.6F};
    int width = 0, height = 0;
    bool hiz = true;
    bool gpuCull = true;
};

struct FrameStats {
    std::uint32_t sections = 0;    // yerleşik bölüm
    std::uint32_t visible = 0, frustumCulled = 0, hizCulled = 0;
    std::uint32_t drawsCompact = 0, drawsWide = 0;
    std::uint64_t facesCompact = 0, facesWide = 0;  // havuzdaki yüz sayısı
    double gpuMs = 0;              // son tamamlanan karenin GPU süresi (zaman damgası, yoksa 0)
    std::uint32_t poolUsedUnits = 0, poolUnits = 0;
    std::uint64_t frame = 0;
};

// GL'ye verilecek dışa aktarılmış tutamaçlar. Linux: fd (GL sahiplenir), Windows: NT HANDLE (çağıran kapatır).
struct SharedImage {
    std::int64_t handle = -1;
    std::uint64_t size = 0;      // bellek boyu (glImportMemory*)
    int width = 0, height = 0, levels = 1;
    int format = 0;              // 0 RGBA8, 1 R32F
};

class Renderer {
public:
    Renderer() = default;
    ~Renderer() { shutdown(); }
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    int init(const Config& cfg, Status& st);
    void shutdown();
    bool ready() const { return device_ != VK_NULL_HANDLE; }
    const Status& status() const { return status_; }

    // ---- dokular ----
    // uv4: sprite başına u0 v0 u1 v1. shrink: atlas UV içe çekme (Sodium TexCoordShrink karşılığı).
    int set_sprites(const float* uv4, std::uint32_t count, float shrinkU, float shrinkV);
    std::uint32_t sprite_count() const { return spriteCount_; }
    // Atlas görüntüsünü (yeniden) oluşturur. Dönüş: 1 yeniden oluşturuldu (GL yeniden içe aktarmalı), 0 aynı, <0 hata.
    int ensure_atlas(int w, int h, int levels);
    int upload_atlas(int level, const std::uint8_t* rgba);  // headless/test: GL yokken pikseller
    int upload_lightmap(const std::uint8_t* rgba16x16);    // headless/test

    // ---- bölümler ----
    // Paketler doğrulanır (pack.h valid_*); geçersiz paket varsa bölüm reddedilir (kErrArgs).
    int upload_section(std::uint64_t key, int ox, int oy, int oz, const std::uint32_t* palette, std::uint32_t nPal,
                       const std::uint64_t* compact, std::uint32_t nCompact, const std::uint64_t* wide,
                       std::uint32_t nWide);
    bool remove_section(std::uint64_t key);
    void clear_sections();
    std::uint32_t section_count() const { return static_cast<std::uint32_t>(sections_.size()); }

    // ---- kare ----
    // Hedef boyutu (yeniden) oluşturur. Dönüş: 1 yeniden oluşturuldu, 0 aynı, <0 hata.
    int ensure_targets(int w, int h);
    int render(const FrameParams& p);
    FrameStats stats() const { return stats_; }
    // GPU'yu bekler ve son karenin sayaçlarını stats()'a alır (testler ve teşhis; oyunda stats() 1-2 kare geriden gelir).
    void finish();

    // ---- GL paylaşımı ----
    // which: 0 renk, 1 derinlik (R32F), 2 atlas, 3 ışık haritası. Her çağrı yeni bir tutamaç üretir.
    int export_image(int which, SharedImage& out);
    // which: 0 GL hazır (GL -> VK), 1 VK bitti (VK -> GL).
    std::int64_t export_semaphore(int which);

    // ---- test ----
    // Son karenin renk (RGBA8) ve derinlik (R32F) görüntüsünü okur (yalnızca dışa aktarım kapalıyken).
    int read_back(std::vector<std::uint8_t>& rgba, std::vector<float>* depth);
    // CPU yolunun ürettiği ya da GPU'nun yazdığı çizim listesi (slot, akış, yön, ilk, sayı) — eşitlik testleri için.
    struct Draw { std::uint32_t slot, stream, first, count; };
    int read_draws(std::vector<Draw>& out);

private:
    struct Buffer {
        VkBuffer buf = VK_NULL_HANDLE;
        VkDeviceMemory mem = VK_NULL_HANDLE;
        void* map = nullptr;
        VkDeviceSize size = 0;
    };
    struct Image {
        VkImage img = VK_NULL_HANDLE;
        VkDeviceMemory mem = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkDeviceSize memSize = 0;
        int w = 0, h = 0, levels = 1;
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
        bool external = false;
        std::vector<VkImageView> mipViews;
    };
    struct Section {
        std::uint32_t slot = 0;
        std::uint32_t block = kNoBlock;  // havuz bloğu (birim)
        int ox = 0, oy = 0, oz = 0;
        std::uint32_t nCompact = 0, nWide = 0;
    };
    struct RecWrite {
        std::uint32_t slot;
        std::uint32_t rec[32];
    };
    struct Copy {
        VkBuffer src;
        VkDeviceSize srcOff, dst, size;
    };
    struct Frame {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkCommandPool xferPool = VK_NULL_HANDLE;
        VkCommandBuffer xferCmd = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        Buffer ubo, readback, staging, cpuDraws;
        VkDescriptorSet set = VK_NULL_HANDLE;
        VkQueryPool query = VK_NULL_HANDLE;
        std::vector<std::uint32_t> freeBlocks, freeSlots;
        std::vector<Buffer> overflow;  // sığmayan yüklemeler için geçici staging
        bool submitted = false;
        bool uploadOpen = false;  // staging bu kare için yeniden kullanılabilir (çit beklendi)
        bool timed = false;
        std::uint64_t number = 0;
    };

    bool load_instance_fns();
    bool load_device_fns();
    bool pick_device(const Config& cfg, Status& st);
    bool create_device(const Config& cfg, Status& st);
    bool create_buffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props,
                       bool concurrent = false);
    void destroy_buffer(Buffer& b);
    bool create_image(Image& im, int w, int h, int levels, VkFormat fmt, VkImageUsageFlags usage, bool external,
                      VkImageAspectFlags aspect);
    void destroy_image(Image& im);
    std::int32_t memory_type(std::uint32_t bits, VkMemoryPropertyFlags props) const;
    bool create_pipelines(Status& st);
    bool create_static_resources();
    void write_descriptors();
    void wait_frame(Frame& f);
    void read_budget(Status& st) const;
    bool stage(const void* data, VkDeviceSize size, VkBuffer& buf, VkDeviceSize& offset);  // aktif karenin staging'ine
    std::vector<std::uint64_t> scratch_;  // yön sıralaması için (tahsissiz tekrar kullanım)
    void begin_upload_frame();
    void record_uploads(VkCommandBuffer cmd);
    void emit_cpu_draws(Frame& f, const FrameParams& p, const float planes[24]);
    void barrier_image(VkCommandBuffer cmd, Image& im, VkImageLayout to, VkAccessFlags srcA, VkAccessFlags dstA,
                       VkPipelineStageFlags srcS, VkPipelineStageFlags dstS, std::uint32_t srcQ = VK_QUEUE_FAMILY_IGNORED,
                       std::uint32_t dstQ = VK_QUEUE_FAMILY_IGNORED, VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT,
                       bool discard = false);
    void build_hiz(VkCommandBuffer cmd);
    void save_cache();

    Fns f_{};
    void* loaderLib_ = nullptr;
    Status status_{};
    Config cfg_{};
    VkInstance instance_ = VK_NULL_HANDLE;
    VkPhysicalDevice phys_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE, xferQueue_ = VK_NULL_HANDLE;
    std::uint32_t family_ = 0, xferFamily_ = 0;
    VkPhysicalDeviceMemoryProperties memProps_{};
    float timestampPeriod_ = 0;
    bool timestamps_ = false;
    std::uint32_t maxDraws_ = 0;
    VkExternalMemoryHandleTypeFlagBits memHandle_{};
    VkExternalSemaphoreHandleTypeFlagBits semHandle_{};

    VkPipelineCache pcache_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE, hizLayout_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE, hizPipeLayout_ = VK_NULL_HANDLE;
    VkPipeline pipeCompact_ = VK_NULL_HANDLE, pipeWide_ = VK_NULL_HANDLE, pipeCull_ = VK_NULL_HANDLE,
               pipeHiz_ = VK_NULL_HANDLE;
    VkRenderPass pass_ = VK_NULL_HANDLE;
    VkFramebuffer fb_ = VK_NULL_HANDLE;
    VkDescriptorPool descPool_ = VK_NULL_HANDLE, hizPool_ = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> hizSets_;
    VkSampler atlasSampler_ = VK_NULL_HANDLE, lightSampler_ = VK_NULL_HANDLE, pointSampler_ = VK_NULL_HANDLE;
    VkSemaphore glReady_ = VK_NULL_HANDLE, vkDone_ = VK_NULL_HANDLE, xferTimeline_ = VK_NULL_HANDLE;
    std::uint64_t xferValue_ = 0;

    Buffer pool_, records_, sprites_, index_, cmdC_, cmdW_, slotC_, slotW_, counts_;
    Image color_, depthOut_, depth_, hiz_, atlas_, light_;
    static constexpr int kFrames = 2;
    Frame frames_[kFrames];
    int cur_ = 0;               // yüklemelerin ve bir sonraki render'ın kullanacağı kare
    VkDeviceSize stagingUsed_ = 0;
    std::vector<Copy> poolCopies_;
    std::vector<RecWrite> recWrites_;
    std::vector<std::uint32_t> pendingFreeBlocks_, pendingFreeSlots_;

    BuddyArena arena_;
    std::unordered_map<std::uint64_t, Section> sections_;
    std::vector<std::uint32_t> freeSlots_;
    std::uint32_t slotHigh_ = 0;            // kullanılan en yüksek yuva + 1
    std::vector<std::uint32_t> recMirror_;  // CPU kopyası (CPU eleme yolu)
    std::uint32_t spriteCount_ = 0;
    float shrink_[2] = {};
    struct PendingTex { int level; Buffer* none; VkBuffer buf; VkDeviceSize off; };
    std::vector<PendingTex> atlasUploads_;
    bool lightUpload_ = false;
    VkBuffer lightBuf_ = VK_NULL_HANDLE;
    VkDeviceSize lightOff_ = 0;
    std::uint64_t facesC_ = 0, facesW_ = 0;

    bool hizValid_ = false;
    float prevMvp_[16] = {};
    double prevCam_[3] = {};
    bool prevValid_ = false;
    bool lastGpuCull_ = true;
    FrameStats stats_{};
    std::uint64_t frameNo_ = 0;
};

// mvp'den 6 frustum düzlemi (Gribb-Hartmann), içeride dot(n,p)+d >= 0; sıra: sol sağ alt üst yakın uzak.
void frustum_planes(const float mvp[16], float out[24]);

} // namespace hybrid::vkt
