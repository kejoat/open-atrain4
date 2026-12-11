#!/usr/bin/env bash
# Installs the pinned shader tools into local/tools/shader (idempotent, SHA-256 pinned downloads; #437).
#   scripts/setup-shader-tools.sh [linux] [win]     linux = dxc (SPIR-V) + SPIRV-Cross (MSL), win = dxc (DXIL)
# Licences: DirectX Shader Compiler (LLVM Release / University of Illinois NCSA licence, plus MS notices in the archives),
# SPIRV-Cross (Apache-2.0). Both are build-time tools only; nothing of them ships in the game.
set -euo pipefail
repo=$(cd "$(git rev-parse --git-common-dir)/.." && pwd)
dest=${SHADER_TOOLS:-"$repo/local/tools/shader"}
dxc_tag=v1.10.2611
dxc_linux=linux_dxc_2026_11_25.x86_x64.tar.gz
dxc_linux_sha=71ee050836a94a9086dd8dfae37c7aa82e7bec55743f4601c3c38d6fb648f005
dxc_win=dxc_2026_11_26.zip
dxc_win_sha=c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113
cross_tag=vulkan-sdk-1.4.363.0
cross_commit=f11ba9f0b21ba8fc15153d50a2a1ae31ab1cf8f7
mkdir -p "$dest/dl"
fetch() { # name sha
  local f="$dest/dl/$1"
  [ -f "$f" ] || curl -fsSL -o "$f" "https://github.com/microsoft/DirectXShaderCompiler/releases/download/$dxc_tag/$1"
  echo "$2  $f" | sha256sum -c - >/dev/null || { echo "error: hash mismatch for $1" >&2; exit 1; }
}
want=${*:-linux}
for t in $want; do
  case $t in
    linux)
      if [ ! -x "$dest/dxc-linux/bin/dxc" ]; then
        fetch "$dxc_linux" "$dxc_linux_sha"
        mkdir -p "$dest/dxc-linux"
        tar xzf "$dest/dl/$dxc_linux" -C "$dest/dxc-linux"
        chmod +x "$dest/dxc-linux/bin/dxc"
      fi
      if [ ! -x "$dest/spirv-cross/build/spirv-cross" ]; then
        [ -d "$dest/spirv-cross" ] || git clone -q --depth 1 --branch "$cross_tag" https://github.com/KhronosGroup/SPIRV-Cross "$dest/spirv-cross"
        [ "$(git -C "$dest/spirv-cross" rev-parse HEAD)" = "$cross_commit" ] || { echo "error: SPIRV-Cross commit mismatch" >&2; exit 1; }
        cmake -S "$dest/spirv-cross" -B "$dest/spirv-cross/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
          -DSPIRV_CROSS_ENABLE_TESTS=OFF -DSPIRV_CROSS_SHARED=OFF -DSPIRV_CROSS_CLI=ON >/dev/null
        cmake --build "$dest/spirv-cross/build" --target spirv-cross
      fi ;;
    win)
      if [ ! -f "$dest/dxc-win/bin/x64/dxc.exe" ]; then
        fetch "$dxc_win" "$dxc_win_sha"
        mkdir -p "$dest/dxc-win"
        # no unzip in the Git Bash of windows-latest; Python is always there (also on dev machines)
        py=$(command -v python3 || command -v python || command -v py)
        "$py" -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' "$dest/dl/$dxc_win" "$dest/dxc-win"
      fi ;;
    *) echo "unknown target: $t" >&2; exit 2 ;;
  esac
done
echo "shader tools ready in $dest"
