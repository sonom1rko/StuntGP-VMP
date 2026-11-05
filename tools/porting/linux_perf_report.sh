#!/usr/bin/env bash
# Plays the game once and writes everything needed to study its speed on this machine into one text
# file under reports/. Play a race for a minute or two, then close the game.
# Usage: tools/porting/linux_perf_report.sh [path to StuntGP]
# With the `perf` tool installed the report also says which functions take the CPU's time.
set -u
cd "$(dirname "$0")/../.."
game="${1:-build-release/StuntGP}"
[ -x "$game" ] || { echo "$game non trovato: compila prima il gioco" >&2; exit 1; }
mkdir -p reports
stamp=$(date +%Y%m%d-%H%M%S)
report="$PWD/reports/perf-$stamp.txt"
profile="$PWD/reports/perf-$stamp.profile"
section() { printf '\n===== %s =====\n' "$1"; }
{
  section "sistema"
  uname -srm
  grep -m1 'model name' /proc/cpuinfo
  echo "core: $(nproc)"
  echo "governor: $(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null || echo sconosciuto)"
  echo "sessione: ${XDG_SESSION_TYPE:-?} desktop: ${XDG_CURRENT_DESKTOP:-?} SDL_VIDEODRIVER: ${SDL_VIDEODRIVER:-(auto)}"
  section "pacchetti"
  command -v pacman >/dev/null && pacman -Q 2>/dev/null | grep -E '^(sdl3|mesa|vulkan-|nvidia|lib32-nvidia|linux |gcc |pipewire )'
  section "gpu e vulkan"
  if command -v vulkaninfo >/dev/null; then vulkaninfo --summary 2>/dev/null | sed -n '/Devices/,$p'; else echo "vulkaninfo assente"; fi
  section "build"
  grep -E '^CMAKE_(BUILD_TYPE|CXX_COMPILER|CXX_FLAGS_RELEASE):' "$(dirname "$game")/CMakeCache.txt" 2>/dev/null
  grep -q '^CMAKE_BUILD_TYPE:STRING=Release' "$(dirname "$game")/CMakeCache.txt" 2>/dev/null ||
    echo "ATTENZIONE: non è una build Release, il gioco è molto più lento"
  section "impostazioni grafiche"
  cat settings/stuntgp-new-graphics.cfg 2>/dev/null
  cat detail.cfg 2>/dev/null
} > "$report"

echo "Gioca una gara per uno o due minuti, poi chiudi il gioco."
started=$SECONDS
if command -v perf >/dev/null && perf record -o /dev/null -F 99 -- true >/dev/null 2>&1; then
  SGN_PROFILE="$profile" perf record -o "$profile.perf" -F 499 -g -- "$game" 2> "$profile.stderr"
else
  SGN_PROFILE="$profile" "$game" 2> "$profile.stderr"
fi
code=$?
{
  section "esecuzione"
  echo "durata: $((SECONDS - started)) s, uscita: $code"
  tail -n 20 "$profile.stderr"
  section "profilo del gioco: ultima finestra"
  cat "$profile" 2>/dev/null || echo "nessun profilo"
  section "profilo del gioco: tutte le finestre"
  cat "$profile.history" 2>/dev/null
  if [ -f "$profile.perf" ]; then
    section "perf: funzioni più pesanti"
    perf report -i "$profile.perf" --stdio --no-children --sort dso,symbol 2>/dev/null | grep -v '^#' | grep '%' | head -n 60
  fi
} >> "$report"
rm -f "$profile" "$profile.history" "$profile.stderr" "$profile.perf"
echo "Report pronto: $report"
