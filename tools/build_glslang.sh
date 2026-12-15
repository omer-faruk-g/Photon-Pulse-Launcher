#!/usr/bin/env bash
# v7.1: glslangValidator'ı third_party/glslang kaynağından derler (yalnızca derleme makinesi için; oyuna/motora girmez).
# Sistemde glslangValidator varsa gerek yok. Çıktı: third_party/glslang/build/install/bin/glslangValidator
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="$ROOT/third_party/glslang"
[[ -f "$SRC/CMakeLists.txt" ]] || { echo "glslang kaynağı yok: bash tools/fetch_third_party.sh"; exit 1; }
BIN="$SRC/build/install/bin/glslangValidator"
if [[ -x "$BIN" ]]; then echo "glslangValidator hazir: $BIN"; exit 0; fi
cmake -S "$SRC" -B "$SRC/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$SRC/build/install" \
  -DENABLE_OPT=OFF -DGLSLANG_TESTS=OFF -DENABLE_HLSL=OFF -DENABLE_SPVREMAPPER=OFF -DBUILD_SHARED_LIBS=OFF \
  -DGLSLANG_ENABLE_INSTALL=ON -DENABLE_GLSLANG_BINARIES=ON >/dev/null
cmake --build "$SRC/build" --target install -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu)" 2>&1 | grep -E "error|Error" || true
[[ -x "$BIN" ]] || { echo "glslangValidator derlenemedi"; exit 1; }
"$BIN" --version | head -n 1
