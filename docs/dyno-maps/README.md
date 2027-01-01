# Curve di coppia: prima estrazione dyno engine-sim vs TORCS

Data: 2027-01-01. Vettura TORCS di riferimento: `car1-trb1` (curva XML
`Engine/data points`, picco **483 N·m @ 8000 rpm**, 360 N·m @ 10000).
Motore audio engine-sim: **Ferrari F136**
(`assets/engines/atg-video-2/08_ferrari_f136_v8.mr`, wrapper
`assets/.torcs_bridge_main.mr`).

File:

- `f136_dyno_raw.csv` — output grezzo di `es-audio-dyno-map`
  (37 celle, 1000–10000 rpm step 250, throttle 1.0; colonne
  `rpm,torque_filtered_Nm,torque_raw_Nm,power_kW`).
- `f136_vs_torcs_curve.csv` — confronto punto per punto sui rpm della curva
  TORCS.
- `f136_vs_torcs.png` — grafici valori assoluti e forme normalizzate.

## Risultato del confronto

La coppia dyno headless esce **negativa** (convenzione di segno della
reazione del vincolo) e con andamento **quasi lineare crescente** in modulo:
~45 N·m a 1000 rpm fino a ~198 N·m a 10000 rpm, **senza il picco e il calo**
tipici di una curva di potenza. Per il confronto è stato invertito il segno
(`ES_inv = -torque_filtered`).

| RPM | TORCS N·m | ES dyno inv N·m | Δ N·m | Δ % |
|----:|----------:|----------------:|------:|----:|
| 1000 | 160 | 44.9 | −115.1 | −71.9% |
| 2000 | 190 | 61.1 | −128.9 | −67.8% |
| 3000 | 280 | 78.1 | −201.9 | −72.1% |
| 4000 | 350 | 95.4 | −254.6 | −72.7% |
| 5000 | 405 | 111.8 | −293.2 | −72.4% |
| 6000 | 443 | 127.6 | −315.4 | −71.2% |
| 7000 | 465 | 145.1 | −319.9 | −68.8% |
| 8000 | 483 | 162.6 | −320.4 | −66.3% |
| 9000 | 415 | 180.1 | −234.9 | −56.6% |
| 10000 | 360 | 198.3 | −161.7 | −44.9% |

Metriche:

- rapporto medio `ES_inv / TORCS` = **0.335** (min 0.273, max 0.551);
- RMSE assoluto = **246 N·m**;
- RMSE tra le **forme normalizzate** al proprio picco = **0.204**
  (0 = forme identiche): la forma engine-sim è una retta crescente, quella
  TORCS ha il picco a 8000 e cala oltre.

## Interpretazione / avvertenza

`Dynamometer::getTorque()` / `Simulator::getFilteredDynoTorque()` sono la
coppia di reazione del vincolo banco–manovellismo usata dall'app engine-sim
per l'indicazione di potenza, ma **nel setup headless con `m_hold` forzato
subito dopo la creazione** (e senza la sequenza di avviamento/starter
dell'app interattiva) la grandezza letta sembra dominata dalla coppia di
trascinamento/attrito e dalla risposta del controllore di velocità, non dalla
coppia motore netta di combustione. Il rapporto ~1/3 e la mancanza del picco
indicano che **questa lettura non è una curva di potenza N·m calibrata e non
va scritta direttamente nei `data points` TORCS**.

La curva XML originale della TRB1 è quindi **lasciata invariata** per ora.

## Prossime opzioni per la Strada A

1. **Calibrare la fonte di coppia nel core engine-sim**: verificare la
   sequenza di avviamento e le modalità dyno dell'app, e/o derivare la coppia
   motrice dal **lavoro dei gas per ciclo** (pressione cilindri → manovella)
   invece che dalla reazione del vincolo. È il lavoro più corretto se si vuole
   che engine-sim generi davvero la curva.
2. **Curve reali come dati fisici, engine-sim come audio**: per ogni motore
   di riferimento usare una curva di coppia pubblica/di fabbrica nei
   `data points` TORCS, mantenendo il `.mr` engine-sim coerente per il suono.
   È la via più rapida per avere fisica e audio plausibili e allineati al
   modello reale.
3. **Test di guida con forma engine-sim normalizzata**: applicare
   temporaneamente ai `data points` la forma dyno normalizzata e riscalata al
   picco della curva TORCS (o a quello reale F136), come esperimento di
   feeling, consapevoli che la forma non è quella di un motore reale oltre
   il picco di giri.
