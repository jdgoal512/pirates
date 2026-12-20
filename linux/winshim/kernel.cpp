// kernel32: files, time, threads and what they wait on, as far as the game and the engine call it, on SDL3.
// What SDL has no call for stays on POSIX, each with a note where it is: cutting a file's length, creating a file
// only if it is not there, mapping a file into memory, the lock file behind a named mutex and the current directory.
// Nothing here needs SDL_Init: global objects of the game and the engine come here before main.
#include <SDL3/SDL.h>

#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(PIRATES_MACOS)
#include <crt_externs.h>
#endif
#ifdef __ANDROID__
#include <android/log.h>
#endif

#include <string>
#include <vector>

#include "winshim.h"

// ---- Handles
// A HANDLE is a pointer to one of these. Everything that can be waited on shares one lock and one condition: the
// game waits on a handful of events and threads, a few times a frame.

enum HandleKind { HANDLE_File, HANDLE_Mapping, HANDLE_Event, HANDLE_Mutex, HANDLE_Semaphore, HANDLE_Thread,
                  HANDLE_Timer, HANDLE_Find };

struct HandleObject {
    HandleKind kind;
    explicit HandleObject(HandleKind k) : kind(k) {}
    virtual ~HandleObject() {}
};

namespace {

struct WaitState {
    SDL_Mutex* lock;
    SDL_Condition* changed;
};

// Made at the first use, which can be in a constructor of a global object.
WaitState& Waiting() {
    static WaitState s_state = {SDL_CreateMutex(), SDL_CreateCondition()};
    return s_state;
}

struct WaitLock {
    WaitLock() { SDL_LockMutex(Waiting().lock); }
    ~WaitLock() { SDL_UnlockMutex(Waiting().lock); }
};

void WakeWaiters() {
    SDL_BroadcastCondition(Waiting().changed);
}

}  // namespace

struct FileObject : HandleObject {
    SDL_IOStream* stream;
    std::string path;  // SDL asks for times by name
    // SDL's file is the C library's: between a write and a read of one stream there must be a seek.
    enum { DID_Nothing, DID_Read, DID_Write } last;
    FileObject() : HandleObject(HANDLE_File), stream(NULL), last(DID_Nothing) {}
};

struct MappingObject : HandleObject {
    int fd;
    MappingObject() : HandleObject(HANDLE_Mapping), fd(-1) {}
};

struct EventObject : HandleObject {
    bool manual;
    bool signaled;
    EventObject() : HandleObject(HANDLE_Event), manual(false), signaled(false) {}
};

struct MutexObject : HandleObject {
    SDL_ThreadID owner;
    int count;
    MutexObject() : HandleObject(HANDLE_Mutex), owner(0), count(0) {}
};

struct SemaphoreObject : HandleObject {
    int count;
    int maximum;
    SemaphoreObject() : HandleObject(HANDLE_Semaphore), count(0), maximum(0) {}
};

struct ThreadObject : HandleObject {
    LPTHREAD_START_ROUTINE start;
    void* argument;
    DWORD id;
    DWORD exitCode;
    bool finished;
    int suspendCount;
    int priority;
    SDL_AtomicInt references;  // the handle and the running thread
    ThreadObject() : HandleObject(HANDLE_Thread), start(NULL), argument(NULL), id(0), exitCode(STILL_ACTIVE),
                     finished(false), suspendCount(0), priority(THREAD_PRIORITY_NORMAL) {
        SDL_SetAtomicInt(&references, 2);
    }
};

struct TimerObject : HandleObject {
    Uint64 due;  // on RealNanosecondsNow's clock
    bool set;
    TimerObject() : HandleObject(HANDLE_Timer), due(0), set(false) {}
};

struct FindObject : HandleObject {
    std::string directory;
    std::vector<std::string> names;
    size_t next;
    FindObject() : HandleObject(HANDLE_Find), next(0) {}
};

static HandleObject* ObjectOf(HANDLE handle) {
    if (handle == NULL || handle == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    return (HandleObject*)handle;
}

template <class T> static T* ObjectOf(HANDLE handle, HandleKind kind) {
    HandleObject* object = ObjectOf(handle);
    return object != NULL && object->kind == kind ? (T*)object : NULL;
}

static thread_local DWORD t_lastError;

DWORD WINAPI GetLastError(void) {
    return t_lastError;
}

void WINAPI SetLastError(DWORD error) {
    t_lastError = error;
}

// ---- Files

static bool PathExists(const std::string& path) {
    return SDL_GetPathInfo(path.c_str(), NULL);
}

static std::string ParentOf(const std::string& path) {
    size_t slash = path.rfind('/');
    return slash == std::string::npos ? "." : slash == 0 ? "/" : path.substr(0, slash);
}

// SDL says in words why a file could not be made; the code the game may look at is worked out from what is there.
static DWORD ErrorOfCreating(const std::string& path) {
    return PathExists(path) ? ERROR_FILE_EXISTS : PathExists(ParentOf(path)) ? ERROR_ACCESS_DENIED : ERROR_PATH_NOT_FOUND;
}

// POSIX: SDL has no "create, unless it is there" (CREATE_NEW, GetTempFileName).
static bool CreateExclusively(const std::string& path) {
    int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0) {
        return false;
    }
    close(fd);
    return true;
}

// POSIX: the descriptor under SDL's stream, for the two things SDL cannot do with a file (its length, mapping it).
static int DescriptorOf(FileObject* file) {
    SDL_FlushIO(file->stream);
    return (int)SDL_GetNumberProperty(SDL_GetIOProperties(file->stream), SDL_PROP_IOSTREAM_FILE_DESCRIPTOR_NUMBER, -1);
}

static FILETIME FileTimeOf(SDL_Time time) {
    Uint32 low;
    Uint32 high;
    SDL_TimeToWindows(time, &low, &high);
    FILETIME result;
    result.dwLowDateTime = low;
    result.dwHighDateTime = high;
    return result;
}

static long long TicksOf(const FILETIME* time) {
    return ((long long)time->dwHighDateTime << 32) | time->dwLowDateTime;
}

