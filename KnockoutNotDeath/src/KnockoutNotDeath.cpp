// SPDX-License-Identifier: GPL-3.0-or-later
// KnockoutNotDeath — RDR2 story-mode script mod (ScriptHookRDR2)
//
// When Arthur/John is about to die, black out instead: screen fades, a
// percentage of your cash is taken, you wake up with some health. Because the
// game never runs its death/respawn, whatever is stowed on your horse (pelts,
// carcasses) stays where it is.
//
// Limits: damage that goes from "healthy" to "dead" in a single frame (very
// long falls, explosions, point-blank headshots) can still be a vanilla death.
// Every such case is written to KnockoutNotDeath.log.
//
// Built freestanding (no C runtime, no ScriptHook SDK headers): ScriptHook's
// exports are looked up at runtime by name, so it builds on Linux with clang.

typedef unsigned long long u64;
typedef unsigned int       u32;
typedef int                BOOL;
typedef unsigned long      DWORD;
typedef void*              HMODULE;
typedef void*              HANDLE;

// ---------------------------------------------------------------- kernel32
extern "C" {
__declspec(dllimport) HMODULE LoadLibraryA(const char*);
__declspec(dllimport) DWORD   GetModuleFileNameA(HMODULE, char*, DWORD);
__declspec(dllimport) BOOL    DisableThreadLibraryCalls(HMODULE);
__declspec(dllimport) u32     GetPrivateProfileIntA(const char*, const char*, int, const char*);
__declspec(dllimport) HANDLE  CreateFileA(const char*, DWORD, DWORD, void*, DWORD, DWORD, HANDLE);
__declspec(dllimport) BOOL    WriteFile(HANDLE, const void*, DWORD, DWORD*, void*);
__declspec(dllimport) BOOL    CloseHandle(HANDLE);
struct SYSTEMTIME { unsigned short y, mo, dow, d, h, mi, s, ms; };
__declspec(dllimport) void    GetLocalTime(SYSTEMTIME*);

// The compiler may emit calls to these even without a C runtime.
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

// ---------------------------------------------------------------- small string helpers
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
static void scents(char* d, long long cents, int cap) {   // 1234 -> "$12.34"
    if (cents < 0) { scat(d, "-", cap); cents = -cents; }
    scat(d, "$", cap); sint(d, cents / 100, cap); scat(d, ".", cap); s2(d, (int)(cents % 100), cap);
}

// ---------------------------------------------------------------- paths + log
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
    if (n == 0 || n >= sizeof(p)) { scpy(p, "KnockoutNotDeath.asi", 520); n = (DWORD)slen(p); }
    int dot = -1; for (int i = (int)n - 1; i >= 0 && p[i] != '\\' && p[i] != '/'; i--) if (p[i] == '.') { dot = i; break; }
    if (dot >= 0) p[dot] = 0;
    scpy(g_logPath, p, 520); scat(g_logPath, ".log", 520);
    scpy(g_iniPath, p, 520); scat(g_iniPath, ".ini", 520);
    HANDLE f = CreateFileA(g_logPath, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);  // fresh log per launch
    if (f != INVALID_HANDLE) CloseHandle(f);
}

// ---------------------------------------------------------------- ScriptHook (resolved at runtime)
typedef void (*fnScriptRegister)(HMODULE, void (*)());
typedef void (*fnScriptUnregister)(HMODULE);
typedef void (*fnScriptWait)(DWORD);
typedef void (*fnNativeInit)(u64);
typedef void (*fnNativePush64)(u64);
typedef u64* (*fnNativeCall)();

static fnScriptRegister   sh_scriptRegister;
static fnScriptUnregister sh_scriptUnregister;
static fnScriptWait       sh_scriptWait;
static fnNativeInit       sh_nativeInit;
static fnNativePush64     sh_nativePush64;
static fnNativeCall       sh_nativeCall;

static bool startsWith(const char* s, const char* pre) { while (*pre) if (*s++ != *pre++) return false; return true; }

