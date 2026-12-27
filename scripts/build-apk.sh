#!/usr/bin/env bash
# Builds the APK on Termux. Needs: clang openjdk-21 aapt d8 apksigner zip ecj
set -euo pipefail
cd "$(dirname "$0")/.."

ANDROID_JAR="${ANDROID_JAR:-$PREFIX/share/java/android.jar}"
RESOURCE_JAR="${RESOURCE_JAR:-/system/framework/framework-res.apk}"
[ -f "$RESOURCE_JAR" ] || RESOURCE_JAR="$ANDROID_JAR"
OUT=build/apk
rm -rf "$OUT"
mkdir -p "$OUT/classes" "$OUT/lib/arm64-v8a"

NAME=tknative.apk

echo "Compiling native library"
clang --target=aarch64-linux-android26 -std=gnu11 -O3 -flto -fomit-frame-pointer -fno-strict-aliasing -fPIC -shared -Icore \
    -Wl,-z,max-page-size=16384 -o "$OUT/lib/arm64-v8a/libtknative.so" \
    core/*.c android/jni/app.c -llog -ljnigraphics -lm

echo "Compiling Java"
javac --release 8 -classpath "$ANDROID_JAR" -d "$OUT/classes" android/java/org/tknative/*.java
d8 --min-api 26 --lib "$ANDROID_JAR" --output "$OUT" $(find "$OUT/classes" -name '*.class')

echo "Packaging"
aapt package -f --rename-manifest-package org.tknative.rtc -M android/AndroidManifest.xml -S android/res -I "$RESOURCE_JAR" -F "$OUT/unsigned.apk"
(cd "$OUT" && zip -q -r unsigned.apk classes.dex lib)
zipalign -f 4 "$OUT/unsigned.apk" "$OUT/aligned.apk"

KEY=build/debug.keystore
[ -f "$KEY" ] || keytool -genkeypair -keystore "$KEY" -storepass android -keypass android \
    -alias debug -keyalg RSA -validity 10000 -dname "CN=Debug"
apksigner sign --ks "$KEY" --ks-pass pass:android --out "build/$NAME" "$OUT/aligned.apk"
echo "Done: build/$NAME"
