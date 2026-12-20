#!/bin/bash
# Install the harness APK on a connected device, push the game data (once), launch, tail the log.
#
#   ./android/apk/deploy.sh [abi] [game-dir]
#     game-dir: an installed Sid Meier's Pirates! folder (default: the workspace's copy).
#
# The data goes into the app's internal files directory (/data/data/<package>/files, i.e.
# /data/user/0/<package>/files): that is what SDL_GetAndroidInternalStoragePath() returns, and SDL resolves
# every relative path against it (the Android branch of SDL_SYS_GetPathInfo) while winshim's fopen resolves
# them against the current directory — SDL_main enters this directory as the game folder
# (linux/winshim/main.cpp), so the two schemes agree. (It is NOT the package root: run-as lands there, but
# the game never reads Assets from there.) adb cannot write /data/data, so the transfer stages through the
# app's external files directory, which adb can write and the app can read: push there, run-as cp into the
# internal files dir, remove the staging copy (the APK is debuggable, which is what lets run-as run at all).
#
# What it checks on the way: the APK exists (mkapk.sh), the data has Assets/Pak0.FPK, the activity starts,
# and the log (logcat, tags pirates64/d3d9gles/SDL) is tailed until Ctrl-C.
#
# Diagnostics: a "trace" file in the game directory turns the d3d9gles draw trace on at the next start
# (linux/winshim/main.cpp); its log lands in the same directory as d3d9gles.log, pullable with run-as.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
ABI="${1:-arm64-v8a}"
GAME_DIR="${2:-$ROOT/../Sid Meier's Pirates!}"
PKG=com.pirates.ultimate
APK="$ROOT/build/android/$ABI/apk/pirates-$ABI.apk"
INTERNAL=/data/data/$PKG/files
EXTERNAL=/sdcard/Android/data/$PKG/files

[ -f "$APK" ] || { echo "no $APK — run android/apk/mkapk.sh $ABI"; exit 1; }
[ -f "$GAME_DIR/Assets/Pak0.FPK" ] || { echo "no Assets/Pak0.FPK under '$GAME_DIR'"; exit 1; }
adb get-state >/dev/null 2>&1 || { echo "no device (adb)"; exit 1; }

adb install -r "$APK"

# The data, once: into the internal files dir (run-as checks it; adb cannot read /data/data itself).
if ! adb shell "run-as $PKG sh -c '[ -f $INTERNAL/Assets/Pak0.FPK ]'"; then
  echo "pushing game data via $EXTERNAL into $INTERNAL (1.5 GB, a few minutes)..."
  adb shell "mkdir -p $EXTERNAL"
  for item in "$GAME_DIR/Assets" "$GAME_DIR/pirates64_assets" "$GAME_DIR/custom" "$GAME_DIR/KeyMap_WASD.ini"; do
    if [ -e "$item" ]; then
      adb push "$item" "$EXTERNAL/" >/dev/null
    fi
  done
  adb shell "run-as $PKG sh -c 'cd $EXTERNAL && cp -r Assets pirates64_assets custom KeyMap_WASD.ini $INTERNAL/'"
  # The external copy is staging only; remove it so the two cannot drift apart.
  adb shell "rm -rf $EXTERNAL/Assets $EXTERNAL/pirates64_assets $EXTERNAL/custom $EXTERNAL/KeyMap_WASD.ini"
else
  echo "game data already in $INTERNAL"
fi

adb shell am start -n "$PKG/com.pirates.ultimate.PiratesActivity"
echo "--- logcat (Ctrl-C to stop; the game keeps running) ---"
adb logcat -v time pirates64:D d3d9gles:D SDL:V AndroidRuntime:E "*:S"