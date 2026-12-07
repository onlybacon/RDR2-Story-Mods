// SPDX-License-Identifier: GPL-3.0-or-later
// AutoHealthCure — RDR2 story-mode script mod (ScriptHookRDR2)
//
// When your health drops below a set percentage, one health cure from your
// satchel is used automatically: it is removed from the inventory and your
// health (and optionally the health core) is restored. Pairs with
// KnockoutNotDeath, which still catches you at 20% if you have no cures left.
//
// Built freestanding (no C runtime, no ScriptHook SDK headers).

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
__declspec(dllimport) DWORD   GetPrivateProfileStringA(const char*, const char*, const char*, char*, DWORD, const char*);
__declspec(dllimport) HANDLE  CreateFileA(const char*, DWORD, DWORD, void*, DWORD, DWORD, HANDLE);
__declspec(dllimport) BOOL    WriteFile(HANDLE, const void*, DWORD, DWORD*, void*);
__declspec(dllimport) BOOL    CloseHandle(HANDLE);
struct SYSTEMTIME { unsigned short y, mo, dow, d, h, mi, s, ms; };
__declspec(dllimport) void    GetLocalTime(SYSTEMTIME*);

// The compiler may emit calls to these even without a C runtime.
void* memset(void* d, int c, u64 n) { unsigned char* p = (unsigned char*)d; while (n--) *p++ = (unsigned char)c; return d; }
int _fltused = 0;   // required by the MSVC ABI when floats are used without a CRT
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
    if (n == 0 || n >= sizeof(p)) { scpy(p, "AutoHealthCure.asi", 520); n = (DWORD)slen(p); }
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
static u64 N(u64 h, u64 a, u64 b, u64 c, u64 d)   { sh_nativeInit(h); sh_nativePush64(a); sh_nativePush64(b); sh_nativePush64(c); sh_nativePush64(d); return *sh_nativeCall(); }
static u64 N(u64 h, u64 a, u64 b, u64 c, u64 d, u64 e) { sh_nativeInit(h); sh_nativePush64(a); sh_nativePush64(b); sh_nativePush64(c); sh_nativePush64(d); sh_nativePush64(e); return *sh_nativeCall(); }
static int  I(u64 v) { return (int)(u32)v; }
static bool B(u64 v) { return (u32)v != 0; }
static u64 F(float f) { u32 u; memcpy(&u, &f, 4); return (u64)u; }

