#!/usr/bin/env bash
# デモの MIDI と WAV を build/demo に作る。使い方: demo/make-demo.sh [切り替え ms]
set -euo pipefail
cd "$(dirname "$0")/.."
ms=${1:-15}
out=build/demo
mkdir -p "$out"
python3 demo/arrange.py demo/rondo-alla-turca-mutopia.mid "$out/rondo-alla-turca-3voices.mid" "$out/notes.txt"
g++ -std=c++17 -O2 -Wall -Wextra -Icore/include -Icore/src demo/render.cpp core/src/*.cpp -o "$out/render"
"$out/render" "$out/notes.txt" "$out/rondo-alla-turca-${ms}ms.wav" "$ms"
