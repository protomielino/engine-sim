# Piano di integrazione audio engine-sim in TORCS

> Stato: **M0/M1/M2 completati e verificati in gara; M3 build/deploy automatizzato completato (2027-01-01).** Restano il packaging redistribuibile (vendoring `3rdparty` + doc `ES_AUDIO.md`) e M4 (limiter/latenza, livello, mappatura altre auto e scelta motori; vedi `TORCS_CAR_ENGINE_MAPPING.md`).
> Data: 2026-12-31
> Repository engine-sim: `/home/plinio/Documents/projects/engine-sim` (fork `protomielino`, branch `master`)
> Repository TORCS locale: `/home/plinio/Documents/projects/torcs-code` (TORCS 1.3.9-test1, sorgente in `torcs/torcs/`, build autotools già configurata e modulo `ssggraph.so` già compilato)

---

## 1. Obiettivo e perimetro

Sostituire/affiancare il suono motore campionato di TORCS con la **sintesi fisica in tempo reale di engine-sim**, pilotata dallo stato della vettura di gioco (giri, acceleratore, marcia, velocità), mantenendo tutti gli altri suoni TORCS (gomme, turbo, crash, strada, cambiata).

Questa prima fase è **solo TORCS**. L'architettura viene però pensata per riusare lo stesso nucleo audio headless in Speed Dreams e nei progetti `cars-sports-racing`, e in futuro come modulo/processo separato.

### Cosa si vuole ottenere (criterio di successo)

- In una gara TORCS, l'auto del giocatore emette il suono engine-sim del motore `.mr` selezionato, con **altezza legata ai giri motore di TORCS** e **timbro/volume legati all'acceleratore e al carico**.
- L'audio è continuo, senza crackling/underrun, con latenza percepibile accettabile (< ~100 ms).
- Il suono motore campionato nativo dell'auto giocatore viene **muto**, mentre restano attivi tutti gli altri effetti e i suoni delle altre auto.
- Se il modulo engine-sim non inizializza, TORCS **riparte col suono originale** senza blocchi.

---

## 2. Fatti verificati sul codice (non supposizioni)

### 2.1 Lato engine-sim

- Il **core di simulazione non dipende da delta-studio/SDL/GL/OpenAL**: nessun file tra `src/{engine,simulator,piston_engine_simulator,synthesizer,audio_buffer,transmission,vehicle,crankshaft,piston,combustion_chamber,exhaust_system,...}.cpp` include header `delta-studio`/`yds_*`/`dbasic`. La dipendenza grafica/finestra/audio-device è solo nel livello **app** (`engine_sim_application.cpp`, `ui_*`, `*_object`, `*_cluster`).
- Dipendenze reali del core + scripting:
  - `simple-2d-constraint-solver` (fisica vincoli),
  - `csv-io`,
  - `piranha` (compilatore `.mr`, generato con flex/bison),
  - **Boost.Filesystem** usato da piranha,
  - pthread (thread audio del synthesizer).
- Costruzione del motore simulato (già usata dall'app, da replicare nell'API headless):
  - `Engine::createSimulator(Vehicle*, Transmission*)` (`src/engine.cpp:386`):
    ```cpp
    auto *sim = new PistonEngineSimulator;
    Simulator::Parameters p;                 // SystemType = NsvOptimized
    sim->initialize(p);
    sim->loadSimulation(engine, vehicle, transmission);
    sim->setFluidSimulationSteps(8);
    ```
  - Il compilatore script è `es_script::Compiler` (`scripting/include/compiler.h`): `initialize()`, `compile(const piranha::IrPath&)`, `execute()` che restituisce `Output{ engine, vehicle, transmission, simulatorParameters, applicationSettings, functions }`.
  - Il percorso script di default è `assets/main.mr`; gli import `engine_sim.mr` sono risolti tramite i search path `../../es/`, `../es/`, `es/` (vedi `scripting/src/compiler.cpp`). I motori sono in `assets/engines/**.mr`; la libreria script è in `es/`; le impulse response e i sample in `assets/sound-library/`.
- Flusso audio:
  - `Simulator::readAudioOutput(int samples, int16_t *target)` → `Synthesizer::readAudioOutput` (`src/simulator.cpp:159`, `src/synthesizer.cpp:141`): legge da un buffer circolare interno con mutex; se mancano dati, pad di zeri.
  - Il `Synthesizer` ha un **proprio thread** (`startAudioRenderingThread()`, `src/synthesizer.cpp:107`) che consuma i blocchi di input prodotti dalla fisica e rende a 44.1 kHz. Parametri in `Simulator::initializeSynthesizer()` (`src/simulator.cpp:204`): `audioSampleRate = 44100`, buffer 44100, `inputChannelCount = exhaustSystemCount`, `inputSampleRate = simulationFrequency`.
  - L'app tratta l'uscita come **mono int16 a 44.1 kHz** (`params.m_channelCount = 1`, `m_audioBuffer.initialize(44100,44100)`, `readAudioOutput` in `int16_t`). Da confermare in M1 se il synthesizer espone anche stereo; in caso si duplica il canale.
- **Aggancio dei giri esterni (chiave del piano)**: il `Dynamometer` (`include/dynamometer.h`, `src/dynamometer.cpp`) è un vincolo di velocità sull'albero:
  - campi: `bool m_enabled`, `bool m_hold`, `double m_rotationSpeed` (rad/s).
  - `src/dynamometer.cpp:40-47`: con `m_hold && m_enabled` imposta `v_bias[0] = m_rotationSpeed` e limiti di coppia `±m_maxTorque`: si comporta quindi come un **servo di velocità** che forza i giri motore.
  - L'app pilota già questo meccanismo con `m_simulator->m_dyno.m_hold`, `m_dynoSpeed` (rad/s, convertito con `units::rpm(...)`) e `m_simulator->m_dyno.m_rotationSpeed = m_dynoSpeed` (vedi `processEngineInput()` in `src/engine_sim_application.cpp`, blocco tasto `G` e riga ~878).
- Acceleratore: `Engine::setSpeedControl(double s)` (`src/engine.cpp:139`) → `m_throttle->setSpeedControl(s)`. L'app applica uno smoothing `m_speedSetting = target*0.5 + prev*0.5` prima di chiamarlo.
- Accensione: `engine->getIgnitionModule()->m_enabled = true`. Lo starter è un motore ausiliario (`StarterMotor`); per un motore TORCS già avviato non serve.
- Licenza engine-sim: **MIT** (testo in `LICENSE`). Le dipendenze hanno licenze proprie (verificare piranha/scs/csv-io alla distribuzione); TORCS è GPL-2.0-or-later. La combinazione è compatibile (MIT → GPL), il lavoro combinato distribuito come GPL.

### 2.2 Lato TORCS (checkout `torcs-code`)

- Il suono **vive nel modulo grafico `ssggraph`**, non in un modulo separato:
  - `torcs/torcs/src/modules/graphic/ssggraph/grsound.{h,cpp}`: init/shutdown/refresh globali.
  - `.../ssggraph/CarSoundData.{h,cpp}`: stato e calcolo suoni per ogni auto (`calculateEngineSound`, `calculateTyreSound`, ...).
  - `.../ssggraph/TorcsSound.{h,cpp}`, `QSoundChar.h`: astrazione sorgente audio.
  - `.../ssggraph/SoundInterface.{h,cpp}` + backend `OpenalSoundInterface.cpp` / `PlibSoundInterface.cpp`.
- Hook esatti (al momento della stesura):
  - `grmain.cpp:406` → `grInitSound(s, s->_ncars)` in init grafica.
  - `grmain.cpp:326` → `grRefreshSound(s, grScreens[0]->getCurCamera())` nel frame grafico.
  - `grmain.cpp:419` → `grShutdownSound(grNbCars)` in chiusura.
  - `grsound.cpp`:
    - `grInitSound` (~riga 38): legge `config/sound.xml`, crea `new OpenalSoundInterface(44100, 32)` (o PLIB), `setGlobalGain`, e per ogni auto crea `CarSoundData` + il `TorcsSound` motore con il sample WAV e `rpm_scale`.
    - `grRefreshSound` (~riga 199): throttle a **100 Hz** (`UPDATE_DT = 0.01`), itera `s->cars[i]`, chiama `car_sound_data[car->index]->setListenerPosition(...)` e `->update(car)`, poi `sound_interface->update(car_sound_data, n, ...)`.
- Campi auto disponibili (`src/interfaces/car.h`, macro che espandono in `tCarElt`):
  - `car->_enginerpm` (giri/minuto, `tdble`), `car->_enginerpmRedLine`, `car->_enginerpmMax`, `car->_enginerpmMaxTq`.
  - `car->ctrl.accelCmd` (0..1 acceleratore; `car.h:377`).
  - `car->_gear` (marcia attuale), `car->_gearRatio[car->_gear + car->_gearOffset]`, `car->_gearOffset`, `car->_gearNb`.
  - `car->_speed_x` (m/s), `car->_fuel`, `car->_state` (es. `RM_CAR_STATE_NO_SIMU`).
  - Esempio di pitch motore nativo in `CarSoundData.cpp:137`: `mpitch = base_frequency * car->_enginerpm / 600.0`.
  - Smoothing acceleratore già presente in `CarSoundData.cpp:169`: `smooth_accel = smooth_accel*0.5 + 0.5*(accelCmd*0.99 + 0.01)`.
