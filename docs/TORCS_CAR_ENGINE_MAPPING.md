# TORCS → engine-sim: classi, modelli reali e candidati motore

> Analisi di riferimento per la milestone **M4 (mappatura motori / LOD)**.
> Data: 2027-01-01. Sorgente: scansione in sola lettura di
> `torcs-code/share/games/torcs/cars/<nome>/<nome>.xml` (campi `category`,
> `engine sample`, `revs limiter`, `turbo`) e dei `readme.txt` delle vetture.
> La mappa attiva del bridge è `torcs_car_map.txt` (ora contiene solo
> `car1-trb1` + default Ferrari F136); questo documento è la base per
> estenderla a tutte le 42 auto.

## 1. Motori engine-sim disponibili

Script con nodo `main` pronti in `assets/engines/`:

| Famiglia | Script | Note |
|---|---|---|
| I4 moto | `atg-video-1/04_hayabusa.mr` | Suzuki Hayabusa, molto acuto |
| I4 sportivo | `atg-video-1/05_honda_vtec.mr` | Honda B18C5 VTEC |
| Boxer 4 | `atg-video-1/06_subaru_ej25.mr`, `atg-video-2/01_subaru_ej25_eh.mr`, `02_subaru_ej25_uh.mr` | Subaru EJ25 (varianti) |
| I5 | `atg-video-1/07_audi_i5.mr` | Audi 2.3 inline-5 |
| I6 | `atg-video-2/03_2jz.mr` | Toyota 2JZ |
| V6 | `atg-video-2/04_60_degree_v6.mr` | V6 generico 60° |
| V6 | `atg-video-2/05_odd_fire_v6.mr` | V6 odd-fire (perni comuni) |
| V6 | `atg-video-2/06_even_fire_v6.mr` | V6 even-fire (perni sdoppiati) |
| V8 americano | `atg-video-2/07_gm_ls.mr` | GM LS |
| V8 italiano | `atg-video-2/08_ferrari_f136_v8.mr` | Ferrari F136 (usato per la TRB1) |
| V10 | `atg-video-2/10_lfa_v10.mr` | Toyota 1LR-GUE (LFA) |
| V12 aereo | `atg-video-2/11_merlin_v12.mr` | Rolls-Royce Merlin V-1650 (27 L) |
| V12 F1 | `atg-video-2/12_ferrari_412_t2.mr` | Ferrari 412 T2 |
| Radiali | `atg-video-1/08_radial_5.mr`, `atg-video-2/09_radial_9.mr` | Radial 5/9 cilindri |
| Altri | `atg-video-1/01_honda_trx520.mr` (ATV), `02_kohler_ch750.mr` (industriale), `03_harley_davidson_shovelhead.mr` (V-twin) | Non automobilistici |

Componenti motore **senza** nodo `main` (usabili con un piccolo wrapper, come
fatto per la Ferrari): `engines/bmw/M52B28.mr` (I6 europeo),
`engines/chevrolet/chev_truck_454.mr` (big-block V8),
`engines/chevrolet/engine_03_for_e1.mr`.

### Gap della libreria rispetto al parco TORCS

- **Flat-6 Porsche** (le `car2-trb1` usano `porsche_engine.wav`): il boxer 4
  Subaru è solo un proxy di architettura.
- **I4 turbo rally** vero (le WRC GrA sono tutte turbo in linea): il proxy è
  l'EJ25 boxer turbo.
- **V8 big-block americano come script pronto**: esiste solo il componente
  `chevrolet/chev_truck_454.mr` (da wrappare); il `gm_ls` è più moderno.
- **V12 stradale classico**: ci sono solo il V12 F1 `412_t2` (molto estremo) e
  il Merlin aeronautico; per Ferrari 250 GTO/Daytona il 412 T2 è il proxy
  architetturale, da ascoltare.

## 2. Mappatura per classe TORCS

Legenda giri: valore `revs limiter` dell'XML. `T` = flag turbo di gameplay.
I modelli delle Historic sono dichiarati nei `readme.txt`; quelli delle TRB
sono **dedotti dal sample** (il readme dice solo "Sports/Racing car model").

