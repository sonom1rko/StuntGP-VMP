#!/usr/bin/env bash
# Riepilogo di una o piu' build: comandi falliti, artefatti prodotti, test.
for b in "$@"; do
  L="$b/porting-logs"
  printf "%-26s failed=%-3s artefatti=%-8s %s\n" "$(basename "$b")" "$(grep -cE '^FAILED' "$L/build.log")" \
    "$(python3 "$(dirname "$0")/blocked_targets.py" "$b" | head -1 | grep -oE 'prodotti: [0-9]+' | grep -oE '[0-9]+')/$(python3 "$(dirname "$0")/blocked_targets.py" "$b" | head -1 | grep -oE 'totali: [0-9]+' | grep -oE '[0-9]+')" \
    "$(grep -E 'tests passed' "$L/ctest.log")"
done
