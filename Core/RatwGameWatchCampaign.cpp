// ============================================================================
// Ridgemere Watch — Normal Opening ("Ashes of the Escort Wagon"),
// Bridge Quest ("The Waybill and the Horn"), Main Campaign
// ("The Siege of Ridgemere", Acts I-IV), and 3 Outpost Cases.
//
// Works natively on BOTH standalone --world-export servers (browser preview)
// and live Postgres worlds, synchronized with:
//   - Data/Social/origins.json (normal_wagon_guard)
//   - Data/Storylines/ridgemere3/origins/wagon-escort.json
//   - Data/Storylines/ridgemere3/factions/camp-ridgemere-watch.json
// ============================================================================
#include "RatwGame.h"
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
std::string rwLower(std::string s)
{
    for (char& ch : s)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

Appearance watchWolfLook(const std::string& seed, bool elder, const char* forceSex)
{
    std::size_t h = 2166136261u;
    for (unsigned char ch : seed)
    {
        h ^= ch;
        h *= 16777619u;
    }
    Appearance a;
    static const char* Species[] = {"timber", "red", "arctic", "maned"};
    static const char* Patterns[] = {"mantle", "saddle", "solid", "piebald"};
    a.species = Species[h % 4];
    a.sex = (forceSex && *forceSex) ? std::string(forceSex) : ((h >> 3) & 1 ? "male" : "female");
    a.stature = elder ? "tall" : ((h >> 5) & 1 ? "average" : "short");
    a.baseColor = elder ? 3 : int((h >> 7) % 8);
    a.gradientColor = elder ? 1 : int((h >> 11) % 8);
    a.markingColor = elder ? 0 : int((h >> 15) % 8);
    a.gradientAmount = 0.45;
    a.patternAmount = 0.52;
    a.pattern = Patterns[(h >> 19) % 4];
    return a;
}

bool rwObDone(const storylines::Storyline* q, std::size_t idx)
{
    return q && !q->steps.empty() && idx < q->steps[0].objectives.size() && q->steps[0].objectives[idx].done();
}

void rwMarkObDone(storylines::Storyline& q, std::size_t idx, const std::string& who, std::int64_t when)
{
    if (!q.steps.empty() && idx < q.steps[0].objectives.size() && !q.steps[0].objectives[idx].done())
    {
        q.steps[0].objectives[idx].doneAt = when;
        q.steps[0].objectives[idx].doneBy = who;
        q.lastActivity = when;
    }
}

std::string rwChoice(const storylines::Storyline* q, const std::string& key, const std::string& def = {})
{
    if (!q || !q->choices.isObject())
        return def;
    const std::string v = q->choices.string(key);
    return v.empty() ? def : v;
}

void rwSetChoice(storylines::Storyline& q, const std::string& key, const std::string& val)
{
    if (!q.choices.isObject())
        q.choices = json::Value::object();
    q.choices.set(key, val);
}

bool rwWearsItem(const Entity& e, const std::string& itemId)
{
    for (const auto& [slot, worn] : e.worn)
        if (worn == itemId)
            return true;
    return false;
}

void rwStepToward(Entity& e, Vec2 target, double speed, double dt)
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

bool rwAllFoesDown(const World& world, const std::vector<std::string>& ids, const std::string& cellId)
{
    bool anyFound = false;
    for (const auto& gid : ids)
    {
        if (const auto* g = world.entity(gid))
        {
            if (!cellId.empty() && g->cellId != cellId)
                continue;
            anyFound = true;
            if (!g->dead && g->downedLeft <= 0.0 && g->hurt < 98.0)
                return false;
        }
    }
    return anyFound;
}

void rwRepositionFoesNear(World& world, const Entity& player, const std::vector<std::string>& ids)
{
    static const double offsets[][2] = {{1.8, -0.7}, {1.8, 0.9}, {-1.8, 0.8}, {0.0, -1.9}};
    for (std::size_t i = 0; i < ids.size(); ++i)
    {
        if (auto* g = world.entity(ids[i]))
        {
            Vec2 target{player.position.x + offsets[i % 4][0], player.position.y + offsets[i % 4][1]}, wt{};
            if (world.findWalkableNear(player.cellId, target, wt))
                target = wt;
            g->position = target;
            g->velocity = {};
            g->path.clear();
        }
    }
}

void rwEnsureBattleReady(Entity& player)
{
    player.dead = false;
    player.hurt = 0.0;
    player.downedLeft = 0.0;
    player.downsSinceRest = 0;
    player.injuries.clear();
    player.stamina = 100.0;
    player.exhausted = false;
    player.speedCap = 1.0;
    player.posture = "standing";
    player.postureTarget.clear();
    player.postureRemaining = 0.0;
    player.state.clear();
}

bool rwIsHealerTarget(const std::string& cellId, const std::string& cellName)
{
    return cellId == "rm_the_sump_infirmary" || cellId == "rm_the_house_of_mending" ||
           cellId == "rm_hollis_physic" || cellId == "r2_the_abbey_infirmary" ||
           cellName.find("Infirmary") != std::string::npos ||
           cellName.find("Mending") != std::string::npos ||
           cellName.find("Healer") != std::string::npos ||
           cellName.find("Physic") != std::string::npos;
}

bool rwIsCorraNpc(const Entity* npc, const std::string& npcId)
{
    return npcId == "rm_corra_slagmore" || npcId.rfind("inst_watch_corra_", 0) == 0 ||
           (npc && npc->name == "Corra Slagmore");
}

bool rwIsValenNpc(const Entity* npc, const std::string& npcId)
{
    return npcId == "rm_concord_envoy_valen" || npcId.rfind("inst_watch_valen_", 0) == 0 ||
           (npc && npc->name.find("Valen Greymantle") != std::string::npos);
}

bool rwIsHaleNpc(const Entity* npc, const std::string& npcId)
{
    return npcId == "rm_watch_surgeon_hale" || npcId.rfind("inst_watch_hale_", 0) == 0 ||
           (npc && npc->name.find("Hale Willowbark") != std::string::npos);
}

// Space 1 Map: Rainward Road — Smoldering Escort Wagon Camp (40x24)
// East side: overturned merchant wagon wreckage & boulder cover where player & Torin wake.
// Center-west: rain-slick cart road where a lone Brigand Outrider in a Watch helm patrols.
// Far west: open road exit toward The Creek Crossing!
std::vector<std::string> buildRainwardRoadMap()
{
    std::vector<std::string> m = {
        "TTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTT",
        "TTTTTT..TTTTTTTT....TTTTTTTTTTTT..TTTTTT",
        "TTTT.....TT..TT......TT....TT.......TTTT",
        "TTT..##......................##......TTT",
        "TT....................................TT",
        "TT..........#............#............TT",
        "T......................................T",
        "T......................................T",
        "........................................",
        "........................................",
        ".........###................BB..........",
        ".........###...............B..B.........",
        "............................BB..........",
        "........................................",
        "........................................",
        "T......................................T",
        "T..............###.....................T",
        "TT.............###....................TT",
        "TT....................................TT",
        "TTT......##..................##......TTT",
        "TTTT.....TT....TT....TT....TT.......TTTT",
        "TTTTTT..TTTTTTTT....TTTTTTTTTTTT..TTTTTT",
        "TTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTT",
        "TTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTT",
    };
    return m;
}

// Space 2 Map: Rainward Road — The Creek Crossing (36x22)
// Rushing creek (~) bisects the road; wide limestone bridge (=) crosses center rows 8..13.
std::vector<std::string> buildCreekCrossingMap()
{
    std::vector<std::string> m = {
        "TTTTTTTTTTTTTTT~~~~TTTTTTTTTTTTTTTTT",
        "TTTTT.....TTTTT~~~~TTTTT.......TTTTT",
        "TTT........TTTT~~~~TTTT.........TTTT",
        "TT...##.....TT~~~~~~TT.....##.....TT",
        "T............T~~~~~~T..............T",
        "T............~~~~~~~~..............T",
        "T............~~~~~~~~..............T",
        ".............~~~~~~~~...............",
        "............==========..............",
        "............==========..............",
        "............==========..............",
        "............==========..............",
        "............==========..............",
        "............==========..............",
        ".............~~~~~~~~...............",
        "T............~~~~~~~~..............T",
        "T............~~~~~~~~..............T",
        "T............T~~~~~~T..............T",
        "TT...##.....TT~~~~~~TT.....##.....TT",
        "TTT........TTTT~~~~TTTT.........TTTT",
        "TTTTT.....TTTTT~~~~TTTTT.......TTTTT",
        "TTTTTTTTTTTTTTT~~~~TTTTTTTTTTTTTTTTT",
    };
    return m;
}

// Act 4.3a Map: Northgate Bridge & Palisade — The Siege of Ridgemere (38x24)
std::vector<std::string> buildWatchNorthgateSiegeMap()
{
    std::vector<std::string> m = {
        "##########..................##########",
        "##########..................##########",
        "####..####..................####..####",
        "####..####..................####..####",
        "####......##..............##......####",
        "####..............................####",
        "####..............................####",
        "~~~~~~~........................~~~~~~~",
        "~~~~~~~........................~~~~~~~",
        "~~~~~~~........................~~~~~~~",
        "~~~~~~~........................~~~~~~~",
        "~~~~~~~........................~~~~~~~",
        "~~~~~~~........................~~~~~~~",
        "~~~~~~~........................~~~~~~~",
        "~~~~~~~........................~~~~~~~",
        "####..............................####",
        "####..............................####",
        "####......##..............##......####",
        "####..####..................####..####",
        "####..####..................####..####",
        "##########..................##########",
        "##########..................##########",
        "##########..................##########",
        "##########..................##########",
    };
    return m;
}
} // namespace

// ============================================================================
// Watch Campaign Helpers: Markers, Rewards, Cutscenes, Act Lookup
// ============================================================================
int Game::currentWatchAct(const storylines::Storyline* q) const
{
    if (!q || q->steps.empty())
        return 0;
    const auto& t = q->steps[0].title;
    if (t.find("Act IV") != std::string::npos) return 4;
    if (t.find("Act III") != std::string::npos) return 3;
    if (t.find("Act II") != std::string::npos) return 2;
    if (t.find("Act I") != std::string::npos) return 1;
    return 0;
}

storylines::Marker Game::watchLandmarkMarker(const std::string& lmId, const std::string& label, double radius) const
{
    if (const auto* lm = world_.landmark(lmId))
    {
        if (const auto* c = world_.cell(lm->cellId))
        {
            if (c->outdoors)
                return {lm->cellId, label, lm->x, lm->y, radius};
            for (const auto& [did, d] : world_.doors())
                if (d.targetCell == lm->cellId)
                    if (const auto* src = world_.cell(d.cellId); src && src->outdoors)
                        return {d.cellId, label, d.position.x, d.position.y, radius};
            for (const auto& [did, d] : world_.doors())
                if (d.targetCell == lm->cellId)
                    for (const auto& [did2, d2] : world_.doors())
                        if (d2.targetCell == d.cellId)
                            if (const auto* src2 = world_.cell(d2.cellId); src2 && src2->outdoors)
                                return {d2.cellId, label, d2.position.x, d2.position.y, radius};
        }
    }
    return {"w_ridgemere_1_1", label, 148.0, 82.0, radius};
}

storylines::Marker Game::watchCellMarker(const std::string& targetCellId, const std::string& label, double radius) const
{
    if (const auto* c = world_.cell(targetCellId))
    {
        if (c->outdoors)
            return {targetCellId, label, c->width * 0.5, c->height * 0.5, radius};
        for (const auto& [did, d] : world_.doors())
            if (d.targetCell == targetCellId)
                if (const auto* src = world_.cell(d.cellId); src && src->outdoors)
                    return {d.cellId, label, d.position.x, d.position.y, radius};
        for (const auto& [did, d] : world_.doors())
            if (d.targetCell == targetCellId)
                for (const auto& [did2, d2] : world_.doors())
                    if (d2.targetCell == d.cellId)
                        if (const auto* src2 = world_.cell(d2.cellId); src2 && src2->outdoors)
                            return {d2.cellId, label, d2.position.x, d2.position.y, radius};
    }
    return {"w_ridgemere_1_1", label, 148.0, 82.0, radius};
}

storylines::Marker Game::watchNpcMarker(const std::string& npcId, const std::string& label, double radius) const
{
    if (const auto* npc = world_.entity(npcId))
    {
        if (const auto* c = world_.cell(npc->cellId); c && c->outdoors)
            return {npc->cellId, label, npc->position.x, npc->position.y, radius};
        return watchCellMarker(npc->cellId, label, radius);
    }
    return {"w_ridgemere_1_1", label, 148.0, 82.0, radius};
}

void Game::awardWatchReward(Connection* c, const std::string& playerId,
                            int standingDelta, const std::string& standingReason,
                            int copper, const std::string& itemId,
                            const std::string& /*itemTag*/, const std::string& itemName,
                            const std::string& titleName, const std::string& factionId)
{
    const std::string fac = factionId.empty() ? std::string("ridgemere_watch") : factionId;
    if (standingDelta != 0)
    {
        const int clamped = std::clamp(standingDelta, -10, 10);
        json::Value p = json::Value::object();
        p.add("faction", fac);
        p.add("points", clamped);
        p.add("reason", standingReason);
        applyStoryReward("standing.adjust", playerId, p);
        if (auto* e = world_.entity(playerId))
        {
            e->factionStanding[fac] = std::clamp(e->factionStanding[fac] + double(standingDelta), -100.0, 100.0);
            characters_[playerId] = *e;
            record(Character, playerId);
        }
    }
    if (copper > 0)
    {
        const std::int64_t room = world_.society().faucetRoom(playerId, "rewardsADay");
        const std::int64_t pay = std::min<std::int64_t>(copper, std::max<std::int64_t>(0, room));
        if (pay > 0 && world_.society().shift("treasury", playerId, "", 0, pay, standingReason))
            record(Economy, playerId);
    }
    if (!itemId.empty())
    {
        if (world_.society().canCreate(playerId, itemId, 1))
        {
            world_.society().create(playerId, itemId, 1, itemName.empty() ? standingReason : itemName);
            record(Economy, playerId);
            if (c && !itemName.empty())
                system(c, "Received: " + itemName + ".");
        }
    }
    if (!titleName.empty())
    {
        if (auto* e = world_.entity(playerId))
        {
            const double today = world_.calendarDays();
            StoryTitle t{titleName, "realm", "camp-ridgemere-watch", "watch-campaign", today, -1.0};
            auto& list = e->titles;
            auto same = std::find_if(list.begin(), list.end(),
                                     [&](const StoryTitle& o) { return rwLower(o.title) == rwLower(titleName); });
            if (same != list.end())
                *same = t;
            else
                list.push_back(t);
            characters_[playerId] = *e;
            recordDeed("award", {playerId}, {}, e->cellId, "story",
                       "earned the realm title " + titleName, fame::weightOf("notable"));
            record(Character, playerId);
        }
    }
    if (c)
        sendSnapshot(c);
}

void Game::startWatchScene(Connection* c, const std::string& playerId,
                           const std::string& originKey, const std::string& title,
                           const std::string& speaker, const std::string& speakerId,
                           const std::string& text, std::vector<std::string> choices,
                           bool noPortrait, const std::string& partnerId)
{
    auto* player = world_.entity(playerId);
    if (!player)
        return;
    TutorialInstance inst;
    inst.origin = originKey;
    inst.title = title;
    inst.cellId = player->cellId;
    inst.returnCell = player->cellId;
    inst.returnPos = player->position;
    inst.step = 32;
    inst.subPhase = 0;
    inst.totalSteps = 1;
    inst.phaseAt = world_.time();
    inst.playerLocked = true;
    inst.partnerId = partnerId;
    world_.cancelTravel(playerId);
    player->velocity = {};
    player->path.clear();
    if (!partnerId.empty())
        if (const auto* npc = world_.entity(partnerId))
            player->facing = std::atan2(npc->position.y - player->position.y, npc->position.x - player->position.x);
    tutorialShowCutscene(inst, originKey + "_0", noPortrait ? "" : speaker, noPortrait ? "" : speakerId,
                         text, std::move(choices), noPortrait);
    tutorials_[playerId] = std::move(inst);
    updateMovementModes();
    if (c)
        sendSnapshot(c);
}

// ============================================================================
// PART A: NORMAL OPENING — "Ashes of the Escort Wagon" (Spaces 1-3: steps 29-31)
// ============================================================================
bool Game::startWatchTutorial(Connection* c, const std::string& playerId)
{
    auto* player = world_.entity(playerId);
    if (!player)
        return false;

    const std::string roadCell = "inst_watch_road_" + playerId;
    if (!world_.cell(roadCell))
    {
        world_.createInstanceCell(
            roadCell, "The Rainward Road — Smoldering Wagon Camp", buildRainwardRoadMap(),
            true, Weather::Rain, 1.0, 0.55,
            "Dusk rain hisses across the splintered slats of an overturned grain-and-lime wagon on the Rainward Road.");
    }

    // Place Escort Gear Chest (NO auto-equip!) beside the wrecked wagon.
    const std::string crateId = "inst_watch_crate_" + playerId;
    {
        Vec2 cSpot{27.5, 13.5}, w{};
        if (world_.findWalkableNear(roadCell, cSpot, w)) cSpot = w;
        WorldContainer crate;
        crate.id = crateId;
        crate.name = "Escort Gear Chest";
        crate.description = "A splintered ironbound escort trunk beside the overturned wagon wheel.";
        crate.kind = "chest";
        crate.cellId = roadCell;
        crate.x = cSpot.x;
        crate.y = cSpot.y;
        crate.autoEquip = false;
        crate.items = {{"satchel", 1}, {"leg_guards", 1}, {"meal", 2}};
        world_.addContainer(std::move(crate));
    }

    // Spawn Captain Torin Clayfoot (older grizzled male escort captain, limping in from east!)
    const std::string torinId = "inst_watch_torin_" + playerId;
    {
        Vec2 tSpot{34.5, 12.0}, w{};
        if (world_.findWalkableNear(roadCell, tSpot, w)) tSpot = w;
        auto& torin = world_.addInstanceNpc(torinId, "Captain Torin Clayfoot", roadCell, tSpot, 3.14159,
                                            watchWolfLook("watch_torin_clayfoot", true, "male"));
        torin.age = 47;
        torin.hurt = 35.0;
        torin.strength = 44.0;
        torin.fightingSkill = 42.0;
        torin.description = "A broad-shouldered, grey-muzzled escort captain clutching torn ribs beneath a rain-soaked cloak.";
    }

    // Spawn live patrolling Brigand Outrider wearing a dented Ridgemere Watch helm!
    const std::string outriderId = "inst_watch_outrider_" + playerId;
    {
        Vec2 gSpot{11.5, 7.5}, w{};
        if (world_.findWalkableNear(roadCell, gSpot, w)) gSpot = w;
        auto& g = world_.addInstanceNpc(outriderId, "Brigand Outrider", roadCell, gSpot, 0.0,
                                        watchWolfLook("watch_brigand_outrider", false, "male"));
        g.age = 31;
        g.hurt = 48.0;
        g.strength = 26.0;
        g.fightingSkill = 22.0;
        g.stamina = 48.0;
        g.worn["head"] = "leather_cap";
        g.description = "A disciplined road-raider wearing a dented Ridgemere Watch helm and a brass signal horn at his hip.";
    }

    Vec2 pSpot{29.5, 12.5}, pw{};
    if (world_.findWalkableNear(roadCell, pSpot, pw)) pSpot = pw;
    world_.cancelTravel(playerId);
    world_.teleport(playerId, roadCell, pSpot.x, pSpot.y);
    if (auto* p = world_.entity(playerId))
    {
        rwEnsureBattleReady(*p);
        p->posture = "sitting";
        p->facing = 0.0;
        p->velocity = {};
        p->path.clear();
    }

    TutorialInstance inst;
    inst.origin = "normal_wagon_guard";
    inst.title = "Ashes of the Escort Wagon";
    inst.cellId = roadCell;
    inst.returnCell = "w_ridgemere_1_0";
    inst.returnPos = {104.5, 158.0};
    inst.step = 29; // Space 1
    inst.subPhase = 0; // Slow fade-in + Torin limps into frame
    inst.totalSteps = 3;
    inst.phaseAt = world_.time();
    inst.playerLocked = true;
    inst.partnerId = torinId;
    inst.containerId = crateId;
    inst.guardIds = {outriderId};
    inst.alertGuardId = outriderId;
    tutorialTriggerFade(inst, "in", "THE RAINWARD ROAD — DUSK", "Ashes of the Escort Wagon", 1500);
    tutorials_[playerId] = std::move(inst);
    updateMovementModes();
    if (c)
        sendSnapshot(c);
    return true;
}

void Game::grantWatchBridgeQuest(Connection* c, const std::string& playerId, bool announce,
                                 const std::string& vow, const std::string& stand)
{
    const std::string bqId = "watch-bridge-" + playerId;
    if (storylines_.find(bqId))
        return;

    storylines::Storyline fresh;
    fresh.id = bqId;
    fresh.kind = "personal";
    fresh.source = "storykeeper";
    fresh.templateId = "origin-wagon-escort";
    fresh.owner = playerId;
    fresh.title = "The Waybill and the Horn";
    fresh.premise = "Brigands wearing stolen Ridgemere Watch steel and blowing Watch signal horns butchered your escort crew on the Rainward Road. Captain Torin Clayfoot gave his life so you could carry the blood-stained waybill and scratched horn into Ridgemere.";
    fresh.state = "running";
    fresh.began = now();
    fresh.lastActivity = now();
    fresh.participants[playerId] = {now(), -1};
    fresh.tracking.insert(playerId);
    if (!vow.empty()) rwSetChoice(fresh, "opening_vow", vow);
    if (!stand.empty()) rwSetChoice(fresh, "opening_stand", stand);

    storylines::Step st;
    st.title = "The Waybill and the Horn";
    st.text = "Mend your roadside wounds at any Ridgemere healer (The Sump Infirmary or House of Mending), carry Captain Torin's blood-stained waybill to merchant Orla Rainworth in the Commons, then report with the scratched Watch horn to Commander Corra Slagmore inside The Watch Office (Ridgemere Keep).";
    st.marker = watchCellMarker("rm_the_sump_infirmary", "Mend your wounds at a Ridgemere Healer (The Sump Infirmary)", 20.0);

    storylines::Objective ob0, ob1, ob2;
    ob0.kind = "visited";
    ob0.line = "Get tended at a Ridgemere healer (The Sump Infirmary or House of Mending) and learn what scented the brigand bandage.";
    ob1.kind = "told";
    ob1.line = "Deliver Captain Torin's blood-stained waybill to merchant Orla Rainworth in Ridgemere Commons.";
    ob2.kind = "told";
    ob2.line = "Bring the scratched Watch signal horn to Commander Corra Slagmore inside The Watch Office (Ridgemere Keep).";
    st.objectives.push_back(std::move(ob0));
    st.objectives.push_back(std::move(ob1));
    st.objectives.push_back(std::move(ob2));
    fresh.steps.push_back(std::move(st));

    storylines_.add(std::move(fresh));
    journalViews_.erase(playerId);
    record(StoryBook);

    if (c && announce)
    {
        system(c, "NEW QUEST: The Waybill and the Horn — Open your Journal (J) and World Map (M) to find a Ridgemere healer first.");
        sendSnapshot(c);
    }
}

