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
    inst.totalSteps = 5;
    inst.phaseAt = world_.time();
    inst.playerLocked = true; // Briefly locked while Pip wakes you up and bolts from the Watch patrol.
    inst.partnerId = "tut_pip_" + playerId;
    inst.guardIds = {"tut_guard1_" + playerId, "tut_guard2_" + playerId};
    inst.prompt = "THE SUMP · Cold rain beats on the eaves behind The Knucklebones. Pip nudges your shoulder...";
    inst.hint = "Take a moment to get your bearings — Pip wants a word before the runner arrives.";

    world_.removeInstanceCell(inst.cellId);
    const std::string desc =
        "Cold harbour rain hammers the crooked shingle eaves and slick back-alleys of Ridgemere's Sump behind The Knucklebones.";
    // Clone directly from the live Ridgemere 3 Sump slums cell whenever loaded; fall back to the exact Sump slice otherwise.
    // Breeze drifts E -> W (2.95 rad) so Watch patrols' scent carries westward toward a hidden player.
    if (world_.cloneInstanceRegion("w_ridgemere_0_1", inst.cellId, "Ridgemere — The Sump", desc,
                                   SumpOriginX, SumpOriginY, SumpW, SumpH, Weather::Rain, 2.95, 0.45))
    {
        inst.clonedFromRealSump = true;
    }
    else if (!world_.createInstanceCell(inst.cellId, "Ridgemere — The Sump", realSumpSlumsFallback(),
                                        true, Weather::Rain, 2.95, 0.45, desc))
    {
        return false;
    }

    // Place the player on the wide, dead-end-free Sump back-lane right behind The Knucklebones beside Pip.
    world_.teleport(playerId, inst.cellId, 48.5, 23.5);
    if (auto* p = world_.entity(playerId))
    {
        p->facing = 0.0;
        p->turnTarget = 0.0;
        p->hurt = 0.0;
        p->stamina = 100.0;
        p->posture = "standing";
        p->velocity = {};
        p->path.clear();
    }

    auto& pip = world_.addInstanceNpc(inst.partnerId, "Pip", inst.cellId, {50.2, 23.5}, 3.14159,
                                      sumpWolfLook(inst.partnerId, false));
    pip.description = "A wiry Sump street runner with rain-plastered ears and quick paws.";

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

    if (inst.step == 3)
    {
        if (action == "listen")
            inst.usedListen = true;
        if (action == "smell")
            inst.usedSmell = true;

        if (inst.usedListen && !inst.usedSmell)
        {
            inst.prompt = "SENSES · ✓ Listening — watch the yellow droplet ripples from their footsteps! Now right-click → Senses → Smell to catch their trail.";
            inst.hint = "Hold still while hidden to let both senses sharpen.";
        }
        else if (!inst.usedListen && inst.usedSmell)
        {
            inst.prompt = "SENSES · ✓ Scenting their trails! Now click LISTEN (L) while still to hear footsteps around the buildings.";
            inst.hint = "Droplet soundwaves ripple out from wherever a guard steps.";
        }
        else if (inst.usedListen && inst.usedSmell)
        {
            inst.prompt = "SENSES · Watch the patrol walk past — read their footsteps and trails before making your move.";
            inst.hint = "Give it a moment, then slip west out of the Sump!";
        }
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
        inst.prompt = "THE SUMP · Talking with Pip in the rain behind The Knucklebones...";
        inst.hint = "";
    }
    else if (inst.step == 0 && inst.subPhase == 4)
    {
        inst.subPhase = 5;
        inst.prompt = "THE SUMP · Something shifts down the rain-slick lane...";
        inst.hint = "";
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

    // Map the player's exit spot seamlessly into the live Ridgemere Sump when cloned from w_ridgemere_0_1.
    std::string destCell = inst.returnCell;
    Vec2 destPos = inst.returnPos;
    if (!skipped && inst.clonedFromRealSump && world_.cell("w_ridgemere_0_1"))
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
            system(c, "You slipped the Watch and made it clear of the Sump back-alleys! Head back to The Knucklebones in the Sump and report to Verrick Coalwhisker for your first Syndicate mission.");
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

        // ------------------------------------------------------------------
        // BEAT 0: Unhurried lookout dialogue with Pip -> Watch patrol arrives -> Pip leads down the alley
        // ------------------------------------------------------------------
        if (inst.step == 0)
        {
            const double elapsed = nowT - inst.phaseAt;
            auto* pip = world_.entity(inst.partnerId);

            if (inst.subPhase == 0 && elapsed >= 1.1)
            {
                inst.subPhase = 1;
                inst.phaseAt = nowT;
                tutorialSpeak(inst.partnerId, "Hey — did you doze off? You're supposed to be keeping watch!");
                inst.choices = {
                    "I wasn't asleep — just keeping out of the rain.",
                    "Keep your voice down. I heard boots two lanes over.",
                    "How much longer is Verrick's runner supposed to take?",
                };
                inst.prompt = "PIP · Answer Pip while keeping watch behind The Knucklebones.";
                inst.hint = "Click a reply below — your wolf speaks it aloud.";
                if (conn)
                    sendSnapshot(conn);
            }
            else if (inst.subPhase == 2 && elapsed >= 1.1)
            {
                inst.subPhase = 3;
                inst.phaseAt = nowT;
                const char* reply =
                    inst.lastReply == 1
                        ? "Sharp ears — that's why Verrick paired us. Still, don't jump at every puddle in the Sump."
                    : inst.lastReply == 2
                        ? "Couple minutes, tops. Verrick's runner just needs this back court clear to haul the crate into The Knucklebones."
                        : "Tell that to Verrick Coalwhisker if the Watch clips our run. My fur's soaked through too, you know.";
                tutorialSpeak(inst.partnerId, reply);
            }
            else if (inst.subPhase == 3 && elapsed >= 3.2)
            {
                inst.subPhase = 4;
                inst.phaseAt = nowT;
                tutorialSpeak(inst.partnerId,
                              "Stay close to the eaves. If Watch lanterns swing round the corner, we bolt east and south down the two-tile lane — stay on my tail, alright?");
                inst.choices = {
                    "Got it. East and south if lanterns show.",
                    "And what if a guard cuts us off?",
                    "Wait — look down the lane to the west...",
                };
                inst.prompt = "PIP · Reply to Pip before the runner arrives.";
                inst.hint = "Click a reply below.";
                if (conn)
                    sendSnapshot(conn);
            }
            else if (inst.subPhase == 5 && elapsed >= 1.0)
            {
                inst.subPhase = 6;
                inst.phaseAt = nowT;
                const char* reply =
                    inst.lastReply == 1
                        ? "Then you and I rattle his teeth together before we scatter—"
                    : inst.lastReply == 2
                        ? "Huh? Where—"
                        : "Good. Keep your claws loose and—";
                tutorialSpeak(inst.partnerId, reply);
            }
            else if (inst.subPhase == 6 && elapsed >= 1.7)
            {
                inst.subPhase = 7;
                inst.phaseAt = nowT;
                if (pip)
                    pip->facing = 3.14159; // Ears snap west toward approaching Watch lanterns!
                tutorialSpeak(inst.partnerId, "Wait... lanterns! Watch patrol at the corner — run!");
            }
            else if (inst.subPhase == 7 && elapsed >= 1.2)
            {
                inst.subPhase = 8;
                inst.phaseAt = nowT;
                // Spawn two Sump Watch guards stepping in from the west alley (6 tiles back for a fair head start!).
                auto& g1 = world_.addInstanceNpc(inst.guardIds[0], "Sump Watch Guard", inst.cellId, {42.2, 23.5}, 0.0,
                                                 sumpWolfLook(inst.guardIds[0], true));
                g1.description = "A rain-slick Ridgemere Watch guard sweeping the Sump alleys with a hooded lantern.";
                g1.visionConeRange = 7.8;
                g1.visionConeAngle = 0.56;

                auto& g2 = world_.addInstanceNpc(inst.guardIds[1], "Sump Watch Guard", inst.cellId, {41.5, 24.3}, 0.0,
                                                 sumpWolfLook(inst.guardIds[1], true));
                g2.description = "A Ridgemere Watch patrolman backing up the alley sweep.";
                g2.visionConeRange = 7.8;
                g2.visionConeAngle = 0.56;

                tutorialSpeak(inst.guardIds[0], "There! Don't let them slip the alley!");
            }

            // Pip leads east & south right as the Watch arrives — staying in the alley to back you up!
            if (inst.subPhase == 8 && pip)
            {
                Vec2 target = {51.5, 24.5};
                if (pip->position.x >= 51.0)
                    target = {51.5, 31.2};
                stepToward(*pip, target, 4.2, real);
            }

            // Guards stride in from the west while shouting (stopping well behind the player before release).
            if (inst.subPhase == 8)
            {
                if (auto* g1 = world_.entity(inst.guardIds[0]))
                    stepToward(*g1, {43.8, 23.5}, 2.2, real);
                if (auto* g2 = world_.entity(inst.guardIds[1]))
                    stepToward(*g2, {42.8, 24.2}, 2.0, real);
            }

            // Release the player cleanly while Pip is visibly rounding the east-south corner ahead!
            if (inst.subPhase == 8 && elapsed >= 1.2)
            {
                inst.step = 1;
                inst.subPhase = 0;
                inst.phaseAt = nowT;
                inst.playerLocked = false;
                if (player->pace < 5)
                    world_.setPace(playerId, 5);
                inst.prompt = "RUN · Follow Pip east and south down the Sump alley — the Watch is right behind you!";
                inst.hint = "Move with WASD or click ahead along the alley (scroll wheel adjusts pace).";
                updateMovementModes();
                if (conn)
                    sendSnapshot(conn);
            }
            continue;
        }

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
    if (inst.step == 4)
    {
        auto ex = json::Value::object();
        ex.add("x", 23.5);
        ex.add("y", 32.5);
        ex.add("label", "THE KNUCKLEBONES STREET");
        v.add("exit", std::move(ex));
    }
    return v;
}

} // namespace ratw::game
