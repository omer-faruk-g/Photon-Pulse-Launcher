// backend_impl.h — somut arka uçlar, Vulkan yoklaması ve yönlendirici (native içi; JNI ve launcher kullanır).
#pragma once
#include "backend.h"
#include "vk_min.h"

namespace hybrid::gfx {

bool contains_ci(const char* hay, const char* needle);

class OpenGLBackend final : public IGraphicsBackend {
public:
    explicit OpenGLBackend(const GlInfo& gl);
    Kind kind() const override { return Kind::OpenGL; }
    const char* name() const override { return "OpenGL"; }
    const char* detail() const override { return detail_; }
    std::uint32_t caps() const override { return caps_; }
    std::uint32_t allowed(std::uint32_t requested, char* why, std::size_t whyCap) const override;

private:
    std::uint32_t caps_;
    char detail_[16] = {};
};

// Minecraft 26.4+ yerleşik Vulkan çizicisi ya da VulkanMod. probe: aynı süreçte ya da launcher'ın alt sürecinde
// yapılmış yoklama (yoksa status != kProbeOk; o zaman oyunun cihazı çalıştığı için yetenekler bilinmiyor sayılır).
class VulkanBackend final : public IGraphicsBackend {
public:
    VulkanBackend(Kind kind, const ProbeResult& probe, const char* deviceName);
    Kind kind() const override { return kind_; }
    const char* name() const override { return "Vulkan"; }
    const char* detail() const override { return detail_; }
    std::uint32_t caps() const override { return caps_; }
    std::uint32_t allowed(std::uint32_t requested, char* why, std::size_t whyCap) const override;

private:
    Kind kind_;
    std::uint32_t caps_;
    char detail_[64] = {};
};

// Vulkan yoklaması: yüzeysiz instance açar, cihazları okur, instance'ı kapatır. Oyunun nesnelerine dokunmaz.
// gipa == nullptr ise loader yüklenir (libPath == nullptr: platform varsayılanı). Testler sahte gipa verebilir.
ProbeResult vk_probe(vk::PFN_GetInstanceProcAddr gipa, const char* libPath = nullptr);

// Seçim sonucu: arka uç + izin verilen özellikler + nedenler. JSON rapor için de kullanılır.
struct Selection {
    Kind kind = Kind::Unknown;
    char name[16] = {};
    char detail[64] = {};
    std::uint32_t caps = 0;
    std::uint32_t requested = 0;
    std::uint32_t allowed = 0;
    char why[1024] = {};
};

// kind: oyunun bildirdiği çizici. gl: OpenGL için (Vulkan'da yok sayılır). probe: Vulkan için (nullptr olabilir).
Selection select_backend(Kind kind, std::uint32_t requested, const GlInfo& gl, const ProbeResult* probe,
                         const char* deviceName);

// {"backend":"Vulkan","detail":"...","caps":N,"requested":N,"allowed":N,"disabled":["..."]} biçiminde yazar.
// Dönüş: yazılan bayt (sonlandırıcı hariç), sığmazsa -1.
int selection_json(const Selection& s, char* out, std::size_t cap);
// Yoklama sonucunu JSON yazar (launcher --gfx-probe çıktısı). Dönüş: yazılan bayt ya da -1.
int probe_json(const ProbeResult& p, char* out, std::size_t cap);

} // namespace hybrid::gfx
