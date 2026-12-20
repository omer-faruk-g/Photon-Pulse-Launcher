// main.cpp — pplg komut satırı. Launcher'ın "Güvenlik (PPLG)" sekmesi çağırır; tarama bitince süreç kapanır.
//   pplg scan [--no-os] <yol>...   satır başına JSON (ev: start, progress, phase, finding, error, done)
//   pplg rules                     gömülü kuralları derler, kural sayısını yazar (derleme sonrası denetim)
//   pplg --version
// Çıkış kodu: 0 temiz, 1 şüpheli, 2 zararlı, 3 hata.
#include <cstdio>
#include <string>
#include <vector>

#include "fsutil.h"
#include "report.h"
#include "scan.h"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

namespace {

constexpr const char* kVersion = "7.8.0";

void out_line(const std::string& s) {
    std::fwrite(s.data(), 1, s.size(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

int run(const std::vector<std::string>& args) {
    using namespace pplg;
    if (args.empty() || args[0] == "--help" || args[0] == "-h") {
        std::puts("PPL Guard (pplg) " "7.8.0" "\nKullanim: pplg scan [--no-os] [--] <yol>... | pplg rules | pplg --version");
        return args.empty() ? kError : kClean;
    }
    if (args[0] == "--version") return std::printf("pplg %s\n", kVersion), kClean;
    YaraEngine y;
    std::string err;
    if (!y.init(err)) {
        out_line(JObj().str("ev", "error").str("msg", "kural derleme: " + err).done());
        return kError;
    }
    if (args[0] == "rules") return std::printf("pplg kurallari: %d\n", y.rule_count()), kClean;
    if (args[0] != "scan") return std::fprintf(stderr, "bilinmeyen komut: %s\n", args[0].c_str()), kError;

    ScanOptions opt;
    std::string targets = "[";
    bool onlyPaths = false;  // v6.4: "--" sonrası her şey yoldur ("-" ile başlayan klasör adı bayrak sanılmaz)
    for (std::size_t i = 1; i < args.size(); ++i) {
        if (!onlyPaths && args[i] == "--") {
            onlyPaths = true;
            continue;
        }
        if (!onlyPaths && args[i] == "--no-os") {
            opt.osEngine = false;
            continue;
        }
        std::error_code ec;
        const fs::path p = fs::absolute(from_utf8(args[i]), ec);
        opt.targets.push_back(ec ? from_utf8(args[i]) : p);
        targets += (targets.size() > 1 ? "," : "") + json_str(to_utf8(opt.targets.back()));
    }
    if (opt.targets.empty()) return std::fprintf(stderr, "tarama hedefi yok\n"), kError;
    lower_priority();
    out_line(JObj().str("ev", "start").str("version", kVersion).integer("rules", y.rule_count()).raw("targets", targets + "]").done());
    return run_scan(opt, y, out_line, nullptr);
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_BINARY);
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) args.push_back(pplg::to_utf8(std::filesystem::path(argv[i])));
    return run(args);
}
#else
int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    return run(args);
}
#endif
