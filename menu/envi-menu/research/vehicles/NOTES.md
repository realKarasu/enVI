# Vehicles: the full list and variants (0.9.2 research, started 2026-12-06)

## The list is complete
- The game defines **326 vehicle models** that have a `<model>/vehicleinfo` (ViceViewerVI's public name list,
  github.com/rpfexplorer/ViceViewerVI `src/names.txt.gz`, whose names are mostly OpenVI-CE's Xbox file list).
  Every one of them is already in `data/vehicles.txt`, plus `windsor2` (its vehicleinfo isn't named in that list),
  which makes 327: the size of the game's vehicle model table (ScriptHook VI). No vehicle model is missing.
- What's missing is the **variants**: police, sheriff, taxi and similar cars are not separate models in GTA VI.
  They're a base model with parts fitted (lightbars, sirens, push bars, police signs, liveries), built from recipes
  (`_common/police_recipes`, `_common/lights_roof_recipes`, `_common/liverys` ...). That's why capturing a police
  car saved its model key and respawning it gave the civilian car: the key is the same.
- Models with police parts (from part file names): bison1800, bison900, buffalo6, granger, granger3600lx,
  landstalker2, lowline, montagne, stanierg2. Lightbars also: airgator, gauntlet4. Sirens (any emergency version):
  airgator, aleutian, ambulance2, bison, bison1800, bison900, brigade, buffalo, buffalo6, coastguard, coquette4,
  dinghy, dominator, gauntlet4, granger, impaler5, landstalker2, lowline, lurepredator, montagne, riot, sandkingxt,
  skivvy, sovereign107, stanierg2, stockade, tempesta. Taxi parts: minivan, seacab, stanierg2, vivanite. Fire:
  dibnah, fortune, tankercar. News: shifter.

## Open question: how does the game pick the police version?
Candidates, cheapest test first:
1. **The creation block.** `VI_CREATE_VEHICLE_ASYNC`'s 96-byte block has a field the game fills per model (`+0x08`)
   and a dword it sets to -1 (`+0x1C`, by its initializer): either could be a recipe / preset. Test: trace the game's
   own creations of police cars (ViceConsole.run: `trace 0xE964952958DEF7B3`, get 2-3 stars, wait for police
   cars, `untrace`; ViceTrace.log), then repeat their block with `lab vvar MODEL CELL1 SLOT1C [FLAGS]`.
2. **The definitions.** `extract_vehicle_data.cmd` converts each vehicleinfo, the recipe tables and the AI model
   sets to XML (`xml/`): a police model set entry shows what names the police version.
3. **The fitted parts.** If neither, a police car's parts are read with the game's own code (vmods.cpp) and the
   same parts fitted to a new car (the part natives did nothing outside the mod shop in December: research\paint).

## 2026-12-06: the game files (research/vehicles/meta, extract_vehicle_metadata.cmd)
- The game's own categories, from the archive each body sits in: 327 models in 15 categories (now data/vehicles.txt).
- `packs.rpf/packs/base/data/vehicles/vehicle_metadata.rpf` holds `<model>/vehicleinfo.zmt` (+ vehicleinfostr,
  handlinginfo, hullinfo, lights) and `_common/*` (375 part, recipe and livery tables). They're PRD0 resources with
  their own schema, which vicerpf's convert doesn't decode yet. Names inside are joaat hashes; matched against
  ViceViewerVI's names: vehicleinfo has `Preset`, `variation`, `loadout`, `probability` members, and its preset
  tag lists carry `police` (joaat 0x79FBB0C5: 12x in lowline, 14x in stanierg2), `taxi` (0xC703DB5F: stanierg2),
  `clean`, `final`, `showroom`, plus each model's police parts (lowline_bullbar_light_03, cmn_siren_roofbar1_02,
  rim_serv911_03...). So a police car is the model with a police-tagged preset.
- Next: `vvar_test_lab.run.txt` (lab vvar) tries the create block's +0x1C with indices and with those tag hashes.

## 2026-12-06 evening: in game and the preset natives
- `vvar` (the create block's +0x1C with 0/1/2 and the police / taxi hashes): eight plain cars. The block doesn't pick it.
- letilav0/VISE (docs/re-deep/vehicle-paints-cosmetics-1.0.2.1.md) lists the preset natives, read from the
  executable: `_GET_POSSIBLE_PRESETS_FOR_VEHICLE` 0xC16C62D9131B10A7 (veh, out managed array),
  `_IS_VEHICLE_PRESET_ITEM_FOR_KEY` 0x68495DFA15517D68 (preset, key), `_APPLY_VEHICLE_PRESET_BY_HASH`
  0x6641A3E95C5A9BCF (veh, preset), `_GET_MOD_ITEMS_ON_VEHICLE` 0xA94B764BC661FD57, `_ADD_MOD_ITEM_TO_VEHICLE`
  0xF8D9720AB9633C40. Built on them: src/vehpresets.cpp, the spawner's Police & Taxi Versions, Vehicle Options >
  Next Version, and capture with the version. Test: presets_test_lab.run.txt.

## 2026-12-06 20:47: presets test in game
- `_GET_POSSIBLE_PRESETS_FOR_VEHICLE` works from a plugin: a Lowline has 4 (06540D01 1A465A63 661679D0 FC1EFAC3), the
  4 entries of its vehicleinfo with type a547b790 and an RGBA colour (paint / trim factory presets). None is for the
  key "police". Its parts read back: 964A9DD9 45ECDF79 6378022E 8B1EA617.
- So "police" lives on parts (each part's tag list in vehicleinfo carries `police` / `clean`), on a mod kit.
- Next: copy_test_lab.run.txt, sitting in a real police car: its kit and parts, copied onto a new car of its model.

## 2026-12-06 21:00: a stolen police Lowline (copy_test_lab)
- Police Lowline: kit 5542604E, presets 25A217E7 8FAD92A8 A8CE1EF9 AA183385, parts 964A9DD9 F57EAB20 A7CE58B6 17B64888.
- Plain Lowline: kit A547B790, presets 06540D01 1A465A63 661679D0 FC1EFAC3. The vehicleinfo preset entries are
  {preset, 0, kit, joaat(model)}: the two "types" are the two kits.
- SET_VEHICLE_MOD_KIT(plain, 5542604E) ran, the kit stayed A547B790; the police parts then didn't fit (not in its kit).
- So the kit has to be chosen at creation. Candidate: the create block's +0x08 ("filled per model").
  kit_test_lab.run.txt tests it and, as a fallback, applying the police preset 25A217E7 to a plain car.
- Every model's kits, from the vehicleinfo files: data/vehicles.txt "Police & Special Versions" (52 rows).

## 2026-12-06 21:10: solved (kit_test_lab)
- `_APPLY_VEHICLE_PRESET_BY_HASH(plain Lowline, 0x25A217E7)` turned it into a police Lowline (black, lightbar): kit
  became 5542604E, parts 964A9DD9 8B1EA617 DC4AC3FF FA62E35F. Applying a preset changes the kit; nothing else needed.
- The create block's +0x08 = 0x5542604E: the creation task never finished (300 frames, left pending). Never again.
- Which presets are police: each preset's block in vehicleinfo lists its parts (blocks in the same order as the
  preset table {preset, 0, kit, joaat(model)}); a block with a lightbar / siren roof bar / serv911 rims / "police" is a
  police preset. The Lowline: blocks 2,3,5,7,8,9 police = its kit-5542604E presets exactly. Classified for every
  model with a script (anchor: one rim per block, else tyre); results in data/vehicles.txt "Police & Service".

## 2026-12-07: in-game test of every Police & Service row, and the exact preset layout
- Tester's results for the first 29 rows: right for APC, Brigade, Buffalo, Buffalo Classic, Gauntlet, Granger,
  Landstalker, Lowline, Riot, Stockade (body invisible once: wheels and lights only). Wrong (plain or another look) for
  Aleutian (Flash FM car), Bison 900 / 1800, Blast, Burrito, Montagne, Stanier, Verus, Coquette and Tempesta (wrapped
  supercars), Granger 3600LX (coast guard), Patriot (military camo), Scorcher, Sovereign 107, every taxi, Shifter
  (zoo-branded van).
- Cause: the rim-order heuristic gave the wrong block to many presets. The real layout of a preset entry (0x90 bytes):
  +0x00 preset hash, +0x08 kit, +0x0C joaat(model), +0x18 part count n (twice), +0x20 qword `(start << 20) | x`,
  +0x30 qword `(end << 20) | x` (x is the same small number in both). start/end are byte offsets into the file's part
  pool: the pointer stored right after the `{0x4A, size}` entry of the file's table (Lowline: 0x50000060 -> file 0x60;
  Stanier: 0x5000DC10). (end - start) / 4 == n for every preset of all 304 models with presets: exact.
  The word before a block is the preset's label (`final`, `police` (seen on some plain-kit presets: not a police car),
  or a hash).
