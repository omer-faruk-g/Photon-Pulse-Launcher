// modscan_test.cpp — Fabric sürüm koşulları (version_matches) ve bağımlılık değerlendirmesi.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <cstdio>

#include "modscan.h"

using namespace hl;

static int fails = 0;
static void check(bool ok, const char* what) {
    if (!ok) ++fails, std::printf("FAIL: %s\n", what);
}

int main() {
    struct { const char* range; const char* v; bool want; } cases[] = {
        {"*", "26.4", true},
        {"1.21.7", "1.21.7", true},
        {"1.21.7", "1.21.8", false},
        {">=1.21 <1.22", "1.21.10", true},
        {">=1.21 <1.22", "1.22", false},
        {">= 1.21.5", "1.21.7", true},
        {"~1.21.3", "1.21.9", true},
        {"~1.21.3", "1.21.2", false},
        {"~1.21.3", "1.22", false},
        {"^1.21", "1.99", true},
        {"^1.21", "26.4", false},
        {"1.21.x", "1.21.11", true},
        {"1.21.x", "1.22.1", false},
        {">=1.21.5-beta.1", "1.21.5", true},
        {"<1.21.6-", "1.21.5", true},
        {"<1.21.6-", "1.21.6", false},
        {"1.21.7 || 26.4", "26.4", true},
        {">26.1", "26.4", true},
        {"=1.21.10", "1.21.10", true},
    };
    for (const auto& c : cases) {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "'%s' ~ %s -> %d", c.range, c.v, c.want);
        check(version_matches(c.range, c.v) == c.want, buf);
    }

    auto mod = [](const char* id, const char* mc, std::vector<std::string> deps, std::vector<std::string> prov = {}) {
        ModInfo m;
        m.file = std::string(id) + ".jar", m.id = id, m.name = id, m.version = "1.0", m.loader = "fabric";
        if (mc) m.deps.push_back({"minecraft", {mc}});
        for (auto& d : deps) m.deps.push_back({d, {}});
        m.provides = prov;
        m.provides.insert(m.provides.begin(), id);
        return m;
    };
    std::vector<ModInfo> mods = {mod("a", ">=1.21.9", {"fabric-api"}), mod("b", "~1.21.10", {"c"}),
                                 mod("c", "*", {"missing-lib"}), mod("old", "1.21.7", {})};
    ModPlan p = plan_mods(mods, {"26.4", "1.21.11", "1.21.10", "1.21.7"}, "", "fabric", true);
    check(p.mc == "1.21.11", "en çok moda uyan en yeni sürüm (26.4: 2/4, 1.21.11: 3/4)");
    std::vector<std::string> miss = evaluate_mods(p);
    check(miss.size() == 2, "eksik: fabric-api ve missing-lib");
    check(!p.mods[1].problem.empty(), "b, c'nin eksik bağımlılığı yüzünden devre dışı");
    check(!p.mods[3].problem.empty(), "old 1.21.11'e uymaz");
    p.profileIds = {"fabric-api", "missing-lib"};
    miss = evaluate_mods(p);
    check(miss.empty() && p.mods[0].problem.empty() && p.mods[1].problem.empty(), "profil bağımlılıkları sağlar");

    // v7.2: HybridEngine ("minecraft": "*") her sürüme uyar; olay API'si önerilir ama yoksa HybridEngine kapanmaz.
    ModPlan he = plan_mods({mod("hybridengine", "*", {})}, {"1.16.5"}, "1.16.5", "fabric", false);
    std::vector<std::string> heMiss = evaluate_mods(he);
    check(he.mods[0].problem.empty() && heMiss.size() == 1 && heMiss[0] == "fabric-api", "HybridEngine 1.16.5: fabric-api istenir, mod acik");
    ModPlan he189 = plan_mods({mod("hybridengine", "*", {})}, {"1.8.9"}, "1.8.9", "fabric", false);
    heMiss = evaluate_mods(he189);
    check(he189.mods[0].problem.empty() && heMiss.size() == 1 && heMiss[0] == "legacy-fabric-api", "HybridEngine 1.8.9: legacy-fabric-api");
    he189.profileIds = {"legacy-fabric-api"};
    check(evaluate_mods(he189).empty(), "API profilde varsa indirilmez");
    check(engine_event_api("fabric", "1.13.2").empty() && engine_event_api("vanilla", "1.20.1").empty() &&
              engine_event_api("quilt", "1.20.1") == "fabric-api",
          "olay API'si: 1.13.2 Legacy yok, saf yok, Quilt fabric-api");

    ModPlan keep = plan_mods({mod("x", ">=1.21", {})}, {"26.4", "1.21.7"}, "", "fabric", true);
    check(keep.mc == "1.21.7", "seçili sürüm hepsine uyuyorsa korunur");
    ModPlan up = plan_mods({mod("y", ">=26.1", {})}, {"26.4", "26.1", "1.21.7"}, "", "fabric", true);
    check(up.mc == "26.4", "uymuyorsa hepsine uyan en yeni");
    ModPlan none = plan_mods({}, {"26.4"}, "", "fabric", true);
    check(none.mc == "1.21.7" && none.loader == "fabric", "mod yoksa kurulum profili");

    std::printf(fails ? "%d FAIL\n" : "modscan_test: OK\n", fails);
    return fails ? 1 : 0;
}
