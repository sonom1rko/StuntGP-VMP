# Stato del porting macOS (arm64) / Linux

Ultimo aggiornamento: 2 novembre 2026, **Fase 1 in corso**. I passi 1.1–1.6 sono fatti; il passo D (`race_session` fuori da Windows) aspetta una decisione.
Branch: `port/macos-linux`. Commit di base `297d321` (sorgenti originali), baseline Fase 0 in `ab4fcd5`.

## Come riprodurre

```bash
# Linux (Docker, Ubuntu 24.04, GCC 14 / Clang 18); --platform linux/amd64 per x86-64 (emulato)
docker build -t sgn-linux:arm64 --platform linux/arm64 -f tools/porting/linux-baseline.Dockerfile tools/porting
docker run --rm --platform linux/arm64 -v "$PWD":/src -w /src sgn-linux:arm64 tools/porting/linux-baseline.sh gcc   build-gcc-aarch64
docker run --rm --platform linux/arm64 -v "$PWD":/src -w /src sgn-linux:arm64 tools/porting/linux-baseline.sh clang build-clang-aarch64
# macOS nativo (Apple Clang)
tools/porting/linux-baseline.sh apple build-appleclang-arm64
# ricompilazione incrementale + ctest, riepilogo, causa radice dei target bloccati
tools/porting/rebuild.sh build-appleclang-arm64
tools/porting/summary.sh build-appleclang-arm64
python3 tools/porting/blocked_targets.py build-appleclang-arm64
```

## Riepilogo per configurazione (build da zero)

| Configurazione | Fase | Comandi falliti | Oggetti compilati | Warning | Artefatti prodotti | ctest |
|---|---|---|---|---|---|---|
| Linux aarch64 GCC 14 | 0 | 20 | 289/295 | 96 | 104/242 | 7 ok, 21 ko |
| | **1** | **8** | **307/309** | 96 | **241/249** | **13 ok, 2 ko, 14 saltati (dati)** |
| Linux aarch64 Clang 18 | 0 | 20 | 289/295 | 0 | 104/242 | 7 ok, 21 ko |
| | **1** | **8** | **307/309** | 0 | **241/249** | **13 ok, 2 ko, 14 saltati** |
| Linux x86-64 GCC 14 | 0 | 20 | 289/295 | 100 | 104/242 | 7 ok, 21 ko |
| | **1** | **8** | **307/309** | 102¹ | **241/249** | **13 ok, 2 ko, 14 saltati** |
| Linux x86-64 Clang 18 | 0 | 20 | 289/295 | 0 | 104/242 | 7 ok, 21 ko |
| | **1** | **8** | **307/309** | 0 | **241/249** | **13 ok, 2 ko, 14 saltati** |
| macOS arm64 Apple Clang 21 | 0 | 27 | 287/295 | 5 | 143/242 | 7 ok, 21 ko |
| | **1** | **8** | **307/309** | 12¹ | **241/249** | **13 ok, 2 ko, 14 saltati** |

¹ Nessun nuovo warning del compilatore; le differenze vengono dal linker:
- GNU ld segnala rilocazioni accanto al simbolo `DecodedTrackSplines` mancante (punto D);
- ld64 dice `ignoring duplicate libraries` per il ciclo statico dichiarato in 1.5. È atteso: ld64 non ha bisogno della ripetizione che serve a GNU ld.

Ora le 5 configurazioni hanno **gli stessi** errori e gli stessi esiti dei test. "Saltati" = `Not Run (Disabled)` per `data/retail` mancante (vedi 1.6). Il totale passa da 28 a 29 test perché in 1.4 è stato aggiunto `persistence_source_transport_contracts`.

## Cosa è cambiato nella Fase 1 (un commit per passo)

| Passo | Commit | File | Perché | Effetto su Windows |
|---|---|---|---|---|
| 1.1 | `3d6e03c` | `src/model_resources.cpp`, `src/track_contact.cpp`, `src/retail_world_material_loading.cpp` | `std::uint64_t`, `std::size_t` e `unsigned long long` coincidono solo in LLP64 (vedi tabella sotto) | nessuno: su MSVC i tipi sono identici a prima |
| 1.2 | `ba8a0c9` | `tests/oracle_corpus.cpp`, `tests/retail_time_trial_oracle.cpp` | `#include <algorithm>` esplicito (libc++ non lo include per transitività) | nessuno |
| 1.3 | `0ef3fc6` | `cmake/portable_host_wiring.cmake`, `src/host_frame_trace_null.cpp`, `src/host_profiler.cpp` | sorgenti portabili che entrano nelle librerie portabili solo tramite il blocco Windows | il file `.cmake` fa `return()` se il blocco Windows è attivo; in `host_profiler.cpp` il ramo Windows è testualmente identico |
| 1.4 | `88b7585` | `include/sgn/platform/win32_error.hpp`, `src/platform/win32_error_posix.cpp`, `src/persistence_file_service.cpp`, `tests/persistence_host_tests.cpp`, nuovo `tests/persistence_source_transport_tests.cpp` | persistenza su POSIX | codice Win32 testualmente identico sotto `#ifdef _WIN32`; nel test cambiano solo le chiamate di preparazione |
| 1.5 | `7a83f98` | `cmake/portable_host_wiring.cmake` | cablaggio per il caricamento dei materiali | nessuno (stesso `return()`) |
| 1.6 | `82b8521` | `cmake/missing_data_tests.cmake` | regola 2: test che richiedono dati assenti → `DISABLED` | con i dati presenti nulla cambia |

