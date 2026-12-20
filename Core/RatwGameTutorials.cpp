// Playable instanced opening tutorial scenes (zero walls of text, checkpoint retries, NPC vision cones).
// Pilot: "Out of the Sump" (normal_street_thief) — Chase & Weakened Constable Fight -> Recover (Eat) ->
// Listen & Smell behind warehouse wall -> Crouch & Sneak past Watchmen vision cones -> Exit into live Ridgemere.
#include "RatwGame.h"
#include "RatwOrigins.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ratw::game
{
namespace
{
constexpr double TwoPi = 6.28318530717958647692;

// 36x22 rainy Sump Back-Alley & Warehouse Courtyard instance map:
//  - West lane (x=2..14): cobbled alley & rain-barrel alcove separated by solid stone wall '#' at x=15
//  - East yard (x=16..34): warehouse courtyard with timber crates ('T') for cover & East Sump Gate ('G') at x=35
std::vector<std::string> sumpInstanceGrid()
{
    return {
        "ZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZ",
        "HHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHH",
        "H______H_______H___________________H",
        "H______H_______H__xx______xx_______H",
        "H______H_______#___________________H",
        "H______H___f___#___________________H",
        "H______H_______#_____xO____________H",
        "H______H_______#___________________H",
        "H______H_______#___________Ox______H",
        "H______H_______#___________________H",
        "H______________#___________________G",
        "H______________#___________________G",
        "H______________#___________________G",
        "H______H_______#___________________H",
        "H______H_______#___________xO______H",
        "H______H_______#___________________H",
        "H______H_______#_____Ox____________H",
        "H______H_______#___________________H",
        "H______H_______#___________________H",
        "H______H_______H__xx______xx_______H",
        "HHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHH",
        "ZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZ",
    };
}

Appearance watchAppearance(const std::string& seed)
{
    const auto h = std::hash<std::string>{}(seed);
    Appearance a;
    a.sex = (h % 2 == 0) ? "male" : "female";
    a.build = "medium";
    a.fur.shades = {"soot", "flint", "ash", "dove", "cream"};
    a.fur.coat = {"soot", "ash", "cream"};
    a.fur.eyes = "amber";
    a.fur.claws = "straw";
    return a;
}

double turnToward(double cur, double target, double maxStep)
{
    const double diff = std::remainder(target - cur, TwoPi);
    if (std::abs(diff) <= maxStep)
        return target;
    return std::remainder(cur + (diff > 0 ? maxStep : -maxStep), TwoPi);
}
} // namespace

bool Game::hasPlayableTutorial(const std::string& originId)
{
    return originId == "normal_street_thief";
}

void Game::tutorialSpeak(const std::string& npcId, const std::string& line)
{
    if (line.empty() || !world_.entity(npcId))
        return;
    publish(npcId, parsePost("\"" + line + "\""), Voice::Speak, {}, {});
}

bool Game::startPlayableTutorial(Connection* c, const std::string& playerId, const std::string& originId)
{
    if (originId != "normal_street_thief")
        return false;
    auto* player = world_.entity(playerId);
    if (!player)
        return false;

    TutorialInstance inst;
    inst.origin = originId;
    inst.title = "Out of the Sump";
    inst.cellId = "inst_sump_" + playerId;
    inst.returnCell = player->cellId;
    inst.returnPos = player->position;
    inst.step = 0;
    inst.totalSteps = 4;
    inst.phaseAt = world_.time();
    inst.constableId = "tut_constable_" + playerId;
    inst.guardIds = {"tut_guard1_" + playerId, "tut_guard2_" + playerId};
    inst.prompt = "FIGHT · Beat the winded Watch Constable! Click him to Bite, Guard, or Shove (P = RP Pace).";
    inst.hint = "If you lose, you'll retry right here.";

    world_.removeInstanceCell(inst.cellId);
    if (!world_.createInstanceCell(inst.cellId, "The Sump — Back Alley", sumpInstanceGrid(), true, Weather::Rain, 0.35, 0.72))
        return false;

    // Concealed Iron Sump Drain inside the alcove so Smell reveals both patrol trails and a Sump POI.
    Landmark drain;
    drain.id = "poi_inst_sump_drain_" + playerId;
    drain.name = "Iron Sump Drain";
    drain.kind = "clue";
    drain.cellId = inst.cellId;
    drain.x = 11.5;
    drain.y = 5.5;
    drain.glyph = "◈";
    drain.scentSummary = "Wet iron, chalk dust, and Watch boot-tar.";
    drain.scentText = "Fresh chalk marks scratched under the drain lip show the Watch patrol shift and a safe east gate.";
    drain.lookText = "A rain-slick iron storm grate with a chalk arrow pointing east toward the gate.";
    drain.scentRange = 22.0;
    drain.scentStrength = 3;
    drain.concealed = true;
    drain.discoverable = false;
    world_.addLandmark(drain);

    // Move player into the rainy Sump alley instance.
    world_.teleport(playerId, inst.cellId, 4.2, 11.5);
    if (auto* p = world_.entity(playerId))
    {
        p->facing = 0.0;
        p->turnTarget = 0.0;
        p->hurt = 0.0;
        p->stamina = 100.0;
        p->posture = "standing";
    }

    // Spawn the winded Watch Constable cutting off the lane!
    auto& constable = world_.addInstanceNpc(inst.constableId, "Winded Watch Constable", inst.cellId, {8.2, 11.5}, 3.14159,
                                            watchAppearance(inst.constableId));
    constable.description = "A rain-soaked Ridgemere Watch constable breathing hard from chasing you down the alley.";
    constable.hurt = 74.0;      // Starts weakened (26 HP) so a fresh unarmed wolf wins cleanly in 2-3 turns.
    constable.stamina = 42.0;
    constable.strength = 24.0;
    constable.dexterity = 26.0;

    tutorials_[playerId] = std::move(inst);
    if (c)
    {
        sendSnapshot(c);
        tutorialSpeak(tutorials_[playerId].constableId, "Hold it, gutter-rat! Nowhere left to run!");
    }
    return true;
}

void Game::onTutorialAction(const std::string& playerId, const std::string& action)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    auto& inst = it->second;

    if (inst.step == 1 && action == "eat")
    {
        // Beat 1 -> Beat 2: Spawn the two patrolling Watchmen behind the warehouse wall (hidden by LOS!).
        inst.step = 2;
        inst.phaseAt = world_.time();
        inst.usedListen = false;
        inst.usedSmell = false;
        inst.prompt = "SENSES · Stand still! Click LISTEN (L) to hear guards behind the wall, then right-click → Smell to trace their trails.";
        inst.hint = "Both Watchmen are hidden behind the stone wall until you use your ears and nose.";

        // Clear the downed constable so the alcove feels clean.
        world_.removeInstanceNpc(inst.constableId);

        const std::vector<Vec2> g1Pts = {{19.5, 4.5}, {19.5, 17.5}};
        const std::vector<Vec2> g2Pts = {{27.5, 17.5}, {27.5, 4.5}};
        inst.patrols.clear();

        auto& g1 = world_.addInstanceNpc(inst.guardIds[0], "Sump Watchman", inst.cellId, g1Pts[0], 1.57, watchAppearance(inst.guardIds[0]));
        g1.description = "A Ridgemere Watch patrol sweeping the warehouse yard with a hooded lantern.";
        g1.visionConeRange = 7.2;
        g1.visionConeAngle = 0.54;
        inst.patrols.push_back({inst.guardIds[0], g1Pts, 1, 0.0});

        auto& g2 = world_.addInstanceNpc(inst.guardIds[1], "Sump Watchman", inst.cellId, g2Pts[0], -1.57, watchAppearance(inst.guardIds[1]));
        g2.description = "A keen-eyed Ridgemere Watch guard patrolling near the east Sump gate.";
        g2.visionConeRange = 7.2;
        g2.visionConeAngle = 0.54;
        inst.patrols.push_back({inst.guardIds[1], g2Pts, 1, 0.0});
        return;
    }

    if (inst.step == 2)
    {
        if (action == "listen")
            inst.usedListen = true;
        if (action == "smell")
            inst.usedSmell = true;

        if (inst.usedListen && !inst.usedSmell)
        {
            inst.prompt = "SENSES · ✓ Heard the patrol behind the wall! Now stand still and right-click → Smell to trace their trails & the Sump Drain.";
            inst.hint = "Hold still for a couple breaths as the lavender mist reveals trails.";
        }
        else if (!inst.usedListen && inst.usedSmell)
        {
            inst.prompt = "SENSES · ✓ Caught their scent! Now stand still and click LISTEN (L) to watch their footsteps ripple through the wall.";
            inst.hint = "Yellow soundwaves bend around openings and stop at thick walls.";
        }
        else if (inst.usedListen && inst.usedSmell)
        {
            // Beat 2 -> Beat 3: Open the courtyard archways so the player can sneak past both Watchmen!
            inst.step = 3;
            inst.phaseAt = world_.time();
            world_.setInstanceTile(inst.cellId, 15, 4, '_');
            world_.setInstanceTile(inst.cellId, 15, 5, '_');
            world_.setInstanceTile(inst.cellId, 15, 11, 'G');
            world_.setInstanceTile(inst.cellId, 15, 17, '_');
            world_.setInstanceTile(inst.cellId, 15, 18, '_');
            inst.prompt = "SNEAK · Right-click ground → Crouch to sneak! Stay out of the Watchmen's vision cones and reach the east Sump Gate.";
            inst.hint = "Use timber crates for cover and wait until a guard turns away.";
            tutorialSpeak(inst.guardIds[0], "Quiet rain tonight... check behind those crates.");
        }
    }
}

