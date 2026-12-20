// The APK's activity: SDL3's SDLActivity with the library list narrowed to the game's own. SDL3 is linked
// statically into libpirates64.so — its JNI_OnLoad (SDL_android.c) registers SDLActivity's native methods
// when the system loads the library — so there is no libSDL3.so to load, and SDLActivity's default
// {"SDL3", "main"} would fail on the missing one. The entry function stays SDLActivity's default
// "SDL_main", which winshim's main.cpp exports.
package com.pirates.ultimate;

import org.libsdl.app.SDLActivity;

import java.io.BufferedReader;
import java.io.FileReader;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

public class PiratesActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "pirates64" };
    }

    // The command line for the native SDL_main, read from a "cmdline" file in the game folder (getFilesDir(),
    // the same directory SDL_GetAndroidInternalStoragePath() returns and the winshim's trace/dbg markers live
    // in). "am start" cannot pass environment variables or arguments, so — as with those markers — a file is
    // the switch: each whitespace-separated token of the file (a '#' starts a comment) becomes one argv
    // element, which winshim's main() joins into the command line WinMain and the headless harness read. This
    // is how a "/headlesstest /script=... /mode=quickstart" test run is launched on the device. With no file
    // (or none readable) the arguments stay empty and the game runs normally, so this is safe to ship.
    @Override
    protected String[] getArguments() {
        java.io.File file = new java.io.File(getFilesDir(), "cmdline");
        if (!file.isFile()) {
            return new String[0];
        }
        List<String> args = new ArrayList<String>();
        BufferedReader reader = null;
        try {
            reader = new BufferedReader(new FileReader(file));
            String line;
            while ((line = reader.readLine()) != null) {
                int comment = line.indexOf('#');
                if (comment >= 0) {
                    line = line.substring(0, comment);
                }
                line = line.trim();
                if (line.isEmpty()) {
                    continue;
                }
                for (String token : line.split("\\s+")) {
                    if (!token.isEmpty()) {
                        args.add(token);
                    }
                }
            }
        } catch (IOException e) {
            // Unreadable: run with whatever was gathered (usually nothing), as with no file.
        } finally {
            if (reader != null) {
                try {
                    reader.close();
                } catch (IOException ignored) {
                }
            }
        }
        return args.toArray(new String[0]);
    }
}