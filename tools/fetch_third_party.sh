#!/usr/bin/env bash
# third_party/ kaynaklarını sabit sürümlerle indirir (CI ve yerel kullanım). Zaten varsa atlanır.
# Fetches pinned third-party sources into third_party/ (used by CI; also fine locally).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TP="$ROOT/third_party"
mkdir -p "$TP"

# name url ref (tag or full commit SHA)
fetch() {
  local name="$1" url="$2" ref="$3" dir="$TP/$1"
  if [[ -d "$dir" ]]; then echo "$name: mevcut, atlandi"; return; fi
  git init -q "$dir"
  git -C "$dir" remote add origin "$url"
  git -C "$dir" -c advice.detachedHead=false fetch -q --depth 1 origin "$ref"
  git -C "$dir" -c advice.detachedHead=false checkout -q FETCH_HEAD
  echo "$name: $(git -C "$dir" rev-parse --short HEAD) ($ref)"
}

fetch LuaJIT https://github.com/LuaJIT/LuaJIT b82d612fe6d4d9901e63cb9fb9d7ddd201b03180  # v2.1 dalı
fetch glfw   https://github.com/glfw/glfw     3.4
fetch imgui  https://github.com/ocornut/imgui v1.91.9
fetch stb    https://github.com/nothings/stb  21866938dc8288aec83f31bb02e655a0d3847cd7
fetch yara   https://github.com/VirusTotal/yara f44a8958e88daa75d765a52a68876f2286d57a51  # v4.5.5 (BSD-3-Clause), PPL Guard
# v7.3 Müzik Merkezi: tek başlık ses motoru (MIT-0 / kamu malı). WASAPI/CoreAudio/PulseAudio/ALSA + MP3/FLAC/WAV çözücüleri.
fetch miniaudio https://github.com/mackron/miniaudio 0.11.26
# v7.1 hibrit Vulkan arazi hattı: yalnızca başlıklar (Apache-2.0/MIT). SPIR-V derleyicisi glslang (BSD-3 vd.) yalnızca
# derleme makinesinde glslangValidator yoksa kullanılır (tools/build_glslang.*); oyuna/motora girmez.
fetch Vulkan-Headers https://github.com/KhronosGroup/Vulkan-Headers v1.3.296
fetch glslang        https://github.com/KhronosGroup/glslang        15.1.0
# v7.7 Dünya Devri: QR kodu üretici (MIT, Project Nayuki). PC ekranındaki QR'ı telefon okur.
fetch QR-Code-generator https://github.com/nayuki/QR-Code-generator v1.8.0
