#!/usr/bin/env bash
# Builds dist/StuntGP.app: the game, its libraries, its data and its icon in one app, for this Mac.
# The app holds the retail data, so it stays private: it is not for publishing or sharing.
# Usage: tools/porting/make_macos_app.sh [icon.png]   (1024 x 1024; default: StuntLogoIconComposer.icon, made with
# Icon Composer and compiled by Xcode's actool, or without it tools/porting/macos_icon.swift)
set -euo pipefail
cd "$(dirname "$0")/../.."
build=build-release-appleclang-arm64
app=dist/StuntGP.app
icon_source="${1:-}"
[ -d data/retail/wads ] || { echo "data/retail non trovato: copia i dati del gioco nella radice del progetto" >&2; exit 1; }

[ -f "$build/build.ninja" ] || cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build "$build" --target StuntGP

rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Frameworks" "$app/Contents/Resources/vulkan/icd.d"
cp "$build/StuntGP" "$app/Contents/MacOS/StuntGP"

# Libraries: the app must not need Homebrew. Each one is found next to the program.
brew_prefix=$(brew --prefix)
cp -L "$brew_prefix/opt/sdl3/lib/libSDL3.0.dylib" "$brew_prefix/opt/vulkan-loader/lib/libvulkan.1.dylib" \
      "$brew_prefix/opt/molten-vk/lib/libMoltenVK.dylib" "$app/Contents/Frameworks/"
chmod u+w "$app"/Contents/Frameworks/*
program="$app/Contents/MacOS/StuntGP"
for library in libSDL3.0.dylib libvulkan.1.dylib; do
  from=$(otool -L "$program" | awk -v name="$library" 'index($1, name) { print $1 }')
  install_name_tool -change "$from" "@rpath/$library" "$program"
  install_name_tool -id "@rpath/$library" "$app/Contents/Frameworks/$library"
done
install_name_tool -id "@rpath/libMoltenVK.dylib" "$app/Contents/Frameworks/libMoltenVK.dylib"
for path in $(otool -l "$program" | awk '/LC_RPATH/ { getline; getline; print $2 }'); do
  install_name_tool -delete_rpath "$path" "$program"
done
install_name_tool -add_rpath "@executable_path/../Frameworks" "$program"
# The Vulkan loader looks for its driver in the app's Resources.
cat > "$app/Contents/Resources/vulkan/icd.d/MoltenVK_icd.json" <<'JSON'
{
    "file_format_version": "1.0.0",
    "ICD": {
        "library_path": "../../../Frameworks/libMoltenVK.dylib",
        "api_version": "1.4.0",
        "is_portability_driver": true
    }
}
JSON

# Data, without the Finder's files.
rsync -a --exclude .DS_Store data "$app/Contents/Resources/"

# Icon: every size macOS asks for, in one .icns.
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
icon_name=StuntGP
if [ -z "$icon_source" ] && [ -d StuntLogoIconComposer.icon ]; then
  # Icon Composer file: Assets.car (the macOS 26 icon) and an .icns for older systems.
  icon_name=StuntLogoIconComposer
  xcrun actool StuntLogoIconComposer.icon --compile "$app/Contents/Resources" --app-icon StuntLogoIconComposer \
    --platform macosx --minimum-deployment-target 13.0 --output-partial-info-plist "$work/icon.plist" >/dev/null
elif [ -z "$icon_source" ]; then
  icon_source="$work/icon.png"
  swift tools/porting/macos_icon.swift "$icon_source"
fi
if [ $icon_name = StuntGP ]; then
  mkdir "$work/StuntGP.iconset"
  for size in 16 32 128 256 512; do
    sips -z $size $size "$icon_source" --out "$work/StuntGP.iconset/icon_${size}x${size}.png" >/dev/null
    double=$((size * 2))
    sips -z $double $double "$icon_source" --out "$work/StuntGP.iconset/icon_${size}x${size}@2x.png" >/dev/null
  done
  iconutil -c icns "$work/StuntGP.iconset" -o "$app/Contents/Resources/StuntGP.icns"
fi

cat > "$app/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>Stunt GP</string>
    <key>CFBundleDisplayName</key><string>Stunt GP</string>
    <key>CFBundleIdentifier</key><string>io.github.mirukodesu.stuntgp</string>
    <key>CFBundleExecutable</key><string>StuntGP</string>
    <key>CFBundleIconFile</key><string>$icon_name</string>
    <key>CFBundleIconName</key><string>$icon_name</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>1.0</string>
    <key>CFBundleVersion</key><string>1</string>
    <key>LSApplicationCategoryType</key><string>public.app-category.racing-games</string>
    <key>LSMinimumSystemVersion</key><string>13.0</string>
    <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
PLIST

# Apple Silicon runs only signed code; changing the libraries above removed their signatures.
# "-" is a local signature: enough on this Mac.
codesign --force --sign - "$app"/Contents/Frameworks/*.dylib
codesign --force --sign - "$app"
codesign --verify --strict "$app"

# The first time, the app starts from this project's settings and saves.
support="$HOME/Library/Application Support/StuntGP"
if [ ! -e "$support/settings" ]; then
  mkdir -p "$support"
  for item in settings save detail.cfg language.cfg; do
    [ -e "$item" ] && cp -R "$item" "$support/"
  done
fi
du -sh "$app"
