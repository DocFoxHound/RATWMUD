// Playable instanced opening quest: "Out of the Sump" (normal_street_thief).
// Grounded in the real Ridgemere 3 Sump slums, backed by Story Maker primitives
// (Data/Storylines/ridgemere3/origins/sump-thief.json):
//   Act 1: Rain fade-in in Sump back-court, Pip wakes sleeping player, expressive cutscene popup dialogue,
//          Syndicate Stash Crate (no auto-equip), step-by-step guided equipping spotlight (Character ->
//          Equipment & Loadout -> Satchel -> Wear Left/Right Side -> Leg Guards -> Wear Paws -> Close X),
//          and guided right-click Party Invite for Pip.
//   Act 2: Alley mouth Sneak prompt + [W] sneaking brackets, sneak west to lone stationary guard, 2v1 fight,
//          reinforcements hear fighting and chase player & Pip around the corners to The Knucklebones.
//   Act 3: Closed Knucklebones pub interior with Crum, expressive dialogue & choice, loud 8-bit door knock
//          freeze, Crum fleeing out the locked rear door, Pip rattling the door twice with speech bubbles,
//          three armed Watch guards pouring in, unwinnable arrest fight, and "RUN AGAINST THE WORLD" title card.
//   Act 4: Slow visual/audio fade-in on the shoreline south of Ridgemere, waking monologue (no-portrait +
//          expressive beats), 5s slow stagger, frozen Injuries inspection in Character window, persistent
//          Injured half-speed status, and "Find Pip" quest pickup.

#include "RatwGame.h"
#include "RatwInjury.h"
#include "RatwWire.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace ratw::game
{
namespace
{
constexpr double TwoPi = 6.28318530717958647692;
constexpr int SumpOriginX = 182;
constexpr int SumpOriginY = 49;
constexpr int SumpW = 56;
constexpr int SumpH = 40;

// Exact 56x40 real slice of Ridgemere 3's Sump slums (w_ridgemere_0_1, x=182..237, y=49..88),
// used as fallback when running standalone without Postgres; live Ridgemere 3 clones directly from w_ridgemere_0_1.
std::vector<std::string> realSumpSlumsFallback()
{
    return {
        "ffffff____ff############ffff+ZZZZZ##XX##ZZZZZZ##XX#DD.DD",
        "ffffff____ff#ZZZZZZZZZZ#ffff#ZZZZZ##XX##ZZZZZZ##XX#D.DDD",
        "ff####____ff#ZZZZZZZZZZ#ffff#ZZZZZ##XX##ZZZZZZ##XX#D.DDD",
        "ff#XX#____ff#ZZZZZZZZZZ+ffff#ZZZZZ######ZZZZZZ#####D.DuD",
        "ff#XX#____ff#ZZZZZZZZZZ#ffff#######....####+###.'.dD.DDD",
        "ff#XX#____ff#ZZZZZZZZZZ#ffff#######.........ddddd..d.dd#",
        "ff####____ff############ffff#ZZZZZ#..dd..........ddd.dO#",
        "fffff'____ffffffffffffffffff#ZZZZZ#.<#d##d##.........dd#",
        "ffffff____###fffffxfffffffff#ZZZZZ#.<#`ZZZZ#<d<xd......#",
        "ffffff____#L#f<fxfffffffffff+ZZZZZ+..#ZLZZZ##d##d##d.dd#",
        "ffffff____###fffffffffffffff#ZZZZZ#..#ZZLZZ##`ZZZZ#d.dx#",
        "ffffff____fffffffffffffffff'#ZZZZZ#<.#ZZZLZ##ZLZZZ#d.d,#",
        "ffffff____fff<ffffffffffffff#######<.#d##d###ZZLZZ#d.d,#",
        "###ff<____fdffffffffffffffff<<<<<<<<........#ZZZLZ#d.d,#",
        "#L#fOf____ffffdfffffffffffff<LLLLLLLLLLLLL<<#d##d##d.d,#",
        "###ffO____ffffffffffffffffff<LLLLLLLLLLLLLLL<......d.d,#",
        "________________________ffff<LLLLLLLLLLLLLLLLL<<<.Od..d#",
        "________________________ffff<LLLLLLLLLLLLLLLLLLL<<..d.d#",
        "________________________ffff+LLLLLLLLLLLILLLLLLLLL<<d.d#",
        "________________________ffff<LLLLLLLLLLLLLLLLLLL<<..d.##",
        "ffffff____ffffffffffffffffff<LLLLLLLLLLLLLLLLL<<.####.#L",
        "ffffff____ffffffffffffffffff<LLLLLLLLLLLLLLL<<...#LL#.##",
        "######____ffffffffffdfffffff<LLLLLLLLLLLLL<<.ddd'####.dd",
        "ZZZZZ#____ffffffffffffffffff<<<<<<<<<<<<<<..............",
        "ZZZZZ#____ffffffffffffffffff########.dx...dd............",
        "ZZZZZ#____fffffffffffdffffff#ZZZZZZ#.d...#####+####...d#",
        "ZZZZZ+____ffffffffffffffffff#ZZZZZZ#.#####ZZZZZZZZ#...d#",
        "ZZZZZ#____ffffffffffffxfffff#ZZZZZZ#.#XX##ZZZZZZZZ#..dx#",
        "ZZZZZ#____ffffffffffffffffff#ZZZZZZ#.#XX##ZZZZZZZZ#..###",
        "ZZZZZ#____ffffffffffffffffff#ZZZZZZ#.#XX##ZZZZZZZZ#.d#XX",
        "######____ffffffffffffffffff+ZZZZZZ#.#XX##ZZZZZZZZ#.d#XX",
        "ffffff____ffffffffffffffffff#ZZZZZZ#.#########+####.d###",
        "######____dfffffffffffffffff#ZZZZZZ#.d.ddddddd..........",
        "ZZZZZ#____ffffffffffffffffff#ZZZZZZ#'dd.................",
        "ZZZZZ#____ffffffOffffxffffff#ZZZZZZ#...........dd......_",
        "ZZZZZ#____ffffffOfffffffffff#ZZZZZZ#....####...dd...____",
        "ZZZZZ+____'fffffffffdffffffx########.####XX#...dd.._____",
        "ZZZZZ#____#######fffffffffff.......d.#L##XX#...d__ffffff",
        "ZZZZZ#____#ZZZZZ#fffffffffff#d##d#.d.#######...___ffffff",
        "ZZZZZ#____#ZZZZZ#fffffffffff#`ZZZ#d............___ffffff",
    };
}

// Atmospheric closed interior of The Knucklebones pub (22x16):
// Front heavy door at (11, 14), bar counter & low tables, back room at north-east, and locked rear door at (11, 1).
std::vector<std::string> closedKnucklebonesInterior()
{
    return {
        "######################",
        "##########+###########",
        "#............#.......#",
        "#............+.......#",
        "#............#.......#",
        "#....====....####.####",
        "#....................#",
        "#...TT..........TT...#",
        "#....................#",
        "#....................#",
        "#...TT..........TT...#",
        "#....................#",
        "#....................#",
        "#....................#",
        "##########+###########",
        "######################",
    };
}

Appearance sumpWolfLook(const std::string& seed, bool watchGuard, bool elder = false, const char* forceSex = nullptr)
{
    const auto h = std::hash<std::string>{}(seed);
    Appearance a;
    a.sex = forceSex ? forceSex : (elder ? "male" : ((h % 2 == 0) ? "male" : "female"));
    a.build = elder ? "medium" : (watchGuard ? "medium" : "small");
    if (elder)
    {
        a.fur.shades = {"flint", "ash", "dove", "snow", "ivory"};
        a.fur.coat = {"ash", "dove", "ivory"};
        a.fur.eyes = "amber";
    }
    else if (watchGuard)
    {
        a.fur.shades = {"soot", "flint", "ash", "dove", "cream"};
        a.fur.coat = {"soot", "ash", "cream"};
        a.fur.eyes = "amber";
    }
    else
    {
        a.fur.shades = {"bark", "umber", "ash", "oat", "cream"};
        a.fur.coat = {"umber", "oat", "cream"};
        a.fur.eyes = "hazel";
    }
    a.fur.claws = "straw";
    return a;
}

void standUp(Entity* e)
{
    if (!e)
        return;
    e->posture = "standing";
    e->postureRemaining = 0.0;
    e->postureTarget.clear();
}

double turnToward(double cur, double target, double maxStep)
{
    const double diff = std::remainder(target - cur, TwoPi);
    if (std::abs(diff) <= maxStep)
        return target;
    return cur + (diff > 0.0 ? maxStep : -maxStep);
}

bool stepToward(Entity& e, Vec2 target, double speed, double real)
{
    const double dx = target.x - e.position.x;
    const double dy = target.y - e.position.y;
    const double dist = std::hypot(dx, dy);
    if (dist <= 0.25)
    {
        e.position = target;
        e.velocity = {};
        return true;
    }
    const double stepD = std::min(dist, real * speed);
    e.position.x += (dx / dist) * stepD;
    e.position.y += (dy / dist) * stepD;
    e.velocity = {(dx / dist) * speed, (dy / dist) * speed};
    e.facing = turnToward(e.facing, std::atan2(dy, dx), real * 6.0);
    return false;
}

bool wearsItem(const Entity& e, const std::string& itemId)
{
    for (const auto& [slot, wornId] : e.worn)
        if (wornId == itemId)
            return true;
    return false;
}

bool isHealerCell(const std::string& cellId, const std::string& cellName)
{
    if (cellId == "rm_the_house_of_mending" || cellId == "rm_the_sump_infirmary" ||
        cellId == "rm_hollis_physic" || cellId == "r2_the_abbey_infirmary")
        return true;
    return cellName.find("Infirmary") != std::string::npos || cellName.find("Mending") != std::string::npos ||
           cellName.find("Healer") != std::string::npos || cellName.find("Physic") != std::string::npos ||
           cellName.find("Apothecary") != std::string::npos;
}

std::vector<std::string> healerCandidatesFor(const std::string& cellId)
{
    if (cellId == "rm_the_house_of_mending")
        return {"rm_hjalte_wetdale", "rm_frederick_nailgate"};
    if (cellId == "rm_the_sump_infirmary")
        return {"rm_theodora_wickley", "rm_gorm_plankgate"};
    if (cellId == "rm_hollis_physic")
        return {"rm_rupert_fogton", "rm_nessa_fogton"};
    return {"rm_hjalte_wetdale", "rm_theodora_wickley", "rm_frederick_nailgate", "rm_rupert_fogton"};
}

Vec2 healerDutySpotFor(const std::string& cellId)
{
    if (cellId == "rm_the_house_of_mending")
        return {8.5, 3.5};
    if (cellId == "rm_the_sump_infirmary")
        return {9.5, 6.5};
    if (cellId == "rm_hollis_physic")
        return {5.5, 7.5};
    return {6.5, 5.5};
}
} // namespace

bool Game::hasPlayableTutorial(const std::string& originId)
{
    return originId == "normal_street_thief" || originId == "normal_wagon_guard" ||
           originId == "gifted_keepers_clerk" || originId == "quickened_warden_outpost";
}

bool Game::tutorialLocked(const std::string& playerId) const
{
    const auto it = tutorials_.find(playerId);
    return it != tutorials_.end() && it->second.playerLocked;
}

void Game::tutorialSpeak(const std::string& npcId, const std::string& line)
{
    if (line.empty() || !world_.entity(npcId))
        return;
    publish(npcId, parsePost("\"" + line + "\""), Voice::Speak, {}, {});
}

void Game::tutorialClearCutscene(TutorialInstance& inst)
{
    inst.cutActive = false;
    inst.cutNoPortrait = false;
    inst.cutId.clear();
    inst.cutSpeaker.clear();
    inst.cutSpeakerId.clear();
    inst.cutText.clear();
    inst.cutChoices.clear();
}

void Game::tutorialShowCutscene(TutorialInstance& inst, const std::string& id, const std::string& speaker,
                                const std::string& speakerId, const std::string& text,
                                std::vector<std::string> choices, bool noPortrait)
{
    ++inst.seq;
    inst.cutActive = true;
    inst.cutId = id + "#" + std::to_string(inst.seq);
    inst.cutSpeaker = speaker;
    inst.cutSpeakerId = speakerId;
    inst.cutText = text;
    inst.cutChoices = std::move(choices);
    inst.cutNoPortrait = noPortrait;
}

void Game::tutorialTriggerFade(TutorialInstance& inst, const std::string& mode, const std::string& title,
                               const std::string& subtitle, int durationMs)
{
    ++inst.seq;
    inst.fadeKey = "fade#" + std::to_string(inst.seq);
    inst.fadeMode = mode;
    inst.fadeTitle = title;
    inst.fadeSubtitle = subtitle;
    inst.fadeLocation.clear();
    inst.fadeDurationMs = durationMs;
}

void Game::tutorialTriggerSound(TutorialInstance& inst, const std::string& cue,
                                bool hasPos, double sx, double sy)
{
    ++inst.seq;
    inst.soundKey = "snd#" + std::to_string(inst.seq);
    inst.soundCue = cue;
    inst.hasSoundPos = hasPos;
    inst.soundX = sx;
    inst.soundY = sy;
}

bool Game::startPlayableTutorial(Connection* c, const std::string& playerId, const std::string& originId)
{
    if (!hasPlayableTutorial(originId))
        return false;
    if (originId == "gifted_keepers_clerk")
        return startKeepersTutorial(c, playerId);
    if (originId == "quickened_warden_outpost")
        return startWardenTutorial(c, playerId);
    if (originId == "normal_wagon_guard")
        return startWatchTutorial(c, playerId);
    auto* player = world_.entity(playerId);
    if (!player)
        return false;

    TutorialInstance inst;
    inst.origin = originId;
    inst.title = "Out of the Sump";
    inst.cellId = "inst_sump_" + playerId;
    inst.returnCell = player->cellId;
    inst.returnPos = player->position;
    inst.originX0 = SumpOriginX;
    inst.originY0 = SumpOriginY;
    inst.step = 0;
    inst.subPhase = 0;
    inst.totalSteps = 4;
    inst.phaseAt = world_.time();
    inst.playerLocked = true; // Sleeping in the Sump corner while rain fades in & Pip walks up!
    inst.partnerId = "tut_pip_" + playerId;
    inst.crumId = "tut_crum_" + playerId;
    inst.containerId = "tut_crate_" + playerId;
    inst.guardIds = {
        "tut_guard1_" + playerId,
        "tut_guard2_" + playerId,
        "tut_guard3_" + playerId,
        "tut_guard4_" + playerId,
    };

    const std::string sumpDesc =
        "Rain-slick cobbles beneath cedar-shingled eaves behind The Knucklebones. "
        "Lantern mist drifts through the narrow Sump lanes.";
    bool built = false;
    if (world_.cell("w_ridgemere_0_1"))
    {
        built = world_.cloneInstanceRegion("w_ridgemere_0_1", inst.cellId, "Ridgemere — The Sump", sumpDesc,
                                           SumpOriginX, SumpOriginY, SumpW, SumpH, Weather::Rain, 2.95, 0.72);
        inst.clonedFromRealSump = built;
    }
    if (!built)
    {
        built = world_.createInstanceCell(inst.cellId, "Ridgemere — The Sump", realSumpSlumsFallback(),
                                          true, Weather::Rain, 2.95, 0.72, sumpDesc);
    }
    if (!built)
        return false;

    // Ensure the back-court corner, east alley, main Sump street, and wide escape route around The Knucklebones
    // are cleanly unobstructed (2–3 tiles wide, zero artificial snag tiles or wall-carved traps!).
    for (int x = 45; x <= 52; ++x)
    {
        world_.setInstanceTile(inst.cellId, x, 23, '.');
        world_.setInstanceTile(inst.cellId, x, 24, '.');
    }
    for (int y = 24; y <= 35; ++y)
    {
        world_.setInstanceTile(inst.cellId, 51, y, '.');
        world_.setInstanceTile(inst.cellId, 52, y, '.');
    }
    // Wide 3-tile main Sump cobblestone street (y=33..35, extending east to x=55 so the lone guard can stride right-to-left past the alley mouth!).
    for (int x = 36; x <= 55; ++x)
    {
        world_.setInstanceTile(inst.cellId, x, 33, '.');
        world_.setInstanceTile(inst.cellId, x, 34, '.');
        world_.setInstanceTile(inst.cellId, x, 35, '.');
    }
    // Spacious 3-tile south-west turn around The Knucklebones tavern (x=28..35, y=24..36) to its front door at (28, 30).
    for (int y = 33; y <= 38; ++y)
    {
        world_.setInstanceTile(inst.cellId, 36, y, '.');
        world_.setInstanceTile(inst.cellId, 37, y, '.');
        world_.setInstanceTile(inst.cellId, 38, y, '.');
    }
    for (int x = 25; x <= 38; ++x)
    {
        world_.setInstanceTile(inst.cellId, x, 37, '.');
        world_.setInstanceTile(inst.cellId, x, 38, '.');
    }
    for (int y = 28; y <= 38; ++y)
    {
        world_.setInstanceTile(inst.cellId, 25, y, '.');
        world_.setInstanceTile(inst.cellId, 26, y, '.');
        world_.setInstanceTile(inst.cellId, 27, y, '.');
    }
    world_.setInstanceTile(inst.cellId, 28, 30, '+');

    // Strip any stray starting kit so the player genuinely loots & equips it from the crate during Act 1!
    player->worn.clear();
    player->hurt = 0.0;
    player->downedLeft = 0.0;
    player->stamina = 100.0;
    player->speedCap = 1.0;

    // Place player sleeping/lying in the rain-sheltered back-court corner (46.5, 23.5).
    world_.teleport(playerId, inst.cellId, 46.5, 23.5);
    if (auto* p = world_.entity(playerId))
    {
        p->facing = 0.0;
        p->pace = 3;
        p->posture = "lying";
        p->velocity = {};
        p->path.clear();
    }

    // Spawn Pip further down the alley (51.5, 30.5) so he walks in from afar while the screen slowly fades in
    // and the player has a calm moment (movement locked) to orient themselves!
    auto& pip = world_.addInstanceNpc(inst.partnerId, "Pip", inst.cellId, {51.5, 30.5}, -1.5708,
                                      sumpWolfLook(inst.partnerId, false, false, "male"));
    pip.description = "A wiry Sump runner with damp grey-brown fur and a crooked grin.";
    pip.pace = 2;

    // Syndicate Stash Crate beside the eaves — autoEquip = false so Pip walks the player through equipping!
    WorldContainer crate;
    crate.id = inst.containerId;
    crate.cellId = inst.cellId;
    crate.name = "Syndicate Stash Crate";
    crate.kind = "crate";
    crate.description = "A chalk-marked pine crate tucked dry under the eaves where Pip stashed your gear.";
    crate.x = 50.5;
    crate.y = 24.5;
    crate.autoEquip = false;
    crate.items = {{"satchel", 1}, {"leg_guards", 1}, {"meal", 2}};
    world_.addContainer(std::move(crate));

    // Slow 3.2-second visual fade-in with rain ambience so the player can take in the alley before Pip arrives!
    tutorialTriggerFade(inst, "in", "", "", 3200);

    tutorials_[playerId] = std::move(inst);
    updateMovementModes();
    if (c)
        sendSnapshot(c);
    return true;
}

void Game::onTutorialUiEvent(const std::string& playerId, const std::string& event, const std::string& modal)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    if (it->second.step >= 29 && it->second.step <= 31)
    {
        onWatchTutorialUiEvent(playerId, event, modal);
        return;
    }
    auto& inst = it->second;
    auto* player = world_.entity(playerId);
    Connection* conn = clientOf(playerId);
    const double nowT = world_.time();

    if (event == "modal_opened")
    {
        inst.openModal = modal;
        // Act 4 shoreline: player opened Character window to inspect their injuries!
        if (inst.step == 3 && inst.subPhase == 6 && (modal == "character" || modal == "status"))
        {
            inst.modalCheckedInjuries = true;
            inst.highlight = "injuries_panel";
            inst.highlightLabel = "Inspect your injuries, then close Character (×)";
            if (conn)
                sendSnapshot(conn);
        }
        // Act 4 guided next steps: player opened Journal -> spotlight the new Find Pip entry!
        else if (inst.step == 3 && inst.subPhase == 11 && modal == "journal")
        {
            inst.subPhase = 12;
            inst.phaseAt = nowT;
            inst.highlight = "journal_find_pip";
            inst.highlightLabel = "Read your new Find Pip entry, then close the Journal (×)";
            inst.hint = "Click or read your Find Pip entry, then close the Journal";
            if (conn)
                sendSnapshot(conn);
        }
    }
    else if (event == "journal_entry_read")
    {
        if (inst.step == 3 && (inst.subPhase == 11 || inst.subPhase == 12))
        {
            inst.journalRead = true;
            inst.subPhase = 12;
            inst.phaseAt = nowT;
            inst.highlight = "close_modal";
            inst.highlightLabel = "Click × to close the Journal";
            inst.hint = "Close the Journal, then open the World Map to find a healer in Ridgemere";
            if (conn)
                sendSnapshot(conn);
        }
        return;
    }
    else if (event == "world_map_opened")
    {
        if (inst.step == 3 && (inst.subPhase == 11 || inst.subPhase == 12 || inst.subPhase == 13))
        {
            inst.subPhase = 14;
            inst.phaseAt = nowT;
            inst.highlight = "world_map_zoom";
            inst.highlightLabel = "Scroll your mouse wheel or click + to zoom in on Ridgemere";
            inst.hint = "Zoom in on Ridgemere with the mouse wheel or + button until building icons appear";
            if (conn)
                sendSnapshot(conn);
        }
        return;
    }
    else if (event == "world_map_zoomed")
    {
        if (inst.step == 3 && (inst.subPhase == 13 || inst.subPhase == 14))
        {
            inst.subPhase = 15;
            inst.phaseAt = nowT;
            inst.highlight = "world_map_healer";
            inst.highlightLabel = "Click the Healer in Ridgemere — your wolf will find their own path there!";
            inst.hint = "Click the green Healer / Apothecary icon in Ridgemere — your wolf will automatically walk there";
            if (conn)
                sendSnapshot(conn);
        }
        return;
    }
    else if (event == "world_map_closed")
    {
        if (inst.step == 3 && (inst.subPhase == 14 || inst.subPhase == 15))
        {
            inst.subPhase = 13;
            inst.phaseAt = nowT;
            inst.highlight = "world_map_btn";
            inst.highlightLabel = "Open the World Map (M) to find a healer in Ridgemere";
            inst.hint = "Click WORLD MAP (or press M) to locate a healer in Ridgemere";
            if (conn)
                sendSnapshot(conn);
        }
        return;
    }
    else if (event == "world_map_healer_clicked")
    {
        if (inst.step == 3 && inst.subPhase >= 14)
        {
            finishPlayableTutorial(conn, playerId, false);
        }
        return;
    }
    else if (event == "modal_closed")
    {
        const std::string closed = inst.openModal.empty() ? modal : inst.openModal;
        inst.openModal.clear();

        // Act 1 guided equipping: once Satchel + Leg Guards are worn and player closes the window, Pip continues!
        if (inst.step == 0 && inst.subPhase == 6 && player &&
            wearsItem(*player, "satchel") && wearsItem(*player, "leg_guards"))
        {
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.subPhase = 7;
            inst.phaseAt = nowT;
            tutorialShowCutscene(inst, "pip_equipped_done", "Pip", inst.partnerId,
                                 "/satisfied There you go. Now come on, follow me.");
            if (conn)
                sendSnapshot(conn);
            return;
        }

        // Act 4 shoreline: after inspecting injuries in Character window and closing it, monologue proceeds!
        if (inst.step == 3 && inst.subPhase == 6 && inst.modalCheckedInjuries &&
            (closed == "character" || closed == "status" || modal == "character" || modal == "status"))
        {
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.subPhase = 7;
            inst.phaseAt = nowT;
            tutorialShowCutscene(inst, "shore_dumped_1", player ? player->name : "You", playerId,
                                 "/anxious ...They must have dumped me in the bay...");
            if (conn)
                sendSnapshot(conn);
            return;
        }

        // Act 4 guided next steps: after reading Find Pip in Journal and closing it -> highlight World Map!
        if (inst.step == 3 && inst.subPhase == 12 && (closed == "journal" || modal == "journal"))
        {
            inst.subPhase = 13;
            inst.phaseAt = nowT;
            inst.highlight = "world_map_btn";
            inst.highlightLabel = "Open the World Map (M) to find a healer in Ridgemere";
            inst.hint = "Click WORLD MAP (or press M) to get your bearings and locate a healer";
            if (conn)
                sendSnapshot(conn);
            return;
        }
    }

    // Keep Act 1 guided equipping spotlight synced live as the player switches Character -> Equipment & Loadout!
    if (inst.step == 0 && inst.subPhase == 6 && player)
    {
        const bool hasSatchel = wearsItem(*player, "satchel");
        const bool hasGuards = wearsItem(*player, "leg_guards");
        if (hasSatchel && hasGuards)
        {
            inst.highlight = "close_modal";
            inst.highlightLabel = "Click × to close Equipment & Loadout";
        }
        else if (inst.openModal == "status")
        {
            if (!hasSatchel)
            {
                inst.highlight = "wear_side";
                inst.highlightLabel = "Click Satchel, then Wear Left Side or Wear Right Side";
            }
            else
            {
                inst.highlight = "wear_paws";
                inst.highlightLabel = "Click Leg Guards and Paw Boots, then Wear Paws";
            }
        }
        else if (inst.openModal == "character")
        {
            inst.highlight = "equipment_tab";
            inst.highlightLabel = "Click Equipment & Loadout";
        }
        else
        {
            inst.highlight = "character_btn";
            inst.highlightLabel = "Click Character (Char) to put on your gear";
        }
        if (conn)
            sendSnapshot(conn);
    }
}

