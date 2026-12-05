// SPDX-License-Identifier: GPL-3.0-or-later
// NeckLock loader - loads NeckLockCore.dll and hot-reloads it when the file changes, so NeckLock can be
// updated while the game is running. The game loads this file (NeckLock.asi) once; it never needs updating.
typedef unsigned long long u64;
typedef unsigned int       u32;
typedef int                BOOL;
typedef unsigned long      DWORD;
typedef void*              HMODULE;
typedef void*              HANDLE;

extern "C" {
__declspec(dllimport) HMODULE LoadLibraryA(const char*);
__declspec(dllimport) DWORD   GetModuleFileNameA(HMODULE, char*, DWORD);
__declspec(dllimport) BOOL    DisableThreadLibraryCalls(HMODULE);
__declspec(dllimport) u32     GetPrivateProfileIntA(const char*, const char*, int, const char*);
__declspec(dllimport) DWORD   GetPrivateProfileStringA(const char*, const char*, const char*, char*, DWORD, const char*);
__declspec(dllimport) HANDLE  CreateFileA(const char*, DWORD, DWORD, void*, DWORD, DWORD, HANDLE);
__declspec(dllimport) BOOL    WriteFile(HANDLE, const void*, DWORD, DWORD*, void*);
__declspec(dllimport) BOOL    CloseHandle(HANDLE);
struct SYSTEMTIME { unsigned short y, mo, dow, d, h, mi, s, ms; };
__declspec(dllimport) void    GetLocalTime(SYSTEMTIME*);
__declspec(dllimport) DWORD   GetTickCount();
__declspec(dllimport) short   GetAsyncKeyState(int);
__declspec(dllimport) BOOL    FreeLibrary(HMODULE);
__declspec(dllimport) void*   GetProcAddress(HMODULE, const char*);
__declspec(dllimport) BOOL    CopyFileA(const char*, const char*, BOOL);
__declspec(dllimport) BOOL    DeleteFileA(const char*);
struct FILETIME_ { DWORD lo, hi; };
struct WIN32_FILE_ATTRIBUTE_DATA_ { DWORD attr; FILETIME_ created, accessed, written; DWORD sizeHi, sizeLo; };
__declspec(dllimport) BOOL    GetFileAttributesExA(const char*, int, void*);


int _fltused = 0;
void* memset(void* d, int c, u64 n) { unsigned char* p = (unsigned char*)d; while (n--) *p++ = (unsigned char)c; return d; }
void* memcpy(void* d, const void* s, u64 n) { unsigned char* p = (unsigned char*)d; const unsigned char* q = (const unsigned char*)s; while (n--) *p++ = *q++; return d; }
}

#define GENERIC_WRITE        0x40000000UL
#define FILE_APPEND_DATA     0x00000004UL
#define FILE_SHARE_READ      0x00000001UL
#define CREATE_ALWAYS        2
#define OPEN_ALWAYS          4
#define FILE_ATTRIBUTE_NORMAL 0x80
#define INVALID_HANDLE       ((HANDLE)(long long)-1)
#define DLL_PROCESS_ATTACH   1
#define DLL_PROCESS_DETACH   0

// ---------------------------------------------------------------- strings + log
static int slen(const char* s) { int n = 0; while (s[n]) n++; return n; }
static void scpy(char* d, const char* s, int cap) { int i = 0; for (; s[i] && i < cap - 1; i++) d[i] = s[i]; d[i] = 0; }
static void scat(char* d, const char* s, int cap) { int n = slen(d); scpy(d + n, s, cap - n); }
static void sint(char* d, long long v, int cap) {
    char t[24]; int i = 0; bool neg = v < 0; unsigned long long u = neg ? (unsigned long long)(-v) : (unsigned long long)v;
    do { t[i++] = (char)('0' + u % 10); u /= 10; } while (u && i < 22);
    if (neg) t[i++] = '-';
    char o[24]; int j = 0; while (i) o[j++] = t[--i]; o[j] = 0;
    scat(d, o, cap);
}
static void s2(char* d, int v, int cap) { char t[3] = { (char)('0' + (v / 10) % 10), (char)('0' + v % 10), 0 }; scat(d, t, cap); }
static char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static bool ieq(const char* a, const char* b) { while (*a && *b) if (lower(*a++) != lower(*b++)) return false; return *a == *b; }