### Historic (19) — auto stradali/racing anni '60/'70

| Cartella | Modello reale | Giri | Candidato engine-sim | Note |
|---|---|---:|---|---|
| `kc-2000gt` | Toyota 2000 GT | 7000 | `03_2jz` (I6) | Stessa architettura I6, il 2JZ è più grande/moderno |
| `kc-5300gt` | Bizzarrini 5300 GT Strada | 6500 | `07_gm_ls` o `chev_454` | V8 Chevy (la 5300 montava il 327) |
| `kc-a110` | Alpine A110 | 8000 | `05_honda_vtec` | I4 sportivo leggero; manca un I4 Renault/Gordini |
| `kc-alfatz2` | Alfa Romeo TZ2 | 8000 | `05_honda_vtec` | I4 bialbero; timbro moderno ma architettura corretta |
| `kc-bigh` | Austin-Healey 3000 Mk II | 6000 | `03_2jz` / `bmw_M52` | I6 britannico; M52 come timbro europeo |
| `kc-cobra` | AC Cobra 427 Shelby | 7000 | `chev_454` / `07_gm_ls` | Big-block Ford; il 454 Chevy è il big-block più vicino disponibile |
| `kc-coda` | Cobra Daytona Shelby | 7500 | `07_gm_ls` / `chev_454` | V8 da corsa |
| `kc-conrero` | Opel GT Conrero | 7500 | `05_honda_vtec` | I4 |
| `kc-corvette-ttop` | Chevrolet Corvette 1969 | 6500 | `chev_454` / `07_gm_ls` | V8 americano d'epoca |
| `kc-daytona` | Ferrari 365 GTB/4 Daytona | 8000 | `12_ferrari_412_t2` | V12 Ferrari; il F1 è più acuto del Colombo stradale |
| `kc-db4z` | Aston Martin DB4 GT Zagato | 7500 | `03_2jz` / `bmw_M52` | I6 Aston |
| `kc-dbs` | Aston Martin DBS (I6) | 6000 | `bmw_M52` / `03_2jz` | Il readme punta a `Adbs`; prima serie a 6 cilindri |
| `kc-dino` | Ferrari Dino 246 GT | 8000 | `04_60_degree_v6` | Il Dino è un 65° V6; il 60° generico è il più vicino |
| `kc-ghibli` | Maserati Ghibli | 6000 | `08_ferrari_f136_v8` / `07_gm_ls` | V8 (prima serie); F136 per il carattere italiano |
| `kc-giulietta` | Alfa Romeo Giulietta Spider | 7000 | `05_honda_vtec` | I4 |
| `kc-grifo` | Iso Grifo | 6000 | `07_gm_ls` / `chev_454` | Montava V8 Chevy |
| `kc-gt40` | Ford GT40 Mk I | 7000 | `07_gm_ls` / `chev_454` | V8 Ford (289/427) |
| `kc-gto` | Ferrari 250 GTO | 9500 | `12_ferrari_412_t2` | V12 Ferrari; proxy racing |
| `kc-p4` | Ferrari 330 P4 Spider | 8500 | `12_ferrari_412_t2` | V12 prototipo: match di carattere racing |

### Offroad-4WD-GrA — WRC (6), tutte con sample turbo reali

| Cartella | Modello | Sample nativo | Giri | Candidato |
|---|---|---|---:|---|
| `pw-206wrc` | Peugeot 206 WRC | `206_engine.wav` | 8200 | `06_subaru_ej25` (proxy turbo rally) |
| `pw-306wrc` | Peugeot 306 WRC | — | 8200 | `06_subaru_ej25` |
| `pw-corollawrc` | Toyota Corolla WRC | `corolla1400hi2.wav` | 8500 | `06_subaru_ej25` / `03_2jz` (I6 non è la sua architettura: meglio il boxer turbo) |
| `pw-evoviwrc` | Mitsubishi Lancer Evo VI/VII | `evo7_engine_f.wav` | 8200 | `06_subaru_ej25` |
| `pw-focuswrc` | Ford Focus WRC | `ford2c.wav` | 8200 | `06_subaru_ej25` |
| `pw-imprezawrc` | Subaru Impreza WRC | `impreza2002_engine.wav` | 8200 | **`06_subaru_ej25` match diretto** |

