# Toolchain Linux usata per la baseline di porting (Fase 0) e, dalla Fase 3, con SDL3.
# Build:  docker build -t sgn-linux -f tools/porting/linux-baseline.Dockerfile tools/porting
# Uso:    docker run --rm -v "$PWD":/src -w /src sgn-linux tools/porting/linux-baseline.sh gcc
FROM ubuntu:24.04
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      cmake ninja-build g++-14 clang-18 ca-certificates curl pkg-config \
      libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxkbcommon-dev \
      libxtst-dev libxfixes-dev libxrender-dev libxinerama-dev libdrm-dev libgbm-dev libegl-dev libgl-dev libgles-dev \
      libwayland-dev wayland-protocols libdecor-0-dev libasound2-dev libpulse-dev libudev-dev libdbus-1-dev \
 && rm -rf /var/lib/apt/lists/*
# Fase 3: SDL3 3.4.18 (stessa versione di Homebrew sul Mac), dai sorgenti ufficiali, archivio verificato.
ARG SDL3_VERSION=3.4.18
ARG SDL3_SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
RUN curl -fsSL -o /tmp/sdl3.tar.gz https://github.com/libsdl-org/SDL/releases/download/release-${SDL3_VERSION}/SDL3-${SDL3_VERSION}.tar.gz \
 && echo "${SDL3_SHA256}  /tmp/sdl3.tar.gz" | sha256sum -c - \
 && tar xzf /tmp/sdl3.tar.gz -C /tmp \
 && cmake -S /tmp/SDL3-${SDL3_VERSION} -B /tmp/sdl3-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc-14 \
      -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF \
 && cmake --build /tmp/sdl3-build \
 && cmake --install /tmp/sdl3-build \
 && ldconfig \
 && rm -rf /tmp/sdl3.tar.gz /tmp/SDL3-${SDL3_VERSION} /tmp/sdl3-build
# Fase 4 (approvato il 3 novembre 2026): Vulkan 1.3 (loader e header), lavapipe (Vulkan software di
# Mesa, per i test del renderer senza GPU), glslang (HLSL -> SPIR-V) e vulkan-tools (vulkaninfo).
# MinGW-w64 solo per il controllo di sintassi dei file Windows modificati (tools/porting/windows_syntax.sh);
# non entra nella build del progetto.
RUN apt-get update && apt-get install -y --no-install-recommends \
      libvulkan-dev mesa-vulkan-drivers glslang-tools vulkan-tools spirv-cross \
      g++-mingw-w64-x86-64-posix mingw-w64-x86-64-dev \
 && rm -rf /var/lib/apt/lists/*
# Fase 4 (approvato il 3 novembre 2026): il livello di validazione Khronos per i test del renderer.
RUN apt-get update && apt-get install -y --no-install-recommends vulkan-validationlayers \
 && rm -rf /var/lib/apt/lists/*
