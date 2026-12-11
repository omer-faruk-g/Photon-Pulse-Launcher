// vault_jni.cpp — oyun içi hesap ekranı için accounts.bin şifre çözümü (launcher/src/vault.cpp ile aynı kod).
// Yalnızca ana menüdeki hesap ekranı açılırken Java'dan çağrılır; render döngüsüne ve iş parçacıklarına dokunmaz.
#include <jni.h>

#include <string>

#include "../../launcher/src/vault.h"

extern "C" {

// blob: accounts.bin içeriği. Dönüş: düz metin (UTF-8 JSON) ya da çözülemezse null.
JNIEXPORT jbyteArray JNICALL Java_com_hybridengine_NativeBridge_vaultOpen(JNIEnv* env, jclass, jbyteArray blob) {
    if (!blob) return nullptr;
    const jsize n = env->GetArrayLength(blob);
    if (n <= 0 || n > (16 << 20)) return nullptr;
    std::string in(static_cast<std::size_t>(n), '\0');
    env->GetByteArrayRegion(blob, 0, n, reinterpret_cast<jbyte*>(&in[0]));
    std::string plain, err;
    if (!hl::vault_open(in, plain, err)) return nullptr;
    jbyteArray out = env->NewByteArray(static_cast<jsize>(plain.size()));
    if (out) env->SetByteArrayRegion(out, 0, static_cast<jsize>(plain.size()), reinterpret_cast<const jbyte*>(plain.data()));
    volatile char* p = &plain[0];  // düz metni bellekte bırakma
    for (std::size_t i = 0; i < plain.size(); ++i) p[i] = 0;
    return out;
}

} // extern "C"
