#!/bin/sh
# Builds Untext for release as a disk image, build/release/Untext-<version>.dmg:
# the release build signed with a Developer ID Application certificate, beside a
# link to InDesign's Plug-Ins folder to drag it onto, the image signed,
# notarized by Apple and stapled. See README.md, "Release".
#
#   ./release.sh            build, sign, notarize, staple
#   ./release.sh --no-notarize   stop after signing (to check the image quickly)
#
# UNTEXT_SIGN_IDENTITY overrides the certificate (default: the keychain's one
# "Developer ID Application"), UNTEXT_NOTARY_PROFILE the notarytool keychain
# profile (default: untext-notary, made with `xcrun notarytool store-credentials`).

set -eu

here="$(cd "$(dirname "$0")" && pwd)"
identity="${UNTEXT_SIGN_IDENTITY:-Developer ID Application}"
profile="${UNTEXT_NOTARY_PROFILE:-untext-notary}"
indesign="Adobe InDesign 2026"
notarize=yes
[ "${1:-}" = "--no-notarize" ] && notarize=no

export DEVELOPER_DIR="${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}"

echo "== Building"
(cd "$here/build/mac" && xcodebuild -project Untext.xcodeproj -target Release_Cocoa64 build -quiet)

plugin="$here/build/mac/release_cocoa64/Untext.InDesignPlugin"
version=$(/usr/libexec/PlistBuddy -c "Print CFBundleShortVersionString" "$plugin/Versions/A/Resources/Info.plist")
out="$here/build/release"
stage="$out/Untext $version"
dmg="$out/Untext-$version.dmg"

echo "== Signing the plug-in ($version)"
rm -rf "$stage" "$dmg"
mkdir -p "$stage"
ditto "$plugin" "$stage/Untext.InDesignPlugin"
codesign --force --sign "$identity" --options runtime --timestamp "$stage/Untext.InDesignPlugin"
codesign --verify --strict --deep --verbose=2 "$stage/Untext.InDesignPlugin"

ln -s "/Applications/$indesign/Plug-Ins" "$stage/$indesign Plug-Ins"
cat > "$stage/Read me.txt" <<EOF
Untext $version for $indesign

To install: quit InDesign, drag Untext.InDesignPlugin onto "$indesign Plug-Ins"
(Finder asks for an administrator password), and start InDesign.

To uninstall: quit InDesign and delete Untext.InDesignPlugin from
/Applications/$indesign/Plug-Ins.

Untext is free software under the MIT licence, in "Licence.txt".
EOF
{
	cat "$here/../LICENSE"
	printf '\n\n----------------------------------------------------------------\n'
	printf 'Untext includes QuickJS, under this licence:\n\n'
	cat "$here/third_party/quickjs/LICENSE"
} > "$stage/Licence.txt"

echo "== Making the disk image"
hdiutil create -quiet -volname "Untext $version" -srcfolder "$stage" -fs HFS+ -format UDZO -ov "$dmg"
codesign --force --sign "$identity" --timestamp "$dmg"

if [ "$notarize" = no ]; then
	echo "Signed, not notarized: $dmg"
	exit 0
fi

echo "== Notarizing (usually a few minutes)"
result=$(xcrun notarytool submit "$dmg" --keychain-profile "$profile" --output-format json)
id=$(printf '%s' "$result" | plutil -extract id raw -o - -)
echo "Submission $id"
# Waiting outlasts a dropped connection or a sleep: try again, for up to an hour.
status=""
tries=0
while [ -z "$status" ]; do
	if result=$(xcrun notarytool wait "$id" --keychain-profile "$profile" --output-format json 2>/dev/null); then
		status=$(printf '%s' "$result" | plutil -extract status raw -o - -)
	else
		tries=$((tries + 1))
		if [ "$tries" -ge 60 ]; then
			echo "Lost touch with Apple. To finish: xcrun notarytool wait $id --keychain-profile $profile" >&2
			echo "then: xcrun stapler staple \"$dmg\"" >&2
			exit 1
		fi
		sleep 60
	fi
done
if [ "$status" != "Accepted" ]; then
	echo "Notarization: $status ($id). Apple's log:" >&2
	xcrun notarytool log "$id" --keychain-profile "$profile" >&2
	exit 1
fi

echo "== Stapling"
xcrun stapler staple "$dmg"
xcrun stapler validate "$dmg"
spctl --assess --type open --context context:primary-signature --verbose=2 "$dmg"

echo "Done: $dmg"
