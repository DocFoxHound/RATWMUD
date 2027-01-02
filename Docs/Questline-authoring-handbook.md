# Questline & Opening Tutorial Authoring Handbook

**Applies to:** All opening starting quests (`origins/*`), bridge quests, faction main campaigns (`factions/camp-*.json`), and faction sidequests in *Run Against the World* (Ridgemere 3).  
**Gold-Standard Benchmark:** Sump Thief Opening (*Out of the Sump*) → Bridge (*Find Pip* & *The Knucklebones Reckoning*) → Main Campaign (*The Velvet Noose*, Acts I–IV + 3 Sidequests) in [`Core/RatwGameTutorials.cpp`](../Core/RatwGameTutorials.cpp), [`Core/RatwGameSumpCampaign.cpp`](../Core/RatwGameSumpCampaign.cpp), [`Data/Storylines/ridgemere3/origins/sump-thief.json`](../Data/Storylines/ridgemere3/origins/sump-thief.json), and [`Data/Storylines/ridgemere3/factions/camp-sump-syndicate.json`](../Data/Storylines/ridgemere3/factions/camp-sump-syndicate.json).

---

## 0. The Quality Bar (What "Done" Actually Means)

**"Working without crashes" is NOT done.** Every future starting questline and main faction campaign must match or exceed the craft, atmosphere, reactivity, and polish of *Out of the Sump → Find Pip → The Velvet Noose*.

### Rejected Bare-Minimum vs. Required Gold Standard

| Dimension | Rejected (Never Ship This) | Required Gold Standard (The Velvet Noose Bar) |
|---|---|---|
| **Opening pacing** | Wall of intro text; immediately drops player into combat or open map | Slow fade-in with ambient weather/audio; companion walks into frame; space-by-space progression with breathing room |
| **Teaching mechanics** | Paragraph explaining how to equip/sneak/smell/listen/fight | Real interactive props (loot crate without auto-equip), guided UI spotlights, live party invite, real patrol demonstrating scent trails & bouncing soundwaves around walls |
| **Dialogue presentation** | Scrolling chat lines or generic stock NPC responses | Full-size expressive portrait popup (`step == 20`), mid-speech expression shifts (`/surprise ... /satisfied ...`), `noPortrait` narration beats, distinct character voices, 1–3 punchy sentences per beat |
| **Player agency & memory** | Cosmetic choices that immediately reconverge and are forgotten | **4–6 meaningful choices** across Acts I–III (moral, tactical, regional) persisted in `q->choices` and visibly paid off by name, ally behavior, or leverage in later acts, sidequests, and the finale |
| **Emotional arc** | Generic "do errands for boss → get coin" loop | Personal hook in Part A, personal stakes/loss/vow in Part B (Bridge), moral tension in Act III, and an Act IV finale that emotionally echoes the opening (e.g., toasting Pip) |
| **Climax staging** | Crowded public tavern where random players/NPCs walk through the scene | **2–3 private party-shared instanced interiors** (`cloneIndoorInstance`) with fade transitions, positional audio/soundwave cues (`doorKnock`, `doorRattle`), smooth facing, and clean return to the live hall |
| **Combat encounters** | Disorienting teleport arenas, solo stat-checks, or enemies fleeing mid-fight | **2–3 grounded scripted combats** on the exact spot of confrontation, with live faction allies on side 0, aggressive `inst_*` foes on side 1, zero Watch assault warrants, and injury-free auto-retry |
| **POI & world integration** | Generic POI popup fires over quest beat; broken coordinates; locked night doors | Quest POIs trigger bespoke portrait/narration scenes (suppressing generic popups), every landmark/door tile is verified walkable in `ridgemere3`, dynamic World Map markers guide every step, civic halls stay open 24/7 |
| **Dual-server parity** | Works only on Postgres `story_runner.py` or only on browser `--world-export` | Native C++ campaign engine + synchronized Story Maker JSON (`camp-*.json` & `origins/*.json`) with zero duplicate journal entries on either runtime |