// ScriptHook exports C++ (MSVC-decorated) names like "?scriptWait@@YAXK@Z".
// Walk the export table and match on the "?name@@" prefix.
static void* findExport(HMODULE mod, const char* decoratedPrefix) {
    unsigned char* b = (unsigned char*)mod;
    if (!b || b[0] != 'M' || b[1] != 'Z') return 0;
    u32 peOff = *(u32*)(b + 0x3C);
    unsigned char* nt = b + peOff;
    if (nt[0] != 'P' || nt[1] != 'E') return 0;
    unsigned char* opt = nt + 24;
    if (*(unsigned short*)opt != 0x20B) return 0;               // PE32+ only
    u32 expRva = *(u32*)(opt + 112);
    if (!expRva) return 0;
    unsigned char* exp = b + expRva;
    u32 nNames = *(u32*)(exp + 24);
    u32* funcs = (u32*)(b + *(u32*)(exp + 28));
    u32* names = (u32*)(b + *(u32*)(exp + 32));
    unsigned short* ords = (unsigned short*)(b + *(u32*)(exp + 36));
    for (u32 i = 0; i < nNames; i++) {
        const char* nm = (const char*)(b + names[i]);
        if (startsWith(nm, decoratedPrefix)) return b + funcs[ords[i]];
    }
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
    char m[200]; m[0] = 0;
    scat(m, "ScriptHook exports: register=", 200); scat(m, sh_scriptRegister ? "ok" : "MISSING", 200);
    scat(m, " wait=", 200);  scat(m, sh_scriptWait ? "ok" : "MISSING", 200);
    scat(m, " native=", 200); scat(m, (sh_nativeInit && sh_nativePush64 && sh_nativeCall) ? "ok" : "MISSING", 200);
    logLine(m);
    return sh_scriptRegister && sh_scriptWait && sh_nativeInit && sh_nativePush64 && sh_nativeCall;
}

// ---------------------------------------------------------------- native calls (hashes from alloc8or rdr3 nativedb)
static u64 N(u64 h)                               { sh_nativeInit(h); return *sh_nativeCall(); }
static u64 N(u64 h, u64 a)                        { sh_nativeInit(h); sh_nativePush64(a); return *sh_nativeCall(); }
static u64 N(u64 h, u64 a, u64 b)                 { sh_nativeInit(h); sh_nativePush64(a); sh_nativePush64(b); return *sh_nativeCall(); }
static u64 N(u64 h, u64 a, u64 b, u64 c)          { sh_nativeInit(h); sh_nativePush64(a); sh_nativePush64(b); sh_nativePush64(c); return *sh_nativeCall(); }
static int  I(u64 v) { return (int)(u32)v; }
static bool B(u64 v) { return (u32)v != 0; }

static int  PLAYER_ID()                          { return I(N(0x217E9DC48139933DULL)); }
static int  PLAYER_PED_ID()                      { return I(N(0x096275889B8E0EE0ULL)); }
static bool IS_PLAYER_PLAYING(int p)             { return B(N(0xBFFB35986CAAE58CULL, (u64)p)); }
static void SET_PLAYER_INVINCIBLE(int p, bool t) { N(0xFEBEEBC9CBDF4B12ULL, (u64)p, (u64)t); }
static bool GET_PLAYER_INVINCIBLE(int p)         { return B(N(0x0CBBCB2CCFA7DC4EULL, (u64)p)); }
static int  GET_ENTITY_HEALTH(int e)             { return I(N(0x82368787EA73C0F7ULL, (u64)e)); }
static int  GET_ENTITY_MAX_HEALTH(int e)         { return I(N(0x15D757606D170C3CULL, (u64)e, 0)); }
static void SET_ENTITY_HEALTH(int e, int hp)     { N(0xAC2767ED8BDFAB15ULL, (u64)e, (u64)(long long)hp, 0); }
static bool IS_ENTITY_DEAD(int e)                { return B(N(0x7D5B1F88E7504BBAULL, (u64)e)); }
static void DO_SCREEN_FADE_OUT(int ms)           { N(0x40C719A5E410B9E4ULL, (u64)(long long)ms); }
static void DO_SCREEN_FADE_IN(int ms)            { N(0x6A053CF596F67DF7ULL, (u64)(long long)ms); }
static bool IS_SCREEN_FADED_OUT()                { return B(N(0xF5472C80DF2FF847ULL)); }
static bool IS_SCREEN_FADING_OUT()               { return B(N(0x02F39BEFE7B88D00ULL)); }
static int  GET_GAME_TIMER()                     { return I(N(0x4F67E8ECA7D3F667ULL)); }
static bool GET_MISSION_FLAG()                   { return B(N(0xB15CD1CF58771DE1ULL)); }
static int  MONEY_GET_CASH_BALANCE()             { return I(N(0x0C02DABFA3B98176ULL)); }               // in cents
static bool MONEY_DECREMENT_CASH_BALANCE(int c)  { return B(N(0x466BC8769CF26A7AULL, (u64)(long long)c)); }
static void ADD_TO_CLOCK_TIME(int h, int m, int s){ N(0xAB7C251C7701D336ULL, (u64)(long long)h, (u64)(long long)m, (u64)(long long)s); }

