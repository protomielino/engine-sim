# TORCS × engine-sim — Il motore engine-sim come modello di coppia della simulazione (Strada A)

> Stato: **analisi e piano completo, nessuna implementazione del tool ancora
> effettuata** (2027-01-01). Questo documento raccoglie quanto verificato sul
> codice e le alternative, per poter realizzare la Strada A in un secondo
> momento senza rifare l'indagine. La direzione è stata approvata; il lavoro
> operativo inizia dal paragrafo 5.

---

## 1. Risposta alla domanda di partenza

Oggi **la simulazione del veicolo e del motore è interamente TORCS**;
engine-sim è solo un sintetizzatore audio pilotato in "inseguimento" dei giri
TORCS. In particolare:

- TORCS calcola la coppia motore dalla **sua** curva `Tq(rpm)` e la applica a
  trasmissione, frizione, ruote e dinamica del veicolo.
- Il bridge audio (`grESoundBridge` in `ssggraph`) legge `_enginerpm`
  (in realtà `engine.rads`, vedi oltre), acceleratore, marcia e velocità, e
  **forza** il motore engine-sim a quei giri tramite il `Dynamometer` in
  modalità `m_hold`. La coppia calcolata da engine-sim **non torna a TORCS**.

La domanda era: *è possibile invertire il flusso e fare in modo che la parte
motore della simulazione TORCS usi "l'output" di engine-sim?*

**Sì**, e la via più efficace nell'architettura reale di TORCS non è
sostituire tutto il loop fisico, ma usare engine-sim come **banco dinamometrico
per produrre la curva di coppia che TORCS già consuma**. TORCS stessa, infatti,
non simula la termodinamica del motore: usa una mappa quasi-statica
`coppia = f(rpm)` moltiplicata per l'acceleratore. Generare quella mappa con
engine-sim allinea fisica e audio allo stesso motore senza un accoppiamento
runtime ad alta frequenza.

---

## 2. Come funziona il modello motore di TORCS (verificato nel codice)

Modulo di simulazione: `torcs/torcs/src/modules/simu/simuv3/`
(versione `1.3.10` nel clone; anche `simuv2` ha una struttura analoga).

### 2.1 La curva di coppia viene dai `data points` dell'XML auto

Nel file della vettura, sezione `Engine`, esiste una sotto-sezione
`data points` con punti numerati:

```xml
<section name="Engine">
  <attnum name="revs maxi"  unit="rpm" val="10000"/>
  <attnum name="revs limiter" unit="rpm" val="9152"/>
  <attnum name="tickover"   unit="rpm" val="900"/>
  <attstr name="turbo" val="true"/>
  ...
  <section name="data points">
    <section name="1">
      <attnum name="rpm" unit="rpm" val="0"/>
      <attnum name="Tq" unit="N.m" min="0.0" max="100.0" val="100.0"/>
    </section>
    <!-- ... altri punti rpm/Tq ... -->
  </section>
</section>
```

File di riferimento per la TRB1:

- albero installato (quello letto dal gioco):
  `share/games/torcs/cars/car1-trb1/car1-trb1.xml`;
- albero sorgente nel repo:
  `torcs/torcs/data/cars/car1-trb1/car1-trb1.xml`
  (il percorso esatto va confermato al momento della generazione; i due
  alberi vanno tenuti sincronizzati o si ricostruisce/reinstalla).

Il caricamento della curva e il calcolo di picco coppia/potenza sono in
`simuv3/engine.cpp` (intorno a `engine.cpp:100-120`): per ogni punto
`edesc[i]` legge `data->rads` (i giri XML in `rpm` vengono convertiti in
`rad/s` in fase di parsing) e `edesc[i].tq`, e calcola:

```cpp
data->Tq = edesc[i].tq;
...
car->engine.curve.maxTq = maxTq;
car->engine.curve.maxPw = data->rads * edesc[i].tq;   // P = omega * T
car->engine.curve.rpmMaxPw = data->rads;
```

La funzione `CalculateTorque(engine, rads)` (definita nello stesso
`engine.cpp` / relativo header) **interpola** la curva al regime richiesto.
> Da approfondire durante l'implementazione: ordine dei punti, tipo di
> interpolazione (lineare/spline), eventuale estrapolazione oltre gli estremi
> e se la curva è espressa in `N·m` all'albero motore o già corretta per
> qualche fattore.

### 2.2 La coppia applicata: `SimEngineUpdateTq`