### The 7 Non-Negotiable Quality Quotas (Per Faction Arc)
Before declaring any questline feature-complete, verify it hits **all seven**:
1. **Personal Hook & Callback Loop:** Part A establishes a personal stake or companion → Part B escalates it personally → Act IV finale directly remembers and honors it.
2. **Zero Dry Journal-Only Beats:** Every main quest beat (talking to a key NPC or searching a quest POI) opens a crafted portrait or atmospheric narration scene — never a lone `"Objective complete"` system line.
3. **4–6 Persistent Consequential Choices:** Stored in `q->choices`, with at least one **regional/structural branch** (like choosing an outlying town in Act I→II), one **moral/mercy branch** (like Orla Rainworth), one **method branch** (like Dagny Ropeley), and **Act III leverage choices** that directly alter Act IV scenes.
4. **2–3 Private Instanced Set-Pieces:** Party-shared (`groupKey = party ? party->id : playerId`), framed with fades, audio cues, and physical character staging.
5. **2–3 Ally-Backed Grounded Combats:** Real turn-based fights where named faction characters fight beside the player, foes never flee or trigger Watch warrants, and defeats auto-retry cleanly without permanent injuries.
6. **3 Distinct Faction Sidequests:** Unlocked cleanly alongside the campaign without hijacking main-story NPCs, covering 3 distinct gameplay pillars (stealth/investigation, social/moral callback to main-quest choices, and combat/challenge) with their own title/coin/item rewards.
7. **Full Three-Gate Verification Passed:** Pre-code DB audit + independent adversarial critique (`research` subagent) + live automated playthrough (blind playtest for Opening; full WebSocket E2E playthrough for Bridge + Acts I–IV + all 3 Sidequests).

---

## 1. The Three-Part Questline Architecture

Every starting origin and its associated faction campaign follows a **three-part arc** so the player moves seamlessly from character creation into a living, personal storyline without ever hitting a wall of text or an empty journal:

```
┌──────────────────────────────┐     ┌──────────────────────────────┐     ┌────────────────────────────────────┐
│  PART A: Opening Tutorial    │ ──▶ │  PART B: Bridge / Hook Quest │ ──▶ │  PART C: 4-Act Faction Campaign    │
│  (Private Instanced Intro)   │     │  (Open-World Personal Stake) │     │  + 3 Faction Sidequests            │
│                              │     │                              │     │                                    │
│  • Teaches core mechanics    │     │  • Immediate aftermath of    │     │  • Act I: Local footing & choices  │
│    interactively (no text    │     │    the opening               │     │  • Act II: Regional expansion      │
│    walls)                    │     │  • Grounded in live world    │     │  • Act III: Moral turn & dossier   │
│  • Establishes companion &   │     │    (healers, World Map, POI  │     │  • Act IV: Ambush, private climax, │
│    inciting crisis           │     │    exploration)              │     │    celebration & lasting title     │
│  • Skippable -> lands right  │     │  • Ends in a private climax  │     │  • Choices in Act I–III pay off    │
│    at start of Part B with   │     │    that hands directly into  │     │    in later acts & sidequests      │
│    starting gear equipped    │     │    Faction Act I             │     │                                    │
└──────────────────────────────┘     └──────────────────────────────┘     └────────────────────────────────────┘
```

### Part A: Opening Tutorial Rules by Wolf Tier
- **Normal Wolves:** Teach core survival & social gameplay organically through action:
  1. Slow atmospheric fade-in + companion walk-up (give the player 1–2s to orient while zoomed in).
  2. Looting a real world container (crate/chest) — **never auto-equip**; walk the player through `Character → Equipment & Loadout` with UI spotlights.
  3. Party formation (right-click companion → invite to party so party color & sneaking visibility `[W]` are learned naturally).
  4. Stealth & senses (**Sneak**, **Smell**, **Listen**) demonstrated on a single moving patrol so the player sees scent trails and soundwave fragments bounce around walls before acting.
  5. Guided combat (facing instruction, End Turn highlight, camera centered on player, enemies spawned where they actually stood in the world).
  6. Dramatic escalation / set-piece transition into the open world (title card fade-out → slow audio/visual wake-up on the live map).
- **Gifted & Quickened (Warden / Maverick) Wolves:** Skip basic movement/inventory hand-holding; focus the opening instance on that tier's **unique Gift mechanics, sensing, custody/evasion, or Warden mandate**, then bridge straight into their faction's Act I.
- **Skip Option Parity (Mandatory):** Checking `skipTutorial: true` during character creation must grant the exact starting kit **and immediately grant Part B (the Bridge Quest)** so the player never spawns into an empty journal.

