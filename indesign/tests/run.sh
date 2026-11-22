#!/bin/sh
# Builds and runs the plug-in's tests that need no InDesign: the solver's,
# the Unicode data's (scripts, bidi, Arabic; from macOS's ICU), the
# headline's (outlines drawn in the test), the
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

build PtsSolverTest "$source/PtsSolver.cpp"
build PtsUnicodeTest "$source/PtsUnicode.cpp" "$source/PtsArabic.cpp" -licucore
build PtsHeadlineTest "$source/PtsHeadline.cpp"
# InDesign's frameworks, which WRServices needs beside it.
indesign="/Applications/Adobe InDesign 2026/Adobe InDesign 2026.app/Contents/Frameworks"
build PtsShaperTest "$source/PtsShaper.cpp" -I"$here/../sdk/external/Harfbuzz/include" -Wl,-rpath,"$indesign"
wrservices="$here/../sdk/external/WRServices/Public/Includes"
logtest=""
if [ -d "$indesign/WRServices.framework" ]; then
	build PtsWaxLogTest "$source/PtsWaxLog.cpp" -I"$wrservices" -F"$indesign" -framework WRServices -Wl,-rpath,"$indesign"
	logtest=PtsWaxLogTest
fi
build PtsEngineTest "$source/PtsSolver.cpp" "$source/PtsEngine.cpp" "$source/PtsFast.cpp" "$source/PtsJson.cpp" "$source/PtsModifierUse.cpp"
build PtsScriptTest "$source/PtsSolver.cpp" "$source/PtsEngine.cpp" "$source/PtsFast.cpp" "$source/PtsJson.cpp" "$source/PtsModifierUse.cpp" \
	"$source/PtsStackEditor.cpp" "$source/PtsScript.cpp" "$quickjs/libquickjs.a"

status=0
export PTS_HARFBUZZ="${PTS_HARFBUZZ:-$indesign/WRServices.framework/WRServices}"
export PTS_FONTS="$here/../../fonts"
for test in PtsSolverTest PtsUnicodeTest PtsHeadlineTest PtsShaperTest $logtest PtsEngineTest "PtsScriptTest $here/../../modifiers"; do
	echo "== $test"
	$out/$test || status=1
done
exit $status
