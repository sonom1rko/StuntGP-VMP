#!/usr/bin/env bash
# Baseline di porting: configura, compila con `ninja -k 0` (tutti gli errori) e lancia ctest.
# Uso: tools/porting/linux-baseline.sh gcc|clang|apple [build-dir]
# I log finiscono in <build-dir>/porting-logs/.
set -u
compiler="${1:?gcc|clang|apple}"
case "$compiler" in
  gcc)   cc=gcc-14;   cxx=g++-14 ;;
  clang) cc=clang-18; cxx=clang++-18 ;;
  apple) cc=clang;    cxx=clang++ ;;
  *) echo "compilatore sconosciuto: $compiler" >&2; exit 2 ;;
esac
build="${2:-build-$compiler-$(uname -m)}"
logs="$build/porting-logs"
mkdir -p "$logs"
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_COMPILER="$cc" -DCMAKE_CXX_COMPILER="$cxx" >"$logs/configure.log" 2>&1
echo "configure exit=$?" | tee "$logs/status.txt"
ninja -C "$build" -k 0 >"$logs/build.log" 2>&1
echo "build exit=$?" | tee -a "$logs/status.txt"
(cd "$build" && ctest --output-on-failure --timeout 120 -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu)") >"$logs/ctest.log" 2>&1
echo "ctest exit=$?" | tee -a "$logs/status.txt"