static int  PLAYER_ID()                          { return I(N(0x217E9DC48139933DULL)); }
static int  PLAYER_PED_ID()                      { return I(N(0x096275889B8E0EE0ULL)); }
static bool IS_PLAYER_PLAYING(int p)             { return B(N(0xBFFB35986CAAE58CULL, (u64)p)); }
static bool GET_PLAYER_INVINCIBLE(int p)         { return B(N(0x0CBBCB2CCFA7DC4EULL, (u64)p)); }
static int  GET_ENTITY_HEALTH(int e)             { return I(N(0x82368787EA73C0F7ULL, (u64)e)); }
static int  GET_ENTITY_MAX_HEALTH(int e)         { return I(N(0x15D757606D170C3CULL, (u64)e, 0)); }
static void SET_ENTITY_HEALTH(int e, int hp)     { N(0xAC2767ED8BDFAB15ULL, (u64)e, (u64)(long long)hp, 0); }
static bool IS_ENTITY_DEAD(int e)                { return B(N(0x7D5B1F88E7504BBAULL, (u64)e)); }
static bool IS_SCREEN_FADED_OUT()                { return B(N(0xF5472C80DF2FF847ULL)); }
static int  GET_GAME_TIMER()                     { return I(N(0x4F67E8ECA7D3F667ULL)); }
static bool GET_MISSION_FLAG()                   { return B(N(0xB15CD1CF58771DE1ULL)); }
static int  CORE_GET(int ped, int core)          { return I(N(0x36731AC041289BB1ULL, (u64)ped, (u64)core)); }
static void CORE_SET(int ped, int core, int v)   { N(0xC6258F41D86676E0ULL, (u64)ped, (u64)core, (u64)(long long)v); }
// INVENTORY: inventory 1 = the player's satchel in story mode
static float FLT(u64 v) { u32 u = (u32)v; float f; memcpy(&f, &u, 4); return f; }
static float STAMINA_NORM(int ped)               { return FLT(N(0x22F2A386D43048A9ULL, (u64)ped)); }        // _GET_PED_STAMINA_NORMALIZED
static void  CHANGE_STAMINA(int ped, float a)    { N(0xC3D4B754C0E86B9EULL, (u64)ped, F(a)); }              // _CHANGE_PED_STAMINA
static float DEADEYE(int pl)                     { return FLT(N(0xA81D24AE0AF99A5EULL, (u64)pl)); }         // _GET_PLAYER_DEAD_EYE
static float DEADEYE_MAX(int pl)                 { return FLT(N(0x592F58BC4D2A2CF3ULL, (u64)pl, 0)); }      // _GET_PLAYER_MAX_DEAD_EYE
static void  DEADEYE_RESTORE(int pl, float a)    { N(0x51345AE20F22C261ULL, (u64)pl, F(a), 0, 0, 0); }      // _SPECIAL_ABILITY_RESTORE_BY_AMOUNT
static bool  IN_COMBAT(int ped)                  { return B(N(0x4859F1FC66A6278EULL, (u64)ped, 0)); }       // IS_PED_IN_COMBAT
static int  ITEM_COUNT(u32 item)                 { return I(N(0xE787F05DFC977BDEULL, 1, (u64)item, 1)); }
static bool ITEM_REMOVE(u32 item, int n, u32 why){ return B(N(0xB4158C8C9A3B5DCEULL, 1, (u64)item, (u64)(long long)n, (u64)why)); }
static void drawText(const char* text, float x, float y) {
    const char* str = (const char*)N(0xFA925AC00EB830B9ULL, 10, (u64)"LITERAL_STRING", (u64)text);   // _CREATE_VAR_STRING
    N(0xA1253A3C870B6843ULL, F(0.45f), F(0.45f));                                                    // _BG_SET_TEXT_SCALE
    N(0x16794E044C9EFB58ULL, (u64)str, F(x), F(y));                                                  // _BG_DISPLAY_TEXT
}