- With exact part lists, police presets are the ones with police parts (cmn_siren_roofbar1_*, rim_serv911_*,
  *_pol_cargo_partition_*, *_bullbar_light_*) and unnamed hashes every checked police preset shares (4FD248B1,
  8B99F1D5, E98F6CA0, ECEABCD5, A20F4FC3; 2+ of them = police). `cmn_siren_roof_round_*_am` is an amber work beacon
  (airport, forklift, crane), not police. Usually the police presets sit on their own kit (Stanier E94C8542, Bison 1800
  70612BE3, Montagne 3EB95635, Coquette4 40AAA8F5, Tempesta BADBDC96, Blast 4990D39E); the Lowline's and Riot's are on
  the main kit. Taxis: Stanier kit C9034744, Minivan 000EFAC4.
- No police / taxi / news preset exists in the files for: Aleutian, Bison 900, Burrito, Sovereign 107, Allander,
  Vivanite, Shifter. Scorcher and Verus have presets on other kits, but none with police parts: left out.
  Patriot3's second kit D62C3613 is the military look; Granger 3600LX 09BB8533 (police rims, main kit) gave a coast
  guard car.
- New rows (not yet tested in game): Police Blast 825481B7, Police Buzzard (its presets with the police seats and
  searchlight), Police Lurepredator 283E04D0, Police Tempesta 691E2C3B, Police Coquette 5E3E0034.
