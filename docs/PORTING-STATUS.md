# Stato del porting macOS (arm64) / Linux

Ultimo aggiornamento: 2 novembre 2026, **Fase 0 (baseline) completata**. Nessun sorgente, test o file CMake è stato modificato.
Branch: `port/macos-linux`, basato sul commit `297d321` (import iniziale; prima il progetto non era sotto git).

## Come riprodurre

```bash
# Linux (Docker, Ubuntu 24.04, GCC 14 / Clang 18); --platform linux/amd64 per x86-64 (emulato)
docker build -t sgn-linux:arm64 --platform linux/arm64 -f tools/porting/linux-baseline.Dockerfile tools/porting
docker run --rm --platform linux/arm64 -v "$PWD":/src -w /src sgn-linux:arm64 tools/porting/linux-baseline.sh gcc   build-gcc-aarch64
docker run --rm --platform linux/arm64 -v "$PWD":/src -w /src sgn-linux:arm64 tools/porting/linux-baseline.sh clang build-clang-aarch64
# macOS nativo (Apple Clang)
tools/porting/linux-baseline.sh apple build-appleclang-arm64
# causa radice degli artefatti non prodotti
python3 tools/porting/blocked_targets.py build-gcc-aarch64
```

Lo script esegue `cmake -G Ninja -DCMAKE_BUILD_TYPE=Debug`, `ninja -k 0` e `ctest --output-on-failure`; i log vanno in `<build>/porting-logs/`.

## Riepilogo per configurazione

| Configurazione | Compilatore | Comandi falliti | Oggetti compilati | Warning | Artefatti prodotti (lib+exe) | ctest |
|---|---|---|---|---|---|---|
| Linux aarch64 | GCC 14.2 | 20 | 289/295 | 96 | 104/242 | 7 ok / 21 ko |
| Linux aarch64 | Clang 18 | 20 | 289/295 | 0 | 104/242 | 7 ok / 21 ko |
| Linux x86-64 (emulato) | GCC 14.2 | 20 | 289/295 | 100 | 104/242 | 7 ok / 21 ko |
| Linux x86-64 (emulato) | Clang 18 | 20 | 289/295 | 0 | 104/242 | 7 ok / 21 ko |
| macOS arm64 | Apple Clang 21 | 27 | 287/295 | 5 | 143/242 | 7 ok / 21 ko |

- Su Linux le quattro configurazioni hanno **gli stessi** errori e gli stessi test.
- Fuori da Windows CMake registra solo **28 test su 256** (`add_test` in tutto il progetto) e 242 artefatti su 565 (341 librerie + 224 eseguibili). Il resto sta nel blocco `if(WIN32 AND SGN_BUILD_RUNTIME)`.
- L'output dei 7 test verdi è **identico byte per byte** su tutte e 5 le configurazioni. Attenzione: questi test stampano solo un riepilogo, non tracce numeriche. Non sono una prova di bit-esattezza; per quella servono i corpus oracle in `evidence/`.

## Correzioni ai "fatti già verificati" del CLAUDE.md

- I file `*_x64.asm` in `src/` sono **51**, non 52. Con `tests/source_viewport_test_seed.asm` il totale è 52.
- Nel C++ non c'è **nessun** `long double`. Le 136 occorrenze di "x87" sono commenti e nomi che documentano dove l'originale tiene un valore nello stack x87. Il C++ rappresenta quegli intermedi in **binary64** (vedi il commento in `src/vehicle.cpp:12`). Solo l'assembly usa davvero l'FPU x87.
- La correzione CMake precedente ha spostato nel blocco Windows anche dei `.cmake` che dicono di essere inclusi **dopo** quel blocco. Questo nasconde dichiarazioni portabili (vedi causa C).

## Cause degli errori (raggruppate)

### A. Larghezza dei tipi interi a 64 bit (LLP64 e LP64)

| | `std::uint64_t` | `std::size_t` | `328ull` |
|---|---|---|---|
| Windows x64 (LLP64) | `unsigned long long` | `unsigned long long` | `unsigned long long` |
| Linux 64 bit (LP64) | `unsigned long` | `unsigned long` | `unsigned long long` |
| macOS 64 bit (LP64) | `unsigned long long` | `unsigned long` | `unsigned long long` |