void Game::onTutorialAction(const std::string& playerId, const std::string& action)
{
    if (onKeepersTutorialAction(playerId, action))
        return;
    if (onWardenTutorialAction(playerId, action))
        return;
    if (onWatchTutorialAction(playerId, action))
        return;
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    auto& inst = it->second;
    auto* player = world_.entity(playerId);
    Connection* conn = clientOf(playerId);
    const double nowT = world_.time();

    if (action == "container_take")
    {
        const auto* purse = world_.society().account(playerId);
        const bool gotGear = purse && Society::stock(*purse, "satchel") > 0 && Society::stock(*purse, "leg_guards") > 0;
        if (gotGear && !inst.kitTaken)
        {
            inst.kitTaken = true;
            if (inst.step == 0 && inst.subPhase == 4)
            {
                inst.highlight.clear();
                inst.highlightLabel.clear();
                inst.subPhase = 5;
                inst.phaseAt = nowT;
                tutorialShowCutscene(inst, "pip_help_equip", "Pip", inst.partnerId,
                                     "/doubt Here, let me help you put that on.");
                if (conn)
                    sendSnapshot(conn);
            }
        }
    }
    else if (action.rfind("wear:", 0) == 0)
    {
        if (inst.step == 0 && inst.subPhase == 6 && player)
        {
            const bool hasSatchel = wearsItem(*player, "satchel");
            const bool hasGuards = wearsItem(*player, "leg_guards");
            if (hasSatchel && hasGuards)
            {
                inst.highlight = "close_modal";
                inst.highlightLabel = "Click × to close Equipment & Loadout";
            }
            else if (!hasSatchel)
            {
                inst.highlight = "wear_side";
                inst.highlightLabel = "Click Satchel, then Wear Left Side or Wear Right Side";
            }
            else
            {
                inst.highlight = "wear_paws";
                inst.highlightLabel = "Click Leg Guards and Paw Boots, then Wear Paws";
            }
            if (conn)
                sendSnapshot(conn);
        }
    }
    else if (action == "party_joined")
    {
        if (inst.step == 0 && inst.subPhase == 8)
        {
            inst.partyInvited = true;
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.subPhase = 9;
            inst.phaseAt = nowT;
            tutorialShowCutscene(inst, "pip_party_perfect", "Pip", inst.partnerId,
                                 "/happy Perfect. /stern Now follow me, the drop off is just to the west.");
            if (conn)
                sendSnapshot(conn);
        }
    }
    else if (action == "listen")
    {
        inst.usedListen = true;
        if (inst.step == 1 && inst.subPhase == 32)
        {
            if (inst.usedSmell && inst.usedListen)
            {
                inst.highlight.clear();
                inst.highlightLabel.clear();
                inst.subPhase = 33;
                inst.phaseAt = nowT;
                inst.lastSnapshotPush = 0.0;
                inst.hint = "Hold still — watch the sound ripples and drifting scent trail as the guard walks past...";
            }
            else
            {
                inst.highlight = "smell_btn";
                inst.highlightLabel = "Now click SMELL [N] too — stay still to catch what's on the air";
                inst.hint = "Now click SMELL [N] while staying still at the alley mouth";
            }
            if (conn)
                sendSnapshot(conn);
        }
    }
    else if (action == "smell")
    {
        inst.usedSmell = true;
        if (inst.step == 1 && inst.subPhase == 32)
        {
            if (inst.usedSmell && inst.usedListen)
            {
                inst.highlight.clear();
                inst.highlightLabel.clear();
                inst.subPhase = 33;
                inst.phaseAt = nowT;
                inst.lastSnapshotPush = 0.0;
                inst.hint = "Hold still — watch the sound ripples and drifting scent trail as the guard walks past...";
            }
            else
            {
                inst.highlight = "listen_btn";
                inst.highlightLabel = "Now click LISTEN [L] too — stay still to hear around the corner";
                inst.hint = "Now click LISTEN [L] while staying still at the alley mouth";
            }
            if (conn)
                sendSnapshot(conn);
        }
    }
    else if (action == "travel_to")
    {
        if (inst.step == 3 && inst.subPhase >= 14)
            finishPlayableTutorial(conn, playerId, false);
    }
}

