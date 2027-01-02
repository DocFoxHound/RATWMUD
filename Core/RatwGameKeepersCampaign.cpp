// ============================================================================
// Keepers of the Old Stones — Gifted Opening ("By Candle and Ribbon"),
// Bridge Quest ("A Lantern Inside the Glass"), Main Campaign
// ("The Gospel of Fire or Silence", Acts I-IV), and 3 Clerical Sidequests.
//
// Works natively on BOTH standalone --world-export servers (browser preview)
// and live Postgres worlds, synchronized with:
//   - Data/Social/origins.json (gifted_keepers_clerk)
//   - Data/Storylines/ridgemere3/origins/keepers-novice.json
//   - Data/Storylines/ridgemere3/factions/camp-old-stones.json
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
std::string kLower(std::string s)
{
    for (char& ch : s)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

Appearance keepersWolfLook(const std::string& seed, bool elder, const char* forceSex)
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
    a.stature = elder ? "average" : ((h >> 5) & 1 ? "short" : "average");
    a.baseColor = elder ? 3 : int((h >> 7) % 8);
    a.gradientColor = elder ? 2 : int((h >> 11) % 8);
    a.markingColor = elder ? 1 : int((h >> 15) % 8);
    a.gradientAmount = 0.42;
    a.patternAmount = 0.5;
    a.pattern = Patterns[(h >> 19) % 4];
    return a;
}

bool kObDone(const storylines::Storyline* q, std::size_t idx)
{
    return q && !q->steps.empty() && idx < q->steps[0].objectives.size() && q->steps[0].objectives[idx].done();
}

void kMarkObDone(storylines::Storyline& q, std::size_t idx, const std::string& who, std::int64_t when)
{
    if (!q.steps.empty() && idx < q.steps[0].objectives.size() && !q.steps[0].objectives[idx].done())
    {
        q.steps[0].objectives[idx].doneAt = when;
        q.steps[0].objectives[idx].doneBy = who;
        q.lastActivity = when;
    }
}

std::string kChoice(const storylines::Storyline* q, const std::string& key, const std::string& def = {})
{
    if (!q || !q->choices.isObject())
        return def;
    const std::string v = q->choices.string(key);
    return v.empty() ? def : v;
}

void kSetChoice(storylines::Storyline& q, const std::string& key, const std::string& val)
{
    if (!q.choices.isObject())
        q.choices = json::Value::object();
    q.choices.set(key, val);
}

void kStepToward(Entity& e, Vec2 goal, double speed, double dt)
{
    const double dx = goal.x - e.position.x, dy = goal.y - e.position.y;
    const double d = std::hypot(dx, dy);
    if (d < 0.08)
    {
        e.position = goal;
        e.velocity = {};
        return;
    }
    const double step = std::min(d, speed * dt);
    e.position.x += (dx / d) * step;
    e.position.y += (dy / d) * step;
    e.facing = std::atan2(dy, dx);
    e.velocity = {(dx / d) * speed, (dy / d) * speed};
}

std::string giftDisplayName(const std::string& fam)
{
    if (fam.empty()) return "Gifted";
    return gifts::name(fam);
}

std::string giftTellObservation(const std::string& fam)
{
    if (fam == "fire") return "you're already holding your breath—classic Fire Tell";
    if (fam == "earth") return "you're bracing your bare paws into the limestone—classic Earth Tell";
    if (fam == "water") return "your claws are already resting near your waterskin—classic Water Tell";
    if (fam == "wind") return "that long, drawn-out breath gives away a Wind wolf every time";
    if (fam == "sound") return "that low, open-throated hum carries right up the pillars—Sound Gift";
    if (fam == "blinker") return "that restless little weight-shift on your hind paws—Blinker Tell";
    if (fam == "gravity") return "your paws are tapping the flagstones in rhythm—Gravity Tell";
    if (fam == "seer") return "your eyes are already going pale and glassy—a Seer's Tell";
    return "your Gift is humming right under your fur";
}

std::string giftWorkInstruction(const std::string& fam)
{
    if (fam == "seer")
        return "Open Character (right sidebar) → Equipment & Loadout tab and click ATTUNE under your Gift box to read the hidden catch inside the swollen reliquary chest.";
    return "Open Character (right sidebar) → Equipment & Loadout tab and click USE under your Gift box to channel your Gift onto the swollen Cathedral reliquary chest.";
}

std::string giftCombatTip(const std::string& fam)
{
    if (fam == "fire") return "Use Flare or Heat Sense from your Gift bar to stagger the scavengers, then bite alongside Agnes!";
    if (fam == "earth") return "Use Loosen Ground or Firm Footing from your Gift bar to control the flagstones, then press with Agnes!";
    if (fam == "water") return "Use Splash Eyes or Slick from your Gift bar to blind or trip the scavengers, then strike with Agnes!";
    if (fam == "wind") return "Use Air Blast or Back Breeze from your Gift bar to blind the scavengers and keep moving with Agnes!";
    if (fam == "sound") return "Use Throw Voice or Steady Beat from your Gift bar to disrupt the scavengers and speed Agnes up!";
    if (fam == "blinker") return "Use Blink or arm Slip from your Gift bar to outflank the scavengers alongside Agnes!";
    if (fam == "gravity") return "Use Burden or Lighten from your Gift bar to weigh the scavengers down while you and Agnes strike!";
    if (fam == "seer") return "Use Read the Line or Forewarn from your Gift bar to predict their blows and protect Agnes!";
    return "Click one of your Gifted combat abilities on the fight bar, face your foe, and strike alongside Agnes!";
}

std::string giftThorneScent(const std::string& fam)
{
    if (fam == "fire") return "charred wax and held-breath heat";
    if (fam == "earth") return "cracked limestone dust and raw ground-sense";
    if (fam == "water") return "cold drawn damp and disturbed timber";
    if (fam == "wind") return "sharp cellar gusts that had no window to enter by";
    if (fam == "sound") return "ringing stone resonance";
    if (fam == "blinker") return "the ozone snap of a Blinker's hop";
    if (fam == "gravity") return "shifted stone weight and scuffed flagstones";
    if (fam == "seer") return "a Seer's glassy stare still lingering on your muzzle";
    return "active Giftwork";
}

int currentKeepersAct(const storylines::Storyline* q)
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

bool kAllFoesDown(const World& world, const std::vector<std::string>& guardIds)
{
    if (guardIds.empty())
        return false;
    for (const auto& gid : guardIds)
    {
        if (const auto* g = world.entity(gid))
            if (g->downedLeft <= 0.0 && g->hurt < 99.0)
                return false;
    }
    return true;
}