static char g_logPath[520], g_iniPath[520];

static void logLine(const char* msg) {
    HANDLE f = CreateFileA(g_logPath, FILE_APPEND_DATA, FILE_SHARE_READ, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE) return;
    SYSTEMTIME t; GetLocalTime(&t);
    char line[640]; line[0] = 0;
    scat(line, "[", 640); s2(line, t.h, 640); scat(line, ":", 640); s2(line, t.mi, 640);
    scat(line, ":", 640); s2(line, t.s, 640); scat(line, "] ", 640);
    scat(line, msg, 640); scat(line, "\r\n", 640);
    DWORD w; WriteFile(f, line, (DWORD)slen(line), &w, 0);
    CloseHandle(f);
}

static void setupPaths(HMODULE self) {
    char p[520]; DWORD n = GetModuleFileNameA(self, p, sizeof(p));
    if (n == 0 || n >= sizeof(p)) { scpy(p, "NeckLock.asi", 520); n = (DWORD)slen(p); }
    int dot = -1; for (int i = (int)n - 1; i >= 0 && p[i] != '\\' && p[i] != '/'; i--) if (p[i] == '.') { dot = i; break; }
    if (dot >= 0) p[dot] = 0;
    scpy(g_logPath, p, 520); scat(g_logPath, ".log", 520);
    scpy(g_iniPath, p, 520); scat(g_iniPath, ".ini", 520);
    HANDLE f = CreateFileA(g_logPath, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (f != INVALID_HANDLE) CloseHandle(f);
}

typedef void (*fnScriptRegister)(HMODULE, void (*)());
typedef void (*fnScriptUnregister)(HMODULE);
typedef void (*fnScriptWait)(DWORD);
typedef void (*fnNativeInit)(u64);
typedef void (*fnNativePush64)(u64);
typedef u64* (*fnNativeCall)();
typedef int  (*fnWorldGetAllPeds)(int*, int);

static fnScriptRegister sh_scriptRegister; static fnScriptUnregister sh_scriptUnregister;
static fnScriptWait sh_scriptWait; static fnNativeInit sh_nativeInit; static fnNativePush64 sh_nativePush64;
static fnNativeCall sh_nativeCall; static fnWorldGetAllPeds sh_worldGetAllPeds;

static bool startsWith(const char* s, const char* pre) { while (*pre) if (*s++ != *pre++) return false; return true; }
static void* findExport(HMODULE mod, const char* pre) {
    unsigned char* b = (unsigned char*)mod;
    if (!b || b[0] != 'M' || b[1] != 'Z') return 0;
    unsigned char* nt = b + *(u32*)(b + 0x3C);
    if (nt[0] != 'P' || nt[1] != 'E') return 0;
    unsigned char* opt = nt + 24;
    if (*(unsigned short*)opt != 0x20B) return 0;
    u32 expRva = *(u32*)(opt + 112); if (!expRva) return 0;
    unsigned char* exp = b + expRva;
    u32 nNames = *(u32*)(exp + 24);
    u32* funcs = (u32*)(b + *(u32*)(exp + 28)); u32* names = (u32*)(b + *(u32*)(exp + 32));
    unsigned short* ords = (unsigned short*)(b + *(u32*)(exp + 36));
    for (u32 i = 0; i < nNames; i++) if (startsWith((const char*)(b + names[i]), pre)) return b + funcs[ords[i]];
    return 0;
}
static bool resolveScriptHook() {
    HMODULE sh = LoadLibraryA("ScriptHookRDR2.dll");
    if (!sh) { logLine("ERROR: ScriptHookRDR2.dll not found"); return false; }
    sh_scriptRegister = (fnScriptRegister)findExport(sh, "?scriptRegister@@");
    sh_scriptUnregister = (fnScriptUnregister)findExport(sh, "?scriptUnregister@@");
    sh_scriptWait = (fnScriptWait)findExport(sh, "?scriptWait@@");
    sh_nativeInit = (fnNativeInit)findExport(sh, "?nativeInit@@");
    sh_nativePush64 = (fnNativePush64)findExport(sh, "?nativePush64@@");
    sh_nativeCall = (fnNativeCall)findExport(sh, "?nativeCall@@");
    sh_worldGetAllPeds = (fnWorldGetAllPeds)findExport(sh, "?worldGetAllPeds@@");
    bool ok = sh_scriptRegister && sh_scriptWait && sh_nativeInit && sh_nativePush64 && sh_nativeCall && sh_worldGetAllPeds;
    logLine(ok ? "ScriptHook exports: all found" : "ERROR: ScriptHook exports missing");
    return ok;
}


// ---------------------------------------------------------------- loader
typedef int  (*fnInit)(const char*, const char*);
typedef void (*fnTick)();
typedef int  (*fnBusy)();
typedef void (*fnShutdown)();
struct Core { HMODULE mod; fnInit init; fnTick tick; fnBusy busy; fnShutdown shutdown; char live[520]; };
static Core cur;
static char g_dir[520], g_src[520];

static unsigned long long fileStamp(const char* path) {
    WIN32_FILE_ATTRIBUTE_DATA_ d;
    if (!GetFileAttributesExA(path, 0, &d)) return 0;
    return ((unsigned long long)d.written.hi << 32) | (d.written.lo ^ ((unsigned long long)d.sizeLo << 7));
}
static void liveName(char* out, int n) { scpy(out, g_dir, 520); scat(out, "NeckLockCore.live", 520); sint(out, n, 520); scat(out, ".dll", 520); }

static bool loadCore(int slot) {
    Core c; c.mod = 0; liveName(c.live, slot);
    DeleteFileA(c.live);
    if (!CopyFileA(g_src, c.live, 0)) { logLine("Loader: couldn't copy NeckLockCore.dll"); return false; }
    c.mod = LoadLibraryA(c.live);
    if (!c.mod) { logLine("Loader: new core failed to load - keeping the current one"); return false; }
    c.init = (fnInit)GetProcAddress(c.mod, "core_init"); c.tick = (fnTick)GetProcAddress(c.mod, "core_tick");
    c.busy = (fnBusy)GetProcAddress(c.mod, "core_busy"); c.shutdown = (fnShutdown)GetProcAddress(c.mod, "core_shutdown");
    if (!c.init || !c.tick || !c.busy || !c.shutdown) { logLine("Loader: new core is missing functions - keeping the current one"); FreeLibrary(c.mod); return false; }
    if (!c.init(g_logPath, g_iniPath)) { logLine("Loader: new core failed to start - keeping the current one"); FreeLibrary(c.mod); return false; }
    if (cur.mod) { cur.shutdown(); FreeLibrary(cur.mod); DeleteFileA(cur.live); logLine("Loader: swapped in the updated core"); }
    cur = c;
    return true;
}

static void loaderMain() {
    for (int i = 0; i < 4; i++) { char n[520]; liveName(n, i); DeleteFileA(n); }   // leftovers from last session
    unsigned long long loaded = 0, seen = 0; DWORD seenAt = 0, lastCheck = 0; int slot = 0;
    for (;;) {
        DWORD now = GetTickCount();
        if (now - lastCheck >= 1000) {
            lastCheck = now;
            unsigned long long st = fileStamp(g_src);
            if (st != seen) { seen = st; seenAt = now; }                          // changed: wait until it stops changing
            else if (st && st != loaded && now - seenAt >= 1500 && (!cur.mod || !cur.busy())) {
                slot = (slot + 1) % 4;
                loadCore(slot);
                loaded = st;                                                       // don't retry a broken file until it changes again
            }
        }
        if (cur.mod) cur.tick();
        sh_scriptWait(0);
    }
}

extern "C" BOOL DllMain(HMODULE self, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        setupPaths(self);
        char p[520]; DWORD n = GetModuleFileNameA(self, p, sizeof(p)); if (n >= sizeof(p)) n = 0; p[n] = 0;
        int cut = -1; for (int i = (int)n - 1; i >= 0; i--) if (p[i] == '\\' || p[i] == '/') { cut = i; break; }
        p[cut + 1] = 0; scpy(g_dir, p, 520);
        scpy(g_src, g_dir, 520); scat(g_src, "NeckLockCore.dll", 520);
        logLine("NeckLock loader 2.0 loaded (updates to NeckLockCore.dll apply while the game runs)");
        if (resolveScriptHook()) sh_scriptRegister(self, loaderMain);
        else logLine("ERROR: could not hook into ScriptHookRDR2 - mod inactive");
    } else if (reason == DLL_PROCESS_DETACH) {
        if (sh_scriptUnregister) sh_scriptUnregister(self);
    }
    return 1;
}
