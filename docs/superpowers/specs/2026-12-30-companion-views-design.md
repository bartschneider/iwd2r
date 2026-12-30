# iwd2r companion screen views: game-asset-driven second screen for the handheld (Peanuts Native / Eden Duo architecture)

Date: 2026-12-30. Design for the companion Web App's views ahead of the Android shell (P4b) in [the P4 design](2026-12-29-controller-companion-p4-design.md). Grounded in the P4a snapshot on `fork/controller/p4a-target`: the field list in [docs/running.md](../../running.md) (`Companion`), `src/CompanionSources.cpp`, `platform/companion.h` and the embedded Web App in `platform/companion.cpp` (`kWebApp`). Branch `controller/companion-views-design` is stacked on `fork/controller/p4a-target`.

This document supersedes the generic dark-mode CSS dashboard mockup that the owner rejected. The direction is: **use the game's own UI assets — sliced, upscaled or redrawn — rearranged for a modern handheld second-screen UI**. The reference standard is Peanuts Native / Eden Duo Companions (`igawa6/eden-duo-companions`), specifically its Dragon Quest III HD-2D Remake, Diablo III: Eternal Collection, Fire Emblem: Three Houses and Persona 5 Royal companions.

The scratch prototype is a review deliverable and is **not** committed. The repository takes this text only — **no game art is committed to `iwd2r`**. Scratch paths at the time of writing:

- Prototype: `~/.hermes/profiles/qwen4/cache/scratch/iwd2r-orch/companion-views-mockup.html` (single file, ~2.5 MB, 170 embedded WebP assets, 7 live views + gallery + targeting banner demo)
- Kit: `~/.hermes/profiles/qwen4/cache/scratch/iwd2r-orch/companion-kit/` — `slice_iwd2_kit.py`, `build_mockup.py`, `kit-manifest.json`, `kit-contact-sheet.png`, `assets/` (PNG + WebP), `preview/overlay_*.png`, `shots/shot_*.png` (1920×1080 renders of Map, Party, Gear, Spells armed, Tactics, Journal, Menu)

## 1. Why this design: what the reference proves

Eden Duo Companions ship **no copyrighted game art**. A companion is a declarative layout plus a slice manifest; at runtime the companion server decodes textures, 9-slices, portraits, map layers and icons directly from the player's own game install. That is the legal boundary and the craft standard: every panel, border, plaque, slot, tab dock, portrait bay, orb and icon can be the game's actual material, rearranged for a 7" 1920×1080 touchscreen.

Five principles translate directly to IWD2:

| Reference pattern | Seen in | IWD2 translation |
|---|---|---|
| **Asset-free runtime decoding from the player's own game files** | All four companions | Ship a slice manifest + layout only. The server reads the IWD2 install (`~/.local/share/iwd2r/game` on this Mac), prefers the HD-pack 4× `.HDM` / `.HDB` overrides when installed, decodes MOS/BAM/BMP/area-map, slices, caches, and serves WebP slices. Zero art in the repo or APK. |
| **100% authentic game craft rearranged for a modern second screen** | All four | Real 4× SeedVR2-upscaled IWD2 chrome: `GUIREC08` walnut plaques and 3×6 carved stat grid, `GUISPL08` oval pewter levels and alternating circle/square slots, `GUIMAPAB` braided pilasters and stone globe, `GUIJRNL` knotwork + rivets + brass hairline, `GUIINV08` medallion orb, `GACTN008` portrait bays, `GCOMM008` sculpted menu wheel icons and sage orb, `GUWBTP38` gold coin box, `STONEOPT` tablet. PC panels are slimmed (9-slice borders keep carvings at 1:1 scale) so content breathes on a 7" touchscreen. |
| **Persistent party strip** | DQ3 HD-2D | Always-visible 6-portrait carved stone strip across the top of gameplay views: real 4× portraits inside real `GACTN008` portrait bays, HP bar in the real trough, tabular `48 / 48`, `STATES2` status badges, tarnished-gold active frame. Tap any member to switch the whole screen. |
| **Master-detail with zero hover tooltips, big touch targets** | Diablo III Gear, DQ3 Party | Three-column fixed master-detail (Gear: equipped / 4×4 backpack / permanent comparison sheet; Spells: ready slots / known rows / spell slate; Party: identity / attributes / ledger). No popovers; every target ≥ 48 dp (~110 px); serif display headers + tabular numbers; high contrast. |
| **Bottom icon navigation dock** | DQ3, Diablo III, Fire Emblem | Thumb-reachable bottom stone bar from `GACTN008` slab + mosaic pill trim + real sculpted IWD2 icons (`Map`, `Party`, `Gear`, `Spells`, `Tactics`, `Journal`, `Menu`), active state a golden walnut highlight. |

Persona 5 Royal's contribution is tonal: strong flat silhouettes, high-contrast plaques, and a single saturated accent per state — here the IWD2 gold/teal/terracotta palette does the same job without generic gradients.

## 2. Asset-free runtime extraction architecture

### 2.1 Resource sources on the player's machine

| Source | What it gives | Priority |
|---|---|---|
| HD-pack override `.HDM` (MOS) and `.HDB` (BAM) tiles at 4× | 4× panel pictures and button/icon frames in the HD pack override folder (the pack pipeline already produces `GUI*`, `GACTN*`, `GCOMM*`, `GUWBTP*`, `STONEOPT`, `GBTN*`, `GUIBTACT`, `STATES2`, `MAPICONS`) | 1 (preferred when installed) |
| Decoded 1× game resources from the install (KEY/BIFF) | MOS panels (`800×433` screens, `800×107` command bar, `800×60` action bar, `800×284` world bottom), BAM button/icon frames, BMP item/spell icons at 32×32, portraits `210×330` BMP, area overview map | 2 (always present) |
| 4× SeedVR2-upscaled scratch outputs (`~/hd-exp/ui/4x`, `~/hd-exp/portraits/seedvr2/x4_pst`, `~/hd-exp/areas/ar1000/out4x`) | The source of the measured slice manifest and prototype assets; produced by the HD-pack pipeline, not shipped | Reference measurement |

A first-class installation has no HD pack: the server decodes the 1× MOS/BAM/BMP and either serves 1× slices upscaled ×2–×4 with Lanczos or points the page at the 1× assets. The layout contract is resolution-independent: every slice is addressed in normalised coordinates of its source resource, so the same manifest works at 1× and 4×.

### 2.2 Decode and slice pipeline (server-side)

