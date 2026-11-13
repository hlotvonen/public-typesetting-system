#!/bin/sh
# Builds and runs the plug-in's tests that need no InDesign: the solver's,
# the Unicode data's (scripts, bidi, Arabic; from macOS's ICU), the
# shaper's (with InDesign's HarfBuzz, from its WRServices, if InDesign is
# installed), the engine's and the scripts' (the demo's modifier files in
# QuickJS). Uses the same language standard as the plug-in (gnu++17).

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
build UtxUnicodeTest "$source/UtxUnicode.cpp" "$source/UtxArabic.cpp" -licucore
# InDesign's frameworks, which WRServices needs beside it.
indesign="/Applications/Adobe InDesign 2026/Adobe InDesign 2026.app/Contents/Frameworks"
build UtxShaperTest "$source/UtxShaper.cpp" -I"$here/../sdk/external/Harfbuzz/include" -Wl,-rpath,"$indesign"
wrservices="$here/../sdk/external/WRServices/Public/Includes"
logtest=""
if [ -d "$indesign/WRServices.framework" ]; then
	build UtxWaxLogTest "$source/UtxWaxLog.cpp" -I"$wrservices" -F"$indesign" -framework WRServices -Wl,-rpath,"$indesign"
	logtest=UtxWaxLogTest
fi
build UtxEngineTest "$source/UtxSolver.cpp" "$source/UtxEngine.cpp" "$source/UtxFast.cpp" "$source/UtxJson.cpp" "$source/UtxModifierUse.cpp"
build UtxScriptTest "$source/UtxSolver.cpp" "$source/UtxEngine.cpp" "$source/UtxFast.cpp" "$source/UtxJson.cpp" "$source/UtxModifierUse.cpp" \
	"$source/UtxStackEditor.cpp" "$source/UtxScript.cpp" "$quickjs/libquickjs.a"

status=0
export UTX_HARFBUZZ="${UTX_HARFBUZZ:-$indesign/WRServices.framework/WRServices}"
export UTX_FONTS="$here/../../fonts"
for test in UtxSolverTest UtxUnicodeTest UtxShaperTest $logtest UtxEngineTest "UtxScriptTest $here/../../modifiers"; do
	echo "== $test"
	$out/$test || status=1
done
exit $status