void Game::finishWatchTutorial(Connection* c, const std::string& playerId, bool skipped)
{
    std::string vow = "loyal", stand = "defend";
    if (auto it = tutorials_.find(playerId); it != tutorials_.end())
    {
        if (auto vit = it->second.extraChoices.find("opening_vow"); vit != it->second.extraChoices.end())
            vow = vit->second;
        if (auto sit = it->second.extraChoices.find("opening_stand"); sit != it->second.extraChoices.end())
            stand = sit->second;
        const std::string partnerId = it->second.partnerId;
        const std::vector<std::string> guards = it->second.guardIds;
        tutorials_.erase(it);
        if (!partnerId.empty())
            parties_.releaseCompanion(partnerId);
        for (const auto& g : guards)
            world_.removeInstanceNpc(g);
    }
    world_.endTutorialBattle(playerId);

    // Ensure starter travel kit + Blood-Stained Wagon Waybill are present and worn on skip!
    const auto* purse = world_.society().account(playerId);
    auto giveIfMissing = [&](const std::string& itemId, int qty, const std::string& reason, bool equip, const std::string& slot) {
        const int have = purse ? Society::stockAll(*purse, itemId) : 0;
        if (have < qty && world_.society().canCreate(playerId, itemId, qty - have))
        {
            world_.society().create(playerId, itemId, qty - have, reason);
            purse = world_.society().account(playerId);
        }
        if (equip)
        {
            if (auto* p = world_.entity(playerId); p && !rwWearsItem(*p, itemId))
                p->worn[slot] = itemId;
        }
    };
    giveIfMissing("satchel", 1, "escort starter kit", true, "chest_left");
    giveIfMissing("leg_guards", 1, "escort starter kit", true, "paws");
    giveIfMissing("meal", 2, "escort starter rations", false, "");
    if (!purse || Society::stockAll(*purse, "sealing_wax") <= 0)
    {
        if (world_.society().canCreate(playerId, "sealing_wax", 1))
            world_.society().create(playerId, "sealing_wax", 1, "Blood-Stained Wagon Waybill");
    }
    record(Economy | Character, playerId);

    if (auto* p = world_.entity(playerId))
    {
        bool teleportedOut = false;
        if (p->cellId.rfind("inst_watch_", 0) == 0)
        {
            Vec2 spot{104.5, 158.0}, w{};
            if (world_.findWalkableNear("w_ridgemere_1_0", spot, w)) spot = w;
            world_.teleport(playerId, "w_ridgemere_1_0", spot.x, spot.y);
            teleportedOut = true;
        }
        p->dead = false;
        p->downedLeft = 0.0;
        p->downsSinceRest = 0;
        p->state.clear();
        p->stamina = 100.0;
        p->posture = "standing";
        p->postureTarget.clear();
        p->postureRemaining = 0.0;
        if (skipped || teleportedOut)
        {
            p->velocity = {};
            p->path.clear();
        }
        if (skipped)
        {
            p->hurt = 0.0;
            p->injuries.clear();
            p->speedCap = 1.0;
        }
        else
        {
            p->hurt = std::max(p->hurt, 42.0);
            p->speedCap = 0.5;
        }
    }

    for (const std::string& cid : {"inst_watch_road_" + playerId, "inst_watch_ford_" + playerId})
        if (world_.cell(cid))
            world_.removeInstanceCell(cid);

    grantWatchBridgeQuest(c, playerId, false, vow, stand);
    updateMovementModes();
    if (c)
    {
        if (skipped)
            system(c, "Skipped Ashes of the Escort Wagon. You arrive outside Ridgemere's Northgate with your starting kit and Captain Torin's waybill. NEW QUEST: The Waybill and the Horn.");
        else
            system(c, "Opening complete: Ashes of the Escort Wagon! NEW QUEST: The Waybill and the Horn — Visit a healer in Ridgemere to tend your wounds, then bring the waybill to Orla Rainworth.");
        sendSnapshot(c);
    }
    saveSoon();
}

void Game::onWatchTutorialUiEvent(const std::string& playerId, const std::string& event, const std::string& modal)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    auto& inst = it->second;
    if (inst.step < 29 || inst.step > 31)
        return;

    auto* player = world_.entity(playerId);
    Connection* conn = clientOf(playerId);
    const double nowT = world_.time();

    if (event == "modal_opened")
    {
        inst.openModal = modal;
        // Space 3 Wake-Up: inspecting injuries in Character window
        if (inst.step == 31 && inst.subPhase == 4 && (modal == "character" || modal == "status"))
        {
            inst.modalCheckedInjuries = true;
            inst.highlight = "injuries_panel";
            inst.highlightLabel = "Inspect your roadside injuries (speed capped at 50% until healed), then close ×";
            inst.hint = inst.highlightLabel;
            if (conn) sendSnapshot(conn);
            return;
        }
        // Space 3 Wake-Up: reading The Waybill and the Horn in Journal
        if (inst.step == 31 && inst.subPhase == 7 && modal == "journal")
        {
            inst.subPhase = 8;
            inst.phaseAt = nowT;
            inst.highlight = "journal_entry";
            inst.highlightLabel = "Read 'The Waybill and the Horn', then close the Journal";
            inst.hint = inst.highlightLabel;
            if (conn) sendSnapshot(conn);
            return;
        }
    }
    else if (event == "world_map_opened")
    {
        if (inst.step == 31 && (inst.subPhase == 8 || inst.subPhase == 9))
        {
            inst.subPhase = 10;
            inst.phaseAt = nowT;
            inst.highlight = "world_map_zoom";
            inst.highlightLabel = "Scroll your mouse wheel or click + to zoom in on Ridgemere";
            inst.hint = inst.highlightLabel;
            if (conn) sendSnapshot(conn);
            return;
        }
    }
    else if (event == "world_map_zoomed")
    {
        if (inst.step == 31 && (inst.subPhase == 9 || inst.subPhase == 10))
        {
            inst.subPhase = 11;
            inst.phaseAt = nowT;
            inst.highlight = "world_map_healer";
            inst.highlightLabel = "Click a Healer in Ridgemere — your wolf will walk there automatically!";
            inst.hint = inst.highlightLabel;
            if (conn) sendSnapshot(conn);
            return;
        }
    }
    else if (event == "journal_entry_read")
    {
        if (inst.step == 31 && inst.subPhase == 8)
        {
            inst.journalRead = true;
            inst.highlight = "close_modal";
            inst.highlightLabel = "Close the Journal (×), then open the World Map (M)";
            inst.hint = inst.highlightLabel;
            if (conn) sendSnapshot(conn);
            return;
        }
    }
    else if (event == "world_map_closed")
    {
        if (inst.step == 31 && (inst.subPhase == 10 || inst.subPhase == 11))
        {
            inst.subPhase = 9;
            inst.phaseAt = nowT;
            inst.highlight = "world_map_btn";
            inst.highlightLabel = "Open the World Map (M), zoom in on Ridgemere, and click a Healer";
            inst.hint = inst.highlightLabel;
            if (conn) sendSnapshot(conn);
            return;
        }
    }
    else if (event == "world_map_healer_clicked")
    {
        if (inst.step == 31 && inst.subPhase >= 10)
        {
            finishWatchTutorial(conn, playerId, false);
            return;
        }
    }
    else if (event == "modal_closed")
    {
        const std::string closed = inst.openModal.empty() ? modal : inst.openModal;
        inst.openModal.clear();

        // Space 1 guided equipping complete!
        if (inst.step == 29 && inst.subPhase == 5 && player &&
            rwWearsItem(*player, "satchel") && rwWearsItem(*player, "leg_guards"))
        {
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.hint.clear();
            inst.subPhase = 6;
            inst.phaseAt = nowT;
            inst.playerLocked = true;
            tutorialShowCutscene(
                inst, "rw_1_equipped", "Captain Torin Clayfoot", inst.partnerId,
                "/satisfied Straps tight, paws wrapped—that's better. /normal Link up with me before we move west; in this rain we need to see each other's backs.");
            updateMovementModes();
            if (conn) sendSnapshot(conn);
            return;
        }

        // Space 3 Wake-Up: closed Character after checking injuries!
        if (inst.step == 31 && inst.subPhase == 4 && inst.modalCheckedInjuries &&
            (closed == "character" || closed == "status" || modal == "character" || modal == "status"))
        {
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.subPhase = 5;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_3_wake_hurt", player ? player->name : "You", playerId,
                "/anxious ...My shoulder's torn open, and I can barely walk half pace. /stern Need a Ridgemere healer first—then straight to Orla Rainworth and Commander Slagmore.");
            if (conn) sendSnapshot(conn);
            return;
        }

        // Space 3 Wake-Up: closed Journal -> highlight World Map!
        if (inst.step == 31 && inst.subPhase == 8 && (closed == "journal" || modal == "journal"))
        {
            inst.subPhase = 9;
            inst.phaseAt = nowT;
            inst.highlight = "world_map_btn";
            inst.highlightLabel = "Open the World Map (M) to locate a Ridgemere healer";
            inst.hint = inst.highlightLabel;
            if (conn) sendSnapshot(conn);
            return;
        }
    }

    // Keep Space 1 guided equipping spotlights synced live!
    if (inst.step == 29 && inst.subPhase == 5 && player)
    {
        const bool hasSatchel = rwWearsItem(*player, "satchel");
        const bool hasGuards = rwWearsItem(*player, "leg_guards");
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
            inst.highlightLabel = "Open Character (C) to equip your satchel and leg guards";
        }
        inst.hint = inst.highlightLabel;
        if (conn) sendSnapshot(conn);
    }
}

bool Game::onWatchTutorialAction(const std::string& playerId, const std::string& action)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return false;
    auto& inst = it->second;
    if (inst.step < 29 || inst.step > 31)
        return false;

    auto* player = world_.entity(playerId);
    Connection* conn = clientOf(playerId);
    const double nowT = world_.time();

    if (inst.step == 29)
    {
        // Looted Escort Gear Chest (NEVER auto-equip!) -> start guided Character -> Equipment spotlights
        if (inst.subPhase == 4 && action == "container_take")
        {
            const auto* purse = world_.society().account(playerId);
            const bool gotGear = purse && Society::stockAll(*purse, "satchel") > 0 && Society::stockAll(*purse, "leg_guards") > 0;
            if (gotGear)
            {
                inst.kitTaken = true;
                inst.subPhase = 5;
                inst.phaseAt = nowT;
                inst.playerLocked = true;
                inst.highlight.clear();
                inst.highlightLabel.clear();
                tutorialShowCutscene(
                    inst, "rw_1_equip_intro", "Captain Torin Clayfoot", inst.partnerId,
                    "/concern Good—now get those paw-guards and satchel strapped on before we step back onto the road. Open your Character sheet and equip them.");
                updateMovementModes();
                if (conn) sendSnapshot(conn);
            }
            return true;
        }
        if (inst.subPhase == 5 && (action == "wear" || action.rfind("wear:", 0) == 0) && player)
        {
            const bool hasSatchel = rwWearsItem(*player, "satchel");
            const bool hasGuards = rwWearsItem(*player, "leg_guards");
            if (hasSatchel && hasGuards)
            {
                inst.highlight = "close_modal";
                inst.highlightLabel = "Click × to close Equipment & Loadout";
                inst.hint = inst.highlightLabel;
            }
            else if (!hasSatchel)
            {
                inst.highlight = "wear_side";
                inst.highlightLabel = "Click Satchel, then Wear Left Side or Wear Right Side";
                inst.hint = inst.highlightLabel;
            }
            else
            {
                inst.highlight = "wear_paws";
                inst.highlightLabel = "Click Leg Guards and Paw Boots, then Wear Paws";
                inst.hint = inst.highlightLabel;
            }
            if (conn) sendSnapshot(conn);
            return true;
        }
        // Invited Torin to party!
        if (inst.subPhase == 7 && action == "party_joined")
        {
            inst.subPhase = 8;
            inst.phaseAt = nowT;
            inst.playerLocked = true;
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.hint.clear();
            tutorialShowCutscene(
                inst, "rw_1_party_ok", "Captain Torin Clayfoot", inst.partnerId,
                "/happy Good—now you can track my coat even through the rain. /stern Follow me up to that mossy boulder; stay low and don't break cover yet.");
            updateMovementModes();
            if (conn) sendSnapshot(conn);
            return true;
        }
        // Toggled Sneak [X] behind the boulder!
        if (inst.subPhase == 10 && action == "sneak")
        {
            inst.subPhase = 11;
            inst.phaseAt = nowT;
            inst.playerLocked = true;
            inst.highlight.clear();
            inst.highlightLabel.clear();
            tutorialShowCutscene(
                inst, "rw_1_senses_ask", "Captain Torin Clayfoot", inst.partnerId,
                "/alert Hold right there—don't step out blind! /stern Use Smell and Listen to read that rider patrolling the wagon tracks ahead.");
            updateMovementModes();
            if (conn) sendSnapshot(conn);
            return true;
        }
        // Used Smell or Listen while crouched behind boulder -> patrol passes & stops facing away!
        if (inst.subPhase == 12 && (action == "smell" || action == "listen"))
        {
            if (action == "smell") inst.usedSmell = true;
            if (action == "listen") inst.usedListen = true;
            inst.subPhase = 13;
            inst.phaseAt = nowT;
            inst.playerLocked = true;
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.hint.clear();
            tutorialTriggerSound(inst, "footstep", true, 16.0, 10.5);
            tutorialShowCutscene(
                inst, "rw_1_senses_found", "", "",
                "Through the rain your senses sharpen: pawsteps crunching along the ruts, leather-oil, cheap tallow—and a strange, crisp whiff of winter-mint apothecary balm trailing off the brigand's dented Watch helm.",
                {}, true);
            updateMovementModes();
            if (conn) sendSnapshot(conn);
            return true;
        }
    }
    if (inst.step == 31 && inst.subPhase >= 10 && action == "travel_to")
    {
        finishWatchTutorial(conn, playerId, false);
        return true;
    }
    return false;
}

bool Game::onWatchTutorialReply(Connection* c, const std::string& playerId, int index)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return false;
    auto& inst = it->second;
    if (inst.step < 29 || inst.step > 31 || !inst.cutActive)
        return false;

    auto* player = world_.entity(playerId);
    const double nowT = world_.time();
    if (!inst.cutChoices.empty())
    {
        if (index < 0 || index >= int(inst.cutChoices.size()))
            return true;
        inst.lastReply = index;
    }

    // ------------------------------------------------------------------
    // SPACE 1 (step 29): The Rainward Road — Smoldering Wagon Camp
    // ------------------------------------------------------------------
    if (inst.step == 29)
    {
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_1_vow", "Captain Torin Clayfoot", inst.partnerId,
                "/stern Those weren't hill-bandits. They wore Ridgemere Watch steel—and blew a Watch three-note horn before they struck. /doubt Two of ours are already cold; what keeps you standing, kid?",
                {"\"Nobody leaves a pack-mate in the mud. We're getting you back to Ridgemere alive.\"",
                 "\"Whoever blew a Watch horn to butcher honest escorts is going to answer for it.\"",
                 "\"Quiet first, payback later—let's get behind stone walls before they circle back.\""});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            const std::string vow = (index == 0) ? "loyal" : (index == 1 ? "justice" : "pragmatic");
            inst.extraChoices["opening_vow"] = vow;
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            const std::string react = vow == "loyal"
                ? "/satisfied Good wolf. Stick to my shoulder and we both see Ridgemere's lanterns tonight."
                : vow == "justice"
                    ? "/stern Hold that fire—Commander Slagmore's going to want every witness breathing."
                    : "/amused Smart head under wet fur. Living to tell the Watch beats dying heroic in a ditch.";
            tutorialShowCutscene(
                inst, "rw_1_crate_point", "Captain Torin Clayfoot", inst.partnerId,
                react + " /normal Grab your satchel, paw-guards, and rations out of the Escort Gear Chest beside the busted wheel—we move fast once you're kit-ready.");
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            if (player) player->posture = "standing";
            inst.highlight = "crate";
            inst.highlightLabel = "Open the Escort Gear Chest and Take All";
            inst.hint = inst.highlightLabel;
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 5)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.highlight = "character_btn";
            inst.highlightLabel = "Open Character (C) → Equipment & Loadout to wear your Satchel & Leg Guards";
            inst.hint = inst.highlightLabel;
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 6)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 7;
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            inst.highlight = "wheel:party:torin";
            inst.highlightLabel = "Right-click Captain Torin Clayfoot → Party → Invite";
            inst.hint = inst.highlightLabel;
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 8)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 9; // Torin walks to boulder cover at (22.0, 11.5); wait for player to join him
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            inst.highlight = "npc:Torin";
            inst.highlightLabel = "Follow Captain Torin Clayfoot west to the roadside cover";
            inst.hint = inst.highlightLabel;
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 10)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.highlight = "sneak_btn";
            inst.highlightLabel = "Click SNEAK [X] below the map before approaching the patrol";
            inst.hint = inst.highlightLabel;
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 11)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 12;
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            inst.highlight = "smell_listen_btns";
            inst.highlightLabel = "Click SMELL or LISTEN below the map to track the patrolling brigand";
            inst.hint = inst.highlightLabel;
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 13)
        {
            inst.subPhase = 14;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_1_stalk_go", "Captain Torin Clayfoot", inst.partnerId,
                "/stern He stopped by the west boulder with his back turned. /alert Creep up behind him while I flank his ribs—we take him clean before he can blow that Watch horn!");
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 14)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 15; // Player approaches patrolling Brigand Outrider to start Fight #1
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            inst.highlight = "npc:Brigand";
            inst.highlightLabel = "Approach the distracted Brigand Outrider on the west road";
            inst.hint = inst.highlightLabel;
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 16)
        {
            // Launch grounded 2v1 Fight #1 alongside Captain Torin!
            tutorialClearCutscene(inst);
            inst.subPhase = 17;
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            if (player)
            {
                rwEnsureBattleReady(*player);
                rwRepositionFoesNear(world_, *player, inst.guardIds);
            }
            if (auto* torin = world_.entity(inst.partnerId))
                torin->leaderId = playerId;
            if (!inst.guardIds.empty())
            {
                const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0]);
                if (!res.ok)
                    if (auto* g = world_.entity(inst.guardIds[0])) { g->hurt = 100.0; g->downedLeft = 30.0; }
            }
            inst.highlight.clear();
            inst.hint = "Face your foe, bite to strike, and click End Turn when out of moves";
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 18)
        {
            inst.subPhase = 19;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_1_after_torin", "Captain Torin Clayfoot", inst.partnerId,
                "/concern Third Garrison mark filed right off the brass—and that torn bandage on his buckle smells sharp of winter-mint! /stern Keep that horn close; the west road leads straight to the creek ford and Ridgemere!");
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 19)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 20; // Walk west to Space 2 Creek Crossing!
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            inst.highlight.clear();
            inst.hint = "Follow the road west toward the creek crossing";
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        return true;
    }

    // ------------------------------------------------------------------
    // SPACE 2 (step 30): The Creek Crossing — The Three-Note Blast
    // ------------------------------------------------------------------
    if (inst.step == 30)
    {
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const std::string ltId = inst.guardIds.empty() ? "" : inst.guardIds[0];
            tutorialShowCutscene(
                inst, "rw_2_lt_taunt", "Brigand Lieutenant", ltId,
                "/cruel Well, look who crawled out of the grain-sacks! /stern Two stragglers and an old grey escort captain—drop that waybill and nobody leaves the creek.");
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_2_stand_choice", "Captain Torin Clayfoot", inst.partnerId,
                "/fear Three of them in full Watch steel—and more horns answering from the ridge! /desperation How do we play this, kid?!",
                {"\"Get behind the cart-bank, Torin—I'll hold the crossing!\"",
                 "\"We cut straight through their officer before the rest close in!\""});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            inst.extraChoices["opening_stand"] = (index == 0) ? "defend" : "charge";
            tutorialClearCutscene(inst);
            inst.subPhase = 4; // Unwinnable overwhelming sacrifice fight!
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            if (player)
            {
                rwEnsureBattleReady(*player);
                rwRepositionFoesNear(world_, *player, inst.guardIds);
            }
            if (auto* torin = world_.entity(inst.partnerId))
            {
                torin->dead = false;
                torin->posture = "standing";
                torin->leaderId = playerId;
            }
            if (!inst.guardIds.empty())
            {
                std::vector<std::string> extras(inst.guardIds.begin() + 1, inst.guardIds.end());
                const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extras);
                if (!res.ok)
                    inst.phaseAt = nowT - 10.0;
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 5)
        {
            inst.subPhase = 6;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_2_torin_sacrifice", "Captain Torin Clayfoot", inst.partnerId,
                "/desperation Take the waybill to Ridgemere Keep... Tell Commander Slagmore... Watch horns... winter-mint on their bandages... Run, kid—RUN!");
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 6)
        {
            // Slow 2.2s fade out -> 4.6s RUN AGAINST THE WORLD title card -> Space 3 Wake-Up!
            tutorialClearCutscene(inst);
            inst.subPhase = 7;
            inst.phaseAt = nowT;
            inst.playerLocked = true;
            tutorialTriggerFade(inst, "out", "", "", 2200);
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        return true;
    }

    // ------------------------------------------------------------------
    // SPACE 3 (step 31): Wake-Up Outside Northgate (Live w_ridgemere_1_0)
    // ------------------------------------------------------------------
    if (inst.step == 31)
    {
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_3_wake_torin", player ? player->name : "You", playerId,
                "/concern ...Torin? /fear ...The waybill's still clamped in my jaws... and that scratched Watch horn's strapped to my ribs...");
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            // Allow 3.5s of slow injured limping before spotlighting Character injuries!
            tutorialClearCutscene(inst);
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            inst.hint = "Try moving — notice how severe injuries cap your speed";
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 5)
        {
            // Grant Bridge Quest right now so Journal highlights 'The Waybill and the Horn'!
            const std::string vow = inst.extraChoices.count("opening_vow") ? inst.extraChoices["opening_vow"] : "loyal";
            const std::string stand = inst.extraChoices.count("opening_stand") ? inst.extraChoices["opening_stand"] : "defend";
            grantWatchBridgeQuest(c, playerId, false, vow, stand);

            tutorialClearCutscene(inst);
            inst.subPhase = 7;
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            inst.highlight = "journal_btn";
            inst.highlightLabel = "Open your Journal (J) to read 'The Waybill and the Horn'";
            inst.hint = inst.highlightLabel;
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        return true;
    }
    return false;
}

