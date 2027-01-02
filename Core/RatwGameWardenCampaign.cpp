// ============================================================================
// The Warden Order — Quickened Opening ("Under the Silver Hem"),
// Bridge Quest ("The First Mandate of the Silver Hem"), Main Campaign
// ("The Black-and-Silver Reckoning", Acts I-IV), and 3 Chapter Duties.
//
// Works natively on BOTH standalone --world-export servers (browser preview)
// and live Postgres worlds, synchronized with:
//   - Data/Social/origins.json (quickened_warden_outpost)
//   - Data/Storylines/ridgemere3/origins/warden-outpost.json
//   - Data/Storylines/ridgemere3/factions/camp-warden-order.json
// ============================================================================
#include "RatwGame.h"
#include "RatwGifts.h"
#include "RatwItems.h"
#include "RatwNames.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <vector>

namespace ratw::game
{
namespace
{
std::string wLower(std::string s)
{
    for (char& ch : s)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

Appearance wardenWolfLook(const std::string& seed, bool elder, const char* forceSex)
{
    std::size_t h = 2166136261u;
    for (unsigned char ch : seed)
    {
        h ^= ch;
        h *= 16777619u;
    }
    Appearance a;
    static const char* Species[] = {"timber", "arctic", "red", "maned"};
    static const char* Patterns[] = {"mantle", "saddle", "solid", "piebald"};
    a.species = Species[h % 4];
    a.sex = (forceSex && *forceSex) ? std::string(forceSex) : ((h >> 3) & 1 ? "male" : "female");
    a.stature = elder ? "tall" : ((h >> 5) & 1 ? "average" : "short");
    a.baseColor = elder ? 2 : int((h >> 7) % 8);
    a.gradientColor = elder ? 1 : int((h >> 11) % 8);
    a.markingColor = elder ? 0 : int((h >> 15) % 8);
    a.gradientAmount = 0.44;
    a.patternAmount = 0.48;
    a.pattern = Patterns[(h >> 19) % 4];
    return a;
}

bool wObDone(const storylines::Storyline* q, std::size_t idx)
{
    return q && !q->steps.empty() && idx < q->steps[0].objectives.size() && q->steps[0].objectives[idx].done();
}

void wMarkObDone(storylines::Storyline& q, std::size_t idx, const std::string& who, std::int64_t when)
{
    if (!q.steps.empty() && idx < q.steps[0].objectives.size() && !q.steps[0].objectives[idx].done())
    {
        q.steps[0].objectives[idx].doneAt = when;
        q.steps[0].objectives[idx].doneBy = who;
        q.lastActivity = when;
    }
}

std::string wChoice(const storylines::Storyline* q, const std::string& key, const std::string& def = {})
{
    if (!q || !q->choices.isObject())
        return def;
    const std::string v = q->choices.string(key);
    return v.empty() ? def : v;
}

void wSetChoice(storylines::Storyline& q, const std::string& key, const std::string& val)
{
    if (!q.choices.isObject())
        q.choices = json::Value::object();
    q.choices.set(key, val);
}

std::string wGiftDisplayName(const std::string& fam)
{
    if (fam.empty())
        return "Quickened";
    return gifts::name(fam);
}

std::string quickenedTellWarning(const std::string& fam)
{
    if (fam == "fire")
        return "You still catch your breath short before you loose flame—classic Fire Tell. Push past your mana and the heat turns inward and burns you twice as hard.";
    if (fam == "earth")
        return "You brace your paws into the flagstone—classic Earth Tell. Quickened Earth channels right through paw-wraps on stone or snow, never on wood or carpet—just stop before overreach bruises you lame.";
    if (fam == "water")
        return "You keep one eye on the snowdrifts and your waterskin—classic Water Tell. Snow, rain, brooks, or a full skin keep your Gift fed; overreach drains your own lifeblood.";
    if (fam == "wind")
        return "That quick breath in and out gives away a Wind wolf every time. Mind your ceiling—push too far and vertigo drops you where you stand.";
    if (fam == "sound")
        return "That low, barely audible hum in your chest—Sound Tell. Powerful in a mountain pass, lethal to your own ears if you push past your limit.";
    if (fam == "blinker")
        return "No visible Tell at all—the reason Blinkers keep every rival marshal awake at night. Watch your mana all the closer: overreach dissociates you mid-stride.";
    if (fam == "gravity")
        return "That faint tap of your paws against the stone—Gravity Tell. You can pin an ambush flat, so long as you never push yourself into a blackout.";
    if (fam == "seer")
        return "That quick pale flicker across your eyes—a Seer's Tell. You read a strike before claws lift, provided overreach never cuts you loose from the present.";
    return "You were born Quickened and trained under the silver hem since puphood—watch your Tell, guard your mana, and never overreach.";
}

std::string quickenedCombatTip(const std::string& fam)
{
    if (fam == "fire")
        return "Use Heat Lance or Flamethrower on your Gift bar to break the catchers (careful: Blastwave hits allies too!)";
    if (fam == "earth")
        return "Use Hurl Stone, Upheaval, or Stone Armor on your Gift bar to smash the catchers alongside Kip!";
    if (fam == "water")
        return "Use Pressure Jet or Wave on your Gift bar (careful: Wave hits allies too; save Freeze for wet or soaked foes!)";
    if (fam == "wind")
        return "Use Battering Gust or Steal Breath on your Gift bar (careful: Pressure Drop pulls allies too!)";
    if (fam == "sound")
        return "Use Resonance or Dread Note on your Gift bar (careful: Shatterhowl and Thunderclap hit allies too!)";
    if (fam == "blinker")
        return "Use Blink Strike, Displace, or Chain Blink on your Gift bar to outflank the catchers alongside Kip!";
    if (fam == "gravity")
        return "Use Crush, Slam, or Hurl on your Gift bar (careful: Well pulls allies too!)";
    if (fam == "seer")
        return "Use Seen Opening, Doom Mark, or Riposte on your Gift bar to cut down the catchers alongside Kip!";
    return "Click one of your Quickened abilities on the fight bar, face your foe, and strike alongside Kip!";
}

int currentWardenAct(const storylines::Storyline* q)
{
    if (!q || q->state != "running" || q->steps.empty())
        return 0;
    const std::string& t = q->steps[0].title;
    if (t.find("Act IV") != std::string::npos) return 4;
    if (t.find("Act III") != std::string::npos) return 3;
    if (t.find("Act II") != std::string::npos) return 2;
    if (t.find("Act I") != std::string::npos) return 1;
    return 0;
}

bool wAllFoesDown(const World& world, const std::vector<std::string>& guardIds, const std::string& cellId = {})
{
    if (guardIds.empty())
        return false;
    for (const auto& gid : guardIds)
    {
        if (const auto* g = world.entity(gid))
        {
            const bool fledCell = !cellId.empty() && g->cellId != cellId;
            if (!fledCell && g->downedLeft <= 0.0 && g->hurt < 99.0)
                return false;
        }
    }
    return true;
}

void wRepositionFoesNear(World& world, const Entity& player, const std::vector<std::string>& guardIds)
{
    for (std::size_t i = 0; i < guardIds.size(); ++i)
    {
        if (auto* g = world.entity(guardIds[i]))
        {
            const double angle = (i == 0) ? 0.5 : (i == 1 ? -0.5 : 0.0);
            Vec2 target{player.position.x + std::cos(angle) * 2.0, player.position.y + std::sin(angle) * 2.0};
            Vec2 walkable{};
            if (world.findWalkableNear(player.cellId, target, walkable))
                target = walkable;
            g->cellId = player.cellId;
            g->position = target;
            g->velocity = {};
            g->path.clear();
        }
    }
}

void wEnsureBattleReady(World& world, Entity& player, const std::string& playerId)
{
    player.hurt = 0.0;
    player.injuries.clear();
    player.stamina = 100.0;
    const double cap = battle::manaMax(player.wisdom, !player.gift.empty());
    player.mana = std::max(player.mana, cap > 0.0 ? cap : 44.0);
    if (player.gift == "water")
    {
        if (const auto* purse = world.society().account(playerId); !purse || Society::stockAll(*purse, "water") <= 0)
        {
            if (world.society().canCreate(playerId, "water", 2))
                world.society().create(playerId, "water", 2, "warden field waterskin");
        }
    }
    if (player.gift == "earth" && !player.quickened)
    {
        if (auto it = player.worn.find("paws"); it != player.worn.end() && !it->second.empty())
            player.worn.erase(it);
    }
}

bool wIsGormNpc(const Entity* npc, const std::string& npcId)
{
    if (npcId == "rm_gorm_plankgate" || npcId.rfind("inst_healer_gorm_", 0) == 0)
        return true;
    return npc && npc->name == "Gorm Plankgate";
}

bool wIsCedricNpc(const Entity* npc, const std::string& npcId)
{
    if (npcId == "rmx_cedric_rook" || npcId.rfind("inst_warden_cedric_", 0) == 0)
        return true;
    return npc && npc->name == "Cedric Rook";
}

bool wIsBettanyNpc(const Entity* npc, const std::string& npcId)
{
    if (npcId == "rm_bettany_nailley" || npcId.rfind("inst_warden_bettany_off_", 0) == 0)
        return true;
    return npc && npc->name == "Bettany Nailley";
}

// Hand-crafted 50x32 Whitefang Mountain Pass clearing (Snow weather, open stone/snow floor,
// pine flanks, shallow icy brook near center so Water & Earth Quickened wolves both thrive!).
std::vector<std::string> buildWhitefangPassMap()
{
    std::vector<std::string> rows(32, std::string(50, '.'));
    for (int x = 0; x < 50; ++x)
    {
        rows[0][x] = '#';
        rows[1][x] = '#';
        rows[30][x] = '#';
        rows[31][x] = '#';
    }
    for (int y = 0; y < 32; ++y)
    {
        rows[y][0] = '#';
        rows[y][1] = '#';
        rows[y][48] = '#';
        rows[y][49] = '#';
    }
    // Rocky cliffs pinching the north and south rims of the pass
    for (int x = 2; x < 48; ++x)
    {
        if (x < 16 || x > 34) { rows[2][x] = '#'; rows[3][x] = '#'; }
        if (x < 12 || x > 38) { rows[28][x] = '#'; rows[29][x] = '#'; }
        if (x >= 20 && x <= 31) { rows[2][x] = 'T'; rows[29][x] = 'T'; }
    }
    // Mountain pines framing the trail without blocking movement
    const std::pair<int, int> pines[] = {
        {38, 8}, {41, 10}, {40, 22}, {43, 24}, {33, 12}, {31, 22},
        {26, 8}, {24, 24}, {18, 7}, {17, 25}, {7, 8}, {6, 23},
        {29, 13}, {22, 19}
    };
    for (auto [px, py] : pines)
        rows[py][px] = 'T';
    // Winding packed-gravel mountain road from east entrance (44,16) to northwest basin (12,14)
    for (int x = 14; x <= 46; ++x)
    {
        const int cy = (x > 28) ? 16 : 15;
        rows[cy][x] = ',';
        rows[cy + 1][x] = ',';
    }
    // Shallow icy snowmelt brook running across the middle-west of the pass (feeds Water wolves!)
    for (int y = 6; y <= 11; ++y)
        rows[y][19] = '~';
    for (int y = 20; y <= 26; ++y)
        rows[y][19] = '~';
    rows[12][19] = ',';
    rows[19][19] = ',';
    // Northwest rocky outcrop framing Kip's corner (open fighting basin around x=9..18, y=10..20)
    for (int y = 6; y <= 12; ++y)
        rows[y][5] = '#';
    rows[13][5] = '#';
    rows[14][5] = '#';
    rows[15][5] = '#';
    return rows;
}

// Hand-crafted 36x24 Highmere Hermitage snowbound stone kill-box clearing (Act 2.3).
std::vector<std::string> buildHighmereKillboxMap()
{
    std::vector<std::string> rows(24, std::string(36, '.'));
    for (int x = 0; x < 36; ++x)
    {
        rows[0][x] = '#';
        rows[1][x] = '#';
        rows[22][x] = '#';
        rows[23][x] = '#';
    }
    for (int y = 0; y < 24; ++y)
    {
        rows[y][0] = '#';
        rows[y][1] = '#';
        rows[y][34] = '#';
        rows[y][35] = '#';
    }
    // Ruined stone chapel walls & alpine boulders (100% open stone/gravel arena in center)
    for (int x = 4; x <= 10; ++x) { rows[4][x] = '#'; rows[19][x] = '#'; }
    for (int x = 25; x <= 31; ++x) { rows[4][x] = '#'; rows[19][x] = '#'; }
    const std::pair<int, int> pines[] = {{5, 11}, {5, 13}, {30, 8}, {30, 16}, {16, 4}, {20, 19}};
    for (auto [px, py] : pines) rows[py][px] = 'T';
    for (int y = 8; y <= 15; ++y)
        for (int x = 11; x <= 25; ++x)
            rows[y][x] = ',';
    rows[7][18] = '~';
    rows[7][19] = '~';
    return rows;
}

// Hand-crafted 34x22 Sump Wharf rain-slick stone courtyard (Act 3.2 Price I) & Northgate Palace Courtyard (Act 4.2).
std::vector<std::string> buildStoneCourtyardMap()
{
    std::vector<std::string> rows(22, std::string(34, ','));
    for (int x = 0; x < 34; ++x)
    {
        rows[0][x] = '#';
        rows[1][x] = '#';
        rows[20][x] = '#';
        rows[21][x] = '#';
    }
    for (int y = 0; y < 22; ++y)
    {
        rows[y][0] = '#';
        rows[y][1] = '#';
        rows[y][32] = '#';
        rows[y][33] = '#';
    }
    // Corner stone pillars & rain-filled drainage basin
    rows[5][6] = '#'; rows[5][27] = '#';
    rows[16][6] = '#'; rows[16][27] = '#';
    rows[4][16] = '~'; rows[4][17] = '~';
    return rows;
}
} // namespace

// ============================================================================
// Shared Helpers (Markers, Rewards, Scene Launcher)
// ============================================================================
storylines::Marker Game::wardenNpcMarker(const std::string& npcId, const std::string& label, double radius) const
{
    if (world_.entity(npcId))
        return sumpNpcMarker(npcId, label, radius);
    return {"w_ridgemere_7_0", label, 196.0, 118.0, radius};
}

storylines::Marker Game::wardenCellMarker(const std::string& cellId, const std::string& label, double radius) const
{
    if (const auto* c = world_.cell(cellId))
    {
        if (c->outdoors)
            return {cellId, label, c->width * 0.5, c->height * 0.5, radius};
        for (const auto& [did, d] : world_.doors())
        {
            if (d.targetCell == cellId)
                if (const auto* src = world_.cell(d.cellId); src && src->outdoors)
                    return {d.cellId, label, d.position.x, d.position.y, radius};
        }
        for (const auto& [did, d] : world_.doors())
        {
            if (d.targetCell == cellId)
                for (const auto& [did2, d2] : world_.doors())
                    if (d2.targetCell == d.cellId)
                        if (const auto* src2 = world_.cell(d2.cellId); src2 && src2->outdoors)
                            return {d2.cellId, label, d2.position.x, d2.position.y, radius};
        }
    }
    return {"w_ridgemere_7_0", label, 196.0, 118.0, radius};
}

storylines::Marker Game::wardenLandmarkMarker(const std::string& lmId, const std::string& label, double radius) const
{
    if (const auto* lm = world_.landmark(lmId))
    {
        if (const auto* c = world_.cell(lm->cellId))
        {
            if (c->outdoors)
                return {lm->cellId, label, lm->x, lm->y, radius};
            // 1-hop indoor -> outdoor door
            for (const auto& [did, d] : world_.doors())
            {
                if (d.targetCell == lm->cellId)
                {
                    if (const auto* src = world_.cell(d.cellId); src && src->outdoors)
                        return {d.cellId, label, d.position.x, d.position.y, radius};
                }
            }
            // 2-hop sub-interior -> outdoor door
            for (const auto& [did, d] : world_.doors())
            {
                if (d.targetCell == lm->cellId)
                {
                    for (const auto& [did2, d2] : world_.doors())
                    {
                        if (d2.targetCell == d.cellId)
                        {
                            if (const auto* src2 = world_.cell(d2.cellId); src2 && src2->outdoors)
                                return {d2.cellId, label, d2.position.x, d2.position.y, radius};
                        }
                    }
                }
            }
        }
    }
    return {"w_ridgemere_7_0", label, 196.0, 118.0, radius};
}

void Game::awardWardenReward(Connection* c, const std::string& playerId, int standingDelta, const std::string& reason,
                             int copperBonus, const std::string& itemId, const std::string& /*itemTag*/,
                             const std::string& /*itemName*/, const std::string& titleText,
                             const std::string& factionKey)
{
    if (standingDelta != 0)
    {
        const std::string fid = factionKey.empty() ? std::string("warden_order") : factionKey;
        const int clamped = std::clamp(standingDelta, -10, 10);
        json::Value p = json::Value::object();
        p.add("faction", fid);
        p.add("points", clamped);
        p.add("reason", reason);
        applyStoryReward("standing.adjust", playerId, p);
        if (auto* e = world_.entity(playerId))
        {
            e->factionStanding[fid] = std::clamp(e->factionStanding[fid] + double(standingDelta), -100.0, 100.0);
            characters_[playerId] = *e;
            record(Character, playerId);
        }
    }
    if (copperBonus > 0)
    {
        const std::int64_t room = world_.society().faucetRoom(playerId, "rewardsADay");
        const std::int64_t pay = std::min<std::int64_t>(copperBonus, std::max<std::int64_t>(0, room));
        if (pay > 0 && world_.society().shift("treasury", playerId, "", 0, pay, "warden campaign reward"))
            record(Economy, playerId);
    }
    if (!itemId.empty())
    {
        if (world_.society().canCreate(playerId, itemId, 1))
        {
            world_.society().create(playerId, itemId, 1, "warden campaign reward");
            record(Economy, playerId);
        }
    }
    if (!titleText.empty())
    {
        if (auto* e = world_.entity(playerId))
        {
            const double today = world_.calendarDays();
            StoryTitle t{titleText, "realm", "camp-warden-order", "warden-campaign", today, -1.0};
            auto& list = e->titles;
            auto same = std::find_if(list.begin(), list.end(),
                                     [&](const StoryTitle& o) { return wLower(o.title) == wLower(titleText); });
            const bool renewed = same != list.end();
            if (renewed)
                *same = t;
            else
                list.push_back(t);
            if (!renewed)
                recordDeed("award", {playerId}, {}, e->cellId, "story", "was named " + titleText, fame::weightOf("notable"));
            characters_[playerId] = *e;
            record(Character, playerId);
        }
    }
    if (c)
        saveSoon();
}

void Game::startWardenScene(Connection* c, const std::string& playerId, const std::string& sceneId,
                            const std::string& title, const std::string& speaker, const std::string& speakerId,
                            const std::string& text, std::vector<std::string> choices, bool noPortrait,
                            const std::string& partnerId)
{
    auto* player = world_.entity(playerId);
    if (!player)
        return;
    TutorialInstance inst;
    inst.origin = sceneId;
    inst.title = title;
    inst.cellId = player->cellId;
    inst.returnCell = player->cellId;
    inst.returnPos = player->position;
    inst.step = 28;
    inst.subPhase = 0;
    inst.totalSteps = 1;
    inst.phaseAt = world_.time();
    inst.playerLocked = true;
    inst.partnerId = partnerId;

    world_.cancelTravel(playerId);
    player->velocity = {};
    player->path.clear();
    if (!speakerId.empty())
        if (const auto* sp = world_.entity(speakerId); sp && sp->cellId == player->cellId)
            player->facing = std::atan2(sp->position.y - player->position.y, sp->position.x - player->position.x);

    tutorialShowCutscene(inst, sceneId, speaker, speakerId, text, std::move(choices), noPortrait);
    tutorials_[playerId] = std::move(inst);
    updateMovementModes();
    if (c)
        sendSnapshot(c);
}

// ============================================================================
// PART A: QUICKENED WARDEN OPENING — "UNDER THE SILVER HEM" (step == 25..27)
//   Space 1 (step 25): Whitefang Warden Outpost — Tell & Overreach, Creed, Dispatch Board
//   Space 2 (step 26): Whitefang Mountain Pass — Witness Rumors, Smell/Listen, 2v2 Quickened Combat, Kip Choice
//   Space 3 (step 27): Whitefang Warden Outpost — Empty Census Ledger, Palace Stance, Title Card
// ============================================================================
bool Game::startWardenTutorial(Connection* c, const std::string& playerId)
{
    auto* player = world_.entity(playerId);
    if (!player)
        return false;

    const std::string hallCell = "inst_warden_outpost_" + playerId;
    if (!world_.cell(hallCell))
    {
        if (!world_.cloneIndoorInstance("warden_outpost_hall", hallCell))
            return false;
    }

    const auto* hc = world_.cell(hallCell);
    const double hw = hc ? double(hc->width) : 14.0;
    const double hh = hc ? double(hc->height) : 20.0;

    // Clone the Black-Wax Dispatch Board into this private Outpost instance using its live coords!
    Vec2 boardPos{hw * 0.68, hh * 0.52};
    if (const auto* liveBoard = world_.landmark("poi_warden_dispatch_board"))
        boardPos = {liveBoard->x, liveBoard->y};

    const std::string instBoardId = "inst_warden_board_" + playerId;
    {
        Landmark lm;
        lm.id = instBoardId;
        lm.cellId = hallCell;
        lm.x = boardPos.x;
        lm.y = boardPos.y;
        lm.name = "The Black-Wax Dispatch Board";
        lm.kind = "board";
        lm.scentSummary = "warm beeswax, pine pitch, old parchment, and coastal ink";
        lm.lookText = "Heavy slate weights pin black-wax dispatches across a scarred oak table: courier tallies from Upper Accord, Watch reports from Ridgemere, and thin parchment dossiers tracking unsworn Quickened wolves spotted across the shires.";
        lm.scentText = "Warm beeswax, mountain pine pitch, old parchment, and rain-soaked coastal ink.";
        lm.searchText = "One fresh parchment lies under Marshal Aldric's silver paper-weight: a trapper's report from Whitefang Mountain Pass describing a frightened young unsworn Quickened wolf running ahead of two unbadged armed strangers.";
        lm.listenText = "The north hearth pops softly as mountain snow sleets against the narrow stone slits.";
        world_.addLandmark(std::move(lm));
    }

    const std::string aldricId = "inst_warden_aldric_" + playerId;
    const Entity* liveAldric = world_.entity("rm_warden_marshal");
    Vec2 aldricSpot{std::max(2.5, boardPos.x - 1.4), std::max(2.5, boardPos.y - 1.8)}, walkable{};
    if (world_.findWalkableNear(hallCell, aldricSpot, walkable))
        aldricSpot = walkable;

    if (!world_.entity(aldricId))
    {
        Appearance aLook = liveAldric ? Appearance(*liveAldric->appearance)
                                      : wardenWolfLook("rm_warden_marshal", true, "male");
        auto& a = world_.addInstanceNpc(aldricId, "Marshal Aldric Frosthem", hallCell, aldricSpot, 1.5708, aLook);
        a.description = liveAldric ? liveAldric->description
                                   : "A stern, frost-gray Warden Marshal wrapped in a heavy black cloak with crisp silver hemming.";
        a.age = liveAldric ? liveAldric->age : 46;
        a.pace = 2;
        a.wardenOrder = true;
    }

    Vec2 startSpot{std::max(2.0, boardPos.x - 4.0), std::min(hh - 2.5, boardPos.y + 0.4)};
    if (world_.findWalkableNear(hallCell, startSpot, walkable))
        startSpot = walkable;
    world_.teleport(playerId, hallCell, startSpot.x, startSpot.y);
    player = world_.entity(playerId);
    if (!player)
        return false;

    wEnsureBattleReady(world_, *player, playerId);
    player->discoveredLandmarks.insert(instBoardId);
    player->facing = std::atan2(aldricSpot.y - startSpot.y, aldricSpot.x - startSpot.x);
    player->velocity = {};
    player->path.clear();

    TutorialInstance inst;
    inst.origin = "quickened_warden_outpost";
    inst.title = "Under the Silver Hem";
    inst.cellId = hallCell;
    inst.returnCell = "warden_outpost_hall";
    inst.returnPos = startSpot;
    inst.step = 25;
    inst.subPhase = 0;
    inst.totalSteps = 3;
    inst.phaseAt = world_.time();
    inst.playerLocked = true;
    inst.verrickId = aldricId; // Marshal Aldric Frosthem
    inst.containerId = instBoardId;

    tutorialTriggerFade(inst, "in", "UNDER THE SILVER HEM", "Whitefang Warden Outpost", 1800);
    tutorials_[playerId] = std::move(inst);
    updateMovementModes();
    if (c)
        sendSnapshot(c);
    return true;
}

void Game::grantWardenBridgeQuest(Connection* c, const std::string& playerId, bool announce)
{
    const std::string qId = "warden-bridge-" + playerId;
    if (storylines_.find(qId))
        return;

    storylines::Storyline s;
    s.id = qId;
    s.kind = "personal";
    s.source = "storykeeper";
    s.templateId = "origin-warden-outpost";
    s.owner = playerId;
    s.title = "The First Mandate of the Silver Hem";
    s.premise = "Inspect the live Black-Wax Dispatch Board inside Whitefang Warden Outpost, then descend from the snowy peaks to Ridgemere's Sump Infirmary to meet Gorm Plankgate, the Order's coastal Eye.";
    s.state = "running";
    s.began = now();
    s.lastActivity = s.began;
    s.participants[playerId] = {s.began, -1};
    s.tracking.insert(playerId);

    storylines::Step st;
    st.title = "The First Mandate of the Silver Hem";
    st.text = "Examine the Black-Wax Dispatch Board here in Whitefang Outpost to review open Maverick dossiers, then descend to Ridgemere's Sump Infirmary and meet Gorm Plankgate for your Ridgemere investigation orders.";
    st.marker = wardenLandmarkMarker("poi_warden_dispatch_board", "Examine the Black-Wax Dispatch Board (Whitefang Outpost)", 10.0);

    storylines::Objective ob0;
    ob0.kind = "told";
    ob0.line = "Examine the Black-Wax Dispatch Board inside Whitefang Warden Outpost.";
    st.objectives.push_back(std::move(ob0));

    storylines::Objective ob1;
    ob1.kind = "told";
    ob1.line = "Descend to Ridgemere's Sump Infirmary and report to Gorm Plankgate, the Order's coastal Eye.";
    st.objectives.push_back(std::move(ob1));

    s.steps.push_back(std::move(st));
    s.choices = json::Value::object();
    storylines_.add(std::move(s));
    storylines_.touch();
    journalViews_.erase(playerId);
    record(StoryBook);

    if (c && announce)
    {
        system(c, "NEW QUEST: The First Mandate of the Silver Hem — Examine the Black-Wax Dispatch Board here in Whitefang Warden Outpost, then descend to Ridgemere's Sump Infirmary to meet Gorm Plankgate.");
        sendSnapshot(c);
    }
}

void Game::finishWardenTutorial(Connection* c, const std::string& playerId, bool skipped)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;

