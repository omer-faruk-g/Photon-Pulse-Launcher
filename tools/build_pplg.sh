#!/usr/bin/env bash
# PPL Guard (pplg) — Linux derlemesi + birim testleri. Çıktı: build/launcher-linux/pplg (launcher'ın yanına).
# Önce: tools/fetch_third_party.sh (libyara 4.5.5 kaynağı third_party/yara).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="${HYBRID_WORK:-$HOME/hybrid-native}/pplg"
OUT="$ROOT/build/launcher-linux"
[[ -d "$ROOT/third_party/yara/libyara" ]] || { echo "third_party/yara yok: once tools/fetch_third_party.sh"; exit 1; }
mkdir -p "$WORK" "$OUT"
cmake -S "$ROOT/pplg" -B "$WORK" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$WORK" -j"$(nproc)" 2>&1 | grep -vE '^\[ *[0-9]+%\] (Building|Linking|Built)' || true
"$WORK/pplg_test" "$WORK/pplg" | tail -n 1
"$WORK/pplg" rules
cp "$WORK/pplg" "$OUT/"
echo "pplg hazir: $OUT/pplg ($(( $(stat -c %s "$OUT/pplg") / 1024 )) KB)"