void kRepositionFoesNear(World& world, const Entity& player, const std::vector<std::string>& guardIds)
{
    for (std::size_t i = 0; i < guardIds.size(); ++i)
    {
        if (auto* g = world.entity(guardIds[i]))
        {
            const double angle = (i % 2 == 0) ? 0.45 : -0.45;
            Vec2 target{player.position.x + std::cos(angle) * 1.6, player.position.y + std::sin(angle) * 1.6};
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
} // namespace

// ============================================================================
// Shared Helpers (Rewards, Dynamic Markers, Scene Launcher)
// ============================================================================
storylines::Marker Game::keepersNpcMarker(const std::string& npcId, const std::string& label, double radius) const
{
    if (world_.entity(npcId))
        return sumpNpcMarker(npcId, label, radius);
    return {"w_ridgemere_0_0", label, 231.0, 175.0, radius};
}

storylines::Marker Game::keepersLandmarkMarker(const std::string& lmId, const std::string& label, double radius) const
{
    if (const auto* lm = world_.landmark(lmId))
    {
        if (const auto* c = world_.cell(lm->cellId))
        {
            if (c->outdoors)
                return {lm->cellId, label, lm->x, lm->y, radius};
            // 1-hop: direct indoor -> outdoor door
            for (const auto& [did, d] : world_.doors())
            {
                if (d.targetCell == lm->cellId)
                {
                    if (const auto* src = world_.cell(d.cellId); src && src->outdoors)
                        return {d.cellId, label, d.position.x, d.position.y, radius};
                }
            }
            // 2-hop: sub-interior (e.g. Cathedral Crypt -> Cathedral Nave -> w_ridgemere_0_0)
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
    return {"w_ridgemere_0_0", label, 231.0, 175.0, radius};
}

void Game::awardKeepersReward(Connection* c, const std::string& playerId, int standingDelta, const std::string& reason,
                              int copperBonus, const std::string& itemId, const std::string& /*itemTag*/,
                              const std::string& /*itemName*/, const std::string& titleText,
                              const std::string& factionKey)
{
    if (standingDelta != 0)
    {
        const std::string fid = factionKey.empty() ? std::string("old_stones_circle") : factionKey;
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
        if (pay > 0 && world_.society().shift("treasury", playerId, "", 0, pay, "keepers campaign reward"))
            record(Economy, playerId);
    }
    if (!itemId.empty())
    {
        if (world_.society().canCreate(playerId, itemId, 1))
        {
            world_.society().create(playerId, itemId, 1, "keepers campaign reward");
            record(Economy, playerId);
        }
    }
    if (!titleText.empty())
    {
        if (auto* e = world_.entity(playerId))
        {
            const double today = world_.calendarDays();
            StoryTitle t{titleText, "realm", "camp-old-stones", "keepers-campaign", today, -1.0};
            auto& list = e->titles;
            auto same = std::find_if(list.begin(), list.end(),
                                     [&](const StoryTitle& o) { return kLower(o.title) == kLower(titleText); });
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

void Game::startKeepersScene(Connection* c, const std::string& playerId, const std::string& sceneId,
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
    inst.step = 24;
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
// PART A: GIFTED OPENING TUTORIAL — "BY CANDLE AND RIBBON" (step == 21..23)
//   Space 1 (step 21): Cathedral Nave — Giftwork, Tell, Vestry Chest, Party Invite Agnes
//   Space 2 (step 22): Cathedral Crypt — Senses + Broken Seal + 2v2 Gifted Combat w/ Agnes
//   Space 3 (step 23): Cathedral Nave — Inquisitor Thorne Confrontation + Title Card
// ============================================================================
bool Game::startKeepersTutorial(Connection* c, const std::string& playerId)
{
    auto* player = world_.entity(playerId);
    if (!player)
        return false;

    const std::string naveCell = "inst_keepers_nave_" + playerId;
    if (!world_.cell(naveCell))
    {
        if (!world_.cloneIndoorInstance("r2_the_cathedral_of_ridgemere", naveCell))
            return false;
    }

    // Clone Elara Chalkwell and Sister Agnes Wetley matching live Ridgemere 3 residents!
    const std::string elaraId = "inst_keepers_elara_" + playerId;
    const std::string agnesId = "inst_keepers_agnes_" + playerId;

    const Entity* liveElara = world_.entity("rm_archivist_elara");
    const Entity* liveAgnes = world_.entity("rm_agnes_wetley");

    if (!world_.entity(elaraId))
    {
        Appearance elLook = liveElara ? Appearance(*liveElara->appearance) : keepersWolfLook("rm_archivist_elara", true, "female");
        auto& e = world_.addInstanceNpc(elaraId, "Archivist Elara Chalkwell", naveCell, {19.5, 14.5}, -1.5708, elLook);
        e.description = liveElara ? liveElara->description
                                  : "An ink-stained elder scholar-wolf in gray Keepers robes with sharp, patient eyes.";
        e.age = liveElara ? liveElara->age : 49;
        e.pace = 2;
    }
    if (!world_.entity(agnesId))
    {
        Appearance agLook = liveAgnes ? Appearance(*liveAgnes->appearance) : keepersWolfLook("rm_agnes_wetley", false, "female");
        auto& a = world_.addInstanceNpc(agnesId, "Sister Agnes Wetley", naveCell, {21.2, 15.2}, -1.5708, agLook);
        a.description = liveAgnes ? liveAgnes->description
                                  : "A young, earnest Cathedral clerk hugging a bundle of red-ribboned scrolls.";
        a.age = liveAgnes ? liveAgnes->age : 31;
        a.pace = 2;
    }

    // Place player beside the front lectern in the hushed Cathedral Nave!
    Vec2 startSpot{19.5, 5.5}, walkable{};
    if (world_.findWalkableNear(naveCell, startSpot, walkable))
        startSpot = walkable;
    world_.teleport(playerId, naveCell, startSpot.x, startSpot.y);
    player = world_.entity(playerId);
    if (!player)
        return false;
    player->facing = 1.5708; // Facing south down the red-carpet nave
    player->velocity = {};
    player->path.clear();
    player->hurt = 0.0;
    player->stamina = 100.0;
    player->mana = std::max(player->mana, 60.0);

    TutorialInstance inst;
    inst.origin = "gifted_keepers_clerk";
    inst.title = "By Candle and Ribbon";
    inst.cellId = naveCell;
    inst.returnCell = "w_ridgemere_0_0";
    inst.returnPos = {231.0, 175.0};
    inst.step = 21;
    inst.subPhase = 0;
    inst.totalSteps = 3;
    inst.phaseAt = world_.time();
    inst.playerLocked = true;
    inst.partnerId = agnesId;
    inst.verrickId = elaraId; // Reuse slot cleanly for Elara in Space 1

    tutorialTriggerFade(inst, "in", "BY CANDLE AND RIBBON", "The Cathedral of Ridgemere", 1800);
    tutorials_[playerId] = std::move(inst);
    updateMovementModes();
    if (c)
        sendSnapshot(c);
    return true;
}

void Game::grantKeepersBridgeQuest(Connection* c, const std::string& playerId, bool announce)
{
    const std::string qId = "keepers-bridge-" + playerId;
    if (storylines_.find(qId))
        return;

    storylines::Storyline q;
    q.id = qId;
    q.kind = "personal";
    q.source = "storykeeper";
    q.templateId = "origin-keepers-novice";
    q.owner = playerId;
    q.title = "A Lantern Inside the Glass";
    q.premise = "After surviving relic scavengers in the Cathedral crypt and drawing Inquisitor Thorne Ashveil's cold scrutiny, report privately to Archivist Elara Chalkwell at The Records Office and receive your formal Canonization commission from Abbot Lionel Ropestack.";
    q.state = "running";
    q.began = now();
    q.lastActivity = now();
    q.participants[playerId] = {now(), -1};
    q.tracking.insert(playerId);

    // Carry forward any choices made in Part A (if completed rather than skipped)
    if (const auto tit = tutorials_.find(playerId); tit != tutorials_.end())
        for (const auto& [k, v] : tit->second.extraChoices)
            kSetChoice(q, k, v);

    storylines::Step st;
    st.title = "A Lantern Inside the Glass";
    st.text = "The Cathedral bells fade into the rain behind you. Cross Records Square to The Records Office and speak privately with Archivist Elara Chalkwell about the broken silver-eyed seal, then meet Abbot Lionel Ropestack inside The Cathedral of Ridgemere to begin your Canonization assignment.";
    st.marker = keepersNpcMarker("rm_archivist_elara", "Archivist Elara Chalkwell (The Records Office)", 14.0);

    storylines::Objective ob1;
    ob1.kind = "told";
    ob1.line = "Speak privately with Archivist Elara Chalkwell at The Records Office about the Cathedral crypt.";
    st.objectives.push_back(std::move(ob1));

    storylines::Objective ob2;
    ob2.kind = "told";
    ob2.line = "Speak with Abbot Lionel Ropestack inside The Cathedral of Ridgemere to receive your Canonization commission.";
    st.objectives.push_back(std::move(ob2));

    q.steps.push_back(std::move(st));
    storylines_.add(std::move(q));
    journalViews_.erase(playerId);
    record(StoryBook);

    if (announce && c)
        system(c, "NEW QUEST: A Lantern Inside the Glass — Open your Journal (Jour) or World Map (M) and head to The Records Office to speak with Archivist Elara Chalkwell.");
}

void Game::finishKeepersTutorial(Connection* c, const std::string& playerId, bool skipped)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    const std::string oldCell = it->second.cellId;
    const std::string partnerId = it->second.partnerId;
    const std::map<std::string, std::string> savedChoices = it->second.extraChoices;
    const bool kitWasTaken = it->second.kitTaken;

    // Remove temporary party tie with instanced Agnes cleanly
    if (!partnerId.empty())
        parties_.releaseCompanion(partnerId);

    // Ensure starting kit is granted if skipped before looting the Vestry Chest!
    if (skipped || !kitWasTaken)
    {
        if (auto* p = world_.entity(playerId))
        {
            const auto giveIfMissing = [&](const std::string& itemId, int qty, bool autoWear) {
                const auto* acc = world_.society().account(playerId);
                int have = acc ? Society::stock(*acc, itemId) : 0;
                for (const auto& w : p->worn)
                    if (w.second == itemId) ++have;
                if (have < qty && world_.society().canCreate(playerId, itemId, qty - have))
                {
                    world_.society().create(playerId, itemId, qty - have, "keepers opening kit");
                    if (autoWear)
                        world_.wear(playerId, itemId, itemId == "satchel" ? "chest_left" : "paws");
                    record(Economy | Character, playerId);
                }
            };
            giveIfMissing("satchel", 1, true);
            // Earth wolves keep bare paws so Earth combat Gifts work immediately!
            giveIfMissing("leg_guards", 1, p->gift != "earth");
            giveIfMissing("meal", 2, false);
            if (p->gift == "water")
            {
                giveIfMissing("waterskin", 1, false);
                giveIfMissing("water", 2, false);
            }
        }
    }

    // Grant Bridge Quest BEFORE erasing TutorialInstance so opening choices copy cleanly!
    grantKeepersBridgeQuest(c, playerId, true);
    if (auto* bq = storylines_.find("keepers-bridge-" + playerId))
    {
        for (const auto& [k, v] : savedChoices)
            kSetChoice(*bq, k, v);
        storylines_.touch();
        record(StoryBook);
    }

    tutorials_.erase(it);
    if (oldCell.rfind("inst_keepers_", 0) == 0)
        world_.removeInstanceCell(oldCell);

    // Place player cleanly outside The Cathedral of Ridgemere on live w_ridgemere_0_0!
    Vec2 exitSpot{231.0, 175.0}, walkable{};
    if (world_.findWalkableNear("w_ridgemere_0_0", exitSpot, walkable))
        exitSpot = walkable;
    world_.teleport(playerId, "w_ridgemere_0_0", exitSpot.x, exitSpot.y);
    if (auto* p = world_.entity(playerId))
    {
        p->velocity = {};
        p->path.clear();
        p->hurt = 0.0;
        p->downedLeft = 0.0;
        p->stamina = 100.0;
        p->mana = std::max(p->mana, 60.0);
        p->injuries.clear();
        p->speedCap = 1.0;
        record(Character, playerId);
    }
    updateMovementModes();
    if (c)
    {
        if (skipped)
            system(c, "Skipped opening tutorial for Keepers Novice. Your starting kit is ready and 'A Lantern Inside the Glass' is active in your Journal.");
        sendSnapshot(c);
    }
}

bool Game::onKeepersTutorialAction(const std::string& playerId, const std::string& action)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return false;
    auto& inst = it->second;
    if (inst.origin != "gifted_keepers_clerk" || inst.step < 21 || inst.step > 23)
        return false;
    Connection* c = clientOf(playerId);
    auto* player = world_.entity(playerId);
    const double nowT = world_.time();

    // Space 1: Player channeled their Gifted work ability onto the Reliquary Chest!
    if (inst.step == 21 && inst.subPhase == 4 && action == "giftwork")
    {
        inst.usedGift = true;
        inst.subPhase = 5;
        inst.phaseAt = nowT;
        inst.playerLocked = true;
        inst.highlight.clear();
        inst.highlightLabel.clear();
        inst.openModal.clear();

        // Spawn the Vestry Supply Chest right beside the player!
        const std::string chestId = "inst_keepers_vestry_" + playerId;
        inst.containerId = chestId;
        WorldContainer wc;
        wc.id = chestId;
        wc.kind = "chest";
        wc.name = "Vestry Supply Chest";
        const bool isWater = player && player->gift == "water";
        wc.description = isWater
            ? "A cedar-lined Keepers vestry chest holding your clerk's satchel, leg guards, waterskin, fresh water, and two meals."
            : "A cedar-lined Keepers vestry chest holding your clerk's satchel, leg guards, and two meals.";
        wc.cellId = inst.cellId;
        wc.x = 22.5;
        wc.y = 5.5;
        wc.items = {{"satchel", 1}, {"leg_guards", 1}, {"meal", 2}};
        if (isWater)
        {
            wc.items.push_back({"waterskin", 1});
            wc.items.push_back({"water", 2});
        }
        world_.addContainer(std::move(wc));

        const std::string fam = player ? giftDisplayName(player->gift) : "Gifted";
        tutorialShowCutscene(
            inst, "keep_1_gift_praise", "Archivist Elara Chalkwell", inst.verrickId,
            "/satisfied Clean " + fam + " work—the rusted latch popped without cracking a single wax seal. /normal Notice the mana you spent, and remember your Tell: sharp eyes in the Cathedral read Tells the way clerks read ink. Grab your satchel and gear from that Vestry Chest beside you, then we'll pair you with Agnes.",
            {"Collect my clerk's kit from the Vestry Chest."});
        updateMovementModes();
        if (c) sendSnapshot(c);
        return true;
    }

    // Record early party invite cleanly if the player invited Agnes before subPhase 8!
    if (inst.step == 21 && inst.subPhase < 8 && action == "party_joined")
    {
        inst.partyInvited = true;
        return true;
    }

    // Space 1: Player looted the Vestry Supply Chest!
    if (inst.step == 21 && inst.subPhase == 6 && action == "container_take")
    {
        // Wait until the player has taken at least their satchel & leg guards (so single-item clicks don't strand kit)!
        auto hasKitItem = [&](const std::string& itemId) {
            if (const auto* acc = world_.society().account(playerId); acc && Society::stock(*acc, itemId) > 0)
                return true;
            if (player)
                for (const auto& [slot, wornId] : player->worn)
                    if (wornId == itemId) return true;
            return false;
        };
        if (!hasKitItem("satchel") || !hasKitItem("leg_guards"))
            return true;

        inst.kitTaken = true;
        // Equip satchel (and leg guards for non-Earth wolves; Earth wolves keep bare paws to channel Earth combat Gifts!)
        if (player)
        {
            world_.wear(playerId, "satchel", "chest_left");
            if (player->gift != "earth")
                world_.wear(playerId, "leg_guards", "paws");
            record(Character | Economy, playerId);
        }
        inst.phaseAt = nowT;
        inst.playerLocked = true;
        inst.highlight.clear();
        inst.highlightLabel.clear();

        if (inst.partyInvited || parties_.together(playerId, inst.partnerId))
        {
            inst.partyInvited = true;
            inst.subPhase = 9;
            tutorialShowCutscene(
                inst, "keep_1_descend", "Archivist Elara Chalkwell", inst.verrickId,
                "/stern Already teamed up with Agnes—good initiative. Bring up the two red-ribboned parish boxes from the eastern crypt alcove before Inquisitor Thorne finishes his evening inspection. /concern Keep your eyes sharp down there—the stairwell latch was loose this morning.",
                {"Head down the west aisle to the Crypt Stairs with Agnes."});
        }
        else
        {
            inst.subPhase = 7;
            tutorialShowCutscene(
                inst, "keep_1_party_ask", "Sister Agnes Wetley", inst.partnerId,
                "/happy All packed? Good—the crypt stairs are down the west aisle, and the damp gets thick down there. /anxious Invite me to your party before we head down so we don't lose sight of each other in the vaults!",
                {"Right-click Sister Agnes to invite her to my party."});
        }
        updateMovementModes();
        if (c) sendSnapshot(c);
        return true;
    }

    // Space 1: Player invited Agnes Wetley to their party!
    if (inst.step == 21 && inst.subPhase == 8 && action == "party_joined")
    {
        inst.partyInvited = true;
        inst.subPhase = 9;
        inst.phaseAt = nowT;
        inst.playerLocked = true;
        inst.highlight.clear();
        inst.highlightLabel.clear();
        tutorialShowCutscene(
            inst, "keep_1_descend", "Archivist Elara Chalkwell", inst.verrickId,
            "/stern Bring up the two red-ribboned parish boxes from the eastern crypt alcove before Inquisitor Thorne finishes his evening inspection. /concern Keep your eyes sharp down there—the stairwell latch was loose this morning.",
            {"Head down the west aisle to the Crypt Stairs with Agnes."});
        updateMovementModes();
        if (c) sendSnapshot(c);
        return true;
    }

    // Space 2: Player used Smell or Listen in the Crypt!
    if (inst.step == 22 && inst.subPhase == 2 && (action == "smell" || action == "listen"))
    {
        const bool nearAlcove = player && (player->position.x >= 9.0 || std::hypot(player->position.x - 15.0, player->position.y - 7.0) <= 7.5);
        if (!nearAlcove)
        {
            if (c)
                system(c, "Your senses pick up wet soot, scraped limestone dust, and muffled pawsteps farther east—head deeper into the crypt toward the eastern alcove!");
            return true;
        }
        if (action == "smell") inst.usedSmell = true;
        if (action == "listen") inst.usedListen = true;
        inst.subPhase = 3;
        inst.phaseAt = nowT;
        inst.playerLocked = true;
        inst.highlight.clear();
        inst.highlightLabel.clear();
        tutorialShowCutscene(
            inst, "keep_2_broken_seal", "Sister Agnes Wetley", inst.partnerId,
            "/surprise Wait—look behind that loose limestone brick! Someone pried open the north parish box with an iron bar... /fear And that broken black wax seal underneath isn't the Bright One's sun-crest. That's a black wolf with silver eyes! If Inquisitor Thorne catches us holding heresy, we're finished—what do we do?!",
            {"\"Hide it in my satchel. Show Archivist Elara before anyone else sees it.\"",
             "\"We're clerks of the Concord—Abbot Lionel needs to see a tampered relic immediately.\"",
             "\"Say nothing to either of them yet. Pocket the seal until we know what it's worth.\""});
        updateMovementModes();
        if (c) sendSnapshot(c);
        return true;
    }

    return false;
}

bool Game::onKeepersTutorialReply(Connection* c, const std::string& playerId, int index)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return false;
    auto& inst = it->second;
    if (inst.origin != "gifted_keepers_clerk" || inst.step < 21 || inst.step > 23)
        return false;
    if (!inst.cutActive)
        return false;
    if (!inst.cutChoices.empty() && (index < 0 || index >= int(inst.cutChoices.size())))
        return false;

    auto* player = world_.entity(playerId);
    const double nowT = world_.time();
    const std::string fam = player ? player->gift : "";

    // ---------------- SPACE 1: CATHEDRAL NAVE (step == 21) ----------------
    if (inst.step == 21)
    {
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "keep_1_agnes_chest", "Sister Agnes Wetley", inst.partnerId,
                "/anxious Archivist—the parish courier dropped two ironbound boxes an hour ago, and the outer oak has already swollen shut in the rain. /concern I tried the clasp myself, I swear, it's rusted solid!",
                {"Step closer and inspect the swollen reliquary chest."});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            const std::string tell = giftTellObservation(fam);
            tutorialShowCutscene(
                inst, "keep_1_elara_motive", "Archivist Elara Chalkwell", inst.verrickId,
                "/amused Look at your posture—already " + tell + ". /normal Before you burn your mana on Concord paperwork, tell me honestly, clerk: why did a Gifted wolf take the gray robes of the Keepers?",
                {"\"To serve the Bright One and preserve Concord order.\"",
                 "\"Because old stones remember truths living wolves try to forget.\"",
                 "\"Because a Gifted wolf is safer under Cathedral robes than on the streets.\""});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            inst.extraChoices["keepers_motive"] = (index == 0 ? "devout" : index == 1 ? "seeker" : "pragmatic");
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            const std::string react = index == 0
                ? "/satisfied A devout answer—Abbot Lionel will like hearing that. Let's see if your Gift is as steady as your vows."
                : index == 1
                    ? "/surprise Careful saying that loud inside the nave, clerk—stones do remember, and not everyone wants them read. Show me what your Gift can do first."
                    : "/amused Honest, at least. Survival is a fine teacher in Ridgemere—now let's see you earn your keep with that Gift.";
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.highlight = "giftwork_btn";
            inst.highlightLabel = giftWorkInstruction(fam);
            inst.hint = inst.highlightLabel;
            tutorialSpeak(inst.verrickId, react);
            updateMovementModes();
            if (c)
            {
                system(c, "TIP: " + inst.highlightLabel);
                sendSnapshot(c);
            }
            return true;
        }
        if (inst.subPhase == 5)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 6;
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            inst.highlight = "crate";
            inst.highlightLabel = "Click the Vestry Supply Chest to take your clerk's kit";
            inst.hint = inst.highlightLabel;
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 7)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 8;
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            inst.highlight = "wheel:party:agnes";
            inst.highlightLabel = "Right-click Sister Agnes Wetley → Party → Invite";
            inst.hint = inst.highlightLabel;
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 9)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 10;
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.hint = "Walk to the Crypt Stairs along the west aisle (glowing marker).";
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        return true;
    }

    // ---------------- SPACE 2: CATHEDRAL CRYPT (step == 22) ----------------
    if (inst.step == 22)
    {
        if (inst.subPhase == 1)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            inst.playerLocked = false;
            inst.highlight = "smell_listen_btns";
            inst.highlightLabel = "Walk east into the crypt and use SMELL or LISTEN to inspect the disturbed alcove";
            inst.hint = inst.highlightLabel;
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            inst.extraChoices["opening_scroll"] = (index == 0 ? "elara" : index == 1 ? "lionel" : "pocket");
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            // Positional doorKnock soundwave cue from crypt archway!
            inst.soundKey = "crypt_scav_knock_" + std::to_string(++inst.seq);
            inst.soundCue = "doorKnock";
            inst.hasSoundPos = true;
            inst.soundX = std::max(4.0, (player ? player->position.x : 14.0) - 3.0);
            inst.soundY = player ? player->position.y : 7.0;

            // Spawn 2 hooded Relic Scavengers RIGHT beside the player on the crypt flagstones!
            const std::string scav1Id = "inst_keepers_scav1_" + playerId;
            const std::string scav2Id = "inst_keepers_scav2_" + playerId;
            Vec2 base = player ? player->position : Vec2{14.5, 7.0};
            Vec2 s1Spot{std::max(4.0, base.x - 2.0), base.y}, s2Spot{std::max(4.0, base.x - 2.0), std::min(15.0, base.y + 1.5)};
            Vec2 w1{}, w2{};
            if (world_.findWalkableNear(inst.cellId, s1Spot, w1)) s1Spot = w1;
            if (world_.findWalkableNear(inst.cellId, s2Spot, w2)) s2Spot = w2;

            if (!world_.entity(scav1Id))
            {
                auto& g = world_.addInstanceNpc(scav1Id, "Hooded Relic Scavenger", inst.cellId, s1Spot, 0.0,
                                                keepersWolfLook(scav1Id, false, "male"));
                g.description = "A lean wolf in soot-smudged leather gripping a notched iron crowbar.";
                g.age = 31;
                g.hurt = 30.0;
            }
            if (!world_.entity(scav2Id))
            {
                auto& g = world_.addInstanceNpc(scav2Id, "Crypt Looter", inst.cellId, s2Spot, 0.0,
                                                keepersWolfLook(scav2Id, false, "female"));
                g.description = "A quick-pawed scavenger carrying an oil-soaked sack of stolen parish seals.";
                g.age = 27;
                g.hurt = 35.0;
            }
            inst.guardIds = {scav1Id, scav2Id};

            if (auto* ag = world_.entity(inst.partnerId))
            {
                Vec2 aSpot{std::min(26.0, base.x + 1.4), base.y};
                Vec2 wa{};
                if (world_.findWalkableNear(inst.cellId, aSpot, wa)) aSpot = wa;
                ag->position = aSpot;
                ag->leaderId = playerId;
                ag->hurt = 0.0;
                ag->stamina = 100.0;
            }

            tutorialShowCutscene(
                inst, "keep_2_scav_ambush", "Hooded Relic Scavenger", scav1Id,
                "/cruel Well, look at that—two fresh ink-paws doing our digging for us! /anger Drop the red-ribboned box and that black wax seal right now. Nobody pays for dead hymns except the wolves who want them buried.",
                {"Stand beside Agnes and unleash your Gift!"});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 4)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 5;
            inst.phaseAt = nowT;
            inst.highlight = "battle_gift_btn";
            inst.highlightLabel = giftCombatTip(fam);
            inst.hint = inst.highlightLabel;
            if (player)
                player->mana = std::max(player->mana, 60.0);

            std::vector<std::string> extras;
            if (inst.guardIds.size() > 1)
                extras.assign(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extras);
            if (!res.ok)
            {
                // Clean fallback if battle couldn't start
                inst.subPhase = 6;
                inst.playerLocked = true;
                tutorialShowCutscene(
                    inst, "keep_2_won", "Sister Agnes Wetley", inst.partnerId,
                    "/surprise Your Gift drove them back into the dark! /anxious Grab the scroll-box—let's get back up to the Nave before whoever hired them sends more!",
                    {"Climb back up to the Cathedral Nave."});
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 6)
        {
            // Transition smoothly to Space 3: The Inquisitor's Shadow (Private Instanced Cathedral Nave)!
            const std::string oldCrypt = inst.cellId;
            const std::string inqCell = "inst_keepers_inquisitor_" + playerId;
            if (!world_.cell(inqCell))
                world_.cloneIndoorInstance("r2_the_cathedral_of_ridgemere", inqCell);

            const std::string lionelId = "inst_keepers_lionel_" + playerId;
            const std::string thorneId = "inst_keepers_thorne_" + playerId;
            const std::string agnes3Id = "inst_keepers_agnes3_" + playerId;

            const Entity* liveLionel = world_.entity("rm_lionel_ropestack");
            const Entity* liveThorne = world_.entity("rm_concord_inquisitor_thorne");
            const Entity* liveAgnes = world_.entity("rm_agnes_wetley");

            if (!world_.entity(lionelId))
            {
                Appearance look = liveLionel ? Appearance(*liveLionel->appearance) : keepersWolfLook("rm_lionel_ropestack", true, "male");
                auto& l = world_.addInstanceNpc(lionelId, "Abbot Lionel Ropestack", inqCell, {19.0, 5.0}, 1.5708, look);
                l.age = liveLionel ? liveLionel->age : 46;
            }
            if (!world_.entity(thorneId))
            {
                Appearance look = liveThorne ? Appearance(*liveThorne->appearance) : keepersWolfLook("rm_concord_inquisitor_thorne", true, "male");
                auto& t = world_.addInstanceNpc(thorneId, "Inquisitor Thorne Ashveil", inqCell, {21.2, 5.2}, 1.5708, look);
                t.age = liveThorne ? liveThorne->age : 48;
            }
            if (!world_.entity(agnes3Id))
            {
                Appearance look = liveAgnes ? Appearance(*liveAgnes->appearance) : keepersWolfLook("rm_agnes_wetley", false, "female");
                auto& a = world_.addInstanceNpc(agnes3Id, "Sister Agnes Wetley", inqCell, {18.2, 8.2}, -1.5708, look);
                a.age = liveAgnes ? liveAgnes->age : 31;
            }

            // Release old crypt party tie cleanly
            if (!inst.partnerId.empty())
                parties_.releaseCompanion(inst.partnerId);

            Vec2 navSpot{20.0, 8.5}, wSpot{};
            if (world_.findWalkableNear(inqCell, navSpot, wSpot)) navSpot = wSpot;
            world_.teleport(playerId, inqCell, navSpot.x, navSpot.y);
            if (auto* p = world_.entity(playerId))
            {
                p->facing = -1.5708;
                p->velocity = {};
                p->path.clear();
                p->hurt = 0.0;
                p->downedLeft = 0.0;
                p->stamina = 100.0;
                p->injuries.clear();
            }
            if (oldCrypt.rfind("inst_keepers_", 0) == 0)
                world_.removeInstanceCell(oldCrypt);

            inst.cellId = inqCell;
            inst.step = 23;
            inst.subPhase = 0;
            inst.phaseAt = nowT;
            inst.playerLocked = true;
            inst.partnerId = agnes3Id;
            inst.crumId = lionelId;
            inst.verrickId = thorneId;
            inst.guardIds.clear();
            inst.downedGuards.clear();
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.hint.clear();
            tutorialClearCutscene(inst);
            tutorialTriggerFade(inst, "in", "", "", 1200);
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        return true;
    }

    // ---------------- SPACE 3: THE INQUISITOR'S SHADOW (step == 23) ----------------
    if (inst.step == 23)
    {
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const std::string scent = giftThorneScent(fam);
            const std::string scrollPick = inst.extraChoices["opening_scroll"];
            const std::string opt0 = (scrollPick == "lionel")
                ? "Report the scavengers and broken lock—but hesitate before mentioning the silver-eyed seal in front of Thorne."
                : "Cover cleanly for Agnes and report only the broken lock—keeping the black wax seal hidden.";
            tutorialShowCutscene(
                inst, "keep_3_thorne_grill", "Inquisitor Thorne Ashveil", inst.verrickId,
                "/doubt Scavengers inside a locked Cathedral crypt... and " + scent + " still clinging thick to your coat. /stern Tell me plainly, Gifted clerk: what exactly were those wolves hunting beneath the altar?",
                {opt0,
                 "Report everything plainly—broken iron lock, scavengers, and a strange pre-Concord silver-eyed seal.",
                 "Bow humbly and praise the Inquisitor's vigilance while studying his eyes."});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            inst.extraChoices["opening_thorne"] = (index == 0 ? "guarded" : index == 1 ? "frank" : "cunning");
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            const std::string react = index == 0
                ? "/cruel Convenient how little you saw in the dark. /stern Sister Agnes—go copy the winter penance rolls in the upper gallery. Alone."
                : index == 1
                    ? "/surprise A pre-Concord wax seal, you say? /stern Hand it to the Prior's archive when you finish cataloging—and breathe no word of pagan carvings outside these walls. Sister Agnes, to the penance gallery."
                    : "/amused Smooth tongue for an ink-stained novice. /cruel Don't mistake politeness for trust, clerk. Sister Agnes—take the penance gallery tonight.";
            tutorialShowCutscene(
                inst, "keep_3_thorne_warn", "Inquisitor Thorne Ashveil", inst.verrickId,
                react + " /stern Remember this, clerk: a Gifted wolf in Concord robes is a lantern. Keep your flame inside the glass—and never mistake curiosity for faith.",
                {"Hold Thorne's gaze without blinking."});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "keep_3_lionel_sendoff", "Abbot Lionel Ropestack", inst.crumId,
                "/concern Breathe easy now that the Inquisitor has turned toward the cloister. /satisfied You showed real courage below the nave tonight. Step outside for fresh air, report to Archivist Elara at The Records Office in the morning, and then return to me for your Canonization commission.",
                {"Step out into the Ridgemere night."});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 4)
        {
            tutorialClearCutscene(inst);
            inst.subPhase = 5;
            inst.phaseAt = nowT;
            tutorialTriggerFade(inst, "title", "RUN AGAINST THE WORLD", "Echoes of the Old Stones", 2200);
            if (c) sendSnapshot(c);
            return true;
        }
        return true;
    }

    return false;
}

