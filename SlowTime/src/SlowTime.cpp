// SPDX-License-Identifier: GPL-3.0-or-later
// SlowTime - RDR2 story-mode script mod (ScriptHookRDR2): makes the in-game clock run slower.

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
__declspec(dllimport) short   GetAsyncKeyState(int);
__declspec(dllimport) HANDLE  CreateFileA(const char*, DWORD, DWORD, void*, DWORD, DWORD, HANDLE);
__declspec(dllimport) BOOL    WriteFile(HANDLE, const void*, DWORD, DWORD*, void*);
__declspec(dllimport) BOOL    CloseHandle(HANDLE);
struct SYSTEMTIME { unsigned short y, mo, dow, d, h, mi, s, ms; };
__declspec(dllimport) void    GetLocalTime(SYSTEMTIME*);

int _fltused = 0;   // required by the MSVC ABI when floats are used without a CRT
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

// ---------------------------------------------------------------- string helpers + log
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

static char g_logPath[520];
static char g_iniPath[520];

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
    if (n == 0 || n >= sizeof(p)) { scpy(p, "SlowTime.asi", 520); n = (DWORD)slen(p); }
    int dot = -1; for (int i = (int)n - 1; i >= 0 && p[i] != '\\' && p[i] != '/'; i--) if (p[i] == '.') { dot = i; break; }
    if (dot >= 0) p[dot] = 0;
    scpy(g_logPath, p, 520); scat(g_logPath, ".log", 520);
    scpy(g_iniPath, p, 520); scat(g_iniPath, ".ini", 520);
    HANDLE f = CreateFileA(g_logPath, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (f != INVALID_HANDLE) CloseHandle(f);
}

// ---------------------------------------------------------------- ScriptHook (resolved at runtime)
typedef void (*fnScriptRegister)(HMODULE, void (*)());
typedef void (*fnScriptUnregister)(HMODULE);
typedef void (*fnScriptWait)(DWORD);
typedef void (*fnNativeInit)(u64);
typedef void (*fnNativePush64)(u64);
typedef u64* (*fnNativeCall)();
typedef int  (*fnWorldGetAllPeds)(int*, int);

static fnScriptRegister   sh_scriptRegister;
static fnScriptUnregister sh_scriptUnregister;
static fnScriptWait       sh_scriptWait;
static fnNativeInit       sh_nativeInit;
static fnNativePush64     sh_nativePush64;
static fnNativeCall       sh_nativeCall;
static fnWorldGetAllPeds  sh_worldGetAllPeds;

static bool startsWith(const char* s, const char* pre) { while (*pre) if (*s++ != *pre++) return false; return true; }

static void* findExport(HMODULE mod, const char* decoratedPrefix) {
    unsigned char* b = (unsigned char*)mod;
    if (!b || b[0] != 'M' || b[1] != 'Z') return 0;
    unsigned char* nt = b + *(u32*)(b + 0x3C);
    if (nt[0] != 'P' || nt[1] != 'E') return 0;
    unsigned char* opt = nt + 24;
    if (*(unsigned short*)opt != 0x20B) return 0;
    u32 expRva = *(u32*)(opt + 112);
    if (!expRva) return 0;
    unsigned char* exp = b + expRva;
    u32 nNames = *(u32*)(exp + 24);
    u32* funcs = (u32*)(b + *(u32*)(exp + 28));
    u32* names = (u32*)(b + *(u32*)(exp + 32));
    unsigned short* ords = (unsigned short*)(b + *(u32*)(exp + 36));
    for (u32 i = 0; i < nNames; i++)
        if (startsWith((const char*)(b + names[i]), decoratedPrefix)) return b + funcs[ords[i]];
    return 0;
}

static bool resolveScriptHook() {
    HMODULE sh = LoadLibraryA("ScriptHookRDR2.dll");
    if (!sh) { logLine("ERROR: ScriptHookRDR2.dll not found next to RDR2.exe"); return false; }
    sh_scriptRegister   = (fnScriptRegister)  findExport(sh, "?scriptRegister@@");
    sh_scriptUnregister = (fnScriptUnregister)findExport(sh, "?scriptUnregister@@");
    sh_scriptWait       = (fnScriptWait)      findExport(sh, "?scriptWait@@");
    sh_nativeInit       = (fnNativeInit)      findExport(sh, "?nativeInit@@");
    sh_nativePush64     = (fnNativePush64)    findExport(sh, "?nativePush64@@");
    sh_nativeCall       = (fnNativeCall)      findExport(sh, "?nativeCall@@");
    sh_worldGetAllPeds  = (fnWorldGetAllPeds) findExport(sh, "?worldGetAllPeds@@");
    bool ok = sh_scriptRegister && sh_scriptWait && sh_nativeInit && sh_nativePush64 && sh_nativeCall && sh_worldGetAllPeds;
    logLine(ok ? "ScriptHook exports: all found" : "ERROR: ScriptHook exports missing");
    return ok;
}