### Offroad-RWD-GrA (2)

| Cartella | Modello | Giri | Candidato | Note |
|---|---|---:|---|---|
| `baja-bug` | Baja Bug (VW Maggiolino) | 5500 | `06_subaru_ej25` | Boxer 4, stessa architettura del VW |
| `buggy` | Buggy VW-like | 6500 | `06_subaru_ej25` | Boxer 4 |

### Classi racing e stradali moderne

| Cartella | Classe / modello dedotto | Sample nativo | Giri | Turbo | Candidato engine-sim |
|---|---|---|---:|:---:|---|
| `155-DTM` | Alfa Romeo 155 V6 TI DTM | `renault-v10.wav` (segnaposto) | 12500 | | `04_60_degree_v6` / `06_even_fire_v6` |
| `p406` | Peugeot 406 Supertourisme (FWD) | — | 6500 | | `05_honda_vtec` |
| `acura-nsx-sz` | Acura NSX (V6 Honda) | `nsx.wav` | 8500 | | `04_60_degree_v6` (manca un V6 Honda) |
| `car1-ow1` | Open-wheel fantasy (sample Renault V10) | `renault-v10.wav` | 18700 | | `10_lfa_v10` o `12_ferrari_412_t2`; **attenzione**: 18700 RPM oltre il regime di progetto degli script, da verificare col dyno lock |
| `car1-stock1` | Stock car NASCAR | `ford1b.wav` | 9000 | | `07_gm_ls` |
| `car1-stock2` | Stock car NASCAR | `ford1b.wav` | 7000 | | `07_gm_ls` |

### TRB1 / TRB3 — auto fantasy con sample di auto reali (9)

| Cartella | Sample → modello dedotto | Giri | Turbo | Candidato |
|---|---|---:|:---:|---|
| `car1-trb1` | `f360.wav` → Ferrari 360 Modena | 9152 | sì (gameplay) | **`08_ferrari_f136_v8` (già mappata e approvata)** |
| `car2-trb1` | `porsche_engine.wav` → Porsche (911/GT) | 8500 | | proxy `06_subaru_ej25` (boxer) o `04_v6`; manca flat-6 |
| `car3-trb1` | `lotus.wav` → Lotus (Elise/Exige?) | 8500 | | `05_honda_vtec` se I4; verificare il modello |
| `car4-trb1` | `viper_long.wav` → Dodge Viper V10 | 8500 | | `10_lfa_v10` (unico V10, carattere diverso) o `07_gm_ls` (più americano) |
| `car5-trb1` | `clkdtmb2.wav` → Mercedes CLK DTM V8 | 8500 | | `08_ferrari_f136_v8` / `07_gm_ls` |
| `car6-trb1` | `f360.wav` → Ferrari | 8500 | sì | `08_ferrari_f136_v8` |
| `car7-trb1` | `f360.wav` → Ferrari | 8500 | sì | `08_ferrari_f136_v8` |
| `car8-trb1` | `clkdtmb2.wav` → Mercedes CLK DTM | 8500 | | `08_ferrari_f136_v8` |
| `car1-trb3` | `f360.wav` → Ferrari | 8200 | sì | `08_ferrari_f136_v8` |

## 3. Costo CPU e strategia multi-auto (LOD)

Benchmark del 2027-01-01 su i3-12100 (4 core / 8 thread), tool
`es-audio-wav-test` con script Ferrari F136 a 6000 RPM / throttle 1.0 per
15 s simulati, update a 100 Hz con sleep real-time:

```
real 17.939 s   user 17.392 s   sys 0.041 s   cpu 97%
```

→ **~0.97 core per istanza engine-sim** nel caso V8 WOT con IR lunga
(fisica + thread audio del synth + convoluzione). La sessione TORCS con 1
solo bridge è rimasta a **60 FPS**.

### Benchmark multi-istanza headless (`tools/es_audio_multi_bench`)