void Game::keepersTutorialTick(double real)
{
    if (tutorials_.empty())
        return;
    const double nowT = world_.time();
    std::vector<std::string> finishIds;

    for (auto& [playerId, inst] : tutorials_)
    {
        if (inst.origin != "gifted_keepers_clerk" || inst.step < 21 || inst.step > 23)
            continue;
        auto* player = world_.entity(playerId);
        Connection* conn = clientOf(playerId);
        if (!player)
            continue;
        const double elapsed = nowT - inst.phaseAt;

        // Keep downed scavengers flat on the flagstones
        for (const auto& dgId : inst.downedGuards)
            if (auto* dg = world_.entity(dgId))
            {
                dg->downedLeft = 999.0;
                dg->state = "downed";
                dg->posture = "lying";
                dg->hurt = 100.0;
                dg->velocity = {};
                dg->path.clear();
            }

        // ---------------- SPACE 1 TICK ----------------
        if (inst.step == 21)
        {
            auto* elara = world_.entity(inst.verrickId);
            auto* agnes = world_.entity(inst.partnerId);
            if (inst.subPhase == 0 && elara && agnes)
            {
                if (elapsed >= 1.4)
                {
                    kStepToward(*elara, {19.5, 7.5}, 2.4, real);
                    kStepToward(*agnes, {21.2, 7.8}, 2.4, real);
                    if (std::hypot(elara->position.x - 19.5, elara->position.y - 7.5) <= 0.35 || elapsed >= 4.5)
                    {
                        elara->velocity = {};
                        agnes->velocity = {};
                        elara->facing = -1.5708;
                        agnes->facing = -1.5708;
                        player->facing = 1.5708;
                        inst.subPhase = 1;
                        inst.phaseAt = nowT;
                        tutorialShowCutscene(
                            inst, "keep_1_elara_greet", "Archivist Elara Chalkwell", inst.verrickId,
                            "/amused Still bent over the vellum after vespers? /satisfied Good. The Canonization Project doesn't copy itself—and a Gifted clerk who keeps their nose in the ink stays out of the Inquisition's ledger.",
                            {"Look up from the lectern."});
                        if (conn) sendSnapshot(conn);
                    }
                }
            }
            else if (inst.subPhase == 10 && player->cellId == inst.cellId)
            {
                // Agnes follows player down the west aisle to the Crypt Stairs at (3.5, 16.0)!
                if (agnes)
                {
                    const double dAg = std::hypot(player->position.x - agnes->position.x, player->position.y - agnes->position.y);
                    if (dAg > 2.0)
                        kStepToward(*agnes, {player->position.x + 1.0, player->position.y}, 3.2, real);
                    else
                        agnes->velocity = {};
                }
                if (std::hypot(player->position.x - 3.5, player->position.y - 16.0) <= 3.2)
                {
                    // Enter Space 2: The Sealed Crypt!
                    const std::string oldNave = inst.cellId;
                    const std::string cryptCell = "inst_keepers_crypt_" + playerId;
                    if (!world_.cell(cryptCell))
                        world_.cloneIndoorInstance("r2_the_cathedral_of_ridgemere_crypt", cryptCell);

                    // Move Agnes into the open crypt aisle beside player
                    if (agnes)
                    {
                        agnes->cellId = cryptCell;
                        agnes->position = {5.0, 13.0};
                        agnes->facing = 0.0;
                        agnes->velocity = {};
                        agnes->path.clear();
                    }
                    Vec2 cSpot{6.5, 12.8}, wSpot{};
                    if (world_.findWalkableNear(cryptCell, cSpot, wSpot)) cSpot = wSpot;
                    world_.teleport(playerId, cryptCell, cSpot.x, cSpot.y);
                    if (auto* p2 = world_.entity(playerId))
                    {
                        p2->facing = 0.0;
                        p2->velocity = {};
                        p2->path.clear();
                    }
                    if (oldNave.rfind("inst_keepers_", 0) == 0)
                        world_.removeInstanceCell(oldNave);

                    inst.cellId = cryptCell;
                    inst.step = 22;
                    inst.subPhase = 0;
                    inst.phaseAt = nowT;
                    inst.playerLocked = true;
                    inst.highlight.clear();
                    inst.highlightLabel.clear();
                    inst.hint.clear();
                    inst.soundKey = "crypt_gate_" + std::to_string(++inst.seq);
                    inst.soundCue = "doorRattle";
                    inst.hasSoundPos = true;
                    inst.soundX = 3.5;
                    inst.soundY = 16.0;
                    tutorialTriggerFade(inst, "in", "", "", 1200);
                    updateMovementModes();
                    if (conn) sendSnapshot(conn);
                }
            }
            continue;
        }

        // ---------------- SPACE 2 TICK ----------------
        if (inst.step == 22)
        {
            auto* agnes = world_.entity(inst.partnerId);
            if (inst.subPhase == 0 && elapsed >= 0.9)
            {
                inst.subPhase = 1;
                inst.phaseAt = nowT;
                tutorialShowCutscene(
                    inst, "keep_2_crypt_enter", "Sister Agnes Wetley", inst.partnerId,
                    "/anxious Cold as a winter cellar down here... /alert Wait—did you hear that scrape toward the eastern alcove? The iron stair-gate wasn't latched properly!",
                    {"Use Smell or Listen to investigate the eastern alcove."});
                if (conn) sendSnapshot(conn);
            }
            else if (inst.subPhase == 2)
            {
                if (agnes)
                {
                    const double dAg = std::hypot(player->position.x - agnes->position.x, player->position.y - agnes->position.y);
                    if (dAg > 2.2)
                        kStepToward(*agnes, {player->position.x - 1.0, player->position.y}, 3.0, real);
                    else
                        agnes->velocity = {};
                }
                // Auto-trigger discovery if player walks right up to the disturbed alcove (15, 7)
                if (std::hypot(player->position.x - 15.0, player->position.y - 7.0) <= 3.5)
                    onKeepersTutorialAction(playerId, "smell");
            }
            else if (inst.subPhase == 5)
            {
                if (elapsed >= 1.2 && !world_.inBattle(playerId))
                {
                    const bool allFoesDown = kAllFoesDown(world_, inst.guardIds);
                    const bool playerLost = !allFoesDown && (player->downedLeft > 0.0 || player->hurt >= 99.0);
                    if (playerLost)
                    {
                        world_.reviveTutorialEntity(playerId, 100.0);
                        player->injuries.clear();
                        player->mana = std::max(player->mana, 60.0);
                        if (agnes) world_.reviveTutorialEntity(inst.partnerId, 100.0);
                        for (const auto& gid : inst.guardIds)
                            world_.reviveTutorialEntity(gid, 45.0);
                        kRepositionFoesNear(world_, *player, inst.guardIds);
                        inst.phaseAt = nowT + 1.5;
                        std::vector<std::string> extras(inst.guardIds.begin() + 1, inst.guardIds.end());
                        if (!world_.startScriptedBattle(playerId, inst.guardIds[0], extras).ok)
                        {
                            // Clean fallback so a retry error can never stall Space 2
                            inst.playerLocked = true;
                            inst.highlight.clear();
                            inst.highlightLabel.clear();
                            inst.subPhase = 6;
                            inst.phaseAt = nowT;
                            tutorialShowCutscene(
                                inst, "keep_2_won", "Sister Agnes Wetley", inst.partnerId,
                                "/surprise Your Gift drove them back into the dark! /anxious Come on—grab the intact parish box before whoever hired these scavengers sends more up the alley!",
                                {"Climb the crypt stairs back up to the Cathedral Nave."});
                            updateMovementModes();
                        }
                        if (conn) sendSnapshot(conn);
                    }
                    else
                    {
                        for (const auto& gid : inst.guardIds)
                        {
                            inst.downedGuards.insert(gid);
                            if (auto* g = world_.entity(gid))
                            {
                                g->downedLeft = 999.0;
                                g->state = "downed";
                                g->posture = "lying";
                                g->hurt = 100.0;
                            }
                        }
                        player->hurt = std::min(player->hurt, 10.0);
                        player->downedLeft = 0.0;
                        player->stamina = 100.0;
                        player->injuries.clear();
                        inst.playerLocked = true;
                        inst.highlight.clear();
                        inst.highlightLabel.clear();
                        inst.subPhase = 6;
                        inst.phaseAt = nowT;
                        tutorialShowCutscene(
                            inst, "keep_2_won", "Sister Agnes Wetley", inst.partnerId,
                            "/surprise Your Gift really turned the whole fight around! /anxious Come on—grab the intact parish box before whoever hired these scavengers sends more up the alley!",
                            {"Climb the crypt stairs back up to the Cathedral Nave."});
                        updateMovementModes();
                        if (conn) sendSnapshot(conn);
                    }
                }
            }
            continue;
        }

        // ---------------- SPACE 3 TICK ----------------
        if (inst.step == 23)
        {
            if (inst.subPhase == 0 && elapsed >= 0.9)
            {
                inst.subPhase = 1;
                inst.phaseAt = nowT;
                tutorialShowCutscene(
                    inst, "keep_3_lionel_shock", "Abbot Lionel Ropestack", inst.crumId,
                    "/concern By the Bright One's light—your robes are torn and dusty! /surprise What happened down in the crypt, clerk?!",
                    {"Face Abbot Lionel and Inquisitor Thorne."});
                if (conn) sendSnapshot(conn);
            }
            else if (inst.subPhase == 5 && elapsed >= 1.8)
            {
                finishIds.push_back(playerId);
            }
        }
    }

    for (const auto& pid : finishIds)
        finishKeepersTutorial(clientOf(pid), pid, false);
}

// ============================================================================
// PART C: MAIN CAMPAIGN — "THE GOSPEL OF FIRE OR SILENCE" (Acts I–IV + 3 Sidequests)
// ============================================================================
void Game::refreshKeepersCampaignMarker(storylines::Storyline& q)
{
    if (q.steps.empty() || q.state != "running")
        return;
    const int act = currentKeepersAct(&q);
    auto& st = q.steps[0];
    if (act == 1)
    {
        if (!kObDone(&q, 0))
            st.marker = keepersLandmarkMarker("poi_hq_old_stones", "1.1a Concord Stone-Rubbing Table (Records Office)", 14.0);
        else if (!kObDone(&q, 1))
            st.marker = keepersLandmarkMarker("poi_highmere_hermitage", "1.1b The Highmere Hermitage (Parish Scrolls)", 24.0);
        else if (!kObDone(&q, 2))
            st.marker = keepersNpcMarker("rm_archivist_elara", "1.2 Archivist Elara Chalkwell (The Drinking Song)", 14.0);
        else if (!kObDone(&q, 3))
            st.marker = keepersLandmarkMarker("poi_cathedral_catacombs_mosaic", "1.3 Cathedral Crypt — Bricked-Over Mosaic", 14.0);
    }
    else if (act == 2)
    {
        if (!kObDone(&q, 0))
            st.marker = keepersLandmarkMarker("poi_swamp_abbey_scrolls", "2.1 The Drowned Abbey Reliquary (Sallow Fens)", 26.0);
        else if (!kObDone(&q, 1))
            st.marker = keepersLandmarkMarker("poi_desert_dark_one_shrine", "2.2 The Shrine of the Falling Star (Red Waste)", 26.0);
        else if (!kObDone(&q, 2))
            st.marker = keepersNpcMarker("rm_concord_inquisitor_thorne", "2.3a Concord Inquisitor Thorne (Cathedral of Ridgemere)", 16.0);
        else if (!kObDone(&q, 3))
            st.marker = keepersNpcMarker("rm_sump_broker_verrick", "2.3b Verrick Coalwhisker (The Knucklebones)", 16.0);
    }
    else if (act == 3)
    {
        if (!kObDone(&q, 0))
            st.marker = keepersNpcMarker("rm_warden_marshal", "3.2 Marshal Aldric Frosthem (Whitefang) OR Kestrel (Knucklebones)", 24.0);
        else if (!kObDone(&q, 1))
            st.marker = keepersLandmarkMarker("poi_warden_order_vault", "3.3 The Black-and-Silver Archive Vault (Whitefang Outpost)", 16.0);
    }
    else if (act == 4)
    {
        const std::string chosen = kChoice(&q, "act4_branch");
        if (chosen == "heretic_preach")
            st.marker = keepersLandmarkMarker("poi_ridgemere_main_gates", "4.1 Heretic Path — Preach the Truth at Northgate Bridge", 22.0);
        else if (chosen == "corrupt_verrick")
            st.marker = keepersNpcMarker("rm_sump_broker_verrick", "4.1 Shadow Prelate — Deliver Codex Copies to Verrick", 16.0);
        else
            st.marker = keepersNpcMarker("rm_lionel_ropestack", "4.1 The Confrontation in Ridgemere Cathedral", 18.0);
    }
}

void Game::startKeepersCampaignAct(Connection* c, const std::string& playerId, int act, bool announce)
{
    const std::string qId = "keepers-campaign-" + playerId;
    storylines::Storyline* q = storylines_.find(qId);
    json::Value keptChoices = json::Value::object();
    if (q && q->choices.isObject())
        keptChoices = q->choices;
    else if (const auto* bq = storylines_.find("keepers-bridge-" + playerId); bq && bq->choices.isObject())
        keptChoices = bq->choices;

    if (!q)
    {
        storylines::Storyline fresh;
        fresh.id = qId;
        fresh.kind = "personal";
        fresh.source = "storykeeper";
        fresh.templateId = "camp-old-stones";
        fresh.owner = playerId;
        fresh.title = "Keepers of the Old Stones: The Gospel of Fire or Silence";
        fresh.premise = "Uncover the hidden truth buried inside Ridgemere's red-ribboned Canonization scrolls—and decide whether to protect the Concord's peace, burn the lie in public, or seize power behind the altar.";
        fresh.state = "running";
        fresh.began = now();
        fresh.lastActivity = now();
        fresh.participants[playerId] = {now(), -1};
        fresh.tracking.insert(playerId);
        fresh.choices = keptChoices;
        storylines_.add(std::move(fresh));
        q = storylines_.find(qId);
    }
    if (!q)
        return;

    q->state = "running";
    q->lastActivity = now();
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
        st.title = "Act I: Dust and Ribbons";
        st.text = "Begin the Concord's Canonization Project: catalog antique scrolls at The Records Office, recover two parish scrolls from The Highmere Hermitage, translate a strange hymn with Archivist Elara Chalkwell, and inspect the bricked-over alcove in the Cathedral Crypt.";
        addOb("1.1a Examine The Concord Stone-Rubbing Table inside The Records Office.");
        addOb("1.1b Search The Highmere Hermitage to recover two missing parish scrolls.");
        addOb("1.2 Translate the tattered captivity hymn with Archivist Elara Chalkwell.");
        addOb("1.3 Search The Bricked-Over Catacomb Mosaic inside The Cathedral of Ridgemere Crypt.");
    }
    else if (act == 2)
    {
        st.title = "Act II: The Mundane Puzzle";
        st.text = "Follow the hidden dates across the realm: recover the matched deed and burial rite from The Drowned Abbey Reliquary in the Sallow Fens, read the unedited chronicle at The Shrine of the Falling Star in the Red Waste, face Inquisitor Thorne Ashveil at Ridgemere Cathedral, and hear Verrick Coalwhisker's quiet offer at The Knucklebones.";
        addOb("2.1 Search The Drowned Abbey Reliquary in the Sallow Fens.");
        addOb("2.2 Search The Shrine of the Falling Star in the Red Waste.");
        addOb("2.3a Face Concord Inquisitor Thorne Ashveil inside The Cathedral of Ridgemere.");
        addOb("2.3b Hear Verrick Coalwhisker's private offer at The Knucklebones.");
    }
    else if (act == 3)
    {
        st.title = "Act III: The Forbidden Vault";
        st.text = "The original Founding Accord lies locked inside the Warden Order's Whitefang Outpost. Choose your way in—earn scholarly trust from Marshal Aldric Frosthem (Honorable Path) OR hire Kestrel Cinderpaw at The Knucklebones for a night breach (Shadow Path)—then read the Founding Accord inside the vault.";
        addOb("3.2 Two Ways In: Speak with Marshal Aldric Frosthem (Honorable Path) OR Kestrel Cinderpaw (Shadow Path).");
        addOb("3.3 Search The Black-and-Silver Archive Vault inside Whitefang Outpost Hall.");
    }
    else if (act == 4)
    {
        st.title = "Act IV: The Gospel of Fire or Silence";
        st.text = "You hold the complete, unredacted truth about the Bright One, the Dark One, and the Concord's Canonization lie. Enter The Cathedral of Ridgemere to confront Abbot Lionel Ropestack and Inquisitor Thorne Ashveil—and choose the fate of the realm.";
        addOb("4.1 Enter The Cathedral of Ridgemere for the Confrontation and decide the Gospel of Fire or Silence.");
    }

    q->steps.push_back(std::move(st));
    refreshKeepersCampaignMarker(*q);
    storylines_.touch();
    journalViews_.erase(playerId);
    record(StoryBook);

    if (announce && c)
        system(c, "NEW CAMPAIGN ACT: Keepers of the Old Stones — " + q->steps[0].title + " — Check your Journal (Jour) or World Map (M) for your next lead.");
}