`simuv3/engine.cpp`, `SimEngineUpdateTq(tCar *car)`:

```cpp
if (engine->rads < engine->tickover) {            // motore sotto il minimo
    clutch->state = CLUTCH_APPLIED;
    clutch->transferValue = 0.0f;
}
...
if (engine->rads > engine->revsMax) engine->rads = engine->revsMax;

tdble EngBrkK = curve->TqAtMaxPw * engine->brakeCoeff
              * (0.1f + 0.9f * engine->rads / engine->revsMax);

if (engine->rads < engine->tickover) {
    engine->Tq = 0.0f;
    engine->rads = engine->tickover;
} else {
    tdble Tq_max = CalculateTorque(engine, engine->rads); // curva
    tdble alpha  = car->ctrl->accelCmd;                   // 0..1
    if (engine->rads > engine->revsLimiter) alpha = 0.0;  // limitatore
    tdble Tq_cur = (Tq_max + EngBrkK) * alpha;
    engine->Tq = Tq_cur;
    if (engine->rads > engine->tickover) engine->Tq -= EngBrkK; // freno motore
    ...consumo carburante con SimDeltaTime...
}
```

Punti chiave:

- La risposta all'acceleratore è **lineare**: `Tq = Tq_max(rpm) * alpha`,
  con sottrazione del freno motore. Non esiste una mappa 2D
  `Tq(rpm, throttle)`: la curva descrive la **coppia massima WOT** e
  l'acceleratore è un moltiplicatore.
- Il limitatore azzera `alpha` oltre `revsLimiter`.
- Il turbo dichiarato nell'XML (`turbo=true`, `turbo rpm`, `turbo factor`,
  `turbo lag`) viene applicato altrove nel modello (da verificare in
  `engine.cpp`/`transmission.cpp`): **non va duplicato** se la curva generata
  da engine-sim include già l'effetto turbo del `.mr`.
- I giri motore sono il risultato della cinematica di trasmissione
  (`SimEngineUpdateRpm`, marce, frizione, velocità ruota), non di una
  integrazione libera dell'albero.

### 2.3 Frequenza e separazione dei moduli

- La fisica gira nel modulo **`simuv3`** con il proprio passo deterministico
  (`SimDeltaTime`, usato anche nel consumo carburante); il valore esatto del
  passo e gli eventuali sotto-step sono definiti in `simu.cpp` /
  `SimulationOptions` / `sim.h` e vanno usati quelli, non il `dt` grafico.
- L'audio e il bridge engine-sim vivono nel modulo grafico **`ssggraph`**
  (`grsound.cpp`), che riceve `tCarElt` in lettura dopo lo step fisico e
  viene aggiornato a ~60–100 Hz. **Scrivere fisica del veicolo da `ssggraph`
  è un anti-pattern**: il modulo sim può sovrascrivere i valori e il passo
  non è quello fisico.

---

## 3. Cosa espone engine-sim per chiudere il ciclo

### 3.1 Il dinamometro calcola già la coppia

`src/dynamometer.cpp` / `include/dynamometer.h`:

```cpp
class Dynamometer : public atg_scs::Constraint {
    double getTorque() const;          // riga 51
    double m_rotationSpeed;            // regime imposto in hold (rad/s)
    double m_maxTorque;                // default 10000 ft-lb (non satura)
    bool   m_hold;
};
```

Implementazione:

```cpp
double Dynamometer::getTorque() const {
    return (m_bodies[0]->v_theta > 0)
        ? -atg_scs::Constraint::F_t[0][0]
        :  atg_scs::Constraint::F_t[0][0];
}
```

`F_t[0][0]` è la **forza/coppia vincolare risolta** dal solutore
`atg_scs` per il vincolo banco–manovellismo. In modalità `m_hold` con
`m_rotationSpeed` fissato, il banco trattiene il motore al regime richiesto;
la coppia vincolare è, a regime stazionario, la **coppia motore media
all'uscita del manovellismo** (con il segno corretto da normalizzare; in
transitorio include anche termini inerziali/del controllore `m_ks,m_kd`).

Nel bridge headless `src/es_audio_c.cpp` il `Dynamometer` è già
accessibile come `handle->sim->m_dyno` (lo si configura con
`m_enabled/m_hold/m_rotationSpeed`). Per la Strada A serve una piccola
estensione dell'API C, per esempio:

