#!/usr/bin/env bash
# HybridLauncher'ı Linux için derler (WSL ya da Linux). Windows'tan: wsl -e bash tools/build_launcher.sh
# Gerekenler: g++ cmake make + GLFW X11 başlıkları:
#   sudo apt-get install -y libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev
# Çıktı: build/launcher-linux/HybridLauncher
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="${HYBRID_WORK:-$HOME/hybrid-native}/launcher"
OUT="$ROOT/build/launcher-linux"

for h in X11/Xlib.h X11/extensions/Xrandr.h X11/extensions/Xinerama.h X11/Xcursor/Xcursor.h X11/extensions/XInput2.h; do
  [[ -f "/usr/include/$h" ]] || { echo "eksik baslik: $h (libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev)"; exit 1; }
done

mkdir -p "$WORK" "$OUT"
cmake -S "$ROOT/launcher" -B "$WORK" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$WORK" -j"$(nproc)" 2>&1 | grep -vE '^\[ *[0-9]+%\] (Building|Linking|Built)' || true
cp "$WORK/HybridLauncher" "$OUT/"
"$WORK/viaproto_test" | tail -n 1
"$WORK/crypto_test" | tail -n 1
"$WORK/modscan_test" | tail -n 1
"$WORK/vtscan_test" | tail -n 1
"$WORK/modstore_test" | tail -n 1
"$WORK/crashdoc_test" | tail -n 1
"$WORK/social_test" | tail -n 1
"$WORK/relay_test" | tail -n 1
"$WORK/skinlib_test" | tail -n 1
"$WORK/ui_test" | tail -n 1
"$WORK/category_test" | tail -n 1
"$WORK/mrpack_test" | tail -n 1
"$WORK/catalog_test" | tail -n 1
"$WORK/benchcard_test" | tail -n 1
"$WORK/gfx_select_test" | tail -n 1
"$WORK/theme_test" | tail -n 1
"$WORK/datadir_test" | tail -n 1
"$WORK/security_test" | tail -n 1
"$WORK/range_test" | tail -n 1
"$WORK/updater_test" | tail -n 1
"$WORK/macos_test" | tail -n 1
"$WORK/versions_test" | tail -n 1
"$WORK/guard_test" | tail -n 1
"$WORK/gfx_profile_test" | tail -n 1
"$WORK/music_test" | tail -n 1
"$WORK/spotify_test" | tail -n 1
# Spotify Connect uçtan uca: yerel sahte Spotify (yalnızca 127.0.0.1) ile giriş, yenileme ve komutlar.
python3 "$ROOT/tools/spotify_fake_server.py" 48239 & SPF=$!
sleep 1
"$WORK/spotify_test" 48239 | tail -n 1 || { kill $SPF; exit 1; }
kill $SPF
"$WORK/import_test" | tail -n 1
"$WORK/extras_test" | tail -n 1
"$WORK/modhunt_test" | tail -n 1
"$WORK/handoff_test" | tail -n 1
echo "--- bagimliliklar ---"
objdump -p "$OUT/HybridLauncher" | grep NEEDED
echo "en yeni glibc surumu: $(objdump -T "$OUT/HybridLauncher" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -n 1)"
PPL_DATA_DIR="$OUT" "$OUT/HybridLauncher" --dry-run && head -n 3 "$OUT/launcher_dryrun.txt" || echo "(dry-run: ~/.minecraft yok, beklenen)"
echo "HybridLauncher (Linux) hazir: $OUT/HybridLauncher ($(( $(stat -c %s "$OUT/HybridLauncher") / 1024 )) KB)"