### Part B: The Bridge Quest
- Connects the emotional fallout of Part A to the faction's real headquarters and leadership.
- Teaches **open-world navigation** cleanly: highlights the **Journal**, then **World Map** (static map that does not jerk with player movement), then a real service building (e.g., an instanced healer clinic with free healing & scripted dialogue), then an open-world area search using a soft World Map marker, culminating in a **private party-shared instanced showdown** that hands straight into Act I.

### Part C: Four-Act Faction Campaign + 3 Sidequests
- **Act I (Local Footing):** 3–5 grounded city/town beats introducing the faction's cast, establishing 2–3 **recorded player choices** (e.g., mercy vs. pressure, bribe vs. blackmail vs. frame), and ending with a promotion + meaningful branch choice (e.g., picking which outlying town to expand into).
- **Act II (Regional Expansion):** Takes the player into **their chosen town** (never hardcode one town if the player chose another!), pairs them with a faction lieutenant as a **live combat ally**, has them deal with the exact local contact by name, and closes with a **private instanced power-shift scene**.
- **Act III (Dirty Work & Investigation):** Raises the moral stakes (forcing the player to confront the true cost of their faction's entanglement), mixes dialogue scenes with open-world POI investigation in any order, and lets the player gather **choice-dependent leverage** for the climax.
- **Act IV (The Reckoning & Climax):**
  - **4.1 Set-piece Ambush:** Earlier choices pay off directly (informant warnings, Watch allies/reluctant helpers, customized pre-fight banter) before an ally-backed outdoor brawl.
  - **4.2 Private Instanced Confrontation:** Every piece of Act III leverage is called back on screen as the antagonist breaks.
  - **4.3 Private Instanced Finale:** Celebratory closing toast that remembers the player's origin/Bridge quest (e.g., toasting Pip for Street Thieves), awards a permanent **StoryTitle**, signature item, and copper, and sets `story.state = "completed"`.
- **3 Faction Sidequests:** Unlocked naturally after Act I (or gated after overlapping Act I NPCs so they never hijack main-story dialogue), showcasing different pillars (stealth/thievery, social/moral callback, arena/combat).

---

## 2. Non-Negotiable Rulebook

### A. Lore, World & Canon
1. **Wolves only:** Never use `"dog"`, `"dogs"`, `"hound"`, `"finger"`, `"hands"`, `"old man"`, or human idioms. Use *wolf*, *pup*, *paws*, *claws*, *muzzle*, *coat*, *old wolf*.
2. **Deities:** Only **"the Bright One"** (benevolent) and **"the Dark One"** (malevolent). Never `"god"`, `"gods"`, `"godsend"`, `"hell"`, `"heaven"`, or `"damn"`.
3. **Technology & era:** No tin roofs, modern plastics, or anachronistic materials. Ridgemere uses cedar shingles, slate, limestone, lime-plaster, wrought iron, tallow, beeswax, and oil lanterns.
4. **The Four Noble Houses' Industries (Canonical):**
   - **House Greatly:** Stoneworks, lime-plaster, quarrying, and all construction.
   - **House Fell:** Iron, smelting, and forging/blacksmithing.
   - **House Grayrock:** Farms, orchards, wine, spirits, and preserves.
   - **House Timberland:** The Wharf, shipping, and shipbuilding.
5. **Strict Sex & Pronoun Accuracy:** Every resident is strictly male or female, and pronouns (`he/him`, `she/her`) must match `live.npcs` / `residents.jsonl`. **Never guess sex from a name** (e.g., *Dagny Ropeley*, *Corra Slagmore*, *Dagny Rustcot*, *Orla Rainworth*, *Karin Ashgate*, *Kestrel Cinderpaw*, and *Maren Sunfield* are all **female**). Always pass explicit `forceSex` when spawning transient/instanced NPCs (`sumpWolfLook(..., "male")` / `"female"`).

### B. Dialogue, Portraits & Scene Craft
1. **Popup portrait cutscenes for all key beats:** Use `tutorialShowCutscene` (`TutorialInstance` `step == 20` for campaign scenes) so the speaker appears with a full-size expressive portrait, expression transitions, and choice buttons—never bury story dialogue in scrolling chat spam.
2. **Expression tags:** Prefix emotional shifts with `/surprise`, `/satisfied`, `/concern`, `/amused`, `/stern`, `/normal`, `/doubt`, `/happy`, `/anxious`, `/alert`, `/fear`, `/anger`, `/indignant`, `/scared`, `/desperation`, `/cruel`, `/sad`. Never force an unnecessary reset to `/normal` between consecutive beats of the same speaker.
3. **Narration vs. Speech:** Pure atmospheric/scene-setting beats use `noPortrait: true` and empty speaker name; character beats pass the real entity ID so the client renders that exact wolf's live appearance.
4. **No walls of text:** Keep each dialogue beat to 1–3 punchy sentences. Let choices punctuate pacing every 1–3 beats.
5. **Context-accurate player choices:** Never write a player option that assumes an NPC knows facts they couldn't know (e.g., an uninformed healer doesn't know who `"us"` is).
6. **Atmospherics & pacing:** Use smooth fade transitions (`tutorialTriggerFade`) on private instance entry/exit, audio cues (`doorKnock`, `doorRattle`, ambient weather) with positional soundwave origin (`soundX`, `soundY`), and subtle movement locks during brief walk-ins. Never silently teleport the player mid-scene without a fade or clear beat.