void Game::onTutorialReply(Connection* c, const std::string& playerId, int index)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    if (it->second.step == 20 && onSumpCampaignReply(c, playerId, index))
        return;
    if (it->second.step >= 21 && it->second.step <= 23 && onKeepersTutorialReply(c, playerId, index))
        return;
    if (it->second.step == 24 && onKeepersCampaignReply(c, playerId, index))
        return;
    if (it->second.step >= 25 && it->second.step <= 27 && onWardenTutorialReply(c, playerId, index))
        return;
    if (it->second.step == 28 && onWardenCampaignReply(c, playerId, index))
        return;
    if (it->second.step >= 29 && it->second.step <= 31 && onWatchTutorialReply(c, playerId, index))
        return;
    if (it->second.step == 32 && onWatchCampaignReply(c, playerId, index))
        return;
    auto& inst = it->second;
    if (!inst.cutActive)
        return;
    auto* player = world_.entity(playerId);
    const double nowT = world_.time();
    const std::string pName = player ? player->name : "You";

    // Validate choice index if choices are present.
    if (!inst.cutChoices.empty())
    {
        if (index < 0 || index >= int(inst.cutChoices.size()))
            return;
        inst.lastReply = index;
    }

    // ------------------------------------------------------------------
    // ACT 1 Dialogue Progression
    // ------------------------------------------------------------------
    if (inst.step == 0)
    {
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            tutorialShowCutscene(inst, "pip_wake_2", "Pip", inst.partnerId,
                                 "/concern Come on, shake yourself off. /amused I've got the wine, let's go.",
                                 {"What're we doing?", "Let's get to work, then."});
        }
        else if (inst.subPhase == 2)
        {
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            const std::string line = (index == 0)
                ? "/stern You WERE supposed to be watching for me! /amused But I did the job anyway. Now we're delivering it to Knucklebones. /normal So, pick up your stuff, I put it all in that crate so it didn't get wet."
                : "/amused You ain't doin' anything naked, get your stuff. /normal I put it all in that crate so it didn't get wet.";
            tutorialShowCutscene(inst, "pip_crate_dir", "Pip", inst.partnerId, line);
        }
        else if (inst.subPhase == 3)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            standUp(player);
            inst.highlight = "crate";
            inst.highlightLabel = "Click the Syndicate Stash Crate";
            inst.hint = "Pick up your satchel and leg guards from the crate";
        }
        else if (inst.subPhase == 5)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 6;
            inst.phaseAt = nowT;
            inst.highlight = "character_btn";
            inst.highlightLabel = "Click Character (Char) to open Equipment & Loadout";
            inst.hint = "Open Character → Equipment & Loadout, wear Satchel and Leg Guards, then close the window";
        }
        else if (inst.subPhase == 7)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 8;
            inst.phaseAt = nowT;
            inst.highlight = "wheel:party";
            inst.highlightLabel = "Right-click Pip → Party / Invite";
            inst.hint = "Right-click Pip and invite him to your party";
        }
        else if (inst.subPhase == 9)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 10;
            inst.phaseAt = nowT;
            standUp(world_.entity(inst.partnerId));
            inst.hint = "Follow Pip east and south to the alley mouth";
        }
        updateMovementModes();
        if (c)
            sendSnapshot(c);
        return;
    }

    // ------------------------------------------------------------------
    // ACT 2 Dialogue Progression (Sneak -> Stationary Guard -> Chase)
    // ------------------------------------------------------------------
    if (inst.step == 1)
    {
        if (inst.subPhase == 0)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            inst.highlight = "sneak_btn";
            inst.highlightLabel = "Click SNEAK [X] below the map";
            inst.hint = "Click SNEAK [X] below the map to crouch";
        }
        else if (inst.subPhase == 2)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            inst.hint = "Sneak south to the mouth of the alleyway";
        }
        else if (inst.subPhase == 31)
        {
            // After Pip says "Wait, listen first...", lock movement at the alley mouth and highlight SMELL + LISTEN!
            tutorialClearCutscene(inst);
            inst.subPhase = 32;
            inst.phaseAt = nowT;
            inst.playerLocked = true;
            inst.usedSmell = false;
            inst.usedListen = false;
            inst.highlight = "smell_listen_btns";
            inst.highlightLabel = "Click SMELL [N] and LISTEN [L] below the map (stay still)";
            inst.hint = "Click SMELL [N] and LISTEN [L] while staying still at the mouth of the alley";
        }
        else if (inst.subPhase == 4)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 5;
            inst.phaseAt = nowT;
            inst.hint = "Walk up to the lone Watch Guard to take him with Pip";
        }
        else if (inst.subPhase == 6)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 7;
            inst.phaseAt = nowT;
            inst.hint.clear();
            auto* pip = world_.entity(inst.partnerId);
            auto* g1 = world_.entity(inst.guardIds[0]);
            if (player)
            {
                standUp(player);
                player->hurt = 0.0;
                player->stamina = 100.0;
                player->velocity = {};
                player->path.clear();
            }
            if (pip)
            {
                standUp(pip);
                pip->hurt = 0.0;
                pip->stamina = 100.0;
                pip->leaderId = playerId;
                // Place Pip on a verified wide-open street tile beside the player so he is never wedged in combat!
                if (player)
                {
                    Vec2 pipSpot{};
                    const Vec2 pref{std::max(player->position.x + 1.2, g1 ? g1->position.x + 3.0 : 44.5), 34.5};
                    if (world_.findWalkableNear(inst.cellId, pref, pipSpot))
                        pip->position = pipSpot;
                }
            }
            if (g1)
            {
                g1->hurt = 44.0;
                g1->stamina = 75.0;
            }
            updateMovementModes();
            world_.startTutorialBattle(playerId, inst.guardIds[0]);
        }
        else if (inst.subPhase == 8)
        {
            inst.subPhase = 9;
            inst.phaseAt = nowT;
            tutorialShowCutscene(inst, "pip_need_to_run", "Pip", inst.partnerId,
                                 "/fear Crap! We need to run!");
        }
        else if (inst.subPhase == 9)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 10;
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            if (player)
            {
                standUp(player);
                player->pace = std::max(player->pace, 6); // Auto-shift to RUN so the player can sprint cleanly!
                player->stamina = 100.0;
                player->hurt = 0.0;
            }
            standUp(world_.entity(inst.partnerId));
            inst.spottedGraceUntil = nowT + 6.0;
            inst.hint = "Run! Follow Pip west and around the tavern to The Knucklebones door!";
        }
        updateMovementModes();
        if (c)
            sendSnapshot(c);
        return;
    }

    // ------------------------------------------------------------------
    // ACT 3 Dialogue Progression (Inside Closed Knucklebones Pub)
    // ------------------------------------------------------------------
    if (inst.step == 2)
    {
        switch (inst.subPhase)
        {
        case 1: // Crum yelled "HEY! We're closed!" -> Pip: "It's us!"
            inst.subPhase = 2;
            tutorialShowCutscene(inst, "kb_pip_us", "Pip", inst.partnerId, "/fear It's us!");
            break;
        case 2: // Crum: "Oh! Well, look who it is..."
            inst.subPhase = 3;
            tutorialShowCutscene(inst, "kb_crum_look", "Crum", inst.crumId,
                                 "/surprise Oh! /indignant Well, look who it is. Did you two manage to get what I sent you for?");
            break;
        case 3: // Close popup briefly while Pip walks over to Crum!
            tutorialClearCutscene(inst);
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            standUp(world_.entity(inst.partnerId));
            break;
        case 5: // Pip spoke -> Crum: "A GUARD!?"
            inst.subPhase = 6;
            tutorialShowCutscene(inst, "kb_crum_guard1", "Crum", inst.crumId, "/anger A GUARD!?");
            break;
        case 6: // Pip: "Uh..."
            inst.subPhase = 7;
            tutorialShowCutscene(inst, "kb_pip_uh", "Pip", inst.partnerId, "/scared Uh...");
            break;
        case 7: // Crum: "You DEALT with a guard!?"
            inst.subPhase = 8;
            tutorialShowCutscene(inst, "kb_crum_dealt", "Crum", inst.crumId, "/anger You DEALT with a guard!?");
            break;
        case 8: // Pip: "Yeah, he was in our way!"
            inst.subPhase = 9;
            tutorialShowCutscene(inst, "kb_pip_way", "Pip", inst.partnerId, "/desperation Yeah, he was in our way!");
            break;
        case 9: // Crum: "..."
            inst.subPhase = 10;
            tutorialShowCutscene(inst, "kb_crum_dots", "Crum", inst.crumId, "/indignant ...");
            break;
        case 10: // Pip: "Um... Crum?"
            inst.subPhase = 11;
            tutorialShowCutscene(inst, "kb_pip_crum", "Pip", inst.partnerId, "/concern Um... Crum?");
            break;
        case 11: // Crum: "You two... do you even know how much trouble..." + Option 1
            inst.subPhase = 12;
            tutorialShowCutscene(inst, "kb_crum_trouble", "Crum", inst.crumId,
                                 "/indignant You two... do you even know how much trouble I could get into for that?",
                                 {"It wasn't bad, we just roughed him up!"});
            break;
        case 12: // Option 1 -> Crum cuts ties!
            inst.subPhase = 13;
            tutorialShowCutscene(inst, "kb_crum_done", "Crum", inst.crumId,
                                 "/stern You guys have always been too rough. /cruel We're done, I'm cutting it with you two. I'll go with the Syndicate from now on!");
            break;
        case 13: // Pip: "C'mon old wolf..."
            inst.subPhase = 14;
            tutorialShowCutscene(inst, "kb_pip_oldman", "Pip", inst.partnerId,
                                 "/concern C'mon old wolf, you don't need to go through them.");
            break;
        case 14: // Crum: "Absolutely not! This is the last time you guys-"
            inst.subPhase = 15;
            tutorialShowCutscene(inst, "kb_crum_cutoff", "Crum", inst.crumId,
                                 "/stern Absolutely not! This is the last time you guys-");
            break;
        case 15: // LOUD KNOCKING ON THE FRONT DOOR! Scene freezes, sound waves radiate from the door, everyone turns to face it!
            tutorialClearCutscene(inst);
            inst.subPhase = 16;
            inst.phaseAt = nowT;
            tutorialTriggerSound(inst, "doorKnock", true, 11.0, 14.2);
            for (const std::string& whoId : {playerId, inst.partnerId, inst.crumId})
            {
                if (auto* e = world_.entity(whoId))
                {
                    e->velocity = {};
                    e->facing = std::atan2(14.5 - e->position.y, 11.0 - e->position.x);
                }
            }
            break;
        case 17: // Guard2 yelled "Open up!" -> Crum: "Now you two have done it!"
            inst.subPhase = 18;
            tutorialShowCutscene(inst, "kb_crum_doneit", "Crum", inst.crumId, "/scared Now you two have done it!");
            break;
        case 18: // Crum bolts out the back door!
            tutorialClearCutscene(inst);
            inst.subPhase = 19;
            inst.phaseAt = nowT;
            break;
        case 23: // Guard2: "There you are!" -> Guard3: "You're under arrest..."
            inst.subPhase = 24;
            tutorialShowCutscene(inst, "kb_guard3_arrest", "Watch Guard", inst.guardIds[2],
                                 "/anger You're under arrest for assaulting a guard!");
            break;
        case 24: // Pip: "..." + Choices ("Run, Pip!" / "Bring it on, then!")
            inst.subPhase = 25;
            tutorialShowCutscene(inst, "kb_pip_cornered", "Pip", inst.partnerId, "/fear ...",
                                 {"Run, Pip!", "Bring it on, then!"});
            break;
        case 25: // Branch reply before unwinnable arrest fight!
            inst.subPhase = 26;
            if (index == 0)
                tutorialShowCutscene(inst, "kb_opt1_pip", "Pip", inst.partnerId, "/desperation ...");
            else
                tutorialShowCutscene(inst, "kb_opt2_guard", "Watch Captain", inst.guardIds[1],
                                     "/cruel I was hoping you'd say that...");
            break;
        case 26: // Start unwinnable 3-armed-guards arrest fight!
            tutorialClearCutscene(inst);
            inst.subPhase = 27;
            inst.phaseAt = nowT;
            inst.unwinnableFight = true;
            inst.playerLocked = false;
            if (player)
            {
                player->posture = "standing";
                player->velocity = {};
                player->path.clear();
            }
            if (auto* pip = world_.entity(inst.partnerId))
            {
                pip->posture = "standing";
                pip->leaderId = playerId;
                pip->hurt = 15.0; // Ready to fight beside you before the three armed guards overwhelm you both
            }
            // Three full-strength armed Watch guards with iron blades — truly unwinnable!
            for (int gi = 1; gi <= 3; ++gi)
            {
                if (auto* g = world_.entity(inst.guardIds[gi]))
                {
                    g->hurt = 0.0;
                    g->stamina = 100.0;
                    g->strength = 92.0;
                    g->dexterity = 88.0;
                    g->fightingSkill = 96.0;
                    g->mouth = "sword";
                }
            }
            updateMovementModes();
            world_.startScriptedBattle(inst.guardIds[1], playerId, {inst.guardIds[2], inst.guardIds[3]});
            break;
        default:
            break;
        }
        updateMovementModes();
        if (c)
            sendSnapshot(c);
        return;
    }

    // ------------------------------------------------------------------
    // ACT 4 Dialogue Progression (South Ridgemere Shoreline Awakening)
    // ------------------------------------------------------------------
    if (inst.step == 3)
    {
        switch (inst.subPhase)
        {
        case 1:
            inst.subPhase = 2;
            tutorialShowCutscene(inst, "shore_dots_2", pName, playerId, "...", {}, true);
            break;
        case 2:
            inst.subPhase = 3;
            tutorialShowCutscene(inst, "shore_dots_3", pName, playerId, "...", {}, true);
            break;
        case 3:
            inst.subPhase = 4;
            tutorialShowCutscene(inst, "shore_pip_q", pName, playerId, "/concern ...Pip?");
            break;
        case 4: // 5 seconds of slow staggered movement!
            tutorialClearCutscene(inst);
            inst.subPhase = 5;
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            if (player)
            {
                standUp(player);
                player->downedLeft = 0.0;
                player->state.clear();
                player->speedCap = 0.42;
            }
            inst.hint = "Move slowly with WASD to get your bearings along the shore...";
            break;
        case 55: // After "/fear ...Pip!?" -> freeze movement & highlight Character window for injuries!
            tutorialClearCutscene(inst);
            inst.subPhase = 6;
            inst.phaseAt = nowT;
            inst.playerLocked = true;
            inst.modalCheckedInjuries = false;
            inst.highlight = "injuries_panel";
            inst.highlightLabel = "Open Character (Char) to check your injuries";
            inst.hint = "Open your Character window to inspect your injuries, then close it";
            break;
        case 7:
            inst.subPhase = 8;
            tutorialShowCutscene(inst, "shore_dots_4", pName, playerId, "...", {}, true);
            break;
        case 8:
            inst.subPhase = 9;
            tutorialShowCutscene(inst, "shore_pip_dumped", pName, playerId, "/sad ...They probably dumped Pip, too...");
            break;
        case 9:
            inst.subPhase = 10;
            tutorialShowCutscene(inst, "shore_dots_5", pName, playerId, "...", {}, true);
            break;
        case 10:
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            if (player)
            {
                player->downedLeft = 0.0;
                player->downsSinceRest = 0;
                player->state.clear();
                player->stamina = 100.0;
                standUp(player);
                player->hurt = std::max(player->hurt, 35.0);
                player->speedCap = 0.5;
            }
            grantFindPipQuest(c, playerId, true);
            inst.subPhase = 11;
            inst.phaseAt = nowT;
            inst.journalRead = false;
            inst.highlight = "journal_btn";
            inst.highlightLabel = "Open your Journal (Jour) to view your new Find Pip quest";
            inst.hint = "Open your Journal (Jour) to read your new Find Pip entry";
            break;
        default:
            break;
        }
        updateMovementModes();
        if (c)
            sendSnapshot(c);
        return;
    }

    // ------------------------------------------------------------------
    // FIND PIP: Scripted Healer Arrival & First Clue Event (step == 10)
    // ------------------------------------------------------------------
    if (inst.origin == "find_pip_healer" && inst.step == 10)
    {
        auto* healer = world_.entity(inst.partnerId);
        const std::string healerName = healer ? healer->name : "Healer";
        switch (inst.subPhase)
        {
        case 1: // Player answered "What on earth happened to you?!" -> FREE HEAL + tailored response!
        {
            inst.lastReply = index; // 0 = "wrong crowd", 1 = "don't want to talk about it"
            if (player)
            {
                player->injuries.clear();
                player->hurt = 0.0;
                player->stamina = 100.0;
                player->downedLeft = 0.0;
                player->downsSinceRest = 0;
                player->speedCap = 1.0;
                player->state.clear();
                record(Character, playerId);
            }
            if (c)
                system(c, healerName + " cleans and binds your wounds with warm salve and fresh linen—free of charge. Your injuries are mended and your full speed has returned.");

            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const std::vector<std::string> nextChoices = {
                "Thank you... I'm... I'm looking for my friend.",
                "I appreciate the quiet. Has... anyone else come by tonight?",
            };
            if (index == 0)
            {
                tutorialShowCutscene(
                    inst, "healer_react_crowd", healerName, inst.partnerId,
                    "/sad Troubles down by the water have a way of leaving heavy marks... /concern Hold still while I wash and bind these gashes. Not a copper owed tonight—our doors stay open for folk dragged out of the bay.",
                    nextChoices);
            }
            else
            {
                tutorialShowCutscene(
                    inst, "healer_react_quiet", healerName, inst.partnerId,
                    "/stern Fair enough—I'm a healer, not a magistrate. Keep your secrets, pup. /concern Just hold still while I get these cuts stitched and salved. No charge tonight.",
                    nextChoices);
            }
            break;
        }
        case 2: // Deliver the FIRST REAL CLUE about Pip's whereabouts!
        {
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            if (index == 0)
            {
                tutorialShowCutscene(
                    inst, "healer_clue_friend", healerName, inst.partnerId,
                    "/concern Your friend? Wait—a wiry grey-brown wolf, bruised up and soaked to the bone? /normal I didn't tend him myself, but a Wharf boatman stopped in for salve not an hour ago and swore wharf crews hauled a limping young runner matching that description off the south pilings by the fish-stalls. /stern Said he wouldn't stay put—limped straight off north toward the Rag Market and the Sump alleys looking for someone. Try the Wharf pilings or ask around the Rag Market.");
            }
            else
            {
                tutorialShowCutscene(
                    inst, "healer_clue_quiet", healerName, inst.partnerId,
                    "/doubt Looking for someone else pulled from the bay? /normal Nobody else came through my door, no—but a Wharf boatman stopped in for cough-syrup an hour back and mentioned hauling a soaked, bruised-up grey-brown runner off the south pilings near the fish-stalls. /concern Said the lad was muttering about heading back toward the Rag Market and the Sump alleys to find someone. If that's who you're after, check around the Wharf pilings and the Rag Market.");
            }
            break;
        }
        case 3: // Warm send-off!
        {
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "healer_sendoff", healerName, inst.partnerId,
                "/satisfied You're mended and steady on your paws again—take a breath before you head back into the rain. Bright One keep you, and I hope you find who you're looking for.");
            break;
        }
        case 4: // Complete healer scene, unlock movement, and update Find Pip Journal + World Map search area!
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            const std::string savedHealerName = healerName;
            tutorials_.erase(it);

            if (auto* q = storylines_.find("find-pip-" + playerId); q && !q->steps.empty())
            {
                auto& st = q->steps[0];
                if (!st.objectives.empty() && !st.objectives[0].done())
                {
                    st.objectives[0].doneAt = now();
                    st.objectives[0].doneBy = playerId;
                }
                st.text = savedHealerName + " tended your wounds free of charge and gave you your first lead: "
                          "not an hour ago, Wharf folk hauled a soaked, limping grey-brown runner matching Pip off the pilings south of the fish-stalls. "
                          "He was heading north toward the Wharf warehouse alleys and The Knucklebones looking for you.";
                st.marker = {"w_ridgemere_0_1", "Search the Wharf pilings & south warehouse alleys for Pip", 180.0, 78.0, 42.0};
                if (st.objectives.size() >= 2)
                {
                    st.objectives[1].line = "Follow " + savedHealerName + "'s lead: search the south Wharf pilings and warehouse alleys for Pip (use Smell to catch his trail).";
                }
                q->lastActivity = now();
                storylines_.touch();
                journalViews_.erase(playerId);
                record(StoryBook);
            }
            updateMovementModes();
            if (c)
            {
                system(c, "Journal updated: Find Pip — " + savedHealerName + " mended your wounds and marked the south Wharf pilings & warehouse alleys on your World Map.");
                sendSnapshot(c);
            }
            return;
        }
        default:
            break;
        }
        updateMovementModes();
        if (c)
            sendSnapshot(c);
        return;
    }

    // ------------------------------------------------------------------
    // FIND PIP: Wharf Warehouse Alley — Discovering Pip's Body (step == 11)
    // ------------------------------------------------------------------
    if (inst.origin == "find_pip_body" && inst.step == 11)
    {
        switch (inst.subPhase)
        {
        case 0: // Quiet dread -> step closer and call out to Pip!
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialClearCutscene(inst);
            break;
        case 2: // Player called "...Pip? Hey—Pip, wake up!" -> silent realization!
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "pip_body_still", "", "",
                "He doesn't move. His coat is soaked through with bay-water and bruised from Watch clubs—and a shallow drag-trail in the wet grit leads straight back from the direction of The Knucklebones.",
                {}, true);
            break;
        case 3: // Emotional beat + choice!
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "pip_body_realize", pName, playerId,
                "/sad He dragged himself off the pilings... crawled half the way back toward the pub. And Crum's back door was still bolted shut.",
                {"Close his eyes. He deserved better than this alley.",
                 "Check his satchel—he was still holding onto something."});
            break;
        case 4: // Branching detail revealing Crum's wax-stamped tally / snapped latch-pin!
            inst.lastReply = index;
            inst.subPhase = 5;
            inst.phaseAt = nowT;
            if (index == 0)
            {
                tutorialShowCutscene(
                    inst, "pip_body_close_eyes", "", "",
                    "You gently close his eyes against the drizzle. Tucked inside his torn satchel is a sodden wine-tally stamped with Crum's tavern wax—and clutched in his stiff paw, a brass latch-pin snapped off The Knucklebones' back door.",
                    {}, true);
            }
            else
            {
                tutorialShowCutscene(
                    inst, "pip_body_satchel", "", "",
                    "Inside his sodden satchel sits Crum's wax-stamped wine tally—and gripped tight in his cold paw is a bent brass latch-pin snapped straight off The Knucklebones' back door.",
                    {}, true);
            }
            break;
        case 5: // Player's resolve -> Crum!
            inst.subPhase = 6;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "pip_body_resolve", pName, playerId,
                "/anger Crum bolted that latch and left us to the Watch. Now Pip's lying cold in the mud while he counts Syndicate silver behind his bar.",
                {"I'm going back to The Knucklebones. Crum owes for this.",
                 "No more talk. Crum's dead."});
            break;
        case 6: // Complete alley discovery -> point player straight to The Knucklebones to confront Crum!
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            const std::string bodyNpc = inst.partnerId;
            tutorials_.erase(it);
            if (!bodyNpc.empty())
                world_.removeInstanceNpc(bodyNpc);

            if (auto* q = storylines_.find("find-pip-" + playerId); q && !q->steps.empty())
            {
                auto& st = q->steps[0];
                if (st.objectives.size() >= 2 && !st.objectives[1].done())
                {
                    st.objectives[1].doneAt = now();
                    st.objectives[1].doneBy = playerId;
                }
                if (st.objectives.size() < 3)
                {
                    storylines::Objective ob3;
                    ob3.kind = "told";
                    ob3.line = "Return to The Knucklebones in the Sump and settle accounts with Crum.";
                    st.objectives.push_back(std::move(ob3));
                }
                st.text = "You found Pip dead in the shadowed warehouse alley behind the south Wharf pilings—soaked from the bay, clutching a brass latch-pin snapped off The Knucklebones' back door. Crum locked you both out to save his own skin and cut a deal with the Syndicate. Go back to The Knucklebones and settle accounts with Crum.";
                st.marker = {"w_ridgemere_0_1", "The Knucklebones — Confront Crum", 210.5, 67.5, 0.0};
                q->lastActivity = now();
                storylines_.touch();
                journalViews_.erase(playerId);
                record(StoryBook);
            }
            updateMovementModes();
            if (c)
            {
                system(c, "Journal updated: Find Pip — Pip didn't survive the bay. Return to The Knucklebones in the Sump and confront Crum.");
                sendSnapshot(c);
            }
            return;
        }
        default:
            break;
        }
        updateMovementModes();
        if (c)
            sendSnapshot(c);
        return;
    }

    // ------------------------------------------------------------------
    // FIND PIP: The Knucklebones Reckoning — Crum & Verrick (step == 12)
    // ------------------------------------------------------------------
    if (inst.origin == "find_pip_knucklebones" && inst.step == 12)
    {
        switch (inst.subPhase)
        {
        case 1: // Player confronted startled Crum -> Crum steps out from behind the bar!
            inst.lastReply = index;
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            tutorialClearCutscene(inst);
            break;
        case 3: // Player answered Crum's excuses -> Crum snaps & threatens them!
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "reckon_crum_snap", "Crum", inst.crumId,
                "/desperation I struck a deal with the Syndicate to keep this roof over my head! I ain't letting some half-drowned gutter-runner burn it down now! /anger Get out of my taproom—or I'll finish what the Watch started!",
                {"Try it, old wolf.",
                 "For Pip."});
            break;
        case 4: // Launch winnable fight against Crum right on the Knucklebones floor!
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 5;
            inst.phaseAt = nowT;
            if (auto* crum = world_.entity(inst.crumId))
            {
                crum->hurt = 35.0; // Fair, punchy, winnable solo fight!
                crum->stamina = 100.0;
                crum->downedLeft = 0.0;
            }
            world_.startTutorialBattle(playerId, inst.crumId);
            break;
        case 6: // Aftermath narration acknowledged -> Front door creaks open, Verrick enters!
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 7;
            inst.phaseAt = nowT;
            inst.soundKey = "verrick_door_" + std::to_string(++inst.seq);
            inst.soundCue = "doorKnock";
            inst.hasSoundPos = true;
            inst.soundX = 0.8;
            inst.soundY = 10.5;
            if (player)
                player->facing = 3.14159; // Turn west toward the front door!
            // Spawn Verrick Coalwhisker inside the doorway matching the real live Verrick!
            const Entity* realVerrick = world_.entity("rm_sump_broker_verrick");
            Appearance vLook = realVerrick ? Appearance(realVerrick->appearance)
                                           : sumpWolfLook("rm_sump_broker_verrick", false);
            inst.verrickId = "inst_verrick_" + inst.cellId;
            if (!world_.entity(inst.verrickId))
            {
                auto& v = world_.addInstanceNpc(inst.verrickId, "Verrick Coalwhisker", inst.cellId, {1.5, 10.5}, 0.0, vLook);
                v.description = realVerrick ? realVerrick->description
                                            : "A sleek charcoal wolf tapping a tarnished silver coin against his claw.";
                v.age = realVerrick ? realVerrick->age : 38;
                v.pace = 2;
            }
            break;
        }
        case 8: // Player reacted to Verrick -> Verrick introduces himself!
            inst.subPhase = 9;
            inst.phaseAt = nowT;
            if (index == 0)
            {
                tutorialShowCutscene(
                    inst, "reckon_verrick_intro", "Verrick Coalwhisker", inst.verrickId,
                    "/normal Verrick Coalwhisker. Sump Syndicate. /satisfied Crum came crawling to my table begging for protection after you two brought the Watch down on his door.");
            }
            else
            {
                tutorialShowCutscene(
                    inst, "reckon_verrick_easy", "Verrick Coalwhisker", inst.verrickId,
                    "/amused Easy, pup—save your teeth for the folks who actually paid for your beating. /stern Verrick Coalwhisker, Sump Syndicate. Crum begged me for a seat after the Watch raided his taproom.");
            }
            break;
        case 9: // Verrick glances down at Crum -> cold assessment!
            inst.subPhase = 10;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "reckon_verrick_crum", "Verrick Coalwhisker", inst.verrickId,
                "/doubt Frankly, I had my doubts about a barkeep who bolts the back latch on his own runners. /amused Bad for morale. Worse for business.");
            break;
        case 10: // Verrick offers you Crum's open slot & launches the Syndicate hook!
            inst.subPhase = 11;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "reckon_verrick_offer", "Verrick Coalwhisker", inst.verrickId,
                "/satisfied You, on the other paw... crawled out of Ridgemere Bay half-dead, tracked your friend down, and settled your own ledger. /normal Looks like I suddenly have an empty spot on The Knucklebones' slate—and a lot of Watch badges that need buying. Want the job?",
                {"Slide the coin over. Let's make the Watch pay.",
                 "I need air first. Keep the coin warm."});
            break;
        case 11: // Verrick's closing beat based on whether the player accepted immediately!
            inst.lastReply = index; // 0 = take job immediately (starts Act I), 1 = hold off for now
            inst.subPhase = 12;
            inst.phaseAt = nowT;
            if (index == 0)
            {
                tutorialShowCutscene(
                    inst, "reckon_verrick_accept", "Verrick Coalwhisker", inst.verrickId,
                    "/happy Good answer. /stern Take this black coin—start small: lift a Heights signet ring off the Bell-Step, collect from Orla Rainworth, and help me buy a Watch sergeant's badge. Welcome to the Sump Syndicate.");
            }
            else
            {
                tutorialShowCutscene(
                    inst, "reckon_verrick_defer", "Verrick Coalwhisker", inst.verrickId,
                    "/amused Fair enough—catch your breath. /normal This taproom is mine now. When you're ready to stop bleeding for scraps and start collecting, come speak with me at the back table.");
            }
            break;
        case 12: // Complete Find Pip, transition cleanly into live The Knucklebones, and kick off Act I if accepted!
        {
            const bool startSyndicateAct1 = (inst.lastReply == 0);
            const std::string oldInstCell = inst.cellId;
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            tutorials_.erase(it);

            if (auto* q = storylines_.find("find-pip-" + playerId); q && !q->steps.empty())
            {
                auto& st = q->steps[0];
                for (auto& ob : st.objectives)
                {
                    if (!ob.done())
                    {
                        ob.doneAt = now();
                        ob.doneBy = playerId;
                    }
                }
                st.text = startSyndicateAct1
                    ? "You settled accounts with Crum on the flagstones of The Knucklebones. Verrick Coalwhisker stepped in, took over the pub for the Sump Syndicate, and handed you a tarnish-black coin—pulling you straight into Act I: Dirt Under the Claws."
                    : "You settled accounts with Crum on the flagstones of The Knucklebones. Verrick Coalwhisker stepped in to claim the pub for the Sump Syndicate and left an open offer waiting whenever you speak with him at the back table.";
                st.marker = {};
                q->state = "completed";
                q->lastActivity = now();
                storylines_.touch();
                journalViews_.erase(playerId);
                record(StoryBook);
            }

            // Transition player cleanly into the live open-world Knucklebones right beside live Verrick!
            Vec2 liveSpot{4.5, 10.5};
            Vec2 walkable{};
            if (world_.findWalkableNear("r2_the_knucklebones", liveSpot, walkable))
                liveSpot = walkable;
            world_.teleport(playerId, "r2_the_knucklebones", liveSpot.x, liveSpot.y);
            if (auto* p = world_.entity(playerId))
            {
                p->velocity = {};
                p->path.clear();
                p->hurt = 0.0;
                p->downedLeft = 0.0;
                p->stamina = 100.0;
                p->speedCap = 1.0;
                p->injuries.clear();
                if (const auto* rv = world_.entity("rm_sump_broker_verrick"); rv && rv->cellId == "r2_the_knucklebones")
                    p->facing = std::atan2(rv->position.y - p->position.y, rv->position.x - p->position.x);
                record(Character, playerId);
            }
            // Remove the private reckoning instance if no other party players remain inside.
            bool anyLeft = false;
            for (const Entity* e : world_.entitiesIn(oldInstCell))
                if (e && !e->npc)
                {
                    anyLeft = true;
                    break;
                }
            if (!anyLeft)
                world_.removeInstanceCell(oldInstCell);

            if (startSyndicateAct1)
            {
                // Seamlessly start Sump Syndicate Campaign Act I: Dirt Under the Claws natively!
                startSumpCampaignAct(c, playerId, 1, false);
                if (c)
                    system(c, "Quest Completed: Find Pip — Crum is dead and you took Verrick Coalwhisker's coin. Sump Syndicate Campaign — Act I: Dirt Under the Claws has begun!");
            }
            else if (c)
            {
                system(c, "Quest Completed: Find Pip — Crum is dead. Speak with Verrick Coalwhisker here in The Knucklebones whenever you're ready to take his job.");
            }
            updateMovementModes();
            if (c)
                sendSnapshot(c);
            return;
        }
        default:
            break;
        }
        updateMovementModes();
        if (c)
            sendSnapshot(c);
        return;
    }
}