- research/vehicles/classify_presets.py writes classified.json: every preset of every model, its kit, label, kind
  and named parts.

## 2026-12-07: trackers (0.9.2, "spawned cars have trackers")
- A tracker is a part: joaat names `basic_tracker` 8BC8BE8D, `integrated_tracker` 3A402C7E, `advanced_tracker` BCD8A25F,
  `military_tracker` 6CFDDD3E (VISE's fifth, 2147F71C, has no known name and no vehicleinfo uses it). The slot is
  `tracker` 8C570222. `hud/animations/vehicle_tracker_icon_ping` and the mechanic's `pns_tracker` lines are the HUD and
  Pay 'n' Spray side of it.
- They sit in preset part lists: 584 of 3,344 presets on 103 models (integrated 344, advanced 179, military 61). Every
  Sports model, 5 of 7 Supers, most police presets (31 of the 45 Police & Service presets). The plain Lowline's 4 presets
  have none; its police presets have integrated_tracker. 16 models have no tracker-free preset at all.
  `tracker_presets.py` writes `src/tracker_presets.inc` (tracked presets, clean presets, clean presets per model).
- Note: the Lowline police preset 25A217E7 lists integrated_tracker, but `_GET_MOD_ITEMS_ON_VEHICLE` after applying it
  gave only 4 items (964A9DD9 8B1EA617 DC4AC3FF FA62E35F): that list isn't every part, so it's only used as a "seen"
  signal; the slot reader (vmods.cpp, the game's own function) is the real check.
- src/trackers.cpp: remove call 0xBAF45734DD937C4E (vehicle 2 cells, item) with every tracker item and the slot name
  (the game's scripts pass `tracker`, `integrated_tracker`, `advanced_tracker` to it: research/paint/NOTES.md), then
  look again; a plain spawn that keeps it (or can't be checked, on a kit with tracked presets) gets a clean preset.

Result 2026-12-07: works in game (reported by the developer after the first test build).

### In-game check (any layer, ViceHook.log open)
1. Spawn a Banshee (Sports) and an Emerus (Super). Look for `trackers: Banshee: tracker 0x........ fitted` then
   `tracker off` and `tracker off, still off 5 s later`. That means the slot reader and the remove call both work.
   `remove call made (the slot can't be read to confirm)` means the slot reader returns nothing: run `vmod` (lab) in
   the car to see the TRACKER slot through the game's function and the native.
   `tracker-free preset 0x........ put on` means the remove call did nothing and the fallback carried it.
2. Spawn a Police Lowline: `tracker off` (it stays the police car) or `stays on after 3 tries` plus the
   notification. The second means the game ignores the remove call from a plugin; then police versions keep trackers.
3. Drive the spawned Banshee around for a minute: no tracker icon / ping on the HUD, no police interest beyond normal.
4. Vehicle Options > Remove Tracker in a stolen tracked car: the value goes Fitted -> None.