### C. World Geography & UX Invariants
1. **Real map grounding:** Every outdoor instance should clone a real slice of Ridgemere 3 (`w_ridgemere_*`), and every indoor showdown should clone the real building interior (`world_.cloneIndoorInstance`).
2. **Verify every landmark & door against the DB:** Before coding a single quest hook, verify:
   - The POI exists in `world.landmarks` and sits on a walkable/reachable tile (not deep water, inside a wall, on the wrong pier, or trapped behind an impassable fence).
   - If a landmark sits on a table tile (like `poi_hq_old_stones` on tile `(15, 7)` in `r2_the_records_office`), players must be able to stand beside it within `6.5` tiles to inspect/search.
   - Building exterior doors match their interior door wall/side (south exterior door enters on the south interior door).
3. **Dynamic World Map Markers:** Always update `q->steps[0].marker` (`cellId`, `label`, `x`, `y`, `radius`) after every single objective completes. Use a broad `radius` (`35–75`) for "search this area" steps and a tight `radius` (`10–15`) for specific NPCs or buildings.
4. **Unlock campaign halls 24/7:** Every civic or faction building required by the campaign must be exempt from overnight door locks in `Core/RatwWorld.cpp` so players playing at night are never soft-locked outside a quest door.

---

## 3. Technical Implementation Blueprint (Dual-Runtime + Story Maker Parity)

*Run Against the World* deploys in two modes:
- **Browser Preview (`--world-export`):** Runs `ratw_server` standalone with **no** `story_runner.py`.
- **Hosted Postgres Worlds (`--database`):** Runs `ratw_server` alongside `story_runner.py`.

To ensure **identical, AAA-quality scripted scenes on both** while keeping every quest replicable in Story Maker:

### Step 1: Author Both the Native C++ Module and the Story Maker JSON
1. **Native Engine:** Add `Core/RatwGame<Faction>Campaign.cpp` (register in `CMakeLists.txt` under `ratw_core`) and declare hooks in `Core/RatwGame.h`:
   - `start<Faction>CampaignAct(Connection* c, const std::string& playerId, int act, bool announce)`
   - `try<Faction>CampaignTalk(Connection* c, const std::string& playerId, const std::string& npcId)`
   - `on<Faction>CampaignPoi(Connection* c, const std::string& playerId, const std::string& action, const std::string& poiId)` (returns `bool`)
   - `enter<Faction>CampaignInstance(const std::string& playerId, const Door& door)` (returns `bool`)
   - `on<Faction>CampaignReply(Connection* c, const std::string& playerId, int index)` (returns `bool`)
   - `<faction>CampaignTick(double real)`
