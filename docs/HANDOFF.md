# HANDOFF — Integrazione audio engine-sim × TORCS

> Aggiornato: **2027-01-01**. Questo documento è il punto di ripartenza unico:
> stato, repository, architettura, comandi, decisioni prese e questioni aperte.
> I documenti di approfondimento sono linkati nella sezione 5.

---

## 0. TL;DR — dove siamo

- Il **motore audio engine-sim è integrato in TORCS** come libreria statica
  headless (`es-audio`) + bridge header-only OpenAL nel modulo `ssggraph`, con
  **RPM e throttle agganciati alla vettura umana**, mute/selezione layer
  nativi, **mixer runtime a file** e registrazione WAV/CSV. Funziona in gara
  ed è stato verificato con sessioni automatiche.
- La **mappatura delle curve di coppia** (Strada A) è stata generata col dyno
  engine-sim e **applicata a 41 delle 42 auto TORCS** (doppio albero
  sorgente+runtime); una sola (`car1-ow1`, F1 fantasy 18700 rpm) mantiene la
  curva originale.
- Tutto il codice e i dati sono **committati e pushati** sui fork GitHub
  `protomielino/engine-sim` e `protomielino/torcs-code`.
- **Fronte aperto principale**: taratura del timbro/livello in accelerazione
  (l'utente percepisce il suono "chiuso/sordo" sotto carico); diagnosi
  spettrale già fatta, correzione non ancora applicata/ascoltata. Poi test di
  guida reale delle 40 curve batch e LOD multi-auto.

---

## 1. Repository, branch, accessi

### engine-sim (motore audio + tooling)

- Path locale: `/home/plinio/Documents/projects/engine-sim`
- GitHub: `git@github.com:protomielino/engine-sim.git` (pubblico, SSH key
  `~/.ssh/id_ed25519`, utente `protomielino`).
- Branch di lavoro: **`master`** (tutto pushato). HEAD contenuto alla stesura:
  `1e9d792` (dopo questo handout viene aggiunto un commit docs).
- Upstream originale: `https://github.com/ange-yaghi/engine-sim` (remote
  `upstream`); i submodule sono forkati sotto `protomielino/*` e `.gitmodules`
  punta ai fork HTTPS con rewrite SSH globale.

### TORCS (simulatore + bridge)

- Path locale: `/home/plinio/Documents/projects/torcs-code`
- GitHub: `git@github.com:protomielino/torcs-code.git` (pubblico), remote
  **`github`** (SSH). L'`origin` storico è
  `git://git.code.sf.net/p/torcs/code` (SourceForge, read-only; lasciato come
  upstream).
- Branch di lavoro: **`engine-sim-audio-bridge`** (HEAD `bfd16992`, pushato).
  Esistono anche `master` e `relative-board-fixes` pushati su `github`.
- Il bridge vive nel modulo grafico:
  `torcs/torcs/src/modules/graphic/ssggraph/`
  (`grsound.cpp`, `grESoundBridge.h`, `Makefile`).
- Build/install TORCS: launcher
  `/home/plinio/Documents/projects/torcs-code/bin/torcs`
  (script bash → `lib/torcs/torcs-bin -l ~/.torcs -L lib/torcs -D share/games/torcs`).

> `gh` **non è installato** e non ci sono token API configurati: la creazione
> dei repo GitHub è stata fatta dall'utente nel browser; git push/pull via SSH
> funziona senza altro.

---

## 2. Architettura in 30 secondi

```
engine-sim core (Engine/Simulator/Synthesizer/Dynamometer, C++)
        │  libreria statica libes-audio.a  (target CMake `es-audio`, PIC in build-pic/)
        │  API C stabile: es_audio_create / startup / update / read_s16 /
        │                 get_simulated_rpm / get_dyno_torque /
        │                 get_filtered_dyno_torque / destroy
        ▼
grESoundBridge.h  (header-only, incluso da grsound.cpp)
   - una istanza engine-sim per la vettura umana (v1)
   - source OpenAL streaming mono16 44.1 kHz, 8 buffer × 1024 frame
   - mixer runtime: native_gain / engine_gain da file ricaricato a caldo
   - recorder WAV/CSV opzionale (ES_RECORD_WAV / ES_RECORD_CSV)
        │  PCM int16
        ▼
OpenAL Soft (contesto creato da OpenalSoundInterface, 44.1k richiesti)
        + suoni nativi TORCS (gomme/strada/crash/...) con gain ducked
        ▼
PipeWire / ALSA Pro (device di sistema)
```

- **Aggancio RPM**: `tCarElt::_enginerpm` è in realtà `engine.rads`
  (rad/s; vedi `simuv3/simu.cpp:456`), **non RPM**. In `grsound.cpp` si
  converte `rpm = _enginerpm * 60 / (2π)`.
- **Throttle**: `car->ctrl.accelCmd` (0..1); l'API C applica uno smoothing
  0.5 interno e il dyno hold forza i giri engine-sim su quelli TORCS.
- **Mute layer nativi** (solo quando il bridge è attivo): per la vettura umana
  si azzerano `engine`, `turbo`, `axle`, `engine_backfire` e il bool
  `gear_changing`; il turbo è azzerato per **tutte** le auto. Poi TUTTI i
  `QSoundChar.a` continui di ogni auto vengono moltiplicati per
  `native_gain` (duck generale del letto nativo). I one-shot
  crash/bang/bottom-crash/gear usano `setVolume(1.0)` hard-coded e restano
  eventi a volume proprio.
- **Perché il bridge crea la source in `grInitSound`**: TORCS alloca ~256
  source OpenAL (22 static + ~234/490 dynamic); una source richiesta nel loop
  refresh dopo l'allocazione del pool fallisce con `AL_INVALID_VALUE (0xa005)`.
  Creandola prima del pool TORCS funziona (TORCS perde 1 source dinamica,
  warning `allocating dynamic source index 489` benigno). In alternativa il
  launcher usa `ALSOFT_CONF=tools/alsoft-engine-sim.conf` con `sources=512`.

---

## 3. Stato delle milestone

| Milestone | Stato | Note |
|---|---|---|
| M0 spike RPM-lock + WAV | ✅ verificato | picchi FFT = frequenza combustione attesa |
| M1 libreria `es-audio` + API C + dumper | ✅ verificato | `es-audio-wav-test` |
| M2 bridge OpenAL in TORCS | ✅ **in gara e pushato** | RPM/throttle, mute, mixer, recorder, fallback `TORCS_ES_AUDIO=0` verificato live |
| M3 build/deploy riproducibile | ✅ scriptato | `tools/build_torcs_bridge.sh` (PIC + build ssggraph + deploy + check simboli/sha). Residuo opzionale: vendoring `3rdparty/esaudio` e `ES_AUDIO.md` per fork ridistribuibile |
| M4 mappatura curve + taratura audio + LOD | 🟡 **curve batch applicate**; taratura timbro WOT e LOD multi-auto aperti | vedi §7 |
| M5 riuso Speed Dreams/RSR, IPC, API stabile | ⬜ futuro | processo audio separato / socket JSON / pannello mixer |

---

## 4. Cronologia commit utili

### engine-sim (`master`, pushato)

- `1e9d792` — batch tooling: mappa 42 auto + `torcs_batch_*` + 8 curve dyno + nota diagnosi audio.
- `e6c1a45` — `es_audio_startup()` (starter+free-run), `torcs_apply_torque_curve.py`, mappa F136 corretta, `es-dyno-probe`.
- `89183a6` — primo `es-audio-dyno-map` + confronto curve (poi corretto con startup).
- `e74a0ae` — URL fork TORCS nei doc.
- `4d85d3c` — piano Strada A coppia.
- `26516c6` — esempio mixer + roadmap mixer/editor (piano sez. 12).
- `32889f4` — nota fallback `TORCS_ES_AUDIO=0`.
- `be11133` — benchmark multi-istanza CPU.
- (più indietro) porting Linux, selettore F4/F5, mouse-drive P, API audio, bridge.

### TORCS (`engine-sim-audio-bridge`, pushato su `github`)

- `bfd16992` — **batch 40 XML curve** engine-sim (1386+/2661−).
- `0b6dac1e` — curva TRB1 F136 manuale (poi il batch l'ha resa identica).
- `574c13e6` — merge `relative-board-fixes` nel bridge.
- `385c9a05` — `.gitignore` per `lib/`, `share/`, `.torcs.rc`.
- `c00f75de` — fix build Linux locali (`Make-config` prefix/libdir/flag,
  `config.h HAVE_STRNDUP`, path Doxygen).
- `c9270654` — mixer runtime + duck layer nativi.
- (più indietro) bridge M2, correzione rad/s, turbo mute, recorder, Makefile.

---

## 5. Documenti di approfondimento (in `engine-sim/docs/`)

- **`HANDOFF.md`** — questo file.
- `TORCS_AUDIO_INTEGRATION_PLAN.md` — piano completo M0–M5, architettura,
  hook, **sez. 12 mixer runtime + roadmap editor**, **sez. 13 diagnosi suono
  "chiuso" in accelerazione**.
- `TORCS_CAR_ENGINE_MAPPING.md` — tabella 42 auto TORCS → motore engine-sim
  con motivazioni (sample/realtà), costi CPU e strategia LOD.
- `TORCS_ENGINE_TORQUE_INTEGRATION.md` — **Strada A**: come TORCS calcola la
  coppia (`data points` XML → `CalculateTorque` → `SimEngineUpdateTq`),
  alternative A/B/C, tool dyno-map, calibrazione, rollout batch; **sez. 9.1**
  con l'esito della prima mappa e la correzione startup.
- `dyno-maps/README.md` — risultati numerici del confronto curve
  TRB1-originale vs F136-engine-sim, tabella e grafico
  `f136_vs_torcs.png`; `dyno-maps/curves/*.csv` sono le 8 curve motore
  generate.
- `LINUX_PORTING_PLAN.md` — note del porting SDL2/OpenGL/GCC/CMake.

---

## 6. File e percorsi chiave

### engine-sim

- API C: `include/es_audio.h`, implementazione `src/es_audio_c.cpp`
  (create/startup/update/read_s16/get_simulated_rpm/get_dyno_torque/
  get_filtered_dyno_torque/destroy).
- Tool:
  - `tools/es_audio_wav_test.cpp` → `build/es-audio-wav-test` (WAV offline a RPM fissi).
  - `tools/es_audio_dyno_map.cpp` → `build/es-audio-dyno-map` (griglia RPM → CSV coppia; chiama `es_audio_startup`).
  - `tools/es_dyno_probe.cpp` → `build/es-dyno-probe` (diagnostica starter/free-run/hold).
  - `tools/torcs_apply_torque_curve.py` (CSV → sezione XML `data points`, chirurgico).
  - `tools/torcs_batch_generate_curves.sh` (wrapper `.dyno_*` + dyno-map parallelo).
  - `tools/torcs_batch_apply_curves.py` (applica a tutte le auto della mappa).
  - `tools/run_torcs_record.sh` (avvia TORCS con env recorder + `ALSOFT_CONF`).
  - `tools/torcs_es_mixer.example.cfg` (formato mixer).
  - `tools/audio_spectral_diag.py` (diagnosi spettrale; path WAV hardcoded dell'ultima sessione, da adattare).
- Mappa unica auto→motore (+ terza colonna curve key): `torcs_car_map.txt`.
- Build:
  - `build/` — app e tool (CMake normale).
  - `build-pic/` — librerie PIC linkate nel modulo TORCS.
- Config OpenAL: `tools/alsoft-engine-sim.conf` (`sources=512`).

### TORCS

- Modulo audio/grafico:
  `torcs/torcs/src/modules/graphic/ssggraph/grsound.cpp` (hook init/update/
  shutdown, conversione rad/s, duck, chiamate mixer) e
  `.../ssggraph/grESoundBridge.h` (tutta la logica bridge + mixer file +
  recorder WAV/CSV).
- Build modulo: stesso `Makefile` in quella cartella (variabile
  `ES_AUDIO_ROOT ?= /home/plinio/Documents/projects/engine-sim`; inietta
  `-DES_BRIDGE_DEFAULT_DATA_DIR`).
- `.so` deployata:
  `/home/plinio/Documents/projects/torcs-code/lib/torcs/modules/graphic/ssggraph.so`
  (copia del build; il launcher carica questa).
- XML auto **sorgente tracciato**:
  `torcs/torcs/data/cars/models/<car>/<car>.xml`.
- XML auto **runtime** (usato dal gioco, albero `share/` ignorato da git):
  `/home/plinio/Documents/projects/torcs-code/share/games/torcs/cars/<car>/<car>.xml`.
- Config utente: `~/.torcs/config/sound.xml` (`state=openal`, volume 100);
  driver/controlli `~/.torcs/drivers/human/human.xml`
  (auto `car1-trb1`; **W** acceleratore, **E** freno, click SX/DX marce).

### File runtime effimeri in `/tmp` (non in git, non sopravvivono al reboot)

- `/tmp/torcs_es_mixer.cfg` — mixer live letto dal bridge
  (`native_gain`, `engine_gain`). **Valori attuali scelti dall'utente nei test:
  `native_gain=0.7`, `engine_gain=0.9`** (il default nel codice è 0.5/1.0 e
  l'esempio repo è 0.5/1.0: da promuovere a default persistente dopo conferma).
- `/tmp/torcs_curve.wav/.csv/.log` — ultima sessione smoke con curve.
- `/tmp/car1-trb1.runtime.orig.xml`, `/tmp/car1-trb1.source.orig.xml` — backup
  XML TRB1 pre-curva F136 (la curva racing originale è comunque recuperabile
  da git: vedi §8).
- `/tmp/opencode/spectral_diag.py`, `compare_curves.py`, helper X11
  `xin.c`/`torcs_in.c` (quest'ultimo anche in
  `/home/plinio/Documents/projects/engine-sim/tools/audio_spectral_diag.py`).

---

## 7. Questioni aperte (ordinate per priorità)

1. **Taratura timbro/livello in accelerazione** (segnalazione utente;
   analisi A/B numeriche completate 2027-01-01, correzione da scegliere
   all'ascolto — dettaglio in piano sez. 13.1).
   - **Respinta l'ipotesi `dt`**: replay headless del profilo CSV con `dt`
     reale vs fisso 0.01 → spettri identici (955 vs 963 Hz).
   - **Niente di specifico del bridge**: a parità di banda (WOT 8500–9300
     giri) bridge/replay/offline steady sono equivalenti (1617/1534/1478 Hz).
   - **Causa principale nel modello**: a giri costanti aprire il gas
     scurisce (6000 giri: 1817→1408 Hz da thr 0 a 1; zona più scura 3000
     WOT, 939 Hz) e il **leveler** del synth appiattisce/inverte i livelli
     (minimo RMS 0.665 > WOT 0.500) — "forte in rilascio, chiuso a gas
     aperto". Clip int16 trasversale (fino a 3.3% steady WOT), azzerabile
     col volume float del synth (esiste a monte: `synthesizer.cpp:321`).
   - **Divergenza app/headless trovata ma in direzione opposta**: l'app
     applica jitter/noise/hf_gain da script, `es_audio_create` no; per il
     F136 allinearli scurisce (jitter 0.5→0.15: 1408→790 Hz a 6000 WOT).
     Da correggere per gli altri motori, non è la causa qui.
   - **Leva timbrica dominante = jitter** (0.15→2.0: 790→2644 Hz), ma è
     rumore; `dF_F_mix` inerte. Resta da decidere all'ascolto tra jitter
     "presence" e shelf EFX pulito; residuo: mascheramento in gara.
   - File d'ascolto: `/tmp/opencode/replay{,B,C,D}_fixed.wav` (A attuale,
     B app-faithful, C jitter 1.0+volume 0.7, D jitter 0.5+volume 0.7).
   - Poi: promuovere i valori mixer graditi (0.7/0.9) a default.

2. **Guida reale delle 40 curve batch**. XML validati (84 file, 0 errori) e
   procedura identica alla TRB1 testata in avvio, ma **solo la TRB1 è stata
   verificata in gara**. Da provare almeno una rappresentante per gruppo:
   WRC (EJ25), stock (LS), Historic V12 (412), 155-DTM (V6), Viper (LFA).
   Possibili ritocchi di scala per V12 storiche e stock. Revert di un'auto:
   `git -C torcs-code checkout <commit-pre-batch> -- <path XML>` e ricopia in
   `share/`, oppure `git revert bfd16992` per l'intero batch.

3. **`car1-ow1` esclusa dal batch**: F1 fantasy a 18700 rpm fuori dal dominio
   dei motori engine-sim mappati (il 412 T2 arriva ~10000 nella curva
   generata). Mantiene la curva TORCS originale. Decidere se creare un motore
   F1 ad altissimi giri o estrapolare con clamp dedicato.

4. **Accoppiamenti motore più fedeli (opzionale)**: per le Historic I6
   britanniche ora si usa il 2JZ (I6 giapponese); esiste
   `engines/bmw/M52B28.mr` come componente senza wrapper `main`
   (`bmw_m52b28_head`): volendo si crea un wrapper e una curva dedicata.
   Analogamente `chevrolet/chev_truck_454.mr` per le V8 americane grandi e
   `audi/i5.mr` per la I5.

5. **LOD multi-auto nel bridge** (la mappa 42 auto è già pronta): oggi il
   bridge sintetizza **solo la vettura umana**; le AI usano i sample nativi
   duckati. Budget CPU misurato: ~0.63 core/s per motore (Subaru 3500) fino a
   ~0.97 per il F136 WOT; il loop di step sequenziale nel frame TORCS costa
   ~5 ms/motore. Strategia: max 2–4 vetture engine-sim (umana + vicine),
   motori semplici/IR corte per le AI, sample nativi per le lontane.

6. **M3 residuo ridistribuzione**: vendoring delle statiche in
   `torcs/torcs/3rdparty/esaudio` + `ES_AUDIO.md`, così il modulo TORCS non
   dipende dal path assoluto `/home/plinio/...` (oggi overridable con
   `ES_DATA_DIR` / `ES_AUDIO_ROOT`, ma il default è macchina-specifico).

7. **M5**: congelare l'API C come ABI stabile; processo audio separato o
   socket JSON/Unix per mixer e assegnazione motori live; riuso
   dell'adapter su Speed Dreams / RSR.

8. **Pulizia minore**: `tools/__pycache__/` generato dall'import del modulo
   Python (già aggiunto `__pycache__/` al `.gitignore` locale nel turno
   handout); i `*.gen.log` delle curve sono stati committati volutamente come
   diagnostica.

---

## 8. Ricette operative rapide

```bash
E=/home/plinio/Documents/projects/engine-sim
R=/home/plinio/Documents/projects/torcs-code

# Build engine-sim app + tool
cmake --build "$E/build" -j8

# Build PIC + ricompila/deploy ssggraph (consigliato dopo modifiche a grsound/bridge)
"$E/tools/build_torcs_bridge.sh"

# Avvia TORCS con registrazione bridge (WAV/CSV in /tmp)
"$E/tools/run_torcs_record.sh"
#   variabili utili: ES_RECORD_WAV, ES_RECORD_CSV, TORCS_ES_AUDIO=0,
#                    ES_DATA_DIR, ES_MIXER_FILE, ALSOFT_CONF (già nello script)

# Rigenerare UNA curva motore (dalla build/, wrapper in assets/)
cd "$E/build"
./es-audio-dyno-map ../assets/.torcs_bridge_main.mr /tmp/f136.csv 1000 10000 250 1.0

# Diagnosticare avviamento/dyno
./es-dyno-probe ../assets/.torcs_bridge_main.mr 5000

# Applicare una curva a una o due copie XML
python3 "$E/tools/torcs_apply_torque_curve.py" /tmp/f136.csv \
  "$R/share/games/torcs/cars/car1-trb1/car1-trb1.xml" \
  "$R/torcs/torcs/data/cars/models/car1-trb1/car1-trb1.xml"

# Batch completo (generazione curve motori unici + applicazione a tutte le auto)
bash "$E/tools/torcs_batch_generate_curves.sh"
python3 "$E/tools/torcs_batch_apply_curves.py"            # --dry-run per provare

# Mixer live a gioco aperto (ricarica ~3/s)
printf 'native_gain=0.7\nengine_gain=0.9\n' > /tmp/torcs_es_mixer.cfg
```

### Ripristino curva TRB1 originale (se il backup /tmp è sparito)

La curva racing originale è in git TORCS nel commit prima della sostituzione:

```bash
git -C "$R" show 0b6dac1e~1:torcs/torcs/data/cars/models/car1-trb1/car1-trb1.xml \
  > "$R/torcs/torcs/data/cars/models/car1-trb1/car1-trb1.xml"
cp "$R/torcs/torcs/data/cars/models/car1-trb1/car1-trb1.xml" \
   "$R/share/games/torcs/cars/car1-trb1/car1-trb1.xml"
```

Per ripristinare **tutte** le curve batch: `git -C "$R" revert bfd16992`
(poi ricopiare gli XML in `share/` o rieseguire l'installazione dati).

---

## 9. Prossima sessione suggerita (checklist)

1. `cd engine-sim && git pull` (se si lavora da un'altra macchina) e
   `git -C torcs-code pull github engine-sim-audio-bridge`.
2. Decidere il fronte: **(a)** taratura audio WOT con A/B di ascolto +
   eventuale `presence_gain`/dt fix; **(b)** prova guida delle curve batch e
   ritocco scale; **(c)** LOD multi-auto; **(d)** packaging/portabilità.
3. Per il test audio usare `run_torcs_record.sh`, guidare 2–3 min variando
   gas/rilascio, chiudere pulito, analizzare WAV/CSV con
   `tools/audio_spectral_diag.py` (aggiornare i path hardcoded).
4. Aggiornare questo HANDOFF e i doc dopo ogni passo significativo; committare
   e pushare su entrambi i fork.