// ============================================================================
// Private Party-Shared Instances (Act 2.3 Cathedral Audit & Act 4.1 Cathedral Climax)
// ============================================================================
bool Game::enterKeepersCampaignInstance(const std::string& playerId, const Door& door)
{
    // Intercept cloned doors inside any active private Keepers instance so players can never escape mid-scene
    // — and clicking the Crypt Stairs door during Space 1 subPhase 10 descends smoothly into Space 2!
    if (door.cellId.rfind("inst_keepers_", 0) == 0)
    {
        auto tit = tutorials_.find(playerId);
        if (tit == tutorials_.end())
            return false;
        auto& inst = tit->second;
        if (inst.origin == "gifted_keepers_clerk" && inst.step == 21 && inst.subPhase == 10 &&
            door.targetCell == "r2_the_cathedral_of_ridgemere_crypt")
        {
            const std::string oldNave = inst.cellId;
            const std::string cryptCell = "inst_keepers_crypt_" + playerId;
            if (!world_.cell(cryptCell))
                world_.cloneIndoorInstance("r2_the_cathedral_of_ridgemere_crypt", cryptCell);
            if (auto* agnes = world_.entity(inst.partnerId))
            {
                agnes->cellId = cryptCell;
                agnes->position = {5.0, 13.0};
                agnes->facing = 0.0;
                agnes->velocity = {};
                agnes->path.clear();
            }
            Vec2 cSpot{6.5, 12.8}, wSpot{};
            if (world_.findWalkableNear(cryptCell, cSpot, wSpot)) cSpot = wSpot;
            world_.cancelTravel(playerId);
            world_.teleport(playerId, cryptCell, cSpot.x, cSpot.y);
            if (auto* p2 = world_.entity(playerId))
            {
                p2->facing = 0.0;
                p2->velocity = {};
                p2->path.clear();
            }
            if (oldNave.rfind("inst_keepers_", 0) == 0)
                world_.removeInstanceCell(oldNave);
            inst.cellId = cryptCell;
            inst.step = 22;
            inst.subPhase = 0;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.highlight.clear();
            inst.highlightLabel.clear();
            inst.hint.clear();
            inst.soundKey = "crypt_gate_" + std::to_string(++inst.seq);
            inst.soundCue = "doorRattle";
            inst.hasSoundPos = true;
            inst.soundX = 3.5;
            inst.soundY = 16.0;
            tutorialTriggerFade(inst, "in", "", "", 1200);
            updateMovementModes();
            if (auto* c = clientOf(playerId)) sendSnapshot(c);
            return true;
        }
        world_.cancelTravel(playerId);
        if (auto* p = world_.entity(playerId))
        {
            p->velocity = {};
            p->path.clear();
        }
        if (auto* c = clientOf(playerId))
        {
            system(c, "Finish what you're doing here in the Cathedral before stepping through that door.");
            sendSnapshot(c);
        }
        return true;
    }

    const auto* targetCell = world_.cell(door.targetCell);
    if (!targetCell || targetCell->outdoors)
        return false;
    auto* q = storylines_.find("keepers-campaign-" + playerId);
    if (!q || q->state != "running")
        return false;
    const int act = currentKeepersAct(q);
    const auto* party = parties_.of(playerId);
    const std::string groupKey = party ? party->id : playerId;

    // 1. Cathedral of Ridgemere: Act 2.3a Private Audit with Inquisitor Thorne Ashveil
    if (targetCell->id == "r2_the_cathedral_of_ridgemere" && act == 2 &&
        kObDone(q, 0) && kObDone(q, 1) && !kObDone(q, 2))
    {
        const std::string instId = "inst_keepers_audit_" + groupKey;
        const std::string thorneId = "inst_thorne_" + instId;
        const std::string lionelId = "inst_lionel_" + instId;
        if (!world_.cell(instId))
        {
            if (!world_.cloneIndoorInstance("r2_the_cathedral_of_ridgemere", instId))
                return false;
            const Entity* liveThorne = world_.entity("rm_concord_inquisitor_thorne");
            const Entity* liveLionel = world_.entity("rm_lionel_ropestack");
            Vec2 tSpot{20.0, 12.0}, lSpot{18.2, 11.2}, wt{};
            if (world_.findWalkableNear(instId, tSpot, wt)) tSpot = wt;
            if (world_.findWalkableNear(instId, lSpot, wt)) lSpot = wt;
            auto& th = world_.addInstanceNpc(thorneId, "Inquisitor Thorne Ashveil", instId, tSpot, 1.5708,
                                             liveThorne ? Appearance(*liveThorne->appearance) : keepersWolfLook("rm_concord_inquisitor_thorne", true, "male"));
            th.age = liveThorne ? liveThorne->age : 48;
            auto& li = world_.addInstanceNpc(lionelId, "Abbot Lionel Ropestack", instId, lSpot, 1.5708,
                                             liveLionel ? Appearance(*liveLionel->appearance) : keepersWolfLook("rm_lionel_ropestack", true, "male"));
            li.age = liveLionel ? liveLionel->age : 46;
        }
        Vec2 spawn{19.0, 16.0}, w{};
        if (world_.findWalkableNear(instId, spawn, w)) spawn = w;
        world_.teleport(playerId, instId, spawn.x, spawn.y);

        TutorialInstance inst;
        inst.origin = "keep_2_3_audit";
        inst.title = "Act II: The Fork in the Robe";
        inst.cellId = instId;
        inst.returnCell = "r2_the_cathedral_of_ridgemere";
        inst.returnPos = {19.0, 16.0};
        inst.step = 24;
        inst.subPhase = 1;
        inst.totalSteps = 1;
        inst.phaseAt = world_.time();
        inst.playerLocked = true;
        inst.verrickId = thorneId;
        inst.crumId = lionelId;
        inst.soundKey = "audit_bell_" + std::to_string(++inst.seq);
        inst.soundCue = "doorKnock";
        inst.hasSoundPos = true;
        inst.soundX = 20.0;
        inst.soundY = 12.0;
        tutorialTriggerFade(inst, "in", "", "", 1100);

        const std::string opThorne = kChoice(q, "opening_thorne");
        const std::string swampPick = kChoice(q, "act2_swamp");
        const std::string swampNote = swampPick == "full"
            ? "Your satchel smells of marsh-peat and oiled linen—don't pretend you didn't haul whole abbey ledgers back here. "
            : swampPick == "notes"
                ? "Fresh charcoal cipher-notes tucked tight in a pocketbook—let's see every line you copied. "
                : "";
        const std::string opener = opThorne == "guarded"
            ? "/cruel You kept things tidy in the crypt, clerk—let's see if your ink stays just as tidy now. /stern " + swampNote + "Hand over your field notes from the Sallow Fens and the Red Waste."
            : opThorne == "frank"
                ? "/doubt You were remarkably candid after the crypt break-in. /stern " + swampNote + "Keep that habit now—lay your Sallow Fens and Red Waste translations on the lectern."
                : "/stern You've been busy far from Ridgemere's bells, clerk. /doubt " + swampNote + "Lay out every fragment you copied in the Sallow Fens and the Red Waste.";
        tutorialShowCutscene(
            inst, "keep_2_3_audit_open", "Inquisitor Thorne Ashveil", thorneId,
            opener,
            {"Hand over sanitized tithe pages—holding back the Blood Wolf and Blinker chronicles.",
             "Feign confusion: \"Half the vellum was rotted through—nothing legible survived.\"",
             "Meet his eyes steadily: \"Why do pre-Concord burial dates match the Bright One's hymns?\""});
        tutorials_[playerId] = std::move(inst);
        if (auto* p = world_.entity(playerId))
        {
            p->velocity = {};
            p->path.clear();
            p->facing = -1.5708;
        }
        updateMovementModes();
        if (auto* c = clientOf(playerId)) sendSnapshot(c);
        return true;
    }

    // 2. Cathedral of Ridgemere: Act 4.1 Private Climax ("The Gospel of Fire or Silence")
    if (targetCell->id == "r2_the_cathedral_of_ridgemere" && act == 4 &&
        !kObDone(q, 0) && kChoice(q, "act4_branch").empty())
    {
        const std::string instId = "inst_keepers_climax_" + groupKey;
        const std::string lionelId = "inst_lionel_" + instId;
        const std::string thorneId = "inst_thorne_" + instId;
        const std::string elaraId = "inst_elara_" + instId;
        const std::string agnesId = "inst_agnes_" + instId;
        if (!world_.cell(instId))
        {
            if (!world_.cloneIndoorInstance("r2_the_cathedral_of_ridgemere", instId))
                return false;
            const Entity* lE = world_.entity("rm_lionel_ropestack");
            const Entity* tE = world_.entity("rm_concord_inquisitor_thorne");
            const Entity* eE = world_.entity("rm_archivist_elara");
            const Entity* aE = world_.entity("rm_agnes_wetley");
            Vec2 lSpot{19.0, 5.5}, tSpot{21.2, 5.5}, eSpot{17.5, 7.2}, aSpot{18.2, 8.8}, wt{};
            if (world_.findWalkableNear(instId, lSpot, wt)) lSpot = wt;
            if (world_.findWalkableNear(instId, tSpot, wt)) tSpot = wt;
            if (world_.findWalkableNear(instId, eSpot, wt)) eSpot = wt;
            if (world_.findWalkableNear(instId, aSpot, wt)) aSpot = wt;
            auto& l = world_.addInstanceNpc(lionelId, "Abbot Lionel Ropestack", instId, lSpot, 1.5708,
                                            lE ? Appearance(*lE->appearance) : keepersWolfLook("rm_lionel_ropestack", true, "male"));
            l.age = lE ? lE->age : 46;
            auto& t = world_.addInstanceNpc(thorneId, "Inquisitor Thorne Ashveil", instId, tSpot, 1.5708,
                                            tE ? Appearance(*tE->appearance) : keepersWolfLook("rm_concord_inquisitor_thorne", true, "male"));
            t.age = tE ? tE->age : 48;
            auto& el = world_.addInstanceNpc(elaraId, "Archivist Elara Chalkwell", instId, eSpot, 0.4,
                                             eE ? Appearance(*eE->appearance) : keepersWolfLook("rm_archivist_elara", true, "female"));
            el.age = eE ? eE->age : 49;
            auto& ag = world_.addInstanceNpc(agnesId, "Sister Agnes Wetley", instId, aSpot, -0.4,
                                             aE ? Appearance(*aE->appearance) : keepersWolfLook("rm_agnes_wetley", false, "female"));
            ag.age = aE ? aE->age : 31;
        }
        // Spawn on open limestone floor (x=19.0, NOT carpet 'R' at x=20) so Earth wolves can cast combat Gifts!
        Vec2 spawn{19.0, 9.0}, w{};
        if (world_.findWalkableNear(instId, spawn, w)) spawn = w;
        world_.teleport(playerId, instId, spawn.x, spawn.y);

        TutorialInstance inst;
        inst.origin = "keep_4_1_climax";
        inst.title = "Act IV: The Gospel of Fire or Silence";
        inst.cellId = instId;
        inst.returnCell = "r2_the_cathedral_of_ridgemere";
        inst.returnPos = {19.0, 12.0};
        inst.step = 24;
        inst.subPhase = 1;
        inst.totalSteps = 1;
        inst.phaseAt = world_.time();
        inst.playerLocked = true;
        inst.crumId = lionelId;
        inst.verrickId = thorneId;
        inst.partnerId = elaraId;
        inst.alertGuardId = agnesId;
        inst.soundKey = "climax_doors_" + std::to_string(++inst.seq);
        inst.soundCue = "doorRattle";
        inst.hasSoundPos = true;
        inst.soundX = 20.0;
        inst.soundY = 24.0;
        tutorialTriggerFade(inst, "in", "", "", 1200);

        const std::string path3 = kChoice(q, "act3_path");
        const std::string motive = kChoice(q, "keepers_motive");
        const std::string auditPick = kChoice(q, "act2_thorne");
        const std::string swampPick = kChoice(q, "act2_swamp");
        const std::string pathNote = path3 == "shadow"
            ? "You hired Sump burglars to break into a Warden Chapter vault! "
            : "You talked Marshal Frosthem himself into unlocking the Black-and-Silver Archive! ";
        const std::string auditNote = auditPick == "sanitized"
            ? "You slipped me sanitized tithe pages once at the audit—not again! "
            : auditPick == "feigned"
                ? "You swore the desert vellum had rotted away at the audit—another bold lie! "
                : auditPick == "defiant"
                    ? "You dared question the Bright One's hymns to my face at the audit—and now look what you carried through my doors! "
                    : "";
        const std::string swampNote = swampPick == "full"
            ? "You hauled whole drowned abbey ledgers out of the Sallow Fens. "
            : swampPick == "notes"
                ? "You pieced together forbidden dates in a pocket notebook from the Sallow Fens. "
                : "";
        const std::string motiveEcho = motive == "devout"
            ? swampNote + "You swore you took these robes to preserve Concord order—prove it now!"
            : motive == "seeker"
                ? swampNote + "You told Elara old stones remember what living wolves forget—look what remembering costs!"
                : motive == "pragmatic"
                    ? swampNote + "You came here looking for safety behind Cathedral stone—there is none left unless you seal that book!"
                    : swampNote + "You took Keepers robes to serve something larger than yourself—remember what breaking that peace will cost!";

        tutorialShowCutscene(
            inst, "keep_4_1_open", "Inquisitor Thorne Ashveil", thorneId,
            "/anger Shut the Cathedral doors! " + pathNote + auditNote + "/stern Hand over the unredacted Founding Accord right now—every page, every rubbing!",
            {"Step forward with the complete Codex in your paws."});
        inst.extraChoices["motive_echo"] = motiveEcho;
        tutorials_[playerId] = std::move(inst);
        if (auto* p = world_.entity(playerId))
        {
            p->velocity = {};
            p->path.clear();
            p->facing = -1.5708;
        }
        updateMovementModes();
        if (auto* c = clientOf(playerId)) sendSnapshot(c);
        return true;
    }

    return false;
}

