// GoldCarry - RDR2 story-mode script mod (ScriptHookRDR2)
//
// SPDX-License-Identifier: GPL-3.0-or-later
// Carries Arthur's gold over to John. While you play as Arthur (outside missions) it keeps a note of
// how many gold bars, small gold bars and gold nuggets he is carrying (GoldCarry.dat). Once you are
// playing as John, it gives John the same amounts, once. Built freestanding (no C runtime).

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
__declspec(dllimport) BOOL    WritePrivateProfileStringA(const char*, const char*, const char*, const char*);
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
    if (n == 0 || n >= sizeof(p)) { scpy(p, "GoldCarry.asi", 520); n = (DWORD)slen(p); }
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

static u64* NC(u64 h, u64 a, u64 b, u64 c, u64 d, u64 e) { sh_nativeInit(h); sh_nativePush64(a); sh_nativePush64(b); sh_nativePush64(c); sh_nativePush64(d); sh_nativePush64(e); return sh_nativeCall(); }
static u64* NC(u64 h, u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g) { sh_nativeInit(h); sh_nativePush64(a); sh_nativePush64(b); sh_nativePush64(c); sh_nativePush64(d); sh_nativePush64(e); sh_nativePush64(f); sh_nativePush64(g); return sh_nativeCall(); }

