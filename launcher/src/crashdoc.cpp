// crashdoc.cpp — v3.3 Akıllı Çökme Doktoru (bkz. crashdoc.h).
#include "crashdoc.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <map>
#include <set>
#include <system_error>

#include "modscan.h"

namespace hl {
namespace {

constexpr std::size_t kTailBytes = 2u * 1024u * 1024u;  // latest.log / game_output.log: son 2 MB yeter

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<std::string> split_lines(const std::string& t) {
    std::vector<std::string> out;
    std::size_t s = 0;
    while (s < t.size()) {
        std::size_t e = t.find('\n', s);
        if (e == std::string::npos) e = t.size();
        std::string l = t.substr(s, e - s);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        out.push_back(std::move(l));
        s = e + 1;
    }
    return out;
}

bool id_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.';
}

// "... 'Ad' (id) ..." biçiminde, from'dan sonraki ilk mod kimliği.
std::string paren_id(const std::string& l, std::size_t from = 0) {
    const std::size_t q = l.find("' (", from);
    if (q == std::string::npos) return "";
    const std::size_t b = q + 3, e = l.find(')', b);
    if (e == std::string::npos) return "";
    const std::string id = l.substr(b, e - b);
    return !id.empty() && std::all_of(id.begin(), id.end(), id_char) ? id : "";
}

// " of <id>" ya da " of mod 'Ad' (id)" — seg içinde.
std::string dep_id(const std::string& seg) {
    if (const std::string id = paren_id(seg); !id.empty()) return id;
    const std::size_t of = seg.rfind(" of ");
    if (of == std::string::npos) return "";
    std::string id;
    for (std::size_t i = of + 4; i < seg.size() && id_char(seg[i]); ++i) id += seg[i];
    return id;
}

// Fabric Loader bağımlılık çözümü ("Some of your mods are incompatible ...") satırları.
bool fabric_resolution(const std::vector<std::string>& lines, CrashDiag& d) {
    for (const auto& l : lines) {
        const std::size_t mod = l.find("Mod '");
        if (mod == std::string::npos) continue;
        const std::string id = paren_id(l, mod);
        if (id.empty()) continue;
        if (const std::size_t r = l.find(" requires ", mod); r != std::string::npos) {
            const std::size_t miss = l.find(", which is missing", r);
            const std::size_t wrong = l.find(", but only the wrong version is present", r);
            if (miss == std::string::npos && wrong == std::string::npos) continue;
            const std::string seg = l.substr(r, (miss != std::string::npos ? miss : wrong) - r);
            const std::string dep = dep_id(seg);
            if (dep.empty()) continue;
            d.modId = id, d.depId = dep;
            if (miss != std::string::npos) {
                d.kind = CrashKind::MissingDep;
            } else {
                const std::size_t c = l.find(": ", wrong);
                d.detail = c == std::string::npos ? "" : l.substr(c + 2);
                if (!d.detail.empty() && d.detail.back() == '!') d.detail.pop_back();
                d.kind = dep == "minecraft" ? CrashKind::WrongMc : CrashKind::WrongDep;
            }
            return true;
        }
        if (const std::size_t r = l.find(" is incompatible with ", mod); r != std::string::npos) {
            const std::string dep = dep_id(l.substr(r, l.find(", but", r) - r));
            if (dep.empty()) continue;
            d.kind = CrashKind::Incompatible, d.modId = id, d.depId = dep;
            return true;
        }
    }
    return false;
}

bool duplicate(const std::string& text, const std::string& low, CrashDiag& d) {
    std::size_t p = low.find("duplicate mod");
    if (p == std::string::npos) p = low.find("present multiple times");
    if (p == std::string::npos) p = low.find("is provided by multiple");
    if (p == std::string::npos) return false;
    d.kind = CrashKind::Duplicate;
    // İlk tırnaklı kimlik: `id`, 'id' ya da "Mod ID id".
    for (std::size_t i = text.rfind('\n', p) == std::string::npos ? 0 : text.rfind('\n', p); i < text.size() && i < p + 400; ++i) {
        const char c = text[i];
        if (c != '`' && c != '\'') continue;
        std::string id;
        std::size_t j = i + 1;
        while (j < text.size() && id_char(text[j])) id += text[j++];
        if (!id.empty() && j < text.size() && text[j] == c) {
            d.modId = id;
            break;
        }
    }
    return true;
}

// "from mod <id>" geçişleri (Mixin hata mesajları ve "Mixins in Stacktrace" bölümü), sıklığa göre.
std::vector<std::string> mixin_mods(const std::string& text) {
    static const std::set<std::string> skip = {"minecraft", "java", "fabricloader", "fabric-loader", "mixinextras",
                                               "quilt_loader"};
    std::map<std::string, int> count;
    std::vector<std::string> order;
    for (std::size_t p = 0; (p = text.find("from mod ", p)) != std::string::npos;) {
        p += 9;
        std::string id;
        while (p < text.size() && id_char(text[p])) id += text[p++];
        while (!id.empty() && id.back() == '.') id.pop_back();
        if (id.empty() || skip.count(id)) continue;
        if (count[id]++ == 0) order.push_back(id);
    }
    std::stable_sort(order.begin(), order.end(), [&](const std::string& a, const std::string& b) { return count[a] > count[b]; });
    return order;
}

std::string after(const std::string& text, const std::string& key, std::size_t n) {
    const std::size_t p = text.find(key);
    if (p == std::string::npos) return "";
    std::string s = text.substr(p + key.size(), n);
    const std::size_t e = s.find_first_of("\r\n");
    return e == std::string::npos ? s : s.substr(0, e);
}

std::string read_tail(const fs::path& p, long long from) {
    std::FILE* f =
#ifdef _WIN32
        _wfopen(p.wstring().c_str(), L"rb");
#else
        std::fopen(p.c_str(), "rb");
#endif
    if (!f) return "";
    std::fseek(f, 0, SEEK_END);
    const long long size = std::ftell(f);
    long long start = std::max(from, size - static_cast<long long>(kTailBytes));
    if (start < 0 || start > size) start = std::max(0LL, size - static_cast<long long>(kTailBytes));
    std::fseek(f, static_cast<long>(start), SEEK_SET);
    std::string out(static_cast<std::size_t>(size - start), '\0');
    const std::size_t got = out.empty() ? 0 : std::fread(&out[0], 1, out.size(), f);
    std::fclose(f);
    out.resize(got);
    return out;
}

long long mtime_unix(const fs::path& p) {
    std::error_code ec;
    const auto ft = fs::last_write_time(p, ec);
    if (ec) return 0;
    // file_clock -> system_clock (C++17: fark şimdiki zaman üzerinden).
    const auto sys = std::chrono::time_point_cast<std::chrono::seconds>(
        ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    return static_cast<long long>(sys.time_since_epoch().count());
}

bool safe_jar_name(const std::string& n) {
    return !n.empty() && n.find_first_of("/\\:") == std::string::npos && n.find("..") == std::string::npos;
}

bool move_file(const fs::path& from, const fs::path& to, std::string& err) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    if (fs::exists(to, ec)) fs::remove(to, ec);
    fs::rename(from, to, ec);
    if (ec) return err = U(from.filename()) + ": " + ec.message(), false;
    return true;
}

} // namespace

