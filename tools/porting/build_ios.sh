#!/bin/bash
# NEW, iOS port: builds StuntGP.app for the iOS simulator (arm64), with the retail data inside, and
# installs and starts it on the booted simulator.
#   tools/porting/build_ios.sh            build, install, launch
#   tools/porting/build_ios.sh --no-run   only build
# Needs Xcode, Homebrew cmake/ninja, a macOS build of this tree for the shaders (build-release-appleclang-arm64,
# or SGN_MACOS_BUILD), and data/retail. SDL3 3.4.18 is built from its official release (SHA-256 checked).
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
macos=${SGN_MACOS_BUILD:-$root/build-release-appleclang-arm64}
out=$root/build-ios
deps=$out/deps
sdl=SDL3-3.4.18
sdl_sha=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
mkdir -p "$deps"
if [ ! -f "$deps/sdl-sim-install/lib/libSDL3.a" ]; then
  if [ ! -d "$deps/$sdl" ]; then
    curl -fsSL -o "$deps/$sdl.tar.gz" "https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/$sdl.tar.gz"
    echo "$sdl_sha  $deps/$sdl.tar.gz" | shasum -a 256 -c -
    tar xzf "$deps/$sdl.tar.gz" -C "$deps"
  fi
  cmake -S "$deps/$sdl" -B "$deps/sdl-sim" -G Ninja -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphonesimulator \
    -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 -DCMAKE_BUILD_TYPE=Release \
    -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DCMAKE_INSTALL_PREFIX="$deps/sdl-sim-install" >/dev/null
  cmake --build "$deps/sdl-sim" >/dev/null
  cmake --install "$deps/sdl-sim" >/dev/null
fi
# The shaders come from the macOS build (their tools run on the Mac).
cmake --build "$macos" --target sgn_polygon_shaders >/dev/null
cmake -S "$root" -B "$out/sim" -G Ninja -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphonesimulator \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=26.0 -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
  -DCMAKE_PREFIX_PATH="$deps/sdl-sim-install" -DCMAKE_FIND_ROOT_PATH="$deps/sdl-sim-install" \
  -DSGN_HOST_SHADER_DIR="$macos/shaders" >/dev/null
cmake --build "$out/sim" --target StuntGP
app=$out/sim/StuntGP.app
# The retail data inside the app (read-only; the game writes in its Documents).
mkdir -p "$app/data"
rsync -a --delete "$root/data/retail/" "$app/data/retail/"
codesign --force --sign - --timestamp=none "$app" >/dev/null
echo "built $app"
[ "${1:-}" = "--no-run" ] && exit 0
device=$(xcrun simctl list devices booted | awk -F '[()]' '/Booted/ {print $2; exit}')
[ -n "$device" ] || { echo "no booted simulator"; exit 1; }
xcrun simctl install "$device" "$app"
xcrun simctl launch --console-pty "$device" org.stuntgp.port
