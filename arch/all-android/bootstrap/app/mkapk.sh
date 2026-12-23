#!/bin/sh
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
#
# Builds AROSBootstrap.apk using only command line tools from Android SDK.
# Parameters are passed in environment variables, see mmakefile.

set -e

work="$WORKDIR/apk"
apk="$work/AROSBootstrap.unaligned.apk"

mkdir -p "$work/classes" "$work/gen" "$work/dex" "$work/assets"
# These files are appended to, start from scratch
rm -f "$apk" "$work/assets/AROS.zip" "$work/res.zip"

echo "Packing AROS files..."
# Development files take a lot of space and aren't needed for running AROS
(cd "$AROSDIR" && "$ZIP_TOOL" -q -r -1 "$work/assets/AROS.zip" . -x 'Developer/*' '*.apk' '*/libAROSBootstrap.so')
# Wanderer shows all files on disks which have no icon. System disk looks better without this.
if test ! -f "$AROSDIR/Disk.info"; then
    cp "$AROSDIR/Prefs/Env-Archive/SYS/def_Harddisk.info" "$work/Disk.info"
    (cd "$work" && "$ZIP_TOOL" -q "$work/assets/AROS.zip" Disk.info)
fi

echo "Compiling Java sources..."
"$BUILD_TOOLS/aapt2" compile --dir "$APPDIR/res" -o "$work/res.zip"
"$BUILD_TOOLS/aapt2" link -o "$apk" -I "$ANDROID_JAR" --manifest "$APPDIR/AndroidManifest.xml" \
    --min-sdk-version "$MIN_SDK" --target-sdk-version "$TARGET_SDK" --java "$work/gen" \
    -A "$work/assets" -0 zip "$work/res.zip"
"$JAVAC" -nowarn -Xlint:-options -source 8 -target 8 -bootclasspath "$ANDROID_JAR" -d "$work/classes" \
    "$APPDIR"/src/org/aros/bootstrap/*.java "$work/gen/org/aros/bootstrap/R.java"
"$BUILD_TOOLS/d8" --min-api "$MIN_SDK" --lib "$ANDROID_JAR" --output "$work/dex" \
    "$work"/classes/org/aros/bootstrap/*.class

echo "Creating $OUTPUT..."
mkdir -p "$work/lib/$ABI"
cp "$NATIVE_LIB" "$work/lib/$ABI/"
(cd "$work/dex" && "$ZIP_TOOL" -q "$apk" classes.dex)
(cd "$work" && "$ZIP_TOOL" -q -r "$apk" lib)
"$BUILD_TOOLS/zipalign" -f -P 16 4 "$apk" "$work/AROSBootstrap.apk"

if test "$KEYSTORE" = ""; then
    KEYSTORE="$HOME/.android/debug.keystore"
    KEYALIAS="androiddebugkey"
    KEYPASS="android"
fi
if test ! -f "$KEYSTORE"; then
    echo "Key store $KEYSTORE doesn't exist, the package can't be signed" >&2
    exit 1
fi
"$BUILD_TOOLS/apksigner" sign --ks "$KEYSTORE" --ks-key-alias "$KEYALIAS" --ks-pass "pass:$KEYPASS" \
    --out "$OUTPUT" "$work/AROSBootstrap.apk"
