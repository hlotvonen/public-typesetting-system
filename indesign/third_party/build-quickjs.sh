#!/bin/sh
# Builds QuickJS (third_party/quickjs, unmodified) as a universal static
# library for the plug-in and the tests: build/quickjs/libquickjs.a, with
# quickjs.h in build/quickjs/include. Does nothing if the library is newer
# than every source. The plug-in's Xcode targets run it before compiling.

set -e

here="$(cd "$(dirname "$0")" && pwd)"
source="$here/quickjs"
out="$here/../build/quickjs"
library="$out/libquickjs.a"

newer=no
if [ ! -f "$library" ] || [ "$0" -nt "$library" ]; then
	newer=yes
else
	for file in "$source"/*.c "$source"/*.h; do
		if [ "$file" -nt "$library" ]; then
			newer=yes
			break
		fi
	done
fi
if [ "$newer" = no ]; then
	echo "QuickJS is up to date."
	exit 0
fi

mkdir -p "$out/objects" "$out/include"
version="$(cat "$source/VERSION")"
# As QuickJS's own Makefile, without its libc part: modules are loaded by the
# plug-in. NDEBUG, so a leaked value can't abort InDesign when it quits.
for name in quickjs dtoa libregexp libunicode cutils; do
	/usr/bin/xcrun clang -arch arm64 -arch x86_64 -mmacosx-version-min=13.0 -O2 -fwrapv \
		-D_GNU_SOURCE -DCONFIG_VERSION=\"$version\" -DNDEBUG -w \
		-c "$source/$name.c" -o "$out/objects/$name.o"
done
rm -f "$library"
/usr/bin/xcrun libtool -static -o "$library" "$out/objects/"*.o
cp "$source/quickjs.h" "$out/include/"
echo "Built $library"
