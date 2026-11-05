# Fase 4: proposta per il renderer (Vulkan, poi Metal)

Stato: **approvata con le decisioni in fondo** (3 novembre 2026). Nessun codice della Fase 4 è stato ancora scritto.

## Come disegna oggi il gioco

Il gioco originale usava Direct3D dell'epoca in modalità "immediata": cambia stati, sceglie texture, disegna triangoli già trasformati. Il port Windows **cattura** queste chiamate in strutture indipendenti dall'API e poi le **traduce** in D3D12:

| Livello | File | Righe | Dipende dall'API? |
|---|---|---|---|
| Cattura dei comandi: render state, texture, texture stage state, draw con vertici FVF 0x2C4 (posizione già proiettata XYZRHW, colore diffuso e speculare, due coppie UV) | `polygon_command_capture`, `polygon_submission`, `polygon_device_context` | ~600 | solo in parte: `polygon_command_capture` compila già su Mac e Linux; `polygon_submission` e `polygon_device_context` includono `polygon_d3d12.hpp` (quindi `d3d12.h`) per `PolygonDeviceState` (corretto nel 4.1a: spostato in `polygon_device_state.hpp`) |
| Pianificazione e registrazione: stati → pipeline, combinazione dei due stadi texture, alpha test, campionatori, raggruppamento dei draw, upload dei vertici | `polygon_d3d12.cpp` | ~2800 | **sì**, ma la parte di pianificazione è logica pura mescolata alle chiamate D3D12 |
| Texture: parole A1R5G5B5 della texture originale, profilo di conversione (bordi, espansione a 8 bit, mip) | `polygon_d3d12`, `host_texture_upscale_d3d12`, `material_d3d12` | ~500 | in parte |
| Presentazione: post-processing (bloom ecc.), ridimensionamento, widescreen, interpolazione dei fotogrammi, ri-proiezione | `renderer.cpp`, `host_presentation_presenter.cpp`, `host_post_process_d3d12.cpp`, `gpu_world_d3d12.cpp` | ~7600 | sì |

Gli shader sono HLSL dentro il C++ (per esempio `polygon_d3d12.cpp:117`): uno shader unico riproduce la pipeline fissa di Direct3D (due stadi texture con operazioni MODULATE/ADD/…, speculare, alpha test).

## Il punto di taglio: `IRenderBackend`