void Game::grantFindPipQuest(Connection* c, const std::string& playerId, bool announce)
{
    const std::string qId = "find-pip-" + playerId;
    if (storylines_.find(qId))
        return;

    storylines::Storyline q;
    q.id = qId;
    q.kind = "personal";
    q.source = "storykeeper";
    q.owner = playerId;
    q.title = "Find Pip";
    q.premise = "The Watch beat you both down inside The Knucklebones and dumped you in Ridgemere Bay. Recover from your wounds and find out what happened to Pip.";
    q.state = "running";
    q.began = now();
    q.lastActivity = now();
    q.participants[playerId] = {now(), -1};
    q.tracking.insert(playerId);
    storylines::Step st;
    st.title = "Find Pip";
    st.text = "You washed up cut and limping along the shoreline south of Ridgemere Bay. Your injuries cut your speed in half until tended or rested. Follow the shore north back into Ridgemere, tend your wounds at a healer or infirmary, and ask around the Sump and Rag Market for any word of Pip.";
    st.marker = {"w_ridgemere_0_0", "Ridgemere Healers & Infirmaries", 250.0, 248.0, 75.0};
    storylines::Objective ob1;
    ob1.kind = "told";
    ob1.line = "Open the World Map (M), zoom in on Ridgemere, and head to a healer or infirmary to mend your injuries.";
    st.objectives.push_back(std::move(ob1));
    storylines::Objective ob2;
    ob2.kind = "told";
    ob2.line = "Search the Sump and Rag Market for any sign of Pip.";
    st.objectives.push_back(std::move(ob2));
    q.steps.push_back(std::move(st));
    storylines_.add(std::move(q));
    journalViews_.erase(playerId);
    record(StoryBook);

    if (announce && c)
        system(c, "NEW QUEST: Find Pip — Open your Journal (Jour) to review your new quest, then use the World Map (M) to find a healer in Ridgemere.");
}

