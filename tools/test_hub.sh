#!/usr/bin/env bash
# PPL Hub uçtan uca testi: sunucu birim testleri + launcher'ın gerçek HttpHub istemcisiyle yerel sunucu.
# Gerekenler: node 20+, cmake, g++ (launcher derlemesiyle aynı). Kullanım: tools/test_hub.sh
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="${HYBRID_WORK:-$HOME/hybrid-native}/launcher"
(cd "$ROOT/server" && node --test --test-force-exit test/hub.test.js | grep -E '^# (pass|fail)')
cmake -S "$ROOT/launcher" -B "$WORK" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$WORK" --target hub_e2e -j"$(nproc)" >/dev/null
DATA="$(mktemp -d)"
PORT=18080 PPL_DATA="$DATA/hub.json" node "$ROOT/server/src/server.js" >"$DATA/hub.log" 2>&1 &
PID=$!
trap 'kill $PID 2>/dev/null; rm -rf "$DATA"' EXIT
for _ in $(seq 50); do curl -sf http://127.0.0.1:18080/health >/dev/null && break; sleep 0.1; done
"$WORK/hub_e2e" http://127.0.0.1:18080 | tail -n 1