Propongo di separare **cosa** disegnare (logica pura, condivisa) da **come** (l'API):

```
cattura (esiste)  ->  PIANO (nuovo, puro C++)  ->  IRenderBackend
                       stati risolti, pipeline,      D3D12 (Windows)
                       draw raggruppati, texture     Vulkan (Linux, Mac via MoltenVK)
                                                     Metal (Mac, dopo)
```

- **Piano** (`PolygonPlan`): per ogni fotogramma l'elenco dei draw con lo stato completo e risolto (blend, depth, cull, alpha test, i due stadi texture, campionatori, intervalli di vertici e indici). È testabile **senza GPU** e su tutte le piattaforme lo stesso piano produce lo stesso risultato.
- **`IRenderBackend`**, minima:
  ```cpp
  class IRenderBackend {
  public:
      virtual ~IRenderBackend() = default;
      virtual BackendInfo info() const = 0;                       // nome, limiti, formati
      virtual TextureHandle create_texture(const TextureDesc &) = 0;          // A1R5G5B5 o RGBA8 + mip
      virtual void update_texture(TextureHandle, std::span<const std::byte>) = 0;
      virtual void destroy_texture(TextureHandle) = 0;
      virtual bool begin_frame(Extent target) = 0;                // false: finestra ridotta o swapchain da ricreare
      virtual void draw(const PolygonPlan &) = 0;                 // il piano di un fotogramma
      virtual void end_frame() = 0;                               // presenta
  };
  ```
  La presentazione avanzata (post-processing, interpolazione, widescreen) arriva dopo, come passi a sé.

## Perché Vulkan per primo, e le differenze con Metal (da imparare)

**Vulkan** è esplicito: niente è implicito, niente è gratis.
- **Oggetti:** istanza → dispositivo fisico → dispositivo logico e code; swapchain per presentare; pipeline con tutto lo stato fisso "cotto" dentro, come i PSO di D3D12 (per noi è un vantaggio: il codice Windows pensa già in PSO).
- **Risorse:** memoria allocata a mano (heap, tipi di memoria), descrittori (descriptor set) per legare texture e buffer agli shader.
- **Sincronizzazione esplicita:** barriere tra usi di un'immagine, semafori tra GPU e presentazione, fence tra CPU e GPU. È la parte più difficile e quella che insegna di più.
- **Gira ovunque:** Linux nativo, Windows, Mac tramite **MoltenVK**, che traduce Vulkan in Metal. Nei test su Linux posso usare **lavapipe** (Vulkan software di Mesa), quindi il renderer si può testare anche in Docker senza GPU.

**Metal** è esplicito ma più comodo:
- **Oggetti:** coda di comandi → command buffer → encoder (di render, di calcolo, di copia).
- **Pipeline:** anche Metal ha pipeline state object, ma lo stato di profondità e stencil è un oggetto separato.
- **Memoria e sincronizzazione:** gestite in gran parte dal driver, con il tracciamento automatico degli accessi alle risorse. Molta meno sincronizzazione da scrivere.
- **Apple Silicon:** memoria unificata (CPU e GPU vedono la stessa memoria) e GPU **a tile** (TBDR): contano le azioni di load/store dei render pass, e un render pass mal configurato costa banda.
- **Shader:** in MSL (Metal Shading Language).

**Ordine:** Vulkan prima, perché con un solo backend copre Linux e Mac. Metal dopo: prestazioni native su Mac, niente strato di traduzione, e il confronto diretto tra le due API.

## Passi proposti (ognuno con test e verifica sulle cinque configurazioni)

| Passo | Contenuto | Verifica |
|---|---|---|
| 4.1 | `PolygonPlan`: la pianificazione estratta da `polygon_d3d12.cpp` in C++ puro | test del piano su comandi sintetici; su Windows il backend D3D12 registra dal piano e deve dare gli stessi PSO, stati e draw di prima (da verificare da te) |
| 4.2 | `IRenderBackend` + Vulkan minimo: istanza, dispositivo, swapchain sulla finestra SDL3, pulizia dello schermo | lavapipe in Docker (offscreen), MoltenVK sul Mac |
| 4.3 | Texture e campionatori Vulkan dalle parole A1R5G5B5, con lo stesso profilo di conversione | readback dei pixel |
| 4.4 | Lo shader della pipeline fissa in Vulkan e i draw del piano | immagini di riferimento renderizzate offscreen da fotogrammi sintetici, confrontate con una tolleranza dichiarata |
| 4.5 | Presentazione: ridimensionamento, widescreen, post-processing, interpolazione | come 4.4 |
| 4.6 | Il gioco assemblato: ciclo principale su `SdlWindowMessageLoop`, `WindowInputOwner` e `Win32MenuDirectInputStartup` portabili | primo avvio vero su Linux e Mac (servono i dati retail, che qui mancano: la prova la fai tu) |
| 4.7 | Backend Metal | stesse immagini di riferimento |

**Bit-esattezza:** le GPU non sono bit-esatte tra loro, nemmeno D3D12 tra due schede diverse. Il piano invece è esatto: stesso input, stesso piano su ogni piattaforma, e questo lo verifico bit per bit. Per i pixel dichiaro tolleranze per ogni test.

## Decisioni che spettano a te

1. **Dipendenze esterne** (regola 7):
   - Vulkan: header, loader e, sul Mac, MoltenVK (Homebrew: `vulkan-headers`, `vulkan-loader`, `molten-vk`; in Docker: pacchetti apt, più `mesa-vulkan-drivers` per lavapipe).
   - Compilatore degli shader. Proposta: **DXC** (il compilatore HLSL di Microsoft, che produce anche SPIR-V), così gli shader restano **una sola sorgente HLSL**, la stessa di Windows. Più avanti **SPIRV-Cross** per ricavare MSL per Metal. Alternativa: riscrivere gli shader in GLSL e usare glslang.
   - Facoltativa: **VMA** (Vulkan Memory Allocator, un solo header) per la memoria.
2. **Estrarre il piano dal codice D3D12** (tocca `polygon_d3d12.cpp`, cioè il percorso Windows) oppure **duplicarlo** in un pianificatore portabile. L'estrazione dà una sola fonte di verità, ma richiede che tu verifichi Windows a ogni passo. La duplicazione lascia Windows intatto, ma le due copie possono divergere.
3. **Versione di Vulkan:** 1.2 con l'estensione dynamic rendering (supportata da MoltenVK e lavapipe) oppure 1.3.

## Decisioni prese (3 novembre 2026)

- **Dipendenze approvate:** Vulkan (header e loader; sul Mac MoltenVK 1.4.2 da Homebrew, che supporta Vulkan 1.3), lavapipe in Docker per i test, SPIRV-Cross più avanti per Metal, VMA per la memoria.
- **Shader:** una sola sorgente HLSL, la stessa di Windows. DXC non c'è né su Homebrew né in Ubuntu 24.04, quindi gli shader si compilano in SPIR-V con il front-end HLSL di **glslang** (Homebrew `glslang`, apt `glslang-tools`), durante la build.
- **Piano dei draw:** **estratto** da `polygon_d3d12.cpp` e condiviso con Windows. Il backend D3D12 registra dal piano; a ogni passo che tocca il percorso Windows serve una tua build e una prova su Windows.
- **Vulkan 1.3** come base (dynamic rendering e synchronization2 nel nucleo).