void Game::finishPlayableTutorial(Connection* c, const std::string& playerId, bool skipped)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    if (it->second.origin == "gifted_keepers_clerk")
    {
        finishKeepersTutorial(c, playerId, skipped);
        return;
    }
    if (it->second.origin == "quickened_warden_outpost")
    {
        finishWardenTutorial(c, playerId, skipped);
        return;
    }
    if (it->second.origin == "normal_wagon_guard")
    {
        finishWatchTutorial(c, playerId, skipped);
        return;
    }
    const TutorialInstance inst = it->second;
    tutorials_.erase(it);
    world_.endTutorialBattle(playerId);
    if (!inst.partnerId.empty())
    {
        parties_.releaseCompanion(inst.partnerId);
        if (inst.origin == "find_pip_body" || inst.partnerId.rfind("inst_sump_", 0) == 0 ||
            inst.partnerId.rfind("inst_keepers_", 0) == 0 || inst.partnerId.rfind("inst_warden_", 0) == 0 ||
            inst.partnerId.rfind("inst_watch_", 0) == 0)
            world_.removeInstanceNpc(inst.partnerId);
    }
    if (inst.crumId.rfind("inst_sump_", 0) == 0 || inst.crumId.rfind("inst_keepers_", 0) == 0 ||
        inst.crumId.rfind("inst_warden_", 0) == 0 || inst.crumId.rfind("inst_watch_", 0) == 0)
        world_.removeInstanceNpc(inst.crumId);
    if (inst.verrickId.rfind("inst_warden_", 0) == 0 || inst.verrickId.rfind("inst_watch_", 0) == 0)
        world_.removeInstanceNpc(inst.verrickId);
    for (const auto& g : inst.guardIds)
        if (g.rfind("inst_sump_", 0) == 0 || g.rfind("inst_keepers_", 0) == 0 ||
            g.rfind("inst_warden_", 0) == 0 || g.rfind("inst_watch_", 0) == 0)
            world_.removeInstanceNpc(g);

    // Ensure the player never misses their starting kit if they skipped early.
    if (auto* p = world_.entity(playerId))
    {
        const auto* purse = world_.society().account(playerId);
        if ((!purse || Society::stock(*purse, "satchel") <= 0) && world_.society().canCreate(playerId, "satchel", 1))
        {
            world_.society().create(playerId, "satchel", 1, "starting travel kit");
            if (skipped && (!p->worn.count("chest_left") || p->worn["chest_left"].empty()))
                p->worn["chest_left"] = "satchel";
        }
        if ((!purse || Society::stock(*purse, "leg_guards") <= 0) && world_.society().canCreate(playerId, "leg_guards", 1))
        {
            world_.society().create(playerId, "leg_guards", 1, "starting travel kit");
            if (skipped && (!p->worn.count("paws") || p->worn["paws"].empty()))
                p->worn["paws"] = "leg_guards";
        }
        const int haveMeals = purse ? Society::stock(*purse, "meal") : 0;
        if (haveMeals < 2 && world_.society().canCreate(playerId, "meal", 2 - haveMeals))
            world_.society().create(playerId, "meal", 2 - haveMeals, "starting travel kit");
    }

    // If still inside an instance cell (e.g., player skipped), safely move to a guaranteed walkable live tile FIRST!
    bool teleportedOut = false;
    if (const auto* p = world_.entity(playerId); p && p->cellId.rfind("inst_", 0) == 0)
    {
        const std::string oldInst = p->cellId;
        std::string destCell;
        Vec2 destPos{};
        bool found = false;
        if (world_.findWalkableNear("w_ridgemere_0_2", {100.5, 238.5}, destPos))
        {
            destCell = "w_ridgemere_0_2";
            found = true;
        }
        else if (world_.findWalkableNear("w_ridgemere_0_1", {168.5, 239.5}, destPos))
        {
            destCell = "w_ridgemere_0_1";
            found = true;
        }
        else if (world_.findWalkableNear("exterior", {20.5, 16.5}, destPos))
        {
            destCell = "exterior";
            found = true;
        }
        else if (!inst.returnCell.empty() && world_.findWalkableNear(inst.returnCell, inst.returnPos, destPos))
        {
            destCell = inst.returnCell;
            found = true;
        }
        if (found && world_.teleport(playerId, destCell, destPos.x, destPos.y).ok)
        {
            world_.removeInstanceCell(oldInst);
            teleportedOut = true;
        }
    }
    else if (!inst.cellId.empty() && inst.cellId.rfind("inst_", 0) == 0)
    {
        world_.removeInstanceCell(inst.cellId);
    }

    if (auto* p = world_.entity(playerId))
    {
        p->downedLeft = 0.0;
        p->downsSinceRest = 0;
        p->state.clear();
        p->stamina = 100.0;
        standUp(p);
        if (skipped || teleportedOut)
        {
            p->velocity = {};
            p->path.clear();
        }
        if (skipped)
        {
            p->hurt = 0.0;
            p->speedCap = 1.0;
        }
        else
        {
            // Keep the real Injured half-speed status without dragging passively-recovered health backwards!
            p->hurt = std::max(p->hurt, 35.0);
            p->speedCap = 0.5;
        }
    }

    const bool hadQuest = storylines_.find("find-pip-" + playerId) != nullptr;
    grantFindPipQuest(c, playerId, false);

    updateMovementModes();
    if (c)
    {
        if (skipped)
            system(c, "Skipped Out of the Sump. You step onto the shore south of Ridgemere with your starting kit. Quest added: Find Pip (open Journal to review).");
        else if (!hadQuest)
            system(c, "NEW QUEST: Find Pip — Head north into Ridgemere to mend your wounds at a healer and search the Sump and Rag Market for any word of Pip.");
        sendSnapshot(c);
    }
}

void Game::abandonPlayableTutorial(const std::string& playerId)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    // Disconnecting during the Keepers Gifted opening grants starter kit + Bridge Quest safely!
    if (it->second.origin == "gifted_keepers_clerk" && it->second.step >= 21 && it->second.step <= 23)
    {
        finishKeepersTutorial(clientOf(playerId), playerId, true);
        return;
    }
    if (it->second.origin == "quickened_warden_outpost" && it->second.step >= 25 && it->second.step <= 27)
    {
        finishWardenTutorial(clientOf(playerId), playerId, true);
        return;
    }
    if (it->second.origin == "normal_wagon_guard" && it->second.step >= 29 && it->second.step <= 31)
    {
        finishWatchTutorial(clientOf(playerId), playerId, true);
        return;
    }
    const TutorialInstance inst = it->second;
    tutorials_.erase(it);
    world_.endTutorialBattle(playerId);
    bool otherInCell = false;
    if (inst.cellId.rfind("inst_warden_", 0) == 0 || inst.cellId.rfind("inst_watch_", 0) == 0)
    {
        for (const Entity* e : world_.entitiesIn(inst.cellId))
            if (e && !e->npc && e->id != playerId) { otherInCell = true; break; }
    }
    if (!inst.partnerId.empty())
    {
        parties_.releaseCompanion(inst.partnerId);
        if (inst.origin == "find_pip_body" || inst.partnerId.rfind("inst_sump_", 0) == 0 ||
            inst.partnerId.rfind("inst_keepers_", 0) == 0 ||
            (!otherInCell && (inst.partnerId.rfind("inst_warden_", 0) == 0 || inst.partnerId.rfind("inst_watch_", 0) == 0)))
            world_.removeInstanceNpc(inst.partnerId);
    }
    if (inst.crumId.rfind("inst_sump_", 0) == 0 || inst.crumId.rfind("inst_keepers_", 0) == 0 ||
        (!otherInCell && (inst.crumId.rfind("inst_warden_", 0) == 0 || inst.crumId.rfind("inst_watch_", 0) == 0)))
        world_.removeInstanceNpc(inst.crumId);
    if (!otherInCell && (inst.verrickId.rfind("inst_warden_", 0) == 0 || inst.verrickId.rfind("inst_watch_", 0) == 0))
        world_.removeInstanceNpc(inst.verrickId);
    for (const auto& g : inst.guardIds)
        if (g.rfind("inst_sump_", 0) == 0 || g.rfind("inst_keepers_", 0) == 0 ||
            (!otherInCell && (g.rfind("inst_warden_", 0) == 0 || g.rfind("inst_watch_", 0) == 0)))
            world_.removeInstanceNpc(g);
    if (const auto* p = world_.entity(playerId); p && p->cellId.rfind("inst_", 0) == 0)
    {
        const std::string oldInst = p->cellId;
        Vec2 destPos{};
        if (!inst.returnCell.empty() && world_.findWalkableNear(inst.returnCell, inst.returnPos, destPos) &&
            world_.teleport(playerId, inst.returnCell, destPos.x, destPos.y).ok)
        {
            bool anyLeft = false;
            for (const Entity* e : world_.entitiesIn(oldInst))
                if (e && !e->npc) { anyLeft = true; break; }
            if (!anyLeft)
                world_.removeInstanceCell(oldInst);
        }
    }
}

bool Game::enterHealerInstance(const std::string& playerId, const Door& door)
{
    const auto* srcCell = world_.cell(door.cellId);
    const auto* targetCell = world_.cell(door.targetCell);
    if (!srcCell || !srcCell->outdoors || !targetCell || targetCell->outdoors)
        return false;
    if (!isHealerCell(targetCell->id, targetCell->name))
        return false;

    // Shared instance key: players in the same party share one healer clinic instance; solo players get their own!
    const auto* party = parties_.of(playerId);
    const std::string groupKey = party ? party->id : playerId;
    const std::string instId = "inst_healer_" + targetCell->id + "_" + groupKey;

    const auto hasOpenFindPipHealer = [&](const std::string& who) {
        const auto* q = storylines_.find("find-pip-" + who);
        return q && !q->steps.empty() && !q->steps[0].objectives.empty() && !q->steps[0].objectives[0].done();
    };
    bool needNightHealer = hasOpenFindPipHealer(playerId);
    if (!needNightHealer && party)
        for (const auto& m : party->members)
            if (hasOpenFindPipHealer(m))
                needNightHealer = true;

    const double hour = std::fmod(world_.calendarDays() * 24.0, 24.0);
    const bool daytime = hour >= 6.0 && hour < 19.0;

    if (!world_.cell(instId))
    {
        if (!world_.cloneIndoorInstance(targetCell->id, instId))
            return false;

        // Spawn a dedicated schedule-free instance healer NPC during daytime hours OR when the player/party still
        // needs the Find Pip healer arrival scene (never respawning at night after that interaction is already done!).
        if (daytime || needNightHealer)
        {
            const Entity* tmpl = nullptr;
            for (const auto& cid : healerCandidatesFor(targetCell->id))
            {
                if (const auto* cand = world_.entity(cid))
                {
                    tmpl = cand;
                    break;
                }
            }
            const std::string npcId = "inst_healer_npc_" + instId;
            const std::string npcName = tmpl ? tmpl->name : "Abbey Healer";
            const Appearance npcLook = tmpl ? tmpl->appearance : sumpWolfLook(npcId, false, true);
            const auto* ic = world_.cell(instId);
            Vec2 spot = ic ? Vec2{ic->width * 0.5, ic->height * 0.5} : healerDutySpotFor(targetCell->id);
            Vec2 walkable{};
            if (world_.findWalkableNear(instId, spot, walkable))
                spot = walkable;
            if (std::hypot(spot.x - door.arrival.x, spot.y - door.arrival.y) < 2.2 && ic)
            {
                Vec2 alt{ic->width * 0.5, door.arrival.y < ic->height * 0.5 ? ic->height * 0.65 : ic->height * 0.35};
                if (world_.findWalkableNear(instId, alt, walkable))
                    spot = walkable;
            }
            auto& h = world_.addInstanceNpc(npcId, npcName, instId, spot,
                                            std::atan2(door.arrival.y - spot.y, door.arrival.x - spot.x), npcLook);
            h.description = tmpl ? tmpl->description : "A calm, lantern-lit healer tending the infirmary cots.";
            h.age = tmpl ? tmpl->age : 48;
            h.activity = daytime ? "tending the infirmary" : "tending the night watch";
            h.pace = 2;
        }
        // Inside The Sump Infirmary, also station Gorm Plankgate (the Warden Order's coastal Eye) 24/7
        // so Wardens descending from Whitefang Outpost can always reach him day or night!
        if (targetCell->id == "rm_the_sump_infirmary")
        {
            const std::string gormId = "inst_healer_gorm_" + instId;
            if (!world_.entity(gormId))
            {
                const Entity* liveGorm = world_.entity("rm_gorm_plankgate");
                const auto* ic = world_.cell(instId);
                Vec2 gSpot = ic ? Vec2{ic->width * 0.72, ic->height * 0.32} : Vec2{12.5, 3.5};
                Vec2 walkable{};
                if (world_.findWalkableNear(instId, gSpot, walkable))
                    gSpot = walkable;
                const Appearance gLook = liveGorm ? Appearance(*liveGorm->appearance)
                                                  : sumpWolfLook(gormId, false, true, "male");
                auto& g = world_.addInstanceNpc(gormId, "Gorm Plankgate", instId, gSpot,
                                                std::atan2(door.arrival.y - gSpot.y, door.arrival.x - gSpot.x), gLook);
                g.description = liveGorm ? liveGorm->description
                                         : "A weathered coastal wolf keeping quiet watch from the back desk of the Sump Infirmary—the Warden Order's coastal Eye.";
                g.age = liveGorm ? liveGorm->age : 55;
                g.activity = "keeping quiet ledger watch";
                g.pace = 2;
            }
        }
    }

    world_.cancelTravel(playerId);
    const auto moved = world_.teleport(playerId, instId, door.arrival.x, door.arrival.y);
    if (!moved.ok)
        return false;
    if (auto* p = world_.entity(playerId))
    {
        p->velocity = {};
        p->path.clear();
        if (const auto* ic = world_.cell(instId))
            p->facing = std::atan2(ic->height * 0.5 - p->position.y, ic->width * 0.5 - p->position.x);
    }
    updateMovementModes();
    if (auto* c = clientOf(playerId))
        sendSnapshot(c);
    return true;
}

bool Game::enterKnucklebonesReckoning(const std::string& playerId, const Door& door)
{
    const auto* srcCell = world_.cell(door.cellId);
    const auto* targetCell = world_.cell(door.targetCell);
    if (!srcCell || !srcCell->outdoors || !targetCell || targetCell->outdoors)
        return false;
    if (targetCell->id != "r2_the_knucklebones")
        return false;

    const auto needsReckoning = [&](const std::string& who) {
        const auto* q = storylines_.find("find-pip-" + who);
        return q && q->state == "running" && !q->steps.empty() && q->steps[0].objectives.size() >= 3 &&
               q->steps[0].objectives[1].done() && !q->steps[0].objectives[2].done();
    };
    const auto* party = parties_.of(playerId);
    bool active = needsReckoning(playerId);
    if (!active && party)
        for (const auto& m : party->members)
            if (needsReckoning(m))
                active = true;
    if (!active)
        return false;

    const std::string groupKey = party ? party->id : playerId;
    const std::string instId = "inst_knucklebones_reckoning_" + groupKey;
    if (!world_.cell(instId))
    {
        if (!world_.cloneIndoorInstance("r2_the_knucklebones", instId))
            return false;
        const std::string crumId = "inst_crum_" + instId;
        auto& crum = world_.addInstanceNpc(crumId, "Crum", instId, {8.5, 6.5}, 3.14159,
                                           sumpWolfLook("crum_tutorial_" + playerId, false, true));
        crum.description = "An older, broad-muzzled grey wolf nervously tallying silver beside the Knucklebones bar.";
        crum.age = 58;
        crum.pace = 2;
        crum.activity = "wiping down the bar";
    }

    world_.cancelTravel(playerId);
    const auto moved = world_.teleport(playerId, instId, 1.5, 10.5);
    if (!moved.ok)
        return false;
    if (auto* p = world_.entity(playerId))
    {
        p->velocity = {};
        p->path.clear();
        p->facing = 0.0; // Face east into the quiet taproom!
    }
    updateMovementModes();
    if (auto* c = clientOf(playerId))
        sendSnapshot(c);
    return true;
}

void Game::healerArrivalTick(double real)
{
    (void)real;
    const double nowT = world_.time();

    // 1. Clean up any party-shared healer clinic or Knucklebones reckoning instances that now have zero players inside.
    std::vector<std::string> emptyClinics;
    for (const auto& [cid, cell] : world_.cells())
    {
        if (cid.rfind("inst_healer_", 0) != 0 && cid.rfind("inst_knucklebones_reckoning_", 0) != 0)
            continue;
        bool occupied = false;
        for (const Entity* e : world_.entitiesIn(cid))
            if (e && !e->npc)
            {
                occupied = true;
                break;
            }
        if (!occupied)
            emptyClinics.push_back(cid);
    }
    for (const auto& cid : emptyClinics)
        world_.removeInstanceCell(cid);

    // 2. Launch the startled healer arrival & first-clue scene inside an instanced clinic for players on Find Pip!
    for (auto* conn : clients_)
    {
        if (!conn || conn->entityId.empty())
            continue;
        const std::string& playerId = conn->entityId;
        auto* player = world_.entity(playerId);
        if (!player || player->dead || world_.inBattle(playerId))
            continue;
        if (player->cellId.rfind("inst_healer_", 0) != 0)
            continue;

        auto* q = storylines_.find("find-pip-" + playerId);
        if (!q || q->steps.empty() || q->steps[0].objectives.empty() || q->steps[0].objectives[0].done())
            continue;

        if (const auto tit = tutorials_.find(playerId); tit != tutorials_.end())
        {
            if (tit->second.origin == "find_pip_healer")
                continue; // Already running!
            if (tit->second.step == 3 && tit->second.subPhase >= 11)
                tutorials_.erase(tit);
            else
                continue;
        }

        Entity* healer = world_.entity("inst_healer_npc_" + player->cellId);
        if (!healer)
            continue;

        TutorialInstance inst;
        inst.origin = "find_pip_healer";
        inst.title = "Find Pip";
        inst.cellId = player->cellId;
        inst.step = 10;
        inst.subPhase = 0;
        inst.totalSteps = 1;
        inst.phaseAt = nowT;
        inst.playerLocked = true;
        inst.partnerId = healer->id;

        world_.cancelTravel(playerId);
        player->velocity = {};
        player->path.clear();
        standUp(player);
        healer->velocity = {};
        healer->path.clear();
        standUp(healer);
        healer->facing = std::atan2(player->position.y - healer->position.y, player->position.x - healer->position.x);

        tutorials_[playerId] = std::move(inst);
        updateMovementModes();
        sendSnapshot(conn);
    }
}