```c
/* Coppia banco in N·m (segno normalizzato: positiva = motore che spinge).
 * Da chiamare DOPO alcuni step a regime/throttle stabili. */
double es_audio_get_dyno_torque(es_audio_engine *e);
```

che restituisca `e->sim->m_dyno.getTorque()` convertito e con segno
sistemato. In alternativa, per una mappa più pulita, si può mediare
internamente la coppia su una finestra di tempo.

### 3.2 Unità e calibrazione di scala (da verificare sperimentalmente)

- engine-sim definisce grandezze con `units::...`; per esempio
  `m_maxTorque = units::torque(10000.0, units::ft_lb)` converte i piedi-libbre
  nel sistema di unità interno (verosimilmente SI, quindi N·m). Il valore
  restituito da `getTorque()` va quindi letto nel sistema interno e
  **validato con motori di riferimento noti**:
  - Subaru EJ25 (variante nel `.mr`): ordine di grandezza ~230–300 N·m di
    picco (a seconda di aspirata/turbo e anno);
  - Ferrari F136 (360/430): ~370–465 N·m.
- Se la coppia letta risultasse in unità diverse (es. ancora ft-lb o
  fattori del sistema di unità del solutore), si introduce un fattore di
  conversione unico nel tool di mappatura, non nella curva generata.
- Il segno di `getTorque()` dipende dal verso di rotazione
  (`v_theta > 0`): il tool deve prendere il valore medio e applicare
  l'eventuale inversione per avere `Tq > 0` in trazione.

---

## 4. Le tre alternative di integrazione

### Strada A — engine-sim come generatore offline della curva TORCS (consigliata ora)

**Idea**: usare engine-sim come banco dinamometrico virtuale per produrre la
tabella `rpm → Tq` nel formato `data points` che TORCS già interpola.

- **Cosa si modifica**: solo un nuovo tool offline in engine-sim
  (`tools/es_audio_dyno_map.cpp` + target CMake) e i file XML delle vetture
  TORCS (o un file curva generato). **Nessuna modifica al loop fisico** e
  **nessun accoppiamento runtime** tra i due simulatori.
- **Vantaggi**:
  - Rispetta l'architettura TORCS: la curva è il contratto esistente tra
    dati auto e `SimEngineUpdateTq`.
  - Riutilizza il dyno hold già verificato esatto sui RPM.
  - L'audio (engine-sim) e la fisica (curva generata dallo stesso `.mr`)
    descrivono lo stesso motore: picco coppia, allungo, carattere.
  - Sicura, ripetibile, batchabile su tutte le auto; nessun rischio di
    instabilità del veicolo per un loop di coppia chiuso male.
- **Limiti**:
  - La risposta all'acceleratore resta quella lineare TORCS
    (`Tq_max × alpha`), a meno di estendere a una mappa 2D (§5.7).
  - I transienti reali del motore (turbo-lag, detonazione, effetto volano)
    sono solo quelli già modellati da TORCS; engine-sim fornisce la curva
    stazionaria WOT.
  - La coppia engine-sim non è un modello di trazione validato
    industrialmente: va controllata per plausibilità (picchi, andamento).

### Strada B — engine-sim come modello motore dinamico nel loop di simulazione

**Idea**: la fisica engine-sim gira dentro `simuv3` al passo fisso, senza
RPM-lock; la trasmissione TORCS applica il carico al manovellismo e la coppia
engine-sim alimenta `engine->Tq`.

- **Cosa richiede**:
  - Spostare/duplicare il lifecycle engine-sim dal modulo grafico al modulo
    di simulazione (o in un nuovo modulo sim dedicato), linkando `es-audio`
    lì e non in `ssggraph`.
  - Disattivare `m_hold` e usare il dyno come **carico di coppia**
    controllato dalla reazione di trasmissione/frizione, oppure collegare
    direttamente il `Crankshaft` al modello di trasmissione TORCS.
  - Mediare/filtrare la coppia istantanea (il manovellismo engine-sim ha la
    pulsazione dei singoli cilindri) prima di passarla a una trasmissione
    che si aspetta una coppia media fluida.
  - Gestire frizione, folle, cambio marcia, stallo, riavviamento,
    limitatore e turbo in modo coerente tra i due modelli.
  - Esporre e consumare coppia/stato con step deterministici a `SimDeltaTime`
    (l'API C attuale clamp `dt` a `[1/200, 1/30]` ed è pensata per il frame
    grafico: va estesa per il passo fisico del sim).
  - Decidere chi guida i RPM dell'audio: emergerebbero dalla fisica
    engine-sim, quindi il bridge audio dovrebbe leggere i RPM engine-sim
    invece di quelli TORCS (o i due modelli vanno tenuti sincronizzati).
