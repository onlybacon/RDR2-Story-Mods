// NeckLock — native RDR2 aim assist (ScriptHookRDR2 .asi, no .NET needed)
//
// Hold the aim key (right mouse by default) and the camera is pulled onto the
// neck of the nearest visible target inside a small circle around your crosshair.
// Falls back to the upper chest, then the head, for bodies without a neck bone.
// F8 / LB + right-stick-click toggle it. LT (controller) or right mouse aims. Settings in NeckLock.ini, written to NeckLock.log.
//
// Built freestanding (no C runtime): ScriptHook exports are resolved at runtime.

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
#ifdef NECKLOCK_CORE
__declspec(dllimport) void*   CreateFiber(unsigned long long, void (__stdcall *)(void*), void*);
__declspec(dllimport) void    SwitchToFiber(void*);
__declspec(dllimport) void    DeleteFiber(void*);
#endif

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

// ---------------------------------------------------------------- math (no CRT)
static float fabsf_(float x) { return x < 0 ? -x : x; }
static float sqrtf_(float x) { return x <= 0 ? 0.0f : __builtin_sqrtf(x); }
static const float PI = 3.14159265358979f;
static float atanf_(float x) {                 // |error| < 1e-6 rad
    bool inv = false, neg = false;
    if (x < 0) { x = -x; neg = true; }
    if (x > 1) { x = 1.0f / x; inv = true; }
    // reduce further: atan(x) = pi/6 + atan((x - 1/sqrt3) / (1 + x/sqrt3)) when x > 2-sqrt3
    bool red = false;
    if (x > 0.267949192f) { x = (x * 1.7320508f - 1.0f) / (x + 1.7320508f); red = true; }
    float x2 = x * x;
    float r = x * (1.0f + x2 * (-0.333333333f + x2 * (0.2f + x2 * (-0.142857143f + x2 * 0.111111111f))));
    if (red) r += PI / 6.0f;
    if (inv) r = PI / 2.0f - r;
    return neg ? -r : r;
}
static float atan2f_(float y, float x) {
    if (x > 0) return atanf_(y / x);
    if (x < 0) return y >= 0 ? atanf_(y / x) + PI : atanf_(y / x) - PI;
    return y > 0 ? PI / 2 : (y < 0 ? -PI / 2 : 0.0f);
}
static float deg(float r) { return r * (180.0f / PI); }
static float wrap180(float a) { while (a > 180.0f) a -= 360.0f; while (a < -180.0f) a += 360.0f; return a; }

// ---------------------------------------------------------------- ScriptHook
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

// ---------------------------------------------------------------- natives (alloc8or rdr3 nativedb)
static u64 F(float f) { u32 u; memcpy(&u, &f, 4); return (u64)u; }   // float argument
static u64 P(const char* s) { return (u64)s; }
static u64* NC(u64 h) { sh_nativeInit(h); return sh_nativeCall(); }
static u64* NC(u64 h, u64 a) { sh_nativeInit(h); sh_nativePush64(a); return sh_nativeCall(); }
static u64* NC(u64 h, u64 a, u64 b) { sh_nativeInit(h); sh_nativePush64(a); sh_nativePush64(b); return sh_nativeCall(); }
static u64* NC(u64 h, u64 a, u64 b, u64 c) { sh_nativeInit(h); sh_nativePush64(a); sh_nativePush64(b); sh_nativePush64(c); return sh_nativeCall(); }
static u64* NC(u64 h, u64 a, u64 b, u64 c, u64 d) { sh_nativeInit(h); sh_nativePush64(a); sh_nativePush64(b); sh_nativePush64(c); sh_nativePush64(d); return sh_nativeCall(); }
static u64* NC(u64 h, u64 a, u64 b, u64 c, u64 d, u64 e) { sh_nativeInit(h); sh_nativePush64(a); sh_nativePush64(b); sh_nativePush64(c); sh_nativePush64(d); sh_nativePush64(e); return sh_nativeCall(); }
static int   I(u64* r) { return (int)(u32)*r; }
static bool  B(u64* r) { return (u32)*r != 0; }
static float Fl(u64* r) { return *(float*)r; }

struct V3 { float x, y, z; };
static V3 V(u64* r) { float* f = (float*)r; V3 v; v.x = f[0]; v.y = f[2]; v.z = f[4]; return v; }   // ScriptHook Vector3 layout

static int  PLAYER_ID()                    { return I(NC(0x217E9DC48139933DULL)); }
static int  PLAYER_PED_ID()                { return I(NC(0x096275889B8E0EE0ULL)); }
static bool IS_PLAYER_PLAYING(int p)       { return B(NC(0xBFFB35986CAAE58CULL, (u64)p)); }
static bool DOES_ENTITY_EXIST(int e)       { return B(NC(0xD42BD6EB2E0F1677ULL, (u64)e)); }
static bool IS_ENTITY_DEAD(int e)          { return B(NC(0x7D5B1F88E7504BBAULL, (u64)e)); }
static bool IS_PED_HUMAN(int p)            { return B(NC(0xB980061DA992779DULL, (u64)p)); }
static bool IS_PED_ON_MOUNT(int p)          { return B(NC(0x460BC76A0E10655EULL, (u64)p)); }
static int  GET_MOUNT(int p)                { return I(NC(0xE7E11B8DCBED1058ULL, (u64)p)); }
static bool IS_PED_A_PLAYER(int p)         { return B(NC(0x12534C348C6CB68BULL, (u64)p)); }
static bool IS_PED_DEAD_OR_DYING(int p)    { return B(NC(0x3317DEDB88C95038ULL, (u64)p, 1)); }
static bool HAS_CLEAR_LOS(int a, int b)    { return B(NC(0xFCDFF7B72D23A1ACULL, (u64)a, (u64)b, 17)); }
static V3   COORDS(int e)                  { return V(NC(0xA86D5F069399F44DULL, (u64)e, 1, 0)); }
static int  BONE_INDEX(int e, const char* n) { return I(NC(0xBACA8FE9C76C124EULL, (u64)e, P(n))); }
static V3   BONE_POS(int e, int idx)       { return V(NC(0x82CFA50E34681CA5ULL, (u64)e, (u64)(long long)idx)); }
static V3   CAM_COORD()                    { return V(NC(0x595320200B98596EULL)); }
static V3   CAM_ROT()                      { return V(NC(0x0252D2B5582957A6ULL, 2)); }
static float CAM_REL_HEADING()             { return Fl(NC(0xC4ABF536048998AAULL)); }
static void SET_CAM_REL_HEADING(float h)   { NC(0x5D1EB123EAC5D071ULL, F(h), F(1.0f)); }
static float CAM_REL_PITCH()               { return Fl(NC(0x99AADEBBA803F827ULL)); }
static void SET_CAM_REL_PITCH(float p)     { NC(0xFB760AF4F537B8BFULL, F(p), F(1.0f)); }
static bool CTRL_PRESSED(u32 h)            { return B(NC(0xF3A21BCD95725A4AULL, 0, (u64)h)) || B(NC(0xE2587F8CBBD87B1DULL, 0, (u64)h)); }
static bool IS_GAMEPLAY_CAM_RENDERING()    { return B(NC(0x8660EA714834E412ULL)); }

static void drawText(const char* text, float x, float y, int r, int g, int b, float scale) {
    sh_nativeInit(0xFA925AC00EB830B9ULL);           // VAR_STRING(10, "LITERAL_STRING", text)
    sh_nativePush64(10); sh_nativePush64(P("LITERAL_STRING")); sh_nativePush64(P(text));
    u64 str = *sh_nativeCall();
    NC(0xA1253A3C870B6843ULL, F(scale), F(scale));            // _BG_SET_TEXT_SCALE
    NC(0x16FA5CE47F184F1EULL, (u64)r, (u64)g, (u64)b, 255);   // _BG_SET_TEXT_COLOR
    NC(0x16794E044C9EFB58ULL, str, F(x), F(y));               // _BG_DISPLAY_TEXT
}

// ---------------------------------------------------------------- settings
enum { AIM_NECK, AIM_CHEST, AIM_HEAD, AIM_LSHOULDER, AIM_RSHOULDER, AIM_MIX };
struct Settings {
    int startEnabled, toggleKey, aimKey, padAim, nPadAim, nPadToggle, padToggleHoldMs;
    u32 padAimHash[4], padToggleHash[4];
    int aimAt, smoothness, fov, maxDist, humans, animals, visibleOnly, showMsg;
    int farAimAt, farDist, rampMs, animalAimAt, smoothMs, hostileOnly;
    float deadzone, maxTurn, lead, holdZone, nearZone, nearGain;
    int recoilMs, animalNearCm, animalInfo, smallNoOffset, birdHorseLeadMs, noHorses, birdFootLeadMs, animalNearHorseCm, levelAfterLock, holdHorsePct, smallPenaltyPct, stickSwitch, smallBody, smallSmoothMs, birdBody, animalHorseLeadMs, mixHoldMs, animalMaxLeadCm, headSettleMs, horseAnimalPct, horseKeepNudge, stepHitboxes, stepInvertY, stepHoldMs, chargePct, chargeDist, deadEyeAny, focusUnarmed, fastPct, fastSpeed, bobCancelPct, steadyCm, squeezeAssist, exactAim, stepOnHorse, smallBodyHorse, horseHeightCm, horseAnimalHeightCm;
    int telemetry, birdMode, birdSmoothMs, birdNearPct, armedRule, animalHeightCm, horseSteerMs, followHorsePct, nudgeOnHorse, nudgeDelayMs, latencyMs, arrowSpeed, arrowDropPct, nudge, nudgeHoldMs, nudgeReturnMs, nudgeThreshPct, nudgeMaxCm, followPct, quietGameAssist, snakeMode, snakeSmoothMs, minHumanDist, stickyMs, gunsOnly, bowLock, heightCm, holdPct, animalSmoothMs, animalNearPct, farSmoothMs, leadFadeM;
};
static bool g_telOn = true;
static DWORD g_lastFire = 0;
static int g_ridOff = 120;   // seconds a horse stays ignored after its rider is gone (ini: IgnoreRiderlessHorseSeconds)
static bool g_armedRule = true;
static Settings S;
static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static float parseFloat(const char* s, float def) {      // "0.05" -> 0.05
    float v = 0, scale = 1; bool seen = false, frac = false, neg = false;
    if (*s == '-') { neg = true; s++; }
    for (; *s; s++) {
        if (*s >= '0' && *s <= '9') { seen = true; if (frac) { scale *= 0.1f; v += (*s - '0') * scale; } else v = v * 10 + (*s - '0'); }
        else if (*s == '.' && !frac) frac = true;
        else break;
    }
    return seen ? (neg ? -v : v) : def;
}

