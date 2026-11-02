#!/usr/bin/env bash
# Ricompila in modo incrementale una build esistente e rilancia ctest (log in <build>/porting-logs/).
# Uso: tools/porting/rebuild.sh <build-dir>
set -u
build="${1:?build-dir}"; logs="$build/porting-logs"; mkdir -p "$logs"
cmake "$build" >"$logs/configure.log" 2>&1; echo "configure exit=$?" | tee "$logs/status.txt"
ninja -C "$build" -k 0 >"$logs/build.log" 2>&1; echo "build exit=$?" | tee -a "$logs/status.txt"
(cd "$build" && ctest --output-on-failure --timeout 120 -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu)") >"$logs/ctest.log" 2>&1
echo "ctest exit=$?" | tee -a "$logs/status.txt"
