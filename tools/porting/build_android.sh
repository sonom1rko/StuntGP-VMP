#!/bin/bash
# NEW, Android port: builds StuntGP.apk (arm64-v8a) with the retail data inside.
#   tools/porting/build_android.sh            build, install and start on the connected device or emulator
#   tools/porting/build_android.sh --no-run   only build
# Needs the Android SDK (ANDROID_HOME, default ~/Library/Android/sdk) with NDK r29 (ndk;29.0.14206865), the
# android-35 platform and build-tools; a JDK 17+ (default: Android Studio's); Homebrew cmake/ninja; a macOS
# build of this tree for the shaders (build-release-appleclang-arm64, or SGN_MACOS_BUILD); and data/retail.
# SDL3 3.4.18 is built from its official release (SHA-256 checked); its Java activity runs the game.
# The APK is made with the SDK tools themselves (javac, d8, aapt2, zipalign, apksigner), without Gradle,
# and signed with a debug key in build-android/debug.keystore.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
sdk=${ANDROID_HOME:-$HOME/Library/Android/sdk}
ndk=$sdk/ndk/29.0.14206865
platform=$sdk/platforms/android-35/android.jar
tools=$(ls -d "$sdk"/build-tools/* | sort -V | tail -1)
export JAVA_HOME=${JAVA_HOME:-"/Applications/Android Studio.app/Contents/jbr/Contents/Home"}
macos=${SGN_MACOS_BUILD:-$root/build-release-appleclang-arm64}
out=$root/build-android
deps=$root/build-ios/deps # the SDL source the iOS build already fetched
sdl=SDL3-3.4.18
sdl_sha=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
package=org.stuntgp.port
api=33 # Android 13: Vulkan 1.3 in the system's libvulkan
run=1
for arg in "$@"; do
  case $arg in
    --no-run) run=0 ;;
    *) echo "unknown option $arg"; exit 1 ;;
  esac
done
[ -d "$ndk" ] || { echo "NDK r29 missing: sdkmanager --install 'ndk;29.0.14206865'"; exit 1; }
mkdir -p "$deps" "$out"
if [ ! -d "$deps/$sdl" ]; then
  curl -fsSL -o "$deps/$sdl.tar.gz" "https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/$sdl.tar.gz"
  echo "$sdl_sha  $deps/$sdl.tar.gz" | shasum -a 256 -c -
  tar xzf "$deps/$sdl.tar.gz" -C "$deps"
fi
toolchain=(-DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a
  -DANDROID_PLATFORM=android-$api -DANDROID_STL=c++_static)
sdl_install=$out/sdl-install
if [ ! -f "$sdl_install/lib/libSDL3.so" ]; then
  cmake -S "$deps/$sdl" -B "$out/sdl" -G Ninja "${toolchain[@]}" -DCMAKE_BUILD_TYPE=Release \
    -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DCMAKE_INSTALL_PREFIX="$sdl_install" >/dev/null
  cmake --build "$out/sdl" >/dev/null
  cmake --install "$out/sdl" >/dev/null
fi
# The shaders come from the macOS build (their tools run on the Mac).
cmake --build "$macos" --target sgn_polygon_shaders >/dev/null
cmake -S "$root" -B "$out/game" -G Ninja "${toolchain[@]}" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
  -DCMAKE_PREFIX_PATH="$sdl_install" -DCMAKE_FIND_ROOT_PATH="$sdl_install" -DSGN_HOST_SHADER_DIR="$macos/shaders" >/dev/null
cmake --build "$out/game" --target StuntGP

# ---- The APK ----
apk=$out/apk
rm -rf "$apk/classes" "$apk/dex" "$apk/lib" "$apk/res" && mkdir -p "$apk/classes" "$apk/dex" "$apk/lib/arm64-v8a" \
  "$apk/res/mipmap-xxxhdpi" "$apk/assets"
build_id=$(date +%s)-$(git -C "$root" rev-parse --short HEAD 2>/dev/null || echo local)
# Java: SDL's activity and its helpers, and ours (the touch controls' view).
"$JAVA_HOME/bin/javac" -nowarn --release 17 -classpath "$platform" -d "$apk/classes" \
  "$deps/$sdl"/android-project/app/src/main/java/org/libsdl/app/*.java \
  "$root"/tools/porting/android/java/org/stuntgp/port/*.java 2>&1 | grep -v "^Note:" || true
(cd "$apk/classes" && "$JAVA_HOME/bin/jar" cf "$apk/classes.jar" .)
"$tools/d8" --release --min-api $api --lib "$platform" --output "$apk/dex" "$apk/classes.jar"
# The icon: the Icon Composer file compiled by Xcode's actool (as for macOS), 192 x 192.
if [ -d "$root/StuntLogoIconComposer.icon" ]; then
  mkdir -p "$apk/icon"
  xcrun actool "$root/StuntLogoIconComposer.icon" --compile "$apk/icon" --app-icon StuntLogoIconComposer \
    --platform macosx --minimum-deployment-target 13.0 --output-partial-info-plist "$apk/icon/partial.plist" >/dev/null
  sips -s format png -Z 192 "$apk/icon/StuntLogoIconComposer.icns" --out "$apk/res/mipmap-xxxhdpi/ic_launcher.png" >/dev/null
fi
"$tools/aapt2" compile --dir "$apk/res" -o "$apk/res.zip"
# The retail data as assets, listed (with this build's id first) for the copy at the first start.
rsync -a --delete --exclude .DS_Store "$root/data/retail/" "$apk/assets/data/retail/"
{ echo "$build_id"; (cd "$apk/assets" && find data -type f | sort); } >"$apk/assets/data.list"
sed "s/@VERSION_CODE@/$(date +%s | cut -c1-9)/" "$root/tools/porting/android/AndroidManifest.xml" >"$apk/AndroidManifest.xml"
"$tools/aapt2" link -o "$apk/unaligned.apk" -I "$platform" --manifest "$apk/AndroidManifest.xml" \
  --min-sdk-version $api --target-sdk-version 35 -A "$apk/assets" "$apk/res.zip"
# Native libraries (without debug symbols) and the code.
strip=$ndk/toolchains/llvm/prebuilt/darwin-x86_64/bin/llvm-strip
"$strip" -o "$apk/lib/arm64-v8a/libmain.so" "$out/game/libmain.so"
"$strip" -o "$apk/lib/arm64-v8a/libSDL3.so" "$sdl_install/lib/libSDL3.so"
(cd "$apk/dex" && zip -q "$apk/unaligned.apk" classes.dex)
(cd "$apk" && zip -q -r "$apk/unaligned.apk" lib)
"$tools/zipalign" -f -P 16 4 "$apk/unaligned.apk" "$apk/aligned.apk"
# A debug key of this build folder (apps signed with another key must be uninstalled first).
keystore=$out/debug.keystore
[ -f "$keystore" ] || "$JAVA_HOME/bin/keytool" -genkeypair -keystore "$keystore" -storepass android -keypass android \
  -alias debug -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=StuntGP debug" >/dev/null 2>&1
"$tools/apksigner" sign --ks "$keystore" --ks-pass pass:android --out "$out/StuntGP.apk" "$apk/aligned.apk"
echo "built $out/StuntGP.apk"
[ $run = 1 ] || exit 0
adb=$sdk/platform-tools/adb
"$adb" install -r "$out/StuntGP.apk"
"$adb" shell am start -n $package/.StuntGPActivity