void Game::watchTutorialTick(double real)
{
    const double nowT = world_.time();
    std::vector<std::string> pids;
    for (const auto& [pid, inst] : tutorials_)
        if (inst.step >= 29 && inst.step <= 31)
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
        const double elapsed = nowT - inst.phaseAt;

        // ----- SPACE 1 (step 29) -----
        if (inst.step == 29)
        {
            // subPhase 0: Slow atmospheric fade-in + Captain Torin limps into frame
            if (inst.subPhase == 0)
            {
                if (auto* torin = world_.entity(inst.partnerId))
                {
                    Vec2 goal{player->position.x + 1.8, player->position.y - 0.5};
                    rwStepToward(*torin, goal, 1.8, real);
                    player->facing = std::atan2(torin->position.y - player->position.y, torin->position.x - player->position.x);
                }
                if (elapsed >= 1.9)
                {
                    if (auto* torin = world_.entity(inst.partnerId))
                    {
                        torin->velocity = {};
                        torin->facing = std::atan2(player->position.y - torin->position.y, player->position.x - torin->position.x);
                    }
                    inst.subPhase = 1;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(
                        inst, "rw_1_wake", "Captain Torin Clayfoot", inst.partnerId,
                        "/concern Stay low, kid—easy. /anxious You took a carriage pole across the shoulder when they hit the lead cart. Two of ours are already cold.");
                    if (conn) sendSnapshot(conn);
                }
                continue;
            }

            // Live patrolling Brigand Outrider paces along west road until stealth/combat!
            if (inst.subPhase >= 4 && inst.subPhase <= 15 && !inst.guardIds.empty())
            {
                if (auto* g = world_.entity(inst.guardIds[0]); g && !g->dead && g->downedLeft <= 0.0)
                {
                    if (inst.subPhase <= 12)
                    {
                        const double tCycle = std::fmod(nowT, 12.0);
                        Vec2 patrolGoal = (tCycle < 6.0) ? Vec2{16.5, 11.2} : Vec2{12.5, 11.2};
                        rwStepToward(*g, patrolGoal, 1.45, real);
                        if (inst.subPhase == 12 && std::fmod(nowT, 1.8) < real + 0.02)
                            tutorialTriggerSound(inst, "footstep", true, g->position.x, g->position.y);
                    }
                    else
                    {
                        // Stopped facing west (away from player!) ready for stealth approach
                        g->velocity = {};
                        g->facing = 3.14159;
                    }
                }
            }

            // subPhase 9: Torin leads player to roadside boulder cover (22.0, 11.5)
            if (inst.subPhase == 9)
            {
                if (auto* torin = world_.entity(inst.partnerId))
                    rwStepToward(*torin, {22.0, 11.5}, 2.4, real);
                if (std::hypot(player->position.x - 22.0, player->position.y - 11.5) <= 3.0 || player->position.x <= 23.5)
                {
                    inst.subPhase = 10;
                    inst.phaseAt = nowT;
                    inst.playerLocked = true;
                    world_.cancelTravel(pid);
                    player->velocity = {};
                    player->path.clear();
                    tutorialShowCutscene(
                        inst, "rw_1_sneak_prompt", "Captain Torin Clayfoot", inst.partnerId,
                        "/anxious Careful—one of their outriders is still sweeping the wagon ruts ahead! /stern Drop into a crouch and sneak before he spots our coats.");
                    updateMovementModes();
                    if (conn) sendSnapshot(conn);
                }
                continue;
            }

            // subPhase 10: Waiting for player to toggle SNEAK [X] (posture == "crouching") behind boulder cover!
            if (inst.subPhase == 10 && !inst.cutActive && player->posture == "crouching")
            {
                if (auto* torin = world_.entity(inst.partnerId))
                    torin->posture = "crouching";
                inst.subPhase = 11;
                inst.phaseAt = nowT;
                inst.playerLocked = true;
                inst.highlight.clear();
                inst.highlightLabel.clear();
                tutorialShowCutscene(
                    inst, "rw_1_senses_ask", "Captain Torin Clayfoot", inst.partnerId,
                    "/alert Hold right there—don't step out blind! /stern Use Smell and Listen to read that rider patrolling the wagon tracks ahead.");
                updateMovementModes();
                if (conn) sendSnapshot(conn);
                continue;
            }

            // subPhase 15: Player stalks up to distracted Brigand Outrider -> Fight #1!
            if (inst.subPhase == 15 && !inst.guardIds.empty())
            {
                if (auto* torin = world_.entity(inst.partnerId))
                    rwStepToward(*torin, {player->position.x + 1.4, player->position.y + 0.9}, 2.6, real);
                if (auto* g = world_.entity(inst.guardIds[0]))
                {
                    if (std::hypot(player->position.x - g->position.x, player->position.y - g->position.y) <= 3.4)
                    {
                        inst.subPhase = 16;
                        inst.phaseAt = nowT;
                        inst.playerLocked = true;
                        world_.cancelTravel(pid);
                        player->velocity = {};
                        player->path.clear();
                        g->facing = std::atan2(player->position.y - g->position.y, player->position.x - g->position.x);
                        tutorialShowCutscene(
                            inst, "rw_1_outrider_spot", "Brigand Outrider", g->id,
                            "/alert Hey—two of the wagon rats are still breathing! /anger Don't let 'em reach the creek!");
                        updateMovementModes();
                        if (conn) sendSnapshot(conn);
                    }
                }
                continue;
            }

            // subPhase 17: Watch Fight #1 resolution (retry safely on loss; loot horn on victory!)
            if (inst.subPhase == 17 && elapsed >= 1.0 && !world_.inBattle(pid))
            {
                const bool allDown = rwAllFoesDown(world_, inst.guardIds, inst.cellId);
                const bool playerLost = !allDown && (player->downedLeft > 0.0 || player->hurt >= 99.0);
                if (playerLost)
                {
                    rwEnsureBattleReady(*player);
                    if (auto* torin = world_.entity(inst.partnerId))
                    {
                        world_.reviveTutorialEntity(inst.partnerId, 85.0);
                        torin->dead = false; torin->posture = "standing"; torin->stamina = 100.0; torin->leaderId = pid;
                    }
                    for (const auto& gid : inst.guardIds)
                        if (auto* g = world_.entity(gid))
                        {
                            world_.reviveTutorialEntity(gid, 38.0);
                            g->dead = false; g->posture = "standing"; g->stamina = 40.0;
                        }
                    rwRepositionFoesNear(world_, *player, inst.guardIds);
                    inst.phaseAt = nowT;
                    if (!inst.guardIds.empty())
                        world_.startScriptedBattle(pid, inst.guardIds[0]);
                    if (conn)
                    {
                        system(conn, "Captain Torin drags you clear behind the boulder—catch your breath and strike again!");
                        sendSnapshot(conn);
                    }
                }
                else
                {
                    for (const auto& gid : inst.guardIds)
                    {
                        inst.downedGuards.insert(gid);
                        if (auto* g = world_.entity(gid)) { g->downedLeft = 999.0; g->state = "downed"; g->posture = "lying"; g->hurt = 100.0; }
                    }
                    world_.endTutorialBattle(pid);
                    rwEnsureBattleReady(*player);
                    inst.subPhase = 18;
                    inst.phaseAt = nowT;
                    inst.playerLocked = true;
                    tutorialShowCutscene(
                        inst, "rw_1_after_loot", "", "",
                        "From the downed outrider's belt you unclip a genuine Ridgemere Watch brass signal horn—its garrison number hastily filed away—along with a torn linen bandage reeking of winter-mint.",
                        {}, true);
                    updateMovementModes();
                    if (conn) sendSnapshot(conn);
                }
                continue;
            }

            // subPhase 20: Walk west to edge (x <= 4.5) -> Space 2 Creek Crossing!
            if (inst.subPhase == 20)
            {
                if (auto* torin = world_.entity(inst.partnerId))
                    rwStepToward(*torin, {player->position.x + 1.5, player->position.y + 0.5}, 2.8, real);
                if (player->position.x <= 4.8)
                {
                    const std::string fordCell = "inst_watch_ford_" + pid;
                    if (!world_.cell(fordCell))
                    {
                        world_.createInstanceCell(
                            fordCell, "The Rainward Road — Creek Crossing", buildCreekCrossingMap(),
                            true, Weather::Storm, 1.2, 0.45,
                            "Storm rain lashes the limestone creek ford as distant three-note Watch horns ring through the pines.");
                    }
                    const std::string oldRoad = inst.cellId;
                    if (!inst.partnerId.empty())
                        parties_.releaseCompanion(inst.partnerId);
                    const std::string torin2 = "inst_watch_torin2_" + pid;
                    const std::string ltId = "inst_watch_lt_" + pid;
                    const std::string r1Id = "inst_watch_raider1_" + pid;
                    const std::string r2Id = "inst_watch_raider2_" + pid;
                    {
                        Vec2 tSpot{25.5, 11.5}, lSpot{13.0, 10.8}, aSpot{14.2, 9.2}, bSpot{14.2, 12.6}, w{};
                        if (world_.findWalkableNear(fordCell, tSpot, w)) tSpot = w;
                        if (world_.findWalkableNear(fordCell, lSpot, w)) lSpot = w;
                        if (world_.findWalkableNear(fordCell, aSpot, w)) aSpot = w;
                        if (world_.findWalkableNear(fordCell, bSpot, w)) bSpot = w;
                        auto& tor = world_.addInstanceNpc(torin2, "Captain Torin Clayfoot", fordCell, tSpot, 3.14159,
                                                          watchWolfLook("watch_torin_clayfoot", true, "male"));
                        tor.age = 47; tor.hurt = 45.0; tor.strength = 36.0; tor.fightingSkill = 34.0;
                        auto& lt = world_.addInstanceNpc(ltId, "Brigand Lieutenant", fordCell, lSpot, 0.0,
                                                         watchWolfLook("watch_brigand_lt", true, "male"));
                        lt.age = 38; lt.strength = 78.0; lt.fightingSkill = 76.0; lt.stamina = 120.0;
                        auto& r1 = world_.addInstanceNpc(r1Id, "Brigand Pikeman", fordCell, aSpot, 0.0,
                                                         watchWolfLook("watch_raider_1", false, "male"));
                        r1.age = 30; r1.strength = 66.0; r1.fightingSkill = 64.0; r1.stamina = 100.0;
                        auto& r2 = world_.addInstanceNpc(r2Id, "Brigand Raider", fordCell, bSpot, 0.0,
                                                         watchWolfLook("watch_raider_2", false, "female"));
                        r2.age = 27; r2.strength = 64.0; r2.fightingSkill = 62.0; r2.stamina = 100.0;
                    }
                    Vec2 pSpot{24.0, 10.8}, pw{};
                    if (world_.findWalkableNear(fordCell, pSpot, pw)) pSpot = pw;
                    world_.cancelTravel(pid);
                    world_.teleport(pid, fordCell, pSpot.x, pSpot.y);
                    player->velocity = {};
                    player->path.clear();
                    player->facing = 3.14159;
                    parties_.addCompanion(pid, {torin2, pid, "story", 0, world_.calendarDays(), 0, false});

                    inst.step = 30;
                    inst.subPhase = 0;
                    inst.cellId = fordCell;
                    inst.partnerId = torin2;
                    inst.guardIds = {ltId, r1Id, r2Id};
                    inst.highlight.clear();
                    inst.hint.clear();
                    inst.playerLocked = true;
                    inst.phaseAt = nowT;
                    tutorialTriggerFade(inst, "in", "THE CREEK CROSSING", "The Rainward Road", 1200);
                    tutorialTriggerSound(inst, "bellToll", true, 12.0, 10.8);
                    if (oldRoad.rfind("inst_watch_", 0) == 0 && world_.cell(oldRoad))
                        world_.removeInstanceCell(oldRoad);
                    updateMovementModes();
                    if (conn) sendSnapshot(conn);
                }
                continue;
            }
        }

        // ----- SPACE 2 (step 30): Creek Crossing Ambush & Sacrifice -----
        if (inst.step == 30)
        {
            if (inst.subPhase == 0)
            {
                // Brigand Lieutenant & raiders stride onto the bridge toward player & Torin!
                if (inst.guardIds.size() >= 3)
                {
                    if (auto* lt = world_.entity(inst.guardIds[0])) rwStepToward(*lt, {19.5, 10.8}, 2.4, real);
                    if (auto* r1 = world_.entity(inst.guardIds[1])) rwStepToward(*r1, {20.2, 9.4}, 2.4, real);
                    if (auto* r2 = world_.entity(inst.guardIds[2])) rwStepToward(*r2, {20.2, 12.2}, 2.4, real);
                }
                if (elapsed >= 1.5)
                {
                    inst.subPhase = 1;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(
                        inst, "rw_2_horn_wave", "", "",
                        "A crisp three-note Ridgemere Watch rally horn rips through the storm! Three armored wolves step out of the pine rain onto the stone bridge, blocking the crossing.",
                        {}, true);
                    if (conn) sendSnapshot(conn);
                }
                continue;
            }
            if (inst.subPhase == 4 && elapsed >= 1.2 && !world_.inBattle(pid))
            {
                // Sacrifice sequence plays cleanly once the overwhelming fight concludes!
                world_.endTutorialBattle(pid);
                inst.subPhase = 5;
                inst.phaseAt = nowT;
                inst.playerLocked = true;
                tutorialShowCutscene(
                    inst, "rw_2_overwhelmed", "", "",
                    "Steel plates slam into your ribs as the brigand column closes in. Bleeding heavily, Captain Torin throws his broad shoulders straight across the lieutenant's jaws, shoving you over the muddy creek bank and clamping his waybill into your muzzle!",
                    {}, true);
                updateMovementModes();
                if (conn) sendSnapshot(conn);
                continue;
            }
            if (inst.subPhase == 7 && elapsed >= 2.2)
            {
                inst.subPhase = 8;
                inst.phaseAt = nowT;
                tutorialTriggerFade(inst, "title", "RUN AGAINST THE WORLD", "", 4600);
                if (conn) sendSnapshot(conn);
                continue;
            }
            if (inst.subPhase == 8 && elapsed >= 4.9)
            {
                // Transition to live world outside Ridgemere's Northgate (Space 3 Wake-Up)!
                const std::string oldFord = inst.cellId;
                if (!inst.partnerId.empty())
                    parties_.releaseCompanion(inst.partnerId);

                // Ensure starter kit + blood-stained waybill exist before waking!
                const auto* purse = world_.society().account(pid);
                if (!purse || Society::stockAll(*purse, "sealing_wax") <= 0)
                {
                    if (world_.society().canCreate(pid, "sealing_wax", 1))
                        world_.society().create(pid, "sealing_wax", 1, "Blood-Stained Wagon Waybill");
                }

                Vec2 wakeSpot{104.5, 160.5}, w{};
                if (world_.findWalkableNear("w_ridgemere_1_0", wakeSpot, w)) wakeSpot = w;
                world_.cancelTravel(pid);
                world_.teleport(pid, "w_ridgemere_1_0", wakeSpot.x, wakeSpot.y);
                player->velocity = {};
                player->path.clear();
                player->downedLeft = 0.0;
                player->state.clear();
                player->posture = "lying";
                player->hurt = 55.0;
                player->stamina = 65.0;
                player->speedCap = 0.5;
                player->injuries.clear();
                player->injuries.push_back({"watch_intro_shoulder", "acute", "cut_shoulder", "left", "blunt",
                                            "a brigand carriage pole", 3, 24.0, 24.0, world_.calendarDays(), false});

                inst.step = 31;
                inst.subPhase = 0;
                inst.cellId = "w_ridgemere_1_0";
                inst.partnerId.clear();
                inst.guardIds.clear();
                inst.playerLocked = true;
                inst.phaseAt = nowT;
                tutorialTriggerFade(inst, "in", "NORTHGATE ROAD — DAWN", "Ridgemere Outskirts", 1800);
                if (oldFord.rfind("inst_watch_", 0) == 0 && world_.cell(oldFord))
                    world_.removeInstanceCell(oldFord);
                updateMovementModes();
                if (conn) sendSnapshot(conn);
                continue;
            }
        }

        // ----- SPACE 3 (step 31): Injured Wake-Up Outside Northgate -----
        if (inst.step == 31)
        {
            if (inst.subPhase == 0 && elapsed >= 1.9)
            {
                player->posture = "standing";
                inst.subPhase = 1;
                inst.phaseAt = nowT;
                tutorialShowCutscene(
                    inst, "rw_3_wake_dots", "", "",
                    "Cold rain patters across Ridgemere's northern cobbles. You blink mud from your eyes as Northgate's grey stone arches loom out of the mist...",
                    {}, true);
                if (conn) sendSnapshot(conn);
                continue;
            }
            if (inst.subPhase == 3 && elapsed >= 3.5)
            {
                inst.subPhase = 4;
                inst.phaseAt = nowT;
                inst.playerLocked = true;
                world_.cancelTravel(pid);
                player->velocity = {};
                player->path.clear();
                inst.highlight = "character_btn";
                inst.highlightLabel = "Open Character (C) to check your roadside injuries";
                inst.hint = inst.highlightLabel;
                updateMovementModes();
                if (conn) sendSnapshot(conn);
                continue;
            }
        }
    }
}

// ============================================================================
// PART C: MAIN CAMPAIGN ACT LAUNCHER & DYNAMIC MARKER REFRESH
// ============================================================================
void Game::refreshWatchCampaignMarker(storylines::Storyline& q)
{
    if (q.steps.empty())
        return;
    const int act = currentWatchAct(&q);
    auto& st = q.steps[0];
    st.marker = {};
    if (act == 1)
    {
        if (!rwObDone(&q, 0))
            st.marker = watchLandmarkMarker("poi_lime_cart", "1.1 Search The Overturned Lime Cart (Rainward Road)", 22.0);
        else if (!rwObDone(&q, 1))
            st.marker = watchLandmarkMarker("poi_sump_fighting_pits", "1.2 Search The Sump Cellar Pits (Ridgemere Sump)", 18.0);
        else if (!rwObDone(&q, 2))
            st.marker = watchCellMarker("r2_the_knucklebones", "1.2 Confront Verrick Coalwhisker (The Knucklebones)", 14.0);
        else if (!rwObDone(&q, 3))
            st.marker = watchLandmarkMarker("poi_watchtower_keystone", "1.3 Examine The Oiled Flagstone (Hollow Watchtower)", 20.0);
        else if (!rwObDone(&q, 4))
            st.marker = watchNpcMarker("rm_platoon_sgt_bramwell", "1.3 Report to Sergeant Bramwell Ashpaw (Hollow Watchtower)", 16.0);
    }
    else if (act == 2)
    {
        if (!rwObDone(&q, 0))
            st.marker = watchCellMarker("r2_the_antechamber", "2.1 Petition Envoy Valen Greymantle (The Antechamber)", 16.0);
        else if (!rwObDone(&q, 1))
            st.marker = watchNpcMarker("rm_brand_mudridge", "2.2 Plant canary route with Quartermaster Brand Mudridge", 16.0);
        else if (!rwObDone(&q, 2))
            st.marker = watchNpcMarker("rm_bettany_ropegate", "2.2 Plant canary route with Desk Clerk Bettany Ropegate", 16.0);
        else if (!rwObDone(&q, 3))
            st.marker = watchNpcMarker("rm_bettany_nailley", "2.2 Plant canary route with Sergeant Bettany Nailley", 16.0);
        else if (!rwObDone(&q, 4))
            st.marker = watchLandmarkMarker("poi_north_signal_beacon", "2.3 Intercept the leaked route at The Frostwatch Signal Tower", 24.0);
        else if (!rwObDone(&q, 5))
            st.marker = watchCellMarker("r2_the_keep", "2.3 Inspect The Quartermaster's Desk inside The Watch Office", 14.0);
    }
    else if (act == 3)
    {
        if (!rwObDone(&q, 0))
            st.marker = watchCellMarker("r2_the_knucklebones", "3.1 Meet Kestrel Cinderpaw (The Knucklebones)", 14.0);
        else if (!rwObDone(&q, 1))
            st.marker = watchLandmarkMarker("poi_ne_fen_hearth", "3.2 Stronghold I: Burn Bog-Iron Smelting Mound (Sallow Fens)", 26.0);
        else if (!rwObDone(&q, 2))
            st.marker = watchLandmarkMarker("poi_canyon_tollbooth", "3.2 Stronghold II: Cut Water Cache at Sand-Strider Toll Post", 24.0);
        else if (!rwObDone(&q, 3))
            st.marker = watchLandmarkMarker("poi_rainwood_poacher_camp", "3.2 Stronghold III: Raid The Bracken Poacher Camp (Rainwood)", 24.0);
        else if (!rwObDone(&q, 4))
            st.marker = watchLandmarkMarker("poi_rainwood_poacher_camp", "3.3 Smell the sealed marching order at The Bracken Poacher Camp", 20.0);
    }
    else if (act == 4)
    {
        if (!rwObDone(&q, 0))
            st.marker = watchCellMarker("r2_the_keep", "4.1 Confront Surgeon Hale Willowbark (The Watch Office)", 14.0);
        else if (!rwObDone(&q, 1))
            st.marker = watchNpcMarker("rm_dagny_rustcot", "4.2 Rally Harbourmaster Dagny Rustcot", 16.0);
        else if (!rwObDone(&q, 2))
            st.marker = watchCellMarker("wildwood_trackers_lodge", "4.2 Rally Fenn Mossstride (Wildwood Trackers' Lodge)", 18.0);
        else if (!rwObDone(&q, 3))
            st.marker = watchLandmarkMarker("poi_ridgemere_main_gates", "4.3 Hold The Northgate Bridge & Palisade against Vane Ironfang!", 22.0);
        else if (!rwObDone(&q, 4))
            st.marker = watchCellMarker("r2_the_keep", "4.3 Verdict: Commander Slagmore (Trial) OR Envoy Valen (Execute)", 16.0);
    }
}

void Game::startWatchCampaignAct(Connection* c, const std::string& playerId, int act, bool announce)
{
    const std::string qId = "watch-campaign-" + playerId;
    storylines::Storyline* q = storylines_.find(qId);
    json::Value savedChoices = json::Value::object();
    if (const auto* bq = storylines_.find("watch-bridge-" + playerId); bq && bq->choices.isObject())
        for (const auto& [k, v] : bq->choices.fields())
            savedChoices.set(k, v);
    if (q && q->choices.isObject())
        for (const auto& [k, v] : q->choices.fields())
            savedChoices.set(k, v);

    storylines::Step st;
    auto addOb = [&](const std::string& kind, const std::string& line) {
        storylines::Objective ob;
        ob.kind = kind;
        ob.line = line;
        st.objectives.push_back(std::move(ob));
    };

    std::string actTitle, premise, banner;
    if (act == 1)
    {
        actTitle = "Ridgemere Watch — Act I: The Bleeding Perimeter";
        premise = "Disciplined brigands wearing stolen Watch steel and blowing Watch horns are raiding Ridgemere's roads. Uncover who is fencing Watch armor and identify the veteran leading them.";
        st.title = "Act I: The Bleeding Perimeter";
        st.text = "Meet Sergeant Bettany Nailley at The Overturned Lime Cart on the Rainward Road, trace the fence chalk through the Sump to Verrick Coalwhisker, then examine Hollow Watchtower's Oiled Flagstone and report to Sergeant Bramwell Ashpaw.";
        addOb("searched", "1.1 Mud and Iron: Search The Overturned Lime Cart with Sergeant Bettany Nailley.");
        addOb("searched", "1.2 The Sump Suspect: Search The Sump Cellar Pits for the Syndicate fence tally.");
        addOb("told", "1.2 The Sump Suspect: Confront Verrick Coalwhisker at The Knucklebones.");
        addOb("examined", "1.3 The Ghost of the Garrison: Examine The Oiled Flagstone at Hollow Watchtower.");
        addOb("told", "1.3 The Ghost of the Garrison: Report the notched officer badge to Sergeant Bramwell Ashpaw.");
        banner = "ACT I BEGUN: The Bleeding Perimeter — Ride out to The Overturned Lime Cart on the Rainward Road!";
    }
    else if (act == 2)
    {
        actTitle = "Ridgemere Watch — Act II: The Scent of Treason";
        premise = "Former Watch Captain Vane Ironfang is drilling a brigand army using secret patrol shifts leaked from inside Ridgemere Keep. Petition Envoy Valen, lay a three-officer canary trap, and smell out the mole.";
        st.title = "Act II: The Scent of Treason";
        st.text = "Petition Concord Envoy Valen Greymantle in The Antechamber, plant three separate fake convoy routes with Brand Mudridge, Bettany Ropegate, and Bettany Nailley in The Watch Office, intercept the ambush at Frostwatch Signal Tower, and inspect Brand's desk.";
        addOb("told", "2.1 Red Tape and White Cloaks: Petition Concord Envoy Valen Greymantle in The Antechamber.");
        addOb("told", "2.2 The Mole Hunt: Feed the Frostwatch North Pass route to Quartermaster Brand Mudridge.");
        addOb("told", "2.2 The Mole Hunt: Feed the Sallow Fens route to Desk Clerk Bettany Ropegate.");
        addOb("told", "2.2 The Mole Hunt: Feed the Ochre Canyon route to Watch Sergeant Bettany Nailley.");
        addOb("defeated", "2.3 Thunder in the Pass: Intercept the leaked ambush at The Frostwatch Signal Tower.");
        addOb("smelled", "2.3 The Scent-Log Twist: Inspect The Quartermaster's Scent-Logged Desk inside Ridgemere Keep.");
        banner = "ACT II BEGUN: The Scent of Treason — Petition Envoy Valen Greymantle in The Antechamber!";
    }
    else if (act == 3)
    {
        actTitle = "Ridgemere Watch — Act III: Cutting the Supply Lines";
        premise = "Quartermaster Brand was framed and murdered with a spare key—and his blotter smells of rare winter-mint balm. Strike an uneasy Sump truce with Kestrel Cinderpaw, crush Vane's three regional depots, and unmask the Keep's mole.";
        st.title = "Act III: Cutting the Supply Lines";
        st.text = "Meet Kestrel Cinderpaw at The Knucklebones for Vane's coded supply ledger, cripple his Swamp armory, Canyon water cache, and Rainwood prison camp in any order, then smell the sealed marching order at the Rainwood camp.";
        addOb("told", "3.1 Shadows in the Sump: Meet Kestrel Cinderpaw at The Knucklebones for Vane's supply ledger.");
        addOb("searched", "3.2 Stronghold I (Swamp Ruins): Burn the stolen armory at The Bog-Iron Smelting Mound.");
        addOb("searched", "3.2 Stronghold II (Desert Canyon): Cut the water cache at The Sand-Strider Toll Post.");
        addOb("searched", "3.2 Stronghold III (Rainwood): Raid The Bracken Poacher Camp alongside Sergeant Bramwell.");
        addOb("smelled", "3.3 The Unmasking: Smell the sealed marching order at The Bracken Poacher Camp.");
        banner = "ACT III BEGUN: Cutting the Supply Lines — Meet Kestrel Cinderpaw at The Knucklebones!";
    }
    else
    {
        actTitle = "Ridgemere Watch — Act IV: The Siege of Ridgemere";
        premise = "Chief Surgeon Hale Willowbark is the Keep's mole—and Commander Vane Ironfang's army is marching on Northgate Bridge. Confront Hale, rally the Wharf and Wildwood Trackers, hold the bridge, and decide Vane's fate.";
        st.title = "Act IV: The Siege of Ridgemere";
        st.text = "Confront Chief Surgeon Hale Willowbark inside Ridgemere Keep, rally Harbourmaster Dagny Rustcot and Fenn Mossstride, defeat Commander Vane Ironfang at Northgate Bridge & Palisade, and choose Public Trial (Corra Slagmore) or Field Execution (Envoy Valen).";
        addOb("told", "4.1 The Arrest: Confront Chief Surgeon Hale Willowbark inside The Watch Office.");
        addOb("told", "4.2 Rally the Realm: Enlist Harbourmaster Dagny Rustcot's Wharf defenders.");
        addOb("told", "4.2 Rally the Realm: Enlist Fenn Mossstride's Wildwood Trackers.");
        addOb("defeated", "4.3 The Battle at the Gates: Break Commander Vane Ironfang's army at Northgate Bridge.");
        addOb("told", "4.3 The Verdict: Choose Public Trial (Commander Corra Slagmore) OR Field Execution (Envoy Valen).");
        banner = "ACT IV BEGUN: The Siege of Ridgemere — Return to The Watch Office and confront Surgeon Hale Willowbark!";
    }

    if (!q)
    {
        storylines::Storyline fresh;
        fresh.id = qId;
        fresh.kind = "personal";
        fresh.source = "storykeeper";
        fresh.templateId = "camp-ridgemere-watch";
        fresh.owner = playerId;
        fresh.title = actTitle;
        fresh.premise = premise;
        fresh.state = "running";
        fresh.began = now();
        fresh.lastActivity = now();
        fresh.participants[playerId] = {now(), -1};
        fresh.tracking.insert(playerId);
        fresh.choices = std::move(savedChoices);
        fresh.steps.push_back(std::move(st));
        refreshWatchCampaignMarker(fresh);
        storylines_.add(std::move(fresh));
    }
    else
    {
        q->title = actTitle;
        q->premise = premise;
        q->state = "running";
        q->lastActivity = now();
        q->choices = std::move(savedChoices);
        q->steps.clear();
        q->steps.push_back(std::move(st));
        refreshWatchCampaignMarker(*q);
    }
    storylines_.touch();
    journalViews_.erase(playerId);
    record(StoryBook);
    if (c && announce)
    {
        system(c, banner);
        sendSnapshot(c);
    }
}

