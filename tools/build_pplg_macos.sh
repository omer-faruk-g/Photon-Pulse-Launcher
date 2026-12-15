#!/usr/bin/env bash
# v7.0 PPL Guard (pplg): macOS Universal ikili (arm64 + x86_64) + birim testleri. libyara 4.5.5 iki mimari için.
# Çıktı: build/launcher-macos/pplg (.app paketine Contents/MacOS/pplg olarak girer).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="${HYBRID_WORK:-$HOME/hybrid-native}/pplg-macos"
OUT="$ROOT/build/launcher-macos"
[[ "$(uname -s)" == Darwin ]] || { echo "Bu betik macOS'ta calisir"; exit 1; }
[[ -d "$ROOT/third_party/yara/libyara" ]] || { echo "third_party/yara yok: once tools/fetch_third_party.sh"; exit 1; }
mkdir -p "$WORK" "$OUT"
cmake -S "$ROOT/pplg" -B "$WORK" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-11.0}" >/dev/null
cmake --build "$WORK" -j"$(sysctl -n hw.ncpu)" 2>&1 | grep -vE '^\[ *[0-9]+%\] (Building|Linking|Built)' || true
"$WORK/pplg_test" "$WORK/pplg" | tail -n 1
if [[ "$(uname -m)" == arm64 ]] && arch -x86_64 /usr/bin/true 2>/dev/null; then
  arch -x86_64 "$WORK/pplg_test" "$WORK/pplg" | tail -n 1 | sed 's/^/x86_64 (Rosetta): /'
fi
"$WORK/pplg" rules
lipo -info "$WORK/pplg"
cp "$WORK/pplg" "$OUT/pplg"
echo "pplg (Universal) hazir: $OUT/pplg ($(( $(stat -f %z "$OUT/pplg") / 1024 )) KB)"
