#!/usr/bin/env bash
# libengine.so + Linux testlerini WSL'de (ya da Linux'ta) derler ve çalıştırır.
# Windows'tan: wsl -e bash tools/build_native_linux.sh
# Çıktı: build/native-linux/libengine.so. Derleme WSL ext4 dosya sisteminde yapılır (/mnt/c yavaş);
# LuaJIT kopyası -fPIC ile ayrıca derlenir (Windows libluajit.a'ya dokunulmaz).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="${HYBRID_WORK:-$HOME/hybrid-native}"
OUT="$ROOT/build/native-linux"

for t in g++ cmake make; do
  command -v "$t" >/dev/null || { echo "eksik arac: $t (sudo apt-get install -y g++ cmake make)"; exit 1; }
done

# JNI başlığı: Linux JDK varsa onun, yoksa Windows JDK'nın include klasörü (jni_md.h bizden: native/jni_linux).
if [[ -z "${JNI_INCLUDE:-}" ]]; then
  for c in "${JAVA_HOME:-/nonexistent}/include" /usr/lib/jvm/*/include "/mnt/c/Program Files/Amazon Corretto"/*/include \
           "/mnt/c/Program Files/Java"/*/include "/mnt/c/Program Files/Eclipse Adoptium"/*/include; do
    if [[ -f "$c/jni.h" ]]; then JNI_INCLUDE="$c"; break; fi
  done
fi
[[ -f "${JNI_INCLUDE:-}/jni.h" ]] || { echo "jni.h bulunamadi: JNI_INCLUDE=<jdk>/include ver"; exit 1; }

mkdir -p "$WORK" "$OUT"
LJ="$WORK/LuaJIT"
if [[ ! -f "$LJ/src/libluajit.a" ]]; then
  rm -rf "$LJ"
  cp -r "$ROOT/third_party/LuaJIT" "$LJ"
  make -C "$LJ" clean >/dev/null  # Windows nesne dosyaları kopyayla geldi
  make -C "$LJ" -j"$(nproc)" BUILDMODE=static CFLAGS=-fPIC >/dev/null
fi

# v7.1: shader'lar SPIR-V'ye derlemede çevrilir; sistemde glslangValidator yoksa kaynaktan derlenir.
command -v glslangValidator >/dev/null || bash "$ROOT/tools/build_glslang.sh"
cmake -S "$ROOT/native" -B "$WORK/build" -DCMAKE_BUILD_TYPE=Release \
  -DJNI_INCLUDE="$JNI_INCLUDE" -DLUAJIT_LIB="$LJ/src/libluajit.a" >/dev/null
grep -q '^HYBRID_VKT:BOOL=ON' "$WORK/build/CMakeCache.txt" || { echo "hibrit Vulkan hatti kapali kaldi (glslang/Vulkan-Headers)"; exit 1; }
cmake --build "$WORK/build" -j"$(nproc)"

B="$WORK/build"
cp "$B/libengine.so" "$OUT/"
echo "--- testler ---"
"$B/cull_test" | tail -n 3
"$B/ring_test" | tail -n 2
"$B/controller_test" | tail -n 2
"$B/gfx_test" | tail -n 2
"$B/bgthrottle_test"
"$B/dlopen_test" "$OUT/libengine.so"
"$B/pack_test" | tail -n 1
[[ -x "$B/arena_test" ]] && "$B/arena_test" | tail -n 1
[[ -x "$B/vkcache_test" ]] && "$B/vkcache_test" | tail -n 1
[[ -x "$B/vk_terrain_test" ]] && "$B/vk_terrain_test" | tail -n 1  # Vulkan 1.2 yoksa ATLANDI

echo "--- bagimliliklar ---"
objdump -p "$OUT/libengine.so" | grep NEEDED
echo "en yeni glibc surumu: $(objdump -T "$OUT/libengine.so" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -n 1)"
echo "libengine.so hazir: $OUT/libengine.so ($(( $(stat -c %s "$OUT/libengine.so") / 1024 )) KB)"