1. **Resolve resource.** For a slice `s` look up `source` (resource + optional picture/index). Override folder wins; then `CHITIN.KEY` → BIFF entry; when an HD-pack override exists for the resource, open the `.HDM`/`.HDB` 4× container instead of the 1× BIFF picture. (`tools/bif.py` already parses KEY/BIFF/BIFC for the engine tests; the same parser serves decoding.)
2. **Decode container.** MOS (palette + RLE/tiles → RGB), BAM (frame list + RLE + alpha → RGBA per frame; button state groups of 4), BMP (8-bit palette; item/spell icons 128×128 effective at 4×), portraits (BMP → RGB), area map (resolved from area overview assets / HD pack). Decoding is deterministic and never writes back to the game folder.
3. **Apply slice rule.** Crop the manifest box; optional circular or rounded-rect alpha mask (globe, medallion, icon tiles, mosaic pill); optional downscale to the runtime size (the 4× source is sliced at native resolution and resized once to the delivered WebP pixel size); optional grade (area map only: contrast + vignette).
4. **Encode and cache.** WebP quality 84–90 with alpha (`method=6`), keyed by `sha256(resource bytes hash + slice manifest version + delivered size + encoder version)`. Cache under the user cache dir (`~/.cache/iwd2r/companion-kit/`); immutable entries; evict on manifest version bump. PNG variants are written only for the kit contact sheet, not to the wire.
5. **Serve.** Prototype embeds one base64 data URI per asset in a single `window.__A` map (~2.48 MB HTML for 170 slices). Production serves `GET /api/kit/manifest` (JSON slice list + dimensions) and `GET /api/kit/<name>.webp` with ETag/`Cache-Control: immutable`, plus a build-time fallback bundle. The page builds CSS custom properties (`--img_<name>`) once; DOM uses `var(--img_<name>)` for `background-image` and `border-image`, and `<img src>` for icons/portraits. No network request per icon after first load.
6. **Fallback.** If a slice's source resource is missing (modded install, missing HD pack, old IWD2 build) the server returns 404 with a manifest flag; the page degrades to the next fallback (1× source, then a neutral stone texture, never a letter placeholder on chrome; icons fall back to the `STONEOPT`/`slot_square` empty socket).

### 2.3 Slice manifest schema

```json
{
  "name": "frame_journal",
  "source": { "resource": "GUIJRNL", "kind": "mos", "hd": "GUIJRNL.HDM" },
  "role": "9slice",
  "box4x": [0, 0, 3200, 1732],
  "box1x": [0, 0, 800, 433],
  "slice1x": [24, 30, 25, 24],
  "delivered": { "size": [1200, 650], "format": "webp", "quality": 84 },
  "alpha": "none"
}
```

`role` is one of `9slice`, `stamp` (one-shot framed widget), `icon`, `tile`, `map`, `portrait`, `item`, `spell`. `box4x` is authoritative for the measured kit; `box1x` is divided by 4 for the 1× decoder; `slice*` is `[top, right, bottom, left]` in source pixels, applied with `border-image` without `fill` for open frames and with `fill` for opaque slate wells.

### 2.4 Verified measurement method (`slice_iwd2_kit.py`)

Coordinates were measured on the actual 4× outputs, not guessed, then verified by `kit-contact-sheet.png` and per-panel `preview/overlay_*.png`:

- **Dark-well connected components** (cv2, luminance < 40–50, minimum area) locate slate wells, slot squares, backpack cells and the 3×6 stat grid.
- **Row/column luminance runs** find panel interiors, wells, the map canvas (`x 388..2315`, `y 140..1589`) and the journal well (`249..2878`, `255..1473`).
- **Dark ring holes** (contours of luminance < 32 with a child hole, area > 3 000) find the 9 oval level buttons and the 4 oval record tabs.
- **Colour/brightness masks** find walnut plaques and the coin box; circle geometry is derived from the measured centre/radius of the world globe (centre `2890,1360`, r 111 px).
- Every portrait bay pitch is computed from the six measured 171 px wells (`2029, 2226, 2422, 2618, 2814, 3010`, pitch 196.2 px) rather than typed per cell.

## 3. IWD2 UI Asset Atlas & Slice Map

All boxes are in 4× source pixels of the 3200×1732 panels (which are 4× of 800×433; `GACTN008` is 3200×240 = 4× of 800×60; `GUIINV08` is 3200×2100 = 4× of 800×525). Sizes are the delivered WebP pixel sizes in the prototype. Roles: **9s** 9-slice border-image frame, **stamp** framed widget, **tile** repeating texture, **icon** standalone graphic, **photo** portrait/item/spell/map.

### 3.1 Chrome, panels and textures

| Asset | Source resource | Box (4× px) | Role | Delivered | Use |
|---|---|---|---|---|---|
| `frame_journal` | `GUIJRNL` | `(0,0,3200,1732)` | 9s (`slice 96 120 98 93` at 1200×650, fill) | 1200×650 | Whole Journal view frame: braided knotwork, corner knots, rivets, brass hairline, slate well |
| `frame_map` | `GUIMAPAB` | `(40,4,2630,1728)` | 9s (`slice 48 109 49 121`) | 900×599 | Map view frame (twin braided/fluted pilasters + mosaic pills), Menu stone tablet |
| `frame_record` / `frame_spell` / `frame_inv` | `GUIREC08` / `GUISPL08` / `GUIINV08` | `(0,0,994,1732)` / `(0,0,994,1732)` / `(0,0,994,1700)` | 9s (`slice 110 26 34 28`) | 360×628 / 360×628 / 360×616 | Carved panel frames with walnut header, mosaic pill, dark well |
| `pip_frame_record` | `GUIREC08` right | `(1540,40,3160,1470)` | 9s | 900×795 | Record sub-tab ledger frame |
| `stone_slab` | `GACTN008` | `(20,26,1980,212)` | tile | 980×93 | Bottom bar stone, party strip background, dock background, banner background |
| `slate_well` | `GUIREC08` left well | `(79,314,920,1636)` | tile/cover | 421×661 | Dark mottled slate background for info cards, ledgers, detail sheets |
| `slate_log_well` | `GUWBTP38` log box | `(430,76,2688,928)` | cover | 1000×378 | Combat log well, hint wells |
| `wood_plaque` | `GUIREC08` left walnut plaque | `(79,78,921,238)` | stamp | 640×122 | Generic walnut title plaque |
| `wood_plaque_wide` | `GUIREC08` mid plaque | `(998,78,1527,238)` | stamp | 480×145 | Member name plaque, detail heads |
| `wood_plaque_jrnl` | `GUIJRNL` title plaque | `(915,74,1935,235)` | stamp | 640×101 | Journal title, view headers, strip logo plaque, active dock pill |
| `wood_plaque_map` | `GUIMAPAB` walnut banner | `(2655,68,3118,155)` | stamp | 463×87 | Area banner, sub-tab strip plaque |
| `wood_plaque_inv` | `GUIINV08` right header | `(2298,74,3116,186)` | stamp | 680×93 | Inventory panel headers |
| `mosaic_pill` | `GUIJRNL` | `(64,4,294,56)`, rounded-alpha r22 | stamp | 230×52 | Standalone teal/terracotta pill accents |
| `pill_strip` | `GUIJRNL` | `(62,0,2262,62)` | tile-x | 1473×41 | Mosaic pill beam on dock top, party strip trim, Spells top bar |
| `knotwork_band` | `GUIJRNL` | `(96,100,840,236)` | tile-x | 700×128 | Journal reader divider, ornamental rules |
| `knotwork_vertical` | `GUIJRNL` | `(12,90,84,434)` | tile-y | 48×230 | Vertical edge trim |
| `rivet_stud` | `GUIJRNL` | `(842,10,892,60)` | icon | 48×48 | Square nested dwarven rivet |
| `brass_corner` | `GUIJRNL` inner well corner | `(232,236,332,336)` | icon | 100×100 | Tarnished-brass inner hairline corner |
| `mosaic_medallion_a/b` | `GUWBTP38` | `(118,388,308,568)` / `(118,616,308,796)` | stamp | 190×180 | Shattered-mosaic carved medallions |
| `mosaic_spandrel` | `GCOMM008` middle spandrel | `(2295,140,2398,320)` | stamp | 103×180 | Tall mosaic inlay tile |
| `stone_medallion` | `GUIINV08` circular centre | `(1180,225,2020,1065)` | stamp | 420×420 | Carved circular medallion with blue orb socket (Party/Gear ornament) |
| `stoneopt_slab` | `STONEOPT` stone tablet | `(1960,290,3040,1520)` | cover | 540×615 | Menu tablet texture |
| `stoneopt_panel` | `STONEOPT` full | `(0,0,3200,1732)` | photo | 1200×650 | Menu dimmed backdrop |
| `gold_coins` | `GUWBTP38` coin box | `(2798,78,3175,250)` | stamp | 377×172 | Gold counter with real coin pile + dark value well |
| `world_globe` | `GUIMAPAB` | centre `(2890,1360)` r 111, circle mask | icon | 224×224 | World Map button anchored bottom-right of Map view |
| `pause_sage_orb` | `GCOMM008` sage | `(2840,0,3200,428)` | stamp | 360×428 | Pause/clock orb button on Map quick commands and Tactics log |
| `guardian_statue` | `GUIREC08` statuette | `(1580,1440,1900,1732)` | icon | 240×219 | Guardian shield statuette ornament |
| `stone_socket` | `GUIREC08` socket | `(1870,1455,2140,1725)` | icon | 210×210 | Circular carved stone socket |
| `map_toggle_socket` | `GUIMAPAB` | `(2656,208,2750,304)` | icon | 94×96 | Circular stone toggle socket with walnut knob |