CrashDiag crash_analyze_text(const std::string& text) {
    CrashDiag d;
    d.kind = CrashKind::Unknown;
    const std::string low = lower(text);
    const auto lines = split_lines(text);
    if (fabric_resolution(lines, d)) return d;
    if (duplicate(text, low, d)) return d;
    if (low.find("unsupportedclassversionerror") != std::string::npos) {
        d.kind = CrashKind::WrongJava;
        d.detail = after(text, "class file version ", 6);
        return d;
    }
    if (low.find("could not reserve enough space for") != std::string::npos ||
        low.find("invalid maximum heap size") != std::string::npos ||
        low.find("insufficient memory for the java runtime environment") != std::string::npos ||
        low.find("initial heap size set to a larger value than the maximum") != std::string::npos) {
        d.kind = CrashKind::HeapTooBig;
        return d;
    }
    if (low.find("java.lang.outofmemoryerror") != std::string::npos) {
        d.kind = CrashKind::OutOfMemory;
        d.detail = after(text, "java.lang.OutOfMemoryError: ", 60);
        return d;
    }
    d.suspects = mixin_mods(text);
    if (low.find("mixin apply for mod ") != std::string::npos || low.find("mixinapplyerror") != std::string::npos ||
        low.find("invalidinjectionexception") != std::string::npos ||
        low.find("critical injection failure") != std::string::npos ||
        low.find("mixintransformererror") != std::string::npos) {
        d.kind = CrashKind::MixinFail;
        std::string id;
        if (const std::size_t p = low.find("mixin apply for mod "); p != std::string::npos)
            for (std::size_t i = p + 20; i < text.size() && id_char(text[i]); ++i) id += text[i];
        d.modId = !id.empty() ? id : d.suspects.empty() ? "" : d.suspects.front();
        return d;
    }
    static const char* gpu[] = {"atio6axx.dll", "atioglxx.dll", "atig6pxx.dll", "nvoglv64.dll", "nvoglv32.dll",
                                "ig9icd64.dll", "ig8icd64.dll", "ig7icd64.dll", "ig75icd64.dll", "ig4icd64.dll",
                                "igxelpicd64.dll", "libnvidia-glcore.so", "radeonsi_dri.so", "iris_dri.so"};
    if (low.find("exception_access_violation") != std::string::npos || low.find("sigsegv") != std::string::npos) {
        for (const char* g : gpu)
            if (low.find(g) != std::string::npos) {
                d.kind = CrashKind::GpuDriver;
                d.detail = g;
                return d;
            }
    }
    if (low.find("the driver does not appear to support opengl") != std::string::npos ||
        low.find("pixel format not accelerated") != std::string::npos) {
        d.kind = CrashKind::GpuDriver;
        d.detail = "OpenGL";
        return d;
    }
    if (low.find("mixins in stacktrace") != std::string::npos && !d.suspects.empty()) {
        d.kind = CrashKind::ModCrash;
        d.modId = d.suspects.front();
        d.detail = after(text, "Description: ", 120);
        return d;
    }
    return d;
}