Su Windows i tre tipi coincidono; sulle altre piattaforme no, e **le coppie che divergono sono diverse su Linux e su macOS**:

- `src/model_resources.cpp:34,53,54`: `auto a = 328ull + …, b = std::uint64_t(…)` (fallisce su Linux). **Blocca 68 artefatti.**
- `src/track_contact.cpp:403`: `std::min(size_t, unsigned long long)` (fallisce su Linux e su macOS). **Blocca 65 artefatti.**
- `src/retail_world_material_loading.cpp:94`: `auto count = std::uint64_t(…), start = std::size_t(…)` (fallisce solo su macOS). Blocca 9 artefatti.

Tutte le occorrenze sono valori a 64 bit senza segno: renderli dello stesso tipo non cambia i valori calcolati.

### B. Header Windows in librerie portabili

- `src/persistence_file_service.cpp` (`retail_persistence`, fuori dal blocco Windows). Usa `CreateFileW`/`MoveFileExW`/`FindFirstFileW`, percorsi `wchar_t`, `GetACP`/`WideCharToMultiByte`. **Blocca 13 artefatti** (tutti i test `retail_frontend_*`).
  - Nella Fase 1 serve attenzione: `report_os_error(GetLastError())` passa **codici d'errore Win32 alla logica di gioco**. Su POSIX bisognerà tradurre `errno` nel codice Win32 equivalente, altrimenti il comportamento cambia. Su POSIX `path::value_type` è `char`, quindi anche le conversioni del percorso cambiano (verificato con una build di prova).
- `tests/persistence_host_tests.cpp` usa `windows.h` (symlink, attributi, `GetTickCount64`).

### C. Cablaggio CMake: sorgenti portabili aggiunti solo nel blocco Windows

| Simbolo mancante | Usato da (portabile) | Definito in | Dove viene aggiunto oggi |
|---|---|---|---|
| `host_load_timeline::*` | `src/assets.cpp` (`retail_assets`) | `src/host_load_timeline.cpp` (già con `#ifdef _WIN32`) | `cmake/host_texture_upscale.cmake`, dentro il blocco |
| `host_profile::*` | `src/source_allocation_bank.cpp` | `src/host_profiler.cpp` | target `host_profiler`, dentro il blocco |
| `DecodedTrackSplines` vtable, `resolve_ai_routes`, `resolve_spline` | test IA, `retail_ai_automatic` | `src/decoded_track_splines.cpp`, `src/spline_resolution.cpp` | `cmake/native_tick_splines.cmake` (richiede `race_session`) |
| `SourceAllocationBank::*`, `SourcePmdTrackView::collision_*` | `src/track_contact.cpp` | `source_allocation_bank`, `source_pmd_model` | `cmake/source_track_collision.cmake`, che va incluso *dopo* il blocco ma ora sta dentro |

Ci sono 125 `include(cmake/…)` dentro il blocco Windows (righe 690–921 di `CMakeLists.txt`):
- 83 richiedono davvero Windows (`FATAL_ERROR` o `enable_language(ASM_MASM)`);
- 4 si proteggono già da soli con `if(TARGET race_session)` e possono uscire dal blocco: `session_effect_resources`, `source_application_literals`, `source_track_collision`, `wide_3d`;
- 38 vanno esaminati uno per uno.

Nota: MSVC trova i simboli anche quando una libreria non dichiara le sue dipendenze, purché qualche altro target porti la libreria nella riga di link. GNU ld è sensibile all'ordine e lo fa emergere.

### D. Dipendenza architetturale: IA → spline → `race_session`

`retail_ai_automatic` → `track_spline_resolution` → `race_session` è un ciclo voluto tra librerie statiche (vedi `cmake/native_tick_splines.cmake`). Quindi la logica IA, che è portabile, non si collega senza `race_session`. Però:
- i sorgenti di `race_session` **non includono nessun header Windows**;
- il legame con Windows passa da `platform_audio` (XAudio2, `winmm`), che ha già un header pulito in stile pimpl (`include/sgn/platform_audio.hpp`), e dagli 8 file `.asm` aggiunti a `race_session`.

