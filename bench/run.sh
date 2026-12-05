#!/usr/bin/env bash
# Run one display several times with the bench harness, then summarize the runs.
#
#   bench/run.sh <scene | display.xml> [--frames N] [--runs N] [--out DIR]
#
#   <scene>      a bench scene by name or prefix (03, 03-widgets-live), or any display xml
#   --frames N   frames recorded per run (default: 2000)
#   --runs N     repeat runs (default: 5)
#   --out DIR    results folder (default: bench/results/<commit>-<date>)
#
# Writes <out>/<scene>/run-N.csv, run-N.log and summary.txt.
set -e

BENCH_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DCAPP_HOME="$(cd "$BENCH_DIR/.." && pwd)"

FRAMES=""
RUNS=5
OUT=""
TARGET=""

while [ $# -gt 0 ]; do
    case "$1" in
        --frames) FRAMES="$2"; shift ;;
        --runs)   RUNS="$2"; shift ;;
        --out)    OUT="$2"; shift ;;
        -h|--help) sed -n '2,11p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *)        TARGET="$1" ;;
    esac
    shift
done

if [ -z "$TARGET" ]; then
    echo "usage: bench/run.sh <scene | display.xml> [--frames N] [--runs N] [--out DIR]" >&2
    exit 1
fi

# resolve the display: an xml path, or a bench scene by name or prefix
if [ -f "$TARGET" ]; then
    XML="$TARGET"
else
    MATCHES=("$BENCH_DIR"/scenes/"$TARGET"*/scene.xml)
    if [ ${#MATCHES[@]} -ne 1 ] || [ ! -f "${MATCHES[0]}" ]; then
        echo "error: '$TARGET' is not a display xml and does not match exactly one bench scene" >&2
        exit 1
    fi
    XML="${MATCHES[0]}"
fi

# bench scenes are named by their folder, other displays by their file
NAME="$(basename "$XML" .xml)"
if [ "$NAME" = "scene" ]; then NAME="$(basename "$(dirname "$XML")")"; fi

if [ -z "$FRAMES" ]; then FRAMES=2000; fi

if [ -z "$OUT" ]; then
    COMMIT="$(git -C "$DCAPP_HOME" rev-parse --short HEAD)"
    if [ -n "$(git -C "$DCAPP_HOME" status --porcelain --untracked-files=no)" ]; then COMMIT="$COMMIT-dirty"; fi
    OUT="$BENCH_DIR/results/$COMMIT-$(date +%Y-%m-%d-%H%M)"
fi
RUN_DIR="$OUT/$NAME"
DCAPP="$("$DCAPP_HOME/bin/dcapp-config" --exepath)/dcapp"
mkdir -p "$RUN_DIR"

# dcapp may change directory, so hand it absolute paths
RUN_DIR="$(cd "$RUN_DIR" && pwd)"
XML="$(cd "$(dirname "$XML")" && pwd)/$(basename "$XML")"

echo "== $NAME: $RUNS runs of $FRAMES frames -> $RUN_DIR"
CSVS=()
for run in $(seq 1 "$RUNS"); do
    CSV="$RUN_DIR/run-$run.csv"
    # legacy dcapp takes its bench settings from the environment; the last two turn vsync off (mesa, nvidia)
    if ! BENCH_FRAMES="$FRAMES" BENCH_OUT="$CSV" vblank_mode=0 __GL_SYNC_TO_VBLANK=0 \
        "$DCAPP" "$XML" > "$RUN_DIR/run-$run.log" 2>&1 || [ ! -f "$CSV" ]; then
        echo "error: run $run failed, see $RUN_DIR/run-$run.log" >&2
        exit 1
    fi
    CSVS+=("$CSV")
done

"$BENCH_DIR/summarize.py" "${CSVS[@]}" | tee "$RUN_DIR/summary.txt"