Tabella dei tipi (motivo del passo 1.1):

| | `std::uint64_t` | `std::size_t` | `328ull` |
|---|---|---|---|
| Windows x64 (LLP64) | `unsigned long long` | `unsigned long long` | `unsigned long long` |
| Linux 64 bit (LP64) | `unsigned long` | `unsigned long` | `unsigned long long` |
| macOS 64 bit (LP64) | `unsigned long long` | `unsigned long` | `unsigned long long` |

### Dettagli sulla persistenza (1.4), la parte semanticamente delicata

`4699D7` (`source_crt_map_os_error_4699d7`, la ricostruzione di `_dosmaperr`) riceve **codici Win32** e li converte nell'`errno` della CRT emulata. Su POSIX quindi:

- Il nuovo strato `sgn::platform::win32_error_from_errno` traduce `errno` nel codice che la chiamata Win32 equivalente riporterebbe. `ENOENT` diventa `ERROR_PATH_NOT_FOUND` (3) perché i chiamanti sono operazioni su directory. L'unica scelta arbitraria è il caso `default`, che diventa `ERROR_IO_DEVICE` (1117).
- `source_card_used_bytes` riporta `ERROR_NO_MORE_FILES` (18) alla fine di **ogni** enumerazione riuscita, esattamente come `FindNextFileW`, e il sorgente lo riceve.
- La politica del nuovo host resta la stessa:
  - i symlink prendono il posto dei reparse point;
  - `CREATE_NEW` diventa `O_EXCL`;
  - `FlushFileBuffers` diventa `fsync`, oppure `F_FULLFSYNC` su macOS, perché lì `fsync` si ferma alla cache del disco;
  - `MoveFileExW(WRITE_THROUGH)` diventa `rename` + `fsync` della directory;
  - un file di destinazione in sola lettura **non** viene sostituito, come con `MoveFileExW`. `rename` da solo lo sostituirebbe, quindi controllo i bit di permesso e non uso `access()`, che con root dice sempre sì.
- `source_replay_native_path` su POSIX restituisce i byte del percorso nativo più NUL. Non c'è code page, quindi niente conversione con perdita.
- Il nuovo test `persistence_source_transport_contracts` verifica:
  - i codici 3, 183 e 18;
  - la somma delle dimensioni senza ricorsione;
  - il percorso nativo.

  Le attese sono i risultati dell'API Win32, quindi **lo stesso test controlla Windows** (vedi in fondo).
- Nel test `persistence_host_tests`, su POSIX la cartella temporanea è quella canonica. Su macOS `TMPDIR` sta sotto il symlink di sistema `/var → /private/var`, che la politica rifiuta giustamente come antenato.

## Cause aperte

### D. IA/spline → `race_session` (aspetta una decisione)

`retail_ai_automatic` → `track_spline_resolution` (`src/spline_resolution.cpp`) → `RaceSessionPlatform`. È un ciclo voluto, e `race_session` esiste solo su Windows. Blocca:
- `vehicle_ai_automatic_tests` e `_oracle`;
- `contact_rail_oracle`, `contact_ai_stunts_oracle`, `vehicle_tick_routes_oracle`;
- e, mascherato dal `DISABLED` per i dati, `vehicle_ai_automatic_contracts`.

Cosa ho verificato:
- `race_session` ha 59 sorgenti C++: **54 compilano già su Linux** (controllo sintattico GCC 14);
- i 5 che non compilano sono D3D12 (`source_renderer_bootstrap`, `source_renderer_reset`, `source_d3d12_device_production`), WinMM (`source_music_period_winmm`) e x87/`<intrin.h>` (`source_race_ring_render`);
- `race_session` include 10 `.asm` (52 funzioni `extern "C"`) e dipende da `platform_audio` (XAudio2).

Proposta: fuori da Windows `race_session` = i 54 sorgenti portabili + un'implementazione di `platform_audio` senza dispositivo.
- In quella implementazione `create_source_default_device` fallisce come `DirectSoundCreate` senza driver.
- Il gioco ha già il percorso ricostruito per questo caso (`source_cold_audio.cpp`, uscita `0x462146`), quindi entrerebbe nel **suo** ramo "senza audio" senza inventare nulla.
- I simboli dell'assembly restano mancanti fino alla Fase 2: un eseguibile che li usa non si collegherà ancora.

### F. Test rimasti indietro rispetto ai sorgenti (probabilmente rotti anche su Windows)