Rendere `race_session` compilabile fuori da Windows è il passo che sblocca più cose.

### E. libc++ (macOS): include transitivi

`std::sort` e `std::binary_search` senza `#include <algorithm>`: `tests/retail_time_trial_oracle.cpp:110,113`, `tests/oracle_corpus.cpp:11`. MSVC STL e libstdc++ lo includono indirettamente, libc++ no.

### F. Test non allineati ai sorgenti (probabilmente rotti anche su Windows)

- `contact_solver_oracle` (`tests/contact_sphere_cast_fixture.hpp:16`): la lambda accetta `std::optional<uint32_t>&`, ma i campi ora sono `ContactGeometryPointer`.
- `vehicle_presentation_frame_tests` (`tests/vehicle_presentation_source_image.hpp:32`, `vehicle_presentation_frame_state.hpp:83`): `static_assert(is_trivially_copyable)` su `SourceOwnedField`/`SourceOwnedArray`. Questi tipi contengono `SourceWorldBufferBinding`, che ha un `std::weak_ptr`, quindi non sono *trivially copyable* su nessuna implementazione.

Non vanno corretti per farli passare: **da confermare su Windows** (vedi in fondo).

### G. Assembly

- Il progetto dichiara solo `LANGUAGES CXX`. Fuori da Windows un `.asm` in un target viene **ignorato in silenzio** (non compare in `build.ninja`) e l'errore emerge solo al link.
- Oggi l'unico `.asm` fuori dal blocco Windows è `src/source_sprite_packet_x64.asm` (114 righe) in `retail_lighting` (`CMakeLists.txt:375`). Nessun eseguibile fuori da Windows lo collega ancora, quindi non dà ancora errore.
- Gli altri 50 sono in target solo-Windows. Il più piccolo ha 12 righe (`source_menu_option_fild_x64.asm`), il più grande 817 (`source_score_popup_update_x64.asm`). 8 sono collegati a `race_session`, 3 a `source_music_runtime`. L'elenco completo, ordinato per dimensione e con il target, verrà messo qui all'inizio della Fase 2.

### H. Dati mancanti

`data/retail` ed `evidence/` non ci sono. 15 dei 28 test registrati ricevono `data/retail/...` come argomento. Oggi `retail_vehicle_anchors_contracts` fallisce per questo motivo ("cannot open PMD"). Gli altri non vengono eseguiti perché il loro eseguibile non è stato costruito. Gli oracle (`*_oracle`) non sono registrati come test; leggono corpus da `evidence/`.

### I. Warning (in ordine, nessuno blocca)

- GCC: `-Wmisleading-indentation` 57, `-Wclass-memaccess` 35, `-Wrange-loop-construct` 3, `-Wdangling-reference` 1.
- Clang 18: 0.
- Apple Clang: 5 `-Wnontrivial-memcall`, tutti nel test di causa F.

## Numerica e piattaforma: cose già verificate

- `-ffp-contract=off` è presente in **tutte** le 295 unità di compilazione (controllato in `build.ninja` su Linux aarch64 e su macOS). È essenziale su arm64, dove l'FMA esiste sempre e il compilatore lo userebbe per contrarre `a*b+c`.
- `long double`: 80 bit su Linux x86-64, **128 bit (quad, emulato via software)** su Linux aarch64, 64 bit su macOS arm64. Il C++ non lo usa, quindi oggi non conta. Conterà per i sostituti C++ dell'assembly x87 (Fase 2).
- Codice x86-specifico in header "portabili":
  - `include/sgn/detail/pass_parallel.hpp` usa `_mm_getcsr`/`_mm_setcsr` per propagare lo stato FP (MXCSR) ai thread di lavoro. Su arm64 l'equivalente sono FPCR/FPSR.
  - `include/sgn/source_ring_x87.hpp` include `<intrin.h>`.
  - Entrambi oggi sono usati solo nel blocco Windows.