// ============================================================================
// Private Party-Shared Instanced Interiors & Set-Pieces (enterWatchCampaignInstance)
// ============================================================================
bool Game::enterWatchCampaignInstance(const std::string& playerId, const Door& door)
{
    const auto* targetCell = world_.cell(door.targetCell);
    if (!targetCell)
        return false;
    if (const auto tit = tutorials_.find(playerId); tit != tutorials_.end())
    {
        // If walking straight into a healer from Space 3 Wake-Up (subPhase >= 7), smoothly finish Space 3 and enter Bridge Stage 1!
        if (tit->second.step == 31 && tit->second.subPhase >= 7 && rwIsHealerTarget(targetCell->id, targetCell->name))
            finishWatchTutorial(clientOf(playerId), playerId, false);
        else
            return false;
    }

    const auto* party = parties_.of(playerId);
    const std::string groupKey = party ? party->id : playerId;

    auto findWatchBridgeNeeding = [&](std::size_t stage) -> storylines::Storyline* {
        auto check = [&](const std::string& who) -> storylines::Storyline* {
            auto* bq = storylines_.find("watch-bridge-" + who);
            if (!bq || bq->state != "running") return nullptr;
            if (stage == 0 && !rwObDone(bq, 0)) return bq;
            if (stage == 2 && rwObDone(bq, 0) && rwObDone(bq, 1) && !rwObDone(bq, 2)) return bq;
            return nullptr;
        };
        if (auto* q = check(playerId)) return q;
        if (party)
            for (const auto& m : party->members)
                if (auto* q = check(m)) return q;
        return nullptr;
    };

    auto findWatchCampaignNeeding = [&](int needAct) -> storylines::Storyline* {
        auto check = [&](const std::string& who) -> storylines::Storyline* {
            auto* q = storylines_.find("watch-campaign-" + who);
            if (q && q->state == "running" && currentWatchAct(q) == needAct) return q;
            return nullptr;
        };
        if (auto* q = check(playerId)) return q;
        if (party)
            for (const auto& m : party->members)
                if (auto* q = check(m)) return q;
        return nullptr;
    };

    // 1. Bridge Stage 1: 24/7 Private Healer Infirmary (ANY Ridgemere healer!) + Winter-Mint Balm Clue!
    if (rwIsHealerTarget(targetCell->id, targetCell->name))
    {
        if (findWatchBridgeNeeding(0))
        {
            const std::string instId = "inst_watch_bridge_heal_" + groupKey;
            const std::string healerId = "inst_watch_healer_" + instId;
            if (!world_.cell(instId))
            {
                if (!world_.cloneIndoorInstance(targetCell->id, instId))
                    return false;
                const auto* ic = world_.cell(instId);
                Vec2 hSpot = ic ? Vec2{ic->width * 0.52, ic->height * 0.38} : Vec2{6.0, 5.0};
                Vec2 wt{};
                if (world_.findWalkableNear(instId, hSpot, wt)) hSpot = wt;
                auto& h = world_.addInstanceNpc(healerId, "Infirmary Healer", instId, hSpot, 1.5708,
                                                watchWolfLook("watch_bridge_healer", true, "female"));
                h.age = 46;
                h.description = "A steady, keen-nosed Ridgemere healer tending lantern-lit infirmary cots.";
            }
            const auto* ic = world_.cell(instId);
            Vec2 pSpot = (door.arrival.x > 0.5 || door.arrival.y > 0.5)
                             ? door.arrival
                             : (ic ? Vec2{ic->width * 0.50, ic->height * 0.72} : Vec2{5.5, 7.5});
            Vec2 wt{};
            if (world_.findWalkableNear(instId, pSpot, wt)) pSpot = wt;
            world_.cancelTravel(playerId);
            world_.teleport(playerId, instId, pSpot.x, pSpot.y);

            TutorialInstance inst;
            inst.origin = "rw_bridge_heal";
            inst.title = "The Waybill and the Horn";
            inst.cellId = instId;
            inst.returnCell = targetCell->id;
            inst.returnPos = pSpot;
            inst.step = 32;
            inst.subPhase = 0; // Healer walks up cleanly in watchCampaignTick
            inst.totalSteps = 1;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.partnerId = healerId;
            tutorialTriggerFade(inst, "in", "RIDGEMERE INFIRMARY", "The Waybill and the Horn", 900);
            tutorials_[playerId] = std::move(inst);
            if (auto* p = world_.entity(playerId)) { p->velocity = {}; p->path.clear(); p->facing = -1.5708; }
            updateMovementModes();
            if (auto* c = clientOf(playerId)) sendSnapshot(c);
            return true;
        }
    }

    // 2. The Watch Office (r2_the_keep): Bridge Stage 3 Muster / Act 2.3b Desk Twist / Act 4.1 Hale Arrest / Act 4.3b Trial Finale!
    if (targetCell->id == "r2_the_keep")
    {
        // 2a. Bridge Stage 3: Private Watch Muster w/ Corra, Bettany, and Surgeon Hale Willowbark!
        if (findWatchBridgeNeeding(2))
        {
            const std::string instId = "inst_watch_bridge_keep_" + groupKey;
            const std::string corraId = "inst_watch_corra_" + instId;
            const std::string betId = "inst_watch_bet_" + instId;
            const std::string haleId = "inst_watch_hale_" + instId;
            if (!world_.cell(instId))
            {
                if (!world_.cloneIndoorInstance("r2_the_keep", instId))
                    return false;
                const Entity* lC = world_.entity("rm_corra_slagmore");
                const Entity* lB = world_.entity("rm_bettany_nailley");
                const Entity* lH = world_.entity("rm_watch_surgeon_hale");
                Vec2 cSpot{10.5, 9.0}, bSpot{8.2, 9.5}, hSpot{13.5, 7.5}, wt{};
                if (world_.findWalkableNear(instId, cSpot, wt)) cSpot = wt;
                if (world_.findWalkableNear(instId, bSpot, wt)) bSpot = wt;
                if (world_.findWalkableNear(instId, hSpot, wt)) hSpot = wt;
                auto& co = world_.addInstanceNpc(corraId, "Commander Corra Slagmore", instId, cSpot, -1.5708,
                                                 lC ? Appearance(*lC->appearance) : watchWolfLook("rm_corra_slagmore", true, "female"));
                co.age = lC ? lC->age : 50;
                auto& be = world_.addInstanceNpc(betId, "Watch Sergeant Bettany Nailley", instId, bSpot, -1.1,
                                                 lB ? Appearance(*lB->appearance) : watchWolfLook("rm_bettany_nailley", false, "female"));
                be.age = lB ? lB->age : 26;
                auto& ha = world_.addInstanceNpc(haleId, "Chief Surgeon Hale Willowbark", instId, hSpot, -2.0,
                                                 lH ? Appearance(*lH->appearance) : watchWolfLook("rm_watch_surgeon_hale", false, "male"));
                ha.age = lH ? lH->age : 44;
            }
            Vec2 pSpot{10.5, 5.5}, wt{};
            if (world_.findWalkableNear(instId, pSpot, wt)) pSpot = wt;
            world_.cancelTravel(playerId);
            world_.teleport(playerId, instId, pSpot.x, pSpot.y);

            TutorialInstance inst;
            inst.origin = "rw_bridge_keep";
            inst.title = "The Waybill and the Horn";
            inst.cellId = instId;
            inst.returnCell = "r2_the_keep";
            inst.returnPos = {10.5, 3.0};
            inst.step = 32;
            inst.subPhase = 0;
            inst.totalSteps = 1;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.partnerId = corraId;
            inst.crumId = betId;
            inst.verrickId = haleId;
            tutorialTriggerFade(inst, "in", "THE WATCH OFFICE", "Ridgemere Keep", 1000);
            tutorialShowCutscene(
                inst, "rw_bridge_keep_0", "Commander Corra Slagmore", corraId,
                "/stern Set that brass horn on the table, escort. /anger Scratched-out Third Garrison mark—that's the third raid this month where brigands carried our steel and knew our three-note recall.",
                {});
            tutorials_[playerId] = std::move(inst);
            if (auto* p = world_.entity(playerId)) { p->velocity = {}; p->path.clear(); p->facing = 1.5708; }
            updateMovementModes();
            if (auto* c = clientOf(playerId)) sendSnapshot(c);
            return true;
        }

        // 2b. Act 2.3b: Private Keep Lock-Room Desk Twist (Quartermaster Brand murdered + winter-mint blotter!)
        if (auto* q = findWatchCampaignNeeding(2); q && rwObDone(q, 4) && !rwObDone(q, 5))
        {
            const std::string instId = "inst_watch_desk_" + groupKey;
            const std::string corraId = "inst_watch_corra_" + instId;
            if (!world_.cell(instId))
            {
                if (!world_.cloneIndoorInstance("r2_the_keep", instId))
                    return false;
                const Entity* lC = world_.entity("rm_corra_slagmore");
                Vec2 cSpot{15.0, 7.5}, wt{};
                if (world_.findWalkableNear(instId, cSpot, wt)) cSpot = wt;
                auto& co = world_.addInstanceNpc(corraId, "Commander Corra Slagmore", instId, cSpot, -1.5708,
                                                 lC ? Appearance(*lC->appearance) : watchWolfLook("rm_corra_slagmore", true, "female"));
                co.age = lC ? lC->age : 50;
            }
            Vec2 pSpot{14.5, 5.5}, wt{};
            if (world_.findWalkableNear(instId, pSpot, wt)) pSpot = wt;
            world_.cancelTravel(playerId);
            world_.teleport(playerId, instId, pSpot.x, pSpot.y);

            TutorialInstance inst;
            inst.origin = "rw_2_3_desk";
            inst.title = "Act II: The Scent-Log Twist";
            inst.cellId = instId;
            inst.returnCell = "r2_the_keep";
            inst.returnPos = {14.0, 5.5};
            inst.step = 32;
            inst.subPhase = 0;
            inst.totalSteps = 1;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.partnerId = corraId;
            tutorialTriggerFade(inst, "in", "THE QUARTERMASTER'S DESK", "Ridgemere Keep", 1000);
            tutorialTriggerSound(inst, "doorRattle", true, 16.0, 6.0);
            tutorialShowCutscene(
                inst, "rw_2_3_desk_0", "Commander Corra Slagmore", corraId,
                "/sad Too late. We found Brand Mudridge cold beside his strongbox—knocked out from behind and smothered before he could cry out. /anger His lock wasn't forced; whoever took the North Pass slip used a brass spare key.",
                {});
            tutorials_[playerId] = std::move(inst);
            if (auto* p = world_.entity(playerId)) { p->velocity = {}; p->path.clear(); p->facing = 1.5708; }
            updateMovementModes();
            if (auto* c = clientOf(playerId)) sendSnapshot(c);
            return true;
        }

        // 2c. Act 4.1: Private Keep Confrontation with Chief Surgeon Hale Willowbark!
        if (auto* q = findWatchCampaignNeeding(4); q && !rwObDone(q, 0))
        {
            const std::string instId = "inst_watch_hale_" + groupKey;
            const std::string haleId = "inst_watch_hale_" + instId;
            const std::string corraId = "inst_watch_corra_" + instId;
            const std::string betId = "inst_watch_bet_" + instId;
            if (!world_.cell(instId))
            {
                if (!world_.cloneIndoorInstance("r2_the_keep", instId))
                    return false;
                const Entity* lH = world_.entity("rm_watch_surgeon_hale");
                const Entity* lC = world_.entity("rm_corra_slagmore");
                const Entity* lB = world_.entity("rm_bettany_nailley");
                Vec2 hSpot{7.0, 6.5}, cSpot{9.5, 4.0}, bSpot{11.5, 4.0}, wt{};
                if (world_.findWalkableNear(instId, hSpot, wt)) hSpot = wt;
                if (world_.findWalkableNear(instId, cSpot, wt)) cSpot = wt;
                if (world_.findWalkableNear(instId, bSpot, wt)) bSpot = wt;
                auto& ha = world_.addInstanceNpc(haleId, "Chief Surgeon Hale Willowbark", instId, hSpot, -0.5,
                                                 lH ? Appearance(*lH->appearance) : watchWolfLook("rm_watch_surgeon_hale", false, "male"));
                ha.age = lH ? lH->age : 44;
                auto& co = world_.addInstanceNpc(corraId, "Commander Corra Slagmore", instId, cSpot, 2.2,
                                                 lC ? Appearance(*lC->appearance) : watchWolfLook("rm_corra_slagmore", true, "female"));
                co.age = lC ? lC->age : 50;
                auto& be = world_.addInstanceNpc(betId, "Watch Sergeant Bettany Nailley", instId, bSpot, 2.5,
                                                 lB ? Appearance(*lB->appearance) : watchWolfLook("rm_bettany_nailley", false, "female"));
                be.age = lB ? lB->age : 26;
            }
            Vec2 pSpot{9.0, 6.2}, wt{};
            if (world_.findWalkableNear(instId, pSpot, wt)) pSpot = wt;
            world_.cancelTravel(playerId);
            world_.teleport(playerId, instId, pSpot.x, pSpot.y);

            TutorialInstance inst;
            inst.origin = "rw_4_1_hale";
            inst.title = "Act IV: The Mole in the Keep";
            inst.cellId = instId;
            inst.returnCell = "r2_the_keep";
            inst.returnPos = {10.5, 3.5};
            inst.step = 32;
            inst.subPhase = 0;
            inst.totalSteps = 1;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.verrickId = haleId;
            inst.partnerId = corraId;
            inst.crumId = betId;
            tutorialTriggerFade(inst, "in", "THE MOLE IN THE KEEP", "Ridgemere Keep", 1000);
            tutorialTriggerSound(inst, "doorRattle", true, 10.5, 1.0);
            tutorialShowCutscene(
                inst, "rw_4_1_hale_0", "Chief Surgeon Hale Willowbark", haleId,
                "/surprise Deputy? Commander—what's happened? /anxious Why are Sergeant Nailley's claws on the iron latch?",
                {});
            tutorials_[playerId] = std::move(inst);
            if (auto* p = world_.entity(playerId)) { p->velocity = {}; p->path.clear(); p->facing = 3.14159; }
            updateMovementModes();
            if (auto* c = clientOf(playerId)) sendSnapshot(c);
            return true;
        }

        // 2d. Act 4.3b Path A: Private Trial Finale inside Ridgemere Keep (24/7 accessible via real door OR talking to Corra!)
        if (auto* q = findWatchCampaignNeeding(4); q && rwObDone(q, 3) && !rwObDone(q, 4))
        {
            const std::string instId = "inst_watch_finale_trial_" + groupKey;
            const std::string corraId = "inst_watch_corra_" + instId;
            const std::string orlaId = "inst_watch_orla_" + instId;
            const std::string betId = "inst_watch_bet_" + instId;
            if (!world_.cell(instId))
            {
                if (!world_.cloneIndoorInstance("r2_the_keep", instId))
                    return false;
                const Entity* lC = world_.entity("rm_corra_slagmore");
                const Entity* lO = world_.entity("rm_orla_rainworth");
                const Entity* lB = world_.entity("rm_bettany_nailley");
                Vec2 cSpot{10.5, 9.0}, oSpot{8.2, 8.2}, bSpot{12.8, 8.2}, wt{};
                if (world_.findWalkableNear(instId, cSpot, wt)) cSpot = wt;
                if (world_.findWalkableNear(instId, oSpot, wt)) oSpot = wt;
                if (world_.findWalkableNear(instId, bSpot, wt)) bSpot = wt;
                auto& co = world_.addInstanceNpc(corraId, "Commander Corra Slagmore", instId, cSpot, -1.5708,
                                                 lC ? Appearance(*lC->appearance) : watchWolfLook("rm_corra_slagmore", true, "female"));
                co.age = lC ? lC->age : 50;
                auto& orl = world_.addInstanceNpc(orlaId, "Orla Rainworth", instId, oSpot, -1.1,
                                                  lO ? Appearance(*lO->appearance) : watchWolfLook("rm_orla_rainworth", false, "female"));
                orl.age = lO ? lO->age : 37;
                auto& be = world_.addInstanceNpc(betId, "Watch Sergeant Bettany Nailley", instId, bSpot, -2.0,
                                                 lB ? Appearance(*lB->appearance) : watchWolfLook("rm_bettany_nailley", false, "female"));
                be.age = lB ? lB->age : 26;
            }
            Vec2 pSpot{10.5, 6.0}, wt{};
            if (world_.findWalkableNear(instId, pSpot, wt)) pSpot = wt;
            world_.cancelTravel(playerId);
            world_.teleport(playerId, instId, pSpot.x, pSpot.y);

            TutorialInstance inst;
            inst.origin = "rw_4_verdict_trial";
            inst.title = "Act IV: Defender of Ridgemere's Gates";
            inst.cellId = instId;
            inst.returnCell = "r2_the_keep";
            inst.returnPos = {10.5, 3.5};
            inst.step = 32;
            inst.subPhase = 0;
            inst.totalSteps = 1;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.partnerId = corraId;
            inst.crumId = orlaId;
            inst.verrickId = betId;
            tutorialTriggerFade(inst, "in", "THE PUBLIC TRIAL", "Ridgemere Keep", 1100);
            tutorialShowCutscene(
                inst, "rw_4_trial_confirm", "Commander Corra Slagmore", corraId,
                "/stern Vane Ironfang sits in irons beneath our banners, deputy. Once we open these doors to the public court, there's no taking back what his testimony puts in the Council record. Are you ready to seal his trial?",
                {"\"Open the court, Commander. Let all of Ridgemere hear the truth—and judge him by law.\"",
                 "\"Hold a moment—I want to weigh Envoy Valen's demand first.\""});
            tutorials_[playerId] = std::move(inst);
            if (auto* p = world_.entity(playerId)) { p->velocity = {}; p->path.clear(); p->facing = 1.5708; }
            updateMovementModes();
            if (auto* c = clientOf(playerId)) sendSnapshot(c);
            return true;
        }
    }

    // 3. The Palace Antechamber (r2_the_antechamber): Act 2.1 Envoy Petition / Act 4.3b Field Execution Finale!
    if (targetCell->id == "r2_the_antechamber")
    {
        if (auto* q = findWatchCampaignNeeding(2); q && !rwObDone(q, 0))
        {
            const std::string instId = "inst_watch_envoy_" + groupKey;
            const std::string valenId = "inst_watch_valen_" + instId;
            if (!world_.cell(instId))
            {
                if (!world_.cloneIndoorInstance("r2_the_antechamber", instId))
                    return false;
                const Entity* lV = world_.entity("rm_concord_envoy_valen");
                Vec2 vSpot{16.0, 9.5}, wt{};
                if (world_.findWalkableNear(instId, vSpot, wt)) vSpot = wt;
                auto& va = world_.addInstanceNpc(valenId, "Envoy Valen Greymantle", instId, vSpot, -1.5708,
                                                 lV ? Appearance(*lV->appearance) : watchWolfLook("rm_concord_envoy_valen", false, "male"));
                va.age = lV ? lV->age : 41;
            }
            Vec2 pSpot{16.0, 6.2}, wt{};
            if (world_.findWalkableNear(instId, pSpot, wt)) pSpot = wt;
            world_.cancelTravel(playerId);
            world_.teleport(playerId, instId, pSpot.x, pSpot.y);

            TutorialInstance inst;
            inst.origin = "rw_2_1_envoy";
            inst.title = "Act II: Red Tape and White Cloaks";
            inst.cellId = instId;
            inst.returnCell = "r2_the_antechamber";
            inst.returnPos = {19.0, 3.0};
            inst.step = 32;
            inst.subPhase = 0;
            inst.totalSteps = 1;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.partnerId = valenId;
            tutorialTriggerFade(inst, "in", "THE PALACE ANTECHAMBER", "Ridgemere Heights", 1000);
            tutorialShowCutscene(
                inst, "rw_2_1_envoy_0", "Envoy Valen Greymantle", valenId,
                "/indignant Commander Slagmore sends an auxiliary deputy to beg Concord steel over road-robbers? /stern Ridgemere collects its own market tolls; let Ridgemere police its own ditches. The Upper Accord will not waste sworn companies on a disgraced ex-captain.",
                {"\"You're the ones who gutted his garrison's pensions and put starving veterans on the road, Envoy.\"",
                 "\"Noted, Envoy. I'll log your refusal in Commander Slagmore's official ledger so the Council knows where the Concord stood.\""});
            tutorials_[playerId] = std::move(inst);
            if (auto* p = world_.entity(playerId)) { p->velocity = {}; p->path.clear(); p->facing = 1.5708; }
            updateMovementModes();
            if (auto* c = clientOf(playerId)) sendSnapshot(c);
            return true;
        }

        if (auto* q = findWatchCampaignNeeding(4); q && rwObDone(q, 3) && !rwObDone(q, 4))
        {
            const std::string instId = "inst_watch_finale_exec_" + groupKey;
            const std::string valenId = "inst_watch_valen_" + instId;
            const std::string betId = "inst_watch_bet_" + instId;
            if (!world_.cell(instId))
            {
                if (!world_.cloneIndoorInstance("r2_the_antechamber", instId))
                    return false;
                const Entity* lV = world_.entity("rm_concord_envoy_valen");
                const Entity* lB = world_.entity("rm_bettany_nailley");
                Vec2 vSpot{16.0, 9.5}, bSpot{13.5, 7.2}, wt{};
                if (world_.findWalkableNear(instId, vSpot, wt)) vSpot = wt;
                if (world_.findWalkableNear(instId, bSpot, wt)) bSpot = wt;
                auto& va = world_.addInstanceNpc(valenId, "Envoy Valen Greymantle", instId, vSpot, -1.5708,
                                                 lV ? Appearance(*lV->appearance) : watchWolfLook("rm_concord_envoy_valen", false, "male"));
                va.age = lV ? lV->age : 41;
                auto& be = world_.addInstanceNpc(betId, "Watch Sergeant Bettany Nailley", instId, bSpot, 0.3,
                                                 lB ? Appearance(*lB->appearance) : watchWolfLook("rm_bettany_nailley", false, "female"));
                be.age = lB ? lB->age : 26;
            }
            Vec2 pSpot{16.0, 6.2}, wt{};
            if (world_.findWalkableNear(instId, pSpot, wt)) pSpot = wt;
            world_.cancelTravel(playerId);
            world_.teleport(playerId, instId, pSpot.x, pSpot.y);

            TutorialInstance inst;
            inst.origin = "rw_4_verdict_exec";
            inst.title = "Act IV: Iron Paw of the Watch";
            inst.cellId = instId;
            inst.returnCell = "r2_the_antechamber";
            inst.returnPos = {19.0, 3.0};
            inst.step = 32;
            inst.subPhase = 0;
            inst.totalSteps = 1;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.partnerId = valenId;
            inst.crumId = betId;
            tutorialTriggerFade(inst, "in", "THE FIELD VERDICT", "The Palace Antechamber", 1100);
            tutorialShowCutscene(
                inst, "rw_4_exec_confirm", "Envoy Valen Greymantle", valenId,
                "/stern You carry Vane Ironfang's scarred officer helm strapped to your satchel, deputy. Sign my field-execution writ now and this mutiny ends quietly—no seditious courtroom speeches. Do you deliver his fate to the Concord?",
                {"\"Sign the writ, Envoy. Mutiny ends on the bridge—not on a soapbox.\"",
                 "\"Hold—I want to bring Vane before Commander Slagmore for public trial instead.\""});
            tutorials_[playerId] = std::move(inst);
            if (auto* p = world_.entity(playerId)) { p->velocity = {}; p->path.clear(); p->facing = 1.5708; }
            updateMovementModes();
            if (auto* c = clientOf(playerId)) sendSnapshot(c);
            return true;
        }
    }

    return false;
}