// ---------------------------------------------------------------- settings
struct Settings {
    int enabled, knockoutPct, cashPct, wakePct, timeSkipMin, blackoutMs, graceSec, cooldownSec, skipMissions;
};
static Settings S;

static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void loadSettings() {
    const char* sec = "KnockoutNotDeath";
    S.enabled      = (int)GetPrivateProfileIntA(sec, "Enabled", 1, g_iniPath);
    S.knockoutPct  = clampi((int)GetPrivateProfileIntA(sec, "KnockoutAtHealthPercent", 20, g_iniPath), 1, 90);
    S.cashPct      = clampi((int)GetPrivateProfileIntA(sec, "CashPenaltyPercent", 10, g_iniPath), 0, 100);
    S.wakePct      = clampi((int)GetPrivateProfileIntA(sec, "WakeHealthPercent", 50, g_iniPath), 5, 100);
    S.timeSkipMin  = clampi((int)GetPrivateProfileIntA(sec, "TimeSkipMinutes", 30, g_iniPath), 0, 24 * 60);
    S.blackoutMs   = clampi((int)GetPrivateProfileIntA(sec, "BlackoutMilliseconds", 2500, g_iniPath), 0, 30000);
    S.graceSec     = clampi((int)GetPrivateProfileIntA(sec, "GraceSeconds", 6, g_iniPath), 0, 60);
    S.cooldownSec  = clampi((int)GetPrivateProfileIntA(sec, "CooldownSeconds", 60, g_iniPath), 0, 3600);
    S.skipMissions = (int)GetPrivateProfileIntA(sec, "SkipDuringMissions", 1, g_iniPath);

    char m[300]; m[0] = 0;
    scat(m, "Settings: enabled=", 300); sint(m, S.enabled, 300);
    scat(m, " knockoutAt=", 300); sint(m, S.knockoutPct, 300); scat(m, "%", 300);
    scat(m, " cashPenalty=", 300); sint(m, S.cashPct, 300); scat(m, "%", 300);
    scat(m, " wakeHealth=", 300); sint(m, S.wakePct, 300); scat(m, "%", 300);
    scat(m, " timeSkip=", 300); sint(m, S.timeSkipMin, 300); scat(m, "min", 300);
    scat(m, " blackout=", 300); sint(m, S.blackoutMs, 300); scat(m, "ms", 300);
    scat(m, " grace=", 300); sint(m, S.graceSec, 300); scat(m, "s", 300);
    scat(m, " cooldown=", 300); sint(m, S.cooldownSec, 300); scat(m, "s", 300);
    scat(m, " skipMissions=", 300); sint(m, S.skipMissions, 300);
    logLine(m);
}

// ---------------------------------------------------------------- the knockout
static void wait(int ms) { sh_scriptWait((DWORD)ms); }