### 3.2 Widgets: portrait bay, slots, buttons, dials

| Asset | Source | Box (4× px) | Role | Delivered | Use |
|---|---|---|---|---|---|
| `portrait_bay_cell` | `GACTN008` cell 1 | `(2012,0,2208,240)`, well transparent | stamp RGBA | 196×240 | Party strip portrait card frame; well = `(17,22)-(189,193)`, HP trough `y 205..227` |
| `portrait_bay_solid` | `GACTN008` cell 1 | `(2012,0,2208,240)` | stamp | 196×240 | Reference / other portrait bays |
| `slot_square` | `GUISPL08` square slot | `(1153,301,1303,451)` (well 130×130) | stamp | 150×150 | Backpack grid, equipment slot list, enemy crests, interactables |
| `slot_circle` | `GUISPL08` circle slot | `(988,293,1148,453)` (well ⌀140) | stamp | 160×160 | Quick-cast slots, spell detail icon, alternate ready slots |
| `stat_cell` | `GUIREC08` grid cell | `(1195,748,1365,918)` | 9s fill (`slice 46`, width 18) | 170×170 | 3-column × 6-row ability grid cells |
| `button_med` (`_focus`, `_down`) | `GBTNMED-001/000/002` | full frame (624×96) | 9s/background | 624×96 | Carved stone buttons (Cancel, search tabs, secondary actions) |
| `button_lrg` (`_focus`, `_down`) | `GBTNLRG-001/000/002` | full frame (1012×128) | background | 1012×128 | Primary buttons: Aim & Cast, Arm on TV, Equip, Save Settings, Map commands |
| `button_std` (`_focus`) | `GBTNSTD-001/000` | full frame (468×100) | background | 468×100 | Standard in-game button variant |
| `oval_tab` / `oval_tab_wide` | `GUIREC08` tab 1 / 2 | `(1737,89,2007,207)` / `(2065,89,2333,207)` | stamp | 270×118 / 268×118 | Party sub-tabs Combat/Skills/Feats/Effects; Journal filter tabs |
| `oval_lvl_1..9` | `GUISPL08` right strip | `x 2966..3128`, centres `(3047, 322/475/633/791/949/1101/1257/1410/1573)` ±48 | stamp | 162×96 | Nine pewter level buttons arranged horizontally with prepared count badges |

### 3.3 Sculpted navigation, action and status icons

| Asset group | Source resource | Box / frame | Role | Delivered | Notes |
|---|---|---|---|---|---|
| `nav_map`, `nav_party` (`nav_record`), `nav_gear` (`nav_inventory`), `nav_spells`, `nav_journal`, `nav_menu` | `GCOMM008` oval menu wheel + spandrels | map `(2400,195,2530,325)`; record `(2428,68,2536,186)`; inventory `(2552,62,2688,182)`; spells `(2690,74,2812,186)`; journal `(2540,240,2690,350)`; menu `(2670,215,2805,315)`; rounded r14 | icon | 106×118 … 150×110 | Real carved wheel icons: compass wand, record scroll, pouch+sword, spellbook tome, journal quill, options ring |
| `act_select_all`, `act_ai`, `act_rest` | `GCOMM008` | hand tile `(2310,12,2398,130)`; skull/bones `(2308,325,2398,420)`; closed-eye `(2835,20,2950,140)` | icon | 88×118 / 90×95 / 115×120 | Spandrel utility buttons |
| `combat_attack`, `combat_guard`, `combat_weapon`, `combat_spell`, `combat_item`, `combat_thief`, `combat_bard`, `combat_turn`, `combat_crown`, `combat_rest`, `combat_talk`, `combat_search`, `combat_blade`, `combat_axe`, `combat_bow` | `GUIBTACT-NNN` normal frame (0 mod 4) | indices 12, 0, 36, 40, 16, 24, 56, 88, 84, 8, 32, 48, 68, 96, 44 | icon | 120×120 | Carved action tiles for Tactics deck and dock Tactics icon |
| `cont_chest`, `cont_ground`, `cont_barrel`, `cont_body` | `CONTCHST`, `CONTGRND`, `CONTBARL`, `CONTBODY` `-000` | 324×296 | icon | 160×146 | Interactable cards (chest, ground pile, barrel, body) |
| `pin_00,01,03,04,05,06,07,09,11,15,16,19,21,22` | `MAPICONS-000..022` | 72×72 each | icon | 72×72 | Blue (portal/house/bridge/gate), green (paths/woods), red (hostiles/ships/tower), question/yellow arrow map pins; also enemy crests |
| `status_16,17,19,20,21,24,25,26,28,32,33,34,35,43,44` | `STATES2-NNN` | 48×52 RGBA | icon | 48×52 | Buff/debuff badges in party cards and Party → Effects |

### 3.4 Real data assets: portraits, items, spells, area map

| Asset group | Source | Box | Delivered | Notes |
|---|---|---|---|---|
| `party_gareth`, `party_aelira`, `party_cassian`, `party_kaelen`, `party_lorcan`, `party_vex` | `~/hd-exp/portraits/seedvr2/x4_pst/{2MHUM3,2FHUM1,2MAAS1,2MHAF1,2MELF1,2FTIF1}.png` (840×1320) | full frame | 210×330 WebP q86 | Classic six-member party: Human Fighter, Human Paladin, Aasimar Cleric, Half-Elf Ranger, Elf Wizard, Tiefling Rogue |
| `item_*` (21) | 4× item icons `128×128` RGBA from `~/hd-exp/ui/4x/<resref>-000.png`; resrefs verified against `dialog.tlk` / item resources: `ISWDSTD`, `ISWDL09`, `ISW1H02`, `ISW1H05`, `ISHLD01`, `ISHLD13`, `ISHLD16`, `IARMPM1`, `IARMLM1`, `IARMHM3`, `IHELM03`, `IBOOT01`, `ICLCK01`, `IRING01`, `IAMUL01`, `IPOTN01`, `IPOTN04`, `IPOTN07`, `IBOW01`, `ISCRL02`, `IBAGHOLD` | full 128×128 | 128×128 WebP q88 (alpha kept) | Longswords, shields, plate/leather/chain, helm, boots, cloak, ring, amulet, three potions, bow, scroll, bag |
| `spell_*` (27) | 4× spell icons `128×128` from `~/hd-exp/ui/4x/<resref>-000.png`; resrefs verified against `SPL` name strrefs in `dialog.tlk`: Wizard `SPWI112B/103B/114B/102B/116B/104B/105B/215B/213B/304B/305B/308B/312B/302A/501A`; Cleric `SPPR103B/101B/115B/109B/105B/102B/201B/208B/211B/313B/303B/301B` | full 128×128 | 128×128 WebP q88 | Magic Missile, Burning Hands, Shield, Mage Armor, Sleep, Charm Person, Color Spray, Web, Stinking Cloud, Fireball, Haste, Lightning Bolt, Slow, Dispel Magic, Animate Dead, Cure Light Wounds, Bless, Armor of Faith, Sanctuary, Entangle, Command, Aid, Hold Person, Silence, Prayer, Cleric Dispel/Animate Dead |
| `ar1000_map` | `~/hd-exp/areas/ar1000/out4x/AR1000.png` (12800×9216) | full frame → 1150×828 | 1150×828 WebP q85 | Real 4× HD Targos Docks map, lightly graded (contrast 1.06, saturation 1.05, radial vignette to 0.82) |

