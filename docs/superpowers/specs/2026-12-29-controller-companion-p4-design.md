# iwd2r companion P4: writes, UDP gamepad, touch-to-TV targeting and the Android shell

Date: 2026-12-29. Covers the P4 bullet of issue #384 and answers its questions 2, 5 and 6 ("they can wait with it", thierbig 2026-12-28). Grounded in the P1–P3b code on `controller/p3b`: P1 local pad (`controller/p1`, PR #388), P2 overlays/menu focus/Clean HUD, P3 read-only companion server and P3b inventory, journal, spellbook and PNG assets.

## 1. Where P4 starts from

P1–P3b already own the three seams P4 builds on, so none of P4 needs a new engine hook:

- **Input.** `platform/window.cpp` polls `GetCursorPos` / `GetAsyncKeyState` and publishes the pad's virtual cursor and synthetic keys after the replay and script checks. `platform/gamepad.h` has one normalized `PadState` and one pure `Mapper::Update(PadState, dt, World)`. `platform/gamepad.cpp::Pump` is called from `platform::window::PumpEvents` on the main thread, and `platform::gamepad::StepTest` is the test seam.
- **Reads.** `src/ControllerSources.cpp` and `src/CompanionSources.cpp` read the party, area, doors, enemies, inventory, spells and journal under `CGameObjectArray::THREAD_1` shares and `CInfGame::BeginListManipulation`, with the active-screen and hidden-target rules. `platform/companion.{h,cpp}` / `platform/companion_net.{h,cpp}` serve the embedded Web App, `/api/snapshot` and `/api/asset` on 127.0.0.1 with a per-run 32-hex token (`TokenMatches` is constant-time).
- **Writes.** There are none yet. The companion is GET/HEAD only (`HandleHttpRequest` answers 405 otherwise), and `CInfGame`/`CGameSprite` have no caller outside the engine's own screens and scripts.

The gaps P4 fills: a command path into the engine (section 3), a second input source for `PadState` (section 4), an arm/cast bridge for the engine's targeting state (section 5), and the handheld app plus a LAN bind for the P3 server (section 6).

## 2. Decision summary

| # | Question | Recommendation | Status |
|---|---|---|---|
| 5 | Companion writes while `CScreenWorld` is active: thin executor or extract screen orchestration? | **Thin executor** over public `CInfGame`/`CGameSprite` methods, under a new `EnginePause` (copied from `AIThreadPause`), writes disabled while `inventory`, `spellbook` or `map` is the active engine. No `0xADDR` function touched, no evidence files. | **Open for thierbig** |
| 2 | Dependency and pairing for the server/UDP link | **Zero new dependencies.** Hand-written binary UDP in `platform/` beside the existing HTTP server; per-run token in a handshake, random session id in packets. **No Monocypher wrap in v1** (not worth it for pad input on a LAN). | **Open for thierbig** |
| 6 | Android shell location and `adb forward` WebSocket gamepad fallback | **Separate repo**, like `iwd2r-hd-pack`, Kotlin + WebView. **LAN UDP only in v1**; no WebSocket gamepad over `adb forward` (the existing loopback HTTP already works through `adb forward` for the Web App). | **Open for thierbig** |

Everything stays opt-in and off by default. No build option, no new dependency, no recovered-function or layout change, nothing in the replay mode.

## 3. Companion writes and the executor (question 5)

### 3.1 The two options

**A. Thin executor.** New `src/CompanionCommands.cpp` exposes one `Execute(const Command&, Response&)` called on the main thread from `platform::companion::Pump` under `EnginePause`. Each command calls the same public engine methods the screen calls (`CInfGame::SwapItemPersonal`, `SwapItemPersonalInventory`, `SwapItemGround`, `CheckIfPlayerInPortraitSlotCanUseItem`, `CMessageAddAction`, `CMessageSpriteEquipment`, `CGameSprite::AddKnownSpell`/`RemoveKnownSpell`/`AddDomainSpell`/`RemoveDomainSpell`, `CheckIfUsedUp`, `CheckQuickLists`, `CGameAreaNotes::AddANote`/`DeleteANote`), rebuilds only the small glue the screen did around them, and holds no screen fields. While `inventory`, `spellbook` or `map` is the active engine, commands in that domain are refused with `screen_busy`.

**B. Extract the screen orchestration into shared helpers.** Move the non-UI halves of `CScreenInventory::DrinkPotion`/`CopySpell`/`IdentifyWithScroll`/`IdentifyWithSpell`, the equip arm of `CScreenInventory::OnLButtonDown` and `CScreenSpellbook::MemorizeSpell`/`UnmemorizeSpell` into new helpers, then have both the screen and the executor call the helper.

