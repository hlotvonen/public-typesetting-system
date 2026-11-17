#!/bin/sh
# Run by the Xcode targets before they compile: builds QuickJS, and copies
# the demo's modifier files (../../../modifiers) into the plug-in's
# Resources/modifiers, where Untext loads them from, with the guide to
# writing them, which Untext copies into the user's folder; and the licences,
# Untext's and QuickJS's, into Resources.

set -e

here="$(cd "$(dirname "$0")" && pwd)"
"$here/../../third_party/build-quickjs.sh"

modifiers="$TARGET_BUILD_DIR/$UNLOCALIZED_RESOURCES_FOLDER_PATH/modifiers"
rm -rf "$modifiers"
mkdir -p "$modifiers"
cp "$here/../../../modifiers/"*.js "$here/../../../modifiers/README.md" "$modifiers/"
echo "Copied the modifier files into $modifiers"

resources="$TARGET_BUILD_DIR/$UNLOCALIZED_RESOURCES_FOLDER_PATH"
cp "$here/../../../LICENSE" "$resources/LICENSE.txt"
cp "$here/../../third_party/quickjs/LICENSE" "$resources/QuickJS-LICENSE.txt"
