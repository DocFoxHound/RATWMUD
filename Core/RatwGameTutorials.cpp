// Playable instanced opening tutorial scenes grounded in the real Ridgemere map.
// #1 "Out of the Sump" (normal_street_thief): real Ridgemere Sump slums instance,
// Pip lookout intro, Watch chase & grapple-slip, hidden crouch & Listen/Smell patrol reading,
// stealth escape out of the Sump, and handoff to Verrick Coalwhisker at The Knucklebones.

#include "RatwGame.h"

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

Appearance sumpWolfLook(const std::string& seed, bool watchGuard)
{
    const auto h = std::hash<std::string>{}(seed);
    Appearance a;
    a.sex = (h % 2 == 0) ? "male" : "female";
    a.build = watchGuard ? "medium" : "small";
    if (watchGuard)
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
} // namespace

bool Game::hasPlayableTutorial(const std::string& originId)
{
    return originId == "normal_street_thief";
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

bool Game::startPlayableTutorial(Connection* c, const std::string& playerId, const std::string& originId)
{
    if (!hasPlayableTutorial(originId))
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
    inst.originX0 = SumpOriginX;
    inst.originY0 = SumpOriginY;
    inst.step = 0;
    inst.subPhase = 0;
    inst.totalSteps = 4;
    inst.phaseAt = world_.time();
    inst.playerLocked = false; // Zero movement lock at spawn — calm, player-paced exploration in Space 1!
    inst.partnerId = "tut_pip_" + playerId;
    inst.containerId = "tut_stash_" + playerId;
    inst.guardIds = {
        "tut_guard1_" + playerId,
        "tut_guard2_" + playerId,
        "tut_reinf1_" + playerId,
        "tut_reinf2_" + playerId,
    };
    inst.prompt = "";
    inst.hint = "Move with WASD or click ground · Walk over to Pip";

    world_.removeInstanceCell(inst.cellId);
    const std::string desc =
        "Cold harbour rain patters on the shingle eaves and slick cobbles of the sheltered back-court behind The Knucklebones.";
    // Clone directly from the live Ridgemere 3 Sump slums cell whenever loaded; fall back to the exact Sump slice otherwise.
    // Breeze drifts S -> N (-1.75 rad) so the Watch patrol's scent on the southern cross-street carries north toward cover.
    if (world_.cloneInstanceRegion("w_ridgemere_0_1", inst.cellId, "Ridgemere — The Sump", desc,
                                   SumpOriginX, SumpOriginY, SumpW, SumpH, Weather::Rain, -1.75, 0.45))
    {
        inst.clonedFromRealSump = true;
    }
    else if (!world_.createInstanceCell(inst.cellId, "Ridgemere — The Sump", realSumpSlumsFallback(),
                                        true, Weather::Rain, -1.75, 0.45, desc))
    {
        return false;
    }

    // Space 1 (Calm Back-Court): free movement from second 1 behind The Knucklebones eaves beside Pip and the Stash Crate.
    world_.teleport(playerId, inst.cellId, 46.5, 23.5);
    if (auto* p = world_.entity(playerId))
    {
        p->facing = 0.0;
        p->turnTarget = 0.0;
        p->hurt = 0.0;
        p->stamina = 100.0;
        p->pace = 3; // Calm natural walk pace for Space 1's back-court opening.
        p->posture = "standing";
        p->velocity = {};
        p->path.clear();
    }

    auto& pip = world_.addInstanceNpc(inst.partnerId, "Pip", inst.cellId, {49.5, 23.5}, 3.14159,
                                      sumpWolfLook(inst.partnerId, false));
    pip.description = "A wiry Sump street runner with rain-plastered ears and quick paws.";

    // Physical Syndicate Stash Crate beside Pip holding the player's real non-weapon starting kit.
    world_.addContainer({
        inst.containerId,
        inst.cellId,
        "Syndicate Stash Crate",
        "crate",
        "A damp pine crate tucked beneath the eaves, chalked with Verrick Coalwhisker's knot-mark.",
        50.5,
        24.5,
        false,
        {{"satchel", 1}, {"leg_guards", 1}, {"meal", 2}},
    });

    tutorials_[playerId] = std::move(inst);
    updateMovementModes();
    if (c)
        sendSnapshot(c);
    return true;
}

void Game::onTutorialAction(const std::string& playerId, const std::string& action)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    auto& inst = it->second;
    Connection* c = clientOf(playerId);

    if (action == "container_take" && inst.step == 0 && !inst.kitTaken)
    {
        const auto* ct = world_.container(inst.containerId);
        if (!ct || ct->items.empty())
        {
            inst.kitTaken = true;
            if (inst.subPhase <= 4)
            {
                inst.subPhase = 5;
                inst.phaseAt = world_.time();
                inst.hint.clear();
                if (c)
                    sendSnapshot(c);
            }
        }
        return;
    }

    if (inst.step == 1 || inst.step == 3)
    {
        if (action == "listen")
            inst.usedListen = true;
        if (action == "smell")
            inst.usedSmell = true;
        if (c)
            sendSnapshot(c);
    }
}

void Game::onTutorialReply(Connection* c, const std::string& playerId, int index)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    auto& inst = it->second;
    if (index < 0 || std::size_t(index) >= inst.choices.size())
        return;
    const std::string line = inst.choices[std::size_t(index)];
    inst.choices.clear();
    inst.lastReply = index;
    inst.phaseAt = world_.time();
    publish(playerId, parsePost("\"" + line + "\""), Voice::Speak, {}, {});

    if (inst.step == 0 && inst.subPhase == 1)
    {
        inst.subPhase = 2;
        inst.hint.clear();
    }
    else if (inst.step == 0 && inst.subPhase == 6)
    {
        inst.subPhase = 7;
        inst.hint.clear();
    }
    else if (inst.step == 2 && inst.subPhase == 0)
    {
        if (index == 0)
        {
            inst.subPhase = 1; // Ready to take the Watch Scout together (2v1)!
            inst.hint.clear();
        }
        else
        {
            inst.subPhase = 10; // Pip briefly explains why we have to take him, then offers "Take his flank!"
            inst.hint.clear();
        }
    }
    else if (inst.step == 2 && inst.subPhase == 11)
    {
        inst.subPhase = 1;
        inst.hint.clear();
    }
    if (c)
        sendSnapshot(c);
}

void Game::finishPlayableTutorial(Connection* c, const std::string& playerId, bool skipped)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    const TutorialInstance inst = it->second;
    tutorials_.erase(it);
    world_.endTutorialBattle(playerId);
    if (!inst.partnerId.empty())
        parties_.releaseCompanion(inst.partnerId);

    // Ensure the player never misses their starting kit if they skipped before looting the Stash Crate.
    if (auto* p = world_.entity(playerId))
    {
        const auto* purse = world_.society().account(playerId);
        if ((!purse || Society::stock(*purse, "satchel") <= 0) && world_.society().canCreate(playerId, "satchel", 1))
        {
            world_.society().create(playerId, "satchel", 1, "starting travel kit");
            if (!p->worn.count("chest_left") || p->worn["chest_left"].empty())
                p->worn["chest_left"] = "satchel";
        }
        if ((!purse || Society::stock(*purse, "leg_guards") <= 0) && world_.society().canCreate(playerId, "leg_guards", 1))
        {
            world_.society().create(playerId, "leg_guards", 1, "starting travel kit");
            if (!p->worn.count("paws") || p->worn["paws"].empty())
                p->worn["paws"] = "leg_guards";
        }
        const int haveMeals = purse ? Society::stock(*purse, "meal") : 0;
        if (haveMeals < 2 && world_.society().canCreate(playerId, "meal", 2 - haveMeals))
            world_.society().create(playerId, "meal", 2 - haveMeals, "starting travel kit");
    }

    // Step cleanly inside The Knucklebones when loaded in Ridgemere 3, else onto the live Sump street right at its door.
    std::string destCell = inst.returnCell;
    Vec2 destPos = inst.returnPos;
    if (!skipped && world_.cell("r2_the_knucklebones"))
    {
        destCell = "r2_the_knucklebones";
        const auto* kb = world_.cell("r2_the_knucklebones");
        destPos = {kb->width * 0.5, kb->height * 0.65};
        // Find a walkable floor tile inside The Knucklebones if the default point is blocked.
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx)
                if (const auto* t = kb->tile(int(destPos.x) + dx, int(destPos.y) + dy); t && !t->solid)
                {
                    destPos = {int(destPos.x) + dx + 0.5, int(destPos.y) + dy + 0.5};
                    dy = 99;
                    break;
                }
    }
    else if (!skipped && inst.clonedFromRealSump && world_.cell("w_ridgemere_0_1"))
    {
        if (const auto* p = world_.entity(playerId); p && p->cellId == inst.cellId)
        {
            destCell = "w_ridgemere_0_1";
            destPos = {double(inst.originX0) + p->position.x, double(inst.originY0) + p->position.y};
        }
    }

    if (!destCell.empty() && world_.cell(destCell))
    {
        world_.teleport(playerId, destCell, destPos.x, destPos.y);
    }
    world_.removeInstanceCell(inst.cellId);

    if (auto* p = world_.entity(playerId))
    {
        p->hurt = 0.0;
        p->downedLeft = 0.0;
        p->stamina = 100.0;
        p->posture = "standing";
        p->velocity = {};
        p->path.clear();
    }

    updateMovementModes();
    if (c)
    {
        if (skipped)
        {
            system(c, "Skipped Out of the Sump. You step into Ridgemere's Sump with your starting kit — head to The Knucklebones and speak with Verrick Coalwhisker for Sump Syndicate work.");
        }
        else
        {
            system(c, "You slip through the heavy timber door of The Knucklebones out of the rain — warm hearth-smoke, clattering dice, and Verrick Coalwhisker waiting at the back table.");
        }
        sendSnapshot(c);
    }
}

