// AutoWalk - RDR2 story-mode script mod (ScriptHookRDR2)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Set a waypoint, press 9 (or hold both stick buttons) and Arthur/John walks there on foot using the game's
// own pathfinding, keeping to roads and trails where it can. No waypoint: he follows the road ahead.
// Sprint (Shift / A) switches walk <-> jog. Move the stick, aim, shoot or get on a horse to take over.
// Built freestanding (no C runtime).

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
__declspec(dllimport) DWORD   GetTickCount(void);
__declspec(dllimport) DWORD   GetPrivateProfileStringA(const char*, const char*, const char*, char*, DWORD, const char*);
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
    if (n == 0 || n >= sizeof(p)) { scpy(p, "AutoPluck.asi", 520); n = (DWORD)slen(p); }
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
static u64* NC(u64 h, u64 a, u64 b, u64 c, u64 d) { sh_nativeInit(h); sh_nativePush64(a); sh_nativePush64(b); sh_nativePush64(c); sh_nativePush64(d); return sh_nativeCall(); }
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


// ---------------------------------------------------------------- more natives (alloc8or rdr3 nativedb)
static bool IS_WAYPOINT_ACTIVE()               { return B(NC(0x202B1BBFC6AB5EE4ULL)); }
static V3   WAYPOINT() { float* f = (float*)NC(0x29B30D07C3F7873BULL); V3 v; v.x = f[0]; v.y = f[2]; v.z = 0; return v; }  // _GET_WAYPOINT_COORDS (z is always 0)
static bool GROUND_Z(float x, float y, float zHint, float* out) {                                        // GET_GROUND_Z_FOR_3D_COORD
    float gz = 0; u64 a[5] = { F(x), F(y), F(zHint), P(&gz), 0 };
    bool ok = B(NCn(0x24FA4267BB8D2431ULL, a, 5)); if (ok) *out = gz; return ok;
}
static float CTRL_NORMAL(u32 h) {          // GET_CONTROL_NORMAL / GET_DISABLED_CONTROL_NORMAL, whichever is bigger
    float a = Fl(NC(0xEC3C9B8D5327B563ULL, 0, (u64)h)), b = Fl(NC(0x11E65974A982637CULL, 0, (u64)h));
    if (a < 0) a = -a; if (b < 0) b = -b; return a > b ? a : b;
}
static bool CTRL_PRESSED(u32 h)            { return B(NC(0xF3A21BCD95725A4AULL, 0, (u64)h)) || B(NC(0xE2587F8CBBD87B1DULL, 0, (u64)h)); }
static bool IS_SCREEN_FADED_OUT()          { return B(NC(0xF5472C80DF2FF847ULL)); }
static bool IS_PED_SWIMMING(int p)         { return B(NC(0x9DE327631295B4C2ULL, (u64)p)); }
static int  GET_ENTITY_HEALTH(int e)       { return I(NC(0x82368787EA73C0F7ULL, (u64)e)); }
static V3   FORWARD(int e) { float* f = (float*)NC(0x2412D9C05BB09B97ULL, (u64)e); V3 v; v.x = f[0]; v.y = f[2]; v.z = f[4]; return v; }   // GET_ENTITY_FORWARD_VECTOR
static void drawText(const char* text, float x, float y, int r, int g, int b, float scale) {
    sh_nativeInit(0xFA925AC00EB830B9ULL);           // VAR_STRING(10, "LITERAL_STRING", text)
    sh_nativePush64(10); sh_nativePush64(P("LITERAL_STRING")); sh_nativePush64(P(text));
    u64 str = *sh_nativeCall();
    NC(0xA1253A3C870B6843ULL, F(scale), F(scale));            // _BG_SET_TEXT_SCALE
    NC(0x16FA5CE47F184F1EULL, (u64)r, (u64)g, (u64)b, 255);   // _BG_SET_TEXT_COLOR
    NC(0x16794E044C9EFB58ULL, str, F(x), F(y));               // _BG_DISPLAY_TEXT
}
static u32 joaat(const char* s) {
    u32 h = 0;
    for (; *s; s++) { char c = *s; if (c >= 'A' && c <= 'Z') c = (char)(c + 32); h += (unsigned char)c; h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; h += h << 15; return h;
}

// ---------------------------------------------------------------- settings
struct Settings { int key, padOn, padHoldMs, nPad, walkPct, jogPct, startJog, roads, noWaypointRoad, showText, legM; u32 pad[4]; } S;
static void loadSettings() {
    const char* s = "AutoWalk";
    S.key       = (int)GetPrivateProfileIntA(s, "ToggleKey", 0x39, g_iniPath);              // 9
    S.padOn     = (int)GetPrivateProfileIntA(s, "ControllerEnabled", 1, g_iniPath);
    S.padHoldMs = (int)GetPrivateProfileIntA(s, "ControllerHoldMs", 500, g_iniPath);
    S.walkPct   = (int)GetPrivateProfileIntA(s, "WalkSpeed", 100, g_iniPath);
    S.jogPct    = (int)GetPrivateProfileIntA(s, "JogSpeed", 200, g_iniPath);
    S.startJog  = (int)GetPrivateProfileIntA(s, "StartJogging", 0, g_iniPath);
    S.roads     = (int)GetPrivateProfileIntA(s, "PreferRoads", 1, g_iniPath);
    S.noWaypointRoad = (int)GetPrivateProfileIntA(s, "NoWaypointFollowRoad", 1, g_iniPath);
    S.showText  = (int)GetPrivateProfileIntA(s, "ShowText", 1, g_iniPath);
    S.legM      = (int)GetPrivateProfileIntA(s, "StepDistance", 90, g_iniPath);
    if (S.legM < 30) S.legM = 30; if (S.legM > 200) S.legM = 200;
    char buf[200]; GetPrivateProfileStringA(s, "ControllerButtons", "INPUT_FRONTEND_LS+INPUT_FRONTEND_RS", buf, sizeof(buf), g_iniPath);
    S.nPad = 0; char cur[64]; int n = 0;
    for (const char* p = buf;; p++) {
        if (*p == '+' || *p == 0) { while (n && cur[n-1] == ' ') n--; cur[n] = 0; if (n && S.nPad < 4) S.pad[S.nPad++] = joaat(cur); n = 0; if (!*p) break; }
        else if (!(n == 0 && *p == ' ') && n < 63) cur[n++] = *p;
    }
}
static bool keyDown(int vk) { return vk > 0 && (GetAsyncKeyState(vk) & 0x8000) != 0; }

// ---------------------------------------------------------------- walking
static float len2d(float x, float y) { return __builtin_sqrtf(x * x + y * y); }
static void logPos(const char* a, V3 v, const char* b) {
    char m[200]; m[0] = 0; scat(m, a, 200); sint(m, (long long)v.x, 200); scat(m, ",", 200); sint(m, (long long)v.y, 200);
    scat(m, ",", 200); sint(m, (long long)v.z, 200); scat(m, b, 200); logLine(m);
}
// Next point to walk to: the waypoint itself when it's close, otherwise a point StepDistance ahead toward it,
// moved onto the nearest road/trail when one is close by (and it still takes you closer).
static bool nextLeg(V3 me, bool haveDest, V3 dest, V3 fwd, int attempt, V3* out, bool* final, const char** how) {
    *final = false;
    float dx, dy;
    if (haveDest) {
        dx = dest.x - me.x; dy = dest.y - me.y; float d = len2d(dx, dy);
        if (d < (float)S.legM + 20.0f) {
            V3 t = dest; if (!GROUND_Z(t.x, t.y, 1000.0f, &t.z)) t.z = me.z;
            *out = t; *final = true; *how = "waypoint"; return true;
        }
        dx /= d; dy /= d;
    } else { float l = len2d(fwd.x, fwd.y); if (l < 0.01f) return false; dx = fwd.x / l; dy = fwd.y / l; }
    // stuck retries: turn the step 35 degrees left, then right, then wider
    if (attempt) {
        static const float c[4] = { 0.819f, 0.819f, 0.423f, 0.423f }, s[4] = { 0.574f, -0.574f, 0.906f, -0.906f };
        int i = (attempt - 1) & 3; float nx = dx * c[i] - dy * s[i], ny = dx * s[i] + dy * c[i]; dx = nx; dy = ny;
    }
    V3 step = { me.x + dx * (float)S.legM, me.y + dy * (float)S.legM, me.z };
    if (S.roads || !haveDest) {
        V3 node;
        if (CLOSEST_ROAD_NODE(step, &node)) {
            float off = len2d(node.x - step.x, node.y - step.y), gain = len2d(node.x - me.x, node.y - me.y);
            bool closer = haveDest ? (len2d(dest.x - node.x, dest.y - node.y) < len2d(dest.x - me.x, dest.y - me.y) - 20.0f)
                                   : ((node.x - me.x) * dx + (node.y - me.y) * dy > 20.0f);
            if (closer && gain > 15.0f && off < (float)S.legM * 0.7f) { *out = node; *how = "road"; return true; }
        }
        if (!haveDest) return false;   // no waypoint and no road ahead: nothing to follow
    }
    if (!GROUND_Z(step.x, step.y, me.z + 60.0f, &step.z)) step.z = me.z;
    *out = step; *how = "cross-country"; return true;
}

static void scriptMain() {
    logLine("Script started");
    loadSettings();
    u32 MOVE_LR = joaat("INPUT_MOVE_LR"), MOVE_UD = joaat("INPUT_MOVE_UD"), AIM = joaat("INPUT_AIM"),
        ATTACK = joaat("INPUT_ATTACK"), SPRINT = joaat("INPUT_SPRINT"), HORSE_AIM = joaat("INPUT_HORSE_AIM");
    bool active = false, jog = false, keyWas = false, sprintWas = false, padFired = false;
    DWORD padSince = 0, legAt = 0, slowSince = 0, startedAt = 0;
    V3 leg = {0,0,0}; bool legFinal = false, haveDest = false; V3 dest = {0,0,0};
    int attempt = 0, hp = 0, legs = 0; const char* how = "";

    for (;;) {
        sh_scriptWait(0);
        DWORD now = GetTickCount();
        int me = PLAYER_PED_ID();
        bool ok = IS_PLAYER_PLAYING(PLAYER_ID()) && !IS_ENTITY_DEAD(me) && !IS_SCREEN_FADED_OUT();

        // ---- start / stop button
        bool k = keyDown(S.key), go = false;
        if (k && !keyWas) go = true;
        keyWas = k;
        if (S.padOn && S.nPad) {
            bool all = true; for (int i = 0; i < S.nPad; i++) if (!CTRL_PRESSED(S.pad[i])) { all = false; break; }
            if (all) { if (!padSince) padSince = now; if (!padFired && (int)(now - padSince) >= S.padHoldMs) { go = true; padFired = true; } }
            else { padSince = 0; padFired = false; }
        }

        auto stop = [&](const char* why, bool clear) {
            if (clear) CLEAR_PED_TASKS(me);
            active = false; char m[160]; m[0] = 0; scat(m, "Stopped: ", 160); scat(m, why, 160); logLine(m);
        };

        if (go) {
            if (active) { stop("button", true); continue; }
            if (!ok || GET_MISSION_FLAG() || IS_PED_ON_MOUNT(me) || IS_PED_IN_ANY_VEHICLE(me)) { logLine("Can't start here (mission, horse, vehicle or loading)"); continue; }
            loadSettings();
            haveDest = IS_WAYPOINT_ACTIVE(); if (haveDest) dest = WAYPOINT();
            if (!haveDest && !S.noWaypointRoad) { logLine("No waypoint set - nothing to do"); continue; }
            active = true; jog = S.startJog != 0; attempt = 0; legs = 0; legAt = 0; slowSince = 0; startedAt = now; hp = GET_ENTITY_HEALTH(me);
            if (haveDest) logPos("Walking to the waypoint at ", dest, ""); else logLine("No waypoint - following the road ahead");
        }
        if (!active) continue;

        // ---- hand control back
        if (!ok) { stop("loading / death", false); continue; }
        if (GET_MISSION_FLAG()) { stop("mission started", true); continue; }
        if (IS_PED_ON_MOUNT(me) || IS_PED_IN_ANY_VEHICLE(me)) { stop("on a horse / in a vehicle", false); continue; }
        if (IS_PED_RAGDOLL(me)) { stop("knocked over", false); continue; }
        if ((int)(now - startedAt) > 400) {
            if (CTRL_NORMAL(MOVE_LR) > 0.35f || CTRL_NORMAL(MOVE_UD) > 0.35f) { stop("you moved", true); continue; }
            if (CTRL_PRESSED(AIM) || CTRL_PRESSED(HORSE_AIM) || CTRL_PRESSED(ATTACK)) { stop("aim / attack", true); continue; }
        }
        int h = GET_ENTITY_HEALTH(me); if (h < hp - 2) { stop("you got hurt", true); continue; } hp = h;
        if (IS_PED_IN_COMBAT(me, 0)) { stop("fight", true); continue; }

        bool sp = CTRL_PRESSED(SPRINT);
        if (sp && !sprintWas && (int)(now - startedAt) > 400) { jog = !jog; legAt = 0; logLine(jog ? "Pace: jog" : "Pace: walk"); }
        sprintWas = sp;

        V3 pos = COORDS(me);
        if (haveDest && len2d(dest.x - pos.x, dest.y - pos.y) < 6.0f) { stop("arrived at the waypoint", true); continue; }
        if (haveDest && IS_WAYPOINT_ACTIVE()) { V3 w = WAYPOINT(); if (len2d(w.x - dest.x, w.y - dest.y) > 2.0f) { dest = w; legAt = 0; logPos("Waypoint moved: ", dest, ""); } }

        // ---- stuck?
        float spd = GET_ENTITY_SPEED(me);
        if (legAt && (int)(now - legAt) > 1500 && spd < 0.3f && !IS_PED_SWIMMING(me)) {
            if (!slowSince) slowSince = now;
            else if ((int)(now - slowSince) > 2500) {
                attempt++; legAt = 0; slowSince = 0;
                if (attempt > 6) { stop("stuck - no way through found", true); continue; }
                char m[80]; m[0] = 0; scat(m, "Stuck - trying another way (", 80); sint(m, attempt, 80); scat(m, ")", 80); logLine(m);
            }
        } else slowSince = 0;

        // ---- (re)plan the next stretch when close to the end of this one
        float toLeg = len2d(leg.x - pos.x, leg.y - pos.y);
        if (!legAt || (!legFinal && toLeg < 25.0f) || (legFinal && toLeg < 4.0f && !haveDest)) {
            V3 fwd = FORWARD(me);
            if (legs && !haveDest) { fwd.x = leg.x - pos.x; fwd.y = leg.y - pos.y; if (len2d(fwd.x, fwd.y) < 1) fwd = FORWARD(me); }
            V3 nl;
            if (!nextLeg(pos, haveDest, dest, fwd, attempt, &nl, &legFinal, &how)) { stop("no road ahead", true); continue; }
            float speed = (float)(jog ? S.jogPct : S.walkPct) / 100.0f;
            TASK_NAV_TO(me, nl, speed);
            leg = nl; legAt = now; legs++;
            if (attempt && len2d(nl.x - pos.x, nl.y - pos.y) > 20.0f) { /* keep the retry turn for one stretch only */ }
            else attempt = 0;
            char m[200]; m[0] = 0; scat(m, "Next stretch (", 200); scat(m, how, 200); scat(m, ") ", 200);
            sint(m, (long long)len2d(nl.x - pos.x, nl.y - pos.y), 200); scat(m, " m", 200);
            if (haveDest) { scat(m, ", waypoint ", 200); sint(m, (long long)len2d(dest.x - pos.x, dest.y - pos.y), 200); scat(m, " m away", 200); }
            logLine(m);
        }

        if (S.showText) {
            char t[80]; t[0] = 0; scat(t, jog ? "Auto-jog" : "Auto-walk", 80);
            if (haveDest) { scat(t, "  ", 80); sint(t, (long long)len2d(dest.x - pos.x, dest.y - pos.y), 80); scat(t, " m", 80); }
            drawText(t, 0.46f, 0.92f, 235, 225, 200, 0.38f);
        }
    }
}

extern "C" BOOL DllMain(HMODULE self, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        setupPaths(self);
        logLine("AutoWalk 0.1 loaded");
        if (resolveScriptHook()) sh_scriptRegister(self, scriptMain);
        else logLine("ERROR: could not hook into ScriptHookRDR2 - mod inactive");
    } else if (reason == DLL_PROCESS_DETACH) {
        if (sh_scriptUnregister) sh_scriptUnregister(self);
    }
    return 1;
}
