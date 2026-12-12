#!/usr/bin/env bash
# ARM64 (aarch64) motor testleri, NDK ve telefon olmadan: aarch64-linux-gnu çapraz derleyici + qemu-user.
# NEON culling'i skaler yolla karşılaştırır, LuaJIT ARM64 LOD kontrolcüsünü ve libengine.so'nun JNI sembollerini
# sınar. Android .so'su için bkz. build_android.sh (aynı kaynak, NDK araç zinciri).
# Gerekenler (Ubuntu): sudo apt-get install -y g++-aarch64-linux-gnu qemu-user cmake make
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="${HYBRID_WORK:-$HOME/hybrid-arm64}"
CROSS=aarch64-linux-gnu-
for t in ${CROSS}g++ ${CROSS}gcc qemu-aarch64 cmake make gcc; do
  command -v "$t" >/dev/null || { echo "eksik arac: $t (sudo apt-get install -y g++-aarch64-linux-gnu qemu-user cmake make)"; exit 1; }
done
if [[ -z "${JNI_INCLUDE:-}" ]]; then
  for c in "${JAVA_HOME:-/nonexistent}/include" /usr/lib/jvm/*/include; do
    if [[ -f "$c/jni.h" ]]; then JNI_INCLUDE="$c"; break; fi
  done
fi
[[ -f "${JNI_INCLUDE:-}/jni.h" ]] || { echo "jni.h bulunamadi: JNI_INCLUDE=<jdk>/include ver"; exit 1; }

mkdir -p "$WORK"
LJ="$WORK/LuaJIT"
if [[ ! -f "$LJ/src/libluajit.a" ]]; then
  rm -rf "$LJ"
  cp -r "$ROOT/third_party/LuaJIT" "$LJ"
  make -C "$LJ" clean >/dev/null
  # LuaJIT çapraz derleme: HOST_CC (64 bit) derleme araçlarını, CROSS hedef kodu üretir.
  make -C "$LJ" -j"$(nproc)" HOST_CC=gcc CROSS="$CROSS" TARGET_SYS=Linux BUILDMODE=static CFLAGS=-fPIC >/dev/null
fi

cat > "$WORK/aarch64.cmake" <<TC
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER ${CROSS}gcc)
set(CMAKE_CXX_COMPILER ${CROSS}g++)
TC
cmake -S "$ROOT/native" -B "$WORK/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$WORK/aarch64.cmake" \
  -DJNI_INCLUDE="$JNI_INCLUDE" -DLUAJIT_LIB="$LJ/src/libluajit.a" >/dev/null
cmake --build "$WORK/build" -j"$(nproc)"

B="$WORK/build"
export QEMU_LD_PREFIX=/usr/aarch64-linux-gnu
echo "--- ARM64 testleri (qemu) ---"
file "$B/libengine.so" | grep -q "ARM aarch64" || { echo "libengine.so ARM64 degil"; exit 1; }
qemu-aarch64 "$B/cull_test"
qemu-aarch64 "$B/ring_test" | tail -n 2
qemu-aarch64 "$B/controller_test" | tail -n 2
qemu-aarch64 "$B/dlopen_test" "$B/libengine.so"
echo "ARM64: tum testler gecti"