void Game::abandonPlayableTutorial(const std::string& playerId)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return;
    const TutorialInstance inst = it->second;
    tutorials_.erase(it);
    world_.endTutorialBattle(playerId);
    if (!inst.partnerId.empty())
        parties_.releaseCompanion(inst.partnerId);
    if (!inst.returnCell.empty() && world_.cell(inst.returnCell))
        world_.teleport(playerId, inst.returnCell, inst.returnPos.x, inst.returnPos.y);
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
        Connection* conn = clientOf(playerId);
        if (!player || player->cellId != inst.cellId)
            continue;

        // Keep any defeated tutorial Watch foes permanently downed on the cobbles (sideways W, never standing back up).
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

        // ------------------------------------------------------------------
        // SPACE 1 (step == 0): Calm Back-Court — Free movement, Pip dialogue, Syndicate Stash Crate, Follow Pip
        // Zero movement lock, zero Watch guards, zero teleports; player sets the tempo!
        // ------------------------------------------------------------------
        if (inst.step == 0)
        {
            const double elapsed = nowT - inst.phaseAt;
            auto* pip = world_.entity(inst.partnerId);
            const double distPip = pip ? std::hypot(player->position.x - pip->position.x, player->position.y - pip->position.y) : 99.0;

            // Pip gently tracks you with his gaze while talking in the back-court.
            if (pip && inst.subPhase < 8)
            {
                const double lookAt = (inst.subPhase == 4)
                                          ? std::atan2(24.5 - pip->position.y, 50.5 - pip->position.x)
                                          : std::atan2(player->position.y - pip->position.y, player->position.x - pip->position.x);
                pip->facing = turnToward(pip->facing, lookAt, real * 3.5);
            }

            if (inst.subPhase == 0)
            {
                // Wait until the fade-to-black & title card finish (~5.0s) before Pip greets you in the rain!
                if (!inst.usedListen && elapsed >= 5.0)
                {
                    inst.usedListen = true; // Reuse as greeted-flag inside Space 1 (cleared entering Space 2).
                    tutorialSpeak(inst.partnerId, "Well look who rejoined the living. Another minute and I'd have checked your pockets myself.");
                }
                // Begin Exchange 1 naturally once the player walks over near Pip (after the title card clears).
                if (distPip <= 2.9 && elapsed >= 5.5)
                {
                    inst.subPhase = 1;
                    inst.phaseAt = nowT;
                    tutorialSpeak(inst.partnerId,
                                  "Ears up — Verrick's runner hits this back-court soon. We hold the lane dry for The Knucklebones.");
                    inst.choices = {
                        "Relax. What's Verrick's runner hauling tonight?",
                        "You'd have lost a paw trying. How thick is the Watch?",
                        "Less lip, Pip — let's earn our silver and get dry.",
                    };
                    inst.hint.clear();
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 2 && elapsed >= 1.4)
            {
                inst.phaseAt = nowT;
                // Add Pip to the player's real Party so his map marker switches to friendly gold (Party color)
                // and he appears in the Party panel as your companion!
                if (!parties_.together(playerId, inst.partnerId))
                {
                    parties_.addCompanion(playerId, {inst.partnerId, playerId, "story", 0, world_.calendarDays(), 0, false});
                }
                if (inst.kitTaken)
                {
                    const char* reply =
                        inst.lastReply == 0
                            ? "Wax-sealed spirits off a Wharf skiff — not a drop the Watch needs to sniff. Stay on my shoulder."
                        : inst.lastReply == 1
                            ? "Hah — fair enough. Watch is heavier than usual, though rain keeps half of 'em under awnings."
                            : "Look at you, all business. Stick on my shoulder and Verrick pays in clean silver.";
                    tutorialSpeak(inst.partnerId, reply);
                    inst.subPhase = 5;
                }
                else
                {
                    // One crisp natural reply that smoothly points straight to the Syndicate Stash Crate.
                    const char* reply =
                        inst.lastReply == 0
                            ? "Wax-sealed spirits off a Wharf skiff. Grab your kit from the pine crate under the eaves first."
                        : inst.lastReply == 1
                            ? "Hah — fair enough. Watch is thick, rain's thicker. Grab your gear from that pine crate beside me."
                            : "All business — I like it. Grab your pack from that chalk-marked pine crate beside me before we move.";
                    tutorialSpeak(inst.partnerId, reply);
                    inst.subPhase = 4;
                    inst.hint = "Pip joined your party (gold W marker) · Click the Syndicate Stash Crate beside him to take your gear";
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 5 && elapsed >= 0.9)
            {
                inst.subPhase = 6;
                inst.phaseAt = nowT;
                tutorialSpeak(inst.partnerId,
                              "Satchel rides tight, paw-guards laced — you almost look respectable. Ready to slip down the south lane?");
                inst.choices = {
                    "Lead on — I'm right behind you.",
                    "Keep your voice down and your nose sharp.",
                };
                inst.hint.clear();
                if (conn)
                    sendSnapshot(conn);
            }
            else if (inst.subPhase == 7 && elapsed >= 0.85)
            {
                inst.subPhase = 8;
                inst.phaseAt = nowT;
                tutorialSpeak(inst.partnerId, "My kind of wolf. Cut east around the wall and follow me down the south lane.");
                inst.hint = "Follow Pip south down the alley";
                if (conn)
                    sendSnapshot(conn);
            }
            else if (inst.subPhase == 8 && pip)
            {
                // First Pip steps to the east mouth of the south lane (51.5, 24.5) and waits facing you until you
                // actually step over beside the mouth — so Pip never dashes out of sight while you check gear/journal!
                // Then he stops 2 tiles earlier in the alley (51.5, 27.6 — nearly 5 full tiles north of the cross-street)
                // so a player trotting south never overshoots into the Watchman's lane while reading the Sneak prompt!
                const bool atMouth = pip->position.x >= 51.1;
                const bool atCorner = pip->position.y >= 27.2;
                const bool waitAtMouth = atMouth && pip->position.y < 25.2 && distPip > 2.3 && player->position.y < 24.8;
                if (waitAtMouth || (!atCorner && distPip > 3.2))
                {
                    pip->velocity = {};
                    pip->facing = turnToward(pip->facing, std::atan2(player->position.y - pip->position.y,
                                                                     player->position.x - pip->position.x),
                                             real * 4.5);
                }
                else
                {
                    Vec2 cornerGoal = !atMouth ? Vec2{51.5, 24.5} : Vec2{51.5, 27.6};
                    const bool arrived = atCorner || (stepToward(*pip, cornerGoal, 2.0, real) && pip->position.y >= 27.2) ||
                                         (player->position.x >= 50.5 && player->position.y >= 27.4);
                    if (arrived)
                    {
                        pip->velocity = {};
                        pip->facing = turnToward(pip->facing, std::atan2(player->position.y - pip->position.y,
                                                                         player->position.x - pip->position.x),
                                                 real * 4.5);
                        if ((distPip <= 3.5 || player->position.y >= 27.4) && world_.lineOfSight(inst.cellId, player->position, pip->position))
                        {
                            // Reached Space 2 cover well before the corner! Speak first (so Pip's portrait & name show), then crouch.
                            tutorialSpeak(inst.partnerId, "Easy — drop low. Watch lantern on the cross-street ahead.");
                            pip->posture = "crouching";
                            // Spawn one lone patrolling Watchman out of sight behind the stone tenement on the south cross-street,
                            // walking an unhurried, long 42-tile Sump beat (1.18 t/s, 3.2s pauses) so the stealth window is generous & clear!
                            auto& watch = world_.addInstanceNpc(inst.guardIds[0], "Ridgemere Watchman", inst.cellId,
                                                                {46.5, 32.5}, 0.0, sumpWolfLook(inst.guardIds[0], true));
                            watch.description = "A Ridgemere Watchman walking his beat along the rain-slick Sump cross-street.";
                            watch.pace = 3;
                            watch.visionConeRange = 7.5;
                            watch.visionConeAngle = 0.90;
                            inst.patrols.clear();
                            inst.patrols.push_back({
                                inst.guardIds[0],
                                {{54.5, 32.5}, {36.5, 32.5}, {36.5, 38.5}, {36.5, 32.5}},
                                0,
                                2.0,
                            });
                            inst.step = 1;
                            inst.subPhase = 0;
                            inst.phaseAt = nowT;
                            inst.usedListen = false;
                            inst.usedSmell = false;
                            inst.sensesSeconds = 0.0;
                            inst.spottedGraceUntil = nowT + 4.0;
                            inst.alertGuardId.clear();
                            inst.alertUntil = 0.0;
                            inst.hint = "Click SNEAK [X] below the map to keep low before the corner";
                            if (conn)
                                sendSnapshot(conn);
                        }
                    }
                }
            }
            continue;
        }

        // ------------------------------------------------------------------
        // SPACE 2 (step == 1): Stealth, Crouch, Listen & Smell behind the tenement corner
        // Zero teleport-yanks! Pip warns you; if you step out and get spotted anyway, Pip groans and backs you
        // up in a real 2v1 fight against the Watchman before you push on west into Space 3.
        // ------------------------------------------------------------------
        if (inst.step == 1)
        {
            auto* pip = world_.entity(inst.partnerId);
            auto* g1 = world_.entity(inst.guardIds[0]);

            // Advance the lone Watchman slowly along the long 42-tile beat while alive & out of combat.
            if (inst.subPhase != 20 && g1 && g1->downedLeft <= 0.0 && !world_.inBattle(g1->id))
            {
                for (auto& pat : inst.patrols)
                {
                    auto* g = world_.entity(pat.npcId);
                    if (!g || pat.waypoints.empty())
                        continue;
                    if (inst.alertGuardId == g->id && nowT < inst.alertUntil)
                    {
                        g->velocity = {};
                        g->facing = turnToward(g->facing,
                                               std::atan2(player->position.y - g->position.y,
                                                          player->position.x - g->position.x),
                                               real * 5.0);
                        continue;
                    }
                    if (pat.pauseLeft > 0.0)
                    {
                        pat.pauseLeft -= real;
                        g->velocity = {};
                        const double baseFace = (g->position.x > 46.0) ? 0.12 : (g->position.y > 35.0 ? 1.57 : 3.02);
                        const double sweep = std::sin(nowT * 0.95) * 0.20;
                        g->facing = turnToward(g->facing, baseFace + sweep, real * 1.6);
                        continue;
                    }
                    const Vec2 target = pat.waypoints[pat.nextIndex % pat.waypoints.size()];
                    if (stepToward(*g, target, 1.18, real))
                    {
                        const bool endPoint = (pat.nextIndex == 0 || pat.nextIndex == 2);
                        pat.nextIndex = (pat.nextIndex + 1) % pat.waypoints.size();
                        pat.pauseLeft = endPoint ? 3.2 : 0.4;
                    }
                }
            }

            if (inst.subPhase == 0)
            {
                if (pip)
                    pip->facing = turnToward(pip->facing, std::atan2(player->position.y - pip->position.y,
                                                                     player->position.x - pip->position.x),
                                             real * 3.5);
                if (player->posture == "crouching")
                {
                    inst.subPhase = 1;
                    inst.phaseAt = nowT;
                    inst.sensesSeconds = 0.0;
                    tutorialSpeak(inst.partnerId, "Better. Freeze a beat — ears for his stride, nose for what's on the wind.");
                    inst.hint = "Stay still — click LISTEN [L] and SMELL [N] below the map";
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 1)
            {
                if (pip)
                    pip->facing = turnToward(pip->facing, 1.5708, real * 2.5);
                std::string wantHint;
                if (inst.usedListen && inst.usedSmell)
                {
                    wantHint = "Combine your senses — sound ripples bend around the corner; wind-borne scent & trails tell you who passed";
                    inst.sensesSeconds += real;
                }
                else if (inst.usedListen)
                {
                    wantHint = "Sound ripples bend into the alley from footsteps — now click SMELL [N] below the map";
                }
                else if (inst.usedSmell)
                {
                    wantHint = "Scent wafts in on the breeze — now click LISTEN [L] below the map to read footsteps around the corner";
                }
                else
                {
                    wantHint = "Stay still — click LISTEN [L] and SMELL [N] below the map";
                }
                if (wantHint != inst.hint)
                {
                    inst.hint = wantHint;
                    if (conn)
                        sendSnapshot(conn);
                }
                if (inst.usedListen && inst.usedSmell && inst.sensesSeconds >= 2.4)
                {
                    inst.subPhase = 2;
                    inst.phaseAt = nowT;
                    inst.spottedGraceUntil = nowT + 1.5;
                    tutorialSpeak(inst.partnerId, "Long beat — he strolls way west and cuts south. Wait till he passes west, then we slip behind him.");
                    inst.hint = "Stay crouched — wait for the Watchman to walk west past the corner, then slip west behind him (←)";
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase == 20)
            {
                // Player blew stealth in Space 2 and fought the patrolling Watchman alongside Pip — resolve cleanly!
                if (nowT - inst.phaseAt >= 1.2 && !world_.inBattle(playerId))
                {
                    const bool won = g1 && (g1->downedLeft > 0.0 || g1->hurt >= 80.0) && player->downedLeft <= 0.0;
                    if (!won)
                    {
                        world_.reviveTutorialEntity(playerId, 100.0);
                        world_.reviveTutorialEntity(inst.partnerId, 100.0);
                        world_.reviveTutorialEntity(inst.guardIds[0], 54.0);
                        if (g1)
                            g1->hurt = 46.0;
                        if (pip)
                            pip->leaderId = playerId;
                        inst.phaseAt = nowT + 3.0; // Safety cooldown so a retry can never tick-spam.
                        tutorialSpeak(inst.partnerId, "Up on your paws — shake it off! Stay on my shoulder and finish him!");
                        const auto br = world_.startTutorialBattle(inst.guardIds[0], playerId);
                        if (!br.ok)
                        {
                            // Fallback safety: never softlock if battle couldn't open.
                            inst.subPhase = 2;
                            inst.spottedGraceUntil = nowT + 4.0;
                        }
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
                        inst.patrols.clear();
                        player->hurt = 0.0;
                        player->downedLeft = 0.0;
                        player->stamina = 100.0;
                        if (pip)
                        {
                            pip->leaderId.clear();
                            pip->hurt = 0.0;
                            pip->downedLeft = 0.0;
                            pip->stamina = 100.0;
                        }
                        inst.subPhase = 2;
                        inst.phaseAt = nowT;
                        tutorialSpeak(inst.partnerId,
                                      "Rougher than I'd planned, but you've got teeth. Come on — head west before another beat hears us!");
                        inst.hint = "Head west down the cross-street with Pip (←)";
                        updateMovementModes();
                        if (conn)
                            sendSnapshot(conn);
                    }
                }
                continue;
            }

            // Pip follows naturally if the player decides to step out onto the cross-street (zero yank-back!).
            if (inst.subPhase <= 2 && pip && player->position.y >= 30.8)
            {
                pip->posture = player->posture == "crouching" ? "crouching" : "standing";
                Vec2 pipFollow = (pip->position.y < 32.0)
                                     ? Vec2{51.5, 32.3}
                                     : Vec2{std::clamp(player->position.x + 1.5, 44.5, 51.5), 32.3};
                if (std::hypot(pipFollow.x - pip->position.x, pipFollow.y - pip->position.y) > 0.35)
                    stepToward(*pip, pipFollow, 2.0, real);
                else
                    pip->velocity = {};
            }

            // Real stealth detection on the open cross-street with a ~1.9s suspicion beat at mid-range so a
            // sneaking player can duck back behind cover! Point-blank or staying in plain sight triggers a real 2v1 scrap.
            if (inst.subPhase <= 2 && g1 && g1->downedLeft <= 0.0 && nowT >= inst.spottedGraceUntil && player->position.y >= 31.2)
            {
                const double d = std::hypot(player->position.x - g1->position.x, player->position.y - g1->position.y);
                const bool clearLos = world_.lineOfSight(inst.cellId, g1->position, player->position);
                const bool noisy = player->posture != "crouching" &&
                                   (std::hypot(player->velocity.x, player->velocity.y) > 0.25 || !player->path.empty());
                const bool spotted = world_.inVisionCone(*g1, *player) ||
                                     (clearLos && d <= 2.3) ||
                                     (noisy && clearLos && d <= 3.8);
                const bool instantCatch = clearLos && d <= 2.3;
                if (spotted)
                {
                    if (!instantCatch && inst.alertGuardId != g1->id)
                    {
                        inst.alertGuardId = g1->id;
                        inst.alertUntil = nowT + 1.9;
                        g1->velocity = {};
                        g1->facing = std::atan2(player->position.y - g1->position.y, player->position.x - g1->position.x);
                        tutorialSpeak(g1->id, "Hold on — who's in that lane?");
                        inst.hint = "Watchman spotted movement! Duck back behind the corner before he closes in!";
                        if (conn)
                            sendSnapshot(conn);
                        continue;
                    }
                    if (!instantCatch && nowT < inst.alertUntil)
                        continue;

                    inst.alertGuardId.clear();
                    inst.alertUntil = 0.0;
                    ++inst.spottedCount;
                    inst.subPhase = 20;
                    inst.phaseAt = nowT;
                    player->posture = "standing";
                    player->velocity = {};
                    player->path.clear();
                    if (pip)
                    {
                        pip->posture = "standing";
                        pip->velocity = {};
                        pip->leaderId = playerId;
                        if (std::hypot(pip->position.x - player->position.x, pip->position.y - player->position.y) > 2.6)
                            pip->position = {std::min(player->position.x + 1.2, 51.5), 32.3};
                        pip->facing = std::atan2(g1->position.y - pip->position.y, g1->position.x - pip->position.x);
                    }
                    g1->hurt = 46.0;
                    g1->stamina = 75.0;
                    g1->velocity = {};
                    g1->facing = std::atan2(player->position.y - g1->position.y, player->position.x - g1->position.x);
                    if (d > 4.2)
                    {
                        // Guard jogs within strike reach so the battle starts cleanly right where you stood.
                        const double ux = (player->position.x - g1->position.x) / std::max(0.01, d);
                        g1->position.x = player->position.x - ux * 2.8;
                    }
                    tutorialSpeak(inst.guardIds[0], "Hey! Sump rats — hold it right there!");
                    tutorialSpeak(inst.partnerId, "Oh, Bright One's teeth— so much for quiet! Stay on my shoulder!");
                    updateMovementModes();
                    const auto br = world_.startTutorialBattle(inst.guardIds[0], playerId);
                    if (!br.ok && conn)
                        system(conn, br.message);
                    inst.hint = "Caught! 2v1 Fight · Click Ready, move onto a lit tile, and click the Watchman to strike — Pip has your flank!";
                    updateMovementModes();
                    if (conn)
                        sendSnapshot(conn);
                    continue;
                }
                else if (inst.alertGuardId == g1->id && (!clearLos || nowT >= inst.alertUntil))
                {
                    inst.alertGuardId.clear();
                    inst.alertUntil = 0.0;
                    inst.spottedGraceUntil = nowT + 1.0;
                    tutorialSpeak(g1->id, "Hmph. Rain playing tricks...");
                    inst.hint = "Stay crouched — wait for the Watchman to walk west past the corner, then slip west behind him (←)";
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            else if (inst.subPhase <= 2 && g1 && inst.alertGuardId == g1->id)
            {
                // Player ducked safely back north behind the tenement corner!
                inst.alertGuardId.clear();
                inst.alertUntil = 0.0;
                inst.spottedGraceUntil = nowT + 1.0;
                tutorialSpeak(g1->id, "Must be a stray...");
                inst.hint = "Stay crouched — wait for the Watchman to walk west past the corner, then slip west behind him (←)";
                if (conn)
                    sendSnapshot(conn);
            }

            // Success: player made it west past the tenement block! Transition smoothly into Space 3!
            if (inst.subPhase <= 2 && player->position.x <= 44.5 && player->position.y >= 31.2)
            {
                inst.alertGuardId.clear();
                inst.alertUntil = 0.0;
                if (g1 && g1->downedLeft <= 0.0)
                {
                    world_.removeInstanceNpc(inst.guardIds[0]);
                    inst.patrols.clear();
                }

                // Ensure Pip is visibly right beside the player in clear LOS BEFORE speaking (never shows as "A VOICE"!).
                if (pip)
                {
                    pip->posture = "crouching";
                    pip->velocity = {};
                    if (std::hypot(player->position.x - pip->position.x, player->position.y - pip->position.y) > 2.2 ||
                        !world_.lineOfSight(inst.cellId, player->position, pip->position))
                    {
                        pip->position = {std::min(player->position.x + 1.4, 46.2), 32.3};
                    }
                    pip->facing = std::atan2(player->position.y - pip->position.y,
                                             player->position.x - pip->position.x);
                }
                // Spawn Watch Scout blocking the west alley mouth at (38.5, 32.5) facing east!
                auto& scout = world_.addInstanceNpc(inst.guardIds[1], "Watch Scout", inst.cellId,
                                                    {38.5, 32.5}, 0.0, sumpWolfLook(inst.guardIds[1], true));
                scout.description = "A young Ridgemere Watch scout holding the west alley junction, ears twitching in the rain.";
                scout.pace = 3;
                scout.hurt = 46.0;
                scout.stamina = 75.0;

                tutorialSpeak(inst.partnerId,
                              inst.spottedCount > 0
                                  ? "Rougher than planned, but we're clear — ah, spoke too soon. Lone Watch pup holding the west junction. Drop him together?"
                                  : "Smooth work — ah, spoke too soon. Lone Watch pup holding the west junction. Drop him together?");
                inst.step = 2;
                inst.subPhase = 0;
                inst.phaseAt = nowT;
                inst.choices = {
                    "On my mark — take his flank!",
                    "Can't we slip around him?",
                };
                inst.hint = "Pick a reply (1–2) or move west toward Watch Scout to ambush him with Pip";
                if (conn)
                    sendSnapshot(conn);
            }
            continue;
        }

        // ------------------------------------------------------------------
        // SPACE 3 (step == 2): Earned 2v1 Alley Fight alongside Pip vs. Watch Scout
        // Player initiates the ambush (no "Watch Scout strikes from hiding"), relaxed 90s turn timer,
        // and the defeated Watch Scout stays visibly downed on the cobbles (zero magic revive!).
        // ------------------------------------------------------------------
        if (inst.step == 2)
        {
            const double elapsed = nowT - inst.phaseAt;
            auto* pip = world_.entity(inst.partnerId);
            auto* scout = world_.entity(inst.guardIds[1]);

            if (inst.subPhase == 10 && elapsed >= 0.9)
            {
                inst.subPhase = 11;
                inst.phaseAt = nowT;
                tutorialSpeak(inst.partnerId,
                              "Wall's solid brick either side — no way round. Two on one and he's green. Say the word.");
                inst.choices = {
                    "Alright — take his flank!",
                };
                inst.hint = "Press 1 (or move west toward Watch Scout) to rush him together with Pip";
                if (conn)
                    sendSnapshot(conn);
            }
            else if (inst.subPhase == 0 || inst.subPhase == 11)
            {
                if (pip)
                {
                    pip->facing = turnToward(pip->facing, scout ? std::atan2(scout->position.y - pip->position.y,
                                                                             scout->position.x - pip->position.x)
                                                                : 3.14159,
                                             real * 3.5);
                }
                if (scout && std::hypot(player->position.x - scout->position.x, player->position.y - scout->position.y) <= 3.1)
                {
                    inst.choices.clear();
                    inst.subPhase = 1;
                    inst.phaseAt = nowT;
                }
            }
            else if (inst.subPhase == 1 && elapsed >= 0.45 && scout)
            {
                // Player initiates the 2v1 ambush alongside Pip (via pip->leaderId = playerId) vs. Watch Scout!
                inst.subPhase = 2;
                inst.phaseAt = nowT;
                inst.choices.clear();
                player->posture = "standing";
                player->hurt = 0.0;
                player->stamina = 100.0;
                player->downedLeft = 0.0;
                player->velocity = {};
                player->path.clear();

                if (std::hypot(player->position.x - scout->position.x, player->position.y - scout->position.y) > 4.2)
                {
                    world_.teleport(playerId, inst.cellId, 41.2, 32.5);
                    if (auto* p = world_.entity(playerId))
                        p->facing = 3.14159;
                }
                if (pip)
                {
                    pip->posture = "standing";
                    pip->hurt = 0.0;
                    pip->stamina = 100.0;
                    pip->downedLeft = 0.0;
                    pip->velocity = {};
                    pip->leaderId = playerId;
                    if (std::hypot(pip->position.x - scout->position.x, pip->position.y - scout->position.y) > 4.5)
                        pip->position = {std::min(player->position.x + 0.8, 43.0), 33.4};
                    pip->facing = std::atan2(scout->position.y - pip->position.y, scout->position.x - pip->position.x);
                }
                scout->posture = "standing";
                scout->hurt = 46.0;
                scout->stamina = 75.0;
                scout->downedLeft = 0.0;
                scout->facing = std::atan2(player->position.y - scout->position.y, player->position.x - scout->position.x);

                tutorialSpeak(inst.partnerId, "Now! Take him before he gets a breath for that whistle!");
                tutorialSpeak(inst.guardIds[1], "Hey — back off! Sump rats!");

                updateMovementModes();
                const auto br = world_.startTutorialBattle(playerId, inst.guardIds[1]);
                if (!br.ok && conn)
                    system(conn, br.message);
                inst.hint = "2v1 Fight · Click Ready, step onto a lit tile, then click Watch Scout to Bite — Pip flanks with you!";
                updateMovementModes();
                if (conn)
                    sendSnapshot(conn);
            }
            else if (inst.subPhase == 2 && elapsed >= 1.2 && !world_.inBattle(playerId))
            {
                const bool won = scout && (scout->downedLeft > 0.0 || scout->hurt >= 80.0) && player->downedLeft <= 0.0;
                if (!won)
                {
                    world_.reviveTutorialEntity(playerId, 100.0);
                    world_.reviveTutorialEntity(inst.partnerId, 100.0);
                    world_.reviveTutorialEntity(inst.guardIds[1], 54.0);
                    if (scout)
                        scout->hurt = 46.0;
                    if (pip)
                        pip->leaderId = playerId;
                    inst.phaseAt = nowT + 3.0; // Safety cooldown so a retry can never tick-spam.
                    tutorialSpeak(inst.partnerId, "Up on your paws — shake it off! Stay on my shoulder and drop him together!");
                    world_.startTutorialBattle(playerId, inst.guardIds[1]);
                    updateMovementModes();
                    if (conn)
                        sendSnapshot(conn);
                }
                else
                {
                    // Victory! Watch Scout stays visibly DOWNED on the cobbles (sideways W, zero red ! / hostile).
                    if (scout)
                    {
                        inst.downedGuards.insert(inst.guardIds[1]);
                        scout->downedLeft = 999.0;
                        scout->state = "downed";
                        scout->posture = "lying";
                        scout->hurt = 100.0;
                        scout->velocity = {};
                        scout->path.clear();
                    }
                    // Release Pip from the player's Party immediately as he splits south so he never triggers a phantom
                    // "Pip joins the fight" message during Space 4's solo escape!
                    parties_.releaseCompanion(inst.partnerId);
                    player->hurt = 0.0;
                    player->downedLeft = 0.0;
                    player->stamina = 100.0;
                    player->posture = "standing";
                    if (pip)
                    {
                        pip->leaderId.clear();
                        pip->hurt = 0.0;
                        pip->downedLeft = 0.0;
                        pip->stamina = 100.0;
                        pip->posture = "standing";
                        pip->facing = std::atan2(player->position.y - pip->position.y,
                                                 player->position.x - pip->position.x);
                    }
                    // Transition smoothly into Space 4: Watch whistle brings reinforcements sweeping the east court &
                    // north-west lane — keeping Space 3 as the single earned fight while Space 4 plays as tense,
                    // cleanly ghostable stealth around the south-west side of the tavern!
                    auto& r1 = world_.addInstanceNpc(inst.guardIds[2], "Watch Constable", inst.cellId,
                                                     {45.5, 23.5}, 0.0, sumpWolfLook(inst.guardIds[2], true));
                    r1.description = "A Ridgemere Watch constable sweeping the east court and back-alley behind you.";
                    r1.pace = 3;
                    r1.visionConeRange = 6.8;
                    r1.visionConeAngle = 0.85;

                    auto& r2 = world_.addInstanceNpc(inst.guardIds[3], "Watch Patrolman", inst.cellId,
                                                     {27.5, 22.5}, 0.0, sumpWolfLook(inst.guardIds[3], true));
                    r2.description = "A broad-shouldered Watch patrolman sweeping the north-west lane.";
                    r2.pace = 3;
                    r2.visionConeRange = 6.8;
                    r2.visionConeAngle = 0.85;

                    inst.patrols.clear();
                    inst.patrols.push_back({
                        inst.guardIds[2],
                        {{51.5, 23.5}, {51.5, 32.5}, {44.5, 32.5}, {51.5, 32.5}}, // Sweeps east court & east cross-street behind you
                        0,
                        3.5,
                    });
                    inst.patrols.push_back({
                        inst.guardIds[3],
                        {{35.5, 23.5}, {27.5, 22.5}}, // Sweeps north-west lane — never camps The Knucklebones front door!
                        0,
                        3.5,
                    });

                    tutorialSpeak(inst.guardIds[2], "Watch whistle! Sweeping the east court and north lane — fan out!");
                    tutorialSpeak(inst.partnerId,
                                  "Shrill whistle from the lanes — two more coming! I'll draw 'em south toward the Wharf. Drop into SNEAK, slip south-west around the tavern, and get inside The Knucklebones — Verrick's waiting!");
                    inst.step = 3;
                    inst.subPhase = 0;
                    inst.phaseAt = nowT;
                    inst.pipFleeing = true;
                    inst.alertGuardId.clear();
                    inst.alertUntil = 0.0;
                    inst.spottedGraceUntil = nowT + 5.0;
                    inst.hint = "Click SNEAK [X] below the map, check LISTEN/SMELL, and slip south-west around the tavern to The Knucklebones door (←)";
                    updateMovementModes();
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            continue;
        }

        // ------------------------------------------------------------------
        // SPACE 4 (step == 3): Watch Whistle, Pip Splits South, Sneak to The Knucklebones Front Door!
        // Physical door at (28.0, 30.5) transitions seamlessly into The Knucklebones / live Ridgemere 3.
        // ------------------------------------------------------------------
        if (inst.step == 3)
        {
            // Pip splits south down (36.5, 38.5) to draw attention away and despawns cleanly out of sight.
            if (inst.pipFleeing)
            {
                if (auto* pip = world_.entity(inst.partnerId))
                {
                    Vec2 splitGoal = pip->position.x > 37.5 ? Vec2{36.5, 32.5} : Vec2{36.5, 38.8};
                    if (stepToward(*pip, splitGoal, 3.8, real) && pip->position.y >= 38.2)
                    {
                        parties_.releaseCompanion(inst.partnerId);
                        world_.removeInstanceNpc(inst.partnerId);
                        inst.pipFleeing = false;
                    }
                }
                else
                {
                    inst.pipFleeing = false;
                }
            }

            // Reached the real physical front door of The Knucklebones at (28.0, 30.5)!
            if (std::hypot(player->position.x - 28.0, player->position.y - 30.5) <= 2.35)
            {
                completed.push_back(playerId);
                continue;
            }

            // Advance the two Watch reinforcements along the east & north lanes at a readable pace (1.30 t/s).
            if (inst.subPhase == 0)
            {
                for (auto& pat : inst.patrols)
                {
                    auto* g = world_.entity(pat.npcId);
                    if (!g || g->downedLeft > 0.0 || pat.waypoints.empty())
                        continue;
                    if (inst.alertGuardId == g->id && nowT < inst.alertUntil)
                    {
                        g->velocity = {};
                        g->facing = turnToward(g->facing,
                                               std::atan2(player->position.y - g->position.y,
                                                          player->position.x - g->position.x),
                                               real * 5.0);
                        continue;
                    }
                    if (pat.pauseLeft > 0.0)
                    {
                        pat.pauseLeft -= real;
                        g->velocity = {};
                        const Vec2 nextPt = pat.waypoints[pat.nextIndex % pat.waypoints.size()];
                        const double baseFace = std::atan2(nextPt.y - g->position.y, nextPt.x - g->position.x);
                        g->facing = turnToward(g->facing, baseFace + std::sin(nowT * 1.1) * 0.25, real * 1.8);
                        continue;
                    }
                    const Vec2 target = pat.waypoints[pat.nextIndex % pat.waypoints.size()];
                    if (stepToward(*g, target, 1.30, real))
                    {
                        pat.nextIndex = (pat.nextIndex + 1) % pat.waypoints.size();
                        pat.pauseLeft = 2.6;
                    }
                }

                // Real stealth detection with a ~1.9s suspicion beat at mid-range so sneaking players can duck around
                // the tavern corner before combat escalates!
                if (nowT >= inst.spottedGraceUntil && !world_.inBattle(playerId))
                {
                    bool anySpotted = false;
                    for (const auto& pat : inst.patrols)
                    {
                        auto* g = world_.entity(pat.npcId);
                        if (!g || g->downedLeft > 0.0)
                            continue;
                        const double d = std::hypot(player->position.x - g->position.x, player->position.y - g->position.y);
                        const bool clearLos = world_.lineOfSight(inst.cellId, g->position, player->position);
                        const bool noisy = player->posture != "crouching" &&
                                           (std::hypot(player->velocity.x, player->velocity.y) > 0.25 || !player->path.empty());
                        const bool spotted = world_.inVisionCone(*g, *player) ||
                                             (clearLos && d <= 2.2) ||
                                             (noisy && clearLos && d <= 3.5);
                        const bool instantCatch = clearLos && d <= 2.2;
                        if (spotted)
                        {
                            anySpotted = true;
                            if (!instantCatch && inst.alertGuardId != g->id)
                            {
                                inst.alertGuardId = g->id;
                                inst.alertUntil = nowT + 1.9;
                                g->velocity = {};
                                g->facing = std::atan2(player->position.y - g->position.y, player->position.x - g->position.x);
                                tutorialSpeak(g->id, "Hold on — who's moving down there?");
                                inst.hint = "Watch sweep spotted movement! Duck around the corner out of sight!";
                                if (conn)
                                    sendSnapshot(conn);
                                break;
                            }
                            if (!instantCatch && nowT < inst.alertUntil)
                                break;

                            inst.alertGuardId.clear();
                            inst.alertUntil = 0.0;
                            inst.subPhase = 1;
                            inst.phaseAt = nowT;
                            inst.lastReply = (pat.npcId == inst.guardIds[2]) ? 2 : 3;
                            g->hurt = 50.0;
                            g->stamina = 75.0;
                            g->velocity = {};
                            if (d > 4.0)
                            {
                                const double ux = (player->position.x - g->position.x) / std::max(0.01, d);
                                const double uy = (player->position.y - g->position.y) / std::max(0.01, d);
                                g->position = {player->position.x - ux * 2.8, player->position.y - uy * 2.8};
                            }
                            tutorialSpeak(g->id, "There! Another Sump runner — stop!");
                            world_.startTutorialBattle(g->id, playerId);
                            inst.hint = "Spotted by the sweep! Fight clear or slip away toward The Knucklebones door!";
                            updateMovementModes();
                            if (conn)
                                sendSnapshot(conn);
                            break;
                        }
                    }
                    if (!anySpotted && !inst.alertGuardId.empty())
                    {
                        auto* ag = world_.entity(inst.alertGuardId);
                        const bool stillVisible = ag && world_.lineOfSight(inst.cellId, ag->position, player->position);
                        if (!stillVisible || nowT >= inst.alertUntil)
                        {
                            if (ag)
                                tutorialSpeak(ag->id, "Hmph. Lost in the rain...");
                            inst.alertGuardId.clear();
                            inst.alertUntil = 0.0;
                            inst.spottedGraceUntil = nowT + 1.0;
                            inst.hint = "Click SNEAK [X] below the map, check LISTEN/SMELL, and slip south-west around the tavern to The Knucklebones door (←)";
                            if (conn)
                                sendSnapshot(conn);
                        }
                    }
                }
            }
            else if (inst.subPhase == 1 && nowT - inst.phaseAt >= 0.8 && !world_.inBattle(playerId))
            {
                const std::string foeId = (inst.lastReply == 3) ? inst.guardIds[3] : inst.guardIds[2];
                auto* foe = world_.entity(foeId);
                const bool foeDown = foe && (foe->downedLeft > 0.0 || foe->hurt >= 85.0);
                if (foeDown)
                {
                    inst.downedGuards.insert(foeId);
                    foe->downedLeft = 999.0;
                    foe->state = "downed";
                    foe->posture = "lying";
                    foe->hurt = 100.0;
                    foe->velocity = {};
                    foe->path.clear();
                }
                else
                {
                    // Player fled, yielded, or went down — never trap them in a 1-HP limping chain-aggro loop!
                    if (player->downedLeft > 0.0 || player->hurt > 35.0)
                    {
                        world_.reviveTutorialEntity(playerId, 75.0);
                        world_.teleport(playerId, inst.cellId, 36.5, 37.5);
                    }
                    if (foe)
                    {
                        // Nudge the guard back onto their sweep lane so the south-west approach stays clear.
                        foe->position = (foeId == inst.guardIds[3]) ? Vec2{27.5, 22.5} : Vec2{45.5, 23.5};
                        foe->velocity = {};
                    }
                }
                if (auto* p = world_.entity(playerId))
                {
                    p->hurt = std::min(p->hurt, 30.0);
                    p->downedLeft = 0.0;
                    p->stamina = 100.0;
                    p->posture = "crouching";
                }
                inst.subPhase = 0;
                inst.alertGuardId.clear();
                inst.alertUntil = 0.0;
                inst.spottedGraceUntil = nowT + 5.0;
                inst.hint = "Click SNEAK [X] below the map, check LISTEN/SMELL, and slip south-west around the tavern to The Knucklebones door (←)";
                updateMovementModes();
                if (conn)
                    sendSnapshot(conn);
            }
            continue;
        }

        // Legacy fallback guard (all 4 Spaces handled cleanly above).
        continue;

        // ------------------------------------------------------------------
        // BEAT 1: Watch chases player down the wide Sump alley -> Pip flanks beside you for a 2v1 alley fight!
        // ------------------------------------------------------------------
        if (inst.step == 1)
        {
            auto* pip = world_.entity(inst.partnerId);
            auto* g1 = world_.entity(inst.guardIds[0]);
            auto* g2 = world_.entity(inst.guardIds[1]);

            if (inst.subPhase == 0)
            {
                // Pip runs down the 2-tile alley to (51.5, 31.2) and waits facing back to cover your flank!
                if (pip)
                {
                    Vec2 pipGoal = pip->position.x < 51.0 ? Vec2{51.5, 24.5} : Vec2{51.5, 31.2};
                    if (stepToward(*pip, pipGoal, 4.6, real) && pip->position.y >= 30.8)
                    {
                        pip->velocity = {};
                        pip->facing = turnToward(pip->facing, std::atan2(player->position.y - pip->position.y,
                                                                         player->position.x - pip->position.x),
                                                 real * 6.0);
                    }
                }

                const double chaseElapsed = nowT - inst.phaseAt;
                if (g1)
                {
                    Vec2 chaseGoal = player->position;
                    // Round the tenement corner cleanly at (51.5, 23.5) -> (51.5, 32.5) if chasing south!
                    if (g1->position.y < 25.0 && player->position.y > 25.5 && g1->position.x < 51.0)
                        chaseGoal = {51.5, 23.8};
                    else if (g1->position.y < 32.0 && player->position.x < 50.0 && player->position.y > 31.0)
                        chaseGoal = {51.5, 32.5};
                    const double d = std::hypot(player->position.x - g1->position.x, player->position.y - g1->position.y);
                    const double playerSpd = std::hypot(player->velocity.x, player->velocity.y);
                    double speed = 3.4;
                    if (chaseElapsed < 2.8)
                        speed = std::clamp(playerSpd + 0.6, 2.6, 5.2);
                    else
                        speed = std::max(5.8, playerSpd + 2.0);
                    // Close cleanly in the middle of the Sump alley (y ~ 29..32) so the fight stays centered!
                    if (player->position.y >= 28.5)
                        speed = std::max(speed, playerSpd + 2.8);
                    if (chaseElapsed < 2.2 && d <= 2.3 && playerSpd > 0.3)
                        speed = std::min(speed, std::max(1.5, playerSpd * 0.85));
                    stepToward(*g1, chaseGoal, speed, real);

                    const bool canCatch = (chaseElapsed >= 2.6 && d <= 2.2) ||
                                          (player->position.y >= 29.0 && d <= 4.0) ||
                                          (player->position.y >= 32.5 && d <= 6.5) ||
                                          (chaseElapsed >= 7.5);
                    if (canCatch)
                    {
                        inst.subPhase = 1;
                        inst.phaseAt = nowT;
                        inst.playerLocked = true;
                        inst.slipSpot = player->position;
                        player->velocity = {};
                        player->path.clear();
                        g1->velocity = {};
                        if (g2)
                            g2->velocity = {};
                        if (const auto* cell = world_.cell(inst.cellId))
                        {
                            // Place Guard 1 cleanly ~1.2 tiles behind player along approach vector (walkable tile).
                            const double adx = g1->position.x - player->position.x;
                            const double ady = g1->position.y - player->position.y;
                            const double ad = std::max(0.01, std::hypot(adx, ady));
                            const Vec2 gCands[] = {
                                {player->position.x + (adx / ad) * 1.2, player->position.y + (ady / ad) * 1.2},
                                {player->position.x, player->position.y - 1.2},
                                {player->position.x - 1.2, player->position.y},
                                {player->position.x + 1.2, player->position.y},
                                {player->position.x, player->position.y + 1.2},
                            };
                            for (const auto& gp : gCands)
                            {
                                if (const auto* t = cell->tile(int(std::floor(gp.x)), int(std::floor(gp.y)));
                                    t && !t->solid)
                                {
                                    g1->position = gp;
                                    break;
                                }
                            }
                            // Bring Pip right up on your flank on an adjacent walkable tile!
                            if (pip)
                            {
                                pip->velocity = {};
                                const Vec2 cands[] = {
                                    {player->position.x + 1.0, player->position.y + 0.6},
                                    {player->position.x - 1.0, player->position.y + 0.6},
                                    {player->position.x, player->position.y + 1.2},
                                    {player->position.x + 1.0, player->position.y - 0.6},
                                };
                                for (const auto& cp : cands)
                                {
                                    if (const auto* t = cell->tile(int(std::floor(cp.x)), int(std::floor(cp.y)));
                                        t && !t->solid)
                                    {
                                        pip->position = cp;
                                        break;
                                    }
                                }
                                pip->facing = std::atan2(g1->position.y - pip->position.y, g1->position.x - pip->position.x);
                            }
                        }
                        g1->facing = std::atan2(player->position.y - g1->position.y, player->position.x - g1->position.x);
                        tutorialSpeak(inst.guardIds[0], "Got you, gutter-rat! Nowhere left to run!");
                        tutorialSpeak(inst.partnerId, "Don't freeze — I've got your flank! Take this one down before his mate gets here!");
                        inst.prompt = "CORNERED · Pip drops beside you — ready to take on the Watch guard together!";
                        inst.hint = "Stepping into the alley fight in a heartbeat...";
                        updateMovementModes();
                        if (conn)
                            sendSnapshot(conn);
                    }
                }
                if (g2)
                {
                    // Guard 2 lags slightly back near the north alley entrance so the first scrap is 2v1!
                    Vec2 hold = {49.5, 23.5};
                    if (g2->position.x < 48.0)
                        stepToward(*g2, hold, 2.5, real);
                    else
                        g2->velocity = {};
                }
            }
            else if (inst.subPhase == 1 && nowT - inst.phaseAt >= 1.5)
            {
                // Launch the real 2v1 alley fight: You & Pip (side 1, via pip->leaderId = playerId) vs winded Watch guard (side 0)!
                inst.subPhase = 2;
                inst.phaseAt = nowT;
                inst.playerLocked = false;
                player->hurt = 0.0;
                player->stamina = 100.0;
                player->downedLeft = 0.0;
                if (pip)
                {
                    pip->hurt = 0.0;
                    pip->stamina = 100.0;
                    pip->downedLeft = 0.0;
                    pip->leaderId = playerId;
                }
                if (g1)
                {
                    g1->hurt = 56.0; // Winded from the chase — a crisp, winnable 2v1 combat lesson!
                    g1->stamina = 75.0;
                    g1->downedLeft = 0.0;
                }
                updateMovementModes();
                const auto br = world_.startTutorialBattle(inst.guardIds[0], playerId);
                if (!br.ok && conn)
                    system(conn, br.message);
                inst.prompt = "FIGHT · You & Pip vs. the Watch guard! Click Ready, close in, and strike the guard — Pip has your flank!";
                inst.hint = "Your turn bar fills automatically; click the guard to strike or Guard to brace.";
                updateMovementModes();
                if (conn)
                    sendSnapshot(conn);
            }
            else if (inst.subPhase == 2 && nowT - inst.phaseAt >= 0.6 && !world_.inBattle(playerId))
            {
                const bool won = g1 && (g1->downedLeft > 0.0 || g1->hurt >= 80.0) && player->downedLeft <= 0.0;
                if (!won)
                {
                    // Safe retry — never kills or soft-locks a new player!
                    world_.reviveTutorialEntity(playerId, 100.0);
                    world_.reviveTutorialEntity(inst.partnerId, 100.0);
                    world_.reviveTutorialEntity(inst.guardIds[0], 44.0);
                    if (g1)
                        g1->hurt = 56.0;
                    if (pip)
                        pip->leaderId = playerId;
                    inst.phaseAt = nowT;
                    tutorialSpeak(inst.partnerId, "Up on your paws — shake it off! Take him with me this time!");
                    world_.startTutorialBattle(inst.guardIds[0], playerId);
                    updateMovementModes();
                    if (conn)
                        sendSnapshot(conn);
                }
                else
                {
                    // Victory! Pip warns of the Watch whistle & bolts west into the alleys; reinforcements sweep in!
                    inst.step = 2;
                    inst.subPhase = 0;
                    inst.phaseAt = nowT;
                    inst.hiddenSeconds = 0.0;
                    inst.playerLocked = false;
                    inst.pipFleeing = true;
                    inst.slipSpot = player->position;
                    inst.spottedGraceUntil = nowT + 9.0;

                    player->hurt = 0.0;
                    player->downedLeft = 0.0;
                    player->stamina = 100.0;
                    if (pip)
                    {
                        pip->leaderId.clear();
                        pip->hurt = 0.0;
                        pip->downedLeft = 0.0;
                        pip->stamina = 100.0;
                    }
                    tutorialSpeak(inst.partnerId,
                                  "Nice hit — his mate just blew a Watch whistle! Split up — duck behind a building and lie low!");

                    // Bring fresh Watch reinforcement down the north alley (6.5s pause for breathing room) + Guard 2 patrolling west!
                    world_.reviveTutorialEntity(inst.guardIds[0], 100.0);
                    if (auto* rg1 = world_.entity(inst.guardIds[0]))
                    {
                        rg1->position = {51.5, 24.5};
                        rg1->facing = 1.5708;
                        rg1->velocity = {};
                    }
                    inst.patrols.clear();
                    inst.patrols.push_back({
                        inst.guardIds[0],
                        {{51.5, 23.5}, {42.5, 23.5}, {51.5, 23.5}, {51.5, 32.5}, {36.5, 32.5}, {51.5, 32.5}},
                        3,
                        6.5,
                    });
                    if (g2)
                    {
                        g2->position = {26.5, 32.5};
                        g2->facing = -1.5708;
                        g2->velocity = {};
                    }
                    inst.patrols.push_back({
                        inst.guardIds[1],
                        {{26.5, 32.5}, {26.5, 20.5}, {15.5, 20.5}, {15.5, 32.5}},
                        1,
                        2.0,
                    });

                    inst.prompt = "HIDE · Run south or west, duck behind a Sump building, and crouch (X or right-click → Senses → Crouch / Sneak). Guards only see in a cone in front of them!";
                    inst.hint = "Their vision cones aren't drawn — keep walls between you and where they're facing.";
                    updateMovementModes();
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            continue;
        }

        // After the 2v1 scrap, Pip bolts west around the tenements and despawns cleanly out of sight.
        if (inst.pipFleeing)
        {
            if (auto* pip = world_.entity(inst.partnerId))
            {
                Vec2 fleeGoal = pip->position.y < 32.2 ? Vec2{51.5, 32.5} : Vec2{27.0, 32.5};
                if (stepToward(*pip, fleeGoal, 5.6, real) && pip->position.x <= 28.0)
                {
                    world_.removeInstanceNpc(inst.partnerId);
                    inst.pipFleeing = false;
                }
            }
            else
            {
                inst.pipFleeing = false;
            }
        }

        // ------------------------------------------------------------------
        // BEATS 2, 3, 4: Patrol Watchmen moving naturally through the real Sump slums
        // ------------------------------------------------------------------
        for (auto& pat : inst.patrols)
        {
            auto* g = world_.entity(pat.npcId);
            if (!g || pat.waypoints.empty())
                continue;
            if (pat.pauseLeft > 0.0)
            {
                pat.pauseLeft -= real;
                g->velocity = {};
                const double sweep = std::sin(nowT * 1.1 + double(pat.nextIndex)) * 0.42;
                const Vec2 nextPt = pat.waypoints[pat.nextIndex % pat.waypoints.size()];
                const double baseFace = std::atan2(nextPt.y - g->position.y, nextPt.x - g->position.x);
                g->facing = turnToward(g->facing, baseFace + sweep, real * 1.8);
                continue;
            }
            const Vec2 target = pat.waypoints[pat.nextIndex % pat.waypoints.size()];
            const double patrolSpeed = (inst.step == 3 && pat.npcId == inst.guardIds[0]) ? 2.1 : 1.65;
            if (stepToward(*g, target, patrolSpeed, real))
            {
                pat.nextIndex = (pat.nextIndex + 1) % pat.waypoints.size();
                pat.pauseLeft = 1.8;
            }
        }

        auto outOfSight = [&] {
            for (const auto& pat : inst.patrols)
            {
                const auto* g = world_.entity(pat.npcId);
                if (!g)
                    continue;
                if (world_.inVisionCone(*g, *player))
                    return false;
            }
            return true;
        };

        // --- BEAT 2: Run away from the grapple, duck behind a Sump building, and crouch ---
        if (inst.step == 2)
        {
            const bool crouched = player->posture == "crouching";
            const bool still = std::hypot(player->velocity.x, player->velocity.y) < 0.25;
            const double movedAway = std::hypot(player->position.x - inst.slipSpot.x, player->position.y - inst.slipSpot.y);
            if (crouched && outOfSight() && movedAway >= 2.2)
            {
                inst.hiddenSeconds += real * (still ? 1.0 : 0.6);
                if (inst.hiddenSeconds >= 1.0)
                {
                    inst.step = 3;
                    inst.phaseAt = nowT;
                    inst.sensesSeconds = 0.0;
                    inst.hideSpot = player->position;
                    // Dynamically anchor Guard 1 just behind cover (~7-10 tiles away) heading straight past the
                    // player's hiding street so Listen IMMEDIATELY shows yellow droplet ripples behind the building
                    // AND Guard 1 walks right across the open lane in view!
                    if (auto* g1 = world_.entity(inst.guardIds[0]))
                    {
                        if (player->position.y >= 29.0)
                        {
                            if (player->position.x < 50.0)
                            {
                                // Player hid along the south street/alleys -> Guard 1 approaches down the east lane
                                // (just behind the stone tenement) and sweeps west straight along y=32.5 right past them
                                // so Listen shows droplets behind cover AND Guard 1 steps into view leaving fresh lavender mist!
                                g1->position = {51.5, 29.0};
                                g1->facing = 1.5708;
                                inst.patrols[0].nextIndex = 3; // (51.5, 32.5) -> (36.5, 32.5) -> (51.5, 32.5)
                            }
                            else
                            {
                                // Player hid in the south-east lane -> Guard 1 approaches behind the tenement from north-west
                                g1->position = {45.5, 23.5};
                                g1->facing = 0.0;
                                inst.patrols[0].nextIndex = 2; // (51.5, 23.5) -> (51.5, 32.5) -> (36.5, 32.5)
                            }
                        }
                        else if (player->position.x < 50.0)
                        {
                            // Player hid along the north back-lane (y < 29) -> Guard 1 approaches up the east lane
                            // (behind the stone tenement) and sweeps west along y=23.5 right past them!
                            g1->position = {51.5, 28.5};
                            g1->facing = -1.5708;
                            inst.patrols[0].nextIndex = 0; // (51.5, 23.5) -> (42.5, 23.5) -> (51.5, 23.5)
                        }
                        else
                        {
                            // Player hid in the north-east lane -> Guard 1 approaches from south-west behind the tenement
                            g1->position = {43.5, 32.5};
                            g1->facing = 0.0;
                            inst.patrols[0].nextIndex = 5; // (51.5, 32.5) -> (51.5, 23.5) -> (42.5, 23.5)
                        }
                        inst.patrols[0].pauseLeft = 0.0;
                    }
                    inst.prompt = "SENSES · Stay hidden and still — click LISTEN (L) and right-click → Senses → Smell to track the guards walking by.";
                    inst.hint = "Yellow droplet ripples spread from their footsteps; lavender mist lingers along their trail.";
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            continue;
        }

        // --- BEAT 3: Use Listen & Smell while hidden and watch the patrol walk by in & out of view ---
        if (inst.step == 3)
        {
            if (inst.usedListen && inst.usedSmell)
            {
                inst.sensesSeconds += real;
                if (inst.sensesSeconds >= 4.2)
                {
                    inst.step = 4;
                    inst.phaseAt = nowT;
                    inst.spottedGraceUntil = nowT + 1.5;
                    inst.prompt = "ESCAPE · Stay crouched, read the patrol with Listen & Smell, and sneak south-west around the tenements toward The Knucklebones street (←)!";
                    inst.hint = "Keep buildings between you and the Watch guards' forward sight.";
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            continue;
        }

        // --- BEAT 4: Sneak the rest of the way out of the Sump back-alleys ---
        if (inst.step == 4)
        {
            // Escaped clear of the tenements onto the open Sump street by The Knucklebones (x <= 24.5)!
            if (player->position.x <= 24.5)
            {
                completed.push_back(playerId);
                continue;
            }
            if (nowT >= inst.spottedGraceUntil)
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
                    if (world_.inVisionCone(*g, *player) ||
                        (noisy && d <= 3.2 && world_.lineOfSight(inst.cellId, g->position, player->position)))
                    {
                        spotter = pat.npcId;
                        break;
                    }
                }
                if (!spotter.empty())
                {
                    ++inst.spottedCount;
                    inst.spottedGraceUntil = nowT + 2.0;
                    tutorialSpeak(spotter, "Hey! Over there — stop!");
                    world_.teleport(playerId, inst.cellId, inst.hideSpot.x, inst.hideSpot.y);
                    if (auto* p = world_.entity(playerId))
                    {
                        p->velocity = {};
                        p->path.clear();
                    }
                    inst.prompt = "SPOTTED · Duck back into shadow! Stay crouched, use Listen & Smell, and stay out of the guards' forward sight.";
                    inst.hint = "Wait for the patrol to pass before crossing open lanes.";
                    if (conn)
                        sendSnapshot(conn);
                }
            }
        }
    }

    for (const auto& pid : completed)
        finishPlayableTutorial(clientOf(pid), pid, false);
}

json::Value Game::tutorialView(const std::string& playerId) const
{
    const auto it = tutorials_.find(playerId);
    if (it == tutorials_.end())
        return json::Value();
    const auto& inst = it->second;
    auto v = json::Value::object();
    v.add("origin", inst.origin);
    v.add("title", inst.title);
    v.add("location", "Ridgemere · The Sump");
    v.add("subtitle", "Behind The Knucklebones");
    v.add("step", std::min(inst.step + 1, inst.totalSteps));
    v.add("total", inst.totalSteps);
    v.add("prompt", inst.prompt);
    v.add("hint", inst.hint);
    v.add("canSkip", true);
    if (inst.playerLocked)
        v.add("locked", true);
    if (!inst.choices.empty())
    {
        auto ch = json::Value::array();
        for (const auto& line : inst.choices)
            ch.push(line);
        v.add("choices", std::move(ch));
    }
    if (inst.step == 3)
    {
        auto ex = json::Value::object();
        ex.add("x", 28.0);
        ex.add("y", 30.5);
        ex.add("label", "THE KNUCKLEBONES DOOR");
        v.add("exit", std::move(ex));
    }
    return v;
}

} // namespace ratw::game