// ---------------------------------------------------------------- natives (alloc8or rdr3 nativedb)
static u64* NC(u64 h)                        { sh_nativeInit(h); return sh_nativeCall(); }
static u64* NC(u64 h, u64 a)                 { sh_nativeInit(h); sh_nativePush64(a); return sh_nativeCall(); }
static u64* NC(u64 h, u64 a, u64 b)          { sh_nativeInit(h); sh_nativePush64(a); sh_nativePush64(b); return sh_nativeCall(); }
static u64* NC(u64 h, u64 a, u64 b, u64 c)   { sh_nativeInit(h); sh_nativePush64(a); sh_nativePush64(b); sh_nativePush64(c); return sh_nativeCall(); }
static int  I(u64* r) { return (int)(u32)*r; }
static bool B(u64* r) { return (u32)*r != 0; }
static u64  P(const void* s) { return (u64)s; }

static int  PLAYER_ID()                     { return I(NC(0x217E9DC48139933DULL)); }
static int  PLAYER_PED_ID()                 { return I(NC(0x096275889B8E0EE0ULL)); }
static bool IS_PLAYER_PLAYING(int p)        { return B(NC(0xBFFB35986CAAE58CULL, (u64)p)); }
static bool GET_MISSION_FLAG()              { return B(NC(0xB15CD1CF58771DE1ULL)); }
static bool DOES_ENTITY_EXIST(int e)        { return B(NC(0xD42BD6EB2E0F1677ULL, (u64)e)); }
static bool IS_ENTITY_DEAD(int e)           { return B(NC(0x7D5B1F88E7504BBAULL, (u64)e)); }
static bool IS_PED_HUMAN(int p)             { return B(NC(0xB980061DA992779DULL, (u64)p)); }
static bool IS_PED_A_PLAYER(int p)          { return B(NC(0x12534C348C6CB68BULL, (u64)p)); }
static bool IS_PED_IN_COMBAT(int p, int t)  { return B(NC(0x4859F1FC66A6278EULL, (u64)p, (u64)t)); }
static bool IS_ENTITY_ON_SCREEN(int e)      { return B(NC(0x613C15D5D8DB781FULL, (u64)e)); }
static bool HAS_CLEAR_LOS(int a, int b)     { return B(NC(0xFCDFF7B72D23A1ACULL, (u64)a, (u64)b, 17)); }
static bool IS_PED_ON_MOUNT(int p)          { return B(NC(0x460BC76A0E10655EULL, (u64)p)); }
static int  GET_MOUNT(int p)                { return I(NC(0xE7E11B8DCBED1058ULL, (u64)p)); }
static u32  REL_GROUP(int p)                { return (u32)*NC(0x7DBDD04862D95F04ULL, (u64)p); }
static bool DECOR_EXIST(int e, const char* n) { return B(NC(0xD9D1CDBF3464DCDFULL, (u64)e, P(n))); }
static void SET_MISSION_ENTITY(int e)       { NC(0xDC19C288082E586EULL, (u64)e, 1, 1); }
static void FADE_AND_DESTROY_PED(int p)     { static int h; h = p; NC(0x7043D0681285BA2DULL, P(&h)); }

struct V3 { float x, y, z; };
static V3 COORDS(int e) { u64* r = NC(0xA86D5F069399F44DULL, (u64)e, 1, 0); float* f = (float*)r; V3 v; v.x = f[0]; v.y = f[2]; v.z = f[4]; return v; }
static float dist2(V3 a, V3 b) { float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z; return dx * dx + dy * dy + dz * dz; }
static int isqrt(float d2) { float x = d2 <= 0 ? 0 : __builtin_sqrtf(d2); return (int)x; }


