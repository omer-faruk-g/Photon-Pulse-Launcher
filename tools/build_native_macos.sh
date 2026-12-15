#!/usr/bin/env bash
# v7.0 HybridEngine motoru: macOS Universal libhybridengine.dylib (arm64 NEON + x86_64 AVX2/skaler dilimleri).
# LuaJIT tek derlemede iki mimariyi desteklemediği için her dilim ayrı derlenir ve lipo ile birleşir.
# Gerekenler: Xcode Command Line Tools (clang, lipo, codesign), cmake, JDK 21 (JAVA_HOME, yalnızca jni.h).
# Çıktı: build/native-macos/libhybridengine.dylib (mod jar'ına natives/macos/ olarak girer).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="${HYBRID_WORK:-$HOME/hybrid-native}/native-macos"
OUT="$ROOT/build/native-macos"
export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-11.0}"
[[ "$(uname -s)" == Darwin ]] || { echo "Bu betik macOS'ta calisir"; exit 1; }
[[ -d "$ROOT/third_party/LuaJIT/src" ]] || { echo "third_party yok: once tools/fetch_third_party.sh"; exit 1; }
: "${JAVA_HOME:?JAVA_HOME tanimli degil (JDK 21)}"
HOST="$(uname -m)"  # arm64 (Apple Silicon) | x86_64 (Intel)
mkdir -p "$WORK" "$OUT"
slices=()
for ARCH in arm64 x86_64; do
  LJ="$WORK/luajit-$ARCH"
  rm -rf "$LJ" && cp -R "$ROOT/third_party/LuaJIT" "$LJ"
  # HOST_CC hedef mimariyle aynı bit genişliğinde olmalı (64 bit); buildvm ana makinede çalışır.
  make -C "$LJ/src" -j"$(sysctl -n hw.ncpu)" HOST_CC="clang" CC="clang" TARGET_FLAGS="-arch $ARCH" \
    BUILDMODE=static XCFLAGS="-fPIC" libluajit.a >"$WORK/luajit-$ARCH.log" 2>&1 \
    || { tail -n 30 "$WORK/luajit-$ARCH.log"; exit 1; }
  B="$WORK/build-$ARCH"
  cmake -S "$ROOT/native" -B "$B" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="$ARCH" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOSX_DEPLOYMENT_TARGET" -DLUAJIT_LIB="$LJ/src/libluajit.a" >/dev/null
  cmake --build "$B" -j"$(sysctl -n hw.ncpu)" 2>&1 | grep -vE '^\[ *[0-9]+%\] (Building|Linking|Built)' || true
  [[ -f "$B/libhybridengine.dylib" ]] || { echo "$ARCH: libhybridengine.dylib uretilemedi"; exit 1; }
  # Testler: ana mimaride doğrudan, öteki dilim Apple Silicon'da Rosetta 2 varsa (arch -x86_64) çalışır.
  RUN=()
  if [[ "$ARCH" != "$HOST" ]]; then
    if [[ "$ARCH" == x86_64 ]] && arch -x86_64 /usr/bin/true 2>/dev/null; then RUN=(arch -x86_64); else
      echo "$ARCH testleri atlandi (bu makinede calistirilamaz)"; slices+=("$B/libhybridengine.dylib"); continue; fi
  fi
  ${RUN[@]+"${RUN[@]}"} "$B/cull_test" | tail -n 2
  ${RUN[@]+"${RUN[@]}"} "$B/ring_test" | tail -n 1
  ${RUN[@]+"${RUN[@]}"} "$B/controller_test" | tail -n 1
  ${RUN[@]+"${RUN[@]}"} "$B/gfx_test" | grep -E "^FAIL|^gercek|^gfx_test:"
  ${RUN[@]+"${RUN[@]}"} "$B/dlopen_test" "$B/libhybridengine.dylib" | tail -n 1
  slices+=("$B/libhybridengine.dylib")
done
lipo -create "${slices[@]}" -output "$OUT/libhybridengine.dylib"
lipo -info "$OUT/libhybridengine.dylib"
for a in arm64 x86_64; do lipo "$OUT/libhybridengine.dylib" -verify_arch "$a" || { echo "$a dilimi eksik"; exit 1; }; done
codesign --force --sign - "$OUT/libhybridengine.dylib"  # ad-hoc imza (Apple Silicon imzasız kod çalıştırmaz)
echo "libhybridengine.dylib (Universal) hazir: $OUT/libhybridengine.dylib ($(( $(stat -f %z "$OUT/libhybridengine.dylib") / 1024 )) KB)"
