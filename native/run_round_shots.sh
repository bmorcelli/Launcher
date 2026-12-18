#!/usr/bin/env bash
# Builds native-round and runs every scripts/round_*.txt headless, in parallel.
# PNGs land in shots/. Usage: ./run_round_shots.sh [script-name-filter]
set -e
cd "$(dirname "$0")"
PIO="${PIO:-$(command -v pio || echo ~/.platformio/penv/bin/pio)}"
"$PIO" run -e native-round | tail -1
mkdir -p shots
for s in scripts/round_*${1}*.txt; do
    # A script whose name has "keyboard" starts on that screen.
    screen=""; case "$s" in *keyboard*) screen=keyboard ;; esac
    NATIVE_SCREEN="$screen" NATIVE_SCRIPT="$s" SDL_VIDEODRIVER=offscreen timeout 120 .pio/build/native-round/program >"shots/$(basename "$s" .txt).log" 2>&1 &
done
wait
grep -h "\[script\]" shots/*.log || true