2. **Story Maker JSON:** Update `Data/Storylines/ridgemere3/factions/camp-<faction>.json` (and `origins/<origin>.json`) with identical NPC IDs, POI IDs, per-player flags (`"scope": "player"` — **never** `"scope": "story"` for combat/spawn flags!), per-branch triggers, and **rehearsal test cases covering every branch** so `python3 tools/nh_check.py` passes with zero trigger-coverage errors.
3. **Deduplication Guard in `Core/RatwGameStorylines.cpp`:**
   When a player holds the native personal campaign (`<faction>-campaign-<wolf>`), hide only the `world`-scoped `storykeeper` duplicate in BOTH `journalView` and `storyChoicesFor`:
   ```cpp
   // CRITICAL: Always check kind == "world"! Otherwise you hide the player's own personal campaign!
   if (s->kind == "world" && s->source == "storykeeper" && s->templateId == "camp-<faction>" &&
       storylines_.find("<faction>-campaign-" + viewer))
       continue;
   ```

### Step 2: Enforce the 10 Mandatory Engine Invariants
1. **Hook Order for POIs (`Core/RatwGame.cpp`):** Call `on<Faction>CampaignPoi` **before** generic `poiInspect` and `world_.recordEvent("poi searched/examined")`. When consumed (`return true`), save and `return` immediately so generic popups and duplicate story-runner events do not fire.
2. **Hook Order for Dialogue (`Core/RatwGame.cpp` & `Core/RatwGameDialogue.cpp`):** Hook `try<Faction>CampaignTalk` in BOTH `action == "talk"` and `dialogueOpen`. Inside `try<Faction>CampaignTalk`, **always prioritize active quest turn-ins before offering new sidequests** on multi-purpose NPCs.
3. **Private Instance Entry (`beforeDoorTransition`):**
   - Do **not** restrict entry to `!srcCell->outdoors` (buildings can have interior stairs or connected wing doors!).
   - Share the instance across the player's party via `groupKey = party ? party->id : playerId`.
   - Always provide a fallback in `try<Faction>CampaignTalk` on the key NPC in case the player was already inside the building when the step unlocked.
   - Clean up the private instance cell on exit **only** if no other players remain inside.
4. **Scripted Combat Rules (`RatwBattle.cpp` & `RatwWorld.cpp`):**
   - Prefix all spawned scripted NPCs with `inst_` or `tut_`. This automatically enables:
     - Outdoor transient combat (`startBattle` allows `inst_*`).
     - Aggressive fight-to-the-finish temperament (`{36, "aggressive", 0}` — **no fleeing mid-duel**).
     - Zero Watch assault crimes/warrants during scripted fights.
     - No `settleUntil_` cooldown blocking retries.
   - **Allies vs. Extra Foes:** `startScriptedBattle(playerId, primaryFoeId, extraFoeIds)` places `extraFoeIds` on `primaryFoeId`'s side (side 1) and any friendly `inst_*` party/leader followers on the player's side (side 0).
   - **Victory Detection:** Check `const bool playerLost = player->downedLeft > 0.0 || player->hurt >= 99.0;`. If `!playerLost` once `!world_.inBattle(playerId)`, the player won! **Never** require `foe->downedLeft > 0.0 || foe->hurt >= 80.0` (that breaks if a foe yields or stands up during fade-out on fast ticks).
   - **Clean Auto-Retry:** On defeat (`playerLost`), call `world_.reviveTutorialEntity(id, 100.0)` on the player and allies (which restores health, clears `injuries`, and resets `stamina = 100.0` + `exhausted = false`) and restart cleanly—never soft-lock.
5. **Outdoor Scene Leak Cleanup:** In `<faction>CampaignTick`, if `player->cellId != inst.cellId` during an outdoor scene, push `playerId` onto `leftCellCleanup`, erase `tutorials_[playerId]`, and despawn any temporary outdoor `inst_*` NPCs.
6. **Persistent Choice Memory:** Save player decisions in `q->choices["<key>"] = "<value>"` on the campaign `Storyline` (persisted automatically via `record(StoryBook)`), and explicitly branch dialogue and callbacks in later acts and sidequests off `q->choices`.
7. **Economy, Items & Titles (`awardReward` helper):**
   - Check player balance via `world_.society().account(playerId)->cash` (the field is `cash`, never `coins`).
   - Pay copper via `world_.society().shift("treasury", playerId, "", 0, pay, reason)` respecting `faucetRoom`, plus `record(Economy, playerId)`.
   - Grant items via `world_.society().canCreate` / `world_.society().create(playerId, itemId, 1, reason)`.
   - Grant titles directly onto `Entity::titles` (`StoryTitle{title, "realm", "camp-<faction>", ...}`) + `recordDeed` + update `characters_[playerId]` + `record(Character, playerId)`.