- **Vantaggi**: massima coerenza: lo stesso modello termodinamico produce
  audio **e** coppia, con transienti e turbo reali.
- **Rischi/sforzo**: progetto di integrazione profondo, con possibile
  instabilità del veicolo e necessità di validazione di guida; problemi di
  licenza/accoppiamento moduli; è una milestone successiva a M5 (API C
  stabile) e va trattata come un lavoro dedicato, non come estensione del
  bridge audio.

### Strada C — Iniezione runtime della sola coppia dal bridge grafico (sconsigliata)

Mantenere il RPM-lock nel bridge `ssggraph` e scrivere
`es_audio_get_dyno_torque()` dentro `car->engine.Tq` dal frame grafico.

- **Perché sconsigliata**:
  - `ssggraph` opera su `tCarElt` dopo lo step fisico; le scritture possono
    essere sovrascritte dal passo sim successivo o avvenire in momenti
    inconsistenti rispetto a frizione/trasmissione.
  - La frequenza è quella grafica (~60–100 Hz) con `dt` variabile/clampato,
    non il passo fisso del simulatore.
  - Si ottiene un modello ibrido ambiguo: RPM imposti da TORCS ma coppia
    engine-sim a quei RPM, potenzialmente incoerente con la cinematica di
    trasmissione e con il modello di freno motore.
- Può essere un esperimento rapido per sentire l'effetto, ma non una base
  da distribuire.

**Decisione**: si segue la **Strada A**. La B resta documentata come
evoluzione di lungo periodo.

---

## 5. Piano operativo della Strada A (da eseguire in un secondo momento)

### 5.1 Esporre la coppia dall'API C

- Aggiungere a `include/es_audio.h`:
  ```c
  /* Coppia motore media al banco, N·m, segno normalizzato (positiva in
   * trazione). Valida dopo alcuni step a regime/throttle stabili. */
  double es_audio_get_dyno_torque(es_audio_engine *engine);
  ```
- Implementazione in `src/es_audio_c.cpp`: accesso a
  `engine->sim->m_dyno.getTorque()`, con eventuale conversione unità e
  inversione segno decisa dopo la calibrazione.
- Aggiornare il simbolo nel controllo di deploy dello script
  `tools/build_torcs_bridge.sh`? Non necessario: il tool mappa è un
  eseguibile engine-sim, non il modulo TORCS.

### 5.2 Nuovo tool `es-audio-dyno-map`

File `tools/es_audio_dyno_map.cpp` + target CMake `es-audio-dyno-map`
(linka `es-audio`, come `es-audio-wav-test`). Comportamento:

1. Argomenti: `<main.mr> <out.csv> [rpm_min=1000] [rpm_max=9000]
   [rpm_step=250] [throttle=1.0] [settle_s=1.5] [avg_s=0.5]`.
2. Per ogni RPM della griglia:
   - crea (o riusa) l'istanza `es_audio`; l'API attuale fissa i RPM tramite
     il dyno a ogni `es_audio_update`, quindi si può semplicemente chiamare
     `es_audio_update(..., rpm, throttle, ...)` per `settle_s` secondi
     simulati (con `dt=0.01`), poi per `avg_s` secondi accumulare
     `es_audio_get_dyno_torque()` e farne la media.
   - **Nota**: l'API C non espone ancora un controllo separato del solo
     throttle senza far avanzare l'audio; va bene così: ogni cella è una
     sequenza di step. Per velocizzare si può creare una sola istanza e
     cambiare RPM/throttle in sequenza, lasciando stabilizzare tra una
     cella e l'altra.
3. Scrive CSV `rpm,torque_Nm` (e opzionalmente `power_kW = torque*rpm/9549`
   per controllo).
4. Stampa picco coppia e potenza per il controllo di plausibilità.

### 5.3 Calibrazione e pulizia della curva

- Verificare il segno e il fattore di scala con i motori noti (§3.2).
- La curva engine-sim può essere rumorosa (pulsazioni cilindri, risonanze
  del banco): applicare una **media mobile** o un fit polinomiale/spline
  prima di scrivere i punti; garantire monotonia a tratti e nessun valore
  negativo nella zona di coppia utile.