## Stato dei test (Linux, uguale su GCC/Clang e su x86-64/aarch64)

| Test | Esito | Motivo |
|---|---|---|
| vehicle_replay_contracts, qualification_timing, vehicle_ai_contracts, retail_spline_contracts, retail_level_contracts, retail_vehicle_strip_contracts, campaign_data_host_bounds | ✅ | — |
| retail_vehicle_anchors_contracts | ❌ | dati mancanti (`data/retail/meshdata/car1.PMD`) |
| pcm_wave_catalog, vehicle_contracts, core_contracts, platform_contracts, pmd_rig_assets, retail_vehicle_load_contracts, retail_level_selection_contracts, all_retail_assets | non eseguito | link: `host_load_timeline` (C); poi dati mancanti (tranne core_contracts e platform_contracts) |
| vehicle_ai_automatic_contracts | non eseguito | link: `DecodedTrackSplines` (C/D); poi dati mancanti |
| scene_resource_ownership, model_anchor_adapter_contracts, model_resource_ownership | non eseguito | `model_resources.cpp` (A); poi dati mancanti |
| retail_vehicle_storage_ownership, all_track_collision_data, track7_parallel_edge_witness | non eseguito | `track_contact.cpp` (A); poi dati mancanti |
| retail_frontend_{initialization,descriptors,clip,navigation_initialization}_contracts, persistence_host_contracts | non eseguito | `persistence_file_service.cpp` (B) |

Build di prova (worktree usa-e-getta, scartato) con A e C sbloccati alla buona e un finto `windows.h`: i test verdi passano da 7 a 9. Lo strato successivo di errori è fatto di simboli mancanti di tipo C e del porting vero di `persistence_file_service.cpp`. Non è emerso nessun nuovo tipo di problema.

## Blocchi ancora solo-Windows

D3D12 (`renderer`, `polygon_d3d12`, `material_d3d12`, `host_*_d3d12`, `gpu_world_d3d12`), XAudio2/DirectSound/winmm (`platform_audio*`, `source_music_*`), DirectInput e force feedback (`menu_directinput_*`, `source_force_feedback`), Win32 finestra/tempo (`main.cpp`, `source_host_*_win32`, `source_outer_counter_win32`), CRT nativa e numerica x87 (`source_native_crt`, `source_numeric_win64`, `source_viewport_win64`), 51 file MASM.

## Decisioni prese

1. Il progetto è stato messo sotto git (commit di base con i sorgenti originali) e il lavoro si svolge sul branch `port/macos-linux`. `.gitignore` esclude `cmake-build-*/`, `build*/`, `out/`, `.idea/`, `.DS_Store`.
2. La baseline Linux gira in Docker (Ubuntu 24.04: GCC 14, Clang 18), sia aarch64 nativo sia x86-64 emulato. Lo strumento sta in `tools/porting/` e non è una dipendenza del progetto.
3. La baseline include anche macOS arm64 nativo (Apple Clang 21), perché il lavoro gira sul Mac dell'utente.

## Ordine proposto per la Fase 1

1. A: allineare i tipi a 64 bit in 3 file. Sblocca circa 130 artefatti; nessun effetto su Windows, dove i tipi coincidono già.
2. E: aggiungere `#include <algorithm>` ai 2 test.
3. C: portare fuori dal blocco Windows `host_load_timeline.cpp`, `host_profiler`, `source_track_collision.cmake` e gli altri `.cmake` che si proteggono da soli, senza toccare il ramo MSVC.
4. B: strato `platform/` per i file (scrittura atomica, enumerazione, codici d'errore in stile Win32) e `persistence_file_service.cpp`.
5. D: separare `platform_audio` da `race_session` (backend nullo fuori da Windows fino alla Fase 3).

## Da verificare su Windows (non posso farlo io)

- Che `contact_solver_oracle` e `vehicle_presentation_frame_tests` **non compilino nemmeno con MSVC**. Se è così, sono test rimasti indietro e non problemi di porting.
- Prima della Fase 1, una baseline `ctest` su Windows, per poter confrontare ogni passo.