Stessa macchina, script Subaru EJ25 (`assets/main.mr`) a 3500 RPM / throttle
0.8, passo 100 Hz, 8 s nominali per N istanze in un processo; `getrusage`
somma anche i thread audio del synth. Tutte le istanze tengono i 3500 RPM
(`locked=yes`).

| N motori | wall reale | fattore real-time | CPU totale | CPU per engine-sim-secondo |
|---:|---:|---:|---:|---:|
| 1 | 8.10 s | ×1.01 | 5.19 s | 0.649 |
| 2 | 8.05 s | ×1.01 | 9.97 s | 0.623 |
| 4 | 15.59 s | ×1.95 | 19.99 s | 0.625 |
| 8 | 31.62 s | ×3.95 | 40.60 s | 0.634 |

Il costo di sintesi+fisica è **lineare: ~0.63 CPU-secondi per secondo
simulato per motore** (il V8 Ferrari WOT con IR lunga sale a ~0.97). Però
oltre N=2 il **loop sequenziale di `es_audio_update` nel thread chiamante**
non rispetta più la cadenza 100 Hz: nel microbenchmark ogni update costa
~5 ms/motore (4 motori → ~19.5 ms/tick; 8 → ~39.5 ms). Nel bridge TORCS
questo update gira nel frame loop di `grRefreshSound` (~60 FPS, budget
16.7 ms): 1 motore è verificato a 60 FPS; 2–3 vicine sono plausibili nel
budget; 4+ richiedono di stepare le AI a frequenza ridotta o su un thread
dedicato (M5), non nel frame loop.

Tabella di fattibilità aggiornata:

| Auto engine-sim simultanee | Costo synth | Impatto frame loop | Fattibilità |
|---:|---|---|---|
| 1 (player) | ~0.6–1.0 core | ~5 ms/frame | ottima, verificato 60 FPS |
| 2–3 (player + vicine) | ~1.3–3 core | ~10–15 ms/frame | limite pratico, con IR corte |
| 4–8 | ~2.5–8 core | ~20–40 ms/frame | serve update AI fuori dal frame loop |
| 20 (tutte) | ~13–20 core | sequenziale, non real-time | non fattibile col bridge attuale |

OpenAL non è il limite (i ~20 source streaming entrano col config
`sources=512`); il limite è la CPU synth ×N e, soprattutto, il tempo di step
sequenziale nel frame. Ridurre la frequenza di update della fisica AI aiuta
sul frame time ma poco sul costo audio del synth (lavora comunque a 44.1 kHz
per ogni motore); il risparmio grosso resta **non sintetizzare le auto
lontane**.

Strategia consigliata (già nel piano M4/M5):

1. **Player**: engine-sim completo, sempre.
2. **Auto vicine** (entro un raggio, max 2–4): engine-sim con IR di scarico
   corte/neutre (il fallback a impulso singolo in `es_audio_c.cpp` è la via
   veloce), motori a meno cilindri, eventuale update RPM più rado.
3. **Auto lontane**: sample nativi TORCS (costo quasi nullo: sola
   riproduzione OpenAL con pitch/filtro), come avviene oggi per tutte le AI.
4. In futuro (M5) si può mixare il PCM di più motori in **un solo** source
   OpenAL e valutare un processo audio separato con IPC.

## 4. Proposta di ordine per estendere `torcs_car_map.txt`

1. Subito, basso rischio e alto impatto: le altre **TRB1/TRB3** (stessa
   categoria della player; `f360`/`clkdtm` → F136, `viper` → V10/LS,
   `porsche` → boxer proxy).
2. **Stock car** e **Baja/Buggy** (match architetturali forti: LS e EJ25).
3. **WRC** con l'EJ25 (unico turbo rally disponibile).
4. **Historic americane** con LS/454 e **Ferrari/Porsche** d'epoca con
   V12/V6/boxer proxy: richiedono ascolti comparativi e qualche wrapper
   (M52, 454).
5. Le classi open-wheel e i casi oltre i 10000 RPM vanno validati col dyno
   lock prima di essere mappati in modo definitivo.