// joaat (the game's lower-case string hash)
static u32 joaat(const char* s) {
    u32 h = 0;
    for (; *s; s++) { char c = *s; if (c >= 'A' && c <= 'Z') c = (char)(c + 32); h += (unsigned char)c; h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; h += h << 15; return h;
}

static int  PLAYER_ID()                 { return I(NC(0x217E9DC48139933DULL)); }
static int  PLAYER_PED_ID()             { return I(NC(0x096275889B8E0EE0ULL)); }
static bool IS_PLAYER_PLAYING(int p)    { return B(NC(0xBFFB35986CAAE58CULL, (u64)p)); }
static bool IS_ENTITY_DEAD(int e)       { return B(NC(0x7D5B1F88E7504BBAULL, (u64)e)); }
static bool GET_MISSION_FLAG()          { return B(NC(0xB15CD1CF58771DE1ULL)); }
static u32  GET_ENTITY_MODEL(int e)     { return (u32)*NC(0xDA76A9F39210D365ULL, (u64)e); }
static bool IS_SCREEN_FADED_OUT()       { return B(NC(0xF5472C80DF2FF847ULL)); }
// INVENTORY (inventory 1 = the player's satchel in story mode) - alloc8or rdr3 nativedb
static int  ITEM_COUNT(u32 item)        { return I(NC(0xE787F05DFC977BDEULL, 1, (u64)item, 1)); }   // _INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID
static bool GUID_FROM_ITEM(u64* parent, u32 item, u32 slot, u64* out) {                            // INVENTORY_GET_GUID_FROM_ITEMID
    return B(NC(0x886DFD3E185C8A89ULL, 1, P(parent), (u64)item, (u64)slot, P(out)));
}
static bool ADD_ITEM(u64* outGuid, u64* slotInfo, u32 item, u32 slot, int qty, u32 reason) {         // _INVENTORY_ADD_ITEM_WITH_GUID
    return B(NC(0xCB5D11F9508A928DULL, 1, P(outGuid), P(slotInfo), (u64)item, (u64)slot, (u64)(long long)qty, (u64)reason));
}

// ---------------------------------------------------------------- settings / save file
#define MAXK 3
static const char* KIND_KEY[MAXK]  = { "GoldBars", "SmallGoldBars", "GoldNuggets" };
static const char* KIND_NAME[MAXK] = { "gold bars", "small gold bars", "gold nuggets" };
// Item names to try for each kind (comma separated, first that exists wins). Overridable in the ini.
static const char* KIND_DEFAULT[MAXK] = {
    "PROVISION_GOLD_BAR,VALUABLE_GOLD_BAR,PROVISION_GOLDBAR,PROVISION_VALUABLE_GOLD_BAR",
    "PROVISION_GOLD_BAR_SMALL,PROVISION_SMALL_GOLD_BAR,VALUABLE_GOLD_BAR_SMALL,VALUABLE_SMALL_GOLD_BAR,PROVISION_GOLD_INGOT,PROVISION_GOLDBAR_SMALL",
    "PROVISION_GOLD_NUGGET,VALUABLE_GOLD_NUGGET,PROVISION_GOLD_NUGGETS,PROVISION_NUGGET_GOLD",
};
#define MAXC 8
static u32  g_cand[MAXK][MAXC]; static char g_candName[MAXK][MAXC][48]; static int g_nc[MAXK];
static char g_datPath[520];
static int  S_enabled, S_test;

static void parseList(int k, const char* list) {
    g_nc[k] = 0; char cur[48]; int n = 0;
    for (const char* s = list;; s++) {
        if (*s == ',' || *s == 0) {
            while (n > 0 && cur[n - 1] == ' ') n--;
            cur[n] = 0;
            if (n > 0 && g_nc[k] < MAXC) { scpy(g_candName[k][g_nc[k]], cur, 48); g_cand[k][g_nc[k]] = joaat(cur); g_nc[k]++; }
            n = 0; if (!*s) break;
        } else if (!(n == 0 && *s == ' ') && n < 47) cur[n++] = *s;
    }
}
static void loadSettings() {
    S_enabled = (int)GetPrivateProfileIntA("GoldCarry", "Enabled", 1, g_iniPath);
    S_test    = (int)GetPrivateProfileIntA("GoldCarry", "TestGiveOneNugget", 0, g_iniPath);
    for (int k = 0; k < MAXK; k++) {
        char buf[400]; GetPrivateProfileStringA("Items", KIND_KEY[k], KIND_DEFAULT[k], buf, sizeof(buf), g_iniPath);
        parseList(k, buf);
    }
}
static int datGet(const char* key) { return (int)GetPrivateProfileIntA("Saved", key, 0, g_datPath); }
static void datSet(const char* key, int v) { char t[24]; t[0] = 0; sint(t, v, 24); WritePrivateProfileStringA("Saved", key, t, g_datPath); }
static void datSetS(const char* key, const char* v) { WritePrivateProfileStringA("Saved", key, v, g_datPath); }

// which item name is real for each kind: the one with a count, else the first
static int g_use[MAXK];
static int countKind(int k, bool remember) {
    int best = 0, bi = -1;
    for (int i = 0; i < g_nc[k]; i++) { int c = ITEM_COUNT(g_cand[k][i]); if (c > best) { best = c; bi = i; } }
    if (remember && bi >= 0) g_use[k] = bi;
    return best;
}

// ---------------------------------------------------------------- adding items (GUID path; see cfx.re "native inventory" notes)
static bool giveItem(u32 item, int qty, int* layoutUsed) {
    u32 SLOT_SATCHEL = joaat("SLOTID_SATCHEL"), SLOT_NONE = joaat("SLOTID_NONE"), CHAR = joaat("CHARACTER"), REASON = joaat("ADD_REASON_DEFAULT");
    int before = ITEM_COUNT(item);
    for (int layout = 0; layout < 2; layout++) {
        u64 empty[4] = {0,0,0,0}, charGuid[4] = {0,0,0,0}, outGuid[4] = {0,0,0,0}, slotInfo[8] = {0,0,0,0,0,0,0,0};
        if (!GUID_FROM_ITEM(empty, CHAR, SLOT_NONE, charGuid)) { logLine("Couldn't read the character's inventory id"); return false; }
        for (int i = 0; i < 4; i++) slotInfo[i] = charGuid[i];
        // the slot id's place in this struct differs between write-ups: try both
        if (layout == 0) slotInfo[7] = SLOT_SATCHEL; else slotInfo[4] = SLOT_SATCHEL;
        ADD_ITEM(outGuid, slotInfo, item, SLOT_SATCHEL, qty, REASON);
        if (ITEM_COUNT(item) >= before + qty) { *layoutUsed = layout; return true; }
    }
    return false;
}

static void say(const char* a, int n, const char* b) { char m[200]; m[0] = 0; scat(m, a, 200); sint(m, n, 200); scat(m, b, 200); logLine(m); }

static void scriptMain() {
    logLine("Script started");
    loadSettings();
    if (!S_enabled) { logLine("Disabled in ini - idle"); for (;;) sh_scriptWait(1000); }
    for (int k = 0; k < MAXK; k++) g_use[k] = 0;
    u32 ARTHUR = joaat("PLAYER_ZERO"), JOHN = joaat("PLAYER_THREE");
    int lastSaved[MAXK] = { -1, -1, -1 };
    bool announced = false, testDone = false;

    for (;;) {
        sh_scriptWait(3000);
        int me = PLAYER_PED_ID();
        if (!IS_PLAYER_PLAYING(PLAYER_ID()) || IS_ENTITY_DEAD(me) || IS_SCREEN_FADED_OUT()) continue;
        u32 model = GET_ENTITY_MODEL(me);

        if (!announced) {
            logLine(model == ARTHUR ? "Playing as Arthur - watching his gold" : model == JOHN ? "Playing as John" : "Playing as someone else - waiting");
            for (int k = 0; k < MAXK; k++)
                for (int i = 0; i < g_nc[k]; i++) {
                    int c = ITEM_COUNT(g_cand[k][i]);
                    char m[160]; m[0] = 0; scat(m, "  item ", 160); scat(m, g_candName[k][i], 160); scat(m, " = ", 160); sint(m, c, 160); logLine(m);
                }
            announced = true;
        }

        if (S_test && !testDone && model == ARTHUR && !GET_MISSION_FLAG()) {
            testDone = true;
            int layout = -1; int k = 2; countKind(k, true);
            bool ok = giveItem(g_cand[k][g_use[k]], 1, &layout);
            say(ok ? "TEST: gave Arthur 1 gold nugget (layout " : "TEST FAILED: could not add a gold nugget (layout ", layout, ok ? ") - adding works" : ") - item name or method needs fixing");
        }

        if (model == ARTHUR) {
            if (GET_MISSION_FLAG()) continue;                 // missions (and the ending) can empty the satchel - keep the last free-roam note
            for (int k = 0; k < MAXK; k++) {
                int c = countKind(k, true);
                if (c != lastSaved[k]) {
                    datSet(KIND_KEY[k], c); datSetS((char*)(KIND_KEY[k] == KIND_KEY[0] ? "GoldBarsItem" : KIND_KEY[k] == KIND_KEY[1] ? "SmallGoldBarsItem" : "GoldNuggetsItem"), g_candName[k][g_use[k]]);
                    if (lastSaved[k] >= 0 || c > 0) say("Arthur is carrying ", c, KIND_NAME[k] == KIND_NAME[0] ? " gold bars (noted)" : KIND_NAME[k] == KIND_NAME[1] ? " small gold bars (noted)" : " gold nuggets (noted)");
                    lastSaved[k] = c;
                }
            }
            datSet("Delivered", 0);
        } else if (model == JOHN) {
            if (datGet("Delivered") || GET_MISSION_FLAG()) continue;
            bool any = false;
            for (int k = 0; k < MAXK; k++) {
                int n = datGet(KIND_KEY[k]); if (n <= 0) continue; any = true;
                char nm[48]; const char* itemKey = k == 0 ? "GoldBarsItem" : k == 1 ? "SmallGoldBarsItem" : "GoldNuggetsItem";
                GetPrivateProfileStringA("Saved", itemKey, g_candName[k][0], nm, sizeof(nm), g_datPath);
                int layout = -1;
                if (giveItem(joaat(nm), n, &layout)) say("Gave John ", n, KIND_NAME[k] == KIND_NAME[0] ? " of Arthur's gold bars" : KIND_NAME[k] == KIND_NAME[1] ? " of Arthur's small gold bars" : " of Arthur's gold nuggets");
                else { say("Could not give John ", n, " items - will retry"); any = false; break; }
            }
            // all given (or nothing to give): mark delivered so it never happens twice
            if (any) { datSet("Delivered", 1); logLine("Done - Arthur's gold is with John"); }
            else { bool pending = false; for (int k = 0; k < MAXK; k++) if (datGet(KIND_KEY[k]) > 0) pending = true;
                   if (!pending) { datSet("Delivered", 1); logLine("Arthur left no gold to carry over"); } }
        }
    }
}

extern "C" BOOL DllMain(HMODULE self, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        setupPaths(self);
        scpy(g_datPath, g_iniPath, 520); int L = slen(g_datPath); if (L > 4) { g_datPath[L - 4] = 0; scat(g_datPath, ".dat", 520); }
        logLine("GoldCarry 0.1 loaded");
        if (resolveScriptHook()) sh_scriptRegister(self, scriptMain);
        else logLine("ERROR: could not hook into ScriptHookRDR2 - mod inactive");
    } else if (reason == DLL_PROCESS_DETACH) {
        if (sh_scriptUnregister) sh_scriptUnregister(self);
    }
    return 1;
}