8. **Skip Tutorial Continuity:** In `Core/RatwGame.cpp` (`player.skipTutorial`), map every playable origin to its Bridge Quest grant (`grant<Bridge>Quest(c, actor, true); sendSnapshot(c);`).

---

## 4. Lessons Learned — Bugs We Hit & Never Repeat

| # | Bug We Actually Hit | Root Cause | Permanent Rule / Fix |
|---|---|---|---|
| 1 | `inst_*` foes fled mid-duel, causing Crum Reckoning & campaign battles to soft-lock | `temperamentOf` only checked `tut_*`, giving `inst_*` timid resident stats (`fleeBelow = 60`), and victory checks looked for `foe->hurt >= 80` | `temperamentOf` now treats `inst_*` identically to `tut_*` (`aggressive`, `fleeBelow = 0`), and victory checks `player->downedLeft <= 0 && player->hurt < 99` |
| 2 | Enemy reinforcements joined the player's side in `startScriptedBattle` | `extraFoes` set `leaderId = attacker` even when `attacker` was the player | Assign `foeLeader = (!attEnt->npc) ? target : attacker` |
| 3 | Outdoor campaign fights rejected or triggered real Watch arrest warrants | `startBattle` blocked outdoor `transient` NPCs and always opened assault incidents | Exempt `inst_*` from outdoor transient block, assault incidents, and `settleUntil_` |
| 4 | Skipping the opening tutorial left the player with zero quests | `player.skipTutorial` gave gear but skipped granting `Find Pip` | Always grant the origin's Bridge Quest inside `if (player.skipTutorial)` |
| 5 | Native campaign disappeared from the player's Journal | Deduplication guard checked `source == "storykeeper" && templateId == "camp-..."` without `kind == "world"`, hiding the player's own `personal` storyline | Always scope deduplication strictly to `s->kind == "world"` |
| 6 | Auto-retries left players permanently crippled with 10-day severe injuries | `World::reviveTutorialEntity` called `standUp` without clearing `injuries` or restoring `stamina` | `reviveTutorialEntity` now resets `stamina = 100`, `exhausted = false`, and `injuries.clear()` |
| 7 | `Act 2.3` / `Act 4.2` private instances didn't trigger from indoor stairs/doors | `enterSumpCampaignInstance` had an unnecessary `!srcCell->outdoors` check | Allow entry from any door targeting the hall, plus a fallback `tryTalk` hook on the NPC |
| 8 | Karin Ashgate offered *Fence's Wishlist* instead of paying out *Fighting Pits* | Sidequest offers were checked before sidequest turn-ins | Always evaluate turn-ins **above** new quest offers |
| 9 | Act 3.1a sent Ridgemere players to a Rainwood NPC (`rm_platoon_sgt_bramwell`) | Storyline JSON used an out-of-town Watch ID | Audit every NPC's `home_area`, `work_area`, and `sex` against `live.npcs` before writing a single line |
| 10 | `Sump Cellar Pits` sat on Pier 5 in the harbor; `Records Office` table `(15, 7)` wasn't walkable | Authored coordinates weren't checked against live cell glyphs | Always verify POI tiles against `world.interiors`/`world.cells` glyphs and `Core/RatwAuthoring.cpp` |
| 11 | `nh_check.py` flagged `triggers no rehearsal fires` after splitting Act 2 by town | Only Sunfields had a rehearsal case in `camp-sump-syndicate.json` | Add one rehearsal case per player-selectable branch |
| 12 | `EconomyAccount::coins` compile error | Account balance field is `cash`, not `coins` | Always use `acc->cash` |

---

## 5. Step-by-Step Playbook for Every Future Questline

Follow these **six phases in order** for every remaining origin + faction campaign:

### Phase 1 — Script & World Grounding (Before Writing Code)
1. Draft the beat-by-beat script for **Part A (Opening)**, **Part B (Bridge)**, and **Part C (Acts I–IV + 3 Sidequests)**.
2. Run a read-only DB query against `ridgemere3` verifying:
   - Every referenced NPC's `id`, `name`, **sex**, `home_area`, and `work_area`.
   - Every referenced POI's `id`, `cell_id`, `(x, y)`, and surrounding walkable tiles.
   - Every referenced building's exterior door coordinates in `world.links` and interior tile grid in `world.interiors`.
3. Map out at least **3–5 persistent player choices** (`q->choices`) and where each one pays off in later acts/sidequests.

### Phase 2 — Build & Playtest Part A (Opening) + Part B (Bridge) Space-by-Space
1. Build Part A one space/act at a time (never dump a whole unverified opening at once).
2. Wire `Data/Social/origins.json` + `Data/Storylines/ridgemere3/origins/<origin>.json` + `Core/RatwGameTutorials.cpp`.
3. Verify `skipTutorial: true` grants starting gear + Part B cleanly.
4. Run a visual/blind AI playtest on Part A + Part B and fix pacing, facing, zoom, camera, and spotlight friction before starting Part C.

### Phase 3 — Build Part C (Native Campaign + Story Maker JSON Parity)
1. Implement `Core/RatwGame<Faction>Campaign.cpp` following all 10 invariants in Section 3.
2. Sync `Data/Storylines/ridgemere3/factions/camp-<faction>.json` (per-player scope, exact coords/NPCs, rehearsal cases for every major branch).
3. Add the `kind == "world"` deduplication guard in `Core/RatwGameStorylines.cpp`.

### Phase 4 — Independent Gameplay, Narrative & Code Audit
1. Spin up a dedicated `research` subagent to audit the complete diff and JSON against this handbook:
   - Soft-locks, unreachable doors/POIs, combat side assignment, retry safety, instance cleanup, sidequest gating, duplicate triggers.
   - Canon compliance (wolves only, Bright/Dark One only, Noble House industries, strict NPC pronouns/sex, grounded dialogue choices).
2. Fix **every P0–P3 finding** before proceeding to live testing.

### Phase 5 — Automated Live End-to-End Playthrough (Mandatory Gate)
Never ship a questline based on unit tests alone. Run a real Node.js WebSocket client against a local read-only scratch server:
```bash
bash tools/scratch.sh ridgemere3 --dev-tools --open-tiers --full-snapshots --speed 20 --for 420 --port 17811
```
Your E2E script (placed in conversation `scratch/`, never committed into the repo) must:
1. Register a fresh account, create a wolf with the target origin, and enter Ridgemere 3.
2. Walk/travel through **every beat** of Part B, Acts I–IV, and all 3 Sidequests using real `travel_to` / `travel` / `path` / `enter` / `talk` / `search_poi` / `examine_poi` / `tutorial_reply` / `battle` commands.
3. Explicitly select non-default dialogue branches (`cut.choices`) and assert every downstream callback string actually appears in later cutscenes.
4. Fight and **win every scripted combat** via real battle commands (`move`, `face` with octant `dir`, `bite`, `wait`, `press`), asserting:
   - Correct allies on side 0 and foes on side 1.
   - **Zero** assault warrants / crimes opened.
   - Smooth transition into post-fight cutscenes (no flee soft-locks).
5. Assert final character state: `campaign.state === "completed"`, all titles present on `self.titles`, signature items and copper credited, and zero errors in server logs.

### Phase 6 — Build Checks, Clean Commit & Dual-Server Deployment
1. Run all automated checks:
   ```bash
   cmake --build build-core --target ratw_server battle_tests ticket_tests -j8
   ./build-core/battle_tests
   ./build-core/ticket_tests
   python3 tools/nh_check.py Data/Storylines/ridgemere3/factions/camp-<faction>.json
   ```