HANDLE WINAPI CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES, DWORD disposition, DWORD flags,
                          HANDLE) {
    std::string path = UnixPath(name);
    SDL_PathInfo info;
    bool exists = SDL_GetPathInfo(path.c_str(), &info);
    if (exists && info.type == SDL_PATHTYPE_DIRECTORY) {
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    // An existing file is opened "r+b" for writing (it keeps its contents), a new or emptied one "w+b".
    const char* mode = (access & GENERIC_WRITE) != 0 ? "r+b" : "rb";
    switch (disposition) {
    case CREATE_NEW:
        if (!CreateExclusively(path)) {
            SetLastError(ErrorOfCreating(path));
            return INVALID_HANDLE_VALUE;
        }
        mode = "r+b";
        break;
    case CREATE_ALWAYS:
        mode = "w+b";
        break;
    case OPEN_ALWAYS:
        mode = exists ? "r+b" : "w+b";
        break;
    case TRUNCATE_EXISTING:
        mode = "w+b";
        // fall through
    default:
        if (!exists) {
            SetLastError(PathExists(ParentOf(path)) ? ERROR_FILE_NOT_FOUND : ERROR_PATH_NOT_FOUND);
            return INVALID_HANDLE_VALUE;
        }
        break;
    }
    SDL_IOStream* stream = SDL_IOFromFile(path.c_str(), mode);
    if (stream == NULL) {
        SetLastError(exists || PathExists(ParentOf(path)) ? ERROR_ACCESS_DENIED : ERROR_PATH_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    if ((flags & FILE_FLAG_DELETE_ON_CLOSE) != 0) {
        // The name goes now; the open file lives until it is closed.
        SDL_RemovePath(path.c_str());
    }
    FileObject* file = new FileObject;
    file->stream = stream;
    file->path = path;
    SetLastError(ERROR_SUCCESS);
    return (HANDLE)file;
}

BOOL WINAPI ReadFile(HANDLE handle, LPVOID buffer, DWORD count, LPDWORD read, LPOVERLAPPED) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    if (read != NULL) {
        *read = 0;
    }
    if (file == NULL) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (file->last == FileObject::DID_Write) {
        SDL_SeekIO(file->stream, 0, SDL_IO_SEEK_CUR);
    }
    file->last = FileObject::DID_Read;
    size_t total = 0;
    while (total < count) {
        size_t got = SDL_ReadIO(file->stream, (char*)buffer + total, count - total);
        if (got == 0) {
            break;
        }
        total += got;
    }
    if (total < count && SDL_GetIOStatus(file->stream) == SDL_IO_STATUS_ERROR) {
        SetLastError(ERROR_READ_FAULT);
        return FALSE;
    }
    if (read != NULL) {
        *read = (DWORD)total;
    }
    return TRUE;
}

BOOL WINAPI WriteFile(HANDLE handle, LPCVOID buffer, DWORD count, LPDWORD written, LPOVERLAPPED) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    if (written != NULL) {
        *written = 0;
    }
    if (file == NULL) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (file->last == FileObject::DID_Read) {
        SDL_SeekIO(file->stream, 0, SDL_IO_SEEK_CUR);
    }
    file->last = FileObject::DID_Write;
    size_t put = SDL_WriteIO(file->stream, buffer, count);
    if (written != NULL) {
        *written = (DWORD)put;
    }
    if (put < count) {
        SetLastError(ERROR_WRITE_FAULT);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI SetFilePointerEx(HANDLE handle, LARGE_INTEGER distance, PLARGE_INTEGER newPosition, DWORD method) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    if (file == NULL) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    Sint64 position = SDL_SeekIO(file->stream, distance.QuadPart,
                                 method == FILE_BEGIN ? SDL_IO_SEEK_SET
                                 : method == FILE_CURRENT ? SDL_IO_SEEK_CUR : SDL_IO_SEEK_END);
    if (position < 0) {
        SetLastError(ERROR_NEGATIVE_SEEK);
        return FALSE;
    }
    file->last = FileObject::DID_Nothing;
    if (newPosition != NULL) {
        newPosition->QuadPart = position;
    }
    return TRUE;
}

DWORD WINAPI SetFilePointer(HANDLE handle, LONG distance, LPLONG distanceHigh, DWORD method) {
    LARGE_INTEGER wide;
    wide.QuadPart = distanceHigh != NULL ? (((long long)*distanceHigh << 32) | (DWORD)distance) : (long long)distance;
    LARGE_INTEGER position;
    if (!SetFilePointerEx(handle, wide, &position, method)) {
        return INVALID_SET_FILE_POINTER;
    }
    if (distanceHigh != NULL) {
        *distanceHigh = (LONG)(position.QuadPart >> 32);
    }
    SetLastError(ERROR_SUCCESS);
    return (DWORD)position.QuadPart;
}

DWORD WINAPI GetFileSize(HANDLE handle, LPDWORD sizeHigh) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    Sint64 size = file != NULL ? SDL_GetIOSize(file->stream) : -1;
    if (size < 0) {
        SetLastError(ERROR_INVALID_HANDLE);
        return INVALID_FILE_SIZE;
    }
    file->last = FileObject::DID_Nothing;  // SDL seeks to the end and back to measure
    if (sizeHigh != NULL) {
        *sizeHigh = (DWORD)((unsigned long long)size >> 32);
    }
    SetLastError(ERROR_SUCCESS);
    return (DWORD)size;
}

// POSIX: SDL cannot cut or extend a file.
BOOL WINAPI SetEndOfFile(HANDLE handle) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    if (file == NULL) {
        return FALSE;
    }
    Sint64 position = SDL_TellIO(file->stream);
    return position >= 0 && ftruncate(DescriptorOf(file), position) == 0;
}

BOOL WINAPI FlushFileBuffers(HANDLE handle) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    return file != NULL && SDL_FlushIO(file->stream);
}

BOOL WINAPI GetFileTime(HANDLE handle, LPFILETIME creation, LPFILETIME access, LPFILETIME write) {
    FileObject* file = ObjectOf<FileObject>(handle, HANDLE_File);
    SDL_PathInfo info = {};
    bool ok = file != NULL && SDL_GetPathInfo(file->path.c_str(), &info);
    FILETIME zero = {0, 0};
    if (creation != NULL) {
        *creation = ok ? FileTimeOf(info.create_time) : zero;
    }
    if (access != NULL) {
        *access = ok ? FileTimeOf(info.access_time) : zero;
    }
    if (write != NULL) {
        *write = ok ? FileTimeOf(info.modify_time) : zero;
    }
    if (!ok) {
        SetLastError(ERROR_INVALID_HANDLE);
    }
    return ok;
}

LONG WINAPI CompareFileTime(const FILETIME* a, const FILETIME* b) {
    long long left = TicksOf(a);
    long long right = TicksOf(b);
    return left < right ? -1 : left > right ? 1 : 0;
}

static void SystemTimeOf(SDL_Time time, bool local, LPSYSTEMTIME out) {
    SDL_DateTime parts = {};
    SDL_TimeToDateTime(time, &parts, local);
    out->wYear = (WORD)parts.year;
    out->wMonth = (WORD)parts.month;
    out->wDayOfWeek = (WORD)parts.day_of_week;
    out->wDay = (WORD)parts.day;
    out->wHour = (WORD)parts.hour;
    out->wMinute = (WORD)parts.minute;
    out->wSecond = (WORD)parts.second;
    out->wMilliseconds = (WORD)(parts.nanosecond / 1000000);
}

BOOL WINAPI FileTimeToSystemTime(const FILETIME* fileTime, LPSYSTEMTIME systemTime) {
    SystemTimeOf(SDL_TimeFromWindows(fileTime->dwLowDateTime, fileTime->dwHighDateTime), false, systemTime);
    return TRUE;
}

BOOL WINAPI FileTimeToLocalFileTime(const FILETIME* utc, LPFILETIME local) {
    SDL_DateTime parts = {};
    SDL_TimeToDateTime(SDL_TimeFromWindows(utc->dwLowDateTime, utc->dwHighDateTime), &parts, true);
    long long ticks = TicksOf(utc) + (long long)parts.utc_offset * 10000000LL;
    local->dwLowDateTime = (DWORD)ticks;
    local->dwHighDateTime = (DWORD)(ticks >> 32);
    return TRUE;
}

void WINAPI GetSystemTime(LPSYSTEMTIME out) {
    SDL_Time now = 0;
    SDL_GetCurrentTime(&now);
    SystemTimeOf(now, false, out);
}

void WINAPI GetLocalTime(LPSYSTEMTIME out) {
    SDL_Time now = 0;
    SDL_GetCurrentTime(&now);
    SystemTimeOf(now, true, out);
}

// The saved game list shows these; with no format Windows gives the user's short date and time, here always these.
int WINAPI GetDateFormatA(LCID, DWORD, const SYSTEMTIME* time, LPCSTR, LPSTR out, int size) {
    SYSTEMTIME now;
    if (time == NULL) {
        GetLocalTime(&now);
        time = &now;
    }
    char text[64];
    snprintf(text, sizeof(text), "%04d-%02d-%02d", time->wYear, time->wMonth, time->wDay);
    if (size == 0) {
        return (int)strlen(text) + 1;
    }
    snprintf(out, (size_t)size, "%s", text);
    return (int)strlen(out) + 1;
}

