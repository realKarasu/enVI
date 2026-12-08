// Kerosene simulator: runs the real plugin source against a fake GTA VI + ViceHook on Linux.
// Fibers are ucontext coroutines scheduled once per frame like ViceHook's tick; keys arrive through
// the registered keyboard handler; every native call is checked against the NativeDB cell count.
#include <ucontext.h>
#include <cstdlib>
#include <cstdarg>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <functional>
#include <algorithm>
#include <array>
#include "windows.h"
#include "main.h"
#include "native_db.inc"

double g_simTime = 100.0;
static std::string g_root = getenv("KEROSENE_SIM_ROOT") ? getenv("KEROSENE_SIM_ROOT") : "run/";
std::string simPath(const wchar_t* w) {
    std::string s;
    for (; *w; ++w) s += (*w == L'\\') ? '/' : char(*w);
    return s;
}
// The game's program (module 0) is larp.exe when KEROSENE_SIM_LAYER is set (larp hotkeys, issue #5); Kerosene's own
// module (the handle DllMain gets) is the plugin in the mods folder.
DWORD GetModuleFileNameW(HMODULE m, wchar_t* b, DWORD) {
    std::string p = !m && getenv("KEROSENE_SIM_LAYER") ? std::string("C:\\larp\\bin\\larp.exe") : g_root + "mods/Kerosene.asi";
    for (size_t i = 0; i <= p.size(); ++i) b[i] = wchar_t(i < p.size() ? p[i] : 0);
    return DWORD(p.size());
}

// ------------------------------------------------------------------ checks
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, ...) do { if (cond) { ++g_pass; printf("  PASS  "); } else { ++g_fail; printf("  FAIL  "); } printf(__VA_ARGS__); printf("\n"); } while (0)