- Backend audio: **OpenAL** presente e già inizializzato a 44.1 kHz (`OpenalSoundInterface.cpp:31` apre device e crea context); `libopenal.so` installata. I sorgenti OpenAL sono creati dal backend; il context è corrente sul thread principale (init e refresh avvengono entrambi nel thread grafico/principale).
- Build/deploy TORCS:
  - Autotools ricorsivo (`configure`, `Makefile` già generati in `torcs/torcs/`).
  - `ssggraph` è un modulo condiviso: artefatto `.../ssggraph/ssggraph.so`, con copie in `torcs/torcs/export/modules/graphic/ssggraph.so` e **`/home/plinio/Documents/projects/torcs-code/lib/torcs/modules/graphic/ssggraph.so`** (albero installato usato da `bin/torcs`, datato 29 dic).
  - Binario: `/home/plinio/Documents/projects/torcs-code/bin/torcs`; dati in `share/games/torcs/` (es. `share/games/torcs/config/sound.xml`, `share/games/torcs/data/sound/*.wav`).

### 2.3 Installazione funzionante: comandi e percorsi verificati (2026-12-31)

- `bin/torcs` è uno script bash generato da `torcs.in` con `prefix=/home/plinio/Documents/projects/torcs-code` hardcoded. A ogni avvio:
  - esporta `LD_LIBRARY_PATH=<prefix>/lib/torcs/lib`;
  - esegue `<prefix>/lib/torcs/setup_linux.sh ~/.torcs`, che copia i config di default **solo se mancanti** (`if [ ! -e ~/.torcs/config/<file>]`): le modifiche a un `sound.xml` già esistente persistono;
  - `cd <prefix>/share/games/torcs`;
  - lancia il binario reale `<prefix>/lib/torcs/torcs-bin -l ~/.torcs -L <prefix>/lib/torcs -D <prefix>/share/games/torcs "$@"`.
- Debug: `./bin/torcs -d` (gdb con backtrace), `-e` (stampa i comandi gdb), `-l` (`ldd` del binario).
- I moduli sono caricati da `<prefix>/lib/torcs/modules/`; quello grafico è `<prefix>/lib/torcs/modules/graphic/ssggraph.so` (file reale, ~2.1 MB). L'artefatto di build è `torcs/torcs/src/modules/graphic/ssggraph/ssggraph.so`; `torcs/torcs/export/modules/graphic/ssggraph.so` è un symlink all'artefatto. **Deploy = copiare il `.so` di build su `lib/torcs/modules/graphic/ssggraph.so`.**
- **Config audio attiva: `~/.torcs/config/sound.xml`** (non il template in `share/games/torcs/config/`): `grInitSound` legge `GetLocalDir() + "config/sound.xml"` e `GetLocalDir()` è `~/.torcs`. Contenuto attuale: sezione `Sound Settings`, chiave `state` = `openal`, `volume` = 100. Le chiavi sono definite in `src/interfaces/graphic.h:42-48`: `GR_SOUND_PARM_CFG = "config/sound.xml"`, `GR_SCT_SOUND = "Sound Settings"`, `GR_ATT_SOUND_STATE = "state"`, valori `openal`/`plib`/`disabled`, `GR_ATT_SOUND_VOLUME = "volume"`. Le chiavi del bridge vanno aggiunte nella stessa sezione del file utente.
- Il `ssggraph.so` installato ha già `libopenal.so.1` come dipendenza risolta (`ldd`): le chiamate `al*` del bridge non richiedono librerie OpenAL aggiuntive in link.
- Dati di gioco: `<prefix>/share/games/torcs` (template config in `config/`, sample in `data/sound/`).
  - Loop di sviluppo: ricostruire `ssggraph.so` e copiarlo nel modulo installato `lib/torcs/modules/graphic/`, poi rilanciare `bin/torcs`.

---

## 3. Architettura di riferimento

```
┌──────────────────────────── TORCS (processo unico) ───────────────────────────┐
│                                                                                │
│  grmain.cpp (frame)                                                            │
│     └─ grRefreshSound(s, camera)            [100 Hz]                          │
│           ├─ CarSoundData::update(car)      (suoni nativi: gomme/turbo/...)    │
│           ├─ ESBridge::update(car)  ──┐  NUOVO                                │
│           │     rpm/accel/gear/speed  │                                        │
│           │                           ▼                                        │
│           │              ┌──────────────────────────────┐                      │
│           │              │  es_audio C API (libesaudio) │                      │
│           │              │  ┌────────────────────────┐  │                      │
│           │              │  │ EngineSimAudioEngine   │  │  (C++ interno)       │
│           │              │  │  - PistonEngineSimulator│  │                      │
│           │              │  │  - Synthesizer (thread) │  │                      │
│           │              │  │  - dyno RPM-lock        │  │                      │
│           │              │  │  - ring PCM 44.1k mono  │  │                      │
│           │              │  └───────────┬────────────┘  │                      │
│           │              └──────────────┼──────────────┘                      │
│           │                             │ int16 mono 44.1k                     │
│           │                             ▼                                       │
│           │              ┌──────────────────────────────┐                      │
│           └─────────────▶│ OpenAL streaming source NUOVO │ (buffer ring)        │
│                          │  nel context OpenAL di TORCS │                      │
│                          └──────────────────────────────┘                      │
│  grInitSound: crea ESBridge + source; silenzia il solo engine sample del player│
│  grShutdownSound: distrugge bridge/source e l'engine headless                 │
└────────────────────────────────────────────────────────────────────────────────┘
```

### Perché un bridge e non la sostituzione diretta del sample

Il motore audio nativo di TORCS è **sample-based**: un loop WAV + pitch/volume (`TorcsSound`/`QSoundChar`). engine-sim invece **sintetizza** il audio dalla fisica del motore e produce uno stream PCM. Il modo più pulito è aggiungere una **sorgente OpenAL in streaming** dedicata al PCM engine-sim, e **muto** il sample motore dell'auto giocatore, lasciando intatto il resto della catena audio.

### Perché il RPM-lock col dyno (decisione architetturale chiave)

Il sintetizzatore di engine-sim non accetta "RPM esterni" come parametro: legge lo stato fisico di cilindri, camere, valvole e scarichi prodotto da `PistonEngineSimulator`. Per fargli emettere l'altezza corretta del motore di gioco senza far evolvere liberamente la fisica engine-sim (che produrrebbe giri diversi da TORCS), si usa il **Dynamometer in modalità hold** come servo di velocità:

- si forza `m_dyno.m_enabled = true`, `m_dyno.m_hold = true`,
- si scrive `m_dyno.m_rotationSpeed = rpm_torcs * (2π/60)` (rad/s),
- si passa l'acceleratore TORCS a `setSpeedControl(accelCmd)` (con smoothing),
- si fa stepare la simulazione per il `dt` reale.

Il dyno vincola l'albero alla velocità richiesta mentre l'acceleratore modifica combustione, pressione di scarico, timbro e volume. È esattamente la funzione "RPM hold" già usata nell'app engine-sim per i banchi a RPM fissato.

**Scelta v1 (minore accoppiamento):** trasmissione engine-sim lasciata in **folle** (default dello script) e marcia TORCS **non** usata per la fisica; il suono motore dipende da RPM + acceleratore + carico. La marcia TORCS resta disponibile per effetti futuri (gear-shift, carico). Questo evita conflitti tra vincolo dyno, cambio e velocità ruota. In v2 si valuta di passare anche marcia/frizione/velocità per affinare carico e transitori.

---

## 4. Mappatura dati TORCS → engine-sim

| Dato TORCS (`tCarElt`) | Uso nel bridge engine-sim | Note |
|---|---|---|
| `car->_enginerpm` (RPM) | Target dyno: `m_dyno.m_rotationSpeed = rpm * 2π/60` | Aggancia altezza/firing frequency |
| `car->ctrl.accelCmd` (0..1) | `Engine::setSpeedControl(accel)` con smoothing 0.5 come app | Timbro/volume/risposta |
| `car->_enginerpmRedLine` | Clamp/diagnostica; eventuale curva di carico | Non inviato al synth |
| `car->_gear`, `car->_gearOffset` | v2: `Transmission::changeGear(...)`; v1 ignorato (folle) | Indici marcia diversi tra i due modelli |
| `car->_gearRatio[gear+offset]` | v2: stimare carico/coppia | Già usato dal pitch nativo |
| `car->_speed_x` (m/s) | v2: carico veicolo / velocità | In v1 non serve |
| `car->_fuel` | Opzionale: spegnimento a fine benzina | Non necessario al PoC |
| Stato motore/`RM_CAR_STATE_NO_SIMU` | Se la macchina è distrutta/ferma: azzerare throttle e/o mute | Evita audio "fantasma" in replay/reset |
| Eventi cambio marcia | Suono gear-change nativo già presente; non duplicare in engine-sim | — |

