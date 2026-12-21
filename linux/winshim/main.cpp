// The program's entry on Linux: what the Windows exe's startup code and CrashHandler.cpp do there.
//
// The game finds its data beside itself ("Assets\Pak0.FPK" from the exe's folder) and writes Config.ini there. On
// Linux the game's folder is the current directory, or PIRATES_GAME_DIR.
#include <SDL3/SDL.h>

#ifndef __ANDROID__  // Bionic has no <execinfo.h>; a crash there leaves a tombstone with the stack anyway.
#include <execinfo.h>
#endif
#include <signal.h>
#include <string.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <android/log.h>  // the crash handler logs the faulting registers to logcat
#include <ucontext.h>     // ... and reads them out of the signal context
#endif

#include <string>

#include "build_version.h"
#include "platform/CrashHandler.h"
#include "platform/SdlHost.h"
#include "winshim.h"

extern std::string g_gameFolder;
extern DWORD g_mainThreadId;  // game/GameGlobals.cpp: the thread the game's main loop runs on
void SetCommandLine(int argc, char** argv);
int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR commandLine, int show);
#if defined(__linux__) && defined(__x86_64__) && !defined(__ANDROID__)
void CpuCheckAnchor();  // cpucheck.cpp
#endif

const char* GetBuildId() {
    return PIRATES_BUILD_ID;
}

// The Windows build's watchdog writes a report when the picture stops; there is none here.
void NoteFrameForHangWatchdog(void*) {
}

void NoteBusyForHangWatchdog(int) {
}

static void CrashSignal(int signal, siginfo_t* info, void* ucontext) {
#ifdef __ANDROID__
    // The backtrace alone does not say which pointer was bad, and a tombstone is not readable from adb here. Dump
    // the faulting address and the registers to logcat first: that is what tells a corrupted `this` from a bad
    // mapping. si_code/si_addr live in siginfo_t on every architecture; the register walk below is aarch64's, whose
    // sigcontext carries the hardware fault address and x0-x30, sp and pc (x86_64's mcontext has no such fields).
    __android_log_print(ANDROID_LOG_ERROR, "pirates64-crash", "signal %d si_code %d si_addr %p",
                        signal, info->si_code, info->si_addr);
#ifdef __aarch64__
    ucontext_t* context = (ucontext_t*)ucontext;
    struct sigcontext* frame = &context->uc_mcontext;
    __android_log_print(ANDROID_LOG_ERROR, "pirates64-crash", "fault %p pc %p sp %p",
                        (void*)frame->fault_address, (void*)frame->pc, (void*)frame->sp);
    for (int i = 0; i < 31; i++) {
        __android_log_print(ANDROID_LOG_ERROR, "pirates64-crash", "x%-2d %016llx", i, (unsigned long long)frame->regs[i]);
    }
#endif
#endif
    static const char message[] = "\npirates64 crashed. Build " PIRATES_BUILD_ID ".\n";
    ssize_t ignored = write(STDERR_FILENO, message, sizeof(message) - 1);
    (void)ignored;
#ifndef __ANDROID__
    void* frames[64];
    int count = backtrace(frames, 64);
    backtrace_symbols_fd(frames, count, STDERR_FILENO);
#endif
    ::signal(signal, SIG_DFL);
    raise(signal);
}

#ifdef __APPLE__
// ---- macOS: where the game's files are
//
// A Mac build has no folder of its own to hold the player's install (the .app is read-only and holds no assets). The
// game folder is, in order: PIRATES_GAME_DIR (already entered); the current directory when it holds Assets/Pak0.FPK
// (development); the "GameFolder" key of the config's [Modern] group; or the one the player picks in a folder dialog,
// which is then written to that key. The config is ~/Library/Application Support/pirates64/Config.ini (beside the
// Documents folder, PIRATES64_DOCUMENTS's parent when that is set); the game reads and keeps the key like any other.
#include <sys/stat.h>

static bool HasAssets(const std::string& folder) {
    struct stat info;
    return stat((folder + "/Assets/Pak0.FPK").c_str(), &info) == 0;
}

static std::string MacConfigPath() {
    std::string folder;
    const char* documents = getenv("PIRATES64_DOCUMENTS");
    if (documents != NULL && documents[0] != '\0') {
        folder = documents;
        size_t slash = folder.find_last_of('/');
        folder = slash == std::string::npos ? "." : folder.substr(0, slash);
    } else {
        const char* home = getenv("HOME");
        folder = std::string(home != NULL ? home : ".") + "/Library/Application Support/pirates64";
    }
    SDL_CreateDirectory(folder.c_str());
    return folder + "/Config.ini";
}

