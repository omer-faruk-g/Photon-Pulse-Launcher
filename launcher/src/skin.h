// skin.h — 64x64 skin tuvali, editör araçları, geri al, PNG içe/dışa aktarma ve 3B önizleme.
#pragma once
#include <cstdint>
#include <string>

#include "imgui.h"

namespace hl {

struct SkinEditor {
    static constexpr int W = 64, H = 64, kUndo = 32;
    std::uint8_t px[W * H * 4];
    std::uint8_t undo[kUndo][W * H * 4];  // statik halka: geri alma tahsis yapmaz
    int undoHead = 0, undoCount = 0;
    bool slim = false;
    bool dirty = true;    // GPU dokusu güncellenmeli
    bool changed = false; // kaydedilmemiş değişiklik var
    unsigned int tex = 0; // GL doku adı (en yakın komşu filtre)
    // v3.5 pelerin önizlemesi (64x32, vanilla yerleşimi)
    std::uint8_t cape[64 * 32 * 4] = {0};
    bool hasCape = false, capeDirty = false, showCape = true;
    unsigned int capeTex = 0;

    // Araç durumu
    enum Tool { Brush, Eraser, Picker, Fill } tool = Brush;
    int   brush = 1;  // 1-3 px
    float color[4] = {0.85f, 0.25f, 0.2f, 1.f};
    int   zoom = 8;   // tuval ölçeği (piksel başına ekran pikseli)
    bool  grid = true, guides = true, overlay = true;
    bool  stroking = false;
    float yaw = 0.5f, pitch = 0.15f;  // önizleme açısı (radyan)
    char  pathBuf[1024] = {0};
    std::string status;

    SkinEditor();
    void reset_default();  // düz renkli varsayılan skin
    bool load_png(const std::string& path, std::string& err);  // 64x32 eski biçim otomatik dönüştürülür
    bool save_png(const std::string& path, std::string& err) const;
    bool load_png_mem(const std::string& bytes, std::string& err);  // indirilen skin (PNG baytları)
    std::string png_bytes() const;                                  // tuvalin PNG kodlaması
    void set_cape(const std::uint8_t* rgba64x32);
    void clear_cape();
    bool save_cape_png(const std::string& path, std::string& err) const;
    void push_undo();
    void pop_undo();
    void upload();         // dirty ise dokuyu GPU'ya yükler (GL bağlamı olan thread)
    void draw_ui(const std::string& gameDir, bool& requestSave);  // ImGui sekmesi
    void draw_preview(ImVec2 size);  // 3B önizleme (sürükleyerek döndürülür; pelerin dahil)
    void draw_flat(ImVec2 size);     // 2B önizleme: skin ve pelerin dokusu
};

} // namespace hl