// ============================================================================
// Dialogue Entry Hook (Bridge + Acts I-IV + All 3 Outpost Cases)
// ============================================================================
bool Game::tryWatchCampaignTalk(Connection* c, const std::string& playerId, const std::string& npcId)
{
    if (tutorials_.count(playerId))
        return false;
    const auto* npc = world_.entity(npcId);
    if (!npc)
        return false;

    // ------------------------------------------------------------------
    // PART B: BRIDGE QUEST ("The Waybill and the Horn")
    // ------------------------------------------------------------------
    if (auto* bq = storylines_.find("watch-bridge-" + playerId); bq && bq->state == "running")
    {
        if (npcId == "rm_orla_rainworth" && rwObDone(bq, 0) && !rwObDone(bq, 1))
        {
            startWatchScene(
                c, playerId, "rw_bridge_orla", "The Waybill and the Horn",
                npc->name, npcId,
                "/surprise Wait—that's Captain Torin's grain-and-lime waybill... /sad Bright One keep him. He pulled my wagons through three winters without losing a single sack—and they butchered him on the Rainward Road?",
                {"\"He threw himself across their officer so I could bring this home. Keep your hazard coin—send it to Torin's kin.\"",
                 "\"I took a scratched Watch horn off one of them. I'll take the escort pay so I can stay on my paws and hunt them down.\""},
                false, npcId);
            return true;
        }
        if (rwIsCorraNpc(npc, npcId) && rwObDone(bq, 0) && rwObDone(bq, 1) && !rwObDone(bq, 2))
        {
            Door fakeDoor;
            fakeDoor.targetCell = "r2_the_keep";
            fakeDoor.cellId = "w_ridgemere_1_1";
            fakeDoor.arrival = {10.5, 5.5};
            if (enterWatchCampaignInstance(playerId, fakeDoor))
                return true;
        }
    }

    auto* q = storylines_.find("watch-campaign-" + playerId);
    const int act = (q && q->state == "running") ? currentWatchAct(q) : 0;

    // ------------------------------------------------------------------
    // PRIORITY 1: ACTIVE SIDEQUEST TURN-INS & CONFRONTATIONS (ALWAYS BEFORE OFFERS!)
    // ------------------------------------------------------------------
    if (auto* sq1 = storylines_.find("watch-side-mire-" + playerId); sq1 && sq1->state == "running")
    {
        if (npcId == "rm_fen_tavern_morg" && rwObDone(sq1, 0) && !rwObDone(sq1, 1))
        {
            startWatchScene(
                c, playerId, "rw_sq1_morg", "Outpost Case: The Mire Ripper",
                npc->name, npcId,
                "/fear Don't—they stumbled straight onto my bog-still! If the Watch took my mash barrels, I'd be ruined! /desperation I only laced their cups to put them asleep—I didn't mean for the nightshade to stop their hearts!",
                {"Clap irons on Morg cleanly and march him straight to Bailiff Korin Fen.",
                 "Kick his poisoned still into the bog first so nobody else drinks from it, then haul him in."},
                false, npcId);
            return true;
        }
        if (npcId == "rm_bailiff_korin_fen" && rwObDone(sq1, 1) && !rwObDone(sq1, 2))
        {
            const bool smashed = rwChoice(sq1, "mire_method") == "smash";
            const std::string line = smashed
                ? "/satisfied Poisoned mash barrels dumped in the peat and the real killer in irons—you just saved an innocent Quickened wolf from a torch mob, deputy! /happy Take forty copper and carry Fenshore's thanks."
                : "/satisfied Poisoned moonshine, not a Maverick—clean arrest, deputy! You just saved an innocent wolf from a torch mob. /happy Take forty copper and carry Fenshore's thanks.";
            startWatchScene(
                c, playerId, "rw_sq1_turnin", "Outpost Case: The Mire Ripper",
                npc->name, npcId,
                line,
                {},
                false, npcId);
            return true;
        }
    }
    if (auto* sq2 = storylines_.find("watch-side-sand-" + playerId); sq2 && sq2->state == "running")
    {
        if (npcId == "rm_caravan_darek_ochre" && rwObDone(sq2, 1) && !rwObDone(sq2, 2))
        {
            startWatchScene(
                c, playerId, "rw_sq2_turnin", "Outpost Case: The Sand-Strider Toll",
                npc->name, npcId,
                "/happy Double columns, sergeant signatures and all—that cleans the whole Ochre pass! /satisfied Take forty-five copper, deputy; every caravan bound for Ridgemere owes you clear wheels.",
                {},
                false, npcId);
            return true;
        }
    }
    if (auto* sq3 = storylines_.find("watch-side-harvest-" + playerId); sq3 && sq3->state == "running")
    {
        if (npcId == "rm_factor_maren_sunfield" && rwObDone(sq3, 0) && !rwObDone(sq3, 1))
        {
            const bool mercy = rwChoice(sq3, "harvest") == "mercy";
            const std::string line = mercy
                ? "/sad Double Heights taxes and Vane's outriders squeezing hungry farmers from the other side... /satisfied Leaving half their winter barley and logging an emergency relief petition with Commander Slagmore was the wisest call you could make. Take thirty-five copper."
                : "/concern Every stolen grain sack back in the Watch ledger, though Oswin's cellar will run thin before spring. /normal Still, you broke Vane's grain pipeline cleanly—take thirty-five copper, deputy.";
            startWatchScene(
                c, playerId, "rw_sq3_turnin", "Outpost Case: The Harvest Rustlers",
                npc->name, npcId,
                line,
                {},
                false, npcId);
            return true;
        }
    }

    // ------------------------------------------------------------------
    // PRIORITY 2: MAIN CAMPAIGN ACTS I-IV DIALOGUE
    // ------------------------------------------------------------------
    if (act == 1)
    {
        if (npcId == "rm_sump_broker_verrick" && rwObDone(q, 1) && !rwObDone(q, 2))
        {
            startWatchScene(
                c, playerId, "rw_1_2_verrick", "Act I: The Sump Suspect",
                npc->name, npcId,
                "/amused A shiny new Watch brassard stepping into The Knucklebones? Careful where you set your paws, deputy—the floor gets slick after dark. /doubt What brings Commander Slagmore's fresh recruit to my bar?",
                {"Slam the chalk tally down: \"Watch patrol schedules under Knucklebones chalk, Verrick. Talk, or I bring twenty constables through that door.\"",
                 "Slide the slate across quietly: \"Brigands in Watch armor are bleeding both our roads dry. Tell me who sold them these routes and we keep this between us.\""},
                false, npcId);
            return true;
        }
        if (npcId == "rm_platoon_sgt_bramwell" && rwObDone(q, 3) && !rwObDone(q, 4))
        {
            startWatchScene(
                c, playerId, "rw_1_3_bramwell", "Act I: The Ghost of the Garrison",
                npc->name, npcId,
                "/surprise Bright One's mercy... where did you pull that notched badge? /sad Only one wolf in the Watch ever carried three scarred stripes—Captain Vane Ironfang. Held the western pass six winters straight until the Concord slashed our wounded veterans' pensions and drummed him out.",
                {},
                false, npcId);
            return true;
        }
    }

    if (act == 2)
    {
        if (rwIsValenNpc(npc, npcId) && !rwObDone(q, 0))
        {
            Door fakeDoor;
            fakeDoor.targetCell = "r2_the_antechamber";
            fakeDoor.cellId = "w_ridgemere_1_1";
            fakeDoor.arrival = {16.0, 6.2};
            if (enterWatchCampaignInstance(playerId, fakeDoor))
                return true;
        }
        if (rwObDone(q, 0) && !rwObDone(q, 4))
        {
            if (npcId == "rm_brand_mudridge" && !rwObDone(q, 1))
            {
                startWatchScene(
                    c, playerId, "rw_2_2_brand", "Act II: The Mole Hunt",
                    npc->name, npcId,
                    "/concern Quietly, deputy—you've got Commander Slagmore's dispatch? /anxious The Frostwatch North Pass wagon leaves before dawn tomorrow... I'll lock the route straight into my iron desk drawer until muster.",
                    {},
                    false, npcId);
                return true;
            }
            if (npcId == "rm_bettany_ropegate" && !rwObDone(q, 2))
            {
                startWatchScene(
                    c, playerId, "rw_2_2_ropegate", "Act II: The Mole Hunt",
                    npc->name, npcId,
                    "/doubt Sealed route for the Sallow Fens causeway? Strange—we haven't sent pay-chests through the peat in two years. /stern Still, I'll file it under Commander Slagmore's wax and keep my lips shut.",
                    {},
                    false, npcId);
                return true;
            }
            if (npcId == "rm_bettany_nailley" && !rwObDone(q, 3))
            {
                startWatchScene(
                    c, playerId, "rw_2_2_nailley", "Act II: The Mole Hunt",
                    npc->name, npcId,
                    "/amused Let me guess—Ochre Canyon relief road at midnight, sealed eyes-only? /stern You and Corra are running a canary trap on your own officers, aren't you?",
                    {},
                    false, npcId);
                return true;
            }
        }
    }

    if (act == 3)
    {
        if (npcId == "rm_sump_lieutenant_kestrel" && !rwObDone(q, 0))
        {
            const bool dealt = rwChoice(q, "act1_verrick") == "deal";
            const std::string opener = dealt
                ? "/amused Well, well—the one badge in Ridgemere who knows how to talk without kicking over chairs. /normal Verrick told me you'd be back. Vane Ironfang's brigands just torched two of our river skiffs—so yes, I've got his three regional supply depots right here."
                : "/indignant First you wave a Watch warrant in Verrick's face, now you want Syndicate ink? /amused Lucky for you, Vane's raiders started robbing our piers too—so I'm willing to deal.";
            startWatchScene(
                c, playerId, "rw_3_1_kestrel", "Act III: Shadows in the Sump",
                npc->name, npcId,
                opener,
                {},
                false, npcId);
            return true;
        }
    }

    if (act == 4)
    {
        if ((rwIsHaleNpc(npc, npcId) || rwIsCorraNpc(npc, npcId)) && !rwObDone(q, 0))
        {
            Door fakeDoor;
            fakeDoor.targetCell = "r2_the_keep";
            fakeDoor.cellId = "w_ridgemere_1_1";
            fakeDoor.arrival = {9.0, 6.2};
            if (enterWatchCampaignInstance(playerId, fakeDoor))
                return true;
        }
        if (npcId == "rm_dagny_rustcot" && rwObDone(q, 0) && !rwObDone(q, 1))
        {
            startWatchScene(
                c, playerId, "rw_4_2_dagny", "Act IV: Rally the Realm",
                npc->name, npcId,
                "/stern A former Watch Captain marching on Northgate? /anger If the bridge falls, my Wharf piers burn before midnight. Every dockside guard with an iron pike is already strapping paw-guards.",
                {},
                false, npcId);
            return true;
        }
        if (npcId == "rm_tracker_warden_fenn" && rwObDone(q, 0) && !rwObDone(q, 2))
        {
            startWatchScene(
                c, playerId, "rw_4_2_fenn", "Act IV: Rally the Realm",
                npc->name, npcId,
                "/doubt Ridgemere Watch asking the Wildwood Trackers for steel? Must be real wolves at the gate this time. /stern Bramwell sent word you freed those recruits in Rainwood.",
                {},
                false, npcId);
            return true;
        }
        if (rwObDone(q, 3) && !rwObDone(q, 4))
        {
            if (rwIsCorraNpc(npc, npcId))
            {
                Door fakeDoor;
                fakeDoor.targetCell = "r2_the_keep";
                fakeDoor.cellId = "w_ridgemere_1_1";
                fakeDoor.id = "watch_verdict_trial";
                if (enterWatchCampaignInstance(playerId, fakeDoor))
                    return true;
            }
            if (rwIsValenNpc(npc, npcId))
            {
                Door fakeDoor;
                fakeDoor.targetCell = "r2_the_antechamber";
                fakeDoor.cellId = "w_ridgemere_1_1";
                fakeDoor.id = "watch_verdict_exec";
                if (enterWatchCampaignInstance(playerId, fakeDoor))
                    return true;
            }
        }
    }

    // ------------------------------------------------------------------
    // PRIORITY 3: DIRECT ACT I OFFER (Non-Escort Players via Commander Corra!)
    // Guarded against shadowing Sump Act 3.1a & Keepers SQ1!
    // ------------------------------------------------------------------
    const auto* bqRunning = storylines_.find("watch-bridge-" + playerId);
    const auto* sumpQ = storylines_.find("sump-campaign-" + playerId);
    const bool sumpNeedsCorra = sumpQ && sumpQ->state == "running" && !sumpQ->steps.empty() &&
                                sumpQ->steps[0].title.find("Act III") != std::string::npos && !rwObDone(sumpQ, 0);
    const auto* keepSq1 = storylines_.find("keepers-side-confessional-" + playerId);
    const bool keepNeedsCorra = keepSq1 && keepSq1->state == "running" && !rwObDone(keepSq1, 0);
    if (rwIsCorraNpc(npc, npcId) && !q && !(bqRunning && bqRunning->state == "running") &&
        !sumpNeedsCorra && !keepNeedsCorra)
    {
        startWatchScene(
            c, playerId, "rw_start_act1", "Ridgemere Watch",
            npc->name, npcId,
            "/stern Another supply wagon was hit north of the walls—luxury cargo left in the mud, only Watch armor and signal horns stripped! /normal I need sharp eyes and steady paws riding with Sergeant Nailley. Will you take a Watch deputy brassard?",
            {"\"Pin the brassard, Commander. I'll ride out to The Overturned Lime Cart.\"",
             "\"Not right now, Commander.\""},
            false, npcId);
        return true;
    }

    // ------------------------------------------------------------------
    // PRIORITY 4: ALL 3 OUTPOST CASES (Unlocked from Act II onward OR post-completion!)
    // Guarded against shadowing Sump Act II local contacts & Warden SQ2 Maren!
    // ------------------------------------------------------------------
    const bool casesOpen = q && (act >= 2 || q->state == "completed");
    if (casesOpen)
    {
        const bool sumpAct2 = sumpQ && sumpQ->state == "running" && !sumpQ->steps.empty() &&
                              sumpQ->steps[0].title.find("Act II") != std::string::npos;
        const auto* wardSq2 = storylines_.find("warden-side-census-" + playerId);
        const bool wardNeedsMaren = wardSq2 && wardSq2->state == "running" && rwObDone(wardSq2, 0) && !rwObDone(wardSq2, 1);

        if (npcId == "rm_bailiff_korin_fen" && !storylines_.find("watch-side-mire-" + playerId) && !sumpAct2)
        {
            startWatchScene(
                c, playerId, "rw_sq1_offer", "Outpost Case: The Mire Ripper",
                npc->name, npcId,
                "/concern Three travelers dragged out of the reeds this week, deputy—and half of Fenshore is howling to lynch a quiet Quickened wolf living down the marsh. /stern Put your nose along The Drowned Peat Boardwalk before a mob murders an innocent wolf.",
                {"\"Mark the boardwalk—I'll track down the real Mire Ripper.\"",
                 "\"Not right now, Bailiff.\""},
                false, npcId);
            return true;
        }
        if (npcId == "rm_caravan_darek_ochre" && !storylines_.find("watch-side-sand-" + playerId) && !sumpAct2)
        {
            startWatchScene(
                c, playerId, "rw_sq2_offer", "Outpost Case: The Sand-Strider Toll",
                npc->name, npcId,
                "/indignant A Watch badge on the canyon road—finally! /anger The Sand-Strider boss bought out the local Watch squad and slapped a triple toll on every water cart. Inspect that crooked toll post and break his grip!",
                {"\"I'll examine The Sand-Strider Toll Post and clean out that squad.\"",
                 "\"Maybe later, Caravan-Master.\""},
                false, npcId);
            return true;
        }
        if (npcId == "rm_factor_maren_sunfield" && !storylines_.find("watch-side-harvest-" + playerId) && !sumpAct2 && !wardNeedsMaren)
        {
            startWatchScene(
                c, playerId, "rw_sq3_offer", "Outpost Case: The Harvest Rustlers",
                npc->name, npcId,
                "/concern Grain sacks keep vanishing from three ridge farms toward The Burnt Windmill Ring—yet not a single farmer will file a Watch report. /doubt Go search that ruined mill and find out who's frightening my growers.",
                {"\"I'll search The Burnt Windmill Ring and see what's really going on.\"",
                 "\"Not right now, Factor.\""},
                false, npcId);
            return true;
        }
    }

    return false;
}