- Campionare abbastanza punti da rispettare la risoluzione attesa da
  `CalculateTorque` (la curva TORCS viene interpolata; una trentina di punti
  è più che sufficiente).

### 5.4 Conversione nel formato `data points` TORCS

- Generare i blocchi XML:
  ```xml
  <section name="data points">
    <section name="1">
      <attnum name="rpm" unit="rpm" val="1000"/>
      <attnum name="Tq" unit="N.m" val="..."/>
    </section>
    ...
  </section>
  ```
  sostituendo la sezione `Engine/data points` esistente nel file della
  vettura. Mantenere intatti gli altri tag Engine (`revs maxi`,
  `revs limiter`, `tickover`, `turbo`, inerzia, ecc.).
- Allineare, se il motore `.mr` ha un proprio limite noto:
  - `tickover` al minimo engine-sim (per la TRB1 il minimo TORCS è 900 e
    anche il F136 headless è stato verificato a 900 RPM);
  - `revs limiter` / `revs maxi` al regime di progetto del `.mr`
    (attenzione: la TRB1 dichiara 9152/10000, il F136 reale è più basso
    degli 8500 usati nei test; il dyno può forzare anche oltre, ma la curva
    oltre il limite motore non è fisicamente significativa).
- **Turbo**: se il `.mr` modella un motore turbo (o si usa una variante
  turbo), la curva generata include già l'incremento di coppia; in quel caso
  porre `turbo=false` nell'XML TORCS (o `turbo factor=0`) per evitare il
  doppio effetto. Per il F136 della TRB1 (aspirato) il flag turbo TORCS è
  solo di gameplay e può restare o essere disattivato senza impatto sulla
  curva.

### 5.5 Validazione

- **Offline**: confrontare la curva generata con quella originale TORCS e
  con i valori di picco attesi; verificare che `CalculateTorque`
  ricostruisca gli stessi valori (si può abilitare il blocco `#if 0` di test
  in `engine.cpp:131-138` che stampa `rpm Tq` su tutto il dominio, o
  replicare l'interpolazione in Python).
- **In guida**: stesso percorso di test del bridge audio — pratica con
  `car1-trb1`, accelerazioni piene, cambiata; controllare che:
  - i RPM salgano/scendano in modo coerente con la curva audio (già oggi
    sono bloccati su quelli TORCS, quindi non dovrebbero esserci sorprese);
  - la forza in accelerazione e la velocità massima cambino in modo
    plausibile rispetto alla curva di potenza;
  - non ci siano picchi di coppia che rendono l'auto inguidabile (in caso,
    ridurre il fattore di scala o smussare la curva).

### 5.6 Estensione a TUTTE le auto TORCS (lavoro batch)

Il lavoro di generazione delle curve **va ripetuto per tutte le 42 vetture**
censite in `TORCS_CAR_ENGINE_MAPPING.md`, ma **non una curva per auto**:
più vetture condividono lo stesso motore engine-sim di riferimento.

- Principio: **una curva dyno per ogni file `.mr` unico**, poi applicazione
  della stessa curva a tutte le auto mappate a quel motore.
- Flusso batch consigliato:
  1. Definire la tabella `auto TORCS → .mr` (oggi `torcs_car_map.txt` ha
     solo `car1-trb1` + default; la proposta completa è nella tabella del
     documento di mapping).
  2. Estrarre l'elenco dei `.mr` unici usati.
  3. Per ogni `.mr`, eseguire UNA volta `es-audio-dyno-map` e salvare
     `curves/<motore>.csv` + il blocco XML `data points` generato.
  4. Per ogni auto TORCS, individuare il suo XML
     (`share/games/torcs/cars/<auto>/<auto>.xml` e la copia sorgente
     `torcs/torcs/data/cars/<auto>/...`), sostituire/inserire la sezione
     `data points` con quella del motore mappato, e allineare
     tickover/limiter/turbo.
  5. Rieseguire lo script di build/deploy o, se si modificano solo XML
     nell'albero `share/`, riavviare TORCS (i dati auto vengono ricaricati
     all'avvio; la copia in `torcs/torcs/data` serve per ricostruire
     l'installazione).
