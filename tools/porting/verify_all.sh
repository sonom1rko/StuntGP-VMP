#!/usr/bin/env bash
# Rebuild + ctest of the five porting configurations (macOS on the host, Linux in the
# sgn-linux:arm64/amd64 images with the repo mounted at /src), then one line per build.
# One at a time: four parallel builds of the game's 320 sources starve Docker (47 minutes for 10% of
# the work). Progress goes to verify-progress.txt, one line per finished step, for anyone watching.
set -u
cd "$(dirname "$0")/../.."
progress=verify-progress.txt
: > "$progress"
note() { echo "$(date +%H:%M:%S) $*" >> "$progress"; }
note "appleclang-arm64 start"
tools/porting/rebuild.sh build-fase1d-appleclang-arm64 >/dev/null 2>&1
note "appleclang-arm64 end"
for c in gcc-aarch64:arm64 clang-aarch64:arm64 gcc-x86_64:amd64 clang-x86_64:amd64; do
  b=${c%%:*}; a=${c##*:}
  note "$b start"
  docker run --rm --platform linux/$a -v "$PWD":/src -w /src sgn-linux:$a tools/porting/rebuild.sh build-fase1d-$b >/dev/null 2>&1
  note "$b end"
done
for b in appleclang-arm64 gcc-aarch64 clang-aarch64 gcc-x86_64 clang-x86_64; do
  d=build-fase1d-$b
  failed_objs=$(grep '^FAILED:' $d/porting-logs/build.log | sed 's/.*dir\///' | tr '\n' ' ')
  failed_tests=$(grep -A20 'The following tests FAILED' $d/porting-logs/ctest.log | grep -- ' - ' | sed 's/.* - //; s/ (.*//' | tr '\n' ' ')
  portable=$(grep -c 'portable_contracts .*Passed' $d/porting-logs/ctest.log)
  echo "$(tools/porting/summary.sh $d 2>/dev/null | head -1) | portable ok=$portable | FAILED objs: $failed_objs| tests: $failed_tests"
done