// ============================================================================
// POI Interaction Hook (Consumes Watch POIs cleanly before generic POI popup!)
// ============================================================================
bool Game::onWatchCampaignPoi(Connection* c, const std::string& playerId, const std::string& action, const std::string& lmId)
{
    if (tutorials_.count(playerId))
        return false;
    auto* player = world_.entity(playerId);
    if (!player)
        return false;
    if (action != "examine_poi" && action != "search_poi" && action != "smell_poi")
        return false;

    auto* q = storylines_.find("watch-campaign-" + playerId);
    const int act = (q && q->state == "running") ? currentWatchAct(q) : 0;

    // --- ACT I POIs ---
    if (act == 1)
    {
        if (lmId == "poi_lime_cart" && !rwObDone(q, 0))
        {
            const std::string betId = "inst_watch_cart_bet_" + playerId;
            const std::string f1Id = "inst_watch_cart1_" + playerId;
            const std::string f2Id = "inst_watch_cart2_" + playerId;
            const Entity* lB = world_.entity("rm_bettany_nailley");
            Vec2 base = player->position;
            Vec2 bSpot{base.x - 1.5, base.y + 0.8}, g1{base.x + 1.8, base.y - 0.6}, g2{base.x + 1.8, base.y + 1.1}, wt{};
            if (!world_.entity(betId))
            {
                if (world_.findWalkableNear(player->cellId, bSpot, wt)) bSpot = wt;
                auto& b = world_.addInstanceNpc(betId, "Watch Sergeant Bettany Nailley", player->cellId, bSpot, 0.0,
                                                lB ? Appearance(*lB->appearance) : watchWolfLook("rm_bettany_nailley", false, "female"));
                b.age = 26; b.strength = 46; b.fightingSkill = 44; b.leaderId = playerId;
            }
            if (!world_.entity(f1Id))
            {
                if (world_.findWalkableNear(player->cellId, g1, wt)) g1 = wt;
                auto& g = world_.addInstanceNpc(f1Id, "Brigand Scavenger-Scout", player->cellId, g1, 3.14159,
                                                watchWolfLook(f1Id, false, "male"));
                g.age = 30; g.hurt = 38.0; g.strength = 28; g.fightingSkill = 24; g.stamina = 52.0;
            }
            if (!world_.entity(f2Id))
            {
                if (world_.findWalkableNear(player->cellId, g2, wt)) g2 = wt;
                auto& g = world_.addInstanceNpc(f2Id, "Brigand Harness-Stripper", player->cellId, g2, 3.14159,
                                                watchWolfLook(f2Id, false, "female"));
                g.age = 27; g.hurt = 44.0; g.strength = 26; g.fightingSkill = 22; g.stamina = 48.0;
            }
            startWatchScene(
                c, playerId, "rw_1_1_cart", "Act I: Mud and Iron",
                "", "",
                "Shattered wagon slats and spilled quicklime streak the Rainward Road. Luxury silk bolts lie trampled untouched in the ditch—only Watch-issue brigandine buckles and horn-straps were cut clean off the harnesses.",
                {}, true, betId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
            {
                it->second.guardIds = {f1Id, f2Id};
                tutorialTriggerSound(it->second, "footstep", true, g1.x, g1.y);
            }
            return true;
        }
        if (lmId == "poi_sump_fighting_pits" && rwObDone(q, 0) && !rwObDone(q, 1))
        {
            startWatchScene(
                c, playerId, "rw_1_2_pits", "Act I: The Sump Suspect",
                "", "",
                "Behind a damp beam beneath the Cellar Pits fighting ring you pry loose a tarred slate tally—Watch patrol shifts copied word for word in neat clerk's ink, stamped with Knucklebones chalk.",
                {}, true);
            return true;
        }
        if (lmId == "poi_watchtower_keystone" && rwObDone(q, 2) && !rwObDone(q, 3))
        {
            startWatchScene(
                c, playerId, "rw_1_3_keystone", "Act I: The Ghost of the Garrison",
                "", "",
                "You press the mortar joint beside Hollow Watchtower's rain-dark base. An oiled limestone flagstone slides half a paw-width aside, revealing a shallow dead-drop niche.",
                {}, true);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
                tutorialTriggerSound(it->second, "stoneSlide", true, player->position.x, player->position.y);
            return true;
        }
    }

    // --- ACT II POIs ---
    if (act == 2)
    {
        if (lmId == "poi_north_signal_beacon" && rwObDone(q, 1) && rwObDone(q, 2) && rwObDone(q, 3) && !rwObDone(q, 4))
        {
            const std::string betId = "inst_watch_pass_bet_" + playerId;
            const std::string warId = "inst_watch_pass_warden_" + playerId;
            const std::string f1Id = "inst_watch_pass1_" + playerId;
            const std::string f2Id = "inst_watch_pass2_" + playerId;
            const Entity* lB = world_.entity("rm_bettany_nailley");
            Vec2 base = player->position;
            Vec2 bSpot{base.x - 1.5, base.y + 0.8}, wSpot{base.x + 0.4, base.y - 2.0};
            Vec2 g1{base.x + 1.8, base.y - 0.5}, g2{base.x + 1.8, base.y + 1.2}, wt{};
            if (!world_.entity(betId))
            {
                if (world_.findWalkableNear(player->cellId, bSpot, wt)) bSpot = wt;
                auto& b = world_.addInstanceNpc(betId, "Watch Sergeant Bettany Nailley", player->cellId, bSpot, 0.0,
                                                lB ? Appearance(*lB->appearance) : watchWolfLook("rm_bettany_nailley", false, "female"));
                b.age = 26; b.strength = 48; b.fightingSkill = 46; b.leaderId = playerId;
            }
            if (!world_.entity(warId))
            {
                if (world_.findWalkableNear(player->cellId, wSpot, wt)) wSpot = wt;
                auto& wa = world_.addInstanceNpc(warId, "Whitefang Warden", player->cellId, wSpot, 1.57,
                                                 watchWolfLook("watch_pass_warden", false, "female"));
                wa.age = 34; wa.wardenOrder = true; wa.worn["back"] = "warden_cloak";
            }
            if (!world_.entity(f1Id))
            {
                if (world_.findWalkableNear(player->cellId, g1, wt)) g1 = wt;
                auto& g = world_.addInstanceNpc(f1Id, "Brigand Pass Vanguard", player->cellId, g1, 3.14159,
                                                watchWolfLook(f1Id, false, "male"));
                g.age = 34; g.hurt = 34.0; g.strength = 30; g.fightingSkill = 26; g.stamina = 56.0;
            }
            if (!world_.entity(f2Id))
            {
                if (world_.findWalkableNear(player->cellId, g2, wt)) g2 = wt;
                auto& g = world_.addInstanceNpc(f2Id, "Brigand Horn-Bearer", player->cellId, g2, 3.14159,
                                                watchWolfLook(f2Id, false, "female"));
                g.age = 29; g.hurt = 40.0; g.strength = 28; g.fightingSkill = 24; g.stamina = 50.0;
            }
            startWatchScene(
                c, playerId, "rw_2_3_pass", "Act II: Thunder in the Pass",
                "Watch Sergeant Bettany Nailley", betId,
                "/anger War horns in the snow—they hit Brand Mudridge's North Pass route! /fear Wait—four more raiders are dropping down our east flank—we're pinned!",
                {}, false, betId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
            {
                it->second.verrickId = warId;
                it->second.guardIds = {f1Id, f2Id};
                tutorialTriggerSound(it->second, "bellToll", true, g1.x, g1.y);
            }
            return true;
        }
        if (lmId == "poi_watch_quartermaster_desk" && rwObDone(q, 4) && !rwObDone(q, 5))
        {
            Door fakeDoor;
            fakeDoor.targetCell = "r2_the_keep";
            fakeDoor.cellId = "w_ridgemere_1_1";
            if (enterWatchCampaignInstance(playerId, fakeDoor))
                return true;
        }
    }

    // --- ACT III POIs ---
    if (act == 3 && rwObDone(q, 0))
    {
        if (lmId == "poi_ne_fen_hearth" && !rwObDone(q, 1))
        {
            startWatchScene(
                c, playerId, "rw_3_2_swamp", "Act III: Stronghold I — Swamp Armory",
                "", "",
                "Steam hisses off a sunken bog-iron smelting mound where Vane's smiths have been hammering stolen Watch buckles into heavy shield-rims. The smith-guards bolted into the reeds at your approach.",
                {}, true);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
                tutorialTriggerSound(it->second, "stoneSlide", true, player->position.x, player->position.y);
            return true;
        }
        if (lmId == "poi_canyon_tollbooth" && !rwObDone(q, 2))
        {
            // Check if SQ2 Sand-Strider is ALSO waiting on this POI — prioritize Act III only when Act III ob2 is open!
            startWatchScene(
                c, playerId, "rw_3_2_canyon", "Act III: Stronghold II — Canyon Water Cache",
                "", "",
                "Stacked beneath the red sandstone overhang sit twenty iron-hooped water casks branded with Ochre Canyon caravan marks—enough water to march a hundred wolves across the dry basin.",
                {}, true);
            return true;
        }
        if (lmId == "poi_rainwood_poacher_camp" && !rwObDone(q, 3))
        {
            const std::string bramId = "inst_watch_camp_bram_" + playerId;
            const std::string harlenId = "inst_watch_camp_harlen_" + playerId;
            const std::string f1Id = "inst_watch_camp1_" + playerId;
            const std::string f2Id = "inst_watch_camp2_" + playerId;
            const Entity* lBr = world_.entity("rm_platoon_sgt_bramwell");
            Vec2 base = player->position;
            Vec2 bSpot{base.x - 1.5, base.y + 0.8}, hSpot{base.x - 2.0, base.y - 1.2};
            Vec2 g1{base.x + 1.8, base.y - 0.5}, g2{base.x + 1.8, base.y + 1.2}, wt{};
            if (!world_.entity(bramId))
            {
                if (world_.findWalkableNear(player->cellId, bSpot, wt)) bSpot = wt;
                auto& b = world_.addInstanceNpc(bramId, "Sergeant Bramwell Ashpaw", player->cellId, bSpot, 0.0,
                                                lBr ? Appearance(*lBr->appearance) : watchWolfLook("rm_platoon_sgt_bramwell", false, "male"));
                b.age = 39; b.strength = 48; b.fightingSkill = 46; b.leaderId = playerId;
            }
            if (!world_.entity(harlenId))
            {
                if (world_.findWalkableNear(player->cellId, hSpot, wt)) hSpot = wt;
                auto& h = world_.addInstanceNpc(harlenId, "Watch Recruit Harlen", player->cellId, hSpot, 0.0,
                                                watchWolfLook("watch_recruit_harlen", false, "male"));
                h.age = 20;
            }
            if (!world_.entity(f1Id))
            {
                if (world_.findWalkableNear(player->cellId, g1, wt)) g1 = wt;
                auto& g = world_.addInstanceNpc(f1Id, "Brigand Camp Officer", player->cellId, g1, 3.14159,
                                                watchWolfLook(f1Id, false, "male"));
                g.age = 35; g.hurt = 34.0; g.strength = 30; g.fightingSkill = 26; g.stamina = 56.0;
            }
            if (!world_.entity(f2Id))
            {
                if (world_.findWalkableNear(player->cellId, g2, wt)) g2 = wt;
                auto& g = world_.addInstanceNpc(f2Id, "Brigand Spear-Warder", player->cellId, g2, 3.14159,
                                                watchWolfLook(f2Id, false, "female"));
                g.age = 29; g.hurt = 40.0; g.strength = 28; g.fightingSkill = 24; g.stamina = 50.0;
            }
            startWatchScene(
                c, playerId, "rw_3_2_forest", "Act III: Stronghold III — Rainwood Camp",
                "Sergeant Bramwell Ashpaw", bramId,
                "/alert There—behind the bracken palisade! Two of our missing patrol recruits locked in timber cages, and Vane's camp officer pacing the fire! /stern On my mark, deputy—break their line!",
                {}, false, bramId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
            {
                it->second.crumId = harlenId;
                it->second.guardIds = {f1Id, f2Id};
                tutorialTriggerSound(it->second, "doorRattle", true, g1.x, g1.y);
            }
            return true;
        }
        if (lmId == "poi_rainwood_poacher_camp" && rwObDone(q, 3) && !rwObDone(q, 4))
        {
            startWatchScene(
                c, playerId, "rw_3_3_unmask", "Act III: The Unmasking",
                "", "",
                "You draw a sharp breath over the fresh red wax sealing Vane's final Northgate assault schedule. Beneath the tallow and pine smoke curls that unmistakable cool ribbon: winter-mint and silver-moss balm.",
                {}, true);
            return true;
        }
    }

    // --- ACT IV CLIMAX: THE BATTLE AT THE GATES (Private Unique Northgate Palisade Instance!) ---
    if (act == 4 && lmId == "poi_ridgemere_main_gates" && rwObDone(q, 0) && rwObDone(q, 1) && rwObDone(q, 2) && !rwObDone(q, 3))
    {
        const auto* party = parties_.of(playerId);
        const std::string gKey = party ? party->id : playerId;
        const std::string siegeCell = "inst_watch_siege_" + gKey;
        if (!world_.cell(siegeCell))
        {
            world_.createInstanceCell(
                siegeCell, "Northgate Bridge & Palisade — The Siege of Ridgemere", buildWatchNorthgateSiegeMap(),
                true, Weather::Storm, 1.25, 0.72,
                "Storm rain hammers Northgate's twin stone bastions as Ridgemere Watch war horns answer Vane Ironfang's siege line across the bridge.");
        }

        const bool falseHorn = rwChoice(q, "act4_hale") == "false_horn";
        const bool sumpTruce = rwChoice(q, "act3_truce") == "truce";
        const std::string corraId = "inst_watch_siege_corra_" + gKey;
        const std::string betId = "inst_watch_siege_bet_" + gKey;
        const std::string fennId = "inst_watch_siege_fenn_" + gKey;
        const std::string vaneId = "inst_watch_siege_vane_" + gKey;
        const std::string s1Id = "inst_watch_siege_shld_" + gKey;
        const std::string s2Id = "inst_watch_siege_arb_" + gKey;

        const Entity* lC = world_.entity("rm_corra_slagmore");
        const Entity* lB = world_.entity("rm_bettany_nailley");
        const Entity* lF = world_.entity("rm_tracker_warden_fenn");

        Vec2 pSpot{19.0, 15.5}, cSpot{16.8, 15.0}, bSpot{21.2, 15.0}, fSpot{19.0, 17.0};
        Vec2 vSpot{19.0, 10.8}, g1Spot{16.5, 11.4}, g2Spot{21.5, 11.4}, wt{};
        if (world_.findWalkableNear(siegeCell, pSpot, wt)) pSpot = wt;
        if (world_.findWalkableNear(siegeCell, cSpot, wt)) cSpot = wt;
        if (world_.findWalkableNear(siegeCell, bSpot, wt)) bSpot = wt;
        if (world_.findWalkableNear(siegeCell, fSpot, wt)) fSpot = wt;
        if (world_.findWalkableNear(siegeCell, vSpot, wt)) vSpot = wt;
        if (world_.findWalkableNear(siegeCell, g1Spot, wt)) g1Spot = wt;
        if (world_.findWalkableNear(siegeCell, g2Spot, wt)) g2Spot = wt;

        if (!world_.entity(corraId))
        {
            auto& co = world_.addInstanceNpc(corraId, "Commander Corra Slagmore", siegeCell, cSpot, -1.57,
                                             lC ? Appearance(*lC->appearance) : watchWolfLook("rm_corra_slagmore", true, "female"));
            co.age = 50; co.strength = 54; co.fightingSkill = 54; co.leaderId = playerId;
        }
        if (!world_.entity(betId))
        {
            auto& be = world_.addInstanceNpc(betId, "Watch Sergeant Bettany Nailley", siegeCell, bSpot, -1.57,
                                             lB ? Appearance(*lB->appearance) : watchWolfLook("rm_bettany_nailley", false, "female"));
            be.age = 26; be.strength = 52; be.fightingSkill = 52; be.leaderId = playerId;
        }
        if (!world_.entity(fennId))
        {
            auto& fe = world_.addInstanceNpc(fennId, "Fenn Mossstride", siegeCell, fSpot, -1.57,
                                             lF ? Appearance(*lF->appearance) : watchWolfLook("rm_tracker_warden_fenn", false, "female"));
            fe.age = 43; fe.strength = 52; fe.fightingSkill = 52; fe.leaderId = playerId;
        }
        if (!world_.entity(vaneId))
        {
            auto& va = world_.addInstanceNpc(vaneId, "Commander Vane Ironfang", siegeCell, vSpot, 1.57,
                                             watchWolfLook("watch_vane_ironfang", true, "male"));
            va.age = 46; va.hurt = 22.0; va.strength = 38; va.fightingSkill = 36; va.stamina = 76.0;
        }
        if (!world_.entity(s1Id))
        {
            auto& s1 = world_.addInstanceNpc(s1Id, "Brigand Shield-Captain", siegeCell, g1Spot, 1.57,
                                             watchWolfLook(s1Id, false, "male"));
            s1.age = 35; s1.hurt = falseHorn ? 62.0 : 34.0; s1.strength = falseHorn ? 24 : 32;
            s1.fightingSkill = falseHorn ? 22 : 28; s1.stamina = falseHorn ? 40.0 : 60.0;
        }
        if (!world_.entity(s2Id))
        {
            auto& s2 = world_.addInstanceNpc(s2Id, "Brigand Siege Arbalest", siegeCell, g2Spot, 1.57,
                                             watchWolfLook(s2Id, false, "female"));
            s2.age = 30; s2.hurt = sumpTruce ? 66.0 : 38.0; s2.strength = sumpTruce ? 22 : 30;
            s2.fightingSkill = sumpTruce ? 20 : 26; s2.stamina = sumpTruce ? 38.0 : 56.0;
        }

        const std::string retCell = player->cellId;
        const Vec2 retPos = player->position;
        world_.cancelTravel(playerId);
        world_.teleport(playerId, siegeCell, pSpot.x, pSpot.y);
        rwEnsureBattleReady(*player);
        player->facing = -1.57;
        player->velocity = {};
        player->path.clear();

        const bool hadBridge = storylines_.find("watch-bridge-" + playerId) != nullptr;
        const std::string stand = rwChoice(q, "opening_stand");
        std::string vaneTaunt = hadBridge
            ? (stand == "charge"
                   ? "/anger Look who's standing beside Corra Slagmore—the Rainward Road escort who tried to cut straight through my lieutenant at the creek! /stern Your Captain Torin fought like a veteran, kid. Pity he bled for a Concord that throws old soldiers into the snow."
                   : "/anger Look who's standing beside Corra Slagmore—the Rainward Road escort who held that creek bank beside old Torin! /stern Your captain fought like a veteran. Pity he bled for a Concord that throws old soldiers into the snow.")
            : "/anger Look who's standing beside Corra Slagmore—Ridgemere's newest Watch deputy! /stern Step aside, pup; my quarrel is with a Concord that throws old soldiers into the snow.";
        if (falseHorn)
            vaneTaunt += " /indignant And Hale blew a false horn from your wall? Clever trick—won't save the gate!";
        if (sumpTruce)
            vaneTaunt += " /anger Sump runners cut my rear bowstrings in the drains—you actually bought Syndicate help, Corra?!";

        TutorialInstance inst;
        inst.origin = "rw_4_3_siege";
        inst.title = "Act IV: The Siege of Ridgemere";
        inst.cellId = siegeCell;
        inst.returnCell = retCell;
        inst.returnPos = retPos;
        inst.step = 32;
        inst.subPhase = 0;
        inst.totalSteps = 1;
        inst.phaseAt = world_.time();
        inst.playerLocked = true;
        inst.partnerId = corraId;
        inst.crumId = betId;
        inst.verrickId = fennId;
        inst.guardIds = {vaneId, s1Id, s2Id};
        tutorialTriggerFade(inst, "in", "THE SIEGE OF RIDGEMERE", "Northgate Bridge & Palisade", 1200);
        tutorialTriggerSound(inst, "bellToll", true, 19.0, 10.0);
        tutorialShowCutscene(inst, "rw_4_3_vane_open", "Commander Vane Ironfang", vaneId, vaneTaunt, {});
        tutorials_[playerId] = std::move(inst);
        updateMovementModes();
        if (c) sendSnapshot(c);
        return true;
    }

    // --- OUTPOST CASE POIs (Sidequests 1-3) ---
    if (auto* sq1 = storylines_.find("watch-side-mire-" + playerId); sq1 && sq1->state == "running")
    {
        if (lmId == "poi_peat_boardwalk" && !rwObDone(sq1, 0))
        {
            startWatchScene(
                c, playerId, "rw_sq1_boardwalk", "Outpost Case: The Mire Ripper",
                "", "",
                "No Quickened ozone or claw-scorch clings to the damp timber boardwalk—only sweet crushed nightshade, sour barley-mash, and fresh barrel-pitch leading straight back to tapster Morg Peatbarrel's tavern in Fenshore.",
                {}, true);
            return true;
        }
    }
    if (auto* sq2 = storylines_.find("watch-side-sand-" + playerId); sq2 && sq2->state == "running")
    {
        if (lmId == "poi_canyon_tollbooth" && !rwObDone(sq2, 1))
        {
            const std::string dainId = "inst_watch_sq2_dain_" + playerId;
            const std::string f1Id = "inst_watch_sq2_boss_" + playerId;
            const std::string f2Id = "inst_watch_sq2_thug_" + playerId;
            Vec2 base = player->position;
            Vec2 dSpot{base.x - 1.5, base.y + 0.8}, g1{base.x + 1.8, base.y - 0.5}, g2{base.x + 1.8, base.y + 1.2}, wt{};
            if (!world_.entity(dainId))
            {
                if (world_.findWalkableNear(player->cellId, dSpot, wt)) dSpot = wt;
                auto& d = world_.addInstanceNpc(dainId, "Watch Corporal Dain", player->cellId, dSpot, 0.0,
                                                watchWolfLook("watch_corporal_dain", false, "male"));
                d.age = 29; d.strength = 46; d.fightingSkill = 44; d.leaderId = playerId;
            }
            if (!world_.entity(f1Id))
            {
                if (world_.findWalkableNear(player->cellId, g1, wt)) g1 = wt;
                auto& g = world_.addInstanceNpc(f1Id, "Sand-Strider Toll Boss", player->cellId, g1, 3.14159,
                                                watchWolfLook(f1Id, false, "male"));
                g.age = 36; g.hurt = 36.0; g.strength = 28; g.fightingSkill = 24; g.stamina = 54.0;
            }
            if (!world_.entity(f2Id))
            {
                if (world_.findWalkableNear(player->cellId, g2, wt)) g2 = wt;
                auto& g = world_.addInstanceNpc(f2Id, "Bribed Toll-Enforcer", player->cellId, g2, 3.14159,
                                                watchWolfLook(f2Id, false, "female"));
                g.age = 28; g.hurt = 44.0; g.strength = 24; g.fightingSkill = 20; g.stamina = 46.0;
            }
            startWatchScene(
                c, playerId, "rw_sq2_toll", "Outpost Case: The Sand-Strider Toll",
                "Sand-Strider Toll Boss", f1Id,
                "/cruel Put that double-column ledger back down, Ridgemere! /anger This canyon pays my silver—clear the badge off the road!",
                {}, false, dainId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
            {
                it->second.guardIds = {f1Id, f2Id};
                tutorialTriggerSound(it->second, "footstep", true, g1.x, g1.y);
            }
            return true;
        }
    }
    if (auto* sq3 = storylines_.find("watch-side-harvest-" + playerId); sq3 && sq3->state == "running")
    {
        if (lmId == "poi_sunfields_mill_ruin" && !rwObDone(sq3, 0))
        {
            const std::string oswinId = "inst_watch_sq3_oswin_" + playerId;
            if (!world_.entity(oswinId))
            {
                Vec2 oSpot{player->position.x + 1.8, player->position.y - 0.5}, wt{};
                if (world_.findWalkableNear(player->cellId, oSpot, wt)) oSpot = wt;
                auto& o = world_.addInstanceNpc(oswinId, "Farmer Oswin", player->cellId, oSpot, 3.14159,
                                                watchWolfLook("watch_farmer_oswin", false, "male"));
                o.age = 41;
                o.description = "A gaunt Sunfields barley farmer nervously stacking grain sacks inside the charred mill ring.";
            }
            startWatchScene(
                c, playerId, "rw_sq3_mill", "Outpost Case: The Harvest Rustlers",
                "Farmer Oswin", oswinId,
                "/fear Don't strike—please, badge! /desperation Two seasons of double Heights taxes left our winter cribs hollow. Vane's outriders promised they'd leave our pups untouched if we dropped four sacks a week here. What else could we do?",
                {"\"Leave half the sacks for your cellar, Oswin—I'll tell Factor Maren to broker emergency tax relief and put a Watch patrol on your lane.\"",
                 "\"Feeding brigands gets honest escorts killed on the road. I'm confiscating every sack for Ridgemere Watch stores.\""},
                false, oswinId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
                it->second.guardIds = {oswinId};
            return true;
        }
    }

    return false;
}

// ============================================================================
// Campaign & Bridge Reply Handler (step == 32)
// ============================================================================
bool Game::onWatchCampaignReply(Connection* c, const std::string& playerId, int index)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end() || it->second.step != 32 || !it->second.cutActive)
        return false;

    auto& inst = it->second;
    const double nowT = world_.time();
    if (!inst.cutChoices.empty() && (index < 0 || index >= int(inst.cutChoices.size())))
        return true;

    const std::string origin = inst.origin;
    auto closeScene = [&]() {
        const std::string oldCell = inst.cellId;
        const std::string retCell = inst.returnCell;
        const Vec2 retPos = inst.returnPos;
        const std::string pId = inst.partnerId;
        const std::string cId = inst.crumId;
        const std::string vId = inst.verrickId;
        const auto gIds = inst.guardIds;
        tutorials_.erase(playerId);
        if (oldCell.rfind("inst_watch_", 0) == 0 && !retCell.empty())
        {
            Vec2 spot = retPos, wt{};
            if (world_.findWalkableNear(retCell, spot, wt)) spot = wt;
            world_.teleport(playerId, retCell, spot.x, spot.y);
            bool anyLeft = false;
            for (const Entity* e : world_.entitiesIn(oldCell))
                if (e && !e->npc) { anyLeft = true; break; }
            if (!anyLeft)
                world_.removeInstanceCell(oldCell);
        }
        else
        {
            if (pId.rfind("inst_watch_", 0) == 0) world_.removeInstanceNpc(pId);
            if (cId.rfind("inst_watch_", 0) == 0) world_.removeInstanceNpc(cId);
            if (vId.rfind("inst_watch_", 0) == 0) world_.removeInstanceNpc(vId);
            for (const auto& g : gIds)
                if (g.rfind("inst_watch_", 0) == 0) world_.removeInstanceNpc(g);
        }
        updateMovementModes();
        if (c) sendSnapshot(c);
    };

    // --- PART B: BRIDGE REPLIES ---
    if (origin == "rw_bridge_heal")
    {
        if (inst.subPhase == 1)
        {
            if (auto* bq = storylines_.find("watch-bridge-" + playerId))
                rwSetChoice(*bq, "bridge_heal", index == 0 ? "honest" : "guarded");
            if (auto* p = world_.entity(playerId))
                rwEnsureBattleReady(*p);
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const std::string reply = index == 0
                ? "/fear Watch steel on road-brigands? Keep your voice low until you're behind Keep walls. /normal There—shoulder rinsed, stitches tight, and you're back at full stride."
                : "/doubt Keep your secrets then—just hold steady while I clear the gravel out of that shoulder. /normal There—bandages set and your full stride is back.";
            tutorialShowCutscene(inst, "rw_bridge_heal_1", "Infirmary Healer", inst.partnerId, reply, {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_bridge_heal_2", "Infirmary Healer", inst.partnerId,
                "/concern Wait... this torn linen strip snagged on your collar isn't yours. /alert Smell that—winter-mint and silver-moss balm. Nobody in the Sump blends that; only Ridgemere Keep's own apothecary keeps silver-moss on the shelf.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* bq = storylines_.find("watch-bridge-" + playerId); bq && !bq->steps.empty())
        {
            rwMarkObDone(*bq, 0, playerId, now());
            bq->steps[0].marker = watchNpcMarker("rm_orla_rainworth", "Deliver Torin's waybill to Orla Rainworth (Commons)", 16.0);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        if (c) system(c, "Your wounds are mended! Journal updated: Carry Captain Torin's blood-stained waybill to Orla Rainworth in Ridgemere Commons.");
        return true;
    }

    if (origin == "rw_bridge_orla")
    {
        if (inst.subPhase == 0)
        {
            const bool honor = (index == 0);
            if (auto* bq = storylines_.find("watch-bridge-" + playerId))
                rwSetChoice(*bq, "bridge_pay", honor ? "honor" : "coin");
            if (honor)
                awardWatchReward(c, playerId, 5, "Sent escort hazard pay to Captain Torin Clayfoot's kin.", 0, "", "", "", "", "wharf_caravan_guild");
            else
                awardWatchReward(c, playerId, 0, "Collected escort hazard pay from Orla Rainworth.", 20);
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const std::string reply = honor
                ? "/sad Torin picked the right wolf to watch his flank. Every copper goes straight to his sister's roof—now carry that scratched Watch horn to Commander Corra Slagmore inside The Watch Office!"
                : "/stern Fair enough—empty bellies catch no killers. Take twenty copper, and carry that scratched horn straight to Commander Corra Slagmore inside The Watch Office.";
            tutorialShowCutscene(inst, "rw_bridge_orla_1", "Orla Rainworth", inst.partnerId, reply, {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* bq = storylines_.find("watch-bridge-" + playerId); bq && !bq->steps.empty())
        {
            rwMarkObDone(*bq, 1, playerId, now());
            bq->steps[0].marker = watchCellMarker("r2_the_keep", "Bring scratched Watch horn to Commander Slagmore (The Watch Office)", 14.0);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        if (c) system(c, "Journal updated: Bring the scratched Watch signal horn to Commander Corra Slagmore inside The Watch Office (Ridgemere Keep).");
        return true;
    }

    if (origin == "rw_bridge_keep")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialTriggerSound(inst, "footstep", true, 12.0, 6.5);
            const auto* bq = storylines_.find("watch-bridge-" + playerId);
            const bool honestHeal = rwChoice(bq, "bridge_heal") == "honest";
            tutorialShowCutscene(
                inst, "rw_bridge_keep_hale", "Chief Surgeon Hale Willowbark", inst.verrickId,
                honestHeal
                    ? "/concern Easy, Commander—the infirmary sent word of Watch steel on the road, and this wolf's shoulder was stitched less than an hour ago. /satisfied Hold still a breath; let me check the knot doesn't pull."
                    : "/concern Easy, Commander—the infirmary said this wolf wouldn't even name who tore their shoulder an hour ago. /satisfied Hold still a breath; let me check the knot doesn't pull.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_bridge_keep_scent", "", "",
                "As Surgeon Hale leans in to inspect your bandage with gentle paws, a crisp, unmistakable breath of winter-mint and silver-moss rises from his wool sleeves—before he smiles warmly and steps back toward his herb cabinet.",
                {}, true);
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            const auto* bq = storylines_.find("watch-bridge-" + playerId);
            const std::string payNote = rwChoice(bq, "bridge_pay") == "honor"
                ? "/satisfied Orla sent word you refused hazard coin so Torin's kin stayed fed—that tells me everything I need to know about your stripe. "
                : "/stern Orla Rainworth sent word you're the only survivor who got a close look at their gear. ";
            tutorialShowCutscene(
                inst, "rw_bridge_keep_offer", "Commander Corra Slagmore", inst.partnerId,
                payNote + "/normal Take a temporary Watch deputy brassard and ride back out to The Overturned Lime Cart with Sergeant Nailley—are you in?",
                {"\"Pin the brassard, Commander. Nobody uses a Watch horn to butcher my crew and walks.\"",
                 "\"Give me a moment to catch my breath outside first.\""});
            if (c) sendSnapshot(c);
            return true;
        }
        if (index == 1)
        {
            closeScene();
            if (c) system(c, "Commander Corra Slagmore nods. Re-enter The Watch Office whenever you're ready to take your deputy brassard.");
            return true;
        }
        if (auto* bq = storylines_.find("watch-bridge-" + playerId))
        {
            rwMarkObDone(*bq, 0, playerId, now());
            rwMarkObDone(*bq, 1, playerId, now());
            rwMarkObDone(*bq, 2, playerId, now());
            if (!bq->steps.empty()) bq->steps[0].marker = {};
            bq->state = "completed";
            bq->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWatchReward(c, playerId, 10, "Delivered Captain Torin's waybill and scratched Watch horn to Ridgemere Keep.", 20,
                         "sealing_wax", "watch_brassard", "Watch Deputy Brassard");
        closeScene();
        startWatchCampaignAct(c, playerId, 1, true);
        return true;
    }

    if (origin == "rw_start_act1")
    {
        closeScene();
        if (index == 0)
            startWatchCampaignAct(c, playerId, 1, true);
        return true;
    }

    // --- ACT I REPLIES ---
    if (origin == "rw_1_1_cart")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_1_1_bet", "Watch Sergeant Bettany Nailley", inst.partnerId,
                "/stern Look at the paw-spacing in the ditch mud—tight column order, flankers spaced six paces apart. /alert Wait—ears up! Two scouts circling back to strip the last saddlebags—with me, deputy!",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 1)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 2; // Combat watcher in watchCampaignTick
            inst.phaseAt = nowT;
            if (auto* p = world_.entity(playerId))
            {
                rwEnsureBattleReady(*p);
                rwRepositionFoesNear(world_, *p, inst.guardIds);
            }
            if (auto* b = world_.entity(inst.partnerId)) b->leaderId = playerId;
            std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
            if (!res.ok)
                for (const auto& gid : inst.guardIds)
                    if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            if (auto* q = storylines_.find("watch-campaign-" + playerId))
            {
                rwMarkObDone(*q, 0, playerId, now());
                refreshWatchCampaignMarker(*q);
                storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            }
            closeScene();
            if (c) system(c, "Journal updated: Trace the chalk fence tally to The Sump Cellar Pits in Ridgemere Sump.");
            return true;
        }
        return true;
    }

    if (origin == "rw_1_2_pits")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_1_2_pits_1", "", "",
                "No street thug could memorize third-watch gate rotations like this. Verrick Coalwhisker inside The Knucklebones owns every chalk mark in this quarter—time to pay him a visit.",
                {}, true);
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            rwMarkObDone(*q, 1, playerId, now());
            refreshWatchCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }

    if (origin == "rw_1_2_verrick")
    {
        if (inst.subPhase == 0)
        {
            if (auto* q = storylines_.find("watch-campaign-" + playerId))
                rwSetChoice(*q, "act1_verrick", index == 0 ? "warrant" : "deal");
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const std::string reply = index == 0
                ? "/indignant Easy with the oak, badge—I didn't sell those shifts! /stern Some disciplined out-of-town wolves tried muscling my fences off the Wharf last week. They answer to a scarred former Watch wolf hiding down near Hollow Watchtower."
                : "/satisfied Now that's a badge with ears under its helm. /concern My fences turned them away—those brigands aren't Sump rats, they're drilled soldiers run by an ex-Watch officer using Hollow Watchtower as a dead-drop. Kestrel remembers fair dealing, deputy.";
            tutorialShowCutscene(inst, "rw_1_2_verrick_1", "Verrick Coalwhisker", inst.partnerId, reply, {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            rwMarkObDone(*q, 2, playerId, now());
            refreshWatchCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }

    if (origin == "rw_1_3_keystone")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_1_3_keystone_1", "", "",
                "Inside sits a dented Watch officer's badge—the name filed halfway down, leaving only the deep notch of a wolf's canine beside three scarred garrison stripes. Sergeant Bramwell Ashpaw is standing watch just yards away.",
                {}, true);
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            rwMarkObDone(*q, 3, playerId, now());
            refreshWatchCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }

    if (origin == "rw_1_3_bramwell")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_1_3_bramwell_1", "Sergeant Bramwell Ashpaw", inst.partnerId,
                "/concern If Vane Ironfang is back in the hills drilling brigands like a garrison platoon, we're not fighting bandits—we're fighting our own former commander. /doubt Tell me straight, deputy: how do you see a wolf like that?",
                {"\"Pension cuts don't excuse slaughtering merchant escorts. Vane Ironfang is a traitor.\"",
                 "\"The Concord broke faith with him first—but if he's marching on Ridgemere, we still have to stop him.\""});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 1)
        {
            if (auto* q = storylines_.find("watch-campaign-" + playerId))
                rwSetChoice(*q, "act1_vane", index == 0 ? "traitor" : "sympathetic");
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const std::string reply = index == 0
                ? "/stern Spoken like stone, deputy. Still—don't underestimate him; he wrote half the Watch's own ambush drills. Carry word back to Corra, and take this field horn."
                : "/sad Aye... that's the ache of it. Good officers turn bitter when ink-pushers starve their cripples. Take this field horn, deputy—and tell Corra someone inside the Keep is feeding Vane sergeant-only roads.";
            tutorialShowCutscene(inst, "rw_1_3_bramwell_2", "Sergeant Bramwell Ashpaw", inst.partnerId, reply, {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            rwMarkObDone(*q, 4, playerId, now());
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWatchReward(c, playerId, 8, "Uncovered former Watch Captain Vane Ironfang leading the brigands.", 25,
                         "horn", "watch_signal_horn", "Ridgemere Watch Field Horn");
        closeScene();
        startWatchCampaignAct(c, playerId, 2, true);
        return true;
    }

    // --- ACT II REPLIES ---
    if (origin == "rw_2_1_envoy")
    {
        if (inst.subPhase == 0)
        {
            if (auto* q = storylines_.find("watch-campaign-" + playerId))
                rwSetChoice(*q, "act2_envoy", index == 0 ? "defiant" : "diplomatic");
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const std::string reply = index == 0
                ? "/anger Watch your muzzle beneath this ceiling, deputy. /cruel Put Vane Ironfang down yourself—and if you survive him, remember who writes the warrants in this realm."
                : "/amused Sharp ink for a road-guard. /stern Very well—log what you like. End Vane Ironfang's little mutiny cleanly, and we may yet find use for a wolf who understands order.";
            tutorialShowCutscene(inst, "rw_2_1_envoy_1", "Envoy Valen Greymantle", inst.partnerId, reply, {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            rwMarkObDone(*q, 0, playerId, now());
            refreshWatchCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        if (c) system(c, "Journal updated: Return to The Watch Office and plant three different canary convoy routes with Brand Mudridge, Bettany Ropegate, and Bettany Nailley.");
        return true;
    }

    if (origin == "rw_2_2_brand" || origin == "rw_2_2_ropegate" || origin == "rw_2_2_nailley")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            if (origin == "rw_2_2_brand")
                tutorialShowCutscene(inst, "rw_2_2_brand_1", "Brand Mudridge", inst.partnerId,
                                     "/sad Look, I know everyone eyes the Quartermaster when armor goes missing. Tell Corra my ledger balances to the last buckle.", {});
            else if (origin == "rw_2_2_ropegate")
                tutorialShowCutscene(inst, "rw_2_2_ropegate_1", "Bettany Ropegate", inst.partnerId,
                                     "/concern Between us, deputy, watch your back in this hall. Half the clerks haven't slept since the third raid.", {});
            else
                tutorialShowCutscene(inst, "rw_2_2_nailley_1", "Watch Sergeant Bettany Nailley", inst.partnerId,
                                     "/satisfied Good. Means somebody's finally thinking like a soldier. Send up a flare when one of those three roads bleeds—I'll ride straight with you.", {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            const std::size_t obIdx = (origin == "rw_2_2_brand") ? 1 : (origin == "rw_2_2_ropegate" ? 2 : 3);
            rwMarkObDone(*q, obIdx, playerId, now());
            refreshWatchCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            if (rwObDone(q, 1) && rwObDone(q, 2) && rwObDone(q, 3) && c)
                system(c, "All three canary routes planted! A lookout just spotted armed riders massing north near The Frostwatch Signal Tower!");
        }
        closeScene();
        return true;
    }

    if (origin == "rw_2_3_pass")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialTriggerSound(inst, "stoneSlide", false);
            tutorialShowCutscene(
                inst, "rw_2_3_warden_drop", "", "",
                "Before the east flank closes, a black cloak with silver hemming drops cleanly off the granite crag. Heat and wind shear through the sleet—sending the flanking raiders tumbling across the snowbank in three heartbeats.",
                {}, true);
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 1)
        {
            inst.subPhase = 15;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_2_3_warden_say", "Whitefang Warden", inst.verrickId,
                "/stern You're clear on the east ridge, Watch. /normal The Order does not fight mortal wars—do not ask us again. Finish the two in front of you.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 15)
        {
            // Warden vanishes cleanly; launch 2v2 Pass Ambush alongside Sergeant Bettany Nailley!
            if (!inst.verrickId.empty())
            {
                world_.removeInstanceNpc(inst.verrickId);
                inst.verrickId.clear();
            }
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            if (auto* p = world_.entity(playerId))
            {
                rwEnsureBattleReady(*p);
                rwRepositionFoesNear(world_, *p, inst.guardIds);
            }
            if (auto* b = world_.entity(inst.partnerId)) b->leaderId = playerId;
            std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
            if (!res.ok)
                for (const auto& gid : inst.guardIds)
                    if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            inst.subPhase = 35;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_2_3_post_bet", "Watch Sergeant Bettany Nailley", inst.partnerId,
                "/fear Brand wasn't the mole—he's in danger right now! /alert Sprint back to The Watch Office in Ridgemere Keep!",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 35)
        {
            if (auto* q = storylines_.find("watch-campaign-" + playerId))
            {
                rwMarkObDone(*q, 4, playerId, now());
                refreshWatchCampaignMarker(*q);
                storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            }
            closeScene();
            return true;
        }
        return true;
    }

    if (origin == "rw_2_3_desk")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const bool hadBridge = storylines_.find("watch-bridge-" + playerId) != nullptr;
            tutorialShowCutscene(
                inst, "rw_2_3_desk_1", "", "",
                hadBridge
                    ? "You lower your muzzle over the oak blotter and pull in a slow breath. Underneath the lamp-oil and iron ink hangs a crisp, cool ribbon of scent: winter-mint and silver-moss balm—the exact apothecary salve from the Rainward Road bandage."
                    : "You lower your muzzle over the oak blotter and pull in a slow breath. Underneath the lamp-oil and iron ink hangs a crisp, cool ribbon of scent: winter-mint and silver-moss balm—a rare Keep apothecary salve.",
                {}, true);
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_2_3_desk_2", "Commander Corra Slagmore", inst.partnerId,
                "/stern Winter-mint... we need hard proof before I arrest an officer in front of the whole garrison, or Vane's sympathizers will tear the Keep apart. /concern Go down to The Knucklebones and meet Kestrel Cinderpaw—Verrick's lieutenant holds Vane's regional supply ledger.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            rwMarkObDone(*q, 5, playerId, now());
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWatchReward(c, playerId, 10, "Survived the pass ambush and uncovered the winter-mint blotter scent.", 30);
        closeScene();
        startWatchCampaignAct(c, playerId, 3, true);
        return true;
    }

    // --- ACT III REPLIES ---
    if (origin == "rw_3_1_kestrel")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_3_1_kestrel_1", "Kestrel Cinderpaw", inst.partnerId,
                "/stern Here's the price for his coded ledger: three nights where Watch Wharf patrols look south while we move dry-goods off Pier Two. No captives, no weapons—just our cargo. Deal, deputy?",
                {"\"Deal, Kestrel. Three quiet nights on Pier Two—and if Vane hits Northgate, keep your runners watching our back drains.\"",
                 "\"No deals with smugglers. Turn over that ledger as evidence against a traitor, or I haul this whole room before Commander Slagmore.\""});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 1)
        {
            const bool truce = (index == 0);
            if (auto* q = storylines_.find("watch-campaign-" + playerId))
                rwSetChoice(*q, "act3_truce", truce ? "truce" : "hardline");
            if (truce)
                awardWatchReward(c, playerId, 5, "Honored a temporary Watch-Syndicate truce against Vane Ironfang.", 0, "", "", "", "", "sump_syndicate");
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const std::string reply = truce
                ? "/satisfied Smart wolf. Take the ledger—swamp forge, canyon toll-cache, and Rainwood camp. And when Vane's horns blow, our runners will cut his rear bowstrings from the drains."
                : "/indignant Stiff neck all the way to the grave, eh? /normal Fine—take the wretched book anyway; Vane's bad for business. Just don't expect Sump runners bleeding for your gates.";
            tutorialShowCutscene(inst, "rw_3_1_kestrel_2", "Kestrel Cinderpaw", inst.partnerId, reply, {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            rwMarkObDone(*q, 0, playerId, now());
            refreshWatchCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }

    if (origin == "rw_3_2_swamp" || origin == "rw_3_2_canyon")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, origin + "_1", "", "",
                origin == "rw_3_2_swamp"
                    ? "You tip the coal braziers across their oiled timber racks and kick the half-forged Watch plates deep into the black peat. Vane's vanguard won't march to Ridgemere in fresh iron."
                    : "You stave in the bungs and soak the canyon dust until the casks run hollow, then pocket Vane's ration tally. His march on Northgate just lost half its endurance.",
                {}, true);
            if (c) sendSnapshot(c);
            return true;
        }
        bool allDepotsAndSeal = false;
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            rwMarkObDone(*q, origin == "rw_3_2_swamp" ? 1 : 2, playerId, now());
            refreshWatchCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            allDepotsAndSeal = rwObDone(q, 1) && rwObDone(q, 2) && rwObDone(q, 3) && rwObDone(q, 4);
        }
        closeScene();
        if (allDepotsAndSeal)
        {
            awardWatchReward(c, playerId, 10, "Crippled all three brigand depots and unmasked Chief Surgeon Hale Willowbark.", 35);
            startWatchCampaignAct(c, playerId, 4, true);
        }
        return true;
    }

    if (origin == "rw_3_2_forest")
    {
        if (inst.subPhase == 0)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 2; // Combat watcher in watchCampaignTick
            inst.phaseAt = nowT;
            if (auto* p = world_.entity(playerId))
            {
                rwEnsureBattleReady(*p);
                rwRepositionFoesNear(world_, *p, inst.guardIds);
            }
            if (auto* b = world_.entity(inst.partnerId)) b->leaderId = playerId;
            std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
            if (!res.ok)
                for (const auto& gid : inst.guardIds)
                    if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            inst.subPhase = 35;
            inst.phaseAt = nowT;
            const bool hadBridge = storylines_.find("watch-bridge-" + playerId) != nullptr;
            tutorialShowCutscene(
                inst, "rw_3_2_forest_bram", "Sergeant Bramwell Ashpaw", inst.partnerId,
                hadBridge
                    ? "/concern Torin died like a soldier—we'll make sure Ridgemere knows it. /alert Look at the wax-sealed marching order we pulled off that camp officer's coat. Put your nose to that seal, deputy!"
                    : "/satisfied Two more Watch wolves going home alive tonight—well fought. /alert Look at the wax-sealed marching order we pulled off that camp officer's coat. Put your nose to that seal, deputy!",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 35)
        {
            if (auto* q = storylines_.find("watch-campaign-" + playerId))
            {
                rwMarkObDone(*q, 3, playerId, now());
                refreshWatchCampaignMarker(*q);
                storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            }
            closeScene();
            return true;
        }
        return true;
    }

    if (origin == "rw_3_3_unmask")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_3_3_unmask_1", "", "",
                "No quartermaster, no desk clerk, and no Sump fence compounds silver-moss salve. Only one wolf in Ridgemere Keep touches those jars every morning—Chief Surgeon Hale Willowbark, Vane Ironfang's old battlefield medic!",
                {}, true);
            if (c) sendSnapshot(c);
            return true;
        }
        bool readyForAct4 = false;
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            rwMarkObDone(*q, 4, playerId, now());
            refreshWatchCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            readyForAct4 = rwObDone(q, 1) && rwObDone(q, 2) && rwObDone(q, 3);
        }
        closeScene();
        if (readyForAct4)
        {
            awardWatchReward(c, playerId, 10, "Crippled all three brigand depots and unmasked Chief Surgeon Hale Willowbark.", 35);
            startWatchCampaignAct(c, playerId, 4, true);
        }
        else if (c)
        {
            system(c, "Chief Surgeon Hale Willowbark unmasked! Finish crippling Vane's remaining supply depots before confronting Hale inside Ridgemere Keep.");
        }
        return true;
    }

    // --- ACT IV REPLIES ---
    if (origin == "rw_4_1_hale")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_4_1_hale_1", "Commander Corra Slagmore", inst.partnerId,
                "/anger Winter-mint and silver-moss on Brand Mudridge's blotter, Hale—and soaked straight into Vane Ironfang's Rainwood marching orders! /stern You took Brand's spare key and killed an honest Watch wolf in his own hall.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const auto* q = storylines_.find("watch-campaign-" + playerId);
            const bool symp = rwChoice(q, "act1_vane") == "sympathetic";
            const std::string line = symp
                ? "/desperation I never meant for Brand to die—he caught me at the drawer and swung an iron rod! /sad You saw what the Concord did to Vane's wounded veterans, deputy—crippled wolves begging in Sump gutters while Valen sipped Heights wine! I stitched Vane's raiders because nobody else would!"
                : "/desperation Brand caught me at the drawer—it was a scuffle, I swear! /anger You weren't in the pass six winters ago when Vane carried half this garrison home on his back only for the Concord to starve them! I gave him routes because Ridgemere owed him blood!";
            tutorialShowCutscene(inst, "rw_4_1_hale_2", "Chief Surgeon Hale Willowbark", inst.verrickId, line, {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_4_1_hale_3", "Commander Corra Slagmore", inst.partnerId,
                "/stern Vane's army is less than an hour from Northgate Bridge, deputy. /doubt Do we clap Hale in irons right now—or force him to blow a false recall horn from the parapet to tangle Vane's vanguard?",
                {"\"Lock him in irons now. We don't use a murderer's tricks to hold Ridgemere's walls.\"",
                 "\"Force him to blow the false recall horn. If it saves even three Watch lives on that bridge, he owes Brand that much.\""});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            const bool falseHorn = (index == 1);
            if (auto* q = storylines_.find("watch-campaign-" + playerId))
                rwSetChoice(*q, "act4_hale", falseHorn ? "false_horn" : "arrest");
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            tutorialTriggerSound(inst, falseHorn ? "bellToll" : "chainRattle", true, 7.0, 6.5);
            tutorialShowCutscene(
                inst, "rw_4_1_hale_4", "Chief Surgeon Hale Willowbark", inst.verrickId,
                falseHorn
                    ? "/fear Fine—fine! I'll blow the western flank recall from the parapet... just keep Vane from knowing it was me."
                    : "/sad Lock the iron then... just pray you never grow old wearing Ridgemere's bronze.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            rwMarkObDone(*q, 0, playerId, now());
            refreshWatchCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        if (c) system(c, "Journal updated: Rally Harbourmaster Dagny Rustcot (Wharf Office) and Fenn Mossstride (Wildwood Trackers' Lodge) before Vane hits Northgate!");
        return true;
    }

    if (origin == "rw_4_2_dagny" || origin == "rw_4_2_fenn")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const auto* q = storylines_.find("watch-campaign-" + playerId);
            if (origin == "rw_4_2_dagny")
            {
                const bool truce = rwChoice(q, "act3_truce") == "truce";
                tutorialShowCutscene(
                    inst, "rw_4_2_dagny_1", "Harbourmaster Dagny Rustcot", inst.partnerId,
                    truce
                        ? "/satisfied Tell Corra the Timberland Wharf watch will hold the eastern bastion—and Kestrel already sent quiet word her Sump runners are watching the seawall drains till dawn."
                        : "/satisfied Tell Corra the Timberland Wharf watch will hold the eastern bastion—not one brigand sets paw on my piers tonight.",
                    {});
            }
            else
            {
                tutorialShowCutscene(
                    inst, "rw_4_2_fenn_1", "Fenn Mossstride", inst.partnerId,
                    "/satisfied My Trackers know every pine ridge above Northgate. I'll lead the flank line myself—meet me at the bridge palisade before the war horns blow.",
                    {});
            }
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            rwMarkObDone(*q, origin == "rw_4_2_dagny" ? 1 : 2, playerId, now());
            refreshWatchCampaignMarker(*q);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }

    if (origin == "rw_4_3_siege")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_4_3_corra_charge", "Commander Corra Slagmore", inst.partnerId,
                "/stern Hold the span, Ridgemere! Watch, Wharf, and Wildwood—let's remind Vane Ironfang whose city this is!",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 1)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 2; // Combat watcher in watchCampaignTick!
            inst.phaseAt = nowT;
            if (auto* p = world_.entity(playerId))
            {
                rwEnsureBattleReady(*p);
                rwRepositionFoesNear(world_, *p, inst.guardIds);
            }
            for (const std::string& aid : {inst.partnerId, inst.crumId, inst.verrickId})
                if (auto* a = world_.entity(aid)) a->leaderId = playerId;
            std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
            if (!res.ok)
                for (const auto& gid : inst.guardIds)
                    if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            inst.subPhase = 35;
            inst.phaseAt = nowT;
            const bool hadBridge = storylines_.find("watch-bridge-" + playerId) != nullptr;
            tutorialShowCutscene(
                inst, "rw_4_3_post_corra", "Commander Corra Slagmore", inst.partnerId,
                hadBridge
                    ? "/stern The choice is yours, deputy—you survived the Rainward Road and unmasked the mole. /normal Bring Vane in irons to me inside The Watch Office for an open public trial, OR deliver his officer helm and swift field justice to Envoy Valen Greymantle in The Antechamber."
                    : "/stern The choice is yours, deputy—you broke Vane's supply lines and unmasked the mole. /normal Bring Vane in irons to me inside The Watch Office for an open public trial, OR deliver his officer helm and swift field justice to Envoy Valen Greymantle in The Antechamber.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 35)
        {
            if (auto* q = storylines_.find("watch-campaign-" + playerId))
            {
                rwMarkObDone(*q, 3, playerId, now());
                refreshWatchCampaignMarker(*q);
                storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            }
            closeScene();
            if (c) system(c, "VICTORY AT NORTHGATE: Commander Vane Ironfang has surrendered! Deliver his verdict to Commander Slagmore (Public Trial) OR Envoy Valen (Field Execution).");
            return true;
        }
        return true;
    }

    if (origin == "rw_4_verdict_trial")
    {
        if (inst.subPhase == 0)
        {
            if (index == 1)
            {
                closeScene();
                return true;
            }
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const auto* q = storylines_.find("watch-campaign-" + playerId);
            const bool defiant = rwChoice(q, "act2_envoy") == "defiant";
            const std::string envoyNote = defiant
                ? "You told Envoy Valen straight to his face why those veterans broke—and the Council finally listened. "
                : "You logged Valen's refusal in cold ink, and the Council couldn't hide behind red tape anymore. ";
            tutorialShowCutscene(
                inst, "rw_4_trial_1", "Commander Corra Slagmore", inst.partnerId,
                "/satisfied The court heard every word—both Vane's treason and the Concord's pension cuts. " + envoyNote + "/happy You didn't just hold the bridge, deputy—you kept Ridgemere honest.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const auto* q = storylines_.find("watch-campaign-" + playerId);
            const bool hadBridge = storylines_.find("watch-bridge-" + playerId) != nullptr;
            const std::string vow = rwChoice(q, "opening_vow");
            const std::string vowEcho = !hadBridge
                ? "Half the commons watched you stand beside Commander Slagmore when the war horns blew."
                : vow == "loyal"
                    ? "You swore nobody leaves a pack-mate in the mud—and you proved it from ditch to gate."
                    : vow == "justice"
                        ? "You swore whoever blew a Watch horn to butcher honest escorts would answer for it—and every citizen heard his verdict."
                        : "You kept a cool head when the storm broke and brought the truth home behind stone walls.";
            tutorialShowCutscene(
                inst, "rw_4_trial_2", "Orla Rainworth", inst.crumId,
                (hadBridge ? "/sad Captain Torin Clayfoot's name is carved on the Northgate lintel tonight. /happy "
                           : "/happy Ridgemere's market wagons roll north again at dawn! ") +
                    vowEcho + (hadBridge ? " Raise a horn to Torin!" : " Raise a horn to the Watch!"),
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_4_trial_3", "Watch Sergeant Bettany Nailley", inst.verrickId,
                "/happy Put on the Watch Commander Brigandine, Defender of Ridgemere's Gates—nobody on these walls will ever question your stripe again!",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            rwSetChoice(*q, "act4_verdict", "trial");
            rwMarkObDone(*q, 4, playerId, now());
            if (!q->steps.empty())
            {
                q->steps[0].marker = {};
                q->steps[0].text = "You broke Vane Ironfang's siege at Northgate Bridge and marched him before an open Ridgemere court, exposing the Concord's veteran pension cuts and honoring Captain Torin Clayfoot.";
            }
            q->state = "completed";
            q->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWatchReward(c, playerId, 10, "Held Northgate Bridge and brought Vane Ironfang to public trial.", 120,
                         "brigandine_coat", "watch_captain_coat", "Ridgemere Watch Commander Brigandine",
                         "Defender of Ridgemere's Gates", "ridgemere_watch");
        closeScene();
        if (c) system(c, "CAMPAIGN COMPLETE (Public Trial): The Siege of Ridgemere! Earned title 'Defender of Ridgemere's Gates', Ridgemere Watch Commander Brigandine, and 120 copper.");
        return true;
    }

    if (origin == "rw_4_verdict_exec")
    {
        if (inst.subPhase == 0)
        {
            if (index == 1)
            {
                closeScene();
                return true;
            }
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const auto* q = storylines_.find("watch-campaign-" + playerId);
            const bool defiant = rwChoice(q, "act2_envoy") == "defiant";
            const std::string valenLine = defiant
                ? "/satisfied Decisive steel on the Northgate Bridge—and no messy treason speech echoing through the Commons. /amused You challenged my desk a week ago, yet you know how real order holds. The Concord remembers wolves who finish mutinies cleanly."
                : "/satisfied Decisive steel on the Northgate Bridge—and quiet ledger ink to match. /amused The Concord remembers wolves who finish mutinies cleanly.";
            tutorialShowCutscene(inst, "rw_4_exec_1", "Envoy Valen Greymantle", inst.partnerId, valenLine, {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const auto* q = storylines_.find("watch-campaign-" + playerId);
            const bool hadBridge = storylines_.find("watch-bridge-" + playerId) != nullptr;
            const std::string vow = rwChoice(q, "opening_vow");
            const std::string execVow = !hadBridge
                ? "Vane Ironfang's raiders will never blow another stolen Watch horn."
                : vow == "justice"
                    ? "You swore whoever blew a Watch horn to butcher escorts would answer for it—and Captain Torin's killers paid on the stones."
                    : "The roads are open, and Captain Torin's killers will never blow another stolen horn.";
            tutorialShowCutscene(
                inst, "rw_4_exec_2", "Watch Sergeant Bettany Nailley", inst.crumId,
                "/concern Corra won't celebrate how quiet that ended—but the gates held. " + execVow + " /normal Wear the Watch Commander Brigandine well, Iron Paw.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* q = storylines_.find("watch-campaign-" + playerId))
        {
            rwSetChoice(*q, "act4_verdict", "execute");
            rwMarkObDone(*q, 4, playerId, now());
            if (!q->steps.empty())
            {
                q->steps[0].marker = {};
                q->steps[0].text = "You broke Vane Ironfang's siege at Northgate Bridge and executed him cleanly on the field, winning Concord respect as Iron Paw of the Watch.";
            }
            q->state = "completed";
            q->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWatchReward(c, playerId, 6, "Broke the Siege of Ridgemere at Northgate Bridge.", 120,
                         "brigandine_coat", "watch_captain_coat", "Ridgemere Watch Commander Brigandine",
                         "Iron Paw of the Watch", "ridgemere_watch");
        awardWatchReward(c, playerId, 8, "Executed Vane Ironfang on the field, winning Concord approval.", 0, "", "", "", "", "council_of_houses");
        closeScene();
        if (c) system(c, "CAMPAIGN COMPLETE (Field Execution): The Siege of Ridgemere! Earned title 'Iron Paw of the Watch', Ridgemere Watch Commander Brigandine, and 120 copper.");
        return true;
    }

    // --- OUTPOST CASE 1: THE MIRE RIPPER ---
    if (origin == "rw_sq1_offer")
    {
        closeScene();
        if (index == 0)
        {
            storylines::Storyline fresh;
            fresh.id = "watch-side-mire-" + playerId;
            fresh.kind = "personal";
            fresh.source = "storykeeper";
            fresh.templateId = "camp-ridgemere-watch";
            fresh.owner = playerId;
            fresh.title = "Outpost Case: The Mire Ripper";
            fresh.premise = "Mutilated bodies in the Sallow Fens are blamed on an innocent Quickened Maverick. Track the real marsh scent along The Drowned Peat Boardwalk and unmask the killer.";
            fresh.state = "running";
            fresh.began = now();
            fresh.lastActivity = now();
            fresh.participants[playerId] = {now(), -1};
            fresh.tracking.insert(playerId);
            storylines::Step st;
            st.title = "The Mire Ripper";
            st.text = "Smell The Drowned Peat Boardwalk, confront tapster Morg Peatbarrel in Fenshore, and report back to Bailiff Korin Fen.";
            st.marker = watchLandmarkMarker("poi_peat_boardwalk", "Smell The Drowned Peat Boardwalk (Sallow Fens)", 24.0);
            storylines::Objective ob0, ob1, ob2;
            ob0.kind = "smelled"; ob0.line = "Smell The Drowned Peat Boardwalk to track the true killer's scent.";
            ob1.kind = "told"; ob1.line = "Confront tapster Morg Peatbarrel in Fenshore about his poisoned moonshine.";
            ob2.kind = "told"; ob2.line = "Report the Mire Ripper's true identity to Bailiff Korin Fen.";
            st.objectives.push_back(std::move(ob0));
            st.objectives.push_back(std::move(ob1));
            st.objectives.push_back(std::move(ob2));
            fresh.steps.push_back(std::move(st));
            storylines_.add(std::move(fresh));
            journalViews_.erase(playerId); record(StoryBook);
            if (c) system(c, "NEW OUTPOST CASE: The Mire Ripper — Put your nose to The Drowned Peat Boardwalk!");
        }
        return true;
    }
    if (origin == "rw_sq1_boardwalk")
    {
        if (auto* sq = storylines_.find("watch-side-mire-" + playerId); sq && !sq->steps.empty())
        {
            rwMarkObDone(*sq, 0, playerId, now());
            sq->steps[0].marker = watchNpcMarker("rm_fen_tavern_morg", "Confront tapster Morg Peatbarrel (Fenshore)", 16.0);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "rw_sq1_morg")
    {
        if (inst.subPhase == 0)
        {
            const bool smash = (index == 1);
            if (auto* sq = storylines_.find("watch-side-mire-" + playerId))
                rwSetChoice(*sq, "mire_method", smash ? "smash" : "clean");
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialTriggerSound(inst, smash ? "stoneSlide" : "chainRattle", false);
            tutorialShowCutscene(
                inst, "rw_sq1_morg_1", "Morg Peatbarrel", inst.partnerId,
                smash
                    ? "/sad My whole still, gone in the muck... alright, alright—I'm walking with you to Bailiff Korin."
                    : "/fear Take the iron then—just keep those torch-carriers off me on the way to Bailiff Korin!",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* sq = storylines_.find("watch-side-mire-" + playerId); sq && !sq->steps.empty())
        {
            rwMarkObDone(*sq, 1, playerId, now());
            sq->steps[0].marker = watchNpcMarker("rm_bailiff_korin_fen", "Report to Bailiff Korin Fen (Fenshore)", 14.0);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "rw_sq1_turnin")
    {
        if (auto* sq = storylines_.find("watch-side-mire-" + playerId))
        {
            rwMarkObDone(*sq, 2, playerId, now());
            if (!sq->steps.empty()) sq->steps[0].marker = {};
            sq->state = "completed"; sq->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWatchReward(c, playerId, 6, "Solved the Mire Ripper murders in Fenshore, clearing an innocent Maverick.", 40,
                         "", "", "", "Lantern of the Sallow Fens");
        closeScene();
        if (c) system(c, "OUTPOST CASE COMPLETE: The Mire Ripper! Earned title 'Lantern of the Sallow Fens' and 40 copper.");
        return true;
    }

    // --- OUTPOST CASE 2: THE SAND-STRIDER TOLL ---
    if (origin == "rw_sq2_offer")
    {
        closeScene();
        if (index == 0)
        {
            storylines::Storyline fresh;
            fresh.id = "watch-side-sand-" + playerId;
            fresh.kind = "personal";
            fresh.source = "storykeeper";
            fresh.templateId = "camp-ridgemere-watch";
            fresh.owner = playerId;
            fresh.title = "Outpost Case: The Sand-Strider Toll";
            fresh.premise = "A desert crime boss bribed the Ochre Canyon Watch squad to triple-tax caravans. Break the toll ring and bring the bribe roster to Caravan-Master Darek Ochre.";
            fresh.state = "running";
            fresh.began = now();
            fresh.lastActivity = now();
            fresh.participants[playerId] = {now(), -1};
            fresh.tracking.insert(playerId);
            storylines::Step st;
            st.title = "The Sand-Strider Toll";
            st.text = "Inspect The Sand-Strider Toll Post in Ochre Canyon, break the bribed enforcers alongside Corporal Dain, and turn the roster in to Caravan-Master Darek Ochre.";
            st.marker = watchLandmarkMarker("poi_canyon_tollbooth", "Examine The Sand-Strider Toll Post (Ochre Canyon)", 24.0);
            storylines::Objective ob0, ob1, ob2;
            ob0.kind = "examined"; ob0.line = "Examine The Sand-Strider Toll Post for double-column bribe ledgers.";
            ob1.kind = "defeated"; ob1.line = "Drive off the Sand-Strider Boss & Bribed Enforcer alongside Corporal Dain.";
            ob2.kind = "told"; ob2.line = "Deliver the bribe roster to Caravan-Master Darek Ochre.";
            st.objectives.push_back(std::move(ob0));
            st.objectives.push_back(std::move(ob1));
            st.objectives.push_back(std::move(ob2));
            fresh.steps.push_back(std::move(st));
            storylines_.add(std::move(fresh));
            journalViews_.erase(playerId); record(StoryBook);
            if (c) system(c, "NEW OUTPOST CASE: The Sand-Strider Toll — Inspect The Sand-Strider Toll Post in Ochre Canyon!");
        }
        return true;
    }
    if (origin == "rw_sq2_toll")
    {
        if (inst.subPhase == 0)
        {
            if (auto* sq = storylines_.find("watch-side-sand-" + playerId))
                rwMarkObDone(*sq, 0, playerId, now());
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 2; // Combat watcher in watchCampaignTick!
            inst.phaseAt = nowT;
            if (auto* p = world_.entity(playerId))
            {
                rwEnsureBattleReady(*p);
                rwRepositionFoesNear(world_, *p, inst.guardIds);
            }
            if (auto* d = world_.entity(inst.partnerId)) d->leaderId = playerId;
            std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extra);
            if (!res.ok)
                for (const auto& gid : inst.guardIds)
                    if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            if (auto* sq = storylines_.find("watch-side-sand-" + playerId); sq && !sq->steps.empty())
            {
                rwMarkObDone(*sq, 1, playerId, now());
                sq->steps[0].marker = watchNpcMarker("rm_caravan_darek_ochre", "Deliver bribe roster to Caravan-Master Darek Ochre", 16.0);
                storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
            }
            closeScene();
            return true;
        }
        return true;
    }
    if (origin == "rw_sq2_turnin")
    {
        if (auto* sq = storylines_.find("watch-side-sand-" + playerId))
        {
            rwMarkObDone(*sq, 2, playerId, now());
            if (!sq->steps.empty()) sq->steps[0].marker = {};
            sq->state = "completed"; sq->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWatchReward(c, playerId, 6, "Broke the Sand-Strider bribe ring in Ochre Canyon.", 45,
                         "", "", "", "Breaker of the Crooked Toll", "ridgemere_watch");
        awardWatchReward(c, playerId, 5, "Restored honest caravan passage through Ochre Canyon.", 0, "", "", "", "", "wharf_caravan_guild");
        closeScene();
        if (c) system(c, "OUTPOST CASE COMPLETE: The Sand-Strider Toll! Earned title 'Breaker of the Crooked Toll' and 45 copper.");
        return true;
    }

    // --- OUTPOST CASE 3: THE HARVEST RUSTLERS ---
    if (origin == "rw_sq3_offer")
    {
        closeScene();
        if (index == 0)
        {
            storylines::Storyline fresh;
            fresh.id = "watch-side-harvest-" + playerId;
            fresh.kind = "personal";
            fresh.source = "storykeeper";
            fresh.templateId = "camp-ridgemere-watch";
            fresh.owner = playerId;
            fresh.title = "Outpost Case: The Harvest Rustlers";
            fresh.premise = "Grain sacks are vanishing from Sunfields toward The Burnt Windmill Ring, yet no farmer raises alarm. Uncover the truth and report back to Factor Maren Sunfield.";
            fresh.state = "running";
            fresh.began = now();
            fresh.lastActivity = now();
            fresh.participants[playerId] = {now(), -1};
            fresh.tracking.insert(playerId);
            storylines::Step st;
            st.title = "The Harvest Rustlers";
            st.text = "Search The Burnt Windmill Ring in Sunfields to find who is moving grain sacks, then report to Factor Maren Sunfield.";
            st.marker = watchLandmarkMarker("poi_sunfields_mill_ruin", "Search The Burnt Windmill Ring (Sunfields)", 24.0);
            storylines::Objective ob0, ob1;
            ob0.kind = "searched"; ob0.line = "Search The Burnt Windmill Ring and question the grain carrier.";
            ob1.kind = "told"; ob1.line = "Report your verdict to Road-Factor Maren Sunfield.";
            st.objectives.push_back(std::move(ob0));
            st.objectives.push_back(std::move(ob1));
            fresh.steps.push_back(std::move(st));
            storylines_.add(std::move(fresh));
            journalViews_.erase(playerId); record(StoryBook);
            if (c) system(c, "NEW OUTPOST CASE: The Harvest Rustlers — Search The Burnt Windmill Ring in Sunfields!");
        }
        return true;
    }
    if (origin == "rw_sq3_mill")
    {
        if (inst.subPhase == 0)
        {
            const bool mercy = (index == 0);
            if (auto* sq = storylines_.find("watch-side-harvest-" + playerId))
                rwSetChoice(*sq, "harvest", mercy ? "mercy" : "strict");
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "rw_sq3_mill_1", "Farmer Oswin", inst.partnerId,
                mercy
                    ? "/happy Bright One keep you, badge—a real Watch patrol on our lane means my pups eat through winter without bowing to brigands!"
                    : "/sad Take the sacks then... just pray you send enough steel to keep Vane's outriders off our barn doors tonight.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (auto* sq = storylines_.find("watch-side-harvest-" + playerId); sq && !sq->steps.empty())
        {
            rwMarkObDone(*sq, 0, playerId, now());
            sq->steps[0].marker = watchNpcMarker("rm_factor_maren_sunfield", "Report to Factor Maren Sunfield (Sunfields)", 16.0);
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        closeScene();
        return true;
    }
    if (origin == "rw_sq3_turnin")
    {
        if (auto* sq = storylines_.find("watch-side-harvest-" + playerId))
        {
            rwMarkObDone(*sq, 1, playerId, now());
            if (!sq->steps.empty()) sq->steps[0].marker = {};
            sq->state = "completed"; sq->lastActivity = now();
            storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
        }
        awardWatchReward(c, playerId, 5, "Resolved the Sunfields Harvest Rustlers crisis.", 35,
                         "", "", "", "Shield of the Shires");
        closeScene();
        if (c) system(c, "OUTPOST CASE COMPLETE: The Harvest Rustlers! Earned title 'Shield of the Shires' and 35 copper.");
        return true;
    }

    return false;
}

// ============================================================================
// Watch Campaign Tick: Empty-Cell Cleanup, Walk-In Choreography & Combat Watchers
// ============================================================================
void Game::watchCampaignTick(double real)
{
    // 1. Always sweep empty private Watch instances FIRST (prevents any instance cell memory leak!)
    std::vector<std::string> emptyInst;
    for (const auto& [cid, cell] : world_.cells())
    {
        if (cid.rfind("inst_watch_bridge_", 0) != 0 &&
            cid.rfind("inst_watch_road_", 0) != 0 &&
            cid.rfind("inst_watch_ford_", 0) != 0 &&
            cid.rfind("inst_watch_envoy_", 0) != 0 &&
            cid.rfind("inst_watch_desk_", 0) != 0 &&
            cid.rfind("inst_watch_hale_", 0) != 0 &&
            cid.rfind("inst_watch_siege_", 0) != 0 &&
            cid.rfind("inst_watch_finale_", 0) != 0)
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
        if (inst.step == 32)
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
            const std::string pId = inst.partnerId;
            const std::string cId = inst.crumId;
            const std::string vId = inst.verrickId;
            const std::string oldCell = inst.cellId;
            tutorials_.erase(pid);
            if (oldCell.rfind("inst_watch_", 0) != 0)
            {
                if (pId.rfind("inst_watch_", 0) == 0) world_.removeInstanceNpc(pId);
                if (cId.rfind("inst_watch_", 0) == 0) world_.removeInstanceNpc(cId);
                if (vId.rfind("inst_watch_", 0) == 0) world_.removeInstanceNpc(vId);
                for (const auto& g : gids)
                    if (g.rfind("inst_watch_", 0) == 0) world_.removeInstanceNpc(g);
            }
            continue;
        }

        // Bridge Stage 1: Infirmary Healer physically walks up to greet you!
        if (inst.origin == "rw_bridge_heal" && inst.subPhase == 0)
        {
            if (auto* h = world_.entity(inst.partnerId))
            {
                Vec2 goal{player->position.x, player->position.y - 1.5};
                rwStepToward(*h, goal, 2.2, real);
                player->facing = std::atan2(h->position.y - player->position.y, h->position.x - player->position.x);
            }
            if (nowT - inst.phaseAt >= 1.2)
            {
                if (auto* h = world_.entity(inst.partnerId))
                {
                    h->velocity = {};
                    h->facing = std::atan2(player->position.y - h->position.y, player->position.x - h->position.x);
                }
                inst.subPhase = 1;
                inst.phaseAt = nowT;
                tutorialShowCutscene(
                    inst, "rw_bridge_heal_0", "Infirmary Healer", inst.partnerId,
                    "/surprise By the Bright One—sit still before you split that shoulder wider! /concern Mud, lime dust, and iron bruising from muzzle to ribs... what hit you on the Rainward Road?",
                    {"\"Brigands wearing Watch steel ambushed my escort wagon—and blew a Watch signal horn.\"",
                     "\"Just road-trouble. Patch the shoulder so I can walk to the Commons.\""});
                if (conn) sendSnapshot(conn);
            }
            continue;
        }

        if (inst.subPhase != 2 || inst.guardIds.empty() || inst.cutActive)
            continue;
        if (world_.inBattle(pid) || nowT - inst.phaseAt < 0.9)
            continue;

        const bool allDown = rwAllFoesDown(world_, inst.guardIds, inst.cellId);
        const bool playerLost = !allDown && (player->downedLeft > 0.0 || player->hurt >= 99.0);
        if (playerLost)
        {
            rwEnsureBattleReady(*player);
            rwRepositionFoesNear(world_, *player, inst.guardIds);
            for (const std::string& aid : {inst.partnerId, inst.crumId, inst.verrickId})
            {
                if (aid.empty()) continue;
                // Never pull caged captive Watch Recruit Harlen into the Rainwood retry fight!
                if (inst.origin == "rw_3_2_forest" && aid == inst.crumId) continue;
                if (auto* a = world_.entity(aid))
                {
                    world_.reviveTutorialEntity(aid, 100.0);
                    a->dead = false; a->posture = "standing"; a->stamina = 100.0; a->leaderId = pid;
                }
            }
            for (const auto& gid : inst.guardIds)
                if (auto* g = world_.entity(gid))
                {
                    world_.reviveTutorialEntity(gid, std::min(100.0 - g->hurt, 36.0));
                    g->dead = false; g->posture = "standing"; g->stamina = 36.0;
                }
            inst.phaseAt = nowT;
            if (conn) system(conn, "You rally behind Watch shields—catch your breath and push back!");
            if (!inst.guardIds.empty())
            {
                std::vector<std::string> extra(inst.guardIds.begin() + 1, inst.guardIds.end());
                const auto res = world_.startScriptedBattle(pid, inst.guardIds[0], extra);
                if (!res.ok)
                    for (const auto& gid : inst.guardIds)
                        if (auto* g = world_.entity(gid)) { g->hurt = 100.0; g->downedLeft = 30.0; }
            }
            if (conn) sendSnapshot(conn);
            continue;
        }

        // Victory! Keep foes downed and show the dramatic post-battle cutscene!
        for (const auto& gid : inst.guardIds)
        {
            inst.downedGuards.insert(gid);
            if (auto* g = world_.entity(gid)) { g->downedLeft = 999.0; g->state = "downed"; g->posture = "lying"; g->hurt = 100.0; }
        }
        world_.endTutorialBattle(pid);
        rwEnsureBattleReady(*player);
        inst.playerLocked = true;
        inst.subPhase = 3;
        inst.phaseAt = nowT;

        if (inst.origin == "rw_1_1_cart")
        {
            tutorialShowCutscene(
                inst, "rw_1_1_post", "Watch Sergeant Bettany Nailley", inst.partnerId,
                "/happy Clean work—neither of them got a horn to their jaws! /concern Look at this chalk tally tucked inside his belt: Sump Cellar Pits markings. Somebody down in the Sump is fencing our steel for them.",
                {});
        }
        else if (inst.origin == "rw_2_3_pass")
        {
            tutorialShowCutscene(
                inst, "rw_2_3_post_brig", "Brigand Pass Vanguard", inst.guardIds.empty() ? "" : inst.guardIds[0],
                "/amused Ha... think you caught your Quartermaster, Watch-pup? /cruel Brand Mudridge never wrote us a line. Our friend inside the Keep had a spare key to his desk—and Brand just figured it out too late!",
                {});
        }
        else if (inst.origin == "rw_3_2_forest")
        {
            const bool hadBridge = storylines_.find("watch-bridge-" + pid) != nullptr;
            tutorialShowCutscene(
                inst, "rw_3_2_post_harlen", "Watch Recruit Harlen", inst.crumId,
                hadBridge
                    ? "/happy Bright One bless you both—thought we'd never see Ridgemere again! /sad Wait... you're the escort survivor from the Rainward Road, aren't you? Their lieutenant bragged over the fire that your Captain Torin held that creek long enough for two farmsteads to bolt into the woods."
                    : "/happy Bright One bless you both—thought we'd never see Ridgemere again! /sad Their camp officer bragged over the fire that they'd be marching straight on Northgate Bridge before the next storm clears!",
                {});
        }
        else if (inst.origin == "rw_4_3_siege")
        {
            tutorialTriggerSound(inst, "stoneSlide", true, 19.0, 10.8);
            tutorialShowCutscene(
                inst, "rw_4_3_post_vane", "Commander Vane Ironfang", inst.guardIds.empty() ? "" : inst.guardIds[0],
                "/sad Enough... lower the pikes. My line's broken. /stern Do it quick on the bridge for Valen's silk coat—or march me into open court so every wolf in Ridgemere hears what the Concord did to the Third Garrison.",
                {});
        }
        else if (inst.origin == "rw_sq2_toll")
        {
            tutorialShowCutscene(
                inst, "rw_sq2_post", "Watch Corporal Dain", inst.partnerId,
                "/happy Thought I was the only clean stripe left in the gorge! /normal Take their bribe roster back to Caravan-Master Darek Ochre so we can put honest Watch wolves back on this gate.",
                {});
        }
        updateMovementModes();
        if (conn) sendSnapshot(conn);
    }
}

} // namespace ratw::game
