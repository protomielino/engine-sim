# Curve di coppia: engine-sim dyno vs TORCS

Data: 2027-01-01. Vettura TORCS di riferimento: `car1-trb1` (curva XML
`Engine/data points` originale: picco **483 N·m @ 8000 rpm**, 360 N·m @ 10000).
Motore audio engine-sim: **Ferrari F136**
(`assets/engines/atg-video-2/08_ferrari_f136_v8.mr`, wrapper
`assets/.torcs_bridge_main.mr`).

File:

- `f136_dyno_raw.csv` — output di `es-audio-dyno-map` con avviamento corretto
  (37 celle, 1000–10000 rpm step 250, throttle 1.0; colonne
  `rpm,torque_filtered_Nm,torque_raw_Nm,power_kW`). Oltre ~9250 rpm il motore
  va in limitazione e la lettura dyno diventa negativa (trascinamento).
- `f136_vs_torcs_curve.csv` — confronto punto per punto tra XML TORCS
  **originale** (backup) e nuova curva applicata.
- `f136_vs_torcs.png` — grafici curve assolute e forme normalizzate.

## Come si ottiene la misura corretta

La prima estrazione forzava il dyno hold dal primo frame **senza avviare il
motore**: la reazione letta era una curva di trascinamento quasi lineare
(~45→198 N·m, segno negativo, rapporto ~0.33 con TORCS). Il motore engine-sim
ha uno **starter motor** separato (`m_starterMotor`, come il tasto S
dell'app). La sequenza corretta, ora incapsulata in
`es_audio_startup()` (API C), è: accensione ON + dyno libero + starter ~1 s,
poi free-run WOT ~2.5 s (il motore sale da solo fino al redline, verificato:
544→9243 rpm), quindi si applica il dyno hold al regime desiderato.

A motore avviato la coppia dyno filtrata (`Simulator::getFilteredDynoTorque`,
media su 512 campioni di fase del ciclo) è **positiva e plausibile**:
~517 N·m medi a 5000 rpm, con raw oscillante 346–671 per le pulsazioni
cilindro.

## Confronto finale (curva TORCS originale vs curva engine-sim applicata)

La curva engine-sim viene campionata ai rpm della griglia TORCS
(0,1000,…,10000); il punto 0 (100 N·m di spunto) è preservato dall'XML
originale; oltre l'ultimo punto dyno valido (~9250) si estrapola con la
pendenza locale clampando a 50 N·m (mai valori negativi).

| RPM | TORCS orig N·m | ES applicata N·m | Δ N·m | Δ % |
|----:|---------------:|-----------------:|------:|----:|
| 0 | 100 | 100 | 0 | 0% |
| 1000 | 160 | 244.5 | +84.5 | +52.8% |
| 2000 | 190 | 347.3 | +157.3 | +82.8% |
| 3000 | 280 | 459.0 | +179.0 | +63.9% |
| 4000 | 350 | 536.3 | +186.3 | +53.2% |
| 5000 | 405 | 508.2 | +103.2 | +25.5% |
| 6000 | 443 | 473.2 | +30.2 | +6.8% |
| 7000 | 465 | 434.6 | −30.4 | −6.5% |
| 8000 | 483 | 395.9 | −87.1 | −18.0% |
| 9000 | 415 | 366.5 | −48.5 | −11.7% |
| 10000 | 360 | 334.0 | −26.0 | −7.2% |

Metriche:

- picco TORCS **483 N·m @ 8000 rpm**; picco engine-sim **536 N·m @ 4000 rpm**;
- RMSE assoluto = **105.2 N·m**;
- RMSE sulle forme normalizzate = **0.187**.

Lettura: il F136 engine-sim ha il carattere stradale della **coppia ai medi**
(picco ~4000) mentre la curva racing TORCS originale sposta il picco in alto
(~8000). I valori assoluti sono ora dello stesso ordine (244–536 vs
160–483 N·m), quindi la curva è stata applicata all'XML della TRB1 per avere
fisica e audio coerenti con lo stesso modello.

## File modificati in TORCS

- Runtime (non versionato, albero `share/` ignorato):
  `share/games/torcs/cars/car1-trb1/car1-trb1.xml`.
- Sorgente tracciato:
  `torcs/torcs/data/cars/models/car1-trb1/car1-trb1.xml`.
- Backup dell'originale runtime: `/tmp/car1-trb1.runtime.orig.xml`
  (e `/tmp/car1-trb1.source.orig.xml`).

Applicazione/rigenerazione con
`tools/torcs_apply_torque_curve.py <curve.csv> <xml...>`.

## Per le altre auto

Stesso flusso: wrapper `.mr` del motore → `es-audio-dyno-map` (con startup
integrata) → `torcs_apply_torque_curve.py` sull'XML della vettura. Le auto
che condividono lo stesso motore engine-sim condividono anche la stessa curva
(una mappa per `.mr` unico, non una per vettura).
