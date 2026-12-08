# Wardrobe and ped outfits: what is known (2026-12-05, game 1.0.2.1)

Working today (src/wardrobe.cpp): the story characters' clothes are inventory items under character 0x4F31C2D3 >
wardrobe 0x350BCC77 (slot 0x3DABBFA7); _INVENTORY_EQUIP_ITEM_WITH_GUID wears an owned item, VI_GIVE_ITEM_TO_PED_ASYNC adds one.
Known gap: the on-screen look doesn't always update after a wear (README, known limitations).
Not available: clothing components on other peds (no component/variation natives in the 6,829-native list); outfit
variants of a ped model work (Peds menu).

Leads from other projects (not tried in game unless noted):
- letilav0/VISE (`docs/re-deep/player-swap-and-mods-1.0.2.1.md`, `discovered-unnamed-natives`): story-character outfit natives
  _SET_PERSCHAR_OUTFIT 0x12E2F421D207632D (character hash, outfit hash) and its getter 0x8213FCAC2369AA2B. Kerosene's lab
  command `pout CHAR [OUTFIT]` already calls both, so the probe is `pout 0x<character hash>` to read, then with an outfit hash.
  Others listed there: _COPY_PED_OUTFIT_TO_COLLECTION, _INSERT_OUTFIT_COLLECTION_ITEM, _REQUEST_OUTFIT_FROM_MODEL.
- Travers' closed-source trainers claim to wear any clothing item by name (colour variants, full outfits, situational outfits), so
  it is possible; how isn't public.
- Save editors only cover money, ammo and stats on PS5 saves.
Next step if picked up: after a wear, call the outfit-refresh natives above on the character to see whether the look updates.

## 2026-12-07: Take Off Everything (GitHub issue #13, arcalone) and the MetaPed path
Why the inventory way failed (arcalone's in-game test): clearing the worn flags and respawning the character
(rebuildStoryCharacter) dresses it from its outfit again; the same items were back about a second after the rebuild,
with the story outfit override at zero throughout. Two more bugs: the body items (Female 0xF31883A7, Male 0x28B9713F)
are in the catalog under "Other", so they were sent for removal (and could be taken off by putting on another "Other"
piece, and showed under Wearing Now); and the counter counted requests, not results.

The fix works on the live ped, through the game's own MetaPed code (arcalone's approach; their patch wasn't
downloadable from the issue, so this was rebuilt from the issue's description and checked against
game_scarlett_master.exe 1.0.2.1 with capstone):
- 0x027AB720 `void (CPed*, const {u32* cats; u32 count; u32 pad}*, removedOut* | null, u8 flags)`: reads the ped's
  ECS handle at +0x9C, gets its MetaPed object (0x00FE83B0), calls 0x03998880, which removes every component in those
  categories (0x027A9AA0: walks the list, matches definition +0x54), optionally copies the removed 0x14-byte records
  out, queues the look's rebuild (0x02798B60) and stores the flags at +0x3CD. flags 0 = the ped's default (byte +0x2A
  of 0x04E59150's component); 0x1D is what arcalone tested in game. Callers: _0x115D54F1C14FDA93 (via 0x027C62F0, with
  a fixed list of 6 categories from 0x01D8E300) and three internal ones.
- Component list of the MetaPed object: count +0x160, blocks of 3 at +0x168 + (i/3)*8, entry (i%3)*0x28, entry +0 the
  definition, definition +0x54 its category (0x027A9AA0 and 0x03998B20, which looks for `heads` this way).