std::string crash_latest_report(const fs::path& gameDir, long long startAt) {
    std::error_code ec;
    std::string best;
    long long bestT = 0;
    for (const auto& e : fs::directory_iterator(gameDir / "crash-reports", ec)) {
        const std::string n = U(e.path().filename());
        if (!e.is_regular_file(ec) || n.rfind("crash-", 0) != 0 || e.path().extension() != ".txt") continue;
        const long long t = mtime_unix(e.path());
        if (t + 5 >= startAt && t >= bestT) best = n, bestT = t;
    }
    return best;
}

std::vector<CrashSource> crash_sources(const fs::path& gameDir, long long startAt, const fs::path& outLog,
                                       long long outOffset) {
    std::vector<CrashSource> out;
    if (const std::string rep = crash_latest_report(gameDir, startAt); !rep.empty()) {
        const fs::path p = gameDir / "crash-reports" / P(rep);
        out.push_back({read_tail(p, 0), U(p), rep});
    }
    const fs::path latest = gameDir / "logs" / "latest.log";
    if (mtime_unix(latest) + 5 >= startAt) out.push_back({read_tail(latest, 0), U(latest), ""});
    if (outOffset >= 0) {
        std::string t = read_tail(outLog, outOffset);
        if (!t.empty()) out.push_back({std::move(t), U(outLog), ""});
    }
    out.erase(std::remove_if(out.begin(), out.end(), [](const CrashSource& s) { return s.text.empty(); }), out.end());
    return out;
}

CrashDiag crash_analyze(const std::vector<CrashSource>& sources, int exitCode) {
    CrashDiag first;
    first.kind = CrashKind::Unknown;
    for (const auto& s : sources) {
        CrashDiag d = crash_analyze_text(s.text);
        d.source = s.path;
        d.reportFile = s.reportFile;
        if (first.source.empty()) first.source = s.path, first.reportFile = s.reportFile, first.suspects = d.suspects;
        if (d.kind != CrashKind::Unknown) {
            if (d.reportFile.empty()) d.reportFile = first.reportFile;
            d.exitCode = exitCode;
            d.show = true;
            return d;
        }
    }
    first.exitCode = exitCode;
    first.show = !first.reportFile.empty();  // tanınmadı ama Minecraft çökme raporu yazdı: yine göster
    return first;
}

void crash_resolve_jar(const fs::path& userDir, CrashDiag& d) {
    d.jar.clear(), d.jarModId.clear();
    std::vector<std::string> want;
    if (!d.modId.empty()) want.push_back(d.modId);
    if (d.kind == CrashKind::Incompatible || d.kind == CrashKind::Duplicate) {
        // uyumsuzlukta iki taraf da aday; kullanıcının eklediği taraf devre dışı bırakılabilir
        if (!d.depId.empty()) want.push_back(d.depId);
    }
    if (d.kind == CrashKind::ModCrash || d.kind == CrashKind::MixinFail)
        for (const auto& s : d.suspects) want.push_back(s);
    if (want.empty()) return;
    const std::vector<ModInfo> mods = scan_mods(userDir);
    for (const auto& id : want)
        for (const auto& m : mods)
            if (m.id == id) {
                d.jar = m.file, d.jarModId = id;
                return;
            }
}

fs::path disabled_by_ppl_dir(const fs::path& userDir) { return userDir / ".disabled_by_ppl"; }

bool crash_disable_jar(const fs::path& userDir, const std::string& jar, std::string& err) {
    if (!safe_jar_name(jar)) return err = "geçersiz dosya adı", false;
    return move_file(userDir / P(jar), disabled_by_ppl_dir(userDir) / P(jar), err);
}

bool crash_restore_jar(const fs::path& userDir, const std::string& jar, std::string& err) {
    if (!safe_jar_name(jar)) return err = "geçersiz dosya adı", false;
    return move_file(disabled_by_ppl_dir(userDir) / P(jar), userDir / P(jar), err);
}

std::vector<std::string> crash_disabled_jars(const fs::path& userDir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(disabled_by_ppl_dir(userDir), ec))
        if (e.is_regular_file(ec) && lower(U(e.path().extension())) == ".jar") out.push_back(U(e.path().filename()));
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace hl
