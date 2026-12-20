#include "log.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#ifdef PIRATES_ANDROID
#include <android/log.h>
#endif

namespace d3d9gles {

namespace {

std::mutex s_lock;
FILE* s_file = nullptr;
bool s_fileTried = false;
std::map<std::string, unsigned long> s_unimplemented;
std::map<std::string, unsigned long> s_used;
std::map<std::string, unsigned long> s_events;

FILE* LogFile() {
    if (!s_fileTried) {
        s_fileTried = true;
        std::string path;
        if (const char* chosen = getenv("PIRATES_D3D9GLES_LOG")) {
            path = chosen;
        } else if (const char* home = getenv("HOME")) {
            std::string folder = std::string(home) + "/Library/Logs/pirates64";
            std::string make = "mkdir -p '" + folder + "'";
            if (system(make.c_str()) == 0) {
                path = folder + "/d3d9gles.log";
            }
        }
        if (!path.empty()) {
            s_file = fopen(path.c_str(), "w");
        }
    }
    return s_file;
}

void Write(const char* text) {
    fprintf(stderr, "d3d9gles: %s\n", text);
#ifdef PIRATES_ANDROID
    // An APK's stderr goes nowhere; logcat is where a device's log is. HOME is unset on Android, so LogFile()
    // finds no path there unless PIRATES_D3D9GLES_LOG says one.
    __android_log_print(ANDROID_LOG_INFO, "d3d9gles", "%s", text);
#endif
    if (FILE* file = LogFile()) {
        fprintf(file, "%s\n", text);
        fflush(file);
    }
}

}  // namespace

void Log(const char* format, ...) {
    char text[1024];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    std::lock_guard<std::mutex> guard(s_lock);
    Write(text);
}

void Unimplemented(const char* what) {
    std::lock_guard<std::mutex> guard(s_lock);
    unsigned long& count = s_unimplemented[what];
    if (count++ == 0) {
        Write((std::string("not implemented: ") + what).c_str());
    }
}

bool FeatureCensus() {
    static const bool census = getenv("PIRATES_D3D9GLES_FEATURES") != nullptr;
    return census;
}

void Used(const char* format, ...) {
    char text[160];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    std::lock_guard<std::mutex> guard(s_lock);
    s_used[text]++;
}

bool Trace() {
    static const bool trace = getenv("PIRATES_D3D9GLES_TRACE") != nullptr;
    return trace;
}

bool TraceDraws() {
    static const bool draws = [] {
        const char* value = getenv("PIRATES_D3D9GLES_TRACE");
        return value != nullptr && strcmp(value, "draws") == 0;
    }();
    return draws;
}

void TraceEvent(const char* format, ...) {
    if (!Trace()) {
        return;
    }
    char text[256];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    std::lock_guard<std::mutex> guard(s_lock);
    if (s_events[text]++ == 0) {
        Write((std::string("trace: ") + text).c_str());
    }
}

void DumpUnimplemented() {
    std::lock_guard<std::mutex> guard(s_lock);
    if (!s_used.empty()) {
        Write("fixed-function features used, with draws:");
        for (const auto& entry : s_used) {
            char text[256];
            snprintf(text, sizeof(text), "  %10lu  %s", entry.second, entry.first.c_str());
            Write(text);
        }
    }
    if (!s_events.empty()) {
        Write("trace events, with counts:");
        for (const auto& entry : s_events) {
            char text[320];
            snprintf(text, sizeof(text), "  %10lu  %s", entry.second, entry.first.c_str());
            Write(text);
        }
    }
    std::vector<std::pair<unsigned long, std::string>> rows;
    for (const auto& entry : s_unimplemented) {
        rows.emplace_back(entry.second, entry.first);
    }
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    Write("not implemented, with calls:");
    for (const auto& row : rows) {
        char text[256];
        snprintf(text, sizeof(text), "  %10lu  %s", row.first, row.second.c_str());
        Write(text);
    }
}

}  // namespace d3d9gles