void Game::findPipQuestTick(double real)
{
    (void)real;
    const double nowT = world_.time();
    for (auto* conn : clients_)
    {
        if (!conn || conn->entityId.empty())
            continue;
        const std::string& playerId = conn->entityId;
        auto* player = world_.entity(playerId);
        if (!player || player->dead || world_.inBattle(playerId))
            continue;
        if (tutorials_.count(playerId))
            continue;

        auto* q = storylines_.find("find-pip-" + playerId);
        if (!q || q->state != "running" || q->steps.empty())
            continue;
        const auto& obs = q->steps[0].objectives;

        // Trigger A: Entering the shadowed Wharf warehouse dead-end alley at (174.5, 80.5) while on Objective 1 -> Discover Pip's body!
        if (player->cellId == "w_ridgemere_0_1" && obs.size() >= 2 && obs[0].done() && !obs[1].done())
        {
            if (std::hypot(player->position.x - 174.5, player->position.y - 80.5) <= 4.8)
            {
                const std::string bodyId = "inst_pip_body_" + playerId;
                if (!world_.entity(bodyId))
                {
                    auto& pipBody = world_.addInstanceNpc(bodyId, "Pip", "w_ridgemere_0_1", {173.2, 80.5}, 0.4,
                                                          sumpWolfLook("pip_tutorial_" + playerId, false, false, "male"));
                    pipBody.description = "Pip lies motionless against the damp warehouse stones, coat soaked with bay-water.";
                    pipBody.age = 22;
                    pipBody.state = "downed";
                    pipBody.posture = "lying";
                    pipBody.hurt = 100.0;
                    pipBody.downedLeft = 999.0;
                }
                TutorialInstance inst;
                inst.origin = "find_pip_body";
                inst.title = "Find Pip";
                inst.cellId = "w_ridgemere_0_1";
                inst.step = 11;
                inst.subPhase = 0;
                inst.totalSteps = 1;
                inst.phaseAt = nowT;
                inst.playerLocked = true;
                inst.partnerId = bodyId;
                inst.downedGuards.insert(bodyId);

                world_.cancelTravel(playerId);
                player->velocity = {};
                player->path.clear();
                standUp(player);
                player->facing = std::atan2(80.5 - player->position.y, 173.2 - player->position.x);

                tutorialShowCutscene(
                    inst, "pip_body_dread", "", "",
                    "The smell hits you before your eyes adjust to the alley gloom—harbour brine, wet fur, and the sharp iron tang of old blood.",
                    {}, true);
                tutorials_[playerId] = std::move(inst);
                updateMovementModes();
                sendSnapshot(conn);
                continue;
            }
        }

        // Trigger B: Entering the private Knucklebones reckoning instance while on Objective 2 -> Confront Crum!
        if (player->cellId.rfind("inst_knucklebones_reckoning_", 0) == 0 && obs.size() >= 3 && obs[1].done() && !obs[2].done())
        {
            const std::string crumId = "inst_crum_" + player->cellId;
            auto* crum = world_.entity(crumId);
            if (!crum)
                continue;

            TutorialInstance inst;
            inst.origin = "find_pip_knucklebones";
            inst.title = "The Knucklebones Reckoning";
            inst.cellId = player->cellId;
            inst.returnCell = "w_ridgemere_0_1";
            inst.returnPos = {209.5, 67.5};
            inst.step = 12;
            inst.subPhase = 0;
            inst.totalSteps = 1;
            inst.phaseAt = nowT;
            inst.playerLocked = true;
            inst.crumId = crumId;
            inst.soundKey = "kb_reckon_door_" + std::to_string(++inst.seq);
            inst.soundCue = "doorRattle";
            inst.hasSoundPos = true;
            inst.soundX = 0.8;
            inst.soundY = 10.5;
            tutorialTriggerFade(inst, "in", "", "", 1200);

            world_.cancelTravel(playerId);
            player->velocity = {};
            player->path.clear();
            standUp(player);
            player->facing = 0.0;
            crum->velocity = {};
            crum->path.clear();
            crum->facing = std::atan2(player->position.y - crum->position.y, player->position.x - crum->position.x);

            tutorials_[playerId] = std::move(inst);
            updateMovementModes();
            sendSnapshot(conn);
        }
    }
}

