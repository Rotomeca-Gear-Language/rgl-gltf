#!/bin/bash
# Lance tous les essais : la couche C (gcc/g++), puis le paquet côté RGL.
# RGL : la commande qui lance le compilateur (par défaut `rgl`), p. ex. RGL="dotnet /chemin/rgl.dll".
set -euo pipefail
cd "$(dirname "$0")"
ROOT=$(cd .. && pwd)
RGL=${RGL:-rgl}
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

./khronos-fetch.sh

echo "== Couche C"
mkdir -p "$WORK/c"
for f in "$ROOT"/vendor/meshoptimizer/src/*.cpp; do g++ -O1 -c "$f" -o "$WORK/c/$(basename "$f" .cpp).o"; done
gcc -O1 -Wall -Wextra -c "$ROOT/shim/gltf_shim.c" -I"$ROOT/vendor" -o "$WORK/c/shim.o"
g++ -O1 -x c++ c/test.c -x none "$WORK"/c/*.o -o "$WORK/c/test"
"$WORK/c/test"

echo "== RGL"
# Un projet jetable : le paquet (en liens) et le programme d'essai.
P="$WORK/rgl"
mkdir -p "$P"
for f in Gltf.forge Native.forge index.forge shim vendor; do ln -s "$ROOT/$f" "$P/$f"; done
ln -s "$PWD/samples" "$P/samples"
cp main.rgl rgl.json "$P/"
cd "$P"
$RGL compile main.rgl
./out/debug/gltf-tests
echo "RGL : tout passe"