**Identificazione auto giocatore:** in gara singola è tipicamente l'auto della camera corrente. In `grRefreshSound` si ha `cGrCamera *camera`; la camera è aggiornata con la `tCarElt*` del giocatore (`cGrCamera::update(tCarElt*, tSituation*)`, `grcam.h:75`). In implementazione:
1. si ricava l'auto dalla camera (campo/metodo `getCar()` o simile in `grcam.h`; da confermare), oppure
2. si usa il driver umano (`car->_driverType` / flag human in `tSituation`; `tSituation.nbPlayers` in `raceman.h:88`), con fallback all'indice `0` per gara singola.

Per il PoC è accettabile usare `s->cars[0]` se la camera non espone l'auto; va verificato con una gara di prova.

---

## 5. Componente A — libreria headless `es-audio`

### 5.1 Nuovo target CMake (nel repo engine-sim)

Obiettivo: produrre **`libesaudio.a`** (statica) + header pubblico `include/es_audio.h`, **senza** delta-studio/SDL/GL/OpenAL.

Refactor minimo del CMake esistente:

1. Estrarre l'elenco sorgenti del core (attualmente inline nel target `engine-sim`, `CMakeLists.txt` ~righe 49-89) in una variabile `set(ES_CORE_SOURCES ...)` riusabile.
2. `engine-sim` (target app-core esistente) continua a usare `ES_CORE_SOURCES` + `engine-sim-script-interpreter` + `delta-basic` (invariato).
3. Nuovo target:
   ```cmake
   add_library(es-audio STATIC
       ${ES_CORE_SOURCES}
       src/es_audio_c.cpp            # wrapper extern "C"
   )
   target_link_libraries(es-audio PUBLIC
       engine-sim-script-interpreter # scripting/src + piranha + csv-io
       simple-2d-constraint-solver
       Boost::filesystem
       Threads::Threads
   )
   target_include_directories(es-audio PUBLIC include scripting/include)
   # NON linkare delta-basic, SDL2, OpenGL, OpenAL
   ```
   - `engine-sim-script-interpreter` linka già `csv-io` + `piranha` (vedi CMake). Se trascina dipendenze indesiderate, in alternativa includere direttamente `scripting/src/*.cpp` in `es-audio`.
   - Le dipendenze `piranha`/`scs`/`csv-io` sono target CMake già presenti come submodule.
4. Verificare in M1 che nessun simbolo delta resti insoluto: `nm -C libesaudio.a | grep -i "yds\|dbasic"` non deve mostrare riferimenti non definiti (o il link della test unitaria deve riuscire senza `-ldelta`).

### 5.2 Header C pubblico (`include/es_audio.h`)

```c
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct es_audio_engine es_audio_engine;

typedef struct {
    int sample_rate;        /* 44100; 0 => 44100 */
    int channels;           /* 1 (output mono del synth); 0 => 1 */
    const char *data_dir;   /* root con es/ e assets/; NULL => ES_DATA_DIR o path relativi */
    const char *main_script;/* path .mr wrapper/main; NULL => <data_dir>/assets/main.mr */
} es_audio_config;

/* Ritorna NULL in caso di errore; stampa dettagli su stderr. */
es_audio_engine *es_audio_create(const es_audio_config *cfg);
void             es_audio_destroy(es_audio_engine *e);

/* Stato di gioco, chiamato ~100 Hz (o a ogni frame audio/grafico).
   dt secondi trascorsi dall'ultimo update. */
void es_audio_update(es_audio_engine *e, double dt,
                     double rpm,            /* giri/min TORCS */
                     double throttle01,     /* 0..1 acceleratore */
                     int    gear,           /* marcia (v2; v1 ignorata) */
                     double clutch01,       /* 0..1 (v2) */
                     double speed_ms,       /* m/s (v2) */
                     int    ignition_on);

/* Consuma fino a max_frames campioni mono S16; ritorna i frame scritti.
   Se il buffer interno è vuoto scrive zeri (mai bloccare il callback AL). */
int es_audio_read_s16(es_audio_engine *e, int16_t *out, int max_frames);

/* Versione float [-1,1], se utile al mixer. */
int es_audio_read_f32(es_audio_engine *e, float *out, int max_frames);

/* Cambia motore a runtime (ricarica script); 0 = ok. */
int es_audio_load_engine(es_audio_engine *e, const char *main_script);

#ifdef __cplusplus
}
#endif
```

### 5.3 Implementazione interna (`src/es_audio_c.cpp`)