    const TutorialInstance inst = it->second;
    const auto savedChoices = inst.extraChoices;
    tutorials_.erase(it);
    world_.endTutorialBattle(playerId);

    const auto cleanupNpc = [&](const std::string& nid) {
        if (nid.rfind("inst_warden_", 0) == 0)
        {
            parties_.releaseCompanion(nid);
            world_.removeInstanceNpc(nid);
        }
    };
    cleanupNpc(inst.partnerId);
    cleanupNpc(inst.crumId);
    cleanupNpc(inst.verrickId);
    cleanupNpc(inst.alertGuardId);
    for (const auto& g : inst.guardIds)
        cleanupNpc(g);

    // Ensure sworn Warden kit is intact (especially if player clicked Skip mid-intro!).
    if (auto* p = world_.entity(playerId))
    {
        p->wardenOrder = true;
        if (p->factionAffiliation.empty())
            p->factionAffiliation = "warden_order";
        if (p->factionStanding["warden_order"] < 25.0)
            p->factionStanding["warden_order"] = 25.0;
        const auto* purse = world_.society().account(playerId);
        if ((!purse || Society::stock(*purse, "warden_cloak") <= 0) && world_.society().canCreate(playerId, "warden_cloak", 1))
        {
            world_.society().create(playerId, "warden_cloak", 1, "warden order issue");
            p->worn["back"] = "warden_cloak";
        }
        if ((!purse || Society::stock(*purse, "satchel") <= 0) && world_.society().canCreate(playerId, "satchel", 1))
        {
            world_.society().create(playerId, "satchel", 1, "starting travel kit");
            if (!p->worn.count("chest_left") || p->worn["chest_left"].empty())
                p->worn["chest_left"] = "satchel";
        }
        if ((!purse || Society::stock(*purse, "leg_guards") <= 0) && world_.society().canCreate(playerId, "leg_guards", 1))
        {
            world_.society().create(playerId, "leg_guards", 1, "starting travel kit");
            if (p->gift != "earth" && (!p->worn.count("paws") || p->worn["paws"].empty()))
                p->worn["paws"] = "leg_guards";
        }
        if ((!purse || Society::stock(*purse, "meal") <= 0) && world_.society().canCreate(playerId, "meal", 2))
            world_.society().create(playerId, "meal", 2, "starting travel kit");
        wEnsureBattleReady(world_, *p, playerId);
        p->velocity = {};
        p->path.clear();
        p->downedLeft = 0.0;
        characters_[playerId] = *p;
        record(Character, playerId);
    }

    // Place player cleanly inside live Whitefang Warden Outpost hall beside the Dispatch Board!
    const std::string liveHall = world_.cell("warden_outpost_hall") ? "warden_outpost_hall" : "w_ridgemere_7_0";
    Vec2 landSpot{6.5, 10.5};
    if (liveHall == "w_ridgemere_7_0")
        landSpot = {196.0, 118.0};
    else if (const auto* lb = world_.landmark("poi_warden_dispatch_board"))
        landSpot = {std::max(2.0, lb->x - 2.5), lb->y};
    Vec2 walkable{};
    if (world_.findWalkableNear(liveHall, landSpot, walkable))
        landSpot = walkable;
    world_.teleport(playerId, liveHall, landSpot.x, landSpot.y);

    // Clean up all private instanced cells for this opening
    for (const std::string& cid : {
             "inst_warden_outpost_" + playerId,
             "inst_warden_pass_" + playerId,
             "inst_warden_return_" + playerId})
    {
        if (world_.cell(cid))
        {
            bool anyLeft = false;
            for (const Entity* e : world_.entitiesIn(cid))
                if (e && !e->npc) { anyLeft = true; break; }
            if (!anyLeft)
                world_.removeInstanceCell(cid);
        }
    }

    // Grant Bridge Quest and persist opening choices onto it!
    grantWardenBridgeQuest(c, playerId, false);
    if (auto* bq = storylines_.find("warden-bridge-" + playerId))
    {
        for (const auto& [k, v] : savedChoices)
            wSetChoice(*bq, k, v);
        storylines_.touch();
        journalViews_.erase(playerId);
        record(StoryBook);
    }

    updateMovementModes();
    if (c)
    {
        if (skipped)
            system(c, "Skipped Under the Silver Hem. You arrive on duty inside Whitefang Warden Outpost with your black-and-silver cloak and kit. Examine the Black-Wax Dispatch Board, then descend to Ridgemere's Sump Infirmary to meet Gorm Plankgate.");
        else
            system(c, "Opening complete: Under the Silver Hem! NEW QUEST: The First Mandate of the Silver Hem — Examine the Black-Wax Dispatch Board here in Whitefang Outpost, then descend to Ridgemere's Sump Infirmary to meet Gorm Plankgate.");
        sendSnapshot(c);
    }
    saveSoon();
}

bool Game::onWardenTutorialAction(const std::string& playerId, const std::string& action)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return false;
    auto& inst = it->second;
    if (inst.step < 25 || inst.step > 28)
        return false;

    Connection* conn = clientOf(playerId);
    const double nowT = world_.time();

    // Space 2: Smell or Listen tracks Kip & the Catchers up the northwest basin!
    if (inst.step == 26 && inst.subPhase == 3 && (action == "smell" || action == "listen"))
    {
        if (action == "smell") inst.usedSmell = true;
        if (action == "listen") inst.usedListen = true;
        inst.subPhase = 4;
        inst.phaseAt = nowT;
        inst.highlight = "npc:Kip";
        inst.highlightLabel = "Follow the scent and voices into the northwest stone basin";
        inst.prompt = "Follow the fresh trail west-northwest into the rocky basin where the unsworn Quickened wolf is cornered.";
        inst.hint = "Walk west-northwest into the rock basin toward Kip Brackenpelt and the two unbadged catchers.";
        if (conn)
        {
            system(conn, action == "smell"
                             ? "You lift your nose into the snow-wind: sharp pine resin, frightened Quickened ozone, sweet poppy-sedative, and a slick wash of palace lavender drifting straight down from the northwest basin!"
                             : "You prick your ears against the wind: iron links rattling against granite, two low gruff voices cursing from the northwest basin, and a young wolf's panicked panting!");
            sendSnapshot(conn);
        }
        return true;
    }

    // Space 2: Clear battle spotlight once the player triggers a Quickened combat ability (or finishes fight)
    if (inst.step == 26 && inst.subPhase == 6 && action == "gift_combat")
    {
        inst.usedGift = true;
        inst.highlight.clear();
        inst.highlightLabel.clear();
        if (conn)
            sendSnapshot(conn);
        return true;
    }

    return false;
}