## 4. Canvas, shell and shared chrome (1920×1080 = 832×468 dp)

Odin 3 Portal facts: 7" 1920×1080 landscape, density 369 dpi = 2.3077×, 1 dp = 2.308 px; Android 15; full-screen WebView (P4b). Every layout below is specified in **px** for the 1920×1080 canvas with dp in parentheses where useful (px ÷ 2.3077 = dp).

### 4.1 Screen skeleton

| Region | px | dp | Contents |
|---|---|---|---|
| Prototype bar (review only, outside the handheld screen) | 56 | — | **Interactive 1:1** / **All-Views Gallery** / **Toggle Targeting Banner**; not part of the shipped Web App |
| Party strip (Map, Party, Gear, Spells, Tactics) | `y 0..126` | 54.6 | 6 carved portrait cards + right logo plaque + chips; on Journal/Menu the strip is hidden and content starts at `y 8` |
| Content area (strip views) | `top 132, bottom 118` → 830 px tall (content spans 1900 px with 16 px side margins) | 360 | View-specific layout |
| Content area (Journal/Menu) | `top 8, bottom 116` → 956 px | 414 | Full-frame views |
| Dock | `bottom 0..112` | 48.5 | 7 carved stone nav items, `stone_slab` + `pill_strip` top edge + inner shadow |
| Targeting banner | `top 132`, height 66 | 28.6 | Overlay strip, centred, `z-index 60` above content; visible only while `targeting.armed` |
| Toast | above dock (`bottom 126`), auto-dismiss | — | Command result text |

### 4.2 Persistent party strip

- Background: `stone_slab` tiled + dark gradient, bottom brass hairline and shadow.
- Each member card is 188×120 px (81×52 dp): the real `GACTN008` portrait bay drawn at 97×119 px (well 85×84.6, HP trough at `left 11.3, top 101.8, w 74.4, h 9.5`), real 4× portrait cropped head-and-shoulders (`object-fit: cover`, `object-position: 50% 8%`), HP fill in the real trough (emerald gradient normally, crimson below 35%, `m-hpnum` tabular numbers overlaid), then a 89 px info column: name (15.5 px Palatino), `Class · Lv 4` (10 px caps), `48 / 48 HP` tabular bold, `STATES2` badges 17×18 px.
- Active member: 2 px tarnished-gold frame (`#e2b65c`) + outer glow + inset gold wash; hover lifts 1 px. Tapping selects the member for every view (Map quick-cast, Party, Gear, Spells book, Tactics deck, map tokens).
- Right cluster: walnut logo plaque 252×70 px ("ICEWIND DALE II · Companion · Targos Docks") and two chip rows: `◆ Dusk · Light Snow −4°C`, `68% Explored`; `● HTTP 4 Hz`, `UDP 60 Hz pad`, `6/6 Party · 2 wounded`.
- States: `present: false` member renders a dim bay labelled `— missing —`; HP 0 renders `Down` chip; wounded (< 35%) crimson bar.

### 4.3 Bottom navigation dock

Seven items, 162×86 px each (70×37 dp; target well above 48 dp) with 58 px rounded real icon tile and 18 px serif label. Icons: Map = `nav_map` (compass wand), Party = `nav_party` (record scroll), Gear = `nav_gear` (pouch+sword), Spells = `nav_spells` (tome), Tactics = `combat_attack` (sword), Journal = `nav_journal` (quill scroll), Menu = `nav_menu` (options ring). Active item: 1 px gold border, gold wash, 18 px glow, label `#ffdf9a`. Dock is fixed; views never scroll it away.

### 4.4 Persistent targeting banner

- Shown on every view (except Menu) whenever the snapshot reports `targeting.armed` (and optimistically on tap until the server confirms).
- 66 px tall, min-width 820 px, centred at `top 132`: `stone_slab` + gradient background, 2 px `#e2b65c` border, outer gold glow, radius 9. Contains: 48 px real spell/item icon in a gold frame; kicker `TARGETING ARMED · SPELL`, name (21 px serif) and `Wizard 1 · Evocation`; centre prompt `Aim on TV — (A) Cast · (B) Cancel` with pad glyphs; real carved `Cancel` button (`button_med`, 44 px).
- Spells view makes room for the banner (`margin-top: 72px` on the book/level row, grid height `calc(100% − 178px)`) so it never covers the 9 level pills. On other views it overlays the top edge of the content panel as a transient strip; content below remains interactive.
- Tap Cancel → `POST /api/command {cmd:"target_cancel"}`; banner clears when the next snapshot reports `targeting: null` (optimistic hide + revert on error toast).

### 4.5 Typography, tokens and CSS assembly

