#!/usr/bin/env bash
# Avvia TORCS con il bridge engine-sim e registra il PCM mono 44.1k che il
# bridge invia a OpenAL, piu' un CSV tempo/rpm/throttle.
#
# Uso:
#   ./tools/run_torcs_record.sh                 # registra in /tmp/torcs_es_bridge.{wav,csv}
#   ES_RECORD_WAV=~/prova.wav ./tools/run_torcs_record.sh
#
# In gara guida ~20-30 secondi (accelerazioni, qualche marcia), poi chiudi
# TORCS normalmente: il WAV viene finalizzato allo shutdown del modulo audio.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TORCS_ROOT="${TORCS_ROOT:-/home/plinio/Documents/projects/torcs-code}"
export ES_RECORD_WAV="${ES_RECORD_WAV:-/tmp/torcs_es_bridge.wav}"
export ES_RECORD_CSV="${ES_RECORD_CSV:-/tmp/torcs_es_bridge.csv}"

# Raise OpenAL Soft's 256 source default so the bridge's streaming source
# coexists with TORCS's full 22+234 source pool (see alsoft-engine-sim.conf).
export ALSOFT_CONF="${ALSOFT_CONF:-$SCRIPT_DIR/alsoft-engine-sim.conf}"

echo "Bridge engine-sim -> TORCS"
echo "  WAV: $ES_RECORD_WAV"
echo "  CSV: $ES_RECORD_CSV"
echo "  ALSOFT_CONF: $ALSOFT_CONF"
exec "$TORCS_ROOT/bin/torcs" "$@"