bool Game::onWardenTutorialReply(Connection* c, const std::string& playerId, int index)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return false;
    auto& inst = it->second;
    if (inst.step < 25 || inst.step > 27 || !inst.cutActive)
        return false;

    auto* player = world_.entity(playerId);
    const double nowT = world_.time();
    if (!inst.cutChoices.empty())
    {
        if (index < 0 || index >= int(inst.cutChoices.size()))
            return true;
        inst.lastReply = index;
    }

    const std::string fam = player ? player->gift : std::string{};
    const std::string famName = wGiftDisplayName(fam);

    // ------------------------------------------------------------------
    // SPACE 1 (step 25): Whitefang Warden Outpost — The Black-Wax Seal
    // ------------------------------------------------------------------
    if (inst.step == 25)
    {
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_1_creed", "Marshal Aldric Frosthem", inst.verrickId,
                "/stern Upper Accord and the Order's Compound sit three ridges north of here. Out on the frontier, a single black cloak with silver hemming answers for the entire Concord. /doubt Before I pin your first dispatch, tell me plainly: what does the silver hem mean to you?",
                {"\"It's a shield. Better an unsworn Quickened learns control under our cloak than gets hunted by frightened shirefolk.\"",
                 "\"It's a blade. Unsworn Quickened power tears towns apart if we hesitate.\"",
                 "\"It's a quiet watch. Most trouble ends before flame or stone ever flies if we listen first.\""});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            const std::string creed = (index == 0) ? "shield" : (index == 1 ? "blade" : "shadow");
            inst.extraChoices["warden_creed"] = creed;
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            const std::string react = creed == "shield"
                ? "/satisfied Good. Remember that when a panicked youth flings stone or flame at your paws—fear makes wolves sloppy, not evil."
                : creed == "blade"
                    ? "/stern Hard iron keeps settlements standing—just remember a Warden's blade cuts only when words and restraint fail."
                    : "/amused Ears before fangs. You'll outlive half the hot-bloods from the Compound with that head on your shoulders.";
            tutorialShowCutscene(
                inst, "w_1_board_intro", "Marshal Aldric Frosthem", inst.verrickId,
                react + " /normal Step over to the Black-Wax Dispatch Board on my table and examine the fresh parchment under the silver weight. Snow-runners brought a live sighting off Whitefang Pass before dawn.",
                {"Walk over to the Black-Wax Dispatch Board."});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            inst.highlight = "poi:" + inst.containerId;
            inst.highlightLabel = "Walk up and Examine the Black-Wax Dispatch Board";
            inst.prompt = "Walk up to The Black-Wax Dispatch Board and click Examine (or Search) to read the new sighting.";
            inst.hint = "Click The Black-Wax Dispatch Board on the oak table and choose Examine.";
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 5)
        {
            // Finished reading the board -> send player out the Warden Outpost Gate to Space 2!
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 10;
            inst.phaseAt = nowT;
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.prompt = "Step out the Warden Outpost Gate to descend into Whitefang Mountain Pass.";
            inst.hint = "Walk to the glowing Outpost Gate doorway to head out into Whitefang Pass.";
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        return true;
    }

    // ------------------------------------------------------------------
    // SPACE 2 (step 26): Whitefang Mountain Pass — The Unsworn Quickened
    // ------------------------------------------------------------------
    if (inst.step == 26)
    {
        if (inst.subPhase == 2)
        {
            // Tamsin Pinehook answers player's rumor question
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            const std::string reply = (index == 0)
                ? "/anxious Silver hem—thank the Bright One! Scrawny russet youth, no older than fifteen, ears flat with terror. He was born Quickened alright—tried to keep his Gift banked, only let a burst loose when those bastards threw an iron net over the pine!"
                : "/fear No Watch badges at all—plain dark wool, iron chain-nets, and reeking of sweet poppy-smoke and palace lavender! They chased the russet youth northwest toward the stone basin not five minutes back!";
            tutorialShowCutscene(
                inst, "w_2_witness_clues", "Tamsin Pinehook", inst.crumId,
                reply + " /concern Look at the snowmelt past the brook—if you catch their scent or listen into the rock basin, you'll pinpoint them before those nets close!",
                {"\"Stay behind the pines, Tamsin. I'll handle this.\""});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3 && inst.cutActive)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.highlight = "smell_listen_btns";
            inst.highlightLabel = "Click SMELL or LISTEN below the map to trace the scent and voices northwest";
            inst.prompt = "Use SMELL or LISTEN below the map to pick up the unsworn wolf's scent and the catchers' voices.";
            inst.hint = "No magical map arrows on a Warden hunt—activate SMELL or LISTEN below the map!";
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 5)
        {
            // Confrontation choice -> Launch Guided 2v2 Quickened Tactical Combat!
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 6;
            inst.phaseAt = nowT;
            inst.highlight = "battle_gift_btn";
            inst.highlightLabel = quickenedCombatTip(fam);
            inst.prompt = quickenedCombatTip(fam);
            inst.hint = "Use your Quickened Gift buttons on the fight bar and defeat both Unbadged Catchers alongside Kip!";

            if (player)
                wEnsureBattleReady(world_, *player, playerId);
            if (auto* kip = world_.entity(inst.partnerId))
            {
                kip->leaderId = playerId;
                kip->hurt = 0.0;
                kip->downedLeft = 0.0;
                kip->stamina = 100.0;
                kip->strength = 42;
                kip->fightingSkill = 42;
            }
            for (const auto& gid : inst.guardIds)
            {
                if (auto* g = world_.entity(gid))
                {
                    g->hurt = 24.0;
                    g->downedLeft = 0.0;
                    g->stamina = 65.0;
                    g->strength = 34;
                    g->fightingSkill = 34;
                }
            }
            if (!inst.guardIds.empty())
            {
                std::vector<std::string> extra;
                for (std::size_t i = 1; i < inst.guardIds.size(); ++i)
                    extra.push_back(inst.guardIds[i]);
                const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
                if (!res.ok)
                {
                    if (c)
                        system(c, "Your Quickened surge scatters the catchers before their nets even leave their paws (" + res.message + ")!");
                    for (const auto& gid : inst.guardIds)
                        if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
                }
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 7)
        {
            // Choice #2: opening_maverick (mercy / strict / interrogate)
            const std::string pick = (index == 0) ? "mercy" : (index == 1 ? "strict" : "interrogate");
            inst.extraChoices["opening_maverick"] = pick;
            inst.subPhase = 8;
            inst.phaseAt = nowT;

            std::string kipLine;
            if (pick == "mercy")
            {
                kipLine = "/surprise You... you're not putting me in irons? /sad My mother told me if anyone ever saw what I was born with, they'd drag me away in the night. If the silver hem really teaches control... I'll walk up to Whitefang with you.";
            }
            else if (pick == "strict")
            {
                kipLine = "/anxious I'm not fighting a Warden—not after watching what your " + famName + " Gift just did to those nets. /concern Lead the way up to Whitefang Outpost. Better the Concord's law than whoever paid those catchers.";
            }
            else
            {
                kipLine = "/surprise Wait—that parchment you just pulled from his sleeve... that wax stamp has the three-tower crest of Ridgemere Palace! /fear Why were Palace carriage-drivers paying iron-netters to hunt Quickened youths in the mountains?!";
            }
            tutorialShowCutscene(
                inst, "w_2_maverick_react", "Kip Brackenpelt", inst.partnerId,
                kipLine,
                {"Escort Kip Brackenpelt back up to Whitefang Warden Outpost."});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 8)
        {
            // Transition smoothly to Space 3 (Whitefang Warden Outpost — The Empty Ledger)!
            tutorialClearCutscene(inst);
            const std::string retCell = "inst_warden_return_" + playerId;
            if (!world_.cell(retCell))
                world_.cloneIndoorInstance("warden_outpost_hall", retCell);

            const auto* rc = world_.cell(retCell);
            const double rw = rc ? double(rc->width) : 14.0;
            const double rh = rc ? double(rc->height) : 20.0;
            Vec2 boardPos{rw * 0.68, rh * 0.52};
            if (const auto* liveBoard = world_.landmark("poi_warden_dispatch_board"))
                boardPos = {liveBoard->x, liveBoard->y};

            const std::string aldric3 = "inst_warden_aldric3_" + playerId;
            const std::string kip3 = "inst_warden_kip3_" + playerId;
            const Entity* liveAldric = world_.entity("rm_warden_marshal");

            Vec2 aSpot{std::max(2.5, boardPos.x - 1.2), std::max(2.5, boardPos.y - 1.4)}, walkable{};
            if (world_.findWalkableNear(retCell, aSpot, walkable)) aSpot = walkable;
            Vec2 kSpot{std::max(2.5, boardPos.x - 1.8), std::min(rh - 2.5, boardPos.y + 2.4)};
            if (world_.findWalkableNear(retCell, kSpot, walkable)) kSpot = walkable;
            Vec2 pSpot{std::max(2.0, boardPos.x - 3.8), boardPos.y};
            if (world_.findWalkableNear(retCell, pSpot, walkable)) pSpot = walkable;

            if (!world_.entity(aldric3))
            {
                Appearance aLook = liveAldric ? Appearance(*liveAldric->appearance)
                                              : wardenWolfLook("rm_warden_marshal", true, "male");
                auto& a = world_.addInstanceNpc(aldric3, "Marshal Aldric Frosthem", retCell, aSpot, 2.6, aLook);
                a.age = liveAldric ? liveAldric->age : 46;
                a.wardenOrder = true;
            }
            if (!world_.entity(kip3))
            {
                auto& k = world_.addInstanceNpc(kip3, "Kip Brackenpelt", retCell, kSpot, -1.8,
                                                wardenWolfLook("warden_kip_brackenpelt", false, "male"));
                k.age = 15;
                k.description = "A wiry russet adolescent wolf warming his paws beside the Outpost hearth.";
            }

            // Release Space 2 transient NPCs & cell
            for (const auto& g : inst.guardIds)
                world_.removeInstanceNpc(g);
            inst.guardIds.clear();
            if (!inst.partnerId.empty())
            {
                parties_.releaseCompanion(inst.partnerId);
                world_.removeInstanceNpc(inst.partnerId);
            }
            if (!inst.crumId.empty())
                world_.removeInstanceNpc(inst.crumId);
            const std::string oldPass = inst.cellId;

            world_.teleport(playerId, retCell, pSpot.x, pSpot.y);
            if (auto* p = world_.entity(playerId))
            {
                wEnsureBattleReady(world_, *p, playerId);
                p->facing = std::atan2(aSpot.y - pSpot.y, aSpot.x - pSpot.x);
                p->velocity = {};
                p->path.clear();
            }
            if (oldPass.rfind("inst_warden_pass_", 0) == 0 && world_.cell(oldPass))
                world_.removeInstanceCell(oldPass);

            inst.cellId = retCell;
            inst.step = 27;
            inst.subPhase = 0;
            inst.phaseAt = nowT;
            inst.playerLocked = true;
            inst.verrickId = aldric3;
            inst.partnerId = kip3;
            inst.crumId.clear();
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.prompt.clear();
            inst.hint.clear();
            tutorialTriggerFade(inst, "in", "THE EMPTY LEDGER", "Whitefang Warden Outpost", 1500);
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        return true;
    }

    // ------------------------------------------------------------------
    // SPACE 3 (step 27): Whitefang Warden Outpost — The Empty Ledger
    // ------------------------------------------------------------------
    if (inst.step == 27)
    {
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const bool foundChit = inst.extraChoices["opening_maverick"] == "interrogate";
            const std::string chitLine = foundChit
                ? "That silver-stamped Ridgemere carriage chit you pulled off the catcher confirms my worst dread. "
                : "That poppy-sedative phial and the royal lavender scent your witness smelled confirm my worst dread. ";
            tutorialShowCutscene(
                inst, "w_3_stance", "Marshal Aldric Frosthem", inst.verrickId,
                "/stern Look at Ridgemere's quarterly Concord birth register—three full months across a bustling port city, and ZERO Quickened births reported. Mathematically impossible. " + chitLine + "/doubt Someone inside Ridgemere's own halls is skimming Quickened pups before the Order ever hears their names. How do you mean to walk into that city, Warden?",
                {"\"Start cleanly through the proper halls. Let Royal Paw Cedric Rook lay out his census books—and watch his face while he does.\"",
                 "\"Anyone smelling of palace lavender and poppy-smoke is already lying. I'll keep one ear on the Palace and the other in the Sump.\"",
                 "\"Upper Accord writ outranks local Houses. If Ridgemere is hiding Quickened wolves, I'll tear the lock off myself.\""});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            const std::string stance = (index == 0) ? "diplomatic" : (index == 1 ? "suspicious" : "unilateral");
            inst.extraChoices["opening_stance"] = stance;
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            const std::string stanceReply = stance == "diplomatic"
                ? "/satisfied Measured and sharp. Royal Paw Cedric Rook already sent word offering full administrative access—take him at his word until his ink betrays him."
                : stance == "suspicious"
                    ? "/amused Good instincts. Check in with our coastal Eye first—Gorm Plankgate keeps quiet watch down at Ridgemere's Sump Infirmary."
                    : "/stern Keep your silver hem clean while you press, Warden. Ridgemere's Council still holds broad teeth if we swing without proof.";
            tutorialShowCutscene(
                inst, "w_3_close", "Marshal Aldric Frosthem", inst.verrickId,
                stanceReply + " /normal Kip will stay safe under our roof and begin proper training. Review the live Dispatch Board here before you head down the snow road, then report to Gorm Plankgate at Ridgemere's Sump Infirmary—he holds your sealed coastal briefing.",
                {"Take the black-wax mandate and step onto active Whitefang duty."});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            tutorialTriggerFade(inst, "title", "RUN AGAINST THE WORLD", "Under the Silver Hem", 2400);
            if (c) sendSnapshot(c);
            return true;
        }
        return true;
    }

    return false;
}

