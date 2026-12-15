// arena.cpp — buddy ayırıcı (bkz. arena.h).
#include "arena.h"

#include <algorithm>

namespace hybrid::vkt {

namespace {
int order_for(std::uint32_t units) {
    int o = 0;
    while ((1U << o) < units) ++o;
    return o;
}
} // namespace

void BuddyArena::reset(std::uint32_t units) {
    maxOrder_ = 0;
    while (maxOrder_ < 30 && (2U << maxOrder_) <= units) ++maxOrder_;
    capacity_ = units ? (1U << maxOrder_) : 0;
    used_ = 0;
    head_.assign(static_cast<std::size_t>(maxOrder_) + 1, kNoBlock);
    count_.assign(static_cast<std::size_t>(maxOrder_) + 1, 0);
    next_.assign(capacity_, kNoBlock);
    prev_.assign(capacity_, kNoBlock);
    state_.assign(capacity_, 0xFF);
    if (capacity_) push_free(maxOrder_, 0);
}

void BuddyArena::push_free(int order, std::uint32_t off) {
    const auto o = static_cast<std::size_t>(order);
    state_[off] = static_cast<std::uint8_t>(order) | kFree;
    prev_[off] = kNoBlock;
    next_[off] = head_[o];
    if (head_[o] != kNoBlock) prev_[head_[o]] = off;
    head_[o] = off;
    ++count_[o];
}

void BuddyArena::unlink(int order, std::uint32_t off) {
    const auto o = static_cast<std::size_t>(order);
    if (prev_[off] != kNoBlock) next_[prev_[off]] = next_[off];
    else head_[o] = next_[off];
    if (next_[off] != kNoBlock) prev_[next_[off]] = prev_[off];
    prev_[off] = next_[off] = kNoBlock;
    --count_[o];
}

std::uint32_t BuddyArena::pop_free(int order) {
    const std::uint32_t off = head_[static_cast<std::size_t>(order)];
    if (off != kNoBlock) unlink(order, off);
    return off;
}

std::uint32_t BuddyArena::alloc(std::uint32_t units) {
    if (units == 0 || capacity_ == 0 || units > capacity_) return kNoBlock;
    const int want = order_for(units);
    int o = want;
    while (o <= maxOrder_ && head_[static_cast<std::size_t>(o)] == kNoBlock) ++o;
    if (o > maxOrder_) return kNoBlock;
    std::uint32_t off = pop_free(o);
    while (o > want) {  // böl: üst yarı serbest listeye
        --o;
        push_free(o, off + (1U << o));
    }
    state_[off] = static_cast<std::uint8_t>(want);
    used_ += 1U << want;
    return off;
}

bool BuddyArena::free(std::uint32_t off) {
    if (off >= capacity_) return false;
    const std::uint8_t s = state_[off];
    if (s == 0xFF || (s & kFree)) return false;  // blok başı değil ya da zaten serbest
    int o = s;
    used_ -= 1U << o;
    while (o < maxOrder_) {
        const std::uint32_t buddy = off ^ (1U << o);
        if (state_[buddy] != (static_cast<std::uint8_t>(o) | kFree)) break;
        unlink(o, buddy);
        state_[buddy] = 0xFF;
        state_[std::max(off, buddy)] = 0xFF;
        off = std::min(off, buddy);
        ++o;
    }
    push_free(o, off);
    return true;
}

std::uint32_t BuddyArena::largest_free() const {
    for (int o = maxOrder_; o >= 0; --o)
        if (head_[static_cast<std::size_t>(o)] != kNoBlock) return 1U << o;
    return 0;
}

std::uint32_t BuddyArena::block_units(std::uint32_t off) const {
    if (off >= capacity_) return 0;
    const std::uint8_t s = state_[off];
    if (s == 0xFF || (s & kFree)) return 0;
    return 1U << s;
}

bool BuddyArena::check() const {
    // Her birim tam bir bloğa ait olmalı, serbest listedekiler state ile uyumlu, used doğru.
    std::uint32_t used = 0, at = 0;
    while (at < capacity_) {
        const std::uint8_t s = state_[at];
        if (s == 0xFF) return false;
        const int o = s & 0x7F;
        if (o > maxOrder_ || (at & ((1U << o) - 1U))) return false;
        for (std::uint32_t i = at + 1; i < at + (1U << o); ++i)
            if (state_[i] != 0xFF) return false;
        if (!(s & kFree)) {
            used += 1U << o;
        }
        at += 1U << o;
    }
    // Serbest listeler: her eleman doğru order'da serbest blok başı, sayılar tutarlı, döngü yok.
    std::size_t listed = 0, freeBlocks = 0;
    for (int o = 0; o <= maxOrder_; ++o) {
        std::uint32_t n = 0, prev = kNoBlock;
        for (std::uint32_t b = head_[static_cast<std::size_t>(o)]; b != kNoBlock; b = next_[b]) {
            if (state_[b] != (static_cast<std::uint8_t>(o) | kFree) || prev_[b] != prev || ++n > capacity_) return false;
            prev = b;
        }
        if (n != count_[static_cast<std::size_t>(o)]) return false;
        listed += n;
    }
    for (std::uint32_t i = 0; i < capacity_; ++i)
        if (state_[i] != 0xFF && (state_[i] & kFree)) ++freeBlocks;
    return used == used_ && listed == freeBlocks;
}

} // namespace hybrid::vkt
