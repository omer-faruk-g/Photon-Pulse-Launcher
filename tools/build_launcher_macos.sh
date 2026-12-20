#!/usr/bin/env bash
# v7.0 HybridLauncher: macOS Universal (Apple Silicon arm64 + Intel x86_64) derlemesi, birim testleri ve
# PhotonPulseLauncher.app paketi. GLFW Cocoa arka ucu, Retina framebuffer, OpenGL 3.3 Core (macOS 4.1'e kadar verir).
# Gerekenler: Xcode Command Line Tools (clang, lipo, codesign, sips, iconutil), cmake, python3.
# Önce tools/build_pplg_macos.sh çalıştırılırsa pplg paketin içine (Contents/MacOS/pplg) konur.
# Çıktı: build/launcher-macos/PhotonPulseLauncher.app (ad-hoc imzalı; notarization yok, bkz. docs/macos.md).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="${HYBRID_WORK:-$HOME/hybrid-native}/launcher-macos"
OUT="$ROOT/build/launcher-macos"
APP="$OUT/PhotonPulseLauncher.app"
export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-11.0}"
[[ "$(uname -s)" == Darwin ]] || { echo "Bu betik macOS'ta calisir"; exit 1; }
VERSION="$(sed -n 's/.*kLauncherVersion = "v\([0-9.]*\)".*/\1/p' "$ROOT/launcher/src/launch.h")"
[[ -n "$VERSION" ]] || { echo "launch.h icinde surum okunamadi"; exit 1; }

mkdir -p "$WORK" "$OUT"
cmake -S "$ROOT/launcher" -B "$WORK" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOSX_DEPLOYMENT_TARGET" >/dev/null
cmake --build "$WORK" -j"$(sysctl -n hw.ncpu)" 2>&1 | grep -vE '^\[ *[0-9]+%\] (Building|Linking|Built)' || true
[[ -x "$WORK/HybridLauncher" ]] || { echo "HybridLauncher derlenemedi"; exit 1; }
lipo -info "$WORK/HybridLauncher"
for a in arm64 x86_64; do lipo "$WORK/HybridLauncher" -verify_arch "$a" || { echo "$a dilimi eksik"; exit 1; }; done

TESTS=(viaproto_test crypto_test modscan_test vtscan_test modstore_test crashdoc_test social_test skinlib_test ui_test
       category_test mrpack_test catalog_test benchcard_test gfx_select_test theme_test datadir_test security_test range_test
       updater_test macos_test guard_test gfx_profile_test versions_test music_test spotify_test import_test extras_test modhunt_test handoff_test)
fail=0
for t in "${TESTS[@]}"; do
  if [[ -x "$WORK/$t" ]]; then
    if out=$(cd "$WORK" && "./$t" 2>&1); then echo "$out" | tail -n 1
    else echo "$out" | grep -E "^(HATA|FAIL|\[X\])" | head -n 20; echo "HATA: $t"; fail=1; fi
  fi
done
if [[ "$(uname -m)" == arm64 ]] && arch -x86_64 /usr/bin/true 2>/dev/null; then  # Intel dilimi Rosetta 2 altında
  (cd "$WORK" && arch -x86_64 ./macos_test | tail -n 1 | sed 's/^/x86_64 (Rosetta): /') || fail=1
  (cd "$WORK" && arch -x86_64 ./datadir_test | tail -n 1 | sed 's/^/x86_64 (Rosetta): /') || fail=1
fi
[[ $fail -eq 0 ]] || exit 1

# .app paketi: Contents/{Info.plist, PkgInfo, MacOS/HybridLauncher, MacOS/pplg, Resources/PhotonPulse.icns}
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$WORK/HybridLauncher" "$APP/Contents/MacOS/HybridLauncher"
[[ -x "$OUT/pplg" ]] && cp "$OUT/pplg" "$APP/Contents/MacOS/pplg" || echo "UYARI: $OUT/pplg yok (tools/build_pplg_macos.sh): PPL Guard paketsiz"
sed "s/@VERSION@/$VERSION/g" "$ROOT/launcher/macos/Info.plist.in" >"$APP/Contents/Info.plist"
printf 'APPL????' >"$APP/Contents/PkgInfo"
plutil -lint "$APP/Contents/Info.plist" >/dev/null
ICON="$WORK/PhotonPulse.iconset"
rm -rf "$ICON" && mkdir -p "$ICON"
python3 "$ROOT/launcher/macos/make_icon.py" "$WORK/icon-1024.png" 1024
for s in 16 32 128 256 512; do
  sips -z $s $s "$WORK/icon-1024.png" --out "$ICON/icon_${s}x${s}.png" >/dev/null
  sips -z $((s * 2)) $((s * 2)) "$WORK/icon-1024.png" --out "$ICON/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$ICON" -o "$APP/Contents/Resources/PhotonPulse.icns"
# Ad-hoc imza: Apple Silicon imzasız kodu çalıştırmaz. Gatekeeper ilk açılışta yine sorar (notarization yok).
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"
# Pencere açmadan uçtan uca duman testi (Linux betiğiyle aynı): Minecraft klasörü yoksa beklenen hata.
mkdir -p "$WORK/dry"
PPL_DATA_DIR="$WORK/dry" "$APP/Contents/MacOS/HybridLauncher" --dry-run && head -n 3 "$WORK/dry/launcher_dryrun.txt" || echo "(dry-run: Minecraft klasoru yok, beklenen)"
echo "PhotonPulseLauncher.app hazir: $APP (v$VERSION, $(du -sk "$APP" | cut -f1) KB)"
