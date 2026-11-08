#!/bin/bash
# NEW, iOS port: builds StuntGP.app (arm64) with the retail data inside.
#   tools/porting/build_ios.sh                     simulator: build, install, launch on the booted simulator
#   tools/porting/build_ios.sh --no-run            simulator: only build
#   SGN_IOS_TEAM=<team id> tools/porting/build_ios.sh --device [--no-run]
#                                                  iPhone: build, sign, install and launch on the connected iPhone
# Needs Xcode, Homebrew cmake/ninja, a macOS build of this tree for the shaders (build-release-appleclang-arm64,
# or SGN_MACOS_BUILD), and data/retail. SDL3 3.4.18 is built from its official release (SHA-256 checked).
# The iPhone build needs an Apple account in Xcode (Settings > Accounts; a free one works) and its team id;
# Xcode makes the certificate and the provisioning profile for the bundle id (SGN_IOS_BUNDLE_ID, default
# org.stuntgp.port; a free account may need one of its own, e.g. org.<name>.stuntgp).
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
macos=${SGN_MACOS_BUILD:-$root/build-release-appleclang-arm64}
out=$root/build-ios
deps=$out/deps
sdl=SDL3-3.4.18
sdl_sha=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
bundle_id=${SGN_IOS_BUNDLE_ID:-org.stuntgp.port}
target=sim sysroot=iphonesimulator run=1
for arg in "$@"; do
  case $arg in
    --device) target=device sysroot=iphoneos ;;
    --no-run) run=0 ;;
    *) echo "unknown option $arg"; exit 1 ;;
  esac
done
mkdir -p "$deps"
if [ ! -d "$deps/$sdl" ]; then
  curl -fsSL -o "$deps/$sdl.tar.gz" "https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/$sdl.tar.gz"
  echo "$sdl_sha  $deps/$sdl.tar.gz" | shasum -a 256 -c -
  tar xzf "$deps/$sdl.tar.gz" -C "$deps"
fi
sdl_install=$deps/sdl-$target-install
if [ ! -f "$sdl_install/lib/libSDL3.a" ]; then
  cmake -S "$deps/$sdl" -B "$deps/sdl-$target" -G Ninja -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=$sysroot \
    -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 -DCMAKE_BUILD_TYPE=Release \
    -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DCMAKE_INSTALL_PREFIX="$sdl_install" >/dev/null
  cmake --build "$deps/sdl-$target" >/dev/null
  cmake --install "$deps/sdl-$target" >/dev/null
fi
# The shaders come from the macOS build (their tools run on the Mac).
cmake --build "$macos" --target sgn_polygon_shaders >/dev/null
cmake -S "$root" -B "$out/$target" -G Ninja -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=$sysroot \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=26.0 -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
  -DCMAKE_PREFIX_PATH="$sdl_install" -DCMAKE_FIND_ROOT_PATH="$sdl_install" -DSGN_IOS_BUNDLE_ID="$bundle_id" \
  -DSGN_HOST_SHADER_DIR="$macos/shaders" >/dev/null
cmake --build "$out/$target" --target StuntGP
app=$out/$target/StuntGP.app
# The app icon (StuntLogoIconComposer.icon, made with Icon Composer), compiled by Xcode's actool into the
# app: Assets.car and the PNGs Info.plist names (tools/porting/ios/Info.plist.in).
xcrun actool "$root/StuntLogoIconComposer.icon" --compile "$app" --app-icon StuntLogoIconComposer \
  --platform $sysroot --target-device iphone --target-device ipad --minimum-deployment-target 26.0 \
  --output-partial-info-plist "$out/$target/icon-partial.plist" >/dev/null
# The retail data inside the app (read-only; the game writes in its Documents).
mkdir -p "$app/data"
rsync -a --delete "$root/data/retail/" "$app/data/retail/"
if [ $target = sim ]; then
  codesign --force --sign - --timestamp=none "$app" >/dev/null
  echo "built $app"
  [ $run = 1 ] || exit 0
  device=$(xcrun simctl list devices booted | awk -F '[()]' '/Booted/ {print $2; exit}')
  [ -n "$device" ] || { echo "no booted simulator"; exit 1; }
  xcrun simctl install "$device" "$app"
  xcrun simctl launch --console-pty "$device" "$bundle_id"
  exit 0
fi

# iPhone: Xcode's automatic signing makes the certificate and the provisioning profile for the bundle id,
# by building a one-file stub app with the same id; the game is then signed with that profile.
team=${SGN_IOS_TEAM:?set SGN_IOS_TEAM to the team id of the Apple account in Xcode}
stub=$out/signing-stub
mkdir -p "$stub"
printf 'int main(void) { return 0; }\n' >"$stub/main.c"
cat >"$stub/CMakeLists.txt" <<EOF
cmake_minimum_required(VERSION 3.25)
project(StuntGPSigning C)
add_executable(StuntGP MACOSX_BUNDLE main.c)
set_target_properties(StuntGP PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER "$bundle_id"
  XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "$bundle_id" XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "$team"
  XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "Apple Development")
EOF
cmake -S "$stub" -B "$stub/build" -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_DEPLOYMENT_TARGET=26.0 >/dev/null
xcodebuild -project "$stub/build/StuntGPSigning.xcodeproj" -scheme StuntGP -configuration Release \
  -destination generic/platform=iOS -allowProvisioningUpdates -allowProvisioningDeviceRegistration \
  -derivedDataPath "$stub/derived" build >"$stub/xcodebuild.log" 2>&1 \
  || { grep -E "error" "$stub/xcodebuild.log" | head -5; echo "signing stub failed: $stub/xcodebuild.log"; exit 1; }
stub_app=$(find "$stub/build" "$stub/derived" -path "*iphoneos/StuntGP.app" -type d 2>/dev/null | head -1 || true)
cp "$stub_app/embedded.mobileprovision" "$app/embedded.mobileprovision"
security cms -D -i "$app/embedded.mobileprovision" >"$stub/profile.plist"
/usr/libexec/PlistBuddy -x -c "Print :Entitlements" "$stub/profile.plist" >"$stub/entitlements.plist"
stub_signature=$(codesign -dvv "$stub_app" 2>&1)
identity=$(awk -F= '/^Authority=Apple Development/ {print $2}' <<<"$stub_signature" | head -1)
codesign --force --sign "$identity" --entitlements "$stub/entitlements.plist" --timestamp=none "$app" >/dev/null
echo "built and signed $app ($identity)"
[ $run = 1 ] || exit 0
phone=$(xcrun devicectl list devices 2>/dev/null | awk '/connected|available/ && !/simulated/ {for (i = 1; i <= NF; ++i) if ($i ~ /^[0-9A-F]{8}-/) {print $i; exit}}')
[ -n "$phone" ] || { echo "no iPhone connected"; exit 1; }
xcrun devicectl device install app --device "$phone" "$app"
xcrun devicectl device process launch --device "$phone" "$bundle_id"