- **Display serif:** `"Palatino Linotype", Palatino, "Book Antiqua", Georgia, serif` for plaques, names, headlines, buttons, journal prose (matches IWD2's carved stone/TLK look without external fonts).
- **UI/numerals:** `"Avenir Next", "Helvetica Neue", Arial, sans-serif` with `font-variant-numeric: tabular-nums` for HP, AC, BAB, saves, gold, damage, cast counts, telemetry.
- **Palette:** canvas slate `#0c0b09`; ivory text `#efe3c6` / `#f2e6c8`; muted parchment `#bda978`; gold `#e2b65c`; bright gold `#ffe9b0`; brass hairline `rgba(214,178,96,.42)`; HP emerald `#8de28f → #3d9644`; crimson `#c8452f` / fill `#ff7b5c → #b22f1c`; arcane blue `#7cc4ff`; healing green `#8be08d`; stone border `#4c412b`.
- **Materials:** every container is `slate_well` (cover) or `stone_slab` (tile) with inset top shadow (`inset 0 2px 14px #000`) and a 2 px `#4c412b` edge plus optional `brass` inner 1 px hairline; titles are real walnut plaque images (`background-size: 100% 100%`); 9-slice frames use `border-image` with `stretch`; buttons use the real `GBTN*` images stretched 100% 100%; lighting stays top-left-highlighted like IWD2's original art. No flat CSS-coloured boxes anywhere in the chrome.
- **Spacing:** side margin 16 px (7 dp), column gap 16 px, card gap 8–10 px, dock 112 px, target floor 48 dp = 111 px (largest actions 111–158 px), body text 16–18 px.
- **Touch:** no hover-only information anywhere; every selection is visible in a side panel, every tap target has visible carved bounds.

## 5. Per-view specification

Data in brackets exists on the P4a snapshot; **wanted** means designed for but not yet served.

### 5.1 Map — field hub (default view; DQ3 Map pattern)

```
[ strip 126 ]
[ left column 640 px ]                         [ map frame 1240 px (map well 1010×733) ]
  walnut plaque: Targos Docks · AR1000           real HD AR1000 Targos Docks map,
  slate info card 640×206:                       pan/zoom, portrait party tokens,
    Chapter: Prologue · Explored 68% bar         8 MAPICONS pins, bottom-left callout plaque,
    Gold box (gold_coins) 2,480 GP               top-left chips, +/−/Reset controls,
    Time & Weather: Dusk · Light Snow −4°C       bottom-right world_globe button
  quick commands 2×2 (232 px): Pause (sage orb),
    Select All, Party AI, Rest — real GCOMM008/button_lrg tiles
  quick-cast slate card (~264 px):
    selected member name · 3 circle slots (real 4× spell icons + counts, tap arms banner)
    3 quick-item buttons (real item icons, tap arms banner)
```

- Left column width 640 px (277 dp). Plaque 78 px; info card 206 px with a 2-column grid (info label 10 px caps, value 20 px serif; explored bar; `gold_coins` image 212×70 with value overlaid in the dark well); quick command 2×2 of 111 px tall `button_lrg` tiles (Pause uses `pause_sage_orb`, others `act_select_all/act_ai/act_rest`); quick-cast slate card with the selected member's first 3 castable spells in `slot_circle` 106 px (icon 76 px, count badge) and 3 quick-item buttons 196×64 (icon 40 px). Every spell/item tap arms the targeting banner.
- Map frame: `frame_map` as `border-image` with `border-width: 48px 109px 49px 121px` (twin braided/fluted pilasters kept 1:1); map viewport 1010×733 px (438×318 dp). Real `ar1000_map` background at `cover`, CSS transform scale `1 → 1.8` in 0.35 steps via `+` / `−` / `Reset` buttons (40 px tall). Party tokens: 6 circular portrait tokens 34 px (44 px active) on the long pier at measured percentages `(45.6,43.0)…(53.2,43.4)`, tapping a token selects that member. Pins are 38 px `MAPICONS` with 10.5 px caption; selected pin gets a gold ring. Pins used: Wicked Wench, Goblin Raiders, Salty Dog, Docks Gate, Long Pier, Western Snowdrifts, Harbour Watchtower, Uncharted Skiff. Calls: bottom-left 430 px slate+gold-brass callout plaque (kicker, serif title, 12.5 px description) updated on pin tap; globe button 124 px bottom-right toggles the World Map callout. Top-left chips: `AR1000 · Targos Docks`, `Party ×6`, `Hostiles ×3`.
- Data used: `area`, `explored`, `gold`, `party[].{name,x,y,hp,max_hp}`, `doors[]`, `containers[]`, `enemies[]`, `world_active`, `targeting`, `capabilities.targeting`, `spells[]` counts for quick-cast.
- **Wanted:** area overview bitmap + area pixel bounds/coordinate transform (`x,y` → image %), area display name/chapter/time/weather, marker friendly names, explored mask/percentage per area.

### 5.2 Party — character record (DQ3 Party + Diablo III Hero + GUIREC08)

```
[ strip 126 ]
[ left 690 px ]                    [ middle 540 px ]               [ right 638 px ]
  walnut name plaque 82 px           col head: Ability Scores        oval sub-tabs 88 px:
  portrait well 272×572:             carved 3-col × 6-row grid         Combat | Skills | Feats | Effects
    real 210×330 portrait 244×384      [STR|17|+3] … [CHA|12|+1]     dark slate ledger 732 px
    class/lv chips + STATES2 badges  combat slate card 165 px:
    active-effect mini list            Attack Bonus · Damage · Attacks/Rd · Speed
  identity 2×4 cards: Race, Class/Lv,
    Alignment, Deity, Speed, Initiative
  XP bar card, HP card, saves (Fort/Ref/Will)
  5 summary cards 156 px: AC 20 · BAB +4 ·
    Fort +7 · Reflex +4 · Will +3
```

- Left: `wood_plaque_wide` name plaque 690×82; 272 px portrait well (`slate brass`) with the 244×384 real portrait in the source 210×330 ratio, class/level chips and real `STATES2` badges, plus an active-effects mini list (badge + name); identity grid 2 cols × 4 rows (Race, Class & Level, Alignment, Deity, Speed, Initiative) redistributed with `space-between`; XP bar (7,600 / 10,000 XP), HP card (green bar, 24 px bold numbers) and three mini save cards; bottom row of five 156 px `sum-card`s: Armor Class 20, BAB +4, Fortitude +7, Reflex +4, Will +3 with source hints.
- Middle: header; grid of 6 rows × 3 columns (`[ability name + full name][score 31 px][modifier 15 px]`) using `stat_cell` as a `border-image` with 18 px borders so the carved square frame stretches cleanly; 92 px rows; below it the `Combat` slate card with Attack Bonus +9, Damage `1d8+5 + 1d6 cold`, Attacks/Rd `2 / round`, Speed `30 ft`.
- Right: four 150×76 px `oval_tab_wide` buttons over a center-lit strip; ledger (`slate brass`) scrolls with tab-specific content: Combat (base attack, Str, weapon enhancement, size → total; armor, shield, Dex, ring → AC; weapon damage/crit/attacks) · Skills (8 named skills) · Feats (6 named feats with one-line descriptions) · Effects (4 `STATES2` badges with name + duration).
- Selection is shared with the strip and map tokens; switching members updates all three columns. Data used: `party[]` identity/hp/xp/level; **wanted:** class, race, alignment, deity, abilities, AC, BAB, saves, combat stats, skills labels, feats, active effects (STATES2 indexes), portrait resref, XP next level.

### 5.3 Gear — inventory (Diablo III Gear + GUIINV08, zero hover tooltips)

```
[ strip 126 ]
[ left 516 px ]                     [ center 672 px ]                 [ right 680 px ]
  walnut "Equipped" plaque 64 px      walnut "Backpack · 15 of 16"      walnut detail head 72 px: item name + rarity chip
  12 slot rows 48 px: carved slot     filter chips 40 px:               slate+brass comparison sheet 750 px:
    + real 4× item icon + name +        All · Weapons · Armor · Potions ·   148 px real item icon in carved slot
    rarity dot (green/blue/gold)        Scrolls                             stat lines (label/value, tabular)
  encumbrance footer 112 px:         4×4 grid of 154×154 carved slots     compare box vs equipped item (green/red deltas)
    68/110 lb bar + gold_coins box     real icons 100 px + ×N stack       italic lore with brass left rule
                                       badges, rarity dot, gold sel ring   [Equip] [Arm on TV] (button_lrg / focus)
```

- Slots: Head, Neck, Armor, Main Hand, Off Hand, Ring I, Ring II, Cloak, Belt, Gloves, Boots, Quick Items. Empty rows still show the real carved `slot_square` socket and `— Empty slot —` at 62% opacity. Rarity dots: Common `#c9b991`, Uncommon `#6bd47c`, Rare `#5fb8ff`.
- Backpack: 4 columns × 4 rows of `slot_square` (background 100% 100%), item icon 100 px, stack badge bottom-right (`×4`), rarity dot top-left, selected slot 3 px gold ring + glow. Filter chips recompute the visible items; empty cells keep the carved socket grid.
- Detail sheet (permanent, never a popover): name + rarity chip; 148 px icon; stat rows (Damage, Enhancement, Bonus, Weight, Value, Slot/Type); `COMPARED WITH EQUIPPED · <item>` box with green gains and red losses; lore; two big buttons: `Equip` (stone) and `Arm on TV` (gold focus). Equip replaces the member's slot item and logs the change; a non-equippable selection shows a toast. `Arm on TV` arms a potion/scroll/weapon as the targeting banner item.
- Data used: `party[].inventory[{slot,resref,name,icon}]` and `capabilities.targeting`; **wanted:** item metadata (type, weight, value, stats, enhancement, rarity, description/TLK, comparison deltas, equippable slot, stack count), equip/use commands (P4c).

### 5.4 Spells — spellbook (GUISPL08 reimagined for touch)

```
[ strip 126 ]
[ top bar 96 px: book tabs (Wizard|Cleric|Innate) 3×136 px | 9 oval pewter level pills 102×62 over mosaic pill strip, prepared count badges ]
[ left 632 px ]                     [ middle 596 px ]                 [ right 640 px ]
  col head: Memorized & Ready         col head: Known Spells · n · Lv   walnut detail head: name + ARMED + Wizard 1
  3×3 grid of 152 px real circle      scrollable spell rows 96 px:       slate+brass spell sheet:
    and square recessed slots,          real GUISPL08 row chrome       158 px circle slot + 6 fact cards
    alternating per cell, real 4×       (gold sub-slot + dark row),      (School, Level, Range, Casting Time,
    spell icon 96 px + count badge      icon 66 px, name 20 px,         Save, Target)
    + name 14 px, gold sel ring         school/range/cast meta,       description (TLK) in serif prose
                                        target/save chip, ARMED chip   big gold [Aim & Cast on TV] button
```

- Top bar: book tabs `GBTNMED` buttons (active = `button_med_focus`); level pills are the 9 real `oval_lvl_1..9` images laid horizontally over a `pill_strip` beam. Pills with no prepared spells are dimmed and have no badge; pills with spells show `remaining/total` (e.g. `11/11`, `3/3`, `4/5`, `0/1`). Active pill is lifted 2 px and gold-glowing.
- Left: when a level has prepared spells, cells alternate `slot_circle` / `slot_square` in a checkerboard (7 level-1 wizard spells show as circle/square/…); each shows the real 4× spell icon, `castable/memorized` badge; selected gets gold drop-shadow; no spells → "No spells of this level are prepared." Ready grid scrolls if > 9.
- Middle: scrollable known-spell rows built from the real `GUISPL08` row chrome (`background-size 100% 100%`): 66 px spell icon inside the left gold sub-slot, name, school/range/casting time meta, right-side chips (`SELF`, `SAVE: WILL`, `NO SAVE`), and an `ARMED` gold chip when armed. Tapping a row selects it for the detail sheet.
- Right: detail header (name, `ARMED` chip when armed, `Wizard 1` chip); 158 px `slot_circle` with the spell icon; six fact cards; description text; prominent full-width `Aim & Cast on TV` (`button_lrg focus`, 62 px) — tap arms the targeting banner (`target_arm` on the server) and the banner appears at the top with the level row shifted below it; hint line explains (A) cast / (B) cancel.
- Book default follows the active member's class (Lorcan → Wizard, Aelira/Cassian → Cleric, martials/innate → Innate); selecting a member or switching book resets to level 1 and its first spell. Data used: `party[].spells[{list,level,resref,name,icon,memorized,castable}]`, `targeting`, `capabilities.targeting`; **wanted:** spell metadata (school, range, casting time, save, target, description TLK, `targeted` bool so passive spells show `Info` instead of `Aim`), book label mapping (0..7), prepared counts per level.

### 5.5 Tactics — combat & actions (DQ3 Battle + Fire Emblem Battle)

```
[ strip 126 ]
[ left 786 px ]                                     [ right 1098 px ]
  walnut head "Nearby Enemies · 3 hostiles" 56 px     walnut head "<member> — Actions · FIGHTER 4 · LIVE/PAUSED" 56 px
  3 crimson-framed enemy cards 134 px:                2 rows × 7 action tiles 148 px (attack, guard, QW1–4,
    real crest + name + kind/CR + HP bar              class ability; spell 1–3 with real icons + spell badge,
    + state word (Injured/Badly Wounded/Near Death)   item 1–3 with real potion/scroll icons, turn/talk)
    + distance + AC                                  combat log well (slate_log_well) 450 px:
  subhead "Doors & Interactables" 42 px                header "Combat Log · Round 4 · n entries",
  3 interactable cards 252 px:                         tabular turn numbers, coloured damage/heal/save/crit lines
    CONTCHST chest · Locked DC 22                    Sage Clock/Pause Orb button 206 px beside the log
    CONTGRND ground pile · Unsearched                 (pause_sage_orb image, "Pause Time"/"Resume Time")
    CONTBARL barrel · Intact
```

- Enemy cards: crimson gradient, 1 px `rgba(196,74,52,.7)` border, inner red glow; selected card gold-red ring; 86 px carved `slot_square` crest holding a red `MAPICONS` piece; name 22 px serif, `Ranged · CR 1 · Shortbow` sub, HP bar (12 px trough, crimson fill width = hp%), state + exact numbers, right side distance 22 px and AC. Tapping selects the target (feeds Attack/target confirmation on TV).
- Interactables: 3 cards with 104 px carved slot holding `cont_*` icons, name, status chip (`LOCKED · DC 22`, `UNSEARCHED`, `INTACT`), location sub; tap sends inspect-to-TV / toast.
- Action deck: 14 tiles in 2 rows of 7 (row 1: Attack, Guard, Quick Weapon 1–4, Class Ability; row 2: Quick Spell 1–3, Quick Item 1–3, Turn / Talk). Tiles use real 120 px `GUIBTACT` icons at 94 px, a small key number top-right, label bottom. Quick Spell tiles show the real spell icon 94 px with a 32 px `combat_spell` badge; Quick Item tiles show the real item icon with a `combat_item` badge. Tapping Attack/Guard/QW/Class appends a log line and shows an active tile outline + toast; tapping Quick Spell / Quick Item arms the targeting banner immediately.
- Live combat log: dark slate `slate_log_well` + brass hairline; lines prefixed with tabular turn `T4`; damage orange bold, healing green, saves blue, arcane purple, crit gold, system parchment; new lines prepend and scroll. Sage orb button (206×~340 px column) shows the real `pause_sage_orb` 190×226 and label; tap toggles pause (label swaps to `Resume Time`, button gets crimson ring, log line + toast `Game paused on TV`).
- Data used: `enemies[] {id,name,x,y,hp,max_hp}`, `doors[] {id,name,open,locked}`, `containers[] {id,name,kind}`, `party[].{inventory,spells,action}`, `targeting`, `capabilities`; **wanted:** enemy CR/kind/AC/distance/state word, combat log lines from the server (text + severity/turn), container/ground-pile friendly names and lock DC, `pause` command, quick-slot assignments, door open/lock interaction.

### 5.6 Journal (GUIJRNL reimagined)

```
[ full GUIJRNL frame 1900×956 (border 96 120 98 93, inner well 1687×762) ]
[ header 86 px: walnut "Journal" plaque 380 px | 5 oval filter tabs (All|Prologue|Ch 1|Quests|User Notes) | carved search field ]
[ master 500 px ]                         [ reader slate+brass ]
  scrollable entries 82 px rows:             chips: chapter · type · status
  title 19 px serif, chapter/date/author     title 32 px serif; date + author meta
  meta, status chip (Active/Complete/User)   knotwork band divider
  selected = gold border + glow              drop-cap serif prose paragraphs (18 px/1.62)
                                             brass note strip "Next step / Reward / Recommended"
```

- The whole `GUIJRNL` knotwork frame is the view chrome (`border-image` with `fill`), keeping corner knots, square nested rivets, braided bands, brass hairline and scrollbar assembly intact at 1:1 slice scale. Inner well is the dark mottled slate.
- Header: `wood_plaque_jrnl` title plaque; five 126×56 px `oval_tab` filter buttons over the mosaic strip; carved search field with magnifier glyph and gold focus ring (client-side filter over title + body + filters, debounced in production).
- Master list rows 82 px with gold selected border; status chips gold/green/blue; date/author metadata. Reader: kicker chips, 32 px serif title, meta line, tiled `knotwork_band` rule (26 px), 18 px/1.62 serif body with gold drop cap, dashed brass note strip.
- Data used: `journal[] {chapter,strref,time,type,character,text}`; **wanted:** chapter names (mapping from int), unread flag, entry ids; search is client-side.

### 5.7 Menu — connection & handheld settings (STONEOPT style)

```
[ STONEOPT full panel dimmed 0.62–0.78 backdrop ]
[ stone tablet 1640×812 (frame_map border-image 48 109 49 121, stoneopt_slab fill) ]
  walnut header "Connection & Handheld Settings · STONEOPT · COMPANION P4B"
  left column 620 px:                         right column:
    Game Host card: Host IP, Port, Pairing       TV HUD card: [switch] Hide TV HUD (Clean HUD)
      Token field + Paired chip                    like Eden Duo; toggles on tap
    Live Telemetry card: 3 badges with dots:     Handheld Display card: Odin 3 Portal 7" 1920×1080,
      HTTP /api/snapshot · 250 ms                  832×468 dp @ ~2.3×, touch ≥48 dp, Android 15
      UDP 60 Hz pad · 59.8 Hz / 0.4% loss          WebView shell (P4b), layout notes
      Targeting handoff · Armed/Idle             Asset Boundary card: zero game art, runtime decode
    Capabilities card rows: targeting enabled,      from player install, HD .HDM/.HDB preferred
      pad_udp enabled, writes none/read-only,     Pad Mapping card (2-col): A cast · B cancel ·
      snapshot 4 Hz                               START pause · L-STICK pan · LB/RB view · Y gear
  actions: [Save Settings] [Test Connection] ... ● Connected
```

- Real `STONEOPT` tablet shows behind at reduced brightness; the content sits on its own carved tablet made from `frame_map` + `stoneopt_slab`, so no form fields float on flat colour.
- Fields are carved dark wells (inset shadow, brass border) with Palatino values. Telemetry uses live-looking badges with glowing status dots; the Target handoff badge reflects `targeting.armed` (spell name when armed). Capabilities read from the snapshot: targeting and pad_udp enabled, writes none until P4c, snapshot 4 Hz. Toggle switch is a brass-knob stone socket; tapping toggles Clean HUD state and toasts. Save/Test buttons toast.
- **Wanted:** server version/build string, Clean HUD toggle command (or document it as shell/TV-side only), pairing QR in the P4b shell, reconnect action.

### 5.8 Dialog overlay (v2, deferred from the 7-view prototype)

- Trigger: snapshot `dialog_active` / a future `dialog` block while on the world screen. Presented as a carved-stone sheet occupying the content area above the dock (the party strip stays visible, dimmed 55%), using the `frame_journal` 9-slice border with a `slate_well` well; the TV keeps the dialog text and options; the handheld mirrors the conversation and gives large tap replies.
- Layout: left 42% speaker column: 4× speaker portrait (asset type wanted; fallback to the selected party portrait or a carved stone bust from `guardian_statue`), name plaque, scrollable line history (latest line highlighted, previous lines 15 px muted). Right 58%: reply options as `button_lrg`-style stone bars, 96–110 px tall, numbered `1..6` with pad glyph hints (`A` select, `Y` continue, `B` leave); long option text wraps to 2 lines; scroll for > 6. Footer bar: "TV shows the same options · tap to choose".
- Snapshot/API wanted: `dialog: {active, speaker:{name, portrait}, line, options:[{index, text, enabled}], history?}` plus a P4c command `dialog_option {index}`; until both exist the view is not rendered and Live/Map show the `Dialog active on TV` chip. This is the only overlay that takes the content area; it is not a modal over the dock.

## 6. Interaction rules and states

1. **Selection is shared.** Active member (`S.active`) drives strip highlight, Map tokens and quick-cast, Party sheet, Gear equipped list/backpack context, Spells book and default level, Tactics action deck and map tokens. Tapping a portrait on the strip or a token on the map switches everywhere; the sheet never opens a modal.
2. **Targeting arming.** Tap a spell slot, known-spell `Aim & Cast on TV`, Map/Tactics quick spell, or `Arm on TV`/quick item → optimistic `S.armed` + `POST /api/command {cmd:"target_arm", ...}`; banner shows immediately with icon/name; row/slot/tile shows `ARMED`/gold glow. Server snapshot drives the banner once acknowledged; failures revert and toast. `Cancel` sends `target_cancel`; banner persists across view switches until the snapshot says `targeting: null`.
3. **Zero hover tooltips.** Every list row has a permanent adjacent detail (Gear right sheet, Spells right sheet, Journal right reader, Party right ledger). Hover only brightens.
4. **Touch targets.** On the 1920×1080 canvas 48 dp = **111 px** (1 dp = 2.3077 px). The dock items (86 px tall, 162 px wide), portrait cards (120×188 px), spell slots (152 px), bag slots (≈154 px), enemy cards (134 px), action tiles (148 px), interactables (252 px) and the `btn-lrg` actions (62 px tall, 300+ px wide) all exceed 111 px in at least one dimension. Compact 44–48 px pills (banner Cancel, `btn-med`, level pills, filter chips) need an invisible 111 px hit padding in the shell; P4b adds an automated hit-area check for every interactive element instead of relying on the visible box.
5. **Zoom/pan on Map.** `+`/`−` step zoom, Reset returns to 1×; pinch zoom in the shell; transform scales tokens and pins with the map. Zoom persists across member changes but resets when area changes.
6. **Journal search** filters client-side; no server call; filter chips and search combine.
7. **Toasts** confirm commands in plain text; auto-dismiss ~2.2 s; `role="status"`; errors show server `message` + `code`.
8. **States:** live (4 Hz snapshot), menu screen (`world_active:false`), waiting (`ready:false`/`has_game:false`), replay (`replay:true` → 503), disconnected (dim 55% + "Reconnecting…" strip), targeting armed, command ok/refused/HTTP error, no capabilities (hide all arm affordances, show "Not armable here"), writes empty (P4c note), clean HUD on/off, paused/playing.

## 7. Server API gaps to build next

The P4a server serves `/api/snapshot`, `/api/asset?name=<resref>` (BAM cells) and `POST /api/command` `target_arm`/`target_cancel`. To make the real-asset views live, add in this order:

1. **UI Kit endpoint (new):** `GET /api/kit/manifest` → the slice manifest JSON (name, role, source resource, boxes, delivered size); `GET /api/kit/<name>.webp` → decoded, sliced, cached WebP bytes (`Content-Type: image/webp`, ETag, immutable cache); decode from the player's install, preferring `.HDM`/`.HDB` 4× overrides; 404 with fallback flag when resource absent. Prototype parity: the page can bootstrap from `/api/kit/manifest` instead of embedded data URIs.
2. **Portraits & metadata on snapshot:** per member `portrait` resref and `class, race, align, deity, level, xp, xp_next, abilities{str,dex,con,int,wis,cha}, ac, bab, saves{fort,ref,will}, combat{attack,damage,attacks,speed,crit}, feats[], skills[{name,value}], effects[{status2_index,name,rounds}]`. Without these Party/Spells fall back to the prototype's static sample or hide absent cards.
3. **Spell metadata:** per `spells[]`: `school, range, cast_time, save, target, description_strref|description, targeted: bool, book_label` (or label map for list 0..7), plus prepared totals per level; `targeted` lets passive spells show `Info` instead of `Aim`.
4. **Item metadata:** per inventory entry: `slot_label, type, weight, value, stats[], enhancement, rarity, description, equip_slot, stack, comparable` (or server-resolved compare deltas); needed by Gear detail and encumbrance.
5. **Area & map:** snapshot `area{name, chapter, time, weather, width, height, map_x_scale, map_y_scale}` and `/api/asset?type=area&resref=AR1000` returning the area overview image (HD pack when present); door/container friendly names; marker positions already exist.
6. **Tactics/combat:** enemy `kind, cr, ac, distance, state_word`; `log[] {turn, text, severity}` or a `/api/log?since=` delta; container `locked, dc, open`; `dialog` block + `dialog_option` command (v2); `pause`, `clean_hud`, `rest` commands (P4c or earlier read-only-safe ones).
7. **Menu:** `version` string; server-side pairing state already exists; `/api/kit` availability flag; telemetry (`http_hz`, `udp_rate`, `last_snapshot_ms`) so the badges are live rather than prototype constants.

## 8. P4b Android shell / WebView integration plan

1. **Shell responsibilities:** pair screen (URL + token or QR), store pair, launch full-screen landscape WebView pointing at `http://<host>:<port>/?t=<token>`, hide system/gesture bars (insets padding), lock landscape, map hardware Back to "return to Map/Live", forward the built-in pad as UDP 60 Hz (already the P4a pad transport) and expose haptic pulse hooks on targeting state change.
2. **Asset delivery:** prefer `GET /api/kit/<name>.webp` with HTTP disk cache (`Cache-Control: immutable` keyed by manifest hash) instead of the prototype's 2.5 MB inline data URIs; warm the cache with the manifest on first pair; keep the inline fallback bundle only for desktop preview. Budget: ≤ 3 MB initial kit transfer on LAN, ≤ 40 MB decoded texture memory; decode WebP on the GPU via CSS, no JS canvas.
3. **WebView settings:** hardware acceleration on, mixed content off (HTTP LAN or local proxy), `setSupportZoom(false)` (Map owns pinch), `domStorageEnabled`, no file access from file URLs, viewport meta `width=1920, initial-scale=1` mapped to device density or CSS transform fit like the prototype's Interactive 1:1 mode. System font stack only; no downloaded fonts.
4. **Canvas scaling:** the design is authored at 1920×1080 with a scale-to-fit wrapper (the prototype scales to the viewport while keeping the 16:9 canvas). In the shell the WebView fills the 1920×1080 panel 1:1; use `devicePixelRatio` guard so hit areas stay ≥ 48 dp.
5. **Pad mapping overlay:** the pad is the TV's controller; the shell only adds optional shortcuts listed in Menu (A cast armed, B cancel, START pause, L-stick pan, LB/RB switch view, Y gear) implemented as WebView JS bridge messages, never intercepting when no companion action applies.
6. **Lifecycle:** reconnect/backoff on network loss; store last good snapshot + kit cache for instant paint; pause polling when backgrounded; 60 Hz pad untouched by WebView jank (separate UDP thread).
7. **P4b acceptance checklist:** all 7 views + banner + gallery parity at 1920×1080; 111 px hit-target test; no clipped text at 1× devicePixelRatio; kit served from cache under 300 ms cold; pad latency unchanged (< 5 ms added); clean HUD toggle works end-to-end with the TV.

## 9. Phasing

| Phase | What ships | Where |
|---|---|---|
| **Done — P4a** | Snapshot poll 4 Hz, `/api/asset` BAM icons, `target_arm`/`target_cancel` targeting handoff, UDP pad transport | `platform/companion.cpp`, `platform/companion_pad.*` |
| **Design + verified prototype (this doc)** | Slice manifest, 170-asset kit, real-asset HTML prototype, 7 views + banner + gallery, screenshots; text-only design here | scratch `companion-kit/`, `companion-views-mockup.html` |
| **Next server slice** | `/api/kit/manifest` + `/api/kit/<name>.webp` (HD `.HDM/.HDB` preference, cache), snapshot extensions for Party/Spells/Gear/Map (portraits, metadata, area map), log delta | `platform/companion.cpp`, `src/CompanionSources.cpp` |
| **P4b shell** | Android WebView shell, pairing, full-screen landscape, kit HTTP cache, back/pad bridge, clean HUD wiring | `iwd2r-companion-android` |
| **P4c writes** | Equip/use/drink, memorize, dialog_option, pause/rest, clean_hud; capability-gated buttons already laid out | server + page |
| **Deferred v2** | Dialog overlay (spec §5.8), party log in Journal, map notes, portrait orientation, desktop layout | server + page |

## 10. Risks and open questions

1. **HD pack absent.** Without `.HDM`/`.HDB` the kit falls back to 1× decoded assets; visual quality drops but layout is unchanged. Should the server generate Lanczos ×2–×4 on the fly for missing 4× assets or ship the 1× with CSS image-rendering? **Recommendation: on-the-fly Lanczos ×2 with a manifest `scale` flag, cached.**
2. **Source resource naming differences** between the HD pack (4× picture sets) and the 1× BIFF could introduce off-by-one frame indices. Manifest `source.picture`/`frame` indices must be verified against the HD pack container at runtime.
3. **Portrait/map asset licensing.** Runtime decoding keeps the legal boundary clean, but `AR1000` area map decoding depends on the HD pack or area-map pipeline; the 1× game overview map is the fallback. Document that no art leaves the player's own machine except to their own handheld on LAN.
4. **Touch-size correction for compact pills.** 46–62 px pills are below the 111 px (48 dp) floor on a raw 1920×1080 canvas; wrap them with 111 px hit padding or raise heights in the shell. Confirm on hardware that palm rejection and WebView hit slop behave.
5. **Text length.** TLK descriptions, journal entries and item lore can be long; all panels are scrollable (`overflow-y: auto`) with stable headers; localization of UI labels is out of scope for v1 (English strings in the prototype).
6. **Performance of data-URI CSS variables.** 2.5 MB inline HTML loads instantly on desktop; on the handheld prefer `/api/kit` + cache. Verify WebView memory with 170 decoded WebP assets (~60–90 MB).
7. **Mockup location.** The prototype and kit remain in orchestrator scratch, not committed. If the owner wants them in-tree they should go under a docs-adjacent artifact folder excluded from the release APK; repo docs stay text only.
8. **Clean HUD ownership.** Toggling the TV HUD belongs on the TV/server; the Menu switch is currently a prototype state. Confirm command semantics in P4c.