- CPed* from the entity reference: 0x0526E340 (the resolver the ped natives use; type check 0x94821659).
- Category names: settings.zmt (tools/re/cat) has the category table (member 6ebbb1f6, 241 entries, joaat names).
  Matching hashes against the public names list, clothing words and the game's `alt` / `proxy` prefixes named 211 of
  them: metaped_categories.txt. The body is two layers, `basetops` and `basebottoms` (arcalone's "both base-body
  categories"); `heads`, `eyes`, `teeth`, `eyelashes`, `hair`, `hairstrands`, `beard`, `fingernails`, `fullbody` are
  the rest of the person. Underwear: `undies`, `bras`, `lingerie`; `swimsuit`.
- src/metaped.cpp: removes the clothing categories (tops, jackets, pants, shoes, socks, gloves, armour...) and the
  accessories (hats, glasses, masks, jewellery, bags, holsters...), each with its alt / proxy variants, only when the
  ped has both body layers (otherwise accessories only); never the body, head, hair or underwear; reads the list back
  at 0.3, 1, 2.5 and 4 s and removes again once anything that came back. Unknown categories are never touched.
- Not done: putting removed pieces back on a borrowed model (the removed records can be copied out, and 0x039989B0 /
  0x03998A60 add components, but nothing is tested); a story character is dressed again by respawning it.

### In-game check
1. As Lucia (and Jason): Wardrobe > Take Off Everything. Expect "Lucia: N pieces off" and in ViceHook.log
   `wardrobe: take off everything on Lucia: ran; body layers there; asked N [...], off N, back 0`. On screen: underwear,
   hair and face as before. Wait 10 s and walk around: nothing comes back.
2. lab `mped` before and after lists the categories by name; `mped strip` does the same as the menu with full detail.
3. Put Clothes Back: dressed again from the wardrobe.
3b. Stay Undressed (reported 2026-12-07: walking into the safe house dressed the character again): turn it on outside, walk into the safe house and out again; nothing should stay on for more than about half a second, ViceHook.log shows `wardrobe: stay undressed: N back [categories], taken off`. Put Clothes Back or putting anything on switches it off.
4. Become a model in Peds (cs_chester, an a_m_ ambient ped): Take Off Everything. A model whose clothes hold its skin
   says "accessories only" and keeps its clothes.

## In-game result 2026-12-07: Jason has no body layers listed
First test as Jason (Take Off Everything, build 1.0.2.1): "Jason has no body under its clothes: only accessories come
off, and it wears none". His live look lists neither `basetops` nor `basebottoms`, so the rule "clothing only comes off
a ped with both body layers" (written from arcalone's Lucia and Chester tests) kept his shirt and trousers on. A story
character's body comes from the wardrobe (the Male/Female body item), so `metaped::strip(p, bodyKnown)` now strips
Jason and Lucia regardless (`StripResult::bodyAssumed`); any other model still needs both layers. ViceHook.log now has
`wardrobe: take off everything on Jason had [every category]` before the result line, and the lab command
`mped strip body` runs the story-character rule on whoever you control. To check: Take Off Everything as Jason; his shirt,
trousers and shoes should come off in about a second and stay off; Put Clothes Back should dress him again.

## Live dressing (0.9.2, 2026-12-07): no more respawn for a wardrobe change
Report: putting a piece on or taking one off moved the player into the chapter 2 safe house and changed nothing. Every
change ran `game::rebuildStoryCharacter` (despawn + `_FORCE_SPAWN_PERSCHAR`), and the game spawns a story character where
it keeps them.

What the 1.0.2.1 executable has for dressing a ped from an item (static analysis, `~/scratch/re` on the analysis VM):
- The wardrobe item hash 0x350BCC77 is stored by a static initializer (0x02EB0990) into a key table; its readers
  include 0x0384FA70, which works out a character's root item (per-gender keys 0x0D0E13AA / 0x041D76C2), its inventory
  (0x01AD8D40) and then calls **0x02772770**.
- 0x02772770 `(u16 inventory, CPed*, const {u32 item, u32 style}* or null, u64, u64, u8 flags)`: looks the item up in the
  item database (0x00065FB0; bundles through 0x03E479A0, each entry {item, style}), walks what it holds (0x02776D40,
  recursive) and builds the ped's look from it (0x02777BB0 per piece, 0x05EBBD30 at the end). Style 0 is the item's
  default (0x02776D40 falls back to the item's +0x18).
- Script entry: **`_0x445E49C55E96BD9E` (int inventory, u64 {item, style}, Ped, int flags) -> BOOL**, handler 0x03E84630
  -> 0x03EB3960: resolves the ped (0x0526E340) and calls 0x02772770(inventory, ped, &{item, style}, 0, 0, flags). Flags
  with bit 7 clear add 0x80 (pass 0). `_0xE8D8030504D180D3` (inv, ref, ped, any, any, int) is the longer form (0x03EB39E0).
- MetaPed itself (0x03998xxx, reached through 0x027AB6xx wrappers) only has removals: 0x027A96D0 (by a tag),
  0x027A9940 (one category), 0x027A9AA0 (a list of categories: Take Off Everything). Pieces are added by the look
  build above, not by MetaPed calls.

What Kerosene does now (wardrobe.cpp `finishLook` / `dressLive`): worn flags as before, clear the story outfit, take the
clothing categories off (metaped, as Take Off Everything, waiting until they're gone), then the dress call for every
worn piece but the body, and wait up to 3 s for the look to settle (components compared by category and definition).
Success: clothing is back when any worn piece is clothing. Otherwise the old respawn, once, with a message; three
failures in a row and the session goes straight to the respawn. The character's own perschar ped is dressed (never
`storyPed()`'s fallback), and a character not in the world only gets the wardrobe change.

In-game check:
1. As Jason, outside the safe house: Wardrobe > Clothing > Hats > any hat. Expect the hat in about a second, no move,
   and in ViceHook.log `wardrobe: dress Jason: N pieces sent, N accepted, clothing A -> B, ok`.
2. Wearing Now > the hat: it comes off, nothing else changes.
3. A different T-shirt: swapped in place. Outfits > Wear Outfit 1 (after saving one): changed in place.
4. If anything respawns you instead, the log line says `FAILED` and why. Then run lab `wdress <item hex>` on a piece
   (the dress call alone, no strip): `lab: wdress ITEM inv N -> 0/1; look A -> B components, CHANGED/unchanged`.

### Correction, same day: the dress call doesn't dress; the re-dress routine does
In game, `wardrobe: dress Jason: 5 pieces sent, 5 accepted, clothing 3 -> 0, FAILED`: the game took
`_0x445E49C55E96BD9E` and nothing changed, so the fallback respawn ran (undressed, then respawned dressed). Reason:
0x02772770 only fills a look inventory. The script API around it is: `_0xF3C87E2F9F2FF6B1()` makes a look inventory
(0x01AD8D40, type 6), `_0x445E49C55E96BD9E` fills it, `_0x7CB2C44217AD78A0(inv, ptr, callback)` builds it
(0x027993D0), `_0xCB938A84ADA7AA53(ped, inv, ptr, callback)` puts it on the ped (0x027782F0 -> 0x019E4E60, needs the
build finished: look inventory +0x7C/+0x7D), `_0x8D7FC24751107432(inv)` frees it. The build and apply calls take a
script callback (0x01C17700 looks it up in the calling script's program; a plugin has none and a null one faults), so
they can't be used from a plugin.
What's used instead: **0x01CF4740 (CPed*, null)**, which RESURRECT_PED runs (0x02963850): look inventory type 2,
tied to the ped (0x01AD8A60), filled from the ped's own inventory and wardrobe (0x02772770 with no item), built with
the game's own completion callbacks that put it on the ped. Kerosene calls it directly (signature
`41 57 41 56 56 57 55 53 48 81 EC C8 02 00 00 48 89 CF 48 85 D2`, guarded), waits for the look to settle, and if the
piece you changed didn't change, strips (metaped) and re-dresses once more; then the respawn. Log line:
`wardrobe: re-dress Jason: clothing A -> B, changed|unchanged[ (second try, clothes off first)], ok|FAILED`.
Lab `wdress` runs the re-dress alone on you; `wdress sync` the whole change. Note: each failed `_0x445E` call may
have added the piece to the character's main inventory (it fills the inventory it is given); `owned()` now prefers
the worn copy when a wardrobe holds one twice.

### Second correction, same day: 0x01CF4740 only puts headphones back
In game: `wardrobe: re-dress Lucia: clothing 3 -> 0, changed (second try, clothes off first), FAILED`. 0x01CF4740
collects the look inventory's *headphones* items (0x01AD8AB0 with category 0xBCC9A791, joaat "headphones") and its
callbacks apply only those (0x038500B0 does the same for helmets, 0x119F1244). Not a general re-dress.
What 0.9.2 does now: taking a piece off = worn flag off + MetaPed removal of that piece's categories (learned from the
look diff when it went on through the menu, `wardrobe_parts.ini`; else the wardrobe category's list in wardrobe.cpp
`kParts`). Putting a piece on = the respawn (game::rebuildStoryCharacter), which now hides the new ped, moves it to you,
waits for IS_PED_READY_TO_RENDER and only then changes the player ped (the camera followed control to the safe house
before). The stand-in that holds control is hidden. Log lines: `wardrobe: took ITEM off in place [...]`,
`wardrobe: ITEM brings [...]`, `wardrobe: take off ITEM: none of [...] is on the character` (then the respawn).

### What works (third pass, same day)
In game: taking a piece off in place worked (`took 7ED8F429 off in place [hoodies]`). The respawn for putting one on
did not: moving the new ped before control left Lucia in the safe house, in a default outfit. And the "learned"
categories from that respawn's diff were a whole outfit (`8A534493 brings [bracelets tanktops piercings shorts shoes]`),
which is why taking one thing off could take everything off: learning is gone, `wardrobe_parts.ini` is no longer read
(it can be deleted), and the respawn is back to control-then-move (only other builds and Restore Story Outfit use it).
Putting on now replays 0x0384FA70's own sequence without its archetype outfit (metaped.cpp `guardedDress`):
`0x01AD8D40(&inv, &created, 2)`, `0x01AD8A60(ped, inv)`, `0x02772770(inv, ped, null, 0, 0, 0)` (fill from the ped's
inventory and wardrobe), `0x027993D0(inv, 1, &built, &failed)` with 0x0384FA70's delegates: built = { {pedHandle, inv,
flag 0, ref 0}, 0x0384FD20 (puts the look on with 0x027782F0, frees the inventory), 0x02FA9450 (copies 0x14 bytes),
0x00004380 (ret) }, failed = { {inv}, 0x02799220 (frees it), 0x013B41F0, 0x00004380 }. pedHandle from the ped pool at
*0x0ABB6918 (base, element size +8, flags +0x28): (flags[idx] & 0xFFFE0000) | idx. Log: `wardrobe: dress NAME in place:
...`; a failure names the step (`no look inventory`, `the look inventory wasn't tied to the ped`, `the game didn't
start the build`) or says the dressing changed nothing.
In game (16:25): the sequence works and nobody moves, but filled with no item (0x02772770 with null) the game dresses
the character in its own record of the look, not the wardrobe's worn flags: each new top came back as the old tank
top. Now the look inventory is filled with every worn wardrobe piece (the new one included), one 0x02772770 call per
{item, style 0}, then built once, so the result is the wardrobe whether the build adds to the look or replaces it.
In game (16:31): tops, hoodies and pants go on in place with the worn list. Two leftovers, fixed: bike shorts weren't in
the categories their wardrobe category lists ("none of the pieces that came off was on the character") and hair /
hair colour "came off" without changing. A piece not found by category now comes off by taking the clothes off and
dressing the character in the wardrobe without it; hair and body pieces say the game keeps them (put another on).
In game (16:33): dresses, Shirts, bras and bikini pieces "went on" with `0 off`: only a worn piece from the same menu
category was taken off, so the tank top and pants stayed worn over them. A new piece now replaces every worn piece
sharing a place on the body (wardrobe.cpp `placesOf`: top, legs, outer, vest, bra, feet, socks, head; a bra replaces
the top, a top doesn't replace the bra).
Underwear (16:46, asked for): Take Off Everything and Stay Undressed now take `undies`, `bras`, `lingerie` and `swimsuit`
(with alt / proxy) off too, as clothing (only on a ped with a body under it, or Jason / Lucia). The body layers stay.