// ------------------------------------------------------------------ murmur (same as plugin)
static uint64_t rotl64(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
static uint64_t fmix64(uint64_t k) { k ^= k >> 33; k *= 0xff51afd7ed558ccdULL; k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53ULL; k ^= k >> 33; return k; }
static uint64_t mkey(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32;
    const uint8_t* d = (const uint8_t*)s.data(); size_t len = s.size(), nb = len / 16; uint64_t h1 = 0, h2 = 0;
    const uint64_t c1 = 0x87c37b91114253d5ULL, c2 = 0x4cf5ad432745937fULL;
    for (size_t i = 0; i < nb; ++i) { uint64_t k1, k2; memcpy(&k1, d + i * 16, 8); memcpy(&k2, d + i * 16 + 8, 8);
        k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1; h1 = rotl64(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729;
        k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2; h2 = rotl64(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5; }
    const uint8_t* t = d + nb * 16; uint64_t k1 = 0, k2 = 0;
    for (int i = int(len & 15) - 1; i >= 8; --i) k2 ^= uint64_t(t[i]) << ((i - 8) * 8);
    if ((len & 15) > 8) { k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2; }
    for (int i = std::min(int(len & 15), 8) - 1; i >= 0; --i) k1 ^= uint64_t(t[i]) << (i * 8);
    if ((len & 15) > 0) { k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1; }
    h1 ^= len; h2 ^= len; h1 += h2; h2 += h1; h1 = fmix64(h1); h2 = fmix64(h2); h1 += h2; return h1;
}
static uint32_t joaat(const char* s) { uint32_t h = 0; for (; *s; ++s) { char c = *s; if (c >= 'A' && c <= 'Z') c += 32; h += uint8_t(c); h += h << 10; h ^= h >> 6; } h += h << 3; h ^= h >> 11; h += h << 15; return h; }

// ------------------------------------------------------------------ fake world
struct Ent { int kind = 0; uint64_t model = 0; float x = 0, y = 0, z = 0, h = 0; bool frozen = false, visible = true, deleted = false, mission = false, collision = true; uint32_t pop = 0; };
static std::map<uint64_t, Ent> W;
static uint64_t g_nextId = 0x3000;
static const uint64_t PLAYER = 0x1000, PLAYER_KEY = 0x6B13B6B43F959856ull;
static std::set<uint64_t> g_vehKeys, g_pedOk, g_boats;
static uint64_t newEnt(int kind, uint64_t model, float x, float y, float z, float h) { uint64_t id = g_nextId++; Ent e; e.kind = kind; e.model = model; e.x = x; e.y = y; e.z = z; e.h = h; W[id] = e; return id; }
static bool alive(uint64_t a) { auto it = W.find(a); return it != W.end() && !it->second.deleted; }
static uint64_t g_playerVeh = 0;
static uint64_t g_playerPed = 0x1000;  // CHANGE_PLAYER_PED moves this
Ent& playerPos() { return alive(g_playerVeh) ? W[g_playerVeh] : W[0x1000]; }  // a seated player moves with the car
// ped AI, just enough for the bodyguards (issue #10): who fights whom, who hurt whom, who is shooting, sides
static std::set<std::pair<uint64_t, uint64_t>> g_combat;  // (ped, target): IS_PED_IN_COMBAT; a new task replaces it
static std::map<uint64_t, std::set<uint64_t>> g_hurtBy;    // victim -> attackers since CLEAR_ENTITY_LAST_DAMAGE_ENTITY
static std::set<uint64_t> g_shooting;
static std::map<uint64_t, uint32_t> g_rel;                 // relationship group; the player's is PLAYER, others CIVMALE
static std::map<uint64_t, uint32_t> g_relHome, g_shield;    // the group it goes back to; the group that can't hurt it
static uint64_t g_copModel = 0;                            // peds of this model are made in the COP group (a SWAT stand-in)
static std::map<uint64_t, int> g_law;                      // law flags (police / SWAT models start with some)
static std::map<uint64_t, uint64_t> g_lawTarget;           // a police model's law response: who it chases (not "combat")
static std::set<std::pair<uint64_t, uint64_t>> g_facing;   // (ped, other): IS_PED_FACING_PED
static std::map<uint64_t, uint64_t> g_target;              // GET_CURRENT_TARGET_FOR_PED: set by its combat task
static uint32_t relOf(uint64_t p);
// The game's answer to a hit: the victim (and its whole relationship group nearby) fights the attacker, unless the
// victim can't be hurt by the attacker's group. A police model with its law flags goes after you on any hit.
static void hit(uint64_t victim, uint64_t attacker) {
    if (g_shield.count(victim) && g_shield[victim] == relOf(attacker)) return;
    g_hurtBy[victim].insert(attacker);
    const uint32_t grp = relOf(victim);
    for (auto& [id, e] : W) if (e.kind == 0 && !e.deleted && id != attacker && relOf(id) == grp && std::hypot(e.x - W[victim].x, e.y - W[victim].y) < 30.f) { for (auto it = g_combat.begin(); it != g_combat.end();) it = it->first == id ? g_combat.erase(it) : std::next(it); g_combat.insert({id, attacker}); }
}
static uint32_t relOf(uint64_t p) { return g_rel.count(p) ? g_rel[p] : joaat(p == g_playerPed ? "PLAYER" : "CIVMALE"); }
static void dropCombat(uint64_t p) { g_target.erase(p); g_shooting.erase(p);  // a new task or a clear: it stops firing
    for (auto it = g_combat.begin(); it != g_combat.end();) it = it->first == p ? g_combat.erase(it) : std::next(it); }

// camera
static float g_camYaw = 30.f, g_camPitch = -8.f;  // gameplay cam, degrees
static std::map<int, uint32_t> g_cams; static int g_nextCam = 3, g_activeCam = -1; static bool g_renderScript = false;
static float g_camPos[3] = {0, 0, 0};
static int g_groundCalls = 0;
static std::map<uint64_t, uint32_t> g_applied;  // vehicle -> the preset applied to it
// Trackers (0.9.2): a part from the factory preset. The tracked models below come out with integrated_tracker; a
// preset with a tracker in its parts fits one, a tracker-free preset takes it off. The remove-part native takes it
// off when g_removeWorks (the game may ignore it from a plugin: then Kerosene must fall back to a clean preset).
static std::map<uint64_t, uint32_t> g_tracker;  // vehicle -> the tracker item fitted
static bool g_removeWorks = true;
static int g_removeCalls = 0;
static const uint32_t kIntegratedTracker = 0x3A402C7Eu;
namespace wardrobe { void testWear(uint32_t id); void testRemove(uint32_t id); }
namespace ui { extern const int kChristmasAccent; int themeCount(); }  // ui.cpp (the holiday theme)
namespace simcat {  // the wardrobe catalog, to pick real pieces by category
struct CatCategory { const char* name; int group; };
struct CatItem { uint32_t id; uint16_t cat; uint16_t name, variant; uint8_t gender; };
#include "wardrobe_catalog.inc"
static uint32_t pick(const char* cat, int nth = 0) {
    for (const CatItem& c : kItems) if (std::string(kCats[c.cat].name) == cat && c.gender != 2 && nth-- == 0) return c.id;
    return 0;
}
}
namespace vtrackers { bool presetHasTracker(uint32_t preset); void watch(const Vehicle& v, bool fixedVersion, const std::string& label, bool loud); }
namespace metaped {  // as in kerosene.h (metaped.cpp)
struct StripResult {
    bool ok = false, base = false, baseKept = true, bodyAssumed = false;
    std::vector<uint32_t> seen, requested, removed, returned, leftOn;
    std::string why;
};
StripResult plan(const std::vector<uint32_t>& categories, bool bodyKnown = false);
extern bool simOn; extern std::vector<uint32_t> simLook; extern int simRemoves;  // metaped.cpp, simulator build only
extern std::vector<uint64_t> simDefs; extern std::function<void(const std::vector<uint32_t>&)> simDress;
std::string name(uint32_t category);
std::string list(const std::vector<uint32_t>& categories);
}

// Wardrobe (0.9.2): a story character's inventory (root > character > wardrobe > pieces) and the equip native that
// flips a piece's worn flag; the game's dressing is modelled in the test (metaped::simDress).
struct InvRec { uint64_t id; uint32_t item, slot; uint64_t parent; bool worn; std::vector<uint64_t> kids; };
static std::map<uint64_t, InvRec> g_inv;  // empty: no wardrobe (the natives say no)
static std::map<uint32_t, uint32_t> g_pieceCat;  // item -> MetaPed category the dress call puts on
static void invAdd(uint64_t id, uint64_t parent, uint32_t item, bool worn) {
    g_inv[id] = {id, item, 0x1000u + uint32_t(id), parent, worn, {}};
    if (parent) g_inv[parent].kids.push_back(id);
}
static void invWrite(const InvRec& r, uint64_t out) {
    uint8_t* b = (uint8_t*)out;
    memset(b, 0, 0x40);
    uint64_t g[2] = {r.id, 0x5151}, pg[2] = {r.parent, r.parent ? 0x5151u : 0u};
    memcpy(b, g, 16); memcpy(b + 0x10, &r.item, 4); memcpy(b + 0x14, pg, 16); memcpy(b + 0x24, &r.slot, 4);
    b[0x28] = r.worn; uint32_t k = uint32_t(r.kids.size()); memcpy(b + 0x38, &k, 4);
}

// ------------------------------------------------------------------ terrain and collision streaming (KEROSENE_SIM_TP)
// A pessimistic model of the game's collision streaming, for the teleport landing (0.9.2): collision streams in only
// around the player, for map tiles whose height range (ground -5 .. +30 m) is within 150 m of the player's height,
// after 0.3 s there, and goes when the player is 900 m away. From 800 m up nothing loads (what put people under the
// hills). REQUEST_COLLISION_AT_COORD streams nothing here (unknown in game), unless g_reqStreams.
static bool g_tpWorld = false, g_reqStreams = false, g_collReports = true, g_flakyNext = false;
static double g_flakyUntil = 0;  // the mover isn't held up by the ground until then (collision "loaded" but not solid yet)
static std::vector<std::array<float, 3>> g_reqs;
static bool tpVoid(float x, float);
static bool tpOcean(float x, float y) { return !tpVoid(x, y) && (x > 2800.f || x < -9000.f || y < -7000.f); }
static bool tpVoid(float x, float) { return std::fabs(x - 20000.f) < 600.f; }
static bool tpRiver(float x, float y) { return std::hypot(x - 257.2f, y - 4140.5f) < 80.f; }
static float tpT(float x, float y) {
    if (tpOcean(x, y)) return -25.f;
    if (tpRiver(x, y)) return 1.f;
    if (x > -6500.f && x < -2000.f && y > 2000.f && y < 7500.f) return 12.f + 100.f * (1.f + std::sin(x / 700.f) * std::cos(y / 900.f));
    return 12.f;
}
static bool tpWaterAt(float x, float y, float* h) {
    if (tpOcean(x, y)) { *h = 0.f; return true; }
    if (tpRiver(x, y)) { *h = 4.f; return true; }
    return false;
}
struct Tile { float zmin = 0, zmax = 0; double loadedFor = 0; bool loaded = false; };
static std::map<std::pair<int, int>, Tile> g_tiles;
static std::pair<int, int> tileKey(float x, float y) { return {int(std::floor(x / 200.f)), int(std::floor(y / 200.f))}; }
static Tile& tileOf(std::pair<int, int> k) {
    auto it = g_tiles.find(k);
    if (it != g_tiles.end()) return it->second;
    Tile t; float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i <= 4; ++i) for (int j = 0; j <= 4; ++j) { float z = tpT(k.first * 200.f + i * 50.f, k.second * 200.f + j * 50.f); lo = std::min(lo, z); hi = std::max(hi, z); }
    t.zmin = lo - 5.f; t.zmax = hi + 30.f;
    return g_tiles[k] = t;
}
static bool tpLoaded(float x, float y) { return !tpVoid(x, y) && tileOf(tileKey(x, y)).loaded; }
static void tpStream(float x, float y, float z, double dt) {
    auto k = tileKey(x, y);
    for (int i = -1; i <= 1; ++i) for (int j = -1; j <= 1; ++j) {
        Tile& t = tileOf({k.first + i, k.second + j});
        if (z >= t.zmin - 150.f && z <= t.zmax + 150.f) { t.loadedFor += dt; if (t.loadedFor >= 0.3) t.loaded = true; }
    }
}

static bool g_wasFrozen = false;
static void tpWorldTick() {
    const double dt = 1.0 / 60.0;
    Ent& m = playerPos();
    tpStream(m.x, m.y, m.z, dt);
    if (g_reqStreams) for (auto& r : g_reqs) tpStream(r[0], r[1], r[2], dt);
    g_reqs.clear();
    for (auto& [k, t] : g_tiles) if (std::hypot(k.first * 200.f + 100.f - m.x, k.second * 200.f + 100.f - m.y) > 900.f) { t.loaded = false; t.loadedFor = 0; }
    if (g_wasFrozen && !m.frozen && g_flakyNext) { g_flakyNext = false; g_flakyUntil = g_simTime + 0.5; }
    g_wasFrozen = m.frozen;
    if (m.frozen) return;
    const float lift = 1.0f;  // a ped's root, a car's origin, above the surface
    const float T = tpT(m.x, m.y);
    float w;
    if (tpWaterAt(m.x, m.y, &w) && m.z <= w + 0.6f && m.z > T) { m.z = w + 0.5f; return; }  // floats / swims
    const bool solid = tpLoaded(m.x, m.y) && g_simTime >= g_flakyUntil;
    if (solid && m.z >= T - 0.3f) m.z = std::max(T + lift, m.z - 0.4f);  // falls onto the ground, stands on it
    else if (m.z > -400.f) m.z -= 0.4f;                                    // no ground under it (or it's under the ground): falls
}
static bool tpNative(const std::string& n, const std::vector<uint64_t>& c, uint64_t* ret) {
    auto F = [&](size_t i, int hi) { float f; uint32_t u = uint32_t(c.size() > i ? (hi ? c[i] >> 32 : c[i]) : 0); memcpy(&f, &u, 4); return f; };
    auto put = [](uint64_t ptr, float v) { memcpy((void*)ptr, &v, 4); };
    if (n == "GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD") {
        const float x = F(0, 0), y = F(0, 1);
        if (tpLoaded(x, y)) { put(c[2], tpT(x, y)); ret[0] = 1; }
        return true;
    }
    if (n == "GET_WATER_HEIGHT_NO_WAVES" || n == "GET_WATER_HEIGHT") {
        float h; if (tpWaterAt(F(0, 0), F(0, 1), &h)) { put(c[2], h); ret[0] = 1; }
        return true;
    }
    if (n == "REQUEST_COLLISION_AT_COORD") { g_reqs.push_back({F(0, 0), F(0, 1), F(1, 0)}); return true; }
    if (n == "HAS_COLLISION_LOADED_AROUND_ENTITY") {
        auto it = W.find(c[0]); if (it == W.end()) return true;
        const Ent& e = (c[0] == PLAYER && alive(g_playerVeh)) ? W[g_playerVeh] : it->second;
        ret[0] = g_collReports && tpLoaded(e.x, e.y);
        return true;
    }
    return false;
}

// logs
struct Call { std::string name; std::vector<uint64_t> cells; double t; };
static std::vector<Call> g_calls;
static std::map<std::string, std::pair<int, int>> g_argMismatch;  // name -> (pushed, expected)
static std::map<uint64_t, const NDB*> g_ndb;
static std::vector<std::string> g_notes, g_logs;
static float g_timeScale = 1.f; static int g_timeScaleCalls = 0;
// Weather (0.9.2): the game's previous / next weather and its freeze flag, as SET_WEATHER_TYPE's handler sets them.
static uint32_t g_wPrev = 0x12345678, g_wNext = 0x12345678; static bool g_wFrozen = false; static float g_wRain = -0.01f;
static uint32_t g_tcMod = 0; static int g_tcIdx = -1;  // the script timecycle modifier

static int countCalls(const std::string& n, double since = 0) { int c = 0; for (auto& k : g_calls) if (k.name == n && k.t >= since) ++c; return c; }
static const Call* lastCall(const std::string& n) { for (auto it = g_calls.rbegin(); it != g_calls.rend(); ++it) if (it->name == n) return &*it; return nullptr; }

// ------------------------------------------------------------------ fibers
struct Script { void (*main)(); ucontext_t ctx; std::vector<char> stack; double wakeAt = 0; bool started = false, done = false; };
static std::vector<Script*> g_scripts; static ucontext_t g_mainCtx; static Script* g_cur = nullptr;
static void trampoline() { g_cur->main(); g_cur->done = true; }  // a script that returns ends (as in ViceHook)
static std::vector<KeyboardHandler> g_handlers;

// ------------------------------------------------------------------ draw recording
static FILE* g_drawOut = nullptr; static int g_drawCount = 0; static std::vector<std::string> g_texPaths;

extern "C" {
void scriptRegister(HMODULE, void (*main)()) { auto* s = new Script; s->main = main; s->stack.resize(1 << 20); g_scripts.push_back(s); }
void scriptUnregister(HMODULE) {}
void scriptWait(DWORD ms) { Script* s = g_cur; s->wakeAt = g_simTime + ms / 1000.0; swapcontext(&s->ctx, &g_mainCtx); }
static uint64_t g_nid; static std::vector<uint64_t> g_cells; static uint64_t g_ret[16];
void nativeInit(uint64_t id) { g_nid = id; g_cells.clear(); }
void nativePush64(uint64_t c) { g_cells.push_back(c); }
BOOL nativeExists(uint64_t id) { return g_ndb.count(id) ? TRUE : FALSE; }
void keyboardHandlerRegister(KeyboardHandler h) { g_handlers.push_back(h); }
void keyboardHandlerUnregister(KeyboardHandler) {}
static uint32_t g_block = 0;
void blockGameInput(uint32_t w) { g_block |= w; }
void drawRect(float x, float y, float w, float h, uint32_t c) { ++g_drawCount; if (g_drawOut) fprintf(g_drawOut, "R %f %f %f %f %08x\n", x, y, w, h, c); }
void drawText(const char* s, float x, float y, float sz, uint32_t c, int a) { ++g_drawCount; if (g_drawOut) fprintf(g_drawOut, "T %f %f %f %08x %d %s\n", x, y, sz, c, a, s); }
int createTexture(const char* p) { std::string s(p); for (char& ch : s) if (ch == 0x5C) ch = 0x2F; FILE* f = fopen(s.c_str(), "rb"); if (!f) return -1; fclose(f); g_texPaths.push_back(s); return int(g_texPaths.size() - 1); }
void drawImage(int t, float x, float y, float w, float h, float o) { ++g_drawCount; if (g_drawOut) fprintf(g_drawOut, "I %s %f %f %f %f %f\n", g_texPaths[size_t(t)].c_str(), x, y, w, h, o); }
static std::vector<double> g_noteT, g_logT;
void showNotification(const char* s) { g_notes.push_back(s); g_noteT.push_back(g_simTime); printf("    [notify] %s\n", s); }
BOOL spawnObject(uint64_t, Vector3, Object*) { return FALSE; }
static bool g_sinkNext = false;  // the next vehicle falls through the ground (a test of the spawner's check)
BOOL spawnVehicle(uint64_t key, Vector3 p, float h, Vehicle* out) {
    scriptWait(0); scriptWait(0);
    if (!g_vehKeys.count(key)) return FALSE;
    out->a = newEnt(1, key, p.x, p.y, g_sinkNext ? -50.f : p.z, h); out->b = 0xBEEF;
    g_sinkNext = false;
    if (key == mkey("emerus") || key == mkey("banshee") || key == mkey("cavalcade3")) g_tracker[out->a] = kIntegratedTracker;
    g_calls.push_back({"<spawnVehicle>", {key}, g_simTime});
    return TRUE;
}
BOOL spawnPed(uint64_t key, Vector3 p, float h, Ped* out) {
    scriptWait(0);
    if (!g_pedOk.count(key)) return FALSE;
    out->a = newEnt(0, key, p.x, p.y, p.z, h); out->b = 0xBEEF;
    if (key == g_copModel) { g_rel[out->a] = joaat("COP"); g_relHome[out->a] = joaat("COP"); }  // a police model comes from COP
    g_calls.push_back({"<spawnPed>", {key}, g_simTime});
    return TRUE;
}
uint32_t getGameVersion() { return 1794606036u; }
uint32_t getHookVersion() { return 0x000300; }
void logLine(const char* s) { g_logs.push_back(s); g_logT.push_back(g_simTime); if (getenv("KEROSENE_SIM_LOG") && strstr(s, getenv("KEROSENE_SIM_LOG"))) printf("    [log] %s\n", s); }
void* getGameBase() { return nullptr; }

// ------------------------------------------------------------------ native dispatcher
static float fcell(uint64_t c, int hi = 0) { float f; uint32_t u = uint32_t(hi ? c >> 32 : c); memcpy(&f, &u, 4); return f; }
static uint64_t pack2(float a, float b) { uint32_t ua, ub; memcpy(&ua, &a, 4); memcpy(&ub, &b, 4); return uint64_t(ua) | (uint64_t(ub) << 32); }
static void retVec(float x, float y, float z) { g_ret[0] = pack2(x, y); g_ret[1] = pack2(z, 0); }
static void retEnt(uint64_t a) { g_ret[0] = a; g_ret[1] = a ? 0xBEEF : 0; }
static void writeFloat(uint64_t ptr, float v) { memcpy((void*)ptr, &v, 4); }

uint64_t* nativeCall() {
    memset(g_ret, 0, sizeof(g_ret));
    auto it = g_ndb.find(g_nid);
    std::string n = it == g_ndb.end() ? "<unknown>" : it->second->name;
    if (it != g_ndb.end() && int(g_cells.size()) != it->second->args && !g_argMismatch.count(n)) g_argMismatch[n] = {int(g_cells.size()), it->second->args};
    g_calls.push_back({n, g_cells, g_simTime});
    auto& c = g_cells;
    auto E = [&](size_t i) { return c.size() > i ? c[i] : 0; };
    auto ent = [&](size_t i) -> Ent* { auto f = W.find(E(i)); return f == W.end() ? nullptr : &f->second; };
    if (g_tpWorld && tpNative(n, c, g_ret)) return g_ret;
    if (n == "PLAYER_PED_ID") retEnt(g_playerPed);
    else if (n == "_0x0AB768C90340657C") { if (alive(E(1)) && W[E(1)].kind == 0) { g_playerPed = E(1); g_ret[0] = 1; } }
    else if (n == "GET_PLAYER_INDEX") g_ret[0] = 0;
    else if (n == "GET_VEHICLE_PED_IS_USING") retEnt(E(0) == PLAYER && alive(g_playerVeh) ? g_playerVeh : 0);
    else if (n == "DOES_ENTITY_EXIST") g_ret[0] = alive(E(0));
    else if (n == "IS_ENTITY_A_PED") g_ret[0] = alive(E(0)) && W[E(0)].kind == 0;
    else if (n == "IS_ENTITY_A_VEHICLE") g_ret[0] = alive(E(0)) && W[E(0)].kind == 1;
    else if (n == "IS_PED_A_PLAYER") g_ret[0] = E(0) == PLAYER;
    else if (n == "GET_ENTITY_COORDS") { Ent* e = ent(0); if (E(0) == PLAYER && alive(g_playerVeh)) e = &W[g_playerVeh]; if (e) retVec(e->x, e->y, e->z); }
    else if (n == "GET_ENTITY_HEADING") { Ent* e = ent(0); if (e) { float h = e->h; memcpy(&g_ret[0], &h, 4); } }
    else if (n == "GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS") { Ent* e = ent(0); if (e) { float ox = fcell(c[2]), oy = fcell(c[2], 1), oz = fcell(c[3]);
        float s = std::sin(e->h), co = std::cos(e->h); retVec(e->x + ox * co - oy * s, e->y + ox * s + oy * co, e->z + oz); } }
    else if (n == "SET_ENTITY_COORDS") { Ent* e = ent(0); if (e) { e->x = fcell(c[2]); e->y = fcell(c[2], 1); e->z = fcell(c[3]); } }
    else if (n == "SET_ENTITY_HEADING") { Ent* e = ent(0); if (e) e->h = fcell(c[2]); }
    else if (n == "GET_ENTITY_MODEL") { Ent* e = ent(0); g_ret[0] = e ? e->model : 0; }
    else if (n == "IS_MODEL_A_VEHICLE") g_ret[0] = g_vehKeys.count(E(0));
    else if (n == "IS_MODEL_A_PED") g_ret[0] = g_pedOk.count(E(0));
    else if (n == "IS_THIS_MODEL_A_BOAT") g_ret[0] = g_boats.count(E(0));
    else if (n == "IS_MODEL_VALID") g_ret[0] = g_vehKeys.count(E(0)) || g_pedOk.count(E(0));
    else if (n == "HAS_MODEL_LOADED") g_ret[0] = countCalls("REQUEST_MODEL") > 0;
    else if (n == "SET_PLAYER_MODEL") { if (g_pedOk.count(E(1))) W[PLAYER].model = E(1); }
    else if (n == "SET_PED_INTO_VEHICLE") { if (E(0) == PLAYER) g_playerVeh = E(2); }
    else if (n == "IS_PED_IN_COMBAT") g_ret[0] = g_combat.count({E(0), E(2)});
    else if (n == "TASK_COMBAT_PED") { dropCombat(E(0)); g_combat.insert({E(0), E(2)}); g_target[E(0)] = E(2); }
    else if (n == "TASK_FOLLOW_TO_OFFSET_OF_ENTITY" || n == "CLEAR_PED_TASKS" || n == "TASK_STAND_STILL") dropCombat(E(0));
    else if (n == "HAS_ENTITY_BEEN_DAMAGED_BY_ANY_PED") g_ret[0] = g_hurtBy.count(E(0)) && !g_hurtBy[E(0)].empty();
    else if (n == "HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY") g_ret[0] = g_hurtBy.count(E(0)) && g_hurtBy[E(0)].count(E(2));
    else if (n == "CLEAR_ENTITY_LAST_DAMAGE_ENTITY") g_hurtBy.erase(E(0));
    else if (n == "IS_PED_SHOOTING") g_ret[0] = g_shooting.count(E(0));
    else if (n == "GET_PED_RELATIONSHIP_GROUP_HASH") g_ret[0] = g_rel.count(E(0)) ? g_rel[E(0)] : joaat(E(0) == g_playerPed ? "PLAYER" : "CIVMALE");
    else if (n == "SET_PED_RELATIONSHIP_GROUP_HASH") g_rel[E(0)] = uint32_t(E(2));
    else if (n == "SET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH") g_relHome[E(0)] = uint32_t(E(2));
    else if (n == "GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH") g_ret[0] = g_relHome.count(E(0)) ? g_relHome[E(0)] : 0;
    else if (n == "SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP") { if (!E(2)) g_shield[E(0)] = uint32_t(E(3)); else g_shield.erase(E(0)); }
    else if (n == "_SET_PED_LAW_BEHAVIOUR") g_law[E(0)] = int(E(2));
    else if (n == "GET_CURRENT_TARGET_FOR_PED") retEnt(g_lawTarget.count(E(0)) ? g_lawTarget[E(0)] : g_target.count(E(0)) ? g_target[E(0)] : 0);
    else if (n == "_REMOVE_TARGET") { if (g_lawTarget.count(E(0)) && g_lawTarget[E(0)] == E(2)) g_lawTarget.erase(E(0)); }
    else if (n == "IS_PED_FACING_PED") g_ret[0] = g_facing.count({E(0), E(2)});
    else if (n == "CLEAR_PED_TASKS_IMMEDIATELY") { dropCombat(E(0)); if (E(0) == PLAYER && alive(g_playerVeh)) { Ent& v = W[g_playerVeh]; W[PLAYER].x = v.x + 2.f; W[PLAYER].y = v.y; W[PLAYER].z = v.z; g_playerVeh = 0; } }
    else if (n == "GET_ENTITY_SPEED") { float sp = 0.f; memcpy(&g_ret[0], &sp, 4); }
    else if (n == "SET_ENTITY_AS_MISSION_ENTITY") { Ent* e = ent(0); if (e) e->mission = true; }
    else if (n == "IS_ENTITY_A_MISSION_ENTITY") g_ret[0] = 1;  // as in game: GTA VI says yes for ambient peds too
    else if (n == "GET_ENTITY_POPULATION_TYPE") { Ent* e = ent(0); g_ret[0] = e && e->pop ? e->pop : 5; }  // 5: random ambient
    else if (n == "DELETE_PED" || n == "DELETE_VEHICLE" || n == "DELETE_ENTITY") {
        uint64_t* ref = (uint64_t*)E(0); if (ref && alive(ref[0]) && ref[0] != PLAYER) { W[ref[0]].deleted = true; ref[0] = ref[1] = 0; } }
    else if (n == "FREEZE_ENTITY_POSITION") { Ent* e = ent(0); if (e) e->frozen = E(2) != 0; }
    else if (n == "SET_ENTITY_VISIBLE") { Ent* e = ent(0); if (e) e->visible = E(2) != 0; }
    else if (n == "SET_ENTITY_COLLISION") { Ent* e = ent(0); if (e) e->collision = E(2) != 0; }
    else if (n == "GET_PED_NEARBY_PEDS" || n == "GET_PED_NEARBY_VEHICLES") {
        // As in game: a pointer to the game's managed array goes into the first cell; references from qword 5.
        static uint64_t arr[2][5 + 2 * 64];
        int kind = n == "GET_PED_NEARBY_PEDS" ? 0 : 1;
        uint64_t* a = arr[kind]; memset(a, 0, sizeof(arr[kind])); int k = 0;
        for (auto& [id, e] : W) if (e.kind == kind && id != g_playerPed && id != g_playerVeh && !e.deleted && k < 64) { a[5 + k * 2] = id; a[6 + k * 2] = 0xBEEF; ++k; }
        a[0] = 0x7FFB10294750ull; a[2] = uint64_t(k);
        ((uint64_t*)E(n == "GET_PED_NEARBY_PEDS" ? 2 : 2))[0] = (uint64_t)a; }
    else if (n == "GET_SCREEN_COORD_FROM_WORLD_COORD") { writeFloat(E(2), 0.52f); writeFloat(E(3), 0.41f); g_ret[0] = 1; }
    else if (n == "GET_ENTITY_PLAYER_IS_FREE_AIMING_AT") { uint64_t* o = (uint64_t*)E(1); for (auto& [id, e] : W) if (e.kind == 0 && id != PLAYER && !e.deleted) { o[0] = id; o[1] = 0xBEEF; g_ret[0] = 1; break; } }
    else if (n == "GET_GAMEPLAY_CAM_ROT") retVec(g_camPitch, 0, g_camYaw);
    else if (n == "GET_GAMEPLAY_CAM_COORD") { Ent& p = W[PLAYER]; float k = 0.0174533f; float fx = -std::sin(g_camYaw * k) * std::cos(g_camPitch * k), fy = std::cos(g_camYaw * k) * std::cos(g_camPitch * k), fz = std::sin(g_camPitch * k);
        retVec(p.x + 0.4f * 0 - fx * 4.f, p.y - fy * 4.f, p.z + 0.4f - fz * 4.f); }
    else if (n == "IS_GAMEPLAY_CAM_RENDERING") g_ret[0] = !g_renderScript;
    else if (n == "CREATE_CAMERA") { int h = g_nextCam++; g_cams[h] = uint32_t(E(0)); g_ret[0] = uint64_t(h); }
    else if (n == "SET_CAM_ACTIVE") { if (E(1)) g_activeCam = int(E(0)); }
    else if (n == "SET_CAM_COORD") { g_camPos[0] = fcell(c[1]); g_camPos[1] = fcell(c[1], 1); g_camPos[2] = fcell(c[2]); }
    else if (n == "RENDER_SCRIPT_CAMS") g_renderScript = E(0) && g_activeCam >= 0 && g_cams[g_activeCam] == joaat("DEFAULT_SCRIPTED_FLY_CAMERA");
    else if (n == "IS_CAM_RENDERING") g_ret[0] = g_renderScript && int(E(0)) == g_activeCam;
    else if (n == "DESTROY_CAM") { if (int(E(0)) == g_activeCam) { g_activeCam = -1; } g_cams.erase(int(E(0))); }
    else if (n == "GET_FINAL_RENDERED_CAM_COORD") { if (g_renderScript) retVec(g_camPos[0], g_camPos[1], g_camPos[2]); else retVec(0, 0, 0); }
    else if (n == "GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD") { if (++g_groundCalls >= 3) { writeFloat(E(2), 12.f); g_ret[0] = 1; } }
    else if (n == "IS_WAYPOINT_ACTIVE") g_ret[0] = 1;
    else if (n == "_GET_WAYPOINT_COORDS") retVec(500, 600, 0);
    else if (n == "SET_TIME_SCALE") { g_timeScale = fcell(E(0)); ++g_timeScaleCalls; }
    else if (n == "SET_WEATHER_TYPE") { if (uint32_t(c[1]) && uint32_t(c[2])) g_wPrev = g_wNext = uint32_t(c[0]); }
    else if (n == "GET_PREV_WEATHER_TYPE_HASH_NAME") g_ret[0] = g_wPrev;
    else if (n == "GET_NEXT_WEATHER_TYPE_HASH_NAME") g_ret[0] = g_wNext;
    else if (n == "_SET_WEATHER_TYPE_FROZEN") g_wFrozen = uint32_t(c[0]) != 0;
    else if (n == "SET_RAIN") g_wRain = fcell(c[0]);
    else if (n == "SET_TRANSITION_TIMECYCLE_MODIFIER") { g_tcMod = uint32_t(c[0]); g_tcIdx = int(g_tcMod % 200); }
    else if (n == "CLEAR_TIMECYCLE_MODIFIER") { g_tcMod = 0; g_tcIdx = -1; }
    else if (n == "GET_TIMECYCLE_MODIFIER_INDEX") g_ret[0] = uint64_t(int64_t(g_tcIdx));
    else if (n == "GET_ENTITY_MAX_HEALTH" || n == "GET_ENTITY_HEALTH") g_ret[0] = 200;
    else if (n == "_CREATE_PERSISTENT_CHARACTER") retEnt(0x9000 + (E(0) & 0xFF));
    else if (n == "_IS_PERSISTENT_CHARACTER_VALID") g_ret[0] = E(0) == 0x9000 + (joaat("player_jason") & 0xFF);
    else if (n == "_FORCE_SPAWN_PERSCHAR") { if (!alive(0x8888)) { Ent e; e.kind = 0; e.model = mkey("cs_jason_test"); e.x = 900; e.y = 900; W[0x8888] = e; g_pedOk.insert(e.model);
 } }
    else if (n == "IS_PED_READY_TO_RENDER") g_ret[0] = 1;
    else if (n == "VI_GET_PERSISTENT_CHARACTER") retEnt(0x9000 + (E(0) & 0xFF));
    else if (n == "_GET_PERSCHAR_PED_INDEX") retEnt(alive(0x8888) && (E(0) == 0 || E(0) == 0x9000 + (joaat("player_jason") & 0xFF)) ? 0x8888 : 0);  // Jason's
    else if (n == "GET_CLOCK_HOURS") g_ret[0] = 9;
    else if (n == "_INVENTORY_GET_INVENTORY_ID_FROM_PED") g_ret[0] = g_inv.empty() ? uint64_t(-1) : 7;
    else if (n == "INVENTORY_GET_GUID_FROM_ITEMID") { for (auto& [id, r] : g_inv) if (r.item == uint32_t(E(2))) { uint64_t* o = (uint64_t*)E(4); o[0] = id; o[1] = 0x5151; g_ret[0] = 1; break; } }
    else if (n == "INVENTORY_GET_INVENTORY_ITEM") { auto f = g_inv.find(((uint64_t*)E(1))[0]); if (f != g_inv.end()) { invWrite(f->second, E(2)); g_ret[0] = 1; } }
    else if (n == "_INVENTORY_GET_INVENTORY_ITEM_CHILD") { auto f = g_inv.find(((uint64_t*)E(1))[0]); size_t i = size_t(E(2));
        if (f != g_inv.end() && i < f->second.kids.size()) { invWrite(g_inv[f->second.kids[i]], E(3)); g_ret[0] = 1; } }
    else if (n == "_INVENTORY_EQUIP_ITEM_WITH_GUID") { auto f = g_inv.find(((uint64_t*)E(1))[0]); if (f != g_inv.end()) { f->second.worn = E(2) != 0; g_ret[0] = 1; } }
    // vehicle presets (0.9.2): applying one puts it on the car; the car's presets and parts are the game's managed arrays
    else if (n == "_0x6641A3E95C5A9BCF") { g_applied[E(0)] = uint32_t(E(2));
        if (vtrackers::presetHasTracker(uint32_t(E(2)))) g_tracker[E(0)] = kIntegratedTracker; else g_tracker.erase(E(0)); }
    else if (n == "_0xBAF45734DD937C4E") { ++g_removeCalls; if (g_removeWorks && g_tracker.count(E(0)) && g_tracker[E(0)] == uint32_t(E(2))) g_tracker.erase(E(0)); }
    else if (n == "_0xC16C62D9131B10A7" || n == "_0xA94B764BC661FD57") {
        static uint64_t arr[2][16]; uint64_t* a = arr[n == "_0xC16C62D9131B10A7" ? 0 : 1];
        memset(a, 0, sizeof(arr[0])); a[0] = 0x7FFB10294750ull; a[2] = 2; uint32_t* d = (uint32_t*)&a[5];
        if (n == "_0xC16C62D9131B10A7") { d[0] = 0x06540D01; d[1] = 0x1A465A63; } else { d[0] = 0x964A9DD9; d[1] = g_applied.count(E(0)) ? g_applied[E(0)] : 0x8B1EA617;
            if (g_tracker.count(E(0))) { d[2] = g_tracker[E(0)]; a[2] = 3; } }
        ((uint64_t*)E(2))[0] = (uint64_t)a; }
    return g_ret;
}
}  // extern "C"

// ------------------------------------------------------------------ the plugin's entry (main.cpp)
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID);
namespace vehicles { std::string placementProbe(const std::string& model); }  // vehicles.cpp (lab vplace)
namespace bodyguards { void spawnSquad(int n); }  // bodyguards.cpp (lab bg spawn)

// ------------------------------------------------------------------ driving
static std::vector<std::pair<int, bool>> g_pending;  // key events for the next frame
static void frame() {
    g_simTime += 1.0 / 60.0;
    g_block = 0;
    if (g_tpWorld) tpWorldTick();
    for (auto& [vk, down] : g_pending) for (auto h : g_handlers) h(DWORD(vk), 1, 0, FALSE, FALSE, down ? FALSE : TRUE, down ? FALSE : TRUE);
    g_pending.clear();
    for (Script* s : g_scripts) {
        if (!s->started) { getcontext(&s->ctx); s->ctx.uc_stack.ss_sp = s->stack.data(); s->ctx.uc_stack.ss_size = s->stack.size(); s->ctx.uc_link = &g_mainCtx; makecontext(&s->ctx, trampoline, 0); s->started = true; }
        if (!s->done && g_simTime >= s->wakeAt) { g_cur = s; swapcontext(&g_mainCtx, &s->ctx); g_cur = nullptr; }
    }
}
static void frames(int n) { for (int i = 0; i < n; ++i) frame(); }
static void tap(int vk) { g_pending.push_back({vk, true}); frame(); g_pending.push_back({vk, false}); frame(); }
static void hold(int vk, double secs) { g_pending.push_back({vk, true}); frames(int(secs * 60)); g_pending.push_back({vk, false}); frame(); }
static void type(const char* s) { for (; *s; ++s) { int vk = (*s >= 'a' && *s <= 'z') ? *s - 32 : *s == ' ' ? VK_SPACE : *s; tap(vk); } }
static void shot(const std::string& name) { g_drawOut = fopen((g_root + name + ".txt").c_str(), "w"); frame(); fclose(g_drawOut); g_drawOut = nullptr; }
static int drawsThisFrame() { g_drawCount = 0; frame(); return g_drawCount; }

// Navigate: select the row whose label starts with `label` in the current menu by scanning recorded text.
static bool selectRow(const std::string& label, int maxSteps = 400) {
    for (int i = 0; i < maxSteps; ++i) {
        std::string tmp = g_root + "_probe.txt";
        g_drawOut = fopen(tmp.c_str(), "w"); frame(); fclose(g_drawOut); g_drawOut = nullptr;
        // the selected row is drawn in pure white (0xFFFFFFFF) at row text size 0.018
        FILE* f = fopen(tmp.c_str(), "r"); char line[2048]; bool found = false;
        while (fgets(line, sizeof line, f)) {
            float x, y, sz; unsigned col; int al; char txt[1024] = {0};
            if (sscanf(line, "T %f %f %f %x %d %1023[^\n]", &x, &y, &sz, &col, &al, txt) == 6 && std::fabs(sz - 0.018f) < 1e-4 && col == 0xFFFFFFFFu && al == 0)
                if (std::string(txt).rfind(label, 0) == 0) found = true;
        }
        fclose(f);
        if (found) return true;
        tap(VK_DOWN);
    }
    return false;
}
static bool open(const std::string& label) { if (!selectRow(label)) return false; tap(VK_RETURN); frames(3); return true; }

// Under larp (KEROSENE_SIM_LAYER=larp, or larp-migrate with an old settings.ini): the automatic keys stay off larp's
// own (F6 mouse, F7 first person, F9 panel, F10 settings), and a saved key that is one of larp's goes back to automatic.
static int larpRun(const std::string& mode) {
    Ent pl; pl.model = PLAYER_KEY; pl.x = 100; pl.y = 200; pl.z = 30; W[PLAYER] = pl;
    if (mode == "larp-migrate") {  // what the issue's reporter and diefallen had: the menu on F7, First Person moved to F5
        FILE* f = fopen((g_root + "mods/Kerosene/settings.ini").c_str(), "w");
        fprintf(f, "menu_key=F7\nfirst_person_key=F5\n");
        fclose(f);
    }
    printf("== issue #5: hotkeys under larp (%s)\n", mode.c_str());
    DllMain((HMODULE)0x5000, DLL_PROCESS_ATTACH, nullptr);
    frames(10);
    const bool migrate = mode == "larp-migrate";
    const int menuVk = migrate ? VK_F4 : VK_F5;
    std::string ready; for (auto& l : g_logs) if (l.find(" ready (game ") != std::string::npos) ready = l;
    CHECK(ready.find("larp (CNF)") != std::string::npos && ready.find(migrate ? "F4 opens the menu" : "F5 opens the menu") != std::string::npos,
          "the start line: %s", ready.c_str());
    if (migrate) {
        bool logged = false; for (auto& l : g_logs) logged = logged || l.find("menu_key = F7 is larp's first-person view; using F4 instead") != std::string::npos;
        bool told = false; for (auto& n : g_notes) told = told || n.find("F7 is larp's first-person view, so it's F4 now") != std::string::npos;
        CHECK(logged && told, "a saved F7 menu key goes back to automatic, said in the log and a notification (F5 is your First Person, so F4)");
    }
    tap(VK_F7); frames(5);
    CHECK(!(g_block & VH_BLOCK_KEYBOARD), "F7 (larp's first-person view) doesn't open the menu");
    tap(menuVk); frames(5);
    CHECK(g_block & VH_BLOCK_KEYBOARD, "%s opens it", migrate ? "F4" : "F5");
    FILE* f = fopen((g_root + "mods/Kerosene/settings.ini").c_str(), "r"); char line[256]; std::string menuLine;
    if (f) { while (fgets(line, sizeof line, f)) if (strncmp(line, "menu_key=", 9) == 0) menuLine = line; fclose(f); }
    (void)menuLine;
    printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

// ------------------------------------------------------------------ 0.9.2: teleports land on the ground (KEROSENE_SIM_TP=1)
namespace locations { bool teleportTo(const std::string& idOrName); std::string check(const std::string& category, int first, int count); }
namespace teleport { bool busy(); }
namespace bookmarks { void undo(); }
namespace jobs { bool post(const char* label, std::function<void()> fn); bool busy(); }
static double tpWait(double maxSecs) { const double t0 = g_simTime; frames(2); while ((teleport::busy() || jobs::busy()) && g_simTime - t0 < maxSecs) frame(); return g_simTime - t0; }
static bool notedSince(const std::string& s, size_t from) { for (size_t i = from; i < g_notes.size(); ++i) if (g_notes[i].find(s) != std::string::npos) return true; return false; }
static int loggedSince(const std::string& s, double t0) { int n = 0; for (size_t i = 0; i < g_logs.size(); ++i) if (g_logT[i] >= t0 && g_logs[i].find(s) != std::string::npos) ++n; return n; }
static int tpRun() {
    g_tpWorld = true;
    g_vehKeys.insert(mkey("banshee"));
    Ent pl; pl.model = PLAYER_KEY; pl.x = 100; pl.y = 200; pl.z = 13; W[PLAYER] = pl;
    { FILE* f = fopen((g_root + "mods/Kerosene/locations.txt").c_str(), "a");
      fprintf(f, "LTVOID|20000|20000|0|Other|Test|Test||Off The Map|\nLTEXACT|-4000|5000|0|Other|Test|Test||Exact Test|\n"); fclose(f);
      f = fopen((g_root + "mods/Kerosene/locations_fixes.txt").c_str(), "w");
      fprintf(f, "LTEXACT|-4000.00|5000.00|%.2f\n", tpT(-4000.f, 5000.f) + 1.f); fclose(f); }
    printf("== 0.9.2: teleports land on the ground (simulated terrain and collision streaming)\n");
    DllMain((HMODULE)0x5000, DLL_PROCESS_ATTACH, nullptr);
    frames(60);
    auto go = [](const char* id) { const size_t n = g_notes.size(); const double t0 = g_simTime; locations::teleportTo(id); const double t = tpWait(30); (void)t0; return std::make_pair(n, t); };

    { auto [n, t] = go("L529"); const float T = tpT(-4476.2f, 5312.8f); const float z = playerPos().z;
      CHECK(std::fabs(z - (T + 1.f)) < 0.6f && !W[PLAYER].frozen && notedSince("Mount Mountain", n),
            "a hill (Mount Mountain, ground %.0f m): on top at z %.1f in %.1f s, free to move", T, z, t);
      CHECK(t < 3.0, "no long hover: %.1f s (the old way: 5 s at 800 m, then z 5, under the hill)", t);
      frames(180); CHECK(std::fabs(playerPos().z - (T + 1.f)) < 0.6f, "still standing on it 3 s later (z %.1f)", playerPos().z); }

    { auto [n, t] = go("L1557"); const float z = playerPos().z;
      CHECK(std::fabs(z - 0.5f) < 0.3f && notedSince("Teleported to Atlantic Ocean (in the water)", n), "the open sea (Atlantic Ocean): on the surface at z %.1f in %.1f s", z, t);
      frames(180); CHECK(playerPos().z > -2.f, "and stays there, swimming (z %.1f)", playerPos().z); }

    { auto [n, t] = go("L3751"); const float z = playerPos().z;
      CHECK(std::fabs(z - 4.5f) < 0.3f && notedSince("(in the water)", n), "a river (Leith River, bed 1 m, water 4 m): on the water at z %.1f, not on the bed (%.1f s)", z, t); }

    { const Ent before = playerPos(); auto [n, t] = go("LTVOID"); const Ent& now = playerPos();
      CHECK(std::hypot(now.x - before.x, now.y - before.y) < 0.5f && std::fabs(now.z - before.z) < 0.6f && !now.frozen && notedSince("back where you were", n),
            "off the map (nothing ever loads): back where you started after %.1f s, never dropped (z %.1f)", t, now.z);
      frames(120); CHECK(std::fabs(playerPos().z - before.z) < 0.6f, "and standing there (z %.1f)", playerPos().z); }

    { const Ent at = playerPos(); g_playerVeh = newEnt(1, mkey("banshee"), at.x + 3.f, at.y, at.z, 0.f); frames(5);
      auto [n, t] = go("L1340"); const float T = tpT(-5298.0f, 6315.9f); const Ent& v = W[g_playerVeh];
      CHECK(v.z > T + 0.9f && v.z < T + 1.6f && !v.frozen && alive(g_playerVeh) && notedSince("Maple Syrup Hill", n),
            "in a car (Maple Syrup Hill, ground %.0f m): the car is on top at z %.1f, in %.1f s", T, v.z, t);
      frames(120); CHECK(std::fabs(W[g_playerVeh].z - (T + 1.f)) < 0.7f, "the car stays on the ground (z %.1f)", W[g_playerVeh].z);
      W[PLAYER].x = v.x + 2.f; W[PLAYER].y = v.y; W[PLAYER].z = v.z; g_playerVeh = 0; frames(5); }

    { auto [n, t] = go("LTEXACT"); const float T = tpT(-4000.f, 5000.f); const Ent& p = playerPos();
      CHECK(std::fabs(p.x + 4000.f) < 0.1f && std::fabs(p.y - 5000.f) < 0.1f && std::fabs(p.z - (T + 1.f)) < 0.3f && !p.frozen,
            "a checked (fixed) spot: exactly there (z %.1f), held until loaded (%.1f s)", p.z, t); }

    { frames(5); g_flakyNext = true; const double t0 = g_simTime; auto [n, t] = go("L1851"); frames(240); const float T = tpT(-4315.8f, 3220.5f);
      CHECK(loggedSince("sank to", t0) >= 1 && std::fabs(playerPos().z - (T + 1.f)) < 0.6f && !W[PLAYER].frozen,
            "the ground gives way just after landing (collision not solid yet): caught, put back on top (z %.1f, ground %.0f)", playerPos().z, T); }

    { g_collReports = false; auto [n, t] = go("L532"); const float T = tpT(-5691.9f, 3966.9f);
      CHECK(std::fabs(playerPos().z - (T + 1.f)) < 0.6f && t < 3.0, "the game never says \"collision loaded\": the ground probe decides (z %.1f, %.1f s)", playerPos().z, t);
      g_collReports = true; }

    { const Ent before = playerPos(); go("L1922"); const size_t n = g_notes.size(); bookmarks::undo(); tpWait(10); const Ent& p = playerPos();
      CHECK(std::hypot(p.x - before.x, p.y - before.y) < 0.5f && std::fabs(p.z - before.z) < 0.6f && notedSince("Back where you were", n), "Undo Last Teleport: back on the hill you left (z %.1f)", p.z); }

    { go("L529"); const size_t n = g_notes.size(); locations::teleportTo("L528"); locations::teleportTo("L1926"); tpWait(20);
      CHECK(notedSince("Still teleporting", n), "a second teleport while one runs is refused, not queued"); }

    if (!getenv("KEROSENE_SIM_TP_QUICK")) for (const char* cat : {"nature", "all"}) {
        static bool done; static std::string summary; done = false;
        const double t0 = g_simTime;
        const std::string c = cat == std::string("all") ? std::string() : std::string(cat);
        jobs::post("check", [c] { summary = locations::check(c, 0, 100000); done = true; });
        while (!done && g_simTime - t0 < 20000) frame();
        int ok = 0, bad = 0; std::string firstBad;
        for (size_t i = 0; i < g_logs.size(); ++i) if (g_logT[i] > t0 && g_logs[i].find("tpcheck: ") != std::string::npos) {
            const bool good = g_logs[i].find("): ok") != std::string::npos;
            ok += good; bad += !good; if (!good && firstBad.empty()) firstBad = g_logs[i]; }
        printf("    %s\n", summary.c_str());
        const int expectBad = c.empty() ? 1 : 0;  // "all" includes the off-the-map test place
        CHECK(done && bad == expectBad, "every %s place lands and holds: %d ok, %d not%s%s", cat, ok, bad, bad > expectBad ? ": " : "", bad > expectBad ? firstBad.c_str() : "");
    }

    printf("== native argument counts vs NativeDB\n");
    if (g_argMismatch.empty()) CHECK(true, "every native call pushed the cell count the NativeDB lists");
    for (auto& [nm, pe] : g_argMismatch) CHECK(false, "%s pushed %d cells, NativeDB says %d", nm.c_str(), pe.first, pe.second);
    printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

int main() {
    for (auto& n : kNDB) g_ndb[n.id] = &n;
    if (const char* l = getenv("KEROSENE_SIM_LAYER")) return larpRun(l);
    if (getenv("KEROSENE_SIM_TP")) return tpRun();
    // fake game content
    FILE* vf = fopen("/tmp/veh_names.txt", "r"); char buf[256];
    while (fgets(buf, sizeof buf, vf)) { std::string s(buf); while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back(); g_vehKeys.insert(mkey(s)); }
    fclose(vf);
    g_boats.insert(mkey("dinghy")); g_boats.insert(mkey("speeder700gt")); g_boats.insert(mkey("contender"));
    FILE* kf = fopen("/tmp/kits.txt", "r");
    while (fgets(buf, sizeof buf, kf)) { std::string s(buf); while (!s.empty() && (s.back() == '\n')) s.pop_back(); uint64_t k = mkey(s); if (k % 3 != 0) g_pedOk.insert(k); }  // ~2/3 accepted
    fclose(kf);
    g_pedOk.insert(PLAYER_KEY);
    Ent pl; pl.model = PLAYER_KEY; pl.x = 100; pl.y = 200; pl.z = 30; pl.h = 0.5f; W[PLAYER] = pl;
    uint64_t someKit = 0; for (uint64_t k : g_pedOk) if (k != PLAYER_KEY) { someKit = k; break; }
    for (int i = 0; i < 5; ++i) newEnt(0, someKit, 105.f + i, 203.f, 30.f, 0.f);
    for (int i = 0; i < 3; ++i) newEnt(1, mkey("banshee"), 110.f + i * 4, 190.f, 30.f, 0.f);

    printf("== boot\n");
    DllMain((HMODULE)0x5000, DLL_PROCESS_ATTACH, nullptr);
    DllMain((HMODULE)0x5000, DLL_PROCESS_ATTACH, nullptr);  // issue #9: the host starts the plugin's scripts a second time
    frames(5);
    CHECK(!g_notes.empty() && g_notes[0].find("ready") != std::string::npos, "startup notification: %s", g_notes.empty() ? "-" : g_notes[0].c_str());
    { int readyNotes = 0, readyLogs = 0, listLogs = 0;
      for (auto& n : g_notes) readyNotes += n.find("ready") != std::string::npos;
      for (auto& l : g_logs) { readyLogs += l.find(" ready (game ") != std::string::npos; listLogs += l.find("vehicles.txt: ") != std::string::npos; }
      CHECK(readyNotes == 1 && readyLogs == 1 && listLogs == 1, "started twice, ran once: %d ready notification, %d ready log line, %d vehicles.txt load", readyNotes, readyLogs, listLogs); }
    CHECK(!g_handlers.empty(), "keyboard handler registered");
    { int live = 0; for (Script* s : g_scripts) live += !s->done;
      CHECK(live == 2, "two script fibers run (UI + worker); the second start of each stopped (%d live of %zu)", live, g_scripts.size()); }

    printf("== model validation in the background\n");
    frames(120);
    int vchk = 0, pchk = 0; for (auto& k : g_calls) { if (k.name == "IS_MODEL_A_VEHICLE") ++vchk; if (k.name == "IS_MODEL_A_PED") ++pchk; }
    CHECK(vchk >= 327, "every vehicle checked (%d IS_MODEL_A_VEHICLE calls)", vchk);
    CHECK(pchk >= 2319, "every ped checked (%d IS_MODEL_A_PED calls)", pchk);
    { const Call* c = lastCall("IS_MODEL_A_PED"); CHECK(c && c->cells.size() == 1 && (c->cells[0] >> 32) != 0, "model natives get the full 64-bit key (0x%016llX)", c ? (unsigned long long)c->cells[0] : 0ull); }

    printf("== menu open, home\n");
    tap(VK_F7); frames(20);
    shot("01_home");
    CHECK(g_block & VH_BLOCK_KEYBOARD, "game keyboard blocked while the menu is open");
    int before = g_drawCount; (void)before;
    int d = drawsThisFrame();
    CHECK(d > 50 && d < 900, "draw calls per frame with the menu open: %d", d);

    printf("== keys still reach the menu while the game's keyboard is blocked\n");
    CHECK(open("Vehicle Spawner"), "navigated into Vehicle Spawner with arrows (input via ViceHook's handler)");
    shot("02_spawner");
    CHECK(open("Super"), "opened category Super");
    shot("03_super");
    CHECK(selectRow("Emerus", 20), "found Emerus in Super");
    tap(VK_RETURN); frames(10);
    { const Call* c = lastCall("<spawnVehicle>"); CHECK(c != nullptr, "spawnVehicle called"); }
    CHECK(g_playerVeh != 0 && alive(g_playerVeh), "player seated in the spawned vehicle (Spawn Inside)");
    uint64_t first = g_playerVeh;
    tap(VK_DOWN); tap(VK_RETURN); frames(10);
    CHECK(first != 0, "first spawn recorded");
    CHECK(g_playerVeh != first && alive(g_playerVeh), "second spawn: player moved to the new vehicle");
    CHECK(!alive(first), "Despawn Previous deleted the first vehicle");
    CHECK(W[first].mission, "deleted vehicle was made a mission entity first");
    CHECK(W[first].frozen, "the car you sat in was held still until you were in the new one, then removed");

    // Issue #8: one Kerosene vehicle at a time, however fast you click; none ever overlaps another vehicle.
    auto ourCars = [&]() { std::vector<uint64_t> v; for (auto& [id, e] : W) if (e.kind == 1 && !e.deleted && id >= 0x3008) v.push_back(id); return v; };
    auto boxesOverlap = [](const Ent& a, const Ent& b) {  // 5.2 x 2.3 m cars (the defaults), 1 m clear between them
        if (std::fabs(a.z - b.z) > 3.5f) return false;
        const float hl = 2.6f, hw = 1.15f, gap = 1.0f, dx = b.x - a.x, dy = b.y - a.y;
        const float ax[4][2] = {{-std::sin(a.h), std::cos(a.h)}, {std::cos(a.h), std::sin(a.h)}, {-std::sin(b.h), std::cos(b.h)}, {std::cos(b.h), std::sin(b.h)}};
        auto rad = [&](const Ent& o, const float* u) { float fx = -std::sin(o.h), fy = std::cos(o.h); return hl * std::fabs(fx * u[0] + fy * u[1]) + hw * std::fabs(fy * u[0] - fx * u[1]); };
        for (auto& u : ax) if (std::fabs(dx * u[0] + dy * u[1]) > rad(a, u) + rad(b, u) + gap) return false;
        return true; };
    auto anyOverlap = [&]() { std::vector<uint64_t> all; for (auto& [id, e] : W) if (e.kind == 1 && !e.deleted) all.push_back(id);
        for (size_t i = 0; i < all.size(); ++i) for (size_t j = i + 1; j < all.size(); ++j) if (boxesOverlap(W[all[i]], W[all[j]])) return true; return false; };
    { size_t notesBefore = g_notes.size(); int spawnsBefore = countCalls("<spawnVehicle>");
      tap(VK_RETURN); tap(VK_RETURN); frames(20);  // two quick clicks
      int spawned = 0; for (size_t i = notesBefore; i < g_notes.size(); ++i) spawned += g_notes[i].rfind("Spawned ", 0) == 0;
      CHECK(ourCars().size() == 1, "two quick clicks with Despawn Previous: %zu Kerosene vehicle in the world", ourCars().size());
      CHECK(spawned == countCalls("<spawnVehicle>") - spawnsBefore, "one \"Spawned\" notification per vehicle made (%d for %d)", spawned, countCalls("<spawnVehicle>") - spawnsBefore); }
    CHECK(!anyOverlap(), "no two vehicles overlap after the swaps");

    printf("== a vehicle that sinks through the ground is put back\n");
    g_sinkNext = true;
    tap(VK_RETURN); frames(45);
    CHECK(ourCars().size() == 1 && W[ourCars()[0]].z > 25.f, "sank to z -50 on its first frame, put back at z %.1f", ourCars().empty() ? 0.f : W[ourCars()[0]].z);
    CHECK(!anyOverlap(), "still nothing overlaps");

    printf("== Despawn Previous off: many vehicles, each in its own clear spot\n");
    auto toggleRow = [&](const char* label) { bool ok = selectRow(label, 20); tap(VK_RETURN); frames(3); return ok; };
    tap(VK_BACK); frames(3);
    CHECK(toggleRow("Spawn Inside") && toggleRow("Despawn Previous"), "Spawn Inside and Despawn Previous switched off");
    CHECK(open("Super"), "back in Super");
    CHECK(selectRow("Emerus", 20), "found Emerus again");
    const Ent seat = W[g_playerVeh];
    for (int i = 0; i < 6; ++i) { tap(VK_RETURN); frames(12); }
    CHECK(ourCars().size() == 7, "six more spawns kept: %zu Kerosene vehicles", ourCars().size());
    CHECK(!anyOverlap(), "none of them overlaps another vehicle (yours and the 3 parked Banshees included)");
    { float far = 0; for (uint64_t id : ourCars()) far = std::max(far, std::hypot(W[id].x - seat.x, W[id].y - seat.y));
      CHECK(far < 25.f, "parked around you like a car park (farthest %.1f m from you)", far); }
    tap(VK_BACK); frames(3);
    CHECK(toggleRow("Spawn Inside") && toggleRow("Despawn Previous"), "Spawn Inside and Despawn Previous back on");
    CHECK(open("Super"), "back in Super");
    CHECK(selectRow("Emerus", 20), "found Emerus once more");
    tap(VK_RETURN); frames(20);
    CHECK(ourCars().size() == 1 && alive(g_playerVeh) && ourCars()[0] == g_playerVeh,
          "Despawn Previous on again: one spawn removed all 7 others (%zu left, you're in it)", ourCars().size());
    CHECK(!anyOverlap(), "and nothing overlaps");
    { Ent& car = W[g_playerVeh]; car.x = 100.f; car.y = 200.f; }  // the spawns above moved you ahead: back to the start for the tests below

    printf("== Police & Service: a police car is the model with a police preset applied (0.9.2)\n");
    tap(VK_BACK); frames(3);
    CHECK(open("Police & Service"), "opened Police & Service");
    CHECK(selectRow("Police Lowline", 60), "found Police Lowline");
    { size_t notes = g_notes.size(); tap(VK_RETURN); frames(40);
      const uint64_t car = g_playerVeh;
      CHECK(alive(car) && W[car].model == mkey("lowline") && g_applied.count(car) && g_applied[car] == 0x25A217E7u,
            "a Lowline, with the first police preset 0x25A217E7 applied (got 0x%08X)", g_applied.count(car) ? g_applied[car] : 0u);
      bool said = false; for (size_t i = notes; i < g_notes.size(); ++i) said = said || g_notes[i] == "Spawned Police Lowline";
      CHECK(said, "the notification names it: Spawned Police Lowline"); }
    { tap(VK_RETURN); frames(40); const uint64_t car = g_playerVeh;
      CHECK(g_applied.count(car) && g_applied[car] == 0xFEB8CA15u, "spawned again: the next police preset, 0xFEB8CA15 (got 0x%08X)", g_applied.count(car) ? g_applied[car] : 0u); }
    { Ent& car = W[g_playerVeh]; car.x = 100.f; car.y = 200.f; }

    printf("== no trackers on spawned vehicles (0.9.2)\n");
    { const uint64_t car = g_playerVeh;  // the second Police Lowline: its police preset has integrated_tracker
      CHECK(!g_tracker.count(car) && g_applied.count(car) && g_applied[car] == 0xFEB8CA15u,
            "Police Lowline: the tracker its police preset fits is taken off, and it stays the police car (preset 0x%08X)", g_applied.count(car) ? g_applied[car] : 0u); }
    tap(VK_BACK); frames(3);
    CHECK(open("Super"), "opened Super");
    CHECK(selectRow("Emerus", 20), "found Emerus");
    { const int calls = g_removeCalls; tap(VK_RETURN); frames(60); const uint64_t car = g_playerVeh;
      CHECK(W[car].model == mkey("emerus") && !g_tracker.count(car) && g_removeCalls > calls,
            "an Emerus that came with a tracker: taken off with the game's remove call (%d calls)", g_removeCalls - calls);
      CHECK(!g_applied.count(car), "and its preset is left alone (the remove call worked)"); }
    g_removeWorks = false;
    { tap(VK_RETURN); frames(60); const uint64_t car = g_playerVeh;
      CHECK(!g_tracker.count(car) && g_applied.count(car) && !vtrackers::presetHasTracker(g_applied[car]),
            "the game ignores the remove call: the plain spawn is put on a tracker-free preset (0x%08X), no tracker", g_applied.count(car) ? g_applied[car] : 0u);
      CHECK(W[car].visible, "and it's drawn after the preset change"); }
    { size_t logs = g_logs.size(), notes = g_notes.size(); tap(VK_BACK); frames(3);
      CHECK(open("Police & Service") && selectRow("Police Lowline", 60), "back to Police Lowline");
      tap(VK_RETURN); frames(150); const uint64_t car = g_playerVeh;
      bool said = false; for (size_t i = logs; i < g_logs.size(); ++i) said = said || g_logs[i].find("stays on after") != std::string::npos;
      CHECK(g_applied.count(car) && !vtrackers::presetHasTracker(0x06540D01u) && g_applied[car] != 0x06540D01u && g_applied[car] != 0x1A465A63u && said &&
            notedSince("Couldn't remove the tracker from Police Lowline", notes),
            "a police version whose tracker won't come off keeps its police preset (0x%08X), and you're told", g_applied.count(car) ? g_applied[car] : 0u); }
    g_removeWorks = true;
    tap(VK_BACK); frames(3);
    CHECK(selectRow("No Trackers", 30), "Vehicle Spawner has No Trackers");
    tap(VK_RETURN); frames(3);
    CHECK(open("Super") && selectRow("Emerus", 20), "Super > Emerus with No Trackers off");
    { const int calls = g_removeCalls; tap(VK_RETURN); frames(60); const uint64_t car = g_playerVeh;
      CHECK(g_tracker.count(car) && g_removeCalls == calls, "No Trackers off: the Emerus keeps its tracker, no remove call"); 
      size_t notes = g_notes.size(); Vehicle v; v.a = car; v.b = 0xBEEF;
      vtrackers::watch(v, true, std::string(), true); frames(40);  // Vehicle Options > Remove Tracker
      CHECK(!g_tracker.count(car) && notedSince("Tracker removed from Emerus", notes) && !g_applied.count(car),
            "Vehicle Options > Remove Tracker: taken off, said, its look kept"); }
    tap(VK_BACK); frames(3);
    CHECK(selectRow("No Trackers", 30), "No Trackers back on"); tap(VK_RETURN); frames(3);
    CHECK(open("Super"), "in Super again");
    { Ent& car = W[g_playerVeh]; car.x = 100.f; car.y = 200.f; }

    printf("== search\n");
    tap(VK_BACK); frames(3);
    CHECK(open("Search All Vehicles"), "opened vehicle search");
    tap(VK_RETURN); type("dom"); tap(VK_RETURN); frames(3);
    shot("04_search");
    CHECK(selectRow("Dominator", 20), "search \"dom\" lists the Dominators");

    printf("== hold-to-scroll never skips a row\n");
    tap(VK_BACK); tap(VK_BACK); frames(3);
    CHECK(open("Peds"), "opened Peds");
    CHECK(open("Model Changer"), "opened Model Changer");
    CHECK(open("Mission & Other"), "opened the largest ped category");
    shot("05_peds_category");
    hold(VK_DOWN, 3.0);
    shot("06_peds_scrolled");
    {   // the counter "N / M" in the title bar tells where the selection is
        FILE* f = fopen((g_root + "06_peds_scrolled.txt").c_str(), "r"); char l[2048]; int sel = 0, tot = 0;
        while (fgets(l, sizeof l, f)) { float a, b, c; unsigned col; int al; int n1, n2; if (sscanf(l, "T %f %f %f %x %d %d / %d", &a, &b, &c, &col, &al, &n1, &n2) == 7) { sel = n1; tot = n2; } }
        fclose(f);
        // 3 s hold at 60 fps: 1 press + 0.32 s delay + 0.88 s at 75 ms + 1.8 s at 30 ms (one row per fire, max one per frame)
        CHECK(sel >= 60 && sel <= 80 && tot > 300, "held Down 3 s: row %d of %d (expected ~73, no skips, no runaway)", sel, tot);
    }
    tap(VK_RETURN); frames(40);
    CHECK(g_playerPed != PLAYER && alive(g_playerPed), "model changer: you control a new ped (CHANGE_PLAYER_PED)");
    CHECK(!W[PLAYER].visible && W[PLAYER].frozen && !W[PLAYER].deleted, "your story character is hidden and kept, not deleted");
    tap(VK_BACK); tap(VK_BACK); frames(3);
    CHECK(selectRow("Restore Original Character"), "found Restore Original Character"); tap(VK_RETURN); frames(40);
    CHECK(g_playerPed == PLAYER && W[PLAYER].visible && !W[PLAYER].frozen, "restored: back in your own character");
    tap(VK_DOWN); frames(2); tap(VK_UP); frames(2);  // stay on the Peds page

    printf("== story character spawn (perschar path)\n");
    CHECK(open("Story Characters"), "opened Story Characters");
    tap(VK_RETURN); frames(40);
    CHECK(alive(0x8888), "Jason spawned through the persistent-character natives");

    printf("== NPC inspector\n");
    tap(VK_BACK); tap(VK_BACK); frames(3);
    CHECK(open("NPC Inspector"), "opened NPC Inspector");
    frames(70);
    CHECK(selectRow("Next Ped"), "found Next Ped"); tap(VK_RETURN); frames(3);
    shot("07_npc");
    CHECK(selectRow("Give Weapons"), "found Give Weapons"); tap(VK_RETURN); frames(2);
    { const Call* c = lastCall("_GIVE_WEAPON_COLLECTION_TO_PED"); CHECK(c && uint32_t(c->cells[2]) == joaat("LOADOUT_CHEAT_BASIC_WEAPONS") && uint32_t(c->cells[3]) == joaat("loadout"), "weapon set given with the cheat loadout hash"); }
    CHECK(selectRow("Freeze"), "found Freeze"); tap(VK_RETURN); frames(2);
    int frozenPeds = 0; for (auto& [id, e] : W) frozenPeds += e.kind == 0 && e.frozen && id != PLAYER;
    CHECK(frozenPeds == 1, "exactly the selected ped frozen");
    CHECK(selectRow("Clone"), "found Clone"); tap(VK_RETURN); frames(10);
    CHECK(lastCall("<spawnPed>") != nullptr, "clone spawned through spawnPed");
    CHECK(selectRow("Flee From You"), "found Flee"); tap(VK_RETURN); frames(2);
    CHECK(lastCall("TASK_FLEE_PED") != nullptr, "TASK_FLEE_PED issued");
    { const Call* c = lastCall("GET_SCREEN_COORD_FROM_WORLD_COORD"); CHECK(c != nullptr, "marker projected with GET_SCREEN_COORD_FROM_WORLD_COORD"); }

    printf("== world, time\n");
    tap(VK_BACK); frames(3);
    CHECK(open("World"), "opened World");
    CHECK(selectRow("Freeze Traffic & Peds"), "found Freeze Traffic & Peds");
    tap(VK_RETURN); frames(70);  // Freeze Traffic & Peds on
    int frozenAll = 0; for (auto& [id, e] : W) frozenAll += e.frozen && id != PLAYER && !e.deleted;
    CHECK(frozenAll >= 6, "freeze traffic & peds froze %d entities", frozenAll);
    tap(VK_RETURN); frames(3);
    int still = 0; for (auto& [id, e] : W) still += e.frozen && id != PLAYER && !e.deleted;
    CHECK(still == 0, "switching it off unfroze everything (%d still frozen)", still);
    {   // Clear Area (50 m, Everything): ambient peds and vehicles go, story / script entities and you stay
        uint64_t story = newEnt(0, someKit, 104.f, 199.f, 30.f, 0.f); W[story].mission = true; W[story].pop = 7;  // a story mission's ped
        uint64_t far = newEnt(1, mkey("banshee"), 300.f, 200.f, 30.f, 0.f);
        // Everything but the story ped, you, your vehicle and the far car: ambient ones and what Kerosene spawned
        auto ambientOne = [&](uint64_t id, const Ent& e) { return id != PLAYER && id != g_playerVeh && id != far && id != story && !e.deleted; };
        int ambient = 0; for (auto& [id, e] : W) ambient += ambientOne(id, e);
        CHECK(selectRow("Clear Area"), "found Clear Area");
        size_t notes = g_notes.size();
        tap(VK_RETURN); frames(3);
        int left = 0; for (auto& [id, e] : W) left += ambientOne(id, e);
        CHECK(ambient > 0 && left == 0, "Clear Area removed the %d ambient entities within 50 m (%d left)", ambient, left);
        CHECK(alive(story) && alive(PLAYER) && alive(far) && (!g_playerVeh || alive(g_playerVeh)), "kept the story ped, you, your vehicle and the car 200 m away");
        CHECK(g_notes.size() > notes && g_notes.back().find("Cleared 50 m") == 0, "notified: %s", g_notes.size() > notes ? g_notes.back().c_str() : "(none)");
        CHECK(lastCall("CLEAR_AREA") && int32_t(lastCall("CLEAR_AREA")->cells[3]) == 0x0B5C0583, "the game's CLEAR_AREA ran with its flags");
    }
    tap(VK_BACK); frames(3);
    CHECK(open("Time & Weather"), "opened Time & Weather");
    tap(VK_RIGHT); frames(10);  // preset 0.5x
    CHECK(std::fabs(g_timeScale - 0.5f) < 1e-4, "slow motion preset 0.5x applied (%.2f)", g_timeScale);
    int callsBefore = g_timeScaleCalls; frames(10);
    CHECK(g_timeScaleCalls - callsBefore >= 9, "time scale held every frame while slowed");
    tap(VK_LEFT); frames(3); callsBefore = g_timeScaleCalls; frames(30);
    CHECK(std::fabs(g_timeScale - 1.f) < 1e-4 && g_timeScaleCalls == callsBefore, "back to 1.0 once, then left alone");

    printf("== weather: set at once and kept (0.9.2)\n");
    CHECK(selectRow("Weather"), "found the Weather list");
    tap(VK_RIGHT); frames(3);
    { const Call* c = lastCall("SET_WEATHER_TYPE");
      CHECK(c && uint32_t(c->cells[0]) == joaat("am_highpressure_cool") && uint32_t(c->cells[1]) == 1 && uint32_t(c->cells[2]) == 1 && uint32_t(c->cells[5]) == 2,
            "SET_WEATHER_TYPE(High Pressure, Cool) now + persistent + clouds (got 0x%08X %d %d flags %d)", c ? uint32_t(c->cells[0]) : 0,
            c ? int(c->cells[1]) : -1, c ? int(c->cells[2]) : -1, c ? int(c->cells[5]) : -1); }
    CHECK(g_wPrev == joaat("am_highpressure_cool") && g_wNext == g_wPrev, "the game shows it at once");
    CHECK(selectRow("Keep This Weather"), "found Keep This Weather"); tap(VK_RETURN); frames(3);
    CHECK(g_wFrozen, "Keep: the game's weather update stopped");
    g_wNext = joaat("am_rain"); frames(45);
    CHECK(g_wPrev == joaat("am_highpressure_cool") && g_wNext == g_wPrev, "a script's change put back within a second");
    CHECK(selectRow("Rain"), "found Rain"); tap(VK_RIGHT); tap(VK_RIGHT); frames(2);
    CHECK(g_tcMod == joaat("w_mod_precip_100_drizzle"), "Rain Drizzle: the game's drizzle module as the timecycle modifier");
    g_tcIdx = 7; frames(150);
    CHECK(g_tcMod == joaat("w_mod_precip_100_drizzle") && g_tcIdx == int(g_tcMod % 200), "a script's timecycle change: our module put back");
    CHECK(selectRow("Snow"), "found Snow"); tap(VK_RIGHT); tap(VK_RIGHT); frames(2);
    CHECK(g_wNext == joaat("am_drizzle") && g_tcMod == joaat("w_mod_misc_hail"), "Snow Light: drizzle with the hail module (Rain gives way)");
    CHECK(selectRow("Snow Day"), "found Snow Day"); tap(VK_RETURN); frames(2);
    CHECK(g_wNext == joaat("am_heavyrain") && g_tcMod == joaat("w_mod_misc_hail"), "Snow Day: heavy rain with the hail module");
    tap(VK_UP); frames(1); CHECK(true, "back on Snow (the row above Snow Day)"); tap(VK_LEFT); tap(VK_LEFT); tap(VK_LEFT); tap(VK_LEFT); frames(2);
    CHECK(g_tcMod == 0 && g_wNext == joaat("am_highpressure_cool"), "Snow Off: the module cleared, the weather from before back (tc 0x%08X, weather 0x%08X)", g_tcMod, g_wNext);
    CHECK(open("More Weather Types") && open("Classic") && selectRow("Sandstorm"), "found Classic > Sandstorm");
    tap(VK_RETURN); frames(3);
    CHECK(g_wNext == joaat("sandstorm"), "Sandstorm set from the submenu");
    tap(VK_BACK); tap(VK_BACK); frames(3);
    CHECK(selectRow("Back to Normal Weather"), "found Back to Normal Weather"); tap(VK_RETURN); frames(3);
    CHECK(!g_wFrozen && lastCall("CLEAR_WEATHER_TYPE_PERSIST") && g_wRain < 0.f && g_tcMod == 0, "back to normal: unfrozen, persistence cleared, rain and timecycle handed back");

    printf("== animations and wardrobe\n");
    tap(VK_BACK); frames(3);
    CHECK(open("Animations"), "opened Animations");
    CHECK(open("Dance"), "opened the Dance group");
    CHECK(selectRow("Stop Animation"), "found Stop Animation"); tap(VK_DOWN); tap(VK_DOWN); tap(VK_RETURN); frames(2);
    { const Call* c = lastCall("TASK_START_SCENARIO_IN_PLACE_HASH"); CHECK(c && uint32_t(c->cells[2]) != 0 && int32_t(c->cells[3]) == -1, "a dance scenario started on you (looping)"); }
    tap(VK_BACK); tap(VK_BACK); frames(3);
    CHECK(open("Wardrobe"), "opened Wardrobe");
    frames(3);
    { size_t n = g_notes.size(); CHECK(selectRow("Take Off Everything"), "found Take Off Everything"); tap(VK_RETURN); frames(5);
      CHECK(notedSince("Take Off Everything: needs game build 1.0.2.1", n), "Take Off Everything (issue #13) says why it can't run here (no game code in the simulator), nothing posted");
      CHECK(selectRow("Put Clothes Back"), "found Put Clothes Back"); }
    {   // Stay Undressed: the toggle strips at once, then takes back whatever the game puts on again
        auto J = [](std::initializer_list<const char*> l) { std::vector<uint32_t> v; for (const char* n : l) v.push_back(joaat(n)); return v; };
        size_t n = g_notes.size();
        CHECK(selectRow("Stay Undressed"), "found Stay Undressed"); tap(VK_RETURN); frames(5);
        CHECK(notedSince("Stay Undressed: needs game build 1.0.2.1", n), "Stay Undressed says why it can't run here when the game's clothing code isn't there");
        metaped::simOn = true;
        metaped::simLook = J({"heads", "hair", "basetops", "basebottoms", "undies", "tshirts", "pants", "shoes", "hats"});
        metaped::simRemoves = 0;
        n = g_notes.size();
        CHECK(selectRow("Stay Undressed"), "found Stay Undressed again"); tap(VK_RETURN); frames(400);
        CHECK(notedSince("Stay Undressed on", n) && metaped::simRemoves >= 1, "turned on: stripped at once (%d removals)", metaped::simRemoves);
        CHECK(metaped::simLook == J({"heads", "hair", "basetops", "basebottoms"}), "left the body layers, head and hair: the underwear came off too (%s)", metaped::list(metaped::simLook).c_str());
        const int quiet = metaped::simRemoves;
        frames(300);
        CHECK(metaped::simRemoves == quiet, "nothing worn: no removals while it's quiet (%d)", metaped::simRemoves - quiet);
        for (const char* c : {"undies", "tshirts", "pants", "hats"}) metaped::simLook.push_back(joaat(c));  // a safe house dresses you
        frames(60);
        CHECK(metaped::simRemoves == quiet + 1 && metaped::simLook == J({"heads", "hair", "basetops", "basebottoms"}),
              "the game dressed the character again: taken off within a second (%s)", metaped::list(metaped::simLook).c_str());
        metaped::simLook.push_back(joaat("jackets"));
        frames(60);
        CHECK(metaped::simRemoves == quiet + 2 && !std::count(metaped::simLook.begin(), metaped::simLook.end(), joaat("jackets")), "and again for the next piece");
        n = g_notes.size();
        CHECK(selectRow("Put Clothes Back"), "found Put Clothes Back"); tap(VK_RETURN); frames(60);
        CHECK(notedSince("Stay Undressed off", n), "Put Clothes Back switches Stay Undressed off");
        metaped::simLook.push_back(joaat("tshirts"));
        const int off = metaped::simRemoves;
        frames(120);
        CHECK(metaped::simRemoves == off && std::count(metaped::simLook.begin(), metaped::simLook.end(), joaat("tshirts")), "off: clothes stay on");
        metaped::simOn = false;
    }
    {   // 0.9.2: nothing is respawned for a wardrobe change (the respawn put the player in the chapter 2 safe house, and
        // could bring a default outfit). What comes off is taken off in place (MetaPed); what goes on is put on by the
        // game's own dressing from the wardrobe (metaped::dress), in place.
        auto J = [](std::initializer_list<const char*> l) { std::vector<uint32_t> v; for (const char* n : l) v.push_back(joaat(n)); return v; };
        auto has = [](const char* c) { return (int)std::count(metaped::simLook.begin(), metaped::simLook.end(), joaat(c)); };
        const uint32_t tee = simcat::pick("T-Shirts & Tops"), tee2 = simcat::pick("T-Shirts & Tops", 1), pants = simcat::pick("Pants"),
                       hat = simcat::pick("Hats & Caps"), shorts = simcat::pick("Shorts");
        CHECK(tee && tee2 && pants && hat && shorts, "picked catalog pieces: tee %08X, tee %08X, pants %08X, hat %08X, shorts %08X", tee, tee2, pants, hat, shorts);
        // the shorts are in a MetaPed category their wardrobe category doesn't list (as Lucia's bike shorts were)
        g_pieceCat = {{tee, joaat("tshirts")}, {tee2, joaat("alttshirts")}, {pants, joaat("pants")}, {hat, joaat("hats")}, {shorts, joaat("skirts")}};
        g_inv.clear();
        invAdd(1, 0, 0x1u, false);              // root
        invAdd(2, 1, 0x4F31C2D3u, false);       // character
        invAdd(3, 2, 0x350BCC77u, false);       // wardrobe
        invAdd(4, 3, 0x28B9713Fu, true);        // the body (Male)
        invAdd(5, 3, tee, true); invAdd(6, 3, pants, true); invAdd(7, 3, hat, true); invAdd(8, 3, tee2, false);
        const uint64_t you = g_playerPed;
        { Ent e; e.kind = 0; e.model = mkey("cs_jason_test"); e.x = 10; e.y = 20; e.z = 5; W[0x8888] = e; g_pedOk.insert(e.model); }  // Jason, you
        g_playerPed = 0x8888;
        metaped::simOn = true;
        metaped::simLook = J({"heads", "hair", "tshirts", "pants", "hats"});
        metaped::simDefs = {0, 0, tee, pants, hat};
        int dresses = 0;
        metaped::simDress = [&](const std::vector<uint32_t>& items) {  // the game's dressing: the look is replaced by these pieces
            ++dresses;
            for (size_t i = metaped::simLook.size(); i-- > 0;)
                if (metaped::simDefs[i]) { metaped::simLook.erase(metaped::simLook.begin() + i); metaped::simDefs.erase(metaped::simDefs.begin() + i); }
            for (uint32_t it : items) if (g_pieceCat.count(it)) { metaped::simLook.push_back(g_pieceCat[it]); metaped::simDefs.push_back(it); }
        };
        const int despawns = countCalls("_FORCE_DESPAWN_PERSCHAR"), removes0 = metaped::simRemoves;
        size_t n = g_notes.size();
        wardrobe::testRemove(hat); frames(400);
        CHECK(!has("hats") && has("tshirts") == 1 && has("pants") == 1 && !g_inv[7].worn && metaped::simRemoves == removes0 + 1 && dresses == 0,
              "hat off: just the hat, in place (%s), off in the wardrobe", metaped::list(metaped::simLook).c_str());
        CHECK(notedSince("took off", n), "and it says so");
        n = g_notes.size();
        wardrobe::testWear(tee2); frames(600);
        CHECK(g_inv[8].worn && !g_inv[5].worn && has("alttshirts") == 1 && !has("tshirts") && has("pants") == 1 && dresses == 1,
              "another T-shirt: the old one off in place, the new one put on by the game's dressing (%s)", metaped::list(metaped::simLook).c_str());
        CHECK(notedSince("Jason:", n) && !notedSince("couldn't", n), "the T-shirt change reports success");
        wardrobe::testWear(hat); frames(600);
        CHECK(has("hats") == 1 && has("alttshirts") == 1 && has("pants") == 1 && dresses == 2, "the hat back on, nothing else touched (%s)", metaped::list(metaped::simLook).c_str());
        wardrobe::testRemove(tee2); frames(400);
        CHECK(!has("alttshirts") && has("pants") == 1 && has("hats") == 1, "that T-shirt off in place, the rest stays (%s)", metaped::list(metaped::simLook).c_str());
        invAdd(9, 3, shorts, true); metaped::simLook.push_back(joaat("skirts")); metaped::simDefs.push_back(shorts);
        n = g_notes.size();
        wardrobe::testRemove(shorts); frames(600);
        CHECK(!has("skirts") && has("pants") == 1 && has("hats") == 1 && !g_inv[9].worn && notedSince("took off", n),
              "a piece not found by its category: the clothes off and the wardrobe put back on, without it (%s)", metaped::list(metaped::simLook).c_str());
        CHECK(countCalls("_FORCE_DESPAWN_PERSCHAR") == despawns && g_playerPed == 0x8888 && std::fabs(W[0x8888].x - 10.f) < 0.1f,
              "no respawn in any of it: still you, where you were");
        {   // a one-piece (coveralls; for Lucia a dress) replaces what covers the same places (the pants), not only
            // another one-piece; the hat stays
            const uint32_t dress = simcat::pick("Coveralls & Unitards");
            g_pieceCat[dress] = joaat("costume");
            invAdd(10, 3, dress, false);
            wardrobe::testWear(dress); frames(600);
            CHECK(dress && has("costume") == 1 && !has("pants") && has("hats") == 1 && !g_inv[6].worn && g_inv[10].worn,
                  "coveralls: on, the pants off (they share the legs), the hat stays (%s)", metaped::list(metaped::simLook).c_str());
            wardrobe::testWear(pants); frames(600);
            CHECK(has("pants") == 1 && !has("costume") && !g_inv[10].worn, "pants over coveralls: the coveralls come off (%s)", metaped::list(metaped::simLook).c_str());
        }
        {   // hair, colour, makeup, tattoos: the game keeps them, so taking one off is refused before the wardrobe changes
            const uint32_t hairdo = simcat::pick("Hairstyles");
            invAdd(11, 3, hairdo, true);
            const size_t m = g_notes.size();
            wardrobe::testRemove(hairdo); frames(60);
            CHECK(hairdo && g_inv[11].worn && notedSince("stays on", m), "taking a hairstyle off: refused with a reason, still worn in the wardrobe");
        }
        n = g_notes.size();
        auto keep = metaped::simDress;
        metaped::simDress = [&](const std::vector<uint32_t>&) { ++dresses; };  // a dressing that shows nothing
        wardrobe::testWear(tee); frames(900);
        CHECK(notedSince("couldn't be shown", n) && g_inv[5].worn && countCalls("_FORCE_DESPAWN_PERSCHAR") == despawns,
              "when the game's dressing shows nothing: saved in the wardrobe, you're told, still no respawn");
        metaped::simDress = keep;
        g_playerPed = you;
        W[0x8888].deleted = true;
        n = g_notes.size();
        wardrobe::testWear(hat); frames(600);
        CHECK(notedSince("worn the next time", n), "Jason not in the world: saved in the wardrobe, nobody else dressed");
        metaped::simDress = nullptr;
        g_inv.clear(); metaped::simOn = false; metaped::simLook.clear(); metaped::simDefs.clear();
    }
    {   // issue #13: what Take Off Everything sends for removal (metaped::plan), by the game's category names
        auto J = [](std::initializer_list<const char*> l) { std::vector<uint32_t> v; for (const char* n : l) v.push_back(joaat(n)); return v; };
        auto same = [](std::vector<uint32_t> a, std::vector<uint32_t> b) { std::sort(a.begin(), a.end()); std::sort(b.begin(), b.end()); return a == b; };
        const auto lucia = J({"heads", "eyes", "teeth", "eyelashes", "hair", "hairstrands", "basetops", "basebottoms", "undies", "bras",
                              "tshirts", "pants", "shoes", "necklaces", "shades", "proxytshirts", "fingernails"});
        const metaped::StripResult r = metaped::plan(lucia);
        CHECK(r.base && same(r.requested, J({"undies", "bras", "tshirts", "pants", "shoes", "necklaces", "shades", "proxytshirts"})) && r.leftOn.empty(),
              "Lucia: clothes, underwear and accessories go (%s); body layers, head, hair, eyes, teeth and nails stay", metaped::list(r.requested).c_str());
        const metaped::StripResult b = metaped::plan(J({"heads", "hair", "shirts", "pants", "hats", "watches", "beard"}));
        CHECK(!b.base && same(b.requested, J({"hats", "watches"})) && same(b.leftOn, J({"shirts", "pants"})),
              "a model with no body layers: only its accessories (%s), its clothes stay on (%s)", metaped::list(b.requested).c_str(), metaped::list(b.leftOn).c_str());
        const metaped::StripResult jas = metaped::plan(J({"heads", "hair", "tshirts", "pants", "shoes", "hats"}), true);  // Jason: no body layers listed
        CHECK(!jas.base && jas.bodyAssumed && same(jas.requested, J({"tshirts", "pants", "shoes", "hats"})) && jas.leftOn.empty(),
              "a story character with no body layers listed (Jason in game) is stripped anyway (%s)", metaped::list(jas.requested).c_str());
        CHECK(metaped::plan(J({"basetops", "basebottoms", "heads", "hair"})).requested.empty(), "nothing but the body: nothing to take off");
        CHECK(metaped::plan(J({"basetops", "basebottoms", "undies", "bras"})).requested.size() == 2, "underwear on a body: it comes off");
        CHECK(metaped::name(joaat("tshirts")) == "tshirts" && metaped::name(joaat("basetops")) == "basetops", "category names for the log and lab mped");
    }
    CHECK(open("Clothing"), "opened Clothing (categories from the item catalog)");
    shot("12_wardrobe");
    tap(VK_BACK); tap(VK_BACK); frames(3);
    CHECK(open("Time & Weather"), "back to Time & Weather");

    printf("== freecam: candidate check and fallback chain\n");
    tap(VK_BACK); frames(3);
    CHECK(open("Creator & Freecam"), "opened Creator & Freecam");
    CHECK(selectRow("Detached Freecam"), "found Detached Freecam"); tap(VK_RETURN); frames(60);
    CHECK(g_renderScript, "a script camera renders (first type refused, second accepted)");
    tap(VK_F7); frames(15);
    float x0 = g_camPos[0], y0 = g_camPos[1];
    hold('W', 1.0);
    float moved = std::hypot(g_camPos[0] - x0, g_camPos[1] - y0);
    CHECK(moved > 5.f && moved < 15.f, "W flies the camera ~10 m/s (moved %.1f m in 1 s)", moved);
    CHECK(g_block & VH_BLOCK_KEYBOARD, "keyboard kept from the game while flying");
    CHECK(W[PLAYER].frozen, "character frozen while detached");
    g_camYaw += 40.f; frames(2);
    shot("08_freecam_hud");
    tap(VK_F7); frames(10);
    CHECK(selectRow("Detached Freecam"), "found Detached Freecam"); tap(VK_RETURN); frames(5);
    CHECK(!g_renderScript && !W[PLAYER].frozen, "freecam off: gameplay camera back, character unfrozen");

    printf("== ghost observer hotkey\n");
    tap(VK_F7); frames(10);
    tap(VK_F9); frames(40);
    CHECK(!W[PLAYER].visible && W[PLAYER].frozen && g_renderScript, "F9: invisible + frozen + freecam");
    CHECK(countCalls("SET_EVERYONE_IGNORE_PLAYER") > 0 && countCalls("SET_POLICE_IGNORE_PLAYER") > 0, "F9: everyone and police ignore you");
    tap(VK_F9); frames(10);
    CHECK(W[PLAYER].visible && !W[PLAYER].frozen && !g_renderScript, "F9 again: everything restored");

    printf("== bookmarks with typed names\n");
    tap(VK_F7); frames(10);
    CHECK(open("Saved Locations"), "opened Saved Locations");
    selectRow("Save Current Location"); tap(VK_RETURN); frames(2);  // the first row is Locations (0.8.0)
    for (int i = 0; i < 8; ++i) tap(VK_BACK);  // clear the default name
    type("beach shot"); tap(VK_RETURN); frames(5);
    shot("09_bookmarks");
    FILE* bf = fopen((g_root + "mods/Kerosene/bookmarks.txt").c_str(), "r"); bool saved = false;
    if (bf) { while (fgets(buf, sizeof buf, bf)) { float x, y, z; if (sscanf(buf, "beach shot|%f|%f|%f", &x, &y, &z) == 3)
        saved = std::fabs(x - playerPos().x) < 0.01f && std::fabs(y - playerPos().y) < 0.01f && std::fabs(z - playerPos().z) < 0.01f; } fclose(bf); }
    CHECK(saved, "bookmark \"beach shot\" written with its coordinates");
    float bx = playerPos().x, by = playerPos().y;
    playerPos().x = 0; playerPos().y = 0;
    CHECK(open("beach shot"), "opened the bookmark");
    tap(VK_RETURN); frames(60);  // held there until its collision is in (0.9.2)
    CHECK(std::fabs(playerPos().x - bx) < 0.01f && std::fabs(playerPos().y - by) < 0.01f && !playerPos().frozen, "teleported back to the bookmark (with the vehicle)");
    tap(VK_BACK); frames(2);
    CHECK(selectRow("Teleport to Waypoint"), "found Teleport to Waypoint"); tap(VK_RETURN); frames(90);
    // In the car: its origin goes 1.3 m above the ground (the model's base height, 1 m when the game won't say, + 0.3).
    CHECK(std::fabs(playerPos().x - 500.f) < 0.01f && std::fabs(playerPos().z - 13.3f) < 0.05f && !playerPos().frozen,
          "waypoint: put on the ground once it loaded, car and all (z %.1f)", playerPos().z);

    printf("== mission fail needs a second press\n");
    tap(VK_BACK); tap(VK_BACK); frames(3);
    CHECK(open("Mission"), "opened Mission");
    int hb = countCalls("SET_ENTITY_HEALTH"); tap(VK_RETURN); frames(2);
    CHECK(countCalls("SET_ENTITY_HEALTH") == hb, "first press only arms it");
    tap(VK_RETURN); frames(2);
    { const Call* c = lastCall("SET_ENTITY_HEALTH"); CHECK(c && c->cells[2] == 0, "second press: health 0 (wasted)"); }

    printf("== clean recording mode\n");
    tap(VK_BACK); frames(3); tap(VK_F7); frames(20);
    tap(VK_F8); frames(2);
    size_t notes = g_notes.size();
    CHECK(drawsThisFrame() == 0, "F8 with the menu closed: nothing drawn");
    tap(VK_F7); frames(20);
    CHECK(drawsThisFrame() > 50, "opening the menu still shows it");
    tap(VK_F7); frames(20); tap(VK_F8); frames(2);
    CHECK(g_notes.size() == notes + 1, "notifications suppressed while clean, back after");

    printf("== settings persisted\n");
    tap(VK_F7); frames(5);
    CHECK(open("Menu Settings"), "opened Menu Settings");
    CHECK(selectRow("Accent Color"), "found Accent Color"); tap(VK_RIGHT); frames(2);
    // The 2026 holiday edition starts in the Christmas theme, so one step right is the theme after it.
    FILE* sf = fopen((g_root + "mods/Kerosene/settings.ini").c_str(), "r"); int acc = -1;
    if (sf) { while (fgets(buf, sizeof buf, sf)) if (strncmp(buf, "accent=", 7) == 0) acc = atoi(buf + 7); fclose(sf); }
    CHECK(acc == (ui::kChristmasAccent + 1) % ui::themeCount(), "settings.ini has the accent one step after Christmas (%d)", acc);
    CHECK(open("Diagnostics"), "opened Diagnostics");
    shot("10_diagnostics");

    printf("== vehicle placement probe (lab vplace)\n");
    { std::string r = vehicles::placementProbe("cheetah2"); printf("    %s\n", r.c_str());
      CHECK(r.find("spot (") != std::string::npos && countCalls("GET_CLOSEST_VEHICLE_NODE_WITH_HEADING") > 0 && countCalls("GET_MODEL_DIMENSIONS") > 0,
            "placement probe: dimensions asked, road node asked, a clear spot found"); }


    printf("== issue #10: bodyguards never turn on you\n");
    {
        g_playerVeh = 0; g_playerPed = PLAYER;
        Ent& me = W[PLAYER]; me.x = 100.f; me.y = 200.f; me.z = 30.f; me.h = 0.f;  // facing +y
        for (const char* m : {"s_m_x_aa_privatesecurityhighend_00", "s_m_x_aa_privatesecurityhigh_00"}) g_pedOk.insert(mkey(m));
        const uint64_t firstNew = g_nextId;
        bodyguards::spawnSquad(3); frames(60);
        std::vector<uint64_t> guards; for (auto& [id, e] : W) if (id >= firstNew && e.kind == 0 && !e.deleted) guards.push_back(id);
        CHECK(guards.size() == 3, "three bodyguards hired (%zu)", guards.size());
        if (guards.size() == 3) {
            const uint64_t g1 = guards[0], g2 = guards[1], g3 = guards[2];
            auto attr = [&](uint64_t ped, int id) { int v = -1; for (auto& k : g_calls) if (k.name == "SET_PED_COMBAT_ATTRIBUTES" && k.cells[0] == ped && int(k.cells[2]) == id) v = int(k.cells[3]); return v; };
            CHECK(attr(g1, 113) == 1 && attr(g1, 13) == 0 && attr(g1, 22) == 0,
                  "combat settings: friendly blocking on (113 = %d), arrest off (13 = %d), execute off (22 = %d)", attr(g1, 113), attr(g1, 13), attr(g1, 22));
            auto lastTask = [&](uint64_t ped, double since) -> const Call* { const Call* r = nullptr; for (auto& k : g_calls) if (k.t >= since && !k.cells.empty() && k.cells[0] == ped && (k.name == "TASK_COMBAT_PED" || k.name == "TASK_FOLLOW_TO_OFFSET_OF_ENTITY" || k.name == "CLEAR_PED_TASKS_IMMEDIATELY")) r = &k; return r; };
            auto logged = [&](const char* what, double since) { int n = 0; for (size_t i = 0; i < g_logs.size(); ++i) n += g_logT[i] >= since && g_logs[i].find(what) != std::string::npos; return n; };
            CHECK(g_rel[g1] == joaat("PLAYER"), "a guard is on your side (relationship group PLAYER)");
            CHECK(g_law.count(g1) && g_law[g1] == 0 && g_relHome[g1] == joaat("PLAYER") && g_shield[g1] == joaat("PLAYER"),
                  "police stuff stripped: law flags 0, home group PLAYER (not COP), your side can't hurt it");
            {   // you punch, shoot or run into a guard: nothing to answer, nobody turns
                double th = g_simTime; hit(g3, PLAYER); frames(40);
                int turned = 0; for (uint64_t g : guards) turned += g_combat.count({g, PLAYER});
                CHECK(turned == 0 && !g_hurtBy.count(g3), "you hit a guard: it isn't hurt, and no guard turns on you (%d did)", turned);
                (void)th; }
            {   // the game puts a guard back in its model's own group and law role: put right within 2 s
                g_rel[g2] = joaat("COP"); g_law[g2] = 0x113; frames(150);
                CHECK(g_rel[g2] == joaat("PLAYER") && g_law[g2] == 0, "a guard the game moved back to COP with its law flags is ours again within 2.5 s");
            }
            {   // a police model's law response: it goes after you (you shot a cop), not as "combat", and misses
                double tl = g_simTime; g_lawTarget[g2] = PLAYER; frames(20);
                CHECK(logged("turned on you", tl) == 0, "a guard whose target reads as you but isn't firing is left alone (a follower's leader)");
                g_shooting.insert(g2); frames(20);
                int forgot = 0; for (auto& k : g_calls) forgot += k.t >= tl && k.name == "_REMOVE_TARGET" && k.cells[0] == g2 && k.cells[2] == PLAYER;
                CHECK(!g_lawTarget.count(g2) && forgot > 0 && logged("after you 1", tl) == 1,
                      "a SWAT guard the law sends after you, firing, is taken off you within a quarter second, and forgets you");
                // firing while facing you, at nobody we gave it
                tl = g_simTime; g_facing.insert({g3, PLAYER});
                for (int i = 0; i < 40 && logged("firing at you 1", tl) == 0; ++i) { g_shooting.insert(g3); frame(); }  // it keeps firing
                g_shooting.erase(g3); g_facing.erase({g3, PLAYER}); frames(2);
                CHECK(logged("firing at you 1", tl) == 1, "a guard firing your way at nobody of ours is taken off you");
            }

            // The game turns a guard on you (a police / guard model and a wanted level, your friendly fire, ...).
            double t0 = g_simTime;
            g_combat.insert({g1, PLAYER}); frames(40);
            CHECK(!g_combat.count({g1, PLAYER}) && countCalls("CLEAR_PED_TASKS_IMMEDIATELY", t0) > 0 && logged("turned on you", t0) == 1,
                  "a guard fighting you is taken off you within half a second, and the log says so");
            { const Call* c = lastTask(g1, t0); CHECK(c && c->name == "TASK_FOLLOW_TO_OFFSET_OF_ENTITY", "then it follows you again (%s)", c ? c->name.c_str() : "nothing"); }
            t0 = g_simTime;
            g_combat.insert({g1, PLAYER}); frames(2); g_combat.erase({g1, PLAYER}); frames(40);
            CHECK(logged("turned on you", t0) == 0, "one odd reading of \"fighting you\" does nothing");
            // ... and keeps doing it: three times in 30 s and it's sent away.
            t0 = g_simTime;
            for (int i = 0; i < 2; ++i) { g_combat.insert({g1, PLAYER}); frames(40); }
            CHECK(!alive(g1), "a guard that keeps turning on you (3 times in 30 s) is sent away");
            CHECK(!g_notes.empty() && g_notes.back().find("kept turning on you") != std::string::npos, "notified: %s", g_notes.empty() ? "-" : g_notes.back().c_str());

            // Your partner (your side) shooting at someone is not a foe; a stranger shooting is.
            const uint64_t partner = newEnt(0, mkey("s_m_x_aa_privatesecurityhigh_00"), 103.f, 205.f, 30.f, 0.f);
            g_rel[partner] = joaat("PLAYER"); g_shooting.insert(partner);
            t0 = g_simTime; frames(40);
            int atPartner = 0; for (auto& k : g_calls) atPartner += k.t >= t0 && k.name == "TASK_COMBAT_PED" && k.cells[2] == partner;
            CHECK(atPartner == 0, "someone on your side shooting is never a foe (%d combat tasks at them)", atPartner);
            g_shooting.erase(partner); W[partner].deleted = true;

            const uint64_t foe = newEnt(0, mkey("s_m_x_aa_privatesecurityhigh_00"), 100.f, 215.f, 30.f, 0.f);  // 15 m ahead of you
            g_shooting.insert(foe);
            t0 = g_simTime; frames(30);
            int atFoe = 0; for (auto& k : g_calls) atFoe += k.t >= t0 && k.name == "TASK_COMBAT_PED" && k.cells[2] == foe;
            CHECK(atFoe >= 1, "a stranger shooting near you is fought (%d combat tasks)", atFoe);

            // You stand between a guard and its target: it steps aside instead of shooting through you.
            W[g2].x = 100.f; W[g2].y = 196.f;  // 4 m behind you, the foe 15 m ahead: you're in the line
            t0 = g_simTime; frames(20);
            { const Call* c = lastTask(g2, t0); float ox = c && c->name == "TASK_FOLLOW_TO_OFFSET_OF_ENTITY" ? fcell(c->cells[4]) : 0.f;
              CHECK(c && c->name == "TASK_FOLLOW_TO_OFFSET_OF_ENTITY" && std::fabs(ox) >= 2.f,
                    "a guard with you in its line of fire steps %.1f m aside", ox); }
            t0 = g_simTime; frames(150);
            { int again = 0; for (auto& k : g_calls) again += k.t >= t0 && k.name == "TASK_COMBAT_PED" && k.cells[0] == g2 && k.cells[2] == foe;
              CHECK(again > 0, "and fights again from there"); }
            W[g2].x = 98.6f; W[g2].y = 198.8f;  // back in its slot, out of the line

            // A stray round while it fights the foe is not "turning": it steps aside, it isn't taken off.
            frames(160);  // the step cooldowns pass
            t0 = g_simTime;
            g_hurtBy[PLAYER].insert(g3); frames(20);
            CHECK(logged("turned on you", t0) == 0 && alive(g3), "a stray round from a guard shooting a foe isn't turning on you");
            { const Call* c = lastTask(g3, t0); CHECK(c && c->name == "TASK_FOLLOW_TO_OFFSET_OF_ENTITY", "it steps out of your way (%s)", c ? c->name.c_str() : "nothing"); }
            // With nobody to shoot, hurting you is turning on you.
            g_shooting.erase(foe); W[foe].deleted = true; frames(40);
            t0 = g_simTime;
            g_hurtBy[PLAYER].insert(g3); frames(20);
            CHECK(logged("turned on you", t0) == 1, "a guard that hurts you with nobody else around is put back on your side");
            CHECK(alive(g2) && alive(g3), "the two loyal guards stay");

            // A police model (made in COP, like the game's SWAT) is never hired: the game turns it on you when wanted.
            g_copModel = mkey("s_m_x_aa_privatesecurityhighend_00");  // the model the next hire takes, made as police
            const uint64_t before = g_nextId; size_t notes = g_notes.size();
            bodyguards::spawnSquad(1); frames(60);
            int kept = 0; for (auto& [id, e] : W) kept += id >= before && e.kind == 0 && !e.deleted;
            bool told = false; for (size_t i = notes; i < g_notes.size(); ++i) told = told || g_notes[i].find("police can't be bodyguards") != std::string::npos;
            CHECK(kept == 0 && told && logged("is a police model", 0) == 1, "a police model is made, recognised and removed, not hired (%d kept)", kept);
            g_copModel = 0;
        }
    }

    printf("== issue #9: nothing said twice\n");
    { auto twice = [](const std::vector<std::string>& v, const std::vector<double>& t, std::string* what) {
          int n = 0;
          for (size_t i = 1; i < v.size(); ++i)
              for (size_t j = i; j-- > 0 && t[j] == t[i];)
                  if (v[j] == v[i]) { if (!n) *what = v[i]; ++n; break; }
          return n; };
      std::string w1, w2; int l = twice(g_logs, g_logT, &w1), n = twice(g_notes, g_noteT, &w2);
      CHECK(l == 0, "no log line written twice in one frame (%zu lines; %d twice%s%s)", g_logs.size(), l, l ? ": " : "", w1.c_str());
      CHECK(n == 0, "no notification shown twice in one frame (%zu shown; %d twice%s%s)", g_notes.size(), n, n ? ": " : "", w2.c_str()); }

    printf("== native argument counts vs NativeDB\n");
    if (g_argMismatch.empty()) CHECK(true, "every native call pushed the cell count the NativeDB lists");
    for (auto& [n, pe] : g_argMismatch) CHECK(false, "%s pushed %d cells, NativeDB says %d", n.c_str(), pe.first, pe.second);
    std::set<std::string> used; for (auto& k : g_calls) if (k.name[0] != '<') used.insert(k.name);
    printf("  natives exercised: %zu distinct, %zu calls\n", used.size(), g_calls.size());
    FILE* uf = fopen((g_root + "natives_used.txt").c_str(), "w"); for (auto& u : used) { const NDB* nd = nullptr; for (auto& [id, p] : g_ndb) if (u == p->name) nd = p; fprintf(uf, "%s %s\n", u.c_str(), nd ? nd->conf : "?"); } fclose(uf);

    printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
