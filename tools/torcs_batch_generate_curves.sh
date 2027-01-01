#!/usr/bin/env bash
# Genera le curve di coppia dyno per tutti i motori engine-sim unici citati
# nella terza colonna di torcs_car_map.txt.
#
# Per ogni chiave <key> crea un wrapper assets/.dyno_<key>.mr (gli import
# relativi funzionano come per .torcs_bridge_main.mr), esegue
# es-audio-dyno-map e scrive docs/dyno-maps/curves/<key>.csv. I wrapper sono
# rimossi subito. Le curve gia' presenti non vengono rigenerate (FORCE=1 per
# rigenerare). Pool parallelo a MAXJOBS=3.
set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MAP="$ROOT/torcs_car_map.txt"
ASSETS="$ROOT/assets"
BUILD="$ROOT/build"
OUT="$ROOT/docs/dyno-maps/curves"
MAXJOBS="${MAXJOBS:-3}"
mkdir -p "$OUT"

# Estrae "key<TAB>mr" unici dalle righe auto (3 colonne), saltando default/commenti.
mapfile -t ROWS < <(awk '
  /^[[:space:]]*#/ || NF==0 { next }
  $1=="default" { next }
  NF>=3 { print $3 "\t" $2 }
' "$MAP" | sort -u)

echo "Motori unici da generare: ${#ROWS[@]}"

gen_one() {
  local key="$1" mr="$2"
  local csv="$OUT/$key.csv"
  if [[ -s "$csv" && "${FORCE:-0}" != "1" ]]; then
    echo "SKIP $key (gia' presente)"
    return 0
  fi
  local w="$ASSETS/.dyno_$key.mr"
  cat > "$w" <<EOF
import "engine_sim.mr"
import "themes/default.mr"
import "$mr"
use_default_theme()
main()
EOF
  (
    cd "$BUILD" &&
    timeout 480 ./es-audio-dyno-map "../assets/.dyno_$key.mr" "$csv" 1000 10000 250 1.0
  ) > "$OUT/$key.gen.log" 2>&1
  local rc=$?
  rm -f "$w"
  if [[ $rc -eq 0 && -s "$csv" ]]; then
    echo "OK   $key -> $(basename "$csv")"
  else
    echo "FAIL $key (rc=$rc, vedi $OUT/$key.gen.log)"
    rm -f "$csv"
  fi
}

running=0
for row in "${ROWS[@]}"; do
  key="${row%%$'\t'*}"
  mr="${row#*$'\t'}"
  gen_one "$key" "$mr" &
  running=$((running + 1))
  if (( running >= MAXJOBS )); then
    wait -n
    running=$((running - 1))
  fi
done
wait
echo "Generazione completata. Curve in $OUT"
ls -1 "$OUT"/*.csv 2>/dev/null | wc -l