static void knockout(int player, int ped, int hp, int maxHp) {
    char m[300];
    SET_PLAYER_INVINCIBLE(player, true);          // nothing can finish you off from here

    m[0] = 0; scat(m, "Near death: health ", 300); sint(m, hp, 300); scat(m, "/", 300); sint(m, maxHp, 300);
    scat(m, " -> knocking out", 300); logLine(m);

    DO_SCREEN_FADE_OUT(1200);
    int t0 = GET_GAME_TIMER();
    while (!IS_SCREEN_FADED_OUT() && GET_GAME_TIMER() - t0 < 4000) { SET_PLAYER_INVINCIBLE(player, true); wait(0); }

    // Cash penalty
    int cash = MONEY_GET_CASH_BALANCE();
    long long fee = (long long)cash * S.cashPct / 100;
    bool paid = false;
    if (fee > 0) paid = MONEY_DECREMENT_CASH_BALANCE((int)fee);
    m[0] = 0; scat(m, "Cash: had ", 300); scents(m, cash, 300); scat(m, ", fee ", 300); scents(m, fee, 300);
    scat(m, fee > 0 ? (paid ? " taken" : " FAILED to take") : " (nothing to take)", 300);
    scat(m, ", now ", 300); scents(m, MONEY_GET_CASH_BALANCE(), 300); logLine(m);

    // Time passes while you're out
    if (S.timeSkipMin > 0) ADD_TO_CLOCK_TIME(S.timeSkipMin / 60, S.timeSkipMin % 60, 0);

    // Wake up with some health
    ped = PLAYER_PED_ID();
    int wakeHp = maxHp * S.wakePct / 100; if (wakeHp < 1) wakeHp = 1;
    SET_ENTITY_HEALTH(ped, wakeHp);

    int tb = GET_GAME_TIMER();
    while (GET_GAME_TIMER() - tb < S.blackoutMs) { SET_PLAYER_INVINCIBLE(player, true); wait(0); }

    DO_SCREEN_FADE_IN(1500);

    int tg = GET_GAME_TIMER();
    while (GET_GAME_TIMER() - tg < S.graceSec * 1000) { SET_PLAYER_INVINCIBLE(player, true); wait(0); }
    SET_PLAYER_INVINCIBLE(player, false);

    m[0] = 0; scat(m, "Woke up with health ", 300); sint(m, GET_ENTITY_HEALTH(PLAYER_PED_ID()), 300);
    scat(m, "; grace period over", 300); logLine(m);
}

static void scriptMain() {
    logLine("Script started");
    loadSettings();
    if (!S.enabled) { logLine("Disabled in ini - idle"); for (;;) wait(1000); }

    bool haveKo = false; int lastKo = 0;
    bool loggedDead = false, loggedCooldown = false, lastMission = false, firstMissionCheck = true;

    for (;;) {
        wait(0);
        int player = PLAYER_ID();
        int ped = PLAYER_PED_ID();

        if (IS_ENTITY_DEAD(ped)) {
            if (!loggedDead) { logLine("Vanilla death happened (too sudden to catch, during a mission, or within cooldown)"); loggedDead = true; }
            continue;
        }
        loggedDead = false;

        if (!IS_PLAYER_PLAYING(player)) continue;
        if (GET_PLAYER_INVINCIBLE(player)) continue;              // cutscene, trainer god mode, etc.
        if (IS_SCREEN_FADED_OUT() || IS_SCREEN_FADING_OUT()) continue;

        if (S.skipMissions) {
            bool mission = GET_MISSION_FLAG();
            if (mission != lastMission || firstMissionCheck) {
                logLine(mission ? "Mission active - knockouts paused (vanilla death rules apply)" : "No mission - knockouts active");
                lastMission = mission; firstMissionCheck = false;
            }
            if (mission) continue;
        }

        int maxHp = GET_ENTITY_MAX_HEALTH(ped);
        if (maxHp <= 0) continue;
        int hp = GET_ENTITY_HEALTH(ped);
        if (hp <= 0 || hp * 100 > maxHp * S.knockoutPct) { loggedCooldown = false; continue; }

        int now = GET_GAME_TIMER();
        if (haveKo && now - lastKo < S.cooldownSec * 1000) {
            if (!loggedCooldown) { logLine("Near death again within cooldown - letting the game handle it"); loggedCooldown = true; }
            continue;
        }

        knockout(player, ped, hp, maxHp);
        haveKo = true; lastKo = GET_GAME_TIMER();
    }
}

// ---------------------------------------------------------------- entry point
extern "C" BOOL DllMain(HMODULE self, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        setupPaths(self);
        logLine("KnockoutNotDeath 1.0 loaded");
        if (resolveScriptHook()) sh_scriptRegister(self, scriptMain);
        else logLine("ERROR: could not hook into ScriptHookRDR2 - mod inactive");
    } else if (reason == DLL_PROCESS_DETACH) {
        if (sh_scriptUnregister) sh_scriptUnregister(self);
    }
    return 1;
}