static std::string Trim(const std::string& text) {
    size_t first = text.find_first_not_of(" \t\r\n");
    size_t last = text.find_last_not_of(" \t\r\n");
    return first == std::string::npos ? "" : text.substr(first, last - first + 1);
}

static std::string ReadConfiguredGameFolder(const std::string& config) {
    FILE* file = fopen(config.c_str(), "r");
    if (file == NULL) {
        return "";
    }
    std::string result;
    bool inModern = false;
    char line[4096];
    while (fgets(line, sizeof(line), file) != NULL) {
        std::string text = Trim(line);
        if (!text.empty() && text[0] == '[') {
            inModern = strncasecmp(text.c_str(), "[Modern]", 8) == 0;
        } else if (inModern) {
            size_t equals = text.find('=');
            if (equals != std::string::npos && strcasecmp(Trim(text.substr(0, equals)).c_str(), "GameFolder") == 0) {
                result = Trim(text.substr(equals + 1));
            }
        }
    }
    fclose(file);
    return result;
}

// Sets (or adds) GameFolder in [Modern], keeping every other line. The file also gets a [User Settings] section when it
// has none: the game's WriteConfigFile loads the file and writes its options into that group, and with no such group it
// drops them all (nothing is ever saved, and every start re-runs the speed test).
static void SaveConfiguredGameFolder(const std::string& config, const std::string& folder) {
    std::string out;
    bool inModern = false, hasModern = false, hasUserSettings = false, written = false;
    if (FILE* file = fopen(config.c_str(), "r")) {
        char line[4096];
        while (fgets(line, sizeof(line), file) != NULL) {
            std::string text = Trim(line);
            if (!text.empty() && text[0] == '[') {
                if (inModern && !written) {
                    out += "GameFolder = " + folder + "\n";
                    written = true;
                }
                inModern = strncasecmp(text.c_str(), "[Modern]", 8) == 0;
                hasModern |= inModern;
                hasUserSettings |= strncasecmp(text.c_str(), "[User Settings]", 15) == 0;
            } else if (inModern) {
                size_t equals = text.find('=');
                if (equals != std::string::npos && strcasecmp(Trim(text.substr(0, equals)).c_str(), "GameFolder") == 0) {
                    if (!written) {
                        out += "GameFolder = " + folder + "\n";
                        written = true;
                    }
                    continue;
                }
            }
            out += line;
        }
        fclose(file);
    }
    if (!written) {
        if (!hasModern) {
            out += "\n[Modern]\n";
        }
        out += "GameFolder = " + folder + "\n";
    }
    if (!hasUserSettings) {
        out += "\n[User Settings]\n";
    }
    if (FILE* file = fopen(config.c_str(), "w")) {
        fwrite(out.data(), 1, out.size(), file);
        fclose(file);
    }
}

struct FolderPick {
    bool done;
    std::string path;
};

static void SDLCALL OnFolderPicked(void* userdata, const char* const* list, int) {
    FolderPick* pick = (FolderPick*)userdata;
    if (list != NULL && list[0] != NULL) {
        pick->path = list[0];
    }
    pick->done = true;
}

// A folder that is, or holds, the install: what the player chose, or its parent when they chose Assets itself.
static bool FindAssetsRoot(std::string* folder) {
    while (folder->size() > 1 && folder->back() == '/') {
        folder->pop_back();
    }
    if (HasAssets(*folder)) {
        return true;
    }
    size_t slash = folder->find_last_of('/');
    if (slash != std::string::npos && folder->substr(slash + 1) == "Assets" && slash > 0 &&
        HasAssets(folder->substr(0, slash))) {
        *folder = folder->substr(0, slash);
        return true;
    }
    return false;
}

// Enters the game folder; false (with a message shown) when there is none and the player gave none.
static bool EnterGameFolder() {
    const char* given = getenv("PIRATES_GAME_DIR");
    char current[4096];
    if ((given != NULL && given[0] != '\0') || (getcwd(current, sizeof(current)) != NULL && HasAssets(current))) {
        return true;  // development: the folder is already the current directory
    }
    std::string config = MacConfigPath();
    std::string folder = ReadConfiguredGameFolder(config);
    if (!folder.empty() && FindAssetsRoot(&folder) && chdir(folder.c_str()) == 0) {
        return true;
    }
    for (;;) {
        FolderPick pick = {false, ""};
        SDL_ShowOpenFolderDialog(OnFolderPicked, &pick, NULL, folder.empty() ? NULL : folder.c_str(), false);
        while (!pick.done) {
            SDL_PumpEvents();
            SDL_Delay(10);
        }
        if (pick.path.empty()) {
            return false;  // cancelled
        }
        std::string chosen = pick.path;
        if (FindAssetsRoot(&chosen) && chdir(chosen.c_str()) == 0) {
            SaveConfiguredGameFolder(config, chosen);
            return true;
        }
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Sid Meier's Pirates!",
                                 "That folder does not hold Assets/Pak0.FPK. Choose the folder of an installed "
                                 "Sid Meier's Pirates! (the one with Pirates!.exe and Assets).",
                                 NULL);
    }
}