2. Stage **only explicit modified/new file paths** (never `git add -A`), commit cleanly, and push to `ridgemere2` (do **not** push a `v*` tag unless explicitly publishing a desktop release to SLAPorSLOP).
3. Deploy `ratw_server` + updated `Data/Storylines/` cleanly to both live servers (`ratw-web-preview` and `ratw-world-world-1`) after verifying shared library & glibc compatibility, clean up `/tmp` staging directories, and verify both `https://play.5-222-87-113.sslip.io/` (`HTTP/2 200`) and `http://5.222.87.113:7788/status`.

---

## 6. Remaining Faction Campaigns & Opening Origins Roadmap

| # | Faction Campaign JSON | Status | Paired Opening Tier / Origin |
|---|---|---|---|
| 1 | `camp-sump-syndicate.json` (*The Velvet Noose*) | **Done & Live** | Normal — *Sump Thief* (`normal_street_thief`) |
| 2 | `camp-ridgemere-watch.json` | Pending overhaul | Normal — *Watch Recruit* |
| 3 | `camp-ridgemere-admin.json` | Pending overhaul | Normal — *Civic Clerk / Courier* |
| 4 | `camp-wharf-guild.json` | Pending overhaul | Normal — *Wharf / Caravan Hand* |
| 5 | `camp-wildwood-trackers.json` | Pending overhaul | Normal / Gifted — *Wildwood Tracker* |
| 6 | `camp-old-stones.json` | Pending overhaul | Gifted — *Keepers / Scholar* |
| 7 | `camp-noble-houses.json` | Pending overhaul | Normal / Gifted — *Noble House Scion / Retainer* |
| 8 | `camp-warden-order.json` | Pending overhaul | Quickened — *Warden Initiate* / *Maverick* |

For each row, repeat Phases 1–6 above one origin + campaign pair at a time until all eight are verified end-to-end.

---

## 7. Mandatory Ship / No-Ship Quality Sign-Off Checklist

Copy and check off **every box** before committing or deploying any new starting questline + faction campaign:

- [ ] **Craft & Pacing:** Zero walls of text; every main beat & quest POI uses an expressive portrait or `noPortrait` atmospheric cutscene; opening fades in slowly and paces space-by-space.
- [ ] **Emotional Continuity:** Personal stake from Part A carries through Part B (Bridge) and is echoed directly in the Act IV finale.
- [ ] **Consequential Choices:** 4–6 persistent choices recorded in `q->choices` (`scope: "player"` in JSON), each verifiably paid off in later dialogue, allies, combat setup, or climax leverage.
- [ ] **Private Set-Pieces:** 2–3 party-shared private instanced interiors (`cloneIndoorInstance`) with fades, positional audio/soundwave cues, fallback NPC talk hooks, and clean instance teardown on exit.
- [ ] **Grounded Combat:** 2–3 ally-backed scripted fights on the exact encounter tile using `inst_*` foes (aggressive, never flee, zero Watch assault warrants, injury-free auto-retry, victory checked via player standing).
- [ ] **Skip Parity:** `skipTutorial: true` grants starting gear **and** immediately starts Part B (Bridge Quest) with a populated Journal & World Map marker.
- [ ] **Canon & World Grounding:** Zero human/dog/deity/tech violations; every NPC's sex/pronouns, home/work cell, POI tile, and building door verified against `ridgemere3` DB; required civic halls unlocked 24/7.
- [ ] **Dual-Runtime & Story Maker Parity:** Both native C++ (`RatwGame<Faction>Campaign.cpp`) and Story Maker JSON (`camp-<faction>.json` + `origins/<origin>.json`) updated; `kind == "world"` deduplication guard added in `RatwGameStorylines.cpp`; `nh_check.py` passes all branch rehearsals.
- [ ] **Independent Adversarial Audit:** Separate `research` subagent reviewed code + story + canon + edge cases, and all P0–P3 issues were fixed.
- [ ] **Live Playthrough Proof:** Blind/visual playthrough verified Part A feels intuitive and unhurried; live WebSocket E2E playthrough on `tools/scratch.sh ridgemere3` passed Part B + Acts I–IV + all 3 sidequests (including non-default branches, all callback strings, all battles, `state === "completed"`, titles, coin, and items).
- [ ] **Build & Live Verification:** `battle_tests` and `ticket_tests` pass; explicit-path commit pushed to `ridgemere2`; both `ratw-web-preview` and `ratw-world-world-1` deployed and verified healthy.