void Game::finishPlayableTutorial(Connection* c, const std::string& playerId, bool skipped)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    const TutorialInstance inst = it->second;
    tutorials_.erase(it);

    // Leave any active tutorial fight cleanly.
    if (world_.inBattle(playerId))
        world_.removePlayer(inst.constableId);

    // Teleport straight into live Ridgemere Sump outside The Knucklebones!
    const std::string targetCell = world_.cell(inst.returnCell) ? inst.returnCell : "w_ridgemere_0_1";
    world_.teleport(playerId, targetCell, inst.returnPos.x, inst.returnPos.y);
    if (auto* p = world_.entity(playerId))
    {
        p->hurt = 0.0;
        p->downedLeft = 0.0;
        p->stamina = 100.0;
        p->posture = "standing";
        p->postureTarget.clear();
        p->postureRemaining = 0.0;
        p->originStarted = true;
    }
    if (characters_.count(playerId))
    {
        characters_[playerId].cellId = targetCell;
        characters_[playerId].position = inst.returnPos;
        characters_[playerId].originStarted = true;
    }
    // Top prepared meals back up to 2 so players keep their full non-weapon starter kit whether played or skipped.
    if (const auto* purse = world_.society().account(playerId))
    {
        const int haveMeals = Society::stock(*purse, "meal");
        if (haveMeals < 2 && world_.society().canCreate(playerId, "meal", 2 - haveMeals))
            world_.society().create(playerId, "meal", 2 - haveMeals, "starting travel kit");
    }

    world_.removeInstanceCell(inst.cellId);
    record(Character | Economy, playerId);

    if (c)
    {
        sendSnapshot(c);
        if (skipped)
        {
            system(c, "Skipped Out of the Sump. Your starting kit (Satchel, Leg guards & paw boots, and 2 Prepared meals) is packed and equipped outside The Knucklebones.");
        }
        else
        {
            system(c, "Escaped the Sump! You slip out beside The Knucklebones — right-click a wolf nearby to Talk or Introduce yourself, or check your Active Quests.");
            world_.recordEvent({"welcome", playerId, inst.origin, targetCell, 0, 0, inst.origin, 0, 0, inst.origin});
        }
    }
}

