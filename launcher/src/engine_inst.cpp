// engine_inst.cpp — evrensel HybridEngine jar'ının kategorilere kurulması (bkz. engine_inst.h).
#include "engine_inst.h"

#include <algorithm>
#include <cctype>

#include "launch.h"
#include "sha256.h"
#include "versions.h"

namespace hl {

namespace {

std::string lower(std::string s) {
    for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

bool is_engine_jar(const fs::path& p) {
    const std::string n = lower(U(p.filename()));
    return n.rfind("hybridengine", 0) == 0 && n.size() > 4 && n.compare(n.size() - 4, 4, ".jar") == 0;
}

bool same_file(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (!fs::is_regular_file(b, ec) || fs::file_size(a, ec) != fs::file_size(b, ec)) return false;
    return sha256_file(a) == sha256_file(b);
}

} // namespace

bool engine_supports(const std::string& mc) {
    // Mod tarafındaki adaptör listesiyle aynı tutulmalı (mod/core McAdapters).
    return mc == "1.21.4" || mc == "1.21.7" || mc == "1.21.8" || mc == "1.21.11" || mc == "26.4";
}

const char* engine_supported_text() { return "1.21.4, 1.21.7-1.21.8, 1.21.11, 26.4"; }

bool engine_vulkan_default(const std::string& mc) { return version_cmp(mc, "26.4") >= 0; }

fs::path engine_dir(const Config& c) {
    const fs::path d = P(c.mcDir) / "photonpulse" / "engine";
    std::error_code ec;
    fs::create_directories(d, ec);
    return d;
}

fs::path engine_jar_find(const Config& c) {
    fs::path best;
    fs::file_time_type bestT{};
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(engine_dir(c), ec)) {
        if (!e.is_regular_file(ec) || !is_engine_jar(e.path())) continue;
        const auto t = e.last_write_time(ec);
        if (best.empty() || t > bestT) best = e.path(), bestT = t;
    }
    return best;
}

EngineSync engine_sync(const Config& c, const fs::path& modsDir) {
    EngineSync r;
    if (c.catLegacy) return r;  // kurulum profilinde jar'ı modpack kilidi yönetir
    const fs::path src = engine_jar_find(c);
    if (src.empty()) {
        r.err = "HybridEngine jar'ı bulunamadı: " + U(engine_dir(c)) + " (tools/build_mod.ps1 derleyip buraya kopyalar)";
        return r;
    }
    std::error_code ec;
    fs::create_directories(modsDir, ec);
    const fs::path dst = modsDir / src.filename();
    for (const auto& e : fs::directory_iterator(modsDir, ec))
        if (e.is_regular_file(ec) && is_engine_jar(e.path()) && e.path().filename() != src.filename()) fs::remove(e.path(), ec);
    if (!same_file(src, dst)) {
        const fs::path tmp = modsDir / (U(src.filename()) + ".tmp");
        fs::copy_file(src, tmp, fs::copy_options::overwrite_existing, ec);
        if (!ec) fs::rename(tmp, dst, ec);
        if (ec) {
            fs::remove(tmp, ec);
            r.err = "HybridEngine jar'ı kopyalanamadı: " + U(dst);
            return r;
        }
        r.copied = true;
    }
    r.installed = true;
    r.sha256 = lower(sha256_file(dst));
    return r;
}

void engine_share_look(const fs::path& homeGameDir, const fs::path& gameDir) {
    std::error_code ec;
    if (fs::equivalent(homeGameDir, gameDir, ec)) return;
    const fs::path from = homeGameDir / "hybridengine", to = gameDir / "hybridengine";
    auto copy_if_changed = [&](const fs::path& a, const fs::path& b) {
        if (!fs::is_regular_file(a, ec)) {
            fs::remove(b, ec);  // kurulumda silinen (ör. pelerin kaldırıldı) kategoride de kalmasın
            return;
        }
        if (same_file(a, b)) return;
        fs::create_directories(b.parent_path(), ec);
        fs::copy_file(a, b, fs::copy_options::overwrite_existing, ec);
    };
    for (const char* f : {"skin.png", "skin_model.txt", "look.properties"}) copy_if_changed(from / f, to / f);
    for (const auto& e : fs::directory_iterator(from / "capes", ec))
        if (e.is_regular_file(ec)) copy_if_changed(e.path(), to / "capes" / e.path().filename());
}

} // namespace hl