// ============================================================================
// Dialogue Entry Hook (Bridge + Acts I–IV + All 3 Clerical Sidequests)
// ============================================================================
bool Game::tryKeepersCampaignTalk(Connection* c, const std::string& playerId, const std::string& npcId)
{
    if (tutorials_.count(playerId))
        return false;
    const auto* npc = world_.entity(npcId);
    if (!npc)
        return false;

    // ------------------------------------------------------------------
    // PART B: BRIDGE QUEST ("A Lantern Inside the Glass")
    // ------------------------------------------------------------------
    if (auto* bq = storylines_.find("keepers-bridge-" + playerId); bq && bq->state == "running")
    {
        if (npcId == "rm_archivist_elara" && !kObDone(bq, 0))
        {
            const std::string sc = kChoice(bq, "opening_scroll");
            const std::string th = kChoice(bq, "opening_thorne");
            const std::string react = sc == "elara"
                ? "/satisfied You brought the broken black-and-silver seal straight to me—smart clerk. "
                : sc == "lionel"
                    ? "/concern So you showed the wax seal to Lionel under Thorne's nose. Brave—and dangerous. "
                    : sc == "pocket"
                        ? "/amused Still keeping that silver-eyed wax tucked deep in your satchel, aren't you? Careful who smells it. "
                        : "/normal So you're Abbot Lionel's new Gifted clerk—welcome to the ink and dust. ";
            const std::string warn = th == "guarded"
                ? "/stern Thorne won't forget you gave him nothing in the nave. "
                : th == "cunning"
                    ? "/doubt Don't think flattery fooled Thorne for a second. "
                    : "/stern Watch what Inquisitor Thorne asks you to burn versus what he asks you to file. ";
            startKeepersScene(
                c, playerId, "keep_bridge_elara", "A Lantern Inside the Glass",
                npc->name, npcId,
                react + warn + "/normal That silver-eyed crest uses pre-Concord liturgical script—older than the Cathedral itself. Go speak with Abbot Lionel Ropestack inside The Cathedral of Ridgemere to take your formal Canonization commission.",
                {"\"I'll keep my eyes open, Archivist. Heading to Abbot Lionel now.\""},
                false, npcId);
            return true;
        }
        if (npcId == "rm_lionel_ropestack" && kObDone(bq, 0) && !kObDone(bq, 1))
        {
            startKeepersScene(
                c, playerId, "keep_bridge_lionel", "A Lantern Inside the Glass",
                npc->name, npcId,
                "/happy Ah, my steady young clerk—Archivist Elara sent word you're ready for the Canonization Project. /normal Every parish across the realm holds fragile red-ribboned scrolls from before the Concord. Begin at The Concord Stone-Rubbing Table in The Records Office, then head north to The Highmere Hermitage to recover two uncatalogued rolls.",
                {"Accept the Canonization Commission and begin Act I: Dust and Ribbons."},
                false, npcId);
            return true;
        }
    }

    auto* q = storylines_.find("keepers-campaign-" + playerId);
    const int act = currentKeepersAct(q);

    // Direct Act I entry for non-Keepers / other-origin players speaking to Abbot Lionel!
    const auto* bqRunning = storylines_.find("keepers-bridge-" + playerId);
    if (!q && !(bqRunning && bqRunning->state == "running") && npcId == "rm_lionel_ropestack")
    {
        startKeepersScene(
            c, playerId, "keep_start_act1", "Keepers of the Old Stones",
            npc->name, npcId,
            "/happy Welcome beneath the arches, wolf. /normal The Keepers of the Old Stones are carrying out the Concord's Canonization Project—gathering fragile red-ribboned scrolls from every parish in the realm. Are you willing to lend steady paws and sharp eyes to the archive?",
            {"\"I'll help with the Canonization Project. Where do I begin?\"",
             "\"Not right now, Abbot.\""},
            false, npcId);
        return true;
    }

    // ------------------------------------------------------------------
    // SIDEQUEST TURN-INS FIRST (Priority over new offers per handbook!)
    // ------------------------------------------------------------------
    // SQ1: The Whispering Confessional turn-in (Lionel OR Corra Slagmore)
    if (auto* sq1 = storylines_.find("keepers-side-confessional-" + playerId); sq1 && sq1->state == "running" && !kObDone(sq1, 0))
    {
        if (npcId == "rm_lionel_ropestack" && !(act == 4 && !kObDone(q, 0)))
        {
            startKeepersScene(
                c, playerId, "keep_sq1_lionel", "The Whispering Confessional",
                npc->name, npcId,
                "/concern Sister Agnes told you about the murderer's confession, didn't she? /stern The seal of confession is absolute, clerk—if wolves fear the booth leads to the gallows, no soul will ever seek the Bright One's mercy again. Tell me you will uphold the seal.",
                {"\"I swear it, Abbot—the confession stays locked beneath the cloth.\""},
                false, npcId);
            return true;
        }
        if (npcId == "rm_corra_slagmore")
        {
            startKeepersScene(
                c, playerId, "keep_sq1_corra", "The Whispering Confessional",
                npc->name, npcId,
                "/surprise A Cathedral clerk slipping up to find me after dark? /stern Wait—you have the Wharf killer's name from a haunted novice's confessional? If you pass me that name quietly, I'll swear on my badge the Watch never names the Cathedral as our source.",
                {"Quietly pass the murderer's name to Commander Slagmore to save the next victim."},
                false, npcId);
            return true;
        }
    }

    // SQ2: Relic Recovery turn-in (Elara Chalkwell)
    if (auto* sq2 = storylines_.find("keepers-side-relics-" + playerId); sq2 && sq2->state == "running" && kObDone(sq2, 0) && !kObDone(sq2, 1))
    {
        if (npcId == "rm_archivist_elara")
        {
            startKeepersScene(
                c, playerId, "keep_sq2_turnin", "Clerical Duty: Relic Recovery",
                npc->name, npcId,
                "/happy Every single silver chalice and carved pre-Concord tablet intact! /satisfied Driving scavengers out of The Shepherd's Barrow took real nerve—take forty-five copper from the reliquary stipend and bear the Keepers' thanks.",
                {"Accept the stipend and title: Warden of the Reliquary."},
                false, npcId);
            return true;
        }
    }

    // SQ3: The Heretic's Library turn-in (Thorne = burn, Elara = preserve)
    if (auto* sq3 = storylines_.find("keepers-side-library-" + playerId); sq3 && sq3->state == "running" && kObDone(sq3, 0) && !kObDone(sq3, 1))
    {
        if (npcId == "rm_concord_inquisitor_thorne" && !(act == 2 && kObDone(q, 1) && !kObDone(q, 2)) && !(act == 4 && !kObDone(q, 0)))
        {
            startKeepersScene(
                c, playerId, "keep_sq3_thorne", "The Heretic's Library",
                npc->name, npcId,
                "/satisfied A banned pre-Concord codex pulled straight out of the Whitefang snows... /cruel Drop it into the brazier right here, clerk. Ash keeps no grudges—and the Inquisition rewards obedience.",
                {"Drop the banned chronicle into Inquisitor Thorne's brazier (+40 copper)."},
                false, npcId);
            return true;
        }
        if (npcId == "rm_archivist_elara" && !(act == 1 && kObDone(q, 1) && !kObDone(q, 2)))
        {
            startKeepersScene(
                c, playerId, "keep_sq3_elara", "The Heretic's Library",
                npc->name, npcId,
                "/surprise By the old stones—an unburned pre-Concord treatise from the northern passes! /happy I'll lock this beneath the false floor in my own archive before Thorne ever smells the vellum. Take forty copper for braving the Whitefang snow.",
                {"Entrust the forbidden chronicle to Archivist Elara (+40 copper)."},
                false, npcId);
            return true;
        }
    }

    // ------------------------------------------------------------------
    // MAIN CAMPAIGN NPC TALKS (Acts I–IV)
    // ------------------------------------------------------------------
    if (act == 1 && npcId == "rm_archivist_elara" && kObDone(q, 0) && kObDone(q, 1) && !kObDone(q, 2))
    {
        const std::string herm = kChoice(q, "act1_hermitage");
        const std::string extra = herm == "copied"
            ? "/surprise Wait—those unredacted margin notes you copied at Highmere match this tattered basement hymn word for word! "
            : "/concern Look closely at the verb stem in this tattered basement hymn we pulled from the nave... ";
        startKeepersScene(
            c, playerId, "keep_1_2_hymn", "Act I: The Drinking Song",
            npc->name, npcId,
            extra + "/fear The Canonization translation calls this a prayer of praise—'kneeling in red lines.' But in the dead script, that grammar isn't kneeling in worship. It's a lament of captivity—bound by blood-threads! Go down to The Cathedral of Ridgemere Crypt and search behind the loose brickwork beneath the Bright One's altar.",
            {"\"A lament of captivity... I'm heading down to the Cathedral Crypt right now.\""},
            false, npcId);
        return true;
    }

    if (act == 2)
    {
        // Fallback Talk on Thorne if player was already inside Cathedral during Act 2.3a!
        if (npcId == "rm_concord_inquisitor_thorne" && kObDone(q, 0) && kObDone(q, 1) && !kObDone(q, 2))
        {
            const std::string opThorne = kChoice(q, "opening_thorne");
            const std::string swampPick = kChoice(q, "act2_swamp");
            const std::string swampNote = swampPick == "full"
                ? "Your satchel smells of marsh-peat and oiled linen—don't pretend you didn't haul whole abbey ledgers back here. "
                : swampPick == "notes"
                    ? "Fresh charcoal cipher-notes tucked tight in a pocketbook—let's see every line you copied. "
                    : "";
            const std::string opener = opThorne == "guarded"
                ? "/cruel You kept things tidy in the crypt, clerk—let's see if your ink stays just as tidy now. /stern " + swampNote + "Hand over your field notes from the Sallow Fens and the Red Waste."
                : opThorne == "frank"
                    ? "/doubt You were remarkably candid after the crypt break-in. /stern " + swampNote + "Keep that habit now—lay your Sallow Fens and Red Waste translations on the lectern."
                    : "/stern You've been busy far from Ridgemere's bells, clerk. /doubt " + swampNote + "Lay out every fragment you copied in the Sallow Fens and the Red Waste.";
            startKeepersScene(
                c, playerId, "keep_2_3_audit", "Act II: The Fork in the Robe",
                npc->name, npcId,
                opener,
                {"Hand over sanitized tithe pages—holding back the Blood Wolf and Blinker chronicles.",
                 "Feign confusion: \"Half the vellum was rotted through—nothing legible survived.\"",
                 "Meet his eyes steadily: \"Why do pre-Concord burial dates match the Bright One's hymns?\""},
                false, npcId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
            {
                it->second.subPhase = 1;
                it->second.verrickId = npcId;
            }
            return true;
        }
        if (npcId == "rm_sump_broker_verrick" && kObDone(q, 2) && !kObDone(q, 3))
        {
            startKeepersScene(
                c, playerId, "keep_2_3_verrick", "Act II: The Fork in the Robe",
                npc->name, npcId,
                "/amused Well, well—Cathedral wool smelling of marsh peat, desert dust, and nervous ink. /satisfied Word travels fast down in the Sump, clerk. Whatever you've dug up on the Concord's altar, the Sump Syndicate will pay a small fortune—and lend quiet paws—if you ever decide leverage beats sermons.",
                {"\"Keep the offer on the table, Verrick. I may need Syndicate paws before this is over.\"",
                 "\"I'm a Keeper, not a blackmailer. Keep your coin.\"",
                 "\"Name your price—and tell me what you know about Whitefang Outpost.\""},
                false, npcId);
            return true;
        }
    }

    if (act == 3 && !kObDone(q, 0))
    {
        if (npcId == "rm_warden_marshal")
        {
            const auto* player = world_.entity(playerId);
            const std::string fam = player && !player->gift.empty() ? giftDisplayName(player->gift) : "Gifted";
            startKeepersScene(
                c, playerId, "keep_3_2_honorable", "Act III: Two Ways In (Honorable)",
                npc->name, npcId,
                "/stern A " + fam + " Cathedral clerk climbing all the way to Whitefang Outpost? /doubt Most Concord robes only come up this mountain to demand arrests. Why should the Warden Order unlock the Black-and-Silver Archive for you?",
                {"\"Because I read the Red Waste chronicle—I know the Dark One founded your Order to free wolfkind.\"",
                 "\"The Concord is erasing history to keep Quickened wolves chained. Let me read the Founding Accord honestly.\""},
                false, npcId);
            return true;
        }
        if (npcId == "rm_sump_lieutenant_kestrel")
        {
            const std::string vPick = kChoice(q, "act2_verrick");
            const std::string vNote = vPick == "refused"
                ? "/amused Verrick laughed when you told him you weren't a blackmailer—yet here you are knocking at my table anyway! "
                : vPick == "leverage"
                    ? "/amused Verrick said you asked his price on Whitefang before your ink even dried! "
                    : "/amused Verrick said a Cathedral clerk who left the door open might come knocking for a midnight key to Whitefang Outpost! ";
            startKeepersScene(
                c, playerId, "keep_3_2_shadow", "Act III: Two Ways In (Shadow)",
                npc->name, npcId,
                vNote + "/satisfied For a cut of whatever dirt you pull out of that mountain vault, I'll slip up the snow ridge with you and crack the outer latch—just be ready to fight if a Warden sentry catches our scent.",
                {"\"Deal, Kestrel. Meet me at Whitefang Outpost Hall and let's crack the vault.\""},
                false, npcId);
            return true;
        }
    }

    if (act == 4 && !kObDone(q, 0))
    {
        const std::string chosen = kChoice(q, "act4_branch");
        // Corrupt / Shadow Prelate Finale with Verrick Coalwhisker!
        if (npcId == "rm_sump_broker_verrick" && chosen == "corrupt_verrick")
        {
            const std::string vPick = kChoice(q, "act2_verrick");
            const std::string vEcho = vPick == "refused"
                ? "/amused Remember when you told me you were a Keeper, not a blackmailer? Turns out you're a natural at both! "
                : vPick == "leverage"
                    ? "/happy You asked my price back in Act II—and you brought back the whole Cathedral ledger to cash it! "
                    : "/happy By the Bright One's forged halo—look at these unredacted Founding Accord plates! ";
            startKeepersScene(
                c, playerId, "keep_4_corrupt_finale", "Act IV: The Shadow Prelate",
                npc->name, npcId,
                vEcho + "/satisfied One whisper from my couriers and Abbot Lionel and Inquisitor Thorne will sign every tax exemption, pardon, and appointment you put beneath their paws. Drink up, Shadow Prelate—Ridgemere's altar belongs to us now!",
                {"Clink your goblet with Verrick and claim the title: Shadow Prelate of Ridgemere."},
                false, npcId);
            return true;
        }
        // Fallback Talk on Abbot Lionel or Inquisitor Thorne if player was already inside Cathedral!
        if ((npcId == "rm_lionel_ropestack" || npcId == "rm_concord_inquisitor_thorne") && chosen.empty())
        {
            Door fakeDoor;
            fakeDoor.targetCell = "r2_the_cathedral_of_ridgemere";
            fakeDoor.cellId = "w_ridgemere_0_0";
            return enterKeepersCampaignInstance(playerId, fakeDoor);
        }
    }

    // ------------------------------------------------------------------
    // SIDEQUEST OFFERS (Available throughout Acts I-IV AND post-completion!)
    // ------------------------------------------------------------------
    if (q && (act >= 1 || q->state == "completed"))
    {
        // SQ1: The Whispering Confessional — Sister Agnes Wetley (opening companion callback!)
        if (npcId == "rm_agnes_wetley" && !storylines_.find("keepers-side-confessional-" + playerId))
        {
            const bool hadCrypt = !kChoice(q, "opening_scroll").empty();
            const std::string opener = hadCrypt
                ? "/anxious Oh, thank the Bright One it's you—after surviving that crypt together, you're the only wolf in this Cathedral I trust. /fear Three nights ago a wolf stepped into my confessional booth reeking of bilge-water and fresh blood... and confessed to murdering a Wharf watchman. I haven't slept since!"
                : "/anxious Please—keep your voice low. /fear Three nights ago a wolf stepped into my confessional booth reeking of bilge-water and fresh blood... and confessed to murdering a Wharf watchman. I haven't slept since!";
            startKeepersScene(
                c, playerId, "keep_sq1_offer", "Clerical Mystery: The Whispering Confessional",
                npc->name, npcId,
                opener + " /desperation Abbot Lionel insists the sacred seal can never be broken, but what if the killer strikes again? Tell me what to do—speak with Abbot Lionel to uphold the seal, or quietly warn Watch Commander Corra Slagmore?",
                {"\"Leave this with me, Agnes. I'll weigh the seal against the blood on their paws.\"",
                 "\"Not right now, Agnes—stay safe in the nave.\""},
                false, npcId);
            return true;
        }
        // SQ2: Relic Recovery — Archivist Elara Chalkwell
        if (npcId == "rm_archivist_elara" && !storylines_.find("keepers-side-relics-" + playerId))
        {
            startKeepersScene(
                c, playerId, "keep_sq2_offer", "Clerical Duty: Relic Recovery",
                npc->name, npcId,
                "/concern One more headache if you've got spare paws, clerk: relic scavengers have broken into The Shepherd's Barrow out in the Larkdowns and made off with silver chalices and pre-Concord carvings. /stern Drive them off and bring the chalices back to me—I'll pay forty-five copper from the reliquary chest.",
                {"\"Mark The Shepherd's Barrow on my map—I'll recover the chalices.\"",
                 "\"Maybe later, Archivist.\""},
                false, npcId);
            return true;
        }
        // SQ3: The Heretic's Library — Concord Inquisitor Thorne Ashveil
        if (npcId == "rm_concord_inquisitor_thorne" && !storylines_.find("keepers-side-library-" + playerId) &&
            !(act == 2 && kObDone(q, 0) && kObDone(q, 1) && !kObDone(q, 2)) &&
            !(act == 4 && !kObDone(q, 0) && kChoice(q, "act4_branch").empty()))
        {
            startKeepersScene(
                c, playerId, "keep_sq3_offer", "Clerical Mystery: The Heretic's Library",
                npc->name, npcId,
                "/stern One discreet errand, clerk—a courier carrying a banned pre-Concord treatise vanished in the snows along the Whitefang road. /cruel Recover that buried courier pack before some mountain heretic finds it, and see that the book reaches my brazier.",
                {"\"Mark the Whitefang road on my map—I'll track down the buried pack.\"",
                 "\"Not right now, Inquisitor.\""},
                false, npcId);
            return true;
        }
    }

    return false;
}

// ============================================================================
// POI Interaction Hook (Consumes Keepers POIs before generic POI popup!)
// ============================================================================
bool Game::onKeepersCampaignPoi(Connection* c, const std::string& playerId, const std::string& action, const std::string& lmId)
{
    if (tutorials_.count(playerId))
        return false;
    auto* q = storylines_.find("keepers-campaign-" + playerId);
    const int act = currentKeepersAct(q);
    auto* player = world_.entity(playerId);
    if (!player)
        return false;

    const bool isInspect = (action == "examine_poi" || action == "search_poi" || action == "smell_poi");
    if (!isInspect)
        return false;

    // --- ACT I POIs ---
    if (act == 1)
    {
        if (lmId == "poi_hq_old_stones" && !kObDone(q, 0))
        {
            startKeepersScene(
                c, playerId, "keep_1_1a_table", "Act I: The Clerk's Errand",
                "", "",
                "You unroll the red-ribboned Canonization scrolls across the scarred rubbing table. On the surface they read like dull grain tithes and fence deeds—yet the same archaic verb glyph keeps recurring along the margins, scratched out in fresh Concord ink. Two companion rolls are missing: their slips point north to The Highmere Hermitage.",
                {"Pack your rubbing chalk and set out for The Highmere Hermitage."},
                true);
            return true;
        }
        if (lmId == "poi_highmere_hermitage" && kObDone(q, 0) && !kObDone(q, 1))
        {
            const std::string runId = "inst_keepers_runner_" + playerId;
            if (!world_.entity(runId))
            {
                Vec2 spot{player->position.x + 1.8, player->position.y}, w{};
                if (world_.findWalkableNear(player->cellId, spot, w)) spot = w;
                auto& r = world_.addInstanceNpc(runId, "Inquisition Scroll-Runner", player->cellId, spot, 3.14159,
                                                keepersWolfLook(runId, false, "male"));
                r.age = 29;
            }
            startKeepersScene(
                c, playerId, "keep_1_1b_hermitage", "Act I: The Highmere Hermitage",
                "Inquisition Scroll-Runner", runId,
                "/surprise Hold on—you're from Ridgemere Cathedral? /anxious Inquisitor Thorne told me to scrape the old margin-glosses off these two Highmere rolls before anyone at The Records Office sees them! You're not going to make a fuss, are you?",
                {"\"Step aside—I'm copying every single unredacted margin line before you touch them.\"",
                 "\"Do your duty cleanly. Just hand me the Canonized rolls for Archivist Elara.\""},
                false, runId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
                it->second.guardIds = {runId};
            return true;
        }
        if (lmId == "poi_cathedral_catacombs_mosaic" && kObDone(q, 2) && !kObDone(q, 3))
        {
            startKeepersScene(
                c, playerId, "keep_1_3_mosaic", "Act I: Beneath the Nave",
                "", "",
                "Behind a slab of deliberately mortared brick—hidden directly beneath the Bright One's main altar—cold candlelight catches thousands of tiny obsidian and silver tiles. Pieced together, they form a shattered pre-Concord mosaic: a falling black wolf with silver eyes, breaking heavy red chains as golden spears rain down from above. Tucked in the dust sit crumbling index slips pointing to The Drowned Abbey Reliquary in the Sallow Fens.",
                {"Record the mosaic carefully and prepare for Act II: The Mundane Puzzle."},
                true);
            return true;
        }
    }

    // --- ACT II POIs ---
    if (act == 2)
    {
        if (lmId == "poi_swamp_abbey_scrolls" && !kObDone(q, 0))
        {
            startKeepersScene(
                c, playerId, "keep_2_1_swamp", "Act II: The Sunken Annex",
                "", "",
                "From the dry upper niche of the half-submerged abbey vault you pull two red-ribboned scrolls: a mundane property transfer and an ancient burial rite. Set side by side, their dates and lineage names lock together with chilling certainty: the Bright One was never a distant sky-spirit—he was a mortal Quickened Blood Wolf who bound early wolfkind in literal blood-threads to forge his empire. One torn margin names 'the Betrayer' and points southeast to The Shrine of the Falling Star in the Red Waste.",
                {"Wrap the entire damp ledger in oiled linen so not a word is lost.",
                 "Transcribe only the matched names and dates into your pocket notebook."},
                true);
            return true;
        }
        if (lmId == "poi_desert_dark_one_shrine" && kObDone(q, 0) && !kObDone(q, 1))
        {
            startKeepersScene(
                c, playerId, "keep_2_2_desert", "Act II: The Desert Monolith",
                "", "",
                "Sheltered beneath the sun-split sandstone altar rests an unedited pre-Concord chronicle untouched by Concord ink. It tells the true story of the Dark One: not a spirit of ruin and chaos, but the Bright One's own lover—a Blinker who shattered his blood-hold, broke his slaver empire to free wolfkind, and founded a secret black-and-silver brotherhood so Quickened wolves would never be enslaved again. Word of your travels has already reached Ridgemere—Concord Inquisitor Thorne Ashveil awaits you at The Cathedral.",
                {"Seal the chronicle inside your satchel and return to Ridgemere Cathedral."},
                true);
            return true;
        }
    }

    // --- ACT III POI (Warden Vault — Shadow Path triggers 2v2 Sentry Brawl w/ Kestrel!) ---
    if (act == 3 && lmId == "poi_warden_order_vault" && kObDone(q, 0) && !kObDone(q, 1))
    {
        const std::string p3 = kChoice(q, "act3_path");
        if (p3 == "shadow" && kChoice(q, "act3_sentries_cleared").empty())
        {
            const std::string kesId = "inst_keepers_kestrel_" + playerId;
            const std::string s1Id = "inst_keepers_wsentry1_" + playerId;
            const std::string s2Id = "inst_keepers_wsentry2_" + playerId;
            const Entity* liveKes = world_.entity("rm_sump_lieutenant_kestrel");
            Vec2 base = player->position;
            Vec2 kSpot{base.x - 1.5, base.y + 1.0}, g1Spot{base.x - 2.0, base.y - 1.0}, g2Spot{base.x + 1.5, base.y + 1.5};
            Vec2 w{};
            if (!world_.entity(kesId))
            {
                if (world_.findWalkableNear(player->cellId, kSpot, w)) kSpot = w;
                auto& k = world_.addInstanceNpc(kesId, "Kestrel Cinderpaw", player->cellId, kSpot, 0.0,
                                                liveKes ? Appearance(*liveKes->appearance) : keepersWolfLook("rm_sump_lieutenant_kestrel", false, "female"));
                k.leaderId = playerId;
                k.age = 28;
            }
            if (!world_.entity(s1Id))
            {
                if (world_.findWalkableNear(player->cellId, g1Spot, w)) g1Spot = w;
                auto& s = world_.addInstanceNpc(s1Id, "Warden Vault Sentry", player->cellId, g1Spot, 0.0,
                                                keepersWolfLook(s1Id, false, "male"));
                s.age = 33;
                s.hurt = 25.0;
            }
            if (!world_.entity(s2Id))
            {
                if (world_.findWalkableNear(player->cellId, g2Spot, w)) g2Spot = w;
                auto& s = world_.addInstanceNpc(s2Id, "Warden Night-Watch", player->cellId, g2Spot, 0.0,
                                                keepersWolfLook(s2Id, false, "female"));
                s.age = 30;
                s.hurt = 30.0;
            }
            startKeepersScene(
                c, playerId, "keep_3_3_shadow_ambush", "Act III: Midnight Breach",
                "Warden Vault Sentry", s1Id,
                "/anger Freeze—who let Sump burglars and a Cathedral robe into the Black-and-Silver Archive?! /stern Drop the lockpicks and yield right now!",
                {"Fight past the Warden sentries alongside Kestrel!"},
                false, kesId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
            {
                it->second.subPhase = 0;
                it->second.guardIds = {s1Id, s2Id};
            }
            return true;
        }

        const std::string intro = p3 == "honorable"
            ? "With Marshal Frosthem's iron signet unlatching the chest, you lift the unredacted Founding Accord into the lamplight. "
            : "With the Warden sentries knocked cold and Kestrel watching the hall door, you pry open the iron-banded chest and pull out the unredacted Founding Accord. ";
        startKeepersScene(
            c, playerId, "keep_3_3_vault", "Act III: The Concord's Lie",
            "", "",
            intro + "Every word confirms the unthinkable: the Church's highest leadership has always known the Bright One was a Blood Wolf tyrant and that the Warden Order belongs to the Dark One. They bound the Wardens into a quiet pact to preserve Concord Hegemony—and the 'Canonization Project' was never meant to preserve history. It was built to gather and burn every last scroll that still remembers.",
            {"Seal the complete Codex in your satchel and return to Ridgemere Cathedral for Act IV."},
            true);
        return true;
    }

    // --- ACT IV HERETIC FINALE POI (Northgate Bridge & Palisade) ---
    if (act == 4 && lmId == "poi_ridgemere_main_gates" && kChoice(q, "act4_branch") == "heretic_preach" && !kObDone(q, 0))
    {
        startKeepersScene(
            c, playerId, "keep_4_heretic_preach", "Act IV: Burn the Lie",
            "", "",
            "You climb the limestone parapet of Northgate Bridge above the crowded morning market and scatter translated pages of the Founding Accord into the wind. Your voice carries clear over the bell-tower: the Bright One's blood-threads, the Dark One's rebellion, and the Concord's century-long lie. Gasps turn to shouting across the square—the Church's spell over Ridgemere cracks wide open, and high on the parapet a silver-cloaked Warden watcher turns north toward Whitefang with your name.",
            {"Stand unbowed and claim the title: Voice of the Unredacted Truth."},
            true);
        return true;
    }

    // --- SIDEQUEST 2: RELIC RECOVERY (Shepherd's Barrow) ---
    if (q && (act >= 1 || q->state == "completed") && lmId == "poi_shepherds_barrow")
    {
        auto* sq2 = storylines_.find("keepers-side-relics-" + playerId);
        if (!sq2 || (sq2->state == "running" && !kObDone(sq2, 0)))
        {
            const std::string escId = "inst_keepers_escort_" + playerId;
            const std::string b1Id = "inst_keepers_barrow1_" + playerId;
            const std::string b2Id = "inst_keepers_barrow2_" + playerId;
            Vec2 base = player->position;
            Vec2 eSpot{base.x - 1.4, base.y + 0.8}, p1{base.x + 1.8, base.y}, p2{base.x + 1.8, base.y + 1.5}, w{};
            if (!world_.entity(escId))
            {
                if (world_.findWalkableNear(player->cellId, eSpot, w)) eSpot = w;
                auto& esc = world_.addInstanceNpc(escId, "Keepers Reliquary Escort", player->cellId, eSpot, 0.0,
                                                  keepersWolfLook(escId, false, "male"));
                esc.description = "A sturdy Cathedral porter carrying canvas sacks to haul back the stolen chalices.";
                esc.leaderId = playerId;
                esc.age = 32;
                esc.strength = 48.0;
                esc.fightingSkill = 42.0;
            }
            if (!world_.entity(b1Id))
            {
                if (world_.findWalkableNear(player->cellId, p1, w)) p1 = w;
                auto& b = world_.addInstanceNpc(b1Id, "Barrow Relic Scavenger", player->cellId, p1, 3.14159,
                                                keepersWolfLook(b1Id, false, "male"));
                b.age = 34;
                b.strength = 30.0;
                b.fightingSkill = 24.0;
                b.hurt = 50.0;
            }
            if (!world_.entity(b2Id))
            {
                if (world_.findWalkableNear(player->cellId, p2, w)) p2 = w;
                auto& b = world_.addInstanceNpc(b2Id, "Tomb-Robber Lookout", player->cellId, p2, 3.14159,
                                                keepersWolfLook(b2Id, false, "female"));
                b.age = 26;
                b.strength = 28.0;
                b.fightingSkill = 22.0;
                b.hurt = 55.0;
            }
            startKeepersScene(
                c, playerId, "keep_sq2_barrow", "Clerical Duty: Relic Recovery",
                "Barrow Relic Scavenger", b1Id,
                "/anger Back off, priests! We hauled these silver chalices out of the mud fair and square—they're worth thirty silver pennies melted down at the Wharf!",
                {"Drive the relic scavengers off The Shepherd's Barrow alongside your Keepers escort!"},
                false, escId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
            {
                it->second.subPhase = 0;
                it->second.guardIds = {b1Id, b2Id};
            }
            return true;
        }
    }

    // --- SIDEQUEST 3: THE HERETIC'S LIBRARY (Whitefang Snow-Buried Pack) ---
    if (q && (act >= 1 || q->state == "completed") && lmId == "poi_whitefangs_buried_pack")
    {
        auto* sq3 = storylines_.find("keepers-side-library-" + playerId);
        if (!sq3 || (sq3->state == "running" && !kObDone(sq3, 0)))
        {
            startKeepersScene(
                c, playerId, "keep_sq3_pack", "Clerical Mystery: The Heretic's Library",
                "", "",
                "Digging through the wind-packed drift beside the mountain cairn, you uncover a frozen leather courier satchel containing a banned pre-Concord treatise stitched in red thread. Its margins are crammed with a reclusive scholar's forbidden notes on the Founding Accord. Now the choice is yours: hand it to Inquisitor Thorne Ashveil to burn, or smuggle it to Archivist Elara Chalkwell to preserve and study.",
                {"Pack the banned book and decide who receives it (Thorne or Elara)."},
                true);
            return true;
        }
    }

    return false;
}

// ============================================================================
// Campaign Scene Replies & Combat Resolution (step == 24)
// ============================================================================
bool Game::onKeepersCampaignReply(Connection* c, const std::string& playerId, int index)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end() || it->second.step != 24)
        return false;
    auto& inst = it->second;
    if (!inst.cutActive)
        return false;
    if (!inst.cutChoices.empty() && (index < 0 || index >= int(inst.cutChoices.size())))
        return false;
    const double nowT = world_.time();
    auto* q = storylines_.find("keepers-campaign-" + playerId);

    auto finishScene = [&](bool keepGuards = false) {
        const std::vector<std::string> cleanupGuards = inst.guardIds;
        const std::string cleanupPartner = inst.partnerId;
        const std::string oldCell = inst.cellId;
        tutorials_.erase(playerId);
        if (!keepGuards && oldCell.rfind("inst_", 0) != 0)
        {
            for (const auto& gid : cleanupGuards)
                if (gid.rfind("inst_", 0) == 0)
                    world_.removeInstanceNpc(gid);
            if (cleanupPartner.rfind("inst_", 0) == 0)
                world_.removeInstanceNpc(cleanupPartner);
        }
        updateMovementModes();
        if (c) sendSnapshot(c);
    };

    // --- PART B: BRIDGE QUEST & DIRECT ACT I REPLIES ---
    if (inst.origin == "keep_start_act1")
    {
        finishScene();
        if (index == 0)
            startKeepersCampaignAct(c, playerId, 1, true);
        return true;
    }
    if (inst.origin == "keep_bridge_elara")
    {
        if (auto* bq = storylines_.find("keepers-bridge-" + playerId); bq && !bq->steps.empty())
        {
            kMarkObDone(*bq, 0, playerId, now());
            bq->steps[0].marker = keepersNpcMarker("rm_lionel_ropestack", "Abbot Lionel Ropestack (The Cathedral of Ridgemere)", 14.0);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c) system(c, "Journal updated: Head to Abbot Lionel Ropestack inside The Cathedral of Ridgemere for your Canonization commission.");
        return true;
    }
    if (inst.origin == "keep_bridge_lionel")
    {
        if (auto* bq = storylines_.find("keepers-bridge-" + playerId); bq && !bq->steps.empty())
        {
            kMarkObDone(*bq, 1, playerId, now());
            bq->steps[0].marker = {};
            bq->state = "completed";
            bq->lastActivity = now();
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        startKeepersCampaignAct(c, playerId, 1, true);
        if (c) system(c, "Quest Completed: A Lantern Inside the Glass — Act I: Dust and Ribbons has begun!");
        return true;
    }

    // --- ACT I REPLIES ---
    if (inst.origin == "keep_1_1a_table")
    {
        if (q)
        {
            kMarkObDone(*q, 0, playerId, now());
            refreshKeepersCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c) system(c, "Journal updated: Travel north to The Highmere Hermitage to recover the two missing parish scrolls.");
        return true;
    }
    if (inst.origin == "keep_1_1b_hermitage")
    {
        if (q)
        {
            kSetChoice(*q, "act1_hermitage", index == 0 ? "copied" : "sealed");
            kMarkObDone(*q, 1, playerId, now());
            refreshKeepersCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c) system(c, "Journal updated: Parish scrolls recovered! Return to Archivist Elara Chalkwell at The Records Office.");
        return true;
    }
    if (inst.origin == "keep_1_2_hymn")
    {
        if (q)
        {
            kMarkObDone(*q, 2, playerId, now());
            refreshKeepersCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c) system(c, "Journal updated: Descend into The Cathedral of Ridgemere Crypt to inspect the bricked-over mosaic.");
        return true;
    }
    if (inst.origin == "keep_1_3_mosaic")
    {
        if (q) kMarkObDone(*q, 3, playerId, now());
        awardKeepersReward(c, playerId, 5, "Uncovered the bricked-over mosaic beneath Ridgemere Cathedral.", 30);
        finishScene();
        startKeepersCampaignAct(c, playerId, 2, true);
        if (c) system(c, "Act I Complete! (+30 copper) Act II: The Mundane Puzzle has begun!");
        return true;
    }

    // --- ACT II REPLIES ---
    if (inst.origin == "keep_2_1_swamp")
    {
        if (q)
        {
            kSetChoice(*q, "act2_swamp", index == 0 ? "full" : "notes");
            kMarkObDone(*q, 0, playerId, now());
            refreshKeepersCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c) system(c, "Journal updated: The Bright One's secret recorded! Travel southeast to The Shrine of the Falling Star in the Red Waste.");
        return true;
    }
    if (inst.origin == "keep_2_2_desert")
    {
        if (q)
        {
            kMarkObDone(*q, 1, playerId, now());
            refreshKeepersCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c) system(c, "Journal updated: The Dark One's true chronicle recovered! Return to Ridgemere Cathedral to face Inquisitor Thorne Ashveil.");
        return true;
    }
    if (inst.origin == "keep_2_3_audit")
    {
        if (inst.subPhase == 1)
        {
            if (q) kSetChoice(*q, "act2_thorne", index == 0 ? "sanitized" : index == 1 ? "feigned" : "defiant");
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const std::string reply = index == 0
                ? "/doubt Suspiciously tidy grain tallies for a week in the fens and desert. /cruel Know this, clerk—if I catch you withholding a single red-ribboned line, the robes won't save you."
                : index == 1
                    ? "/anger Rotted vellum? Funny how nothing rots except the pages the Inquisition asks to read. /stern Stay inside Ridgemere until I summon you again."
                    : "/anger Watch your muzzle, novice! /cruel Asking why ancient dates align with the Bright One's hymns is how scholars disappear into mountain cells. Dismissed!";
            tutorialShowCutscene(
                inst, "keep_2_3_audit_close", "Inquisitor Thorne Ashveil", inst.verrickId,
                reply,
                {"Step back into the nave—and answer the quiet Summons waiting at The Knucklebones."});
            if (c) sendSnapshot(c);
            return true;
        }
        const std::string oldInst = inst.cellId;
        if (q)
        {
            kMarkObDone(*q, 2, playerId, now());
            refreshKeepersCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (oldInst.rfind("inst_", 0) == 0)
        {
            Vec2 spot{20.0, 16.0}, w{};
            if (world_.findWalkableNear("r2_the_cathedral_of_ridgemere", spot, w)) spot = w;
            world_.teleport(playerId, "r2_the_cathedral_of_ridgemere", spot.x, spot.y);
            bool anyLeft = false;
            for (const Entity* e : world_.entitiesIn(oldInst))
                if (e && !e->npc) anyLeft = true;
            if (!anyLeft) world_.removeInstanceCell(oldInst);
        }
        if (c) system(c, "Journal updated: Survived Thorne's audit! Word says Verrick Coalwhisker wants a private word at The Knucklebones.");
        return true;
    }
    if (inst.origin == "keep_2_3_verrick")
    {
        if (q)
        {
            kSetChoice(*q, "act2_verrick", index == 0 ? "open" : index == 1 ? "refused" : "leverage");
            kMarkObDone(*q, 3, playerId, now());
        }
        awardKeepersReward(c, playerId, 5, "Pieced together the pre-Concord chronicle of the Bright One and Dark One.", 35);
        finishScene();
        startKeepersCampaignAct(c, playerId, 3, true);
        if (c) system(c, "Act II Complete! (+35 copper) Act III: The Forbidden Vault has begun!");
        return true;
    }

    // --- ACT III REPLIES ---
    if (inst.origin == "keep_3_2_honorable")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "keep_3_2_honorable_close", "Marshal Aldric Frosthem", inst.partnerId,
                "/satisfied Few Cathedral wolves ever had the spine to speak that truth out loud inside these walls. /normal Take my iron signet—unlatch the Black-and-Silver Archive right here in Whitefang Outpost Hall and read the Founding Accord with your own eyes.",
                {"Accept Marshal Frosthem's signet and approach the Archive Vault."});
            if (c) sendSnapshot(c);
            return true;
        }
        if (q)
        {
            kSetChoice(*q, "act3_path", "honorable");
            kMarkObDone(*q, 0, playerId, now());
            refreshKeepersCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        awardKeepersReward(c, playerId, 5, "Earned Marshal Aldric Frosthem's rare scholarly access to the Black-and-Silver Archive.", 0, "", "", "", "", "warden_order");
        finishScene();
        if (c) system(c, "Honorable Path chosen! Search The Black-and-Silver Archive Vault right here inside Whitefang Outpost Hall.");
        return true;
    }
    if (inst.origin == "keep_3_2_shadow")
    {
        if (q)
        {
            kSetChoice(*q, "act3_path", "shadow");
            kMarkObDone(*q, 0, playerId, now());
            refreshKeepersCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c) system(c, "Shadow Path chosen! Travel to Whitefang Outpost Hall—Kestrel will meet you at The Black-and-Silver Archive Vault.");
        return true;
    }
    if (inst.origin == "keep_3_3_shadow_ambush")
    {
        if (inst.subPhase == 0)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            std::vector<std::string> extras(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extras);
            if (!res.ok)
            {
                if (q) kSetChoice(*q, "act3_sentries_cleared", "yes");
                finishScene();
                onKeepersCampaignPoi(c, playerId, "search_poi", "poi_warden_order_vault");
                return true;
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            if (q) kSetChoice(*q, "act3_sentries_cleared", "yes");
            finishScene();
            onKeepersCampaignPoi(c, playerId, "search_poi", "poi_warden_order_vault");
            return true;
        }
        return true;
    }
    if (inst.origin == "keep_3_3_vault")
    {
        if (q) kMarkObDone(*q, 1, playerId, now());
        awardKeepersReward(c, playerId, 6, "Uncovered the original unredacted Founding Accord in Whitefang Outpost.", 40);
        finishScene();
        startKeepersCampaignAct(c, playerId, 4, true);
        if (c) system(c, "Act III Complete! (+40 copper) Act IV: The Gospel of Fire or Silence has begun — return to Ridgemere Cathedral!");
        return true;
    }

    // --- ACT IV CLIMAX & THREE ENDINGS ---
    if (inst.origin == "keep_4_1_climax")
    {
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const std::string motiveEcho = inst.extraChoices["motive_echo"];
            tutorialShowCutscene(
                inst, "keep_4_1_lionel_plea", "Abbot Lionel Ropestack", inst.crumId,
                "/sad Please—listen to me, clerk. Yes, the Founding Accord is real. Yes, the Canonization Project buried the Blood Wolf truth. /desperation " + motiveEcho + " Without the Concord's peace, the realm tears itself to pieces in holy war!",
                {"Look to Archivist Elara and Sister Agnes before making your choice."});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            const std::string sc = kChoice(q, "opening_scroll");
            const std::string elaraLine = sc == "elara"
                ? "/concern From that very first night you brought me the silver-eyed wax seal, I knew this hour would come. "
                : "/concern We are Keepers of the Old Stones—whatever you choose right now will define Ridgemere for a century. ";
            tutorialShowCutscene(
                inst, "keep_4_1_choice", "Archivist Elara Chalkwell", inst.partnerId,
                elaraLine + "/stern Seal the truth with Abbot Lionel for order? Fight past Thorne's enforcers and preach the raw truth at Northgate? Or slip copied plates to Verrick Coalwhisker and rule this altar from the shadows?",
                {"[DEVOUT] Hand the Codex to Abbot Lionel—seal the truth away to preserve Concord order.",
                 "[HERETIC] Refuse them all! Fight past Inquisitor Thorne's enforcers and preach the truth at Northgate!",
                 "[CORRUPT] Feign compliance, keep the hidden copies, and deliver them to Verrick at The Knucklebones."});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            const std::string oldInst = inst.cellId;
            if (index == 0)
            {
                // ENDING 1: THE DEVOUT PATH — solemn closing portrait beat from Abbot Lionel before completing!
                inst.subPhase = 6;
                inst.phaseAt = nowT;
                tutorialShowCutscene(
                    inst, "keep_4_devout_close", "Abbot Lionel Ropestack", inst.crumId,
                    "/sad May the Bright One forgive what we must bury so the living may sleep in peace. /satisfied Kneel, Prelate of the Sealed Canon—the silver seal is yours, and the Concord stands unbroken.",
                    {"Receive the Prelate's Seal and close the Vault of Silence."});
                if (c) sendSnapshot(c);
                return true;
            }
            if (index == 2)
            {
                // ENDING 3 SETUP: THE CORRUPT PATH -> Deliver hidden copies to Verrick!
                if (q)
                {
                    kSetChoice(*q, "act4_branch", "corrupt_verrick");
                    q->steps[0].objectives[0].line = "4.1 Shadow Prelate: Deliver your hidden copies of the Founding Accord to Verrick Coalwhisker at The Knucklebones.";
                    refreshKeepersCampaignMarker(*q);
                    storylines_.touch();
                    journalViews_.erase(playerId);
                    record(StoryBook);
                }
                finishScene();
                if (oldInst.rfind("inst_", 0) == 0)
                {
                    Vec2 spot{20.0, 16.0}, w{};
                    if (world_.findWalkableNear("r2_the_cathedral_of_ridgemere", spot, w)) spot = w;
                    world_.teleport(playerId, "r2_the_cathedral_of_ridgemere", spot.x, spot.y);
                    bool anyLeft = false;
                    for (const Entity* e : world_.entitiesIn(oldInst))
                        if (e && !e->npc) anyLeft = true;
                    if (!anyLeft) world_.removeInstanceCell(oldInst);
                }
                if (c) system(c, "Shadow Prelate Path: You handed Lionel decoys and kept the real plates! Deliver them to Verrick Coalwhisker at The Knucklebones.");
                return true;
            }
            // ENDING 2 SETUP: THE HERETIC PATH -> 3v2 Cathedral Fight vs Inquisition Enforcers w/ Elara & Agnes!
            auto* player = world_.entity(playerId);
            Vec2 base = player ? player->position : Vec2{20.0, 9.0};
            const std::string e1Id = "inst_keepers_inq1_" + playerId;
            const std::string e2Id = "inst_keepers_inq2_" + playerId;
            Vec2 g1{base.x - 1.5, base.y - 2.0}, g2{base.x + 1.5, base.y - 2.0}, w{};
            if (!world_.entity(e1Id))
            {
                if (world_.findWalkableNear(inst.cellId, g1, w)) g1 = w;
                auto& g = world_.addInstanceNpc(e1Id, "Inquisition Enforcer", inst.cellId, g1, 1.5708,
                                                keepersWolfLook(e1Id, false, "male"));
                g.age = 34;
                g.hurt = 25.0;
            }
            if (!world_.entity(e2Id))
            {
                if (world_.findWalkableNear(inst.cellId, g2, w)) g2 = w;
                auto& g = world_.addInstanceNpc(e2Id, "Cathedral Zealot", inst.cellId, g2, 1.5708,
                                                keepersWolfLook(e2Id, false, "female"));
                g.age = 30;
                g.hurt = 30.0;
            }
            if (auto* el = world_.entity(inst.partnerId))
                el->leaderId = playerId;
            if (auto* ag = world_.entity(inst.alertGuardId))
                ag->leaderId = playerId;
            inst.guardIds = {e1Id, e2Id};
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 4;
            inst.phaseAt = nowT;
            std::vector<std::string> extras = {e2Id};
            const auto res = world_.startScriptedBattle(playerId, e1Id, extras);
            if (!res.ok)
            {
                inst.subPhase = 5;
                inst.playerLocked = true;
                tutorialShowCutscene(
                    inst, "keep_4_heretic_escape", "Archivist Elara Chalkwell", inst.partnerId,
                    "/happy The doors are clear! /stern Run to Northgate Bridge and preach the unredacted Founding Accord before Thorne rallies the bells!",
                    {"Stride out toward Northgate Bridge!"});
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 5)
        {
            const std::string oldInst = inst.cellId;
            if (q)
            {
                kSetChoice(*q, "act4_branch", "heretic_preach");
                q->steps[0].objectives[0].line = "4.1 Burn the Lie: Examine Northgate Bridge & Palisade to preach the raw Founding Accord to Ridgemere!";
                refreshKeepersCampaignMarker(*q);
                storylines_.touch();
                journalViews_.erase(playerId);
                record(StoryBook);
            }
            finishScene();
            if (oldInst.rfind("inst_", 0) == 0)
            {
                Vec2 spot{231.0, 175.0}, w{};
                if (world_.findWalkableNear("w_ridgemere_0_0", spot, w)) spot = w;
                world_.teleport(playerId, "w_ridgemere_0_0", spot.x, spot.y);
                bool anyLeft = false;
                for (const Entity* e : world_.entitiesIn(oldInst))
                    if (e && !e->npc) anyLeft = true;
                if (!anyLeft) world_.removeInstanceCell(oldInst);
            }
            if (c) system(c, "Heretic Path: You broke free of Thorne's enforcers! Head to Northgate Bridge & Palisade to preach the truth!");
            return true;
        }
        if (inst.subPhase == 6)
        {
            // Complete ENDING 1: THE DEVOUT PATH ("Prelate of the Sealed Canon")
            const std::string oldInst = inst.cellId;
            if (q)
            {
                kSetChoice(*q, "act4_ending", "devout");
                kSetChoice(*q, "act4_branch", "devout");
                kMarkObDone(*q, 0, playerId, now());
                q->steps[0].marker = {};
                q->steps[0].text = "You surrendered the unredacted Founding Accord to Abbot Lionel Ropestack and sealed the terrible truth beneath Ridgemere Cathedral to preserve the realm's fragile peace.";
                q->state = "completed";
                q->lastActivity = now();
                storylines_.touch();
                journalViews_.erase(playerId);
                record(StoryBook);
            }
            awardKeepersReward(c, playerId, 10, "Sealed the unredacted Founding Accord to preserve Concord peace.", 100,
                               "silver_tail_ring", "prelate_seal", "Seal of the Sealed Canon",
                               "Prelate of the Sealed Canon", "old_stones_circle");
            awardKeepersReward(c, playerId, 8, "Upheld Church and Concord stability in Ridgemere.", 0, "", "", "", "", "council_of_houses");
            finishScene();
            if (oldInst.rfind("inst_", 0) == 0)
            {
                Vec2 spot{19.0, 14.0}, w{};
                if (world_.findWalkableNear("r2_the_cathedral_of_ridgemere", spot, w)) spot = w;
                world_.teleport(playerId, "r2_the_cathedral_of_ridgemere", spot.x, spot.y);
                bool anyLeft = false;
                for (const Entity* e : world_.entitiesIn(oldInst))
                    if (e && !e->npc) anyLeft = true;
                if (!anyLeft) world_.removeInstanceCell(oldInst);
            }
            if (c) system(c, "CAMPAIGN COMPLETE (Devout Path): The Gospel of Fire or Silence! Earned title 'Prelate of the Sealed Canon', a Silver Tail Ring, and 100 copper.");
            return true;
        }
        return true;
    }

    if (inst.origin == "keep_4_heretic_preach")
    {
        if (q)
        {
            kSetChoice(*q, "act4_ending", "heretic");
            kMarkObDone(*q, 0, playerId, now());
            q->steps[0].marker = {};
            q->steps[0].text = "You fought out of Ridgemere Cathedral and preached the raw Founding Accord from Northgate Bridge. The Concord's century-long lie is broken—and the Warden Order now marks your name across the realm.";
            q->state = "completed";
            q->lastActivity = now();
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        awardKeepersReward(c, playerId, -10, "Preached the unredacted Founding Accord in Ridgemere's main square, becoming a marked Heretic.", 100,
                           "silver_tail_ring", "heretic_ribbon", "Red-Ribboned Heretic Ring",
                           "Voice of the Unredacted Truth", "old_stones_circle");
        awardKeepersReward(c, playerId, -10, "Declared an Enemy of the Concord and Warden Order.", 0, "", "", "", "", "warden_order");
        finishScene();
        if (c) system(c, "CAMPAIGN COMPLETE (Heretic Path): The Gospel of Fire or Silence! Earned title 'Voice of the Unredacted Truth', a Silver Tail Ring, and 100 copper.");
        return true;
    }

    if (inst.origin == "keep_4_corrupt_finale")
    {
        if (q)
        {
            kSetChoice(*q, "act4_ending", "corrupt");
            kMarkObDone(*q, 0, playerId, now());
            q->steps[0].marker = {};
            q->steps[0].text = "You handed copied Founding Accord plates to Verrick Coalwhisker, blackmailing Abbot Lionel and Inquisitor Thorne into obedience. You now rule Ridgemere's altar from the shadows.";
            q->state = "completed";
            q->lastActivity = now();
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        awardKeepersReward(c, playerId, 8, "Seized shadow control of Ridgemere Cathedral.", 150,
                           "silver_tail_ring", "shadow_prelate_ring", "Shadow Prelate's Signet",
                           "Shadow Prelate of Ridgemere", "old_stones_circle");
        awardKeepersReward(c, playerId, 10, "Turned the unredacted Founding Accord into permanent Syndicate leverage over the Church.", 0, "", "", "", "", "sump_syndicate");
        finishScene();
        if (c) system(c, "CAMPAIGN COMPLETE (Shadow Prelate Path): The Gospel of Fire or Silence! Earned title 'Shadow Prelate of Ridgemere', a Silver Tail Ring, and 150 copper.");
        return true;
    }

    // --- SIDEQUEST 1: THE WHISPERING CONFESSIONAL ---
    if (inst.origin == "keep_sq1_offer")
    {
        finishScene();
        if (index == 0)
        {
            const std::string sqId = "keepers-side-confessional-" + playerId;
            storylines::Storyline fresh;
            fresh.id = sqId;
            fresh.kind = "personal";
            fresh.source = "storykeeper";
            fresh.templateId = "camp-old-stones";
            fresh.owner = playerId;
            fresh.title = "Clerical Mystery: The Whispering Confessional";
            fresh.premise = "Sister Agnes Wetley heard a Wharf murderer's confession and cannot sleep. Decide whether to uphold the sacred seal with Abbot Lionel Ropestack OR quietly tip off Watch Commander Corra Slagmore.";
            fresh.state = "running";
            fresh.began = now();
            fresh.lastActivity = now();
            fresh.participants[playerId] = {now(), -1};
            fresh.tracking.insert(playerId);
            storylines::Step st;
            st.title = "The Whispering Confessional";
            st.text = "Speak with Abbot Lionel Ropestack (Cathedral) to uphold the sacred seal, OR quietly tip off Commander Corra Slagmore (The Keep / Watch House).";
            st.marker = keepersNpcMarker("rm_lionel_ropestack", "Abbot Lionel (Uphold Seal) OR Commander Corra (Tip Watch)", 18.0);
            storylines::Objective ob;
            ob.kind = "told";
            ob.line = "Decide the confessional's fate: Abbot Lionel Ropestack OR Commander Corra Slagmore.";
            st.objectives.push_back(std::move(ob));
            fresh.steps.push_back(std::move(st));
            storylines_.add(std::move(fresh));
            journalViews_.erase(playerId);
            record(StoryBook);
            if (c) system(c, "NEW SIDEQUEST: The Whispering Confessional — Choose Abbot Lionel (Cathedral) or Commander Corra Slagmore (The Keep / Watch House).");
        }
        return true;
    }
    if (inst.origin == "keep_sq1_lionel" || inst.origin == "keep_sq1_corra")
    {
        const bool watchPath = (inst.origin == "keep_sq1_corra");
        if (auto* sq1 = storylines_.find("keepers-side-confessional-" + playerId); sq1 && !sq1->steps.empty())
        {
            kSetChoice(*sq1, "confessional", watchPath ? "watch" : "seal");
            kMarkObDone(*sq1, 0, playerId, now());
            sq1->steps[0].marker = {};
            sq1->state = "completed";
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        awardKeepersReward(c, playerId, 4, watchPath ? "Quietly tipped Commander Slagmore to stop a Wharf murderer." : "Upheld the sacred seal of confession with Abbot Lionel.",
                           35, "", "", "", "", watchPath ? "ridgemere_watch" : "old_stones_circle");
        finishScene();
        if (c) system(c, "Sidequest Completed: The Whispering Confessional (+35 copper)!");
        return true;
    }

    // --- SIDEQUEST 2: RELIC RECOVERY ---
    if (inst.origin == "keep_sq2_offer")
    {
        finishScene();
        if (index == 0)
        {
            const std::string sqId = "keepers-side-relics-" + playerId;
            storylines::Storyline fresh;
            fresh.id = sqId;
            fresh.kind = "personal";
            fresh.source = "storykeeper";
            fresh.templateId = "camp-old-stones";
            fresh.owner = playerId;
            fresh.title = "Clerical Duty: Relic Recovery";
            fresh.premise = "Drive relic scavengers out of The Shepherd's Barrow in the Larkdowns and return the stolen silver chalices to Archivist Elara Chalkwell.";
            fresh.state = "running";
            fresh.began = now();
            fresh.lastActivity = now();
            fresh.participants[playerId] = {now(), -1};
            fresh.tracking.insert(playerId);
            storylines::Step st;
            st.title = "Relic Recovery";
            st.text = "Confront the relic scavengers at The Shepherd's Barrow and return the silver chalices to Archivist Elara Chalkwell.";
            st.marker = keepersLandmarkMarker("poi_shepherds_barrow", "The Shepherd's Barrow (Relic Scavengers)", 24.0);
            storylines::Objective o1, o2;
            o1.kind = "told"; o1.line = "Drive off the relic scavengers at The Shepherd's Barrow.";
            o2.kind = "told"; o2.line = "Return the recovered silver chalices to Archivist Elara Chalkwell.";
            st.objectives.push_back(std::move(o1));
            st.objectives.push_back(std::move(o2));
            fresh.steps.push_back(std::move(st));
            storylines_.add(std::move(fresh));
            journalViews_.erase(playerId);
            record(StoryBook);
            if (c) system(c, "NEW SIDEQUEST: Relic Recovery — The Shepherd's Barrow is marked on your World Map.");
        }
        return true;
    }
    if (inst.origin == "keep_sq2_barrow")
    {
        const std::string sqId = "keepers-side-relics-" + playerId;
        if (!storylines_.find(sqId))
        {
            storylines::Storyline fresh;
            fresh.id = sqId;
            fresh.kind = "personal";
            fresh.source = "storykeeper";
            fresh.templateId = "camp-old-stones";
            fresh.owner = playerId;
            fresh.title = "Clerical Duty: Relic Recovery";
            fresh.state = "running";
            fresh.began = now();
            fresh.lastActivity = now();
            fresh.participants[playerId] = {now(), -1};
            fresh.tracking.insert(playerId);
            storylines::Step st;
            st.title = "Relic Recovery";
            st.text = "Drive off the barrow scavengers and return the chalices to Archivist Elara Chalkwell.";
            storylines::Objective o1, o2;
            o1.kind = "told"; o1.line = "Drive off the relic scavengers at The Shepherd's Barrow.";
            o2.kind = "told"; o2.line = "Return the recovered silver chalices to Archivist Elara Chalkwell.";
            st.objectives.push_back(std::move(o1));
            st.objectives.push_back(std::move(o2));
            fresh.steps.push_back(std::move(st));
            storylines_.add(std::move(fresh));
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        if (inst.subPhase == 0)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            std::vector<std::string> extras(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extras);
            if (!res.ok)
            {
                if (auto* sq2 = storylines_.find(sqId); sq2 && !sq2->steps.empty())
                {
                    kMarkObDone(*sq2, 0, playerId, now());
                    sq2->steps[0].marker = keepersNpcMarker("rm_archivist_elara", "Return Chalices to Archivist Elara Chalkwell", 14.0);
                    storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
                }
                finishScene();
                return true;
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            if (auto* sq2 = storylines_.find(sqId); sq2 && !sq2->steps.empty())
            {
                kMarkObDone(*sq2, 0, playerId, now());
                sq2->steps[0].marker = keepersNpcMarker("rm_archivist_elara", "Return Chalices to Archivist Elara Chalkwell", 14.0);
                storylines_.touch();
                journalViews_.erase(playerId);
                record(StoryBook);
            }
            finishScene();
            if (c) system(c, "Journal updated: Silver chalices recovered! Return to Archivist Elara Chalkwell at The Records Office.");
            return true;
        }
        return true;
    }
    if (inst.origin == "keep_sq2_turnin")
    {
        if (auto* sq2 = storylines_.find("keepers-side-relics-" + playerId); sq2 && !sq2->steps.empty())
        {
            kMarkObDone(*sq2, 1, playerId, now());
            sq2->steps[0].marker = {};
            sq2->state = "completed";
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        awardKeepersReward(c, playerId, 5, "Recovered stolen pre-Concord chalices from The Shepherd's Barrow.", 45, "", "", "", "Warden of the Reliquary");
        finishScene();
        if (c) system(c, "Sidequest Completed: Relic Recovery! Earned title 'Warden of the Reliquary' and +45 copper.");
        return true;
    }

    // --- SIDEQUEST 3: THE HERETIC'S LIBRARY ---
    if (inst.origin == "keep_sq3_offer")
    {
        finishScene();
        if (index == 0 && !storylines_.find("keepers-side-library-" + playerId))
        {
            const std::string sqId = "keepers-side-library-" + playerId;
            storylines::Storyline fresh;
            fresh.id = sqId;
            fresh.kind = "personal";
            fresh.source = "storykeeper";
            fresh.templateId = "camp-old-stones";
            fresh.owner = playerId;
            fresh.title = "Clerical Mystery: The Heretic's Library";
            fresh.premise = "Inquisitor Thorne Ashveil sent you to recover a banned pre-Concord treatise from a snow-buried courier pack in the Whitefangs. Decide whether to burn it with Thorne OR preserve it with Archivist Elara Chalkwell.";
            fresh.state = "running";
            fresh.began = now();
            fresh.lastActivity = now();
            fresh.participants[playerId] = {now(), -1};
            fresh.tracking.insert(playerId);
            storylines::Step st;
            st.title = "The Heretic's Library";
            st.text = "Search The Snow-Buried Courier Pack in the Whitefangs, then deliver the banned pre-Concord book to Inquisitor Thorne (burn) OR Archivist Elara Chalkwell (preserve).";
            st.marker = keepersLandmarkMarker("poi_whitefangs_buried_pack", "The Snow-Buried Courier Pack (Whitefangs)", 24.0);
            storylines::Objective o1, o2;
            o1.kind = "told"; o1.line = "Recover the banned pre-Concord book from The Snow-Buried Courier Pack.";
            o2.kind = "told"; o2.line = "Hand the banned book to Inquisitor Thorne (burn) OR Archivist Elara Chalkwell (preserve).";
            st.objectives.push_back(std::move(o1));
            st.objectives.push_back(std::move(o2));
            fresh.steps.push_back(std::move(st));
            storylines_.add(std::move(fresh));
            journalViews_.erase(playerId);
            record(StoryBook);
            if (c) system(c, "NEW SIDEQUEST: The Heretic's Library — The Snow-Buried Courier Pack is marked in the Whitefangs.");
        }
        return true;
    }
    if (inst.origin == "keep_sq3_pack")
    {
        const std::string sqId = "keepers-side-library-" + playerId;
        if (auto* existing = storylines_.find(sqId); existing && !existing->steps.empty())
        {
            kMarkObDone(*existing, 0, playerId, now());
            existing->steps[0].marker = keepersNpcMarker("rm_archivist_elara", "Archivist Elara (Preserve) OR Inquisitor Thorne (Burn)", 18.0);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
            finishScene();
            if (c) system(c, "Journal updated: Banned chronicle recovered! Deliver it to Archivist Elara Chalkwell (preserve) or Inquisitor Thorne (burn).");
            return true;
        }
        storylines::Storyline fresh;
        fresh.id = sqId;
        fresh.kind = "personal";
        fresh.source = "storykeeper";
        fresh.templateId = "camp-old-stones";
        fresh.owner = playerId;
        fresh.title = "Clerical Mystery: The Heretic's Library";
        fresh.premise = "You uncovered a banned pre-Concord chronicle in the Whitefang snows. Hand it to Inquisitor Thorne Ashveil to burn OR Archivist Elara Chalkwell to preserve and study.";
        fresh.state = "running";
        fresh.began = now();
        fresh.lastActivity = now();
        fresh.participants[playerId] = {now(), -1};
        fresh.tracking.insert(playerId);
        storylines::Step st;
        st.title = "The Heretic's Library";
        st.text = "Deliver the banned pre-Concord chronicle to Inquisitor Thorne Ashveil (burn) OR Archivist Elara Chalkwell (preserve).";
        st.marker = keepersNpcMarker("rm_archivist_elara", "Archivist Elara (Preserve) OR Inquisitor Thorne (Burn)", 18.0);
        storylines::Objective o1, o2;
        o1.kind = "told"; o1.line = "Recover the banned pre-Concord book from The Snow-Buried Courier Pack.";
        o1.doneAt = now(); o1.doneBy = playerId;
        o2.kind = "told"; o2.line = "Hand the banned book to Inquisitor Thorne (burn) OR Archivist Elara Chalkwell (preserve).";
        st.objectives.push_back(std::move(o1));
        st.objectives.push_back(std::move(o2));
        fresh.steps.push_back(std::move(st));
        storylines_.add(std::move(fresh));
        journalViews_.erase(playerId);
        record(StoryBook);
        finishScene();
        if (c) system(c, "NEW SIDEQUEST: The Heretic's Library — Deliver the banned chronicle to Elara Chalkwell (preserve) or Inquisitor Thorne (burn).");
        return true;
    }
    if (inst.origin == "keep_sq3_thorne" || inst.origin == "keep_sq3_elara")
    {
        const bool burned = (inst.origin == "keep_sq3_thorne");
        if (auto* sq3 = storylines_.find("keepers-side-library-" + playerId); sq3 && !sq3->steps.empty())
        {
            kSetChoice(*sq3, "heretic_book", burned ? "burned" : "preserved");
            kMarkObDone(*sq3, 1, playerId, now());
            sq3->steps[0].marker = {};
            sq3->state = "completed";
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        awardKeepersReward(c, playerId, 4, burned ? "Burned a banned pre-Concord treatise for Inquisitor Thorne." : "Preserved a banned pre-Concord treatise with Archivist Elara.", 40);
        finishScene();
        if (c) system(c, "Sidequest Completed: The Heretic's Library (+40 copper)!");
        return true;
    }

    return false;
}

// ============================================================================
// Campaign Combat Tick & Outdoor Cleanup (step == 24)
// ============================================================================
void Game::keepersCampaignTick(double /*real*/)
{
    if (tutorials_.empty())
        return;
    const double nowT = world_.time();
    std::vector<std::string> leftCellCleanup;

    for (auto& [playerId, inst] : tutorials_)
    {
        if (inst.step != 24)
            continue;
        auto* player = world_.entity(playerId);
        Connection* conn = clientOf(playerId);
        if (!player || player->cellId != inst.cellId)
        {
            leftCellCleanup.push_back(playerId);
            continue;
        }
        const double elapsed = nowT - inst.phaseAt;

        // Act 3.3 Shadow Path Warden Sentry combat watch:
        if (inst.origin == "keep_3_3_shadow_ambush" && inst.subPhase == 1)
        {
            if (elapsed >= 1.2 && !world_.inBattle(playerId))
            {
                const bool allFoesDown = kAllFoesDown(world_, inst.guardIds);
                const bool playerLost = !allFoesDown && (player->downedLeft > 0.0 || player->hurt >= 99.0);
                if (playerLost)
                {
                    world_.reviveTutorialEntity(playerId, 100.0);
                    player->injuries.clear();
                    player->mana = std::max(player->mana, 60.0);
                    if (!inst.partnerId.empty()) world_.reviveTutorialEntity(inst.partnerId, 100.0);
                    for (const auto& gid : inst.guardIds) world_.reviveTutorialEntity(gid, 45.0);
                    kRepositionFoesNear(world_, *player, inst.guardIds);
                    inst.phaseAt = nowT + 1.5;
                    std::vector<std::string> extras(inst.guardIds.begin() + 1, inst.guardIds.end());
                    if (!world_.startScriptedBattle(playerId, inst.guardIds[0], extras).ok)
                    {
                        inst.playerLocked = true;
                        inst.subPhase = 2;
                        inst.phaseAt = nowT;
                        tutorialShowCutscene(
                            inst, "keep_3_3_shadow_won", "Kestrel Cinderpaw", inst.partnerId,
                            "/happy That's both sentries napping! /stern Hurry—pry the Black-and-Silver Archive open while I watch the door!",
                            {"Open the Black-and-Silver Archive Vault."});
                        updateMovementModes();
                    }
                    if (conn) sendSnapshot(conn);
                }
                else
                {
                    for (const auto& gid : inst.guardIds)
                    {
                        inst.downedGuards.insert(gid);
                        if (auto* g = world_.entity(gid)) { g->downedLeft = 999.0; g->state = "downed"; g->posture = "lying"; g->hurt = 100.0; }
                    }
                    player->hurt = std::min(player->hurt, 10.0);
                    player->downedLeft = 0.0;
                    player->stamina = 100.0;
                    player->injuries.clear();
                    inst.playerLocked = true;
                    inst.subPhase = 2;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(
                        inst, "keep_3_3_shadow_won", "Kestrel Cinderpaw", inst.partnerId,
                        "/happy That's both sentries napping! /stern Hurry—pry the Black-and-Silver Archive open while I watch the door!",
                        {"Open the Black-and-Silver Archive Vault."});
                    updateMovementModes();
                    if (conn) sendSnapshot(conn);
                }
            }
            continue;
        }

        // Act 4.1 Heretic Path Cathedral Enforcer combat watch:
        if (inst.origin == "keep_4_1_climax" && inst.subPhase == 4)
        {
            if (elapsed >= 1.2 && !world_.inBattle(playerId))
            {
                const bool allFoesDown = kAllFoesDown(world_, inst.guardIds);
                const bool playerLost = !allFoesDown && (player->downedLeft > 0.0 || player->hurt >= 99.0);
                if (playerLost)
                {
                    world_.reviveTutorialEntity(playerId, 100.0);
                    player->injuries.clear();
                    player->mana = std::max(player->mana, 60.0);
                    if (!inst.partnerId.empty()) world_.reviveTutorialEntity(inst.partnerId, 100.0);
                    if (!inst.alertGuardId.empty()) world_.reviveTutorialEntity(inst.alertGuardId, 100.0);
                    for (const auto& gid : inst.guardIds) world_.reviveTutorialEntity(gid, 45.0);
                    kRepositionFoesNear(world_, *player, inst.guardIds);
                    inst.phaseAt = nowT + 1.5;
                    std::vector<std::string> extras(inst.guardIds.begin() + 1, inst.guardIds.end());
                    if (!world_.startScriptedBattle(playerId, inst.guardIds[0], extras).ok)
                    {
                        inst.playerLocked = true;
                        inst.subPhase = 5;
                        inst.phaseAt = nowT;
                        tutorialShowCutscene(
                            inst, "keep_4_heretic_escape", "Archivist Elara Chalkwell", inst.partnerId,
                            "/happy Thorne's enforcers are down—and Sister Agnes has the bolt thrown on the main doors! /stern Go to Northgate Bridge & Palisade and preach the Founding Accord before the bells drown out the truth!",
                            {"Stride out of the Cathedral toward Northgate Bridge!"});
                        updateMovementModes();
                    }
                    if (conn) sendSnapshot(conn);
                }
                else
                {
                    for (const auto& gid : inst.guardIds)
                    {
                        inst.downedGuards.insert(gid);
                        if (auto* g = world_.entity(gid)) { g->downedLeft = 999.0; g->state = "downed"; g->posture = "lying"; g->hurt = 100.0; }
                    }
                    player->hurt = std::min(player->hurt, 10.0);
                    player->downedLeft = 0.0;
                    player->stamina = 100.0;
                    player->injuries.clear();
                    inst.playerLocked = true;
                    inst.subPhase = 5;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(
                        inst, "keep_4_heretic_escape", "Archivist Elara Chalkwell", inst.partnerId,
                        "/happy Thorne's enforcers are down—and Sister Agnes has the bolt thrown on the main doors! /stern Go to Northgate Bridge & Palisade and preach the Founding Accord before the bells drown out the truth!",
                        {"Stride out of the Cathedral toward Northgate Bridge!"});
                    updateMovementModes();
                    if (conn) sendSnapshot(conn);
                }
            }
            continue;
        }

        // Sidequest 2: Barrow Relic Scavengers combat watch:
        if (inst.origin == "keep_sq2_barrow" && inst.subPhase == 1)
        {
            if (elapsed >= 1.2 && !world_.inBattle(playerId))
            {
                const bool allFoesDown = kAllFoesDown(world_, inst.guardIds);
                const bool playerLost = !allFoesDown && (player->downedLeft > 0.0 || player->hurt >= 99.0);
                if (playerLost)
                {
                    world_.reviveTutorialEntity(playerId, 100.0);
                    player->injuries.clear();
                    player->mana = std::max(player->mana, 60.0);
                    if (!inst.partnerId.empty()) world_.reviveTutorialEntity(inst.partnerId, 100.0);
                    for (const auto& gid : inst.guardIds) world_.reviveTutorialEntity(gid, 40.0);
                    kRepositionFoesNear(world_, *player, inst.guardIds);
                    inst.phaseAt = nowT + 1.5;
                    std::vector<std::string> extras(inst.guardIds.begin() + 1, inst.guardIds.end());
                    if (!world_.startScriptedBattle(playerId, inst.guardIds[0], extras).ok)
                    {
                        inst.playerLocked = true;
                        inst.subPhase = 2;
                        inst.phaseAt = nowT;
                        tutorialShowCutscene(
                            inst, "keep_sq2_won", "", "",
                            "The relic scavengers drop their heavy burlap sacks and limp away into the Larkdowns brush. Wrapped safely inside lie Ridgemere's stolen silver chalices and pre-Concord carvings—return them to Archivist Elara Chalkwell at The Records Office.",
                            {"Gather the chalices and return to The Records Office."}, true);
                        updateMovementModes();
                    }
                    if (conn) sendSnapshot(conn);
                }
                else
                {
                    for (const auto& gid : inst.guardIds)
                    {
                        inst.downedGuards.insert(gid);
                        if (auto* g = world_.entity(gid)) { g->downedLeft = 999.0; g->state = "downed"; g->posture = "lying"; g->hurt = 100.0; }
                    }
                    player->hurt = std::min(player->hurt, 10.0);
                    player->downedLeft = 0.0;
                    player->stamina = 100.0;
                    player->injuries.clear();
                    inst.playerLocked = true;
                    inst.subPhase = 2;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(
                        inst, "keep_sq2_won", "", "",
                        "The relic scavengers drop their heavy burlap sacks and limp away into the Larkdowns brush. Wrapped safely inside lie Ridgemere's stolen silver chalices and pre-Concord carvings—return them to Archivist Elara Chalkwell at The Records Office.",
                        {"Gather the chalices and return to The Records Office."}, true);
                    updateMovementModes();
                    if (conn) sendSnapshot(conn);
                }
            }
            continue;
        }
    }

    for (const auto& pid : leftCellCleanup)
    {
        if (auto it = tutorials_.find(pid); it != tutorials_.end())
        {
            const std::vector<std::string> gids = it->second.guardIds;
            const std::string partner = it->second.partnerId;
            const std::string oldCell = it->second.cellId;
            const std::string retCell = it->second.returnCell;
            const Vec2 retPos = it->second.returnPos;
            tutorials_.erase(it);
            for (const auto& gid : gids)
                if (gid.rfind("inst_", 0) == 0)
                    world_.removeInstanceNpc(gid);
            if (partner.rfind("inst_", 0) == 0)
                world_.removeInstanceNpc(partner);
            if (oldCell.rfind("inst_", 0) == 0)
            {
                if (const auto* p = world_.entity(pid); p && p->cellId == oldCell && !retCell.empty())
                {
                    Vec2 w{};
                    if (world_.findWalkableNear(retCell, retPos, w))
                        world_.teleport(pid, retCell, w.x, w.y);
                }
                bool anyLeft = false;
                for (const Entity* e : world_.entitiesIn(oldCell))
                    if (e && !e->npc) { anyLeft = true; break; }
                if (!anyLeft)
                    world_.removeInstanceCell(oldCell);
            }
            updateMovementModes();
        }
    }
}
} // namespace ratw::game
