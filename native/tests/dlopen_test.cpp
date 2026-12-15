// dlopen_test.cpp — libengine.so'nun JVM'siz yüklenebildiğini (çözülmemiş sembol yok) ve JNI giriş noktalarının
// dışa açık olduğunu doğrular. cpuPath JNIEnv kullanmaz: doğrudan çağrılabilir.
#include <dlfcn.h>

#include <cstdio>

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "./libengine.so";
    void* h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        std::printf("[HATA] dlopen: %s\n", dlerror());
        return 1;
    }
    static const char* const kSyms[] = {
        "Java_com_hybridengine_NativeBridge_init",         "Java_com_hybridengine_NativeBridge_cpuPath",
        "Java_com_hybridengine_NativeBridge_cull",         "Java_com_hybridengine_NativeBridge_ringDrain",
        "Java_com_hybridengine_NativeBridge_ringLast",     "Java_com_hybridengine_NativeBridge_controllerStart",
        "Java_com_hybridengine_NativeBridge_controllerStop", "Java_com_hybridengine_NativeBridge_hwBoost",
        "Java_com_hybridengine_NativeBridge_renderProbe",  "Java_com_hybridengine_NativeBridge_bgStart",
        "Java_com_hybridengine_NativeBridge_bgStop",       "Java_com_hybridengine_NativeBridge_shutdown",
        "Java_com_hybridengine_NativeBridge_createShortcut", "Java_com_hybridengine_NativeBridge_gfxSelect",
        // v7.1 hibrit Vulkan (desteksiz platformda saplama) + pil
        "Java_com_hybridengine_NativeBridge_vktInit",      "Java_com_hybridengine_NativeBridge_vktFrame",
        "Java_com_hybridengine_NativeBridge_vktUpload",    "Java_com_hybridengine_NativeBridge_vktStats",
        "Java_com_hybridengine_NativeBridge_powerStatus"};
    int fail = 0;
    for (const char* s : kSyms)
        if (!dlsym(h, s)) {
            std::printf("[HATA] sembol yok: %s\n", s);
            ++fail;
        }
    if (dlsym(h, "luaL_newstate")) {
        std::printf("[HATA] LuaJIT sembolleri disa acik (cakisma riski)\n");
        ++fail;
    }
    using CpuFn = int (*)(void*, void*);
    auto cpu = reinterpret_cast<CpuFn>(dlsym(h, "Java_com_hybridengine_NativeBridge_cpuPath"));
    if (cpu) std::printf("cpuPath = %d (%s)\n", cpu(nullptr, nullptr), cpu(nullptr, nullptr) == 1 ? "AVX2" : cpu(nullptr, nullptr) == 2 ? "NEON" : "skaler");
    dlclose(h);
    std::printf("%s: %d sembol, %d hata\n", path, static_cast<int>(sizeof(kSyms) / sizeof(kSyms[0])), fail);
    return fail ? 1 : 0;
}
