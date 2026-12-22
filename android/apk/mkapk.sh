#!/bin/bash
# Package the Android harness APK — no Gradle, just the SDK's build-tools:
#   javac (SDL3's Java classes from the SDL3 source tree + our activity subclass) -> d8 -> classes.dex
#   aapt2 link (the manifest) -> zip in classes.dex + lib/<abi>/libpirates64.so -> zipalign -> apksigner
#
#   ./android/apk/mkapk.sh [abi]     (default: arm64-v8a; android/build.sh must have run for that ABI)
# Output: build/android/<abi>/apk/pirates-<abi>.apk
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
ABI="${1:-arm64-v8a}"
B="$ROOT/build/android/$ABI"
LIB="$B/libpirates64.so"

SDK="${ANDROID_SDK_HOME:-${ANDROID_HOME:-$HOME/android-toolchain/sdk}}"
BT="$(ls -d "$SDK"/build-tools/* 2>/dev/null | sort -V | tail -1)"
PLATFORM="$(ls -d "$SDK"/platforms/*/android.jar 2>/dev/null | sort -V | tail -1)"
SDL_JAVA="${SDL3_SRC:-$HOME/android-toolchain/SDL3-3.4.20}/android-project/app/src/main/java"
JDK="${JDK_HOME:-$HOME/android-toolchain/jdk-17}"
export PATH="$JDK/bin:$PATH"   # d8 and apksigner are shell wrappers that exec java

[ -f "$LIB" ] || { echo "no $LIB — run: ABI=$ABI ./android/build.sh"; exit 1; }
[ -d "$BT" ] && [ -f "$PLATFORM" ] || { echo "no build-tools or platform android.jar under $SDK"; exit 1; }
[ -d "$SDL_JAVA/org/libsdl/app" ] || { echo "no SDL3 Java sources at $SDL_JAVA (set SDL3_SRC)"; exit 1; }
[ -x "$JDK/bin/javac" ] || { echo "no JDK (set JDK_HOME)"; exit 1; }
command -v python3 >/dev/null || { echo "no python3"; exit 1; }

OUT="$B/apk"
rm -rf "$OUT"
mkdir -p "$OUT/classes" "$OUT/stage/lib/$ABI"

# 1. The Java: SDL3's activity classes plus our subclass (the library list narrowed to libpirates64.so).
#    --release 11: d8 takes class files up to Java 11's format; the sources use nothing newer.
javac --release 11 -classpath "$PLATFORM" -d "$OUT/classes" \
  "$SDL_JAVA"/org/libsdl/app/*.java "$HERE/PiratesActivity.java"

# 2. dex (the classes' dir has no package-info or resources; a flat list of .class files is d8's input).
"$BT/d8" --release --min-api 30 --lib "$PLATFORM" --output "$OUT" \
  $(find "$OUT/classes" -name '*.class')

# 3. The resources (the launcher icon: res/mipmap-*'s adaptive icon + foregrounds) and the manifest:
#    aapt2 compiles res/ to a zip, links it with the binary AndroidManifest.xml into the APK.
#    --auto-add-overlay: aapt2's overlay check rejects the color the adaptive icon references on a
#    fresh APK (nothing to override); the flag adds it, which is what a from-scratch link wants.
"$BT/aapt2" compile --dir "$HERE/res" -o "$OUT/res.zip"
"$BT/aapt2" link -I "$PLATFORM" --manifest "$HERE/AndroidManifest.xml" -R "$OUT/res.zip" \
  --auto-add-overlay --min-sdk-version 30 --target-sdk-version 34 -o "$OUT/app.unsigned.apk"

# 4. classes.dex and the library into the APK (lib/<abi>/ is where the system extracts native libraries to;
#    the manifest's extractNativeLibs makes SDLActivity's nativeLibraryDir lookup find the extracted copy).
cp "$OUT/app.unsigned.apk" "$OUT/app.unaligned.apk"
cp "$OUT/classes.dex" "$OUT/stage/"
cp "$LIB" "$OUT/stage/lib/$ABI/"
python3 - "$OUT/app.unaligned.apk" "$OUT/stage" <<'EOF'
import os, sys, zipfile
apk, stage = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(apk, "a", zipfile.ZIP_DEFLATED) as z:
    for root, _, files in os.walk(stage):
        for f in sorted(files):
            full = os.path.join(root, f)
            z.write(full, os.path.relpath(full, stage))
EOF

# 5. Align (the uncompressed-page alignment wants the library 4-byte aligned at least) and sign with a debug
#    key, created once next to the script and gitignored.
"$BT/zipalign" -f -p 4 "$OUT/app.unaligned.apk" "$OUT/app.aligned.apk"
KS="$HERE/debug.keystore"
if [ ! -f "$KS" ]; then
  keytool -genkeypair -keystore "$KS" -storepass android -alias androiddebugkey \
    -keyalg RSA -keysize 2048 \
    -keypass android -dname "CN=Android Debug,O=Android,C=US" -validity 10000 2>/dev/null
fi
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:android --key-pass pass:android \
  --out "$OUT/pirates-$ABI.apk" "$OUT/app.aligned.apk"
"$BT/apksigner" verify "$OUT/pirates-$ABI.apk" && echo "OK: $OUT/pirates-$ABI.apk"