- Casi speciali:
  - **Auto con motore condiviso TORCS ma XML proprio** (es. le 8
    `car*-trb1`): ogni XML ha la propria sezione Engine; la curva va
    scritta in ciascun file, anche se i valori engine-sim sono gli stessi.
  - **Motori non ancora mappati**: lasciar loro la curva TORCS originale
    (non bloccare il batch); il default engine-sim audio può restare F136
    finché non si sceglie il motore fisico corrispondente.
  - **Motori senza `main`** (componenti come BMW M52, Chevy 454): prima va
    creato il wrapper `.mr` (come fatto per il F136), poi il dyno-map
    funziona uguale.
  - **Veicoli non stradali** (baja bug, buggy, camion, open-wheel):
    verificare che il `.mr` scelto abbia senso di coppia e giri; per
    l'open-wheel a 18700 RPM nessun motore engine-sim di serie arriva a quei
    regimi: la curva va generata solo nel dominio valido del `.mr` e il
    limiter TORCS va riportato a quel dominio (o si accetta una curva
    estrapolata, segnandola come non fisica).
- Automazione futura: uno script Python `tools/torcs_apply_engine_curves.py`
  che legga la mappa e i CSV curve e aggiorni gli XML in modo
  idempotente (backup `.orig`), con `--dry-run`. Non ancora scritto.

### 5.7 Estensione opzionale: mappa 2D throttle