// ---- more natives (alloc8or rdr3 nativedb)
static u64* NCn(u64 h, const u64* a, int n) { sh_nativeInit(h); for (int i = 0; i < n; i++) sh_nativePush64(a[i]); return sh_nativeCall(); }
static u64 F(float f) { u32 u; __builtin_memcpy(&u, &f, 4); return (u64)u; }
static float Fl(u64* r) { return *(float*)r; }
static float GET_ENTITY_SPEED(int e)           { return Fl(NC(0xFB6BA510A533DF81ULL, (u64)e)); }
static bool IS_PED_USING_ANY_SCENARIO(int p)   { return B(NC(0x57AB4A3080F85143ULL, (u64)p)); }
static bool IS_PED_RAGDOLL(int p)              { return B(NC(0x47E4E977581C5B55ULL, (u64)p)); }
static bool IS_PED_IN_ANY_VEHICLE(int p)       { return B(NC(0x997ABD671D25CA0BULL, (u64)p, 0)); }
static void SET_ENTITY_COORDS(int e, V3 v)     { u64 a[8] = { (u64)e, F(v.x), F(v.y), F(v.z), 0, 0, 0, 1 }; NCn(0x06843DA7060A026BULL, a, 8); }
static void CLEAR_PED_TASKS(int p)             { NC(0xE1EF3C1216AFF2CDULL, (u64)p, 0, 0); }
static void TASK_NAV_TO(int p, V3 v, float speed) {
    u64 a[9] = { (u64)p, F(v.x), F(v.y), F(v.z), F(speed), (u64)(long long)-1, F(3.0f), 0, F(40000.0f) };
    NCn(0x15D3A79D4E44B913ULL, a, 9);                                     // TASK_FOLLOW_NAV_MESH_TO_COORD
}
static void TASK_FOLLOW_OFFSET(int p, int leader, float ox, float oy, float speed) {
    u64 a[14] = { (u64)p, (u64)leader, F(ox), F(oy), F(0.0f), F(speed), (u64)(long long)-1, F(2.0f), 1, 0, 1, 0, 0, 0 };
    NCn(0x304AE42E357B8C7EULL, a, 14);                                    // TASK_FOLLOW_TO_OFFSET_OF_ENTITY
}
// GET_CLOSEST_VEHICLE_NODE(x, y, z, Vector3* out, nodeType, p5, p6)
static bool CLOSEST_ROAD_NODE(V3 at, V3* out) {
    float buf[6] = { 0, 0, 0, 0, 0, 0 };
    u64 a[7] = { F(at.x), F(at.y), F(at.z), P(buf), 1, F(3.0f), F(0.0f) };
    bool ok = B(NCn(0x240A18690AE96513ULL, a, 7));
    out->x = buf[0]; out->y = buf[2]; out->z = buf[4];
    return ok && (buf[0] != 0 || buf[2] != 0);
}


