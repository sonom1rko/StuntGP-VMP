#!/usr/bin/env bash
# Fase 4: controllo di sintassi dei file Windows modificati, con MinGW-w64 nell'immagine Docker.
# Gli header D3D12/DXGI di MinGW sono incompleti (alcune costanti e operatori constexpr mancano),
# quindi un file Windows dà errori anche se è corretto per MSVC. Lo script confronta gli errori
# della copia di lavoro con quelli della versione in HEAD, header compresi (stessi messaggi, numeri
# di riga tolti):
# passa solo se la modifica non aggiunge errori. Non sostituisce la build MSVC né i test Windows.
# Uso (dalla radice): tools/porting/windows_syntax.sh src/polygon_d3d12.cpp [altri file]
set -u
cd "$(dirname "$0")/../.."
out=build-windows-syntax
rm -rf "$out/head" && mkdir -p "$out/head"
# HEAD's include/ and src/ as they are committed: the "before" side of the comparison.
git archive HEAD include src | tar -x -C "$out/head"
status=0
for f in "$@"; do
  docker run --rm --platform linux/arm64 -v "$PWD":/src -w /src sgn-linux:arm64 bash -c "
    flags='-std=c++23 -fsyntax-only -DNOMINMAX -DWIN32_LEAN_AND_MEAN'
    if [ -f $out/head/$f ]; then
      x86_64-w64-mingw32-g++-posix \$flags -I$out/head/include -I$out/head/src $out/head/$f 2>&1 | grep -E 'error' | sed -E 's/^[^:]*:[0-9]+:[0-9]+: //' | sort > $out/before.txt
    else
      : > $out/before.txt
    fi
    x86_64-w64-mingw32-g++-posix \$flags -Iinclude -Isrc $f 2>&1 | grep -E 'error' | sed -E 's/^[^:]*:[0-9]+:[0-9]+: //' | sort > $out/after.txt"
  new=$(comm -13 "$out/before.txt" "$out/after.txt")
  if [ -n "$new" ]; then
    echo "$f: NUOVI errori rispetto a HEAD:"; echo "$new"; status=1
  else
    echo "$f: nessun errore nuovo ($(wc -l < "$out/after.txt" | tr -d ' ') errori dovuti agli header MinGW, come in HEAD)"
  fi
done
exit $status
