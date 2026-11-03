# Stato del porting macOS (arm64) / Linux

Ultimo aggiornamento: 2 novembre 2026, **Fase 2: tutti i 51 file assembly hanno una forma C++ verificata**. Fuori da Windows ogni target portabile ora si costruisce: falliscono solo i 2 test rimasti indietro, che non compilano con nessun compilatore (378 artefatti su 380).

**51 file assembly su 51** hanno una forma C++ verificata contro l'`.asm`:
- 49 tradotti: `source_sprite_packet`, `source_world_lighting`, `source_vehicle_draw_graph`, `source_vehicle_strip_producer`, `source_race_scene_small_children`, `source_scene_crt_power` (con CORE-MATH), `source_vehicle_update_dispatch`, `source_impact_particle_update`, `source_race_hud_draw`, `source_race_ring_render`, `source_ring_x87` (un'unità x87 software), `source_vehicle_draw_presentation`, e le foglie del menu `source_menu_option_fild`, `source_catalog_draw`, `source_menu_widget_y`, `source_title_y`, `source_language_draw`, `source_camera_store`, `source_gameplay_scale`, `source_application_clock`, `source_arcade_score`, `source_select_team`, `source_records_draw`, `source_unlock_draw`, `source_campaign_score`, `source_bmp_splash`, `source_selection_draw`, `source_model_strength`, `source_core_race_demo`, `source_vehicle_bootstrap`, `source_native_crt_fpu`, `source_scene_uv`, `source_trail_packet_writer`, `source_race_config`, `source_menu_fill`, `source_race_view_stage`, `source_level_settings`, `source_replay_normalize`, `source_scene_lights`, `source_music_buffer_size`, `source_world_submission`, `source_modify`, `source_enter_name`, `source_cold_vehicle_state`, `source_numeric`, `source_texture_motion`, `source_audio_region`, `source_race_lifecycle`, `source_score_popup_update`. Fuori da Windows `race_session` non contiene più assembly;
- 2 già tradotti dal progetto (kernel R19), ora verificati: `source_part_vertices`, `source_track_vertices`.

Fase 1 completata (passi 1.1–1.7).
Branch: `port/macos-linux`. Commit di base `297d321` (sorgenti originali), baseline Fase 0 in `ab4fcd5`.

## Come riprodurre

Dalla Fase 3 serve SDL3 ≥ 3.4 (sul Mac: `brew install sdl3`). L'immagine Docker la compila dai sorgenti (3.4.18, archivio verificato con SHA-256). Senza SDL3 si può configurare con `-DSGN_WITH_SDL3=OFF`.

```bash
# Linux (Docker, Ubuntu 24.04, GCC 14 / Clang 18, SDL3 3.4.18); --platform linux/amd64 per x86-64 (emulato)
docker build -t sgn-linux:arm64 --platform linux/arm64 -f tools/porting/linux-baseline.Dockerfile tools/porting
docker run --rm --platform linux/arm64 -v "$PWD":/src -w /src sgn-linux:arm64 tools/porting/linux-baseline.sh gcc   build-gcc-aarch64
docker run --rm --platform linux/arm64 -v "$PWD":/src -w /src sgn-linux:arm64 tools/porting/linux-baseline.sh clang build-clang-aarch64
# macOS nativo (Apple Clang)
tools/porting/linux-baseline.sh apple build-appleclang-arm64
# ricompilazione incrementale + ctest, riepilogo, causa radice dei target bloccati
tools/porting/rebuild.sh build-appleclang-arm64
tools/porting/summary.sh build-appleclang-arm64
python3 tools/porting/blocked_targets.py build-appleclang-arm64
# le cinque configurazioni in parallelo (macOS + Linux GCC/Clang su arm64 e x86-64)
tools/porting/verify_all.sh
```

## Riepilogo per configurazione (build da zero)

| Configurazione | Fase | Comandi falliti | Oggetti compilati | Warning | Artefatti prodotti | ctest |
|---|---|---|---|---|---|---|
| Linux aarch64 GCC 14 | 0 | 20 | 289/295 | 96 | 104/242 | 7 ok, 21 ko |
| | 1 | 9 | 342/344 | 102¹ | 257/266 | 15 ok, 3 ko, 1 non eseguito, 14 saltati |
| | **2.4** | **2** | — | 102¹ | **278/280** | **20 ok, 3 ko, 14 saltati (dati)** |
| Linux aarch64 Clang 18 | 0 | 20 | 289/295 | 0 | 104/242 | 7 ok, 21 ko |
| | **2.4** | **2** | — | — | **278/280** | **uguale** |
| Linux x86-64 GCC 14 | 0 | 20 | 289/295 | 100 | 104/242 | 7 ok, 21 ko |
| | **2.4** | **2** | — | — | **278/280** | **uguale** |
| macOS arm64 Apple Clang 21 | 0 | 27 | 287/295 | 5 | 143/242 | 7 ok, 21 ko |
| | **2.4** | **2** | — | — | **278/280** | **uguale** |

I numeri della Fase 2.4 vengono da build incrementali; i warning sono quelli dei test esistenti. I 3 test rossi sono quelli rimasti indietro rispetto ai sorgenti (causa F); i 2 comandi falliti sono la compilazione di altri due test dello stesso tipo.

¹ Nessun warning nei file scritti per il porting. Le differenze rispetto alla Fase 0 vengono da:
- codice esistente compilato ora per la prima volta fuori da Windows: 4 `-Wmissing-field-initializers` in `src/source_script_path_formatter.cpp` e i warning dei test che ora arrivano a compilare;
- ld64, che dice `ignoring duplicate libraries` per i cicli statici voluti (materiali, 1.5; spline/IA, 1.7). È atteso: ld64 non ha bisogno della ripetizione che serve a GNU ld.

Le 5 configurazioni hanno **gli stessi** errori e gli stessi esiti dei test. I test registrati passano da 28 a 33:
- 2 nuovi scritti per il porting (`persistence_source_transport_contracts`, `platform_audio_null_contracts`);
- 3 esistenti che ora si costruiscono anche fuori da Windows (`source_boot_config_receiving`, `source_frontend_resource_memory_receiving`, `source_audio_enumeration_receiving`).

"Saltati" = `Not Run (Disabled)` per `data/retail` mancante (vedi 1.6). "Non eseguito" = `platform_audio_null_contracts`, che aspetta l'assembly (vedi punto D).

## Cosa è cambiato nella Fase 1 (un commit per passo)

| Passo | Commit | File | Perché | Effetto su Windows |
|---|---|---|---|---|
| 1.1 | `3d6e03c` | `src/model_resources.cpp`, `src/track_contact.cpp`, `src/retail_world_material_loading.cpp` | `std::uint64_t`, `std::size_t` e `unsigned long long` coincidono solo in LLP64 (vedi tabella sotto) | nessuno: su MSVC i tipi sono identici a prima |
| 1.2 | `ba8a0c9` | `tests/oracle_corpus.cpp`, `tests/retail_time_trial_oracle.cpp` | `#include <algorithm>` esplicito (libc++ non lo include per transitività) | nessuno |
| 1.3 | `0ef3fc6` | `cmake/portable_host_wiring.cmake`, `src/host_frame_trace_null.cpp`, `src/host_profiler.cpp` | sorgenti portabili che entrano nelle librerie portabili solo tramite il blocco Windows | il file `.cmake` fa `return()` se il blocco Windows è attivo; in `host_profiler.cpp` il ramo Windows è testualmente identico |
| 1.4 | `88b7585` | `include/sgn/platform/win32_error.hpp`, `src/platform/win32_error_posix.cpp`, `src/persistence_file_service.cpp`, `tests/persistence_host_tests.cpp`, nuovo `tests/persistence_source_transport_tests.cpp` | persistenza su POSIX | codice Win32 testualmente identico sotto `#ifdef _WIN32`; nel test cambiano solo le chiamate di preparazione |
| 1.5 | `7a83f98` | `cmake/portable_host_wiring.cmake` | cablaggio per il caricamento dei materiali | nessuno (stesso `return()`) |
| 1.6 | `82b8521` | `cmake/missing_data_tests.cmake` | regola 2: test che richiedono dati assenti → `DISABLED` | con i dati presenti nulla cambia |
| 1.7 | `48aa4f3` | `src/platform_audio_null.cpp`, `src/window_input_owner_unavailable.cpp`, `src/source_music_period_unavailable.cpp`, `tests/platform_audio_null_tests.cpp`, `cmake/portable_host_wiring.cmake` | punto D: `race_session` fuori da Windows | nessuno: file usati solo fuori dal blocco Windows runtime |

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

## Fase 2: assembly → C++ portabile

### Metodo (fissato con il primo file)

1. **Un solo interruttore**, `SGN_SOURCE_X64_ASM` (`cmake/source_x87_portable.cmake`). È `ON` solo con MSVC x64 su Windows: lì si usa l'assembly e il target resta identico. Altrove si usa la traduzione C++, che esporta gli stessi simboli `extern "C"`. L'assembly non viene cancellato.
2. **Traduzione 1:1.** Si usano gli stessi offset di byte (letture via `memcpy`), lo stesso ordine delle operazioni e degli arrotondamenti, le stesse scritture. Ogni riga commenta l'istruzione x87 che riproduce, e le scritture assenti (es. la W non scritta) restano assenti.
3. **Premessa numerica, verificata nel sorgente.** L'unico scrittore del control word in gioco è `429510` (`_controlfp(_PC_53)` + `_RC_NEAR`), che coincide con il default dei thread Windows x64; l'altro è il ripristino in `source_viewport_win64`. Con la precisione a 53 bit:
   - ogni `fadd`/`fsub`/`fmul`/`fdiv`/`fsqrt` su operandi `float` arrotonda come l'operazione binary64 IEEE;
   - `fstp DWORD` arrotonda come la conversione a binary32.

   Quindi un `double` C++ con `-ffp-contract=off` è **bit-esatto per ogni risultato non NaN**: non serve un `float80` software per questi file.
4. **NaN.** Un NaN *generato* (es. `inf*0`) è NaN su tutte le piattaforme, ma il segno e il payload dipendono dall'host: l'indefinito x87 è `0xFFC00000`, il NaN di default AArch64 è `0x7FC00000`. Il test conta questi casi a parte (vedi decisione B sotto).
5. **Test differenziale per ogni file.** L'oracolo `tests/support/x87_asm_interpreter.hpp` esegue **il testo `.asm` reale**, istruzione per istruzione, sulla memoria vera. Il confronto quindi non è con una seconda lettura dell'assembly. Un'istruzione non implementata ferma il test. Su Windows x64 lo stesso test confronta anche con l'assembly eseguito davvero.
6. **Il test va a sua volta verificato con mutazioni.** Introduco errori plausibili (riassociazioni, `>=` al posto di `>`, arrotondamenti in più o in meno, offset e costanti sbagliati), controllo che il test li rilevi, poi ripristino il file. Ogni mutazione non rilevata va spiegata: o è **equivalente** (dimostrato), o rivela un buco negli input, che va chiuso. È così che sono nate:
   - la famiglia **"cancellazione"** (mantisse 1/1,5, esponenti a 60 bit di distanza). Con input casuali una somma riassociata appare solo circa una volta su 2²⁹ dopo l'arrotondamento a binary32;
   - la famiglia **"confine"**: le costanti dei rami e i loro vicini a 1 ulp, più 0, ±1, ±∞ e NaN;
   - i **casi diretti di uguaglianza**, per i confronti in cui solo `==` distingue `>` da `>=`.
7. **Un solo NaN negli input**, quello che l'host genera per `inf−inf`. Quando due NaN diversi si incontrano, quale si propaga dipende dall'hardware **e dall'ordine degli operandi che il compilatore sceglie** per le operazioni commutative (GCC x86-64 li scambia). Il segno del NaN arriva fino agli **interi** derivati, come le maschere di clipping fatte di bit di segno. Su x86 quel NaN è `0xFFC00000`, cioè l'indefinito x87, quindi il confronto su Windows con l'assembly reale è esatto anche con i NaN.
8. **Riuso prima di tradurre.** Se il progetto ha già una forma C++ (per es. i kernel R19 di `include/sgn/detail/world_vertex_kernels.hpp`, con l'`.asm` tenuto come riferimento `SGN_WORLD_X87_REFERENCE`), non scrivo un duplicato: verifico la forma esistente contro l'assembly.

### File portati

| # | File | Commit | Funzioni | Verifica |
|---|---|---|---|---|
| 2.1 | `source_sprite_packet_x64.asm` (114 righe) | `cb0ce99`, `e2ce934` | `43462F` (prodotto vettoriale), `4346CD..4347B4` (vertice sprite) | 500.000 confronti bit a bit con l'interprete, identici su macOS arm64, Linux arm64 e x86-64; 79.716 casi NaN contati a parte. Le mutazioni (5 riassociazioni, operandi invertiti, arrotondamento mancante o in più, offset sbagliato) vengono tutte rilevate. **Da eseguire su Windows** per il confronto con l'assembly reale. |
| 2.2→2.3 | `source_part_vertices_x64.asm` (143), `source_track_vertices_x64.asm` (146) | `0d305a7` | Già sostituiti nella build normale dai kernel R19 (`world_vertex_kernels.hpp`); la mia traduzione 2.2 era un duplicato ed è stata rimossa | `world_vertex_kernels_x87_contracts`: 1.680.000 confronti dei kernel esistenti (anche `light_dot`/`ftol`/`point`) con i tre `.asm`, identici su macOS, Linux arm64 e x86-64 |
| 2.3 | `source_world_lighting_x64.asm` (579 righe, 11 procedure) | `0d305a7` | Le 8 procedure ancora in assembly nella build normale: `42D9E7`, `44FB00`, `44EB8F`, `44EFD0`, `42B406`, `42B462`, `42B499`, `42D88F`. `dot`/`ftol`/`point` sono già in C++ (R19) | 1.561.080 confronti di intere immagini di memoria + valori di ritorno, casi diretti di uguaglianza. 14 mutazioni: 12 rilevate, 2 equivalenti (`strength>=1` contro `>1`: con `==1` entrambe usano 1,0; clamp del blend: il valore arrotondato è già `1.0f`) |
| 2.4 | (nessun `.asm`) | `f5adedf` | `source_world_frame_consumers` e le sue dipendenze collegate fuori da Windows. `pass_parallel.hpp`: lo stato FP passa ai thread con MXCSR su x86 (istruzioni identiche a prima) e con `<cfenv>` (FPCR/FPSR) su arm64. `_dupenv_s` sostituito fuori da Windows in `gpu_world_mode`, `gpu_world_track` e `host_wide_layout` | `pass_parallel_fp_contracts`: `FE_UPWARD` nel chiamante, divisione per zero solo nelle bande dei worker; passa su x86-64 e arm64. `world_frame_producer_tests` si costruisce (richiede dati) |
| 2.5 | `source_vehicle_draw_graph_x64.asm` (120 righe) | `24546b3`, `fbc562c` | `42B580` (livello di dettaglio, soglie e confronti senza segno), `41C44C` (posa dell'ombra). Collegato a `race_session` fuori da Windows | 480.225 confronti; casi "a cavallo" delle soglie trovati con una ricerca binary64 esatta. Mutazioni: 9 rilevate, 2 equivalenti |
| 2.6 | `source_vehicle_strip_producer_x64.asm` (206 righe) | `53e6e51` | 8 procedure delle scie; i byte di stato restituiti (AH) riproducono C0/C2/C3 e TOP. Collegato a `race_session` | 2.640.006 confronti, identici su macOS e Linux arm64/x86-64; casi diretti costruiti analiticamente. Mutazioni: 9 rilevate; **1 non rilevata**: riassociazione della somma di quadrati nella normalizzazione, perché 1 ulp della somma non raggiunge le uscite `float` senza input costruiti, che non ho trovato. Verificata solo per lettura |
| 2.7 | `source_race_scene_small_children_x64.asm` (112 righe) | `efaf471` | Ambiente, cattura degli argomenti della POW (TBYTE esatti; control word `0x027F`, status word TOP 6), reciproco, raster gamma, curve. I valori a 80 bit trasportano sempre valori binary64: niente `float80` | 1.680.012 confronti; casi diretti sui limiti e casi "a cavallo" di un intero. Mutazioni: 7 rilevate, 2 equivalenti |
| 2.8 | `source_scene_crt_power_x64.asm` (184 righe) | `59d3062` | POW `462BB0` ramo per ramo con gli stessi codici e siti; nucleo `fyl2x`/`f2xm1`/`fscale` → `cr_pow` (decisione A). Il record della chiamata è ora un tipo condiviso (`detail/source_scene_power_run.hpp`). Solo senza MASM | 68.825 record dei rami non trascendenti identici all'assembly interpretato; 49.043 record del nucleo verificati contro `cr_pow`. Mutazioni: 8 su 8 rilevate. **Non verificabile su Windows**: CORE-MATH non compila con MSVC, quindi lì manca il confronto con la `pow` x87 reale (servirebbe clang-cl) |
| 2.9 | `source_vehicle_update_dispatch_x64.asm` (236 righe) | `a133a82` | 6 procedure (frizione, velocità ruote, ausiliario, confronto assoluto, ambience, posa). 4 sono esportate ma non usate dal C++: tradotte comunque. Collegato a `race_session` | 1.080.070 confronti. Mutazioni: 10 rilevate, 2 equivalenti, 1 **senza differenze osservabili** in una ricerca esaustiva su tutti i `float` positivi di `shift` (`1/(s·60)` contro `1/s/60`) |
| 2.10 | `source_impact_particle_update_x64.asm` (255 righe) | `923048c` | 7 procedure delle particelle d'impatto, compreso il generatore casuale `463289`. `ProjectionOwners` spostato in `detail/source_impact_projection.hpp`. Collegato a `race_session` | 1.080.036 confronti; terne `float` costruite perché la somma di quadrati arrotondi esattamente al limite della gravità. Mutazioni: 7 rilevate, 2 equivalenti, 1 senza differenze osservabili su 2·10⁹ campioni (riassociazione di `screen_x`) |
| 2.11 | `source_race_hud_draw_x64.asm` (350 righe) | `923fa55` | 12 procedure dell'HUD di gara: layout (clamp a 100), spostamento (clamp a ±128, 7 elementi del `RaceHudLayout` scelto), rapporto, fase e volume dell'energia, barra dell'energia, avvisi. `EnergyRatioArguments` spostato in `detail/source_race_hud_arguments.hpp`. Collegato a `race_session` | 1.680.632 confronti. Il test ha trovato un mio errore: con energia NaN l'assembly restituisce 0, perché `TEST AH,40h` vede C3 anche quando il confronto non è ordinato. Mutazioni: 23 rilevate, 6 equivalenti (uguaglianze con la costante del clamp, scalature per potenze di 2 o spostamenti esatti di 1,5, che commutano con l'arrotondamento, e un'addizione commutativa). La riassociazione `fattore·v·0,01` all'inizio non veniva rilevata; ora la rileva grazie a 6 casi diretti da una ricerca binary64 esatta |
| 2.12 | `source_ring_x87_x64.asm` (373 righe) | `e898c3f` | Non è una funzione di gioco: sono 28 "foglie" da un'istruzione x87 ciascuna, che `RingX87` (in `source_ring_x87.hpp`) esegue **sull'FPU reale**. Lo stack x87 resta nell'hardware tra una chiamata e l'altra ed è condiviso da tutti i `RingX87` del thread (`screen_trail` lascia un valore sullo stack mentre `copy_screen` → `clip` usa un altro `RingX87`). Senza MASM le foglie lavorano su **un'unità x87 software per thread**: 8 registri binary64 (premessa PC53), TOP, tag, CW, C0/C2/C3, errori di stack mascherati (indefinito), regole NaN x87 (indefinito `0xFFF8…` per le operazioni non valide, vince il significando maggiore). Non modellati: i flag di eccezione accumulati e C1, che nessun chiamante legge (testano solo C0/C3). Nuovo confine: un CW con precisione diversa da 53 bit o con eccezioni smascherate ferma il processo. `capture`/`restore`/`step` (immagini `FNSAVE`, senza chiamanti) non sono forniti. `source_ring_x87.hpp`: `<intrin.h>` e `__debugbreak` solo con MSVC | 72.000 sequenze casuali sempre valide (1,9 milioni di operazioni, compreso lo schema `ftol` con tutti e 4 gli RC) confrontate con l'`.asm` interpretato su una **sessione persistente**: risultato **e stack intero** dopo ogni operazione. Casi diretti, presi dal manuale Intel, per overflow e underflow di stack, FXCH con registri vuoti, NaN segnalanti e coppie di NaN. NaN con payload diverso: 9.456 su arm64 (il NaN di default AArch64 contro l'indefinito x87, decisione B), 8 su x86-64 (SSE propaga il primo operando, l'x87 il significando maggiore). Mutazioni: 30, di cui 27 rilevate e 3 equivalenti. Due mutazioni scoperte dal test avevano mostrato un buco (FXCH con ST(0) vuoto): ora c'è il caso diretto |
| 2.13 | `source_race_ring_render_x64.asm` (192 righe) | `e898c3f` | 8 procedure delle scie ad anello (test di zero e di profondità, prodotti, alpha, punto nel mondo `41E792`, testa sullo schermo `41EE41`). Gli argomenti sono ora un tipo condiviso (`detail/source_ring_arguments.hpp`). `source_race_ring_render.cpp` collegato a `race_session`, e `source_ring_transport` costruito anche fuori da Windows | 1.920.330 confronti. Mutazioni: 19 rilevate, 4 equivalenti (`!(z<=1)` dopo che il NaN è già escluso; prodotto di due `float` esatto in binary64; stesso valore ricaricato; addizione commutativa) |
| 2.14 | `source_vehicle_draw_presentation_x64.asm` (634 righe) | `2943fab` | 13 procedure della presentazione dei veicoli: normalizzazione `44ED40`, sterzo `44F800` (tabella seno/coseno), prodotto di matrici `44EFD0`, prodotto vettoriale `413B60`, segmenti `413E60`, ancore, proiezione `415190`, alpha di velocità/lancio/distanza, bagliore `415521`. Quest'ultimo restituisce le due control word del suo `ftol`: con la premessa vale `0x027F0E7F`. `source_vehicle_draw_presentation.cpp` collegato a `race_session` | 1.350.028 confronti. Un errore trovato rileggendo, prima del test: l'ordine della somma dei quadrati in `44ED40` (lì X è in cima allo stack, al contrario di `4153DF`/`415535`). 749 NaN con segno diverso, tutti in `segment world`: Clang trasforma `(−a)·b` in `−(a·b)` (`FNMUL` su arm64), che è identico per ogni valore non NaN e inverte solo il segno di un NaN (decisione B, annotato nel codice). Mutazioni: 38, di cui 32 rilevate, 4 equivalenti (uguaglianze con la costante del clamp, arrotondamento a `1.0f`) e 2 **senza differenze osservabili** in 1,5·10¹⁰ campioni ciascuna (ordine della somma dei quadrati in `44ED40` e in `415535`). 2 delle 32 erano sfuggite al primo test e ora sono rilevate grazie a casi diretti da una ricerca binary64 esatta (`FISTP` sul valore non arrotondato, associazione di `T·0,01 + 2g`) |
| 2.15 | `source_menu_option_fild` (12 righe), `source_catalog_draw` (17), `source_menu_widget_y` (18), `source_title_y` (22), `source_language_draw` (29) | `c588de8` | Cinque foglie del menu, tradotte 1:1. Le ultime tre usano `fsin`/`fcos` → `x87_sin`/`x87_cos` (`detail/x87_transcendental.hpp`): CORE-MATH dentro il dominio x87; fuori dal dominio si riproducono le regole x87 (con `\|x\| ≥ 2⁶³` l'operando resta invariato, ∞ dà l'indefinito, un NaN si propaga). Come `crt_power`, queste tre si costruiscono solo senza MASM. **Non ancora collegate:** i loro chiamanti includono `polygon_submission.hpp` → `polygon_device_context.hpp` → `polygon_d3d12.hpp` (vedi "Menu e D3D12" sotto) | 360.000 confronti per file. L'interprete esegue `FSIN`/`FCOS` con la stessa `cr_sin`/`cr_cos` e applica da sé le regole x87 sul dominio, quindi tutto il resto è confrontato bit a bit, compreso un caso costruito con angolo esattamente 2⁶³ e 2⁶². Mutazioni: 21 (17 nei `.cpp`, 4 in `x87_transcendental.hpp`), 19 rilevate, 2 equivalenti (`int32`→`float` arrotonda una sola volta per entrambe le strade; i NaN che arrivano a `x87_sin` sono già quiet) |
| 2.16 | `source_camera_store` (12 righe), `source_gameplay_scale` (17), `source_application_clock` (19), `source_arcade_score` (28), `source_select_team` (31), `source_records_draw` (37) | `13a1257` | Sei foglie del menu e dell'applicazione, tradotte 1:1. `source_records_draw` usa `fsin` (→ `x87_sin`, solo senza MASM). `source_application_clock` restituisce il `float` in `XMM0`: l'interprete ora gestisce `MOVSS XMM0`. `source_camera_store` è dichiarato anche da `source_race_scene_small_children.cpp`, già nel `race_session` portabile: ora il simbolo esiste anche lì. Come per 2.15, i chiamanti del menu restano bloccati da `polygon_d3d12.hpp` | Da 400.000 a 1.080.000 confronti per file. Mutazioni: 20, di cui 17 rilevate e 3 equivalenti (`int32·28·0,5 = int32·14` esatto; `a·255` esatto e mai uguale a 2⁶³ perché 255 è dispari; addizione commutativa). In `45955F` lo scambio `top−scroll` → `−(scroll−top)` cambia il segno di uno zero: per vederlo ho costruito input esatti in cui le due quantità coincidono dopo gli arrotondamenti |
| 2.17 | `source_unlock_draw` (47 righe), `source_campaign_score` (49), `source_bmp_splash` (42), `source_selection_draw` (54) | `e7a96a0` | Quattro file del menu, tradotti 1:1. `source_bmp_splash` (la procedura con `fsin` e quella senza) e `source_selection_draw` si costruiscono solo senza MASM. Quindi `sgn_bmp_splash_fraction_45b669`, che non usa trascendenti, su Windows non ha il confronto con l'assembly reale. In `45B669` il `FILD DWORD` ricarica i 32 bit bassi del `FISTP QWORD` **con segno**: c'è un caso diretto intorno a 2³¹ e 2³². Driver di test comune: `tests/support/x87_word_leaf.hpp`. Come per 2.15, i chiamanti del menu restano bloccati da `polygon_d3d12.hpp` | Da 720.000 a 1.440.000 confronti per file. Mutazioni: 26, di cui 22 rilevate e 4 equivalenti (commutatività; uno `+0.0` che non può incontrare `−0`; `half = 348` irraggiungibile; la riassociazione dell'altezza in `45E006` confrontata su **tutti** i 2³² numeri di righe senza differenze, quindi equivalente sull'intero dominio). 2 delle 22 erano sfuggite al primo test: riassociazioni della selezione, ora con casi diretti da ricerche esatte con `cr_sin` (una su tutte le fasi `float` in (0, 0,5)) |
| 2.18 | `source_model_strength` (13), `source_core_race_demo` (29), `source_vehicle_bootstrap` (32), `source_native_crt_fpu` (40), `source_scene_uv` (52), `source_trail_packet_writer` (53) | `2633997` | Sei foglie, tradotte 1:1. `464188` è la sonda FDIV del CRT (Pentium): `n − (n/d)·d` in binary64. `464176` imposta PC53 e `FNCLEX`: senza x87 non ha nulla da fare, e il test verifica che sull'interprete lasci invariata la CW 0x027F. In `4310A0` il ciclo `FPREM` termina con il resto troncato esatto, cioè `std::fmod`. L'interprete ora modella `FPREM`, mettendo i bit del quoziente in C0/C3/C1. `SourceTrailBillboardInputs` è stato spostato in `detail/source_trail_arguments.hpp`. Tre dei quattro file chiamanti (`source_model_resource_preparation`, `source_vehicle_bootstrap`, `source_trail_packet_writer`) compilano già su macOS, ma i loro target sono ancora nel blocco Windows (vedi "Cablaggio dei chiamanti") | Da 2 (sonda senza input) a 1.800.000 confronti per file. Mutazioni: 24, di cui 16 rilevate e 8 equivalenti, ognuna dimostrata: prodotto di due `float` esatto; somma di due `float` multipla di 2⁻¹⁴⁹, quindi mai arrotondata a uno zero; funzione senza input; le soglie binary64 0,001/0,999 non sono mai uguali alla parte frazionaria di un `float`; i due rami di `4310A0` si escludono; `m − ⌊m⌋` è esatto per `m ≥ 0` |
| 2.19 | `source_race_config` (69), `source_menu_fill` (72), `source_race_view_stage` (73), `source_level_settings` (75), `source_replay_normalize` (75) | `25b237d` | Cinque file, tradotti 1:1. `40A1D0` è la curva motore su 128 punti: il massimo corrente della curva resta nel registro e non viene mai scritto (non influisce su nessuna uscita), mentre il confronto con `scale` usa la potenza già arrotondata a `float`. `42CCEC`/`42CECC` hanno un'ammissione `FXSAVE` sullo stato x87; senza MASM leggono l'unità software di `RingX87` (2.12), quindi una sequenza `RingX87` lasciata a metà provoca il rifiuto, come su Windows. `43B470` è stato confrontato su **tutti** i 2²⁴ vettori di byte con segno, identici (circa 4 minuti su macOS); in ctest gira un campione, mentre `--all` li prova tutti. Interprete: frame portato a 8 KiB, perché con quello di 1 KiB una procedura con `sub rsp,552` scriveva fuori dal frame (nei file precedenti lo stack arriva al massimo a 136 byte, quindi nessun risultato precedente è toccato); `.const` dopo il codice, `JL`/`JLE`/`JG`/`JGE`, `MOVSX`, `FXSAVE` | Da 378.000 a 1.053.200 confronti in ctest (16.777.216 per `43B470` con `--all`). Mutazioni: 27, di cui 21 rilevate, 5 equivalenti (scalatura per 128 esatta; massimo corrente non osservabile; clamp a 1; arrotondamento a `1.0f`; quadrati di `int8` esatti) e 1 con lo stesso risultato solo per coincidenza (un NaN convertito a intero, comportamento indefinito in C++, dà DWORD basso 0 sia su ARM64 sia su x86-64, come l'asm). 3 delle 21 erano sfuggite al primo test: `scale = −0` con potenza che arrotonda a `+0`; un NaN segnalante nelle copie grezze, per cui ora il test confronta quelle parole in modo stretto; TOP ≠ 0 a stack vuoto, controllato rispetto alla lettura dell'asm perché l'interprete non costruisce quello stato |
| 2.20 | `source_scene_lights` (87), `source_music_buffer_size` (91), `source_world_submission` (132), `source_enter_name` (139), `source_modify` (142) | `32d34fb` | Cinque file, tradotti 1:1. `source_music_buffer_size.cpp`, fuori da `_M_X64`, **lanciava un'eccezione a runtime** ("requires the recovered x87 arithmetic"): ora con `_M_X64 \|\| !_WIN32` usa la forma C++, e Windows x64 resta invariato. In `45FE6D` l'aritmetica intera ha avvolgimento a 32 bit e gli shift per `CL` usano i 5 bit bassi, come x86; la divisione per 1000 con `0x10624DD3` e `>>38` è stata verificata esatta su **tutti** i `uint32`. `43D8F0` si appoggia al fatto che `FLD` dopo `FCOMPP` non cambia C0 (Intel lo dichiara "indefinito", in pratica resta invariato). `source_enter_name` contiene `fsin`, quindi si costruisce solo senza MASM. Interprete: `MUL r/m32`, shift per `CL`, `FCOMPP` | Da 800.000 a 2.520.158 confronti per file. Mutazioni: 35, di cui 28 rilevate e 7 equivalenti, ognuna dimostrata. Una riassociazione in `454A5F` è equivalente su **tutto** il dominio: 4.278.190.080 fasi `float` finite controllate. Casi costruiti esattamente: capacità del buffer uguale al minore tra `R/(1000/P)` e `R·P/1000` (che differiscono di 1, con `M` risolto modulo 2³²); uguaglianza dopo avvolgimento; `quarter_period` sovrapposto a `period` (`45FEFD` rilegge il periodo dopo aver scritto il quarto); riassociazioni delle espressioni 6 e 7 di `source_modify` |
| 2.21 | `source_cold_vehicle_state` (146), `source_numeric` (171), `source_texture_motion` (227) | `4d81c1a` | Tre file, tradotti 1:1. `40A160` (curva di coppia) non ha input: è una tabella costante di 128 punti; il ramo `FSQRT` di un totale negativo (indefinito x87) è irraggiungibile per questa tabella, ma resta. `40A3E9` copia 20 parole verso 20 destinazioni prima delle somme: il test usa anche destinazioni sovrapposte alla sorgente e una destinazione ripetuta. **`source_numeric`**: `read`/`write_x87_control` leggono e scrivono la CW dell'unità software di `RingX87` (2.12), con lo stesso confine (precisione diversa da 53 bit o eccezioni smascherate fermano il processo; `429510` scrive proprio PC53 + RC vicino + maschere). `424BD0` fa l'ammissione `FXSAVE` sull'unità software (codici 1–5 come l'asm); ammesso con RC diverso da "al più vicino" ferma il processo (nuovo confine). L'osservatore registra MXCSR: su x86-64 quello vero, su arm64 0 (non esiste). Si costruisce solo senza MASM (su Windows resta `source_numeric_win64`). Interprete: assemblaggio condizionale MASM (`EQU`/`IF…`/`ENDIF`/`.ERR`), etichette `LOCAL` nelle macro, espressioni costanti negli operandi, `LEA`, indirizzi `[base+indice]`, `STMXCSR`, `MOV` senza `PTR` | Da 420.000 a 1.440.000 confronti per file. Mutazioni: 23, di cui 20 rilevate e 3 equivalenti (dimostrate sulla tabella costante, o perché `i < 51,2` e `i ≤ 51` coincidono sugli interi). Le 4 sfuggite al primo test sono ora rilevate grazie a destinazioni sovrapposte o ripetute, a una CW attesa diversa solo nel bit 12 e a un NaN segnalante nell'origine X |
| 2.22 | `source_audio_region` (542), `source_race_lifecycle` (420), `source_score_popup_update` (817) | `fe08c2f` | Tre file, tradotti 1:1. `4278A0` (punto in una regione orientata) controlla 6 piani sul **bit di segno** del prodotto scalare `float`, quindi `−0` e un NaN negativo contano come negativi; i prodotti per i coefficienti 0/±1 sono mantenuti perché decidono il segno degli zeri. `source_race_lifecycle`: 14 foglie, tra cui `rolling`, che restituisce il bit C0. `source_score_popup_update`: 4 procedure (moto con gravità condizionata al quadrato della velocità, 4 canali a dissolvenza, miscela RGB intera con avvolgimento a 32 bit, generatore `state·0x343FD + 0x269EC3`). Interprete: `PUSH`/`POP`, `SETL`, segno dopo `TEST`, `SHR` che scarta AL, `[r + −k]` | 240.005 / 2.160.002 / 630.007 confronti. Mutazioni: 52, di cui 41 rilevate e 9 equivalenti (dimostrate); 2 di `4278A0` restano: la scelta fra più NaN (decisione B) e un estensione dimezzata inesatta, possibile solo con estensioni subnormali dispari. Casi costruiti esattamente, tutti ora rilevati: un punto **esattamente su una faccia** per l'arrotondamento doppio della Z locale e per l'ordine della X locale (cancellazione `2³⁰ − 2³⁰ + 2⁻³⁰`); `100−(p−v)` riassociato; velocità al quadrato esattamente sul limite `0x46D9038E` in un ordine e oltre nell'altro (stesso limite di 2.10); rampa con età grande; angolo che cancella la rotazione; NaN segnalanti nelle copie grezze |

Effetto: tutti gli eseguibili che usano `race_session` ora si collegano. `platform_audio_null_contracts` passa senza stub (15 controlli, su arm64 e x86-64). Nessuna regressione `ctest` su Linux arm64 GCC/Clang e macOS.

### Decisioni sulle istruzioni trascendenti e sui NaN (prese il 2 novembre 2026)

- **A. Istruzioni trascendenti** (`fsin`, `fcos`, `fyl2x`, `f2xm1`) → **funzioni arrotondate correttamente** (es. CORE-MATH, licenza MIT). La dipendenza esterna è approvata solo per queste funzioni.
  - Motivo: l'x87 non arrotonda correttamente queste istruzioni, e Intel e AMD danno risultati diversi, quindi non esiste un unico "x87 vero" da riprodurre. Una funzione arrotondata correttamente dà lo stesso risultato su macOS, Linux e Windows. Può differire dall'x87 nell'ultimo bit a 80 bit, il che dopo l'arrotondamento a `float` emerge molto raramente.
  - Il test differenziale di quei file misurerà e riporterà queste differenze invece di fallire. Il confronto bit a bit resta rigoroso per tutto il resto.
  - Precisazione (2.15): l'x87 riduce l'argomento con un π a 66 bit, quindi per argomenti molto grandi `fsin`/`fcos` si scostano dal seno vero più che nell'ultimo bit. Nel gioco gli argomenti sono fasi × π, cioè piccoli. Fuori dal dominio (`|x| ≥ 2⁶³`, ∞, NaN) le regole x87 sono riprodotte esattamente.
  - File interessati: 7 di menu (`menu_widget_y`, `title_y`, `language_draw`, `records_draw`, `bmp_splash`, `selection_draw`, `enter_name`) e `source_scene_crt_power`.
  - **Integrazione (decisa il 2 novembre 2026): sorgenti nel repository.** In `third_party/core-math/` c'è un sottoinsieme non modificato (`pow`, `sin`, `cos` binary64), con LICENSE e un README che indica commit di origine e SHA-256 di ogni file. È compilato solo senza MASM (GCC/Clang), con `-ffp-contract=off`, in `cmake/source_x87_portable.cmake` (commit `b734335`).
  - `core_math_contracts` verifica tre cose: i casi esatti (`pow(i,2) == i²` fino a 256, cioè le tabelle gamma), la distanza di al massimo 1 ulp dalla libm dell'host, e un **hash dei risultati su 300.000 input deterministici identico** su Apple Clang 21, GCC 14 (aarch64 e x86-64) e Clang 18.
- **B. NaN** → **accettati e documentati**, come già fa il progetto nei kernel R19.
  - La bit-esattezza è garantita per tutti gli input senza NaN. Su x86, Windows compreso, coincide anche con un solo tipo di NaN in ingresso.
  - Su arm64 il NaN generato è positivo (`0x7FC00000`) e il suo segno può passare negli interi ricavati da bit di segno, come le maschere di clipping. Con due NaN diversi in ingresso il NaN propagato dipende dal compilatore. Succede solo con geometria già corrotta.
  - I test contano questi casi (`nan_comparisons`, `nan_payload_differences`) e non li considerano errori.

### Inventario dei 51 file (ordinati per dimensione)

"x87 oltre +,-,*" elenca le istruzioni che l'interprete di test non supporta ancora. In particolare:
- `fild`, `fistp` + `fldcw`, i confronti e `fsqrt`/`fdiv` sono deterministici e si estendono facilmente;
- le trascendenti sono il punto A.

| righe | file | PROC | istruzioni | x87 oltre +,-,* | salti/confronti | dove |
|---|---|---|---|---|---|---|
| 12 | `source_camera_store_x64.asm` | 1 | 3 | — | no | main_menu_runtime_children.cmake |
| 12 | `source_menu_option_fild_x64.asm` | 1 | 5 | fild | no | main_menu_integration.cmake |
| 13 | `source_model_strength_x64.asm` | 1 | 5 | — | no | models_combined.cmake |
| 17 | `source_catalog_draw_x64.asm` | 1 | 6 | fild, fsubr | no | main_menu_runtime_children.cmake |
| 17 | `source_gameplay_scale_x64.asm` | 1 | 4 | — | no | main_menu_runtime_children.cmake |
| 18 | `source_menu_widget_y_x64.asm` | 1 | 8 | fsin, fsubr | no | main_menu_integration.cmake |
| 19 | `source_application_clock_x64.asm` | 1 | 9 | fild | no | main_application_integration.cmake |
| 22 | `source_title_y_x64.asm` | 1 | 10 | fsin, fsubr | no | main_menu_integration.cmake |
| 28 | `source_arcade_score_x64.asm` | 1 | 15 | fistp, fldcw, fstcw | no | main_menu_runtime_children.cmake |
| 29 | `source_core_race_demo_x64.asm` | 1 | 13 | fcomp, fnstsw | sì | source_core_race_draw_remaining.cmake |
| 29 | `source_language_draw_x64.asm` | 1 | 14 | fcos, fild, fsin | no | main_menu_runtime_children.cmake |
| 31 | `source_select_team_x64.asm` | 3 | 13 | fild, fsubr | no | main_menu_runtime_children.cmake |
| 32 | `source_vehicle_bootstrap_x64.asm` | 3 | 17 | fchs, fcom, fnstsw | sì | main_audio_integration.cmake |
| 37 | `source_records_draw_x64.asm` | 2 | 19 | fild, fsin, fsubr | sì | main_menu_runtime_children.cmake |
| 40 | `source_native_crt_fpu_x64.asm` | 2 | 24 | fcomp, fdiv, fldcw, fnstcw, fnstsw, fsubr | sì | main_menu_runtime_children.cmake |
| 42 | `source_bmp_splash_x64.asm` | 2 | 25 | fild, fistp, fldcw, fsin, fstcw, fsubr | no | main_menu_runtime_children.cmake |
| 47 | `source_unlock_draw_x64.asm` | 2 | 24 | fild | no | main_menu_runtime_children.cmake |
| 49 | `source_campaign_score_x64.asm` | 4 | 26 | fild, fsubr | no | main_menu_runtime_children.cmake |
| 52 | `source_scene_uv_x64.asm` | 1 | 32 | fchs, fcom, fcomp, fnstsw, fprem, fstsw | sì | main_menu_runtime_children.cmake |
| 53 | `source_trail_packet_writer_x64.asm` | 1 | 45 | — | no | source_race_view_stage.cmake |
| 54 | `source_selection_draw_x64.asm` | 2 | 35 | fsin, fsubr | sì | main_menu_runtime_children.cmake |
| 69 | `source_race_config_x64.asm` | 2 | 45 | fcom, fcomp, fild, fnstsw | sì | main_audio_integration.cmake |
| 72 | `source_menu_fill_x64.asm` | 2 | 52 | fcomp, fild, fistp, fldcw, fnstsw, fstcw | sì | main_menu_integration.cmake |
| 73 | `source_race_view_stage_x64.asm` | 3 | 48 | fcomp, fild, fistp, fldcw, fnstcw, fnstsw | sì | source_race_view_stage.cmake |
| 75 | `source_level_settings_x64.asm` | 2 | 49 | fild, fistp, fldcw, fstcw | sì | source_level_settings.cmake |
| 75 | `source_replay_normalize_x64.asm` | 1 | 61 | fdivr, fild, fistp, fldcw, fsqrt, fstcw | no | main_menu_runtime_children.cmake |
| 87 | `source_scene_lights_x64.asm` | 2 | 61 | fistp, fldcw, fstcw | sì | source_cold_scene_tail.cmake |
| 91 | `source_music_buffer_size_x64.asm` | 1 | 74 | fdiv, fdivr, fild, fistp, fldcw, fstcw | sì | main_audio_integration.cmake |
| 112 | `source_race_scene_small_children_x64.asm` | 7 | 74 | fcom, fdivr, fild, fistp, fldcw, fnstcw, fnstsw, fstcw | sì | source_race_scene_small_children.cmake |
| 114 | `source_sprite_packet_x64.asm` | 2 | 98 | — | no | CMakeLists.txt, source_x87_portable.cmake |
| 120 | `source_vehicle_draw_graph_x64.asm` | 2 | 91 | fcom, fcomp, fdiv, fnstsw | sì | CMakeLists.txt |
| 132 | `source_world_submission_x64.asm` | 5 | 106 | — | sì | source_world_submission.cmake |
| 139 | `source_enter_name_x64.asm` | 7 | 88 | fabs, fchs, fcomp, fcompp, fild, fistp, fldcw, fnstsw, fsin, fstcw, fsubr | sì | main_menu_runtime_children.cmake |
| 142 | `source_modify_x64.asm` | 1 | 107 | fild, fsubr | sì | main_menu_runtime_children.cmake |
| 143 | `source_part_vertices_x64.asm` | 2 | 125 | fchs | no | CMakeLists.txt, perf_world_r19.cmake |
| 146 | `source_cold_vehicle_state_x64.asm` | 5 | 96 | fcom, fcomp, fild, fnstsw, fsqrt | sì | source_cold_vehicle_state.cmake |
| 146 | `source_track_vertices_x64.asm` | 2 | 126 | fchs | no | perf_world_r19.cmake, source_reconstruction_prefix.cmake |
| 171 | `source_numeric_x64.asm` | 3 | 120 | fistp, fldcw, fnstcw, fnstsw, fstcw | sì | source_numeric_win64.cmake |
| 184 | `source_scene_crt_power_x64.asm` | 1 | 143 | f2xm1, fchs, fld1, fldcw, fnstsw, frndint, fscale, fstcw, fstsw, fsubr, fyl2x | sì | source_race_scene_small_children.cmake |
| 192 | `source_race_ring_render_x64.asm` | 8 | 135 | fcomp, fild, fistp, fldcw, fnstcw, fnstsw | sì | source_race_ring_render.cmake |
| 206 | `source_vehicle_strip_producer_x64.asm` | 6 | 150 | fcom, fcomp, fdivr, fnstsw, fsqrt | sì | CMakeLists.txt |
| 227 | `source_texture_motion_x64.asm` | 3 | 107 | fcomp, fnstsw | sì | source_core_race_draw.cmake |
| 236 | `source_vehicle_update_dispatch_x64.asm` | 6 | 174 | fabs, fcomp, fdivr, fistp, fldcw, fnstsw, fstcw | sì | CMakeLists.txt |
| 255 | `source_impact_particle_update_x64.asm` | 7 | 195 | fabs, fcomp, fdivr, fild, fnstsw, fsqrt, fsubr | sì | CMakeLists.txt |
| 350 | `source_race_hud_draw_x64.asm` | 12 | 247 | fcom, fcomp, fdiv, fild, fistp, fldcw, fnstcw, fnstsw, fsubr | sì | source_race_hud_draw.cmake |
| 373 | `source_ring_x87_x64.asm` | 31 | 242 | fabs, fchs, fcom, fcomp, fdiv, fdivr, fistp, fldcw, fnstsw, fsqrt, fstcw | sì | source_race_ring_render.cmake |
| 420 | `source_race_lifecycle_x64.asm` | 14 | 292 | fabs, fcom, fcomp, fcompp, fdiv, fdivr, fild, fistp, fldcw, fnstsw, fsqrt, fstcw, fsubr | sì | main_audio_integration.cmake |
| 542 | `source_audio_region_x64.asm` | 1 | 274 | — | sì | CMakeLists.txt |
| 579 | `source_world_lighting_x64.asm` | 11 | 470 | fabs, fchs, fcom, fcomp, fdivp, fistp, fldcw, fnstsw, fstcw | sì | CMakeLists.txt |
| 634 | `source_vehicle_draw_presentation_x64.asm` | 13 | 555 | fchs, fcom, fcomp, fdivr, fild, fistp, fldcw, fnstsw, fsqrt, fstcw | sì | CMakeLists.txt |
| 817 | `source_score_popup_update_x64.asm` | 4 | 423 | fcom, fcomp, fcompp, fdiv, fild, fistp, fldcw, fnstsw, fstcw, fsubr | sì | main_audio_integration.cmake |

Avanzamento al 2 novembre 2026:
- `source_vehicle_draw_graph` (2.5) e `source_vehicle_strip_producer` (2.6) portati e collegati a `race_session` fuori da Windows;
- `source_race_scene_small_children` (2.7), `source_scene_crt_power` (2.8), `source_vehicle_update_dispatch` (2.9) `source_impact_particle_update` (2.10) `source_race_hud_draw` (2.11), `source_ring_x87` (2.12), `source_race_ring_render` (2.13) e `source_vehicle_draw_presentation` (2.14) portati e collegati a `race_session`. Ogni risultato normale della `pow` x87 ha 53 bit (è un `double` esatto), quindi non serve un `float80`;
- `race_session` fuori da Windows non contiene più assembly: tutti i suoi 10 `.asm` hanno una forma C++ verificata;
- i numeri casuali dei test differiscono tra x86-64 e aarch64 (libstdc++ usa `long double` in `generate_canonical`). Ogni piattaforma confronta comunque in modo rigoroso sui propri input.

### Menu e D3D12 (verificato il 2 novembre 2026)

Ho compilato con `-fsyntax-only` su macOS gli 83 `.cpp` di `main_menu_integration.cmake` e `main_menu_runtime_children.cmake`: **71 compilano già**. I 12 che non compilano includono `d3d12.h`/`windows.h`, quasi tutti tramite `polygon_submission.hpp` → `polygon_device_context.hpp` → `polygon_d3d12.hpp`. È il punto di taglio della Fase 4 (renderer). Quindi le foglie `.asm` del menu si possono tradurre e verificare già ora, ma collegarle a un target eseguibile fuori da Windows richiede prima l'interfaccia di rendering (Fase 4, da approvare).

### Cablaggio dei chiamanti

Le traduzioni 2.15–2.18 hanno ognuna la propria libreria `<nome>_portable` e il proprio test. I file C++ che le chiamano non sono ancora in un target costruito fuori da Windows: o includono `polygon_d3d12.hpp`/`windows.h` (menu, `source_core_race_draw_remaining`, `source_native_crt`, `source_scene_uv`), o compilano ma appartengono a target del blocco `WIN32 AND SGN_BUILD_RUNTIME` (`models_combined`, `main_audio_integration`, `source_race_view_stage`). Estrarre quei target è un lavoro a parte, legato alle Fasi 3 e 4.

**Fase 2, parte assembly: completata.** Ogni `.asm` ha una forma C++ con test differenziale e mutazioni. Cosa resta prima di poter far girare il gioco fuori da Windows non è più assembly ma integrazione: estrarre dal blocco Windows i target che chiamano queste traduzioni (vedi "Cablaggio dei chiamanti") e le Fasi 3 e 4 (piattaforma e renderer), che richiedono la tua approvazione.

## Fase 3: strato piattaforma (approvata il 2 novembre 2026: SDL3)

Decisioni:
- **Libreria: SDL3** per finestra, tastiera, gamepad e joystick, uscita audio e input di testo. Sul Mac la versione di Homebrew (3.4.18); in Docker la stessa versione compilata dai sorgenti, con l'archivio verificato. SDL3 non è copiata nel repository.
- **Windows non cambia.** Win32, XAudio2 e DirectInput restano. `cmake/platform_sdl3.cmake` è incluso solo fuori da Windows.
- **Mixer audio nostro, in C++,** dietro le interfacce `retail::Audio*` che esistono già; SDL3 fa solo da uscita. Anche su Windows l'audio non è DirectSound bit per bit (X3DAudio più un'attenuazione scritta a mano), quindi l'obiettivo è lo stesso modello della versione Windows, con le differenze documentate.
- **3.3: il mixer emula DirectSound** (approvato il 3 novembre 2026). Il percorso "source" di Windows (`src/platform_audio.cpp`, `src/source_music_buffer_directsound.cpp`) chiama DirectSound vero, non XAudio2. Il mixer portabile ha quindi le stesse interfacce DirectSound (nomi dei metodi, argomenti, codici `HRESULT`) e segue la documentazione Microsoft; EAX non è supportato, come su DirectSound software.
- **Force feedback disattivato** su macOS e Linux, come un PC Windows senza dispositivi force feedback.

| Passo | Commit | Contenuto | Verifica |
|---|---|---|---|
| 3.1 | `2e246a3` | Dipendenza SDL3: Homebrew sul Mac, sorgenti 3.4.18 nell'immagine Docker (dipendenze X11/Wayland/ALSA/PulseAudio), `cmake/platform_sdl3.cmake`, `sgn::platform::SdlRuntime` (sottosistemi SDL con RAII) | `platform_sdl3_contracts`: versione caricata ≥ quella degli header (3.4.18 ovunque), sottosistema eventi avviato e fermato senza display. 376 artefatti su 378 sulle cinque configurazioni |
| 3.2 | `34fbb0c` | `sgn::platform` (`clock.hpp`, solo C++ standard): `monotonic_ns`, `sleep_until_ns` (dorme fino a circa 1 ms prima della scadenza, poi cede il processore), `PeriodicTimer` (l'equivalente di `timeSetEvent`, senza deriva: inizio + k·periodo; dopo `stop()` il callback non viene più chiamato), `rescale_floor`. `SourceHostRebasedCounter` (PORT-FIX P1) sull'orologio monotono, con la stessa aritmetica di Windows. **Non** fornisco un contatore grezzo al posto di `Win32SourceOuterCounter`: troncato a 32 bit, un contatore in nanosecondi si avvolgerebbe ogni 4,3 s, cioè proprio il difetto che P1 corregge. Il ritmo dei frame (`source_host_pacing_win32`) dipende dal ciclo dei messaggi e dal renderer: passa a 3.5 e alla Fase 4 | `platform_clock_contracts`: `rescale_floor` uguale al floor calcolato a 128 bit su 2·10⁶ casi; monotonia; nessun risveglio anticipato; 6000 Hz virtuali; nessun callback dopo `stop()`. Le soglie di tempo sono larghe perché le build x86-64 girano emulate. 378 artefatti su 380 sulle cinque configurazioni |
| 3.3a | `2f9f181` | DirectSound software (`include/sgn/platform/soft_dsound.hpp`, `src/platform/soft_dsound.cpp`, solo C++ standard): `IDirectSound`, `IDirectSoundBuffer`, `IDirectSound3DBuffer`, `IDirectSound3DListener`, `IKsPropertySet` con le firme e i codici di `dsound.h`; buffer primario unico, buffer secondari, duplicati con memoria condivisa, `Lock`/`Unlock` con le due regioni, cursori di lettura e scrittura, volume, pan, frequenza, modello 3D, impostazioni differite. Uscita su SDL3 (`sgn::platform::SdlAudioOutput`: SDL chiede float stereo dal suo thread audio). `build/sgn_audio_demo`: prova d'ascolto | `platform_soft_dsound_contracts`: ogni regola contro la documentazione, rendering offline confrontato con le formule; 13 mutazioni delle formule e delle regole, tutte rilevate; pulito con ThreadSanitizer e AddressSanitizer/UBSan sul Mac. `platform_sdl3_audio_contracts`: con il driver "disk" di SDL il file d'uscita contiene esattamente i campioni del mixer. 383 artefatti su 385 sulle cinque configurazioni (gli stessi 2 oggetti e 3 test vecchi di F) |
| 3.3b | `01b578a` | `src/platform_audio_portable.cpp`: il percorso "source" DirectSound di `WindowsAudioDevice` sul DirectSound software, al posto del backend senza uscita quando SDL3 c'è. Il file è **generato** da `src/platform_audio.cpp` (righe 392..1848) con `tools/porting/platform_audio_portable/` (`extract.py`, `assemble.py`): stesse regole di ammissione, identità, proprietà dei riferimenti e ordine delle chiamate; le uniche differenze sono marcate `NEW PORT` (il dispositivo viene da `create_portable_device` invece dell'import `DirectSoundCreate`; niente host XAudio2 di anteprima, come Windows senza endpoint; niente seam di test Windows del listener; niente asserzioni sul layout Win64 di `DSBUFFERDESC1`). Se cambia il percorso source di Windows, si rigenera. `enumerate`: solo "Primary Sound Driver" (GUID nullo), oppure niente senza uscita. Motore: rilasciare l'ultimo riferimento al dispositivo libera i suoi buffer, come DirectSound (il codice Windows lo presuppone: R35b). Servizi di streaming della musica spostati senza modifiche in `src/platform_audio_stream_null.cpp` (ancora "non portati": 3.3c) | `platform_audio_portable_contracts`: la sequenza di 462090 sul dispositivo software (cooperativo, primario 0x11, 461D4C a 22050 Hz 16 bit, listener con rolloff 1, Doppler 6, fattore di distanza 0,01, campioni 2D 0xE2 e 3D 0x200F2, play/status/stop/duplicate, parametri 004897B8, EAX non supportato, rilascio); con il driver "disk" di SDL il suono suonato arriva all'uscita; `SGN_AUDIO_HW3D=0` spegne il 3D; senza uscita `DSERR_NODRIVER`. `platform_audio_null_contracts` resta il test di `platform_audio_null.cpp` ed è registrato solo nelle build `-DSGN_WITH_SDL3=OFF`, dove quel file è compilato (verificato in `build-nosdl-appleclang-arm64`). Non vale per il nuovo host: il backend nullo rifiuta una seconda 462146 dopo `DSERR_NODRIVER`, mentre Windows (`src/platform_audio.cpp:543`) la ammette quando l'interfaccia trattenuta è nulla; il nuovo host è il codice Windows, quindi segue Windows. Pulito con AddressSanitizer, LeakSanitizer e UBSan (GCC 14, aarch64). 383 artefatti su 385 sulle cinque configurazioni (gli stessi vecchi di F) |
| 3.3c-1 | `1818e38` | MMIO di sola lettura (`sgn::platform::mmio`, `src/platform/mmio.cpp`, solo C++ standard): `open`, `read`, `seek`, `descend` (anche `MMIO_FINDCHUNK`/`FINDRIFF`/`FINDLIST` dentro un blocco padre), `ascend`, `close`, con i valori di ritorno e i codici d'errore di `mmsystem.h` e le regole RIFF della documentazione Microsoft (blocchi allineati a 2 byte, tipo di forma o di lista per RIFF e LIST). Serve al lettore WAV della musica (45FFD0, 4604E0) | `platform_mmio_contracts`: un WAV costruito nel test (fmt, LIST, un blocco dispari con padding, data, un blocco dopo RIFF): ricerche, limiti del padre, posizioni dopo `descend`/`ascend`, letture corte, file troncato, errori di apertura; mutazioni del padding, del limite del padre e del tipo di forma rilevate. 385 artefatti su 387 |
| 3.3c-2 | `38614be` | Timer della musica senza WinMM (`src/source_music_timer_dispatch_portable.cpp`, stessa struttura e stesse regole di `source_music_timer_dispatch.cpp`): `timeSetEvent(TIME_PERIODIC \| TIME_KILL_SYNCHRONOUS)` diventa `PeriodicTimer`, il cui `stop()` attende il thread (un timer ucciso non richiama mai); il thread del timer, come `timer_proc`, non tocca lo stato del gioco e manda solo il gettone al thread proprietario. Al posto di `PostMessage` a una finestra solo-messaggi c'è `sgn::platform::OwnerQueue` (`include/sgn/platform/owner_queue.hpp`); il lavoro viene eseguito in `pump_owner_messages()`, che il ciclo degli eventi chiamerà dove Windows elabora i messaggi (3.5). Nuova libreria `source_music_portable`: i 10 file della musica di `source_music_runtime` senza header Windows (compilano tutti fuori da Windows) più il timer portabile | `source_music_timer_dispatch_portable_contracts`: nessun richiamo senza pompa, richiami ogni 20 ms sul thread del gioco quando pompa, nessun richiamo dopo `kill` né dopo la distruzione, gettoni vecchi ignorati, errore del richiamo riportato da `check_health`, thread estraneo rifiutato. Pulito con ThreadSanitizer (GCC 14, aarch64; l'immagine non ha il runtime TSan di Clang). 387 artefatti su 389 |
| 3.3c-3 | `a2273ad` | La musica del gioco fuori da Windows. File portabili generati da quelli Windows, con differenze marcate `NEW PORT`: `source_music_wave_portable.cpp` (lettore WAV sulla MMIO portabile), `source_music_host_portable.cpp` (installazione della musica e risposte del sistema), `source_music_runtime_portable.cpp` (percorsi e orologio). `source_music_buffer_directsound.cpp` compila così com'è sul DirectSound software (`include/sgn/platform/dsound_compat.hpp`; solo gli include sono sotto `#if`; in `audio_music_buffer.hpp` il tipo `IDirectSoundBuffer` fuori da Windows è quello del motore). `source_boot_config_native.cpp` ora compila anche fuori da Windows (blocchi `#if`, testo Windows invariato) con `sgn::platform::host_path`. `source_music_period_portable.cpp` sostituisce il file che rifiutava `timeBeginPeriod`. Motore: `dwSize` = `sizeof(DSBUFFERDESC1)` (24 a 64 bit) o `sizeof(DSBUFFERDESC)`, come DirectSound su Win64 | `source_music_portable_contracts`: un `Track2.wav` sotto la radice retail, il dispositivo source, `install_source_music_windows`, 45F8F0 dalla grafia `R:\SGP\Sound` rilocata, poi pompa dei messaggi e 45F880 come i fotogrammi: la musica arriva al dispositivo "disk" di SDL (oltre 1 s di campioni, nessuno oltre il livello del file). `source_boot_config_native_portable_contracts`: grafie Windows, maiuscole indifferenti, dimensione e lettura, file mancante. Pulito con AddressSanitizer e LeakSanitizer (GCC 14, aarch64). 390 artefatti su 392 sulle cinque configurazioni (le build Linux vanno lanciate una alla volta dopo una modifica a un header molto incluso: quattro insieme esauriscono la memoria di Docker) |
| 3.4 | `ad352a9` | Input su SDL3 (`include/sgn/platform/sdl3_input.hpp`). Tastiera: la matrice di `GetKeyboardState` (45EC00), 256 byte per tasto virtuale, bit 0x80 premuto e 0x01 attivo (Caps, Num, Scroll Lock): posizioni fisiche (scancode SDL) mappate sui tasti virtuali del layout USA, ma lettere, cifre e punteggiatura seguono il layout attivo come su Windows; con Num Lock spento il tastierino dà i tasti di navigazione; bottoni del mouse in `VK_LBUTTON`/`RBUTTON`/`MBUTTON`; `VK_SHIFT`/`CONTROL`/`MENU` da entrambi i lati; Invio non riportato con Alt premuto, come l'adattatore Windows. Joystick: `DIJOYSTATE` (80 byte) con Poll/GetDeviceState/Acquire e i codici DirectInput; X e Y in -5000..5000 con zona morta 1250 come li configura 4249E0, gli altri assi nell'intervallo predefinito 0..65535; assi SDL 0..5 in lX..lRz, 6..7 negli slider; cappelli in centesimi di grado (0xFFFFFFFF al centro); 32 bottoni. Avvio: tutti i joystick collegati (fino a 10) in ordine SDL; senza force feedback la prima enumerazione del gioco non trova nulla e la seconda li prende tutti. Le routine del gioco (`menu_keyboard_acquisition.cpp`, `menu_directinput_acquisition.cpp`) compilano così come sono | `platform_sdl3_input_contracts`: matrici di tasti per layout USA e AZERTY, Alt+Invio, tastierino con e senza Num Lock, toggle e mouse; impacchettamento di `DIJOYSTATE` (zona morta, intervalli, cappelli, bottoni); un joystick virtuale SDL come dispositivo DirectInput (Acquire, S_FALSE, perdita e scollegamento) e la routine originale 424520 che pubblica i suoi assi. 6 mutazioni su 7 rilevate; la settima (riacquisire dopo una perdita) richiede di ricollegare lo stesso joystick, che SDL non permette. 392 artefatti su 394 sulle cinque configurazioni |
| 3.5 | `65db669` | Finestra e ciclo dei messaggi su SDL3 (`include/sgn/platform/sdl3_window.hpp`). La procedura di finestra del gioco (44E6D0, `source_application_window_messages.cpp`, portabile così com'è) gestisce `WM_DESTROY`, `WM_MOVE`/`WM_SIZE` da ridotta a icona, `WM_ACTIVATEAPP` e `WM_CHAR`; gli eventi SDL diventano quei messaggi: focus → `WM_ACTIVATEAPP` 1/0; spostata → `WM_MOVE` (MAKELPARAM); ridotta/ripristinata/ridimensionata → `WM_SIZE`; chiusura o uscita → `WM_CLOSE`, che `DefWindowProc` trasforma in `WM_DESTROY` e distruzione della finestra; testo UTF-8 → un `WM_CHAR` per carattere in Windows-1252 (la pagina ANSI dell'edizione occidentale; `?` se assente); Invio, Backspace, Tab, Esc → `WM_CHAR` 0x0D, 0x08, 0x09, 0x1B come li crea `TranslateMessage` (con Alt premuto niente, Windows manda `WM_SYSCHAR`). `pump()` è il ciclo `PeekMessage`/`DispatchMessage`: elabora gli eventi, poi il lavoro mandato al thread (`OwnerQueue`: i tick del timer della musica), e restituisce `false` dopo `WM_QUIT`. **Non ancora portato**: `WindowInputOwner` e `Win32MenuDirectInputStartup` (il ponte finestra-input della piattaforma di gioco e l'avvio DirectInput con force feedback e lo stato 4249B0/424930): servono solo per assemblare l'eseguibile del gioco, che richiede il renderer (Fase 4) | `platform_sdl3_window_contracts` (driver video "dummy", nessuno schermo): Windows-1252, traduzione degli eventi, poi il ciclo con la procedura 44E6D0 vera: parola attiva e ripristino della modalità, primo `WM_CHAR` conservato, lavoro in coda eseguito, `WM_CLOSE` → `WM_DESTROY` → `WM_QUIT` con la finestra distrutta. 5 mutazioni su 6 rilevate; la sesta (saltare gli eventi di una finestra distrutta) è equivalente: quei messaggi hanno gettone 0 e la procedura predefinita li ignora. 394 artefatti su 396 sulle cinque configurazioni |
| 3.6 | (questo commit) | `build/sgn_platform_demo` (`tools/porting/platform_demo.cpp`): non è un test né il gioco. Apre la finestra, fa girare la procedura 44E6D0 nel ciclo dei messaggi e mostra sullo schermo ciò che il gioco leggerebbe: parola attiva (`WM_ACTIVATEAPP`), caratteri (`WM_CHAR`), tasti virtuali premuti (`GetKeyboardState`), `DIJOYSTATE` del primo joystick; Spazio suona un suono 3D sul DirectSound software, Sinistra/Destra lo girano intorno all'ascoltatore, Esc o la chiusura della finestra escono (`WM_CLOSE` → `WM_DESTROY` → `WM_QUIT`). `SGN_DEMO_FRAMES=N` la chiude dopo N fotogrammi | Avvio senza schermo (`SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy SGN_DEMO_FRAMES=60`) sulle cinque configurazioni (`platform_demo_smoke`); 395 artefatti su 397. La prova a mano sul Mac va fatta da te |

**Modello audio di 3.3.** Cosa viene dalla documentazione DirectSound e cosa è una scelta mia (la documentazione non lo definisce):

| Regola | Fonte |
|---|---|
| Volume e pan in centesimi di dB: guadagno 10^(v/2000); il pan attenua solo il canale opposto | documentazione |
| Distanza: guadagno 1 entro la distanza minima, poi min/(min + rolloff·(d − min)); oltre la massima l'attenuazione smette di crescere, oppure silenzio con `DSBCAPS_MUTE3DATMAXDISTANCE` (il gioco lo chiede) | documentazione |
| Coni: volume pieno entro l'angolo interno, volume esterno oltre l'angolo esterno | documentazione |
| Tra i due angoli del cono: interpolazione lineare in centesimi di dB | scelta |
| `DS3DMODE_HEADRELATIVE`: posizioni relative all'ascoltatore; `DS3DMODE_DISABLE`: buffer 2D con il suo pan | documentazione |
| Doppler: f·(c + v_ascoltatore)/(c + v_sorgente) lungo l'asse ascoltatore→sorgente, velocità per il fattore di distanza (metri per unità) e per il fattore Doppler | formula classica; la documentazione definisce i fattori, non la formula |
| Velocità del suono 343,5 m/s | scelta: la costante `X3DAUDIO_SPEED_OF_SOUND`, la stessa del percorso XAudio2 di Windows |
| Velocità proiettate limitate a ±c/2 (rapporto tra 1/3 e 3) | scelta: oltre la velocità del suono la formula diverge |
| Posizione stereo 3D: seno dell'azimut s, L = min(1, √2·cos t), R = min(1, √2·sin t), t = (s + 1)·π/4 | scelta: DirectSound non documenta il suo panning 3D; in stereo davanti e dietro non si distinguono |
| Ricampionamento lineare, posizione a virgola fissa 32.32 | scelta |
| Un buffer non in loop arrivato alla fine si ferma con il cursore a 0, così `Play` lo riparte dall'inizio | scelta: comportamento delle implementazioni conosciute, non scritto nella documentazione |
| Cursore di scrittura = lettura + 480 frame d'uscita (10 ms a 48 kHz) convertiti alla frequenza del buffer; a buffer fermo coincide con quello di lettura | scelta: la documentazione dice solo che il cursore di scrittura è davanti a quello di lettura |
| `DuplicateSoundBuffer`: memoria condivisa, stessi parametri, fermo all'inizio; prende i parametri 3D già applicati, non quelli differiti | documentazione; i parametri differiti sono una scelta |
| Un cambio di volume, pan o guadagno 3D arriva al nuovo valore in modo lineare in 240 frame d'uscita (5 ms); un buffer che parte, parte subito ai suoi guadagni | scelta, dopo l'ascolto sul Mac (3 novembre 2026): applicati di colpo a ogni periodo di mixaggio, i cambi graduali (pan della demo, sorgente 3D in movimento) producevano click |
| Mix in float, saturato a ±1 | scelta |
| Buffer nuovo pieno di silenzio (0x80 a 8 bit, 0 a 16 bit) | scelta |
| `IKsPropertySet` presente, ogni proprietà `E_PROP_ID_UNSUPPORTED`: il gioco salta l'EAX (`src/audio_environment.cpp:105`) | come DirectSound software |
| `DSBCAPS_LOCHARDWARE` accettato e trattato come software | scelta: su Windows senza buffer hardware la creazione dovrebbe fallire, ma il codice d'errore non è documentato e il gioco non lo chiede |

**Audio 3D: la scelta di `SGN_AUDIO_HW3D`** (decisa il 3 novembre 2026: opzione configurabile). Il gioco accende il suo percorso DirectSound 3D solo se `GetCaps` riporta almeno 8 buffer 3D hardware (461D60). Valore predefinito 32, come una scheda 3D dell'epoca: il gioco usa distanza, Doppler e coni del mixer. `SGN_AUDIO_HW3D=0` riporta 0 buffer, come DirectSound software su Windows da Vista in poi, che con buona probabilità è il comportamento del gioco su Windows oggi (non verificato): il gioco spegne il 3D e usa solo volume e pan 2D.

**Musica: risposte del sistema fuori da Windows (scelte).**

| Chiamata Windows | Risposta | Perché |
|---|---|---|
| `GetDriveTypeA` | `DRIVE_FIXED` (3) | il gioco rinuncia alla musica solo con `DRIVE_REMOVABLE` (45FE1D); un gioco installato sta su un disco fisso |
| `GetDiskFreeSpaceA` | 512 byte per settore; la cella degli altri tre valori riceve 0 | il gioco usa solo il logaritmo dei byte per settore per allineare le letture (45FE4F); 512 è il valore dei dischi comuni su Windows |
| `timeGetDevCaps` | {1, 1000000} ms | l'intervallo che WinMM riporta di solito |
| `timeBeginPeriod`/`timeEndPeriod` | `TIMERR_NOERROR` dentro quell'intervallo, `TIMERR_NOCANDO` fuori | su POSIX la risoluzione dei timer è già al millisecondo: non c'è niente da cambiare |
| `timeGetTime` | millisecondi dell'orologio monotono, a 32 bit | stesso significato: un contatore in ms che si azzera ogni 2³² ms |
| `GetCurrentDirectoryA`, `GetFullPathNameA` | `std::filesystem::current_path`, percorso assoluto e normalizzato; lunghezza ≥ 260 come su Windows | il percorso è quello dell'host (niente pagina codici né nomi 8.3) |
| Grafie dei file (`Sound\Music\Track2.wav`) | `host_path`: backslash come separatore, maiuscole ignorate se il nome esatto non c'è (il primo in ordine se più nomi coincidono), una grafia assoluta Windows non rilocata resta com'è (apertura fallita, come un'unità mancante) | su Linux il filesystem distingue le maiuscole, Windows no |
| `ftell` a 32 bit (44AF60) | un file oltre 2³¹−1 byte dà −1, come la `long` a 32 bit di Windows | su macOS e Linux `long` è a 64 bit |

### Resoconto della Fase 3 (3 novembre 2026)

**Cosa c'è ora fuori da Windows** (tutto in `sgn::platform`, solo dove serve SDL3):
- orologio, attese e timer periodico (`clock.hpp`), con il contatore 6000 Hz di PORT-FIX P1;
- un DirectSound software completo per ciò che il gioco usa (`soft_dsound.hpp`) suonato da SDL3, e il percorso DirectSound del gioco (`platform_audio_portable.cpp`, generato dal codice Windows); `SGN_AUDIO_HW3D` sceglie se il gioco usa il suo 3D;
- la musica del gioco: lettura WAV (MMIO portabile), timer della musica, buffer della musica, percorsi dei file con le regole di Windows;
- tastiera (`GetKeyboardState`) e joystick (`DIJOYSTATE`);
- finestra e ciclo dei messaggi con la procedura di finestra originale 44E6D0;
- due programmi di prova: `sgn_audio_demo` e `sgn_platform_demo`.

**ctest:** 376 artefatti su 378 a inizio fase (3.1), 395 su 397 alla fine; i 2 oggetti e i 3 test che falliscono sono gli stessi della causa F, presenti da prima della Fase 3. Ogni passo verificato sulle cinque configurazioni; i passi multithread anche con ThreadSanitizer, quelli con memoria e audio con AddressSanitizer/LeakSanitizer.

**File condivisi con Windows toccati** (il testo compilato su Windows è invariato: le modifiche sono dentro `#if defined(_WIN32)` / `#else`, oppure lasciano identica la configurazione Windows): `CMakeLists.txt` (include di `platform_sdl3.cmake` solo fuori da Windows), `cmake/source_boot_config.cmake` (la libreria `source_boot_config_native` è la stessa su Windows), `include/sgn/audio_music_buffer.hpp`, `src/source_boot_config_native.cpp`, `src/source_music_buffer_directsound.cpp`. **Da verificare su Windows**: una build completa e i test, perché qui non posso compilare con MSVC.

**Non verificato qui:**
- l'ascolto: `sgn_audio_demo` è stato ascoltato da te (click corretti con la rampa); la musica e i suoni del gioco vero si sentiranno solo con il gioco assemblato;
- la finestra vera, la tastiera e un joystick fisico sul Mac (i test usano il driver "dummy" e un joystick virtuale);
- il comportamento del gioco su Windows moderno con `GetCaps` (se dichiara 0 buffer 3D come presumo).

**Da provare sul Mac** (dalla radice del progetto):
```
ninja -C build-fase1d-appleclang-arm64 sgn_platform_demo sgn_audio_demo
./build-fase1d-appleclang-arm64/sgn_platform_demo
```
Nella finestra: scrivere qualcosa (riga `WM_CHAR`), premere e tenere tasti (riga dei VK: per esempio 41 per A, 25..28 frecce, A0/10 Shift), cliccare fuori dalla finestra e dentro (`WM_ACTIVATEAPP` 0/1 e il colore dello sfondo), collegare un controller (riga `DIJOYSTATE`, X/Y tra -5000 e 5000, centro 0 grazie alla zona morta), Spazio per il suono e Sinistra/Destra per girarlo, Esc per uscire.

**Lavoro residuo prima del gioco completo** (dipende dalla Fase 4): `WindowInputOwner` e `Win32MenuDirectInputStartup` portabili (il ponte finestra-input e l'avvio DirectInput completo, con lo stato 4249B0/424930), il ciclo principale del gioco (`main.cpp`, `source_application_core.cpp`) su `SdlWindowMessageLoop`, e il renderer.

La Fase 4 (renderer) richiede la tua conferma esplicita prima di iniziare.

## Fase 4: renderer (approvata il 3 novembre 2026)

Proposta, decisioni e passi: `docs/FASE4-PROPOSTA.md` (Vulkan 1.3; shader HLSL compilati in SPIR-V con glslang; piano dei draw estratto da `polygon_d3d12.cpp` e condiviso con Windows; MoltenVK sul Mac, lavapipe in Docker).

**Controllo di sintassi Windows** (`tools/porting/windows_syntax.sh`, MinGW-w64 nell'immagine Docker): compila in sola sintassi un file Windows modificato e confronta i suoi errori con quelli della stessa compilazione su HEAD (header compresi, numeri di riga tolti). Gli header D3D12 di MinGW sono incompleti, quindi qualche errore c'è anche nel codice corretto: conta solo che la modifica non ne aggiunga. Non sostituisce la build MSVC né i test su Windows.

| Passo | Commit | Contenuto | Verifica |
|---|---|---|---|
| 4.1a | `f5b208b` | `PolygonPlan` dello stato: `plan_polygon_state` (`include/sgn/polygon_plan.hpp`, `src/polygon_plan.cpp`), cioè i corpi di `plan_state`, `validate_stage` e `sampler` di `polygon_d3d12.cpp` senza D3D12: stessi controlli nello stesso ordine e con gli stessi messaggi, stessa chiave della pipeline, stesse 24 costanti, texture attive come gettoni (la ricerca nel banco della texture resta del backend e avviene nello stesso punto, tramite un callback), richieste di campionatore al posto dei descrittori D3D12. `PolygonDeviceState` spostato senza modifiche in `polygon_device_state.hpp`. `polygon_d3d12.cpp` usa il piano condiviso e traduce le richieste in descrittori D3D12 come prima | `polygon_plan_contracts`: chiave, costanti, texture, campionatori, la regola dello stadio 1, le varianti R23/R28 e ogni messaggio d'errore nel suo ordine; 9 mutazioni su 9 rilevate. `windows_syntax.sh`: nessun errore nuovo in `polygon_d3d12.cpp` e nei file che includono `polygon_d3d12.hpp`. **Da verificare su Windows** (alla fine del 4.1): build MSVC e test del renderer. 397 artefatti su 399 sulle cinque configurazioni |
| 4.1b | `bb39f8b` | Draw e geometria condivisi (`polygon_plan.hpp`): `validate_polygon_draw_header` (FVF, tipi, line list, flag, viewport, dominio WORD: prima del piano dello stato, come prima), `validate_polygon_insertion_draw` (R19), `check_polygon_draw_payload` (numero di elementi, indici, XYZRHW e UV attive finite, RHW positivo con il messaggio dettagliato, PORT-FIX-012 per i ventagli 432F60, R28 screen-flat, numero di indici: dopo il piano, come prima) e il template `write_polygon_geometry` (regione dei vertici con lo spostamento della tela, indici assoluti a 32 bit, espansione dei ventagli con triangoli a area nulla), che lavora sul `PlannedDraw` di D3D12 senza copie. `polygon_d3d12.cpp`: 142 righe tolte, 15 aggiunte | `polygon_plan_draw_contracts`: ogni messaggio, i fatti dei draw, le regioni di vertici e indici; 9 mutazioni su 9 rilevate. `windows_syntax.sh`: nessun errore nuovo. 398 artefatti su 400 sulle cinque configurazioni |
| 4.2 | `4b6e0fb`, `b6cf4a0` | `IRenderBackend` (`include/sgn/render/render_backend.hpp`): l'interfaccia cresce passo per passo, per ora `info`, `begin_frame(dimensione, colore di pulizia)` e `end_frame`; l'offscreen aggiunge `read_back`. Backend Vulkan 1.3 (`src/render/vulkan_backend.cpp`): istanza con l'enumerazione "portability" quando c'è (MoltenVK), dispositivo con dynamic rendering e synchronization2 dal nucleo e `VK_KHR_portability_subset` quando offerto, una coda grafica, due fotogrammi in volo (fence per fotogramma, semafori di acquisizione e uno di fine rendering per immagine della swapchain), barriere synchronization2. Finestra: superficie SDL3 (`SDL_WINDOW_VULKAN`, nuovo parametro `flags` di `SdlWindow`), swapchain UNORM in FIFO (sincronizzazione verticale), ricreata a ogni cambio di dimensione o `OUT_OF_DATE`/`SUBOPTIMAL`; fotogramma saltato se ridotta a icona. Offscreen: immagine R8G8B8A8 e copia in un buffer visibile alla CPU. `build/sgn_vulkan_demo` per la finestra vera. Dipendenze sul Mac: `brew install molten-vk vulkan-loader vulkan-headers glslang vulkan-tools` (MoltenVK 1.4.2) | `render_vulkan_offscreen_contracts`: dispositivo Vulkan 1.3, colore di pulizia UNORM in ogni pixel (±1 per l'arrotondamento), nuova dimensione, fotogramma vuoto saltato, uso sbagliato rifiutato, 120 fotogrammi di fila; gira su MoltenVK (Apple M5) e su lavapipe in Docker. `sgn_vulkan_demo` sul Mac: 120 fotogrammi in 2,04 s (59 fps, FIFO), nessuno saltato. Il test gira sotto il livello di validazione Khronos con la validazione della sincronizzazione e fallisce a ogni avviso o errore (aggiunto dopo il commit del 4.2; `SGN_VULKAN_VALIDATION=1` lo attiva anche sulle demo: 0 messaggi anche con la swapchain). Prova che il livello lavora: togliendo apposta una barriera dal backend segnala 20 messaggi, compreso il pericolo read-after-write. 401 artefatti su 403 sulle cinque configurazioni |
| 4.3 | `c1d8219` | Texture e campionatori. `IRenderBackend`: `upload_texture` (parole A1R5G5B5 più il profilo), `texture_facts`, `destroy_texture`; l'offscreen aggiunge `read_texture` e `prepare_sampler`. Vulkan: `VK_FORMAT_A1R5G5B5_UNORM_PACK16` (stesso layout di bit di `DXGI_FORMAT_B5G5R5A1_UNORM`) o `VK_FORMAT_B8G8R8A8_UNORM` per il profilo ad alta precisione, stessa catena di conversione di D3D12 (`host_texture_processing`, che era già portabile): R27 edge fix, R28 espansione a 8 bit, R23 mip. Memoria con **VMA 3.0.1** (`third_party/vma/`, un solo header MIT copiato dal pacchetto Ubuntu `libvulkan-memory-allocator-dev`, perché Homebrew non lo ha): un dispositivo Vulkan ammette poche allocazioni, le texture condividono blocchi grandi. Trasferimenti sincroni per ora. Campionatori: la decisione del filtro (`resolve_polygon_sampler`: upgrade R23, nitidezza R28, D3DTFP_NONE su texture con mip) è estratta da `sampler()` di `polygon_d3d12.cpp` e condivisa; `vulkan_sampler_info` la traduce in Vulkan; cache per descrizione. Dispositivo: `samplerAnisotropy` e le funzioni del portability subset abilitate. `PolygonTextureProfile` e `PolygonRasterQuality` spostati senza modifiche in `polygon_texture_types.hpp` | `render_vulkan_texture_contracts` sotto validazione: ogni livello di ogni profilo riletto dalla GPU e confrontato **bit per bit** con `host_texture_processing` (dimensioni dispari, rettangolari, 1x1), errori, 5000 texture vive, campionatori anisotropici con LOD bias. `polygon_plan_contracts`: la decisione del campionatore. 8 mutazioni su 8 rilevate. **Limite**: il confronto è sui byte e la copia GPU non converte, quindi prova i dati, non l'interpretazione del formato quando viene campionato: quella si verifica al 4.4 disegnando colori noti. `windows_syntax.sh`: nessun errore nuovo; `sampler()` D3D12 è cambiato, da includere nella verifica su Windows. 402 artefatti su 404 sulle cinque configurazioni |
| 4.4 | (questo commit) | Il gioco si può disegnare su Vulkan. **Shader, una sola sorgente:** il testo HLSL resta in `polygon_d3d12.cpp`; CMake lo estrae in configurazione, trasforma il `cbuffer` in push constant (unica modifica) e lo compila in SPIR-V con il front-end HLSL di glslang (`--hlsl-iomap`, texture ai binding 0-1, campionatori 2-3); lo SPIR-V è incorporato nel binario. `plan_polygon_frame` (`polygon_plan.hpp`): il percorso dei comandi catturati per i backend senza il loop di registrazione di D3D12, che resta dov'è con le sue ottimizzazioni. `IRenderBackend::draw`. `PolygonRenderer`: pipeline in cache per chiave e primitiva, un set di descrittori per coppia di texture e campionatori (pool per fotogramma), le 24 costanti come push constant, buffer della geometria per fotogramma in volo, depth D32 come il renderer D3D12, una texture bianca 1×1 per gli stadi inattivi. Differenze da D3D risolte fuori dallo shader: viewport ad altezza negativa per l'orientamento dello schermo, `frontFace` dal CULL D3D7, enum di blend e confronto tradotti. Su MoltenVK `primitiveRestartEnable` è attivo sulle strip (Metal non può disattivarlo; gli indici non arrivano mai a 0xFFFFFFFF). **Non ancora:** le varianti alpha-to-coverage e smooth, MSAA, depth inverso, la tela widescreen e le inserzioni GPU R19 (il piano le rifiuta): passo 4.5 | `render_vulkan_polygon_contracts` sotto validazione, con valori di riferimento calcolati dalle regole di Direct3D: orientamento, cull, depth (ordine, ALWAYS, scrittura spenta, oltre il piano lontano), blend, alpha test sul byte, texture A1R5G5B5 e 8 bit con colori noti (chiude il limite del 4.3: cambiando formato il test fallisce), MODULATE, due stadi, MODULATE2X, speculare, colori noperspective, PORT-FIX-012 sui ventagli, indici, linee, 3000 draw. 7 mutazioni su 8 rilevate; l'ottava è equivalente (in Vulkan `SRC_COLOR` sul canale alpha vale già la componente alpha). `polygon_plan_draw_contracts` copre anche `plan_polygon_frame`. Stessi riferimenti su MoltenVK e lavapipe. 403 artefatti su 405 sulle cinque configurazioni |

**Da verificare su Windows:** il percorso D3D12 ora usa il piano condiviso (`f5b208b`, `bb39f8b`) e la decisione condivisa del campionatore (4.3). Una build MSVC completa e i test del renderer (`ctest`) devono dare gli stessi risultati di prima; i comportamenti attesi sono identici per costruzione (stessi controlli, stesso ordine, stesse operazioni), ma qui non posso compilare con MSVC.

## Cause aperte

### D. `race_session` fuori da Windows (fatto in 1.7, collegato in 2.1)

`race_session` fuori da Windows comprende solo i sorgenti che i target portabili raggiungono:
- il nucleo;
- `source_track_splines`, `source_track_collision`, `source_music_period_owner`;
- i `.cmake` già portabili, inclusi così come sono.

Sui 59 sorgenti, 54 compilano su Linux. I 5 esclusi sono D3D12, WinMM e x87.

**Audio senza dispositivo** (`src/platform_audio_null.cpp`; dalla Fase 3.3b solo nelle build con `-DSGN_WITH_SDL3=OFF`, altrimenti c'è `src/platform_audio_portable.cpp`). Ogni chiamata si comporta come `src/platform_audio.cpp` su un PC Windows senza hardware audio:

| Chiamata | Risposta | Come su Windows |
|---|---|---|
| `create_source_default_device` | `DSERR_NODRIVER` (0x88780078), interfaccia nulla | `DirectSoundCreate` senza driver; `462090` esce da `0x462146` con il suo percorso ricostruito (`src/source_cold_audio.cpp`) |
| `enumerate` | 0, nessun dispositivo | `DirectSoundEnumerateA` senza driver |
| `prepare_host_backend` | `AudioError(0x80070490)`, `host_backend_ready()` resta `false` | `CreateMasteringVoice` senza endpoint (`ERROR_NOT_FOUND`)² |
| percorso host (`health`, `play`, …) | `SourceAudioDefaultDeviceError(0x462165, "modern audio backend is not prepared…")` | `Impl::modern()` senza backend |
| percorso source (`source_sample_*`, …) | `SourceAudioDefaultDeviceError` con il sito della guardia Windows corrispondente | guardie dell'interfaccia trattenuta |
| servizi di streaming (MMIO, timer, unità disco) | eccezione esplicita "not ported" | nessun equivalente ancora (Fase 3) |

² Il codice esatto di `CreateMasteringVoice` senza endpoint è un'ipotesi, perché non ho potuto verificarlo su Windows. Il chiamante guarda solo il tipo dell'eccezione.

Anche `WindowInputOwner` (finestra Win32) e `make_installed_music_period_calls` (WinMM) rifiutano esplicitamente con un'eccezione. Il rifiuto del periodo avviene *prima* del binding, perché `begin`/`end` sono `noexcept`.

**Verifica.** `platform_audio_null_contracts` (15 controlli) controlla il dispositivo e lo stadio `462146` su una vera `RaceSessionPlatform`. Dalla Fase 2.1 si collega e passa su arm64 e x86-64. Prima l'avevo verificato solo con uno stub fuori dal repository.

Dalla Fase 2.1 si collegano anche `vehicle_ai_automatic_tests`/`_oracle`, `contact_rail_oracle`, `contact_ai_stunts_oracle` e `vehicle_tick_routes_oracle`. Richiedono dati o corpus che qui mancano.

### F. Test rimasti indietro rispetto ai sorgenti (probabilmente rotti anche su Windows)

| Test | Dove | Perché non può passare con nessun compilatore |
|---|---|---|
| `contact_solver_oracle` (non compila) | `tests/contact_sphere_cast_fixture.hpp:16` | la lambda accetta `std::optional<uint32_t>&`, ma i campi sono `ContactGeometryPointer` |
| `vehicle_presentation_frame_tests` (non compila) | `tests/vehicle_presentation_source_image.hpp:32` | `static_assert(is_trivially_copyable)` su tipi che contengono `std::weak_ptr` |
| `retail_frontend_navigation_initialization_contracts` | test, riga 54 | si aspetta che `0x5ff3e7` venga rifiutato, ma `selection_time_scratch` copre `0x5FF3A8..0x5FF3E7` (`retail_frontend_state.hpp:469`) |
| `retail_frontend_initialization_contracts` | test, riga 306 | si aspetta che `0x5df414` venga rifiutato, ma appartiene a `background_text_5df414` (`retail_frontend_state.cpp:131`) |
| `source_boot_config_receiving` | test, riga 152 | si aspetta un'eccezione a `0x42c59d` sul secondo buffer. `discarded_game_settings_probe()` (`source_boot_config.cpp:90`) ammette di proposito il confronto tra generazioni, poi `publish_end()` sostituisce il confine |

Le ultime tre le ho identificate compilando una copia del test con una stampa diagnostica. Il codice che decide è indipendente dalla piattaforma. Non le ho modificate (regola 2).

### G. Assembly

Vedi "Fase 2" sopra: tutti i 51 file hanno una forma C++ verificata. Fuori da Windows nessun eseguibile portabile resta bloccato al link per colpa dell'assembly.

### Warning (in ordine, nessuno blocca)

- GCC: `-Wmisleading-indentation` 57, `-Wclass-memaccess` 35, `-Wrange-loop-construct` 3, `-Wdangling-reference` 1. Sono tutti in file che non ho toccato.
- Apple Clang: 5 `-Wnontrivial-memcall`, nel test F `vehicle_presentation_*`.
- `-Wmissing-field-initializers` in `src/source_scene_crt_power.cpp:36` (`PowerRun run{&input, &storage.bypass_636528};`) e in `src/source_script_path_formatter.cpp`: codice originale, compilato per la prima volta fuori da Windows; non modificato.
- Clang 18: 0.

Non li ho corretti in massa (regola 7: niente diff rumorosi su file non toccati).

## Numerica e piattaforma: cose già verificate

- Nel C++ non c'è nessun `long double`. Gli intermedi x87 dell'originale sono rappresentati in binary64 (`src/vehicle.cpp:12`); solo l'assembly usa l'FPU x87.
- `-ffp-contract=off` è presente in tutte le unità di compilazione. È essenziale su arm64, dove l'FMA esiste sempre.
- `long double` è a 80 bit su Linux x86-64, a 128 bit (software) su Linux aarch64, a 64 bit su macOS arm64. Conterà per i sostituti dell'assembly x87.
- `include/sgn/detail/pass_parallel.hpp` ora passa lo stato FP ai thread con MXCSR su x86 e con `<cfenv>` (FPCR/FPSR) altrove, verificato da `pass_parallel_fp_contracts`.
- `include/sgn/source_ring_x87.hpp` (`<intrin.h>`) resta specifico di x86 e viene usato solo nel blocco Windows.

## Blocchi ancora solo-Windows

- D3D12 (`renderer`, `polygon_d3d12`, `material_d3d12`, `host_*_d3d12`, `gpu_world_d3d12`);
- XAudio2, DirectSound e WinMM (`platform_audio*`, `source_music_*`);
- DirectInput e force feedback;
- finestra e tempo Win32 (`main.cpp`, `source_host_*_win32`, `source_outer_counter_win32`);
- CRT nativa e numerica x87 (`source_native_crt`, `source_numeric_win64`, `source_viewport_win64`);
- in `race_session`: renderer D3D12, menu, input Win32 (i suoi 10 `.asm` hanno ora una forma C++);
- i 51 file MASM restano la build Windows; fuori da Windows ognuno ha la sua traduzione verificata.

## Decisioni prese

1. Git: commit di base con i sorgenti originali, lavoro sul branch `port/macos-linux`.
2. Toolchain di riferimento: Docker Ubuntu 24.04 (GCC 14, Clang 18), aarch64 e x86-64, più macOS nativo.
3. **Il percorso Windows resta identico** in questi modi:
   - il cablaggio portabile sta in `cmake/portable_host_wiring.cmake`, che fa `return()` quando il blocco Windows runtime è attivo, così ordine dei sorgenti e righe di link MSVC non cambiano;
   - nel codice si usa l'idioma `#ifdef _WIN32 … #else … #endif` già presente nel repo (`host_load_timeline.cpp`), con il ramo Windows testualmente invariato.
4. Inizio dello strato `platform/` (`include/sgn/platform/`, `src/platform/`). Per ora contiene solo la traduzione `errno` → codice Win32.
5. Fino alla Fase 3, audio, finestra e timer WinMM fuori da Windows si comportano come un PC senza hardware audio e senza finestra: rifiutano o falliscono come Windows, senza simulare successi.
6. Frame trace (diagnostica R34) senza DXGI fuori da Windows: ogni hook resta no-op, come l'header documenta quando non c'è una Session.
7. I test che richiedono dati assenti sono `DISABLED` e non esclusi, così restano visibili nel report.
8. Fase 2, istruzioni trascendenti x87: funzioni arrotondate correttamente (CORE-MATH approvata solo per queste), con i sorgenti nel repository in `third_party/core-math`. Vedi "Decisioni sulle istruzioni trascendenti e sui NaN".
9. Fase 2, NaN: accettati e documentati. Bit-esattezza garantita per gli input senza NaN.

## Da verificare su Windows (non posso farlo io)

```bat
cmake --build <build-windows> && ctest --test-dir <build-windows> --output-on-failure
```

- `persistence_source_transport_contracts` (nuovo): deve passare, perché conferma che i codici attesi (3, 183, 18) sono quelli dell'API Win32 reale.
- tutti i `*_portable_contracts` (nuovi: `source_sprite_packet`, `source_world_lighting`, `source_vehicle_draw_graph`, `source_vehicle_strip_producer`, `source_race_scene_small_children`, `source_vehicle_update_dispatch`, `source_impact_particle_update`, `source_race_hud_draw`, `source_ring_x87`, `source_race_ring_render`, `source_vehicle_draw_presentation`, `source_menu_option_fild`, `source_catalog_draw`, `source_camera_store`, `source_gameplay_scale`, `source_application_clock`, `source_arcade_score`, `source_select_team`, `source_unlock_draw`, `source_campaign_score`, `source_model_strength`, `source_core_race_demo`, `source_vehicle_bootstrap`, `source_native_crt_fpu`, `source_scene_uv`, `source_trail_packet_writer`, `source_race_config`, `source_menu_fill`, `source_race_view_stage`, `source_level_settings`, `source_replay_normalize`, `source_scene_lights`, `source_music_buffer_size`, `source_world_submission`, `source_modify`, `source_cold_vehicle_state`, `source_texture_motion`, `source_audio_region`, `source_race_lifecycle`, `source_score_popup_update`): devono passare e stampare `"native_asm_compared":true`, che è il confronto bit a bit delle traduzioni C++ con l'assembly eseguito davvero dall'FPU x87. Stampano anche quanti casi NaN hanno payload diversi (decisione B).
- `source_ring_x87_portable_contracts` stampa anche una riga `host x87 unit:` con il confronto dell'unità software con l'FPU reale: deve avere `"nan_payload_differences":0`. Un valore diverso da 0 vuol dire che l'x87, con due NaN dallo stesso significando, non tiene la destinazione come ho supposto (caso dichiarato non verificato).
- `world_vertex_kernels_x87_contracts` (nuovo): confronta i kernel R19 con l'interprete dell'`.asm`; deve passare anche con MSVC.
- `pass_parallel_fp_contracts` (nuovo). Su Windows `pass_parallel.hpp` esegue le stesse istruzioni MXCSR di prima, solo raccolte in `PassFpEnvironment`: il test lo verifica, e il gioco deve comportarsi come prima.
- `persistence_host_contracts`: deve continuare a passare (il test ora usa helper per la preparazione).
- `contact_solver_oracle` e `vehicle_presentation_frame_tests` non dovrebbero compilare nemmeno con MSVC; `retail_frontend_initialization_contracts`, `retail_frontend_navigation_initialization_contracts` e `source_boot_config_receiving` dovrebbero fallire anche lì.
- Il gioco `StuntGP_NEW` deve compilare e partire come prima.