| | A. Thin executor | B. Shared helpers |
|---|---|---|
| `0xADDR` / evidence cost | **None.** New code in new files; no decompiled body edited, no evidence file. | Every edited decompiled function (`0x62B0B0` CopySpell, `0x62B7D0` DrinkPotion, `0x62AE70`/`0x62B450` identifies, `0x66C790`/`0x66CAF0` spellbook, the inventory click switches) needs an evidence file and a parity check; the refactor is larger than the feature. |
| Coupling | Executor duplicates the ~10-line glue around each call. If the screens change, a rule that lives in the screen (not the engine) could drift; the rule checks themselves stay in the engine, so the drift is error messages and UI bookkeeping only. | Single copy of the glue; no drift. |
| Risk to existing behavior | Low. Screens untouched; any executor bug is a wrong companion reply, not a broken click. | Medium. Moving code out of UI classes changes stack frames, `this` captures (`m_nSelectedCharacter`, `m_nRequesterButtonId`, `field_148C` display cache) and is exactly the kind of reorder that trips an oracle or replay diff of a click path. |
| Coverage | Covers all commands that mutate through public engine methods, including ground/container (`SwapItemGround`). Does not cover anything that only exists as a screen-local sequence with no engine method. | Same coverage, at 5–10× the diff. |
| Future | If a rule is later found only in a screen, the fix is either a new public engine-time helper or accepting option B for that one domain. | The right end state once evidence tooling makes `0xADDR` edits cheap; not for P4. |

**Recommendation: A.** The rule checks the proposal cares about — class/race/alignment, `IsItemExclusive`, cursed bit `0x10`, non-movable bit `0x4`, quick-item usability in `SwapItemPersonal` (`src/CInfGame.cpp:14497`), item usability in `CheckIfPlayerInPortraitSlotCanUseItem` (`src/CInfGame.cpp:15335`), spell-list validation in `AddKnownSpell`/`RemoveKnownSpell` — live in `CInfGame`/`CGameSprite`, not in the screens. Extracting screen code buys no rule parity and buys evidence work.

**Open for thierbig (question 5):** thin executor with writes off while inventory/spellbook/map is the active engine, as above. If you prefer option B, P4c waits for it and the executor becomes a thin wrapper over the helpers.

### 3.2 Pause and thread seam

New `EnginePause` in `src/CompanionCommands.cpp`, copied from `AIThreadPause` (`src/StateDumpSources.cpp:470-489`):

- save `CChitin::m_bAIStale`, clear it, `SleepEx(2, FALSE)`, then spin `SleepEx(1, FALSE)` while `m_bInAsynchronousUpdate` is set; restore on destruction.
- The constructor clears `m_bAIStale` once; a destructor restores the saved value so a nested/previous state is not lost.
- Why the pause is needed even though reads use shares: the public mutators take `THREAD_ASYNCH` shares themselves and enqueue `CMessage*` for the AI thread. With `m_bInAsynchronousUpdate == FALSE` no AI update is mid-flight, so no `THREAD_ASYNCH` share is outstanding and the message queue cannot be drained underneath the command. Reads stay under `THREAD_1` shares as P1/P3 do.
- Scope: one command, applied on the main thread inside `platform::companion::Pump` (called from `platform::window::PumpEvents`), after the snapshot refresh, at most one command per pump. The pause covers the check-and-apply only; the HTTP reply is written by the server thread afterwards. No lock is held across a frame, and no command runs while `platform::replay::Active()`.

### 3.3 Command transport

`POST /api/command` (token in `X-Companion-Token`, or `?t=` from the Web App; no token in a body log). Body is JSON in `platform/companion.cpp`'s style:

```json
{"seq": 42, "cmd": "equip", "args": {"member": 0, "from_slot": 23, "to_slot": 6}}
```

Reply `{"ok": true, "seq": 42}` or `{"ok": false, "seq": 42, "code": "error_code", "message": "<TLK text>"}`. Ordering: the server thread only enqueues; the main thread answers on the next pump (≤ one frame). `seq` is the client's; duplicates of the last `seq` return the cached reply, so a retried request after a dropped reply does not swap twice. Status codes: 405 non-POST, 401 bad token, 409 `screen_busy` / `not_world` / `not_ready`, 400 bad command, 503 replay, 200 otherwise (command-level engine refusal is 200 with `ok:false` and the TLK message, as a failed click is not an HTTP error).

### 3.4 First write slice

First slice is the six commands with complete public-method coverage and existing engine rules. Every command addresses things by stable ids/slots from the snapshot (`member` portrait index, `slot` 0..50, `list`/`level`/`resref`), never by screen pixel.