#endif

int main(int argc, char** argv) {
#if defined(__linux__) && defined(__x86_64__) && !defined(__ANDROID__)
    CpuCheckAnchor();
#endif
    static const int s_crashSignals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT
#ifdef __APPLE__
                                         // macOS's allocator reports a corrupted heap with a trap
                                         , SIGTRAP
#endif
    };
    // sigaction with SA_SIGINFO, not signal(): the handler needs the siginfo and the register context. (On Android
    // signal()-installed handlers never ran; libsigchain reverted to SIG_DFL before reaching them.)
    struct sigaction crashAction;
    memset(&crashAction, 0, sizeof(crashAction));
    crashAction.sa_sigaction = CrashSignal;
    crashAction.sa_flags = SA_SIGINFO;
    sigemptyset(&crashAction.sa_mask);
    for (int signal : s_crashSignals) {
        sigaction(signal, &crashAction, NULL);
    }

    // A relative /script= is the launch folder's, not the game folder's (entered below): make it absolute first.
    static std::string s_scriptArgument;
    for (int i = 1; i < argc; ++i) {
        char launch[4096];
        if (strncmp(argv[i], "/script=", 8) == 0 && argv[i][8] != '/' && argv[i][8] != '\0' &&
            getcwd(launch, sizeof(launch)) != NULL) {
            s_scriptArgument = std::string("/script=") + launch + "/" + (argv[i] + 8);
            argv[i] = (char*)s_scriptArgument.c_str();
        }
    }

#ifdef __APPLE__
    // /headlesstest /seed=N: a simulated clock, the game's RNG seeded from N (kernel.cpp), for pictures that repeat.
    {
        bool headless = false;
        const char* seed = NULL;
        for (int i = 1; i < argc; ++i) {
            headless |= strcmp(argv[i], "/headlesstest") == 0;
            if (strncmp(argv[i], "/seed=", 6) == 0) {
                seed = argv[i] + 6;
            }
        }
        if (headless && seed != NULL) {
            SimClockStart((unsigned)strtoul(seed, NULL, 0));
        }
    }
#endif

    const char* folder = getenv("PIRATES_GAME_DIR");
    if (folder != NULL && folder[0] != '\0' && chdir(folder) != 0) {
        fprintf(stderr, "pirates64: cannot enter PIRATES_GAME_DIR %s\n", folder);
        return 1;
    }
    char current[4096];
    if (getcwd(current, sizeof(current)) == NULL) {
        return 1;
    }
    g_gameFolder = current;

#ifndef __APPLE__
    // DXVK is told which of its window systems to use; the HWND it gets is the SDL window.
    setenv("DXVK_WSI_DRIVER", "SDL3", 0);
#endif
#ifndef __APPLE__
    // Wayland with display scaling: sizes in points by default; the game's sizes (Config.ini, the options list, the
    // desktop mode) are pixels throughout. With this SDL measures windows and display modes in pixels.
    SDL_SetHint(SDL_HINT_VIDEO_WAYLAND_SCALE_TO_DISPLAY, "1");
#endif
    // Direct3D draws into the window and the game reads controllers with SDL: one SDL for both.
    SDL_SetAppMetadata("Sid Meier's Pirates!", PIRATES_BUILD_ID, "pirates64");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        fprintf(stderr, "pirates64: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

#ifdef __APPLE__
    if (!EnterGameFolder()) {
        SDL_Quit();
        return 1;
    }
    if (getcwd(current, sizeof(current)) == NULL) {
        return 1;
    }
    g_gameFolder = current;
#endif

    static std::string s_exePath;
    s_exePath = WindowsPath(g_gameFolder) + "\\pirates64.exe";
    static char* s_argv[2] = {NULL, NULL};
    s_argv[0] = (char*)s_exePath.c_str();
    __argv = s_argv;
    __argc = 1;
    SetCommandLine(argc, argv);
    std::string arguments;
    for (int i = 1; i < argc; ++i) {
        arguments += i > 1 ? " " : "";
        arguments += argv[i];
    }
    int result = WinMain((HINSTANCE)GetModuleHandleA(NULL), NULL, (LPSTR)arguments.c_str(), SW_SHOWNORMAL);
    SdlShutdown();
    SDL_Quit();
    return result;
}

