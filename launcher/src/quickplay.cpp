// quickplay.cpp — bkz. quickplay.h
#include "quickplay.h"

#include <cctype>

#include "launch.h"

namespace hl {

std::string normalize_server_addr(const std::string& in) {
    std::size_t b = 0, e = in.size();
    while (b < e && std::isspace(static_cast<unsigned char>(in[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(in[e - 1]))) --e;
    std::string s = in.substr(b, e - b);
    for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return valid_server_addr(s) ? s : "";
}

std::vector<std::pair<std::string, std::string>> quick_props(const std::vector<QuickCmd>& cmds, bool analysis) {
    std::vector<std::pair<std::string, std::string>> out;
    int n = 0;
    for (const auto& q : cmds) {
        if (n >= kMaxQuick || q.key.empty() || !valid_zoom_key(q.key) || !valid_quick_cmd(q.cmd)) continue;
        ++n;
        out.push_back({"quick." + std::to_string(n) + ".key", q.key});
        out.push_back({"quick." + std::to_string(n) + ".cmd", q.cmd});
    }
    out.insert(out.begin(), {"quick.count", std::to_string(n)});
    out.push_back({"analysis.enabled", analysis ? "true" : "false"});
    return out;
}

std::vector<QuickCmd> quick_defaults() { return {{"", "/hub"}, {"", "/spawn"}, {"", "/lobby"}}; }

} // namespace hl
