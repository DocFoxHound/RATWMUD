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

void wStepToward(Entity& e, Vec2 target, double speed, double dt)
{
    const double dx = target.x - e.position.x;
    const double dy = target.y - e.position.y;
    const double dist = std::hypot(dx, dy);
    if (dist <= 0.15)
    {
        e.velocity = {};
        return;
    }
    const double step = std::min(dist, speed * std::max(0.0, dt));
    e.position.x += (dx / dist) * step;
    e.position.y += (dy / dist) * step;
    e.facing = std::atan2(dy, dx);
    e.velocity = {(dx / dist) * speed, (dy / dist) * speed};
}

bool wIsGormNpc(const Entity* npc, const std::string& npcId)
{
    if (npcId == "rm_gorm_plankgate" || npcId.rfind("inst_healer_gorm_", 0) == 0 ||
        npcId.rfind("inst_warden_gorm_", 0) == 0)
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

bool wIsAldenNpc(const Entity* npc, const std::string& npcId)
{
    if (npcId == "rm_crown_heir_alden" || npcId.rfind("inst_warden_alden_", 0) == 0)
        return true;
    return npc && npc->name == "Prince Alden Harrowgate";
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

// Hand-crafted 34x22 Sump Wharf rain-slick stone courtyard (Act 3.2 Price I).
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
    rows[5][6] = '#'; rows[5][27] = '#';
    rows[16][6] = '#'; rows[16][27] = '#';
    rows[4][16] = '~'; rows[4][17] = '~';
    return rows;
}

// Hand-crafted 38x24 Northgate Bridge & Palisade fortified gatehouse plaza (Act 4.2 Battle of the Palace).
std::vector<std::string> buildNorthgatePalisadeMap()
{
    std::vector<std::string> rows(24, std::string(38, ','));
    for (int x = 0; x < 38; ++x)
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
        rows[y][36] = '#';
        rows[y][37] = '#';
    }
    for (int y = 2; y <= 7; ++y)
    {
        for (int x = 2; x <= 11; ++x) rows[y][x] = '#';
        for (int x = 26; x <= 35; ++x) rows[y][x] = '#';
    }
    for (int y = 17; y <= 21; ++y)
    {
        for (int x = 2; x <= 9; ++x) rows[y][x] = '~';
        for (int x = 28; x <= 35; ++x) rows[y][x] = '~';
    }
    rows[10][7] = '#'; rows[10][30] = '#';
    rows[14][11] = '#'; rows[14][26] = '#';
    rows[12][4] = 'T'; rows[12][33] = 'T';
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
                             const std::string& itemName, const std::string& titleText,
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
            world_.society().create(playerId, itemId, 1, itemName.empty() ? "warden campaign reward" : itemName);
            record(Economy, playerId);
            if (c && !itemName.empty())
                system(c, "Received: " + itemName + ".");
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

    // Also place a hands-on Quickened Calibration Stone / Frost-Brazier in Space 1!
    const std::string instBrazierId = "inst_warden_brazier_" + playerId;
    {
        Vec2 brSpot{std::max(2.5, boardPos.x - 1.6), std::min(hh - 2.5, boardPos.y + 2.2)}, w{};
        if (world_.findWalkableNear(hallCell, brSpot, w)) brSpot = w;
        Landmark blm;
        blm.id = instBrazierId;
        blm.cellId = hallCell;
        blm.x = brSpot.x;
        blm.y = brSpot.y;
        blm.name = "Iron Frost-Brazier & Tell Stone";
        blm.kind = "hearth";
        blm.scentSummary = "charred pine pitch, iron frost, and crisp Quickened ozone";
        blm.lookText = "A heavy iron brazier packed with half-frozen birch logs sits beside a scarred granite Tell-testing slab where Whitefang initiates measure their Gift without overreaching.";
        blm.scentText = "Cold iron, mountain pine resin, and sharp ozone from generations of Quickened practice.";
        blm.searchText = "Fine scorch marks, cracked frost, and chisel-dents ring the iron rim—built to take a clean measured strike from any Quickened discipline.";
        blm.listenText = "Thin ice crackles quietly along the brazier rim.";
        world_.addLandmark(std::move(blm));
    }

    const std::string aldricId = "inst_warden_aldric_" + playerId;
    const Entity* liveAldric = world_.entity("rm_warden_marshal");
    Vec2 aldricSpot{std::min(hw - 2.0, boardPos.x + 1.8), std::max(2.5, boardPos.y - 3.6)}, walkable{};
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
    player->discoveredLandmarks.insert(instBrazierId);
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
    inst.extraChoices["brazier_id"] = instBrazierId;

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
    s.premise = "Descend from Whitefang Outpost to Ridgemere's Northgate Bridge to inspect the poppy-scented wagon trail, then report to Gorm Plankgate inside The Sump Infirmary.";
    s.state = "running";
    s.began = now();
    s.lastActivity = s.began;
    s.participants[playerId] = {s.began, -1};
    s.tracking.insert(playerId);

    storylines::Step st;
    st.title = "The First Mandate of the Silver Hem";
    st.text = "Follow the mountain road south to Ridgemere's Northgate Bridge & Palisade to inspect the night-wagon trail, then report to Gorm Plankgate inside The Sump Infirmary.";
    st.marker = wardenLandmarkMarker("poi_ridgemere_main_gates", "Inspect Night-Wagon Ruts at Northgate Bridge & Palisade", 18.0);

    storylines::Objective ob0;
    ob0.kind = "told";
    ob0.line = "Inspect the poppy-scented wagon trail at Northgate Bridge & Palisade.";
    st.objectives.push_back(std::move(ob0));

    storylines::Objective ob1;
    ob1.kind = "told";
    ob1.line = "Report to Gorm Plankgate inside Ridgemere's Sump Infirmary for your sealed coastal orders.";
    st.objectives.push_back(std::move(ob1));

    s.steps.push_back(std::move(st));
    s.choices = json::Value::object();
    storylines_.add(std::move(s));
    storylines_.touch();
    journalViews_.erase(playerId);
    record(StoryBook);

    if (c && announce)
    {
        system(c, "NEW QUEST: The First Mandate of the Silver Hem — Descend to Northgate Bridge & Palisade to inspect the night-wagon trail, then meet Gorm Plankgate at The Sump Infirmary.");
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
            system(c, "Skipped Under the Silver Hem. You arrive on duty inside Whitefang Warden Outpost with your black-and-silver cloak and kit. Descend to Northgate Bridge & Palisade to check the night-wagon trail, then meet Gorm Plankgate at The Sump Infirmary.");
        else
            system(c, "Opening complete: Under the Silver Hem! NEW QUEST: The First Mandate of the Silver Hem — Descend to Northgate Bridge & Palisade to check the night-wagon scent trail, then meet Gorm Plankgate at The Sump Infirmary.");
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

    // Space 1: Hands-on Quickened calibration via giftwork OR examining the Iron Frost-Brazier!
    if (inst.step == 25 && inst.subPhase == 32 && action == "giftwork")
    {
        inst.usedGift = true;
        inst.subPhase = 35;
        inst.phaseAt = nowT;
        inst.playerLocked = true;
        inst.highlight.clear();
        inst.highlightLabel.clear();
        inst.prompt.clear();
        inst.hint.clear();
        if (auto* p = world_.entity(playerId))
        {
            p->velocity = {};
            p->path.clear();
            tutorialTriggerSound(inst, "stoneSlide", true, p->position.x, p->position.y);
        }
        tutorialShowCutscene(
            inst, "w_1_brazier_pop", "", "",
            "Frost shears cleanly off the iron brazier rim as your Quickened discipline answers—controlled, crisp, and stopping well short of overreach.",
            {}, true);
        updateMovementModes();
        if (conn) sendSnapshot(conn);
        return true;
    }

    // Space 2: Smell or Listen tracks Kip & the Catchers up the northwest basin — NO golden GPS arrow!
    if (inst.step == 26 && inst.subPhase == 3 && (action == "smell" || action == "listen"))
    {
        if (action == "smell") inst.usedSmell = true;
        if (action == "listen") inst.usedListen = true;
        inst.subPhase = 35;
        inst.phaseAt = nowT;
        inst.playerLocked = true;
        inst.highlight.clear();
        inst.highlightLabel.clear();
        inst.prompt.clear();
        inst.hint.clear();
        if (auto* p = world_.entity(playerId))
        {
            world_.cancelTravel(playerId);
            p->velocity = {};
            p->path.clear();
        }
        tutorialTriggerSound(inst, action == "listen" ? "chainRattle" : "footstep", true, 12.5, 14.5);
        tutorialShowCutscene(
            inst, "w_2_sense_found", "", "",
            action == "smell"
                ? "You lift your nose into the snow-wind: sharp pine resin, frightened Quickened ozone, sweet poppy-sedative, and palace lavender drifting straight down from the northwest granite basin."
                : "You prick your ears against the gale: iron net-links rattling against stone, two gruff voices cursing from the northwest basin, and a young wolf's panicked panting.",
            {}, true);
        updateMovementModes();
        if (conn) sendSnapshot(conn);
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
            inst.subPhase = 15;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_1_tell", "Marshal Aldric Frosthem", inst.verrickId,
                "/stern A " + famName + " wolf, born Quickened and drilled at the Compound—and I can already read you. /doubt " + quickenedTellWarning(fam),
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 15)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_1_creed", "Marshal Aldric Frosthem", inst.verrickId,
                "/stern Out on this frontier, one black cloak with silver hemming answers for the entire Concord. /doubt Before I pin your first dispatch, tell me plainly: what does the silver hem mean to you?",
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
                    ? "/stern Hard iron keeps settlements standing—just remember a Warden's blade cuts only when restraint fails."
                    : "/amused Ears before fangs. You'll outlive half the hot-bloods from the Compound with that head on your shoulders.";
            tutorialShowCutscene(
                inst, "w_1_brazier_intro", "Marshal Aldric Frosthem", inst.verrickId,
                react + " /normal First, step to the Iron Frost-Brazier beside my desk and clear the ice rim with your Gift—let me see your Tell stay steady.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 32;
            inst.phaseAt = nowT;
            const std::string bid = inst.extraChoices["brazier_id"];
            inst.highlight = "poi:" + bid;
            inst.highlightLabel = "Examine the Iron Frost-Brazier (or channel your Gift) to test your Tell";
            inst.prompt = "Step to the Iron Frost-Brazier & Tell Stone and click Examine (or use your Giftwork action) to clear the frost.";
            inst.hint = "Click the Iron Frost-Brazier & Tell Stone to test your Quickened control.";
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 35)
        {
            inst.subPhase = 38;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_1_board_intro", "Marshal Aldric Frosthem", inst.verrickId,
                "/satisfied Crisp control—no overreach, no wild spill. /normal Now step over to the Black-Wax Dispatch Board and read the fresh slip under my silver weight; snow-runners brought a sighting off Whitefang Pass.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 38)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            inst.highlight = "poi:" + inst.containerId;
            inst.highlightLabel = "Examine the Black-Wax Dispatch Board";
            inst.prompt = "Walk up to The Black-Wax Dispatch Board and click Examine to read the new sighting.";
            inst.hint = "Click The Black-Wax Dispatch Board on the oak table and choose Examine.";
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 5)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 10;
            inst.phaseAt = nowT;
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.prompt = "Step out the Warden Outpost Gate to descend into Whitefang Mountain Pass.";
            inst.hint = "Walk to the Outpost Gate doorway to head out into Whitefang Pass.";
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
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            const std::string reply = (index == 0)
                ? "/anxious Silver hem—thank the Bright One! Scrawny russet youth, maybe fifteen, ears flat with terror. Born Quickened alright—tried to keep it banked until those iron-netters cornered him!"
                : "/fear No Watch badges at all—plain dark wool, iron chain-nets, and reeking of poppy-smoke and palace lavender! They chased the russet youth northwest toward the granite basin!";
            tutorialShowCutscene(
                inst, "w_2_witness_clues", "Tamsin Pinehook", inst.crumId,
                reply + " /concern Past the snowmelt brook—catch their scent or listen into the stone basin before those nets close!",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3 && inst.cutActive)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.highlight = "smell_listen_btns";
            inst.highlightLabel = "Use SMELL or LISTEN below the map to trace the scent and voices northwest";
            inst.prompt = "Use SMELL or LISTEN below the map to pick up the unsworn wolf's scent and the catchers' voices.";
            inst.hint = "Activate SMELL or LISTEN below the map—follow the drifting scent wisps and sound ripples northwest!";
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 35)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.prompt = "Follow the scent wisps and iron-chain sounds west-northwest into the granite basin.";
            inst.hint = "Follow the faint lavender-and-ozone trail west-northwest into the rocky basin.";
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 5)
        {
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
            inst.subPhase = 72;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_2_maverick_choice", "Kip Brackenpelt", inst.partnerId,
                "/fear Don't—please, I didn't ask to be born Quickened! /anxious I kept it hidden since I was a pup... please don't put me in irons!",
                {"Lower your stance and offer Kip the silver hem: \"You're safe. Come to Whitefang—we'll teach you control.\"",
                 "Cite the Concord Charter firmly: \"Unsworn Quickened wolves are bound by law to report. Walk ahead of me to Whitefang.\"",
                 "Pin the downed catcher first and yank the torn parchment from his sleeve before escorting Kip to Whitefang."});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 72)
        {
            const std::string pick = (index == 0) ? "mercy" : (index == 1 ? "strict" : "interrogate");
            inst.extraChoices["opening_maverick"] = pick;
            inst.subPhase = 8;
            inst.phaseAt = nowT;

            std::string kipLine;
            if (pick == "mercy")
                kipLine = "/surprise You're not putting me in irons? /sad My mother swore they'd drag me away if anyone ever saw what I was born with. If the silver hem truly teaches control... I'll walk up to Whitefang with you.";
            else if (pick == "strict")
                kipLine = "/anxious I'm not fighting a Warden—not after watching what your " + famName + " Gift did to those nets. /concern Lead the way to Whitefang. Better Concord law than whoever paid those catchers.";
            else
                kipLine = "/surprise Wait—that parchment you just pulled from his sleeve bears the three-tower crest of Ridgemere Palace! /fear Why were Palace carriage-drivers paying iron-netters to hunt Quickened youths?!";
            tutorialShowCutscene(
                inst, "w_2_maverick_react", "Kip Brackenpelt", inst.partnerId,
                kipLine,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 8)
        {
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

            Vec2 aStart{std::min(rw - 2.0, boardPos.x + 1.4), std::max(2.5, boardPos.y - 3.4)}, walkable{};
            if (world_.findWalkableNear(retCell, aStart, walkable)) aStart = walkable;
            Vec2 kSpot{std::max(2.5, boardPos.x - 1.8), std::min(rh - 2.5, boardPos.y + 2.4)};
            if (world_.findWalkableNear(retCell, kSpot, walkable)) kSpot = walkable;
            Vec2 pSpot{std::max(2.0, boardPos.x - 3.8), boardPos.y};
            if (world_.findWalkableNear(retCell, pSpot, walkable)) pSpot = walkable;

            if (!world_.entity(aldric3))
            {
                Appearance aLook = liveAldric ? Appearance(*liveAldric->appearance)
                                              : wardenWolfLook("rm_warden_marshal", true, "male");
                auto& a = world_.addInstanceNpc(aldric3, "Marshal Aldric Frosthem", retCell, aStart, 2.4, aLook);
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
                p->facing = std::atan2(aStart.y - pSpot.y, aStart.x - pSpot.x);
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
            inst.subPhase = 12;
            inst.phaseAt = nowT;
            const std::string mav = inst.extraChoices["opening_maverick"];
            const std::string kipThank = mav == "mercy"
                ? "/happy Thank you for keeping your word, Warden—nobody ever called my Gift something I could learn instead of hide. /concern Those iron-netters smelled like city perfume... watch your back down there."
                : mav == "interrogate"
                    ? "/anxious The fire's warm here, Warden—thank you for pulling me out of that basin. /concern If Palace carriage-drivers are paying hunters in the Whitefangs, there have to be more youths like me in Ridgemere."
                    : "/normal I'll study the Charter and learn control, Warden—just like you ordered. /concern Whoever hired those catchers smelled of sweet poppy-smoke and fine lavender. Be careful down in Ridgemere.";
            tutorialShowCutscene(
                inst, "w_3_kip_hearth", "Kip Brackenpelt", inst.partnerId,
                kipThank,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 12)
        {
            inst.subPhase = 15;
            inst.phaseAt = nowT;
            tutorialTriggerSound(inst, "stoneSlide", true, 8.0, 10.0);
            const bool foundChit = inst.extraChoices["opening_maverick"] == "interrogate";
            const std::string chitLine = foundChit
                ? "That silver-stamped Ridgemere carriage chit you pulled off the catcher confirms my worst dread."
                : "That poppy-sedative phial and palace lavender scent confirm my worst dread.";
            tutorialShowCutscene(
                inst, "w_3_ledger", "Marshal Aldric Frosthem", inst.verrickId,
                "/stern Look at Ridgemere's quarterly Concord birth register—three full months across a bustling port city, and ZERO Quickened births reported. /concern Mathematically impossible. " + chitLine,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 15)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_3_stance", "Marshal Aldric Frosthem", inst.verrickId,
                "/doubt Someone inside Ridgemere's own halls is skimming Quickened pups before the Order ever hears their names. How do you mean to walk into that city, Warden?",
                {"\"Start cleanly through the proper halls. Let Royal Paw Cedric Rook lay out his census books—and watch his face.\"",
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
                ? "/satisfied Measured and sharp. Royal Paw Cedric Rook offered administrative access—take him at his word until his ink betrays him."
                : stance == "suspicious"
                    ? "/amused Good instincts. Check in with our coastal Eye first—Gorm Plankgate keeps quiet watch down at Ridgemere's Sump Infirmary."
                    : "/stern Keep your silver hem clean while you press, Warden. Ridgemere's Council still holds broad teeth if we swing without proof.";
            tutorialShowCutscene(
                inst, "w_3_close", "Marshal Aldric Frosthem", inst.verrickId,
                stanceReply + " /normal Kip stays safe under our roof. Take the snow road down to Northgate Bridge, check the night-wagon ruts, and report to Gorm Plankgate at The Sump Infirmary.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            tutorialTriggerFade(inst, "out", "", "", 2200);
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

        if (inst.step == 25)
        {
            if (inst.subPhase == 0)
            {
                if (auto* ald = world_.entity(inst.verrickId))
                {
                    Vec2 goal{player->position.x + 2.2, player->position.y - 1.2};
                    wStepToward(*ald, goal, 2.4, real);
                    player->facing = std::atan2(ald->position.y - player->position.y, ald->position.x - player->position.x);
                }
                if (nowT - inst.phaseAt >= 1.6)
                {
                    if (auto* ald = world_.entity(inst.verrickId))
                    {
                        ald->velocity = {};
                        ald->facing = std::atan2(player->position.y - ald->position.y, player->position.x - ald->position.x);
                    }
                    inst.subPhase = 1;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(
                        inst, "w_1_welcome", "Marshal Aldric Frosthem", inst.verrickId,
                        "/normal Welcome to Whitefang Warden Outpost, " + player->name + ". Snow sits thick on the sill nine months out of twelve, and you'll earn every thread of that black-and-silver cloak.",
                        {});
                    if (conn) sendSnapshot(conn);
                }
            }
            continue;
        }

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
                            "/fear Stay back—oh! By the Bright One, a silver-hemmed cloak! /anxious A young wolf bolted straight through my hare-snares with two armed brutes howling at his heels!",
                            {"\"Easy, friend—silver hem. Tell me what coat and Gift you saw.\"",
                             "\"Which way did the armed wolves go? Did they carry Watch badges?\""});
                        updateMovementModes();
                        if (conn) sendSnapshot(conn);
                    }
                }
            }
            else if ((inst.subPhase == 3 || inst.subPhase == 4) && !inst.cutActive)
            {
                const double sway = std::sin(nowT * 0.9);
                if (inst.guardIds.size() >= 1)
                    if (auto* g1 = world_.entity(inst.guardIds[0]))
                        wStepToward(*g1, {13.6 + sway * 1.1, 13.3}, 1.2, real);
                if (inst.guardIds.size() >= 2)
                    if (auto* g2 = world_.entity(inst.guardIds[1]))
                        wStepToward(*g2, {14.0 - sway * 1.0, 15.9}, 1.1, real);

                if (inst.subPhase == 3)
                {
                    if (const auto* kip = world_.entity(inst.partnerId);
                        kip && std::hypot(player->position.x - kip->position.x, player->position.y - kip->position.y) <= 6.5)
                    {
                        onWardenTutorialAction(pid, "smell");
                        continue;
                    }
                    if (nowT - inst.lastSnapshotPush >= 3.4)
                    {
                        inst.lastSnapshotPush = nowT;
                        tutorialTriggerSound(inst, "footstep", true, 13.5, 14.5);
                        if (conn) sendSnapshot(conn);
                    }
                }
                else if (inst.subPhase == 4)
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
                            tutorialTriggerSound(inst, "chainRattle", true, kip->position.x + 2.5, kip->position.y);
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
            }
            else if (inst.subPhase == 6)
            {
                if (player->cellId != inst.cellId)
                {
                    finishWardenTutorial(conn, pid, true);
                    continue;
                }
                const bool inFight = world_.inBattle(pid);
                if (!inFight && nowT - inst.phaseAt >= 0.9)
                {
                    const bool allDown = wAllFoesDown(world_, inst.guardIds, inst.cellId);
                    const bool playerLost = !allDown && (player->downedLeft > 0.0 || player->hurt >= 99.0);
                    if (!playerLost)
                    {
                        for (const auto& gid : inst.guardIds)
                            if (auto* g = world_.entity(gid)) { g->downedLeft = 999.0; g->state = "downed"; g->posture = "lying"; g->hurt = 100.0; }
                        inst.subPhase = 7;
                        inst.phaseAt = nowT;
                        inst.playerLocked = true;
                        inst.highlight.clear();
                        inst.highlightLabel.clear();
                        inst.prompt.clear();
                        inst.hint.clear();
                        wEnsureBattleReady(world_, *player, pid);
                        tutorialShowCutscene(
                            inst, "w_2_clue_drop", "", "",
                            "Both iron-netters sprawl unconscious in the churned snow. Beside the captain's cuff lie a brass phial of sweet poppy-sedative and a torn corner of silver-stamped parchment.",
                            {}, true);
                        updateMovementModes();
                        if (conn) sendSnapshot(conn);
                    }
                    else
                    {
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

        if (inst.step == 27)
        {
            if (inst.subPhase == 0)
            {
                if (auto* ald = world_.entity(inst.verrickId))
                {
                    Vec2 goal{player->position.x + 2.2, player->position.y - 1.0};
                    wStepToward(*ald, goal, 2.3, real);
                    player->facing = std::atan2(ald->position.y - player->position.y, ald->position.x - player->position.x);
                }
                if (nowT - inst.phaseAt >= 1.4)
                {
                    if (auto* ald = world_.entity(inst.verrickId))
                    {
                        ald->velocity = {};
                        ald->facing = std::atan2(player->position.y - ald->position.y, player->position.x - ald->position.x);
                    }
                    inst.subPhase = 1;
                    inst.phaseAt = nowT;
                    const std::string mav = inst.extraChoices["opening_maverick"];
                    const std::string creed = inst.extraChoices["warden_creed"];
                    const std::string mNote = mav == "mercy"
                        ? "You brought Kip in whole and unchained—kept your word about the cloak being a shield."
                        : mav == "strict"
                            ? "You brought Kip in by the letter of the Charter—orderly, clean, and without needless bloodshed."
                            : "You had the presence of mind to strip that torn royal parchment off the catcher—sharp work.";
                    const std::string cNote = creed == "shadow" ? " Ears first, just like you promised." : "";
                    tutorialShowCutscene(
                        inst, "w_3_debrief", "Marshal Aldric Frosthem", inst.verrickId,
                        "/satisfied Kip is warming by the hearth—shaken, but steady now. /normal " + mNote + cNote,
                        {});
                    if (conn) sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 4 && nowT - inst.phaseAt >= 2.3)
            {
                inst.subPhase = 5;
                inst.phaseAt = nowT;
                tutorialTriggerFade(inst, "title", "RUN AGAINST THE WORLD", "Under the Silver Hem", 4600);
                if (conn) sendSnapshot(conn);
            }
            else if (inst.subPhase == 5 && nowT - inst.phaseAt >= 5.5)
            {
                finishWardenTutorial(conn, pid, false);
            }
            continue;
        }
    }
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

    // 2. Allow clean exit from 24/7 office instances (Administrative Wing / Watch Office / Antechamber)
    if (door.cellId.rfind("inst_warden_office_", 0) == 0)
        return false;

    // 3. Prevent accidental early door escape from Space 3 return hall or private campaign/bridge/finale scenes!
    if (door.cellId.rfind("inst_warden_", 0) == 0)
    {
        if (auto* c = clientOf(playerId))
            system(c, "Finish the scene here before stepping back outside.");
        return true;
    }

    // 4. 24/7 Guaranteed Party-Shared Private Instances (Bridge Infirmary, Offices, Antechamber, Whitefang Finale)
    if (!targetCell->outdoors)
    {
        const auto* party = parties_.of(playerId);
        const std::string gKey = party ? party->id : playerId;

        auto findWardenBridgeNeeding = [&]() -> storylines::Storyline* {
            auto check = [&](const std::string& who) -> storylines::Storyline* {
                auto* bq = storylines_.find("warden-bridge-" + who);
                if (bq && bq->state == "running" && wObDone(bq, 0) && !wObDone(bq, 1))
                    return bq;
                return nullptr;
            };
            if (auto* own = check(playerId)) return own;
            if (party)
                for (const auto& m : party->members)
                    if (auto* other = check(m)) return other;
            return nullptr;
        };

        auto findWardenCampaign = [&]() -> storylines::Storyline* {
            if (auto* own = storylines_.find("warden-campaign-" + playerId); own && own->state == "running")
                return own;
            if (party)
                for (const auto& m : party->members)
                    if (auto* other = storylines_.find("warden-campaign-" + m); other && other->state == "running")
                        return other;
            return nullptr;
        };

        // 4a. Bridge Stage 2: Private 24/7 Sump Infirmary arrival + Palace Spy Ambush alongside Gorm Plankgate!
        if (targetCell->id == "rm_the_sump_infirmary")
        {
            if (findWardenBridgeNeeding())
            {
                const std::string infCell = "inst_warden_bridge_inf_" + gKey;
                const std::string gormId = "inst_warden_gorm_" + gKey;
                if (!world_.cell(infCell))
                {
                    if (!world_.cloneIndoorInstance("rm_the_sump_infirmary", infCell))
                        return false;
                    const Entity* liveG = world_.entity("rm_gorm_plankgate");
                    const auto* ic = world_.cell(infCell);
                    Vec2 gSpot = ic ? Vec2{ic->width * 0.70, ic->height * 0.30} : Vec2{11.5, 4.0};
                    Vec2 wt{};
                    if (world_.findWalkableNear(infCell, gSpot, wt)) gSpot = wt;
                    auto& g = world_.addInstanceNpc(gormId, "Gorm Plankgate", infCell, gSpot, 2.2,
                                                    liveG ? Appearance(*liveG->appearance) : wardenWolfLook("rm_gorm_plankgate", true, "male"));
                    g.age = liveG ? liveG->age : 51;
                    g.strength = 48;
                    g.fightingSkill = 48;
                    g.leaderId = playerId;
                }
                Vec2 spawn = door.arrival, wt{};
                if (world_.findWalkableNear(infCell, spawn, wt)) spawn = wt;
                world_.cancelTravel(playerId);
                world_.teleport(playerId, infCell, spawn.x, spawn.y);
                if (auto* p = world_.entity(playerId))
                {
                    wEnsureBattleReady(world_, *p, playerId);
                    p->velocity = {};
                    p->path.clear();
                    p->facing = -1.5708;
                }

                TutorialInstance inst;
                inst.origin = "w_bridge_gorm";
                inst.title = "The First Mandate of the Silver Hem";
                inst.cellId = infCell;
                inst.returnCell = "rm_the_sump_infirmary";
                inst.returnPos = spawn;
                inst.step = 28;
                inst.subPhase = 0; // Gorm visibly walks over before speaking!
                inst.totalSteps = 1;
                inst.phaseAt = world_.time();
                inst.playerLocked = true;
                inst.partnerId = gormId;
                tutorialTriggerFade(inst, "in", "THE COASTAL EYE", "The Sump Infirmary", 1000);
                tutorials_[playerId] = std::move(inst);
                updateMovementModes();
                if (auto* c = clientOf(playerId)) sendSnapshot(c);
                return true;
            }
        }

        const auto* q = findWardenCampaign();
        const int act = (q && q->state == "running") ? currentWardenAct(q) : 0;

        // 4b. Act 1.1 / Act 2.3: 24/7 Administrative Wing with Royal Paw Cedric Rook
        const bool needCedric = (targetCell->id == "r2_the_administrative_wing") &&
                                ((act == 1 && !wObDone(q, 0)) || (act == 2 && wObDone(q, 2) && !wObDone(q, 3)));
        if (needCedric)
        {
            const Entity* liveC = world_.entity("rmx_cedric_rook");
            const std::string offCell = "inst_warden_office_cedric_" + gKey;
            if (srcCell->id != offCell)
            {
                if (!world_.cell(offCell) && !world_.cloneIndoorInstance("r2_the_administrative_wing", offCell))
                    return false;
                const std::string cid = "inst_warden_cedric_" + gKey;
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

        // 4c. Act 2.1: 24/7 Watch Office with Watch Sergeant Bettany Nailley
        const bool needBettany = (targetCell->id == "r2_the_keep") && (act == 2 && !wObDone(q, 0));
        if (needBettany)
        {
            const Entity* liveB = world_.entity("rm_bettany_nailley");
            const std::string offCell = "inst_warden_office_bettany_" + gKey;
            if (srcCell->id != offCell)
            {
                if (!world_.cell(offCell) && !world_.cloneIndoorInstance("r2_the_keep", offCell))
                    return false;
                const std::string bid = "inst_warden_bettany_off_" + gKey;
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

        // 4d. Act 4.1 Path B: 24/7 Antechamber with Prince Alden Harrowgate (never absent during Festivals!)
        const bool needAlden = (targetCell->id == "r2_the_antechamber") && (act == 4 && !wObDone(q, 0));
        if (needAlden)
        {
            const Entity* liveAl = world_.entity("rm_crown_heir_alden");
            const std::string offCell = "inst_warden_office_alden_" + gKey;
            if (srcCell->id != offCell)
            {
                if (!world_.cell(offCell) && !world_.cloneIndoorInstance("r2_the_antechamber", offCell))
                    return false;
                const std::string aid = "inst_warden_alden_" + gKey;
                if (!world_.entity(aid))
                {
                    const auto* ic = world_.cell(offCell);
                    Vec2 aSpot = ic ? Vec2{ic->width * 0.5, ic->height * 0.42} : Vec2{12.0, 8.0};
                    Vec2 wt{};
                    if (world_.findWalkableNear(offCell, aSpot, wt)) aSpot = wt;
                    Appearance aLook = liveAl ? Appearance(*liveAl->appearance) : wardenWolfLook("rm_crown_heir_alden", false, "male");
                    auto& e = world_.addInstanceNpc(aid, "Prince Alden Harrowgate", offCell, aSpot, 1.57, aLook);
                    e.age = liveAl ? liveAl->age : 29;
                    e.description = liveAl ? liveAl->description : "The Crown Heir pacing beneath royal tapestries as Palace alarm bells ring.";
                    e.activity = "listening to Palace alarms";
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

        // 4e. Act 4.2 Finale: 24/7 Private Whitefang Outpost Hall with Aldric + Kip + Bettany!
        const bool needFinale = (targetCell->id == "warden_outpost_hall") && (act == 4 && wObDone(q, 1) && !wObDone(q, 2));
        if (needFinale)
        {
            const std::string finCell = "inst_warden_finale_" + gKey;
            const std::string aldId = "inst_warden_fin_aldric_" + gKey;
            const std::string kipId = "inst_warden_fin_kip_" + gKey;
            const std::string betId = "inst_warden_fin_bettany_" + gKey;
            if (!world_.cell(finCell))
            {
                if (!world_.cloneIndoorInstance("warden_outpost_hall", finCell))
                    return false;
                const auto* ic = world_.cell(finCell);
                const double fw = ic ? double(ic->width) : 14.0;
                const double fh = ic ? double(ic->height) : 20.0;
                Vec2 aSpot{fw * 0.56, fh * 0.42}, kSpot{fw * 0.40, fh * 0.46}, bSpot{fw * 0.68, fh * 0.52}, wt{};
                if (world_.findWalkableNear(finCell, aSpot, wt)) aSpot = wt;
                if (world_.findWalkableNear(finCell, kSpot, wt)) kSpot = wt;
                if (world_.findWalkableNear(finCell, bSpot, wt)) bSpot = wt;
                const Entity* lA = world_.entity("rm_warden_marshal");
                const Entity* lB = world_.entity("rm_bettany_nailley");
                auto& a = world_.addInstanceNpc(aldId, "Marshal Aldric Frosthem", finCell, aSpot, 1.57,
                                                lA ? Appearance(*lA->appearance) : wardenWolfLook("rm_warden_marshal", true, "male"));
                a.age = lA ? lA->age : 46; a.wardenOrder = true;
                auto& k = world_.addInstanceNpc(kipId, "Kip Brackenpelt", finCell, kSpot, 1.2,
                                                wardenWolfLook("warden_kip_brackenpelt", false, "male"));
                k.age = 15; k.description = "A wiry russet youth wearing a fresh Warden apprentice ribbon by the hearth.";
                auto& b = world_.addInstanceNpc(betId, "Watch Sergeant Bettany Nailley", finCell, bSpot, 2.0,
                                                lB ? Appearance(*lB->appearance) : wardenWolfLook("rm_bettany_nailley", false, "female"));
                b.age = lB ? lB->age : 26;
            }
            const auto* ic = world_.cell(finCell);
            Vec2 pSpot = ic ? Vec2{ic->width * 0.50, ic->height * 0.62} : Vec2{7.0, 12.0};
            Vec2 wt{};
            if (world_.findWalkableNear(finCell, pSpot, wt)) pSpot = wt;
            world_.cancelTravel(playerId);
            world_.teleport(playerId, finCell, pSpot.x, pSpot.y);
            if (auto* p = world_.entity(playerId)) { p->velocity = {}; p->path.clear(); p->facing = -1.5708; }

            const std::string path = wChoice(q, "act4_path", "pups");
            const std::string creed = wChoice(q, "warden_creed");
            const std::string mav = wChoice(q, "opening_maverick");
            const std::string cave = wChoice(q, "act3_sea_cave");
            const std::string pLine = path == "pups"
                ? "/satisfied You shattered the undercroft bolts, pulled every caged pup into the night, and STILL crushed Rook at Northgate. Ridgemere calls you Shield of the Quickened."
                : "/satisfied You laid Rook's treason straight before Prince Alden, saved the Throne without civil war, and broke his guard ring at Northgate. The Houses name you Sword of the Black-and-Silver.";
            const std::string cEcho = creed == "shield"
                ? " You swore your cloak was a shield—and proved it in fire and rain."
                : creed == "blade"
                    ? " You swore the hem was a blade when hesitation ruins lives—and struck clean."
                    : " You listened first and let the truth corner a Royal Paw in his own hall.";
            const std::string mEcho = mav == "interrogate"
                ? " All from one torn carriage chit you stripped off a catcher in the snow."
                : mav == "mercy"
                    ? " Ever since you brought Kip in unchained, this city knew what a real Warden looks like."
                    : mav == "strict"
                        ? " From Kip's Charter escort to Rook's arrest, you held the law straight when everyone else bent."
                        : "";
            const std::string caveEcho = cave == "warned"
                ? " Even the Sump skiffs stayed clear of captives once you warned them off."
                : "";

            TutorialInstance inst;
            inst.origin = "w_4_2_marshal";
            inst.title = "Act IV: The Black-and-Silver Reckoning";
            inst.cellId = finCell;
            inst.returnCell = "warden_outpost_hall";
            inst.returnPos = door.arrival;
            inst.step = 28;
            inst.subPhase = 0;
            inst.totalSteps = 1;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.verrickId = aldId;
            inst.partnerId = kipId;
            inst.alertGuardId = betId;
            tutorialTriggerFade(inst, "in", "THE BLACK-AND-SILVER RECKONING", "Whitefang Warden Outpost", 1200);
            tutorialShowCutscene(
                inst, "w_4_fin_aldric", "Marshal Aldric Frosthem", aldId,
                pLine + cEcho + mEcho + caveEcho,
                {});
            tutorials_[playerId] = std::move(inst);
            updateMovementModes();
            if (auto* c = clientOf(playerId)) sendSnapshot(c);
            return true;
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
    const bool isAlden = wIsAldenNpc(npc, npcId);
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
            if (!wObDone(bq, 0))
            {
                startWardenScene(
                    c, playerId, "w_bridge_gorm_wait", "The First Mandate of the Silver Hem",
                    "Gorm Plankgate", npcId,
                    "/concern Before we pull the shutters, check the fresh night-wagon ruts up at Northgate Bridge & Palisade—I want your nose on that poppy-smoke first.",
                    {},
                    false, npcId);
                return true;
            }
            Door fakeDoor;
            fakeDoor.cellId = "w_ridgemere_0_1";
            fakeDoor.targetCell = "rm_the_sump_infirmary";
            fakeDoor.arrival = {5.5, 8.5};
            if (enterWardenCampaignInstance(playerId, fakeDoor))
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
                "/stern Quickened birth reports across Ridgemere fell to zero this quarter—mathematically impossible in a city that size. /normal Royal Paw Cedric Rook in The Administrative Wing offered his missing-wolf census files. Will you take the Black-and-Silver mandate?",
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
                : "/happy Ah, the Warden Order's envoy from Whitefang! Welcome to The Administrative Wing—examine our parish rolls freely. ";
            const std::string extraOpt = (mav == "interrogate")
                ? "\"Save the tea, Cedric. Why did unbadged catchers in Whitefang Pass carry a silver-stamped Palace carriage chit?\""
                : "\"Zero Quickened births across all of Ridgemere in three months? Somebody is cooking your rolls.\"";
            startWardenScene(
                c, playerId, "w_1_1_cedric", "Act I: The Helpful Bureaucrat",
                npc->name, npcId,
                openLine + "/normal Our ledgers show no registered Quickened births this quarter—though you might check a nasty fire rumor down in Sunfields near The Ditch-Buried Bell Clapper.",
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
                "/surprise Easy—keep that silver hem off my mahogany bar! /anxious My runners left that Bog-Oak Strongbox by the swamp, sure—but the Sump Syndicate NEVER keeps Quickened pups! A masked client in a lavender-scented royal carriage paid double silver for a snatch and took the pup straight out of our paws!",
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
                ? "/satisfied Word from Whitefang says you wear that cloak as a shield—that's the only kind of Warden I'll share night duty with."
                : creed == "shadow"
                    ? "/amused Word says you listen before swinging—good, because half the Palace watchmen are listening too."
                    : "/stern I don't love Upper Accord stepping into Watch business—but missing pups make my fur stand on end.";
            startWardenScene(
                c, playerId, "w_2_1_bettany", "Act II: The Midnight Wagons",
                npc->name, npcId,
                creedNod + " /concern Pull the door shut, Warden—what I'm about to give you isn't in the Watch register.",
                {},
                false, npcId);
            return true;
        }
        if (isCedric && wObDone(q, 2) && !wObDone(q, 3))
        {
            const std::string prevC = wChoice(q, "act1_cedric");
            const std::string cEcho = prevC == "pressed"
                ? "/doubt You accused me of cooking the census rolls once already—now look what your persistence turned up! "
                : "/surprise You came back so quickly—with a Palace Logistics Seal pulled from a poppy-soaked lime cart?! ";
            startWardenScene(
                c, playerId, "w_2_3_cedric", "Act II: The Vanishing Act",
                npc->name, npcId,
                cEcho + "/concern By the Bright One—a rogue noble cabal must be forging my quartermaster stamps and stockpiling sedated captives up at The Highmere Hermitage! Ride there before they bolt!",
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
                ? "/amused Verrick still has splinters under his claws from how you leaned on his bar—and now the mighty silver hem needs a lock-picker!"
                : "/amused Verrick said a Warden who keeps clean deals might come knocking once Cedric Rook bolted the Palace gates.";
            startWardenScene(
                c, playerId, "w_3_1_kestrel", "Act III: The Unlikely Bargain",
                npc->name, npcId,
                vNote + " /normal Rook put bought mercenaries on every Palace stairwell—you won't cross the threshold in daylight.",
                {},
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
        if (isAlden && !wObDone(q, 0))
        {
            const std::string stance = wChoice(q, "opening_stance");
            const std::string stNote = stance == "diplomatic"
                ? "/surprise You're the Warden who walked through our doors by the book—and now you burst into The Antechamber smelling of Sump iron and smoke?! "
                : "/alert Guards—hold your halberds! That's a sworn Warden cloak! ";
            startWardenScene(
                c, playerId, "w_4_1_alden", "Act IV: The Warden's Dilemma (Path B)",
                npc->name, npcId,
                stNote + "/concern Speak quickly! Alarms are ringing from the stairwells and Royal Paw Cedric Rook demands we seal the King's halls against a 'Warden coup'—what proof do you carry?!",
                {"Slam Cedric Rook's Logistics Seal and signed Highmere ambush order onto the council table: \"Rook is caging Quickened pups beneath your floor—grant royal sanction NOW!\"",
                 "\"Wait—I should rescue the captive Quickened pups beneath the Administrative Wing first.\""},
                false, npcId);
            return true;
        }
        // Finale Debrief with Marshal Aldric Frosthem -> 24/7 private Whitefang Finale w/ Aldric + Kip + Bettany!
        if (npcId == "rm_warden_marshal" && wObDone(q, 1) && !wObDone(q, 2))
        {
            Door fakeDoor;
            fakeDoor.cellId = "w_ridgemere_7_0";
            fakeDoor.targetCell = "warden_outpost_hall";
            fakeDoor.arrival = {7.0, 12.0};
            if (enterWardenCampaignInstance(playerId, fakeDoor))
                return true;
        }
    }

    // ------------------------------------------------------------------
    // 3 CHAPTER DUTIES (Available during Acts I-IV AND Post-Completion!)
    // ------------------------------------------------------------------
    const bool eligibleForDuties = (q != nullptr);

    // Chapter Duty 1: The Maverick's Wake (Gorm offers; strict turn-in matching player's adit choice!)
    {
        const std::string sqId = "warden-side-maverick-" + playerId;
        auto* sq = storylines_.find(sqId);
        if (sq && sq->state == "running" && wObDone(sq, 0) && !wObDone(sq, 1))
        {
            const std::string how = wChoice(sq, "maverick_how", "peaceful");
            if (how == "peaceful" && npcId == "rm_warden_marshal")
            {
                startWardenScene(
                    c, playerId, "w_side_mav_turnin", "Chapter Duty: The Maverick's Wake",
                    npc->name, npcId,
                    "/satisfied Good work in the Ochre adit, Warden. Young Bram Ashfoot's paws are still shaking from those fallen mine timbers, but our instructors already have him breathing steady—just like Kip.",
                    {},
                    false, npcId);
                return true;
            }
            if (how == "containment" && isGorm)
            {
                startWardenScene(
                    c, playerId, "w_side_mav_turnin", "Chapter Duty: The Maverick's Wake",
                    "Gorm Plankgate", npcId,
                    "/stern Threat containment dossier logged and sealed, Warden. Local miners won't form a lynch mob now that black-and-silver paws took charge, and Whitefang will send an escort for young Bram by dusk.",
                    {},
                    false, npcId);
                return true;
            }
            if (how == "peaceful" && isGorm)
            {
                startWardenScene(
                    c, playerId, "w_side_mav_wrong", "Chapter Duty: The Maverick's Wake",
                    "Gorm Plankgate", npcId,
                    "/amused You brought young Bram out peacefully under your spare cloak—escort him straight up to Marshal Aldric at Whitefang Outpost so he gets a proper bunk and hearth.",
                    {},
                    false, npcId);
                return true;
            }
            if (how == "containment" && npcId == "rm_warden_marshal")
            {
                startWardenScene(
                    c, playerId, "w_side_mav_wrong", "Chapter Duty: The Maverick's Wake",
                    npc->name, npcId,
                    "/normal You logged young Bram under strict Charter containment—file the signed dossier with Gorm Plankgate at The Sump Infirmary so the coastal Watch keeps clear.",
                    {},
                    false, npcId);
                return true;
            }
        }
        if (!sq && eligibleForDuties && isGorm)
        {
            startWardenScene(
                c, playerId, "w_side_mav_offer", "Chapter Duty: The Maverick's Wake",
                "Gorm Plankgate", npcId,
                "/concern Quiet word from Ochre Canyon, Warden. A terrified young unsworn Quickened wolf lost control inside The Abandoned Copper Adit and brought down the timbering. /stern Track him before angry miners corner him—then bring him peacefully to Aldric or file a strict containment report with me.",
                {"\"Mark Ochre Copper Adit on my map, Gorm. I'll find him.\"",
                 "\"Not right now, Gorm.\""},
                false, npcId);
            return true;
        }
    }

    // Chapter Duty 2: Census Audits (Maren Sunfield 2-beat turn-in!)
    {
        const std::string sqId = "warden-side-census-" + playerId;
        auto* sq = storylines_.find(sqId);
        if (sq && sq->state == "running" && wObDone(sq, 0) && !wObDone(sq, 1) && npcId == "rm_factor_maren_sunfield")
        {
            const bool rookFallen = q && q->state == "completed";
            const std::string extra = rookFallen
                ? "/concern Even after Cedric Rook's arrest, half the Sunfields cottages still bolt their shutters at a black-and-silver cloak. "
                : "/anxious Please, Warden, keep your voice low! Half the Sunfields cottages bolt their shutters at a black-and-silver cloak because they think you're here to drag pups away in chains. ";
            startWardenScene(
                c, playerId, "w_side_cen_maren", "Chapter Duty: Census Audits",
                npc->name, npcId,
                extra + "/doubt What did you find in the old Northgate parish books?",
                {"\"Nothing to fear, Maren. Our census protects Quickened pups from unlicensed catchers—let's update your village roll calmly over tea.\"",
                 "\"Concord law requires accurate bloodline rolls, Maren. Give me the honest names and my cloak stays off your lanes.\""},
                false, npcId);
            return true;
        }
    }

    // Chapter Duty 3: Chapter Logistics (Marshal Aldric 2-beat turn-in!)
    {
        const std::string sqId = "warden-side-logistics-" + playerId;
        auto* sq = storylines_.find(sqId);
        if (sq && sq->state == "running" && wObDone(sq, 0) && !wObDone(sq, 1) && npcId == "rm_warden_marshal")
        {
            startWardenScene(
                c, playerId, "w_side_log_turnin", "Chapter Duty: Chapter Logistics",
                npc->name, npcId,
                "/happy You fought off ridge frost-poachers AND hauled the Compound alchemical chest out of that avalanche drift—not a single phial cracked!",
                {},
                false, npcId);
            return true;
        }
    }

    // Marshal Aldric offers any unstarted Chapter Duties in a single unified menu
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
                "/normal Whitefang has open Chapter Duties waiting whenever you have paws to spare—outlying bloodline census audits to calm the farms, and a frost-poached supply sled up on the northwest ridge. Which slip will you take?",
                std::move(opts),
                false, npcId);
            return true;
        }
    }

    return false;
}

// ============================================================================
// POI Interaction Hook (Space 1 Brazier & Board, Bridge, Acts I-IV, Duties)
// ============================================================================
bool Game::onWardenCampaignPoi(Connection* c, const std::string& playerId, const std::string& action, const std::string& lmId)
{
    const bool isInspect = (action == "examine_poi" || action == "smell_poi" || action == "search_poi" || action == "listen_poi");
    if (!isInspect)
        return false;

    // 1a. Space 1 Hands-on Iron Frost-Brazier & Tell Stone calibration!
    if (auto it = tutorials_.find(playerId); it != tutorials_.end() && it->second.step == 25 && it->second.subPhase == 32)
    {
        if (lmId == it->second.extraChoices["brazier_id"])
            return onWardenTutorialAction(playerId, "giftwork");
    }

    // 1b. Space 1 Instanced Black-Wax Dispatch Board!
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
                "/normal Every Warden hunt begins with coat, Gift family, and witness rumors—never magical arrows. /alert A trapper just spotted a frightened young unsworn Quickened wolf fleeing two armed strangers down Whitefang Pass—step out the Outpost Gate and cut them off!",
                {});
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
    }

    // Don't interrupt other active cutscenes
    if (tutorials_.count(playerId))
        return false;

    // 2. Bridge Quest Stage 1: Inspect Night-Wagon Ruts at Northgate Bridge & Palisade!
    if (auto* bq = storylines_.find("warden-bridge-" + playerId); bq && bq->state == "running")
    {
        if (lmId == "poi_ridgemere_main_gates" && !wObDone(bq, 0))
        {
            startWardenScene(
                c, playerId, "w_bridge_gates", "The First Mandate of the Silver Hem",
                "", "",
                "Fresh iron-rimmed wheel ruts cut deep beside Northgate's southern curb, dusted with white quicklime and crushed poppy-petals—far too late for honest market carts.",
                {},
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
                "", "",
                "Beneath the overturned bronze bell-clapper, the earth still smells sharp with scorched cedar, blistered iron chain-links, and the ozone snap of a terrified young Quickened wolf fighting back against abductors. Muddy tracks lead east toward The Bog-Oak Strongbox.",
                {},
                true);
            return true;
        }

        // Act I: 1.3a Bog-Oak Strongbox (Syndicate drop)
        if (act == 1 && lmId == "poi_se_fen_cache" && wObDone(q, 1) && !wObDone(q, 2))
        {
            startWardenScene(
                c, playerId, "w_1_3_swamp", "Act I: The False Trail",
                "", "",
                "Prying open the mire-stained strongbox reveals a Sump Syndicate tally-slate stamped with Knucklebones chalk—and a broken brass vial smelling of the same poppy-sedative from Whitefang Pass! Verrick Coalwhisker at The Knucklebones owes answers.",
                {},
                true);
            return true;
        }

        // Act II: 2.1b Bleached Caravan Ribs (midnight wheel-ruts)
        if (act == 2 && lmId == "poi_ochre_caravan_ribs" && wObDone(q, 0) && !wObDone(q, 1))
        {
            startWardenScene(
                c, playerId, "w_2_1_road", "Act II: The Midnight Wagons",
                "", "",
                "Heavy iron-rimmed wagon ruts cut deep into the southern clay—fresher than dawn, dusted with white quicklime and faint poppy-smoke. The tracks veer west along the trade road toward The Overturned Lime Cart.",
                {},
                true);
            return true;
        }

        // Act II: 2.2 Overturned Lime Cart (Palace Logistics Seal!)
        if (act == 2 && lmId == "poi_lime_cart" && wObDone(q, 1) && !wObDone(q, 2))
        {
            startWardenScene(
                c, playerId, "w_2_2_sedative", "Act II: The Scent of Sedative",
                "", "",
                "Beneath split pine crates reeking of sweet poppy-sedative, tiny clawed scratch-marks score the slats where small sedated paws tried to dig free. Wedged under the cracked axle gleams a heavy brass Palace Logistics Seal—stamped by the Royal Paw's own quartermaster office!",
                {},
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
            tutorialTriggerSound(inst, "chainRattle", true, 18.0, 9.5);
            tutorialShowCutscene(
                inst, "w_2_3_ambush", "Watch Sergeant Bettany Nailley", bettanyId,
                "/alert Down—LAMP OIL! Heavy crossbows on the ridge! /anger Rook pulled every Watch patrol off Highmere Road an hour ago—Cedric Rook himself sent you into a kill-box! Back to back, Warden!",
                {});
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
                "/amused Outside wharf muscle trying to claim Syndicate piers while Rook keeps the Watch busy. /stern Clear them out with me, Warden—that's one-third of your Palace blueprints earned!",
                {});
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
                "", "",
                "Tucked inside the brass rim beneath the bell-post sits a leather-bound magistrate's blackmail ledger—names, payoffs, and dockside bribes inked cleanly. What do you do before dropping it for Kestrel?",
                {"Drop the intact ledger straight for Kestrel's runners—keep the bargain clean.",
                 "Memorize the worst magistrate names for Sergeant Bettany Nailley before dropping the book."},
                true);
            return true;
        }

        // Act III: 3.2 Price III — Smugglers' Sea-Cave (Look the other way)
        if (act == 3 && lmId == "poi_sea_cave_cove" && wObDone(q, 0) && !wObDone(q, 4))
        {
            startWardenScene(
                c, playerId, "w_3_2_contraband", "Act III: Price III — The Smugglers' Sea-Cave",
                "", "",
                "Two muffled Syndicate skiffs glide silently out of the sea-cave mouth beneath coastal fog, lanterns shuttered. A lookout dips his hooded lamp twice toward your silver-hemmed cloak on the bluff.",
                {"Give a sharp warning nod: \"No captives, no poppy-smoke—just cargo. Pay your debt and vanish.\"",
                 "Keep your cloak silent in the sea-mist and let the skiffs slip past untouched."},
                true);
            return true;
        }

        // Act III: 3.3 Beneath the Throne — Search Palace Undercroft Grate (2 crisp beats + bellToll!)
        if (act == 3 && lmId == "poi_palace_undercroft_grate" && wObDone(q, 2) && wObDone(q, 3) && wObDone(q, 4) && !wObDone(q, 5))
        {
            startWardenScene(
                c, playerId, "w_3_3_undercroft", "Act III: Beneath the Throne",
                "", "",
                "Using Kestrel's blueprint key, you lift the rim latch behind the archive cabinets. Sweet poppy-smoke, cold stone, and frightened young whimpers rise straight through the bronze bars—over a dozen Quickened pups caged below the floor!",
                {},
                true);
            return true;
        }

        // Act IV: 4.1 Path A — Rescue the Pups First (Palace Undercroft Grate)!
        if (act == 4 && lmId == "poi_palace_undercroft_grate" && !wObDone(q, 0))
        {
            startWardenScene(
                c, playerId, "w_4_1_pups", "Act IV: The Warden's Dilemma (Path A)",
                "", "",
                "Alarm bells thunder above, yet frightened young cries rise right beneath your paws. You can shatter the undercroft bolts now and pull every captive pup out through Kestrel's tunnel—OR sprint west to The Antechamber to warn Prince Alden first.",
                {"Path A — Shield of the Quickened: Shatter the holding locks and rescue the captive Quickened pups first!",
                 "Wait—sprint to Prince Alden in The Antechamber instead (Path B)."},
                true);
            return true;
        }

        // Act IV: 4.2a The Battle of the Palace (Unique Northgate Palisade Map + Mechanical Payoffs!)
        if (act == 4 && lmId == "poi_ridgemere_main_gates" && wObDone(q, 0) && !wObDone(q, 1))
        {
            const auto* party = parties_.of(playerId);
            const std::string gKey = party ? party->id : playerId;
            const std::string btCell = "inst_warden_palace_battle_" + gKey;
            if (!world_.cell(btCell))
            {
                world_.createInstanceCell(
                    btCell, "Northgate Bridge & Palisade — Battle of the Palace", buildNorthgatePalisadeMap(),
                    true, Weather::Rain, 1.2, 0.85,
                    "Storm rain hammers Northgate's twin stone gatehouse bastions as blue alchemical fire flares between the bridge arches.");
            }

            const std::string path = wChoice(q, "act4_path", "pups");
            const bool bettanyCopy = wChoice(q, "act3_ledger") == "bettany_copy";
            const std::string bettanyId = "inst_warden_final_bettany_" + gKey;
            const std::string aldricId = "inst_warden_final_aldric_" + gKey;
            const std::string royalId = "inst_warden_final_royal_" + gKey;
            const std::string rookId = "inst_warden_final_rook_" + gKey;
            const std::string f1Id = "inst_warden_final_fire1_" + gKey;
            const std::string f2Id = "inst_warden_final_fire2_" + gKey;

            const Entity* liveBet = world_.entity("rm_bettany_nailley");
            const Entity* liveAld = world_.entity("rm_warden_marshal");
            const Entity* liveRook = world_.entity("rmx_cedric_rook");

            Vec2 pSpot{19.0, 15.5}, bSpot{16.8, 15.2}, aSpot{21.2, 15.2}, roySpot{19.0, 17.0};
            Vec2 rSpot{19.0, 11.2}, g1Spot{16.5, 11.6}, g2Spot{21.5, 11.6}, wt{};
            if (world_.findWalkableNear(btCell, pSpot, wt)) pSpot = wt;
            if (world_.findWalkableNear(btCell, bSpot, wt)) bSpot = wt;
            if (world_.findWalkableNear(btCell, aSpot, wt)) aSpot = wt;
            if (world_.findWalkableNear(btCell, roySpot, wt)) roySpot = wt;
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
            // Path B Mechanical Payoff: Prince Alden's Royal Guard Captain joins the Northgate charge (4v3)!
            if (path == "king" && !world_.entity(royalId))
            {
                auto& rg = world_.addInstanceNpc(royalId, "Royal Guard Captain", btCell, roySpot, -1.57,
                                                 wardenWolfLook("palace_royal_capt", false, "male"));
                rg.age = 37;
                rg.strength = 52;
                rg.fightingSkill = 52;
                rg.leaderId = playerId;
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
                    // Act 3.2 Price II Payoff: Bettany's Watch tip pre-weakens the Iron-Net Guard!
                    g.hurt = (i == 1 && bettanyCopy) ? 58.0 : 36.0;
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

            const std::string rookTaunt = path == "pups"
                ? "/anger You broke my undercroft cages and turned those pups loose into the city?! /cruel Ridgemere would have bowed to a trained Quickened guard—burn every silver-hemmed traitor where they stand!"
                : "/anger You ran to Prince Alden with my seals—and brought Royal Guards to my own gate?! /cruel Too late! Light the alchemical fire-pots and hold the bridge!";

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
            if (path == "king")
                inst.alertGuardId = royalId;
            inst.guardIds = {rookId, f1Id, f2Id};
            tutorialTriggerFade(inst, "in", "THE BATTLE OF THE PALACE", "Northgate Bridge & Palisade", 1200);
            tutorialTriggerSound(inst, "bellToll", true, 19.0, 9.0);
            tutorialShowCutscene(
                inst, "w_4_2_open", "Royal Paw Cedric Rook", rookId,
                rookTaunt,
                {});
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
            // Spawn live terrified Quickened youth Bram Ashfoot so this is a real NPC scene!
            auto* pl = world_.entity(playerId);
            const std::string bramId = "inst_warden_bram_" + playerId;
            if (pl && !world_.entity(bramId))
            {
                Vec2 bSpot{pl->position.x + 1.8, pl->position.y - 0.6}, wt{};
                if (world_.findWalkableNear(pl->cellId, bSpot, wt)) bSpot = wt;
                auto& br = world_.addInstanceNpc(bramId, "Bram Ashfoot", pl->cellId, bSpot, 3.14159,
                                                 wardenWolfLook("warden_bram_ashfoot", false, "male"));
                br.age = 16;
                br.description = "A soot-streaked young wolf huddled behind a cracked ore cart, fur bristling with uncontrolled ozone.";
            }
            const auto* cq = storylines_.find(qId);
            const std::string mav = wChoice(cq, "opening_maverick");
            const std::string opt0 = mav == "mercy"
                ? "Lower your stance just like you did for Kip: drape your spare cloak over Bram and escort him peacefully to Aldric."
                : "Speak calmly, drape your spare cloak over Bram's shoulders, and escort him peacefully to Marshal Aldric.";
            startWardenScene(
                c, playerId, "w_side_mav_adit", "Chapter Duty: The Maverick's Wake",
                "Bram Ashfoot", bramId,
                "/fear Stay back—the beam just snapped when I tried to hold it in! /anxious I was born Quickened and hid it since puphood—please, the canyon miners are outside with picks!",
                {opt0,
                 "Restrain Bram cleanly by Concord statute and file a strict threat-containment report with Gorm Plankgate."},
                false, bramId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
                it->second.guardIds = {bramId};
            return true;
        }
    }

    if (auto* sq2 = storylines_.find("warden-side-census-" + playerId); sq2 && sq2->state == "running")
    {
        if (lmId == "poi_northgate_orchard" && !wObDone(sq2, 0))
        {
            startWardenScene(
                c, playerId, "w_side_cen_orchard", "Chapter Duty: Census Audits",
                "", "",
                "Inside the dry stone apple-house sit decades of neat parish birth registers—steady Quickened bloodlines across the outer farms until every recent page abruptly stopped reaching Whitefang. Speak calmly with Maren Sunfield next.",
                {},
                true);
            return true;
        }
    }

    // SQ3: Chapter Logistics — NOW WITH A LIVE 1v2 FROST-POACHER AMBUSH AT THE AVALANCHE SLED!
    if (auto* sq3 = storylines_.find("warden-side-logistics-" + playerId); sq3 && sq3->state == "running")
    {
        if (lmId == "poi_nw_avalanche_sled" && !wObDone(sq3, 0))
        {
            auto* pl = world_.entity(playerId);
            if (pl)
            {
                const std::string p1Id = "inst_warden_poacher1_" + playerId;
                const std::string p2Id = "inst_warden_poacher2_" + playerId;
                Vec2 s1{pl->position.x + 1.8, pl->position.y - 0.5}, s2{pl->position.x + 1.8, pl->position.y + 1.2}, wt{};
                if (!world_.entity(p1Id))
                {
                    if (world_.findWalkableNear(pl->cellId, s1, wt)) s1 = wt;
                    auto& g = world_.addInstanceNpc(p1Id, "Whitefang Frost-Poacher", pl->cellId, s1, 3.14159,
                                                    wardenWolfLook(p1Id, false, "male"));
                    g.age = 33; g.hurt = 62.0; g.strength = 22; g.fightingSkill = 18; g.stamina = 42.0;
                }
                if (!world_.entity(p2Id))
                {
                    if (world_.findWalkableNear(pl->cellId, s2, wt)) s2 = wt;
                    auto& g = world_.addInstanceNpc(p2Id, "Ridge Scavenger", pl->cellId, s2, 3.14159,
                                                    wardenWolfLook(p2Id, false, "female"));
                    g.age = 28; g.hurt = 68.0; g.strength = 20; g.fightingSkill = 16; g.stamina = 38.0;
                }
                startWardenScene(
                    c, playerId, "w_side_log_sled", "Chapter Duty: Chapter Logistics",
                    "Whitefang Frost-Poacher", p1Id,
                    "/anger Back off the snowdrift, black-cloak! That ironbound alchemical chest is salvage under mountain law—we pry it open, you walk away!",
                    {},
                    false, p1Id);
                if (auto it = tutorials_.find(playerId); it != tutorials_.end())
                {
                    it->second.subPhase = 1;
                    it->second.guardIds = {p1Id, p2Id};
                    tutorialTriggerSound(it->second, "doorRattle", true, s1.x, s1.y);
                }
                return true;
            }
        }
    }

    // Examining live poi_warden_dispatch_board once Act I has started offers any unstarted Chapter Duties in one menu!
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
                "", "",
                "Pinned beside the live Maverick dossiers sit open Chapter Duty slips from Whitefang Outpost: outlying bloodline census audits to calm the farms, and a frost-poached courier sled holding Compound alchemical supplies. Which duty will you claim?",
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

    const double nowT = world_.time();
    const auto closeScene = [&](bool keepNpcs = false) {
        const auto gids = inst.guardIds;
        const std::string pid2 = inst.partnerId;
        const std::string vid2 = inst.verrickId;
        const std::string aid2 = inst.alertGuardId;
        const std::string oldCell = inst.cellId;
        const std::string retCell = inst.returnCell;
        const Vec2 retPos = inst.returnPos;
        tutorials_.erase(playerId);
        if (!keepNpcs && oldCell.rfind("inst_warden_", 0) != 0)
        {
            for (const auto& g : gids)
                if (g.rfind("inst_warden_", 0) == 0)
                    world_.removeInstanceNpc(g);
        }
        if (!keepNpcs && oldCell.rfind("inst_warden_", 0) == 0 && !retCell.empty() && retCell != oldCell)
        {
            Vec2 land = retPos, wt{};
            if (world_.findWalkableNear(retCell, land, wt)) land = wt;
            world_.teleport(playerId, retCell, land.x, land.y);
            bool anyLeft = false;
            for (const Entity* e : world_.entitiesIn(oldCell))
                if (e && !e->npc) { anyLeft = true; break; }
            if (!anyLeft)
            {
                for (const std::string& nid : {pid2, vid2, aid2})
                    if (nid.rfind("inst_warden_", 0) == 0)
                    {
                        parties_.releaseCompanion(nid);
                        world_.removeInstanceNpc(nid);
                    }
                for (const auto& g : gids)
                    if (g.rfind("inst_warden_", 0) == 0)
                        world_.removeInstanceNpc(g);
                world_.removeInstanceCell(oldCell);
            }
        }
        updateMovementModes();
        if (c) sendSnapshot(c);
    };

    // Bridge Stage 1: Northgate Wagon Ruts (2 crisp beats!)
    if (origin == "w_bridge_gates")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_bridge_gates_1", "", "",
                "Crushed beneath the stone lip glints a smear of palace lavender wax—the same perfume Tamsin smelled in Whitefang Pass. The wheel ruts turn south toward the Sump; report to Gorm Plankgate inside The Sump Infirmary.",
                {}, true);
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* bq = storylines_.find("warden-bridge-" + playerId))
        {
            wMarkObDone(*bq, 0, playerId, now());
            if (!bq->steps.empty())
                bq->steps[0].marker = wardenCellMarker("rm_the_sump_infirmary", "Report to Gorm Plankgate (The Sump Infirmary, Ridgemere)", 16.0);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        if (c) system(c, "Journal updated: Night-wagon trail logged! Enter The Sump Infirmary to meet Gorm Plankgate.");
        return true;
    }

    if (origin == "w_bridge_gorm_wait" || origin == "w_side_mav_wrong")
    {
        closeScene();
        return true;
    }

    // Bridge Stage 2: Private Sump Infirmary debrief + Palace Spy 2v2 Ambush alongside Gorm Plankgate!
    if (origin == "w_bridge_gorm")
    {
        if (inst.subPhase == 1)
        {
            inst.subPhase = 15;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_bridge_gorm_1", "Gorm Plankgate", inst.partnerId,
                "/stern Ridgemere's Quickened birth tally fell to zero this quarter, and those Northgate wagon ruts prove they're hauling captives right under the city's nose. /doubt Who do you smell behind this—Palace officials or Sump smugglers?",
                {"\"Palace lavender doesn't grow in the Sump—somebody with a royal seal is paying for those wagons.\"",
                 "\"Sump muscle did the lifting, and somebody upstairs bought the silence. I'll shake both ends.\""});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 15)
        {
            if (auto* bq = storylines_.find("warden-bridge-" + playerId))
            {
                wSetChoice(*bq, "bridge_read", index == 0 ? "palace" : "sump");
                storylines_.touch();
            }
            // Sudden alley shutter slam + Palace Spy & Sump Cutthroat ambush!
            auto* pl = world_.entity(playerId);
            Vec2 base = pl ? pl->position : Vec2{6.0, 8.0};
            const std::string s1Id = "inst_warden_brspy1_" + playerId;
            const std::string s2Id = "inst_warden_brspy2_" + playerId;
            Vec2 g1{base.x - 1.5, base.y - 1.4}, g2{base.x + 1.5, base.y - 1.4}, wt{};
            if (!world_.entity(s1Id))
            {
                if (world_.findWalkableNear(inst.cellId, g1, wt)) g1 = wt;
                auto& f = world_.addInstanceNpc(s1Id, "Palace Spy-Runner", inst.cellId, g1, 1.57,
                                                wardenWolfLook(s1Id, false, "male"));
                f.age = 31; f.hurt = 35.0; f.strength = 30; f.fightingSkill = 26;
            }
            if (!world_.entity(s2Id))
            {
                if (world_.findWalkableNear(inst.cellId, g2, wt)) g2 = wt;
                auto& f = world_.addInstanceNpc(s2Id, "Sump Cutthroat", inst.cellId, g2, 1.57,
                                                wardenWolfLook(s2Id, false, "female"));
                f.age = 27; f.hurt = 40.0; f.strength = 28; f.fightingSkill = 24;
            }
            inst.guardIds = {s1Id, s2Id};
            inst.subPhase = 18;
            inst.phaseAt = nowT;
            tutorialTriggerSound(inst, "doorKnock", true, g1.x, g1.y);
            tutorialShowCutscene(
                inst, "w_bridge_ambush", "Palace Spy-Runner", s1Id,
                "/anger Shut that infirmary shutter—the silver hem followed the ruts straight here! /cruel Leave neither of them breathing!",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 18)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 2; // Combat watcher in wardenCampaignTick!
            inst.phaseAt = nowT;
            if (auto* pl = world_.entity(playerId))
                wEnsureBattleReady(world_, *pl, playerId);
            if (auto* gm = world_.entity(inst.partnerId))
                gm->leaderId = playerId;
            std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
            if (!res.ok)
            {
                for (const auto& gid : inst.guardIds)
                    if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            if (index == 1)
            {
                closeScene();
                if (c) system(c, "Gorm nods quietly. Re-enter The Sump Infirmary whenever you're ready to accept your Ridgemere mandate.");
                return true;
            }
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
        if (inst.subPhase == 0)
        {
            if (auto* q = storylines_.find("warden-campaign-" + playerId))
                wSetChoice(*q, "act1_cedric", index == 0 ? "pressed" : "polite");
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const std::string reply = index == 0
                ? "/doubt Strong words beneath a Royal Paw's ceiling, Warden. /amused Take your silver nose out to Sunfields and smell The Ditch-Buried Bell Clapper—you'll find Sump smugglers, not Palace ink."
                : "/satisfied A civil Envoy—how refreshing! /normal Start at The Ditch-Buried Bell Clapper in Sunfields; rough Sump smugglers have been prowling those farms after dark.";
            tutorialShowCutscene(
                inst, "w_1_1_cedric_1", "Cedric Rook", inst.partnerId,
                reply,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wMarkObDone(*q, 0, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        if (c) system(c, "Journal updated: Head out to Sunfields and inspect The Ditch-Buried Bell Clapper.");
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
        if (inst.subPhase == 0)
        {
            if (auto* q = storylines_.find("warden-campaign-" + playerId))
                wSetChoice(*q, "act1_verrick", index == 0 ? "threatened" : "bargained");
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const std::string reply = index == 0
                ? "/fear Alright, alright—claws off the oak! /anxious Masked driver, lavender wax, rolled straight south past the Watch gates while someone upstairs ordered the patrols deaf. Go ask Sergeant Bettany Nailley!"
                : "/satisfied Smart Warden—clean deal, clean ears. /normal That masked carriage left tracks down the southern trade road past nightfall; Watch Sergeant Bettany Nailley's patrols were ordered to look away.";
            tutorialShowCutscene(
                inst, "w_1_3_verrick_1", "Verrick Coalwhisker", inst.partnerId,
                reply,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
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
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_2_1_bettany_1", "Watch Sergeant Bettany Nailley", inst.partnerId,
                "/stern Three nights running, closed lime-wagons rolled out past The Bleached Caravan Ribs on the southern road—no toll stamp, and orders from above telling my constables to look away. /normal Check those wheel-ruts first, then trace the lime scent west.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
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
        if (inst.subPhase == 0)
        {
            if (auto* q = storylines_.find("warden-campaign-" + playerId))
                wSetChoice(*q, "act2_cedric", index == 0 ? "skeptical" : "direct");
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const std::string reply = index == 0
                ? "/amused Doubt me all you like once you've rescued the captives, Warden. /stern Ride north to Highmere Hermitage tonight—my own quartermaster seals are at stake!"
                : "/satisfied That's the decisiveness Ridgemere needs! /normal Take the ridge road straight to Highmere Hermitage before those forgers slip across the border.";
            tutorialShowCutscene(
                inst, "w_2_3_cedric_1", "Cedric Rook", inst.partnerId,
                reply,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wMarkObDone(*q, 3, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_2_3_killbox")
    {
        if (inst.subPhase == 1)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            if (auto* pl = world_.entity(playerId))
                wEnsureBattleReady(world_, *pl, playerId);
            if (!inst.guardIds.empty())
            {
                std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
                const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
                if (!res.ok)
                {
                    for (const auto& gid : inst.guardIds)
                        if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
                }
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            // Post-battle Beat 2: Bettany reacts to act2_cedric and points to Kestrel!
            const auto* q = storylines_.find("warden-campaign-" + playerId);
            const bool wasSkep = q && wChoice(q, "act2_cedric") == "skeptical";
            const std::string betLine = wasSkep
                ? "/satisfied You smelled Rook's lie across his own desk—good thing I shadowed you up here! /stern He just bolted every Palace gate with bought mercenaries. Swallow Warden pride and talk to Kestrel Cinderpaw at The Knucklebones—she knows the sewer ways under his floor."
                : "/concern He played us both straight into an oil-slicked ridge—thank the Bright One we walked out! /stern Rook just bolted every Palace gate with bought mercenaries. Meet Kestrel Cinderpaw at The Knucklebones; she holds the only back door under his floor.";
            inst.subPhase = 35;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_2_3_post_bet", "Watch Sergeant Bettany Nailley", inst.partnerId,
                betLine,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 35)
        {
            if (auto* q = storylines_.find("warden-campaign-" + playerId))
            {
                wMarkObDone(*q, 5, playerId, now());
                storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            }
            awardWardenReward(c, playerId, 10, "Survived the Royal Paw's kill-box and unmasked him.", 35);
            recordDeed("award", {playerId}, {}, inst.returnCell, "story",
                       "survived an anti-Warden siege-crossbow ambush at Highmere and exposed Royal Paw Cedric Rook",
                       fame::weightOf("notable"));
            closeScene();
            startWardenCampaignAct(c, playerId, 3, true);
            return true;
        }
        return true;
    }

    // Act III Replies
    if (origin == "w_3_1_kestrel")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_3_1_kestrel_1", "Kestrel Cinderpaw", inst.partnerId,
                "/satisfied I hold pre-fire sewer blueprints straight under The Administrative Wing's bronze floor-grate. /normal My price is three jobs: flush rival enforcers at The Sump Cellar Pits, lift a magistrate's blackmail ledger at Heights Bell-Step, and look away at The Smugglers' Sea-Cave.",
                {"\"Three jobs for the Palace undercroft keys. Deal—double-cross me at your peril, Kestrel.\"",
                 "\"Hold on—I need a moment before making a deal with the Syndicate.\""});
            if (c) sendSnapshot(c);
            return true;
        }
        if (index == 1)
        {
            closeScene();
            return true;
        }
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
        if (inst.subPhase == 1)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            if (auto* pl = world_.entity(playerId))
                wEnsureBattleReady(world_, *pl, playerId);
            if (!inst.guardIds.empty())
            {
                std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
                const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
                if (!res.ok)
                {
                    for (const auto& gid : inst.guardIds)
                        if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
                }
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            if (auto* q = storylines_.find("warden-campaign-" + playerId))
            {
                wMarkObDone(*q, 2, playerId, now());
                refreshWardenCampaignMarker(*q);
                storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            }
            closeScene();
            if (c) system(c, "PRICE I PAID: Next, lift the blackmail ledger at Heights Bell-Step and handle The Smugglers' Sea-Cave.");
            return true;
        }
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
        if (c && index == 1)
            system(c, "You quietly memorize the corrupt magistrates' names for Sergeant Bettany Nailley before dropping the ledger for Kestrel.");
        return true;
    }
    if (origin == "w_3_2_contraband")
    {
        if (inst.subPhase == 0)
        {
            if (auto* q = storylines_.find("warden-campaign-" + playerId))
                wSetChoice(*q, "act3_sea_cave", index == 0 ? "warned" : "silent");
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_3_2_contraband_1", "", "",
                index == 0
                    ? "The lookout flashes his shuttered lantern three quick times in acknowledgment—word heard, cargo only—and the skiffs vanish into the white sea-fog. All three Syndicate prices are paid."
                    : "The muffled oars dip once in silent gratitude as the skiffs slip beyond the headland. All three Syndicate prices are paid; head to The Palace Undercroft Grate.",
                {}, true);
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wMarkObDone(*q, 4, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "w_3_3_undercroft")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            if (const auto* pl = world_.entity(playerId))
                tutorialTriggerSound(inst, "bellToll", true, pl->position.x, pl->position.y);
            tutorialShowCutscene(
                inst, "w_3_3_undercroft_1", "", "",
                "Suddenly bronze alarm bells shatter the Palace quiet overhead! Heavy paws thunder toward the royal chambers—you must choose whether to smash these locks first for the pups OR sprint to warn Prince Alden in The Antechamber!",
                {}, true);
            if (c) sendSnapshot(c);
            return true;
        }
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
        if (inst.subPhase == 0)
        {
            if (index == 1)
            {
                if (auto* q = storylines_.find("warden-campaign-" + playerId); q && !q->steps.empty())
                {
                    q->steps[0].marker = wardenCellMarker("r2_the_antechamber", "4.1 Path B: Warn Prince Alden Harrowgate (The Antechamber)", 16.0);
                    storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
                }
                closeScene();
                if (c) system(c, "You step away from the grate—head west into The Antechamber to warn Prince Alden Harrowgate (Path B).");
                return true;
            }
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            if (const auto* pl = world_.entity(playerId))
                tutorialTriggerSound(inst, "stoneSlide", true, pl->position.x, pl->position.y);
            tutorialShowCutscene(
                inst, "w_4_1_pups_1", "", "",
                "Iron bolts snap wide under your Quickened surge! One by one, wide-eyed Fire, Earth, Water, and Seer pups scramble up into Sergeant Bettany Nailley's waiting tunnel escort—free of Rook's poppy cages. Now sprint to Northgate Bridge before Rook seals the city!",
                {}, true);
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wSetChoice(*q, "act4_path", "pups");
            wMarkObDone(*q, 0, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        // Standing parity with Path B (+8 warden_order)!
        awardWardenReward(c, playerId, 8, "Shattered the Palace undercroft bolts and rescued every captive Quickened pup.", 0,
                          "", "", "", "Shield of the Quickened", "warden_order");
        closeScene();
        if (c) system(c, "PATH A — SHIELD OF THE QUICKENED: Every captive pup is safe! Sprint to Northgate Bridge & Palisade to crush Cedric Rook!");
        return true;
    }
    if (origin == "w_4_1_alden")
    {
        if (inst.subPhase == 0)
        {
            if (index == 1)
            {
                if (auto* q = storylines_.find("warden-campaign-" + playerId); q && !q->steps.empty())
                {
                    q->steps[0].marker = wardenLandmarkMarker("poi_palace_undercroft_grate", "4.1 Path A: Rescue Captive Pups (Palace Undercroft Grate)", 16.0);
                    storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
                }
                closeScene();
                if (c) system(c, "You hold back from The Antechamber—head to The Palace Undercroft Grate to rescue the pups first (Path A).");
                return true;
            }
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialTriggerSound(inst, "stoneSlide", true, 12.0, 8.0);
            tutorialShowCutscene(
                inst, "w_4_1_alden_1", "Prince Alden Harrowgate", inst.partnerId,
                "/anger Cedric Rook's own wax on a Highmere kill-order?! /stern Take this Royal Sanction warrant—my Royal Guard Captain rides with you to Northgate Bridge right now while Watch constables open the undercroft below!",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wSetChoice(*q, "act4_path", "king");
            wMarkObDone(*q, 0, playerId, now());
            refreshWardenCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWardenReward(c, playerId, 8, "Exposed Royal Paw Cedric Rook directly to the Throne.", 0,
                          "", "", "", "Sword of the Black-and-Silver", "council_of_houses");
        closeScene();
        if (c) system(c, "PATH B — SWORD OF THE BLACK-AND-SILVER: Prince Alden signed your warrant and dispatched his Royal Guard Captain! Cut Rook off at Northgate Bridge & Palisade!");
        return true;
    }
    if (origin == "w_4_2_battle")
    {
        if (inst.subPhase == 1)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            if (auto* pl = world_.entity(playerId))
                wEnsureBattleReady(world_, *pl, playerId);
            if (!inst.guardIds.empty())
            {
                std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
                const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
                if (!res.ok)
                {
                    for (const auto& gid : inst.guardIds)
                        if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
                }
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            // Post-battle Beat 2: Sergeant Bettany snaps irons across Rook's forelegs!
            const auto* q = storylines_.find("warden-campaign-" + playerId);
            const bool copy = q && wChoice(q, "act3_ledger") == "bettany_copy";
            const std::string betLine = copy
                ? "/satisfied Irons locked—and those magistrate names you copied at the Bell-Step already broke his bought legal shield! /happy Half his guards laid down their nets before the first volley!"
                : "/satisfied Iron cuffs locked tight across a Royal Paw's forelegs—never thought I'd live to see it! /normal The Palace gates are ours again, Warden.";
            inst.subPhase = 32;
            inst.phaseAt = nowT;
            tutorialTriggerSound(inst, "chainRattle", true, 19.0, 11.2);
            tutorialShowCutscene(
                inst, "w_4_2_post_bet", "Watch Sergeant Bettany Nailley", inst.partnerId,
                betLine,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 32)
        {
            // Post-battle Beat 3: Marshal Aldric summons you up to Whitefang Outpost!
            inst.subPhase = 34;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_4_2_post_ald", "Marshal Aldric Frosthem", inst.verrickId,
                "/happy Clean steel and steadier restraint, Warden. /normal Come back up to Whitefang Outpost Hall—Kip and the whole Chapter are waiting by the hearth to close the Reckoning properly.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 34)
        {
            if (auto* q = storylines_.find("warden-campaign-" + playerId))
            {
                wMarkObDone(*q, 1, playerId, now());
                refreshWardenCampaignMarker(*q);
                storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            }
            closeScene();
            if (c) system(c, "VICTORY AT NORTHGATE: Royal Paw Cedric Rook is in irons! Return to Whitefang Outpost Hall to close the Reckoning.");
            return true;
        }
        return true;
    }
    if (origin == "w_4_2_marshal")
    {
        if (inst.subPhase == 0)
        {
            // Finale Beat 2: Kip Brackenpelt actually speaks by the hearth!
            const auto* q = storylines_.find("warden-campaign-" + playerId);
            const std::string path = wChoice(q, "act4_path", "pups");
            const std::string mav = wChoice(q, "opening_maverick");
            const std::string kipLine = path == "pups"
                ? "/happy Half the pups you pulled out of that undercroft are already asking if they can wear silver-hemmed cloaks like yours! /satisfied Thank you for never leaving us in the dark, Warden."
                : (mav == "mercy"
                       ? "/happy Sergeant Nailley unlocked the undercroft cells an hour ago—every single pup is safe! /satisfied You showed me what a real Warden looks like in the snow, and now the whole city sees it too."
                       : "/happy Every single pup from the Palace undercroft is safe and warm! /normal You kept your oath when a Royal Paw broke his—thank you, Warden.");
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_4_fin_kip", "Kip Brackenpelt", inst.partnerId,
                kipLine,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 1)
        {
            // Finale Beat 3: Bettany & Aldric present the Silver-Hemmed Signet of Whitefang + 100c!
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_4_fin_signet", "Marshal Aldric Frosthem", inst.verrickId,
                "/happy Ridgemere's Quickened birth rolls are honest again, and Sergeant Nailley has the Watch standing steady beside our hem. /satisfied Take this Silver-Hemmed Signet of Whitefang and a hundred copper stipend—the Outpost stands proud tonight.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("warden-campaign-" + playerId))
        {
            wMarkObDone(*q, 2, playerId, now());
            if (!q->steps.empty()) q->steps[0].marker = {};
            q->state = "completed";
            q->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWardenReward(c, playerId, 10, "Ended the Royal Paw's Quickened-pup conspiracy in Ridgemere.", 100,
                          "silver_tail_ring", "warden_signet", "Silver-Hemmed Signet of Whitefang");
        recordDeed("award", {playerId}, {}, world_.entity(playerId) ? world_.entity(playerId)->cellId : "",
                   "story", "broke Royal Paw Cedric Rook's Palace conspiracy and settled the Black-and-Silver Reckoning",
                   fame::weightOf("notable"));
        closeScene();
        if (c)
            system(c, "CAMPAIGN COMPLETE: The Black-and-Silver Reckoning! Ridgemere's Quickened pups are safe, Cedric Rook is in irons, and the Silver-Hemmed Signet of Whitefang + 100 copper are yours.");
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
            s.premise = "Fight off frost-poachers looting an avalanche-buried supply sled and deliver the Compound alchemical chest up to Whitefang Outpost.";
            s.state = "running";
            s.began = now();
            s.lastActivity = s.began;
            s.participants[playerId] = {s.began, -1};
            s.tracking.insert(playerId);
            storylines::Step st;
            st.title = "Chapter Duty: Chapter Logistics";
            st.text = "Drive frost-poachers off The Avalanche Mail-Sled in the northwest Whitefangs, then deliver the alchemical chest to Marshal Aldric Frosthem.";
            st.marker = wardenLandmarkMarker("poi_nw_avalanche_sled", "Recover The Avalanche Mail-Sled (NW Whitefangs)", 18.0);
            storylines::Objective ob0; ob0.kind = "told"; ob0.line = "Drive off frost-poachers and recover the alchemical chest at The Avalanche Mail-Sled.";
            storylines::Objective ob1; ob1.kind = "told"; ob1.line = "Deliver the salvaged alchemical chest to Marshal Aldric Frosthem at Whitefang Outpost.";
            st.objectives.push_back(std::move(ob0));
            st.objectives.push_back(std::move(ob1));
            s.steps.push_back(std::move(st));
            s.choices = json::Value::object();
            storylines_.add(std::move(s));
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
            if (c) system(c, "NEW CHAPTER DUTY: Chapter Logistics — Recover The Avalanche Mail-Sled in the northwest Whitefangs.");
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
            s.premise = "A terrified young unsworn Quickened wolf (Bram Ashfoot) lost control inside The Abandoned Copper Adit in Ochre Canyon. Track him and decide how to bring him in.";
            s.state = "running";
            s.began = now();
            s.lastActivity = s.began;
            s.participants[playerId] = {s.began, -1};
            s.tracking.insert(playerId);
            storylines::Step st;
            st.title = "Chapter Duty: The Maverick's Wake";
            st.text = "Find young Bram Ashfoot at The Abandoned Copper Adit in Ochre Canyon, then escort him peacefully to Marshal Aldric Frosthem OR file a strict containment report with Gorm Plankgate.";
            st.marker = wardenLandmarkMarker("poi_ochre_copper_adit", "Find Bram Ashfoot at The Abandoned Copper Adit (Ochre Canyon)", 18.0);
            storylines::Objective ob0; ob0.kind = "told"; ob0.line = "Confront young Bram Ashfoot at The Abandoned Copper Adit in Ochre Canyon.";
            storylines::Objective ob1; ob1.kind = "told"; ob1.line = "Escort him peacefully to Marshal Aldric OR file a containment report with Gorm Plankgate.";
            st.objectives.push_back(std::move(ob0));
            st.objectives.push_back(std::move(ob1));
            s.steps.push_back(std::move(st));
            s.choices = json::Value::object();
            storylines_.add(std::move(s));
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
            if (c) system(c, "NEW CHAPTER DUTY: The Maverick's Wake — Find Bram Ashfoot at The Abandoned Copper Adit in Ochre Canyon.");
        }
        closeScene();
        return true;
    }
    if (origin == "w_side_mav_adit")
    {
        if (inst.subPhase == 0)
        {
            const std::string how = (index == 0) ? "peaceful" : "containment";
            if (auto* sq = storylines_.find("warden-side-maverick-" + playerId))
                wSetChoice(*sq, "maverick_how", how);
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const std::string bramReact = how == "peaceful"
                ? "/surprise Your own cloak—really? /sad Alright... I'll walk straight up to Whitefang with you. Just keep the canyon miners back."
                : "/anxious I won't fight the iron, Warden—just don't leave me to the pick-mob outside. File your paper with the coastal Eye and get me out of this shaft.";
            tutorialShowCutscene(
                inst, "w_side_mav_adit_1", "Bram Ashfoot", inst.partnerId,
                bramReact,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* sq = storylines_.find("warden-side-maverick-" + playerId))
        {
            const std::string how = wChoice(sq, "maverick_how", "peaceful");
            wMarkObDone(*sq, 0, playerId, now());
            if (!sq->steps.empty())
            {
                sq->steps[0].marker = (how == "peaceful")
                    ? wardenNpcMarker("rm_warden_marshal", "Escort Bram Ashfoot to Marshal Aldric Frosthem (Whitefang)", 16.0)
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
        awardWardenReward(c, playerId, 6, "Handled the Ochre Canyon Maverick incident.", 35,
                          "", "", "", "Voice of the Silver Hem");
        closeScene();
        if (c) system(c, "CHAPTER DUTY COMPLETE: The Maverick's Wake! Earned title 'Voice of the Silver Hem', +6 standing, and +35 copper.");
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
        if (inst.subPhase == 0)
        {
            const std::string tone = (index == 0) ? "reassuring" : "formal";
            if (auto* sq = storylines_.find("warden-side-census-" + playerId))
                wSetChoice(*sq, "census_tone", tone);
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const std::string mReply = tone == "reassuring"
                ? "/happy Over tea, then! /satisfied Half the mothers on this lane will sleep easier knowing the silver hem hunts catchers, not farm pups—here are the true parish pages, unhidden."
                : "/concern Formal as an Upper Accord notary—very well. /normal Take the complete orchard roll, Warden, and keep your word about leaving our lanes quiet.";
            tutorialShowCutscene(
                inst, "w_side_cen_maren_1", "Maren Sunfield", inst.partnerId,
                mReply,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* sq = storylines_.find("warden-side-census-" + playerId))
        {
            wMarkObDone(*sq, 1, playerId, now());
            if (!sq->steps.empty()) sq->steps[0].marker = {};
            sq->state = "completed";
            sq->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWardenReward(c, playerId, 5, "Completed outlying Quickened bloodline census audits.", 30,
                          "", "", "", "Keeper of the True Roll");
        closeScene();
        if (c) system(c, "CHAPTER DUTY COMPLETE: Census Audits! Earned title 'Keeper of the True Roll', +5 standing, and +30 copper.");
        return true;
    }

    if (origin == "w_side_log_sled")
    {
        if (inst.subPhase == 1)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            if (auto* pl = world_.entity(playerId))
                wEnsureBattleReady(world_, *pl, playerId);
            std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
            if (!res.ok)
            {
                for (const auto& gid : inst.guardIds)
                    if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            if (auto* sq = storylines_.find("warden-side-logistics-" + playerId))
            {
                wMarkObDone(*sq, 0, playerId, now());
                if (!sq->steps.empty())
                    sq->steps[0].marker = wardenNpcMarker("rm_warden_marshal", "Deliver alchemical chest to Marshal Aldric Frosthem (Whitefang)", 16.0);
                storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            }
            closeScene();
            if (c) system(c, "Journal updated: Frost-poachers routed and Compound alchemical chest recovered! Deliver it to Marshal Aldric Frosthem.");
            return true;
        }
        return true;
    }
    if (origin == "w_side_log_turnin")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "w_side_log_turnin_1", "Marshal Aldric Frosthem", inst.partnerId,
                "/satisfied Those winter tinctures and Compound codices will keep Whitefang running through the deep freeze. Take forty-five copper and wear the ridge title proudly, Frost-Runner.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* sq = storylines_.find("warden-side-logistics-" + playerId))
        {
            wMarkObDone(*sq, 1, playerId, now());
            if (!sq->steps.empty()) sq->steps[0].marker = {};
            sq->state = "completed";
            sq->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWardenReward(c, playerId, 5, "Delivered critical alchemical supplies up to Whitefang Outpost.", 45,
                          "", "", "", "Frost-Runner of Whitefang");
        closeScene();
        if (c) system(c, "CHAPTER DUTY COMPLETE: Chapter Logistics! Earned title 'Frost-Runner of Whitefang', +5 standing, and +45 copper.");
        return true;
    }

    return false;
}

// ============================================================================
// Private Campaign Battle Resolution, Choreography & Instance Cleanup (step == 28)
// ============================================================================
void Game::wardenCampaignTick(double real)
{
    // 1. Always sweep empty private Warden instances FIRST (prevents any instance cell memory leak!)
    std::vector<std::string> emptyInst;
    for (const auto& [cid, cell] : world_.cells())
    {
        if (cid.rfind("inst_warden_office_", 0) != 0 &&
            cid.rfind("inst_warden_bridge_", 0) != 0 &&
            cid.rfind("inst_warden_finale_", 0) != 0 &&
            cid.rfind("inst_warden_highmere_", 0) != 0 &&
            cid.rfind("inst_warden_wharf_", 0) != 0 &&
            cid.rfind("inst_warden_palace_battle_", 0) != 0)
            continue;
        bool occ = false;
        for (const Entity* e : world_.entitiesIn(cid))
            if (e && !e->npc) { occ = true; break; }
        if (!occ)
            emptyInst.push_back(cid);
    }
    for (const auto& cid : emptyInst)
        world_.removeInstanceCell(cid);

    const double nowT = world_.time();
    std::vector<std::string> pids;
    for (const auto& [pid, inst] : tutorials_)
        if (inst.step == 28 && (inst.subPhase == 0 || inst.subPhase == 2))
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
            const auto gids = inst.guardIds;
            const std::string oldCell = inst.cellId;
            tutorials_.erase(pid);
            if (oldCell.rfind("inst_warden_", 0) != 0)
                for (const auto& g : gids)
                    if (g.rfind("inst_warden_", 0) == 0)
                        world_.removeInstanceNpc(g);
            continue;
        }

        // Bridge Stage 2: Gorm Plankgate physically walks up to greet you inside The Sump Infirmary!
        if (inst.origin == "w_bridge_gorm" && inst.subPhase == 0)
        {
            if (auto* gm = world_.entity(inst.partnerId))
            {
                Vec2 goal{player->position.x + 1.4, player->position.y - 1.4};
                wStepToward(*gm, goal, 2.2, real);
                player->facing = std::atan2(gm->position.y - player->position.y, gm->position.x - player->position.x);
            }
            if (nowT - inst.phaseAt >= 1.3)
            {
                if (auto* gm = world_.entity(inst.partnerId))
                {
                    gm->velocity = {};
                    gm->facing = std::atan2(player->position.y - gm->position.y, player->position.x - gm->position.x);
                }
                const auto* bq = storylines_.find("warden-bridge-" + pid);
                const std::string creed = wChoice(bq, "warden_creed");
                const std::string mav = wChoice(bq, "opening_maverick");
                const std::string stance = wChoice(bq, "opening_stance");
                const std::string note1 = mav == "interrogate"
                    ? "/amused Word travels fast—Aldric sent word about that royal carriage chit you stripped off the pass catchers. "
                    : mav == "mercy"
                        ? "/satisfied Word reached the Sump before you did—bringing Kip up to Whitefang unchained took heart. "
                        : mav == "strict"
                            ? "/stern Clean Charter work up in the snow pass, Warden. "
                            : "/normal Word from Whitefang travels fast, Warden. ";
                const std::string note2 = stance == "suspicious"
                    ? "/doubt You're right not to trust Palace lavender."
                    : stance == "unilateral"
                        ? "/concern Keep your claws sheathed inside these walls until we hold signed ink."
                        : creed == "shadow"
                            ? "/satisfied Ears first—good instincts for Ridgemere."
                            : "/normal Pull the latch behind you—we aren't alone in this alley.";
                inst.subPhase = 1;
                inst.phaseAt = nowT;
                tutorialShowCutscene(
                    inst, "w_bridge_gorm_0", "Gorm Plankgate", inst.partnerId,
                    note1 + note2,
                    {});
                if (conn) sendSnapshot(conn);
            }
            continue;
        }

        if (inst.subPhase != 2)
            continue;
        if (world_.inBattle(pid) || nowT - inst.phaseAt < 0.9)
            continue;

        const bool allDown = wAllFoesDown(world_, inst.guardIds, inst.cellId);
        const bool playerLost = !allDown && (player->downedLeft > 0.0 || player->hurt >= 99.0);
        if (playerLost)
        {
            // Clean scripted retry with zero soft-lock!
            wEnsureBattleReady(world_, *player, pid);
            player->downedLeft = 0.0;
            wRepositionFoesNear(world_, *player, inst.guardIds);
            for (const std::string& allyId : {inst.partnerId, inst.verrickId, inst.alertGuardId})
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
                    g->hurt = std::max(g->hurt, 68.0);
                    g->downedLeft = 0.0;
                    g->stamina = 34.0;
                }
            inst.phaseAt = nowT;
            if (conn)
                system(conn, "You catch your breath behind cover—mana restored, ready to counterattack!");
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

        // Victory! Keep foes downed and show the dramatic post-battle cutscene INSIDE the scene BEFORE closing!
        for (const auto& gid : inst.guardIds)
            if (auto* g = world_.entity(gid)) { g->downedLeft = 999.0; g->state = "downed"; g->posture = "lying"; g->hurt = 100.0; }
        world_.endTutorialBattle(pid);
        wEnsureBattleReady(world_, *player, pid);
        player->downedLeft = 0.0;
        inst.playerLocked = true;
        inst.subPhase = 3;
        inst.phaseAt = nowT;

        if (inst.origin == "w_bridge_gorm")
        {
            tutorialShowCutscene(
                inst, "w_bridge_won", "Gorm Plankgate", inst.partnerId,
                "/happy That answers who's nervous—Palace spies don't kick in Sump shutters for nothing! /stern Take Marshal Aldric's Black-Wax Outpost Seal and meet Royal Paw Cedric Rook in The Administrative Wing. Ready to open the Ridgemere investigation?",
                {"Accept the Black-Wax Mandate and begin Act I: The Quiet Disappearances.",
                 "\"Give me a moment before taking the mandate.\""});
        }
        else if (inst.origin == "w_2_3_killbox")
        {
            tutorialShowCutscene(
                inst, "w_2_3_post_loot", "", "",
                "Silence settles over the oil-slicked snow. From the downed Net-Captain's coat you pull a wax-sealed Highmere Ambush Order signed by Royal Paw Cedric Rook's own paw—proof enough to bring down a councilor.",
                {}, true);
        }
        else if (inst.origin == "w_3_2_wharf")
        {
            const auto* q = storylines_.find("warden-campaign-" + pid);
            const bool threatened = q && wChoice(q, "act1_verrick") == "threatened";
            const std::string kPost = threatened
                ? "/happy Not bad for a silver-hemmed wolf who nearly splintered Verrick's bar! /satisfied Price One is paid—hit the Heights Bell-Step and Smugglers' Sea-Cave next for your Palace blueprints."
                : "/happy Clean, fast, and half the rival muscle already limping for the pier! /satisfied Price One is paid—hit the Heights Bell-Step and Smugglers' Sea-Cave next for your Palace blueprints.";
            tutorialShowCutscene(
                inst, "w_3_2_wharf_post", "Kestrel Cinderpaw", inst.partnerId,
                kPost,
                {});
        }
        else if (inst.origin == "w_4_2_battle")
        {
            const auto* q = storylines_.find("warden-campaign-" + pid);
            const std::string path = wChoice(q, "act4_path", "pups");
            const std::string rookDefeat = path == "pups"
                ? "/desperation You freed them—every last one... /anger Do you have any idea what the Upper Accord will do when Ridgemere stands undefended?! I built a shield—and you broke it!"
                : "/desperation Prince Alden signed my arrest... on a mountain Warden's word?! /anger You fools will regret chaining the only wolf in this Palace willing to build a true Quickened guard!";
            tutorialShowCutscene(
                inst, "w_4_2_post_rook", "Royal Paw Cedric Rook", inst.guardIds.empty() ? "" : inst.guardIds[0],
                rookDefeat,
                {});
        }
        else if (inst.origin == "w_side_log_sled")
        {
            tutorialShowCutscene(
                inst, "w_side_log_won", "", "",
                "With the frost-poachers sprawling in the snowdrift, you heave the intact ironbound alchemical chest and wax-wrapped Compound codices free of the splintered sled runners. Carry them straight up to Marshal Aldric at Whitefang Outpost.",
                {}, true);
        }
        updateMovementModes();
        if (conn) sendSnapshot(conn);
    }
}

} // namespace ratw::game
