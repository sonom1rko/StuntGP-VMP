# Toolchain Linux usata per la baseline di porting (Fase 0).
# Build:  docker build -t sgn-linux -f tools/porting/linux-baseline.Dockerfile tools/porting
# Uso:    docker run --rm -v "$PWD":/src -w /src sgn-linux tools/porting/linux-baseline.sh gcc
FROM ubuntu:24.04
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      cmake ninja-build g++-14 clang-18 ca-certificates \
 && rm -rf /var/lib/apt/lists/*
