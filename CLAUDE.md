# Prompt per Claude Code: porting di StuntGP_NEW su macOS (arm64) e Linux

> Come usarlo: metti questo file nella root del progetto come `CLAUDE.md` (Claude Code lo legge a ogni sessione), oppure incollalo come primo messaggio. Poi scrivi: "Parti dalla Fase 0".

---

## Contesto

Questo repository è un progetto C++23 costruito con CMake (`CMakeLists.txt` + `cmake/*.cmake`, sorgenti in `src/`, `include/`, `tests/`, `tools/`). Oggi funziona **solo su Windows x64** (D3D12, XAudio2, `winmm`, Win32, MASM, flag MSVC). Il mio obiettivo è portare la **maggior parte del codice** su **macOS Apple Silicon (arm64)** e **Linux**. È un progetto personale a lungo termine: contano correttezza e piccoli passi, non la velocità. Lo uso anche per imparare Vulkan e Metal.

Io lavoro in CLion su un Mac M-series. Tu lavori sul codice e nella shell. Non puoi vedere il mio Mac: dove serve un risultato da arm64 (ad esempio `ctest` su macOS) chiedimelo e dimmi esattamente quale comando lanciare.

## Fatti già verificati (non rifarli da zero)

- Il target `race_session` esiste solo dentro `if(WIN32 AND SGN_BUILD_RUNTIME)`. Il `CMakeLists.txt` è già stato corretto: tutto ciò che dipende da `race_session` è dentro quel blocco, e `-Werror` sui compilatori non-MSVC è controllato da `SGN_WARNINGS_AS_ERRORS` (default `OFF`). Su Linux, `cmake -G Ninja` ora arriva a "Configuring done". **Non rovinare questa parte e non cambiare il comportamento del ramo MSVC.**
- In `src/` ci sono **52 file `*_x64.asm`** (sintassi MASM x86-64), più `tests/source_viewport_test_seed.asm`. Alcuni sono sorgenti di librerie che dovrebbero essere portabili (es. `retail_lighting` con `source_sprite_packet_x64.asm`, `source_world_lighting`, `source_world_frame_consumers`). Il progetto dichiara solo `LANGUAGES CXX`, quindi fuori da Windows quei file non vengono compilati e il link fallirà.
- Circa **55 file** includono header Windows/DirectX (`windows.h`, `d3d12.h`, `dxgi`, `xaudio2`, `mmsystem`, ...) e circa **14** usano `_MSC_VER`, `__declspec` o `_WIN32`. Circa **134** file contengono tracce di x87 / `long double`.
- Il progetto è una ricostruzione fedele di un eseguibile originale, verificata con test "oracle" e con `docs/PORT-FIXES.md` (bug dell'originale corretti di proposito, ognuno descritto a parte). La **bit-esattezza** conta: l'originale usa l'FPU x87 a 80 bit e `-ffp-contract=off` è impostato apposta.
- Nello zip **mancano** `data/retail` e `evidence/`. I test che li leggono non possono passare qui; non è un bug del porting.

## Regole che valgono sempre

1. **Comportamento invariato.** Il porting non cambia la logica di gioco, la fisica, l'ordine delle operazioni in virgola mobile o i risultati. Non "migliorare" nulla. Non toccare la semantica descritta in `docs/PORT-FIXES.md`.
2. **I test sono la verità.** Non modificare né disattivare un test per farlo passare. Se un test dipende da file assenti (`data/retail`, `evidence/`, `StuntGP_D3D.exe`), condizionalo in CMake con `if(EXISTS ...)` e dichiaralo "saltato per dati mancanti" nel report, senza inventare dati.
3. **Windows deve continuare a funzionare.** Ogni modifica deve lasciare identico il percorso MSVC/D3D12. L'assembly MASM **non si cancella**: si aggiunge un'alternativa C++ e CMake sceglie (asm su Windows x64, C++ altrove).
4. **Un cambiamento per volta, commit piccoli**, su un branch (`port/macos-linux`). Dopo ogni passo: configura, compila, lancia `ctest`, e confronta con il passo prima. Mai grandi riscritture in un colpo solo.
5. **Niente supposizioni sulle cose che non vedi.** Se non puoi verificare qualcosa (arm64, Apple Clang, dati mancanti), scrivilo chiaramente e chiedimi di provarlo.
6. Mantieni uno stato leggibile in `docs/PORTING-STATUS.md`: tabella target → (compila? / test passano? / note), elenco dei blocchi ancora Windows-only, decisioni prese.
7. Convenzioni: i fine riga del repo sono misti; non convertire in massa i file che non tocchi (diff rumorosi). Non aggiungere dipendenze esterne senza chiedermelo.

## Piano a fasi (fermati e riferisci alla fine di ogni fase)

### Fase 0: baseline su Linux
- Configura e compila con Ninja, prima con GCC e poi con Clang (`-DCMAKE_BUILD_TYPE=Debug`), con `ninja -k 0` per vedere *tutti* gli errori.
- Lancia `ctest --output-on-failure`.
- Scrivi `docs/PORTING-STATUS.md` con: target che compilano, target che falliscono (raggruppati per causa: header Windows, assembly mancante, warning, differenza numerica, dati mancanti), test verdi e rossi.
- Non correggere ancora niente di grosso: questa fase produce la mappa.

### Fase 1: ripulire il codice portabile
- Sostituisci nei sorgenti non-rendering gli usi diretti di API Windows con equivalenti standard o con un piccolo strato `platform/` (tempo, file, percorsi, thread). Parti dai file che bloccano più target.
- Isola ciò che è davvero Windows (D3D12, XAudio2, Win32, force feedback) dietro interfacce o `#if`, **senza** cambiare il comportamento su Windows.
- Stampa warning in ordine; non attivare `SGN_WARNINGS_AS_ERRORS` finché i target portabili non sono puliti.

### Fase 2: i 52 file assembly
- Ordina i file per: (a) quelli dentro librerie che bloccano molti target, (b) quelli piccoli e autonomi. Parti dai più piccoli per fissare il metodo.
- Per ognuno: leggi il `.asm` e la funzione C++ chiamante, scrivi un'implementazione C++ equivalente (`*_portable.cpp` o simile) che mantenga **ordine delle operazioni, arrotondamenti e scritture**, e in CMake scegli asm su `WIN32` + MSVC x64 e C++ negli altri casi.
- Verifica con i test oracle esistenti. Dove non esiste un test per quella funzione, **scrivi un test differenziale** (stessi input → output identico bit a bit) invece di fidarti della lettura.
- **x87 / 80 bit:** su Linux x86-64 `long double` è a 80 bit e dovrebbe combaciare. Su macOS arm64 è a 64 bit e può differire all'ultimo bit. Introduci un'unica astrazione (ad esempio un tipo `float80` software o Berkeley SoftFloat, dietro un'interfaccia) da usare solo dove la bit-esattezza è richiesta, e documenta quali funzioni ne hanno bisogno. Non sostituire `long double` con `double` alla cieca.
- Aggiorna `docs/PORTING-STATUS.md` a ogni file completato.

### Fase 3: strato piattaforma (**prima di iniziare, chiedimi conferma**)
- Proponi un design per finestra e input (SDL3 o GLFW) e audio (SDL3 audio o miniaudio) e fammi scegliere. Il force feedback può essere disattivato su macOS/Linux.

### Fase 4: renderer (**prima di iniziare, chiedimi conferma**)
- Punto di taglio naturale: `polygon_command_capture` e `polygon_submission` producono comandi indipendenti dall'API. Proponi un'interfaccia `IRenderBackend` minima.
- Ordine: Vulkan per primo (Linux nativo, macOS via MoltenVK), Metal dopo. Spiegami le scelte, perché voglio capire le differenze tra le due API.

### Fase 5: Linux e rifinitura
- GCC e Clang entrambi verdi, warning sistemati, `SGN_WARNINGS_AS_ERRORS=ON` solo sui target portabili.

## Come riferire

A fine di ogni fase scrivi: cosa hai cambiato (file e motivo), cosa compila, `ctest` prima/dopo, cosa **non** hai potuto verificare e cosa devo provare io sul Mac (con il comando esatto). Poi fermati e aspetta il mio via libera per la fase successiva.
