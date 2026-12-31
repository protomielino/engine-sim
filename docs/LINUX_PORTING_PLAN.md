# Piano di porting di engine-sim da Windows a Linux

> Documento di lavoro per la migrazione del progetto **engine-sim** (AngeTheGreat) da build/run solo Windows/MSVC a Linux nativo.
>
> - Data creazione: 2026-12-31
> - Percorso reale del progetto: `/home/plinio/Documents/projects/engine-sim`
>   (la vecchia path `~/Desktop/engine-sim` non esiste più; l'ambiente di sessione può ancora riportarla come working directory di default: usare sempre la path nuova)
> - Stato: **Fase 0-4 + primo check Fase 5 completati (2026-12-31): l'app si avvia, la finestra è visibile e renderizza la UI del motore di default (Subaru EJ25) a 60 FPS; memoria piatta ~148 MB. Restano verifica audio reale/interazione e rifinitura cosmetica scaling UI 720p.**
> - Build dir di lavoro: `build/` (gitignorata), configurata con i default dopo la Fase 0
> - Branch submodule: delta-studio `linux-port` (`b73a565`), piranha `linux-port` (`9a003c8`), scs `linux-port` (`dbdbb9d`)
> - Eseguibile: `build/engine-sim-app` (lanciare da `build/` per i path relativi `../assets`, `../es`, `../dependencies/...`)
> - Albero: clone fresco di upstream, working tree pulito; nessun lavoro di porting precedente presente in questa copia (verificato: reflog solo clone, nessun branch/stash locale, nessun file `yds_sdl_*` nel disco, cestino vuoto).

---

## 1. Obiettivo e ambito

### Obiettivo

Compilare ed eseguire `engine-sim-app` su Linux (x86_64) con toolchain nativa (GCC/CMake/Make), mantenendo:

- il comportamento del simulatore fisico e del sintetizzatore audio;
- la build Windows/MSVC funzionante (modifiche sempre guardate da `_WIN32` / `if(WIN32)`);
- la struttura a submodule e lo stile del codice esistente;
- avanzamenti piccoli e tracciabili con commit separati per fase.

### Non-obiettivi (per ora)

- Non riscrivere il motore fisico, il sintetizzatore o il renderer.
- Non cambiare libreria grafica/audio per scelta architetturale: si usa **SDL2**, già dipendenza del progetto e già usata dal backend OpenGL di delta-studio per caricare le immagini.
- Non realizzare pacchetti AppImage/deb (Fase 5 avanzata).
- Non attivare Discord Rich Presence su Linux (la `.lib` è MSVC-only; resta opzione Windows).
- Non attivare la cattura video `DTV` (richiede FFmpeg dev, non installato; opzione OFF di default).

---

## 2. Versioni e riferimenti dell'albero

Repository padre `engine-sim`:

- HEAD: `85f7c3b` — "Update README.md" (master upstream)
- Versione applicazione: stringa `0.1.12a` in `src/engine_sim_application.cpp:27`

Submodule pinned (da `git submodule status`):

| Submodule | SHA | Note |
|---|---|---|
| `dependencies/submodules/delta-studio` | `b7d0a046733b924d12706baf1e5e59ba427aa7b1` | branch `feature/I29_window_size_placement-55-gb7d0a046` |
| `dependencies/submodules/simple-2d-constraint-solver` | `e009f4ff1c9c4c5874e865e893cdb62e208fb2b3` | |
| `dependencies/submodules/piranha` | `432f0b122bb1663b686c553c7e7269300afac3bc` | tag `v0.0.10a-46-g432f0b12` |
| `dependencies/submodules/csv-io` | `2112c55e1e831c8f7a1b91de23722b7926ad3d00` | |
| `dependencies/submodules/direct-to-video` | `19f939c88d740d9e42755d6191daff5719be198f` | usato solo con `DTV=ON` |

### Ambiente Linux verificato

- OS: Ubuntu (kernel non rilevato), GCC/G++ `15.3.0-4ubuntu1`, CMake `4.3.4`, `make`, `flex`, `bison` presenti; `ninja` assente.
- SDL2 `2.32.70`, SDL2_image `2.8.12` (pkg-config e CMake config).
- Boost `1.90.0` (componente `filesystem`; CMake config package).
- OpenGL: Mesa `26.2.4-1ubuntu1`, Intel UHD Graphics 730 (ADL-S GT1), OpenGL `4.6` Compatibility Profile. Gli shader del progetto sono `#version 420` → requisito minimo GL 4.2, soddisfatto.
- Audio: OpenAL, ALSA, PulseAudio presenti (il backend previsto è comunque SDL audio).
- FFmpeg dev (`libavcodec` ecc.) **assente**.
- CPU: 8 core.

---

## 3. Architettura e mappa delle dipendenze

### 3.1 Cosa contiene engine-sim

- `src/`, `include/`: simulatore motore/fisica, sintesi audio, UI e gauge. **Nessuna inclusione diretta di `windows.h`** nel codice proprio (verificato con grep).
- `scripting/`: interprete/compile dei file `.mr` tramite **piranha**.
- `src/main.cpp`: **unico punto di ingresso specifico Windows**:
  ```cpp
  int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
      EngineSimApplication application;
      application.initialize((void *)&hInstance, ysContextObject::DeviceAPI::DirectX11);
      application.run();
      application.destroy();
      return 0;
  }
  ```
- `src/engine_sim_application.cpp:91` `EngineSimApplication::initialize(void *instance, DeviceAPI api)`:
  - calcola `modulePath` tramite `dbasic::GetModulePath()` (implementazione Windows in delta);
  - legge opzionalmente `delta.conf` accanto all'eseguibile (due righe: engine path, asset path);
  - default: `enginePath = "../dependencies/submodules/delta-studio/engines/basic"`, `m_assetPath = "../assets"`;
  - crea la finestra con `m_engine.CreateGameWindow(settings)` (1920x1080, Windowed);
  - crea buffer/sorgente audio con `m_engine.GetAudioDevice()->CreateBuffer/CreateSource` (44100 Hz, mono, 16 bit);
  - il flusso audio è scritto in `EngineSimApplication` (circa righe 254-301) tramite `ysAudioSource::LockBufferSegment/UnlockBufferSegments` su un ring buffer proprio (`AudioBuffer`).
- Input usato dall'app: `m_engine.IsKeyDown(ysKey::Code::*)`, `ProcessKeyDown(...)`, `GetMouseWheel()` (tasti N1..N5, F1/F2/F3, Escape, Return, Tab, F, Insert, frecce, Space, Z/X/C/V/B/N/G/Q/W/ecc.).

### 3.2 Cosa contiene delta-studio (il collo di bottiglia)

`delta-studio` è il motore di piattaforma/grafica/audio di Ange. Ha un'architettura ad astrazione con factory:

- `ysWindowSystem::CreateWindowSystem(..., Platform)` — `src/yds_window_system.cpp:38`;
- `ysInputSystem::CreateInputSystem(..., Platform)` — `src/yds_input_system.cpp:20`;
- `ysAudioSystem::CreateAudioSystem(..., API)` — `src/yds_audio_system.cpp:18`;
- `ysDevice::CreateDevice(..., DeviceAPI)` — `src/yds_device.cpp:40`, con `DeviceAPI::OpenGL4_0` che crea `ysOpenGLDevice`.

Però il motore basic **seleziona hardcoded i backend Windows** in `engines/basic/src/delta_engine.cpp`:

- riga ~102: `CreateWindowSystem(..., Platform::Windows)`;
- riga ~120: `CreateInputSystem(..., Platform::Windows)`;
- riga ~132: `CreateAudioSystem(..., API::DirectSound8)`.

Backend presenti nel submodule:

| Backend | File | Righe circa | Riutilizzabile su Linux? |
|---|---|---:|---|
| OpenGL device | `src/yds_opengl_device.cpp` (+ buffer/shader/texture/…) | ~1.720 (device 1305) | Sì, quasi tutto |
| Contesto OpenGL WGL | `src/yds_opengl_windows_context.cpp` | 322 | No: da sostituire con contesto SDL/GLX |
| Finestra/sistema/monitor Windows | `yds_windows_window*.cpp`, `yds_windows_monitor.cpp` | ~490 | No: backend SDL |
| Input Windows + keymap | `yds_windows_input_system.cpp`, `yds_windows_input_device.cpp`, `yds_windows_key_maps.cpp` | ~460 | No: backend SDL + keymap |
| Audio DirectSound8 | `yds_ds8_system/device/audio_buffer/audio_source.cpp` | ~470 | No: backend SDL audio |
| Wave file MMIO | `yds_windows_audio_wave_file.cpp` + header che include `<Windows.h>` | 123 | No: parser WAV neutro/SDL |
| Timing | `src/yds_timing.cpp` (`windows.h`, `mmsystem.h`, `__rdtsc`) | 114 | Riscrivere con `std::chrono` |
| D3D10/11, Vulkan-WGL | `yds_d3d*`, `yds_vulkan_windows_context.cpp` | molte | Esclusi dalla build Linux |

Nota critica: `include/yds_core.h` include `yds_windows_audio_wave_file.h`, che include `<Windows.h>`. Quindi anche i TU di engine-sim che includono `delta.h` → `yds_core.h` vedono Windows.h finché quell'header non viene reso neutro/sostituito.

Lo shader set di delta-basic ha già **sia HLSL sia GLSL**:

- `engines/basic/shaders/hlsl/*.fx`
- `engines/basic/shaders/glsl/delta_engine_shader.vert/.frag`, `delta_console_shader.*`, `delta_saq_shader.*` (`#version 420`)
- la selezione percorso è in `delta_engine.cpp` circa righe 350-380 (`/hlsl/...` vs `/glsl/...`).

### 3.3 Build system attuale

- Root `CMakeLists.txt` (321 righe): definisce `engine-sim` (static), `engine-sim-script-interpreter` (static, se `PIRANHA_ENABLED`), wrapper `discord` (se `DISCORD_ENABLED`), `engine-sim-app` (`add_executable(... WIN32 ...)`), `engine-sim-test`; infine `add_subdirectory(dependencies)` a riga 302.
- Opzioni root: `DTV=OFF`, `PIRANHA_ENABLED=ON`, `DISCORD_ENABLED=ON`.
- `dependencies/CMakeLists.txt` → `add_subdirectory(submodules)`; `dependencies/submodules/CMakeLists.txt` aggiunge delta-studio, simple-2d-constraint-solver, csv-io, direct-to-video (solo DTV), piranha.
- `delta-studio/CMakeLists.txt`: C++11; `find_package(SDL2 REQUIRED)` + `SDL2_image` + `Boost filesystem`; include le librerie bundled D3DX/DXGI/DirectSound/Vulkan/OpenGL/stb; l'elenco `delta-core` contiene **tutti** i file (Windows compresi) e le link library sono Windows-only e incondizionate: `d3d9 d3d10 d3d11`, `d3dx*.lib`, `DxErr.lib`, `dxgi.lib`, `dxguid.lib`, `dsound.lib`, `vulkan-1.lib`, `winmm`, `OpenGL32`, più SDL2 e Boost.
- GoogleTest: root, piranha e scs fanno `FetchContent_Declare` dello **stesso zip pinnato** (`609281088cfefc76f9d0ce82e1ff6c30cc3591e5.zip`, 2021).

### 3.4 Risorse runtime

- `assets/` (6.6 MB): `main.mr`, `engines/`, `part-library/`, `sound-library/`, `themes/`, `assets.ysce`, `assets.dia`.
- `es/`: 28 file `.mr` della libreria script di engine-sim; i search path sono in `scripting/src/compiler.cpp:25-27`: `../../es/`, `../es/`, `es/`.
- Font e shader in `dependencies/submodules/delta-studio/engines/basic/`.
- `configuration/delta.conf` contiene due righe in stile installazione (`/delta` e `/assets`) e **non viene copiato** in build da CMake. In assenza di `delta.conf` accanto all'eseguibile valgono i path relativi di default.

---

## 4. Evidenze dalla build di prova (log in `/tmp/opencode/`)

Sonde eseguite con build dir **fuori dall'albero** (`/tmp/opencode/esim-cfg2`), per non modificare il progetto.

### 4.1 Configure

- Configure fresco con opzioni di default: **FALLISCE** in `googletest-src/CMakeLists.txt:4`:
  `Compatibility with CMake < 3.5 has been removed from CMake.`
- Con `-DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DDISCORD_ENABLED=OFF`: **configure OK** (`Configuring done`, `Generating done`); trovati SDL2, SDL2_image, Boost 1.90.

### 4.2 Compilazione librerie pure

Comando: `cmake --build ... --target simple-2d-constraint-solver csv-io piranha -j8 -- -k`

- `csv-io`: **OK**, prodotto `libcsv-io.a`.
- `simple-2d-constraint-solver`: errori `'__forceinline' does not name a type` in:
  - `include/matrix.h:20,27,34,63` (4 occorrenze),
  - `include/constraint.h:31`,
  - `include/sparse_matrix.h:264,265` (e cascate su `Matrix::get/set`),
  - `include/gaussian_elimination_sle_solver.h` (1).
  Le centinaia di errori successivi (`Matrix has no member named 'get'`, `no matching function ... set`) sono cascate dal parsing fallito di `__forceinline`.
- `piranha`: errore radice in `include/language_rules.h:129-132`:
  `explicit specialization in non-namespace scope 'class piranha::LanguageRules'` / `template-id ... in declaration of primary template` (le 4 specializzazioni di `getLiteralBuiltinName<native_bool|native_string|native_int|native_float>` sono dentro la classe; MSVC le accetta, GCC no). Il resto sono cascate. flex/bison generano correttamente scanner/parser.

### 4.3 Compilazione delta-core

Comando: `cmake --build ... --target delta-core -j8 -- -k` (uscita in `/tmp/opencode/build-delta.log`).

Gli errori sono molti (~660 righe classificate) ma quasi tutti a cascata da queste cause radice:

1. `include/yds_math.h:121`:
   `#define YS_MATH_CONST extern const __declspec(selectany)`
   → `'selectany' was not declared`, `ISO C++ forbids declaration of '__declspec' with no type`; da cui tutte le costanti `ysMath::Constants::*` e le funzioni `LoadScalar/Sub/Add/Mul/...` "non dichiarate" in `yds_math.cpp` (148 errori nel file).
2. `include/yds_allocator.h:10,20`: `::_aligned_malloc` / `::_aligned_free` non dichiarati; più specializzazione `template <>` dentro la classe (righe 13-14).
3. Specializzazioni template in-class in più header delta (65 occorrenze di `explicit specialization in non-namespace scope`).
4. `sprintf_s` (17 chiamate in `engines/basic/src` e `src` di delta) e `fopen_s` in `engines/basic/src/delta_engine.cpp`: non disponibili su glibc.
5. `Windows.h` incluso da due file "condivisi": `src/yds_error_system.cpp:2` e `engines/basic/src/os_utilities.cpp:5` (`GetModuleFileName`).
6. Backend Windows/D3D/DS8/WGL/Vulkan-WGL e `yds_timing.cpp`: header di sistema inesistenti (`Windows.h`, `d3d10.h`, `d3d11.h`, `dsound.h`, `D3DX*.h`). Questi file vanno **esclusi** dalla build Linux, non corretti.
7. `dependencies/libraries/OpenGL/include/OpenGL.h` include `<Windows.h>`, `<gl/gl.h>`, `<gl/wglext.h>`; il caricamento delle funzioni GL avviene tramite `wglGetProcAddress` in `yds_opengl_windows_context.cpp`.

---

## 5. Problemi e soluzioni previste

| # | Problema | File/luogo | Soluzione prevista | Fase |
|---|---|---|---|---|
| P0 | GoogleTest vecchio incompatibile con CMake 4 | root `CMakeLists.txt` FetchContent gtest | Impostare `CMAKE_POLICY_VERSION_MINIMUM 3.5` prima del FetchContent (o bump gtest / opzione test). Scelta: policy var, minimo diff | 0 |
| P1 | Discord ON di default ma `discord-rpc.lib` MSVC | root `CMakeLists.txt:5,291-297` | Default `DISCORD_ENABLED=${WIN32}` (OFF su Linux); codice già guardato da `ATG_ENGINE_SIM_DISCORD_ENABLED` | 0 |
| P2 | `__forceinline` MSVC-only in scs | header scs (4 file) | Definizione di compatibilità **PUBLIC** sul target scs per non-MSVC: `__forceinline=inline` (copre anche i consumatori via link). Alternativa: shim negli header | 1 |
| P3 | Specializzazioni template in-class in piranha | `language_rules.h:127-132` | Spostare le 4 specializzazioni a namespace scope dopo la classe, marcate `inline` (stile già usato in `fundamental_types.h:69-72`) | 1 |
| P4 | `__declspec(selectany)` in yds_math | `yds_math.h:121` | Macro portabile: su GCC/Clang usare `inline` (variabili C++17) o `__attribute__((weak))`; mantenere `__declspec(selectany)` su MSVC | 2 |
| P5 | `_aligned_malloc/_aligned_free` | `yds_allocator.h:10,20` | `std::aligned_alloc`/`posix_memalign` + `free` (o `_mm_malloc`), guardato per piattaforma | 2 |
| P6 | Specializzazioni template in-class in delta | `yds_allocator.h`, `yds_queue.h`, `yds_expanding_array.h`, ecc. | Stesso intervento di P3: spostare fuori dalla classe o ristrutturare con overload | 2 |
| P7 | `sprintf_s`/`fopen_s` mancanti | 17 siti delta + `delta_engine.cpp` | Header di compatibilità `yds_safe_string` (come nel fork di riferimento) o sostituzione con `snprintf`/`fopen`; mantenere MSVC | 2 |
| P8 | `__forceinline` anche in delta ed engine-sim | `yds_math.h`, `yds_queue.h`, `yds_expanding_array.h`, `include/*_filter.h` | Definizione globale di compatibilità per tutto l'albero non-MSVC (o header comune), da concordare con P2 | 2 |
| P9 | Timing con Win32/`__rdtsc` | `yds_timing.cpp` | `std::chrono::steady_clock` per `SystemTime`; `GetClock` con `__rdtsc` guardato da `__x86_64__` o sostituito | 2 |
| P10 | `GetModulePath` Windows | `engines/basic/src/os_utilities.cpp` | `/proc/self/exe` (readlink) su Linux, `GetModuleFileNameA` su Windows | 2 |
| P11 | `yds_error_system.cpp` include Windows.h | `src/yds_error_system.cpp:2` | Guardare le parti specifiche (OutputDebugString/messaggi) con `_WIN32`; fallback stderr | 2 |
| P12 | CMake delta lista e linka tutto per Windows | `delta-studio/CMakeLists.txt` | Dividere sorgenti/librerie per piattaforma con opzioni `ENABLE_PLAT_SDL`, `ENABLE_PLAT_WIN32`, `ENABLE_DSOUND`, `ENABLE_D3D`, `ENABLE_VULKAN`, `ENABLE_OPENGL` (modello: CMake del fork `sdl-build`) | 3 |
| P13 | Factory e codice condiviso referenziano classi Win32/DS8 | `yds_window_system.cpp`, `yds_input_system.cpp`, `yds_audio_system.cpp`, `yds_opengl_device.cpp:58`, `yds_core.h` | Guard `#if defined(PLATFORM_WIN32)` / `PLATFORM_SDL` nelle factory; sostituire il contesto WGL con `ysOpenGLSDLContext`; header wave neutro | 3 |
| P14 | Manca backend finestra/input/monitor/GL Linux | — | Portare i file `yds_sdl_*` + `yds_opengl_sdl_context` dal fork `sdl-build`, adattandoli alle interfacce del delta pinned (drift possibile) | 3 |
| P15 | Manca backend audio Linux | — | Portare `yds_sdl_audio_*` + wave file neutro dal fork; **verificare la semantica di LockBufferSegment e del ring buffer** | 4 |
| P16 | Entry point Windows | `src/main.cpp` | `#if defined(_WIN32)` WinMain/DirectX11 `#else` `int main()`/`OpenGL4_0` (pattern già nel fork engine-sim `sdl-build`) | 4 |
| P17 | Percorsi risorse e CWD | `engine_sim_application.cpp:92-106`, `compiler.cpp:25-27` | Per il dev run: eseguire da `build/` (i `../assets`, `../es`, `../dependencies/...` tornano corretti). Per packaging: risolvere path rispetto all'eseguibile o installare `delta.conf` corretto + regole CMake install/copy | 5 |
| P18 | Case-sensitivity di asset/script | `assets/**`, `es/**` | Al primo avvio Linux verificare che i path referenziati nei `.mr` e negli asset corrispondano nel case; correggere i riferimenti (non i file, se possibile) | 5 |
| P19 | Comportamento audio/latenza | `engine_sim_application.cpp:254-301` | Test di ascolto: nessun crackling, deriva del write pointer, modalità Loop/Stop, volume/pan | 5 |
| P20 | Wayland / confinamento cursore | backend SDL | Verificare su sessione corrente (X11 o Wayland); eventuale fallback `SDL_VIDEODRIVER=x11` | 5 |

---

## 6. Strategia

### 6.1 Scelta: porting in-place con fork di riferimento

Si lavora sull'albero attuale (versione `0.1.12a`) aggiungendo il supporto Linux **senza abbandonare Windows**, e si usa il lavoro pubblico come mappa:

- `bobsayshilol/delta-studio` branch **`sdl-build`**: backend SDL completo (window, input, monitor, audio, contesto GL), `yds_safe_string`, wave file neutro, CMake con opzioni per piattaforma.
- `bobsayshilol/engine-sim` branch **`sdl-build`**: pattern `main.cpp` e aggiustamenti app.
- `bobsayshilol/piranha` branch **`sdl-build`** e `bobsayshilol/simple-2d-constraint-solver` branch **`gcc-fixes`**: fix GCC dell'epoca.
- Questi fork sono basati sul codice del **2022 (~v0.1.5)**: vanno consultati e portati/riadattati, non applicati come patch dirette. Il delta-studio qui pinnato è più nuovo (global input, window placement, fix audio DS8) e le interfacce possono essere derivate.

### 6.2 Alternative (non scelte per ora)

- Adottare direttamente un fork comunitario moderno già multipiattaforma:
  - `kyan0s-git/engine-sim` (SDL2, AppImage/deb, opzioni `ENGINE_SIM_*`, Discord OFF di default);
  - `carlesonielfa/open-engine-sim` (SDL3, preset CMake, separazione core/adapter).
  Sono la via più rapida a un binario Linux, ma sono basi ristrutturate e non corrispondono a questo albero; restano riferimento e piano B se il porting in-place risultasse troppo costoso.
- Riscrivere l'audio su OpenAL/miniaudio invece di SDL: valutabile solo se il backend SDL audio del fork non dovesse rispettare la semantica richiesta.

### 6.3 Regole di lavoro

- Submodule modificati (`simple-2d-constraint-solver`, `piranha`, `delta-studio`): creare un branch locale **`linux-port`** nel submodule (l'HEAD è detached) e committare lì; il repository padre registra i nuovi SHA dei submodule.
- Repository padre: mantenere il branch `master` corrente e fare commit incrementali (scelta: non creare un branch padre, per massima visibilità della cronologia; i submodule invece hanno bisogno di un branch per non perdere commit in detached HEAD).
- Identità git: in questo ambiente manca `user.name` (c'è solo `user.email=you@example.com`); impostare `user.name` locale ai repository coinvolti se necessario.
- Non aggiungere dipendenze di sistema oltre a quelle già presenti/previste (SDL2, SDL2_image, Boost, GL).
- Ogni fase si chiude con build del target rilevante e, quando possibile, esecuzione di un controllo; il codice non compilato non è "finito".

---

## 7. Piano di esecuzione a fasi

### Fase 0 — Igiene build e configure (repository padre)

**File:** `CMakeLists.txt` root.

Task:

1. Rendere il configure compatibile con CMake 4 per il gtest pinnato (`CMAKE_POLICY_VERSION_MINIMUM 3.5` prima dei `FetchContent`, oppure alternativa equivalente minima).
2. Spostare/ordinare `project(engine-sim)` prima delle opzioni se necessario per usare `WIN32` come default.
3. `DISCORD_ENABLED` di default ON solo su Windows, OFF su Linux (resta forzabile da riga di comando).
4. Verificare che un configure fresco **senza flag** funzioni:
   ```bash
   cd /home/plinio/Documents/projects/engine-sim
   rm -rf build
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
   ```
   Atteso: `Configuring done`; nessun riferimento a target `discord`; gtest configurato.

**Commit atteso (padre):** `build(linux): configure with CMake 4 and default Discord off non-Windows`

---

### Fase 1 — Librerie pure: simple-2d-constraint-solver e piranha

**1a. simple-2d-constraint-solver** (submodule, branch `linux-port`):

- Aggiungere dopo la definizione della libreria in `CMakeLists.txt`:
  ```cmake
  if(NOT MSVC)
      target_compile_definitions(simple-2d-constraint-solver
          PUBLIC "__forceinline=inline")
  endif()
  ```
  (commento: `__forceinline` è MSVC-only; la definizione PUBLIC copre anche gli header consumati da engine-sim.)
- Verifica:
  ```bash
  cmake --build build --target simple-2d-constraint-solver -j8
  ```
  Atteso: `libsimple-2d-constraint-solver.a` senza errori.
- Commit nel submodule.

**1b. piranha** (submodule, branch `linux-port`):

- In `include/language_rules.h`:
  - lasciare nella classe solo il template primario `getLiteralBuiltinName<NativeType>() { return ""; }`;
  - rimuovere le 4 specializzazioni da dentro la classe;
  - aggiungere dopo la classe, dentro `namespace piranha`, le 4 specializzazioni `template<> inline std::string LanguageRules::getLiteralBuiltinName<native_*>() const { ... }`.
- Verifica:
  ```bash
  cmake --build build --target piranha -j8
  ```
  Atteso: `libpiranha.a`; flex/bison rigenerati senza errori. Possibili errori residui minori (include mancanti per GCC 15) da correggere iterativamente.
- Commit nel submodule.

**1c. Repository padre:**

- `git add dependencies/submodules/simple-2d-constraint-solver dependencies/submodules/piranha`
- Commit di bump dei puntatori: `build(linux): make pure dependencies compile with GCC`.
- Verifica finale di fase:
  ```bash
  cmake --build build --target simple-2d-constraint-solver csv-io piranha -j8
  ```

---

### Fase 2 — Portabilità del codice condiviso di delta-studio

**Submodule delta-studio, branch `linux-port`.** Modifiche guardate da piattaforma:

1. `yds_math.h`: macro per `YS_MATH_CONST` / `__declspec(selectany)`.
2. `yds_allocator.h`: allineamento memoria portabile; specializzazioni template fuori classe.
3. Specializzazioni template in-class in `yds_queue.h`, `yds_expanding_array.h` e altri header: spostamento a namespace scope.
4. `sprintf_s`/`fopen_s`: introdurre un piccolo header di compatibilità (stile `yds_safe_string.h` del fork) oppure sostituire le chiamate; 17+1 siti.
5. `__forceinline` in header delta: definizione di compatibilità a livello target delta-core (PUBLIC, così copre anche engine-sim).
6. `yds_timing.cpp`: `std::chrono`; `__rdtsc` guardato.
7. `os_utilities.cpp`: `readlink("/proc/self/exe")`.
8. `yds_error_system.cpp`: guard Windows.h e OutputDebugString.
9. Prime compilazioni di TU condivisi per far emergere include mancanti (`<cstdint>`, `<cstring>`, `<cmath>`).

**Nota:** delta-core è una libreria statica: può essere archiviata anche con simboli di factory non risolti; la verifica forte arriva con la Fase 3 quando il CMake esclude i backend Windows e le factory vengono guardate.

---

### Fase 3 — CMake delta multipiattaforma + backend SDL (finestra/input/GL)

1. Ristrutturare `delta-studio/CMakeLists.txt` sul modello del fork `sdl-build`:
   - opzioni `ENABLE_OPENGL` (ON), `ENABLE_D3D`/`ENABLE_VULKAN`/`ENABLE_DSOUND`/`ENABLE_PLAT_WIN32` (solo WIN32), `ENABLE_PLAT_SDL` (ON su Linux);
   - elenco sorgenti base senza file di backend; `target_sources` condizionali;
   - link: Windows → librerie di sistema/.lib bundled; Linux → `OpenGL::GL`, SDL2, SDL2_image, eventuale `dl`/`pthread`;
   - definizioni `PLATFORM_SDL` / `PLATFORM_WIN32`.
2. Guardare con `#if defined(PLATFORM_WIN32)` / `PLATFORM_SDL` i `case` delle factory in `yds_window_system.cpp`, `yds_input_system.cpp`, `yds_audio_system.cpp` e la creazione del contesto in `yds_opengl_device.cpp`.
3. Portare/adattare dal fork:
   - `yds_sdl_window.cpp/.h`, `yds_sdl_window_system.*`, `yds_sdl_monitor.*`;
   - `yds_sdl_input_system.*`, `yds_sdl_input_device.*`, `yds_sdl_key_maps.*`;
   - `yds_opengl_sdl_context.*` (contesto SDL_GL + `SDL_GL_GetProcAddress` al posto di WGL).
4. Rendere neutro `yds_core.h` (non includere il wave file Windows su Linux) e aggiungere il wave file neutro/SDL.
5. Verifica:
   ```bash
   cmake --build build --target delta-core delta-physics delta-basic -j8
   ```
   Atteso: librerie `libdelta-core.a`, `libdelta-physics.a`, `libdelta-basic.a` prodotte.

---

### Fase 4 — Audio SDL e collegamento dell'app

1. Portare/adattare `yds_sdl_audio_system/device/buffer/source.*` e il wave file dal fork; verificare in particolare:
   - `LockEntireBuffer`, `LockBufferSegment` a due segmenti e relative `Unlock`;
   - `GetCurrentPosition` / `GetCurrentWritePosition`;
   - modalità Loop/Stop, volume/pan;
   - il thread/callback SDL e l'aggiornamento da `DeltaEngine::Update` (`UpdateAudioSources`).
2. `src/main.cpp`:
   ```cpp
   #if defined(_WIN32)
   int WINAPI WinMain(...) { ... DirectX11 ... }
   #else
   int main(int argc, char **argv) {
       (void)argc; (void)argv;
       EngineSimApplication application;
       application.initialize(nullptr, ysContextObject::DeviceAPI::OpenGL4_0);
       application.run();
       application.destroy();
       return 0;
   }
   #endif
   ```
3. Verifica:
   ```bash
   cmake --build build --target engine-sim-app -j8
   ```
   Atteso: `build/engine-sim-app` linkato.

---

### Fase 5 — Esecuzione, risorse, rifiniture

1. Avvio dalla directory `build/` (per i path relativi di default):
   ```bash
   cd build && ./engine-sim-app
   ```
2. Primi controlli:
   - si apre la finestra 1920x1080 e compilano gli shader GLSL 420;
   - viene caricato il motore di default senza errori di script `.mr` (piranha);
   - mouse/tastiera rispondono (cambio motore con 1..5, F1/F2, pausa Spazio, ecc.);
   - l'audio esce senza crackling e il livello segue il motore;
   - nessun errore di file mancante: controllare case-sensitivity di `assets/` e `es/`.
3. Path robusti: risoluzione di `assets/`, `es/`, shader e font rispetto all'eseguibile o tramite `delta.conf` generato/copiato in fase di build; valutare regole `install`.
4. Verifica parametrica/funzionale minima: il simulatore parte, gira e risponde all'acceleratore; non sono richiesti controlli numerici stile CAD.
5. Eventuale packaging (tar.gz / AppImage) e note Wayland/X11.
6. Aggiornare questo documento con il diario finale e i problemi incontrati.

---

## 8. Comandi di riferimento

```bash
# Configure (dopo Fase 0: senza flag extra)
cmake -S /home/plinio/Documents/projects/engine-sim -B build -DCMAKE_BUILD_TYPE=Release

# Compilare solo le librerie pure (Fase 1)
cmake --build build --target simple-2d-constraint-solver csv-io piranha -j8

# Compilare il motore delta (Fase 3)
cmake --build build --target delta-core delta-physics delta-basic -j8

# Compilare l'app (Fase 4)
cmake --build build --target engine-sim-app -j8

# Eseguire (Fase 5): CWD = build/ per i path relativi
cd build && ./engine-sim-app
```

Log delle sonde iniziali (non parte dell'albero): `/tmp/opencode/esim-cfg2/`, `/tmp/opencode/build-pure.log`, `/tmp/opencode/build-delta.log`.

---

## 9. Rischi principali

1. **Audio (rischio più alto):** il codice dell'app si basa su lock di segmenti e su un ring buffer con lead ~0.1 s; un backend SDL approssimativo può introdurre latenza o crackling. Il fork fornisce un'implementazione di riferimento, ma va validata all'ascolto.
2. **Drift delta-studio vs fork 2022:** il delta qui pinnato è più nuovo di quello del fork `sdl-build`; virtual method, factory e gestione input/finestre possono differire. Preventivare adattamenti, non copia diretta.
3. **GCC 15 molto più nuovo di quello del fork (2022):** possibili errori aggiuntivi (header mancanti, template più severi, deprecazioni). Procedere per target e per TU.
4. **Case-sensitivity di asset e script:** i file Windows sono case-insensitive; riferimenti `.mr`/asset con case diverso possono fallire solo a runtime.
5. **Percorsi e CWD:** i path di default sono relativi alla directory di lavoro; senza `delta.conf` l'app va lanciata da `build/`.
6. **CMake 4:** molto nuovo; tutti i submodule dichiarano `cmake_minimum_required(3.10)` (accettato), l'unico blocco noto è il gtest vecchio (P0).
7. **Driver/Wayland:** GL 4.2+ richiesto; Mesa Intel verificata, driver NVIDIA e sessione Wayland da testare; fallback X11/XWayland disponibile tramite SDL.
8. **Mantenimento Windows:** ogni modifica di compatibilità deve essere guardata da `_WIN32`/`WIN32` per non rompere la build MSVC ufficiale.

---

## 10. Riferimenti

- Issue upstream:
  - https://github.com/ange-yaghi/engine-sim/issues/2 ("No linux support", aperta)
  - https://github.com/ange-yaghi/engine-sim/issues/421 ("build in linux")
  - https://github.com/ange-yaghi/engine-sim/issues/118 ("Building on !Windows")
- Fork di riferimento storico (AUR `engine-sim-git`):
  - https://github.com/bobsayshilol/delta-studio/tree/sdl-build
  - https://github.com/bobsayshilol/engine-sim/tree/sdl-build
  - https://github.com/bobsayshilol/piranha/tree/sdl-build
  - https://github.com/bobsayshilol/simple-2d-constraint-solver/tree/gcc-fixes
  - PKGBUILD AUR: https://aur.archlinux.org/packages/engine-sim-git
- Fork moderni multipiattaforma (piano B/confronto):
  - https://github.com/kyan0s-git/engine-sim
  - https://github.com/carlesonielfa/open-engine-sim

---

## 11. Diario di avanzamento

| Data | Fase | Esito | Commit / note |
|---|---|---|---|
| 2026-12-31 | Esame iniziale + piano | Completato | Sonde configure/build in `/tmp/opencode`; nessuna modifica all'albero |
| 2026-12-31 | Piano salvato e committato | Completato | padre `132cb25` |
| 2026-12-31 | Fase 0: CMake 4 + Discord | Completato | padre `2fc8ef6`; configure fresco `cmake -S . -B build` senza flag OK, `DISCORD_ENABLED=OFF` |
| 2026-12-31 | Fase 1a: scs | Completato | submodule `linux-port` `dbdbb9d` (`__forceinline=inline` PUBLIC + `<cstring>` in matrix.cpp) |
| 2026-12-31 | Fase 1b: piranha | Completato | submodule `linux-port` `3cbd0343` (specializzazioni template fuori classe, overload `validateData`, `is_absolute`) |
| 2026-12-31 | Fase 1c: bump padre | Completato | padre `6c8084e`; verificati `libsimple-2d-constraint-solver.a`, `libcsv-io.a`, `libpiranha.a` con GCC 15 |
| 2026-12-31 | Fase 2+3: delta-studio | Completato | submodule `linux-port` `5731afa`; `delta-core`, `delta-physics`, `delta-basic` compilano e producono `.a` con GCC 15 |
| 2026-12-31 | Fase 4a: engine-sim core | Completato | padre `6dff12c`; `libengine-sim.a` costruita |
| 2026-12-31 | Fase 4b: scripting + audio + app | Completato | padre `bf967f4`; delta `a28c0ec`, piranha `9a003c8`; `build/engine-sim-app` linkato |
| 2026-12-31 | Smoke test avvio | Parziale/non visivo | Vedi nota sotto |
| 2026-12-31 | Fix finestra/path/resize + verifica visiva | Completato | delta `b73a565`, padre `c900e98`; screenshot UI EJ25 a 60 FPS, RSS 148 MB |
| — | Fase 5 residua | **In corso** | Audio reale + input interattivi + eventuale scaling UI 720p + packaging |

Dettaglio fix Fase 4:

- Include con backslash in `connecting_rod.cpp`/`engine.cpp` → `/`.
- `std::abs` (`<cstdlib>`), `std::fpclassify`.
- Shadow `Piston* Piston`, `Fuel* Fuel`, `Valvetrain* Valvetrain` → elaborated type `class X *X`.
- `GasSystem::Mix` usato come default arg `const Mix& = {}`: GCC differisce i default member initializer della struct annidata a dopo la classe contenitore; introdotto `GasSystem::DefaultMix()` (definito nel `.cpp`).
- `units.h`/`constants.h`: `extern constexpr` → `inline constexpr` (la combinazione `extern` + inizializzatore dà linkage esterno e definizioni multiple in ogni TU; MSVC le folda).
- Scripting: rimosso `extern` dalle specializzazioni esplicite di template; `static_assert(false)` reso dipendente (`sizeof(Type)==0`); rinominato il parametro template del metodo che ombreggiava quello di classe.
- `memory_management.h` (piranha): `unsigned __int64` → `uint64_t`/`uintptr_t`.
- CMake: `__forceinline=inline` globale non-MSVC (lo scripting include header engine/scs senza l'interface define di delta); `engine-sim-script-interpreter` linka `engine-sim` (i `generate()` dei nodi istanziano classi engine), risolvendo l'ordine delle librerie statiche.
- Audio: backend SDL completo (system/device/buffer/source) + `API::Sdl` + factory + selezione in `DeltaEngine`; `main.cpp` con `main()`/`OpenGL4_0`; wave file neutro anche in `engine_sim_application.cpp`.

Smoke test del 2026-12-31 (macchina: i3-12100, 7.5 GB RAM, X11 `:0.0`, Mesa/Intel UHD 730, schermo 1360x768):

- `ldd` senza librerie mancanti.
- **Problema finestra invisibile risolto:** il backend SDL creava la finestra con `SDL_WINDOW_HIDDEN` (lo stato base parte Hidden e nessuno chiama `SetState(Visible)`; su Win32 invece la finestra nasce `WS_VISIBLE`). Ora viene mappata e `xwininfo` riporta `Map State: IsViewable`.
- **Ridimensionamento:** `DeltaEngine::SetWindowSize` è vuoto anche a monte (UI a layout fisso 1920x1080); il WM riduceva la finestra a 1360x744 dopo la creazione e il frame GL restava 1920x1080 venendo tagliato. Il backend SDL ora fa fit aspect-ratio 16:9 nell'area utilizzabile: finestra **1280x720** con tutta la UI visibile. A 720p alcune etichette/gauge fissi risultano leggermente stretti/tagliati nelle celle: è il limite cosmetico del design 1080p, non un bug di porting.
- **Path:** i default `../assets`, `../es`, `../dependencies/...` sono relativi alla CWD; lanciare `build/engine-sim-app` dalla root cercava `../assets` fuori dal progetto. Ora, se i path relativi non esistono, si usa il layout relativo all'eseguibile (`<root>/build` -> `<root>`); `main.mr` passa da `m_assetPath`.
- **Risorse:** RSS **piatto ~148 MB**, VmSwap 0, per 14 s di campionamento (sia da `build/` sia dalla root), senza crescita; `error_log.log` vuoto. La crescita di swap segnalata dall'utente non è stata riprodotta: probabile concorrenza di Minecraft (Java, diversi GB heap) sulla macchina da 7.5 GB e/o lancio dalla root con path errati. **Non serve tarare i parametri di simulazione per la memoria** (buffer audio e geometria sono fissi e piccoli).
- **Conferma visiva:** screenshot X11 del 2026-12-31: UI completa con motore Subaru EJ25 2.5L caricato (script `.mr` + asset + shader GLSL OK), diagramma motore, gauge, FPS 60.0 (vsync attivo).
- **Ancora da verificare interattivamente:** audio reale PulseAudio (test automatico fatto con `SDL_AUDIODRIVER=dummy`; un breve avvio con driver reale non è crashato), input tastiera/mouse e avviamento motore (tasto di accensione / Z/X/C/V...), eventuale case-sensitivity di asset specifici.
- Comando per la verifica interattiva:
  ```bash
  cd /home/plinio/Documents/projects/engine-sim/build
  ./engine-sim-app                 # audio reale; oppure SDL_AUDIODRIVER=dummy
  ```
  Primi controlli: UI/gauge visibili, motore di default caricato, tasti 1..5/F1/F2, Spazio (controllo fine), Z/X/C/V/B/N/G/Q/W, rotella mouse; ascoltare il motore e verificare che non ci siano file asset non trovati per differenze di maiuscole/minuscole.

Note emerse in Fase 1:

- Oltre a `__forceinline`, GCC 15/libstdc++ più recente richiede include espliciti (`<cstring>` per `memset/memcpy`): prevedere altri include mancanti nelle fasi successive.
- In Boost 1.90 `path::is_complete()` è stato rimosso: sostituito con `is_absolute()` in piranha; delta-studio non usa `is_complete`.
- Le specializzazioni template in-class di piranha sono state risolte seguendo l'approccio del fork `sdl-build` (overload non-template per `validateData`); la chiamata esplicita `Base::template validateData<T>(...)` in `ir_value_constant.h` resta e compila; l'unescape delle stringhe avviene in `_validate()`.

### Checklist rapida

- [x] Fase 0: configure fresco senza flag (`2fc8ef6`)
- [x] Fase 1: `simple-2d-constraint-solver` compila (`dbdbb9d`)
- [x] Fase 1: `piranha` compila (`3cbd0343`)
- [x] Fase 1: `csv-io` compila (verificato in build)
- [x] Fase 2: delta condiviso portabile (`5731afa`)
- [x] Fase 3: `delta-core/delta-physics/delta-basic` compilano su Linux (`5731afa`)
- [x] Fase 4a: la libreria `engine-sim` (core) compila su GCC (`6dff12c`)
- [x] Fase 4b: backend audio SDL + `main.cpp`; `engine-sim-app` si linka (`bf967f4`)
- [x] Fase 5a: finestra visibile, UI renderizzata (EJ25), 60 FPS, memoria stabile (screenshot 2026-12-31)
- [ ] Fase 5b: verifica interattiva audio reale, tastiera/mouse, avviamento motore, case-sensitivity asset
- [ ] Fase 5c (opzionale): scaling UI perfetto a 720p; packaging tar.gz/AppImage e regole install/delta.conf