- `struct es_audio_engine { es_script::Compiler compiler; Simulator* sim; Engine* engine; ... double smoothedThrottle; std::string dataDir; };`
- `create`:
  1. risolve `data_dir` (parametro → env `ES_DATA_DIR` → path relativo `../` rispetto alla libreria/eseguibile → `./`);
  2. aggiunge i search path script `es/`, `../es/`, `<data_dir>/es` (replica `Compiler` + `addSearchPath`, vedi `scripting/src/compiler.cpp:25-27`);
  3. compila `main_script` (default `<data_dir>/assets/main.mr`, oppure un wrapper generato come fa il selettore F4/F5);
  4. `execute()` → `engine/vehicle/transmission`;
  5. `engine->createSimulator(vehicle, transmission)` (sequenza §2.1);
  6. `sim->startAudioRenderingThread()` (come l'app a fine `loadEngine`);
  7. abilita dyno hold: `sim->m_dyno.m_enabled = true; sim->m_dyno.m_hold = true;` e accensione `engine->getIgnitionModule()->m_enabled = true`.
- `update(dt, rpm, thr, gear, clutch, speed, ign)`:
  - `sim->m_dyno.m_rotationSpeed = rpm * M_PI / 30.0;`
  - smoothing throttle (0.5 come app) → `engine->setSpeedControl(smoothed)`;
  - accensione da `ignition_on`;
  - replica il ciclo frame dell'app:
    ```cpp
    sim->startFrame(dt);
    while (sim->simulateStep()) { /* i sample/filtri interni */ }
    sim->endFrame();
    ```
    (verificare il contratto di `startFrame`/`simulateStep`: l'app chiama `startFrame(1/avgFramerate)` e poi itera `simulateStep()` fino a false; usare lo stesso pattern con `dt` reale clampato a [1/200, 1/30] come in `process()`).
- `read_s16`: `sim->readAudioOutput(max_frames, out)`; se il synth è stereo, downmix/duplica in M1.
- `destroy`: `sim->endAudioRenderingThread()` (o `destroy()`), `delete sim/engine/...` seguendo `EngineSimApplication::destroyObjects()`/`loadEngine` (ordine di distruzione: simulator → vehicle → transmission → engine).

### 5.4 Asset runtime da distribuire

Il motore script e le risorse audio sono file esterni:

```
<ES_DATA_DIR>/
  es/                         # libreria piranha (engine_sim.mr, objects, types, ...)
  assets/
    main.mr                   # oppure wrapper motore
    engines/**.mr             # i 20 motori + dipendenze radial.mr
    themes/default.mr
    part-library/**
    sound-library/**          # impulse response e sample usati dai motori
```

Per il PoC in TORCS si può puntare `ES_DATA_DIR` direttamente alla root del clone engine-sim (`/home/plinio/Documents/projects/engine-sim`), evitando di copiare asset. In packaging si copia il sottoinsieme necessario (M3).

---

## 6. Componente B — bridge TORCS in `ssggraph`

### 6.1 Nuovi file

- `torcs/torcs/src/modules/graphic/ssggraph/grESoundBridge.h`
- `torcs/torcs/src/modules/graphic/ssggraph/grESoundBridge.cpp`

Il bridge possiede:

```cpp
class grESoundBridge {
public:
    static grESoundBridge* instance();
    bool init(int sampleRate, const char* dataDir, const char* engineScript);
    void update(tCarElt* playerCar, double dt);   // chiamato da grRefreshSound
    void shutdown();
private:
    es_audio_engine* m_es = nullptr;
    ALuint m_source = 0;
    static constexpr int BUF_COUNT = 8;
    static constexpr int BUF_FRAMES = 1024;        // ~23 ms a 44.1k mono
    ALuint m_buffers[BUF_COUNT]{};
    int16_t m_pcm[BUF_FRAMES];
    void refill();
};
```

### 6.2 Integrazione negli hook esistenti

- **`grInitSound`** (`grsound.cpp`): dopo la creazione di `sound_interface` (OpenAL) e del pool sorgenti, leggi la configurazione (§6.4) e, se abilitato, `grESoundBridge::instance()->init(44100, dataDir, engineScript)`. In caso di fallimento logga e continua col suono nativo.
- **`grRefreshSound`**: nel ciclo auto, dopo `car_sound_data[car->index]->update(car)` (o dopo il loop, prima di `sound_interface->update`), individua l'auto giocatore e chiama `grESoundBridge::instance()->update(playerCar, UPDATE_DT)`; quindi applica il **mute** del solo engine sound nativo di quell'auto (§6.3).
- **`grShutdownSound`**: `grESoundBridge::instance()->shutdown()` prima di `delete sound_interface` (così il source OpenAL viene distrutto prima del context).

### 6.3 Mute del motore campionato nativo

Il path nativo calcola `CarSoundData::eng_pri` (volume/pitch) e lo applica al `TorcsSound* engine_sound` in `SoundInterface::update`. Opzione minima e robusta:

- aggiungere a `CarSoundData` un flag `bool externalEngineAudio = false;`;
- in `CarSoundData::calculateEngineSound()` (o in `update()` dopo la calculate), se il flag è true, azzerare il volume del ramo motore (`eng_pri.volume = 0.0f` e/o `engine_sound->setVolume(0.0f)`; confermare il nome esatto del campo volume in `QSoundChar.h`/`SoundPri` durante l'implementazione);
- impostare il flag sulla sola auto giocatore quando il bridge è attivo.

In alternativa, dopo `car_sound_data[i]->update(car)` e prima di `sound_interface->update(...)`, chiamare `car_sound_data[player]->getEngineSound()->setVolume(0.0f)`; verificare che `SoundInterface::update` non riapplichi un volume non nullo da `eng_pri`. La via del flag è più sicura.

### 6.4 Sorgente OpenAL streaming

- Usa il context OpenAL **già creato** da `OpenalSoundInterface` (stesso thread principale: init e refresh sono nel thread grafico). Non creare un secondo device/context.
- Crea `alGenSources(1, &src)` e `alGenBuffers(BUF_COUNT, ...)` con formato `AL_FORMAT_MONO16`, frequenza 44100.
- `refill()`:
  1. `alGetSourcei(src, AL_BUFFERS_PROCESSED, &n)`; per ogni buffer processato: unqueue, `es_audio_read_s16(es, pcm, BUF_FRAMES)` (pad di zeri interno), `alBufferData(buf, MONO16, pcm, frames*2, 44100)`, ri-queue.
  2. Se la sorgente è `AL_STOPPED` (underrun), `alSourcePlay`.
  3. Al primo avvio, riempi e accoda tutti i buffer, poi play.
- Posizione: per l'auto giocatore il suono è "in abitacolo": sorgente **relativa** (`AL_SOURCE_RELATIVE, AL_TRUE`), posizione `(0,0,0)`, gain = volume sound.xml. L'attenuazione distanziale non serve (la camera è nell'auto). Per altre auto non si usa il bridge in v1.
- Il refill può avvenire dentro `update()` a 100 Hz (ogni chiamata consuma ~10 ms di audio; i buffer da 23 ms e 8 buffer danno ~180 ms di riserva, sufficienti).

### 6.5 Configurazione e fallback

- In `share/games/torcs/config/sound.xml`, sezione sound (stessa lettura `GfParm` di `grInitSound`), aggiungere:
  ```xml
  <section name="sound">
    ...
    <attstr name="engine-sim enabled" val="yes"/>
    <attstr name="engine-sim data dir" val="/home/plinio/Documents/projects/engine-sim"/>
    <attstr name="engine-sim engine" val="assets/main.mr"/>
  </section>
  ```
  (nomi chiave definiti con le costanti in `sound_defines.h` o letterali, in stile TORCS).
- Override/emergenza via ambiente:
  - `TORCS_ES_AUDIO=0` forza il suono nativo;
  - `ES_DATA_DIR` punta alla root asset (la API lo legge).
- Se init fallisce (script non trovato, synth muto, OpenAL error), il bridge si disabilita e il flusso audio TORCS originale resta intatto.

---

## 7. Build e deploy TORCS

### 7.1 Costruire `libesaudio.a`

```bash
cd /home/plinio/Documents/projects/engine-sim
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target es-audio -j"$(nproc)"
# artefatto atteso: build/libesaudio.a (o build/<dir>/libesaudio.a)
```

Stage per TORCS (esempio):

```bash
STAGE=/home/plinio/Documents/projects/torcs-code/torcs/torcs/3rdparty/esaudio
mkdir -p "$STAGE/include" "$STAGE/lib"
cp include/es_audio.h "$STAGE/include/"
cp build/libesaudio.a "$STAGE/lib/"
# le dipendenze (piranha/scs/csv-io) sono già oggetti dentro libesaudio.a
# oppure, se es-audio è un insieme di statiche, copiare anche quelle e unire con ar.
```

### 7.2 Integrare nel modulo `ssggraph`

**Via veloce per il PoC (albero autotools già configurato):**

1. Aggiungere `grESoundBridge.cpp` ai sorgenti di `src/modules/graphic/ssggraph/Makefile` generato (variabile `ssggraph_SOURCES` / oggetti) e i relativi `grESoundBridge.o`.
2. Aggiungere a `CPPFLAGS`/`INCLUDES`: `-I$STAGE/include` e ai `LIBS`/`LDADD` di `ssggraph.so`:
   ```
   -L$STAGE/lib -lesaudio \
   -lboost_filesystem -lpthread
   ```
   (OpenAL è già linkato da ssggraph; verificare con `ldd`/`grep openal` nel Makefile.)
3. `make` nella directory `ssggraph` (o `make` in `torcs/torcs/`).
4. Copiare il modulo nel prefix installato:
   ```bash
   cp torcs/torcs/src/modules/graphic/ssggraph/ssggraph.so \
      /home/plinio/Documents/projects/torcs-code/lib/torcs/modules/graphic/ssggraph.so
   ```
   (e, se il binario usa anche l'albero `export/`, aggiornare `torcs/torcs/export/modules/graphic/ssggraph.so`; verificare quale `.so` viene caricato con `strace -f -e openat ./bin/torcs 2>&1 | grep ssggraph`).

**Via pulita (prodotto):** modificare `src/modules/graphic/ssggraph/Makefile.am` aggiungendo i sorgenti e una `AM_CONDITION(ENABLE_ES_AUDIO)` con `--enable-es-audio` al `configure.ac`; poi rieseguire `autoreconf -fi && ./configure --enable-es-audio ... && make`. Per il primo PoC la modifica diretta al Makefile generato è più rapida; la versione pulita si fa a M3 accettato.

### 7.3 Eseguire

```bash
cd /home/plinio/Documents/projects/torcs-code
./bin/torcs        # oppure il wrapper/lo script usato in precedenza
```

Verificare nel log TORCS (`GfOut("-- grInitSound")` su stdout) la riga di init del bridge e l'assenza di errori OpenAL.

---

## 8. Milestone, ordine di lavoro e criteri di accettazione

### M0 — Spike RPM-lock e audio headless (senza TORCS) — priorità massima
- [ ] Piccolo programma C++/C che crea `es_audio_engine` (o usa direttamente `PistonEngineSimulator`), carica la Subaru, fissa RPM a 2000/4000/6000 con dyno hold e throttle 0/0.3/0.8, fa step per 2-3 secondi e scrive `out.wav` via `readAudioOutput`.
- [ ] Verifiche oggettive:
  - la frequenza fondamentale del WAV segue l'RPM (analisi spettro / zero-crossing);
  - il volume/corpo cresce col throttle;
  - nessun crash e buffer mai vuoto per più di qualche zero;
  - `m_engine->getRpm()` resta vicino al target (errore < ~5%).
- **Go/No-Go:** se il dyno hold non aggancia abbastanza l'RPM, alternativa: aggiungere un vincolo cinematico diretto sul crank o una modalità "external RPM" in `PistonEngineSimulator` (più invasiva, da stimare).

### M1 — Libreria `es-audio` + API C
- [ ] Refactor CMake (core sources riusabili), nuovo target `es-audio` senza delta/SDL/GL.
- [ ] `es_audio.h` + `es_audio_c.cpp` (create/destroy/update/read).
- [ ] WAV dumper di esempio `tools/es_audio_wav_test.cpp` (non parte della lib).
- [ ] Build pulita senza delta; `nm`/link test OK; dipendenze linkate.
- [ ] Conferma formato output (mono/stereo, 44.1k) e gestione fine buffer.
- **Accettazione:** `cmake --build build --target es-audio` produce l'archivio; il dumper genera WAV corretti per 3 motori diversi.

#### Risultati M0/M1 — 2026-12-31 (verificati)

Implementati e funzionanti nel repo engine-sim:

- Nuovo target CMake **`es-audio`** (statica): riusa le sole sorgenti `.cpp` del target `engine-sim` (nessun file app/UI), più `src/es_audio_c.cpp`; linka `engine-sim-script-interpreter`, `simple-2d-constraint-solver`, `csv-io`, `piranha`, `Boost::filesystem`, `Threads::Threads`. **Nessun** link a delta-studio/SDL/GL/OpenAL.
- API C in `include/es_audio.h` + implementazione `src/es_audio_c.cpp`: `create/update/read_s16/get_simulated_rpm/destroy`.
- Tool offline `tools/es_audio_wav_test.cpp` → binario `es-audio-wav-test` (scrive WAV mono 16-bit 44.1 kHz).
- Aggiunto search path opzionale `ES_SCRIPT_PATH` in `scripting/src/compiler.cpp` (utile al bridge TORCS con CWD diversa).

Scoperta di integrazione **obbligatoria**: prima di `startAudioRenderingThread()` vanno caricate le impulse response di scarico con
`sim->synthesizer().initializeImpulseResponse(int16*, count, volume, exhaustIndex)` (come fa l'app in `loadEngine`). Senza kernel i filtri di convoluzione hanno puntatori nulli e il **thread audio crasha in `ConvolutionFilter::f`**. Le IR usate dagli script sono in **`es/sound-library/**.wav`** (non `assets/sound-library`), mono 16-bit/44.1 kHz; i path restituiti da `ImpulseResponse::getFilename()` sono già relativi alla CWD di build (`../es/sound-library/...`). Il wrapper include un mini lettore WAV PCM16 (mono/stereo→mono) e replica il loop IR dell'app.

Prova oggettiva (Subaru EJ25 flat-4, `../assets/main.mr`, eseguito da `build/`):

- Il dyno RPM-lock è **esatto**: `es_audio_get_simulated_rpm()` restituisce 2000/3500/4000/6000 uguali al target (nota: `Simulator::filteredEngineSpeed()` è **già in RPM**, non applicare `units::toRpm`).
- L'analisi FFT del WAV mostra il picco di combustione a `rpm/60 × 2` (frequenza di accensione del 4 cilindri 4 tempi): 66.7 / 116.7 / 133.3 / 200.0 Hz per 2000/3500/4000/6000 RPM, rapporto **1.00** con l'atteso, con armoniche a ×2/×3/×4.
- Il segnale è caldo/saturo (peak 1.0, RMS ~0.25 a 2000 RPM, ~0.5 a 4000-6000): il **gain staging** (volume di uscita / fattore di convoluzione) va tarato in M2 come fa il mixer dell'app; non è un problema di sintesi.

Comando di riproduzione della prova:

```bash
cd /home/plinio/Documents/projects/engine-sim/build
cmake --build . --target es-audio-wav-test -j"$(nproc)"
./es-audio-wav-test ../assets/main.mr /tmp/es_4000.wav 4000 0.6 3
```

### M2 — Bridge TORCS PoC (una sola auto, player) — completato e verificato
- [x] `grESoundBridge` + hook init/refresh/shutdown.
- [x] Sorgente OpenAL streaming funzionante (8×1024 frame mono 44.1k).
- [x] Identificazione auto giocatore via `RM_DRV_HUMAN` + `_carName` (fallback prima auto).
- [x] Mute engine/turbo/axle/backfire/gear-change per la sola auto umana; gomme/strada/cordoli/crash invariati.
- [x] Mapping RPM (con conversione rad/s→RPM) + throttle; dyno hold sui giri motore reali TORCS (le marce restano gestite da TORCS: il bridge riceve i giri reali del motore, non serve una frizione synth in v1).
- [x] Toggle `TORCS_ES_AUDIO=0` e fallback automatico al suono nativo se il bridge non è attivo.
- [x] **Accettazione:** sessione pratica di ~9.6 min senza crash, tono coerente coi giri e **carattere approvato dall'utente**; gomme/crash restano; il toggle disabilita il bridge. Crackling/latenza fini e livello d'uscita restano in M4.

#### Stato M2 — 2026-12-31 (implementato) + verifica live 2027-01-01

- Aggiunto `grESoundBridge.h` (header-only) in `torcs/torcs/src/modules/graphic/ssggraph/`: istanza engine-sim + sorgente OpenAL streaming (8×1024 frame mono 44.1k), e **registratori WAV/CSV in streaming** attivati da `ES_RECORD_WAV` / `ES_RECORD_CSV` (header WAV con size placeholder, finalizzato in shutdown; il CSV viene flushato a ogni riga).
- `grsound.cpp`: include del bridge; init in `grInitSound` (solo backend OpenAL); update nel loop auto per la sola `RM_DRV_HUMAN` con RPM/accel/marcia/velocità; shutdown ordinato.
- Build: gli archivi engine-sim sono ricompilati con `-DCMAKE_POSITION_INDEPENDENT_CODE=ON` in `build-pic/`; il `Makefile` di `ssggraph` aggiunge `-I engine-sim/include` e gli archivi PIC in `--start-group` + `boost_filesystem`/`pthread`. `ssggraph.so` linka con i simboli `es_audio_*` definiti nella `.so` e viene copiato in `torcs-code/lib/torcs/modules/graphic/`.
- Tool: `tools/compare_audio.py`, `tools/run_torcs_record.sh` (con `ALSOFT_CONF` verso `tools/alsoft-engine-sim.conf`, `sources=512`) e `torcs_car_map.txt` (mappa nome cartella auto TORCS → script `.mr`).

#### Risultati live M2/A — 2027-01-01 (sessione `car1-trb1` + Ferrari F136)

Pratica TORCS con `car1-trb1` (il sample nativo è `f360.wav`, Ferrari 360 Modena): mappata su `engines/atg-video-2/08_ferrari_f136_v8.mr`. Registrazione `/tmp/torcs_v5.{wav,csv}`: 578.8 s WAV, 34667 campioni CSV.

Bug e correzioni emersi dal test reale (tutti verificati con dati o harness):

- **Unità RPM (critica):** `tCarElt::_enginerpm` è in realtà `car->engine.rads` in **rad/s** (assegnato in `simuv2/simu.cpp:459` e `simuv3/simu.cpp:456`), nonostante il nome. Il bridge ora converte `rpm = _enginerpm × 60 / 2π`. Prima passava 94–969 come RPM (il synth girava a ~1/10 dei giri reali: 900 RPM minimo = 94.25 rad/s, limitatore 9152 ≈ 958 rad/s); dopo la conversione il CSV registra 900–9355 RPM e `rpm_sim` coincide col target (errore 0 a regime).
- **Pool source OpenAL:** TORCS alloca tutti i 256 source di default (log: 22 statici + 234 dinamici); un source del bridge richiesto dal refresh loop fallisce con `AL_INVALID_VALUE (0xa005)` e il bridge si disattiva (la gara usa il suono nativo). Il bridge ora crea il source in `grInitSound` **prima** della creazione del pool: TORCS ottiene 255 source (1 dinamica in meno su 234, irrilevante). In alternativa il launcher di registrazione alza il limite con `ALSOFT_CONF=... sources=512` (`tools/alsoft-engine-sim.conf`). Un mini harness C++ che replica il pool source e il ciclo bridge conferma i tre scenari (lazy-dopo-256 fallisce; early e `sources=512` riescono).
- **Clock di simulazione:** `grRefreshSound` gira al frame rate (~60 Hz): passare `dt=0.01` fisso faceva avanzare il synth più lento del reale e disallineava WAV/CSV (prima: 55 s WAV vs 33 s CSV). Ora si passa il delta reale di `s->currentTime` (clamp 10–100 ms); a fine sessione WAV 578.8 s vs CSV 577.4 s (differenza +1.4 s = preroll di caricamento prima del primo update).
- **Layer nativi muti per la sola auto umana** quando il bridge è attivo: `engine` (loop `f360.wav`), `turbo` (`turbo1.wav`, muto globale per tutte le auto), `axle` (`axle.wav`, ronzio ingranaggi/assale), `engine_backfire` (`backfire_loop.wav`) e `gear_changing` (`gear_change1.wav`). Restano attivi gomme/skid, `road-ride`, erba, cordoli, `skid_metal` e crash/boom. Se il bridge è disattivato (`TORCS_ES_AUDIO=0`) o l'init fallisce, i layer nativi restano accesi (fallback).
- **Gain:** `OUTPUT_GAIN` 0.5 → 0.9. Sessione completa: RMS **0.545**, peak **0.90**, **0.000%** clip. La fase di guida utente copre 189.6 s: RPM mediani 7171, massimi 9355, marce 1–5, 258 km/h.

Conferma utente: **carattere Ferrari buono**; il volume è ancora giudicato leggermente basso (serve makeup/limiter in M4) e si rimanda a M4 il test di altri motori sulla TRB1 e la mappatura delle altre auto.

Codice TORCS **pushato sul fork [`protomielino/torcs-code`](https://github.com/protomielino/torcs-code)** (pubblico; remote `github` via SSH, `origin` resta il read-only SourceForge). Branch **`engine-sim-audio-bridge`**: `495fded3` bridge M2, `0eaf11a8` build M3, `c9270654` mixer/duck, più merge `574c13e6` che include da `relative-board-fixes` i commit `c00f75de` (fix build Linux: `Make-config` prefix/libdir/flag, `config.h` `HAVE_STRNDUP`, `torcsdoc.conf` path) e `385c9a05` (`.gitignore` per `lib/`, `share/`, `.torcs.rc`). Anche `master` e `relative-board-fixes` sono stati pushati; il warning GitHub sul blob `155-DTM.xcf` da 50.9 MB è solo una raccomandazione LFS (file accettato, sotto il limite hard 100 MB). Gli alberi `lib/` `share/` e `.torcs.rc` sono ora ignorati. I path engine-sim sono ora overridable (`ES_AUDIO_ROOT` nel Makefile e `-DES_BRIDGE_DEFAULT_DATA_DIR`; `ES_DATA_DIR` a runtime); resta solo l'eventuale vendoring `3rdparty/esaudio` per un fork redistribuibile. Il toggle **`TORCS_ES_AUDIO=0` è verificato live** (smoke automatico 2027-01-01): il log stampa `bridge disabled`, non vengono creati file di registrazione, TORCS resta col suono nativo e la chiusura via `WM_DELETE` finalizza/termina senza errori.

### M3 — Build, configurazione, asset e packaging locale — build/deploy automatizzati

- [x] Integrazione Makefile ssggraph con archivi PIC e include engine-sim; `ES_AUDIO_ROOT` ora è overridable da riga comando/ambiente (`?=`).
- [x] Script **`tools/build_torcs_bridge.sh`** che automatizza: configure/build PIC di `es-audio`, verifica dei 5 archivi statici richiesti, build di `ssggraph.so`, deploy in `lib/torcs/modules/graphic/`, verifica dei simboli `es_audio_*` e confronto sha256 built/deploy.
- [x] Il data-dir di default viene iniettato in compilazione con `-DES_BRIDGE_DEFAULT_DATA_DIR='"$ES_AUDIO_ROOT"'`; l'env `ES_DATA_DIR` resta override runtime (l'header mantiene un fallback hardcoded per build manuali).
- [x] Verifica del percorso `.so` deployato: sha256 identico tra albero di build e `lib/torcs/modules/graphic/`; il launcher carica quel percorso con `-L lib/torcs`.
- [ ] Stage redistribuibile `3rdparty/esaudio` dentro l'albero TORCS: per ora il build usa le due checkout sorelle `~/Documents/projects/{engine-sim,torcs-code}`, con path configurabili; il vendoring delle `.a` + header rende il tutto autonomo.
- [ ] Documentazione `ES_AUDIO.md` lato TORCS e/o chiavi `sound.xml`: il bridge riusa il contesto OpenAL già creato da TORCS (nessuna chiave audio nuova obbligatoria); le env sono `TORCS_ES_AUDIO` (0=disabilita), `ES_DATA_DIR`, `ES_ENGINE_SCRIPT`, `ES_RECORD_WAV`/`ES_RECORD_CSV`, `ALSOFT_CONF`.
- **Accettazione:** `tools/build_torcs_bridge.sh` ricostruisce e deploya senza passi manuali (verificato 2027-01-01, exit 0, simboli e sha OK); la `.so` prodotta è funzionalmente quella approvata in M2 (la ricostruzione M3 cambia solo path configurabili).

Uso:

```bash
# default: engine-sim = root del repo che contiene lo script;
#          TORCS_DIR = /home/plinio/Documents/projects/torcs-code
tools/build_torcs_bridge.sh

# checkout in posizioni diverse:
ENGINE_SIM_DIR=/path/to/engine-sim \
TORCS_DIR=/path/to/torcs-code \
  tools/build_torcs_bridge.sh
```

Nota implementativa: il controllo dei simboli nello script usa un test nativo bash sulla stringa di `nm` (non una pipeline `nm | grep -q`): con `pipefail`, `grep -q` che esce alla prima match può far fallire la pipeline per SIGPIPE del produttore.

### M4 — Tuning, latenza, LOD e mappatura motori
- [ ] Tarare numero/dimensione buffer OpenAL vs dimensione ring synth per minimizzare latenza senza underrun.
- [ ] Smoothing RPM/throttle per evitare click; clamp e reset in reset/respawn.
- [ ] Mappatura auto TORCS → `.mr` (tabella per nome auto/categoria, o chiave nel file XML dell'auto sotto sezione `Sound`).
- [ ] Se più auto: solo la player usa engine-sim; le altre mantengono i sample (LOD). Eventuale engine-sim per auto vicine in seguito (costo CPU: ogni motore è un synth + fisica).
- [ ] Misura CPU del bridge (il synth engine-sim è leggero: girava a 60 FPS con UI su i3-12100).
- **Accettazione:** latenza percepibile < ~100 ms, nessun underrun in gara, CPU aggiuntiva accettabile (< ~1 core per la player).

#### Misura CPU multi-istanza — 2027-01-01

Aggiunto il tool `tools/es_audio_multi_bench.cpp` (target CMake `es-audio-multi-bench`): crea N istanze headless in un processo, step a 100 Hz e drain PCM, e misura CPU totale con `getrusage` (thread audio inclusi) e tenuta dei RPM. Risultati su i3-12100 con Subaru EJ25 a 3500 RPM: costo lineare **~0.63 CPU-secondi per secondo simulato per motore** (N=1/2/4/8 tutti `locked=yes`); il V8 Ferrari WOT con IR lunga sale a ~0.97. Oltre N=2 il loop sequenziale di `es_audio_update` nel thread chiamante non tiene i 100 Hz (~5 ms/motore di step): è il vincolo per il LOD nel frame loop di TORCS, più del numero di core. Dettagli e tabella di fattibilità in `TORCS_CAR_ENGINE_MAPPING.md` §3. Resta da profilare il bridge nel processo TORCS con più auto AI reali.

### M5 — Riutilizzo Speed Dreams / RSR e decoupling (futuro, fuori perimetro attuale)
- [ ] Congelare `es_audio.h` come ABI stabile.
- [ ] Valutare processo audio separato con IPC (shared memory ring + stato via UDP/Unix socket) per isolare crash e linguaggi di build.
- [ ] Adattatore per Speed Dreams (struttura audio simile, anch'essa OpenAL in `ssggraph`/modulo sound) e per `cars-sports-racing`.
- [ ] Editor parametri live (Dear ImGui come overlay del tool engine-sim o del bridge) per filtri/IR/volume/mappatura input, non come rewrite della UI gauge.

---

## 9. Test e validazione

- **Offline (M0/M1):** WAV generati a RPM fissati; analisi frequenza fondamentale vs RPM atteso (`f ≈ rpm/60 * firingOrder/2`); confronto forme d'onda con l'app engine-sim allo stesso motore/throttle.
- **In TORCS (M2+):**
  - Gara singola su pista piatta: accelerazione da fermo, rilascio, freno motore, limitatore.
  - Confronto visivo tra lancetta giri TORCS e altezza del suono.
  - Verifica che il mute non tocchi skid/turbo/crash/gear-change.
  - Test reset auto (R), ritorno ai box, cambio camera, menu/pausa (`grMuteForMenu`).
  - Lunghe sessioni per memory/thread/underrun; `top`/`perf` per CPU.
- **Regressione:** con `TORCS_ES_AUDIO=0` il comportamento audio deve essere identico a quello originale (stesso `ssggraph.so` con bridge inerte).

---

## 10. Rischi e mitigazioni

| Rischio | Impatto | Mitigazione |
|---|---|---|
| Il dyno hold non aggancia abbastanza i giri | Audio scollato dal tachimetro | Spike M0; in alternativa vincolo diretto crank o modalità external-RPM nel simulatore |
| Latenza/underrun tra synth thread e OpenAL | Crackling/ritardo | Ring ampio (~180 ms) + refill 100 Hz; tarare buffer; non bloccare mai il callback AL; pad di zeri |
| Thread-safety / contesto OpenAL | Crash audio | Tutte le chiamate AL nel thread principale (init/update/refresh); il synth engine-sim ha il suo thread interno già protetto da mutex |
| Path asset/script fragili | Bridge che non parte | `ES_DATA_DIR` esplicito; fallback; log chiari; in TORCS puntare alla root engine-sim per il PoC |
| Complessità build (piranha flex/bison, boost) | Integrazione Makefile dolorosa | `libesaudio.a` precompilata e stage; il bridge TORCS linka solo l'archivio + boost/pthread; flex/bison servono solo in engine-sim |
| ABI C++ / compilatori | Link error | Stesso GCC del sistema; esporre solo API C al confine TORCS; non passare oggetti C++ attraverso `es_audio.h` |
| Più auto engine-sim = CPU | Calo frame | v1 solo auto player; LOD; le altre restano sample |
| Marce/veicolo non accoppiati in v1 | Suono non perfetto in rilascio/cambio | Accettato per il PoC; v2 passa gear/clutch/speed e/o modello di carico |
| Licenza | Distribuzione | engine-sim MIT + TORCS GPL2+ compatibile; mantenere copyright MIT; verificare licenze submodule prima di distribuire |
| Audio mono vs stereo / sample rate | Formato buffer errato | Confermare in M1; OpenAL `AL_FORMAT_MONO16`; eventuale duplicazione canale |

---

## 11. Riferimenti rapidi ai file

**engine-sim** (`/home/plinio/Documents/projects/engine-sim`):
- `src/engine.cpp:139,386` — `setSpeedControl`, `createSimulator`.
- `src/piston_engine_simulator.cpp:370` — `writeToSynthesizer` (fisica → synth).
- `src/simulator.cpp:28,159,204` — initialize, readAudioOutput, initializeSynthesizer.
- `src/synthesizer.cpp:107,141` — audio thread, readAudioOutput.
- `src/dynamometer.cpp:40-47`, `include/dynamometer.h` — RPM hold.
- `src/engine_sim_application.cpp` — sequenza app di riferimento: init audio (~169-184), `loadEngine` (~470+), ciclo frame (`process` ~221+, `processEngineInput` ~691+), avvio thread audio (~509).
- `scripting/src/compiler.cpp` — search path `es/`; `scripting/include/compiler.h`.
- `assets/main.mr`, `assets/engines/**`, `es/`.
- `CMakeLists.txt` — target `engine-sim`, `engine-sim-script-interpreter`, submodule.

**TORCS** (`/home/plinio/Documents/projects/torcs-code/torcs/torcs`):
- `src/modules/graphic/ssggraph/grmain.cpp:326,406,419` — hook sound.
- `src/modules/graphic/ssggraph/grsound.cpp` — init/refresh/shutdown, throttle 100 Hz.
- `src/modules/graphic/ssggraph/CarSoundData.{h,cpp}` — stato suoni auto, `calculateEngineSound` (~137 pitch RPM, ~169 accel).
- `src/modules/graphic/ssggraph/SoundInterface.h`, `OpenalSoundInterface.cpp:31` — backend OpenAL 44.1 kHz.
- `src/interfaces/car.h` — campi `_enginerpm`, `ctrl.accelCmd`, `_gear`, `_gearRatio`, `_speed_x`.
- Build: `configure`/`Makefile` in `torcs/torcs/`; output `src/modules/graphic/ssggraph/ssggraph.so`; deploy in `/home/plinio/Documents/projects/torcs-code/lib/torcs/modules/graphic/ssggraph.so`; binario `/home/plinio/Documents/projects/torcs-code/bin/torcs`; config `share/games/torcs/config/sound.xml`.

---

## 12. Mixer runtime ed editor motori — direzione

Richiesta emersa dopo la verifica M2: il motore engine-sim viene percepito
ancora un po' basso; invece di alzare il suo gain verso il clipping, si è
scelto di **abbassare i layer nativi TORCS** e di introdurre un controllo
audio modificabile a gioco aperto. Questa è anche la base del futuro mixer
"online" (assegnazione motori ↔ auto, volumi) e, più avanti, di un vero
editor di caratteri motore.

### 12.1 Cosa esiste già (2027-01-01)

- **Ducking nativo**: quando il bridge è attivo, in `grsound.cpp` ogni
  `QSoundChar::a` dei layer continui TORCS (motori AI, turbo, axle,
  backfire, gomme/skid, road, grass, curb, skid metallo, collisioni
  continue, skid delle 4 ruote) viene moltiplicato per `native_gain` DOPO
  `CarSoundData::update()` e PRIMA di `OpenalSoundInterface::update()`.
  La source OpenAL propria del bridge non passa da questi caratteri, quindi
  non viene duckata. I one-shot `crash*`, `bang`, `bottom_crash` e
  `gear_change` usano `setVolume(1.0)` hard-coded e restano eventi a volume
  proprio (scelta: urti e cambiata devono restare presenti).
- **Guadagni runtime**: `native_gain` (default **0.5**, cioè −6 dB) ed
  `engine_gain` (default 1.0, gain AL della source engine-sim; il PCM ha già
  un trim interno 0.9) sono leggibili via `grESoundBridge::nativeGain()`.
- **File mixer ricaricato a caldo**: il bridge legge
  `$ES_MIXER_FILE` oppure `/tmp/torcs_es_mixer.cfg` alcune volte al secondo;
  formato minimale `chiave=valore` con commenti `#`. La modifica del file
  applica i valori **senza riavviare TORCS** (verificato:
  `native=0.37 engine=0.83` applicati live). Esempio committato in
  `tools/torcs_es_mixer.example.cfg`. Le variabili `TORCS_NATIVE_GAIN` /
  `TORCS_ENGINE_GAIN` fissano i valori di avvio; precedenza: default codice
  < ambiente < file mixer.
- Con `TORCS_ES_AUDIO=0` il bridge è inattivo e `grsound` non applica alcun
  duck: fallback audio TORCS originale completo.

### 12.2 Roadmap a livelli (da progettare prima di implementare in grande)

1. **Mixer gain via file — fatto.** Utile per il tuning di livello senza
   ricompilare; resta da trovare il valore `native_gain` ottimale a orecchio
   in una gara reale (il default 0.5 è un punto di partenza, non un valore
   misurato soggettivamente).
2. **Assegnazione motori live e gain per-auto.** Estendere il canale di
   controllo (vedi livello 3) con comandi tipo
   `engine <carName> <percorso .mr>` e `gain <carName> <v>`. Per la player
   il bridge ricrea l'istanza `es_audio` al cambio script (distruzione +
   creazione: hitch di qualche centinaio di ms, accettabile su richiesta
   esplicita); con il LOD multi-auto (M4) ogni voce avrà gain e motore
   propri. La mappa persistente resta `torcs_car_map.txt`; il controllo
   runtime la aggiorna e poi la salva.
3. **Pannello mixer separato (non dentro TORCS).** Un piccolo processo/pagina
   web locale o GUI leggera che mostra auto in gara, motore assegnato, RPM e
   gain, e invia comandi al bridge. Canale consigliato: **socket Unix locale
   o UDP localhost** con un piccolo protocollo JSON (stato + comandi),
   riusabile così com'è dagli adapter per Speed Dreams/RSR; il file
   `key=value` resta come fallback minimale. Evitare di legare il pannello
   all'UI di TORCS (overlay ImGui nel modulo `ssggraph`): sarebbe più
   accoppiato e non riusabile.
4. **Editor motori engine-sim.** I file `.mr` sono già un formato
   dichiarativo testuale (cilindri, angolo, fasature, scarichi/IR, turbo,
   ecc.): l'editor può essere una GUI che edita quei parametri con
   **anteprima audio headless** tramite `es-audio` (stream o WAV via
   `es-audio-wav-test`), senza avviare il simulatore. Funzioni minime:
   preset per classe auto (V8 americano, V6 racing, I4 rally turbo, boxer,
   V12 storico), slider sui parametri che contano per il carattere, A/B
   istantaneo, salvataggio in `assets/engines/user/*.mr` e aggiornamento
   della riga corrispondente in `torcs_car_map.txt`. Il selettore F4/F5
   dell'app e `tools/compare_audio.py` sono le basi esistenti per l'A/B.

### 12.3 Principi organizzativi

- Il **core audio** resta la C API stabile `es_audio_*` (M5): mixer, editor
  e adapter di gioco parlano solo con quella, non con le classi interne
  engine-sim.
- **Controllo e audio separati dal simulatore**: il pannello/editor vivono
  in engine-sim (o in un modulo comune futuro) e comunicano con
  l'**adapter** specifico di ciascun gioco (oggi `grESoundBridge` in TORCS,
  domani l'equivalente in Speed Dreams/RSR).
- Prima di allargare il pannello a molte auto, completare il **LOD multi-voce**
  (M4 + `TORCS_CAR_ENGINE_MAPPING.md` §3): il mixer per-auto ha senso solo
  quando esistono più voci engine-sim; finché il bridge sintetizza la sola
  player, i due gain globali sono sufficienti.

---

## 13. Diagnosi: suono engine-sim "chiuso/sordo" in accelerazione (2027-01-01)

Segnalazione: in TORCS il F136 sembra più "in sordina" sotto accelerazione e il
volume percepito in rilascio sembra più alto che a gas aperto; nell'app
engine-sim lo stesso motore ha "volumi" più aperti.

Analisi spettrale del PCM **prima** di OpenAL (WAV registrato dal bridge
durante 3 sgassate in folle, 39.8 s, finestre Hann 4096/hop 2048; script
diagnostico locale `/tmp/opencode/spectral_diag.py`, grafico in
`build/audio-analysis/spectral_accel_vs_release.png`):

| Finestre | RMS | Centroide | Energia >2.5k / <2.5k |
|---|---:|---:|---:|
| forti (WOT/alti giri) | 0.365 | **717 Hz** | **0.079** |
| deboli (rilascio/minimo) | 0.250 | **1779 Hz** | **0.211** |

Correlazione RMS ↔ luminosità (rapporto alte/basse): **−0.44** (più forte =
più scuro). Quindi il fenomeno è **già nel segnale letto da engine-sim**, non
è un filtro della source OpenAL (il bridge non applica filtri EFX e il WAV è
scritto prima di `alBufferData`).

Confronto con WAV offline F136 a regime costante (stessa catena
`readAudioOutput`):

| RPM costanti | Centroide | hi/lo |
|---:|---:|---:|
| 3000 | 950 Hz | 0.112 |
| 6000 | 1417 Hz | 0.178 |
| 8500 | 1478 Hz | 0.189 |

Nei WAV offline il suono **si apre** salendo di giri; nel bridge le finestre
forti (rampe rapide 900→9000 rpm in ~1–2 s con dyno lock in inseguimento)
restano molto più scure. Ipotesi, in ordine di verifica:

1. **Transitorio di carico/dyno lock**: il bridge impone i RPM TORCS al dyno
   engine-sim; le rampe violentissime e il carico del banco possono produrre
   uno spettro più cupo rispetto a un motore a regime costante. Da confrontare
   con una registrazione dell'app engine-sim fatta con le **stesse rampe in
   folle**, non a giri costanti.
2. **Cadenza di aggiornamento**: il bridge chiama `es_audio_update` col
   delta di gioco (~0.0167 s a 60 FPS, clampato a 1/30), mentre il
   riferimento offline usa `dt=0.01` fissi a 100 Hz. Il synth è progettato
   per sub-step interni, ma va verificato che blocchi audio di dimensione
   variabile non introducano smoothing/artefatti; prova A/B forzando `dt=0.01`
   nel bridge.
3. **Gain staging / saturazione int16**: il segnale WOT è caldo (RMS ~0.37
   dopo il trim 0.9; picchi che saturano la conversione int16 interna di
   engine-sim). Il trim 0.9 applicato **dopo** la quantizzazione int16 non
   cambia il timbro; l'eventuale clipping avviene in `readAudioOutput`.
   Verificare se esiste un controllo di volume float prima della quantizzazione
   nel synth e abbassare il master engine-sim a monte, invece del trim a valle.
4. **Mascheramento**: gomme/strada TORCS (mantenuti per scelta) coprono parte
   delle alte in accelerazione; il ducking nativo li abbassa già col
   `native_gain` del mixer runtime.

Correzioni possibili dopo la conferma con un A/B di ascolto: (a) allineare il
dt del bridge a 0.01 s; (b) spostare il controllo di livello nel synth float
prima dell'int16; (c) aggiungere un filtro **presence/high-shelf EFX** sulla
sola source engine-sim con guadagno regolabile dal file mixer
(`presence_gain`), per aprire le alte senza toccare i nativi; (d) rivedere
l'IR/il mix tracce di engine-sim (exhaust vs intake) se esposto.

### 13.1 Analisi A/B numeriche (2027-01-01) — ipotesi verificate/smentite

Metodo: replay headless del profilo RPM/throttle del CSV bridge (18–38 s, 3
sgassate in folle) con harness usa-e-getta `/tmp/opencode/replay.cpp` (stesso
pacing del wav-test: update + drain + sleep per tick); allineamento
WAV↔CSV per correlazione centroide↔RPM (bridge: offset ~+1,9–2,35 s di
preroll). Artefatti: `/tmp/opencode/replay{,B,C,D}_fixed.wav`,
`/tmp/opencode/grid_<rpm>_<thr>.wav`, script `analyze_bridge.py`,
`joined_compare.py`, `compare_replays.py` (stessa cartella). **Nessuna
modifica al codice**: gli esperimenti su `es_audio_c.cpp` sono stati
revertiti; decisione dopo l'ascolto.

1. **Ipotesi `dt` (2) respinta**: replay col `dt` reale del CSV vs `dt=0.01`
   fisso → finestre forti centroide 955 vs 963 Hz, hi/lo 0.109 vs 0.110,
   corr(RMS,hi/lo) −0.68/−0.69. Identici: nessun fix `dt` nel bridge.
2. **Nessun effetto specifico del bridge**: a parità di banda WOT
   8500–9300 giri (CSV) bridge centroide 1617 Hz hi/lo 0.197 vs replay
   1534/0.191 vs steady offline 8500 giri 1478/0.189. Il raggruppamento per
   RMS della diagnosi originale confonde il minimo (RMS 0.66, centroide
   ~660 Hz: il leveler lo amplifica) con il WOT.
3. **A giri costanti aprire il gas scurisce** (griglia steady dyno-locked):
   6000 giri centroide 1817 (thr 0) → 1505 (0.5) → 1408 (1.0); 8500 giri
   2322 → 1698 → 1470; la zona più scura è 3000 giri WOT (939 Hz). Il
   leveler (target 30000, gain max 1.9) appiattisce/inverte i livelli:
   minimo thr 0 RMS 0.665 > WOT a 6000 giri 0.500 — spiega "più forte in
   rilascio che a gas aperto".
4. **Clip int16 reale ma trasversale** (steady 6000 WOT 3.3%, replay 2.2%,
   bridge 1.6% al soffitto 0.9). Il volume float esiste a monte della
   quantizzazione (`synthesizer.cpp:321`, `leveler * volume` poi clamp):
   volume 0.7 → clip 0.00%, centroide −7% (732 vs 790 Hz a jitter 0.15).
   Il trim 0.9 del bridge (dopo quantizzazione) resta ininfluente sul
   timbro. Candidato: volume synth ~0.7 + recupero loudness via
   `engine_gain` OpenAL.
5. **Parametri app assenti in es-audio**: l'app imposta jitter/noise/hf_gain
   dallo script (`engine_sim_application.cpp:515-519`), `es_audio_create`
   no (default 0.5/1.0/0.01). Per il F136 differisce solo il jitter
   (0.15 vs 0.5) e allinearlo **scurisce** (6000 WOT: 1408→790 Hz, hi/lo
   0.176→0.063): non è la causa della percezione (il bridge è già più
   brillante dell'app per questo motore), ma resta una divergenza da
   correggere per gli altri motori (hf_gain 0.001–0.01, jitter 0.04–0.5).
6. **Leve timbriche misurate** (6000 giri WOT): jitter 0.15/0.5/1.0/2.0 →
   centroide 790/1408/2104/2644 Hz, hi/lo 0.063/0.176/0.334/0.410 (RMS
   invariato): leva dominante, ma è rumore da ritardo variabile
   (±10 campioni), grana e non "presenza". `dF_F_mix` 0.01→0.3: nessun
   effetto (790→786 Hz). `airNoise` non testato.
7. **Residuo non testabile in folle**: mascheramento dei layer nativi in
   gara (ipotesi 4 sopra) e dinamica in marcia sotto carico; serve una
   registrazione in gara o A/B del `native_gain` da mixer.
8. **"Passaggio dati" TORCS→engine-sim e dt fisico 0.002: esclusi**
   (verifica 2027-01-01). (a) Il bridge non perde informazione: campioni
   `tCarElt` in `tdble`→`double`, WAV registrato prima di OpenAL; l'harness
   che riproduce gli stessi valori genera lo stesso timbro (bridge
   1617 Hz vs replay 1534 Hz nella banda 8500–9300 WOT). (b) Smussare il
   target RPM prima del dyno (media mobile ±50/±120 ms, harness arg
   `smoothN`) non cambia gli spettri: 1531→1539 Hz, hi/lo 0.190→0.191
   (stessa libreria, solo RMS/posizione di finestra variano ~1-3%). (c) Il
   `SimDeltaTime` 0.002 s della fisica non entra nella catena audio (il
   bridge vede solo snapshot a ~60–100 Hz) e il modello motore di simuv3 è
   un integratore lumped (`engine.rads += Tq/I·dt`, `engine.cpp:269`;
   in folle `engine.cpp:274` senza oscillazioni di combustione), quindi
   nessun aliasing in `_enginerpm`; all'limitatore l'ondulazione alimentava
   comunque la banda più brillante (1617 Hz). Eventuali oscillazioni con
   marcia inserita (feedback assale) restano coperte dal test "guida reale".

Prossimo passo: ascolto A/B/C/D dei replay — A attuale (jitter 0.5,
volume 1, clip ~2%), B app-faithful (jitter 0.15), C jitter 1.0 +
volume 0.7 (clip 0%), D jitter 0.5 + volume 0.7 (clip 0%) — e scelta tra
jitter come "presence" rumorosa e shelf EFX pulito (correzione (c)).