#ifdef PIRATES_ANDROID
// The Android host's entry: the APK's SDLActivity (SDL3's Java class, compiled into the APK's dex) dlsym's
// "SDL_main" from the loaded library and hands it to SDL_RunApp (SDL_android.c). SDL3 is linked statically
// into this library, so this is the library's JNI_OnLoad too — loading it registers SDLActivity's native
// methods before the Java side calls any of them.
//
// The APK bundles no game data: android/apk/deploy.sh pushes an installed game's folder into the app's
// internal files directory — /data/data/<package>/files, which is what SDL_GetAndroidInternalStoragePath()
// returns (SDL's C wrapper over Context.getFilesDir()). On Android SDL resolves every relative path against
// that directory (SDL_SYS_GetPathInfo's Android branch, which the shim's GetFileAttributesA and SDL_IOFromFile
// go through), while the shim's fopen resolves them against the current directory; the game folder has to be
// that same directory for the two schemes to agree, and main() enters it as PIRATES_GAME_DIR. Without data
// there, main() runs on and WinMain's own check says so. HOME is unset in an app process, so the saved games
// go to PIRATES64_DOCUMENTS (misc.cpp's SHGetSpecialFolderPathA) — set to the game folder below — rather than
// a "."-relative guess.
extern "C" __attribute__((visibility("default"))) int SDL_main(int argc, char** argv) {
    // The game's main thread is this one: SDL calls SDL_main on it, and WinMain and the whole game loop run here.
    // g_mainThreadId's static initializer (game/GameGlobals.cpp) ran when this library was loaded, which on Android
    // is the host's loading thread, not this one — so the SceneModel guards that compare GetCurrentThreadId() with
    // g_mainThreadId would never match, and a model still loading in the background (m_pRoot not built yet) would be
    // walked and crash on its NULL root. Re-establish it here, on the thread that actually runs the game.
    g_mainThreadId = GetCurrentThreadId();
    const char* internal = SDL_GetAndroidInternalStoragePath();
    std::string dir = internal != NULL ? internal : "/data/data/com.pirates.ultimate";
    if (getenv("PIRATES_GAME_DIR") == NULL) {
        if (access((dir + "/Assets/Pak0.FPK").c_str(), F_OK) == 0) {
            setenv("PIRATES_GAME_DIR", dir.c_str(), 0);
            // Documents = the game folder itself, so saved games land in <folder>/My Games (misc.cpp). HOME and
            // XDG_DATA_HOME are unset in an app process, so without this the fallback would be a "."-relative guess.
            setenv("PIRATES64_DOCUMENTS", dir.c_str(), 0);
        }
    }
    // Diagnostics: a "trace" file in the game folder turns the d3d9gles draw trace on without a rebuild ("am start"
    // cannot pass environment variables), and the trace also goes to a log file beside it, which adb can pull whole.
    if (access((dir + "/trace").c_str(), F_OK) == 0) {
        setenv("PIRATES_D3D9GLES_TRACE", "draws", 0);
        setenv("PIRATES_D3D9GLES_LOG", (dir + "/d3d9gles.log").c_str(), 0);
        setenv("PIRATES_D3D9GLES_DUMP", (dir + "/d3d9dump").c_str(), 0);
    }
    // A "dbg" file in the game folder whose text is a number selects a d3d9gles diagnostic override for the
    // fixed-function pixel stage (see ff_glsl.h): 1 clip position, 2 constant, 3 raw stage-0 sample, 4 vertex colour.
    if (access((dir + "/dbg").c_str(), F_OK) == 0) {
        if (FILE* mode = fopen((dir + "/dbg").c_str(), "r")) {
            char text[16] = {0};
            if (fgets(text, sizeof(text), mode) != nullptr) {
                setenv("PIRATES_D3D9GLES_DBG", text, 0);
            }
            fclose(mode);
        }
    }
    // A "buftrace" file in the game folder turns the d3d9gles buffer census on (per-window lock/upload counts per
    // buffer, the KB the uploads move): which buffers the fight's 80-100 uploads/frame are, and whether their locks
    // are whole-buffer rewrites or partial ones.
    if (access((dir + "/buftrace").c_str(), F_OK) == 0) {
        setenv("PIRATES_D3D9GLES_BUFTRACE", "1", 0);
    }
    return main(argc, argv);
}
#endif