void Game::tutorialTick(double real)
{
    healerArrivalTick(real);
    findPipQuestTick(real);
    sumpCampaignTick(real);
    keepersTutorialTick(real);
    keepersCampaignTick(real);
    wardenTutorialTick(real);
    wardenCampaignTick(real);
    watchTutorialTick(real);
    watchCampaignTick(real);
    if (tutorials_.empty())
        return;

    const double nowT = world_.time();

    for (auto& [playerId, inst] : tutorials_)
    {
        auto* player = world_.entity(playerId);
        Connection* conn = clientOf(playerId);
        if (!player)
            continue;

        // Keep any defeated tutorial Watch foes permanently downed on the cobbles (never standing back up).
        for (const auto& dgId : inst.downedGuards)
        {
            if (auto* dg = world_.entity(dgId))
            {
                dg->downedLeft = 999.0;
                dg->state = "downed";
                dg->posture = "lying";
                dg->hurt = 100.0;
                dg->velocity = {};
                dg->path.clear();
            }
        }

        // ==================================================================
        // ACT 1 (step == 0): Rain fade-in, Pip walks up, Crate, Guided Equip, Party Invite
        // ==================================================================
        if (inst.step == 0)
        {
            auto* pip = world_.entity(inst.partnerId);
            const double elapsed = nowT - inst.phaseAt;
            const double distPip = pip ? std::hypot(player->position.x - pip->position.x, player->position.y - pip->position.y) : 99.0;

            if (inst.subPhase == 0 && pip)
            {
                // Let the slow rain fade-in settle (~1.6s) while the player orients themselves,
                // then Pip walks steadily up the alley from afar (51.5,30.5 -> 51.5,23.5 -> 47.8,23.5)!
                if (elapsed >= 1.6)
                {
                    Vec2 walkGoal = (pip->position.y > 24.0) ? Vec2{51.5, 23.5} : Vec2{47.8, 23.5};
                    if (stepToward(*pip, walkGoal, 2.2, real) && pip->position.x <= 48.2 && pip->position.y <= 24.0)
                    {
                        pip->facing = std::atan2(player->position.y - pip->position.y,
                                                 player->position.x - pip->position.x);
                        inst.subPhase = 1;
                        inst.phaseAt = nowT;
                        tutorialShowCutscene(inst, "pip_wake_1", "Pip", inst.partnerId,
                                             "/surprise Well look who rejoined the living. /satisfied Another minute and I'd have checked your pockets myself.");
                        if (conn)
                            sendSnapshot(conn);
                    }
                }
            }
            else if (inst.subPhase >= 1 && inst.subPhase <= 9 && pip)
            {
                // Pip watches the player warmly through dialogue, crate looting, equipping, and party invite.
                pip->velocity = {};
                pip->facing = turnToward(pip->facing, std::atan2(player->position.y - pip->position.y,
                                                                 player->position.x - pip->position.x),
                                         real * 4.0);
            }
            else if (inst.subPhase == 10 && pip)
            {
                // Pip moves to the mouth of the south alley (51.5, 27.6), pausing if player falls behind so he stays in sight!
                const bool atMouth = pip->position.x >= 51.1;
                const bool atAlley = pip->position.y >= 27.2;
                if (!atAlley)
                {
                    Vec2 goal = !atMouth ? Vec2{51.5, 24.5} : Vec2{51.5, 27.6};
                    if (distPip <= 3.8)
                        stepToward(*pip, goal, 2.0, real);
                    else
                    {
                        pip->velocity = {};
                        pip->facing = turnToward(pip->facing, std::atan2(player->position.y - pip->position.y,
                                                                         player->position.x - pip->position.x),
                                                 real * 4.5);
                    }
                }
                else
                {
                    pip->velocity = {};
                    pip->facing = turnToward(pip->facing, std::atan2(player->position.y - pip->position.y,
                                                                     player->position.x - pip->position.x),
                                             real * 4.5);
                    if (distPip <= 3.3 && world_.lineOfSight(inst.cellId, player->position, pip->position))
                    {
                        inst.step = 1;
                        inst.subPhase = 0;
                        inst.phaseAt = nowT;
                        inst.hint.clear();
                        tutorialShowCutscene(inst, "pip_sneak_warn", "Pip", inst.partnerId,
                                             "/anxious Hey! Don't forget to sneak around! There's guards about!");
                        if (conn)
                            sendSnapshot(conn);
                    }
                }
            }
            continue;
        }

        // ==================================================================
        // ACT 2 (step == 1): Sneak, Lone Stationary Guard 2v1, Reinforcements Chase to Knucklebones
        // ==================================================================
        if (inst.step == 1)
        {
            auto* pip = world_.entity(inst.partnerId);
            auto* g1 = world_.entity(inst.guardIds[0]);
            const double elapsed = nowT - inst.phaseAt;
            // Ensure Pip stays registered in the player's party throughout Act 2 so sneaking visibility always holds.
            if (pip && !parties_.together(playerId, inst.partnerId))
                parties_.addCompanion(playerId, {inst.partnerId, playerId, "story", 0, world_.calendarDays(), 0, false});

            if (inst.subPhase == 1)
            {
                // Waiting for player to click SNEAK [X]!
                if (player->posture == "crouching")
                {
                    if (pip)
                        pip->posture = "crouching";
                    inst.highlight.clear();
                    inst.highlightLabel.clear();
                    inst.subPhase = 2;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(inst, "pip_lead_west", "Pip", inst.partnerId,
                                         "/alert Alright, you lead on! Get us out and to the west. Just make sure nobody picks up on us.");
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 3)
            {
                // Player sneaks down to the mouth (bottom) of the alleyway -> Pip stops them to smell & listen first!
                if (pip)
                {
                    pip->posture = player->posture == "crouching" ? "crouching" : "standing";
                    Vec2 followTarget = {51.5, std::max(27.6, player->position.y - 1.3)};
                    if (std::hypot(followTarget.x - pip->position.x, followTarget.y - pip->position.y) > 0.65)
                        stepToward(*pip, followTarget, 2.3, real);
                    else
                        pip->velocity = {};
                }
                if (player->position.y >= 30.8)
                {
                    // Lock player movement tucked cleanly at the mouth of the alley while crouched,
                    // and spawn the ONE Watch Guard to the east (right) to stride right-to-left past them!
                    inst.playerLocked = true;
                    player->position.y = std::min(player->position.y, 31.4);
                    player->posture = "crouching";
                    player->velocity = {};
                    player->path.clear();
                    if (pip)
                    {
                        pip->posture = "crouching";
                        pip->velocity = {};
                    }
                    if (!world_.entity(inst.guardIds[0]))
                    {
                        auto& g1New = world_.addInstanceNpc(inst.guardIds[0], "Watch Guard", inst.cellId,
                                                            {54.8, 34.0}, 3.14159, sumpWolfLook(inst.guardIds[0], true));
                        g1New.description = "A lone Ridgemere Watch guard patrolling the rain-slick Sump lane.";
                        g1New.pace = 2;
                        g1New.hurt = 44.0;
                        g1New.stamina = 75.0;
                    }
                    inst.subPhase = 31;
                    inst.phaseAt = nowT;
                    inst.usedSmell = false;
                    inst.usedListen = false;
                    inst.hint.clear();
                    tutorialShowCutscene(inst, "pip_wait_listen", "Pip", inst.partnerId,
                                         "/anxious Wait, listen first... /alert Use SMELL and LISTEN — hold still and let your senses warn you before we step out.");
                    updateMovementModes();
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 33 && g1)
            {
                // Player has SMELL + LISTEN active and stays locked/still at the alley mouth while the ONE Watch Guard
                // walks right-to-left (east -> west) across the Sump lane and stops at (41.5, 34.0), facing west (away)!
                player->velocity = {};
                player->path.clear();
                player->posture = "crouching";
                if (pip)
                {
                    pip->posture = "crouching";
                    pip->velocity = {};
                }
                const bool reachedPost = stepToward(*g1, {41.5, 34.0}, 1.65, real);
                g1->facing = 3.14159; // Keep facing west the entire walk and at his post
                if (conn && nowT - inst.lastSnapshotPush >= 0.55)
                {
                    inst.lastSnapshotPush = nowT;
                    sendSnapshot(conn);
                }
                if (reachedPost)
                {
                    g1->velocity = {};
                    g1->facing = 3.14159;
                    g1->pace = 3;
                    inst.playerLocked = false;
                    inst.subPhase = 4;
                    inst.phaseAt = nowT;
                    inst.hint.clear();
                    tutorialShowCutscene(inst, "pip_spot_guard", "Pip", inst.partnerId,
                                         "/concern That one's just standing there. Come on, let's take him!");
                    updateMovementModes();
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 5)
            {
                // Pip sneaks smoothly right behind the player as they creep west toward THAT same lone guard!
                if (pip)
                {
                    pip->posture = player->posture == "crouching" ? "crouching" : "standing";
                    Vec2 followTarget = (player->position.y < 32.0)
                                            ? Vec2{51.5, std::max(27.6, player->position.y - 1.3)}
                                            : Vec2{std::min(51.5, player->position.x + 1.4), 34.0};
                    if (std::hypot(followTarget.x - pip->position.x, followTarget.y - pip->position.y) > 0.65)
                        stepToward(*pip, followTarget, 2.3, real);
                    else
                        pip->velocity = {};
                }
                if (g1 && std::hypot(player->position.x - g1->position.x, player->position.y - g1->position.y) <= 3.3)
                {
                    // Player walked up behind the lone guard -> he spins around to notice them!
                    inst.subPhase = 6;
                    inst.phaseAt = nowT;
                    player->velocity = {};
                    player->path.clear();
                    g1->facing = std::atan2(player->position.y - g1->position.y, player->position.x - g1->position.x);
                    tutorialShowCutscene(inst, "guard_spotted", "Watch Guard", inst.guardIds[0],
                                         "/alert Hey! Who's sneaking around back here!");
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 7)
            {
                // Waiting for the winnable 2v1 lone-guard fight to finish.
                if (elapsed >= 1.2 && !world_.inBattle(playerId))
                {
                    const bool won = g1 && (g1->downedLeft > 0.0 || g1->hurt >= 80.0) && player->downedLeft <= 0.0;
                    if (!won)
                    {
                        world_.reviveTutorialEntity(playerId, 100.0);
                        world_.reviveTutorialEntity(inst.partnerId, 100.0);
                        world_.reviveTutorialEntity(inst.guardIds[0], 56.0);
                        if (g1)
                            g1->hurt = 44.0;
                        if (pip)
                            pip->leaderId = playerId;
                        inst.phaseAt = nowT + 2.5;
                        world_.startTutorialBattle(playerId, inst.guardIds[0]);
                        updateMovementModes();
                        if (conn)
                            sendSnapshot(conn);
                    }
                    else
                    {
                        if (g1)
                        {
                            inst.downedGuards.insert(inst.guardIds[0]);
                            g1->downedLeft = 999.0;
                            g1->state = "downed";
                            g1->posture = "lying";
                            g1->hurt = 100.0;
                            g1->velocity = {};
                            g1->path.clear();
                        }
                        player->hurt = 0.0;
                        player->downedLeft = 0.0;
                        player->stamina = 100.0;
                        player->velocity = {};
                        player->path.clear();
                        if (pip)
                        {
                            pip->leaderId.clear();
                            pip->hurt = 0.0;
                            pip->downedLeft = 0.0;
                            pip->stamina = 100.0;
                        }
                        // Ensure player & Pip stand cleanly in the open Sump street (never wedged on a wall after combat!).
                        if (player->position.y < 33.1 || player->position.y > 35.4)
                        {
                            Vec2 openSpot{};
                            if (world_.findWalkableNear(inst.cellId, {player->position.x, 34.0}, openSpot))
                                player->position = openSpot;
                        }
                        player->transitioned = true;
                        // Spawn chasing Watch guards further east down the wide open street!
                        auto& g2 = world_.addInstanceNpc(inst.guardIds[1], "Watch Guard", inst.cellId,
                                                         {53.0, 34.0}, 3.14159, sumpWolfLook(inst.guardIds[1], true));
                        g2.description = "A Ridgemere Watch guard rushing down the lane after hearing the scuffle.";
                        g2.pace = 3;
                        auto& g3 = world_.addInstanceNpc(inst.guardIds[2], "Watch Guard", inst.cellId,
                                                         {54.5, 34.8}, 3.14159, sumpWolfLook(inst.guardIds[2], true));
                        g3.description = "A Ridgemere Watch guard pursuing close behind.";
                        g3.pace = 3;

                        inst.subPhase = 8;
                        inst.phaseAt = nowT;
                        inst.playerLocked = true;
                        tutorialShowCutscene(inst, "guard_heard", "Watch Guard", inst.guardIds[1],
                                             "/alert Hey! I heard fighting!");
                        updateMovementModes();
                        if (conn)
                            sendSnapshot(conn);
                    }
                }
            }
            else if (inst.subPhase == 10)
            {
                // Chase to The Knucklebones front door (28.0, 30.5)!
                // Pip sprints ahead around the wide open corners, pausing if too far ahead so he guides the player cleanly.
                if (pip)
                {
                    static const std::vector<Vec2> pipRoute = {
                        {36.5, 34.0}, {36.5, 37.5}, {26.5, 37.5}, {26.5, 31.0},
                    };
                    Vec2 pGoal = pipRoute.back();
                    if (pip->position.x > 37.2)
                        pGoal = pipRoute[0];
                    else if (pip->position.y < 36.8 && pip->position.x > 32.0)
                        pGoal = pipRoute[1];
                    else if (pip->position.x > 27.6)
                        pGoal = pipRoute[2];
                    else
                        pGoal = pipRoute[3];

                    const double leadDist = std::hypot(pip->position.x - player->position.x, pip->position.y - player->position.y);
                    if (leadDist <= 5.5)
                        stepToward(*pip, pGoal, 3.6, real);
                    else
                    {
                        pip->velocity = {};
                        pip->facing = turnToward(pip->facing, std::atan2(player->position.y - pip->position.y,
                                                                         player->position.x - pip->position.x),
                                                 real * 5.0);
                    }
                }

                // Chasing guards steadily follow behind the player (~1.35 t/s — tense pursuit, easily outrunnable!).
                if (!world_.inBattle(playerId))
                {
                    // Never trap the player in a 5-minute downed timer during the chase: shake off and grant escape grace!
                    if (player->downedLeft > 0.0)
                    {
                        player->downedLeft = 0.0;
                        player->state.clear();
                        player->hurt = std::min(player->hurt, 35.0);
                        player->stamina = 100.0;
                        player->pace = std::max(player->pace, 6);
                        standUp(player);
                        if (pip)
                        {
                            pip->downedLeft = 0.0;
                            pip->state.clear();
                            pip->hurt = 0.0;
                            standUp(pip);
                        }
                        inst.spottedGraceUntil = std::max(inst.spottedGraceUntil, nowT + 10.0);
                    }
                    for (int gi : {1, 2})
                    {
                        auto* cg = world_.entity(inst.guardIds[gi]);
                        if (!cg)
                            continue;
                        if (cg->downedLeft > 0.0 || cg->hurt >= 85.0)
                        {
                            inst.downedGuards.insert(cg->id);
                            continue;
                        }
                        // During escape grace (after a fight/yield), hold guards briefly so the player can bolt!
                        if (nowT < inst.spottedGraceUntil)
                        {
                            cg->velocity = {};
                            continue;
                        }
                        // Navigate cleanly around the tavern corners behind the player.
                        Vec2 cGoal = player->position;
                        if (cg->position.x > 37.5 && player->position.y > 35.5)
                            cGoal = {36.5, 34.0};
                        else if (cg->position.x > 31.0 && cg->position.y < 36.8 && player->position.x < 31.0)
                            cGoal = {36.5, 37.5};
                        else if (cg->position.x > 28.0 && player->position.y < 34.5 && player->position.x < 29.0)
                            cGoal = {26.5, 37.5};
                        stepToward(*cg, cGoal, gi == 1 ? 1.35 : 1.20, real);

                        // If a guard actually catches up to the player, a fight opens!
                        if (std::hypot(player->position.x - cg->position.x, player->position.y - cg->position.y) <= 1.65)
                        {
                            cg->hurt = 45.0;
                            if (pip)
                                pip->leaderId = playerId;
                            inst.spottedGraceUntil = nowT + 12.0;
                            world_.startTutorialBattle(cg->id, playerId);
                            updateMovementModes();
                            if (conn)
                                sendSnapshot(conn);
                            break;
                        }
                    }
                }
                else
                {
                    // Refresh escape grace continuously while fighting so yielding/finishing always gives a clean getaway!
                    inst.spottedGraceUntil = nowT + 10.0;
                }

                // Reached The Knucklebones front door (28.0, 30.5) -> enter Act 3 (Closed Knucklebones Pub)!
                if (!world_.inBattle(playerId) &&
                    std::hypot(player->position.x - 28.0, player->position.y - 30.5) <= 2.5)
                {
                    const std::string oldCell = inst.cellId;
                    const std::string pubCell = "inst_knucklebones_" + playerId;
                    const std::string pubDesc =
                        "The Knucklebones — chairs stacked on tables, shutters barred, rain drumming against the timber door.";
                    if (world_.createInstanceCell(pubCell, "The Knucklebones (Closed)", closedKnucklebonesInterior(),
                                                  false, Weather::Rain, 0.35, 0.5, pubDesc) &&
                        world_.teleport(playerId, pubCell, 10.5, 13.0).ok)
                    {
                        if (auto* p = world_.entity(playerId))
                        {
                            p->posture = "lying";
                            p->postureRemaining = 0.0;
                            p->postureTarget.clear();
                            p->downedLeft = 0.0;
                            p->downsSinceRest = 0;
                            p->state.clear();
                            p->facing = -1.5708;
                            p->velocity = {};
                            p->path.clear();
                            p->hurt = 0.0;
                            p->stamina = 100.0;
                            p->injuries.clear();
                        }
                        // Move Pip into the closed pub collapsed right beside the player!
                        if (auto* p2 = world_.entity(inst.partnerId))
                        {
                            p2->cellId = pubCell;
                            p2->position = {11.8, 13.0};
                            p2->posture = "lying";
                            p2->postureRemaining = 0.0;
                            p2->postureTarget.clear();
                            p2->downedLeft = 0.0;
                            p2->state.clear();
                            p2->hurt = 0.0;
                            p2->stamina = 100.0;
                            p2->facing = -1.5708;
                            p2->velocity = {};
                            p2->path.clear();
                            p2->leaderId.clear();
                        }
                        // Spawn Crum (older wolf) in the back room (16.5, 3.5)!
                        auto& crum = world_.addInstanceNpc(inst.crumId, "Crum", pubCell, {16.5, 3.5}, 3.14159,
                                                           sumpWolfLook(inst.crumId, false, true));
                        crum.description = "An older, broad-muzzled grey wolf wiping rain-spotted paws on an apron.";
                        crum.age = 58;
                        crum.pace = 2;

                        // Cleanly remove old Sump alley instance now that player & Pip are inside the pub!
                        world_.removeInstanceCell(oldCell);
                        inst.cellId = pubCell;
                        inst.downedGuards.clear();
                        inst.step = 2;
                        inst.subPhase = 0;
                        inst.phaseAt = nowT;
                        inst.playerLocked = true;
                        inst.hint.clear();
                        inst.highlight.clear();
                        inst.highlightLabel.clear();
                        tutorialTriggerFade(inst, "in", "", "", 1200);
                        updateMovementModes();
                        if (conn)
                            sendSnapshot(conn);
                    }
                }
            }
            continue;
        }

        // ==================================================================
        // ACT 3 (step == 2): Inside The Knucklebones (Closed Pub & Unwinnable Arrest)
        // ==================================================================
        if (inst.step == 2)
        {
            auto* pip = world_.entity(inst.partnerId);
            auto* crum = world_.entity(inst.crumId);
            const double elapsed = nowT - inst.phaseAt;

            if (inst.subPhase == 0 && crum)
            {
                // Crum walks out from the back room (16.5,3.5) -> doorway (13.5,3.5) -> (11.5,7.5)!
                if (elapsed >= 0.7)
                {
                    Vec2 cGoal = (crum->position.x > 12.2 && crum->position.y < 5.0)
                                     ? Vec2{11.5, 3.5}
                                     : Vec2{11.5, 7.5};
                    if (stepToward(*crum, cGoal, 2.0, real) && crum->position.y >= 7.2)
                    {
                        crum->facing = 1.5708; // Face south toward the collapsed pair
                        inst.subPhase = 1;
                        inst.phaseAt = nowT;
                        tutorialShowCutscene(inst, "kb_crum_closed", "Crum", inst.crumId, "/anger HEY! We're closed!");
                        if (conn)
                            sendSnapshot(conn);
                    }
                }
            }
            else if (inst.subPhase == 4 && pip && crum)
            {
                // Pip gets up and moves over to Crum!
                if (stepToward(*pip, {11.5, 9.2}, 2.4, real))
                {
                    pip->facing = -1.5708;
                    inst.subPhase = 5;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(inst, "kb_pip_single_guard", "Pip", inst.partnerId,
                                         "/happy Sure did! Only had to deal with a single guard on our way ov-");
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 16)
            {
                // Dramatic short pause after 8-bit door knocking while everyone faces the front door!
                if (elapsed >= 1.85)
                {
                    // Spawn Watch Captain behind the closed northeast partition so his portrait is live without spoiling IN SIGHT!
                    auto& g2 = world_.addInstanceNpc(inst.guardIds[1], "Watch Captain", inst.cellId,
                                                     {20.5, 1.5}, -1.5708, sumpWolfLook(inst.guardIds[1], true));
                    g2.description = "A hardened Ridgemere Watch captain gripping an iron blade.";
                    inst.subPhase = 17;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(inst, "kb_guard_openup", "Watch Captain", inst.guardIds[1],
                                         "/anger Open up! We know you're in there!");
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 19)
            {
                // Crum bolts quickly out the back door (11.0, 2.0) and vanishes; stand the player up to follow Pip!
                if (crum)
                {
                    if (stepToward(*crum, {11.0, 2.0}, 4.2, real))
                    {
                        world_.removeInstanceNpc(inst.crumId);
                        standUp(player);
                        inst.subPhase = 20;
                        inst.phaseAt = nowT;
                    }
                }
                else
                {
                    standUp(player);
                    inst.subPhase = 20;
                    inst.phaseAt = nowT;
                }
            }
            else if (inst.subPhase == 20 && pip)
            {
                // Both Pip and the player scramble together toward the back door right after Crum!
                bool pipThere = stepToward(*pip, {11.0, 2.4}, 3.6, real);
                bool playerThere = player ? stepToward(*player, {10.2, 3.6}, 3.5, real) : true;
                if (playerThere && player)
                    player->facing = -1.5708;
                if (pipThere && (playerThere || elapsed >= 3.2))
                {
                    pip->facing = -1.5708;
                    if (player)
                    {
                        player->velocity = {};
                        player->facing = -1.5708;
                    }
                    tutorialSpeak(inst.partnerId, "/concern Hey!");
                    tutorialTriggerSound(inst, "doorRattle", true, 11.0, 1.5);
                    inst.subPhase = 21;
                    inst.phaseAt = nowT;
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 21 && pip)
            {
                // Short pause after "Hey!" -> Pip tries the locked back door again: "/fear It's locked!!"
                if (elapsed >= 1.35)
                {
                    tutorialSpeak(inst.partnerId, "/fear It's locked!!");
                    tutorialTriggerSound(inst, "doorRattle", true, 11.0, 1.5);
                    inst.subPhase = 215;
                    inst.phaseAt = nowT;
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 215 && pip)
            {
                // Let the player read "It's locked!!" -> then the front door bursts open and three Watch guards pour in!
                if (elapsed >= 1.45)
                {
                    inst.subPhase = 22;
                    inst.phaseAt = nowT;
                    pip->facing = 1.5708;
                    if (player)
                        player->facing = 1.5708;
                    tutorialTriggerSound(inst, "doorKnock", true, 11.0, 14.2);
                    if (auto* g2 = world_.entity(inst.guardIds[1]))
                    {
                        g2->position = {11.0, 13.8};
                        g2->facing = -1.5708;
                    }
                    auto& g3 = world_.addInstanceNpc(inst.guardIds[2], "Watch Guard", inst.cellId,
                                                     {10.0, 13.5}, -1.5708, sumpWolfLook(inst.guardIds[2], true));
                    g3.description = "An armed Ridgemere Watch guard with drawn steel.";
                    auto& g4 = world_.addInstanceNpc(inst.guardIds[3], "Watch Enforcer", inst.cellId,
                                                     {12.2, 13.5}, -1.5708, sumpWolfLook(inst.guardIds[3], true));
                    g4.description = "A heavy-shouldered Watch enforcer blocking the front door.";
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 22)
            {
                // Three armed guards pour in from the front doorway while Pip and the player stand cornered at the rear door!
                bool g2In = true, g3In = true, g4In = true;
                if (auto* g2 = world_.entity(inst.guardIds[1]))
                    g2In = stepToward(*g2, {11.0, 7.6}, 3.2, real);
                if (auto* g3 = world_.entity(inst.guardIds[2]))
                    g3In = stepToward(*g3, {9.2, 8.2}, 3.2, real);
                if (auto* g4 = world_.entity(inst.guardIds[3]))
                    g4In = stepToward(*g4, {12.8, 8.2}, 3.2, real);
                if (pip)
                    pip->facing = 1.5708;
                if (player)
                {
                    player->velocity = {};
                    player->facing = 1.5708;
                }

                if ((g2In && g3In && g4In) || elapsed >= 3.0)
                {
                    inst.subPhase = 23;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(inst, "kb_guard2_there", "Watch Captain", inst.guardIds[1],
                                         "/anger There you are!");
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 27)
            {
                // Unwinnable arrest fight: only end once BOTH Pip AND the player are knocked out!
                const bool playerDown = (player->downedLeft > 0.0 || player->hurt >= 98.0);
                const bool pipDown = (!pip || pip->downedLeft > 0.0 || pip->hurt >= 98.0);
                const bool done = !world_.inBattle(playerId) || (playerDown && pipDown);
                if (elapsed >= 1.2 && done)
                {
                    inst.unwinnableFight = false;
                    inst.playerLocked = true;
                    inst.subPhase = 275;
                    inst.phaseAt = nowT;
                    // Slow dramatic fade-out to black before clearing the pub and showing the title card.
                    tutorialTriggerFade(inst, "out", "", "", 2800);
                    updateMovementModes();
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 275 && elapsed >= 2.95)
            {
                // Screen is now 100% black: cleanly erase the battle, teleport to the shoreline, remove the pub,
                // apply injuries, and display "RUN AGAINST THE WORLD" which then lifts directly onto the shoreline!
                world_.endTutorialBattle(playerId);
                const std::string oldPub = inst.cellId;
                parties_.releaseCompanion(inst.partnerId);

                std::string shoreCell;
                Vec2 shorePos{};
                if (world_.findWalkableNear("w_ridgemere_0_2", {100.5, 238.5}, shorePos))
                    shoreCell = "w_ridgemere_0_2";
                else if (world_.findWalkableNear("w_ridgemere_0_1", {168.5, 239.5}, shorePos))
                    shoreCell = "w_ridgemere_0_1";
                else if (world_.findWalkableNear("exterior", {20.5, 16.5}, shorePos))
                    shoreCell = "exterior";
                else if (!inst.returnCell.empty() && world_.findWalkableNear(inst.returnCell, inst.returnPos, shorePos))
                    shoreCell = inst.returnCell;

                if (!shoreCell.empty() && world_.teleport(playerId, shoreCell, shorePos.x, shorePos.y).ok)
                {
                    world_.removeInstanceCell(oldPub);
                    inst.cellId = shoreCell;
                }

                // Inflict real cuts & bruises + half-speed injury cap (never leaving stale 'downed' state)!
                if (auto* p = world_.entity(playerId))
                {
                    p->downedLeft = 0.0;
                    p->downsSinceRest = 0;
                    p->state.clear();
                    p->hurt = 62.0;
                    p->stamina = 48.0;
                    p->posture = "lying";
                    p->postureRemaining = 0.0;
                    p->postureTarget.clear();
                    p->speedCap = 0.5;
                    p->velocity = {};
                    p->path.clear();

                    auto addWound = [&](const char* type, int sev, const char* side) {
                        auto inj = injury::given(type, sev, side, "the Ridgemere Watch");
                        inj.id = std::string("tut-sump-") + type + "-" + playerId;
                        inj.gotDay = world_.calendarDays();
                        injury::give(p->injuries, inj);
                    };
                    addWound("deep_gash", 2, "");
                    addWound("cut_foreleg", 2, "left");
                    addWound("bruised_ribs", 2, "");
                }

                inst.step = 3;
                inst.subPhase = 0;
                inst.phaseAt = nowT;
                inst.playerLocked = true;
                tutorialTriggerFade(inst, "title", "RUN AGAINST THE WORLD", "", 4800);
                updateMovementModes();
                if (conn)
                    sendSnapshot(conn);
            }
            continue;
        }

        // ==================================================================
        // ACT 4 (step == 3): South Ridgemere Shoreline Awakening & Injuries Check
        // ==================================================================
        if (inst.step == 3)
        {
            const double elapsed = nowT - inst.phaseAt;
            if (inst.subPhase == 0 && elapsed >= 5.6)
            {
                inst.subPhase = 1;
                inst.phaseAt = nowT;
                tutorialShowCutscene(inst, "shore_dots_1", player->name, playerId, "...", {}, true);
                if (conn)
                    sendSnapshot(conn);
            }
            else if (inst.subPhase == 5 && elapsed >= 5.0)
            {
                // 5 seconds of slow staggered movement elapsed -> freeze & exclaim "...Pip!?"!
                inst.subPhase = 55;
                inst.phaseAt = nowT;
                inst.playerLocked = true;
                inst.hint.clear();
                player->velocity = {};
                player->path.clear();
                tutorialShowCutscene(inst, "shore_pip_bang", player->name, playerId, "/fear ...Pip!?");
                updateMovementModes();
                if (conn)
                    sendSnapshot(conn);
            }
            continue;
        }

        // ==================================================================
        // FIND PIP: Scripted Healer Arrival Scene (step == 10)
        // ==================================================================
        if (inst.origin == "find_pip_healer" && inst.step == 10)
        {
            auto* healer = world_.entity(inst.partnerId);
            const double elapsed = nowT - inst.phaseAt;
            if (!healer || player->cellId != inst.cellId)
            {
                inst.playerLocked = false;
                continue;
            }
            player->velocity = {};
            player->path.clear();
            if (inst.subPhase == 0)
            {
                // Healer hurries over from behind the counter/cots toward the injured wolf in the doorway!
                const double dist = std::hypot(player->position.x - healer->position.x, player->position.y - healer->position.y);
                if (dist > 1.75 && elapsed < 3.0)
                {
                    stepToward(*healer, player->position, 2.5, real);
                    player->facing = turnToward(player->facing, std::atan2(healer->position.y - player->position.y,
                                                                           healer->position.x - player->position.x),
                                                real * 5.0);
                }
                else
                {
                    healer->velocity = {};
                    healer->facing = std::atan2(player->position.y - healer->position.y, player->position.x - healer->position.x);
                    player->facing = std::atan2(healer->position.y - player->position.y, healer->position.x - player->position.x);
                    inst.subPhase = 1;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(
                        inst, "healer_startled", healer->name, healer->id,
                        "/surprise Bright One's mercy—come in, come in! Don't stand in the doorway dripping blood and bay-water! /concern What on earth happened to you?!",
                        {"I fell into some trouble with the wrong crowd...",
                         "I don't want to talk about it."});
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else
            {
                healer->velocity = {};
                healer->path.clear();
                healer->facing = turnToward(healer->facing, std::atan2(player->position.y - healer->position.y,
                                                                       player->position.x - healer->position.x),
                                            real * 4.5);
            }
            continue;
        }

        // ==================================================================
        // FIND PIP: Wharf Warehouse Alley Body Discovery (step == 11)
        // ==================================================================
        if (inst.origin == "find_pip_body" && inst.step == 11)
        {
            const double elapsed = nowT - inst.phaseAt;
            if (player->cellId != inst.cellId)
            {
                inst.playerLocked = false;
                continue;
            }
            if (inst.subPhase == 1)
            {
                // Player steps slowly forward beside Pip's motionless form before calling out!
                Vec2 targetSpot{174.6, 80.5};
                const double dist = std::hypot(targetSpot.x - player->position.x, targetSpot.y - player->position.y);
                if (dist > 0.35 && elapsed < 2.2)
                {
                    stepToward(*player, targetSpot, 1.5, real);
                }
                else
                {
                    player->velocity = {};
                    player->path.clear();
                    player->facing = std::atan2(80.5 - player->position.y, 173.2 - player->position.x);
                    inst.subPhase = 2;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(inst, "pip_body_call", player->name, playerId,
                                         "/concern ...Pip? Hey—Pip, wake up!");
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else
            {
                player->velocity = {};
                player->path.clear();
                player->facing = turnToward(player->facing, std::atan2(80.5 - player->position.y, 173.2 - player->position.x),
                                            real * 4.0);
            }
            continue;
        }

        // ==================================================================
        // FIND PIP: The Knucklebones Reckoning — Crum & Verrick (step == 12)
        // ==================================================================
        if (inst.origin == "find_pip_knucklebones" && inst.step == 12)
        {
            auto* crum = world_.entity(inst.crumId);
            auto* verrick = !inst.verrickId.empty() ? world_.entity(inst.verrickId) : nullptr;
            const double elapsed = nowT - inst.phaseAt;
            if (player->cellId != inst.cellId)
            {
                inst.playerLocked = false;
                continue;
            }
            if (inst.subPhase == 0)
            {
                // Player takes two deliberate steps into the quiet taproom; Crum looks up startled from the bar!
                Vec2 standSpot{3.5, 10.5};
                const double dist = std::hypot(standSpot.x - player->position.x, standSpot.y - player->position.y);
                if (dist > 0.25 && elapsed < 2.2)
                {
                    stepToward(*player, standSpot, 1.6, real);
                    if (crum)
                        crum->facing = turnToward(crum->facing, std::atan2(player->position.y - crum->position.y,
                                                                           player->position.x - crum->position.x),
                                                  real * 5.0);
                }
                else
                {
                    player->velocity = {};
                    player->path.clear();
                    if (crum)
                        player->facing = std::atan2(crum->position.y - player->position.y, crum->position.x - player->position.x);
                    inst.subPhase = 1;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(
                        inst, "reckon_crum_startled", "Crum", inst.crumId,
                        "/surprise Wait—who let you in?! /fear ...You?! The Watch swore they threw you both in the bay!",
                        {"You locked the back door on us, Crum. Pip didn't make it.",
                         "Turns out bay-water doesn't drown everyone. Where's Pip, Crum?"});
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 2 && crum)
            {
                // Crum steps out from behind the bar counter onto the open taproom floor (6.5, 10.5)!
                Vec2 fightSpot{6.5, 10.5};
                const double dist = std::hypot(fightSpot.x - crum->position.x, fightSpot.y - crum->position.y);
                if (dist > 0.35 && elapsed < 3.0)
                {
                    stepToward(*crum, fightSpot, 2.2, real);
                    player->facing = turnToward(player->facing, std::atan2(crum->position.y - player->position.y,
                                                                           crum->position.x - player->position.x),
                                                real * 5.0);
                }
                else
                {
                    crum->velocity = {};
                    crum->path.clear();
                    crum->facing = std::atan2(player->position.y - crum->position.y, player->position.x - crum->position.x);
                    player->facing = std::atan2(crum->position.y - player->position.y, crum->position.x - player->position.x);
                    inst.subPhase = 3;
                    inst.phaseAt = nowT;
                    const std::vector<std::string> replyChoices = {
                        "He dragged himself back to your alley bleeding out. And you didn't even open the latch.",
                        "Save your breath. You sold us out to buy yourself a Syndicate seat.",
                    };
                    if (inst.lastReply == 0)
                    {
                        tutorialShowCutscene(
                            inst, "reckon_crum_excuse", "Crum", inst.crumId,
                            "/anxious Look—I didn't ask the Watch to bash your skulls in! /anger You two jumped a uniformed guard and dragged the whole patrol straight to my door! What was I supposed to do, let them burn my pub?!",
                            replyChoices);
                    }
                    else
                    {
                        tutorialShowCutscene(
                            inst, "reckon_crum_cold", "Crum", inst.crumId,
                            "/fear If the pup drowned, that's on his own thick head! /indignant He bragged about knocking down a Watchman right in my taproom! I had to save my own hide!",
                            replyChoices);
                    }
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 5)
            {
                // Waiting for the winnable fight against Crum to conclude!
                if (elapsed >= 1.2 && !world_.inBattle(playerId))
                {
                    const bool won = player->downedLeft <= 0.0 && player->hurt < 99.0;
                    if (!won)
                    {
                        // Clean instant retry if Crum somehow got lucky — never soft-lock!
                        world_.reviveTutorialEntity(playerId, 100.0);
                        world_.reviveTutorialEntity(inst.crumId, 65.0);
                        if (crum)
                            crum->hurt = 35.0;
                        inst.phaseAt = nowT + 1.5;
                        world_.startTutorialBattle(playerId, inst.crumId);
                        updateMovementModes();
                        if (conn)
                            sendSnapshot(conn);
                    }
                    else
                    {
                        if (crum)
                        {
                            inst.downedGuards.insert(inst.crumId);
                            crum->downedLeft = 999.0;
                            crum->state = "downed";
                            crum->posture = "lying";
                            crum->hurt = 100.0;
                            crum->velocity = {};
                            crum->path.clear();
                        }
                        player->hurt = std::min(player->hurt, 15.0);
                        player->downedLeft = 0.0;
                        player->stamina = 100.0;
                        player->velocity = {};
                        player->path.clear();
                        inst.playerLocked = true;
                        inst.subPhase = 6;
                        inst.phaseAt = nowT;
                        tutorialShowCutscene(
                            inst, "reckon_aftermath", "", "",
                            "The taproom falls dead quiet. Crum lies motionless beside an overturned stool, scattered silver rolling slowly across the flagstones.",
                            {}, true);
                        updateMovementModes();
                        if (conn)
                            sendSnapshot(conn);
                    }
                }
            }
            else if (inst.subPhase == 7 && verrick)
            {
                // Verrick Coalwhisker strolls calmly in from the front doorway toward Crum's body!
                Vec2 stopSpot = {std::clamp(player->position.x - 1.6, 2.2, 5.2), 10.5};
                if (std::hypot(stopSpot.x - player->position.x, stopSpot.y - player->position.y) < 1.3)
                    stopSpot = {3.2, 11.2};
                const double dist = std::hypot(stopSpot.x - verrick->position.x, stopSpot.y - verrick->position.y);
                if (dist > 0.3 && elapsed < 3.0)
                {
                    stepToward(*verrick, stopSpot, 1.8, real);
                    player->facing = turnToward(player->facing, std::atan2(verrick->position.y - player->position.y,
                                                                           verrick->position.x - player->position.x),
                                                real * 4.5);
                }
                else
                {
                    verrick->velocity = {};
                    verrick->path.clear();
                    verrick->facing = std::atan2(player->position.y - verrick->position.y, player->position.x - verrick->position.x);
                    player->facing = std::atan2(verrick->position.y - player->position.y, verrick->position.x - player->position.x);
                    inst.subPhase = 8;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(
                        inst, "reckon_verrick_enter", "Verrick Coalwhisker", inst.verrickId,
                        "/amused Well. Saves me a rather dull conversation.",
                        {"Who in the Dark One's name are you?",
                         "If you're with Crum, you're next."});
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase != 5)
            {
                player->velocity = {};
                player->path.clear();
                if (verrick)
                {
                    verrick->velocity = {};
                    verrick->path.clear();
                    verrick->facing = turnToward(verrick->facing, std::atan2(player->position.y - verrick->position.y,
                                                                             player->position.x - verrick->position.x),
                                                 real * 4.0);
                }
            }
            continue;
        }
    }
}

json::Value Game::tutorialView(const std::string& playerId) const
{
    const auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return json::Value();
    const auto& inst = it->second;
    auto o = json::Value::object();
    o.add("origin", inst.origin);
    o.add("title", inst.title);
    std::string loc = inst.step == 2 ? "The Knucklebones" : (inst.step == 3 ? "Ridgemere Bay — South Shore" : "Ridgemere — The Sump");
    if (inst.origin == "find_pip_healer")
    {
        if (const auto* hc = world_.cell(inst.cellId); hc && !hc->name.empty())
            loc = hc->name;
        else
            loc = "The House of Mending";
    }
    else if (inst.origin == "find_pip_body")
        loc = "Ridgemere — Wharf Warehouse Alley";
    else if (inst.origin == "find_pip_knucklebones")
        loc = "The Knucklebones";
    else if (inst.step == 20 || inst.step == 24 || inst.step == 28 || inst.step == 32)
    {
        if (const auto* sc = world_.cell(inst.cellId); sc && !sc->name.empty())
            loc = sc->name;
        else
            loc = "Ridgemere";
    }
    else if (inst.step == 21 || inst.step == 23)
        loc = "The Cathedral of Ridgemere";
    else if (inst.step == 22)
        loc = "The Cathedral of Ridgemere, the crypt";
    else if (inst.step == 25 || inst.step == 27)
        loc = "Whitefang Warden Outpost";
    else if (inst.step == 26)
        loc = "Whitefang Mountain Pass";
    else if (inst.step == 29)
        loc = "The Rainward Road — Wagon Camp";
    else if (inst.step == 30)
        loc = "The Rainward Road — Creek Crossing";
    else if (inst.step == 31)
        loc = "Northgate Road — Ridgemere";
    o.add("location", loc);
    o.add("subtitle", inst.step == 20
                          ? "The Velvet Noose"
                          : inst.step == 24
                                ? "The Gospel of Fire or Silence"
                                : inst.step == 28
                                      ? "The Black-and-Silver Reckoning"
                                      : inst.step == 32
                                            ? "The Siege of Ridgemere"
                                            : (inst.step >= 21 && inst.step <= 23)
                                                  ? "By Candle and Ribbon"
                                                  : (inst.step >= 25 && inst.step <= 27)
                                                        ? "Under the Silver Hem"
                                                        : (inst.step >= 29 && inst.step <= 31)
                                                              ? "Ashes of the Escort Wagon"
                                                              : ((inst.origin == "find_pip_healer" || inst.origin == "find_pip_body" || inst.origin == "find_pip_knucklebones")
                                                                     ? "Find Pip"
                                                                     : "Sump Thief Opening"));
    const int shownStep = (inst.step >= 21 && inst.step <= 23) ? (inst.step - 20)
                        : (inst.step >= 25 && inst.step <= 27) ? (inst.step - 24)
                        : (inst.step >= 29 && inst.step <= 31) ? (inst.step - 28)
                        : (inst.step == 20 || inst.step == 24 || inst.step == 28 || inst.step == 32) ? 1
                        : (inst.step + 1);
    o.add("step", shownStep);
    o.add("totalSteps", inst.totalSteps);
    o.add("locked", inst.playerLocked);
    if (!inst.prompt.empty())
        o.add("prompt", inst.prompt);
    if (!inst.hint.empty())
        o.add("hint", inst.hint);
    if (!inst.highlight.empty())
        o.add("highlight", inst.highlight);
    if (!inst.highlightLabel.empty())
        o.add("highlightLabel", inst.highlightLabel);
    if (!inst.soundKey.empty() && !inst.soundCue.empty())
    {
        o.add("soundKey", inst.soundKey);
        o.add("soundCue", inst.soundCue);
        if (inst.hasSoundPos)
        {
            o.add("soundX", inst.soundX);
            o.add("soundY", inst.soundY);
        }
    }
    if (!inst.fadeKey.empty())
    {
        auto f = json::Value::object();
        f.add("key", inst.fadeKey);
        f.add("mode", inst.fadeMode);
        if (!inst.fadeTitle.empty())
            f.add("title", inst.fadeTitle);
        if (!inst.fadeSubtitle.empty())
            f.add("subtitle", inst.fadeSubtitle);
        if (!inst.fadeLocation.empty())
            f.add("location", inst.fadeLocation);
        f.add("durationMs", inst.fadeDurationMs);
        o.add("fade", std::move(f));
    }
    if (inst.cutActive)
    {
        auto cut = json::Value::object();
        cut.add("id", inst.cutId);
        cut.add("speaker", inst.cutSpeaker);
        cut.add("speakerId", inst.cutSpeakerId);
        cut.add("text", inst.cutText);
        cut.add("noPortrait", inst.cutNoPortrait);
        if (!inst.cutNoPortrait && !inst.cutSpeakerId.empty())
        {
            if (const auto* sp = world_.entity(inst.cutSpeakerId))
            {
                cut.add("appearance", wire::appearance(*sp->appearance));
            }
        }
        if (!inst.cutChoices.empty())
        {
            auto ch = json::Value::array();
            for (const auto& line : inst.cutChoices)
                ch.push(line);
            cut.add("choices", std::move(ch));
        }
        o.add("cutscene", std::move(cut));
    }
    // Show glowing exit beacon on The Knucklebones door during Act 2's chase, or Crypt Stairs during Keepers Opening!
    if (inst.step == 1 && inst.subPhase == 10)
    {
        auto exit = json::Value::object();
        exit.add("x", 28.0);
        exit.add("y", 30.5);
        exit.add("label", "THE KNUCKLEBONES DOOR");
        o.add("exit", std::move(exit));
    }
    else if (inst.step == 21 && inst.subPhase == 10)
    {
        auto exit = json::Value::object();
        exit.add("x", 3.5);
        exit.add("y", 16.0);
        exit.add("label", "CRYPT STAIRS");
        o.add("exit", std::move(exit));
    }
    else if (inst.step == 25 && inst.subPhase == 10)
    {
        Vec2 ex{0.5, 10.5};
        for (const Door* d : world_.doorsIn(inst.cellId))
            if (d && d->portal) { ex = d->position; break; }
        auto exit = json::Value::object();
        exit.add("x", ex.x);
        exit.add("y", ex.y);
        exit.add("label", "OUTPOST GATE — WHITEFANG PASS");
        o.add("exit", std::move(exit));
    }
    else if (inst.step == 29 && inst.subPhase == 20)
    {
        auto exit = json::Value::object();
        exit.add("x", 2.5);
        exit.add("y", 11.5);
        exit.add("label", "WEST ROAD — CREEK CROSSING");
        o.add("exit", std::move(exit));
    }
    return o;
}
} // namespace ratw::game
