#!/usr/bin/env bash
#
# build_torcs_bridge.sh - Ricostruisce engine-sim (PIC), il modulo ssggraph
# di TORCS con il bridge audio, e deploya ssggraph.so nell'albero installato.
#
# Uso:
#   tools/build_torcs_bridge.sh
#
# Variabili d'ambiente:
#   ENGINE_SIM_DIR   root del checkout engine-sim (default: root del repo
#                    che contiene questo script, cioè .. rispetto a tools/).
#   TORCS_DIR        root del clone/installazione TORCS (default:
#                    /home/plinio/Documents/projects/torcs-code).
#
# Il layout TORCS atteso è:
#   $TORCS_DIR/torcs/torcs/src/modules/graphic/ssggraph/Makefile
#   $TORCS_DIR/lib/torcs/modules/graphic/ssggraph.so   (deploy)
#
# Note:
#   - Le librerie engine-sim vengono ricompilate PIC in build-pic/ (una volta
#     configurate con -DCMAKE_POSITION_INDEPENDENT_CODE=ON).
#   - Se torcs-bin è in esecuzione il deploy sostituisce comunque il file
#     (rm + cp): il processo vecchio continua con la .so mappata, il prossimo
#     avvio usa quella nuova.
#   - Per registrare l'audio di una gara usa tools/run_torcs_record.sh.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ENGINE_SIM_DIR="${ENGINE_SIM_DIR:-$(cd "$SCRIPT_DIR/.." && pwd)}"
TORCS_DIR="${TORCS_DIR:-/home/plinio/Documents/projects/torcs-code}"

TORCS_BASE="$TORCS_DIR/torcs/torcs"
SSG_DIR="$TORCS_BASE/src/modules/graphic/ssggraph"
DEPLOY_SO="$TORCS_DIR/lib/torcs/modules/graphic/ssggraph.so"
PIC_DIR="$ENGINE_SIM_DIR/build-pic"

echo "engine-sim : $ENGINE_SIM_DIR"
echo "TORCS      : $TORCS_DIR"

# --- controlli prerequisiti -------------------------------------------------
[ -f "$ENGINE_SIM_DIR/CMakeLists.txt" ] || {
    echo "ERRORE: ENGINE_SIM_DIR non valido ($ENGINE_SIM_DIR/CMakeLists.txt assente)" >&2
    exit 2; }
[ -f "$SSG_DIR/Makefile" ] || {
    echo "ERRORE: modulo ssggraph non trovato in $SSG_DIR" >&2
    echo "        Imposta TORCS_DIR sulla root del clone torcs-code." >&2
    exit 2; }
command -v cmake >/dev/null || { echo "ERRORE: cmake non trovato" >&2; exit 2; }
command -v make  >/dev/null || { echo "ERRORE: make non trovato" >&2; exit 2; }

# --- 1) engine-sim PIC ------------------------------------------------------
if [ ! -f "$PIC_DIR/CMakeCache.txt" ]; then
    echo ">> Configuro build-pic/ (CMAKE_POSITION_INDEPENDENT_CODE=ON, Release)"
    cmake -S "$ENGINE_SIM_DIR" -B "$PIC_DIR" \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DCMAKE_BUILD_TYPE=Release
fi

echo ">> Build target es-audio (PIC) in build-pic/"
cmake --build "$PIC_DIR" --target es-audio -j"$(nproc)"

# Il Makefile di ssggraph linka esplicitamente questi archivi: verifichiamo
# che la build PIC li abbia prodotti tutti.
REQUIRED_ARCHIVES=(
    "libes-audio.a"
    "libengine-sim-script-interpreter.a"
    "dependencies/submodules/piranha/libpiranha.a"
    "dependencies/submodules/simple-2d-constraint-solver/libsimple-2d-constraint-solver.a"
    "dependencies/submodules/csv-io/libcsv-io.a"
)
for rel in "${REQUIRED_ARCHIVES[@]}"; do
    [ -f "$PIC_DIR/$rel" ] || {
        echo "ERRORE: archivio mancante dopo la build PIC: $PIC_DIR/$rel" >&2
        exit 3; }
done

# --- 2) modulo TORCS ssggraph ----------------------------------------------
echo ">> Build ssggraph.so"
make -C "$SSG_DIR" \
    TORCS_BASE="$TORCS_BASE" \
    MAKE_DEFAULT="$TORCS_BASE/Make-default.mk" \
    ES_AUDIO_ROOT="$ENGINE_SIM_DIR" \
    -j"$(nproc)"

BUILT_SO="$SSG_DIR/ssggraph.so"
[ -f "$BUILT_SO" ] || {
    echo "ERRORE: build ssggraph fallita: $BUILT_SO assente" >&2
    exit 4; }

# --- 3) deploy nell'albero usato dal launcher -------------------------------
if pgrep -x torcs-bin >/dev/null 2>&1; then
    echo "!! torcs-bin in esecuzione: la .so aggiornata sara' usata al prossimo avvio."
fi
mkdir -p "$(dirname "$DEPLOY_SO")"
rm -f "$DEPLOY_SO"
cp "$BUILT_SO" "$DEPLOY_SO"

# --- 4) verifica ------------------------------------------------------------
echo ">> Verifica deploy"
# Test nativo sulla stringa: evita pipeline `... | grep -q` che, con pipefail,
# puo' restituire SIGPIPE del produttore quando grep esce alla prima match.
DEPLOY_SYMS="$(nm -D "$DEPLOY_SO" 2>/dev/null || true)"
if [[ "$DEPLOY_SYMS" != *" T es_audio_create"* ]]; then
    echo "ERRORE: simboli es_audio_* non trovati in $DEPLOY_SO" >&2
    exit 5
fi
SUM_BUILT=$(sha256sum "$BUILT_SO" | cut -d' ' -f1)
SUM_DEPLOY=$(sha256sum "$DEPLOY_SO" | cut -d' ' -f1)
[ "$SUM_BUILT" = "$SUM_DEPLOY" ] || {
    echo "ERRORE: sha256 non corrispondente tra build e deploy" >&2
    exit 6; }

echo "OK: $DEPLOY_SO"
echo "    simboli es_audio presenti, sha256 corrispondente."
echo "    Avvia TORCS normalmente, oppure con registrazione:"
echo "      $ENGINE_SIM_DIR/tools/run_torcs_record.sh"
