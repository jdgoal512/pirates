// The APK's activity: SDL3's SDLActivity with the library list narrowed to the game's own. SDL3 is linked
// statically into libpirates64.so — its JNI_OnLoad (SDL_android.c) registers SDLActivity's native methods
// when the system loads the library — so there is no libSDL3.so to load, and SDLActivity's default
// {"SDL3", "main"} would fail on the missing one. The entry function stays SDLActivity's default
// "SDL_main", which winshim's main.cpp exports.
package com.pirates.ultimate;

import org.libsdl.app.SDLActivity;

public class PiratesActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "pirates64" };
    }
}