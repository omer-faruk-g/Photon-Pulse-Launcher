#!/usr/bin/env bash
# Android ARM64 (arm64-v8a) motoru: build/native-android/libengine.so. Gradle (mod/build.gradle) bu dosyayı
# evrensel HybridEngine jar'ının natives/android-arm64/ klasörüne gömer; Zalith/PojavLauncher'da NativeBridge
# Android'i algılayıp onu yükler. Ayrı APK yok: kategori launcher'dan ".mrpack Dışa Aktar" ile telefona taşınır.
# Gerekenler: Android NDK r26+ (ANDROID_NDK_HOME ya da ANDROID_NDK_ROOT), cmake, make, gcc (LuaJIT araçları için).
# GitHub Actions: .github/workflows/android.yml aynı betiği çalıştırır (çıktı yüklenmez, yalnızca doğrulanır).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="${HYBRID_WORK:-$HOME/hybrid-android}"
OUT="$ROOT/build/native-android"
API="${ANDROID_API:-26}"  # Android 8.0+: Zalith ve PojavLauncher'ın en düşük sürümü

NDK="${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-}}"
[[ -d "$NDK" ]] || { echo "Android NDK bulunamadi: ANDROID_NDK_HOME=<ndk klasoru> ver"; exit 1; }
for t in cmake make gcc; do
  command -v "$t" >/dev/null || { echo "eksik arac: $t"; exit 1; }
done
case "$(uname -s)" in
  Linux) HOSTTAG=linux-x86_64 ;;
  Darwin) HOSTTAG=darwin-x86_64 ;;
  *) echo "Bu betik Linux/macOS (ya da WSL) icindir"; exit 1 ;;
esac
BIN="$NDK/toolchains/llvm/prebuilt/$HOSTTAG/bin"
CC="$BIN/aarch64-linux-android$API-clang"
[[ -x "$CC" ]] || { echo "NDK derleyicisi yok: $CC"; exit 1; }

mkdir -p "$WORK" "$OUT"
LJ="$WORK/LuaJIT"
if [[ ! -f "$LJ/src/libluajit.a" ]]; then
  rm -rf "$LJ"
  cp -r "$ROOT/third_party/LuaJIT" "$LJ"
  make -C "$LJ" clean >/dev/null
  # LuaJIT belgesindeki NDK tarifi: araçlar ana makinede (HOST_CC, 64 bit), hedef kod NDK clang ile.
  make -C "$LJ" -j"$(nproc 2>/dev/null || echo 4)" HOST_CC=gcc CROSS="$BIN/aarch64-linux-android-" STATIC_CC="$CC" DYNAMIC_CC="$CC -fPIC" \
    TARGET_LD="$CC" TARGET_AR="$BIN/llvm-ar rcus" TARGET_STRIP="$BIN/llvm-strip" TARGET_SYS=Linux \
    BUILDMODE=static CFLAGS=-fPIC >/dev/null
fi

cmake -S "$ROOT/native" -B "$WORK/build" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM="android-$API" -DLUAJIT_LIB="$LJ/src/libluajit.a" >/dev/null
cmake --build "$WORK/build" -j"$(nproc 2>/dev/null || echo 4)" --target engine

SO="$WORK/build/libengine.so"
echo "--- dogrulama ---"
HDR="$("$BIN/llvm-readelf" -h "$SO")"  # grep -q + pipefail: readelf SIGPIPE ile 141 donup isi kirmizi yapiyordu
[[ "$HDR" == *AArch64* ]] || { echo "libengine.so AArch64 degil"; exit 1; }
NEEDED="$("$BIN/llvm-readelf" -d "$SO" | grep NEEDED | grep -o '\[.*\]' | tr -d '[]' | sort | tr '\n' ' ')"
echo "bagimliliklar: $NEEDED"
for n in $NEEDED; do
  case "$n" in libc.so|libm.so|libdl.so|liblog.so) ;; *) echo "beklenmeyen bagimlilik: $n (libc++_shared olmamali)"; exit 1 ;; esac
done
JNI="$("$BIN/llvm-nm" -D --defined-only "$SO" | grep -c ' T Java_com_hybridengine_' || true)"
[[ "$JNI" -ge 10 ]] || { echo "JNI sembolleri eksik: $JNI"; exit 1; }
cp "$SO" "$OUT/libengine.so"
echo "libengine.so (android-arm64) hazir: $OUT/libengine.so, $JNI JNI sembolu, $(( $(stat -c %s "$OUT/libengine.so" 2>/dev/null || stat -f %z "$OUT/libengine.so") / 1024 )) KB"
