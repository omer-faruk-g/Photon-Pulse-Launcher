// gfx_probe.cpp — bkz. gfx_probe.h. Yoklama kodu native motorla ortaktır (native/src/gfx).
#include "gfx_probe.h"

#include <thread>

#include "../../native/src/gfx/backend_impl.h"

namespace hl {

int gfx_probe_child(const fs::path& out) {
    const hybrid::gfx::ProbeResult r = hybrid::gfx::vk_probe(nullptr);
    char buf[4096];
    if (hybrid::gfx::probe_json(r, buf, sizeof(buf)) < 0) return 2;
    return write_text(out, std::string(buf) + "\n") ? 0 : 3;
}

GfxProbe gfx_probe_run(int timeoutMs) {
    GfxProbe p;
    p.status = 100;
    const fs::path out = exe_dir() / "gfx-probe.json";
    const fs::path tmp = exe_dir() / "gfx-probe.json.tmp";
    std::error_code ec;
    fs::remove(tmp, ec);
    std::string err;
    ProcHandle h = 0;
    const long pid = spawn_detached({U(exe_path()), "--gfx-probe", U(tmp)}, exe_dir(), exe_dir() / "gfx-probe.log", err,
                                    false, &h);
    if (!pid) return p;
    int code = -1;
    const bool exited = wait_process_for(h, timeoutMs, code);
    std::string text;
    if (exited && code == 0 && read_text(tmp, text) && gfx_probe_parse(text, p)) {
        fs::rename(tmp, out, ec);
        return p;
    }
    fs::remove(tmp, ec);
    p = GfxProbe{};
    p.status = 100;
    write_text(out, "{\"status\":100,\"statusText\":\"alt surec coktu ya da zaman asimi\"}\n");
    return p;
}

void GfxProbeTask::start(std::function<void()> wake) {
    if (st_->started.exchange(true)) return;
    auto st = st_;
    std::thread([st, wake]() {
        GfxProbe p = gfx_probe_run();
        {
            std::lock_guard<std::mutex> l(st->m);
            st->probe = p;
        }
        st->done = true;
        if (wake) wake();
    }).detach();
}

} // namespace hl
