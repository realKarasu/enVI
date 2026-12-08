// Kerosene - wardrobe: the story characters' clothing, hair and cosmetics through the game's own inventory.
//
// GTA VI keeps Jason's and Lucia's clothes as inventory items (the same item database the shops sell from):
//   root ─ character (item 0x4F31C2D3, one per story character) ─ wardrobe (0x350BCC77 in slot 0x3DABBFA7)
//        ─ every clothing / cosmetic item the character owns, in its category slot, flag byte +0x28 = worn.
// Reading that tree tells exactly what the character has on; _INVENTORY_EQUIP_ITEM_WITH_GUID puts an owned item
// on, and VI_GIVE_ITEM_TO_PED_ASYNC adds one the character doesn't own yet.
#include "kerosene.h"

namespace wardrobe {
namespace {
struct CatCategory { const char* name; int group; };  // group 0 clothing, 1 hair & body
struct CatItem { uint32_t id; uint16_t cat; uint16_t name, variant; uint8_t gender; };  // gender 0 any, 1 male, 2 female
#include "wardrobe_catalog.inc"
}  // namespace
}  // namespace wardrobe

namespace wardrobe {
namespace {
constexpr uint64_t kGetInventoryId = 0x5C09919CEC2DCB5Dull;  // (Ped) -> int
constexpr uint64_t kGuidFromItem = 0xE7A37576779202C1ull;    // (inv, parent*, item, slot, out*) -> BOOL
constexpr uint64_t kGetItem = 0x3B546F7668FF1710ull;         // (inv, guid*, out*) -> BOOL
constexpr uint64_t kGetChild = 0xD4C7C4BB3265B7A0ull;        // (inv, guid*, index, out*) -> BOOL
constexpr uint64_t kEquip = 0x7AD89F2F8CBCEE1Dull;           // (inv, guid*, BOOL on, Hash reason) -> int
constexpr uint32_t kCharacterItem = 0x4F31C2D3u, kWardrobeItem = 0x350BCC77u, kWardrobeSlot = 0x3DABBFA7u;
constexpr uint32_t kMale = 0x28B9713Fu, kFemale = 0xF31883A7u;  // the body item every wardrobe holds
// The body item is in the catalog too (category "Other", named Male / Female): it's never taken off, listed as worn
// clothing or counted as a piece (issue #13: Take Off Everything sent it for removal).
bool isBody(uint32_t item) { return item == kMale || item == kFemale; }

// INVENTORY_GET_INVENTORY_ITEM's record: +0x00 GUID, +0x10 item, +0x14 parent GUID, +0x24 slot, +0x28 worn,
// +0x30 quantity, +0x38 child count.
struct Rec {
    alignas(16) uint8_t b[128] = {};
    const uint64_t* guid() const { return reinterpret_cast<const uint64_t*>(b); }
    uint32_t u32(int o) const { uint32_t v; memcpy(&v, b + o, 4); return v; }
    uint32_t item() const { return u32(0x10); }
    uint32_t slot() const { return u32(0x24); }
    bool worn() const { return b[0x28] != 0; }
    uint32_t kids() const { return u32(0x38); }
    bool hasParent() const { return u32(0x14) | u32(0x18) | u32(0x1C) | u32(0x20); }
};

bool get(int inv, const uint64_t* guid, Rec* r) {
    *r = Rec{};
    return vh::invoke<BOOL>(kGetItem, inv, guid, r->b, FALSE) != FALSE;
}
bool child(int inv, const uint64_t* guid, int i, Rec* r) {
    *r = Rec{};
    return vh::invoke<BOOL>(kGetChild, inv, guid, i, r->b) != FALSE;
}
}  // namespace

int inventoryOf(const Ped& p) { return game::exists(p) ? vh::invoke<int>(kGetInventoryId, p) : -1; }

bool load(const Ped& p, Contents* out, std::string* why, int want) {
    *out = Contents{};
    const int inv = inventoryOf(p);
    out->inv = inv;
    if (inv == -1) {
        if (why) *why = "this ped has no wardrobe (only the story characters do)";
        return false;
    }
    // Any wardrobe, then up to the root.
    alignas(16) uint64_t zero[4] = {}, g[4] = {};
    if (!vh::invoke<BOOL>(kGuidFromItem, inv, zero, kWardrobeItem, kWardrobeSlot, g)) {
        if (why) *why = "no wardrobe in this character's inventory";
        return false;
    }
    Rec r;
    for (int up = 0; up < 8 && get(inv, g, &r) && r.hasParent(); ++up) memcpy(g, r.b + 0x14, 16);
    // Which story character: asked for (1 Jason, 0 Lucia), else the ped's own persistent character.
    int male = want;
    if (male < 0) {
        const uint32_t ch = uint32_t(vh::invoke<int>(0xE14D40F7F7B2B95Dull, p));
        male = ch == 0xD058819Fu ? 0 : 1;  // Lucia, else Jason
    }
    // Each character under the root: pick the one whose body item matches the ped.
    Rec root;
    if (!get(inv, g, &root)) {
        if (why) *why = "inventory root unreadable";
        return false;
    }
    std::vector<Contents> found;
    for (uint32_t i = 0; i < root.kids() && i < 64; ++i) {
        Rec c;
        if (!child(inv, g, int(i), &c) || c.item() != kCharacterItem) continue;
        for (uint32_t j = 0; j < c.kids() && j < 256; ++j) {
            Rec w;
            if (!child(inv, c.guid(), int(j), &w) || w.item() != kWardrobeItem) continue;
            Contents k;
            k.inv = inv;
            k.characterSlot = c.slot();
            memcpy(k.wardrobe, w.b, 16);
            for (uint32_t n = 0; n < w.kids() && n < 8192; ++n) {
                Rec e;
                if (!child(inv, w.guid(), int(n), &e)) continue;
                if (e.item() == kMale) k.male = 1;
                if (e.item() == kFemale) k.male = 0;
                Owned o;
                o.item = e.item();
                o.slot = e.slot();
                o.worn = e.worn();
                memcpy(o.guid, e.b, 16);
                k.items.push_back(o);
            }
            found.push_back(std::move(k));
        }
    }
    if (found.empty()) {
        if (why) *why = "no character wardrobe found";
        return false;
    }
    size_t best = 0;
    for (size_t i = 0; i < found.size(); ++i)
        if (found[i].male == male) { best = i; break; }
    *out = std::move(found[best]);
    return true;
}

int equip(int inv, const uint64_t guid[2], bool on, uint32_t reason) {
    alignas(16) uint64_t g[4] = {guid[0], guid[1], 0, 0};
    return vh::invoke<int>(kEquip, inv, g, on ? TRUE : FALSE, reason);
}

// ============================================================================================
//  Menu
// ============================================================================================
namespace {
constexpr uint32_t kJason = 0x072B3FF4u, kLucia = 0xD058819Fu;
int g_who = 0;                 // 0 automatic (the character you are), 1 Jason, 2 Lucia
bool g_ownedOnly = true, g_allGenders = false;
int g_catMenu = -1, g_cat = 0, g_wearingMenu = -1, g_outfitsMenu = -1;
Contents g_c;                  // the last wardrobe read
bool g_cOk = false;
// Stay Undressed (0.9.2): the game dresses the character again when it rebuilds the look (walking into a safe house or
// another interior, a cutscene, a respawn), so Take Off Everything alone doesn't last. While this is on, wardrobe::tick
// looks at the controlled character twice a second and takes off whatever has come back. Session only, never saved.
bool g_keep = false;
double g_keepNext = 0, g_keepWin = 0;   // next look; start of the current minute
int g_keepCount = 0;                    // removals in this minute (a game that keeps fighting back switches it off)
Ped g_keepPed;                          // whose body-known flag is cached
bool g_keepStory = false;
constexpr double kKeepEvery = 0.4;
constexpr int kKeepMaxPerMinute = 100;
void keepOff(const char* why) {
    if (!g_keep) return;
    g_keep = false;
    util::log("wardrobe: stay undressed off: %s", why);
    util::notify("Stay Undressed off: %s", why);
    ui::refresh();
}
int g_male = 1;                // whoMale() as of the last reload()
std::string g_cWhy;
const int kCatCount = int(sizeof(kCats) / sizeof(kCats[0]));
const int kItemCount = int(sizeof(kItems) / sizeof(kItems[0]));

const CatItem* catalog(uint32_t id) {
    // kItems is sorted by category then name; a linear scan of 6k entries is fast enough for menu building,
    // but lookups happen per owned item, so keep an index.
    static std::vector<std::pair<uint32_t, int>> idx;
    if (idx.empty()) {
        idx.reserve(size_t(kItemCount));
        for (int i = 0; i < kItemCount; ++i) idx.emplace_back(kItems[i].id, i);
        std::sort(idx.begin(), idx.end());
    }
    auto it = std::lower_bound(idx.begin(), idx.end(), std::make_pair(id, -1));
    return it != idx.end() && it->first == id ? &kItems[it->second] : nullptr;
}

std::string label(const CatItem& c) {
    std::string n = kStr[c.name];
    if (n.empty()) n = util::fmt(std::string(kCats[c.cat].name) == "Outfits & Uniforms" ? "Outfit %08X" : "Item %08X", c.id);
    if (c.variant && kStr[c.variant][0]) n += " (" + std::string(kStr[c.variant]) + ")";
    return n;
}

// 1 Jason, 0 Lucia, for the character the menu works on.
int whoMale() {
    if (g_who == 1) return 1;
    if (g_who == 2) return 0;
    // The story character whose ped you are (or were before a model change).
    const Ped base = game::basePed();
    for (uint32_t h : {kLucia, kJason}) {
        Ped sp = PERSCHAR::_GET_PERSCHAR_PED_INDEX(PERSCHAR::VI_GET_PERSISTENT_CHARACTER(h));
        if (game::exists(sp) && sp == base) return h == kJason ? 1 : 0;
    }
    return game::originalCharacter() == kLucia ? 0 : 1;
}
const char* whoName() { return whoMale() ? "Jason" : "Lucia"; }

Ped storyPed() {
    Entity pc = PERSCHAR::VI_GET_PERSISTENT_CHARACTER(whoMale() ? kJason : kLucia);
    Ped p = PERSCHAR::_GET_PERSCHAR_PED_INDEX(pc);
    return game::exists(p) ? p : game::basePed();
}

std::vector<std::pair<uint32_t, uint32_t>> g_ownedIdx;  // item id -> index in g_c.items, sorted (rebuilt by reload)

bool reload() {
    g_cWhy.clear();
    g_male = whoMale();
    g_cOk = load(storyPed(), &g_c, &g_cWhy, g_male);
    g_ownedIdx.clear();
    g_ownedIdx.reserve(g_c.items.size());
    for (size_t i = 0; i < g_c.items.size(); ++i) g_ownedIdx.emplace_back(g_c.items[i].item, uint32_t(i));
    std::sort(g_ownedIdx.begin(), g_ownedIdx.end());
    return g_cOk;
}

// The menus look up every catalog item here (6,311 of them): a binary search, not a scan of the wardrobe.
// Two copies of one piece (a wardrobe can hold them): the one being worn counts.
const Owned* owned(uint32_t id) {
    const Owned* first = nullptr;
    for (auto it = std::lower_bound(g_ownedIdx.begin(), g_ownedIdx.end(), std::make_pair(id, 0u)); it != g_ownedIdx.end() && it->first == id; ++it) {
        if (it->second >= g_c.items.size()) continue;
        const Owned* o = &g_c.items[it->second];
        if (o->worn) return o;
        if (!first) first = o;
    }
    return first;
}

bool fits(const CatItem& c) {
    if (g_allGenders || c.gender == 0) return true;
    return (c.gender == 1) == (g_male == 1);
}

std::string wornIn(int cat) {
    std::string out;
    for (const Owned& o : g_c.items) {
        if (!o.worn || isBody(o.item)) continue;
        const CatItem* c = catalog(o.item);
        if (c && c->cat == cat) out += (out.empty() ? "" : ", ") + label(*c);
    }
    return out;
}

// Outfits: lists of worn item ids per character, in Kerosene\outfits.ini.
std::wstring outfitsPath() { return util::dataDir() + L"outfits.ini"; }
void saveOutfits(const util::Ini& ini) {
    util::Ini clean;  // only jason_* / lucia_* keys (an early 0.4.0 build wrote its header without a newline)
    for (const auto& kv : ini.kv) {
        const std::string& k = kv.first;
        if ((k.rfind("jason_", 0) == 0 || k.rfind("lucia_", 0) == 0) && k.find(' ') == std::string::npos) clean.set(k, kv.second);
    }
    clean.save(outfitsPath(), "# Kerosene saved outfits: the item ids each character wears (Wardrobe > Outfits)\n");
}
void clearStoryOutfit();
uint32_t charHash();
enum class Look { Failed, Live, Respawned, Saved, NotHere };
Look finishLook(bool keepStory, const std::vector<uint32_t>& wentOn, const std::vector<uint32_t>& cameOff);
std::string g_lookWhy;  // why the last change couldn't be shown
std::string wornList() {
    std::string s;
    for (const Owned& o : g_c.items)
        if (o.worn) s += util::fmt("%s%08X", s.empty() ? "" : ",", o.item);
    return s;
}
void applyList(const std::string& list, std::string what) {
    keepOff("you changed into an outfit");
    jobs::post(("Changing into " + what).c_str(), [list, what] {
        if (!reload()) return util::notify("Wardrobe unavailable: %s", g_cWhy.c_str());
        int n = 0;
        std::vector<uint32_t> want, wentOn, cameOff;
        for (const std::string& h : util::split(list, ','))
            if (uint32_t id = uint32_t(strtoul(h.c_str(), nullptr, 16))) want.push_back(id);
        // Take off what the outfit doesn't have (a hat, glasses...), then put on what it does.
        const std::vector<Owned> before = g_c.items;
        for (const Owned& o : before) {
            if (!o.worn || isBody(o.item) || std::find(want.begin(), want.end(), o.item) != want.end() || !catalog(o.item)) continue;
            const uint64_t g[2] = {o.guid[0], o.guid[1]};
            equip(g_c.inv, g, false);
            cameOff.push_back(o.item);
            ++n;
            WAIT(0);
        }
        for (uint32_t id : want) {
            const Owned* o = owned(id);
            if (!o || o->worn || isBody(id)) continue;
            const uint64_t g[2] = {o->guid[0], o->guid[1]};
            equip(g_c.inv, g, true);
            wentOn.push_back(id);
            ++n;
            WAIT(0);
        }
        const Look look = finishLook(false, wentOn, cameOff);
        if (look == Look::NotHere) util::notify("%s: %s saved in the wardrobe (%d item%s), worn the next time %s appears", whoName(), what.c_str(), n,
                                                n == 1 ? "" : "s", whoName());
        else if (look == Look::Failed) util::notify("%s: %s saved in the wardrobe (%d), but it couldn't be shown: %s", whoName(), what.c_str(), n, g_lookWhy.c_str());
        else util::notify("%s: %s (%d item%s changed)", whoName(), what.c_str(), n, n == 1 ? "" : "s");
        ui::refresh();
    });
}
void rememberOriginal() {
    util::Ini ini;
    ini.load(outfitsPath());
    const std::string k = util::fmt("%s_original", whoMale() ? "jason" : "lucia");
    if (ini.get(k).empty() && g_cOk) {
        ini.set(k, wornList());
        saveOutfits(ini);
    }
}

// The equip native only flips the worn flag. A story outfit (prison jumpsuit and the like) keeps the
// old mesh until the character is spawned again, so every change clears that override and rebuilds.
constexpr uint64_t kGetOutfit = 0x8213FCAC2369AA2Bull;
constexpr uint64_t kSetOutfit = 0x12E2F421D207632Dull;
uint32_t charHash() { return whoMale() ? kJason : kLucia; }
uint32_t storyOutfit() { return uint32_t(vh::invoke<int>(kGetOutfit, charHash())); }
std::string storyKey() { return util::fmt("%s_story", whoMale() ? "jason" : "lucia"); }
void clearStoryOutfit() {
    const uint32_t cur = storyOutfit();
    if (!cur) return;
    util::Ini ini;
    ini.load(outfitsPath());
    if (ini.get(storyKey()).empty()) {
        ini.set(storyKey(), util::fmt("%08X", cur));
        saveOutfits(ini);
    }
    vh::invoke<void>(kSetOutfit, charHash(), 0u);
}
bool ensureOwned(uint32_t id) {
    if (owned(id)) return true;
    std::string why;
    const bool ok = vspawn::giveItem(storyPed(), id, 1, &why);
    for (int i = 0; i < 20; ++i) {
        WAIT(i ? 50 : 0);
        reload();
        if (owned(id)) return true;
    }
    util::log("wardrobe: give %08X -> %d %s", id, ok ? 1 : 0, why.c_str());
    return false;
}
bool waitWorn(uint32_t id, bool on) {
    for (int i = 0; i < 30; ++i) {
        WAIT(50);
        reload();
        const Owned* n = owned(id);
        if (on ? (n && n->worn) : (!n || !n->worn)) return true;
    }
    const Owned* n = owned(id);
    return on ? (n && n->worn) : (!n || !n->worn);
}
// Where a piece sits on the body. A new piece replaces every worn piece that shares a place with it (a dress the top
// and the pants, a hoodie the T-shirt, pants the shorts or the skirt), not only the one from its own menu category:
// in game a dress went on under the tank top and pants that stayed worn, 2026-12-07. Layers keep their own place
// (a jacket or vest over a top, socks in shoes); a bra or bikini top replaces the top so it shows, a top goes over a
// bra. Hair and body pieces replace their own category.
enum : uint32_t { kTop = 1, kLegs = 2, kOuter = 4, kVest = 8, kBra = 16, kFeet = 32, kSocks = 64, kHead = 128 };
struct Places { uint32_t places, replaces; };  // where it sits; what it takes the place of (a bra top shows: the top goes)
Places placesOf(uint32_t item) {
    const CatItem* c = catalog(item);
    if (!c) return {0, 0};
    static const struct { const char* cat; uint32_t places, replaces; } kPlaces[] = {
        {"T-Shirts & Tops", kTop, kTop}, {"Shirts", kTop, kTop}, {"Sweatshirts", kTop, kTop}, {"Hoodies", kTop, kTop},
        {"Jackets & Coats", kOuter, kOuter}, {"Vests & Gilets", kVest, kVest}, {"Bras & Bikini Tops", kBra, kBra | kTop},
        {"Bodysuits & Swimsuits", kTop | kLegs | kBra, kTop | kLegs | kBra}, {"Dresses & Jumpsuits", kTop | kLegs, kTop | kLegs},
        {"Coveralls & Unitards", kTop | kLegs, kTop | kLegs}, {"Outfits & Uniforms", kTop | kLegs | kOuter | kVest, kTop | kLegs | kOuter | kVest},
        {"Pants", kLegs, kLegs}, {"Shorts", kLegs, kLegs}, {"Skirts", kLegs, kLegs}, {"Bikini Bottoms & Leggings", kLegs, kLegs},
        {"Leggings", kLegs, kLegs}, {"Shoes", kFeet, kFeet}, {"Socks", kSocks, kSocks}, {"Hats & Caps", kHead, kHead},
        {"Helmets", kHead, kHead},
    };
    for (const auto& k : kPlaces)
        if (strcmp(k.cat, kCats[c->cat].name) == 0) return {k.places, k.replaces};
    return {0, 0};
}
// Worker fiber: take off (in the wardrobe) every worn piece the new one replaces. What came off.
std::vector<uint32_t> unequipReplaced(uint32_t item) {
    std::vector<uint32_t> off;
    const CatItem* ci = catalog(item);
    if (!ci) return off;
    const uint32_t replaces = placesOf(item).replaces;
    const std::vector<Owned> before = g_c.items;
    for (const Owned& o : before) {
        if (!o.worn || o.item == item || isBody(o.item)) continue;  // a new "Other" piece never takes the body off
        const CatItem* c = catalog(o.item);
        if (!c || (c->cat != ci->cat && !(replaces & placesOf(o.item).places))) continue;
        const uint64_t g[2] = {o.guid[0], o.guid[1]};
        equip(g_c.inv, g, false);
        off.push_back(o.item);
        WAIT(0);
    }
    return off;
}
// ---- Changing a piece (0.9.2). Every change used to respawn the story character (game::rebuildStoryCharacter): the
// game puts a respawned story character where it keeps them (from chapter 2 on, the safe house), control and the camera
// went there, and the respawned character could come back in a default outfit. Nothing is respawned now:
// - The wardrobe's worn flags change as before (the game dresses the character from them later too).
// - What came off is taken off the live character through the game's MetaPed removal (as Take Off Everything), by the
//   categories its wardrobe category uses (kParts).
// - What went on is put on by the game's own dressing: metaped::dress builds the character's look from its inventory
//   and wardrobe in place, the way the game dresses peds (0x0384FA70), with the game's completion code.
// Tried in game first and dropped (2026-12-07): the script call _0x445E49C55E96BD9E (only fills a look inventory), the
// revive re-dress 0x01CF4740 (only puts headphones back), and the respawn with control after the move (the game kept
// the character in the safe house).
// What each wardrobe category takes off: the game's MetaPed categories (each with its alt / proxy version).
struct CatParts { const char* cat; const char* parts; };
const CatParts kParts[] = {
    {"T-Shirts & Tops", "tshirts tanktops"}, {"Shirts", "shirts"}, {"Sweatshirts", "sweatshirts"}, {"Hoodies", "hoodies sweatshirts"},
    {"Jackets & Coats", "jackets coats"}, {"Vests & Gilets", "vests gilets"}, {"Bras & Bikini Tops", "bras"},
    {"Bodysuits & Swimsuits", "swimsuit lingerie"}, {"Dresses & Jumpsuits", "dress"}, {"Coveralls & Unitards", "costume cycling"},
    {"Pants", "pants"}, {"Shorts", "shorts cycling"}, {"Skirts", "skirts"}, {"Bikini Bottoms & Leggings", "undies"}, {"Leggings", "pants cycling"},
    {"Shoes", "shoes boots"}, {"Socks", "socks"}, {"Hats & Caps", "hats"}, {"Helmets", "helmets"}, {"Masks", "masks bandanas"},
    {"Glasses", "shades goggles"}, {"Headphones & Earbuds", "headphones"}, {"Necklaces & Chains", "necklaces neckwear"},
    {"Watches", "watches"}, {"Bracelets", "bracelets"}, {"Rings", "rings"}, {"Gloves", "gloves"},
    {"Bags", "backpacks handbags dufflebags bagstraps slings"}, {"Body Armor", "armortorso armorarm armorleg"},
    {"Piercings & Earrings", "piercings"},
};
std::vector<uint32_t> partsOf(uint32_t item) {
    std::vector<uint32_t> v;
    const CatItem* ci = catalog(item);
    if (!ci) return v;
    for (const CatParts& c : kParts) {
        if (strcmp(c.cat, kCats[ci->cat].name) != 0) continue;
        for (const std::string& n : util::split(c.parts, ' '))
            for (const char* pre : {"", "alt", "proxy"}) v.push_back(util::joaat((pre + n).c_str()));
    }
    return v;
}
bool isClothing(uint32_t item) {
    const CatItem* c = catalog(item);
    return c && kCats[c->cat].group == 0 && std::string(kCats[c->cat].name) != "Other";
}
// Worker fiber: take these pieces off the live character (their categories that are on it). The categories taken off;
// *missed: a piece none of whose categories was on the character.
std::vector<uint32_t> takeOffLive(const Ped& p, const std::vector<uint32_t>& items, bool* missed) {
    std::vector<uint32_t> on, present;
    std::string why;
    *missed = false;
    if (items.empty()) return present;
    if (!metaped::read(p, &on, &why)) {
        *missed = true;
        return present;
    }
    for (uint32_t it : items) {
        bool found = false;
        for (uint32_t x : partsOf(it)) {
            if (std::find(on.begin(), on.end(), x) == on.end()) continue;
            found = true;
            if (std::find(present.begin(), present.end(), x) == present.end()) present.push_back(x);
        }
        *missed |= !found;
    }
    if (present.empty() || !metaped::remove(p, present, &why)) return {};
    for (int i = 0; i < 6; ++i) {  // gone within a few frames; told again if the game puts it back
        WAIT(i ? 150 : 0);
        if (!metaped::read(p, &on, &why)) break;
        std::vector<uint32_t> back;
        for (uint32_t x : present) if (std::find(on.begin(), on.end(), x) != on.end()) back.push_back(x);
        if (back.empty()) break;
        if (i == 3) metaped::remove(p, back, nullptr);
    }
    util::log("wardrobe: took off in place [%s]", metaped::list(present).c_str());
    return present;
}
// Worker fiber: wait for an asynchronous look change to land, then hold still for 0.4 s. At most ~3 s.
bool settle(const Ped& p, const std::vector<metaped::Component>& from, std::vector<metaped::Component>* now) {
    bool changed = false;
    int still = 0;
    std::vector<metaped::Component> last = from;
    *now = from;
    for (int i = 0; i < 15 && still < 2; ++i) {
        WAIT(200);
        if (!game::exists(p) || !metaped::look(p, now, nullptr)) return changed;
        if (metaped::differs(from, *now)) changed = true;
        still = changed && !metaped::differs(last, *now) ? still + 1 : 0;
        last = *now;
    }
    return changed;
}
// Worker fiber: make the character match the wardrobe. wentOn / cameOff: the pieces whose worn flag just changed
// (both empty: dress from the wardrobe as it is, for Put Clothes Back). keepStory: a mission outfit they have on stays.
Look finishLook(bool keepStory, const std::vector<uint32_t>& wentOn, const std::vector<uint32_t>& cameOff) {
    const uint32_t mission = keepStory ? storyOutfit() : 0;
    if (!mission) clearStoryOutfit();  // a mission outfit would win over the wardrobe the next time the game dresses them
    if (!reload()) return Look::Failed;
    if (g_keep) return Look::Saved;  // Stay Undressed is on: the wardrobe changes, the character stays undressed
    // The story character's own ped: storyPed() falls back to you for reading a wardrobe, but Lucia's clothes must
    // never be put on Jason. Not in the world: the game dresses them from the wardrobe when they next appear.
    const Ped p = PERSCHAR::_GET_PERSCHAR_PED_INDEX(PERSCHAR::VI_GET_PERSISTENT_CHARACTER(charHash()));
    if (!game::exists(p)) return Look::NotHere;
    std::string why;
    if (!metaped::supported(&why)) {
        // Another game build: the old respawn is all there is.
        util::log("wardrobe: no live dressing (%s): respawning", why.c_str());
        const bool built = game::rebuildStoryCharacter(charHash());
        reload();
        return built ? Look::Respawned : Look::Failed;
    }
    bool missed = false;
    takeOffLive(p, cameOff, &missed);
    bool clothesOn = false;
    for (uint32_t it : wentOn) clothesOn |= isClothing(it);
    if (wentOn.empty() && !cameOff.empty() && !missed) return Look::Live;  // taken off in place: done
    // Otherwise the game dresses the character in the wardrobe as it is now. A piece that came off but wasn't found by
    // its wardrobe category (bike shorts can be in another one) is gone from that list, and the clothes come off first
    // so it can't stay, whether the game adds the new look or replaces the old.
    bool stripFirst = false;
    if (missed) {
        for (uint32_t it : cameOff) stripFirst |= isClothing(it);
        util::log("wardrobe: a piece that came off wasn't found on the character by category: dressing from the wardrobe%s",
                  stripFirst ? ", clothes off first" : "");
    }
    // The game is given the pieces to put on, all in one look: everything the wardrobe says is worn (the new piece
    // too, even if its worn flag didn't take), so the result is the wardrobe whether the game adds the look to the
    // character or replaces it. Given no pieces, it dresses the character in its own record of the look, not the
    // wardrobe (in game the old top came straight back, 2026-12-07).
    std::vector<uint32_t> pieces = wentOn;
    for (const Owned& o : g_c.items)
        if (o.worn && !isBody(o.item) && std::find(pieces.begin(), pieces.end(), o.item) == pieces.end() &&
            std::find(cameOff.begin(), cameOff.end(), o.item) == cameOff.end())
            pieces.push_back(o.item);
    std::vector<metaped::Component> before, after;
    g_lookWhy.clear();
    if (!metaped::look(p, &before, &why)) {
        g_lookWhy = why;
        return Look::Failed;
    }
    if (stripFirst) {
        const metaped::StripResult strip = metaped::plan(metaped::cats(before), true);
        if (!strip.requested.empty() && !metaped::remove(p, strip.requested, &why)) {
            g_lookWhy = why;
            return Look::Failed;
        }
        WAIT(0);
    }
    if (pieces.empty()) {  // nothing else is worn: the clothes are off, and that's the wardrobe
        if (stripFirst) return Look::Live;
        g_lookWhy = "nothing is worn in the wardrobe";
        return Look::Failed;
    }
    if (!metaped::dress(p, pieces, &why)) {
        util::log("wardrobe: dress %s: %s", whoName(), why.c_str());
        g_lookWhy = why;
        return Look::Failed;
    }
    const bool changed = settle(p, before, &after);
    const int clothes = metaped::clothing(metaped::cats(after));
    // New clothing has to show, and a piece that came off has to go; Put Clothes Back has to leave clothing on. A hair
    // or body piece going on can't be checked from the look.
    const bool putBack = wentOn.empty() && cameOff.empty();
    const bool ok = clothesOn || (wentOn.empty() && stripFirst) ? changed : putBack ? (changed || clothes > 0) : true;
    util::log("wardrobe: dress %s in place: %zu piece%s, %zu on, %zu off, clothing %d -> %d, %s, %s", whoName(), pieces.size(),
              pieces.size() == 1 ? "" : "s", wentOn.size(), cameOff.size(), metaped::clothing(metaped::cats(before)), clothes,
              changed ? "changed" : "unchanged", ok ? "ok" : "FAILED");
    if (!ok) {
        g_lookWhy = "the game's dressing changed nothing";
        return Look::Failed;
    }
    return Look::Live;
}
// on: put it on, adding it to the wardrobe first when it isn't owned yet. Worker fiber.
void setPiece(uint32_t id, std::string name, bool on) {
    if (isBody(id)) return util::notify("That's the body: it stays");
    if (!on) {
        // Hair, hair colour, makeup, tattoos, nails: the game keeps them on the character (only piercings come off).
        const CatItem* c = catalog(id);
        if (c && kCats[c->cat].group == 1 && partsOf(id).empty())
            return util::notify("%s stays on: the game keeps %s. Put another one on instead", name.c_str(), util::lower(kCats[c->cat].name).c_str());
    }
    if (on) keepOff("you put something on");
    jobs::post((on ? "Wearing " + name : "Taking off " + name).c_str(), [id, name, on] {
        if (!reload()) return util::notify("Wardrobe unavailable: %s", g_cWhy.c_str());
        std::vector<uint32_t> wentOn, cameOff;
        if (on) {
            if (!ensureOwned(id)) return util::notify("%s: the game wouldn't add %s", whoName(), name.c_str());
            cameOff = unequipReplaced(id);  // the pieces it replaces
            reload();
            const Owned* o = owned(id);
            if (!o) return util::notify("%s: %s left the wardrobe", whoName(), name.c_str());
            if (!o->worn) {
                const uint64_t g[2] = {o->guid[0], o->guid[1]};
                equip(g_c.inv, g, true);
                waitWorn(id, true);
            }
            wentOn.push_back(id);
        } else {
            const Owned* o = owned(id);
            if (!o || !o->worn) return util::notify("%s isn't wearing %s", whoName(), name.c_str());
            const uint64_t g[2] = {o->guid[0], o->guid[1]};
            equip(g_c.inv, g, false);
            waitWorn(id, false);
            cameOff.push_back(id);
        }
        const Look look = finishLook(false, wentOn, cameOff);
        const Owned* n = owned(id);
        const bool now = n && n->worn;
        if (look == Look::Failed) util::notify("%s: %s %s the wardrobe, but it couldn't be shown: %s", whoName(), name.c_str(), now ? "is on in" : "is off in", g_lookWhy.c_str());
        else if (look == Look::Saved) util::notify("%s: %s %s the wardrobe (Stay Undressed is on)", whoName(), name.c_str(), now ? "is on in" : "is off in");
        else if (look == Look::NotHere) util::notify("%s: %s %s the wardrobe; worn the next time %s appears", whoName(), name.c_str(), now ? "is on in" : "is off in", whoName());
        else if (on) {
            util::notify("%s: %s", whoName(), name.c_str());
            if (!now) util::log("wardrobe: %s shows, but the game didn't mark it worn in the wardrobe", name.c_str());
        } else if (!now) util::notify("%s took off %s", whoName(), name.c_str());
        else util::notify("%s can't go without %s (that slot stays filled)", whoName(), name.c_str());
        ui::refresh();
    });
}
// Take Off Everything (issue #13). The inventory way (clear the worn flags, respawn the character) can't work: the
// respawn dresses the character from its outfit again, and the clothes were back a second later. So the clothes come
// off the live ped through the game's MetaPed code (metaped.cpp), on whoever you control: Jason, Lucia or a model you
// became in Peds. The wardrobe isn't touched, so Put Clothes Back (a respawn) or any change of clothes dresses them.
std::string controlledName(const Ped& p) {
    for (uint32_t h : {kJason, kLucia})
        if (PERSCHAR::_GET_PERSCHAR_PED_INDEX(PERSCHAR::VI_GET_PERSISTENT_CHARACTER(h)) == p) return h == kJason ? "Jason" : "Lucia";
    return peds::nameOf(game::modelOf(p));
}
void takeAll() {
    const Ped target = game::me();
    std::string why;
    if (!game::exists(target)) return util::notify("No character to undress");
    if (!metaped::supported(&why)) return util::notify("Take Off Everything: %s", why.c_str());
    const uint64_t model = game::modelOf(target);
    const std::string who = controlledName(target);
    jobs::post("Taking clothes off", [target, model, who] {
        if (game::me() != target || game::modelOf(target) != model) return util::notify("You changed character before the clothes came off");
        const bool story = who == "Jason" || who == "Lucia";  // their body comes from the wardrobe
        const metaped::StripResult r = metaped::strip(target, story);
        util::log("wardrobe: take off everything on %s had [%s]", who.c_str(), metaped::list(r.seen).c_str());
        util::log("wardrobe: take off everything on %s: %s; body layers %s%s; asked %zu [%s], off %zu, back %zu [%s], left on %zu [%s]%s%s",
                  who.c_str(), r.ok ? "ran" : "failed", r.base ? "there" : r.bodyAssumed ? "not listed (story character)" : "missing", r.base && !r.baseKept ? " (GONE afterwards)" : "",
                  r.requested.size(), metaped::list(r.requested).c_str(), r.removed.size(), r.returned.size(), metaped::list(r.returned).c_str(),
                  r.leftOn.size(), metaped::list(r.leftOn).c_str(), r.why.empty() ? "" : ": ", r.why.c_str());
        if (!r.ok) return util::notify("Couldn't take %s's clothes off: %s", who.c_str(), r.why.c_str());
        const int off = int(r.removed.size()), back = int(r.returned.size());
        if (r.requested.empty())
            util::notify(r.leftOn.empty() ? "%s isn't wearing anything that comes off" : "%s has no body under its clothes: only accessories come off, and it wears none",
                         who.c_str());
        else if (!back)
            util::notify("%s: %d piece%s off%s", who.c_str(), off, off == 1 ? "" : "s", r.base || r.bodyAssumed ? "" : " (accessories only: this model has no body under its clothes)");
        else
            util::notify("%s: %d piece%s off, %d put back by the game (%s)", who.c_str(), off, off == 1 ? "" : "s", back, metaped::list(r.returned).c_str());
        ui::refresh();
    });
}
// The Stay Undressed toggle: on strips now (the same job as Take Off Everything) and keeps checking from then on.
void keepToggled() {
    std::string why;
    if (g_keep && !metaped::supported(&why)) {
        g_keep = false;
        util::notify("Stay Undressed: %s", why.c_str());
        return;
    }
    if (g_keep) {
        g_keepNext = 0, g_keepWin = 0, g_keepCount = 0, g_keepPed = Ped();
        util::notify("Stay Undressed on: clothes that come back are taken off again");
        takeAll();
    } else {
        util::notify("Stay Undressed off: Put Clothes Back dresses you");
    }
}
// Put Clothes Back: Jason or Lucia dressed in place in what the wardrobe says they wear (a respawn only when that fails).
void putBack() {
    keepOff("you asked for the clothes back");  // even for a model that can't be dressed from here: the intent is clear
    const Ped target = game::me();
    const std::string who = controlledName(target);
    if (who != "Jason" && who != "Lucia")
        return util::notify("%s isn't a story character: pick the model again in Peds to dress it", who.c_str());
    const int forWho = who == "Jason" ? 1 : 2;  // the wardrobe of the character you are, whatever the Character row says
    jobs::post("Putting clothes back", [forWho, who] {
        const int keepWho = g_who;
        g_who = forWho;
        const Look look = finishLook(true, {}, {});
        g_who = keepWho;
        if (look == Look::Failed) util::notify("%s: couldn't dress the character: %s", who.c_str(), g_lookWhy.c_str());
        else util::notify("%s is dressed again", who.c_str());
        ui::refresh();
    });
}
void restoreStoryOutfit() {
    keepOff("you restored the story outfit");
    jobs::post("Restoring the story outfit", [] {
        util::Ini ini;
        ini.load(outfitsPath());
        const std::string saved = ini.get(storyKey());
        if (saved.empty()) return util::notify("No story outfit was replaced yet");
        const uint32_t outfit = uint32_t(strtoul(saved.c_str(), nullptr, 16));
        vh::invoke<void>(kSetOutfit, charHash(), outfit);
        // Dressed in place: the clothes off, then the game dresses the character in the outfit (an item bundle). If that
        // shows nothing, the respawn (the game dresses a respawned story character in its story outfit).
        bool built = false;
        const Ped p = PERSCHAR::_GET_PERSCHAR_PED_INDEX(PERSCHAR::VI_GET_PERSISTENT_CHARACTER(charHash()));
        std::vector<metaped::Component> before, after;
        if (reload() && game::exists(p) && metaped::canDress(nullptr) && metaped::look(p, &before, nullptr)) {
            const metaped::StripResult strip = metaped::plan(metaped::cats(before), true);
            if (strip.requested.empty() || metaped::remove(p, strip.requested, nullptr)) {
                WAIT(100);
                metaped::look(p, &before, nullptr);
                if (metaped::dress(p, {outfit}, nullptr)) built = settle(p, before, &after) && metaped::clothing(metaped::cats(after)) > 0;
                if (!built && metaped::dress(p, {}, nullptr)) settle(p, before, &after);  // never leave them undressed
            }
        }
        util::log("wardrobe: story outfit %08X in place: %s", outfit, built ? "ok" : "didn't show, respawning");
        if (!built) built = game::rebuildStoryCharacter(charHash());
        reload();
        util::notify(built ? "%s is back in the story outfit" : "%s: the story outfit was set, but the character couldn't be dressed", whoName());
        ui::refresh();
    });
}

void search(int menuId) {
    ui::textInput("Search (part of a name or colour):", ui::get(menuId).filter, [menuId](const std::string& s) {
        ui::get(menuId).filter = s;
        ui::refresh();
    });
}

void header(ui::Menu& m) {
    if (!g_cOk) {
        m.info("Wardrobe", g_cWhy.empty() ? "Not read yet." : g_cWhy, [] { return std::string("unavailable"); });
    }
}

void addCategories(ui::Menu& m, int group) {
    std::vector<int> count(size_t(kCatCount), 0), have(size_t(kCatCount), 0);  // one pass over the catalog
    for (int i = 0; i < kItemCount; ++i) {
        const CatItem& it = kItems[i];
        if (it.cat >= kCatCount || kCats[it.cat].group != group || !fits(it) || isBody(it.id)) continue;
        ++count[it.cat];
        have[it.cat] += owned(it.id) ? 1 : 0;
    }
    for (int c = 0; c < kCatCount; ++c) {
        if (kCats[c].group != group) continue;
        const int n = count[size_t(c)], own = have[size_t(c)];
        if (!n || (g_ownedOnly && !own)) continue;
        // Merge categories with the same name (two "Other" types).
        bool dup = false;
        for (int d = 0; d < c; ++d) dup |= kCats[d].group == group && std::string(kCats[d].name) == kCats[c].name;
        if (dup) continue;
        const int ci = c;
        std::string worn = wornIn(c);
        m.link(kCats[c].name, g_catMenu,
               util::fmt("%d items, %d in the wardrobe. Wearing: %s", n, own, worn.empty() ? "nothing" : worn.c_str()),
               [ci] { g_cat = ci; ui::get(g_catMenu).filter.clear(); })
            .val([n, own] { return g_ownedOnly ? util::fmt("%d", own) : util::fmt("%d", n); });
    }
}
}  // namespace

int buildMenu() {
    int id = ui::create("Wardrobe", "wardrobe");
    int clothing = ui::create("Clothing", "wardrobe_clothing");
    int body = ui::create("Hair & Body", "wardrobe_body");
    g_catMenu = ui::create("Category", "wardrobe_category");
    g_wearingMenu = ui::create("Wearing Now", "wardrobe_wearing");
    g_outfitsMenu = ui::create("Outfits", "wardrobe_outfits");

    ui::get(id).rebuild = [clothing, body](ui::Menu& m) {
        reload();
        if (g_cOk) rememberOriginal();
        header(m);
        static const std::vector<std::string> kWho = {"Automatic", "Jason", "Lucia"};
        m.list("Character", &g_who, kWho, "Whose wardrobe: automatic is the story character you are (or were before a model change).",
               [] { ui::refresh(); })
            .val([] { return std::string(whoName()); });
        m.link("Wearing Now", g_wearingMenu, "Everything the character has on in the wardrobe. Select an item to take it off.")
            .val([] { int n = 0; for (auto& o : g_c.items) n += o.worn && !isBody(o.item); return util::fmt("%d", n); });
        m.action("Take Off Everything", "Takes every piece of clothing and every accessory off the character you control (Jason, Lucia, "
                 "or a model you became in Peds), underwear included: hats, glasses, jewellery, bags, tops, pants, shoes. Hair, face "
                 "and body stay. A model with no body under its clothes only loses its accessories. Done on the live character "
                 "through the game's own clothing code, then checked for 4 s. The wardrobe isn't changed: Put Clothes Back, a "
                 "wardrobe change, a mission or a cutscene dresses them again.", [] { takeAll(); }).exp();
        m.toggle("Stay Undressed", &g_keep, "Keeps the character undressed: clothes the game puts back (walking into a safe house or "
                 "another interior, a respawn, some cutscenes) are taken off again within half a second. Switches itself off when "
                 "you put something on, ask for the clothes back, or the game keeps fighting it. Turning it on also takes everything "
                 "off now. Applies to whoever you control.", [] { keepToggled(); }).exp();
        m.action("Put Clothes Back", "Jason or Lucia: dressed again where they stand, in what their wardrobe says they wear. "
                 "Another model: pick it again in Peds.", [] { putBack(); });
        m.link("Clothing", clothing, "Every top, jacket, pair of pants, shoes, hat, glasses, jewellery... Select any piece to put it on, owned or not.");
        m.link("Hair & Body", body, "Hairstyles, hair colour, facial hair, makeup, nails, tattoos, piercings, grills. Select any one to put it on.");
        m.link("Outfits", g_outfitsMenu, "Save what you're wearing, change back, or go back to the original outfit.");
        m.action("Restore Story Outfit", "Put back the mission outfit that was on before the first wardrobe change (the prison jumpsuit, for example).",
                 [] { restoreStoryOutfit(); });
        m.toggle("Wardrobe Items Only", &g_ownedOnly, "On: list what the character owns. Off: the whole catalog. Selecting a piece adds it if needed, then puts it on or takes it off.",
                 [] {});
        m.toggle("Both Genders", &g_allGenders, "Also list items tagged for the other gender (they may not fit).", [] {});
        m.info("Items Owned", "Clothing and cosmetic items in the character's wardrobe.",
               [] { return g_cOk ? util::fmt("%zu", g_c.items.size()) : std::string("-"); });
        m.info("Note", "Putting a piece on or taking it off updates the wardrobe and changes the character where they stand: "
               "what comes off is taken off, what goes on is put on by the game's own dressing. Nothing is respawned. A "
               "mission outfit that would hide the change is dropped; the first one is kept for Restore Story Outfit. "
               "Take Off Everything leaves the wardrobe as it is.",
               [] { return std::string("EXP"); });
        m.info("Catalog", "Clothing and cosmetics the game sells, with names from its own text tables.",
               [] { return util::fmt("%d items", kItemCount); });
    };
    ui::get(clothing).rebuild = [](ui::Menu& m) { reload(); header(m); addCategories(m, 0); };
    ui::get(body).rebuild = [](ui::Menu& m) { reload(); header(m); addCategories(m, 1); };

    ui::get(g_catMenu).rebuild = [](ui::Menu& m) {
        if (g_cat < 0 || g_cat >= kCatCount) return;
        reload();
        m.title = kCats[g_cat].name;
        m.action("Search in " + m.title, "Filter by name or colour.", [] { search(ui::currentMenu()); });
        if (!m.filter.empty()) m.action("Clear Search", "Show the whole category.", [] { ui::get(ui::currentMenu()).filter.clear(); ui::refresh(); });
        const std::string f = util::lower(m.filter);
        const std::string catName = kCats[g_cat].name;
        for (int i = 0; i < kItemCount; ++i) {
            const CatItem& c = kItems[i];
            if (std::string(kCats[c.cat].name) != catName || kCats[c.cat].group != kCats[g_cat].group) continue;
            if (!fits(c) || isBody(c.id)) continue;
            const Owned* o = owned(c.id);
            if (g_ownedOnly && !o) continue;
            std::string l = label(c);
            if (!f.empty() && util::lower(l).find(f) == std::string::npos) continue;
            const uint32_t idv = c.id;
            const bool worn = o && o->worn;
            const bool has = o != nullptr;
            m.action(l,
                     util::fmt("%s. Item 0x%08X.%s", worn ? "Wearing it now (select to take it off)" : has ? "Select to put it on"
                                                                                                          : "Not in the wardrobe yet: select to add it and put it on",
                               idv, c.gender == 1 ? " Men's." : c.gender == 2 ? " Women's." : ""),
                     [idv, l, worn] { setPiece(idv, l, !worn); })
                .val([worn, has] { return std::string(worn ? "Wearing" : has ? "Owned" : "Add"); });
        }
    };

    ui::get(g_wearingMenu).rebuild = [](ui::Menu& m) {
        reload();
        header(m);
        for (const Owned& o : g_c.items) {
            if (!o.worn || isBody(o.item)) continue;  // the body isn't a piece you can take off
            const CatItem* c = catalog(o.item);
            if (!c) continue;
            std::string l = label(*c);
            const uint32_t idv = o.item;
            m.action(l, util::fmt("%s. Select to take it off. Item 0x%08X.", kCats[c->cat].name, idv), [idv, l] { setPiece(idv, l, false); })
                .val([c] { return std::string(kCats[c->cat].name); });
        }
    };

    ui::get(g_outfitsMenu).rebuild = [](ui::Menu& m) {
        reload();
        header(m);
        util::Ini ini;
        ini.load(outfitsPath());
        const std::string who = whoMale() ? "jason" : "lucia";
        const std::string orig = ini.get(who + "_original");
        m.action("Original Outfit", "What the character wore when you first opened the Wardrobe.", [orig] {
            if (orig.empty()) return util::notify("No original outfit saved yet");
            applyList(orig, "the original outfit");
        });
        for (int s = 1; s <= 5; ++s) {
            const std::string key = util::fmt("%s_%d", who.c_str(), s), cur = ini.get(key);
            m.action(util::fmt("Wear Outfit %d", s), cur.empty() ? "Empty: save one first." : "Change into this saved outfit.",
                     [cur, s] { if (cur.empty()) return util::notify("Outfit %d is empty", s); applyList(cur, util::fmt("outfit %d", s)); })
                .val([cur] { return std::string(cur.empty() ? "empty" : "saved"); });
        }
        for (int s = 1; s <= 5; ++s) {
            const std::string key = util::fmt("%s_%d", who.c_str(), s);
            m.action(util::fmt("Save Current As Outfit %d", s), "Remember everything the character is wearing now.", [key, s] {
                if (!reload()) return util::notify("Wardrobe unavailable");
                util::Ini in2;
                in2.load(outfitsPath());
                in2.set(key, wornList());
                saveOutfits(in2);
                util::notify("Saved outfit %d", s);
                ui::refresh();
            });
        }
    };
    return id;
}

// Stay Undressed: UI fiber, no waiting. A look is a few pointer reads under SEH; a removal is only made when clothes are
// really on the character, and never while a wardrobe job is running.
void tick(double now) {
    if (!g_keep || now < g_keepNext) return;
    g_keepNext = now + kKeepEvery;
    if (jobs::busy()) return;
    const Ped me = game::me();
    if (!game::exists(me)) return;
    std::vector<uint32_t> cats;
    if (!metaped::read(me, &cats, nullptr)) {  // mid-rebuild, loading, or no look to read: try again next time
        std::string why;
        if (!metaped::supported(&why)) keepOff("the game's clothing code switched off");
        return;
    }
    if (me != g_keepPed) {  // a new body (interior, respawn, model change): is it a story character?
        g_keepPed = me;
        const std::string who = controlledName(me);
        g_keepStory = who == "Jason" || who == "Lucia";
    }
    const metaped::StripResult r = metaped::plan(cats, g_keepStory);
    if (r.requested.empty()) return;
    if (now - g_keepWin > 60.0) g_keepWin = now, g_keepCount = 0;
    if (++g_keepCount > kKeepMaxPerMinute) return keepOff("the game keeps putting them back");
    std::string why;
    const bool ok = metaped::remove(me, r.requested, &why);
    util::log("wardrobe: stay undressed: %zu back [%s], %s%s%s", r.requested.size(), metaped::list(r.requested).c_str(), ok ? "taken off" : "failed",
              ok ? "" : ": ", ok ? "" : why.c_str());
}

void testWear(uint32_t id) {
    const CatItem* c = catalog(id);
    setPiece(id, c ? label(*c) : util::fmt("%08X", id), true);
}
void testRemove(uint32_t id) {
    const CatItem* c = catalog(id);
    setPiece(id, c ? label(*c) : util::fmt("%08X", id), false);
}

}  // namespace wardrobe