// ---- natives (alloc8or rdr3 nativedb)
static int  SCN_IN_AREA(V3 c, float r, u64* buf, int size) { u64 a[6] = { F(c.x), F(c.y), F(c.z), F(r), P(buf), (u64)size }; return I(NCn(0x345EC3B7EBDE1CB5ULL, a, 6)); }
static u32  SCN_TYPE(int s)        { return (u32)*NC(0xA92450B5AE687AAFULL, (u64)s); }
static bool SCN_EXISTS(int s)      { return B(NC(0x841475AC96E794D1ULL, (u64)s)); }
static bool SCN_ACTIVE(int s)      { return B(NC(0x0CC36D4156006509ULL, (u64)s)); }
static int  SCN_USER(int s)        { return I(NC(0x5BA659955369B0E2ULL, (u64)s)); }
static V3   SCN_COORDS(int s)      { u64* r = NC(0xA8452DD321607029ULL, (u64)s, 1); float* f = (float*)r; V3 v; v.x = f[0]; v.y = f[2]; v.z = f[4]; return v; }
static int  SCN_PED_USING(int p)   { return I(NC(0xDF7993356F52359AULL, (u64)p, 0)); }      // _GET_SCENARIO_POINT_PED_IS_USING
static u32  SCN_TYPE_PED_USING(int p) { return (u32)*NC(0x2D0571BB55879DA2ULL, (u64)p); }  // _GET_SCENARIO_POINT_TYPE_PED_IS_USING
static bool ACTIVE_IN_SCN(int p, int s) { return B(NC(0xAA135F9482C82CC3ULL, (u64)p, (u64)s)); }
static void TASK_USE_SCN(int p, int s) {
    u64 a[10] = { (u64)p, (u64)s, P(""), (u64)(long long)-1, 1, 0, 0, 0, F(-1.0f), 0 };
    NCn(0xCCDAE6324B6A821CULL, a, 10);                                       // TASK_USE_SCENARIO_POINT
}
static bool SCN_IN_USE(int s)      { return B(NC(0x1ACBC313966C21F3ULL, (u64)s)); }           // _IS_SCENARIO_IN_USE
static bool HAS_SCN_TASK(int p)    { return B(NC(0x295E3CCEC879CCD7ULL, (u64)p)); }           // PED_HAS_USE_SCENARIO_TASK
static bool EXITING_SCN(int p)     { return B(NC(0x0C3CB2E600C8977DULL, (u64)p, 0)); }        // IS_PED_EXITING_SCENARIO
// TASK_USE_NEAREST_SCENARIO_CHAIN_TO_COORD(ped, x, y, z, distance, p5..p8): the game runs the whole chore chain itself
static void TASK_USE_CHAIN(int p, V3 c, float dist) {
    u64 a[9] = { (u64)p, F(c.x), F(c.y), F(c.z), F(dist), 0, 0, 0, 0 };
    NCn(0x9FDA1B3D7E7028B3ULL, a, 9);
}
static void drawText(const char* text) {
    const char* str = (const char*)*NC(0xFA925AC00EB830B9ULL, 10, P("LITERAL_STRING"), P(text));   // _CREATE_VAR_STRING
    NC(0xA1253A3C870B6843ULL, F(0.42f), F(0.42f));                                                    // _BG_SET_TEXT_SCALE
    NC(0x16794E044C9EFB58ULL, (u64)str, F(0.40f), F(0.86f));                                        // _BG_DISPLAY_TEXT
}
static char lowerc(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static u32 joaat(const char* s) {
    u32 h = 0;
    for (; *s; s++) { h += (unsigned char)lowerc(*s); h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; h += h << 15; return h;
}

// ---- SlowTime
static int  MS_PER_MINUTE_GET()       { return I(NC(0xE4CB8D126501EC52ULL)); }          // GET_MILLISECONDS_PER_GAME_MINUTE
static void MS_PER_MINUTE_SET(int ms) { NC(0x04EEDB3848DACF68ULL, (u64)ms); }          // _SET_MILLISECONDS_PER_GAME_MINUTE

struct Settings { int msPerMin, toggleKey, startOn, inMissions; };
static Settings S;
static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static void loadSettings() {
    const char* s = "SlowTime";
    S.msPerMin   = clampi((int)GetPrivateProfileIntA(s, "MillisecondsPerGameMinute", 4000, g_iniPath), 250, 60000);
    S.toggleKey  = (int)GetPrivateProfileIntA(s, "ToggleKey", 113, g_iniPath);           // F2
    S.startOn    = (int)GetPrivateProfileIntA(s, "StartOn", 1, g_iniPath);
    S.inMissions = (int)GetPrivateProfileIntA(s, "DuringMissions", 1, g_iniPath);
    char m[160]; m[0] = 0; scat(m, "Settings: msPerGameMinute=", 160); sint(m, S.msPerMin, 160);
    scat(m, " key=", 160); sint(m, S.toggleKey, 160); scat(m, " duringMissions=", 160); sint(m, S.inMissions, 160); logLine(m);
}
static void wait(int ms) { sh_scriptWait((DWORD)ms); }
static int GAME_TIMER() { return I(NC(0x4F67E8ECA7D3F667ULL)); }
static bool keyDown(int vk) { return vk > 0 && (GetAsyncKeyState(vk) & 0x8000) != 0; }
static bool MISSION_ACTIVE() { return B(NC(0xB15CD1CF58771DE1ULL)); }                  // GET_MISSION_FLAG

static void scriptMain() {
    logLine("Script started");
    loadSettings();
    int normal = MS_PER_MINUTE_GET(); if (normal < 250 || normal > 60000) normal = 2000;
    { char m[96]; m[0] = 0; scat(m, "Game's normal speed: ", 96); sint(m, normal, 96); scat(m, " ms per game minute", 96); logLine(m); }
    bool on = S.startOn != 0, keyWas = false, applied = false;
    int oldMs = 0;
    int lastCheck = 0, msgUntil = 0; char msg[64]; msg[0] = 0;
    for (;;) {
        wait(0);
        int now = GAME_TIMER();
        if (now < msgUntil) drawText(msg);
        bool k = keyDown(S.toggleKey);
        if (k && !keyWas) {
            on = !on; lastCheck = 0;
            if (on) { oldMs = S.msPerMin; loadSettings(); }      // turning it on re-reads SlowTime.ini (no restart needed)
            msg[0] = 0; scat(msg, on ? "Slow time: on" : "Slow time: off (normal speed)", 64); msgUntil = now + 2000;
            logLine(on ? "Slow time ON" : "Slow time OFF");
        }
        keyWas = k;
        if (now - lastCheck < 1000) continue;                  // re-apply once a second: the game can reset it
        lastCheck = now;
        bool want = on && (S.inMissions || !MISSION_ACTIVE());
        int target = want ? S.msPerMin : normal;
        int cur = MS_PER_MINUTE_GET();
        if (cur != target) {
            if (want && cur != S.msPerMin && cur != oldMs && cur != normal && cur >= 250 && cur <= 60000) normal = cur;   // remember the game's own value
            MS_PER_MINUTE_SET(target);
            if (want != applied) { logLine(want ? "Clock slowed" : "Clock back to normal"); applied = want; }
        }
    }
}

extern "C" BOOL DllMain(HMODULE self, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        setupPaths(self);
        logLine("SlowTime 0.2 loaded");
        if (resolveScriptHook()) sh_scriptRegister(self, scriptMain);
        else logLine("ERROR: could not hook into ScriptHookRDR2 - mod inactive");
    } else if (reason == DLL_PROCESS_DETACH) {
        if (sh_scriptUnregister) sh_scriptUnregister(self);
    }
    return 1;
}