| Test | Dove | Perché non può passare con nessun compilatore |
|---|---|---|
| `contact_solver_oracle` (non compila) | `tests/contact_sphere_cast_fixture.hpp:16` | la lambda accetta `std::optional<uint32_t>&`, ma i campi sono `ContactGeometryPointer` |
| `vehicle_presentation_frame_tests` (non compila) | `tests/vehicle_presentation_source_image.hpp:32` | `static_assert(is_trivially_copyable)` su tipi che contengono `std::weak_ptr` |
| `retail_frontend_navigation_initialization_contracts` | test, riga 54 | si aspetta che `0x5ff3e7` venga rifiutato, ma `selection_time_scratch` copre `0x5FF3A8..0x5FF3E7` (`retail_frontend_state.hpp:469`) |
| `retail_frontend_initialization_contracts` | test, riga 306 | si aspetta che `0x5df414` venga rifiutato, ma appartiene a `background_text_5df414` (`retail_frontend_state.cpp:131`) |

Le ultime due le ho identificate compilando una copia del test con una stampa diagnostica. Il codice che decide è indipendente dalla piattaforma. Non le ho modificate (regola 2).

### G. Assembly (Fase 2)

Il primo simbolo assembly ora emerge al link: `world_frame_producer_tests` ha bisogno di `sgn_source_sprite_vertex_4346cd` e `sgn_source_sprite_cross_43462f` (`src/source_sprite_packet_x64.asm`, in `retail_lighting`). È il candidato naturale per fissare il metodo della Fase 2. Restano 50 altri `.asm`, tutti in target solo-Windows.

### Warning (in ordine, nessuno blocca)

- GCC: `-Wmisleading-indentation` 57, `-Wclass-memaccess` 35, `-Wrange-loop-construct` 3, `-Wdangling-reference` 1. Sono tutti in file che non ho toccato.
- Apple Clang: 5 `-Wnontrivial-memcall`, nel test F `vehicle_presentation_*`.
- Clang 18: 0.

Non li ho corretti in massa (regola 7: niente diff rumorosi su file non toccati).

## Numerica e piattaforma: cose già verificate

- Nel C++ non c'è nessun `long double`. Gli intermedi x87 dell'originale sono rappresentati in binary64 (`src/vehicle.cpp:12`); solo l'assembly usa l'FPU x87.
- `-ffp-contract=off` è presente in tutte le unità di compilazione. È essenziale su arm64, dove l'FMA esiste sempre.
- `long double` è a 80 bit su Linux x86-64, a 128 bit (software) su Linux aarch64, a 64 bit su macOS arm64. Conterà per i sostituti dell'assembly x87.
- `include/sgn/detail/pass_parallel.hpp` (MXCSR, `_mm_getcsr`) e `include/sgn/source_ring_x87.hpp` (`<intrin.h>`) sono specifici di x86. Oggi sono usati solo nel blocco Windows.

## Blocchi ancora solo-Windows

- D3D12 (`renderer`, `polygon_d3d12`, `material_d3d12`, `host_*_d3d12`, `gpu_world_d3d12`);
- XAudio2, DirectSound e WinMM (`platform_audio*`, `source_music_*`);
- DirectInput e force feedback;
- finestra e tempo Win32 (`main.cpp`, `source_host_*_win32`, `source_outer_counter_win32`);
- CRT nativa e numerica x87 (`source_native_crt`, `source_numeric_win64`, `source_viewport_win64`);
- `race_session` (punto D);
- 51 file MASM.

## Decisioni prese

1. Git: commit di base con i sorgenti originali, lavoro sul branch `port/macos-linux`.
2. Toolchain di riferimento: Docker Ubuntu 24.04 (GCC 14, Clang 18), aarch64 e x86-64, più macOS nativo.
3. **Il percorso Windows resta identico** in questi modi:
   - il cablaggio portabile sta in `cmake/portable_host_wiring.cmake`, che fa `return()` quando il blocco Windows runtime è attivo, così ordine dei sorgenti e righe di link MSVC non cambiano;
   - nel codice si usa l'idioma `#ifdef _WIN32 … #else … #endif` già presente nel repo (`host_load_timeline.cpp`), con il ramo Windows testualmente invariato.
4. Inizio dello strato `platform/` (`include/sgn/platform/`, `src/platform/`). Per ora contiene solo la traduzione `errno` → codice Win32.
5. Frame trace (diagnostica R34) senza DXGI fuori da Windows: ogni hook resta no-op, come l'header documenta quando non c'è una Session.
6. I test che richiedono dati assenti sono `DISABLED` e non esclusi, così restano visibili nel report.

## Da verificare su Windows (non posso farlo io)

```bat
cmake --build <build-windows> && ctest --test-dir <build-windows> --output-on-failure
```

- `persistence_source_transport_contracts` (nuovo): deve passare, perché conferma che i codici attesi (3, 183, 18) sono quelli dell'API Win32 reale.
- `persistence_host_contracts`: deve continuare a passare (il test ora usa helper per la preparazione).
- `contact_solver_oracle` e `vehicle_presentation_frame_tests` non dovrebbero compilare nemmeno con MSVC; `retail_frontend_initialization_contracts` e `retail_frontend_navigation_initialization_contracts` dovrebbero fallire anche lì.
- Il gioco `StuntGP_NEW` deve compilare e partire come prima.
