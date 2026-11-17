#!/bin/sh
# Builds and runs PtsBench: the composers' timings with each modifier, at
# the plug-in's optimization (-O2, as Release). Pass the number of runs.

set -e

here="$(cd "$(dirname "$0")" && pwd)"
source="$here/../source"
out="$here/build"
quickjs="$here/../build/quickjs"
mkdir -p "$out"
"$here/../third_party/build-quickjs.sh" > /dev/null

clang++ -std=gnu++17 -Wall -Werror -O2 -I"$source" -I"$quickjs/include" "$here/PtsBench.cpp" \
	"$source/PtsSolver.cpp" "$source/PtsEngine.cpp" "$source/PtsFast.cpp" "$source/PtsJson.cpp" "$source/PtsModifierUse.cpp" \
	"$source/PtsStackEditor.cpp" "$source/PtsScript.cpp" "$quickjs/libquickjs.a" -o "$out/PtsBench"
"$out/PtsBench" "$here/../../modifiers" "$@"
