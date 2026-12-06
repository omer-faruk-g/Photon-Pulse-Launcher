// glibc_compat.h — yalnızca Linux x86-64, ImGui hedefine -include ile verilir.
// Derleyen dağıtım yeni glibc'ye sahipse (WSL Ubuntu: 2.43) atan2f/acosf/sqrtf/fmodf en yeni sürüm etiketine
// (GLIBC_2.43 / 2.38) bağlanır ve launcher eski dağıtımlarda açılmaz. Bu dört sembol glibc'de 2.2.5'ten beri
// uyumluluk sürümüyle durur; ImGui yalnızca float doğruluk ister (davranış farkı yok).
#pragma once
#if defined(__linux__) && defined(__x86_64__)
__asm__(".symver atan2f,atan2f@GLIBC_2.2.5");
__asm__(".symver acosf,acosf@GLIBC_2.2.5");
__asm__(".symver sqrtf,sqrtf@GLIBC_2.2.5");
__asm__(".symver fmodf,fmodf@GLIBC_2.2.5");
#endif