// Jenkins one-at-a-time hash, as the game uses for control names ("INPUT_AIM" -> 0xF84FA74F)
static u32 joaat(const char* s, int n) {
    u32 h = 0;
    for (int i = 0; i < n; i++) { h += (unsigned char)lower(s[i]); h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; h += h << 15; return h;
}

// Snakes: tiny, on the ground, and their head sways constantly - they get their own setting
static const char* SNAKE_MODELS[] = { "A_C_SNAKE_01", "A_C_SNAKE_PELT_01", "A_C_SNAKEBLACKTAILRATTLE_01", "A_C_SNAKEBLACKTAILRATTLE_PELT_01",
    "A_C_SNAKEFERDELANCE_01", "A_C_SNAKEFERDELANCE_PELT_01", "A_C_SNAKEREDBOA_01", "A_C_SNAKEREDBOA10FT_01",
    "A_C_SNAKEREDBOA_PELT_01", "A_C_SNAKEWATER_01", "A_C_SNAKEWATER_PELT_01" };
static u32 g_snakeHash[16]; static int g_nSnake = 0;
static bool isSnake(int p) {
    if (!g_nSnake) for (int i = 0; i < (int)(sizeof(SNAKE_MODELS) / sizeof(SNAKE_MODELS[0])); i++) {
        int n = 0; while (SNAKE_MODELS[i][n]) n++; g_snakeHash[g_nSnake++] = joaat(SNAKE_MODELS[i], n);
    }
    u32 m = (u32)*NC(0xDA76A9F39210D365ULL, (u64)p);                 // GET_ENTITY_MODEL
    for (int i = 0; i < g_nSnake; i++) if (g_snakeHash[i] == m) return true;
    return false;
}
static const char* ANIMAL_NAMES[][2] = {
    {"A_C_ALLIGATOR_01", "American Alligator"},
    {"A_C_ALLIGATOR_02", "American Alligator"},
    {"A_C_ALLIGATOR_03", "American Alligator"},
    {"A_C_ARMADILLO_01", "Armadillo"},
    {"A_C_BADGER_01", "American Badger"},
    {"A_C_BAT_01", "Bat"},
    {"A_C_BEAR_01", "Grizzly Bear"},
    {"A_C_BEARBLACK_01", "American Black Bear"},
    {"A_C_BEAVER_01", "North American Beaver"},
    {"A_C_BIGHORNRAM_01", "Bighorn Sheep"},
    {"A_C_BLUEJAY_01", "Blue Jay"},
    {"A_C_BOAR_01", "Wild Boar"},
    {"A_C_BUCK_01", "Whitetail Buck"},
    {"A_C_BUFFALO_01", "American Bison"},
    {"A_C_BULL_01", "Bull"},
    {"A_C_CALIFORNIACONDOR_01", "California Condor"},
    {"A_C_CARDINAL_01", "Cardinal"},
    {"A_C_CAROLINAPARAKEET_01", "Carolina Parakeet"},
    {"A_C_CAT_01", "Cat"},
    {"A_C_CEDARWAXWING_01", "Cedar Waxwing"},
    {"A_C_CHICKEN_01", "Chicken"},
    {"A_C_CHIPMUNK_01", "Chipmunk"},
    {"A_C_CORMORANT_01", "Cormorant"},
    {"A_C_COUGAR_01", "Cougar"},
    {"A_C_COW", "Cow"},
    {"A_C_COYOTE_01", "Coyote"},
    {"A_C_CRAB_01", "Crab"},
    {"A_C_CRANEWHOOPING_01", "Whooping Crane"},
    {"A_C_CROW_01", "Crow"},
    {"A_C_DEER_01", "Whitetail Deer"},
    {"A_C_DONKEY_01", "Donkey"},
    {"A_C_DUCK_01", "Duck"},
    {"A_C_EAGLE_01", "Eagle"},
    {"A_C_EGRET_01", "Egret"},
    {"A_C_ELK_01", "Elk"},
    {"A_C_FOX_01", "Fox"},
    {"A_C_FROGBULL_01", "Bullfrog"},
    {"A_C_GILAMONSTER_01", "Gila Monster"},
    {"A_C_GOAT_01", "Goat"},
    {"A_C_GOOSECANADA_01", "Canada Goose"},
    {"A_C_HAWK_01", "Hawk"},
    {"A_C_HERON_01", "Heron"},
    {"A_C_HORSEMULE_01", "Mule"},
    {"A_C_IGUANA_01", "Iguana"},
    {"A_C_IGUANADESERT_01", "Desert Iguana"},
    {"A_C_JAVELINA_01", "Javelina"},
    {"A_C_LOON_01", "Loon"},
    {"A_C_MOOSE_01", "Moose"},
    {"A_C_MUSKRAT_01", "Muskrat"},
    {"A_C_ORIOLE_01", "Oriole"},
    {"A_C_OWL_01", "Owl"},
    {"A_C_OX_01", "Ox"},
    {"A_C_PANTHER_01", "Panther"},
    {"A_C_PARROT_01", "Parrot"},
    {"A_C_PELICAN_01", "Pelican"},
    {"A_C_PHEASANT_01", "Pheasant"},
    {"A_C_PIG_01", "Pig"},
    {"A_C_PIGEON", "Pigeon"},
    {"A_C_POSSUM_01", "Opossum"},
    {"A_C_PRAIRIECHICKEN_01", "Prairie Chicken"},
    {"A_C_PRONGHORN_01", "Pronghorn"},
    {"A_C_QUAIL_01", "Quail"},
    {"A_C_RABBIT_01", "Rabbit"},
    {"A_C_RACCOON_01", "Raccoon"},
    {"A_C_RAT_01", "Rat"},
    {"A_C_RAVEN_01", "Raven"},
    {"A_C_REDFOOTEDBOOBY_01", "Red-footed Booby"},
    {"A_C_ROBIN_01", "Robin"},
    {"A_C_ROOSTER_01", "Rooster"},
    {"A_C_ROSEATESPOONBILL_01", "Roseate Spoonbill"},
    {"A_C_SEAGULL_01", "Seagull"},
    {"A_C_SHEEP_01", "Sheep"},
    {"A_C_SKUNK_01", "Skunk"},
    {"A_C_SNAKE_01", "Snake"},
    {"A_C_SNAKEBLACKTAILRATTLE_01", "Black-tailed Rattlesnake"},
    {"A_C_SNAKEFERDELANCE_01", "Fer-de-Lance"},
    {"A_C_SNAKEREDBOA_01", "Boa Constrictor"},
    {"A_C_SNAKEREDBOA10FT_01", "Boa Constrictor"},
    {"A_C_SNAKEWATER_01", "Water Snake"},
    {"A_C_SONGBIRD_01", "Songbird"},
    {"A_C_SPARROW_01", "Sparrow"},
    {"A_C_SQUIRREL_01", "Squirrel"},
    {"A_C_TOAD_01", "Toad"},
    {"A_C_TURKEY_01", "Turkey"},
    {"A_C_TURKEYWILD_01", "Wild Turkey"},
    {"A_C_TURTLESEA_01", "Sea Turtle"},
    {"A_C_TURTLESNAPPING_01", "Snapping Turtle"},
    {"A_C_VULTURE_01", "Vulture"},
    {"A_C_WOLF", "Wolf"},
    {"A_C_WOLF_MEDIUM", "Wolf"},
    {"A_C_WOLF_SMALL", "Wolf"},
    {"A_C_WOODPECKER_01", "Woodpecker"},
    {"A_C_WOODPECKER_02", "Woodpecker"},
};
static u32 g_animHash[sizeof(ANIMAL_NAMES) / sizeof(ANIMAL_NAMES[0])]; static bool g_animInit = false;
static const char* animalName(int p) {
    const int N = (int)(sizeof(ANIMAL_NAMES) / sizeof(ANIMAL_NAMES[0]));
    if (!g_animInit) { for (int i = 0; i < N; i++) { int n = 0; while (ANIMAL_NAMES[i][0][n]) n++; g_animHash[i] = joaat(ANIMAL_NAMES[i][0], n); } g_animInit = true; }
    u32 m = (u32)*NC(0xDA76A9F39210D365ULL, (u64)p);                 // GET_ENTITY_MODEL
    for (int i = 0; i < N; i++) if (g_animHash[i] == m) return ANIMAL_NAMES[i][1];
    return "Animal";
}
// Name and pelt quality of the animal you're locked on, shown just below the crosshair
static void showAnimalInfo(int p) {
    int q = I(NC(0x7BCC6087D130312AULL, (u64)p));                    // _GET_PED_QUALITY: 0 poor, 1 good, 2 perfect
    const char* qs = q == 0 ? "Poor" : q == 1 ? "Good" : q == 2 ? "Perfect" : q >= 3 ? "Legendary" : 0;
    char line[96]; line[0] = 0;
    // The game's own name: _GET_PED_ANIMAL_TYPE -> GET_STRING_FROM_HASH_KEY (localized, as the game shows it)
    static int lastP = 0; static char gameName[64];
    if (p != lastP) {
        lastP = p; gameName[0] = 0;
        u32 at = (u32)*NC(0x964000D355219FC0ULL, (u64)p);                       // _GET_PED_ANIMAL_TYPE
        if (at) {
            const char* t = (const char*)*NC(0xBD5DD5EAE2B6CE14ULL, (u64)at);   // GET_STRING_FROM_HASH_KEY
            if (t && t[0] >= 'A' && !(t[0] == 'N' && t[1] == 'U' && t[2] == 'L' && t[3] == 'L')) scpy(gameName, t, 64);
        }
        char m[160]; m[0] = 0; scat(m, "Animal info: game name=\"", 160); scat(m, gameName, 160);
        scat(m, "\" fallback=\"", 160); scat(m, animalName(p), 160); scat(m, "\"", 160); logLine(m);
    }
    // My list is more specific where it knows the model ("Whitetail Deer" vs the game's "Deer"); the game's name covers the rest
    const char* mine = animalName(p);
    bool known = !(mine[0] == 'A' && mine[1] == 'n' && mine[2] == 'i' && mine[3] == 'm' && mine[4] == 'a' && mine[5] == 'l' && mine[6] == 0);
    scat(line, known || !gameName[0] ? mine : gameName, 96);
    if (qs) { scat(line, "  -  ", 96); scat(line, qs, 96); }
    int len = 0; while (line[len]) len++;
    int r = 235, g = 235, b = 235;
    if (q == 0) { r = 200; g = 120; b = 110; } else if (q == 2) { r = 255; g = 210; b = 80; } else if (q >= 3) { r = 255; g = 150; b = 40; }
    drawText(line, 0.5f - (float)len * 0.0042f, 0.56f, r, g, b, 0.40f);
}
// Small animals: the head is only a few cm across, so the downward animal offset (tuned for deer-sized heads)
// would put the shot under it. They get no offset - straight at the head bone.
static const char* SMALL_ANIMALS[] = { "A_C_MUSKRAT_01", "A_C_RAT_01", "A_C_SQUIRREL_01", "A_C_CHIPMUNK_01", "A_C_TOAD_01",
    "A_C_FROGBULL_01", "A_C_RABBIT_01", "A_C_SKUNK_01", "A_C_POSSUM_01", "A_C_RACCOON_01", "A_C_BADGER_01", "A_C_ARMADILLO_01",
    "A_C_IGUANA_01", "A_C_IGUANADESERT_01", "A_C_GILAMONSTER_01", "A_C_CRAB_01", "A_C_TURTLESNAPPING_01", "A_C_BEAVER_01",
    "A_C_BAT_01", "A_C_CHICKEN_01", "A_C_ROOSTER_01", "A_C_DUCK_01", "A_C_QUAIL_01", "A_C_PHEASANT_01", "A_C_PRAIRIECHICKEN_01",
    "A_C_CAT_01", "A_C_SONGBIRD_01", "A_C_SPARROW_01", "A_C_ROBIN_01", "A_C_BLUEJAY_01", "A_C_CARDINAL_01", "A_C_CROW_01", "A_C_RAVEN_01", "A_C_SEAGULL_01", "A_C_PARROT_01", "A_C_LOON_01",
    "A_C_PIGEON", "A_C_ORIOLE_01", "A_C_WOODPECKER_01", "A_C_WOODPECKER_02", "A_C_CEDARWAXWING_01", "A_C_CAROLINAPARAKEET_01" };
static u32 g_smallHash[64]; static int g_nSmall = 0;
static bool isSmallAnimal(int p) {
    if (!g_nSmall) for (int i = 0; i < (int)(sizeof(SMALL_ANIMALS) / sizeof(SMALL_ANIMALS[0])); i++) {
        int n = 0; while (SMALL_ANIMALS[i][n]) n++; g_smallHash[g_nSmall++] = joaat(SMALL_ANIMALS[i], n);
    }
    u32 m = (u32)*NC(0xDA76A9F39210D365ULL, (u64)p);                 // GET_ENTITY_MODEL
    for (int i = 0; i < g_nSmall; i++) if (g_smallHash[i] == m) return true;
    return false;
}
// Fish (and sharks): never targets - you can't shoot them for anything, and they sit under the crosshair at rivers
static const char* FISH_MODELS[] = { "A_C_FISHBLUEGIL_01_MS", "A_C_FISHBLUEGIL_01_SM", "A_C_FISHBULLHEADCAT_01_MS",
    "A_C_FISHBULLHEADCAT_01_SM", "A_C_FISHCHAINPICKEREL_01_MS", "A_C_FISHCHAINPICKEREL_01_SM", "A_C_FISHCHANNELCATFISH_01_LG",
    "A_C_FISHCHANNELCATFISH_01_XL", "A_C_FISHLAKESTURGEON_01_LG", "A_C_FISHLARGEMOUTHBASS_01_LG", "A_C_FISHLARGEMOUTHBASS_01_MS",
    "A_C_FISHLONGNOSEGAR_01_LG", "A_C_FISHMUSKIE_01_LG", "A_C_FISHNORTHERNPIKE_01_LG", "A_C_FISHPERCH_01_MS", "A_C_FISHPERCH_01_SM",
    "A_C_FISHRAINBOWTROUT_01_LG", "A_C_FISHRAINBOWTROUT_01_MS", "A_C_FISHREDFINPICKEREL_01_MS", "A_C_FISHREDFINPICKEREL_01_SM",
    "A_C_FISHROCKBASS_01_MS", "A_C_FISHROCKBASS_01_SM", "A_C_FISHSALMONSOCKEYE_01_LG", "A_C_FISHSALMONSOCKEYE_01_ML",
    "A_C_FISHSALMONSOCKEYE_01_MS", "A_C_FISHSMALLMOUTHBASS_01_LG", "A_C_FISHSMALLMOUTHBASS_01_MS", "A_C_SHARKHAMMERHEAD_01",
    "A_C_SHARKTIGER" };
static u32 g_fishHash[40]; static int g_nFish = 0;
static bool isFish(int p) {
    if (!g_nFish) for (int i = 0; i < (int)(sizeof(FISH_MODELS) / sizeof(FISH_MODELS[0])); i++) {
        int n = 0; while (FISH_MODELS[i][n]) n++; g_fishHash[g_nFish++] = joaat(FISH_MODELS[i], n);
    }
    u32 m = (u32)*NC(0xDA76A9F39210D365ULL, (u64)p);                 // GET_ENTITY_MODEL
    for (int i = 0; i < g_nFish; i++) if (g_fishHash[i] == m) return true;
    return false;
}
static int parseControls(const char* s, char sep, u32* out, int max) {
    int n = 0;
    while (*s && n < max) {
        while (*s == ' ' || *s == sep) s++;
        const char* b = s; while (*s && *s != sep) s++;
        const char* e = s; while (e > b && e[-1] == ' ') e--;
        if (e > b) out[n++] = joaat(b, (int)(e - b));
    }
    return n;
}

static void loadSettings() {
    const char* s = "NeckLock";
    S.startEnabled = (int)GetPrivateProfileIntA(s, "StartEnabled", 1, g_iniPath);
    S.toggleKey    = (int)GetPrivateProfileIntA(s, "ToggleKey", 0x76, g_iniPath);      // F7
    S.aimKey       = (int)GetPrivateProfileIntA(s, "AimKey", 0x02, g_iniPath);         // right mouse
    char buf[64]; GetPrivateProfileStringA(s, "AimAt", "Neck", buf, sizeof(buf), g_iniPath);
    S.aimAt = ieq(buf, "Mix") ? AIM_MIX : ieq(buf, "Head") ? AIM_HEAD : (ieq(buf, "UpperChest") || ieq(buf, "Chest")) ? AIM_CHEST : AIM_NECK;
    S.smoothness   = clampi((int)GetPrivateProfileIntA(s, "Smoothness", 15, g_iniPath), 1, 100);
    GetPrivateProfileStringA(s, "Deadzone", "0.05", buf, sizeof(buf), g_iniPath);
    S.deadzone     = parseFloat(buf, 0.05f); if (S.deadzone < 0) S.deadzone = 0; if (S.deadzone > 2) S.deadzone = 2;
    S.fov          = clampi((int)GetPrivateProfileIntA(s, "FovDegrees", 15, g_iniPath), 1, 90);
    S.maxDist      = clampi((int)GetPrivateProfileIntA(s, "MaxDistance", 100, g_iniPath), 5, 500);
    GetPrivateProfileStringA(s, "FarAimAt", "UpperChest", buf, sizeof(buf), g_iniPath);
    S.farAimAt = ieq(buf, "Mix") ? AIM_MIX : ieq(buf, "Head") ? AIM_HEAD : ieq(buf, "Neck") ? AIM_NECK : AIM_CHEST;
    GetPrivateProfileStringA(s, "AnimalAimAt", "Head", buf, sizeof(buf), g_iniPath);
    S.animalAimAt = ieq(buf, "Neck") ? AIM_NECK : (ieq(buf, "UpperChest") || ieq(buf, "Chest")) ? AIM_CHEST : AIM_HEAD;
    S.smoothMs     = clampi((int)GetPrivateProfileIntA(s, "TargetSmoothingMs", 90, g_iniPath), 0, 500);
    GetPrivateProfileStringA(s, "HoldZone", "0.4", buf, sizeof(buf), g_iniPath);
    S.holdZone     = parseFloat(buf, 0.25f); if (S.holdZone < 0) S.holdZone = 0; if (S.holdZone > 5) S.holdZone = 5;
    GetPrivateProfileStringA(s, "NearZoneDegrees", "2.0", buf, sizeof(buf), g_iniPath);
    S.nearZone     = parseFloat(buf, 2.0f); if (S.nearZone < 0.1f) S.nearZone = 0.1f; if (S.nearZone > 20) S.nearZone = 20;
    { char hb[16]; GetPrivateProfileStringA(s, "AimHeightOffsetCm", "0", hb, sizeof(hb), g_iniPath); S.heightCm = clampi((int)parseFloat(hb, 0.0f), -40, 40); }
    S.animalSmoothMs = clampi((int)GetPrivateProfileIntA(s, "AnimalSmoothingMs", 200, g_iniPath), 0, 800);
    S.animalNearPct  = clampi((int)GetPrivateProfileIntA(s, "AnimalNearGainPercent", 20, g_iniPath), 5, 100);
    S.farSmoothMs  = clampi((int)GetPrivateProfileIntA(s, "FarSmoothingMs", 250, g_iniPath), 0, 800);
    S.leadFadeM    = clampi((int)GetPrivateProfileIntA(s, "LeadFadeDistance", 40, g_iniPath), 0, 500);
    S.holdPct      = clampi((int)GetPrivateProfileIntA(s, "HoldOnPointStrength", 60, g_iniPath), 0, 200);
    { char hb[16]; GetPrivateProfileStringA(s, "AnimalAimHeightOffsetCm", "0", hb, sizeof(hb), g_iniPath); S.animalHeightCm = clampi((int)parseFloat(hb, 0.0f), -40, 40); }
    S.telemetry    = (int)GetPrivateProfileIntA(s, "AimTelemetry", 1, g_iniPath); g_telOn = S.telemetry != 0;
    S.birdMode     = (int)GetPrivateProfileIntA(s, "FlyingBirdMode", 1, g_iniPath);
    S.birdSmoothMs = clampi((int)GetPrivateProfileIntA(s, "FlyingBirdSmoothingMs", 50, g_iniPath), 0, 500);
    S.birdNearPct  = clampi((int)GetPrivateProfileIntA(s, "FlyingBirdNearGainPercent", 60, g_iniPath), 5, 100);
    S.armedRule    = (int)GetPrivateProfileIntA(s, "OnlyArmedOrFightingPeople", 1, g_iniPath); g_armedRule = S.armedRule != 0;
    S.horseSteerMs = clampi((int)GetPrivateProfileIntA(s, "HorseSteerSmoothingMs", 80, g_iniPath), 0, 500);
    S.followHorsePct = clampi((int)GetPrivateProfileIntA(s, "FollowThroughOnHorsePercent", 60, g_iniPath), 0, 150);
    S.nudgeOnHorse  = (int)GetPrivateProfileIntA(s, "NudgeOnHorseback", 0, g_iniPath);
    S.nudgeDelayMs  = clampi((int)GetPrivateProfileIntA(s, "NudgeDelayMs", 150, g_iniPath), 0, 1000);
    S.latencyMs     = clampi((int)GetPrivateProfileIntA(s, "LeadLatencyMs", 50, g_iniPath), 0, 300);
    S.arrowSpeed    = clampi((int)GetPrivateProfileIntA(s, "ArrowSpeed", 60, g_iniPath), 0, 300);
    S.arrowDropPct  = clampi((int)GetPrivateProfileIntA(s, "ArrowDropPercent", 100, g_iniPath), 0, 300);
    S.nudge         = (int)GetPrivateProfileIntA(s, "ManualNudge", 1, g_iniPath);
    S.nudgeHoldMs   = clampi((int)GetPrivateProfileIntA(s, "NudgeHoldMs", 1500, g_iniPath), 0, 10000);
    S.nudgeReturnMs = clampi((int)GetPrivateProfileIntA(s, "NudgeReturnMs", 700, g_iniPath), 0, 5000);
    S.nudgeThreshPct= clampi((int)GetPrivateProfileIntA(s, "NudgeStickThresholdPercent", 30, g_iniPath), 2, 90);
    S.nudgeMaxCm    = clampi((int)GetPrivateProfileIntA(s, "NudgeMaxCm", 80, g_iniPath), 5, 500);
    S.followPct = clampi((int)GetPrivateProfileIntA(s, "FollowThroughPercent", 100, g_iniPath), 0, 150);
    S.quietGameAssist = (int)GetPrivateProfileIntA(s, "QuietGameAimAssist", 1, g_iniPath);
    { char sb[16]; GetPrivateProfileStringA(s, "SnakeAim", "Off", sb, sizeof(sb), g_iniPath);
      S.snakeMode = ieq(sb, "Head") ? 1 : ieq(sb, "Body") ? 2 : 0; }
    S.snakeSmoothMs = clampi((int)GetPrivateProfileIntA(s, "SnakeSmoothingMs", 400, g_iniPath), 0, 1000);
    g_ridOff = clampi((int)GetPrivateProfileIntA(s, "IgnoreRiderlessHorseSeconds", 120, g_iniPath), 0, 3600);
    { char sb2[16]; GetPrivateProfileStringA(s, "SmallAnimalAimAt", "Head", sb2, sizeof(sb2), g_iniPath); S.smallBody = ieq(sb2, "Body") ? 1 : 0; }
    { char bb[16]; GetPrivateProfileStringA(s, "FlyingBirdAimAt", "Body", bb, sizeof(bb), g_iniPath); S.birdBody = ieq(bb, "Body") ? 1 : 0; }
    S.animalHorseLeadMs = clampi((int)GetPrivateProfileIntA(s, "AnimalHorsebackLeadMs", 90, g_iniPath), 0, 400);
    S.stepHitboxes = (int)GetPrivateProfileIntA(s, "StickStepsHitboxes", 0, g_iniPath);
    S.stepInvertY  = (int)GetPrivateProfileIntA(s, "StepInvertUpDown", 0, g_iniPath);
    S.stepHoldMs   = clampi((int)GetPrivateProfileIntA(s, "StepHoldToFreeAimMs", 700, g_iniPath), 150, 5000);
    S.horseAnimalPct = clampi((int)GetPrivateProfileIntA(s, "HorsebackAnimalAimPercent", 100, g_iniPath), 0, 100);
    S.horseKeepNudge = (int)GetPrivateProfileIntA(s, "HorsebackKeepAdjustment", 0, g_iniPath);
    S.deadEyeAny   = (int)GetPrivateProfileIntA(s, "DeadEyeAnyTarget", 1, g_iniPath);
    S.focusUnarmed = (int)GetPrivateProfileIntA(s, "FocusWithoutWeapon", 1, g_iniPath);
    S.exactAim     = (int)GetPrivateProfileIntA(s, "ExactAim", 0, g_iniPath);
    S.stepOnHorse  = (int)GetPrivateProfileIntA(s, "StepOnHorseback", 0, g_iniPath);
    S.smallBodyHorse = (int)GetPrivateProfileIntA(s, "SmallAnimalBodyOnHorseback", 1, g_iniPath);
    { char hb[16]; GetPrivateProfileStringA(s, "HorseAimHeightOffsetCm", "0", hb, sizeof(hb), g_iniPath); S.horseHeightCm = clampi((int)parseFloat(hb, 0.0f), -40, 40); }
    { char hb[16]; GetPrivateProfileStringA(s, "HorseAnimalAimHeightOffsetCm", "0", hb, sizeof(hb), g_iniPath); S.horseAnimalHeightCm = clampi((int)parseFloat(hb, 0.0f), -40, 40); }
    S.bobCancelPct = clampi((int)GetPrivateProfileIntA(s, "HorseBobCancelPercent", 40, g_iniPath), 0, 100);
    S.steadyCm     = clampi((int)GetPrivateProfileIntA(s, "HorseSteadyZoneCm", 12, g_iniPath), 0, 60);
    S.squeezeAssist= (int)GetPrivateProfileIntA(s, "HorseTriggerSqueezeAssist", 1, g_iniPath);
    S.fastPct      = clampi((int)GetPrivateProfileIntA(s, "FastAnimalAimPercent", 60, g_iniPath), 0, 100);
    S.fastSpeed    = clampi((int)GetPrivateProfileIntA(s, "FastAnimalSpeed", 7, g_iniPath), 0, 30);
    S.chargePct    = clampi((int)GetPrivateProfileIntA(s, "ChargingAnimalAimPercent", 60, g_iniPath), 0, 100);
    S.chargeDist   = clampi((int)GetPrivateProfileIntA(s, "ChargingAnimalDistance", 20, g_iniPath), 0, 100);
    S.headSettleMs = clampi((int)GetPrivateProfileIntA(s, "AnimalHeadSettleMs", 350, g_iniPath), 0, 2000);
    S.animalMaxLeadCm = clampi((int)GetPrivateProfileIntA(s, "AnimalMaxLeadCm", 50, g_iniPath), 0, 1000);
    S.mixHoldMs = clampi((int)GetPrivateProfileIntA(s, "MixHoldDuringRapidFireMs", 1200, g_iniPath), 0, 5000);
    S.smallSmoothMs = clampi((int)GetPrivateProfileIntA(s, "SmallAnimalSmoothingMs", 80, g_iniPath), 0, 1000);
    S.stickSwitch = (int)GetPrivateProfileIntA(s, "SwitchTargetWithStick", 1, g_iniPath);
    S.smallPenaltyPct = clampi((int)GetPrivateProfileIntA(s, "SmallAnimalPriorityPenaltyPercent", 200, g_iniPath), 100, 500);
    S.holdHorsePct = clampi((int)GetPrivateProfileIntA(s, "HoldOnPointStrengthOnHorse", 10, g_iniPath), 0, 200);
    S.levelAfterLock = (int)GetPrivateProfileIntA(s, "LevelCameraAfterLock", 1, g_iniPath);
    S.animalNearHorseCm = clampi((int)GetPrivateProfileIntA(s, "AnimalGentleZoneOnHorseCm", 60, g_iniPath), 0, 500);
    S.birdFootLeadMs = clampi((int)GetPrivateProfileIntA(s, "FlyingBirdOnFootLeadMs", 30, g_iniPath), 0, 300);
    S.noHorses = (int)GetPrivateProfileIntA(s, "NeverTargetHorses", 1, g_iniPath);
    S.birdHorseLeadMs = clampi((int)GetPrivateProfileIntA(s, "FlyingBirdHorsebackLeadMs", 60, g_iniPath), 0, 300);
    S.smallNoOffset = (int)GetPrivateProfileIntA(s, "SmallAnimalsNoHeightOffset", 1, g_iniPath);
    S.animalInfo   = (int)GetPrivateProfileIntA(s, "ShowAnimalInfo", 1, g_iniPath);
    S.recoilMs     = clampi((int)GetPrivateProfileIntA(s, "RecoilRecoveryMs", 350, g_iniPath), 0, 2000);
    S.animalNearCm = clampi((int)GetPrivateProfileIntA(s, "AnimalGentleZoneCm", 40, g_iniPath), 0, 500);
    S.minHumanDist = clampi((int)GetPrivateProfileIntA(s, "MinDistancePeople", 3, g_iniPath), 0, 20);
    S.gunsOnly     = (int)GetPrivateProfileIntA(s, "OnlyWithGunsAndBows", 1, g_iniPath);
    S.bowLock      = (int)GetPrivateProfileIntA(s, "LockWithBow", 0, g_iniPath);
    S.stickyMs     = clampi((int)GetPrivateProfileIntA(s, "StickyTargetMs", 1200, g_iniPath), 0, 5000);
    S.nearGain     = (float)clampi((int)GetPrivateProfileIntA(s, "NearGainPercent", 35, g_iniPath), 5, 100) / 100.0f;
    S.farDist      = clampi((int)GetPrivateProfileIntA(s, "FarDistance", 35, g_iniPath), 0, 500);
    GetPrivateProfileStringA(s, "MaxTurnSpeed", "120", buf, sizeof(buf), g_iniPath);
    S.maxTurn      = parseFloat(buf, 120.0f); if (S.maxTurn < 5) S.maxTurn = 5; if (S.maxTurn > 2000) S.maxTurn = 2000;
    S.rampMs       = clampi((int)GetPrivateProfileIntA(s, "LockOnRampMs", 250, g_iniPath), 0, 2000);
    GetPrivateProfileStringA(s, "LeadFrames", "1.0", buf, sizeof(buf), g_iniPath);
    S.lead         = parseFloat(buf, 1.0f); if (S.lead < 0) S.lead = 0; if (S.lead > 5) S.lead = 5;
    S.humans       = (int)GetPrivateProfileIntA(s, "TargetHumans", 1, g_iniPath);
    S.animals      = (int)GetPrivateProfileIntA(s, "TargetAnimals", 1, g_iniPath);
    S.hostileOnly  = (int)GetPrivateProfileIntA(s, "OnlyHostilePeople", 1, g_iniPath);
    S.visibleOnly  = (int)GetPrivateProfileIntA(s, "VisibleTargetsOnly", 1, g_iniPath);
    S.showMsg      = (int)GetPrivateProfileIntA(s, "ShowOnOffMessage", 1, g_iniPath);
    S.padAim       = (int)GetPrivateProfileIntA(s, "ControllerEnabled", 1, g_iniPath);
    char lst[256];
    GetPrivateProfileStringA(s, "ControllerAim", "INPUT_AIM,INPUT_HORSE_AIM", lst, sizeof(lst), g_iniPath);
    S.nPadAim = parseControls(lst, ',', S.padAimHash, 4);
    GetPrivateProfileStringA(s, "ControllerToggle", "INPUT_FRONTEND_LB+INPUT_FRONTEND_RB", lst, sizeof(lst), g_iniPath);
    S.nPadToggle = parseControls(lst, '+', S.padToggleHash, 4);
    S.padToggleHoldMs = clampi((int)GetPrivateProfileIntA(s, "ControllerToggleHoldMs", 1000, g_iniPath), 0, 5000);

    char m[300]; m[0] = 0;
    scat(m, "Settings: aimAt=", 300); scat(m, S.aimAt == AIM_MIX ? "Mix" : S.aimAt == AIM_HEAD ? "Head" : S.aimAt == AIM_CHEST ? "UpperChest" : "Neck", 300);
    scat(m, " smoothness=", 300); sint(m, S.smoothness, 300);
    scat(m, " deadzone(x1000)=", 300); sint(m, (long long)(S.deadzone * 1000), 300);
    scat(m, " fov=", 300); sint(m, S.fov, 300);
    scat(m, " maxDist=", 300); sint(m, S.maxDist, 300);
    scat(m, " farDist=", 300); sint(m, S.farDist, 300);
    scat(m, " farAimAt=", 300); scat(m, S.farAimAt == AIM_MIX ? "Mix" : S.farAimAt == AIM_HEAD ? "Head" : S.farAimAt == AIM_CHEST ? "UpperChest" : "Neck", 300);
    scat(m, " maxTurn=", 300); sint(m, (long long)S.maxTurn, 300);
    scat(m, " rampMs=", 300); sint(m, S.rampMs, 300);
    scat(m, " animalAimAt=", 300); scat(m, S.animalAimAt == AIM_HEAD ? "Head" : S.animalAimAt == AIM_CHEST ? "UpperChest" : "Neck", 300);
    scat(m, " hostileOnly=", 300); sint(m, S.hostileOnly, 300);
    scat(m, " nudgeOnHorse=", 300); sint(m, S.nudgeOnHorse, 300);
    scat(m, " latencyMs=", 300); sint(m, S.latencyMs, 300); scat(m, " arrowSpeed=", 300); sint(m, S.arrowSpeed, 300);
    scat(m, " nudge=", 300); sint(m, S.nudge, 300); scat(m, " nudgeHold=", 300); sint(m, S.nudgeHoldMs, 300);
    scat(m, " followThrough=", 300); sint(m, S.followPct, 300); scat(m, "/horse ", 300); sint(m, S.followHorsePct, 300);
    scat(m, " quietGameAssist=", 300); sint(m, S.quietGameAssist, 300);
    scat(m, " snakeAim=", 300); scat(m, S.snakeMode == 1 ? "Head" : S.snakeMode == 2 ? "Body" : "Off", 300);
    scat(m, " minHumanDist=", 300); sint(m, S.minHumanDist, 300);
    scat(m, " gunsOnly=", 300); sint(m, S.gunsOnly, 300);
    scat(m, " farSmoothMs=", 300); sint(m, S.farSmoothMs, 300);
    scat(m, " leadFade=", 300); sint(m, S.leadFadeM, 300);
    scat(m, " heightCm=", 300); sint(m, S.heightCm, 300);
    scat(m, " holdOnPoint=", 300); sint(m, S.holdPct, 300);
    scat(m, " stickyMs=", 300); sint(m, S.stickyMs, 300);
    scat(m, " smoothMs=", 300); sint(m, S.smoothMs, 300);
    scat(m, " holdZone(x100)=", 300); sint(m, (long long)(S.holdZone * 100), 300);
    scat(m, " lead(x10)=", 300); sint(m, (long long)(S.lead * 10), 300);
    scat(m, " humans=", 300); sint(m, S.humans, 300);
    scat(m, " animals=", 300); sint(m, S.animals, 300);
    scat(m, " visibleOnly=", 300); sint(m, S.visibleOnly, 300);
    scat(m, " toggleKey=", 300); sint(m, S.toggleKey, 300);
    scat(m, " aimKey=", 300); sint(m, S.aimKey, 300);
    scat(m, " controller=", 300); sint(m, S.padAim, 300);
    scat(m, " padAimInputs=", 300); sint(m, S.nPadAim, 300);
    scat(m, " padToggleInputs=", 300); sint(m, S.nPadToggle, 300);
    logLine(m);
}

// ---------------------------------------------------------------- targeting
// Bone preference lists (first one that exists on the body wins)
static const char* NECK_BONES[]  = { "SKEL_Neck1", "SKEL_Neck0", "SKEL_Neck", "SKEL_Spine3", "SKEL_Head", 0 };
static const char* CHEST_BONES[] = { "SKEL_Spine3", "SKEL_Spine2", "SKEL_Neck1", "SKEL_Spine1", 0 };
static const char* HEAD_BONES[]  = { "SKEL_Head", "SKEL_Neck1", "SKEL_Spine3", 0 };
static const char* LSHOULDER_BONES[] = { "SKEL_L_Clavicle", "SKEL_L_UpperArm", "SKEL_Spine3", 0 };
static const char* RSHOULDER_BONES[] = { "SKEL_R_Clavicle", "SKEL_R_UpperArm", "SKEL_Spine3", 0 };

static bool aimPoint(int ped, V3* out, const char** used, int mode) {
    const char** list = mode == AIM_HEAD ? HEAD_BONES : mode == AIM_CHEST ? CHEST_BONES :
                        mode == AIM_LSHOULDER ? LSHOULDER_BONES : mode == AIM_RSHOULDER ? RSHOULDER_BONES : NECK_BONES;
    for (int i = 0; list[i]; i++) {
        int idx = BONE_INDEX(ped, list[i]);
        if (idx >= 0) { *out = BONE_POS(ped, idx); if (out->x != 0 || out->y != 0 || out->z != 0) { *used = list[i]; return true; } }
    }
    V3 c = COORDS(ped); c.z += 0.45f; *out = c; *used = "body centre"; return true;
}

// Angle errors (degrees) between camera direction and the direction to point t
static void angleTo(V3 cam, V3 rot, V3 t, float* dYaw, float* dPitch) {
    float dx = t.x - cam.x, dy = t.y - cam.y, dz = t.z - cam.z;
    float yaw = deg(atan2f_(-dx, dy));
    float pitch = deg(atan2f_(dz, sqrtf_(dx * dx + dy * dy)));
    *dYaw = wrap180(yaw - rot.z);
    *dPitch = pitch - rot.x;
}

static bool IS_PED_IN_COMBAT(int p, int t)    { return B(NC(0x4859F1FC66A6278EULL, (u64)p, (u64)t)); }
static int  REL_BETWEEN(int a, int b)         { return I(NC(0xEBA5AD3A0EAF7121ULL, (u64)a, (u64)b)); }
static bool DECOR_EXIST(int e, const char* n) { return B(NC(0xD9D1CDBF3464DCDFULL, (u64)e, (u64)n)); }

// A person counts as a fight target when they're fighting you, hate you (gang members, lawmen while you're
// wanted, bounty hunters) or are marked as criminals (Bandit Hideouts' bandits).
static bool pedHasGunOrBow(int p) {
    static u64 w; w = 0;
    NC(0x3A87E44BB9A01D54ULL, (u64)p, (u64)&w, 0, 0, 0);                   // GET_CURRENT_PED_WEAPON
    u32 h = (u32)w;
    return B(NC(0x705BE297EEBDB95DULL, (u64)h)) || B(NC(0xC4DEC3CA8C365A5DULL, (u64)h));   // gun || bow
}
// A person is a target when they're fighting you, or when they're hostile/criminal AND holding a gun or bow.
// (An unarmed escaped prisoner in chains, for example, is left alone so you can shoot the chains.)
// Horses, mules and donkeys: the game's own animal type name (as shown by the animal label)
static bool streq(const char* a, const char* b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static bool isHorseLike(int p) {
    static int lastP = 0; static bool lastR = false;
    if (p == lastP) return lastR;
    u32 at = (u32)*NC(0x964000D355219FC0ULL, (u64)p);                       // _GET_PED_ANIMAL_TYPE
    bool r = false;
    if (at) {
        const char* t = (const char*)*NC(0xBD5DD5EAE2B6CE14ULL, (u64)at);   // GET_STRING_FROM_HASH_KEY
        if (t) r = streq(t, "Horse") || streq(t, "Mule") || streq(t, "Donkey");
    }
    lastP = p; lastR = r; return r;
}
static bool hostileHuman(int p, int me) {
    if (IS_PED_IN_COMBAT(p, me)) return true;
    int r1 = REL_BETWEEN(p, me), r2 = REL_BETWEEN(me, p);                  // 4 = dislike, 5 = hate
    // Mission enemies (O'Driscolls, Lemoyne Raiders...) often only "dislike" you until the shooting starts, or are
    // fighting your gang rather than you: count them when they're in a fight with anyone, or hate you outright.
    // 4 = dislike, 5 = hate, 6 = the game's "wanted/enemy" level: far-off enemies sit at 4 or 6 until they engage.
    // With the armed rule on (default) they also need a gun or bow, which keeps grumpy unarmed townsfolk out.
    bool hostile = r1 >= 5 || r2 >= 5 || DECOR_EXIST(p, "bIsCriminal") ||
                   ((r1 >= 4 || r2 >= 4) && (IS_PED_IN_COMBAT(p, 0) || g_armedRule));
    if (!hostile) return false;
    return !g_armedRule || pedHasGunOrBow(p);
}

// Only guns and bows get the lock - not fists, knives, other melee weapons, the lasso or throwables
// The game's own velocity for an entity (metres/second): exact and lag-free, unlike frame-to-frame differences
static V3 ENTITY_VELOCITY(int e) { u64* r = NC(0x4805D2B1D8CF94A9ULL, (u64)e, 0); float* f = (float*)r; V3 v; v.x = f[0]; v.y = f[2]; v.z = f[4]; return v; }
static bool holdingBow(int me) {
    static u64 w; w = 0;
    NC(0x3A87E44BB9A01D54ULL, (u64)me, (u64)&w, 0, 0, 0);
    return B(NC(0xC4DEC3CA8C365A5DULL, (u64)(u32)w));                         // IS_WEAPON_BOW
}
static float GET_ENTITY_SPEED(int e) { return Fl(NC(0xFB6BA510A533DF81ULL, (u64)e)); }
static bool g_focus = false;   // aiming with no weapon in hand: look at / study anyone or anything
static bool holdingNothing(int me) {
    static u64 w; w = 0;
    NC(0x3A87E44BB9A01D54ULL, (u64)me, (u64)&w, 0, 0, 0);
    return (u32)w == 0 || (u32)w == 0xA2719263u;                               // WEAPON_UNARMED
}
static bool holdingGunOrBow(int me) {
    static u64 w; w = 0;
    NC(0x3A87E44BB9A01D54ULL, (u64)me, (u64)&w, 0, 0, 0);                    // GET_CURRENT_PED_WEAPON(ped, &hash, p2, attachPoint 0 = hand, p4)
    u32 h = (u32)w;
    return B(NC(0x705BE297EEBDB95DULL, (u64)h)) || B(NC(0xC4DEC3CA8C365A5DULL, (u64)h));   // IS_WEAPON_A_GUN || IS_WEAPON_BOW
}

// In a fist fight or grapple: holding a gun doesn't matter then, the lock must stay out of it
// The game's own lock-on (aim assist) pulls toward the body. While NeckLock holds a target it is switched
// off, and it is always switched back on as soon as NeckLock lets go.
static float CTRL_NORMAL(u32 h) { return *(float*)NC(0xEC3C9B8D5327B563ULL, 0, (u64)h); }   // GET_CONTROL_NORMAL(0, action)
static bool g_lockonOff = false;
static void gameLockon(bool on) {
    if (on == !g_lockonOff) return;
    NC(0x462AA1973CBBA75EULL, (u64)PLAYER_ID(), on ? 1 : 0);          // SET_PLAYER_LOCKON(player, toggle)
    g_lockonOff = !on;
}

static bool inMeleeOrGrapple(int me) {
    if (B(NC(0x0E99E3BF11BB6367ULL, (u64)me))) return true;                  // GET_PED_IS_GRAPPLING
    if (B(NC(0x3BDFCF25B58B0415ULL, (u64)me))) return true;                  // GET_PED_IS_BEING_GRAPPLED
    if (I(NC(0x18A3E9EE1297FD39ULL, (u64)me)) != 0) return true;             // GET_MELEE_TARGET_FOR_PED
    return false;
}

// Horses (or any animal) someone is riding are never targets: aim at the rider, not the horse's head
// A horse stays excluded for a while after its rider gets off or is shot, so the lock doesn't jump to the
// riderless horse after you drop the rider.
static int g_mounts[128]; static DWORD g_mountSeen[128]; static int g_nMounts = 0;
static void noteRidden(int m, DWORD now) {
    if (!m) return;
    for (int i = 0; i < g_nMounts; i++) if (g_mounts[i] == m) { g_mountSeen[i] = now; return; }
    int slot = g_nMounts;
    if (g_nMounts < 128) g_nMounts++;
    else { slot = 0; for (int i = 1; i < 128; i++) if ((int)(g_mountSeen[i] - g_mountSeen[slot]) < 0) slot = i; }
    g_mounts[slot] = m; g_mountSeen[slot] = now;
}
static bool isRidden(int p) {
    DWORD now = GetTickCount();
    for (int i = 0; i < g_nMounts; i++) if (g_mounts[i] == p && (int)(now - g_mountSeen[i]) < g_ridOff * 1000) return true;
    return false;
}
// Your own horses: active, saddle and temporary horse, plus the last few you rode yourself. Never targets.
static int g_myRode[8]; static int g_nMyRode = 0;
static void noteMyHorse(int m) {
    if (!m) return;
    for (int i = 0; i < g_nMyRode; i++) if (g_myRode[i] == m) return;
    if (g_nMyRode < 8) g_myRode[g_nMyRode++] = m;
    else { for (int i = 1; i < 8; i++) g_myRode[i - 1] = g_myRode[i]; g_myRode[7] = m; }
}
static bool isMyHorse(int p) {
    int pl = PLAYER_ID();
    if (p == I(NC(0x46FA0AE18F4C7FA9ULL, (u64)pl))) return true;   // _GET_ACTIVE_HORSE_FOR_PLAYER
    if (p == I(NC(0xB48050D326E9A2F3ULL, (u64)pl))) return true;   // _GET_SADDLE_HORSE_FOR_PLAYER
    if (p == I(NC(0xD3F7445CEA2E5035ULL, (u64)pl))) return true;   // _GET_TEMP_PLAYER_HORSE
    for (int i = 0; i < g_nMyRode; i++) if (g_myRode[i] == p) return true;
    return false;
}

// Dead Eye (DeadEyeAnyTarget=1): lock on to anything you point at - calm townsfolk, any animal, horses, snakes
static bool g_deadEye = false;
static bool validTarget(int p, int me, V3 myPos, bool needLos = true) {
    if (p == me || !DOES_ENTITY_EXIST(p) || IS_PED_A_PLAYER(p)) return false;
    if (IS_ENTITY_DEAD(p) || IS_PED_DEAD_OR_DYING(p)) return false;
    bool human = IS_PED_HUMAN(p);
    if (human && !S.humans) return false;
    if (!human && !S.animals) return false;
    V3 c = COORDS(p);
    float dx = c.x - myPos.x, dy = c.y - myPos.y, dz = c.z - myPos.z;
    float d2 = dx * dx + dy * dy + dz * dz;
    if (d2 > (float)S.maxDist * S.maxDist) return false;
    if (!human && d2 < 16.0f) return false;          // never your own horse / an animal right beside you
    if (!human && isMyHorse(p)) return false;        // never your own horse
    if (!human && !g_deadEye && S.noHorses && isHorseLike(p)) return false;   // nor any horse, mule or donkey (wagon teams, loose horses)
    if (!human && !g_deadEye && isRidden(p)) return false;         // a horse with a rider: the rider is the target
    if (!human && !g_deadEye && S.snakeMode == 0 && isSnake(p)) return false;   // snakes: leave them to the game's aim
    if (!human && isFish(p)) return false;                           // fish: never
    if (human && d2 < (float)S.minHumanDist * S.minHumanDist) return false;   // too close: fist range, the angle swings wildly
    if (needLos && S.visibleOnly && !HAS_CLEAR_LOS(me, p)) return false;
    if (human && S.hostileOnly && !g_deadEye && !hostileHuman(p, me)) return false;
    return true;
}

#define MAX_PEDS 512
static int g_peds[MAX_PEDS];

// Smallest angle (degrees) between the crosshair and either the ped's body centre or its aim bone
static u32 g_lastKindModel = 0; static DWORD g_lastKindAt = 0;
// A crosshair switch needs the new target to stay nearest the crosshair for 250 ms, so sweeping past one doesn't grab it
static bool dwellOk(int cand, DWORD now) {
    static int dc = 0; static DWORD since = 0, last = 0;
    if (cand != dc || now - last > 150) { dc = cand; since = now; }
    last = now;
    return (int)(now - since) >= 250;
}
static float crossAngle(int p, V3 cam, V3 rot) {
    float ey, ep, a, b;
    V3 c = COORDS(p);
    angleTo(cam, rot, c, &ey, &ep); a = sqrtf_(ey * ey + ep * ep);
    V3 pt; const char* bn;
    aimPoint(p, &pt, &bn, IS_PED_HUMAN(p) ? (S.aimAt == AIM_MIX ? AIM_NECK : S.aimAt) : S.animalAimAt);
    angleTo(cam, rot, pt, &ey, &ep); b = sqrtf_(ey * ey + ep * ep);
    return a < b ? a : b;
}

#ifdef NECKLOCK_CORE
// Hot-reloadable core: the main loop runs in its own fiber. wait() hands control back to the loader, which
// calls ScriptHook's wait and resumes this fiber on the next frame.
static void* g_coreFiber = 0; static void* g_hostFiber = 0;
static void wait(int ms) {
    DWORD until = GetTickCount() + (DWORD)(ms > 0 ? ms : 0);
    do { SwitchToFiber(g_hostFiber); } while (ms > 0 && (int)(GetTickCount() - until) < 0);
}
#else
static void wait(int ms) { sh_scriptWait((DWORD)ms); }
#endif
static volatile int g_coreBusy = 0;
static bool keyDown(int vk) { return vk > 0 && (GetAsyncKeyState(vk) & 0x8000) != 0; }
static int  ENTITY_HEALTH(int e) { return I(NC(0x82368787EA73C0F7ULL, (u64)e)); }

// ---------------------------------------------------------------- aim telemetry (for tuning from the log)
// One SHOT line per shot fired while locked, one LOCK summary per lock. Errors are measured between the
// crosshair and the target's real aim point (no lead), in cm on the target - i.e. where the bullet would go.
struct Tel {
    int target; const char* kind; DWORD start, settledAt; int frames, settledFrames;
    float distStart, distEnd, sumErrCm, maxErrCmSettled, sumSpeed, sumYCm, sumPCm, sumLat, sumMine, sumTurn; int mounted;
    int flipsY, flipsP; float lastY, lastP; int shots, hits, nudges;
};
static Tel T;
struct Pending { int target; DWORD at; int hp; const char* kind; int dist; int errCm; int yCm; int pCm; int bow, pitch; int spd; int mounted; int used; };
static Pending PS[6];
static void telFlush(DWORD now) {
    if (!g_telOn || !T.target || T.frames < 10) { T.target = 0; return; }
    char m[300]; m[0] = 0;
    scat(m, "LOCK ", 300); scat(m, T.kind, 300);
    scat(m, " dist=", 300); sint(m, (long long)T.distStart, 300); scat(m, "->", 300); sint(m, (long long)T.distEnd, 300);
    scat(m, " ms=", 300); sint(m, (long long)(now - T.start), 300);
    scat(m, " settle=", 300); if (T.settledAt) sint(m, (long long)(T.settledAt - T.start), 300); else scat(m, "never", 300);
    scat(m, " avgErrCm=", 300); sint(m, (long long)(T.settledFrames ? T.sumErrCm / T.settledFrames : -1), 300);
    if (T.frames) {   // which way the target crosses your view (m/s, + = to the right) and how fast you're moving
        float lat = T.sumLat / T.frames; scat(m, " moving=", 300); scat(m, lat >= 0 ? "right" : "left", 300);
        sint(m, (long long)(lat >= 0 ? lat : -lat), 300); scat(m, "m/s me=", 300); sint(m, (long long)(T.sumMine / T.frames), 300); scat(m, "m/s", 300);
        // how fast you (or your horse) were turning; + = turning left (game headings grow anticlockwise)
        scat(m, " turn=", 300); sint(m, (long long)(T.sumTurn / T.frames), 300); scat(m, "deg/s", 300);
    }
    if (T.settledFrames) { scat(m, " (right=", 300); sint(m, (long long)(T.sumYCm / T.settledFrames), 300); scat(m, " up=", 300); sint(m, (long long)(T.sumPCm / T.settledFrames), 300); scat(m, ")", 300); }
    scat(m, " maxErrCm=", 300); sint(m, (long long)T.maxErrCmSettled, 300);
    float secs = (float)(now - T.start) / 1000.0f; if (secs < 0.1f) secs = 0.1f;
    scat(m, " wobble/s=", 300); sint(m, (long long)(((float)(T.flipsY + T.flipsP)) / secs), 300);
    scat(m, " tgtSpeed=", 300); sint(m, (long long)(T.sumSpeed / T.frames), 300);
    scat(m, T.mounted ? " horseback" : " onfoot", 300);
    scat(m, " shots=", 300); sint(m, T.shots, 300); scat(m, " hits=", 300); sint(m, T.hits, 300);
    if (T.nudges) { scat(m, " nudged", 300); }
    logLine(m);
    T.target = 0;
}
static float g_latMs = 0, g_mySpeed = 0, g_turnDps = 0;
static void telFrame(int target, const char* kind, float dist, float trueErrDeg, float ey, float ep, float relSpeed, bool mounted, DWORD now) {
    if (!g_telOn) return;
    if (T.target != target) {
        telFlush(now);
        T.target = target; T.kind = kind; T.start = now; T.settledAt = 0; T.frames = T.settledFrames = 0;
        T.distStart = dist; T.sumErrCm = 0; T.sumYCm = T.sumPCm = 0; T.sumLat = T.sumMine = T.sumTurn = 0; T.maxErrCmSettled = 0; T.sumSpeed = 0; T.mounted = mounted ? 1 : 0;
        T.flipsY = T.flipsP = 0; T.lastY = ey; T.lastP = ep; T.shots = T.hits = T.nudges = 0;
    }
    T.frames++; T.distEnd = dist; T.sumSpeed += relSpeed; T.sumLat += g_latMs; T.sumMine += g_mySpeed; T.sumTurn += g_turnDps; if (mounted) T.mounted = 1;
    float errCm = trueErrDeg * 0.017453f * dist * 100.0f;
    if (!T.settledAt && trueErrDeg < 1.0f) T.settledAt = now;
    if (T.settledAt) {
        T.settledFrames++; T.sumErrCm += errCm; T.sumYCm += ey * 0.017453f * dist * 100.0f; T.sumPCm += ep * 0.017453f * dist * 100.0f; if (errCm > T.maxErrCmSettled) T.maxErrCmSettled = errCm;
        // wobble: error changing sign while close to the target = overshooting back and forth / circling
        if (trueErrDeg < 3.0f) {
            if ((ey > 0.05f && T.lastY < -0.05f) || (ey < -0.05f && T.lastY > 0.05f)) T.flipsY++;
            if ((ep > 0.05f && T.lastP < -0.05f) || (ep < -0.05f && T.lastP > 0.05f)) T.flipsP++;
        }
    }
    T.lastY = ey; T.lastP = ep;
}
static void telShot(int target, const char* kind, float dist, float trueErrDeg, float ty, float tp, float relSpeed, bool mounted, DWORD now) {
    if (!g_telOn) return;
    if (T.target == target) T.shots++;
    for (int i = 0; i < 6; i++) if (!PS[i].used) {
        Pending& q = PS[i]; q.used = 1; q.target = target; q.at = now; q.hp = ENTITY_HEALTH(target); q.kind = kind;
        q.dist = (int)dist; q.errCm = (int)(trueErrDeg * 0.017453f * dist * 100.0f);
        q.yCm = (int)(ty * 0.017453f * dist * 100.0f); q.pCm = (int)(tp * 0.017453f * dist * 100.0f);
        q.spd = (int)relSpeed; q.mounted = mounted ? 1 : 0;
        q.bow = holdingBow(PLAYER_PED_ID()) ? 1 : 0; q.pitch = (int)CAM_REL_PITCH(); return;
    }
}
static void telPending(DWORD now) {
    for (int i = 0; i < 6; i++) if (PS[i].used && (int)(now - PS[i].at) >= 400) {
        Pending& q = PS[i]; q.used = 0;
        bool hit = !DOES_ENTITY_EXIST(q.target) || IS_ENTITY_DEAD(q.target) || ENTITY_HEALTH(q.target) < q.hp;
        if (hit && T.target == q.target) T.hits++;
        char m[220]; m[0] = 0;
        scat(m, "SHOT ", 220); scat(m, q.kind, 220); scat(m, " dist=", 220); sint(m, q.dist, 220);
        scat(m, " errCm=", 220); sint(m, q.errCm, 220);
        scat(m, " (right=", 220); sint(m, q.yCm, 220); scat(m, " up=", 220); sint(m, q.pCm, 220); scat(m, ")", 220);
        scat(m, " tgtSpeed=", 220); sint(m, q.spd, 220); scat(m, q.mounted ? " horseback" : " onfoot", 220);
        scat(m, q.bow ? " bow" : " gun", 220); scat(m, " camPitch=", 220); sint(m, q.pitch, 220);
        scat(m, hit ? " HIT" : " MISS", 220);
        logLine(m);
    }
}

static void scriptMain() {
    logLine("Script started");
    loadSettings();
    bool enabled = S.startEnabled != 0;
    bool toggleWasDown = false;
    int msgUntil = 0, frame = 0;
    int target = 0, lastTarget = 0; const char* lastBone = 0; DWORD badSince = 0, lastScan = 0, manualAt = 0, pushSince = 0; bool manual = false; float nudgeY0 = 0, nudgeP0 = 0;
    u32 hLookLR = joaat("INPUT_LOOK_LR", 13), hLookUD = joaat("INPUT_LOOK_UD", 13);
    u32 hAttack = joaat("INPUT_ATTACK", 12); bool fireWas = false;
    int ffTarget = 0; bool ffValid = false; float ffPrevY = 0, ffPrevP = 0, ffSmY = 0, ffSmP = 0; V3 myVel = {0,0,0}; float hSy = 0, hSp = 0; int farTarget = 0; bool isFar = false;
    DWORD lastTick = GetTickCount(), lockTick = 0; V3 fPt = {0,0,0}, fVel = {0,0,0}; bool havePrev = false; float iy = 0, ip = 0;

    for (;;) {
        g_coreBusy = (target != 0);
        wait(0);
        frame++;
        { DWORD tnow2 = GetTickCount(); telPending(tnow2); if (T.target && T.target != target) telFlush(tnow2); }

        // Toggle
        bool padChord = false;
        if (S.padAim && S.nPadToggle > 0) {
            padChord = true;
            for (int i = 0; i < S.nPadToggle; i++) if (!CTRL_PRESSED(S.padToggleHash[i])) { padChord = false; break; }
        }
        // controller: the buttons must be held together for ControllerToggleHoldMs; fires once per hold
        static DWORD chordSince = 0; static bool chordFired = false;
        bool chordGo = false;
        if (padChord) {
            DWORD tn = GetTickCount();
            if (!chordSince) chordSince = tn;
            if (!chordFired && (int)(tn - chordSince) >= S.padToggleHoldMs) { chordGo = true; chordFired = true; }
        } else { chordSince = 0; chordFired = false; }
        bool keyNow = keyDown(S.toggleKey);
        bool tDown = keyNow || chordGo;
        if ((keyNow && !toggleWasDown) || chordGo) {
            enabled = !enabled; msgUntil = frame + 120; target = 0;
            logLine(enabled ? "Toggled ON" : "Toggled OFF");
            if (enabled) { loadSettings(); logLine("Settings reloaded from NeckLock.ini"); }
        }
        toggleWasDown = keyNow;
        if (S.showMsg && frame < msgUntil)
            drawText(enabled ? "NeckLock ON" : "NeckLock OFF", 0.44f, 0.88f, enabled ? 255 : 230, enabled ? 255 : 60, enabled ? 255 : 60, 0.45f);

        if (!enabled) { gameLockon(true); continue; }
        int player = PLAYER_ID(), me = PLAYER_PED_ID();
        if (!IS_PLAYER_PLAYING(player) || IS_ENTITY_DEAD(me) || !IS_GAMEPLAY_CAM_RENDERING()) { target = 0; gameLockon(true); continue; }
        bool aiming = keyDown(S.aimKey);
        if (!aiming && S.padAim) for (int i = 0; i < S.nPadAim && !aiming; i++) aiming = CTRL_PRESSED(S.padAimHash[i]);
        bool focusNow = false;
        if (aiming && S.gunsOnly && !holdingGunOrBow(me)) {
            // No weapon in hand: focus mode (FocusWithoutWeapon) - follow whatever you look at, to study a pelt or
            // keep an eye on someone. Knives, lassos and throwables still get nothing.
            if (S.focusUnarmed && holdingNothing(me)) focusNow = true; else aiming = false;
        }
        if (focusNow != g_focus) { g_focus = focusNow; logLine(focusNow ? "Focus (no weapon): any target" : "Focus over"); }
        if (aiming && !S.bowLock && holdingBow(me)) aiming = false;          // bows: free aim (LockWithBow=0)
        if (aiming && inMeleeOrGrapple(me)) aiming = false;
        { // Dead Eye on? The game's flag (_IS_SPECIAL_ABILITY_ACTIVE) didn't show up in play, so also watch the Dead Eye
          // meter: it only drains while Dead Eye is running.
          static float lastMeter = -1; static DWORD lastDrop = 0;
          float meter = Fl(NC(0xA81D24AE0AF99A5EULL, (u64)player));          // _GET_PLAYER_DEAD_EYE
          DWORD tde = GetTickCount();
          if (lastMeter >= 0 && meter < lastMeter - 0.001f) lastDrop = tde;
          lastMeter = meter;
          bool byFlag = B(NC(0xB16223CB7DA965F0ULL, (u64)player));            // _IS_SPECIAL_ABILITY_ACTIVE
          bool byMeter = lastDrop && (int)(tde - lastDrop) < 600;
          bool deRaw = aiming && !g_focus && S.deadEyeAny && (byFlag || byMeter);
          static bool deLogged = false;
          if (deRaw != deLogged) {
              deLogged = deRaw;
              logLine(deRaw ? (byFlag ? "Dead Eye: any target (game flag)" : "Dead Eye: any target (meter draining)") : "Dead Eye over: normal targets");
          }
          g_deadEye = deRaw || (aiming && g_focus); }
        if (!aiming) {
            // Letting go after a lock: the camera can be left tipped toward the ground (aim pitch carried into the
            // normal camera). Ease it back up toward level for a moment - unless you're moving the camera yourself.
            static DWORD levelUntil = 0;
            DWORD tnow = GetTickCount();
            if (target && S.levelAfterLock) levelUntil = tnow + 600;
            if (levelUntil && (int)(levelUntil - tnow) > 0) {
                float lx = CTRL_NORMAL(hLookLR), ly = CTRL_NORMAL(hLookUD);
                if (lx * lx + ly * ly > 0.04f) levelUntil = 0;
                else { float pc = CAM_REL_PITCH(); if (pc < -8.0f) SET_CAM_REL_PITCH(pc * 0.88f); }
            } else levelUntil = 0;
            target = 0; lastTarget = 0; badSince = 0; ffValid = false; manual = false; nudgeY0 = nudgeP0 = 0; lastTick = tnow; gameLockon(true); continue;
        }

        V3 myPos = COORDS(me);
        V3 cam = CAM_COORD();
        V3 rot = CAM_ROT();
        // Camera turn since last frame that NeckLock didn't make (the horse's stride rocking the camera, the game's
        // own camera follow). Used on horseback to cancel the bounce as it happens instead of chasing it afterwards.
        static float g_prY = 0, g_prP = 0, g_apY = 0, g_apP = 0; static bool g_prOk = false;
        float extY = 0, extP = 0;
        if (g_prOk) { extY = wrap180(rot.z - g_prY) - g_apY; extP = (rot.x - g_prP) - g_apP; }
        g_prY = rot.z; g_prP = rot.x; g_prOk = true; g_apY = g_apP = 0;

        // Keep the current target. Dead / gone = drop at once. Briefly hidden (grass, trees, a herd walking
        // in front) or briefly off the crosshair = keep it for StickyTargetMs, so it doesn't hop between animals.
        if (target) {
            DWORD tnow = GetTickCount();
            const char* why = 0;
            if (!validTarget(target, me, myPos, false)) why = "gone/dead/out of range";
            else {
                V3 pt; const char* b; float ey, ep;
                aimPoint(target, &pt, &b, IS_PED_HUMAN(target) ? (S.aimAt == AIM_MIX ? AIM_NECK : S.aimAt) : S.animalAimAt); angleTo(cam, rot, pt, &ey, &ep);
                bool off = sqrtf_(ey * ey + ep * ep) > S.fov * 2.0f;
                bool hidden = S.visibleOnly && !HAS_CLEAR_LOS(me, target);
                if (off || hidden) {
                    if (!badSince) badSince = tnow ? tnow : 1;
                    if ((int)(tnow - badSince) > S.stickyMs) why = off ? "you aimed away" : "out of sight";
                } else badSince = 0;
            }
            if (why) {
                char m[120]; m[0] = 0; scat(m, "Released target: ", 120); scat(m, why, 120); logLine(m);
                if (!IS_PED_HUMAN(target)) { g_lastKindModel = (u32)*NC(0xDA76A9F39210D365ULL, (u64)target); g_lastKindAt = tnow; }   // GET_ENTITY_MODEL
                target = 0; badSince = 0;
            }
        }

        // Pick the target nearest the crosshair. Each candidate is measured at whichever is closer to the
        // crosshair: its body centre or its aim point (neck/head) - so a small animal next to a big one is
        // judged by where it actually is, not by a point floating above it.
        // While locked, every 150 ms: if you've moved the crosshair onto someone else (clearly closer to them
        // than to the current target), switch to them.
        DWORD pnow = GetTickCount();
        if (!target || (int)(pnow - lastScan) >= 150) {
            lastScan = pnow;
            float curA = 1e9f;
            if (target) curA = crossAngle(target, cam, rot);
            int n = sh_worldGetAllPeds(g_peds, MAX_PEDS); if (n > MAX_PEDS) n = MAX_PEDS;
            if (IS_PED_ON_MOUNT(me)) noteMyHorse(GET_MOUNT(me));
            for (int i = 0; i < n; i++) {
                int q = g_peds[i];
                if (q && q != me && IS_PED_HUMAN(q) && IS_PED_ON_MOUNT(q)) noteRidden(GET_MOUNT(q), pnow);
            }
            // People come before animals: anyone attacking you first, then other hostile people, then animals.
            float best = (float)S.fov; int bestP = 0;          // nearest to the crosshair, anything
            float bestH = (float)S.fov; int bestHP = 0;        // nearest hostile person
            float bestT = (float)S.fov; int bestTP = 0;        // nearest person fighting you
            float bestA = (float)S.fov; int bestAP = 0;        // nearest animal attacking you (charging bear, wolf...)
            // In a gunfight (anyone within range fighting you, seen or not), harmless animals are left alone
            bool inFight = false;
            for (int i = 0; i < n && !inFight; i++) {
                int p = g_peds[i];
                if (!p || p == me || IS_ENTITY_DEAD(p) || !IS_PED_HUMAN(p) || !IS_PED_IN_COMBAT(p, me)) continue;
                V3 q = COORDS(p); float dx = q.x - myPos.x, dy = q.y - myPos.y;
                if (dx * dx + dy * dy < (float)S.maxDist * (float)S.maxDist) inFight = true;
            }
            for (int i = 0; i < n; i++) {
                int p = g_peds[i];
                if (p == target || !validTarget(p, me, myPos)) continue;
                if (inFight && !g_deadEye && !IS_PED_HUMAN(p) && !IS_PED_IN_COMBAT(p, me)) continue;
                float a = crossAngle(p, cam, rot);
                // Bigger game first: small animals and birds count as farther from the crosshair than they are,
                // so a distant deer isn't lost to a sparrow or crow that happens to sit nearer the crosshair
                if (!g_deadEye && !IS_PED_HUMAN(p) && !IS_PED_IN_COMBAT(p, me) && S.smallPenaltyPct > 100 && isSmallAnimal(p))
                    a *= (float)S.smallPenaltyPct / 100.0f;
                if (a < best) { best = a; bestP = p; }
                if (IS_PED_HUMAN(p)) {
                    if (a < bestH) { bestH = a; bestHP = p; }
                    if (IS_PED_IN_COMBAT(p, me) && a < bestT) { bestT = a; bestTP = p; }
                } else if (IS_PED_IN_COMBAT(p, me) && a < bestA) { bestA = a; bestAP = p; }
            }
            if (!g_deadEye && (!target || !IS_PED_HUMAN(target)) && !bestHP) {
                static int seen[16]; static int nSeen = 0;
                for (int i = 0; i < n; i++) {
                    int p = g_peds[i];
                    if (p == me || !IS_PED_HUMAN(p) || IS_ENTITY_DEAD(p)) continue;
                    if (crossAngle(p, cam, rot) > (float)S.fov) continue;
                    bool dup = false; for (int k = 0; k < nSeen; k++) if (seen[k] == p) dup = true;
                    if (dup) continue;
                    seen[nSeen % 16] = p; nSeen++;
                    V3 pp = COORDS(p); float dx = pp.x - myPos.x, dy = pp.y - myPos.y, dz = pp.z - myPos.z;
                    char m[200]; m[0] = 0; scat(m, "Skipped person near crosshair: dist=", 200); sint(m, (int)sqrtf_(dx*dx+dy*dy+dz*dz), 200);
                    scat(m, " relToMe=", 200); sint(m, REL_BETWEEN(p, me), 200); scat(m, " myRel=", 200); sint(m, REL_BETWEEN(me, p), 200);
                    scat(m, " fightingMe=", 200); sint(m, IS_PED_IN_COMBAT(p, me) ? 1 : 0, 200);
                    scat(m, " fightingAnyone=", 200); sint(m, IS_PED_IN_COMBAT(p, 0) ? 1 : 0, 200);
                    scat(m, " gun=", 200); sint(m, pedHasGunOrBow(p) ? 1 : 0, 200);
                    scat(m, " criminal=", 200); sint(m, DECOR_EXIST(p, "bIsCriminal") ? 1 : 0, 200);
                    logLine(m);
                }
            }
            if (inFight && !g_deadEye && target && !IS_PED_HUMAN(target) && !IS_PED_IN_COMBAT(target, me)) {
                logLine("Dropped an animal: you're in a gunfight"); target = 0;
            }
            // Snakes are left to the game's own aim (SnakeAim=Off). If one is nearer your crosshair than the animal
            // NeckLock would pick, lock nothing, so the game's aim assist can take the snake.
            if (S.snakeMode == 0 && !g_deadEye) {
                float bestS = (float)S.fov; int snakeP = 0;
                for (int i = 0; i < n; i++) {
                    int p = g_peds[i];
                    if (!p || IS_PED_HUMAN(p) || IS_ENTITY_DEAD(p) || !isSnake(p)) continue;
                    V3 q = COORDS(p); float dx = q.x - myPos.x, dy = q.y - myPos.y;
                    if (dx * dx + dy * dy > (float)S.maxDist * (float)S.maxDist) continue;
                    float a = crossAngle(p, cam, rot); if (a < bestS) { bestS = a; snakeP = p; }
                }
                if (snakeP) {
                    float candA = target ? curA : best;
                    bool candAnimal = target ? (!IS_PED_HUMAN(target) && !IS_PED_IN_COMBAT(target, me)) : (bestP && !IS_PED_HUMAN(bestP) && !bestTP && !bestAP && !bestHP);
                    if (candAnimal && bestS < candA) {
                        if (target) logLine("Let go: a snake is under your crosshair (left to the game's aim)");
                        target = 0; bestP = 0;
                    }
                }
            }
            bool curHuman = target && IS_PED_HUMAN(target);
            bool curAnimalThreat = target && !curHuman && IS_PED_IN_COMBAT(target, me);
            // Anything attacking you - person or animal - is one group: whichever is nearest your crosshair wins
            int bestX = bestTP; float bestXa = bestT;
            if (bestAP && (!bestX || bestA < bestXa)) { bestX = bestAP; bestXa = bestA; }
            bool curThreat = curHuman && IS_PED_IN_COMBAT(target, me);
            bool curThreatAny = target && IS_PED_IN_COMBAT(target, me);
            if (g_deadEye) {
                // Dead Eye: the first lock goes to an enemy (attacking you, then hostile) if one is in the circle,
                // otherwise whatever is nearest your crosshair. After that you move freely onto anyone or anything.
                if (!target) target = bestX ? bestX : (bestHP ? bestHP : bestP);
                else if (bestP && bestP != target && curA > 1.0f && best < curA * 0.6f && dwellOk(bestP, GetTickCount())) {
                    logLine("Dead Eye: switched to the target under your crosshair"); target = bestP; badSince = 0;
                }
            } else if (!target) {
                target = bestX ? bestX : (bestHP ? bestHP : bestP);
                // Just finished an animal? Prefer another of the same kind in your sights (the second spoonbill, not
                // the alligator next to it) - unless something is attacking you.
                if (!bestX && !bestHP && g_lastKindModel && (int)(GetTickCount() - g_lastKindAt) < 4000) {
                    int n3 = sh_worldGetAllPeds(g_peds, MAX_PEDS); if (n3 > MAX_PEDS) n3 = MAX_PEDS;
                    float bA = (float)S.fov * 0.5f; int pick = 0;
                    for (int i = 0; i < n3; i++) {
                        int q = g_peds[i];
                        if (!q || IS_PED_HUMAN(q) || (u32)*NC(0xDA76A9F39210D365ULL, (u64)q) != g_lastKindModel) continue;
                        if (!validTarget(q, me, COORDS(me))) continue;
                        float a3 = crossAngle(q, cam, rot); if (a3 < bA) { bA = a3; pick = q; }
                    }
                    if (pick && pick != target) { target = pick; logLine("Picked another of the same kind of animal"); }
                }
            } else if (!curThreatAny && bestX) {
                logLine(IS_PED_HUMAN(bestX) ? "Switched to someone attacking you" : "Switched to an animal attacking you");
                target = bestX; badSince = 0;
            } else if (!curHuman && !curThreatAny && bestHP) {
                // locked on an animal and a hostile person (attacking you, or red on the minimap) is in the circle
                logLine("Switched to a hostile person (from an animal)");
                target = bestHP; badSince = 0;
            } else if (bestP && curA > 1.5f && best < curA * 0.5f
                       && !(S.recoilMs > 0 && g_lastFire && (int)(GetTickCount() - g_lastFire) < S.recoilMs + 250)   // the gun's kick isn't you aiming
                       && dwellOk(bestP, GetTickCount())) {
                // moving the crosshair onto someone else: while you're in a fight, only onto another person
                int cand = bestP;
                if (curThreatAny && !IS_PED_HUMAN(cand) && !IS_PED_IN_COMBAT(cand, me))       // never off an attacker onto a harmless animal
                    cand = (bestX && bestXa < curA * 0.5f) ? bestX : ((bestHP && bestH < curA * 0.5f) ? bestHP : 0);
                if (cand) { logLine("Switched to the target under your crosshair"); target = cand; badSince = 0; }
            }
        }
        if (!target) { gameLockon(true); continue; }
        gameLockon(g_focus || !S.quietGameAssist);   // focus: keep the game's own lock-on so its prompts and pelt stars show
        // Focus (no weapon): once the game's own focus has latched on to someone (GET_PLAYER_TARGET_ENTITY), the game
        // steers the camera itself - NeckLock pulling as well made the two fight and the view shook. Stay out then;
        // NeckLock only brings the view onto a target the game hasn't picked up (far animals, people at range).
        if (g_focus) {
            int ge = 0;
            if (B(NC(0xAE663DDD99C8A670ULL, (u64)player, (u64)&ge)) && ge) {
                static int lastGe = 0;
                if (ge != lastGe) { lastGe = ge; logLine("Focus: the game's own focus has it - NeckLock stays out"); }
                continue;
            }
        }

        // Pull the camera onto the chosen bone (chest at long range: the neck is too small a target there)
        DWORD now = GetTickCount();
        float dt = (float)(now - lastTick) / 1000.0f; lastTick = now;
        if (dt <= 0.0f) dt = 0.016f; if (dt > 0.1f) dt = 0.1f;
        if (target != lastTarget) { lastTarget = target; lockTick = now; havePrev = false; lastBone = 0; iy = ip = 0; manual = false; nudgeY0 = nudgeP0 = 0; }

        V3 tp = COORDS(target);
        float rx = tp.x - myPos.x, ry = tp.y - myPos.y, rz = tp.z - myPos.z;
        float dist = sqrtf_(rx * rx + ry * ry + rz * rz);
        bool isHuman = IS_PED_HUMAN(target);
        bool snake = !isHuman && isSnake(target);
        // A flying bird (animal well above the ground): small, fast and changes direction constantly, so it gets a
        // quick, direct response - little smoothing, no follow-through, no horseback steering smoothing.
        bool flying = !isHuman && !snake && S.birdMode && Fl(NC(0x0D3B5BAEA08F63E9ULL, (u64)target)) > 1.5f;   // GET_ENTITY_HEIGHT_ABOVE_GROUND
        if (!isHuman && S.animalInfo) showAnimalInfo(target);
        // Neck/chest switch with a 4 m band, so a target standing near FarDistance doesn't flip between the two
        if (target != farTarget) { farTarget = target; isFar = S.farDist > 0 && dist > (float)S.farDist; }
        else if (S.farDist > 0) { if (!isFar && dist > (float)S.farDist + 2.0f) isFar = true; else if (isFar && dist < (float)S.farDist - 2.0f) isFar = false; }
        int mode = !isHuman ? S.animalAimAt : (isFar ? S.farAimAt : S.aimAt);
        // Hitbox steps (StickStepsHitboxes): a quick flick of the look stick moves the aim to the next body part
        // instead of free-aiming. People: up/down = chest > neck > head, left/right = the shoulder on that side
        // of your screen. Animals: up/down = body > upper body > neck > head. Your choice holds for the whole lock.
        // Holding the stick over (StepHoldToFreeAimMs) still free-aims / switches target as before.
        static int stepTarget = 0, stepPart = -1; static float stepFrac = -1.0f;
        static DWORD flickAt = 0; static bool flickDone = false;
        if (target != stepTarget) { stepTarget = target; stepPart = -1; stepFrac = -1.0f; }
        // While the target is running, stick movement is you tracking it, not a flick to pick a body part
        float tgtRun = GET_ENTITY_SPEED(target);
        // Horseback: steering and steadying the aim from the saddle kept reading as flicks - in one gunfight the aim
        // hopped shoulder to shoulder 4 times in 2 s and ended up metres off. No steps there unless StepOnHorseback=1.
        if (S.stepHitboxes && !snake && !flying && (isHuman || tgtRun < 5.0f) && (S.stepOnHorse || !IS_PED_ON_MOUNT(me))) {
            float lx = CTRL_NORMAL(hLookLR), ly = CTRL_NORMAL(hLookUD);
            if (S.stepInvertY) ly = -ly;
            float ax = lx < 0 ? -lx : lx, ay = ly < 0 ? -ly : ly;
            if (ax < 0.35f && ay < 0.35f) { flickAt = 0; flickDone = false; }
            else if (!flickAt) flickAt = now ? now : 1;
            if (flickAt && !flickDone && (ax > 0.6f || ay > 0.6f)) {
                flickDone = true;                                      // one step per flick
                bool vert = ay >= ax; int dir = vert ? (ly < 0 ? +1 : -1) : (lx > 0 ? +1 : -1);   // +1 = up / right
                if (isHuman) {
                    int cur = stepPart >= 0 ? stepPart : (mode == AIM_MIX ? AIM_NECK : mode);
                    if (vert) {
                        static const int ladder[3] = { AIM_CHEST, AIM_NECK, AIM_HEAD };
                        int i = cur == AIM_CHEST ? 0 : cur == AIM_HEAD ? 2 : 1;   // shoulders count as neck level
                        i += dir; if (i < 0) i = 0; if (i > 2) i = 2; stepPart = ladder[i];
                    } else {
                        V3 lp, rp; const char* b1; const char* b2; float ly1, lp1, ry1, rp1;
                        aimPoint(target, &lp, &b1, AIM_LSHOULDER); aimPoint(target, &rp, &b2, AIM_RSHOULDER);
                        angleTo(cam, rot, lp, &ly1, &lp1); angleTo(cam, rot, rp, &ry1, &rp1);
                        bool lIsRightOnScreen = ly1 > ry1;
                        stepPart = (dir > 0) == lIsRightOnScreen ? AIM_LSHOULDER : AIM_RSHOULDER;
                    }
                } else if (vert) {
                    static const float fr[4] = { 0.0f, 0.4f, 0.7f, 1.0f };
                    float cf = stepFrac >= 0 ? stepFrac : (IS_PED_ON_MOUNT(me) ? (float)S.horseAnimalPct / 100.0f : 1.0f);
                    int i = 0; float bd = 9; for (int k = 0; k < 4; k++) { float d = fr[k] - cf; if (d < 0) d = -d; if (d < bd) { bd = d; i = k; } }
                    i += dir; if (i < 0) i = 0; if (i > 3) i = 3; stepFrac = fr[i];
                }
                logLine(isHuman ? "Step: aim moved to another body part" : "Step: aim moved along the animal");
            }
        }
        if (isHuman && stepPart >= 0) mode = stepPart;
        // Mix (people, for fun): head, neck or a shoulder - a new spot for each lock and after each burst of shots
        if (mode == AIM_MIX && stepPart < 0) {
            static int mixTarget = 0, mixPart = AIM_NECK; static DWORD mixShot = 0; static u32 rng = 0x9E3779B9u;
            // After a shot, the spot moves only once you've stopped firing for MixHold ms. While you keep shooting
            // it stays put - moving it between quick shots made the next shot fire mid-move.
            bool burstOver = g_lastFire != mixShot && (S.mixHoldMs <= 0 || (int)(now - g_lastFire) >= S.mixHoldMs);
            if (target != mixTarget || burstOver) {
                rng ^= GetTickCount() * 2654435761u; rng = rng * 1664525u + 1013904223u;
                static const int parts[4] = { AIM_HEAD, AIM_NECK, AIM_LSHOULDER, AIM_RSHOULDER };
                int np = parts[(rng >> 16) % 4];
                if (np == mixPart) np = parts[((rng >> 16) + 1) % 4];      // always move somewhere new
                mixPart = np; mixTarget = target; mixShot = g_lastFire;
            }
            mode = mixPart;
        }
        // Distant people are animated less often, so their bones move in small steps: smooth more with distance
        int smNow = isHuman ? S.smoothMs : (snake ? S.snakeSmoothMs : (flying ? S.birdSmoothMs : S.animalSmoothMs));
        // small animals dart and zig-zag: heavy smoothing leaves the aim trailing behind them
        if (!isHuman && !snake && !flying && S.smallSmoothMs > 0 && isSmallAnimal(target) && S.smallSmoothMs < smNow) smNow = S.smallSmoothMs;
        // Animals up close (a boar or wolf charging you): long smoothing leaves the aim swinging behind them as
        // they cut across your view. Ease it down to the small-animal value between 30 m and 10 m.
        if (!isHuman && !snake && !flying && S.smallSmoothMs > 0 && smNow > S.smallSmoothMs && dist < 30.0f) {
            float t = (dist - 10.0f) / 20.0f; if (t < 0) t = 0;
            smNow = S.smallSmoothMs + (int)((float)(smNow - S.smallSmoothMs) * t);
        }
        if (S.farSmoothMs > smNow) {
            float t = (dist - 10.0f) / 50.0f; if (t < 0) t = 0; if (t > 1) t = 1;          // 10 m -> 60 m
            smNow = smNow + (int)((float)(S.farSmoothMs - smNow) * t);
        }

        V3 pt; const char* bone;
        aimPoint(target, &pt, &bone, mode);
        if (snake && S.snakeMode == 2) { pt = COORDS(target); bone = "body"; }
        // Small animals on the ground (rabbits, squirrels, raccoons...): the head is a few cm across and they dart
        // about, so aim at the body - a far bigger target. Big game keeps head shots for perfect pelts.
        else if (!isHuman && !snake && !flying && S.smallBody && isSmallAnimal(target)) { pt = COORDS(target); bone = "body"; }
        // Birds in flight: a songbird's head is ~2 cm - aim at the body (feathers/carcass don't need a head shot)
        else if (flying && S.birdBody) { pt = COORDS(target); bone = "body"; }
        // snakes: the head lies on the ground - any downward offset aims into the dirt
        // height offsets: on foot AimHeightOffsetCm / AnimalAimHeightOffsetCm, on horseback the Horse... versions
        { bool onH = IS_PED_ON_MOUNT(me);
          pt.z += (float)(isHuman ? (onH ? S.horseHeightCm : S.heightCm)
                  : (snake || (S.smallNoOffset && isSmallAnimal(target)) ? 0 : (onH ? S.horseAnimalHeightCm : S.animalHeightCm))) / 100.0f; }
        // Head settle (big game): track the animal's BODY, which moves smoothly, and follow where the head sits
        // on the body only slowly. Grazing, looking around and turning no longer yank the crosshair about - it
        // drifts onto the head and lands squarely once the head is still.
        static V3 fOff = {0,0,0}; static bool offValid = false; bool settleHead = false; V3 headPt = pt;
        // Horseback animals (HorsebackAnimalAimPercent): aim at the upper middle of the body - part of the way from
        // the body's centre toward the head - instead of the head itself. A steadier spot from a moving horse;
        // you nudge it onto the head (or wherever) with the stick and it stays there.
        // An animal charging you up close (cougar, wolf, bear): its head bobs and swings far faster than any filter
        // can follow, so shots "on the head" went past it. Aim between the head and the chest (ChargingAnimalAimPercent)
        // and follow it directly - a much bigger target that's still in front of the body.
        bool charging = !isHuman && !snake && !flying && S.chargeDist > 0 && S.chargePct < 100 && stepFrac < 0 && IS_PED_ON_MOUNT(me)
                        && dist < (float)S.chargeDist && IS_PED_IN_COMBAT(target, me);
        // A fleeing animal at a run (pronghorn, deer): its head bobs with every stride, and shots aimed at it went
        // 35-90 cm low. Aim between head and chest (FastAnimalAimPercent) while it runs faster than FastAnimalSpeed.
        static bool fastRun = false;
        { float sp = GET_ENTITY_SPEED(target); bool can = !isHuman && !snake && !flying && !charging && S.fastSpeed > 0 && S.fastPct < 100 && IS_PED_ON_MOUNT(me);
          if (!can) fastRun = false; else if (!fastRun && sp > (float)S.fastSpeed) fastRun = true; else if (fastRun && sp < (float)S.fastSpeed - 2.0f) fastRun = false; }
        // Small animals from the saddle (muskrat, skunk, rabbit): their head is smaller than the gun's spread on
        // horseback - 9 shots within 0-10 cm of the head all missed. Aim at the middle of the body there instead.
        bool smallHorse = !isHuman && !snake && !flying && S.smallBodyHorse && IS_PED_ON_MOUNT(me) && isSmallAnimal(target);
        bool upperBody = !isHuman && !snake && !flying && ((S.horseAnimalPct < 100 && IS_PED_ON_MOUNT(me)) || stepFrac >= 0 || charging || fastRun || smallHorse);
        float offScale = stepFrac >= 0 ? stepFrac : smallHorse ? 0.0f : (charging ? (float)S.chargePct / 100.0f
                       : (IS_PED_ON_MOUNT(me) && S.horseAnimalPct < 100) ? (float)S.horseAnimalPct / 100.0f
                       : fastRun ? (float)S.fastPct / 100.0f : 1.0f);
        if (charging) bone = "charging-upper-body";
        if (smallHorse) bone = "small-animal-body";
        if (!isHuman && !snake && !flying && (upperBody || (S.headSettleMs > 0 && !isSmallAnimal(target)))) {
            V3 body = COORDS(target);
            V3 off = { pt.x - body.x, pt.y - body.y, pt.z - body.z };
            if (!havePrev || !offValid || charging) { fOff = off; offValid = true; }
            else { // up close a head movement is a big miss (a pronghorn raising its head at 13 m put the aim 20 cm
                   // under it): settle faster under 30 m, down to a third at 10 m
                   float hs = (float)S.headSettleMs;
                   if (dist < 30.0f) { float t = (dist - 10.0f) / 20.0f; if (t < 0) t = 0; hs *= 0.33f + 0.67f * t; }
                   float ao = dt / (hs / 1000.0f + dt);
                   fOff.x += (off.x - fOff.x) * ao; fOff.y += (off.y - fOff.y) * ao; fOff.z += (off.z - fOff.z) * ao; }
            headPt = pt; pt = body; settleHead = true;
            if (upperBody) { headPt.x = body.x + off.x * offScale; headPt.y = body.y + off.y * offScale; headPt.z = body.z + off.z * offScale; }
        } else offValid = false;
        if (bone != lastBone) {
            ffValid = false;   // aim point jumped to another bone: don't treat that as target movement
            char m[160]; m[0] = 0; scat(m, "Locking on ", 160); scat(m, IS_PED_HUMAN(target) ? "person" : "animal", 160);
            scat(m, " at ", 160); scat(m, bone, 160); scat(m, " dist=", 160); sint(m, (long long)dist, 160); logLine(m); lastBone = bone;
        }
        // Smooth the bone position (heads and necks bob with every step), but take the target's speed and
        // direction straight from the game (GET_ENTITY_VELOCITY) - exact and immediate, so lead isn't late or noisy.
        // Target's own speed over the ground (from the game), and yours (smoothed over a horse's stride)
        V3 gv = ENTITY_VELOCITY(target);
        if (gv.x * gv.x + gv.y * gv.y < 0.01f && IS_PED_ON_MOUNT(target)) { int mt = GET_MOUNT(target); if (mt) gv = ENTITY_VELOCITY(mt); }
        if (gv.x * gv.x + gv.y * gv.y + gv.z * gv.z > 900.0f) gv.x = gv.y = gv.z = 0;   // teleport / ragdoll launch: ignore
        { V3 mv = ENTITY_VELOCITY(IS_PED_ON_MOUNT(me) ? GET_MOUNT(me) : me);
          if (mv.x * mv.x + mv.y * mv.y < 900.0f) {
              float am = dt / (0.30f + dt);
              myVel.x += (mv.x - myVel.x) * am; myVel.y += (mv.y - myVel.y) * am;
          } }
        // Horseback settings (looser hold, gentle zone, steering smoothing) exist for the stride's bobbing. Sitting
        // still in the saddle there's no bobbing, and the loose settings let the game drag the aim a metre off a
        // standing animal - so use the on-foot settings until the horse is actually moving.
        static bool riding = false;
        { bool mtd0 = IS_PED_ON_MOUNT(me); float sp2 = myVel.x * myVel.x + myVel.y * myVel.y;
          if (!mtd0) riding = false; else if (!riding && sp2 > 1.5f * 1.5f) riding = true; else if (riding && sp2 < 0.8f * 0.8f) riding = false; }
        if (!havePrev) { fPt = pt; fVel = gv; havePrev = true; }
        else {
            float a = smNow > 0 ? dt / ((float)smNow / 1000.0f + dt) : 1.0f;
            fPt.x += (pt.x - fPt.x) * a; fPt.y += (pt.y - fPt.y) * a; fPt.z += (pt.z - fPt.z) * a;
            // Animals' speed jitters with every stride (worst while you ride); that jitter gets multiplied by the
            // smoothing and lead times below and shook the aim. Average it over longer for animals on the ground.
            float vTau = (!isHuman && !flying && !snake) ? (IS_PED_ON_MOUNT(me) ? 0.25f : 0.15f) : 0.06f;
            if (vTau > 0.08f && dist < 25.0f) { float t = (dist - 8.0f) / 17.0f; if (t < 0) t = 0; vTau = 0.08f + (vTau - 0.08f) * t; }   // close: react faster
            float av = dt / (vTau + dt);
            fVel.x += (gv.x - fVel.x) * av; fVel.y += (gv.y - fVel.y) * av; fVel.z += (gv.z - fVel.z) * av;
        }
        // 1) The smoothed position lags the target's movement OVER THE GROUND - make that up with its own velocity.
        // 2) Aiming ahead for latency / LeadFrames / arrow flight uses its speed RELATIVE to you
        //    (riding alongside someone at the same pace, there's nothing to lead).
        float extraScale = 1.0f;
        if (S.leadFadeM > 0) { extraScale = 1.0f - dist / (float)S.leadFadeM; if (extraScale < 0) extraScale = 0; }
        float smoothT = snake ? 0.0f : (float)smNow / 1000.0f;
        float relT    = snake ? 0.0f : ((float)S.latencyMs / 1000.0f + S.lead * 0.016f * extraScale);
        // Flying birds from the saddle: the camera trails behind them (no follow-through for birds), so lead a little
        if (flying) relT += (float)(IS_PED_ON_MOUNT(me) ? S.birdHorseLeadMs : S.birdFootLeadMs) / 1000.0f;   // on foot too, a little less
        // Animals on the ground while you ride: your own movement makes the aim trail behind them (it showed as a
        // steady miss to one side). Lead by your relative motion.
        else if (!isHuman && !snake && S.animalHorseLeadMs > 0 && IS_PED_ON_MOUNT(me)) relT += (float)S.animalHorseLeadMs / 1000.0f;
        float arrowT = 0.0f;
        if (S.arrowSpeed > 0 && holdingBow(me)) { arrowT = dist / (float)S.arrowSpeed; if (!snake) relT += arrowT; }
        V3 rel = fVel; rel.x -= myVel.x; rel.y -= myVel.y;
        V3 aim = fPt;
        aim.x += fVel.x * smoothT + rel.x * relT;
        aim.y += fVel.y * smoothT + rel.y * relT;
        // Ground animals that zig-zag (boars, pronghorn) flip direction every second; the prediction above then
        // swung the aim a metre or two side to side. Keep the aim within AnimalMaxLeadCm of where the animal
        // ACTUALLY is right now. (1.58 measured this from the smoothed point, which trails a charging animal by a
        // metre or more - so the cap held the aim behind it: up to 40 cm over the head of an animal running at you.)
        // Arrow flight time is extra: a bow still leads a running animal by the full amount.
        if (!isHuman && !flying && !snake && S.animalMaxLeadCm > 0) {
            float px = aim.x - pt.x, py = aim.y - pt.y, pm = sqrtf_(px * px + py * py);
            float capM = (float)S.animalMaxLeadCm / 100.0f + sqrtf_(rel.x * rel.x + rel.y * rel.y) * arrowT;
            if (pm > capM) { float k = capM / pm; aim.x = pt.x + px * k; aim.y = pt.y + py * k; }
        }
        // ground animals: up/down speed is only their gait bobbing - leading it just bounces the aim
        if (isHuman || flying || snake) aim.z += fVel.z * (smoothT + relT);
        if (arrowT > 0) aim.z += 0.5f * 9.81f * arrowT * arrowT * (float)S.arrowDropPct / 100.0f;

        if (settleHead) { aim.x += fOff.x * offScale; aim.y += fOff.y * offScale; aim.z += fOff.z * offScale; }
        // ExactAim: aim at exactly where the point is this frame - no leading ahead, no smoothing lag behind,
        // no up/down correction for speed or arrow drop. (The camera's own pull and follow-through still apply.)
        // Small targets keep their own tuning (it's what made them hittable): flying birds keep their lead and light
        // smoothing, snakes their snake handling, small animals (rabbits, squirrels, small birds) their smoothing.
        // Not on horseback: there the raw head point jerks with every stride (yours and theirs) and the camera shook
        // and trailed 1.5-2 m to the side at a gallop. Horseback keeps the steadied point it had before ExactAim.
        if (S.exactAim && !flying && !snake && !isSmallAnimal(target) && !IS_PED_ON_MOUNT(me)) aim = settleHead ? headPt : pt;
        float ey, ep; angleTo(cam, rot, aim, &ey, &ep);
        {   // telemetry: crosshair vs the target's real aim point (where a bullet fired now would go)
            V3 truePt = settleHead ? headPt : pt;
            float ty, tp; angleTo(cam, rot, truePt, &ty, &tp);
            float te = sqrtf_(ty * ty + tp * tp);
            { V3 p2 = truePt; p2.x += (fVel.x - myVel.x) * 0.1f; p2.y += (fVel.y - myVel.y) * 0.1f;
              float y2, p2p; angleTo(cam, rot, p2, &y2, &p2p);
              g_latMs = (y2 - ty) * 10.0f * 0.017453f * dist;   // + = target sliding right across your view
              g_mySpeed = sqrtf_(myVel.x * myVel.x + myVel.y * myVel.y);
              static float prevPedH = 0; static DWORD prevPedT = 0;
              float pedH = rot.z - CAM_REL_HEADING();
              if (prevPedT && now - prevPedT < 200 && dt > 0) { float d = pedH - prevPedH; while (d > 180) d -= 360; while (d < -180) d += 360; g_turnDps += (d / dt - g_turnDps) * 0.2f; }
              else g_turnDps = 0;
              prevPedH = pedH; prevPedT = now; }
            float rs = sqrtf_((fVel.x - myVel.x) * (fVel.x - myVel.x) + (fVel.y - myVel.y) * (fVel.y - myVel.y));
            const char* kind = isHuman ? "person" : (snake ? "snake" : (flying ? "bird" : "animal"));
            bool mtd = IS_PED_ON_MOUNT(me);
            telFrame(target, kind, dist, te, -ty, -tp, rs, mtd, now);
            bool fire = CTRL_PRESSED(hAttack) || keyDown(1);
            // a bow fires when you LET GO of the trigger (pressing starts the draw) - log the shot then
            bool bowNow = holdingBow(me);
            // The gun's kick can already be on the camera in the frame the trigger is seen, so a shot's error read
            // then included its own recoil (every shot looked 20-50 cm high). Use the frame before, same target.
            static int pvT = 0; static float pvTe = 0, pvTy = 0, pvTp = 0;
            bool usePrev = pvT == target;
            if (bowNow ? (!fire && fireWas) : (fire && !fireWas)) {
                if (usePrev) telShot(target, kind, dist, pvTe, -pvTy, -pvTp, rs, mtd, now);
                else telShot(target, kind, dist, te, -ty, -tp, rs, mtd, now);
                g_lastFire = now;
            }
            pvT = target; pvTe = te; pvTy = ty; pvTp = tp;
            fireWas = fire;
            if (manual) T.nudges = 1;
        }
        // Follow-through: how far the aim point itself moved (as seen from the camera) since last frame.
        // Turning the camera by that much keeps up with a running target; the normal pull then fixes what's left.
        float absY = rot.z + ey, absP = rot.x + ep, ffy = 0, ffp = 0;
        if (ffValid && ffTarget == target) {
            float ry = wrap180(absY - ffPrevY), rp = absP - ffPrevP;
            if (ry > 5) ry = 5; if (ry < -5) ry = -5; if (rp > 5) rp = 5; if (rp < -5) rp = -5;
            // smoothed over ~0.12 s, so camera bob (horse stride, footsteps) doesn't turn into circling
            float af = dt / (0.12f + dt);
            ffSmY += (ry - ffSmY) * af; ffSmP += (rp - ffSmP) * af;
            ffy = ffSmY; ffp = ffSmP;
        }
        if (!(ffValid && ffTarget == target)) { ffSmY = ffSmP = 0; }
        ffPrevY = absY; ffPrevP = absP; ffTarget = target; ffValid = true;
        // Manual nudge: while you move the look stick / mouse, NeckLock lets go and you steer. When you stop, the
        // spot you settled on (relative to the target) is held for NudgeHoldMs, then eases back to the auto aim
        // point over NudgeReturnMs. Push it far off the target and it simply goes back to auto aim (or another target).
        bool nudgeHere = S.nudge && (S.nudgeOnHorse || !IS_PED_ON_MOUNT(me));
        bool keepNudge = S.horseKeepNudge && IS_PED_ON_MOUNT(me) && !isHuman;
        if (nudgeHere) {
            float lx = CTRL_NORMAL(hLookLR), ly = CTRL_NORMAL(hLookUD);
            float th = (float)S.nudgeThreshPct / 100.0f;
            bool pushing = lx * lx + ly * ly > th * th;
            if (pushing) { if (!pushSince) pushSince = now ? now : 1; } else pushSince = 0;
            // only a deliberate push (held NudgeDelayMs) takes over; quick touches are ignored
            int needMs = S.stepHitboxes ? S.stepHoldMs : S.nudgeDelayMs;   // with steps, a flick isn't free aim
            if (pushing && (manual || (int)(now - pushSince) >= needMs)) {
                manual = true; manualAt = now; nudgeY0 = -ey; nudgeP0 = -ep; iy = ip = 0;
                continue;                                              // you have the aim
            }
            if (manual) {
                manual = false;
                float maxDeg = deg(atan2f_((float)(keepNudge && S.nudgeMaxCm < 150 ? 150 : S.nudgeMaxCm) / 100.0f, dist > 0.5f ? dist : 0.5f));
                if (sqrtf_(nudgeY0 * nudgeY0 + nudgeP0 * nudgeP0) > maxDeg) {
                    nudgeY0 = nudgeP0 = 0;
                    // You steered well off the target: lock whatever the crosshair is on now (nearest to it, no
                    // priorities - your choice wins). Nothing there? Stay on the old target.
                    if (S.stickSwitch) {
                        V3 cam2 = CAM_COORD(); V3 rot2 = CAM_ROT();
                        int n2 = sh_worldGetAllPeds(g_peds, MAX_PEDS); if (n2 > MAX_PEDS) n2 = MAX_PEDS;
                        float bestA2 = (float)S.fov * 0.5f; int pick = 0;
                        for (int i = 0; i < n2; i++) {
                            int q = g_peds[i];
                            if (!q || q == target || !validTarget(q, me, COORDS(me))) continue;
                            float a2 = crossAngle(q, cam2, rot2);
                            if (a2 < bestA2) { bestA2 = a2; pick = q; }
                        }
                        float curA2 = crossAngle(target, cam2, rot2);
                        if (pick && bestA2 < curA2) {
                            logLine("Switched to the target you steered onto");
                            target = pick; badSince = 0; ffValid = false; iy = ip = 0;
                            continue;
                        }
                    }
                }
                else logLine("Nudge: holding your adjustment");
            }
            if (nudgeY0 != 0 || nudgeP0 != 0) {
                int age = (int)(now - manualAt);
                float k2 = 1.0f;
                if (keepNudge) { /* horseback animal: your adjustment stays until the lock ends */ }
                else if (age > S.nudgeHoldMs) {
                    float t = S.nudgeReturnMs > 0 ? (float)(age - S.nudgeHoldMs) / (float)S.nudgeReturnMs : 1.0f;
                    k2 = t >= 1.0f ? 0.0f : 1.0f - t;
                    if (k2 <= 0.0f) { nudgeY0 = nudgeP0 = 0; }
                }
                ey += nudgeY0 * k2; ep += nudgeP0 * k2;
            }
        }
        float err = sqrtf_(ey * ey + ep * ep);
        if (err <= S.deadzone) continue;
        float pull = (101.0f - (float)S.smoothness) / 100.0f;    // per 60 fps frame: 1 -> instant, 100 -> 0.01
        float k = pull * dt * 60.0f; if (k > 1.0f) k = 1.0f;       // same feel at any frame rate
        // Close to the target, correct more gently: the camera answers a frame late, so full-strength
        // corrections there overshoot and ring (the jitter). It still lands exactly on the point.
        // Right after a shot the gun kicks the camera up; pull back at full strength for a moment instead of
        // easing in, so the next shot isn't fired over their head.
        bool recoil = S.recoilMs > 0 && g_lastFire && (int)(now - g_lastFire) < S.recoilMs;
        // Gentle zone in degrees covers far more ground at range (2 deg is 1.4 m at 40 m), so for animals on the
        // ground it's capped to a fixed size around the head; the aim no longer drifts around inside it.
        float nz = S.nearZone;
        if (!isHuman && !flying && S.animalNearCm > 0 && dist > 1.0f) {
            // on horseback the camera jostles with the horse: a tight zone makes it chase every bump (bouncing aim)
            int zoneCm = riding ? S.animalNearHorseCm : S.animalNearCm;
            // a rabbit's whole head is ~5 cm: a gentle zone wider than that let the aim sit 10-20 cm off it
            if ((snake || isSmallAnimal(target)) && zoneCm > 12) zoneCm = 12;
            float capDeg = (float)zoneCm / 100.0f / dist * 57.2958f;
            if (capDeg < nz) nz = capDeg;
        }
        // (after a kick: full strength only while far off - easing in once close again stops it overshooting
        //  and bouncing up/down between quick shots, which missed people at 30-60 m)
        // 1.63 eased in anywhere inside the gentle zone - for people that's 2 deg (a metre at 30 m), so after each
        // kick the aim crept back down too slowly and the next quick shot went high. Ease in only within ~15 cm.
        float errCmNow = err * 0.017453f * dist * 100.0f;
        // Trigger squeeze (controller): the trigger's travel is read before it fires. While you squeeze on horseback,
        // the soft zones are dropped and the pull is at full strength, so the crosshair is ON the target when the shot goes.
        float trig = CTRL_NORMAL(hAttack); if (trig < 0) trig = -trig;
        bool squeezing = riding && S.squeezeAssist && trig > 0.05f && !recoil;
        static float trigMax = 0; if (riding && trig > trigMax) trigMax = trig;
        if (squeezing) { k = pull * dt * 60.0f * 2.5f; if (k > 1.0f) k = 1.0f; }
        // Steady zone (horseback): inside HorseSteadyZoneCm the pull fades to nothing, so the crosshair stops
        // twitching after every stride; the bounce itself is cancelled below.
        else if (riding && S.steadyCm > 0 && !recoil && errCmNow < (float)S.steadyCm) { float t = errCmNow / (float)S.steadyCm; k *= t * t; }
        if (squeezing) { /* full pull */ }
        else if (!recoil || errCmNow < 15.0f) {
          float ng = isHuman ? S.nearGain : (flying ? (float)S.birdNearPct / 100.0f : (float)S.animalNearPct / 100.0f);
          if (err < nz) { float t = err / nz; k *= ng + (1.0f - ng) * t; }
          // Soft hold: inside HoldZone the correction fades further (no on/off hopping)
          if (S.holdZone > 0 && err < S.holdZone) { float t = err / S.holdZone; k *= 0.35f + 0.65f * t; }
        }
        float sy = ey * k, sp = ep * k;
        // Speed cap (degrees per second), eased in over LockOnRampMs after picking a new target
        float cap = S.maxTurn * dt;
        if (S.rampMs > 0) { float r = (float)(now - lockTick) / (float)S.rampMs; if (r < 1.0f) cap *= (0.15f + 0.85f * r); }
        float step = sqrtf_(sy * sy + sp * sp);
        if (step > cap && step > 0) { sy *= cap / step; sp *= cap / step; }
        // Hold on the point: the game's own aim help keeps tugging the crosshair down to the chest. Build up a
        // steady counter-pull for any error that won't go away, so it settles ON the neck, not between neck and chest.
        // Vertical-only counter-pull: the game keeps easing the camera's up/down angle back toward its default
        // (strongest on horseback and when aiming down from high ground). Up/down only, so it can't circle, and
        // it slowly leaks away so it can't wind up and overshoot.
        iy = 0;
        if (recoil) { /* don't let the kick wind up the counter-pull */ }
        else if (!snake && !flying && (riding ? S.holdHorsePct : S.holdPct) > 0 && err < S.nearZone * 3.0f) {
            ip += ep * dt;
            ip -= ip * dt * 0.8f;                                             // leak
            if (ip > 0.4f) ip = 0.4f; if (ip < -0.4f) ip = -0.4f;
            // on horseback the horse's bobbing winds this up and lets go in turn - with the follow-through that
            // makes the aim swing in arcs, so it's much weaker there
            float ki = (float)(riding ? S.holdHorsePct : S.holdPct) / 100.0f * 6.0f;
            sp += ip * ki * dt * 60.0f * 0.1f;
        } else { ip = 0; }
        if (riding && S.horseSteerMs > 0 && !flying) {
            // On horseback: steer more softly instead of smoothing the steering. Smoothing (1.67 and before) adds
            // delay, and a delayed pull on two axes chases its own tail - the aim circled the target (a fox at 40 m
            // from a canter). A plain weaker pull has no delay, so it can't orbit; it also follows the stride's
            // bobbing less. Weaker the faster you ride (HorseSteerSmoothingMs 110 = about half strength at a trot).
            float hsp = sqrtf_(myVel.x * myVel.x + myVel.y * myVel.y);
            float hk = (hsp - 2.0f) / 6.0f; if (hk < 0) hk = 0; if (hk > 1) hk = 1;
            float g = 1.0f / (1.0f + (float)S.horseSteerMs / 110.0f * (0.8f + 0.7f * hk));
            sy *= g; sp *= g; hSy = sy; hSp = sp;
        } else { hSy = sy; hSp = sp; }
        // Follow-through (keeping pace with a moving target) goes on AFTER the horseback softening: 1.68 softened
        // it too, so the aim trailed running animals by 40-70 cm while you rode fast.
        { int fp = riding ? S.followHorsePct : S.followPct;
          if (!snake && !flying && fp > 0) { float g = (float)fp / 100.0f;
            // Horseback, target close and/or below you (wolves circling the horse, shooting down a slope): seen from
            // the saddle it sweeps across the view far faster, and the follow-through (which runs a moment behind)
            // kept turning after the target slowed or turned - the aim ran AHEAD of it (40-80 cm at 7-20 m, camera
            // pitched down 25-55 degrees). Ease follow-through off up close and when looking steeply down.
            if (riding) {
                float fc = dist < 20.0f ? 0.4f + 0.6f * (dist - 5.0f) / 15.0f : 1.0f; if (fc < 0.4f) fc = 0.4f;
                float dn = -rot.x;                                             // degrees below level
                float fpch = dn > 15.0f ? 1.0f - 0.5f * (dn - 15.0f) / 35.0f : 1.0f; if (fpch < 0.5f) fpch = 0.5f;
                g *= fc * fpch;
            }
            sy += ffy * g; sp += ffp * g; } }
        // Bounce cancel (horseback): undo the camera turn the horse's stride made since last frame. Only when you're
        // not touching the look stick (that's you aiming), and only small turns (a big one is a real camera move).
        { static float sumB = 0; static int nB = 0; static DWORD bLog = 0;
          // 1.80 cancelled every camera turn it didn't make, left/right too. When the horse slowed or turned, the
          // game's own camera follow counted as "bounce", got cancelled frame after frame, and the aim ran off
          // sideways by metres (errors of 6-40 m at a walk). Now: up/down only, only the back-and-forth part of it
          // (anything steady is the game's camera, not the stride), only at a trot or faster, only while on target.
          static float meanP = 0;
          float hsp2 = sqrtf_(myVel.x * myVel.x + myVel.y * myVel.y);
          if (riding && S.bobCancelPct > 0 && !flying) {
              float lx = CTRL_NORMAL(hLookLR), ly = CTRL_NORMAL(hLookUD);
              float a = dt / (0.4f + dt); meanP += (extP - meanP) * a;
              float hp = extP - meanP;
              float ahp = hp < 0 ? -hp : hp;
              if (lx * lx + ly * ly < 0.02f && hsp2 > 3.0f && ahp < 0.8f && errCmNow < 100.0f && !recoil) {
                  float g = (float)S.bobCancelPct / 100.0f;
                  sp -= hp * g;
                  sumB += ahp / (dt > 0 ? dt : 0.016f); nB++;
              }
              if (!bLog) bLog = now;
              if ((int)(now - bLog) > 3000) {
                  char m[160]; m[0] = 0; scat(m, "HorseBob: cancelled avg ", 160); sint(m, nB ? (long long)(sumB / nB) : 0, 160);
                  scat(m, " deg/s, trigger travel max ", 160); sint(m, (long long)(trigMax * 100), 160); scat(m, "%", 160);
                  logLine(m); sumB = 0; nB = 0; bLog = now; trigMax = 0;
              }
          } else { bLog = 0; meanP = 0; } }
        SET_CAM_REL_HEADING(CAM_REL_HEADING() + sy);
        SET_CAM_REL_PITCH(CAM_REL_PITCH() + sp);
        g_apY = sy; g_apP = sp;
    }
}

#ifdef NECKLOCK_CORE
// ---------------------------------------------------------------- hot-reload core entry points
static void __stdcall coreFiberProc(void*) { scriptMain(); for (;;) SwitchToFiber(g_hostFiber); }
static void* currentFiber() { void* f; __asm__ volatile("movq %%gs:0x20, %0" : "=r"(f)); return f; }
extern "C" __declspec(dllexport) int core_init(const char* logPath, const char* iniPath) {
    scpy(g_logPath, logPath, 520); scpy(g_iniPath, iniPath, 520);
    logLine("NeckLock core 1.88 loaded");
    if (!resolveScriptHook()) return 0;
    g_coreFiber = CreateFiber(512 * 1024, coreFiberProc, 0);
    return g_coreFiber != 0;
}
static int g_noFiber = 0;
extern "C" __declspec(dllexport) void core_tick() {
    void* f = currentFiber();
    // Only switch fibers if ScriptHook really runs this script as a fiber (0 / 0x1E00 = plain thread)
    if (!g_coreFiber || !f || (unsigned long long)f == 0x1E00ULL) {
        if (!g_noFiber) { g_noFiber = 1; logLine("ERROR: this ScriptHook doesn't run scripts as fibers - hot reload can't work. Use NeckLock-single.asi instead."); }
        return;
    }
    g_hostFiber = f; SwitchToFiber(g_coreFiber);
}
extern "C" __declspec(dllexport) int  core_busy() { return g_coreBusy; }
extern "C" __declspec(dllexport) void core_shutdown() {
    gameLockon(true);                                    // never leave the game's aim assist switched off
    if (g_coreFiber) { DeleteFiber(g_coreFiber); g_coreFiber = 0; }
}
extern "C" BOOL DllMain(HMODULE self, DWORD reason, void*) { if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(self); return 1; }
#else
extern "C" BOOL DllMain(HMODULE self, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        setupPaths(self);
        logLine("NeckLock 1.88 (single file) loaded");
        if (resolveScriptHook()) sh_scriptRegister(self, scriptMain);
        else logLine("ERROR: could not hook into ScriptHookRDR2 - mod inactive");
    } else if (reason == DLL_PROCESS_DETACH) {
        if (sh_scriptUnregister) sh_scriptUnregister(self);
    }
    return 1;
}
#endif