int WINAPI GetTimeFormatA(LCID, DWORD flags, const SYSTEMTIME* time, LPCSTR, LPSTR out, int size) {
    SYSTEMTIME now;
    if (time == NULL) {
        GetLocalTime(&now);
        time = &now;
    }
    char text[64];
    if ((flags & TIME_NOSECONDS) != 0) {
        snprintf(text, sizeof(text), "%02d:%02d", time->wHour, time->wMinute);
    } else {
        snprintf(text, sizeof(text), "%02d:%02d:%02d", time->wHour, time->wMinute, time->wSecond);
    }
    if (size == 0) {
        return (int)strlen(text) + 1;
    }
    snprintf(out, (size_t)size, "%s", text);
    return (int)strlen(out) + 1;
}

DWORD WINAPI GetFileAttributesA(LPCSTR name) {
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(UnixPath(name).c_str(), &info)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_FILE_ATTRIBUTES;
    }
    return info.type == SDL_PATHTYPE_DIRECTORY ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}

BOOL WINAPI CreateDirectoryA(LPCSTR name, LPSECURITY_ATTRIBUTES) {
    std::string path = UnixPath(name);
    while (path.size() > 1 && path.back() == '/') {
        path.pop_back();
    }
    // SDL makes the parents too and is content with a directory that is there: Windows is neither.
    if (PathExists(path)) {
        SetLastError(ERROR_ALREADY_EXISTS);
        return FALSE;
    }
    if (!PathExists(ParentOf(path))) {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return FALSE;
    }
    if (!SDL_CreateDirectory(path.c_str())) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI DeleteFileA(LPCSTR name) {
    std::string path = UnixPath(name);
    SDL_PathInfo info;
    // SDL removes directories as well, and a name that is not there is no error to it.
    if (!SDL_GetPathInfo(path.c_str(), &info)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    if (info.type == SDL_PATHTYPE_DIRECTORY || !SDL_RemovePath(path.c_str())) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return TRUE;
}

// SDL_CopyFile has no progress to report and nothing to stop it: the copy with either is made in pieces here.
BOOL WINAPI CopyFileExA(LPCSTR from, LPCSTR to, LPPROGRESS_ROUTINE progress, LPVOID context, LPBOOL cancel,
                        DWORD flags) {
    std::string source = UnixPath(from);
    std::string target = UnixPath(to);
    if (!PathExists(source)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    if ((flags & COPY_FILE_FAIL_IF_EXISTS) != 0 && PathExists(target)) {
        SetLastError(ERROR_FILE_EXISTS);
        return FALSE;
    }
    if (progress == NULL && cancel == NULL) {
        if (!SDL_CopyFile(source.c_str(), target.c_str())) {
            SetLastError(ERROR_ACCESS_DENIED);
            return FALSE;
        }
        return TRUE;
    }
    SDL_IOStream* in = SDL_IOFromFile(source.c_str(), "rb");
    SDL_IOStream* out = in != NULL ? SDL_IOFromFile(target.c_str(), "wb") : NULL;
    if (out == NULL) {
        if (in != NULL) {
            SDL_CloseIO(in);
        }
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    LARGE_INTEGER total;
    total.QuadPart = SDL_GetIOSize(in);
    LARGE_INTEGER done;
    done.QuadPart = 0;
    std::vector<char> buffer(1 << 20);
    bool ok = true;
    for (;;) {
        size_t got = SDL_ReadIO(in, buffer.data(), buffer.size());
        if (got == 0) {
            ok = SDL_GetIOStatus(in) != SDL_IO_STATUS_ERROR;
            break;
        }
        if (SDL_WriteIO(out, buffer.data(), got) != got) {
            ok = false;
            break;
        }
        done.QuadPart += (long long)got;
        if (progress != NULL) {
            DWORD answer = progress(total, done, total, done, 1, CALLBACK_CHUNK_FINISHED, NULL, NULL, context);
            if (answer == PROGRESS_CANCEL || answer == PROGRESS_STOP) {
                ok = false;
                break;
            }
        }
        if (cancel != NULL && *cancel) {
            ok = false;
            break;
        }
    }
    SDL_CloseIO(in);
    // The last of the data is written at the close.
    ok = SDL_CloseIO(out) && ok;
    if (!ok) {
        SDL_RemovePath(target.c_str());
        SetLastError(ERROR_REQUEST_ABORTED);
    }
    return ok;
}

BOOL WINAPI CopyFileA(LPCSTR from, LPCSTR to, BOOL failIfExists) {
    return CopyFileExA(from, to, NULL, NULL, NULL, failIfExists ? COPY_FILE_FAIL_IF_EXISTS : 0);
}

static bool NextFound(FindObject* find, LPWIN32_FIND_DATAA data) {
    while (find->next < find->names.size()) {
        const std::string& name = find->names[find->next++];
        SDL_PathInfo info;
        if (!SDL_GetPathInfo((find->directory + "/" + name).c_str(), &info)) {
            continue;
        }
        memset(data, 0, sizeof(*data));
        data->dwFileAttributes = info.type == SDL_PATHTYPE_DIRECTORY ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
        data->ftCreationTime = FileTimeOf(info.create_time);
        data->ftLastAccessTime = FileTimeOf(info.access_time);
        data->ftLastWriteTime = FileTimeOf(info.modify_time);
        data->nFileSizeHigh = (DWORD)(info.size >> 32);
        data->nFileSizeLow = (DWORD)info.size;
        snprintf(data->cFileName, sizeof(data->cFileName), "%s", name.c_str());
        return true;
    }
    return false;
}

HANDLE WINAPI FindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA data) {
    FindObject* find = new FindObject;
    if (!FindFiles(pattern, &find->directory, &find->names) || !NextFound(find, data)) {
        delete find;
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    return (HANDLE)find;
}

BOOL WINAPI FindNextFileA(HANDLE handle, LPWIN32_FIND_DATAA data) {
    FindObject* find = ObjectOf<FindObject>(handle, HANDLE_Find);
    if (find == NULL || !NextFound(find, data)) {
        SetLastError(ERROR_NO_MORE_FILES);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI FindClose(HANDLE handle) {
    FindObject* find = ObjectOf<FindObject>(handle, HANDLE_Find);
    if (find == NULL) {
        return FALSE;
    }
    delete find;
    return TRUE;
}

UINT WINAPI GetTempFileNameA(LPCSTR directory, LPCSTR prefix, UINT unique, LPSTR out) {
    for (int attempt = 0; attempt < 1000; ++attempt) {
        unsigned number = unique != 0 ? unique : (unsigned)SDL_rand(0xffff) + 1;
        snprintf(out, MAX_PATH, "%s\\%.3s%04X.tmp", directory, prefix, number);
        if (unique != 0 || CreateExclusively(UnixPath(out))) {
            return number;
        }
    }
    return 0;
}

DWORD WINAPI GetCurrentDirectoryA(DWORD size, LPSTR out) {
    char* current = SDL_GetCurrentDirectory();
    if (current == NULL) {
        return 0;
    }
    std::string unixPath = current;
    SDL_free(current);
    // SDL ends it with a separator; Windows does not, but for a drive's root.
    while (unixPath.size() > 1 && unixPath.back() == '/') {
        unixPath.pop_back();
    }
    std::string path = WindowsPath(unixPath);
    if (path.size() + 1 > size) {
        return (DWORD)path.size() + 1;
    }
    strcpy(out, path.c_str());
    return (DWORD)path.size();
}

// POSIX: SDL reads the current directory but cannot change it.
BOOL WINAPI SetCurrentDirectoryA(LPCSTR path) {
    if (chdir(UnixPath(path).c_str()) != 0) {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return FALSE;
    }
    return TRUE;
}

// POSIX: file mapping. The game maps its archives, a few hundred megabytes each, and reads them where they are;
// SDL could only read them whole into memory. The mapping holds its own descriptor, as it may outlive the file's
// handle.
HANDLE WINAPI CreateFileMappingA(HANDLE fileHandle, LPSECURITY_ATTRIBUTES, DWORD, DWORD, DWORD, LPCSTR) {
    FileObject* file = ObjectOf<FileObject>(fileHandle, HANDLE_File);
    int fd = file != NULL ? dup(DescriptorOf(file)) : -1;
    if (fd < 0) {
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }
    MappingObject* mapping = new MappingObject;
    mapping->fd = fd;
    return (HANDLE)mapping;
}

// The view's length has to be known again at UnmapViewOfFile, which only gets the address.
static SDL_SpinLock s_viewLock;
static std::vector<std::pair<void*, size_t>> s_views;

LPVOID WINAPI MapViewOfFile(HANDLE handle, DWORD access, DWORD offsetHigh, DWORD offsetLow, SIZE_T length) {
    MappingObject* mapping = ObjectOf<MappingObject>(handle, HANDLE_Mapping);
    struct stat info;
    if (mapping == NULL || fstat(mapping->fd, &info) != 0) {
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }
    off_t offset = (off_t)(((unsigned long long)offsetHigh << 32) | offsetLow);
    if (length == 0) {
        length = (size_t)(info.st_size - offset);
    }
    if (length == 0) {
        SetLastError(ERROR_MAPPED_ALIGNMENT);
        return NULL;
    }
    int protection = PROT_READ | ((access & (FILE_MAP_WRITE | FILE_MAP_COPY)) != 0 ? PROT_WRITE : 0);
    int flags = (access & FILE_MAP_COPY) != 0 || (access & FILE_MAP_WRITE) == 0 ? MAP_PRIVATE : MAP_SHARED;
    void* view = mmap(NULL, length, protection, flags, mapping->fd, offset);
    if (view == MAP_FAILED) {
        SetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    SDL_LockSpinlock(&s_viewLock);
    s_views.push_back(std::make_pair(view, length));
    SDL_UnlockSpinlock(&s_viewLock);
    return view;
}

BOOL WINAPI UnmapViewOfFile(LPCVOID address) {
    size_t length = 0;
    SDL_LockSpinlock(&s_viewLock);
    for (size_t i = 0; i < s_views.size(); ++i) {
        if (s_views[i].first == address) {
            length = s_views[i].second;
            s_views.erase(s_views.begin() + (long)i);
            break;
        }
    }
    SDL_UnlockSpinlock(&s_viewLock);
    return length != 0 && munmap((void*)address, length) == 0;
}

// ---- Time

#ifdef __APPLE__
// ---- The simulated clock (/headlesstest /seed=N), macOS only
//
// A scripted run that is to give the same pictures every time cannot read the machine's clock: the game seeds its RNG
// from it and runs its animation and simulation on the frames' lengths. With a simulated clock every time call
// (GetTickCount, timeGetTime, QueryPerformanceCounter, and so the game's own clocks) answers from a counter that
// stands still until the game's thread has finished a frame (SimClockFrame, from the headless harness's capture hook)
// and then moves on by one fixed step. Only the game's thread (the one that called SimClockStart) moves it; other
// threads (streaming, Miles) read the same value. A game's thread that reads the clock more than SIM_READS_PER_STEP
// times in one frame is waiting for the time to pass, and is given a step.
//
// The script's thread (HeadlessScript.cpp) runs on this clock too, in lockstep: SimClockFrame does not return until
// the script has done what is due at the new time and gone back to sleep, so a key press reaches the game's queue at
// the same frame every run. The script's thread is the only one that sleeps on the simulated clock.
static const long long SIM_STEP_NS = 1000000000LL / 60;
static const unsigned SIM_READS_PER_STEP = 100000;
static const int SIM_SETTLE_MS = 2000;  // a script thread stuck in something else gives the frame up after this
static bool s_simClock;
static long long s_simNanoseconds;  // moved by the game's thread only; read by all
static long long s_simBase;         // the seed's milliseconds: GetTickCount's origin, so srand(GetTickCount()) takes it
static SDL_ThreadID s_simThread;
static unsigned s_simReads;
static SDL_AtomicInt s_simScriptBusy;  // 1 while the script's thread runs; 0 asleep with s_simScriptWake in the future
static SDL_AtomicInt s_simScriptWake;  // in ms of the simulated clock
static bool s_simScript;
static unsigned s_simSeed;

static long long SimNow() {
    return __atomic_load_n(&s_simNanoseconds, __ATOMIC_ACQUIRE);
}

void SimClockStart(unsigned seed) {
    s_simClock = true;
    s_simThread = SDL_GetCurrentThreadID();
    s_simBase = (long long)seed * 1000000LL;
    s_simSeed = seed;
    PiratesSrand(seed);
}

bool SimClockEnabled() {
    return s_simClock;
}

static void SimClockAdvance(long long nanoseconds);

// The simulated clock for linux/bink (which does not see the shim's headers).
extern "C" bool PiratesSimClockNanoseconds(Uint64* nanoseconds) {
    if (!s_simClock) {
        return false;
    }
    // Counted as the game's other reads are: a movie that polls the clock without drawing is waiting for time to pass.
    if (SDL_GetCurrentThreadID() == s_simThread && ++s_simReads > SIM_READS_PER_STEP) {
        SimClockAdvance(SIM_STEP_NS);
    }
    *nanoseconds = (Uint64)SimNow();
    return true;
}

static void SimClockAdvance(long long nanoseconds) {
    s_simReads = 0;
    long long now = SimNow() + nanoseconds;
    __atomic_store_n(&s_simNanoseconds, now, __ATOMIC_RELEASE);
    if (!s_simScript) {
        return;
    }
    // Wake the script's thread if it is due, and wait for it to be asleep again.
    int ms = (int)(now / 1000000LL);
    if (SDL_GetAtomicInt(&s_simScriptBusy) == 0 && SDL_GetAtomicInt(&s_simScriptWake) <= ms) {
        SDL_CompareAndSwapAtomicInt(&s_simScriptBusy, 0, 1);
    }
    Uint64 begin = SDL_GetTicks();
    while (SDL_GetAtomicInt(&s_simScriptBusy) != 0 && SDL_GetTicks() - begin < SIM_SETTLE_MS) {
        SDL_DelayNS(50000);
    }
    if (SDL_GetAtomicInt(&s_simScriptBusy) != 0) {
        static bool s_logged;
        if (!s_logged) {
            s_logged = true;
            fprintf(stderr, "simclock: the script's thread did not settle in %d ms; the frame goes on without it\n", SIM_SETTLE_MS);
        }
    }
}

void SimClockFrame() {
    if (s_simClock) {
        SimClockAdvance(SIM_STEP_NS);
    }
}

// The script's thread: begins running, sleeps on the simulated clock, ends. Begin is called by the thread's creator,
// before CreateThread, so the lockstep is armed before the game's thread can run another frame.
void SimClockScriptBegin() {
    SDL_SetAtomicInt(&s_simScriptBusy, 1);
    SDL_SetAtomicInt(&s_simScriptWake, 0);
    s_simScript = true;
}

void SimClockScriptEnd() {
    SDL_SetAtomicInt(&s_simScriptWake, 0x7fffffff);
    SDL_SetAtomicInt(&s_simScriptBusy, 0);
}

unsigned SimClockScriptNow() {
    return (unsigned)(SimNow() / 1000000LL);
}

void SimClockScriptSleep(unsigned milliseconds) {
    int wake = (int)SimClockScriptNow() + (int)milliseconds;
    SDL_SetAtomicInt(&s_simScriptWake, wake);
    SDL_SetAtomicInt(&s_simScriptBusy, 0);
    // Only SimClockAdvance gives the thread back (busy 0 to 1, once the clock has reached the wake time), at the end of
    // a frame, so the next action never runs mid-frame, even when the wake time was already behind the clock.
    while (SDL_GetAtomicInt(&s_simScriptBusy) == 0) {
        SDL_DelayNS(100000);
    }
}

#endif  // __APPLE__

// The Microsoft C runtime's rand and srand (pirates_crt.h redirects the game's and the engine's calls here; the C library's
// are left alone for the libraries in the process). A state a thread, each starting at 1, 15 bits a draw (RAND_MAX is
// 0x7fff there too), so the draws of one thread do not depend on what another draws, as on Windows: the particle
// systems made on loading threads and the scene's random picks on the game's thread used to take turns from one stream.
static thread_local unsigned t_randState = 1;

extern "C" void PiratesSrand(unsigned seed) {
#ifdef __APPLE__
    // A simulated run's srand takes the run's seed and not the game's, which is a clock reading (Application.cpp seeds from
    // GetTickCount, the sailing's city shuffle from the elapsed time): how many steps the clock had made by then depends
    // on how many times the game's thread slept waiting for its window. (That includes srand(cityIndex): a simulated
    // run's towns all take the run's seed.)
    if (s_simClock && SDL_GetCurrentThreadID() == s_simThread) {
        seed = s_simSeed;
    }
#endif
    t_randState = seed;
}

extern "C" int PiratesRand(void) {
    t_randState = t_randState * 214013u + 2531011u;
    return (int)((t_randState >> 16) & 0x7fff);
}

// Nanoseconds since the first call, which never go back. Not SDL_GetTicksNS: that starts again at SDL_Quit, and
// the game's global objects are destroyed after it.
static Uint64 RealNanosecondsNow() {
    static const Uint64 s_frequency = SDL_GetPerformanceFrequency();
    static const Uint64 s_start = SDL_GetPerformanceCounter();
    Uint64 elapsed = SDL_GetPerformanceCounter() - s_start;
    return elapsed / s_frequency * SDL_NS_PER_SECOND + elapsed % s_frequency * SDL_NS_PER_SECOND / s_frequency;
}

// What the game's time calls answer: the machine's clock, or the simulated one. The waits' timeouts and the timers
// (WaitForMultipleObjects, SetWaitableTimer) stay on the machine's: a thread waiting a period must not wait for the game.
static Uint64 NanosecondsNow() {
#ifdef __APPLE__
    if (s_simClock) {
        if (SDL_GetCurrentThreadID() == s_simThread && ++s_simReads > SIM_READS_PER_STEP) {
            SimClockAdvance(SIM_STEP_NS);
        }
        return (Uint64)(SimNow() + s_simBase);
    }
#endif
    return RealNanosecondsNow();
}

static const Uint64 s_startTime = NanosecondsNow();

// Since the program started, plus a day: GetTickCount is since boot on Windows, and code that subtracts a few
// seconds from it at startup must not wrap.
static const Uint64 ONE_DAY = 86400ULL * SDL_NS_PER_SECOND;

DWORD WINAPI GetTickCount(void) {
    return (DWORD)SDL_NS_TO_MS(NanosecondsNow() + ONE_DAY);
}

extern "C" DWORD WINAPI timeGetTime(void) {
    return (DWORD)SDL_NS_TO_MS(NanosecondsNow() + ONE_DAY);
}

BOOL WINAPI QueryPerformanceFrequency(LARGE_INTEGER* frequency) {
    frequency->QuadPart = SDL_NS_PER_SECOND;
    return TRUE;
}

BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER* counter) {
    counter->QuadPart = (long long)(NanosecondsNow() + ONE_DAY);
    return TRUE;
}

void WINAPI Sleep(DWORD milliseconds) {
#ifdef __APPLE__
    if (s_simClock && milliseconds != 0 && SDL_GetCurrentThreadID() == s_simThread) {
        // The game's thread waiting for the time to pass (a key, with nothing drawn; or for another thread, which the
        // clock cannot tell from it): the next read of the clock finds a step gone by, as after SIM_READS_PER_STEP reads.
        s_simReads = SIM_READS_PER_STEP;
    }
#endif
    // Sleep(0) gives the rest of the time slice away; SDL's shortest sleep does as much.
    SDL_Delay(milliseconds);
}

DWORD WINAPI SleepEx(DWORD milliseconds, BOOL) {
    Sleep(milliseconds);
    return 0;
}

// ---- Threads

// Win32 thread ids are small numbers the game stores in DWORDs; SDL's are the system's 64-bit ones. These are
// handed out here.
static SDL_AtomicInt s_nextThreadId = {1000};
static thread_local DWORD t_threadId;
static thread_local ThreadObject* t_thread;

DWORD WINAPI GetCurrentThreadId(void) {
    if (t_threadId == 0) {
        t_threadId = (DWORD)SDL_AddAtomicInt(&s_nextThreadId, 1);
    }
    return t_threadId;
}

static void ReleaseThread(ThreadObject* thread) {
    if (SDL_AddAtomicInt(&thread->references, -1) == 1) {
        delete thread;
    }
}

// SDL has three steps, and only for the thread that asks.
static void ApplyPriority(int priority) {
    SDL_SetCurrentThreadPriority(priority < THREAD_PRIORITY_NORMAL ? SDL_THREAD_PRIORITY_LOW
                                 : priority > THREAD_PRIORITY_NORMAL ? SDL_THREAD_PRIORITY_HIGH
                                 : SDL_THREAD_PRIORITY_NORMAL);
}

// SDL has no call that ends a thread from inside its work: ExitThread throws this back to ThreadEntry.
struct ThreadExit {
    DWORD code;
};

static int SDLCALL ThreadEntry(void* parameter) {
    ThreadObject* thread = (ThreadObject*)parameter;
    t_thread = thread;
    t_threadId = thread->id;
    int priority;
    {
        // Created suspended: wait for the first ResumeThread.
        WaitLock lock;
        while (thread->suspendCount > 0) {
            SDL_WaitCondition(Waiting().changed, Waiting().lock);
        }
        priority = thread->priority;
    }
    if (priority != THREAD_PRIORITY_NORMAL) {
        ApplyPriority(priority);
    }
    DWORD result;
    try {
        result = thread->start(thread->argument);
    } catch (const ThreadExit& exit) {
        result = exit.code;
    }
    {
        WaitLock lock;
        thread->exitCode = result;
        thread->finished = true;
    }
    WakeWaiters();
    ReleaseThread(thread);
    return 0;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES, SIZE_T stackSize, LPTHREAD_START_ROUTINE start, LPVOID argument,
                           DWORD flags, LPDWORD threadId) {
    ThreadObject* thread = new ThreadObject;
    thread->start = start;
    thread->argument = argument;
    thread->id = (DWORD)SDL_AddAtomicInt(&s_nextThreadId, 1);
    thread->suspendCount = (flags & CREATE_SUSPENDED) != 0 ? 1 : 0;
    DWORD id = thread->id;  // the thread may be over, and its object gone, before this returns
    SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetPointerProperty(properties, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void*)ThreadEntry);
    SDL_SetStringProperty(properties, SDL_PROP_THREAD_CREATE_NAME_STRING, "pirates64");
    SDL_SetPointerProperty(properties, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, thread);
    // The game's threads were sized for Windows' 1 MB default; the system's default here (8 MB) is at least that.
    if (stackSize > 8u * 1024 * 1024) {
        SDL_SetNumberProperty(properties, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, (Sint64)stackSize);
    }
    SDL_Thread* created = SDL_CreateThreadWithProperties(properties);
    SDL_DestroyProperties(properties);
    if (created == NULL) {
        delete thread;
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    // Waiting for a thread is waiting for its ThreadObject; SDL's own handle is not needed again.
    SDL_DetachThread(created);
    if (threadId != NULL) {
        *threadId = id;
    }
    return (HANDLE)thread;
}

DWORD WINAPI ResumeThread(HANDLE handle) {
    ThreadObject* thread = ObjectOf<ThreadObject>(handle, HANDLE_Thread);
    if (thread == NULL) {
        return (DWORD)-1;
    }
    int previous;
    {
        WaitLock lock;
        previous = thread->suspendCount;
        if (previous > 0) {
            thread->suspendCount = previous - 1;
        }
    }
    WakeWaiters();
    return (DWORD)previous;
}

// A thread can be held before it starts (CREATE_SUSPENDED) and can stop itself here until another resumes it (the
// engine's background loader pauses that way). Stopping another thread that is running is something SDL cannot do
// and nothing in the game asks for (the engine's BackgroundLoadPause has no caller; the Windows crash reporter
// that suspends the main thread is not built here): only the count moves.
DWORD WINAPI SuspendThread(HANDLE handle) {
    ThreadObject* thread = ObjectOf<ThreadObject>(handle, HANDLE_Thread);
    if (thread == NULL) {
        return (DWORD)-1;
    }
    WaitLock lock;
    int previous = thread->suspendCount++;
    while (thread == t_thread && thread->suspendCount > 0) {
        SDL_WaitCondition(Waiting().changed, Waiting().lock);
    }
    return (DWORD)previous;
}

void WINAPI ExitThread(DWORD code) {
    if (t_thread != NULL) {
        throw ThreadExit{code};
    }
    // Not a thread made by CreateThread (the main thread): nothing calls this there. It ends, the others go on.
    for (;;) {
        SDL_Delay(1000);
    }
}

BOOL WINAPI GetExitCodeThread(HANDLE handle, LPDWORD code) {
    ThreadObject* thread = ObjectOf<ThreadObject>(handle, HANDLE_Thread);
    if (thread == NULL) {
        return FALSE;
    }
    WaitLock lock;
    *code = thread->finished ? thread->exitCode : STILL_ACTIVE;
    return TRUE;
}

// Takes effect when the thread starts (the game and the engine create their threads suspended, set the priority,
// then resume) or at once for the calling thread; SDL cannot reach another thread that is already running.
BOOL WINAPI SetThreadPriority(HANDLE handle, int priority) {
    ThreadObject* thread = ObjectOf<ThreadObject>(handle, HANDLE_Thread);
    if (thread == NULL) {
        return FALSE;
    }
    {
        WaitLock lock;
        thread->priority = priority;
    }
    if (thread == t_thread) {
        ApplyPriority(priority);
    }
    return TRUE;
}

// ---- Events, mutexes, semaphores, timers

static HANDLE NewEvent(BOOL manual, BOOL initial) {
    EventObject* event = new EventObject;
    event->manual = manual != FALSE;
    event->signaled = initial != FALSE;
    return (HANDLE)event;
}

HANDLE WINAPI CreateEventA(LPSECURITY_ATTRIBUTES, BOOL manual, BOOL initial, LPCSTR) {
    return NewEvent(manual, initial);
}

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES, BOOL manual, BOOL initial, LPCWSTR) {
    return NewEvent(manual, initial);
}

BOOL WINAPI SetEvent(HANDLE handle) {
    EventObject* event = ObjectOf<EventObject>(handle, HANDLE_Event);
    if (event == NULL) {
        return FALSE;
    }
    {
        WaitLock lock;
        event->signaled = true;
    }
    WakeWaiters();
    return TRUE;
}

BOOL WINAPI ResetEvent(HANDLE handle) {
    EventObject* event = ObjectOf<EventObject>(handle, HANDLE_Event);
    if (event == NULL) {
        return FALSE;
    }
    WaitLock lock;
    event->signaled = false;
    return TRUE;
}

// A named mutex is how the game sees a second copy of itself (SingleInstance.cpp): the name is a lock file here.
// POSIX: SDL has no lock between processes.
HANDLE WINAPI CreateMutexA(LPSECURITY_ATTRIBUTES, BOOL owned, LPCSTR name) {
    MutexObject* mutex = new MutexObject;
    if (owned) {
        mutex->owner = SDL_GetCurrentThreadID();
        mutex->count = 1;
    }
    SetLastError(ERROR_SUCCESS);
    if (name != NULL) {
#if defined(PIRATES_MACOS)
        // No XDG_RUNTIME_DIR: the per-user temporary folder ($TMPDIR, /var/folders/..., private to the user).
        const char* runtime = getenv("TMPDIR");
        std::string path = std::string(runtime != NULL ? runtime : "/tmp");
        if (path.back() != '/') {
            path += '/';
        }
        path += "pirates64-";
#else
        const char* runtime = getenv("XDG_RUNTIME_DIR");
        std::string path = std::string(runtime != NULL ? runtime : "/tmp") + "/pirates64-";
#endif
        for (const char* c = name; *c != '\0'; ++c) {
            path += isalnum((unsigned char)*c) ? *c : '_';
        }
        path += ".lock";
        int fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (fd >= 0) {
            struct flock lock = {};
            lock.l_type = F_WRLCK;
            lock.l_whence = SEEK_SET;
            if (fcntl(fd, F_SETLK, &lock) != 0) {
                close(fd);
                SetLastError(ERROR_ALREADY_EXISTS);
            }
            // The descriptor stays open for the life of the process: that is the lock.
        }
    }
    return (HANDLE)mutex;
}

BOOL WINAPI ReleaseMutex(HANDLE handle) {
    MutexObject* mutex = ObjectOf<MutexObject>(handle, HANDLE_Mutex);
    if (mutex == NULL) {
        return FALSE;
    }
    {
        WaitLock lock;
        if (mutex->count == 0 || mutex->owner != SDL_GetCurrentThreadID()) {
            return FALSE;
        }
        --mutex->count;
    }
    WakeWaiters();
    return TRUE;
}

HANDLE WINAPI CreateSemaphoreA(LPSECURITY_ATTRIBUTES, LONG initial, LONG maximum, LPCSTR) {
    SemaphoreObject* semaphore = new SemaphoreObject;
    semaphore->count = initial;
    semaphore->maximum = maximum;
    return (HANDLE)semaphore;
}

BOOL WINAPI ReleaseSemaphore(HANDLE handle, LONG count, LPLONG previous) {
    SemaphoreObject* semaphore = ObjectOf<SemaphoreObject>(handle, HANDLE_Semaphore);
    if (semaphore == NULL) {
        return FALSE;
    }
    {
        WaitLock lock;
        if (semaphore->count + count > semaphore->maximum) {
            return FALSE;
        }
        if (previous != NULL) {
            *previous = semaphore->count;
        }
        semaphore->count += count;
    }
    WakeWaiters();
    return TRUE;
}

// The frame limiter's timer (FramePacing.cpp): set to a time from now, then waited for once.
HANDLE WINAPI CreateWaitableTimerExW(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD) {
    return (HANDLE) new TimerObject;
}

BOOL WINAPI SetWaitableTimer(HANDLE handle, const LARGE_INTEGER* dueTime, LONG, PTIMERAPCROUTINE, LPVOID, BOOL) {
    TimerObject* timer = ObjectOf<TimerObject>(handle, HANDLE_Timer);
    // Only relative times (negative, in 100 ns) are asked for.
    if (timer == NULL || dueTime->QuadPart > 0) {
        return FALSE;
    }
    Uint64 due = RealNanosecondsNow() + (Uint64)(-dueTime->QuadPart) * 100;
    WaitLock lock;
    timer->due = due;
    timer->set = true;
    return TRUE;
}

// Whether the object lets a waiter through now, taking what it takes (the wait lock held).
static bool TryAcquire(HandleObject* object) {
    switch (object->kind) {
    case HANDLE_Event: {
        EventObject* event = (EventObject*)object;
        if (!event->signaled) {
            return false;
        }
        if (!event->manual) {
            event->signaled = false;
        }
        return true;
    }
    case HANDLE_Mutex: {
        MutexObject* mutex = (MutexObject*)object;
        SDL_ThreadID self = SDL_GetCurrentThreadID();
        if (mutex->count > 0 && mutex->owner != self) {
            return false;
        }
        mutex->owner = self;
        ++mutex->count;
        return true;
    }
    case HANDLE_Semaphore: {
        SemaphoreObject* semaphore = (SemaphoreObject*)object;
        if (semaphore->count <= 0) {
            return false;
        }
        --semaphore->count;
        return true;
    }
    case HANDLE_Thread:
        return ((ThreadObject*)object)->finished;
    default:
        return false;
    }
}

DWORD WINAPI WaitForMultipleObjects(DWORD count, const HANDLE* handles, BOOL waitAll, DWORD milliseconds) {
    // A lone timer is a sleep to an absolute time: no need for the shared lock.
    if (count == 1) {
        TimerObject* timer = ObjectOf<TimerObject>(handles[0], HANDLE_Timer);
        if (timer != NULL) {
            Uint64 due;
            {
                WaitLock lock;
                if (!timer->set) {
                    return WAIT_TIMEOUT;
                }
                due = timer->due;
                timer->set = false;
            }
            Uint64 now = RealNanosecondsNow();
            if (due > now) {
                SDL_DelayPrecise(due - now);
            }
            return WAIT_OBJECT_0;
        }
    }
    Uint64 deadline = RealNanosecondsNow() + SDL_MS_TO_NS((Uint64)milliseconds);
    WaitLock lock;
    for (;;) {
        if (!waitAll) {
            for (DWORD i = 0; i < count; ++i) {
                HandleObject* object = ObjectOf(handles[i]);
                if (object != NULL && TryAcquire(object)) {
                    return WAIT_OBJECT_0 + i;
                }
            }
        } else {
            // All at once or none: the game only ever waits for one of several, so this is the simple form.
            bool all = true;
            for (DWORD i = 0; i < count && all; ++i) {
                HandleObject* object = ObjectOf(handles[i]);
                all = object != NULL && (object->kind == HANDLE_Thread ? ((ThreadObject*)object)->finished
                                         : object->kind == HANDLE_Event ? ((EventObject*)object)->signaled : false);
            }
            if (all) {
                for (DWORD i = 0; i < count; ++i) {
                    TryAcquire(ObjectOf(handles[i]));
                }
                return WAIT_OBJECT_0;
            }
        }
        // The state is looked at again after every wake, the one at the deadline included.
        if (milliseconds == INFINITE) {
            SDL_WaitCondition(Waiting().changed, Waiting().lock);
            continue;
        }
        Uint64 now = RealNanosecondsNow();
        if (now >= deadline) {
            return WAIT_TIMEOUT;
        }
        SDL_WaitConditionTimeout(Waiting().changed, Waiting().lock, (Sint32)SDL_NS_TO_MS(deadline - now) + 1);
    }
}

DWORD WINAPI WaitForSingleObject(HANDLE handle, DWORD milliseconds) {
    if (ObjectOf(handle) == NULL) {
        return WAIT_FAILED;
    }
    return WaitForMultipleObjects(1, &handle, FALSE, milliseconds);
}

BOOL WINAPI CloseHandle(HANDLE handle) {
    HandleObject* object = ObjectOf(handle);
    if (object == NULL) {
        return FALSE;
    }
    BOOL ok = TRUE;
    switch (object->kind) {
    case HANDLE_File:
        ok = SDL_CloseIO(((FileObject*)object)->stream);
        break;
    case HANDLE_Mapping:
        close(((MappingObject*)object)->fd);
        break;
    case HANDLE_Thread:
        ReleaseThread((ThreadObject*)object);
        return TRUE;
    default:
        break;
    }
    delete object;
    return ok;
}

// ---- Critical sections, SRW locks, thread-local storage
// A CRITICAL_SECTION holds a pointer to an SDL mutex (which one thread can lock again and again, as it must) in its
// first field.

static SDL_Mutex* MutexOf(LPCRITICAL_SECTION section) {
    return *(SDL_Mutex**)section;
}

void WINAPI InitializeCriticalSection(LPCRITICAL_SECTION section) {
    memset(section, 0, sizeof(*section));
    *(SDL_Mutex**)section = SDL_CreateMutex();
}

void WINAPI DeleteCriticalSection(LPCRITICAL_SECTION section) {
    SDL_Mutex* mutex = MutexOf(section);
    if (mutex != NULL) {
        SDL_DestroyMutex(mutex);
        *(SDL_Mutex**)section = NULL;
    }
}

void WINAPI EnterCriticalSection(LPCRITICAL_SECTION section) {
    // A section of a global object can be entered before its constructor ran, or after its destructor.
    if (MutexOf(section) == NULL) {
        InitializeCriticalSection(section);
    }
    SDL_LockMutex(MutexOf(section));
}

void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION section) {
    if (MutexOf(section) != NULL) {
        SDL_UnlockMutex(MutexOf(section));
    }
}

// An SRWLOCK is a pointer-sized word that is zero when free: SDL's spin lock is an int with the same rule.
void WINAPI AcquireSRWLockExclusive(PSRWLOCK lock) {
    SDL_LockSpinlock((SDL_SpinLock*)&lock->Ptr);
}

void WINAPI ReleaseSRWLockExclusive(PSRWLOCK lock) {
    SDL_UnlockSpinlock((SDL_SpinLock*)&lock->Ptr);
}

// A TLS index is a place in this table of SDL's ids. An index that was freed is not given out again: SDL cannot
// clear the values the other threads left in it, and the game frees its few only as it ends.
static SDL_TLSID s_tlsSlots[256];
static SDL_AtomicInt s_tlsCount;

DWORD WINAPI TlsAlloc(void) {
    int index = SDL_AddAtomicInt(&s_tlsCount, 1);
    if (index >= (int)SDL_arraysize(s_tlsSlots)) {
        SDL_AddAtomicInt(&s_tlsCount, -1);
        return TLS_OUT_OF_INDEXES;
    }
    return (DWORD)index;
}

static SDL_TLSID* TlsSlotOf(DWORD index) {
    return index < (DWORD)SDL_GetAtomicInt(&s_tlsCount) ? &s_tlsSlots[index] : NULL;
}

BOOL WINAPI TlsFree(DWORD index) {
    return TlsSlotOf(index) != NULL;
}

LPVOID WINAPI TlsGetValue(DWORD index) {
    SDL_TLSID* slot = TlsSlotOf(index);
    SetLastError(slot != NULL ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER);
    return slot != NULL ? SDL_GetTLS(slot) : NULL;
}

BOOL WINAPI TlsSetValue(DWORD index, LPVOID value) {
    SDL_TLSID* slot = TlsSlotOf(index);
    return slot != NULL && SDL_SetTLS(slot, value, NULL);
}

// ---- Modules
// The only library the game really loads is Direct3D 9, which is DXVK's shared object here (not on macOS, where it is linked in: d3d9metal). The rest (Steam's API,
// the session notifications) are not there: the game carries on without each.

struct ModuleObject {
    SDL_SharedObject* library;
};

static ModuleObject s_mainModule;

HMODULE WINAPI LoadLibraryA(LPCSTR name) {
    if (SDL_strcasecmp(name, "d3d9.dll") == 0) {
        SDL_SharedObject* library = SDL_LoadObject("libdxvk_d3d9.so.0");
        if (library == NULL) {
            fprintf(stderr, "pirates64: %s\n", SDL_GetError());
            SetLastError(ERROR_MOD_NOT_FOUND);
            return NULL;
        }
        ModuleObject* module = new ModuleObject;
        module->library = library;
        return (HMODULE)module;
    }
    SetLastError(ERROR_MOD_NOT_FOUND);
    return NULL;
}

FARPROC WINAPI GetProcAddress(HMODULE handle, LPCSTR name) {
    ModuleObject* module = (ModuleObject*)handle;
    if (module == NULL || module->library == NULL) {
        return NULL;
    }
    return (FARPROC)SDL_LoadFunction(module->library, name);
}

BOOL WINAPI FreeLibrary(HMODULE handle) {
    ModuleObject* module = (ModuleObject*)handle;
    if (module != NULL && module != &s_mainModule) {
        // No SDL_UnloadObject: DXVK stays loaded, its threads and Vulkan objects outlive the game's last use of
        // the handle.
        delete module;
    }
    return TRUE;
}

HMODULE WINAPI GetModuleHandleA(LPCSTR name) {
    return name == NULL ? (HMODULE)&s_mainModule : NULL;
}

// The program is "pirates64.exe" in the game's folder as far as the game can tell (it finds its data beside
// itself); UnixPath sends that one name to the real executable.
std::string g_gameFolder;

DWORD WINAPI GetModuleFileNameA(HMODULE, LPSTR out, DWORD size) {
    std::string path = WindowsPath(g_gameFolder) + "\\pirates64.exe";
    snprintf(out, size, "%s", path.c_str());
    return (DWORD)strlen(out);
}

BOOL WINAPI VirtualProtect(LPVOID, SIZE_T, DWORD, PDWORD previous) {
    if (previous != NULL) {
        *previous = PAGE_READWRITE;
    }
    return TRUE;
}

// ---- The rest

// "pirates64.exe" and the arguments, as Windows gives the command line. Read before main too: the game's remark
// groups register from static initialisers and take their /R switches from it, so until main sets it, it is built
// from /proc/self/cmdline (and a function's static, so that it exists whichever file is initialised first).
static std::string& CommandLine() {
    static std::string s_commandLine;
    return s_commandLine;
}

void SetCommandLine(int argc, char** argv) {
    std::string& line = CommandLine();
    line = "pirates64.exe";
    for (int i = 1; i < argc; ++i) {
        line += ' ';
        line += argv[i];
    }
}

LPSTR WINAPI GetCommandLineA(void) {
    std::string& line = CommandLine();
    if (line.empty()) {
        line = "pirates64.exe";
#if defined(PIRATES_MACOS)
        // No /proc: dyld's copy of argc and argv (valid in static initialisers too).
        int argc = *_NSGetArgc();
        char** argv = *_NSGetArgv();
        for (int i = 1; i < argc; ++i) {
            line += ' ';
            line += argv[i];
        }
        FILE* file = NULL;
#else
        FILE* file = fopen("/proc/self/cmdline", "rb");
#endif
        if (file != NULL) {
            std::string all;
            char buffer[4096];
            size_t read;
            while ((read = fread(buffer, 1, sizeof(buffer), file)) > 0) {
                all.append(buffer, read);
            }
            fclose(file);
            // NUL-separated, the program first.
            size_t start = all.find('\0');
            while (start != std::string::npos && start + 1 < all.size()) {
                size_t end = all.find('\0', start + 1);
                line += ' ';
                line += all.substr(start + 1, end == std::string::npos ? std::string::npos : end - start - 1);
                start = end;
            }
        }
    }
    return (LPSTR)line.c_str();
}

BOOL WINAPI SetEnvironmentVariableA(LPCSTR name, LPCSTR value) {
    return (value != NULL ? setenv(name, value, 1) : unsetenv(name)) == 0;
}

void WINAPI OutputDebugStringA(LPCSTR text) {
#ifdef __ANDROID__
    // An APK's stderr goes nowhere; logcat is where a device's log is. The remark and debug printers are rare
    // callers, so this is low volume; tag it so it can be pulled out of the log.
    __android_log_print(ANDROID_LOG_INFO, "pirates64", "%s", text);
#else
    static const bool s_show = getenv("PIRATES64_DEBUG") != NULL;
    if (s_show) {
        fputs(text, stderr);
    }
#endif
}

INT WINAPI MulDiv(INT a, INT b, INT c) {
    if (c == 0) {
        return -1;
    }
    long long product = (long long)a * b;
    long long half = c / 2;
    return (INT)((product + ((product < 0) != (c < 0) ? -half : half)) / c);
}

BOOL WINAPI GetVersionExA(LPOSVERSIONINFOA version) {
    version->dwMajorVersion = 10;
    version->dwMinorVersion = 0;
    version->dwBuildNumber = 19045;
    version->dwPlatformId = VER_PLATFORM_WIN32_NT;
    version->szCSDVersion[0] = '\0';
    return TRUE;
}

// The game's language follows the system's, as on Windows: LANG's two letters.
LANGID WINAPI GetUserDefaultLangID(void) {
#if defined(PIRATES_MACOS)
    // A GUI program has no LANG; the preferred language list is the system's setting. SDL gives the
    // language and country separately; they are joined as "en_GB", which the table below matches.
    static char s_preferred[16];
    if (s_preferred[0] == '\0') {
        int count = 0;
        SDL_Locale** locales = SDL_GetPreferredLocales(&count);
        if (locales != NULL && count > 0 && locales[0]->language != NULL) {
            snprintf(s_preferred, sizeof(s_preferred), locales[0]->country != NULL ? "%s_%s" : "%s",
                     locales[0]->language, locales[0]->country);
        }
        SDL_free(locales);
    }
    const char* language = s_preferred[0] != '\0' ? s_preferred : NULL;
    if (language == NULL) {
        language = getenv("LC_ALL");
    }
#else
    const char* language = getenv("LC_ALL");
#endif
    if (language == NULL || language[0] == '\0') {
        language = getenv("LC_MESSAGES");
    }
    if (language == NULL || language[0] == '\0') {
        language = getenv("LANG");
    }
    if (language == NULL) {
        language = "en_US";
    }
    static const struct {
        const char* code;
        WORD primary;
        WORD sub;
    } s_languages[] = {
        {"en_GB", LANG_ENGLISH, SUBLANG_ENGLISH_UK}, {"en", LANG_ENGLISH, SUBLANG_ENGLISH_US},
        {"fr", LANG_FRENCH, SUBLANG_FRENCH},         {"de", LANG_GERMAN, SUBLANG_GERMAN},
        {"it", LANG_ITALIAN, SUBLANG_ITALIAN},       {"es", LANG_SPANISH, SUBLANG_SPANISH},
        {"pt_BR", LANG_PORTUGUESE, SUBLANG_PORTUGUESE_BRAZILIAN}, {"pt", LANG_PORTUGUESE, SUBLANG_PORTUGUESE},
        {"ja", LANG_JAPANESE, SUBLANG_DEFAULT},      {"ko", LANG_KOREAN, SUBLANG_KOREAN},
        {"zh_TW", LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL}, {"zh", LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED},
        {"pl", LANG_POLISH, SUBLANG_DEFAULT},        {"ru", LANG_RUSSIAN, SUBLANG_DEFAULT},
    };
    for (size_t i = 0; i < sizeof(s_languages) / sizeof(s_languages[0]); ++i) {
        if (strncmp(language, s_languages[i].code, strlen(s_languages[i].code)) == 0) {
            return MAKELANGID(s_languages[i].primary, s_languages[i].sub);
        }
    }
    return MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
}

// Text between the game's 8-bit strings (Windows-1252) and 16-bit ones.
INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR in, INT inLength, LPWSTR out, INT outSize) {
    int count = inLength < 0 ? (int)strlen(in) + 1 : inLength;
    if (outSize == 0) {
        return count;
    }
    if (count > outSize) {
        count = outSize;
    }
    for (int i = 0; i < count; ++i) {
        out[i] = (WCHAR)Windows1252ToWide((unsigned char)in[i]);
    }
    return count;
}

INT WINAPI WideCharToMultiByte(UINT, DWORD, LPCWSTR in, INT inLength, LPSTR out, INT outSize, LPCSTR, LPBOOL used) {
    int count = 0;
    if (inLength < 0) {
        while (in[count] != 0) {
            ++count;
        }
        ++count;
    } else {
        count = inLength;
    }
    if (used != NULL) {
        *used = FALSE;
    }
    if (outSize == 0) {
        return count;
    }
    if (count > outSize) {
        count = outSize;
    }
    for (int i = 0; i < count; ++i) {
        out[i] = WideToWindows1252(in[i]);
    }
    return count;
}