| Command | Engine calls | Validation (engine's own) | Notes |
|---|---|---|---|
| `equip` / `unequip` | Take the `CItem*` from `member`'s `m_equipment.m_items[from_slot]`; `CInfGame::SwapItemPersonal(member, to_slot, item, errorCode, 0xFFFF, FALSE)`; place the returned old item with a second `SwapItemPersonal` back to a valid slot, or `SwapItemPersonalInventory(member, oldItem, backpack_slot, errorCode, …)`. For container/ground use `SwapItemGround(containerId, slot, item, errorCode, count, FALSE)`. | All checks inside `SwapItemPersonal`: alignment/race/class `IsUsableByAlignment`, not-usable-by bits, minimum level, exclusivity, cursed `0x10` and non-movable `0x4`; `errorCode` is the TLK strref the inventory screen shows. | One atomic take+place under one `EnginePause`; the executor never keeps the transient `CItem*` past the call. Cursed items refuse the unequip; non-movable items refuse drop. |
| `use_item` / `drink` | `CheckIfPlayerInPortraitSlotCanUseItem(member, item, &error, TRUE)`; then `CMessageAddAction(CAIAction::USEITEM, …)` with `m_specificID = slot`, addressed to `member`'s sprite id, exactly `CScreenInventory::DrinkPotion` (`src/CScreenInventory.cpp:3112`). | Usability check above; items limited to potion types 9/71 as the screen does. | The action runs on the AI thread through the normal queue; the snapshot shows the result (HP, uses, item gone). |
| `copy_spell` | Scroll (`itemType 11`) with a `CGAMEEFFECT_LEARNSPELL` ability in ability 1: decrement usage count, `CGameSprite::CheckIfUsedUp(slot, 0)`, update quick lists via `CheckQuickLists`, queue `CMessageSpriteEquipment`. Mirrors `CScreenInventory::CopySpell` (`2994`). | Scroll must be of the right type and carry the learn-spell effect; `CheckIfUsedUp` removes the last charge; the learn effect itself validates wizard class/level/spell level in the engine. | Rejects when no learn-spell effect; response message is the engine's. |
| `identify` | Scroll path of `IdentifyWithScroll` (`2923`): find `SPWI110Z` in the member's inventory, decrement charge, `CheckIfUsedUp`, set the identified flag the screen sets (`m_flags |= 0x1` on the item), queue `CMessageSpriteEquipment`. | Item must be identified-able by the screen's own requester check (`IsErrorButtonClickable` equivalent: scroll present and target item unidentified); no scroll → engine error. | `IdentifyWithSpell` (Oghma innate/Oghma SPWI110 slot accounting) is deferred to a later slice; it mutates spell-list counts in three branches and deserves its own tests. |
| `memorize` / `unmemorize` | `CGameSprite::AddKnownSpell(class, level, resRef, 1,0,0)` or `AddDomainSpell(level, resRef, 1,0,0)`; `RemoveKnownSpell`/`RemoveDomainSpell`. Recompute remaining slots (`GetRemainingSpellSlots` logic) from the sprite's own lists instead of reading the spellbook's `field_1488` cache. | `AddKnownSpell` refuses unknown resrefs/classes; the screen's slot limit (`GetRemainingSpellSlots() > 0`) is recomputed from `m_spells` / `m_domainSpells`, not trusted from the UI cache; returns false when full. | No screen display cache to update; the snapshot re-reads the spell lists. Domain vs class list comes from the snapshot's `list` field. |
| `map_note_add` / `map_note_delete` | `CGameAreaNotes::Add(area, x, y, text, flags, strRef)` and `DeleteANote(id)` on the visible area's notes (`CGameArea::m_cGameAreaNotes`). | Note grid bounds and `IsANoteThere` as `Add`/`AddANote` check; delete returns false for an unknown id. | Snapshot must expose note ids and text (P4c extends the read side); hidden targets don't apply — notes are the player's own. |

Explicitly **not** first-slice: `open_door`/`close_door`. Opening a door runs scripts, traps, bashes and `CAIAction` group logic; a direct flag write (`m_dwFlags |= 0x1`) would bypass all of it. If the handheld must open a door, route it through the P1 path — inject a left click on the door's screen point with the virtual cursor, so `CGameDoor::OnActionButton` decides — not through a write command. Add it only if the pad cone cannot already do it (it can).

Also deferred: dialogue choices (screens own them and they are far more UI-bound), stores, item pickup from the ground beyond `SwapItemGround` in the slice, rest/formation/party reorder.

### 3.5 What the executor may not touch

No `CScreenInventory::m_pTempItem`, no `m_nSelectedCharacter`/`field_510`, no `m_nGroundPile`, no `CUIManager` invalidation, no error popups, no `CScreenSpellbook::field_148C`/`field_51C/520/524`, no `CScreenMap` control instance. Errors go back in the command reply as `FetchText(strRef)`; the TV screen is not disturbed.

### 3.6 Tests

- Pure: command JSON parse/encode, sequence replay of duplicates, token check, screen-busy gating, path/type validation, the Web App's write buttons are disabled unless capabilities advertise the command.
- Engine (`tests/engine_world.h`, no game data committed): cursed item cannot be unequipped; item unusable by class/race returns the engine error string and leaves inventory unchanged; swap to backpack and back; scroll consumes a charge and disappears at zero; learn-spell adds the spell to the correct list/level; memorize/unmemorize counts change and refuse a full class list; note add/delete round-trips; ground pickup through `SwapItemGround`; all commands refused with `screen_busy` when the inventory screen is the active engine; nothing runs in replay mode.
- Existing replay scenarios and `tools/gates.sh --base first` stay green; no `0xADDR` diff means no new evidence files.

## 4. UDP gamepad transport (questions 2 and 6)

### 4.1 One pad path

The Android handheld's built-in pad is just another source of `PadState`. In `platform/gamepad.cpp`, `Pump` today calls `PollSdl(&pad)` and `Step(pad, connected, dt, false, World())`. P4 adds `platform/companion_pad.{h,cpp}` exposing `bool PollUdpPad(PadState*, bool* connected)`. `Pump` takes the SDL pad when connected; otherwise, when a UDP pad is paired and fresh, the UDP pad. Both go through the same `Normalize` deadzones (sticks 0.25, triggers 0.20) and the same `Mapper` — so `Controller=on` plus a paired UDP pad is exactly the local-pad path, no second mapper, no second overlay producer, no second Clean HUD or menu-focus code. Pointer ownership, synthetic key fresh-bit handling and drive-mode targeting stay P1's.

Wire axes are `int16` sticks -32768..32767 and `uint16` triggers 0..32767, ran through `Normalize` on the receiver, so a true SDL pad and a UDP pad with the same raw values produce identical `PadState` and identical `Output` (tested).

UDP pad is enabled by `[Program Options] Companion=on` and `Companion Pad=on` (default `off`; port `Companion Pad Port`, default 48621). Off, or in the replay mode, nothing binds and nothing is polled. Turning the pad off or losing it mid-hold does what an unplugged SDL pad does (drive mode drops, Clean HUD restores if the pad hid it).

### 4.2 Wire format

Little-endian, fixed-size, no variable encoding. Header 8 bytes on every packet:

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic `IWDP` (`0x50445749` little-endian on the wire: `I W D P`) |
| 4 | 1 | version = 1 |
| 5 | 1 | type: 1 = `STATE` (pad→PC), 2 = `HAPTIC` (PC→pad), 3 = `HELLO` (pad→PC), 4 = `HELLO_ACK` (PC→pad) |
| 6 | 2 | reserved, zero |

`HELLO` (type 3, 40 bytes): header, 4-byte client nonce, 32-byte ASCII token (the P3 hex token). `HELLO_ACK` (type 4, 16 bytes): header, nonce, 8-byte random session id assigned by the PC. The token is never sent again.

`STATE` (type 1, 32 bytes): header, `uint64 session` (8), `uint16 seq` (2), `uint32 buttons` (4), `int16 lx, ly, rx, ry` (8), `uint16 lt, rt` (4), `uint16 pad`, `uint16 reserved` (4). Buttons bitmask, one bit per `PadState` bool, bit 0 = A, 1 = B, 2 = X, 3 = Y, 4 = LB, 5 = RB, 6 = Back, 7 = Start, 8 = LS, 9 = RS, 10 = D-pad up, 11 = down, 12 = left, 13 = right, 14 = left back paddle (`paddle_left`), 15 = right back paddle (`paddle_right`), 16..31 zero. A client that is not paired sends nothing; the PC drops any `STATE` whose session is not the current one.

`HAPTIC` (type 2, 12 bytes): header, `uint16 ack_seq`, `uint8 motor_left` (0..255), `uint8 motor_right`, `uint16 duration_ms`, `uint16 reserved`. Best effort, no retransmit, no ack; the PC sends only on events that already have a haptic concept in the pad path (future P4 overlay/edge? none in P1–P3 today), so v1 ships the packet type and a zero-rate sender, and the Android side decodes it when a trigger exists. No new game state: a haptic hint is presentation only.

### 4.3 Loss, jitter, pairing and ports

State is a **level snapshot**, not events: every packet carries the whole `PadState`, sent at 60 Hz from Android's `Choreographer`. Receiver rules:

- newest `seq` wins (16-bit wrapping comparison); older/duplicate packets are dropped silently, so a reordered packet never rewinds a stick or replays a button.
- no retransmission and no congestion control; a lost packet is replaced 16.7 ms later. A lost press is only a problem if the press is shorter than 33 ms, which the `Mapper`'s tap latch already handles at the local path's frame rate; the sender serializes every button edge at the next tick.
- timeout: no `STATE` for 250 ms marks the pad disconnected (same transition as unplugging the SDL pad); three missed keepalive intervals; the sender also sends a state packet at 4 Hz when idle so the PC keeps liveness without jitter.
- jitter is absorbed because the receiver samples the last received state once per `Pump`, not once per packet: a burst of packets in one frame collapses to the newest, like SDL's axis events.
- NAT/roaming: the PC replies to the source address of the newest `STATE`/`HELLO`; no static client address is configured.

Port: HTTP stays on TCP `Companion Port` 48620; UDP pad listens on `Companion Pad Port` 48621 (same server process, separate UDP socket in the existing `platform/companion_net.cpp` style — separate TU because `platform/win32_api.h`'s GameSpy shim declares socket headers for the platform layer). Bind address: loopback by default; `Companion Bind=lan` (recommended name and default `loopback`) binds the LAN interface and prints the LAN IPv4 in the stderr URL (`iwd2r: companion: http://<lan-ip>:48620/?t=<token>`). The token is printed once; a per-run token already regenerates at start (`GenerateToken`). Pairing flow: user types/scans the URL or `host:port` + token on the phone; the app sends `HELLO` on UDP 48621 and verifies the token by a `GET /api/snapshot?t=`; `HELLO_ACK` returns the session. Discovery by UDP broadcast can be added later (`Discovery=on`, announce type 5, no token, 2 s interval); v1 is manual host entry with the last pair remembered.

### 4.4 LAN UDP vs `adb forward` loopback WebSocket

| | LAN UDP | `adb forward` + loopback WebSocket |
|---|---|---|
| Latency | ~1–5 ms on Wi-Fi; one datagram per frame | USB adb adds a tunnel process and per-packet hop; comparable or worse jitter |
| Setup | needs the desktop and phone on the same LAN, firewall/UDP port open | needs USB cable + `adb` on the PC, `adb forward tcp:48620 tcp:48620` |
| Implementation | one UDP socket + small codec, ~250 LOC, extends `companion_net.cpp` | a WebSocket server (upgrade handshake, framing, masking, ping) in `platform/`, ~300 LOC, plus client JS/native bridge on Android; duplicates the state format over a second transport |
| Diagnostics | packet loss is visible to the phone's own UI | adb must stay running; sleep kills the forward |
| Web App reachability | LAN HTTP (or `adb forward` for HTTP at debug time, no code) | same as LAN path for HTTP |

**Recommendation: LAN UDP only in v1.** The Web App's HTTP already works through `adb forward` for debugging because it is plain loopback HTTP (`net::ListenLoopback`); no code is needed for that. A WebSocket gamepad transport is a second transport, a second server protocol and a second client for one niche case. Add it only if the maintainer wants USB-only play on networks that block UDP; then it is a `pad_transport=ws` path that still produces `PadState`.

### 4.5 Monocypher wrap

**Not worth it in v1.** The link carries button and stick state only; spoofing it needs LAN access and the token; an attacker who can send UDP on the LAN can also reach the HTTP server on the same token-less LAN if `Companion Bind=lan` (which is why the token is in every HTTP request too). A hand-rolled AEAD on top adds key exchange, replay-window and nonce work for no game-state threat. If it is wanted later, add an optional `Companion Pad Crypto=on` mode to the same codec rather than changing the packet shape. `[Program Options]` key only, no build option, no dependency added to the default path.

**Open for thierbig (question 2):** hand-written zero-dependency HTTP/UDP with token pairing; no Monocypher wrap in v1. **Open for thierbig (question 6):** LAN UDP in v1, no `adb forward` WebSocket pad.

### 4.6 Tests

- Codec pure tests: encode/decode round-trip for every packet type; bad magic/version/type/length dropped; all 14 button bits; axis extremes and zero; `Normalize` applied on receive; sequence wrap, duplicate, reorder and timeout; session mismatch dropped; `HELLO` token compare uses `TokenMatches`.
- UDP loopback test in `tests/test_companion.cpp` (or a new `test_companion_pad.cpp`) against an ephemeral port: send states, receive them through `PollUdpPad`, feed `StepTest` and compare with a local SDL-fed `Mapper` for the same raw inputs.
- Engine/data test: a UDP pad acts only while the world screen is active, never in replay, and a timeout restores Clean HUD the same way unplugging does.

## 5. Touch-to-TV targeting handoff

### 5.1 What the engine's real targeting state is

There is no separate "targeting mode" object; the state is two fields the input path already reads:

- `CGameSprite::m_currentUseButton` (`CButtonData m_abilityId`: `m_itemType` 2 item / 3 spell / 4 force-spell / 5, `m_res` resref, `m_nClass`, `field_1D`, `field_1E`, `m_itemNum`, `m_abilityNum`, `m_targetType`),
- `CInfGame::m_nState` — 0 normal, **1 = aiming at a point** (`UseMagicOnGround`), **2 = aiming at an object** (`UseMagicOnObject`), plus `SetIconIndex(20)` and `m_iconResRef = ""` for the cast cursor.

These are set by `CGameSprite::ReadyCursor`, `ReadySpell(SHORT buttonNum, INT nType, BOOLEAN firstCall)` (`0x718CE0`), `ReadySpell(CString)` (`0x719180`), `ReadyItem` and `ReadyOffInternalList`. The click consumers already branch on them: `CGameArea::OnLButtonDown` calls `UseMagicOnGround(pt)` when `m_nState == 1`; `CGameSprite::OnActionButton`, `CGameDoor::OnActionButton` and `CGameContainer::OnActionButton` call `UseMagicOnObject(id)` when the cursor icon is 20. `CScreenWorld::OnKeyDown(VK_ESCAPE)` (`src/CScreenWorld.cpp:1357`) cancels: `m_nState = 0`, `m_nSelectedButton = 100`, `UpdateState()`, `m_tempCursor = 4`. Because P1's synthetic A is a left click at the virtual cursor and B is a right click/Escape, the cast and cancel paths are the engine's own.

### 5.2 Handoff protocol and state machine

The handheld taps a spell in the snapshot's spellbook list or an item in the inventory and sends `{"cmd": "target_arm", "args": {"member": 0, "kind": "spell"|"item", "list": 5, "level": 2, "resref": "SPWI110", "slot": 24}}` (or the corresponding quickbar button). The PC arms the TV; no click on the handheld is ever forwarded as a raw click.

States (receiver, on the PC main thread):

```
Idle --target_arm--> Armed --first pad stick / A press--> Aiming --A--> Cast (engine click) --> Idle
                        |                                     |--B / Esc, screen change, member dead--> Cancelled --> Idle
                        |--screen != world / already m_nState != 0--> rejected (409)
                        |--no targeted ability (targetType 5 passive / 6)--> rejected
```

- **Arm:** under `EnginePause`, on the world screen with `m_nState == 0`: resolve the caster (`member` portrait id, must be party and alive), resolve the ability from the snapshot's spell/item list (`resref` must be known to the caster, or the item in `slot`); for a quickbar spell call `ReadySpell(buttonNum, 2|4|6, TRUE)` (which clears nothing, sets `m_currentUseButton`, and runs `ReadyCursor()`); for a spell not on the quickbar build `CButtonData` from the spell's best `SPELL_ABILITY` (same selection `ReadySpell(CString)` does) and call `ReadyOffInternalList(buttonData, TRUE)` / the item equivalent `ReadyItem`. `ReadyCursor()` turns `m_targetType` 1/3 into `m_nState = 2`, 4 into `m_nState = 1`, 5/6 into state 0 and a rejection. Record the armed {member, kind, resref, slot} so the snapshot can report it. The arm is presentation + input state only; the engine does not start casting yet.
- **Aim (TV):** with `m_nState != 0`, the P1 `Mapper` keeps its tactical/drive behaviour: left stick moves the virtual cursor (drive mode cone can highlight an interactable, and for object-target spells the cone's target is already under the cursor), right stick pans; A left-clicks the cursor, which reaches `CGameArea`/`CGameSprite`/`CGameDoor`/`CGameContainer` and runs `UseMagicOnGround`/`UseMagicOnObject`; B right-clicks/Escapes, cancelling through `CScreenWorld`.
- **Observe:** the snapshot reports `targeting: {"armed": bool, "member": n, "name": "...", "icon": "SPWI110C", "target_type": 1|3|4, "state": 0|1|2}` and the armed targets (below), so the phone can show "aim on TV: A casts, B cancels".
- **Exit:** a cast, cancel, a screen change off `world`, death/removal of the caster, or a new `target_arm` clears/overwrites the armed record. No timer — the state stays until one of those, like the TV's own cursor.

### 5.3 What the snapshot needs to show

P3/P3b already has party inventory/spells and world `enemies`/`doors`. P4a adds, while `world_active` and not replay:

- top-level `targeting` as above (null/false when idle), so the Web App can render the armed banner and cancel button;
- `capabilities`: `{"writes": ["equip", ...], "targeting": true, "pad_udp": true}` so one Web App build works against P3-only and P4 servers;
- ids on `doors` (`id`, script name, open, locked) and on `enemies` (already has `id`) plus `containers`/ground piles if the aiming UI lists them (name, id, `kind`, explored-filtered only), and for a spell that targets a creature the enemy list is already there. The hidden-target filter is unchanged: unfound secret doors, unseen/dead sprites, unexplored tiles, type-0/off triggers stay out — an aiming overlay must not reveal them either.
- `m_nState` changes are sampled at the same 250 ms pump; the Web App reacts to `targeting.armed` and a `state` change; latency is one snapshot interval, fine for a banner, not for cast feedback.

### 5.4 Safety and tests

- Tests (pure): arm state machine (arm/aim/cancel/cast/timeout-less exit), rejection on non-world / `m_nState != 0` / non-targeted ability, snapshot JSON of `targeting` and `capabilities`.
- Engine tests (`tests/engine_world.h`): arm `SPWI110` on the world screen sets `m_nState` and icon 20; synthetic A on a ground point consumes the prepared slot through the same `UseMagicOnGround` path as a scripted click (compare state dump/snapshot before/after); synthetic B restores `m_nState == 0`, selected button 100; a menu open cancels; replay refuses; nothing in the engine's recovered functions changes.

## 6. Android shell

### 6.1 Separate repository

Like `iwd2r-hd-pack`, the Android shell lives in its own repository, e.g. `iwd2r-companion-android` (name open). The iwd2r tree ships the P4a server pieces and the Web App only; no Kotlin/Gradle in-tree, no Android SDK dependency in CMake, no new CI job for the core repo beyond the existing one. The shell ships no game assets and no Web App copy — it loads the TV's embedded Web App, so the UI has one source.

### 6.2 Shape: one activity, Kotlin + WebView

- One `MainActivity` (Kotlin, minSdk 26, target current SDK) with a pair view (host/port/token or QR scan; token validated by `GET /api/snapshot?t=`; last pair remembered) and a fullscreen WebView. `WebSettings`: JavaScript on, DOM storage off or scoped, `usesCleartextTraffic` allowed via a network-security config limited to the LAN (or plain `cleartextTrafficPermitted` for this local-only app), no external URLs loaded, back button consumed while a modal is open.
- The WebView loads `http://<host>:48620/?t=<token>`. The Web App is P3's page plus P4a's targeting/write UI, same origin, so `POST /api/command` and `fetch` need no CORS.
- The pad is **native Kotlin**, not WebView JS: a `PadTransport` thread sends UDP `STATE` packets to `<host>:48621` at 60 Hz (Choreographer or a 16 ms scheduler) built from the activity's key/motion events, and receives `HELLO_ACK`/`HAPTIC`. WebView handles touch only.
- Haptics: `HAPTIC` replies drive `VibratorManager`/`Vibrator` (amplitude/`vibrate` with duration and amplitude on supported devices); none is sent by v1 software yet, so the receiver is a stub that compiles and can be unit-tested.

### 6.3 Activity-level input mapping

`dispatchKeyEvent`:
- `KEYCODE_BUTTON_A/B/X/Y` → bits 0..3 (also `KEYCODE_BUTTON_1..4` as aliases on some handhelds, verified on the AYN Odin/Thor),
- `KEYCODE_BUTTON_L1/R1` → 4/5, `KEYCODE_BUTTON_THUMBL/THUMBR` → 8/9,
- `KEYCODE_BUTTON_START` → 7, `KEYCODE_BACK` → 6 (when the WebView has no modal to close),
- `KEYCODE_DPAD_UP/DOWN/LEFT/RIGHT` → 10..13.

`dispatchGenericMotionEvent`:
- `AXIS_X`/`AXIS_Y` (left stick), `AXIS_Z`/`AXIS_RZ` (right stick, or `AXIS_RX`/`AXIS_RY` on some pads — accept either, prefer the first non-zero) → int16 -32768..32767,
- `AXIS_LTRIGGER`/`AXIS_BRAKE` and `AXIS_RTRIGGER`/`AXIS_GAS` → the proposal's normalisation: both pairs are 0..1 (or -1..1 on older pads), clamp to 0..1 and scale to uint16 0..32767,
- `AXIS_HAT_X`/`AXIS_HAT_Y` → D-pad bits,
- any event with `source & SOURCE_GAMEPAD` and `action == ACTION_MOVE` updates a `PadState` snapshot; key down/up mutates the same snapshot. The sender sends the snapshot regardless of whether the value changed.

Unit-testable pure Kotlin mapper: `KeyEvent/MotionEvent` → `PadState` values (axis names normalisation, trigger mapping, hat to bits, unknown codes ignored) and `PadState` → 32-byte packet. Instrumented/emulator test with a fake UDP receiver in the Kotlin repo; manual acceptance on an AYN Odin Portal and Thor against a desktop game.

### 6.4 Pairing and discovery

Manual entry of the URL/QR code printed by the PC (`iwd2r: companion: http://<ip>:48620/?t=<token>`); the app stores host, port, token and derives UDP port 48621. `adb forward tcp:48620 tcp:48620` remains a debugging convenience for the Web App only. Optional UDP broadcast discovery is a later increment; v1 is manual + remembered host, matching "Pairing: a random token printed on stderr" from P3.

### 6.5 P4a / P4b / P4c split

| Phase | What | Where | Verification |
|---|---|---|---|
| **P4a** Server-side: UDP pad + LAN bind + targeting handoff + snapshot extensions | `platform/companion_net.{h,cpp}` UDP socket, `platform/companion_pad.{h,cpp}` codec/PollUdpPad, `Companion Bind`/`Companion Pad`/`Companion Pad Port` keys, `platform/gamepad.cpp` second source into `PadState`, `src/CompanionTargeting.cpp` arm/cancel and reader, snapshot `targeting`/`capabilities`/door ids, Web App banner | iwd2r repo, new branch off `controller/p3b` (or current main once P3b merges) | Pure codec/pad tests; UDP loopback test; `StepTest` parity; engine targeting tests in `tests/engine_world.h`; replay untouched; gates green; manual desktop browser against the embedded app |
| **P4b** Android shell | Separate repo: Kotlin activity, pair screen, WebView loading the P4a Web App, `dispatchKeyEvent`/`dispatchGenericMotionEvent` → PadState → UDP 60 Hz, haptics stub | `iwd2r-companion-android` | Kotlin unit tests for event→PadState and encoding; fake-UDP instrumentation; manual on AYN Odin/Thor against desktop |
| **P4c** Writes | `src/CompanionCommands.cpp` executor + `EnginePause`, `POST /api/command`, command list from 3.4, screen-busy gating, write buttons in Web App | iwd2r repo, after P4a | Engine tests per command (cursed item, class/race refusal, scroll consume, memorise/unmemorise counts, note add/delete, ground pickup), duplicate-seq test, screen-busy/replay tests, gates |

Order: P4a first, P4b can start once P4a's packet layout and `/api/snapshot` fields are frozen, P4c last because it has the most engine surface and the one open maintainer question.

## 7. Safety and parity invariants P4 keeps

These restate the P1–P3 rules and bind P4:

- **Replay untouched.** In `platform::replay::Active()` nothing P4 start: the server answers 503, the UDP pad does not bind or poll, `Pump` returns before reading or writing, the command queue is not drained. The input hook order stays replay → script → gamepad; replay and script state come first.
- **No recovered-function changes.** No `// 0xADDR` body edited; new code goes in new files (`src/CompanionCommands.cpp`, `src/CompanionTargeting.cpp`, `platform/companion_pad.{h,cpp}`) or new free functions beside the existing read-side registrations, as P1/P3 do. Calling `CGameSprite::ReadySpell`/`ReadyCursor`/`ReadyItem`/`ReadyOffInternalList` and `CInfGame::SwapItemPersonal` etc. is calling existing public methods, not reimplementing them.
- **No new members in packed classes.** No field added to `CInfGame`, `CGameSprite`, `CScreenWorld`, `CInfGame`'s `#pragma pack(2)` layout, no `static_assert`/offsetof changes.
- **Threads.** Reads on the main thread under THREAD_1 shares and `BeginListManipulation`; writes on the main thread inside `Pump` under `EnginePause` (`m_bAIStale` cleared, wait for `m_bInAsynchronousUpdate == FALSE`), one command per pause, restoring `m_bAIStale` on exit. The server thread only exchanges JSON and never touches engine objects.
- **Active-screen checks.** Writes disabled while `inventory`, `spellbook` or `map` is the active engine (`screen_busy`); drive mode and targeting only while `CScreenWorld` is active; area lists/dialog read only on the world screen, party/inventory/spellbook/journal always.
- **Hidden targets.** The gamepad cone and the targeting/target snapshot use the same filters: unfound secret doors (`0x80` without `0x100`), dead or unseen sprites (`m_hitPoints <= 0 || !m_canBeSeen`), unexplored tiles, type-0 and switched-off triggers (`m_triggerType == 0`, `flags & 0x100`). Companion writes never expose or act on a hidden target.
- **Pointer ownership and key fresh bit.** The UDP pad is only a `PadState` source: the P1 `Mapper` decides pointer ownership (last device to move owns it, real mouse takes it back) and emits synthetic keys through the existing `VirtualKeyState` fresh-bit store (0x8000 down + one-shot 0x0001 consumed on read). No second key or cursor provider.
- **No game assets committed.** Icons/mosaics remain decoded at runtime from the player's own data through `CVidCell` FX + `platform/png` and cached under `$IWD2R_HOME/companion-cache` (or platform equivalents); the Android repo has no game art, only its own launcher icon and Kotlin/Gradle files; the Web App references `/api/asset` only. No new third-party dependency; no new build option.
- **Housekeeping.** New INI keys documented in `docs/running.md` and one line in `docs/deviations.md` per phase; `docs/MAP.md` regenerated if the file list changes (`tools/gen_map.py --check`); `tools/gates.sh --base first` green; no evidence files because no `0xADDR` diff.

## 8. Open for thierbig

1. **Question 5 — writes:** thin executor over public `CInfGame`/`CGameSprite` methods under `EnginePause`, writes refused while the inventory/spellbook/map screen is the active engine, or the shared-helper extraction that touches `0xADDR` code and needs evidence per function. **Recommendation: thin executor.**
2. **Question 2 — dependency / pairing:** zero-dependency hand-written HTTP + UDP in `platform/` (~250 LOC UDP on top of P3), per-run token + session id pairing, no Monocypher wrap in v1 (left as an optional INI-gated mode later). **Recommendation: as stated.**
3. **Question 6 — Android shell / transports:** separate repo for the Kotlin/WebView shell; LAN UDP only in v1 for the pad, no `adb forward` loopback WebSocket gamepad (`adb forward` stays a debugging path for the HTTP Web App). **Recommendation: separate repo, LAN UDP only.**

Not in this doc: a schedule for P4; P3/P2 PRs are still open and P4 branches stack on `controller/p3b` until they merge.
