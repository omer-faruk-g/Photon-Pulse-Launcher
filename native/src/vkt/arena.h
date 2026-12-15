// arena.h — v7.1 GPU yüz havuzu için buddy ayırıcı (yalnızca CPU tarafı defter; bellek Vulkan tamponunda).
// Havuz 2^maxOrder birimden oluşur (1 birim = kUnitBytes). İstek en yakın 2'nin kuvvetine yuvarlanır; boşalan
// komşu bloklar hemen birleşir, böylece uzun oturumda dış parçalanma büyümez. Tahsis/geri bırakma O(log n),
// kare başına tahsis yok (yalnızca section yüklenince). Tek iş parçacığı (render thread'i).
#pragma once
#include <cstdint>
#include <vector>

namespace hybrid::vkt {

constexpr std::uint32_t kUnitBytes = 64;
constexpr std::uint32_t kNoBlock = 0xFFFFFFFFU;

class BuddyArena {
public:
    // units: havuzdaki birim sayısı (2'nin kuvvetine aşağı yuvarlanır, en az 1).
    explicit BuddyArena(std::uint32_t units = 0) { reset(units); }
    void reset(std::uint32_t units);

    // units birimlik blok; dönüş birim ofseti ya da kNoBlock (yer yok / 0 / çok büyük).
    std::uint32_t alloc(std::uint32_t units);
    // alloc'un döndürdüğü ofset; bilinmeyen ya da iki kez bırakılan ofset yok sayılır (false).
    bool free(std::uint32_t offset);

    std::uint32_t capacity() const { return capacity_; }
    std::uint32_t used() const { return used_; }          // yuvarlanmış birim
    std::uint32_t largest_free() const;                    // en büyük tek parça (birim)
    std::uint32_t block_units(std::uint32_t offset) const; // tahsisli bloğun boyu, değilse 0
    bool check() const;                                    // defter tutarlılığı (testler)

private:
    static constexpr std::uint8_t kFree = 0x80;
    int maxOrder_ = 0;
    std::uint32_t capacity_ = 0, used_ = 0;
    std::vector<std::uint32_t> head_;            // order -> ilk serbest blok (çift bağlı liste, O(1) çıkarma)
    std::vector<std::uint32_t> next_, prev_;     // blok başı birim -> listedeki komşular
    std::vector<std::uint32_t> count_;           // order -> serbest blok sayısı
    std::vector<std::uint8_t> state_;            // birim başına: blok başıysa order | kFree, değilse 0xFF
    void push_free(int order, std::uint32_t offset);
    void unlink(int order, std::uint32_t offset);
    std::uint32_t pop_free(int order);
};

} // namespace hybrid::vkt
