#!/bin/sh
# Builds and runs UtxBench: the composers' timings with each modifier, at
# the plug-in's optimization (-O2, as Release). Pass the number of runs.

set -e

here="$(cd "$(dirname "$0")" && pwd)"
source="$here/../source"
out="$here/build"
quickjs="$here/../build/quickjs"
mkdir -p "$out"
"$here/../third_party/build-quickjs.sh" > /dev/null

clang++ -std=gnu++17 -Wall -Werror -O2 -I"$source" -I"$quickjs/include" "$here/UtxBench.cpp" \
	"$source/UtxSolver.cpp" "$source/UtxEngine.cpp" "$source/UtxFast.cpp" "$source/UtxJson.cpp" "$source/UtxModifierUse.cpp" \
	"$source/UtxStackEditor.cpp" "$source/UtxScript.cpp" "$quickjs/libquickjs.a" -o "$out/UtxBench"
"$out/UtxBench" "$here/../../modifiers" "$@"