Se la semplice curva WOT × alpha lineare non basta a rendere il carattere
del motore (es. turbo, risposta non lineare all'acceleratore), si può:

- generare con il dyno una griglia `Tq(rpm, throttle)`;
- caricarla in `tEngineCurve` (o in una tabella accessibile a
  `SimEngineUpdateTq`);
- modificare `SimEngineUpdateTq` per interpolare 2D invece di
  `CalculateTorque(rpm) * alpha`.

È una modifica al modello fisico TORCS e come tale va validata e committata
separatamente rispetto alla sostituzione dei soli dati XML.

---

## 6. Strada B come evoluzione futura

Quando la C API `es_audio_*` sarà congelata (M5) e si vorrà il motore
engine-sim come simulazione completa della trasmissione, i pezzi già
disponibili sono: `Dynamometer` (vincolo di velocità/coppia),
`Crankshaft` accessibile da `Engine::getOutputCrankshaft()`, e il solver
`atg_scs` con i suoi vincoli. Il lavoro principale sarà definire il
contratto di scambio con `simuv3` (coppia media in ingresso a TORCS,
velocità di trasmissione/frizione in ingresso a engine-sim), il passo
deterministico e la gestione degli stati del veicolo (rotto, fuel, reset,
pausa). Da trattare come milestone dedicata, non come estensione del bridge
audio.

---

## 7. Rischi e domande aperte

- **Unità e segno della coppia dyno** da confermare sperimentalmente
  (§3.2, §5.3).
- **Coppia engine-sim non validata come modello di trazione**: va usata come
  carattere plausibile, non come dato ingegneristico certificato.
- **Doppia modellazione turbo** tra `.mr` e XML TORCS.
- **Sincronizzazione alberi XML** `share/games/torcs/cars` (runtime) vs
  `torcs/torcs/data/cars` (sorgente/installazione).
- **Licenza**: engine-sim MIT, TORCS GPL-2.0; la generazione di dati
  (curve/XML) e la loro distribuzione nel fork TORCS restano GPL per i file
  TORCS modificati; il tool dyno-map nel repo engine-sim resta MIT.
- **Prestazioni**: la generazione curve è offline, quindi nessun impatto
  sulla gara; la Strada B invece aggiungerebbe il costo engine-sim al modulo
  fisico (vedi `TORCS_CAR_ENGINE_MAPPING.md` §3: ~0.6–1 core per motore).

---

## 8. Riferimenti rapidi

- TORCS:
  - `torcs/torcs/src/modules/simu/simuv3/engine.cpp` — caricamento curva
    (`edesc[i].tq`, `data->rads`), `CalculateTorque`,
    `SimEngineUpdateTq` (`Tq_max`, `alpha`, `EngBrkK`, limiter).
  - `torcs/torcs/src/modules/simu/simuv3/engine.h` — `tEngine`,
    `tEngineCurve`.
  - `share/games/torcs/cars/<auto>/<auto>.xml` — sezione
    `Engine/data points` (`rpm`, `Tq`), `revs limiter`, `tickover`, `turbo`.
- engine-sim:
  - `src/dynamometer.cpp:51` — `Dynamometer::getTorque()`;
    `include/dynamometer.h` — `m_hold`, `m_rotationSpeed`, `m_maxTorque`.
  - `src/es_audio_c.cpp` — accesso a `handle->sim->m_dyno` e ciclo step.
  - `include/es_audio.h` — API C da estendere con
    `es_audio_get_dyno_torque`.
  - `tools/es_audio_wav_test.cpp` — pattern per un tool offline che usa
    l'API C (da cui copiare struttura e parsing argomenti).
- Analisi auto e costi CPU: `docs/TORCS_CAR_ENGINE_MAPPING.md`.
- Piano integrazione audio e milestone:
  `docs/TORCS_AUDIO_INTEGRATION_PLAN.md`.

---

## 9. Risultati della prima estrazione dyno (2027-01-01)

Tool implementato: `tools/es_audio_dyno_map.cpp` (target
`es-audio-dyno-map`) + API `es_audio_get_dyno_torque()` e
`es_audio_get_filtered_dyno_torque()`. La prima mappa completa è stata
estratta per il F136 (`/tmp` in fase di lavoro; copia persistente e grafico in
`docs/dyno-maps/`).

**Esito: la reazione dyno headless non è ancora una curva di potenza
utilizzabile direttamente.** Con il dyno `m_hold` forzato in
`es_audio_create` (senza la sequenza di avviamento dell'app interattiva),
`getFilteredDynoTorque()` restituisce una curva quasi lineare crescente in
modulo: ~45 N·m a 1000 rpm → ~198 N·m a 10000 rpm, con segno negativo
(convenzione della reazione). Confrontata punto per punto con la curva XML
della TRB1 (160→483 N·m con picco a 8000, poi 360 a 10000), dopo inversione
del segno il rapporto medio è **0.335**, il RMSE assoluto **246 N·m** e il
RMSE sulle forme normalizzate **0.204**: mancano sia la scala (~3×) sia
l'andamento a campana con calo oltre il picco. Dettagli, tabella e grafico:
`docs/dyno-maps/README.md`, `docs/dyno-maps/f136_vs_torcs.png`,
`docs/dyno-maps/f136_vs_torcs_curve.csv`.

**Decisione per questa sessione**: i `data points` XML della TRB1 restano
quelli originali (nessuna curva non calibrata iniettata nel gioco). La
prosecuzione della Strada A richiede una delle tre vie elencate nel README
dyno-maps: (1) calibrare/derivare la coppia motrice nel core engine-sim
(lavoro sui gas per ciclo o sulla modalità dyno di avviamento/carico),
(2) usare curve di coppia reali del motore di riferimento nei `data points`
tenendo engine-sim come sola sorgente audio, oppure (3) test di guida con
forma dyno normalizzata e riscalata come esperimento di feeling.

### 9.1 Correzione con avviamento starter e curva applicata (stesso giorno)

L'anomalia della prima estrazione (curva di trascinamento ~0.33x e lineare)
era dovuta all'**avviamento**: il dyno hold veniva forzato dal primo frame
senza la sequenza starter del motore. È stata aggiunta all'API C
`es_audio_startup()` (starter ~1 s a dyno libero + free-run WOT ~2.5 s);
il tool `es-audio-dyno-map` la chiama prima della scansione. Un probe diretto
(`tools/es_dyno_probe.cpp`, target `es-dyno-probe`) conferma che dopo
l'avviamento il motore accelera liberamente 544→9243 rpm e che il dyno hold a
5000 rpm legge **~517 N·m filtrati** (raw 346–671 per le pulsazioni).

La nuova mappa F136 (1000–10000 rpm step 250) ha picco **536 N·m @ 4000**,
508 @5000, 473 @6000, 435 @7000, 396 @8000, 367 @9000; oltre ~9250 il motore
va in limitazione e la lettura dyno diventa negativa (trascinamento), quindi
il punto XML a 10000 viene estrapolato a ~334 N·m positivi.

La curva è stata **applicata** ai `data points` della TRB1 con
`tools/torcs_apply_torque_curve.py` (preserva il punto 0 = 100 N·m e
l'indentazione; sostituzione chirurgica della sola sezione). Confronto con
l'originale racing TORCS (picco 483 @8000): la curva engine-sim è più forte
ai bassi (+53–83% a 1000–4000), vicina a 6000–7000 (+7/−7%), più debole in
alto (−18% a 8000, −12% a 9000); RMSE 105 N·m, forme normalizzate RMSE 0.187.
Tabella, CSV e grafico aggiornati in `docs/dyno-maps/`.