// Jenkins one-at-a-time, as the game hashes item names (lower-cased)
static char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static u32 joaat(const char* s, int n) {
    u32 h = 0;
    for (int i = 0; i < n; i++) { h += (unsigned char)lower(s[i]); h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; h += h << 15; return h;
}

// ---------------------------------------------------------------- settings
#define MAX_ITEMS 12
struct Settings {
    int enabled, usePct, restorePct, coreBoost, cooldownSec, inMissions, showMsg, nItems;
    u32 item[MAX_ITEMS]; char itemName[MAX_ITEMS][48];
};
static Settings S;
static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void loadSettings() {
    const char* sec = "AutoHealthCure";
    S.enabled     = (int)GetPrivateProfileIntA(sec, "Enabled", 1, g_iniPath);
    S.usePct      = clampi((int)GetPrivateProfileIntA(sec, "UseAtHealthPercent", 40, g_iniPath), 5, 95);
    S.restorePct  = clampi((int)GetPrivateProfileIntA(sec, "RestoreHealthPercent", 100, g_iniPath), 10, 100);
    S.coreBoost   = clampi((int)GetPrivateProfileIntA(sec, "HealthCoreBoost", 25, g_iniPath), 0, 100);
    S.cooldownSec = clampi((int)GetPrivateProfileIntA(sec, "CooldownSeconds", 8, g_iniPath), 0, 600);
    S.inMissions  = (int)GetPrivateProfileIntA(sec, "UseDuringMissions", 1, g_iniPath);
    S.showMsg     = (int)GetPrivateProfileIntA(sec, "ShowMessage", 1, g_iniPath);
    char lst[600];
    GetPrivateProfileStringA(sec, "Items",
        "CONSUMABLE_HEALTH_CURE,CONSUMABLE_MEDICINE,CONSUMABLE_POTENT_HEALTH_CURE,CONSUMABLE_POTENT_MEDICINE,"
        "CONSUMABLE_SPECIAL_HEALTH_CURE,CONSUMABLE_SPECIAL_MEDICINE,CONSUMABLE_FORTIFYING_HEALTH_CURE",
        lst, sizeof(lst), g_iniPath);
    S.nItems = 0;
    const char* s = lst;
    while (*s && S.nItems < MAX_ITEMS) {
        while (*s == ' ' || *s == ',') s++;
        const char* b = s; while (*s && *s != ',') s++;
        const char* e = s; while (e > b && e[-1] == ' ') e--;
        int n = (int)(e - b);
        if (n > 0 && n < 48) {
            for (int i = 0; i < n; i++) S.itemName[S.nItems][i] = b[i];
            S.itemName[S.nItems][n] = 0;
            S.item[S.nItems] = joaat(b, n); S.nItems++;
        }
    }
    char m[300]; m[0] = 0;
    scat(m, "Settings: enabled=", 300); sint(m, S.enabled, 300);
    scat(m, " useAt=", 300); sint(m, S.usePct, 300); scat(m, "%", 300);
    scat(m, " restore=", 300); sint(m, S.restorePct, 300); scat(m, "%", 300);
    scat(m, " coreBoost=", 300); sint(m, S.coreBoost, 300);
    scat(m, " cooldown=", 300); sint(m, S.cooldownSec, 300); scat(m, "s", 300);
    scat(m, " inMissions=", 300); sint(m, S.inMissions, 300);
    scat(m, " items=", 300); sint(m, S.nItems, 300);
    logLine(m);
}

// ---------------------------------------------------------------- stamina (bitters / tonics) and Dead Eye (snake oil)
struct Pool { const char* name; int enabled, usePct, coreBoost, cooldownSec, onlyCombat, n; u32 item[MAX_ITEMS]; char itemName[MAX_ITEMS][48]; int lastUse; bool loggedEmpty; };
static Pool PS, PD, PM;   // PM = miracle tonics: the fallback when a bar's own items run out
static void parseList(const char* lst, Pool* P) {
    P->n = 0; const char* s = lst;
    while (*s && P->n < MAX_ITEMS) {
        while (*s == ' ' || *s == ',') s++;
        const char* b = s; while (*s && *s != ',') s++;
        const char* e = s; while (e > b && e[-1] == ' ') e--;
        int n = (int)(e - b);
        if (n > 0 && n < 48) { for (int i = 0; i < n; i++) P->itemName[P->n][i] = b[i]; P->itemName[P->n][n] = 0; P->item[P->n] = joaat(b, n); P->n++; }
    }
}
static void loadPools() {
    char lst[700];
    const char* sec = "Stamina";
    PS.name = "stamina";
    PS.enabled     = (int)GetPrivateProfileIntA(sec, "Enabled", 1, g_iniPath);
    PS.usePct      = clampi((int)GetPrivateProfileIntA(sec, "UseAtStaminaPercent", 15, g_iniPath), 1, 95);
    PS.coreBoost   = clampi((int)GetPrivateProfileIntA(sec, "StaminaCoreBoost", 25, g_iniPath), 0, 100);
    PS.cooldownSec = clampi((int)GetPrivateProfileIntA(sec, "CooldownSeconds", 20, g_iniPath), 0, 600);
    PS.onlyCombat  = (int)GetPrivateProfileIntA(sec, "OnlyInCombat", 0, g_iniPath);
    GetPrivateProfileStringA(sec, "Items",
        "CONSUMABLE_SPECIAL_BITTERS,CONSUMABLE_POTENT_BITTERS,CONSUMABLE_BITTERS,CONSUMABLE_BITTERS_OPENED,"
        "CONSUMABLE_SPECIAL_TONIC,CONSUMABLE_POTENT_TONIC,CONSUMABLE_TONIC,CONSUMABLE_TONIC_OPENED,"
        "CONSUMABLE_SPECIAL_STAMINA_TONIC,CONSUMABLE_POTENT_STAMINA_TONIC,CONSUMABLE_STAMINA_TONIC", lst, sizeof(lst), g_iniPath);
    parseList(lst, &PS);
    sec = "DeadEye";
    PD.name = "Dead Eye";
    PD.enabled     = (int)GetPrivateProfileIntA(sec, "Enabled", 1, g_iniPath);
    PD.usePct      = clampi((int)GetPrivateProfileIntA(sec, "UseAtDeadEyePercent", 15, g_iniPath), 1, 95);
    PD.coreBoost   = clampi((int)GetPrivateProfileIntA(sec, "DeadEyeCoreBoost", 25, g_iniPath), 0, 100);
    PD.cooldownSec = clampi((int)GetPrivateProfileIntA(sec, "CooldownSeconds", 20, g_iniPath), 0, 600);
    PD.onlyCombat  = (int)GetPrivateProfileIntA(sec, "OnlyInCombat", 1, g_iniPath);
    GetPrivateProfileStringA(sec, "Items",
        "CONSUMABLE_SPECIAL_SNAKE_OIL,CONSUMABLE_POTENT_SNAKE_OIL,CONSUMABLE_SNAKE_OIL,CONSUMABLE_SNAKE_OIL_OPENED,"
        "CONSUMABLE_SNAKE_OIL_USED", lst, sizeof(lst), g_iniPath);
    parseList(lst, &PD);
    sec = "MiracleTonic";
    PM.name = "miracle tonic";
    PM.enabled = (int)GetPrivateProfileIntA(sec, "Enabled", 1, g_iniPath);
    PM.coreBoost = clampi((int)GetPrivateProfileIntA(sec, "CoreBoost", 25, g_iniPath), 0, 100);
    GetPrivateProfileStringA(sec, "Items",
        "CONSUMABLE_MIRACLE_TONIC_OPENED,CONSUMABLE_MIRACLE_TONIC,CONSUMABLE_POTENT_MIRACLE_TONIC,CONSUMABLE_SPECIAL_MIRACLE_TONIC,"
        "CONSUMABLE_TONIC_MIRACLE,CONSUMABLE_POTENT_TONIC_MIRACLE,CONSUMABLE_SPECIAL_TONIC_MIRACLE", lst, sizeof(lst), g_iniPath);
    parseList(lst, &PM);
    PS.lastUse = PD.lastUse = -1000000; PS.loggedEmpty = PD.loggedEmpty = false;
    char m[200];
    m[0] = 0; scat(m, "Stamina: enabled=", 200); sint(m, PS.enabled, 200); scat(m, " useAt=", 200); sint(m, PS.usePct, 200); scat(m, "% items=", 200); sint(m, PS.n, 200); logLine(m);
    m[0] = 0; scat(m, "Dead Eye: enabled=", 200); sint(m, PD.enabled, 200); scat(m, " useAt=", 200); sint(m, PD.usePct, 200); scat(m, "% onlyInCombat=", 200); sint(m, PD.onlyCombat, 200); scat(m, " items=", 200); sint(m, PD.n, 200); logLine(m);
}
static void logPool(Pool* P) {
    char m[200]; m[0] = 0; scat(m, "Satchel check (", 200); scat(m, P->name, 200); scat(m, "):", 200); logLine(m);
    for (int i = 0; i < P->n; i++) { m[0] = 0; scat(m, "  ", 200); scat(m, P->itemName[i], 200); scat(m, " = ", 200); sint(m, ITEM_COUNT(P->item[i]), 200); logLine(m); }
}
// A miracle tonic fills all three bars and boosts all three cores. Cheapest first (it's the fallback).
// Returns the index used, or -1 if there are none.
static int useMiracle(int ped, int player, const char* forWhat) {
    if (!PM.enabled) return -1;
    int pick = -1, have = 0;
    for (int i = 0; i < PM.n; i++) { int c = ITEM_COUNT(PM.item[i]); if (c > 0) { pick = i; have = c; break; } }
    if (pick < 0) return -1;
    bool removed = ITEM_REMOVE(PM.item[pick], 1, joaat("REMOVE_REASON_USED", 18));
    if (!removed) removed = ITEM_REMOVE(PM.item[pick], 1, joaat("REMOVE_REASON_DEFAULT", 21));
    int mx = GET_ENTITY_MAX_HEALTH(ped); if (mx > 0) SET_ENTITY_HEALTH(ped, mx);
    CHANGE_STAMINA(ped, 1000.0f);
    { float dm = DEADEYE_MAX(player), dc = DEADEYE(player); DEADEYE_RESTORE(player, dm > dc ? dm - dc : 100.0f); }
    if (PM.coreBoost > 0) for (int c = 0; c < 3; c++) { int v = CORE_GET(ped, c) + PM.coreBoost; CORE_SET(ped, c, v > 100 ? 100 : v); }
    char m[240]; m[0] = 0; scat(m, "Out of ", 240); scat(m, forWhat, 240); scat(m, " items - used ", 240); scat(m, PM.itemName[pick], 240);
    scat(m, removed ? " (removed, " : " (REMOVE FAILED, ", 240); sint(m, have, 240); scat(m, " -> ", 240); sint(m, ITEM_COUNT(PM.item[pick]), 240);
    scat(m, " left); all bars refilled", 240); logLine(m);
    return pick;
}

// Uses the best item of the pool when the bar (0..1) is at or below its threshold. Returns true if it used one.
static bool tryPool(Pool* P, float level, int now, int ped, int player, int core, char* msg, int* msgUntil) {
    if (!P->enabled || P->n == 0) return false;
    if (level * 100.0f > (float)P->usePct) { P->loggedEmpty = false; return false; }
    if (P->onlyCombat && !IN_COMBAT(ped)) return false;
    if (now - P->lastUse < P->cooldownSec * 1000) return false;
    int pick = -1, have = 0;
    for (int i = 0; i < P->n; i++) { int c = ITEM_COUNT(P->item[i]); if (c > 0) { pick = i; have = c; break; } }
    if (pick < 0) {
        int mi = useMiracle(ped, player, P->name);
        if (mi >= 0) {
            PS.lastUse = PD.lastUse = now;   // it filled everything
            msg[0] = 0; scat(msg, "Miracle tonic used (", 96); sint(msg, ITEM_COUNT(PM.item[mi]), 96); scat(msg, " left)", 96);
            *msgUntil = now + 3000; return true;
        }
        if (!P->loggedEmpty) { char m[96]; m[0] = 0; scat(m, "Low ", 96); scat(m, P->name, 96); scat(m, " but nothing for it in the satchel", 96); logLine(m); P->loggedEmpty = true; }
        return false;
    }
    bool removed = ITEM_REMOVE(P->item[pick], 1, joaat("REMOVE_REASON_USED", 18));
    if (!removed) removed = ITEM_REMOVE(P->item[pick], 1, joaat("REMOVE_REASON_DEFAULT", 21));
    int after = ITEM_COUNT(P->item[pick]);
    if (core == 1) CHANGE_STAMINA(ped, 1000.0f);
    else { float mx = DEADEYE_MAX(player); float cur = DEADEYE(player); DEADEYE_RESTORE(player, (mx > cur ? mx - cur : 100.0f)); }
    if (P->coreBoost > 0) { int c = CORE_GET(ped, core) + P->coreBoost; CORE_SET(ped, core, c > 100 ? 100 : c); }
    P->lastUse = now;
    char m[240]; m[0] = 0; scat(m, "Used ", 240); scat(m, P->itemName[pick], 240); scat(m, " at ", 240); scat(m, P->name, 240);
    scat(m, " ", 240); sint(m, (int)(level * 100.0f), 240); scat(m, "%", 240);
    scat(m, removed ? " (removed, " : " (REMOVE FAILED, ", 240); sint(m, have, 240); scat(m, " -> ", 240); sint(m, after, 240); scat(m, " left)", 240); logLine(m);
    msg[0] = 0; scat(msg, core == 1 ? "Stamina tonic used (" : "Snake oil used (", 96); sint(msg, after, 96); scat(msg, " left)", 96);
    *msgUntil = now + 3000;
    return true;
}

static void wait(int ms) { sh_scriptWait((DWORD)ms); }

static void logCounts(const char* why) {
    char m[200]; m[0] = 0; scat(m, "Satchel check (", 200); scat(m, why, 200); scat(m, "):", 200); logLine(m);
    for (int i = 0; i < S.nItems; i++) {
        m[0] = 0; scat(m, "  ", 200); scat(m, S.itemName[i], 200); scat(m, " = ", 200); sint(m, ITEM_COUNT(S.item[i]), 200);
        logLine(m);
    }
}

static void scriptMain() {
    logLine("Script started");
    loadSettings();
    loadPools();
    if (!S.enabled && !PS.enabled && !PD.enabled) { logLine("Disabled in ini - idle"); for (;;) wait(1000); }

    // Wait for the player to be in the world, then record what the satchel holds (helps check item names)
    while (!IS_PLAYER_PLAYING(PLAYER_ID())) wait(500);
    wait(5000);
    logCounts("game loaded");
    logPool(&PS); logPool(&PD); logPool(&PM);

    int lastUse = -1000000, msgUntil = 0; bool loggedEmpty = false;
    char msg[96]; msg[0] = 0;

    for (;;) {
        wait(0);
        int now = GET_GAME_TIMER();
        if (S.showMsg && now < msgUntil) drawText(msg, 0.40f, 0.82f);

        int player = PLAYER_ID(), ped = PLAYER_PED_ID();
        if (!IS_PLAYER_PLAYING(player) || IS_ENTITY_DEAD(ped)) continue;
        if (GET_PLAYER_INVINCIBLE(player) || IS_SCREEN_FADED_OUT()) continue;
        if (!S.inMissions && GET_MISSION_FLAG()) continue;

        { float st = STAMINA_NORM(ped); if (st >= 0.0f && st <= 1.5f) tryPool(&PS, st, now, ped, player, 1, msg, &msgUntil); }
        { float mx = DEADEYE_MAX(player); if (mx > 0.0f) tryPool(&PD, DEADEYE(player) / mx, now, ped, player, 2, msg, &msgUntil); }
        if (!S.enabled) continue;
        int maxHp = GET_ENTITY_MAX_HEALTH(ped); if (maxHp <= 0) continue;
        int hp = GET_ENTITY_HEALTH(ped);
        if (hp <= 0 || hp * 100 > maxHp * S.usePct) { loggedEmpty = false; continue; }
        if (now - lastUse < S.cooldownSec * 1000) continue;

        int pick = -1, have = 0;
        for (int i = 0; i < S.nItems; i++) { int c = ITEM_COUNT(S.item[i]); if (c > 0) { pick = i; have = c; break; } }
        if (pick < 0) {
            int mi = useMiracle(ped, player, "health");
            if (mi >= 0) {
                lastUse = now; PS.lastUse = PD.lastUse = now;
                msg[0] = 0; scat(msg, "Miracle tonic used (", 96); sint(msg, ITEM_COUNT(PM.item[mi]), 96); scat(msg, " left)", 96);
                msgUntil = now + 3000; continue;
            }
            if (!loggedEmpty) { logLine("Low health but no health cure or miracle tonic in the satchel"); loggedEmpty = true; }
            continue;
        }
        bool removed = ITEM_REMOVE(S.item[pick], 1, joaat("REMOVE_REASON_USED", 18));
        if (!removed) removed = ITEM_REMOVE(S.item[pick], 1, joaat("REMOVE_REASON_DEFAULT", 21));
        int after = ITEM_COUNT(S.item[pick]);

        int target = maxHp * S.restorePct / 100; if (target > hp) SET_ENTITY_HEALTH(ped, target);
        if (S.coreBoost > 0) { int c = CORE_GET(ped, 0) + S.coreBoost; CORE_SET(ped, 0, c > 100 ? 100 : c); }
        lastUse = now;

        char m[300]; m[0] = 0;
        scat(m, "Used ", 300); scat(m, S.itemName[pick], 300); scat(m, " at health ", 300); sint(m, hp, 300);
        scat(m, "/", 300); sint(m, maxHp, 300); scat(m, " -> ", 300); sint(m, GET_ENTITY_HEALTH(ped), 300);
        scat(m, removed ? " (removed from satchel, " : " (REMOVE FAILED, ", 300); sint(m, have, 300); scat(m, " -> ", 300);
        sint(m, after, 300); scat(m, " left)", 300); logLine(m);

        msg[0] = 0; scat(msg, "Health cure used (", 96); sint(msg, after, 96); scat(msg, " left)", 96);
        msgUntil = now + 3000;
    }
}

// ---------------------------------------------------------------- entry point
extern "C" BOOL DllMain(HMODULE self, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        setupPaths(self);
        logLine("AutoHealthCure 1.2 loaded (health, stamina, Dead Eye, miracle tonic fallback)");
        if (resolveScriptHook()) sh_scriptRegister(self, scriptMain);
        else logLine("ERROR: could not hook into ScriptHookRDR2 - mod inactive");
    } else if (reason == DLL_PROCESS_DETACH) {
        if (sh_scriptUnregister) sh_scriptUnregister(self);
    }
    return 1;
}
