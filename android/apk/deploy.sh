#!/bin/bash
# Install the harness APK on a connected device, push the game data (once), launch, tail the log.
#
#   ./android/apk/deploy.sh [abi] [game-dir]
#     game-dir: an installed Sid Meier's Pirates! folder (default: the workspace's copy).
#
# The data goes to /sdcard/Android/data/com.pirates.ultimate/files/ — the directory SDL_main probes first
# (linux/winshim/main.cpp). On devices where adb cannot write into Android/data (some Android 11+ builds),
# fall back to the internal directory via run-as; the APK is debuggable for exactly that:
#
#   adb push "<game-dir>" /data/local/tmp/pirates-data
#   adb shell run-as com.pirates.ultimate sh -c 'cp -r /data/local/tmp/pirates-data/Assets $PWD/files/ &&
#     cp -r /data/local/tmp/pirates-data/custom $PWD/files/ 2>/dev/null; true'
#
# What it checks on the way: the APK exists (mkapk.sh), the data has Assets/Pak0.FPK, the activity starts,
# and the log (logcat, tags pirates64/d3d9gles/SDL) is tailed until Ctrl-C.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
ABI="${1:-arm64-v8a}"
GAME_DIR="${2:-$ROOT/../Sid Meier's Pirates!}"
PKG=com.pirates.ultimate
APK="$ROOT/build/android/$ABI/apk/pirates-$ABI.apk"
REMOTE="/sdcard/Android/data/$PKG/files"

[ -f "$APK" ] || { echo "no $APK — run android/apk/mkapk.sh $ABI"; exit 1; }
[ -f "$GAME_DIR/Assets/Pak0.FPK" ] || { echo "no Assets/Pak0.FPK under '$GAME_DIR'"; exit 1; }
adb get-state >/dev/null 2>&1 || { echo "no device (adb)"; exit 1; }

adb install -r "$APK"

# The data, once: each top-level item of the game folder pushed into the app's files directory.
if ! adb shell "[ -f $REMOTE/Assets/Pak0.FPK ]" 2>/dev/null; then
  echo "pushing game data to $REMOTE (1.5 GB, a few minutes)..."
  adb shell "mkdir -p $REMOTE"
  for item in "$GAME_DIR"/*; do
    adb push "$item" "$REMOTE/" >/dev/null
  done
else
  echo "game data already on the device"
fi

adb shell am start -n "$PKG/com.pirates.ultimate.PiratesActivity"
echo "--- logcat (Ctrl-C to stop; the game keeps running) ---"
adb logcat -v time pirates64:D d3d9gles:D SDL:V AndroidRuntime:E "*:S"