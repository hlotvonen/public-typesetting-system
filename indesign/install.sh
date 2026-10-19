#!/bin/sh
# Installs the release build of Untext into InDesign's Plug-Ins folder,
# replacing any copy there. Asks for an administrator password in a macOS
# dialog, so it works without a terminal sudo prompt (and with Privileges,
# while it has given you admin rights). Restart InDesign afterwards.

set -e

here="$(cd "$(dirname "$0")" && pwd)"
plugin="$here/build/mac/release_cocoa64/Untext.InDesignPlugin"
plugins="/Applications/Adobe InDesign 2026/Plug-Ins"

if [ ! -d "$plugin" ]; then
	echo "No build at $plugin" >&2
	exit 1
fi

/usr/bin/osascript - "$plugin" "$plugins" <<'EOF'
on run argv
	set sourcePath to item 1 of argv
	set targetFolder to item 2 of argv
	do shell script "rm -rf " & quoted form of (targetFolder & "/Untext.InDesignPlugin") & " && cp -R " & quoted form of sourcePath & " " & quoted form of targetFolder with administrator privileges
end run
EOF

echo "Installed into $plugins. Restart InDesign."
