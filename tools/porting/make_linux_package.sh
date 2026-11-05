#!/usr/bin/env bash
# Builds dist/StuntGP-linux-x86_64.tar.gz: the game, SDL3 and a README, in a folder that runs where it is
# unpacked. It compiles in the sgn-linux:amd64 image (Ubuntu 24.04), so the package also runs on systems
# older than a rolling distribution: glibc 2.39 or newer. Vulkan and its driver come from the system.
# Usage: tools/porting/make_linux_package.sh [--with-data]
#   --with-data  also packs data/retail, the original game files
set -euo pipefail
cd "$(dirname "$0")/../.."
with_data=0
[ "${1:-}" = "--with-data" ] && with_data=1
if [ ! -f /.dockerenv ]; then
  exec docker run --rm --platform linux/amd64 -v "$PWD":/src -w /src sgn-linux:amd64 tools/porting/make_linux_package.sh "$@"
fi
build=build-package-linux-x86_64
name=StuntGP-linux-x86_64
out=dist/$name
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
  -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 \
  "-DCMAKE_EXE_LINKER_FLAGS=-static-libstdc++ -static-libgcc" '-DCMAKE_BUILD_RPATH=$ORIGIN/lib' > /dev/null
cmake --build "$build" --target StuntGP

rm -rf "$out" "dist/$name.tar.gz"
mkdir -p "$out/lib"
cp "$build/StuntGP" "$out/StuntGP"
strip "$out/StuntGP"
cp -L "$(ldconfig -p | awk '/libSDL3\.so\.0/ { print $NF; exit }')" "$out/lib/libSDL3.so.0"
cp CREDITS.md "$out/"
# Notices of the code the program carries.
mkdir -p "$out/licenses"
cp third_party/core-math/LICENSE "$out/licenses/core-math.txt"
sed -n '1,21p' third_party/vma/vk_mem_alloc.h > "$out/licenses/vulkan-memory-allocator.txt"
cat > "$out/licenses/SDL3.txt" <<'TEXT'
Simple DirectMedia Layer 3 (libsdl.org), zlib license.
Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

This software is provided 'as-is', without any express or implied warranty. In no event will the
authors be held liable for any damages arising from the use of this software.

Permission is granted to anyone to use this software for any purpose, including commercial
applications, and to alter it and redistribute it freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not claim that you wrote the
   original software. If you use this software in a product, an acknowledgment in the product
   documentation would be appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be misrepresented as being
   the original software.
3. This notice may not be removed or altered from any source distribution.
TEXT
cat > "$out/README.txt" <<'TEXT'
Stunt GP for Linux (x86-64)

Run ./StuntGP from this folder. Keep the folder somewhere you can write:
settings, saves and logs are stored next to the game.

You need:
- a 64-bit system with glibc 2.39 or newer (Ubuntu 24.04, Debian 13, Fedora 40, Arch or later);
- Vulkan 1.3 and your GPU's Vulkan driver (the libvulkan1 or vulkan-icd-loader package).

The game must find data/retail in this folder.

If the window misbehaves on Wayland:  SDL_VIDEODRIVER=x11 ./StuntGP
If something goes wrong, look in reports/source-menu-session.log
TEXT
if [ "$with_data" = 1 ]; then
  mkdir -p "$out/data"
  tar -C data --exclude .DS_Store -cf - retail | tar -C "$out/data" -xf -
fi
tar -C dist --owner=0 --group=0 -czf "dist/$name.tar.gz" "$name"
sha256sum "dist/$name.tar.gz" > "dist/$name.tar.gz.sha256"
du -sh "dist/$name.tar.gz"
