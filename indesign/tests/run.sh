#!/bin/sh
# Builds and runs the plug-in's tests that need no InDesign: the solver's,
# the engine's and the scripts' (the demo's modifier files in QuickJS). Uses
# the same language standard as the plug-in (gnu++17).

set -e

here="$(cd "$(dirname "$0")" && pwd)"
source="$here/../source"
out="$here/build"
quickjs="$here/../build/quickjs"
mkdir -p "$out"
"$here/../third_party/build-quickjs.sh" > /dev/null

build() {
	name="$1"
	shift
	clang++ -std=gnu++17 -Wall -Werror -O1 -I"$source" -I"$quickjs/include" "$@" "$here/$name.cpp" -o "$out/$name"
}

build UtxSolverTest "$source/UtxSolver.cpp"
build UtxEngineTest "$source/UtxSolver.cpp" "$source/UtxEngine.cpp" "$source/UtxJson.cpp" "$source/UtxModifierUse.cpp"
build UtxScriptTest "$source/UtxSolver.cpp" "$source/UtxEngine.cpp" "$source/UtxJson.cpp" "$source/UtxModifierUse.cpp" \
	"$source/UtxStackEditor.cpp" "$source/UtxScript.cpp" "$quickjs/libquickjs.a"

status=0
for test in UtxSolverTest UtxEngineTest "UtxScriptTest $here/../../modifiers"; do
	echo "== $test"
	$out/$test || status=1
done
exit $status