void Game::wardenTutorialTick(double real)
{
    std::vector<std::string> pids;
    pids.reserve(tutorials_.size());
    for (const auto& [pid, inst] : tutorials_)
        if (inst.step >= 25 && inst.step <= 27)
            pids.push_back(pid);

    const double nowT = world_.time();
    for (const auto& pid : pids)
    {
        auto it = tutorials_.find(pid);
        if (it == tutorials_.end())
            continue;
        auto& inst = it->second;
        auto* player = world_.entity(pid);
        Connection* conn = clientOf(pid);
        if (!player)
            continue;

        // --------------------------------------------------------------
        // SPACE 1 (step 25): Outpost Welcome & Dispatch Board
        // --------------------------------------------------------------
        if (inst.step == 25)
        {
            if (inst.subPhase == 0 && nowT - inst.phaseAt >= 1.3)
            {
                inst.subPhase = 1;
                inst.phaseAt = nowT;
                const std::string famName = wGiftDisplayName(player->gift);
                tutorialShowCutscene(
                    inst, "w_1_welcome", "Marshal Aldric Frosthem", inst.verrickId,
                    "/normal Welcome to Whitefang Warden Outpost, " + player->name + ". Snow sits thick on the sill nine months out of twelve, and you'll earn every thread of that black-and-silver cloak. /stern A " + famName + " wolf, born Quickened and trained at the Compound—and I can already read you. " + quickenedTellWarning(player->gift),
                    {"\"Understood, Marshal. Ready for my station briefing.\""});
                if (conn) sendSnapshot(conn);
            }
            continue;
        }

        // --------------------------------------------------------------
        // SPACE 2 (step 26): Whitefang Mountain Pass
        // --------------------------------------------------------------
        if (inst.step == 26)
        {
            if (inst.subPhase == 0 && nowT - inst.phaseAt >= 1.1)
            {
                inst.subPhase = 1;
                inst.phaseAt = nowT;
                inst.playerLocked = false;
                inst.highlight = "npc:Tamsin";
                inst.highlightLabel = "Walk west along the pass and question trapper Tamsin Pinehook";
                inst.prompt = "A Warden hunt begins with local witnesses—walk up to Tamsin Pinehook by the scarred pine.";
                inst.hint = "Approach Tamsin Pinehook west along the snowy trail to question her.";
                updateMovementModes();
                if (conn) sendSnapshot(conn);
            }
            else if (inst.subPhase == 1 && !inst.cutActive)
            {
                if (const auto* tam = world_.entity(inst.crumId))
                {
                    if (std::hypot(player->position.x - tam->position.x, player->position.y - tam->position.y) <= 3.6)
                    {
                        inst.subPhase = 2;
                        inst.phaseAt = nowT;
                        inst.playerLocked = true;
                        inst.highlight.clear();
                        inst.highlightLabel.clear();
                        world_.cancelTravel(pid);
                        player->velocity = {};
                        player->path.clear();
                        player->facing = std::atan2(tam->position.y - player->position.y, tam->position.x - player->position.x);
                        tutorialShowCutscene(
                            inst, "w_2_witness", "Tamsin Pinehook", inst.crumId,
                            "/fear Stay back—oh! By the Bright One, a silver-hemmed cloak! /anxious I was checking my hare-snares when a young wolf bolted straight through the pines with two armed brutes howling at his heels!",
                            {"\"Easy, friend—silver hem. Tell me what coat and Gift you saw.\"",
                             "\"Which way did the armed wolves go? Did they carry Watch badges?\""});
                        updateMovementModes();
                        if (conn) sendSnapshot(conn);
                    }
                }
            }
            else if (inst.subPhase == 3 && !inst.cutActive)
            {
                // Proximity fallback: if player walks straight up toward Kip before clicking SMELL/LISTEN, advance cleanly!
                if (const auto* kip = world_.entity(inst.partnerId);
                    kip && std::hypot(player->position.x - kip->position.x, player->position.y - kip->position.y) <= 6.5)
                {
                    onWardenTutorialAction(pid, "smell");
                    continue;
                }
                // Keep subtle periodic sound cue from the northwest basin while waiting for Smell/Listen
                if (nowT - inst.lastSnapshotPush >= 3.2)
                {
                    inst.lastSnapshotPush = nowT;
                    tutorialTriggerSound(inst, "footstep", true, 12.5, 14.5);
                    if (conn) sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 4 && !inst.cutActive)
            {
                if (const auto* kip = world_.entity(inst.partnerId))
                {
                    if (std::hypot(player->position.x - kip->position.x, player->position.y - kip->position.y) <= 5.5)
                    {
                        inst.subPhase = 5;
                        inst.phaseAt = nowT;
                        inst.playerLocked = true;
                        inst.highlight.clear();
                        inst.highlightLabel.clear();
                        world_.cancelTravel(pid);
                        player->velocity = {};
                        player->path.clear();
                        player->facing = std::atan2(kip->position.y - player->position.y, kip->position.x - player->position.x);
                        const std::string leadCatcher = inst.guardIds.empty() ? inst.partnerId : inst.guardIds[0];
                        tutorialShowCutscene(
                            inst, "w_2_confront", "Unbadged Catcher Captain", leadCatcher,
                            "/anger Step off the snow, black-cloak! We've got good Ridgemere silver waiting for a live Quickened youth—Concord census or no! /cruel Throw the iron net and drop the Warden too!",
                            {"\"Step behind my cloak, Kip. Drop the iron nets—by Upper Accord writ!\"",
                             "\"Lay one claw on a Quickened youth and you answer to my Gift!\""});
                        updateMovementModes();
                        if (conn) sendSnapshot(conn);
                    }
                }
            }
            else if (inst.subPhase == 6)
            {
                if (player->cellId != inst.cellId)
                {
                    finishWardenTutorial(conn, pid, true);
                    continue;
                }
                const bool inFight = world_.inBattle(pid);
                if (!inFight && nowT - inst.phaseAt >= 0.7)
                {
                    const bool routed = !wAllFoesDown(world_, inst.guardIds, inst.cellId) &&
                                        player->downedLeft <= 0.0 && player->hurt < 95.0 &&
                                        std::all_of(inst.guardIds.begin(), inst.guardIds.end(), [&](const std::string& gid) {
                                            const auto* g = world_.entity(gid);
                                            return !g || g->cellId != inst.cellId || g->downedLeft > 0.0 || g->hurt >= 65.0;
                                        });
                    const bool won = wAllFoesDown(world_, inst.guardIds, inst.cellId) || routed;
                    if (won)
                    {
                        inst.subPhase = 7;
                        inst.phaseAt = nowT;
                        inst.playerLocked = true;
                        inst.highlight.clear();
                        inst.highlightLabel.clear();
                        inst.prompt.clear();
                        inst.hint.clear();
                        wEnsureBattleReady(world_, *player, pid);
                        tutorialShowCutscene(
                            inst, "w_2_maverick_choice", "Kip Brackenpelt", inst.partnerId,
                            "/fear Don't—please, I didn't ask to be born Quickened! I kept it hidden since I was a pup! /anxious One of the downed catchers dropped a brass phial of sweet poppy-sedative and a torn parchment scrap near his cuff...",
                            {"Lower your stance and offer Kip the silver hem: \"You're safe. Come up to Whitefang Outpost—we'll teach you to control your Gift.\"",
                             "Cite the Concord Charter firmly: \"Unsworn Quickened wolves are bound by law to report to the Order. Walk ahead of me to Whitefang.\"",
                             "Pin the downed catcher first and yank the torn parchment from his sleeve before escorting Kip to Whitefang."},
                            false);
                        updateMovementModes();
                        if (conn) sendSnapshot(conn);
                    }
                    else
                    {
                        // Seamless recovery retry (handles defeat, flee, or draw cleanly with zero soft-lock!)
                        wEnsureBattleReady(world_, *player, pid);
                        player->downedLeft = 0.0;
                        wRepositionFoesNear(world_, *player, inst.guardIds);
                        if (auto* kip = world_.entity(inst.partnerId))
                        {
                            kip->hurt = 0.0;
                            kip->downedLeft = 0.0;
                            kip->stamina = 100.0;
                            kip->leaderId = pid;
                        }
                        for (const auto& gid : inst.guardIds)
                            if (auto* g = world_.entity(gid))
                            {
                                g->hurt = 30.0;
                                g->downedLeft = 0.0;
                                g->stamina = 60.0;
                            }
                        inst.phaseAt = nowT;
                        if (conn)
                            system(conn, "Kip hauls you back behind a granite drift as you catch your breath—mana restored, ready to strike back!");
                        std::vector<std::string> extra;
                        for (std::size_t i = 1; i < inst.guardIds.size(); ++i)
                            extra.push_back(inst.guardIds[i]);
                        if (!inst.guardIds.empty())
                        {
                            const auto res = world_.startScriptedBattle(pid, inst.guardIds[0], extra);
                            if (!res.ok)
                            {
                                for (const auto& gid : inst.guardIds)
                                    if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
                            }
                        }
                        if (conn) sendSnapshot(conn);
                    }
                }
            }
            continue;
        }

        // --------------------------------------------------------------
        // SPACE 3 (step 27): Return to Whitefang Outpost — Empty Ledger
        // --------------------------------------------------------------
        if (inst.step == 27)
        {
            if (inst.subPhase == 0 && nowT - inst.phaseAt >= 1.2)
            {
                inst.subPhase = 1;
                inst.phaseAt = nowT;
                const std::string mav = inst.extraChoices["opening_maverick"];
                const std::string creed = inst.extraChoices["warden_creed"];
                const std::string mNote = mav == "mercy"
                    ? "You brought the youth in whole and unchained—kept your word about the cloak being a shield."
                    : mav == "strict"
                        ? "You brought the youth in by the letter of the Charter—orderly, clean, and without needless bloodshed."
                        : "You had the presence of mind to strip that torn royal parchment off the catcher before bringing the youth in—sharp work.";
                const std::string cNote = creed == "shadow" ? " Ears first, just like you promised." : "";
                tutorialShowCutscene(
                    inst, "w_3_debrief", "Marshal Aldric Frosthem", inst.verrickId,
                    "/satisfied Kip is warming by the hearth—scared half out of his fur, but steady now that someone spoke to him like a wolf instead of a monster. /normal " + mNote + cNote,
                    {"\"Who pays unbadged catchers to haul iron nets into the Whitefangs, Marshal?\""});
                if (conn) sendSnapshot(conn);
            }
            else if (inst.subPhase == 4 && nowT - inst.phaseAt >= 2.3)
            {
                finishWardenTutorial(conn, pid, false);
            }
            continue;
        }
    }
    (void)real;
}

// ============================================================================
// PART C: MAIN CAMPAIGN ("The Black-and-Silver Reckoning", Acts I-IV)
//         + 3 Chapter Duties ("The Maverick's Wake", "Census Audits",
//           "Chapter Logistics")
// ============================================================================
void Game::refreshWardenCampaignMarker(storylines::Storyline& q)
{
    if (q.steps.empty())
        return;
    auto& st = q.steps[0];
    const int act = currentWardenAct(&q);
    if (act == 1)
    {
        if (!wObDone(&q, 0))
            st.marker = wardenCellMarker("r2_the_administrative_wing", "1.1 Royal Paw Cedric Rook (Administrative Wing)", 16.0);
        else if (!wObDone(&q, 1))
            st.marker = wardenLandmarkMarker("poi_sunfields_clapper_cache", "1.2 Smell The Ditch-Buried Bell Clapper (Sunfields)", 18.0);
        else if (!wObDone(&q, 2))
            st.marker = wardenLandmarkMarker("poi_se_fen_cache", "1.3 Search The Bog-Oak Strongbox (Swamp Edge)", 18.0);
        else if (!wObDone(&q, 3))
            st.marker = wardenNpcMarker("rm_sump_broker_verrick", "1.3 Interrogate Verrick Coalwhisker (The Knucklebones)", 16.0);
    }
    else if (act == 2)
    {
        if (!wObDone(&q, 0))
            st.marker = wardenCellMarker("r2_the_keep", "2.1 Watch Sergeant Bettany Nailley (The Watch Office)", 16.0);
        else if (!wObDone(&q, 1))
            st.marker = wardenLandmarkMarker("poi_ochre_caravan_ribs", "2.1 Examine The Bleached Caravan Ribs (Southern Road)", 18.0);
        else if (!wObDone(&q, 2))
            st.marker = wardenLandmarkMarker("poi_lime_cart", "2.2 Smell The Overturned Lime Cart (West Road)", 18.0);
        else if (!wObDone(&q, 3))
            st.marker = wardenCellMarker("r2_the_administrative_wing", "2.3 Confront Royal Paw Cedric Rook (Administrative Wing)", 16.0);
        else if (!wObDone(&q, 4) || !wObDone(&q, 5))
            st.marker = wardenLandmarkMarker("poi_highmere_hermitage", "2.3 Raid Highmere Hermitage (Whitefang Mountains)", 20.0);
    }
    else if (act == 3)
    {
        if (!wObDone(&q, 0))
            st.marker = wardenNpcMarker("rm_sump_lieutenant_kestrel", "3.1 Bargain with Kestrel Cinderpaw (The Knucklebones)", 16.0);
        else if (!wObDone(&q, 1) || !wObDone(&q, 2))
            st.marker = wardenLandmarkMarker("poi_sump_fighting_pits", "3.2 Price I: Flush Rival Enforcers at The Sump Cellar Pits", 18.0);
        else if (!wObDone(&q, 3))
            st.marker = wardenLandmarkMarker("poi_heights_bell_step", "3.2 Price II: Search The Heights Bell-Step (Blackmail Ledger)", 18.0);
        else if (!wObDone(&q, 4))
            st.marker = wardenLandmarkMarker("poi_sea_cave_cove", "3.2 Price III: Examine The Smugglers' Sea-Cave (Coast)", 18.0);
        else if (!wObDone(&q, 5))
            st.marker = wardenLandmarkMarker("poi_palace_undercroft_grate", "3.3 Search The Palace Undercroft Grate (Administrative Wing)", 16.0);
    }
    else if (act == 4)
    {
        if (!wObDone(&q, 0))
            st.marker = wardenLandmarkMarker("poi_palace_undercroft_grate", "4.1 Dilemma: Palace Undercroft Grate (Pups) OR Prince Alden (Antechamber)", 20.0);
        else if (!wObDone(&q, 1))
            st.marker = wardenLandmarkMarker("poi_ridgemere_main_gates", "4.2 Battle of the Palace: Northgate Palisade", 22.0);
        else if (!wObDone(&q, 2))
            st.marker = wardenNpcMarker("rm_warden_marshal", "4.2 Report to Marshal Aldric Frosthem (Whitefang Outpost)", 16.0);
    }
}

void Game::startWardenCampaignAct(Connection* c, const std::string& playerId, int act, bool announce)
{
    const std::string qId = "warden-campaign-" + playerId;
    auto* q = storylines_.find(qId);
    json::Value keptChoices = (q && q->choices.isObject()) ? q->choices : json::Value::object();

    // Carry forward opening choices from Bridge Quest if present!
    if (const auto* bq = storylines_.find("warden-bridge-" + playerId); bq && bq->choices.isObject())
    {
        for (const char* k : {"warden_creed", "opening_maverick", "opening_stance"})
            if (keptChoices.string(k).empty() && !bq->choices.string(k).empty())
                keptChoices.set(k, bq->choices.string(k));
    }

    if (!q)
    {
        storylines::Storyline fresh;
        fresh.id = qId;
        fresh.kind = "personal";
        fresh.source = "storykeeper";
        fresh.templateId = "camp-warden-order";
        fresh.owner = playerId;
        fresh.title = "Warden Order — The Black-and-Silver Reckoning";
        fresh.premise = "Uncover why Ridgemere's Quickened birth census fell to zero, unmask Royal Paw Cedric Rook's conspiracy, and settle the Black-and-Silver Reckoning.";
        fresh.state = "running";
        fresh.began = now();
        fresh.lastActivity = fresh.began;
        fresh.participants[playerId] = {fresh.began, -1};
        fresh.tracking.insert(playerId);
        fresh.choices = keptChoices;
        storylines_.add(std::move(fresh));
        q = storylines_.find(qId);
    }
    if (!q)
        return;

    q->state = "running";
    q->lastActivity = now();
    q->choices = keptChoices;
    q->steps.clear();

    storylines::Step st;
    auto addOb = [&](const std::string& line) {
        storylines::Objective ob;
        ob.kind = "told";
        ob.line = line;
        st.objectives.push_back(std::move(ob));
    };

    if (act == 1)
    {
        q->title = "Warden Order — Act I: The Quiet Disappearances";
        q->premise = "Reported Quickened births across Ridgemere have dropped to zero. Meet Royal Paw Cedric Rook in the Administrative Wing, smell the scorched hearth in Sunfields, search the swamp drop, and interrogate Verrick Coalwhisker.";
        st.title = "Act I: The Quiet Disappearances";
        st.text = "Meet Royal Paw Cedric Rook in The Administrative Wing for missing-wolf census files, inspect the Sunfields bell-clapper cache, search the Bog-Oak Strongbox, and interrogate Verrick Coalwhisker.";
        addOb("1.1 The Helpful Bureaucrat: Meet Royal Paw Cedric Rook in The Administrative Wing.");
        addOb("1.2 The Ash-Stained Hearth: Smell or examine The Ditch-Buried Bell Clapper in Sunfields.");
        addOb("1.3 The False Trail: Search The Bog-Oak Strongbox on the swamp edge.");
        addOb("1.3 The False Trail: Interrogate Verrick Coalwhisker at The Knucklebones.");
    }
    else if (act == 2)
    {
        q->title = "Warden Order — Act II: Night Movements";
        q->premise = "Enlist Watch Sergeant Bettany Nailley for night stakeouts, trace midnight wagon ruts and a sedative-soaked lime cart carrying a Palace Logistics Seal, confront Cedric Rook, and survive his trap at Highmere.";
        st.title = "Act II: Night Movements";
        st.text = "Bypass the Palace and enlist Watch Sergeant Bettany Nailley at The Watch Office, trace the midnight wagons, confront Royal Paw Cedric Rook, and survive the Highmere Hermitage ambush.";
        addOb("2.1 The Midnight Wagons: Enlist Watch Sergeant Bettany Nailley at The Watch Office.");
        addOb("2.1 The Midnight Wagons: Examine The Bleached Caravan Ribs along the southern road.");
        addOb("2.2 The Scent of Sedative: Smell or examine The Overturned Lime Cart.");
        addOb("2.3 The Vanishing Act: Confront Royal Paw Cedric Rook in The Administrative Wing.");
        addOb("2.3 The Vanishing Act: Investigate The Highmere Hermitage in the Whitefang Mountains.");
        addOb("2.3 The Vanishing Act: Survive and defeat the anti-Warden crossbow kill-box at Highmere.");
    }
    else if (act == 3)
    {
        q->title = "Warden Order — Act III: Keys to the Dungeon";
        q->premise = "With the Palace sealed by corrupted guards, strike a bitter bargain with Kestrel Cinderpaw, pay three Syndicate prices, and breach The Palace Undercroft Grate beneath the Administrative Wing.";
        st.title = "Act III: Keys to the Dungeon";
        st.text = "Meet Kestrel Cinderpaw at The Knucklebones for the secret Palace undercroft blueprints, pay the Syndicate's three prices, and search The Palace Undercroft Grate.";
        addOb("3.1 The Unlikely Bargain: Meet Kestrel Cinderpaw at The Knucklebones.");
        addOb("3.2 Price I: Enter The Sump Cellar Pits to flush out rival wharf enforcers.");
        addOb("3.2 Price I: Defeat the rival wharf enforcers alongside Kestrel.");
        addOb("3.2 Price II: Search The Heights Bell-Step to lift the magistrate's blackmail ledger.");
        addOb("3.2 Price III: Examine The Smugglers' Sea-Cave and let Syndicate boats slip past.");
        addOb("3.3 Beneath the Throne: Search The Palace Undercroft Grate inside The Administrative Wing.");
    }
    else
    {
        q->title = "Warden Order — Act IV: The Black-and-Silver Reckoning";
        q->premise = "Alarms ring through Ridgemere Palace! Make the Warden's Dilemma—rescue the captive Quickened pups beneath the Administrative Wing OR warn Prince Alden in the Antechamber—then crush Cedric Rook's guard ring at Northgate.";
        st.title = "Act IV: The Black-and-Silver Reckoning";
        st.text = "Choose: Smell/examine The Palace Undercroft Grate (Path A: Rescue Pups First) OR speak to Prince Alden Harrowgate in The Antechamber (Path B: Save the Throne First), then defeat Cedric Rook's guard ring at Northgate and report to Marshal Aldric.";
        addOb("4.1 The Warden's Dilemma: Smell The Palace Undercroft Grate (Path A: Rescue Pups) OR speak to Prince Alden in The Antechamber (Path B: Save the Throne).");
        addOb("4.2 The Battle of the Palace: Defeat Royal Paw Cedric Rook's anti-Warden guard ring at Northgate Bridge & Palisade.");
        addOb("4.2 Reckoning Complete: Report the fall of the conspiracy to Marshal Aldric Frosthem at Whitefang Outpost.");
    }

    q->steps.push_back(std::move(st));
    refreshWardenCampaignMarker(*q);
    storylines_.touch();
    journalViews_.erase(playerId);
    record(StoryBook);

    if (c && announce)
    {
        if (act == 1)
            system(c, "WARDEN CAMPAIGN — Act I: The Quiet Disappearances! Meet Royal Paw Cedric Rook in The Administrative Wing to inspect Ridgemere's missing-wolf census records.");
        else if (act == 2)
            system(c, "WARDEN CAMPAIGN — Act II: Night Movements! The Syndicate didn't keep the pup—a masked buyer in a royal carriage hired them. Enlist Watch Sergeant Bettany Nailley at The Watch Office.");
        else if (act == 3)
            system(c, "WARDEN CAMPAIGN — Act III: Keys to the Dungeon! Cedric Rook has locked down the Palace. Swallow Warden pride and meet Kestrel Cinderpaw at The Knucklebones.");
        else
            system(c, "WARDEN CAMPAIGN — Act IV: The Black-and-Silver Reckoning! Choose: Smell/examine The Palace Undercroft Grate (Path A: Rescue Pups First) OR rush to Prince Alden in The Antechamber (Path B: Save the Throne First)!");
        sendSnapshot(c);
    }
}

// ============================================================================
// Private Campaign Door / Instance Intercepts (beforeDoorTransition)
// ============================================================================
bool Game::enterWardenCampaignInstance(const std::string& playerId, const Door& door)
{
    const auto* srcCell = world_.cell(door.cellId);
    const auto* targetCell = world_.cell(door.targetCell);
    if (!srcCell || !targetCell)
        return false;

    // 1. Inside private Warden Opening Space 1 (inst_warden_outpost_<pid>):
    //    Stepping through the Outpost Gate when subPhase == 10 transitions smoothly into Space 2!
    if (door.cellId.rfind("inst_warden_outpost_", 0) == 0)
    {
        auto it = tutorials_.find(playerId);
        if (it == tutorials_.end() || it->second.step != 25)
            return false;
        auto& inst = it->second;
        if (inst.subPhase < 10)
        {
            if (auto* c = clientOf(playerId))
                system(c, "Finish reviewing Marshal Aldric's Black-Wax Dispatch Board before stepping out into the pass.");
            return true;
        }
        // Launch Space 2: Whitefang Mountain Pass (step 26)!
        const std::string passCell = "inst_warden_pass_" + playerId;
        if (!world_.cell(passCell))
        {
            world_.createInstanceCell(
                passCell, "Whitefang Mountain Pass", buildWhitefangPassMap(),
                true, Weather::Snow, 2.35, 0.72,
                "Cold mountain snow sweeps between granite ridges and wind-bent pines along the Whitefang Pass.");
        }
        const std::string tamsinId = "inst_warden_tamsin_" + playerId;
        const std::string kipId = "inst_warden_kip_" + playerId;
        const std::string c1Id = "inst_warden_catcher1_" + playerId;
        const std::string c2Id = "inst_warden_catcher2_" + playerId;

        Vec2 tSpot{33.5, 16.5}, kSpot{10.5, 14.5}, c1Spot{13.5, 13.5}, c2Spot{14.0, 15.8}, startSpot{43.5, 16.5}, wt{};
        if (world_.findWalkableNear(passCell, tSpot, wt)) tSpot = wt;
        if (world_.findWalkableNear(passCell, kSpot, wt)) kSpot = wt;
        if (world_.findWalkableNear(passCell, c1Spot, wt)) c1Spot = wt;
        if (world_.findWalkableNear(passCell, c2Spot, wt)) c2Spot = wt;
        if (world_.findWalkableNear(passCell, startSpot, wt)) startSpot = wt;

        if (!world_.entity(tamsinId))
        {
            auto& t = world_.addInstanceNpc(tamsinId, "Tamsin Pinehook", passCell, tSpot, 0.0,
                                            wardenWolfLook("warden_tamsin_pinehook", false, "female"));
            t.age = 44;
            t.description = "A weathered mountain trapper clutching her wool coat beside a lightning-scarred pine.";
        }
        if (!world_.entity(kipId))
        {
            auto& k = world_.addInstanceNpc(kipId, "Kip Brackenpelt", passCell, kSpot, 0.0,
                                            wardenWolfLook("warden_kip_brackenpelt", false, "male"));
            k.age = 15;
            k.description = "A frightened russet adolescent wolf born Quickened, pressed back against a granite boulder.";
            k.strength = 42;
            k.fightingSkill = 42;
        }
        if (!world_.entity(c1Id))
        {
            auto& g1 = world_.addInstanceNpc(c1Id, "Unbadged Catcher Captain", passCell, c1Spot, 3.14,
                                             wardenWolfLook("warden_catcher_1", false, "male"));
            g1.age = 35;
            g1.description = "A hard-eyed mercenary hauling weighted iron net-links and smelling of poppy-smoke.";
            g1.strength = 34;
            g1.fightingSkill = 34;
            g1.hurt = 24.0;
        }
        if (!world_.entity(c2Id))
        {
            auto& g2 = world_.addInstanceNpc(c2Id, "Unbadged Net-Handler", passCell, c2Spot, 3.14,
                                             wardenWolfLook("warden_catcher_2", false, "female"));
            g2.age = 31;
            g2.description = "An unbadged catcher in dark wool clutching a brass poppy-sedative phial.";
            g2.strength = 34;
            g2.fightingSkill = 34;
            g2.hurt = 24.0;
        }

        const std::string oldHall = inst.cellId;
        if (!inst.verrickId.empty())
            world_.removeInstanceNpc(inst.verrickId);
        world_.teleport(playerId, passCell, startSpot.x, startSpot.y);
        if (auto* p = world_.entity(playerId))
        {
            wEnsureBattleReady(world_, *p, playerId);
            p->facing = 3.14159; // Facing west down the pass
            p->velocity = {};
            p->path.clear();
        }
        if (oldHall.rfind("inst_warden_outpost_", 0) == 0 && world_.cell(oldHall))
            world_.removeInstanceCell(oldHall);

        inst.cellId = passCell;
        inst.step = 26;
        inst.subPhase = 0;
        inst.phaseAt = world_.time();
        inst.playerLocked = true;
        inst.verrickId.clear();
        inst.crumId = tamsinId;
        inst.partnerId = kipId;
        inst.guardIds = {c1Id, c2Id};
        inst.highlight.clear();
        inst.highlightLabel.clear();
        inst.prompt.clear();
        inst.hint.clear();
        tutorialTriggerFade(inst, "in", "THE UNSWORN QUICKENED", "Whitefang Mountain Pass", 1600);
        updateMovementModes();
        if (auto* c = clientOf(playerId)) sendSnapshot(c);
        return true;
    }

    // 2. Allow clean exit from 24/7 office instances (Administrative Wing / Watch Office)
    if (door.cellId.rfind("inst_warden_office_", 0) == 0)
        return false;

    // 3. Prevent accidental early door escape from Space 3 return hall or private campaign battle instances!
    if (door.cellId.rfind("inst_warden_", 0) == 0)
    {
        if (auto* c = clientOf(playerId))
            system(c, "Finish the scene here before stepping back outside.");
        return true;
    }

    // 4. 24/7 Guaranteed Office Meetings: During active Warden beats needing Royal Paw Cedric Rook
    //    (Act 1.1 / Act 2.3) or Watch Sergeant Bettany Nailley (Act 2.1), open a clean private office
    //    instance with them on duty in the main hall (never off-shift, offstage, or behind locked partitions!).
    if (!targetCell->outdoors)
    {
        const auto* q = storylines_.find("warden-campaign-" + playerId);
        const int act = (q && q->state == "running") ? currentWardenAct(q) : 0;

        const bool needCedric = (targetCell->id == "r2_the_administrative_wing") &&
                                ((act == 1 && !wObDone(q, 0)) || (act == 2 && wObDone(q, 2) && !wObDone(q, 3)));
        if (needCedric)
        {
            const Entity* liveC = world_.entity("rmx_cedric_rook");
            const std::string offCell = "inst_warden_office_cedric_" + playerId;
            if (srcCell->id != offCell)
            {
                if (!world_.cell(offCell) && !world_.cloneIndoorInstance("r2_the_administrative_wing", offCell))
                    return false;
                const std::string cid = "inst_warden_cedric_" + playerId;
                if (!world_.entity(cid))
                {
                    const auto* ic = world_.cell(offCell);
                    Vec2 cSpot = ic ? Vec2{ic->width * 0.5, ic->height * 0.5} : Vec2{20.0, 12.0};
                    Vec2 wt{};
                    if (world_.findWalkableNear(offCell, cSpot, wt)) cSpot = wt;
                    Appearance cLook = liveC ? Appearance(*liveC->appearance) : wardenWolfLook("rmx_cedric_rook", true, "male");
                    auto& e = world_.addInstanceNpc(cid, "Cedric Rook", offCell, cSpot, 1.57, cLook);
                    e.age = liveC ? liveC->age : 44;
                    e.description = liveC ? liveC->description : "Ridgemere's smooth-spoken Royal Paw working late over Administrative Wing ledgers.";
                    e.activity = "reviewing census rolls by lamplight";
                }
                world_.cancelTravel(playerId);
                if (world_.teleport(playerId, offCell, door.arrival.x, door.arrival.y).ok)
                {
                    if (auto* p = world_.entity(playerId)) { p->velocity = {}; p->path.clear(); }
                    updateMovementModes();
                    if (auto* c = clientOf(playerId)) sendSnapshot(c);
                    return true;
                }
            }
        }

        const bool needBettany = (targetCell->id == "r2_the_keep") && (act == 2 && !wObDone(q, 0));
        if (needBettany)
        {
            const Entity* liveB = world_.entity("rm_bettany_nailley");
            const std::string offCell = "inst_warden_office_bettany_" + playerId;
            if (srcCell->id != offCell)
            {
                if (!world_.cell(offCell) && !world_.cloneIndoorInstance("r2_the_keep", offCell))
                    return false;
                const std::string bid = "inst_warden_bettany_off_" + playerId;
                if (!world_.entity(bid))
                {
                    const auto* ic = world_.cell(offCell);
                    Vec2 bSpot = ic ? Vec2{ic->width * 0.5, ic->height * 0.5} : Vec2{11.0, 10.0};
                    Vec2 wt{};
                    if (world_.findWalkableNear(offCell, bSpot, wt)) bSpot = wt;
                    Appearance bLook = liveB ? Appearance(*liveB->appearance) : wardenWolfLook("rm_bettany_nailley", false, "female");
                    auto& e = world_.addInstanceNpc(bid, "Bettany Nailley", offCell, bSpot, 1.57, bLook);
                    e.age = liveB ? liveB->age : 26;
                    e.description = liveB ? liveB->description : "Watch Sergeant Bettany Nailley reviewing night patrol tallies by lantern-light.";
                    e.activity = "checking night patrol tallies";
                }
                world_.cancelTravel(playerId);
                if (world_.teleport(playerId, offCell, door.arrival.x, door.arrival.y).ok)
                {
                    if (auto* p = world_.entity(playerId)) { p->velocity = {}; p->path.clear(); }
                    updateMovementModes();
                    if (auto* c = clientOf(playerId)) sendSnapshot(c);
                    return true;
                }
            }
        }
    }

    return false;
}

// ============================================================================
// Dialogue Entry Hook (Bridge + Acts I-IV + All 3 Chapter Duties)
// ============================================================================
bool Game::tryWardenCampaignTalk(Connection* c, const std::string& playerId, const std::string& npcId)
{
    if (tutorials_.count(playerId))
    {
        // Space 2: Clicking directly on Tamsin Pinehook while unlocked opens her witness scene immediately!
        auto& inst = tutorials_.at(playerId);
        if (inst.step == 26 && inst.subPhase == 1 && npcId == inst.crumId && !inst.cutActive)
        {
            inst.subPhase = 2;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.highlight.clear();
            inst.highlightLabel.clear();
            world_.cancelTravel(playerId);
            if (auto* p = world_.entity(playerId))
            {
                p->velocity = {};
                p->path.clear();
                if (const auto* tam = world_.entity(inst.crumId))
                    p->facing = std::atan2(tam->position.y - p->position.y, tam->position.x - p->position.x);
            }
            tutorialShowCutscene(
                inst, "w_2_witness", "Tamsin Pinehook", inst.crumId,
                "/fear Stay back—oh! By the Bright One, a silver-hemmed cloak! /anxious I was checking my hare-snares when a young wolf bolted straight through the pines with two armed brutes howling at his heels!",
                {"\"Easy, friend—silver hem. Tell me what coat and Gift you saw.\"",
                 "\"Which way did the armed wolves go? Did they carry Watch badges?\""});
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        return false;
    }

    const auto* npc = world_.entity(npcId);
    if (!npc)
        return false;

    const bool isGorm = wIsGormNpc(npc, npcId);
    const bool isCedric = wIsCedricNpc(npc, npcId);
    const bool isBettany = wIsBettanyNpc(npc, npcId);
    const std::string qId = "warden-campaign-" + playerId;
    auto* q = storylines_.find(qId);
    const int act = (q && q->state == "running") ? currentWardenAct(q) : 0;

    // ------------------------------------------------------------------
    // PART B: BRIDGE QUEST ("The First Mandate of the Silver Hem")
    // ------------------------------------------------------------------
    if (auto* bq = storylines_.find("warden-bridge-" + playerId); bq && bq->state == "running")
    {
        if (isGorm && !wObDone(bq, 1))
        {
            const std::string creed = wChoice(bq, "warden_creed");
            const std::string mav = wChoice(bq, "opening_maverick");
            const std::string stance = wChoice(bq, "opening_stance");
            const std::string note1 = mav == "interrogate"
                ? "/amused Word travels fast down from the peaks—Marshal Aldric already sent a courier about that royal carriage chit you pulled off the pass catchers. "
                : mav == "mercy"
                    ? "/satisfied Word reached the Sump before you did—you brought that russet youth up to Whitefang unchained and whole. Good heart under the silver hem. "
                    : mav == "strict"
                        ? "/stern Word reached the Sump before you did—clean Charter work up in the snow pass. "
                        : "/normal Word from Whitefang travels fast, Warden. ";
            const std::string note2 = stance == "suspicious"
                ? "/doubt You're right not to trust Palace lavender. "
                : stance == "unilateral"
                    ? "/concern Keep your temper leashed inside the walls until we hold signed ink—Ridgemere's Houses bite back. "
                    : creed == "shadow"
                        ? "/satisfied Good instincts—watch quietly first. "
                        : "/normal Walk straight through the front door first and let them think you're green. ";
            startWardenScene(
                c, playerId, "w_bridge_gorm", "The First Mandate of the Silver Hem",
                "Gorm Plankgate", npcId,
                note1 + note2 + "/stern Marshal Aldric's sealed coastal orders are already on my desk: Ridgemere's Quickened birth count fell to zero this quarter. Royal Paw Cedric Rook in The Administrative Wing offered full census files—meet him, read between every line, and find where those pups went.",
                {"\"Understood, Gorm. I'll meet Royal Paw Cedric Rook in The Administrative Wing.\""},
                false, npcId);
            return true;
        }
    }

    // ------------------------------------------------------------------
    // DIRECT ACT I ENTRY via Marshal Aldric (when player isn't on Keepers Act 3.2!)
    // ------------------------------------------------------------------
    const auto* kq = storylines_.find("keepers-campaign-" + playerId);
    const bool keepersNeedsMarshal = kq && kq->state == "running" && !kq->steps.empty() &&
                                     kq->steps[0].title.find("Act III") != std::string::npos && !wObDone(kq, 0);
    if (npcId == "rm_warden_marshal" && !q && !keepersNeedsMarshal)
    {
        const auto* bq = storylines_.find("warden-bridge-" + playerId);
        if (!bq || bq->state == "completed")
        {
            startWardenScene(
                c, playerId, "w_start_act1", "The Warden Order",
                npc->name, npcId,
                "/stern Quickened birth reports across Ridgemere fell to zero this quarter—mathematically impossible in a city that size. /normal Royal Paw Cedric Rook in The Administrative Wing offered to open his missing-wolf census files. Will you take the Black-and-Silver mandate and investigate?",
                {"\"Pin my seal, Marshal. I'll meet Royal Paw Cedric Rook at once.\"",
                 "\"Not right now—I'm here on other business.\""},
                false, npcId);
            return true;
        }
    }

    // ------------------------------------------------------------------
    // ACT I NPC CONVERSATIONS
    // ------------------------------------------------------------------
    if (act == 1)
    {
        if (isCedric && !wObDone(q, 0))
        {
            const std::string stance = wChoice(q, "opening_stance");
            const std::string mav = wChoice(q, "opening_maverick");
            const std::string openLine = stance == "unilateral"
                ? "/amused A Warden striding straight into The Administrative Wing with mountain snow still on your cloak—how refreshingly direct. "
                : "/happy Ah, the Warden Order's envoy from Whitefang! Welcome to The Administrative Wing—please, examine our parish rolls freely. ";
            const std::string extraOpt = (mav == "interrogate")
                ? "\"Save the tea, Cedric. Why did unbadged catchers in Whitefang Pass carry a silver-stamped Palace carriage chit?\""
                : "\"Zero Quickened births across all of Ridgemere in three months? Somebody is cooking your rolls.\"";
            startWardenScene(
                c, playerId, "w_1_1_cedric", "Act I: The Helpful Bureaucrat",
                npc->name, npcId,
                openLine + "/normal As you can see, our ledgers show no registered Quickened births this quarter—though an honest Warden might check a nasty fire rumor down in Sunfields near The Ditch-Buried Bell Clapper. Rough Sump smugglers have been prowling the farms.",
                {extraOpt,
                 "\"Appreciate the prompt ledgers, Royal Paw. I'll head out to Sunfields and check the ash myself.\""},
                false, npcId);
            return true;
        }
        if (npcId == "rm_sump_broker_verrick" && wObDone(q, 2) && !wObDone(q, 3))
        {
            startWardenScene(
                c, playerId, "w_1_3_verrick", "Act I: The False Trail",
                npc->name, npcId,
                "/surprise Easy—keep that silver hem off my mahogany bar! /anxious Alright, alright! My runners left that Bog-Oak Strongbox by the swamp, sure—but the Sump Syndicate NEVER keeps Quickened pups! A masked client in a lavender-scented royal carriage paid double gold for a snatch and took the cub straight out of our paws!",
                {"\"Drop names, Verrick, or the Warden Order tears The Knucklebones down to the pilings!\"",
                 "\"Give me the carriage route and I'll leave your tavern off my official report.\""},
                false, npcId);
            return true;
        }
    }

    // ------------------------------------------------------------------
    // ACT II NPC CONVERSATIONS
    // ------------------------------------------------------------------
    if (act == 2)
    {
        if (isBettany && !wObDone(q, 0))
        {
            const std::string creed = wChoice(q, "warden_creed");
            const std::string creedNod = creed == "shield"
                ? "/satisfied Word from Whitefang says you wear that cloak as a shield—that's the only kind of Warden I'll share night duty with. "
                : "/stern I don't love Upper Accord stepping into Ridgemere Watch business—but missing pups make my fur stand on end. ";
            startWardenScene(
                c, playerId, "w_2_1_bettany", "Act II: The Midnight Wagons",
                npc->name, npcId,
                creedNod + "/normal Three nights running, closed lime-wagons have rolled out past The Bleached Caravan Ribs on the southern road—no Watch tally, no toll stamp, and orders from above telling my constables to look away. Inspect those wheel-ruts first, then follow the lime scent west.",
                {"\"Keep it strictly between us, Sergeant. I'll check The Bleached Caravan Ribs tonight.\""},
                false, npcId);
            return true;
        }
        if (isCedric && wObDone(q, 2) && !wObDone(q, 3))
        {
            startWardenScene(
                c, playerId, "w_2_3_cedric", "Act II: The Vanishing Act",
                npc->name, npcId,
                "/surprise A Palace Logistics Seal? Found beside an overturned lime cart reeking of poppy-sedative?! /concern By the Bright One—this is worse than smugglers. A rogue noble cabal has been forging my quartermaster stamps and stockpiling sedated captives up at The Highmere Hermitage in the Whitefangs! Head there at once before they bolt!",
                {"\"Funny how every trail points away from your desk, Cedric. I'll see Highmere for myself.\"",
                 "\"If there's a cabal at Highmere Hermitage, I'll crack it open before dawn.\""},
                false, npcId);
            return true;
        }
    }

    // ------------------------------------------------------------------
    // ACT III NPC CONVERSATIONS
    // ------------------------------------------------------------------
    if (act == 3)
    {
        if (npcId == "rm_sump_lieutenant_kestrel" && !wObDone(q, 0))
        {
            const std::string vPick = wChoice(q, "act1_verrick");
            const std::string vNote = vPick == "threatened"
                ? "/amused Verrick still has splinters under his claws from how you leaned on his bar—and now the mighty silver hem needs a lock-picker! "
                : "/amused Verrick said a Warden who keeps clean deals might come knocking once Cedric Rook bolted the Palace gates. ";
            startWardenScene(
                c, playerId, "w_3_1_kestrel", "Act III: The Unlikely Bargain",
                npc->name, npcId,
                vNote + "/normal Cedric Rook put corrupted mercenaries on every Palace stairway—you won't cross the threshold in daylight. I hold the pre-fire sewer blueprints leading straight under The Administrative Wing's bronze floor-grate. My price is three clean jobs: clear rival Wharf enforcers at The Sump Cellar Pits, lift a corrupt magistrate's blackmail ledger at The Heights Bell-Step, and look away at The Smugglers' Sea-Cave.",
                {"\"Three jobs for the Palace undercroft keys. Deal—and double-cross me at your peril, Kestrel.\"",
                 "\"Fine. Tell your runners I'll start at The Sump Cellar Pits.\""},
                false, npcId);
            return true;
        }
    }

    // ------------------------------------------------------------------
    // ACT IV NPC CONVERSATIONS
    // ------------------------------------------------------------------
    if (act == 4)
    {
        // Path B: Confront the Throne & Royal Paw First via Prince Alden Harrowgate!
        if (npcId == "rm_crown_heir_alden" && !wObDone(q, 0))
        {
            const std::string stance = wChoice(q, "opening_stance");
            const std::string stNote = stance == "diplomatic"
                ? "/surprise You're the Warden who walked through our doors by the book—and now you burst into The Antechamber smelling of Sump iron and smoke?! "
                : "/alarm Guards—wait! Hold your halberds! That's a sworn Warden cloak! ";
            startWardenScene(
                c, playerId, "w_4_1_alden", "Act IV: The Warden's Dilemma (Path B)",
                npc->name, npcId,
                stNote + "/concern Speak quickly! Alarms are ringing from the stairwells and Royal Paw Cedric Rook just demanded we seal the King's residence against a 'Warden coup'—what proof do you carry?!",
                {"Slam Cedric Rook's Palace Logistics Seal and Highmere ambush order onto the council table: \"Cedric Rook is caging Quickened pups beneath your floor—grant royal sanction NOW!\"",
                 "Wait—I should rescue the captive Quickened pups beneath the Administrative Wing first."},
                false, npcId);
            return true;
        }
        // Finale Debrief with Marshal Aldric Frosthem after Battle of the Palace!
        if (npcId == "rm_warden_marshal" && wObDone(q, 1) && !wObDone(q, 2))
        {
            const std::string path = wChoice(q, "act4_path", "pups");
            const std::string creed = wChoice(q, "warden_creed");
            const std::string mav = wChoice(q, "opening_maverick");
            const std::string pLine = path == "pups"
                ? "/satisfied You smashed the undercroft locks first, freed every caged Quickened pup, and STILL broke Cedric Rook's guard ring at Northgate. Ridgemere calls you Shield of the Quickened—and Kip won't stop grinning by the hearth."
                : "/satisfied You laid Rook's treason straight before Prince Alden, saved the Throne without a civil war, and crushed the Paw's enforcers at Northgate. The Houses name you Sword of the Black-and-Silver—and Sergeant Nailley already unlocked the undercroft cells below.";
            const std::string cEcho = creed == "shield"
                ? " You swore on your first night that the silver hem is a shield, and you proved it in fire and rain."
                : creed == "blade"
                    ? " You swore the silver hem is a blade when hesitation ruins lives—and you struck clean."
                    : " You watched, listened, and let the truth corner a Royal Paw in his own palace.";
            const std::string mEcho = mav == "interrogate"
                ? " All from one torn carriage chit you thought to pull off a catcher in the snow."
                : "";
            startWardenScene(
                c, playerId, "w_4_2_marshal", "Act IV: The Black-and-Silver Reckoning",
                npc->name, npcId,
                pLine + cEcho + mEcho + " /happy Take this Silver-Hemmed Cloak of the Reckoning, Warden. The Whitefang Outpost stands proud tonight.",
                {"\"For the silver hem and every Quickened pup in the realm, Marshal.\""},
                false, npcId);
            return true;
        }
    }

    // ------------------------------------------------------------------
    // 3 CHAPTER DUTIES (Available during Acts I-IV AND Post-Completion!)
    // ------------------------------------------------------------------
    const bool eligibleForDuties = (q != nullptr);

    // Chapter Duty 1: The Maverick's Wake (Gorm offers; Aldric OR Gorm turns in!)
    {
        const std::string sqId = "warden-side-maverick-" + playerId;
        auto* sq = storylines_.find(sqId);
        if (sq && sq->state == "running" && wObDone(sq, 0) && !wObDone(sq, 1))
        {
            if (npcId == "rm_warden_marshal" || isGorm)
            {
                const std::string how = wChoice(sq, "maverick_how", "peaceful");
                const std::string whoName = isGorm ? std::string("Gorm Plankgate") : npc->name;
                const std::string line = (npcId == "rm_warden_marshal")
                    ? (how == "peaceful"
                           ? "/satisfied Good work in the Ochre adit, Warden. The young wolf's paws are still shaking from collapsing those mine timbers, but our instructors already have him breathing steady. That's how we keep Quickened wolves alive."
                           : "/stern Strict custody logged. We'll stabilize his Gift under close watch—and pay the Ochre miners' timber tally out of chapter coin.")
                    : (how == "containment"
                           ? "/stern Threat containment dossier filed and sealed, Warden. Local miners won't form a lynch mob now that they see black-and-silver paws taking charge."
                           : "/amused Bringing a panicked youth in gently after an adit cave-in takes steady nerves. I'll send word up to Whitefang that the Ochre shaft is quiet again.");
                startWardenScene(
                    c, playerId, "w_side_mav_turnin", "Chapter Duty: The Maverick's Wake",
                    whoName, npcId,
                    line,
                    {"\"Duty logged.\""},
                    false, npcId);
                return true;
            }
        }
        if (!sq && eligibleForDuties && isGorm && wChoice(q, "gorm_mav_declined") != "yes")
        {
            startWardenScene(
                c, playerId, "w_side_mav_offer", "Chapter Duty: The Maverick's Wake",
                "Gorm Plankgate", npcId,
                "/concern Quiet word from the canyon, Warden. A terrified young unsworn Quickened wolf who kept his birth-Gift hidden since puphood just lost control inside The Abandoned Copper Adit in Ochre Canyon and brought down the timbering. /stern Track his scent inside the adit before angry miners corner him—then bring him in peacefully to Marshal Aldric or file a strict containment report with me.",
                {"\"Mark Ochre Copper Adit on my map, Gorm. I'll find him.\"",
                 "\"Not right now, Gorm.\""},
                false, npcId);
            return true;
        }
    }

    // Chapter Duty 2: Census Audits (Maren Sunfield turn-in!)
    {
        const std::string sqId = "warden-side-census-" + playerId;
        auto* sq = storylines_.find(sqId);
        if (sq && sq->state == "running" && wObDone(sq, 0) && !wObDone(sq, 1) && npcId == "rm_factor_maren_sunfield")
        {
            startWardenScene(
                c, playerId, "w_side_cen_maren", "Chapter Duty: Census Audits",
                npc->name, npcId,
                "/anxious A black-and-silver cloak on my orchard road—please, Warden, keep your voice low! Half the Sunfields cottages bolt their shutters at the sight of your hem because they think you're here to drag pups away in chains. /concern What did you find in the old Northgate parish books?",
                {"\"Nothing to fear, Maren. Our census protects Quickened pups from unlicensed catchers—let's update your village roll calmly over tea.\"",
                 "\"Concord law requires accurate bloodline rolls, Maren. Give me the honest names and my cloak stays off your lanes.\""},
                false, npcId);
            return true;
        }
    }

    // Chapter Duty 3: Chapter Logistics (Marshal Aldric turn-in!)
    {
        const std::string sqId = "warden-side-logistics-" + playerId;
        auto* sq = storylines_.find(sqId);
        if (sq && sq->state == "running" && wObDone(sq, 0) && !wObDone(sq, 1) && npcId == "rm_warden_marshal")
        {
            startWardenScene(
                c, playerId, "w_side_log_turnin", "Chapter Duty: Chapter Logistics",
                npc->name, npcId,
                "/happy You hauled the alchemical chest and Compound texts straight out of that avalanche drift—not a single phial cracked! /satisfied Every Warden stationed on Whitefang owes you a warm cup tonight.",
                {"\"Glad the sled's seals held, Marshal.\""},
                false, npcId);
            return true;
        }
    }

    // Marshal Aldric offers any unstarted Chapter Duties in a single unified menu (declining never blocks either duty or normal talk!)
    if (npcId == "rm_warden_marshal" && eligibleForDuties && !keepersNeedsMarshal && wChoice(q, "marshal_duties_declined") != "yes")
    {
        const bool needCen = !storylines_.find("warden-side-census-" + playerId);
        const bool needLog = !storylines_.find("warden-side-logistics-" + playerId);
        if (needCen || needLog)
        {
            std::vector<std::string> opts;
            if (needCen) opts.push_back("\"I'll take Chapter Duty: Census Audits (Northgate Orchard & Maren Sunfield).\"");
            if (needLog) opts.push_back("\"I'll take Chapter Duty: Chapter Logistics (Avalanche Mail-Sled salvage).\"");
            opts.push_back("\"Not right now, Marshal—just checking in.\"");
            startWardenScene(
                c, playerId, "w_side_duties_menu", "Whitefang Chapter Duties",
                npc->name, npcId,
                "/normal Whitefang has open Chapter Duties waiting whenever you can spare the time between Ridgemere leads—outlying bloodline census audits to calm the farms, and an avalanche-buried supply sled up on the northwest ridge. Which slip will you take?",
                std::move(opts),
                false, npcId);
            return true;
        }
    }

    return false;
}

// ============================================================================
// POI Interaction Hook (Space 1 Dispatch Board, Bridge, Acts I-IV, Duties)
// ============================================================================
bool Game::onWardenCampaignPoi(Connection* c, const std::string& playerId, const std::string& action, const std::string& lmId)
{
    const bool isInspect = (action == "examine_poi" || action == "smell_poi" || action == "search_poi" || action == "listen_poi");
    if (!isInspect)
        return false;

    // 1. Space 1 Instanced Black-Wax Dispatch Board!
    if (auto it = tutorials_.find(playerId); it != tutorials_.end() && it->second.step == 25 && it->second.subPhase == 4)
    {
        if (lmId == it->second.containerId || lmId == "poi_warden_dispatch_board")
        {
            auto& inst = it->second;
            inst.subPhase = 5;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.prompt.clear();
            inst.hint.clear();
            tutorialShowCutscene(
                inst, "w_1_board_read", "Marshal Aldric Frosthem", inst.verrickId,
                "/normal That's how every Warden hunt begins: coat, Gift family, last sighting, and local witness rumors—never magical pins on a chart. /alert Look at the top slip: a trapper just spotted a terrified young unsworn Quickened wolf running through Whitefang Mountain Pass with two unbadged armed strangers behind him! Step out the Outpost Gate and cut them off!",
                {"\"On my way into Whitefang Pass, Marshal.\""});
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
    }

    // Don't interrupt other active cutscenes
    if (tutorials_.count(playerId))
        return false;

    // 2. Bridge Quest: Examine live Black-Wax Dispatch Board!
    if (auto* bq = storylines_.find("warden-bridge-" + playerId); bq && bq->state == "running")
    {
        if (lmId == "poi_warden_dispatch_board" && !wObDone(bq, 0))
        {
            wMarkObDone(*bq, 0, playerId, now());
            if (!bq->steps.empty())
                bq->steps[0].marker = wardenCellMarker("rm_the_sump_infirmary", "Report to Gorm Plankgate (The Sump Infirmary, Ridgemere)", 16.0);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            startWardenScene(
                c, playerId, "w_bridge_board", "The First Mandate of the Silver Hem",
                "Black-Wax Dispatch Board", "",
                "Heavy slate weights pin open Maverick dossiers across the scarred oak table—whenever you stand inside Whitefang Outpost, live Maverick dossiers appear right below your map for claiming. A fresh black-wax courier note addressed to you reads: 'Descend to Ridgemere's Sump Infirmary and report to Gorm Plankgate, our coastal Eye.'",
                {"Pocket the dispatch note and head down to Ridgemere."},
                true);
            return true;
        }
    }

    // 3. Main Campaign POIs (Acts I-IV)
    const std::string qId = "warden-campaign-" + playerId;
    if (auto* q = storylines_.find(qId); q && q->state == "running")
    {
        const int act = currentWardenAct(q);

        // Act I: 1.2 Sunfields Bell Clapper (scorched wood & melted iron)
        if (act == 1 && lmId == "poi_sunfields_clapper_cache" && wObDone(q, 0) && !wObDone(q, 1))
        {
            startWardenScene(
                c, playerId, "w_1_2_hearth", "Act I: The Ash-Stained Hearth",
                "The Ditch-Buried Bell Clapper", "",
                "Beneath the overturned bronze bell-clapper, the earth still smells sharp with scorched cedar, blistered iron chain-links, and the unmistakable ozone snap of a frightened young Quickened wolf fighting back against abductors. Muddy pawprints lead east toward The Bog-Oak Strongbox on the swamp edge.",
                {"Bag an ash sample and follow the tracks toward The Bog-Oak Strongbox."},
                true);
            return true;
        }

        // Act I: 1.3a Bog-Oak Strongbox (Syndicate drop)
        if (act == 1 && lmId == "poi_se_fen_cache" && wObDone(q, 1) && !wObDone(q, 2))
        {
            startWardenScene(
                c, playerId, "w_1_3_swamp", "Act I: The False Trail",
                "The Bog-Oak Strongbox", "",
                "Prying open the mire-stained strongbox reveals a Sump Syndicate tally-slate stamped with Knucklebones chalk—and a broken brass vial smelling of the same sweet poppy-sedative from Whitefang Pass! Verrick Coalwhisker at The Knucklebones has answers to give.",
                {"Take the Syndicate tally-slate and confront Verrick Coalwhisker at The Knucklebones."},
                true);
            return true;
        }

        // Act II: 2.1b Bleached Caravan Ribs (midnight wheel-ruts)
        if (act == 2 && lmId == "poi_ochre_caravan_ribs" && wObDone(q, 0) && !wObDone(q, 1))
        {
            startWardenScene(
                c, playerId, "w_2_1_road", "Act II: The Midnight Wagons",
                "The Bleached Caravan Ribs", "",
                "Heavy iron-rimmed wagon ruts cut deep into the southern clay—fresher than dawn, dusted with white quicklime and faint poppy-smoke. The tracks veer west along the trade road toward The Overturned Lime Cart.",
                {"Trace the quicklime ruts west toward The Overturned Lime Cart."},
                true);
            return true;
        }

        // Act II: 2.2 Overturned Lime Cart (Palace Logistics Seal!)
        if (act == 2 && lmId == "poi_lime_cart" && wObDone(q, 1) && !wObDone(q, 2))
        {
            startWardenScene(
                c, playerId, "w_2_2_sedative", "Act II: The Scent of Sedative",
                "The Overturned Lime Cart", "",
                "Beneath split pine crates reeking of sweet poppy-sedative, tiny clawed scratch-marks score the inside of the slats where small sedated paws tried to dig free. Wedged beneath the cracked axle lies a heavy brass Palace Logistics Seal—freshly dropped and unmistakably stamped by the Royal Paw's own quartermaster office!",
                {"Pocket the Palace Logistics Seal and confront Royal Paw Cedric Rook in The Administrative Wing."},
                true);
            return true;
        }

        // Act II: 2.3b-c Highmere Hermitage -> Private Party-Shared Anti-Warden Crossbow Kill-Box!
        if (act == 2 && lmId == "poi_highmere_hermitage" && wObDone(q, 3) && !wObDone(q, 5))
        {
            wMarkObDone(*q, 4, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);

            const auto* party = parties_.of(playerId);
            const std::string gKey = party ? party->id : playerId;
            const std::string kbCell = "inst_warden_highmere_" + gKey;
            if (!world_.cell(kbCell))
            {
                world_.createInstanceCell(
                    kbCell, "Highmere Hermitage — Kill-Box Clearing", buildHighmereKillboxMap(),
                    true, Weather::Snow, 1.9, 0.78,
                    "Snow-dusted chapel ruins ring an open stone clearing slick with spilled lamp oil.");
            }

            const std::string bettanyId = "inst_warden_bettany_" + gKey;
            const std::string x1 = "inst_warden_xbow1_" + gKey;
            const std::string x2 = "inst_warden_xbow2_" + gKey;
            const std::string x3 = "inst_warden_xbow3_" + gKey;
            const Entity* liveBet = world_.entity("rm_bettany_nailley");

            Vec2 pSpot{18.0, 14.5}, bSpot{16.5, 14.2}, f1{15.5, 11.4}, f2{18.0, 11.0}, f3{20.5, 11.4}, wt{};
            if (world_.findWalkableNear(kbCell, pSpot, wt)) pSpot = wt;
            if (world_.findWalkableNear(kbCell, bSpot, wt)) bSpot = wt;
            if (world_.findWalkableNear(kbCell, f1, wt)) f1 = wt;
            if (world_.findWalkableNear(kbCell, f2, wt)) f2 = wt;
            if (world_.findWalkableNear(kbCell, f3, wt)) f3 = wt;

            if (!world_.entity(bettanyId))
            {
                Appearance bLook = liveBet ? Appearance(*liveBet->appearance)
                                           : wardenWolfLook("rm_bettany_nailley", false, "female");
                auto& b = world_.addInstanceNpc(bettanyId, "Watch Sergeant Bettany Nailley", kbCell, bSpot, -1.57, bLook);
                b.age = liveBet ? liveBet->age : 26;
                b.strength = 54;
                b.fightingSkill = 54;
                b.leaderId = playerId;
            }
            const char* names[3] = {"Rook's Siege Crossbowman", "Oil-Slinger Mercenary", "Anti-Warden Net-Captain"};
            const std::string fIds[3] = {x1, x2, x3};
            const Vec2 fSpots[3] = {f1, f2, f3};
            for (int i = 0; i < 3; ++i)
            {
                if (!world_.entity(fIds[i]))
                {
                    auto& g = world_.addInstanceNpc(fIds[i], names[i], kbCell, fSpots[i], 1.57,
                                                    wardenWolfLook("highmere_xbow_" + std::to_string(i), false, i == 1 ? "female" : "male"));
                    g.age = 32 + i * 3;
                    g.strength = 28;
                    g.fightingSkill = 28;
                    g.hurt = 42.0;
                    g.stamina = 58.0;
                }
            }

            const auto* plBefore = world_.entity(playerId);
            const std::string retCell = plBefore ? plBefore->cellId : "w_ridgemere_6_1";
            const Vec2 retPos = plBefore ? plBefore->position : Vec2{139.0, 106.0};
            world_.teleport(playerId, kbCell, pSpot.x, pSpot.y);
            if (auto* pl = world_.entity(playerId))
            {
                wEnsureBattleReady(world_, *pl, playerId);
                pl->facing = -1.57;
                pl->velocity = {};
                pl->path.clear();
            }

            TutorialInstance inst;
            inst.origin = "w_2_3_killbox";
            inst.title = "Act II: The Highmere Kill-Box";
            inst.cellId = kbCell;
            inst.returnCell = retCell;
            inst.returnPos = retPos;
            inst.step = 28;
            inst.subPhase = 1;
            inst.totalSteps = 1;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.partnerId = bettanyId;
            inst.guardIds = {x1, x2, x3};
            tutorialTriggerFade(inst, "in", "THE HIGHMERE KILL-BOX", "Highmere Hermitage", 1200);
            tutorialTriggerSound(inst, "doorKnock", true, 18.0, 9.5);
            tutorialShowCutscene(
                inst, "w_2_3_ambush", "Watch Sergeant Bettany Nailley", bettanyId,
                "/alarm Down—LAMP OIL! Heavy crossbows on the ridge! /anger Rook pulled every Watch patrol off Highmere Road an hour ago—there's no rogue noble cabal up here! Cedric Rook himself sent you into an anti-Warden kill-box! Back to back, Warden—let's break them!",
                {"Unleash your Quickened Gift alongside Sergeant Bettany Nailley!"});
            tutorials_[playerId] = std::move(inst);
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }

        // Act III: 3.2 Price I — Sump Cellar Pits -> Private Wharf Enforcers Fight alongside Kestrel!
        if (act == 3 && lmId == "poi_sump_fighting_pits" && wObDone(q, 0) && !wObDone(q, 2))
        {
            wMarkObDone(*q, 1, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);

            const auto* party = parties_.of(playerId);
            const std::string gKey = party ? party->id : playerId;
            const std::string wfCell = "inst_warden_wharf_" + gKey;
            if (!world_.cell(wfCell))
            {
                world_.createInstanceCell(
                    wfCell, "Sump Cellar Pits — Wharf Courtyard", buildStoneCourtyardMap(),
                    true, Weather::Rain, 0.8, 0.65,
                    "Rain lashes the sunken flagstones beside the Sump warehouses where rival wharf enforcers block the cellar steps.");
            }
            const std::string kesId = "inst_warden_kestrel_" + gKey;
            const std::string e1 = "inst_warden_wharf1_" + gKey;
            const std::string e2 = "inst_warden_wharf2_" + gKey;
            const Entity* liveKes = world_.entity("rm_sump_lieutenant_kestrel");

            Vec2 pSpot{17.0, 14.5}, kSpot{15.5, 14.2}, f1{15.5, 11.4}, f2{18.5, 11.4}, wt{};
            if (world_.findWalkableNear(wfCell, pSpot, wt)) pSpot = wt;
            if (world_.findWalkableNear(wfCell, kSpot, wt)) kSpot = wt;
            if (world_.findWalkableNear(wfCell, f1, wt)) f1 = wt;
            if (world_.findWalkableNear(wfCell, f2, wt)) f2 = wt;

            if (!world_.entity(kesId))
            {
                Appearance kLook = liveKes ? Appearance(*liveKes->appearance)
                                           : wardenWolfLook("rm_sump_lieutenant_kestrel", false, "female");
                auto& k = world_.addInstanceNpc(kesId, "Kestrel Cinderpaw", wfCell, kSpot, -1.57, kLook);
                k.age = liveKes ? liveKes->age : 28;
                k.strength = 50;
                k.fightingSkill = 50;
                k.leaderId = playerId;
            }
            for (int i = 0; i < 2; ++i)
            {
                const std::string fid = (i == 0) ? e1 : e2;
                if (!world_.entity(fid))
                {
                    auto& g = world_.addInstanceNpc(fid, i == 0 ? "Rival Wharf Bruiser" : "Dockside Iron-Club",
                                                    wfCell, i == 0 ? f1 : f2, 1.57,
                                                    wardenWolfLook("wharf_enf_" + std::to_string(i), false, i == 0 ? "male" : "female"));
                    g.age = 33 + i * 4;
                    g.strength = 32;
                    g.fightingSkill = 32;
                    g.hurt = 32.0;
                    g.stamina = 62.0;
                }
            }

            const auto* plBefore = world_.entity(playerId);
            const std::string retCell = plBefore ? plBefore->cellId : "w_ridgemere_0_1";
            const Vec2 retPos = plBefore ? plBefore->position : Vec2{218.5, 118.5};
            world_.teleport(playerId, wfCell, pSpot.x, pSpot.y);
            if (auto* pl = world_.entity(playerId))
            {
                wEnsureBattleReady(world_, *pl, playerId);
                pl->facing = -1.57;
                pl->velocity = {};
                pl->path.clear();
            }

            TutorialInstance inst;
            inst.origin = "w_3_2_wharf";
            inst.title = "Act III: Price I — Sump Cellar Pits";
            inst.cellId = wfCell;
            inst.returnCell = retCell;
            inst.returnPos = retPos;
            inst.step = 28;
            inst.subPhase = 1;
            inst.totalSteps = 1;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.partnerId = kesId;
            inst.guardIds = {e1, e2};
            tutorialTriggerFade(inst, "in", "THE SUMP CELLAR PITS", "Price I of the Bargain", 1000);
            tutorialShowCutscene(
                inst, "w_3_2_wharf_open", "Kestrel Cinderpaw", kesId,
                "/amused There they are—outside wharf muscle trying to muscle onto Syndicate piers while the Watch is busy kissing Cedric Rook's paws. /stern Clear them out with me, Warden, and that's one-third of your Palace blueprints earned!",
                {"Fight the Rival Wharf Enforcers alongside Kestrel Cinderpaw!"});
            tutorials_[playerId] = std::move(inst);
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }

        // Act III: 3.2 Price II — Heights Bell-Step (Blackmail Ledger)
        if (act == 3 && lmId == "poi_heights_bell_step" && wObDone(q, 0) && !wObDone(q, 3))
        {
            startWardenScene(
                c, playerId, "w_3_2_magistrate", "Act III: Price II — The Blackmail Ledger",
                "The Heights Bell-Step", "",
                "Tucked inside the brass rim beneath the bell-post sits a leather-bound magistrate's blackmail ledger—names, payoffs, and dockside bribes inked cleanly. No blood spilled, no sentry alerted. What do you do with the pages before dropping them for Kestrel?",
                {"Drop the intact ledger straight for Kestrel's runners—keep the bargain clean.",
                 "Memorize the worst magistrate names for Sergeant Bettany Nailley before dropping the book for Kestrel."},
                true);
            return true;
        }

        // Act III: 3.2 Price III — Smugglers' Sea-Cave (Look the other way)
        if (act == 3 && lmId == "poi_sea_cave_cove" && wObDone(q, 0) && !wObDone(q, 4))
        {
            startWardenScene(
                c, playerId, "w_3_2_contraband", "Act III: Price III — The Smugglers' Sea-Cave",
                "The Smugglers' Sea-Cave", "",
                "Two muffled Syndicate skiffs glide silently out of the sea-cave mouth beneath a curtain of coastal fog, lanterns shuttered. A lookout dips his shuttered lantern twice toward your silver-hemmed cloak on the bluff.",
                {"Give a sharp warning nod: \"No captives, no poppy-smoke—just cargo. Pay your debt and vanish.\"",
                 "Keep your cloak silent in the sea-mist and let the skiffs slip past untouched."},
                true);
            return true;
        }

        // Act III: 3.3 Beneath the Throne — Search Palace Undercroft Grate!
        if (act == 3 && lmId == "poi_palace_undercroft_grate" && wObDone(q, 2) && wObDone(q, 3) && wObDone(q, 4) && !wObDone(q, 5))
        {
            startWardenScene(
                c, playerId, "w_3_3_undercroft", "Act III: Beneath the Throne",
                "The Palace Undercroft Grate", "",
                "Using Kestrel's blueprint key, you lift the rim latch behind the archive cabinets. Sweet poppy-smoke, cold damp stone, and terrified whimpers drift straight up through the bronze bars—over a dozen young Quickened pups caged below the floor! Suddenly bronze alarm bells shatter the quiet overhead as heavy paws march toward the royal chambers!",
                {"Make your choice — enter Act IV: The Black-and-Silver Reckoning!"},
                true);
            return true;
        }

        // Act IV: 4.1 Path A — Rescue the Pups First (Palace Undercroft Grate)!
        if (act == 4 && lmId == "poi_palace_undercroft_grate" && !wObDone(q, 0))
        {
            startWardenScene(
                c, playerId, "w_4_1_pups", "Act IV: The Warden's Dilemma (Path A)",
                "The Palace Undercroft Grate", "",
                "The alarm bells thunder above, but frightened young cries rise right beneath your paws. You can shatter the undercroft bolts right now and pull every captive Quickened pup out through Kestrel's sewer tunnel with Bettany Nailley—leaving Cedric Rook to strike at the Throne above—OR leave the grate and sprint into The Antechamber to warn Prince Alden first.",
                {"Path A — Shield of the Quickened: Shatter the holding locks and rescue the captive Quickened pups first!",
                 "Wait—sprint to Prince Alden in The Antechamber instead (Path B)."},
                true);
            return true;
        }

        // Act IV: 4.2a The Battle of the Palace (Northgate Bridge & Palisade -> Private Multi-Ally Instance!)
        if (act == 4 && lmId == "poi_ridgemere_main_gates" && wObDone(q, 0) && !wObDone(q, 1))
        {
            const auto* party = parties_.of(playerId);
            const std::string gKey = party ? party->id : playerId;
            const std::string btCell = "inst_warden_palace_battle_" + gKey;
            if (!world_.cell(btCell))
            {
                world_.createInstanceCell(
                    btCell, "Northgate Bridge & Palisade — Battle of the Palace", buildStoneCourtyardMap(),
                    true, Weather::Rain, 1.2, 0.85,
                    "Storm rain hammers the stone flagstones beneath Northgate Palisade as blue alchemical fire flares between the towers.");
            }

            const std::string bettanyId = "inst_warden_final_bettany_" + gKey;
            const std::string aldricId = "inst_warden_final_aldric_" + gKey;
            const std::string rookId = "inst_warden_final_rook_" + gKey;
            const std::string f1Id = "inst_warden_final_fire1_" + gKey;
            const std::string f2Id = "inst_warden_final_fire2_" + gKey;

            const Entity* liveBet = world_.entity("rm_bettany_nailley");
            const Entity* liveAld = world_.entity("rm_warden_marshal");
            const Entity* liveRook = world_.entity("rmx_cedric_rook");

            Vec2 pSpot{17.0, 14.5}, bSpot{15.2, 14.2}, aSpot{18.8, 14.2}, rSpot{17.0, 11.0}, g1Spot{15.0, 11.4}, g2Spot{19.0, 11.4}, wt{};
            if (world_.findWalkableNear(btCell, pSpot, wt)) pSpot = wt;
            if (world_.findWalkableNear(btCell, bSpot, wt)) bSpot = wt;
            if (world_.findWalkableNear(btCell, aSpot, wt)) aSpot = wt;
            if (world_.findWalkableNear(btCell, rSpot, wt)) rSpot = wt;
            if (world_.findWalkableNear(btCell, g1Spot, wt)) g1Spot = wt;
            if (world_.findWalkableNear(btCell, g2Spot, wt)) g2Spot = wt;

            if (!world_.entity(bettanyId))
            {
                Appearance bLook = liveBet ? Appearance(*liveBet->appearance)
                                           : wardenWolfLook("rm_bettany_nailley", false, "female");
                auto& b = world_.addInstanceNpc(bettanyId, "Watch Sergeant Bettany Nailley", btCell, bSpot, -1.57, bLook);
                b.age = liveBet ? liveBet->age : 26;
                b.strength = 54;
                b.fightingSkill = 54;
                b.leaderId = playerId;
            }
            if (!world_.entity(aldricId))
            {
                Appearance aLook = liveAld ? Appearance(*liveAld->appearance)
                                           : wardenWolfLook("rm_warden_marshal", true, "male");
                auto& a = world_.addInstanceNpc(aldricId, "Marshal Aldric Frosthem", btCell, aSpot, -1.57, aLook);
                a.age = liveAld ? liveAld->age : 46;
                a.strength = 58;
                a.fightingSkill = 58;
                a.wardenOrder = true;
                a.leaderId = playerId;
            }
            if (!world_.entity(rookId))
            {
                Appearance rLook = liveRook ? Appearance(*liveRook->appearance)
                                            : wardenWolfLook("rmx_cedric_rook", true, "male");
                auto& r = world_.addInstanceNpc(rookId, "Royal Paw Cedric Rook", btCell, rSpot, 1.57, rLook);
                r.age = liveRook ? liveRook->age : 44;
                r.strength = 38;
                r.fightingSkill = 38;
                r.hurt = 26.0;
                r.stamina = 72.0;
            }
            for (int i = 0; i < 2; ++i)
            {
                const std::string fid = (i == 0) ? f1Id : f2Id;
                if (!world_.entity(fid))
                {
                    auto& g = world_.addInstanceNpc(fid, i == 0 ? "Alchemical Fire-Thrower" : "Anti-Warden Iron-Net Guard",
                                                    btCell, i == 0 ? g1Spot : g2Spot, 1.57,
                                                    wardenWolfLook("palace_ring_" + std::to_string(i), false, i == 0 ? "male" : "female"));
                    g.age = 34 + i * 2;
                    g.strength = 30;
                    g.fightingSkill = 30;
                    g.hurt = 36.0;
                    g.stamina = 60.0;
                }
            }

            const auto* plBefore = world_.entity(playerId);
            const std::string retCell = plBefore ? plBefore->cellId : "w_ridgemere_1_0";
            const Vec2 retPos = plBefore ? plBefore->position : Vec2{104.5, 149.5};
            world_.teleport(playerId, btCell, pSpot.x, pSpot.y);
            if (auto* pl = world_.entity(playerId))
            {
                wEnsureBattleReady(world_, *pl, playerId);
                pl->facing = -1.57;
                pl->velocity = {};
                pl->path.clear();
            }

            const std::string path = wChoice(q, "act4_path", "pups");
            const std::string rookTaunt = path == "pups"
                ? "/anger You broke my undercroft cages and turned those little monsters loose into the city?! /cruel Ridgemere would have bowed to a trained Quickened guard—burn every silver-hemmed traitor where they stand!"
                : "/anger You ran whining to Prince Alden with my quartermaster seals?! /cruel Too late—if the Throne won't build a Quickened shield for Ridgemere, I'll take the gates by force! Light the fire-pots!";

            TutorialInstance inst;
            inst.origin = "w_4_2_battle";
            inst.title = "Act IV: The Battle of the Palace";
            inst.cellId = btCell;
            inst.returnCell = retCell;
            inst.returnPos = retPos;
            inst.step = 28;
            inst.subPhase = 1;
            inst.totalSteps = 1;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.partnerId = bettanyId;
            inst.verrickId = aldricId;
            inst.guardIds = {rookId, f1Id, f2Id};
            tutorialTriggerFade(inst, "in", "THE BATTLE OF THE PALACE", "Northgate Bridge & Palisade", 1200);
            tutorialTriggerSound(inst, "doorRattle", true, 17.0, 9.0);
            tutorialShowCutscene(
                inst, "w_4_2_open", "Royal Paw Cedric Rook", rookId,
                rookTaunt,
                {"Stand shoulder to shoulder with Marshal Aldric and Sergeant Nailley — end Cedric Rook's conspiracy!"});
            tutorials_[playerId] = std::move(inst);
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
    }

    // 4. Chapter Duties POIs (Available during Acts I-IV AND Post-Completion!)
    if (auto* sq1 = storylines_.find("warden-side-maverick-" + playerId); sq1 && sq1->state == "running")
    {
        if (lmId == "poi_ochre_copper_adit" && !wObDone(sq1, 0))
        {
            startWardenScene(
                c, playerId, "w_side_mav_adit", "Chapter Duty: The Maverick's Wake",
                "The Abandoned Copper Adit", "",
                "Fresh pine-splinters and ozone hang heavy in the collapsed mine mouth. Pressed deep behind a cracked ore cart shivers a young unsworn Quickened wolf—born with his Gift, hidden by frightened kin since puphood, eyes wide with panic after a sudden tremor brought down the beam. How will you bring him in?",
                {"Speak calmly, drape your spare cloak over his shoulders, and escort him peacefully to Marshal Aldric Frosthem.",
                 "Restrain him cleanly by Concord statute and file a strict threat-containment report with Gorm Plankgate."},
                true);
            return true;
        }
    }

    if (auto* sq2 = storylines_.find("warden-side-census-" + playerId); sq2 && sq2->state == "running")
    {
        if (lmId == "poi_northgate_orchard" && !wObDone(sq2, 0))
        {
            startWardenScene(
                c, playerId, "w_side_cen_orchard", "Chapter Duty: Census Audits",
                "The Walled Apple Orchard", "",
                "Inside the dry stone apple-house sit decades of neat parish birth registers—showing steady, ordinary Quickened bloodlines across the outer farms until every recent page suddenly stopped being forwarded to Whitefang. Speak calmly with Maren Sunfield to complete the census without stirring panic.",
                {"Note the parish dates and head out to speak calmly with Maren Sunfield."},
                true);
            return true;
        }
    }

    if (auto* sq3 = storylines_.find("warden-side-logistics-" + playerId); sq3 && sq3->state == "running")
    {
        if (lmId == "poi_nw_avalanche_sled" && !wObDone(sq3, 0))
        {
            startWardenScene(
                c, playerId, "w_side_log_sled", "Chapter Duty: Chapter Logistics",
                "The Avalanche Mail-Sled", "",
                "Digging through packed wind-crust beside the splintered ash runners uncovers the intact ironbound alchemical chest and wax-wrapped Compound codices—cold, dry, and stamped with Upper Accord black wax. Carry the salvaged chest back up to Marshal Aldric Frosthem at Whitefang Outpost.",
                {"Hoist the salvaged alchemical chest for Marshal Aldric Frosthem."},
                true);
            return true;
        }
    }

    // Examining live poi_warden_dispatch_board once Act I has started offers any unstarted Chapter Duties in one menu!
    // (Leaves smell_poi / search_poi / listen_poi free for normal board prose.)
    if (lmId == "poi_warden_dispatch_board" && action == "examine_poi" && storylines_.find(qId))
    {
        const bool needCen = !storylines_.find("warden-side-census-" + playerId);
        const bool needLog = !storylines_.find("warden-side-logistics-" + playerId);
        if (needCen || needLog)
        {
            std::vector<std::string> opts;
            if (needCen) opts.push_back("Claim Chapter Duty: Census Audits (Northgate Orchard & Maren Sunfield).");
            if (needLog) opts.push_back("Claim Chapter Duty: Chapter Logistics (Avalanche Mail-Sled salvage).");
            opts.push_back("Leave the slips pinned for now.");
            startWardenScene(
                c, playerId, "w_side_duties_menu", "Black-Wax Dispatch Board",
                "Black-Wax Dispatch Board", "",
                "Pinned beside the live Maverick dossiers sit open Chapter Duty slips from Whitefang Outpost: outlying bloodline census audits to calm the farms without stirring panic, and a buried northern courier sled holding alchemical supplies. Which duty will you claim?",
                std::move(opts),
                true);
            return true;
        }
    }

    return false;
}

// ============================================================================
// Campaign Cutscene Reply Handler (step == 28)
// ============================================================================
bool Game::onWardenCampaignReply(Connection* c, const std::string& playerId, int index)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end() || it->second.step != 28 || !it->second.cutActive)
        return false;

    auto& inst = it->second;
    const std::string origin = inst.origin;
    if (!inst.cutChoices.empty() && (index < 0 || index >= int(inst.cutChoices.size())))
        return true;

    const auto closeScene = [&]() {
        tutorials_.erase(playerId);
        updateMovementModes();
        if (c) sendSnapshot(c);
    };

    // Bridge Dispatch Board
    if (origin == "w_bridge_board")
    {
        closeScene();
        return true;
    }

    // Bridge Gorm -> Complete Bridge & Launch Act I right here in Ridgemere!
    if (origin == "w_bridge_gorm")
    {
        if (auto* bq = storylines_.find("warden-bridge-" + playerId))
        {
            wMarkObDone(*bq, 0, playerId, now());
            wMarkObDone(*bq, 1, playerId, now());
            if (!bq->steps.empty()) bq->steps[0].marker = {};
            bq->state = "completed";
            bq->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWardenReward(c, playerId, 10, "Completed Whitefang Outpost first mandate.", 20,
                          "sealing_wax", "warden_seal", "Black-Wax Outpost Seal");
        recordDeed("award", {playerId}, {}, world_.entity(playerId) ? world_.entity(playerId)->cellId : "",
                   "story", "answered the First Mandate of the Silver Hem", fame::weightOf("notable"));
        closeScene();
        startWardenCampaignAct(c, playerId, 1, true);
        return true;
    }

    // Direct Act I offer via Marshal Aldric
    if (origin == "w_start_act1")
    {
        closeScene();
        if (index == 0)
            startWardenCampaignAct(c, playerId, 1, true);
        return true;
    }

    // Act I Replies
    if (origin == "w_1_1_cedric")
    {
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wSetChoice(*q, "act1_cedric", index == 0 ? "pressed" : "polite");
            wMarkObDone(*q, 0, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        if (c)
            system(c, index == 0
                          ? "Cedric Rook's smile never reaches his eyes as he insists the rolls are immaculate. Head out to Sunfields and smell The Ditch-Buried Bell Clapper."
                          : "Cedric Rook bows smoothly behind his polished desk. Head out to Sunfields and smell The Ditch-Buried Bell Clapper.");
        return true;
    }
    if (origin == "w_1_2_hearth")
    {
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wMarkObDone(*q, 1, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_1_3_swamp")
    {
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wMarkObDone(*q, 2, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_1_3_verrick")
    {
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wSetChoice(*q, "act1_verrick", index == 0 ? "threatened" : "bargained");
            wMarkObDone(*q, 3, playerId, now());
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWardenReward(c, playerId, 8, "Uncovered the masked royal-carriage trail.", 25,
                          "scent_locket", "warden_ash_phial", "Whitefang Ozone & Ash Tracking Phial");
        closeScene();
        startWardenCampaignAct(c, playerId, 2, true);
        return true;
    }

    // Act II Replies
    if (origin == "w_2_1_bettany")
    {
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wMarkObDone(*q, 0, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_2_1_road")
    {
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wMarkObDone(*q, 1, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_2_2_sedative")
    {
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wMarkObDone(*q, 2, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_2_3_cedric")
    {
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wSetChoice(*q, "act2_cedric", index == 0 ? "skeptical" : "direct");
            wMarkObDone(*q, 3, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_2_3_killbox")
    {
        // Launch Highmere Kill-Box 2v3 combat!
        tutorialClearCutscene(inst);
        inst.playerLocked = false;
        inst.subPhase = 2;
        inst.phaseAt = world_.time();
        if (auto* pl = world_.entity(playerId))
            wEnsureBattleReady(world_, *pl, playerId);
        if (!inst.guardIds.empty())
        {
            std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
            if (!res.ok)
            {
                if (c) system(c, "Your Quickened counter-surge scatters the ridge ambush (" + res.message + ")!");
                for (const auto& gid : inst.guardIds)
                    if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
            }
        }
        updateMovementModes();
        if (c) sendSnapshot(c);
        return true;
    }

    // Act III Replies
    if (origin == "w_3_1_kestrel")
    {
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wMarkObDone(*q, 0, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_3_2_wharf")
    {
        // Launch Sump Cellar Pits 2v2 fight alongside Kestrel!
        tutorialClearCutscene(inst);
        inst.playerLocked = false;
        inst.subPhase = 2;
        inst.phaseAt = world_.time();
        if (auto* pl = world_.entity(playerId))
            wEnsureBattleReady(world_, *pl, playerId);
        if (!inst.guardIds.empty())
        {
            std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
            if (!res.ok)
            {
                if (c) system(c, "Your Quickened surge drives the rival enforcers off the piers (" + res.message + ")!");
                for (const auto& gid : inst.guardIds)
                    if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
            }
        }
        updateMovementModes();
        if (c) sendSnapshot(c);
        return true;
    }
    if (origin == "w_3_2_magistrate")
    {
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wSetChoice(*q, "act3_ledger", index == 0 ? "kestrel" : "bettany_copy");
            wMarkObDone(*q, 3, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_3_2_contraband")
    {
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wSetChoice(*q, "act3_sea_cave", index == 0 ? "warned" : "silent");
            wMarkObDone(*q, 4, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_3_3_undercroft")
    {
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wMarkObDone(*q, 5, playerId, now());
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWardenReward(c, playerId, 10, "Breached the Palace undercroft.", 30);
        awardWardenReward(c, playerId, 5, "Paid the Syndicate price for Palace blueprints.", 0, "", "", "", "", "sump_syndicate");
        closeScene();
        startWardenCampaignAct(c, playerId, 4, true);
        return true;
    }

    // Act IV Replies
    if (origin == "w_4_1_pups")
    {
        if (index == 0)
        {
            if (auto* q = storylines_.find("warden-campaign-" + playerId))
            {
                wSetChoice(*q, "act4_path", "pups");
                wMarkObDone(*q, 0, playerId, now());
                refreshWardenCampaignMarker(*q);
                storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            }
            awardWardenReward(c, playerId, 0, "", 0, "", "", "", "Shield of the Quickened");
            if (c)
                system(c, "PATH A — SHIELD OF THE QUICKENED: You shatter the undercroft bolts and usher every captive Fire, Earth, Water, and Seer pup through Kestrel's tunnel into Sergeant Nailley's care! Now sprint to Northgate Bridge & Palisade to crush Cedric Rook's anti-Warden guard ring!");
        }
        else
        {
            if (auto* q = storylines_.find("warden-campaign-" + playerId); q && !q->steps.empty())
            {
                q->steps[0].marker = wardenCellMarker("r2_the_antechamber", "4.1 Path B: Warn Prince Alden Harrowgate (The Antechamber)", 16.0);
                storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            }
            if (c)
                system(c, "You step away from the grate—head west into The Antechamber to warn Prince Alden Harrowgate (Path B), or return here to rescue the pups first (Path A).");
        }
        closeScene();
        return true;
    }
    if (origin == "w_4_1_alden")
    {
        if (index == 0)
        {
            if (auto* q = storylines_.find("warden-campaign-" + playerId))
            {
                wSetChoice(*q, "act4_path", "king");
                wMarkObDone(*q, 0, playerId, now());
                refreshWardenCampaignMarker(*q);
                storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            }
            awardWardenReward(c, playerId, 8, "Exposed Royal Paw Cedric Rook directly to the Throne.", 0, "", "", "", "Sword of the Black-and-Silver", "council_of_houses");
            if (c)
                system(c, "PATH B — SWORD OF THE BLACK-AND-SILVER: Prince Alden slams the Royal Seal onto your arrest warrant, halting the coup cold! Cedric Rook's panicked elite guard flees toward Northgate Bridge & Palisade—cut them off before they escape!");
        }
        else
        {
            if (auto* q = storylines_.find("warden-campaign-" + playerId); q && !q->steps.empty())
            {
                q->steps[0].marker = wardenLandmarkMarker("poi_palace_undercroft_grate", "4.1 Path A: Rescue Captive Pups (Palace Undercroft Grate)", 16.0);
                storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            }
            if (c)
                system(c, "You hold back from the Antechamber—head into The Administrative Wing to rescue the captive Quickened pups at the Palace Undercroft Grate (Path A), or speak to Prince Alden again (Path B).");
        }
        closeScene();
        return true;
    }
    if (origin == "w_4_2_battle")
    {
        // Launch climactic Battle of the Palace 3v3 (You + Bettany + Aldric vs Cedric Rook + 2 Fire-Throwers)!
        tutorialClearCutscene(inst);
        inst.playerLocked = false;
        inst.subPhase = 2;
        inst.phaseAt = world_.time();
        if (auto* pl = world_.entity(playerId))
            wEnsureBattleReady(world_, *pl, playerId);
        if (!inst.guardIds.empty())
        {
            std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
            if (!res.ok)
            {
                if (c) system(c, "Your combined Warden charge shatters Cedric Rook's guard ring (" + res.message + ")!");
                for (const auto& gid : inst.guardIds)
                    if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
            }
        }
        updateMovementModes();
        if (c) sendSnapshot(c);
        return true;
    }
    if (origin == "w_4_2_marshal")
    {
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wMarkObDone(*q, 2, playerId, now());
            if (!q->steps.empty()) q->steps[0].marker = {};
            q->state = "completed";
            q->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWardenReward(c, playerId, 10, "Ended the Royal Paw's Quickened-pup conspiracy in Ridgemere.", 50,
                          "warden_cloak", "warden_reckoning_cloak", "Silver-Hemmed Cloak of the Reckoning");
        recordDeed("award", {playerId}, {}, world_.entity(playerId) ? world_.entity(playerId)->cellId : "",
                   "story", "broke Royal Paw Cedric Rook's Palace conspiracy and settled the Black-and-Silver Reckoning",
                   fame::weightOf("notable"));
        closeScene();
        if (c)
            system(c, "CAMPAIGN COMPLETE: The Black-and-Silver Reckoning! Ridgemere's Quickened pups are safe, Royal Paw Cedric Rook is in irons, and the Silver-Hemmed Cloak of the Reckoning is yours.");
        return true;
    }

    // Unified Chapter Duties Menu (Census Audits + Chapter Logistics + Decline)
    if (origin == "w_side_duties_menu")
    {
        const bool needCen = !storylines_.find("warden-side-census-" + playerId);
        const bool needLog = !storylines_.find("warden-side-logistics-" + playerId);
        std::vector<std::string> pickedKind;
        if (needCen) pickedKind.push_back("census");
        if (needLog) pickedKind.push_back("logistics");
        pickedKind.push_back("decline");
        const std::string chosen = (index >= 0 && index < int(pickedKind.size())) ? pickedKind[index] : "decline";
        const bool fromMarshal = !inst.partnerId.empty();

        if (chosen == "census")
        {
            const std::string sqId = "warden-side-census-" + playerId;
            storylines::Storyline s;
            s.id = sqId;
            s.kind = "personal";
            s.source = "storykeeper";
            s.templateId = "camp-warden-order";
            s.owner = playerId;
            s.title = "Chapter Duty: Census Audits";
            s.premise = "Verify suspected Quickened bloodlines outside Northgate while calming locals who fear the black-and-silver cloak.";
            s.state = "running";
            s.began = now();
            s.lastActivity = s.began;
            s.participants[playerId] = {s.began, -1};
            s.tracking.insert(playerId);
            storylines::Step st;
            st.title = "Chapter Duty: Census Audits";
            st.text = "Examine The Walled Apple Orchard outside Northgate, then speak calmly with Maren Sunfield.";
            st.marker = wardenLandmarkMarker("poi_northgate_orchard", "Examine The Walled Apple Orchard (Northgate)", 18.0);
            storylines::Objective ob0; ob0.kind = "told"; ob0.line = "Examine The Walled Apple Orchard outside Northgate.";
            storylines::Objective ob1; ob1.kind = "told"; ob1.line = "Speak calmly with Maren Sunfield to complete the bloodline census.";
            st.objectives.push_back(std::move(ob0));
            st.objectives.push_back(std::move(ob1));
            s.steps.push_back(std::move(st));
            s.choices = json::Value::object();
            storylines_.add(std::move(s));
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
            if (c) system(c, "NEW CHAPTER DUTY: Census Audits — Examine The Walled Apple Orchard outside Northgate.");
        }
        else if (chosen == "logistics")
        {
            const std::string sqId = "warden-side-logistics-" + playerId;
            storylines::Storyline s;
            s.id = sqId;
            s.kind = "personal";
            s.source = "storykeeper";
            s.templateId = "camp-warden-order";
            s.owner = playerId;
            s.title = "Chapter Duty: Chapter Logistics";
            s.premise = "Recover rare alchemical supplies and ancient texts from a snowbound sled and deliver them up to Whitefang Outpost.";
            s.state = "running";
            s.began = now();
            s.lastActivity = s.began;
            s.participants[playerId] = {s.began, -1};
            s.tracking.insert(playerId);
            storylines::Step st;
            st.title = "Chapter Duty: Chapter Logistics";
            st.text = "Search The Avalanche Mail-Sled in the northwest Whitefangs, then deliver the alchemical chest to Marshal Aldric Frosthem.";
            st.marker = wardenLandmarkMarker("poi_nw_avalanche_sled", "Search The Avalanche Mail-Sled (NW Whitefangs)", 18.0);
            storylines::Objective ob0; ob0.kind = "told"; ob0.line = "Search The Avalanche Mail-Sled in the northwest Whitefangs.";
            storylines::Objective ob1; ob1.kind = "told"; ob1.line = "Deliver the salvaged alchemical chest to Marshal Aldric Frosthem at Whitefang Outpost.";
            st.objectives.push_back(std::move(ob0));
            st.objectives.push_back(std::move(ob1));
            s.steps.push_back(std::move(st));
            s.choices = json::Value::object();
            storylines_.add(std::move(s));
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
            if (c) system(c, "NEW CHAPTER DUTY: Chapter Logistics — Search The Avalanche Mail-Sled in the northwest Whitefangs.");
        }
        else if (fromMarshal)
        {
            if (auto* q = storylines_.find("warden-campaign-" + playerId))
            {
                wSetChoice(*q, "marshal_duties_declined", "yes");
                storylines_.touch();
                record(StoryBook);
            }
            if (c) system(c, "You can claim Census Audits or Chapter Logistics anytime by examining the Black-Wax Dispatch Board.");
        }
        closeScene();
        return true;
    }

    // Chapter Duties Replies
    if (origin == "w_side_mav_offer")
    {
        if (index == 0)
        {
            const std::string sqId = "warden-side-maverick-" + playerId;
            storylines::Storyline s;
            s.id = sqId;
            s.kind = "personal";
            s.source = "storykeeper";
            s.templateId = "camp-warden-order";
            s.owner = playerId;
            s.title = "Chapter Duty: The Maverick's Wake";
            s.premise = "A terrified young unsworn Quickened wolf lost control of his Gift inside The Abandoned Copper Adit in Ochre Canyon. Track his scent and decide how to bring him in.";
            s.state = "running";
            s.began = now();
            s.lastActivity = s.began;
            s.participants[playerId] = {s.began, -1};
            s.tracking.insert(playerId);
            storylines::Step st;
            st.title = "Chapter Duty: The Maverick's Wake";
            st.text = "Smell or examine The Abandoned Copper Adit in Ochre Canyon to locate the panicked young Quickened wolf, then report to Marshal Aldric Frosthem or Gorm Plankgate.";
            st.marker = wardenLandmarkMarker("poi_ochre_copper_adit", "Smell The Abandoned Copper Adit (Ochre Canyon)", 18.0);
            storylines::Objective ob0; ob0.kind = "told"; ob0.line = "Smell or examine The Abandoned Copper Adit in Ochre Canyon.";
            storylines::Objective ob1; ob1.kind = "told"; ob1.line = "Bring him in peacefully via Marshal Aldric Frosthem OR file a strict report with Gorm Plankgate.";
            st.objectives.push_back(std::move(ob0));
            st.objectives.push_back(std::move(ob1));
            s.steps.push_back(std::move(st));
            s.choices = json::Value::object();
            storylines_.add(std::move(s));
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
            if (c)
                system(c, "NEW CHAPTER DUTY: The Maverick's Wake — Track the panicked young Quickened wolf at The Abandoned Copper Adit in Ochre Canyon.");
        }
        else
        {
            if (auto* q = storylines_.find("warden-campaign-" + playerId))
            {
                wSetChoice(*q, "gorm_mav_declined", "yes");
                storylines_.touch();
                record(StoryBook);
            }
        }
        closeScene();
        return true;
    }
    if (origin == "w_side_mav_adit")
    {
        if (auto* sq = storylines_.find("warden-side-maverick-" + playerId))
        {
            const std::string how = (index == 0) ? "peaceful" : "containment";
            wSetChoice(*sq, "maverick_how", how);
            wMarkObDone(*sq, 0, playerId, now());
            if (!sq->steps.empty())
            {
                sq->steps[0].marker = (how == "peaceful")
                    ? wardenNpcMarker("rm_warden_marshal", "Escort the young wolf to Marshal Aldric Frosthem (Whitefang)", 16.0)
                    : wardenCellMarker("rm_the_sump_infirmary", "File containment report with Gorm Plankgate (Sump Infirmary)", 16.0);
            }
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_side_mav_turnin")
    {
        if (auto* sq = storylines_.find("warden-side-maverick-" + playerId))
        {
            wMarkObDone(*sq, 1, playerId, now());
            if (!sq->steps.empty()) sq->steps[0].marker = {};
            sq->state = "completed";
            sq->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWardenReward(c, playerId, 6, "Handled the Ochre Canyon Maverick incident.", 25);
        closeScene();
        if (c) system(c, "CHAPTER DUTY COMPLETE: The Maverick's Wake (+6 Warden Order standing, +25 copper).");
        return true;
    }

    if (origin == "w_side_cen_offer")
    {
        closeScene();
        if (index == 0)
        {
            const std::string sqId = "warden-side-census-" + playerId;
            storylines::Storyline s;
            s.id = sqId;
            s.kind = "personal";
            s.source = "storykeeper";
            s.templateId = "camp-warden-order";
            s.owner = playerId;
            s.title = "Chapter Duty: Census Audits";
            s.premise = "Verify suspected Quickened bloodlines outside Northgate while calming locals who fear the black-and-silver cloak.";
            s.state = "running";
            s.began = now();
            s.lastActivity = s.began;
            s.participants[playerId] = {s.began, -1};
            s.tracking.insert(playerId);
            storylines::Step st;
            st.title = "Chapter Duty: Census Audits";
            st.text = "Examine The Walled Apple Orchard outside Northgate, then speak calmly with Maren Sunfield.";
            st.marker = wardenLandmarkMarker("poi_northgate_orchard", "Examine The Walled Apple Orchard (Northgate)", 18.0);
            storylines::Objective ob0; ob0.kind = "told"; ob0.line = "Examine The Walled Apple Orchard outside Northgate.";
            storylines::Objective ob1; ob1.kind = "told"; ob1.line = "Speak calmly with Maren Sunfield to complete the bloodline census.";
            st.objectives.push_back(std::move(ob0));
            st.objectives.push_back(std::move(ob1));
            s.steps.push_back(std::move(st));
            s.choices = json::Value::object();
            storylines_.add(std::move(s));
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
            if (c)
            {
                system(c, "NEW CHAPTER DUTY: Census Audits — Examine The Walled Apple Orchard outside Northgate.");
                sendSnapshot(c);
            }
        }
        return true;
    }
    if (origin == "w_side_cen_orchard")
    {
        if (auto* sq = storylines_.find("warden-side-census-" + playerId))
        {
            wMarkObDone(*sq, 0, playerId, now());
            if (!sq->steps.empty())
                sq->steps[0].marker = wardenNpcMarker("rm_factor_maren_sunfield", "Speak calmly with Maren Sunfield (Sunfields)", 18.0);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_side_cen_maren")
    {
        if (auto* sq = storylines_.find("warden-side-census-" + playerId))
        {
            wSetChoice(*sq, "census_tone", index == 0 ? "reassuring" : "formal");
            wMarkObDone(*sq, 1, playerId, now());
            if (!sq->steps.empty()) sq->steps[0].marker = {};
            sq->state = "completed";
            sq->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWardenReward(c, playerId, 5, "Completed outlying Quickened bloodline census audits.", 20);
        closeScene();
        if (c) system(c, "CHAPTER DUTY COMPLETE: Census Audits (+5 Warden Order standing, +20 copper).");
        return true;
    }

    if (origin == "w_side_log_offer")
    {
        closeScene();
        if (index == 0)
        {
            const std::string sqId = "warden-side-logistics-" + playerId;
            storylines::Storyline s;
            s.id = sqId;
            s.kind = "personal";
            s.source = "storykeeper";
            s.templateId = "camp-warden-order";
            s.owner = playerId;
            s.title = "Chapter Duty: Chapter Logistics";
            s.premise = "Recover rare alchemical supplies and ancient texts from a snowbound sled and deliver them up to Whitefang Outpost.";
            s.state = "running";
            s.began = now();
            s.lastActivity = s.began;
            s.participants[playerId] = {s.began, -1};
            s.tracking.insert(playerId);
            storylines::Step st;
            st.title = "Chapter Duty: Chapter Logistics";
            st.text = "Search The Avalanche Mail-Sled in the northwest Whitefangs, then deliver the alchemical chest to Marshal Aldric Frosthem.";
            st.marker = wardenLandmarkMarker("poi_nw_avalanche_sled", "Search The Avalanche Mail-Sled (NW Whitefangs)", 18.0);
            storylines::Objective ob0; ob0.kind = "told"; ob0.line = "Search The Avalanche Mail-Sled in the northwest Whitefangs.";
            storylines::Objective ob1; ob1.kind = "told"; ob1.line = "Deliver the salvaged alchemical chest to Marshal Aldric Frosthem at Whitefang Outpost.";
            st.objectives.push_back(std::move(ob0));
            st.objectives.push_back(std::move(ob1));
            s.steps.push_back(std::move(st));
            s.choices = json::Value::object();
            storylines_.add(std::move(s));
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
            if (c)
            {
                system(c, "NEW CHAPTER DUTY: Chapter Logistics — Search The Avalanche Mail-Sled in the northwest Whitefangs.");
                sendSnapshot(c);
            }
        }
        return true;
    }
    if (origin == "w_side_log_sled")
    {
        if (auto* sq = storylines_.find("warden-side-logistics-" + playerId))
        {
            wMarkObDone(*sq, 0, playerId, now());
            if (!sq->steps.empty())
                sq->steps[0].marker = wardenNpcMarker("rm_warden_marshal", "Deliver alchemical chest to Marshal Aldric Frosthem (Whitefang)", 16.0);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_side_log_turnin")
    {
        if (auto* sq = storylines_.find("warden-side-logistics-" + playerId))
        {
            wMarkObDone(*sq, 1, playerId, now());
            if (!sq->steps.empty()) sq->steps[0].marker = {};
            sq->state = "completed";
            sq->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWardenReward(c, playerId, 5, "Delivered critical alchemical supplies up to Whitefang Outpost.", 20);
        closeScene();
        if (c) system(c, "CHAPTER DUTY COMPLETE: Chapter Logistics (+5 Warden Order standing, +20 copper).");
        return true;
    }

    return false;
}

// ============================================================================
// Private Campaign Battle Resolution Tick (step == 28)
// ============================================================================
void Game::wardenCampaignTick(double /*real*/)
{
    std::vector<std::string> pids;
    for (const auto& [pid, inst] : tutorials_)
        if (inst.step == 28 && inst.subPhase == 2)
            pids.push_back(pid);

    for (const auto& pid : pids)
    {
        auto it = tutorials_.find(pid);
        if (it == tutorials_.end())
            continue;
        auto& inst = it->second;
        auto* player = world_.entity(pid);
        Connection* conn = clientOf(pid);
        if (!player)
            continue;
        if (player->cellId != inst.cellId)
        {
            tutorials_.erase(pid);
            continue;
        }
        if (world_.inBattle(pid) || world_.time() - inst.phaseAt < 0.7)
            continue;

        const bool routed = !wAllFoesDown(world_, inst.guardIds, inst.cellId) &&
                            player->downedLeft <= 0.0 && player->hurt < 95.0 &&
                            std::all_of(inst.guardIds.begin(), inst.guardIds.end(), [&](const std::string& gid) {
                                const auto* g = world_.entity(gid);
                                return !g || g->cellId != inst.cellId || g->downedLeft > 0.0 || g->hurt >= 65.0;
                            });
        const bool won = wAllFoesDown(world_, inst.guardIds, inst.cellId) || routed;
        if (!won)
        {
            // Clean scripted retry (covers defeat, flee, or draw with zero soft-lock!)
            wEnsureBattleReady(world_, *player, pid);
            player->downedLeft = 0.0;
            wRepositionFoesNear(world_, *player, inst.guardIds);
            for (const std::string& allyId : {inst.partnerId, inst.verrickId})
            {
                if (!allyId.empty())
                    if (auto* a = world_.entity(allyId))
                    {
                        a->hurt = 0.0;
                        a->downedLeft = 0.0;
                        a->stamina = 100.0;
                        a->leaderId = pid;
                    }
            }
            for (const auto& gid : inst.guardIds)
                if (auto* g = world_.entity(gid))
                {
                    g->hurt = std::max(g->hurt, 50.0);
                    g->downedLeft = 0.0;
                    g->stamina = 48.0;
                }
            inst.phaseAt = world_.time();
            if (conn)
                system(conn, "Your ally pulls you clear of the volley so you can rally—mana restored, ready to counterattack!");
            if (!inst.guardIds.empty())
            {
                std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
                const auto res = world_.startScriptedBattle(pid, inst.guardIds[0], extra);
                if (!res.ok)
                {
                    for (const auto& gid : inst.guardIds)
                        if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
                }
            }
            if (conn) sendSnapshot(conn);
            continue;
        }

        // Victory! Tear down private battle instance cleanly (only deleting shared NPCs when last player leaves!)
        const std::string origin = inst.origin;
        const std::string oldCell = inst.cellId;
        const std::string retCell = inst.returnCell;
        const Vec2 retPos = inst.returnPos;
        const std::string pId = inst.partnerId;
        const std::string vId = inst.verrickId;
        const auto gIds = inst.guardIds;

        tutorials_.erase(pid);
        world_.endTutorialBattle(pid);
        wEnsureBattleReady(world_, *player, pid);
        player->downedLeft = 0.0;
        Vec2 land = retPos, wt{};
        if (world_.findWalkableNear(retCell, land, wt)) land = wt;
        world_.teleport(pid, retCell, land.x, land.y);

        bool anyLeft = false;
        if (oldCell.rfind("inst_warden_", 0) == 0 && world_.cell(oldCell))
        {
            for (const Entity* e : world_.entitiesIn(oldCell))
                if (e && !e->npc) { anyLeft = true; break; }
            if (!anyLeft)
            {
                if (!pId.empty()) { parties_.releaseCompanion(pId); world_.removeInstanceNpc(pId); }
                if (!vId.empty()) { parties_.releaseCompanion(vId); world_.removeInstanceNpc(vId); }
                for (const auto& g : gIds) world_.removeInstanceNpc(g);
                world_.removeInstanceCell(oldCell);
            }
        }

        if (origin == "w_2_3_killbox")
        {
            if (auto* q = storylines_.find("warden-campaign-" + pid))
            {
                wMarkObDone(*q, 5, pid, now());
                storylines_.touch(); journalViews_.erase(pid); record(StoryBook);
            }
            awardWardenReward(conn, pid, 10, "Survived the Royal Paw's kill-box and unmasked him.", 35);
            recordDeed("award", {pid}, {}, retCell, "story",
                       "survived an anti-Warden siege-crossbow ambush at Highmere and exposed Royal Paw Cedric Rook",
                       fame::weightOf("notable"));
            startWardenCampaignAct(conn, pid, 3, true);
        }
        else if (origin == "w_3_2_wharf")
        {
            if (auto* q = storylines_.find("warden-campaign-" + pid))
            {
                wMarkObDone(*q, 2, pid, now());
                refreshWardenCampaignMarker(*q);
                storylines_.touch(); journalViews_.erase(pid); record(StoryBook);
            }
            if (conn)
                system(conn, "PRICE I PAID: Kestrel flashes a grin as the rival wharf enforcers scatter into the fog. Finish the Heights Bell-Step and Smugglers' Sea-Cave jobs to claim the Palace undercroft keys!");
            updateMovementModes();
            if (conn) sendSnapshot(conn);
        }
        else if (origin == "w_4_2_battle")
        {
            if (auto* q = storylines_.find("warden-campaign-" + pid))
            {
                wMarkObDone(*q, 1, pid, now());
                refreshWardenCampaignMarker(*q);
                storylines_.touch(); journalViews_.erase(pid); record(StoryBook);
            }
            if (conn)
                system(conn, "VICTORY AT NORTHGATE: Royal Paw Cedric Rook's anti-Warden guard ring shatters and Watch Sergeant Bettany Nailley snaps irons across Rook's forelegs! Return to Marshal Aldric Frosthem at Whitefang Warden Outpost to close the Reckoning.");
            updateMovementModes();
            if (conn) sendSnapshot(conn);
        }
    }
}

} // namespace ratw::game