void Game::abandonPlayableTutorial(const std::string& playerId)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    const TutorialInstance inst = it->second;
    tutorials_.erase(it);
    if (auto* p = world_.entity(playerId))
    {
        p->cellId = inst.returnCell;
        p->position = inst.returnPos;
        p->hurt = 0.0;
        p->downedLeft = 0.0;
        p->stamina = 100.0;
        p->posture = "standing";
    }
    if (characters_.count(playerId))
    {
        characters_[playerId].cellId = inst.returnCell;
        characters_[playerId].position = inst.returnPos;
        characters_[playerId].originStarted = false; // Let them replay cleanly next login if they disconnected mid-intro.
    }
    world_.removeInstanceCell(inst.cellId);
}

void Game::tutorialTick(double real)
{
    if (tutorials_.empty())
        return;
    const double nowT = world_.time();
    std::vector<std::string> completed;

    for (auto& [playerId, inst] : tutorials_)
    {
        auto* player = world_.entity(playerId);
        if (!player || player->cellId != inst.cellId)
            continue;
        Connection* conn = nullptr;
        for (auto* c : clients_)
            if (c->entityId == playerId)
            {
                conn = c;
                break;
            }

        // --- Beat 0: Cornered Fight against Winded Watch Constable ---
        if (inst.step == 0)
        {
            auto* constable = world_.entity(inst.constableId);
            if (!inst.fightStarted)
            {
                // Constable rushes in to intercept the player, then kicks off the bout!
                if (constable)
                {
                    const double dx = player->position.x - constable->position.x;
                    const double dy = player->position.y - constable->position.y;
                    const double dist = std::hypot(dx, dy);
                    if (dist > 2.0)
                    {
                        const double stepDist = std::min(dist - 1.8, real * 3.4);
                        constable->position.x += (dx / dist) * stepDist;
                        constable->position.y += (dy / dist) * stepDist;
                        constable->velocity = {(dx / dist) * 3.4, (dy / dist) * 3.4};
                        constable->facing = std::atan2(dy, dx);
                    }
                    else
                    {
                        constable->velocity = {};
                        if (nowT - inst.phaseAt >= 0.85)
                        {
                            const auto res = world_.startTutorialBattle(inst.constableId, playerId);
                            if (res.ok)
                            {
                                inst.fightStarted = true;
                                inst.phaseAt = nowT;
                            }
                        }
                    }
                }
            }
            else if (!world_.inBattle(playerId))
            {
                const bool playerDown = player->downedLeft > 0 || player->hurt >= 90.0;
                const bool constableDefeated = !constable || constable->downedLeft > 0 || constable->hurt >= 80.0;
                if (playerDown || !constableDefeated)
                {
                    // Smooth checkpoint retry!
                    world_.reviveTutorialEntity(playerId, 100.0);
                    player->hurt = 0.0;
                    player->stamina = 100.0;
                    player->position = {4.5, 11.5};
                    player->facing = 0.0;
                    if (constable)
                    {
                        world_.reviveTutorialEntity(inst.constableId, 26.0);
                        constable->hurt = 74.0;
                        constable->stamina = 42.0;
                        constable->position = {7.2, 11.5};
                        constable->facing = 3.14159;
                    }
                    inst.fightStarted = false;
                    inst.phaseAt = nowT;
                    inst.prompt = "RETRY · Shake it off! Beat the winded Watch Constable — click him to Bite, Guard, or Shove.";
                    tutorialSpeak(inst.constableId, "Still kicking? Let's try that again!");
                    if (conn)
                        sendSnapshot(conn);
                }
                else
                {
                    // Won Beat 0 -> Beat 1 (Recover)!
                    inst.step = 1;
                    inst.phaseAt = nowT;
                    player->hurt = 0.0;
                    player->downedLeft = 0.0;
                    player->stamina = std::min(player->stamina, 72.0); // Leaves room for a Prepared Meal to visibly restore stamina!
                    inst.prompt = "RECOVER · Open Inventory (I) and eat a Prepared Meal to catch your breath!";
                    inst.hint = "You can also check your Satchel & Leg Guards in Character → Equipment & Loadout.";
                    tutorialSpeak(inst.constableId, "Ugh... Ring the bell... Watch patrol to the yard!");
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            continue;
        }

        // --- Beat 2 & Beat 3: Patrol Watchmen with Vision Cones ---
        if (inst.step == 2 || inst.step == 3)
        {
            for (auto& pat : inst.patrols)
            {
                auto* g = world_.entity(pat.npcId);
                if (!g || pat.waypoints.empty())
                    continue;
                if (pat.pauseLeft > 0.0)
                {
                    pat.pauseLeft -= real;
                    g->velocity = {};
                    // Gently scan side-to-side while pausing at a corner!
                    const double sweep = std::sin(nowT * 1.4 + double(pat.nextIndex)) * 0.45;
                    const Vec2 nextPt = pat.waypoints[pat.nextIndex % pat.waypoints.size()];
                    const double baseFace = std::atan2(nextPt.y - g->position.y, nextPt.x - g->position.x);
                    g->facing = turnToward(g->facing, baseFace + sweep, real * 2.2);
                    continue;
                }
                const Vec2 target = pat.waypoints[pat.nextIndex % pat.waypoints.size()];
                const double dx = target.x - g->position.x;
                const double dy = target.y - g->position.y;
                const double dist = std::hypot(dx, dy);
                if (dist <= 0.25)
                {
                    g->position = target;
                    g->velocity = {};
                    pat.nextIndex = (pat.nextIndex + 1) % pat.waypoints.size();
                    pat.pauseLeft = 2.2;
                }
                else
                {
                    const double speed = 1.45;
                    const double stepD = std::min(dist, real * speed);
                    g->position.x += (dx / dist) * stepD;
                    g->position.y += (dy / dist) * stepD;
                    g->velocity = {(dx / dist) * speed, (dy / dist) * speed};
                    g->facing = turnToward(g->facing, std::atan2(dy, dx), real * 5.0);
                }
            }

            // Beat 3 stealth detection & east Sump Gate completion
            if (inst.step == 3)
            {
                if (player->position.x >= 33.2)
                {
                    completed.push_back(playerId);
                    continue;
                }
                if (nowT >= inst.spottedGraceUntil && player->position.x >= 15.6)
                {
                    std::string spotter;
                    const bool noisy = player->posture != "crouching" &&
                                       (std::hypot(player->velocity.x, player->velocity.y) > 0.25 || !player->path.empty());
                    for (const auto& pat : inst.patrols)
                    {
                        const auto* g = world_.entity(pat.npcId);
                        if (!g)
                            continue;
                        const double d = std::hypot(player->position.x - g->position.x, player->position.y - g->position.y);
                        if (world_.inVisionCone(*g, *player) || (noisy && d <= 3.1 && world_.lineOfSight(inst.cellId, g->position, player->position)))
                        {
                            spotter = pat.npcId;
                            break;
                        }
                    }
                    if (!spotter.empty())
                    {
                        ++inst.spottedCount;
                        inst.spottedGraceUntil = nowT + 1.5;
                        tutorialSpeak(spotter, "Hey! Stop right there!");
                        // Smooth checkpoint reset back to the warehouse alcove!
                        world_.teleport(playerId, inst.cellId, 13.4, 11.5);
                        if (auto* p = world_.entity(playerId))
                        {
                            p->facing = 0.0;
                            p->velocity = {};
                            p->path.clear();
                        }
                        inst.prompt = "SPOTTED! · Crouch (right-click ground → Crouch), hide behind crates, and slip past their vision cones!";
                        inst.hint = "Running near a Watchman uncrouched draws their attention.";
                        if (conn)
                            sendSnapshot(conn);
                    }
                }
            }
        }
    }

    for (const auto& pid : completed)
    {
        Connection* conn = nullptr;
        for (auto* c : clients_)
            if (c->entityId == pid)
            {
                conn = c;
                break;
            }
        finishPlayableTutorial(conn, pid, false);
    }
}

json::Value Game::tutorialView(const std::string& playerId) const
{
    const auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return {};
    const auto& inst = it->second;
    auto o = json::Value::object();
    o.add("origin", inst.origin);
    o.add("title", inst.title);
    o.add("step", inst.step + 1);
    o.add("total", inst.totalSteps);
    o.add("prompt", inst.prompt);
    o.add("hint", inst.hint);
    o.add("canSkip", true);
    return o;
}
} // namespace ratw::game
