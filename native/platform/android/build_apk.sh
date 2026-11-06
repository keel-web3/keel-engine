#!/bin/sh
# Builds an APK on the NDK, with no Gradle: libmain.so through CMake, then javac, d8, aapt2, zipalign and apksigner.
# Usage: build_apk.sh OUT_DIR APP [PACKAGE LABEL]            APP is smoke or game; game reads KEEL_ANDROID_GAME, KEEL_GAME_SOURCE,
#        KEEL_GAME_INCLUDES, KEEL_GAME_LIBS and KEEL_TEXT_SHADERS. KEEL_APK_DEBUG=1 packs the validation layer and marks it debuggable.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=$1; app=$2; package=${3:-io.keel.engine.$app}; label=${4:-KEEL $app}
: "${ANDROID_HOME:=$HOME/Library/Android/sdk}"
ndk=$ANDROID_HOME/ndk/28.2.13676358
cmake=$ANDROID_HOME/cmake/3.31.6/bin/cmake
tools=$ANDROID_HOME/build-tools/36.1.0
jar=$ANDROID_HOME/platforms/android-36/android.jar
cache=$HOME/.cache/keel-toolchains
sdl=${KEEL_SDL_SOURCE:-$cache/SDL3-3.4.18}
layer=$cache/vvl-1.4.363.0/android-binaries-1.4.363.0/arm64-v8a/libVkLayer_khronos_validation.so
capture_flag=
javac_encoding=
if [ "${KEEL_MOBILE_CAPTURE_BUILD:-0}" = 1 ]; then capture_flag=-DKEEL_MOBILE_CAPTURE=ON; javac_encoding="-encoding UTF-8"; fi
mkdir -p "$out"
out=$(cd "$out" && pwd)
"$cmake" -S "$here" -B "$out/native" -G Ninja \
  -DCMAKE_MAKE_PROGRAM="$(dirname "$cmake")/ninja" \
  -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static \
  -DCMAKE_BUILD_TYPE=Release -DKEEL_SDL_SOURCE="$sdl" -DKEEL_ANDROID_APP="$app" \
  ${capture_flag} \
  -DSDL_AUDIO=OFF -DSDL_CAMERA=OFF -DSDL_RENDER=OFF -DSDL_OPENGL=OFF -DSDL_OPENGLES=OFF \
  -DKEEL_PRIVATE_DIR="${KEEL_PRIVATE_DIR:-}" \
  -DKEEL_ANDROID_GAME="${KEEL_ANDROID_GAME:-}" -DKEEL_GAME_SOURCE="${KEEL_GAME_SOURCE:-}" \
  -DKEEL_GAME_INCLUDES="${KEEL_GAME_INCLUDES:-}" -DKEEL_GAME_LIBS="${KEEL_GAME_LIBS:-}" -DKEEL_TEXT_SHADERS="${KEEL_TEXT_SHADERS:-}" > "$out/cmake.log"
"$cmake" --build "$out/native" --target main

classes=${out:?}/classes
rm -rf "${classes:?}" "${out:?}/lib" "${out:?}/dex" "${out:?}/classes.zip"
mkdir -p "$classes" "$out/dex" "$out/lib/arm64-v8a"
# No file list goes through the shell's word splitting: the editor builds under ~/Library/Application Support, and a path may hold spaces.
# javac reads its sources from an argfile, one quoted name a line; d8 takes the classes as one zip.
find "$here/app/java" "$sdl/android-project/app/src/main/java" -name '*.java' | sed -e 's/[\\"]/\\&/g' -e 's/^/"/' -e 's/$/"/' > "$out/sources.txt"
javac $javac_encoding -nowarn -Xlint:none -source 8 -target 8 -cp "$jar" -d "$classes" @"$out/sources.txt" 2> "$out/javac.log" || { cat "$out/javac.log"; exit 1; }
(cd "$classes" && zip -q -r "$out/classes.zip" .)
"$tools/d8" --release --min-api 29 --lib "$jar" --output "$out/dex" "$out/classes.zip"

debuggable=false
[ "${KEEL_APK_DEBUG:-0}" = 1 ] && debuggable=true
[ "${KEEL_MOBILE_CAPTURE_BUILD:-0}" = 1 ] && debuggable=true
sed -e "s/@PACKAGE@/$package/" -e "s/@LABEL@/$label/" -e "s/@DEBUGGABLE@/$debuggable/" "$here/app/AndroidManifest.xml" > "$out/AndroidManifest.xml"
set --
if [ -n "${KEEL_APK_ASSETS:-}" ]; then set -- -A "$KEEL_APK_ASSETS"; fi
"$tools/aapt2" link --manifest "$out/AndroidManifest.xml" -I "$jar" "$@" -o "$out/base.apk"
cp "$out/native/libmain.so" "$out/lib/arm64-v8a/"
"$ndk/toolchains/llvm/prebuilt/darwin-x86_64/bin/llvm-strip" --strip-unneeded "$out/lib/arm64-v8a/libmain.so"
[ "${KEEL_APK_DEBUG:-0}" = 1 ] && cp "$layer" "$out/lib/arm64-v8a/"
(cd "$out/dex" && zip -q -0 "$out/base.apk" classes.dex)
(cd "$out" && zip -q -0 -r base.apk lib)
"$tools/zipalign" -f -P 16 4 "$out/base.apk" "$out/aligned.apk"
# A debug key made here. A store build is signed by the owner's own key.
key=${KEEL_APK_DEBUG_KEY:-$cache/keel-debug.keystore}
[ -f "$key" ] || keytool -genkeypair -keystore "$key" -storepass android -keypass android -alias debug -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=KEEL debug" 2>/dev/null
"$tools/apksigner" sign --ks "$key" --ks-pass pass:android --key-pass pass:android --out "$out/$app.apk" "$out/aligned.apk"
rm -f "${out:?}/aligned.apk" "${out:?}/base.apk" "${out:?}/${app:?}.apk.idsig"
