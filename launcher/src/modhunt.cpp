// modhunt.cpp — v7.7 Mod Avcısı (bkz. modhunt.h).
#include "modhunt.h"

#include <algorithm>
#include <set>

#include "json.h"

namespace hl {
namespace {

bool has(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }

bool safe_name(const std::string& n) {
    return !n.empty() && n.find_first_of("/\\:") == std::string::npos && n.find("..") == std::string::npos;
}

const HuntMod* find(const ModHunt& h, const std::string& jar) {
    for (const HuntMod& m : h.mods)
        if (m.jar == jar) return &m;
    return nullptr;
}

// Kaç modun bu jar'a muhtaç olduğu (kütüphaneler önce açık tarafa).
int dependents(const ModHunt& h, const HuntMod& lib) {
    int n = 0;
    for (const HuntMod& m : h.mods)
        for (const std::string& need : m.needs)
            if (has(lib.provides, need) && m.jar != lib.jar) {
                ++n;
                break;
            }
    return n;
}

// keep (şüphelilerden açık kalacaklar) + temize çıkmışlar açık; ardından bağımlılığı kapalı tarafta kalan her mod da
// kapatılır (zincirleme). Sonuç: bu turda açık olan jar'lar.
std::vector<std::string> closure(const ModHunt& h, const std::vector<std::string>& keep) {
    std::vector<std::string> on;
    for (const HuntMod& m : h.mods)
        if (!has(h.suspects, m.jar) || has(keep, m.jar)) on.push_back(m.jar);
    for (bool changed = true; changed;) {
        changed = false;
        std::set<std::string> provided;  // açık jar'ların sağladığı kimlikler
        for (const std::string& j : on)
            if (const HuntMod* m = find(h, j))
                for (const std::string& p : m->provides) provided.insert(p);
        std::set<std::string> anyProvider;  // avdaki herhangi bir jar'ın sağladığı kimlikler (dışarıdakiler sayılmaz)
        for (const HuntMod& m : h.mods)
            for (const std::string& p : m.provides) anyProvider.insert(p);
        for (auto it = on.begin(); it != on.end();) {
            const HuntMod* m = find(h, *it);
            bool broken = false;
            if (m)
                for (const std::string& need : m->needs)
                    if (anyProvider.count(need) && !provided.count(need)) broken = true;
            if (broken) {
                it = on.erase(it);
                changed = true;
            } else {
                ++it;
            }
        }
    }
    return on;
}

void finish(ModHunt& h, const std::string& outcome, const std::string& culprit = "") {
    h.done = true;
    h.outcome = outcome;
    h.culprit = culprit;
    h.testing.clear();
    h.enabled.clear();  // av bitti: hunt_apply her şeyi açar (geri koyma)
    for (const HuntMod& m : h.mods) h.enabled.push_back(m.jar);
}

// Şüphelileri ikiye bölen bir tur planlar. Bölünemezse (hepsi birbirine bağlı) av "tangled" ile biter.
void plan(ModHunt& h) {
    if (h.suspects.size() == 1) return finish(h, "found", h.suspects[0]);
    if (h.suspects.empty()) return finish(h, "flaky");
    std::vector<std::string> order = h.suspects;
    std::stable_sort(order.begin(), order.end(), [&](const std::string& a, const std::string& b) {
        const HuntMod *ma = find(h, a), *mb = find(h, b);
        return (ma ? dependents(h, *ma) : 0) > (mb ? dependents(h, *mb) : 0);
    });
    const std::size_t half = (order.size() + 1) / 2;
    for (int attempt = 0; attempt < 2; ++attempt) {
        std::vector<std::string> keep;
        for (std::size_t i = 0; i < order.size(); ++i)
            if ((i < half) == (attempt == 0)) keep.push_back(order[i]);
        std::vector<std::string> on = closure(h, keep), testing;
        for (const std::string& s : h.suspects)
            if (has(on, s)) testing.push_back(s);
        if (!testing.empty() && testing.size() < h.suspects.size()) {
            h.enabled = on;
            h.testing = testing;
            return;
        }
    }
    finish(h, "tangled");
}

} // namespace

int hunt_max_rounds(std::size_t jars) {
    int r = 1;  // tur 0
    for (std::size_t n = jars; n > 1; n = (n + 1) / 2) ++r;
    return r;
}

ModHunt hunt_begin(const std::string& userDir, std::vector<HuntMod> mods) {
    ModHunt h;
    h.userDir = userDir;
    std::sort(mods.begin(), mods.end(), [](const HuntMod& a, const HuntMod& b) { return a.jar < b.jar; });
    for (HuntMod& m : mods)
        if (safe_name(m.jar)) h.mods.push_back(std::move(m));
    if (h.mods.empty()) return h;
    h.active = true;
    for (const HuntMod& m : h.mods) h.suspects.push_back(m.jar);
    h.round = 0;
    h.enabled = closure(h, {});  // tur 0: hiçbir şüpheli açık değil
    h.testing.clear();
    return h;
}

void hunt_result(ModHunt& h, bool crashed) {
    if (!h.active || h.done) return;
    if (h.round == 0) {
        if (crashed) return finish(h, "not_mods");  // hiç mod yokken de sorun var: suçlu kullanıcı modları değil
    } else {
        std::vector<std::string> next;
        for (const std::string& s : h.suspects)
            if (has(h.testing, s) == crashed) next.push_back(s);
        h.suspects = next;
    }
    ++h.round;
    plan(h);
}

bool hunt_enabled(const ModHunt& h, const std::string& jar) { return has(h.enabled, jar); }

fs::path hunt_dir(const fs::path& userDir) { return userDir / ".ppl_mod_hunt"; }

bool hunt_apply(const ModHunt& h, std::string& err) {
    const fs::path dir = P(h.userDir), off = hunt_dir(dir);
    std::error_code ec;
    fs::create_directories(off, ec);
    bool ok = true;
    for (const HuntMod& m : h.mods) {
        const bool on = hunt_enabled(h, m.jar);
        const fs::path from = on ? off / P(m.jar) : dir / P(m.jar), to = on ? dir / P(m.jar) : off / P(m.jar);
        if (!fs::exists(from, ec)) continue;  // zaten yerinde (ya da kullanıcı silmiş)
        if (fs::exists(to, ec)) fs::remove(to, ec);
        fs::rename(from, to, ec);
        if (ec) ok = false, err = m.jar + ": " + ec.message();
    }
    return ok;
}

bool hunt_restore_all(const fs::path& userDir, std::string& err) {
    const fs::path off = hunt_dir(userDir);
    std::error_code ec;
    if (!fs::is_directory(off, ec)) return true;
    bool ok = true;
    for (const auto& e : fs::directory_iterator(off, ec)) {
        if (!e.is_regular_file(ec)) continue;
        const fs::path to = userDir / e.path().filename();
        std::error_code mec;
        if (fs::exists(to, mec)) {
            fs::remove(e.path(), mec);  // aynı adlı jar zaten geri konmuş: av kopyası fazlalık
            continue;
        }
        fs::rename(e.path(), to, mec);
        if (mec) ok = false, err = U(e.path().filename()) + ": " + mec.message();
    }
    if (ok) fs::remove(off, ec);  // boşsa silinir
    return ok;
}

namespace {
std::string arr(const std::vector<std::string>& v) {
    std::string s = "[";
    for (std::size_t i = 0; i < v.size(); ++i) s += (i ? ", \"" : "\"") + json_escape(v[i]) + "\"";
    return s + "]";
}
std::vector<std::string> strs(const Json& j) {
    std::vector<std::string> v;
    for (const Json& x : j.a)
        if (x.type == Json::Str) v.push_back(x.s);
    return v;
}
} // namespace

std::string hunt_to_json(const ModHunt& h) {
    std::string s = "{\n";
    s += "  \"active\": " + std::string(h.active ? "true" : "false") + ",\n";
    s += "  \"done\": " + std::string(h.done ? "true" : "false") + ",\n";
    s += "  \"userDir\": \"" + json_escape(h.userDir) + "\",\n";
    s += "  \"round\": " + std::to_string(h.round) + ",\n";
    s += "  \"culprit\": \"" + json_escape(h.culprit) + "\",\n";
    s += "  \"outcome\": \"" + json_escape(h.outcome) + "\",\n";
    s += "  \"suspects\": " + arr(h.suspects) + ",\n";
    s += "  \"testing\": " + arr(h.testing) + ",\n";
    s += "  \"enabled\": " + arr(h.enabled) + ",\n";
    s += "  \"mods\": [";
    for (std::size_t i = 0; i < h.mods.size(); ++i)
        s += std::string(i ? ",\n    " : "\n    ") + "{\"jar\": \"" + json_escape(h.mods[i].jar) + "\", \"provides\": " +
             arr(h.mods[i].provides) + ", \"needs\": " + arr(h.mods[i].needs) + "}";
    return s + "\n  ]\n}\n";
}

bool hunt_from_json(const std::string& text, ModHunt& h) {
    Json j;
    if (!json_parse(text, j) || j.type != Json::Obj) return false;
    ModHunt n;
    n.active = j["active"].type == Json::Bool && j["active"].b;
    n.done = j["done"].type == Json::Bool && j["done"].b;
    n.userDir = j["userDir"].str();
    n.round = static_cast<int>(j["round"].num());
    n.culprit = j["culprit"].str();
    n.outcome = j["outcome"].str();
    n.suspects = strs(j["suspects"]);
    n.testing = strs(j["testing"]);
    n.enabled = strs(j["enabled"]);
    for (const Json& m : j["mods"].a) {
        HuntMod hm{m["jar"].str(), strs(m["provides"]), strs(m["needs"])};
        if (!safe_name(hm.jar)) return false;  // elle bozulmuş dosya yol dışına taşıma yaptıramaz
        n.mods.push_back(std::move(hm));
    }
    if (n.active && n.userDir.empty()) return false;
    h = std::move(n);
    return true;
}

} // namespace hl
