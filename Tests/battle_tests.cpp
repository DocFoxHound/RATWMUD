// Turn-based fights in arenas (Core/RatwBattle.h; Docs/Design/33-combat.md), in the demo world.
#include "RatwCheckpoint.h"
#include "RatwWire.h"
#include "RatwGifts.h"
#include "RatwItems.h"
#include "RatwStoryFoes.h"
#include "RatwWorld.h"
#include "battle_play.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace ratw;
namespace
{
int checks = 0;
void expect(bool condition, const std::string& message)
{
    ++checks;
    if (!condition)
        throw std::runtime_error(message);
}
// Residents stay where they are (they follow nobody who exists), so nothing walks into a test.
void quiet(World& w)
{
    for (const auto& e : w.entities())
        if (e.second.npc)
            w.entity(e.first)->leaderId = "test-frozen";
}
Entity& wolf(World& w, const std::string& id, double dx = 0)
{
    auto& e = w.addPlayer(id, id);
    const auto* first = w.entity("ada");
    if (first && id != "ada")
    {
        e.cellId = first->cellId;
        e.position = {first->position.x + dx, first->position.y};
    }
    return e;
}
Battle& fight(World& w, const std::string& id)
{
    auto* b = const_cast<Battle*>(w.battleOf(id));
    expect(b, id + " is in a fight");
    return *b;
}
// Lets turns that aren't `id`'s go by (the others wait at once).
void untilTurnOf(World& w, const std::string& id, const std::vector<std::string>& waiters, double limit = 200)
{
    for (double t = 0; t < limit; t += .1)
    {
        const auto* b = w.battleOf(id);
        if (!b || b->over || test::acting(b, id))
            return;
        for (const auto& other : waiters)
            if (test::acting(b, other))
                w.battleAct(other, "wait");
        w.tick(.1);
    }
}
std::pair<int, int> besideOn(World& w, const std::string& id, const std::string& other)
{
    const auto& b = fight(w, id);
    const auto* o = b.fighter(other);
    for (const auto& [x, y] : w.battleReach(id))
        if (test::apart(x, y, o->x, o->y) == 1)
            return {x, y};
    return {-1, -1};
}

void challengeAndTurns()
{
    World w;
    quiet(w);
    auto& ada = wolf(w, "ada");
    auto& bo = wolf(w, "bo", 1.2);
    ada.dexterity = 80;
    bo.dexterity = 40;
    // Between players, an attack is a challenge: nothing happens until it is accepted.
    auto r = w.attack("ada", "bo");
    expect(r.ok && !w.inBattle("ada") && w.challengeTo("bo"), "Attacking a player challenges them: " + r.message);
    r = w.answerChallenge("bo", true);
    test::takeGround(w, "ada");   // (Everyone ready: past the positioning phase, doc 40.)
    expect(r.ok && w.inBattle("ada") && w.inBattle("bo"), "Accepted, it is a fight: " + r.message);
    auto& b = fight(w, "ada");
    expect(b.pvp, "a fight between players");
    const auto* c = w.cell(b.cellId);
    expect(b.w == std::min(c->width, battle::ArenaWidth) && b.h == std::min(c->height, battle::ArenaHeight),
           "The arena is twice the view, cut from the cell: " + std::to_string(b.w) + "x" + std::to_string(b.h));
    // Those who started it act at once: both their bars began full. Turns don't wait on each other (doc 33).
    w.tick(.05);
    expect(test::acting(&b, "ada") && test::acting(&b, "bo"), "Both act at once");
    // In the world they stand frozen.
    const Vec2 lineup = ada.position;
    w.tick(1);
    expect(ada.position.x == lineup.x && ada.position.y == lineup.y, "Frozen in the world while the fight goes on");
    w.move("ada", 1, 0);
    w.tick(.5);
    expect(ada.position.x == lineup.x && ada.position.y == lineup.y, "No walking in a fight");
    // Moving: only as far as her range, once a turn.
    const auto reach = w.battleReach("ada");
    const auto* me = b.fighter("ada");
    const int range = battle::moveRange(effectiveDexterity(ada), ada.hurt);
    expect(!reach.empty(), "She has somewhere to go");
    for (const auto& [x, y] : reach)
        expect(test::apart(x, y, me->x, me->y) <= range, "never past her range");
    const auto to = besideOn(w, "ada", "bo");
    expect(to.first >= 0, "She can get next to Bo");
    const auto from = std::pair<int, int>{me->x, me->y};
    expect(w.battleMove("ada", to.first, to.second).ok, "and does");
    expect(std::pair<int, int>{me->x, me->y} == from && !me->walk.empty(), "She walks there: a move takes time (doc 33)");
    for (int i = 0; i < 40 && !me->walk.empty(); ++i)
        w.tick(.1);
    expect(std::pair<int, int>{me->x, me->y} == to, "and gets there");
    expect(!w.battleMove("ada", me->x, me->y + 1).ok, "One move a turn");
    expect(w.battleAct("bo", "wait").ok && !test::acting(&b, "bo"), "Bo, in his own turn meanwhile, ends it");
    expect(!w.battleAct("bo", "wait").ok, "and can't act again until his bar fills");
    const double stamina = ada.stamina;
    r = w.battleAct("ada", "bite", "bo");
    expect(r.ok, "A bite: " + r.message);
    expect(std::abs(ada.stamina - (stamina - battle::BiteStamina)) < 1e-9, "It costs stamina");
    expect(test::acting(&b, "ada"), "Moved and acted, her turn goes on until its time or she ends it (doc 33)");
    expect(w.battleFace("ada", (me->facing + 4) % 8).ok, "so she can still turn");
    expect(w.battleAct("ada", "wait").ok && !test::acting(&b, "ada"), "and ends it herself");
    // Bo lets his turns run out: each counts as waiting, and after three he is away and skipped at once.
    for (int i = 0; i < 200 && !test::acting(&b, "bo"); ++i)
        w.tick(.1);
    expect(test::acting(&b, "bo"), "Bo's bar fills: his turn");
    for (double t = 0; t < battle::TurnSeconds + .5; t += .5)
        w.tick(.5);
    expect(b.fighter("bo")->timeouts == 1, "Time runs out: it counts as waiting");
    for (int i = 0; i < 800 && !b.fighter("bo")->away; ++i)
    {
        if (test::acting(&b, "ada"))
            w.battleAct("ada", "wait");
        w.tick(.1);
    }
    expect(b.fighter("bo")->away, "Three in a row: away");
    bool lingered = false;
    for (int i = 0; i < 150; ++i)
    {
        if (test::acting(&b, "ada"))
            w.battleAct("ada", "wait");
        w.tick(.1);
        lingered = lingered || (test::acting(&b, "bo") && b.fighter("bo")->turnStarted < w.time() - .2);
    }
    expect(!lingered && b.fighter("bo")->timeouts == 3, "An away player's turns pass at once");
    // Coming back: acting again (any fight command) brings him back.
    expect(w.battleAct("bo", "wait").ok == false && !b.fighter("bo")->away, "Any try brings him back");
}

void downedAndBackToTheWorld()
{
    World w;
    quiet(w);
    auto& ada = wolf(w, "ada");
    auto& bo = wolf(w, "bo", 1.2);
    ada.dexterity = 90;
    ada.strength = 90;
    w.attack("ada", "bo", "death");                  // (To the death: doc 33's Downed and dying.)
    w.answerChallenge("bo", true);
    test::takeGround(w, "ada");   // (Everyone ready: past the positioning phase, doc 40.)
    bo.hurt = 95;
    auto* b = &fight(w, "ada");
    const std::string battleId = b->id;
    bool downed = false;
    for (int i = 0; i < 2000 && !downed; ++i)
    {
        test::playTurn(w, "ada");
        if (w.battleOf("bo") && test::acting(w.battleOf("bo"), "bo"))
            w.battleAct("bo", "wait");
        w.tick(.1);
        downed = bo.downedLeft > 0;
    }
    expect(downed, "Bitten past his last: Bo is Downed");
    expect(bo.downedLeft >= battle::GetUpBite && bo.downedLeft <= battle::GetUpBite + 100 * battle::GetUpOverkillSeconds,
           "down a bite's while, his first downing: " + std::to_string(bo.downedLeft));
    expect(bo.downsSinceRest == 1, "His first downing since a full rest");
    expect(bo.state == "downed" && bo.posture == "lying" && !bo.dead, "lying, not dead");
    b = &fight(w, "ada");
    expect(b->over, "His side has nobody standing: the fight is over");
    expect(b->banner.find("ada's side stands") != std::string::npos, "and says so: " + b->banner);
    const auto tileA = std::pair<int, int>{b->fighter("ada")->x, b->fighter("ada")->y};
    const auto tileB = std::pair<int, int>{b->fighter("bo")->x, b->fighter("bo")->y};
    for (int i = 0; i < 40; ++i)
        w.tick(.1);
    expect(!w.battle(battleId), "After the banner, the arena closes");
    expect(!w.inBattle("ada") && !w.inBattle("bo"), "Everyone is back in the world");
    expect(std::floor(ada.position.x) == tileA.first && std::floor(ada.position.y) == tileA.second,
           "Ada fades in where she stood in the arena");
    expect(std::abs(bo.position.x - (tileB.first + .5)) <= 3.6 && std::abs(bo.position.y - (tileB.second + .5)) <= 3.6,
           "and Bo where he fell (or the nearest open spot)");
    expect(bo.downedLeft > 0, "still Downed, the timer running");
    expect(!w.attack("ada", "bo").ok, "Nobody fights one who is down");
    // Out of a fight he can struggle up, once a day.
    expect(w.struggleUp("bo").ok, "He struggles");
    for (int i = 0; i < 25; ++i)
        w.tick(1);
    expect(bo.downedLeft <= 0 && std::abs(bo.hurt - 85) < 1, "and is up, on his last legs");
    // Down again the same day: he can't struggle up, but nobody dies (doc 38): his time down runs out and he gets up.
    bo.hurt = 100;
    bo.downedLeft = 30;
    bo.state = "downed";
    expect(!w.struggleUp("bo").ok, "Once a day only");
    for (int i = 0; i < 35; ++i)
        w.tick(1);
    expect(!bo.dead && bo.downedLeft <= 0 && bo.posture == "standing" && std::abs(bo.hurt - (100 - battle::GetUpHealth)) < 1,
           "Left untended, he gets up when his time is up, sore, alive");
}

void gettingUpInAFight()
{
    World w;
    quiet(w);
    auto& ada = wolf(w, "ada");
    auto& bo = wolf(w, "bo", 1.2);
    auto& cy = wolf(w, "cy", -1.2);
    ada.dexterity = 90;
    ada.strength = 100;
    w.attack("ada", "bo", "death");
    w.answerChallenge("bo", true);
    test::takeGround(w, "ada");   // (Everyone ready: past the positioning phase, doc 40.)
    auto& b = fight(w, "ada");
    expect(w.joinBattle("cy", b.id, 1).ok, "Cy joins on Bo's side: anyone may join");
    expect(b.fighter("cy")->meter == 0, "A joiner starts with an empty meter");
    expect(b.onEdge(b.fighter("cy")->x, b.fighter("cy")->y), "and comes in at the edge");
    bo.hurt = 95;
    for (int i = 0; i < 3000 && bo.downedLeft <= 0; ++i)
    {
        test::playTurn(w, "ada");
        for (const auto* other : {"bo", "cy"})
            if (w.battleOf(other) && test::acting(w.battleOf(other), other))
                w.battleAct(other, "wait");
        w.tick(.1);
    }
    expect(bo.downedLeft > 0 && !b.over, "Bo is down, Cy still stands: the fight goes on");
    // With his getting-up spent and his time down run out, he gets up in the fight: a player never dies (doc 38).
    bo.downedLeft = 3;
    bo.recoveryUsed = std::floor(w.calendarDays());
    for (int i = 0; i < 100 && bo.downedLeft > 0; ++i)
    {
        for (const auto* other : {"ada", "cy"})
            if (w.battleOf(other) && test::acting(w.battleOf(other), other))
                w.battleAct(other, "wait");
        w.tick(.1);
    }
    expect(!bo.dead && b.fighter("bo")->status == "fighting" && std::abs(bo.hurt - (100 - battle::GetUpHealth)) < 1,
           "Bo gets back up in the fight, alive");
    expect(std::any_of(b.log.begin(), b.log.end(), [](const auto& l) { return l.text.find("gets back up") != std::string::npos; }),
           "and the fight says so");
}

// Doc 38: downings without a full rest keep a wolf down longer; only a bed gives a full rest; time away counts.
void restAndRepeatedDowns()
{
    World w;
    quiet(w);
    auto& ada = wolf(w, "ada");
    auto& bo = wolf(w, "bo", 1.2);
    ada.dexterity = 90;
    ada.strength = 100;
    std::vector<double> downs;
    for (int round = 0; round < 5; ++round)
    {
        bo.hurt = 95;
        bo.recoveryUsed = std::floor(w.calendarDays());   // (No struggling up: each time down is waited out.)
        expect(w.attack("ada", "bo", "death").ok && w.answerChallenge("bo", true).ok, "a fight, round " + std::to_string(round));
        test::takeGround(w, "ada");   // (Everyone ready: past the positioning phase, doc 40.)
        for (int i = 0; i < 3000 && bo.downedLeft <= 0; ++i)
        {
            test::playTurn(w, "ada");
            if (w.battleOf("bo") && test::acting(w.battleOf("bo"), "bo"))
                w.battleAct("bo", "wait");
            w.tick(.1);
        }
        downs.push_back(bo.downedLeft);
        for (int i = 0; i < 4000 && (bo.downedLeft > 0 || w.inBattle("bo") || w.inBattle("ada")); ++i)
            w.tick(1);
        expect(!bo.dead && bo.downedLeft <= 0, "He gets up each time, round " + std::to_string(round));
        for (int i = 0; i < 10; ++i)
            w.tick(1);                                // (The settling after a fight.)
    }
    expect(bo.downsSinceRest == 5, "Five downings without rest: " + std::to_string(bo.downsSinceRest));
    const auto stretch = [&](int n) { return downs[n] / downs[0]; };
    expect(stretch(1) > 1.6 && stretch(2) > 3.2 && stretch(3) > 4.8 && stretch(4) > 6.4,
           "each keeps him down longer: " + std::to_string(downs[0]) + " " + std::to_string(downs[4]));
    expect(downs[4] <= battle::GetUpLongest, "never past half an hour");
    // A partial rest: six hours lying on the ground helps, but resets nothing.
    bo.hurt = 0;
    w.setPosture("bo", "lying");
    for (int i = 0; i < 2; ++i)
        w.tick(1);
    for (int i = 0; i < int(battle::FullRestHours * battle::RestHourSeconds / 30) + 2; ++i)
        w.tick(30);
    expect(bo.restRun >= battle::FullRestHours && bo.bedRun == 0, "Lying on the ground is a partial rest: " + std::to_string(bo.restRun));
    expect(bo.downsSinceRest == 5 && !w.recoveryAvailable(bo), "and resets nothing");
    // A full rest: six hours lying in a bed.
    auto* c = w.cell(bo.cellId);
    c->tile(int(std::floor(bo.position.x)), int(std::floor(bo.position.y)))->glyph = 'b';
    expect(w.inBed(bo), "He lies in a bed");
    for (int i = 0; i < int(battle::FullRestHours * battle::RestHourSeconds / 30) + 2; ++i)
        w.tick(30);
    expect(bo.downsSinceRest == 0 && w.recoveryAvailable(bo) && bo.fullRestDay > 0, "Six hours in a bed: a full rest");
    // Getting up breaks a rest.
    w.setPosture("bo", "standing");
    for (int i = 0; i < 4; ++i)
        w.tick(1);
    expect(bo.restRun == 0 && bo.bedRun == 0, "Standing breaks the rest");
    // Away (logged out): the time counts down a downing, then rests; in a bed only if they left lying in one.
    Entity gone = bo;
    gone.downsSinceRest = 3;
    gone.hurt = 100;
    gone.downedLeft = 600;
    gone.awaySince = w.calendarDays() - 1200 / calendar::SecondsPerDay;
    w.returnFromAway(gone);
    expect(gone.downedLeft <= 0 && std::abs(gone.hurt - (100 - battle::GetUpHealth)) < 1 && gone.awaySince < 0,
           "Away longer than his time down: he is up when he comes back");
    expect(gone.downsSinceRest == 3, "but lying down hurt is no rest");
    gone.awaySince = w.calendarDays() - 5 * battle::RestHourSeconds / calendar::SecondsPerDay;
    gone.awayInBed = false;
    gone.restRun = gone.bedRun = 0;
    w.returnFromAway(gone);
    expect(gone.downsSinceRest == 3 && gone.restRun >= 7, "Away five hours, not in a bed: a partial rest, half again");
    gone.awaySince = w.calendarDays() - 5 * battle::RestHourSeconds / calendar::SecondsPerDay;
    gone.awayInBed = true;
    gone.restRun = gone.bedRun = 0;
    w.returnFromAway(gone);
    expect(gone.downsSinceRest == 0, "Away five hours in a bed: 7.5 hours' rest, a full one");
}

void watchingJoiningFleeing()
{
    World w;
    quiet(w);
    auto& ada = wolf(w, "ada");
    wolf(w, "bo", 1.2);
    auto& cy = wolf(w, "cy", -1.2);
    auto& dee = wolf(w, "dee", 2.4);
    auto& kit = wolf(w, "kit", -2.4);
    kit.age = 9;
    w.attack("ada", "bo");
    w.answerChallenge("bo", true);
    test::takeGround(w, "ada");   // (Everyone ready: past the positioning phase, doc 40.)
    auto& b = fight(w, "ada");
    // Watching: bodiless, and only ever watching after.
    expect(w.observeBattle("cy", b.id).ok && w.watching("cy") == &b, "Cy watches");
    expect(!w.joinBattle("cy", b.id, 0).ok, "Having watched, she can't join");
    expect(w.leaveObserving("cy").ok && !w.watching("cy"), "She stops watching");
    expect(!w.joinBattle("cy", b.id, 0).ok && w.observeBattle("cy", b.id).ok, "and may only come back to watch");
    expect(!cy.dead && !w.inBattle("cy"), "Watching is not fighting");
    expect(!w.joinBattle("kit", b.id, 0).ok, "The young can't join");
    expect(!w.attack("kit", "ada").ok, "nor start one");
    // The arena grows with the fight.
    const int before = b.w;
    expect(w.joinBattle("dee", b.id, 0).ok, "Dee joins Ada's side");
    const auto* c = w.cell(b.cellId);
    expect(b.w == std::min(c->width, before + 1) || b.w == before, "a fighter past two adds room, up to the cell");
    // Fleeing: from the arena's edge, out for good.
    auto* bf = b.fighter("bo");
    bf->x = b.x0 + 1;
    bf->y = b.y0 + b.h / 2;
    for (auto& f : b.fighters)
        if (f.id != "bo" && test::apart(f.x, f.y, bf->x, bf->y) <= 1)
            f.x = b.x0 + b.w - 3;
    untilTurnOf(w, "bo", {"ada", "dee"});
    expect(test::acting(&b, "bo"), "Bo's turn");
    const auto fled = w.battleAct("bo", "flee");
    expect(fled.ok && b.fighter("bo")->status == "fled", "Bo flees from the edge: " + fled.message);
    const auto* bo = w.entity("bo");
    expect(std::abs(bo->position.x - (b.x0 + 1.5)) <= 3.6, "and fades into the world at the edge he fled from");
    expect(!w.joinBattle("bo", b.id, 1).ok, "He can't come back to fight");
    expect(b.over, "His side is empty: the fight is over");
    expect(!w.attack("bo", "dee").ok, "He can't start a new fight with them straight away");
    for (int i = 0; i < 40; ++i)
        w.tick(.1);
    expect(!w.inBattle("ada") && !w.watching("cy"), "The arena closes; watchers go back to the world");
    (void)ada;
    (void)dee;
}

void aTimidResidentRuns()
{
    World w;
    quiet(w);
    auto& ada = wolf(w, "ada");
    // Any resident of the demo world: none of them is a fighter by trade.
    std::string resident;
    for (const auto& [id, e] : w.entities())
        if (e.npc && !e.transient && e.cellId == ada.cellId && e.age >= battle::YoungestFighter)
        {
            resident = id;
            break;
        }
    if (resident.empty())
        return;                                     // (No one to try it on in this world.)
    auto* npc = w.entity(resident);
    npc->leaderId.clear();
    if (w.temperamentOf(*npc).kind != "timid")
        return;
    ada.position = {npc->position.x - 1, npc->position.y};
    const auto r = w.attack("ada", resident);
    test::takeGround(w, "ada");   // (Everyone ready: past the positioning phase, doc 40.)
    expect(r.ok && w.inBattle(resident), "A resident set on is in the fight: " + r.message);
    npc->hurt = 50;
    bool ran = false;
    for (int i = 0; i < 4000 && !ran && w.inBattle("ada"); ++i)
    {
        if (test::acting(w.battleOf("ada"), "ada"))
            w.battleAct("ada", "wait");
        w.tick(.1);
        ran = !w.inBattle(resident);
    }
    expect(ran, "Hurt and timid, it makes for the edge and runs");
}

void downedIsSaved()
{
    Entity e;
    e.id = "p";
    e.name = "P";
    e.hurt = 100;
    e.downedLeft = 321;
    e.recoveryUsed = 4;
    e.mouth = "sword";
    e.gift = "fire";
    e.quickened = true;
    e.mana = 33;
    e.fightingSkill = 61;
    e.downsSinceRest = 3;
    e.restRun = 2.5;
    e.bedRun = 1.5;
    e.fullRestDay = 12.25;
    e.awaySince = 13.5;
    e.awayInBed = true;
    const auto back = wire::readEntity(wire::persistEntity(e, 0));
    expect(back.downsSinceRest == 3 && back.restRun == 2.5 && back.bedRun == 1.5 && back.fullRestDay == 12.25 &&
               back.awaySince == 13.5 && back.awayInBed,
           "and rest: downings since a full rest, the rest run, the last full rest, time away (doc 38)");
    expect(back.downedLeft == 321 && back.recoveryUsed == 4 && back.hurt == 100, "Downed, and the day's getting-up, are saved");
    expect(back.mouth == "sword" && back.gift == "fire" && back.quickened && back.mana == 33 && back.fightingSkill == 61,
           "and the sword in the jaws, the Gift, its mana, and fighting skill");
    e.gift = "sound";
    expect(wire::readEntity(wire::persistEntity(e, 0)).gift == "sound", "Any family of Data/Gifts is kept (doc 43)");
    e.gift = "lightning";
    expect(wire::readEntity(wire::persistEntity(e, 0)).gift.empty(), "and one that isn't, dropped");
}

// The eight families (doc 43): any may be given to a player but the Death Walker's, which is for NPCs only.
void giftFamilies()
{
    std::string problem;
    expect(gifts::load(&problem), "The Gifts catalog loads: " + problem);
    const auto& catalog = gifts::creatorCatalog();
    expect(catalog.array("families").size() == 8 && catalog.object("tiers").has("quickened"), "The creator gets eight families and the tiers");
    for (const auto& f : catalog.array("families"))
        expect(!f.object("gifted").array("abilities").empty() && !f.object("quickened").array("abilities").empty() &&
                   !f.object("gifted").string("best").empty() && !f.object("quickened").string("tell").empty(),
               f.string("id") + ": abilities, best-for and Tell at both tiers");
    World w;
    quiet(w);
    auto& ad = w.addPlayer("player-ad", "Ad");
    for (const auto* family : {"fire", "earth", "water", "wind", "sound", "blinker", "gravity", "seer"})
        expect(w.giveGift("player-ad", family, true).ok && ad.gift == family && ad.quickened, std::string("A player may have ") + family);
    expect(!w.giveGift("player-ad", "death_walker", false).ok && ad.gift == "seer", "but not the Death Walker's");
    expect(!w.giveGift("player-ad", "lightning", false).ok, "nor one there's no such family of");
    expect(w.giveGift("player-ad", "", false).ok && ad.gift.empty() && !ad.quickened && ad.mana == 0, "and it can be taken away");
    auto& npc = w.addPlayer("npc-mourner", "Mourner");
    npc.npc = true;
    expect(w.giveGift("npc-mourner", "death_walker", false).ok, "An NPC may be a Death Walker");
}

// Two players in a fight, by challenge: "player-ad" goes first.
Battle& duel(World& w)
{
    quiet(w);
    auto& ad = w.addPlayer("player-ad", "Ad");
    auto& bo = w.addPlayer("player-bo", "Bo");
    bo.cellId = ad.cellId;
    bo.position = {ad.position.x + 1.2, ad.position.y};
    ad.dexterity = 90;
    bo.dexterity = 40;
    w.attack("player-ad", "player-bo", "death");     // (doc 33's rules: these tests go down and die.)
    w.answerChallenge("player-bo", true);
    test::takeGround(w, "player-ad");   // (Everyone ready: past the positioning phase, doc 40.)
    auto* b = const_cast<Battle*>(w.battleOf("player-ad"));
    expect(b, "a duel");
    w.tick(.05);
    expect(test::acting(b, "player-ad") && test::acting(b, "player-bo"), "Both begin acting at once");
    w.battleAct("player-bo", "wait");               // Bo lets his first turn go: Ad's alone, for the tests.
    return *b;
}

void facingAndTruce()
{
    World w;
    auto& b = duel(w);
    // Turning is free, and only on one's own turn.
    expect(w.battleFace("player-ad", 3).ok && b.fighter("player-ad")->facing == 3, "Ad turns");
    expect(!b.fighter("player-ad")->moved && !b.fighter("player-ad")->acted && test::acting(&b, "player-ad"), "and it costs nothing");
    expect(!w.battleFace("player-bo", 1).ok, "Bo can't turn on Ad's turn");
    expect(!w.battleFace("player-ad", 9).ok, "Facing is one of eight ways");
    // A truce: offered, then agreed by everyone standing, ends it.
    expect(w.offerTruce("player-ad").ok && b.truceBy == "player-ad", "Ad offers a truce");
    expect(!b.over, "It needs Bo's word");
    expect(w.answerTruce("player-bo", false).ok && b.truceBy.empty(), "Bo refuses: it's off");
    expect(!w.offerTruce("player-ad").ok, "One offer a turn (it is her action)");
    w.battleAct("player-ad", "wait");
    untilTurnOf(w, "player-ad", {"player-bo"});
    expect(w.offerTruce("player-ad").ok, "Offered again");
    expect(w.answerTruce("player-bo", true).ok && b.over && b.banner.find("truce") != std::string::npos, "Agreed: the fight ends in a truce");
}

void theSword()
{
    World w;
    auto& b = duel(w);
    auto* ad = w.entity("player-ad");
    auto* bo = w.entity("player-bo");
    expect(!w.holdItem("player-ad", "sword").ok, "No sword to hold");
    expect(w.society().create("player-ad", "sword", 1, "test"), "A sword is made");
    expect(w.society().create("player-bo", "sword", 1, "test"), "and another");
    const auto reachBefore = w.battleReach("player-ad").size();
    expect(w.battleAct("player-ad", "hold").ok && ad->mouth == "sword", "Ad takes it in her jaws");
    expect(!b.fighter("player-ad")->acted && b.fighter("player-ad")->drew, "as part of her move, not her action (doc 37)");
    expect(w.battleReach("player-ad").size() < reachBefore, "a tile off the move, taken before it");
    expect(!w.battleAct("player-ad", "stow").ok, "once a turn");
    w.battleAct("player-ad", "wait");
    untilTurnOf(w, "player-ad", {"player-bo"});
    // Two tiles apart: a sword reaches, a bite doesn't.
    auto* fa = b.fighter("player-ad");
    auto* fb = b.fighter("player-bo");
    fb->x = fa->x + 2;
    fb->y = fa->y;
    expect(w.battleAct("player-ad", "bite", "player-bo").ok == false, "No biting with a sword in the mouth");
    const double stamina = ad->stamina;
    const auto r = w.battleAct("player-ad", "sword", "player-bo");
    const auto& bronze = items::blade("sword")->weapon;
    expect(r.ok && std::abs(ad->stamina - (stamina - bronze.stamina)) < 1e-9, "A sword reaches two tiles: " + r.message);
    expect(b.fighter("player-ad")->weight == bronze.weight && bronze.weight > 0, "and is heavy: the next turn comes later");
    // Bo goes down holding his own: it drops, and stays where it fell after the fight.
    bo->mouth = "sword";
    bo->hurt = 99.5;
    w.battleAct("player-ad", "wait");
    for (int i = 0; i < 400 && bo->downedLeft <= 0; ++i)
    {
        if (test::acting(&b, "player-ad"))
        {
            const auto* f = b.fighter("player-ad");
            const auto* o = b.fighter("player-bo");
            ad->stamina = 100;
            ad->exhausted = false;
            if (test::apart(f->x, f->y, o->x, o->y) <= 2)
                w.battleAct("player-ad", "sword", "player-bo");
            else
                for (const auto& [x, y] : w.battleReach("player-ad"))
                    if (test::apart(x, y, o->x, o->y) <= 2)
                    {
                        w.battleMove("player-ad", x, y);
                        w.battleAct("player-ad", "sword", "player-bo");
                        break;
                    }
            if (test::acting(&b, "player-ad"))
                w.battleAct("player-ad", "wait");
        }
        if (test::acting(&b, "player-bo"))
            w.battleAct("player-bo", "wait");
        w.tick(.1);
    }
    expect(bo->downedLeft > 0 && bo->mouth.empty() && b.drops.size() == 1, "Bo goes down and his sword falls (downed " + std::to_string(bo->downedLeft) +
               ", mouth " + bo->mouth + ", drops " + std::to_string(b.drops.size()) + ", over " + std::to_string(b.over) +
               ", hurt " + std::to_string(bo->hurt) + ", last " + b.log.back().text + ")");
    for (int i = 0; i < 40; ++i)
        w.tick(.1);
    expect(w.groundItems().size() == 1 && w.groundItems()[0].item == "sword", "After the fight it lies on the ground");
    const auto g = w.groundItems()[0];
    ad->position = {g.x + .5, g.y};
    const int before = Society::stock(*w.society().account("player-ad"), "sword");
    expect(w.takeItem("player-ad", g.id).ok && w.groundItems().empty(), "Ad picks it up");
    expect(Society::stock(*w.society().account("player-ad"), "sword") == before + 1, "and has it");
    expect(w.entity("player-ad")->fightingSkill > 50 && w.temperamentOf(*w.entity("player-ad")).skill == w.entity("player-ad")->fightingSkill,
           "Fighting raises her own fighting skill, which is what a fight reads (doc 49)");
}

// The tiers of blades and armour (doc 47): each metal and kit its own numbers, a tier not a quality, the best blade
// taken up, and a swing at its own cost.
void gearTiers()
{
    const auto* bronze = items::blade("sword");
    const auto* iron = items::blade("iron_sword");
    const auto* steel = items::blade("steel_sword");
    expect(bronze && iron && steel && !items::blade("fang_knife") && !items::blade("quilted_vest"),
           "Three blades a fight takes (the catalog's other weapons not yet)");
    expect(bronze->tier == 1 && iron->tier == 2 && steel->tier == 3 && std::string(items::tierName(2)) == "Professional",
           "Basic bronze, Professional iron, Exceptional steel");
    expect(bronze->weapon.damage < iron->weapon.damage && iron->weapon.damage < steel->weapon.damage &&
               steel->weapon.weight < iron->weapon.weight && iron->weapon.weight < bronze->weapon.weight &&
               steel->weapon.stamina <= bronze->weapon.stamina,
           "each cuts harder than the last, and swings lighter");
    for (const auto* blade : {bronze, iron, steel})
        expect(blade->weapon.reach == battle::SwordReach && blade->weapon.type == "cut" && blade->weapon.damage > battle::BiteDamage,
               blade->id + " reaches two tiles and cuts harder than a bite");
    expect(items::blade("iron_sword~fine") && items::blade("iron_sword~fine")->tier == 2, "A fine iron sword is still Professional");
    expect(items::good("sword")->price < items::good("iron_sword")->price && items::good("iron_sword")->price < items::good("steel_sword")->price,
           "Bronze costs less than iron, iron less than steel");
    const auto* rapier = items::blade("rapier");
    expect(rapier && rapier->tier == 3 && rapier->weapon.type == "thrust" && rapier->weapon.hit > 0, "The needle rapier: an Exceptional thrust");
    expect(!items::good("mace") && !items::good("bit_axe"), "No mace or bit-axe any more");
    // The kits: every piece of armour has a tier; a better kit protects more. Since the user's gear rule (doc 49's balance
    // pass, 2026-10-10) the kits take as much off a bite as a cut; a mail neck guard and a chamfron still take more off a cut.
    const auto* vest = items::wearable("quilted_vest");
    const auto* barding = items::wearable("leather_barding");
    const auto* mail = items::wearable("mail_coat");
    expect(vest && barding && mail && vest->tier == 1 && barding->tier == 2 && mail->tier == 3, "Cloth, leather and steel: a tier each");
    expect(vest->protect < barding->protect && barding->protect < mail->protect && vest->vsCut == 0 && mail->vsCut == 0,
           "each protects more, the same against a bite as a cut");
    expect(items::wearable("chamfron") && items::wearable("chamfron")->vsCut > 0 && items::wearable("mail_aventail")->vsCut > 0,
           "mail and a chamfron still turn an edge best");
    for (const auto& piece : items::wearables())
        if (piece.protect > 0)
            expect(piece.tier >= 1 && piece.tier <= 3, piece.id + " has a tier");
    for (const char* piece : {"padded_collar", "quilted_hood", "quilted_leggings"})
        expect(items::wearable(piece) && items::wearable(piece)->tier == 1 && items::wearable(piece)->protect > 0, std::string(piece) + ": cloth, for a whole kit");
    // The best blade one has is taken up; one named, that one.
    World w;
    auto& b = duel(w);
    auto* ad = w.entity("player-ad");
    for (const char* blade : {"sword", "iron_sword", "steel_sword"})
        expect(w.society().create("player-ad", blade, 1, "test"), std::string("Ad has a ") + blade);
    expect(w.holdItem("player-ad", "sword").ok && World::swordHeld(*ad) == "steel_sword" && World::bladeHeld(*ad) == steel,
           "Taking up a sword, she takes the steel one");
    expect(w.stowItem("player-ad").ok && w.holdItem("player-ad", "iron_sword").ok && World::swordHeld(*ad) == "iron_sword",
           "or the iron one, by name");
    w.stowItem("player-ad");
    w.holdItem("player-ad", "steel_sword");
    untilTurnOf(w, "player-ad", {"player-bo"});
    auto* fa = b.fighter("player-ad");
    auto* fb = b.fighter("player-bo");
    fb->x = fa->x + 2;
    fb->y = fa->y;
    const double stamina = ad->stamina;
    expect(w.battleAct("player-ad", "sword", "player-bo").ok && std::abs(ad->stamina - (stamina - steel->weapon.stamina)) < 1e-9 &&
               b.fighter("player-ad")->weight == steel->weapon.weight,
           "A steel swing costs steel's stamina, and sets her next turn back by steel's weight");
    // A rapier lunges and stabs.
    w.society().create("player-ad", "rapier", 1, "test");
    w.battleAct("player-ad", "wait");
    expect(w.stowItem("player-ad").ok && w.holdItem("player-ad", "rapier").ok && World::bladeHeld(*ad) == items::blade("rapier"), "Ad takes up the rapier");
    untilTurnOf(w, "player-ad", {"player-bo"});
    fb->x = fa->x + 2;
    fb->y = fa->y;
    const auto lunge = w.battleAct("player-ad", "sword", "player-bo");
    expect(lunge.ok && (lunge.message.find("stab") != std::string::npos || lunge.message.find("prick") != std::string::npos ||
                        lunge.message.find("lunge") != std::string::npos),
           "and lunges: " + lunge.message);
}

// A spiked collar (doc 47): a bite on the throat costs the biter 4.
void spikedCollar()
{
    World w;
    auto& b = duel(w);
    auto* ad = w.entity("player-ad");
    auto* bo = w.entity("player-bo");
    bo->worn["neck"] = "spiked_collar";
    expect(battle::spikesAt(*bo, "throat") == 4 && battle::spikesAt(*bo, "body") == 0, "Spikes on the throat, none elsewhere");
    bool bitten = false;
    for (int tries = 0; tries < 30 && !bitten && !b.over; ++tries)
    {
        untilTurnOf(w, "player-ad", {"player-bo"});
        auto* fa = b.fighter("player-ad");
        auto* fb = b.fighter("player-bo");
        fb->x = fa->x + 1;
        fb->y = fa->y;
        fa->aim = "throat";
        ad->hurt = 0;
        bo->hurt = 0;
        const auto seen = b.log.size();
        w.battleAct("player-ad", "bite", "player-bo");
        for (std::size_t i = seen; i < b.log.size(); ++i)
            if (b.log[i].text.find("on the throat") != std::string::npos)
                bitten = true;
        if (bitten)
            expect(std::abs(ad->hurt - 4) < 1e-9 && std::any_of(b.log.begin(), b.log.end(), [](const auto& l) { return l.text.find("spikes bite back") != std::string::npos; }),
                   "Ad bites Bo's throat, and the spikes bite back: 4 (" + std::to_string(ad->hurt) + ")");
        if (test::acting(&b, "player-ad"))
            w.battleAct("player-ad", "wait");
    }
    expect(bitten, "Ad bites Bo's throat at last");
}

void theFlame()
{
    World w;
    auto& b = duel(w);
    auto* ad = w.entity("player-ad");
    auto* bo = w.entity("player-bo");
    const auto r0 = w.battleAct("player-ad", "flame", "1,1");
    expect(!r0.ok, "No Gift, no fire");
    expect(w.giveGift("player-ad", "fire", false).ok && ad->mana == battle::manaMax(ad->wisdom, true), "Given the Gift of fire");
    expect(!w.battleAct("player-ad", "flame", "1,1").ok, "A Gifted Fire wolf has no Flamethrower (doc 43)");
    expect(w.giveGift("player-ad", "fire", true).ok && ad->quickened, "Quickened, she has");
    auto* fa = b.fighter("player-ad");
    auto* fb = b.fighter("player-bo");
    fb->x = fa->x + 2;
    fb->y = fa->y;
    const double mana = ad->mana, stamina = ad->stamina;
    const auto r = w.battleAct("player-ad", "flame", std::to_string(fb->x) + "," + std::to_string(fb->y));
    expect(r.ok && fa->casting && b.casts.size() == 1, "She gathers the fire: " + r.message);
    expect(mana - ad->mana == battle::QuickenedFlame.mana && stamina - ad->stamina == battle::QuickenedFlame.stamina, "Mana and breath");
    expect(std::abs(ad->hurt - battle::QuickenedFlame.self) < 1e-9, "and a singed muzzle");
    const auto& tiles = b.casts[0].tiles;
    expect(std::find(tiles.begin(), tiles.end(), std::pair<int, int>{fb->x, fb->y}) != tiles.end(), "The cone takes in Bo's tile");
    expect(test::acting(&b, "player-ad") && !w.battleMove("player-ad", fa->x + 1, fa->y).ok,
           "Casting, her turn goes on (to turn, or talk) but she can't move");
    expect(w.battleAct("player-ad", "wait").ok && !test::acting(&b, "player-ad"), "She ends it");
    // Bo steps aside? He waits: the fire comes.
    for (int i = 0; i < 200 && !b.casts.empty(); ++i)
    {
        if (test::acting(&b, "player-bo"))
            w.battleAct("player-bo", "wait");
        if (test::acting(&b, "player-ad"))
            w.battleAct("player-ad", "wait");
        w.tick(.1);
    }
    expect(b.casts.empty() && !fa->casting, "It goes off");
    expect(bo->hurt > 0 && fb->burning > 0, "Bo is burnt, and burning");
    untilTurnOf(w, "player-bo", {"player-ad"});
    expect(fb->burning == battle::BurnTurns - 1, "His turn begins with the burn");
    expect(w.battleAct("player-bo", "roll").ok && fb->burning == 0, "Rolling puts it out");
}

void crawling()
{
    World w;
    quiet(w);
    auto& ad = w.addPlayer("player-ad", "Ad");
    ad.hurt = 100;
    ad.downedLeft = 600;
    ad.state = "downed";
    ad.posture = "lying";
    const auto from = ad.position;
    for (int i = 0; i < 20; ++i)
    {
        w.move("player-ad", 1, 0);
        w.tick(.1);
    }
    const double went = std::hypot(ad.position.x - from.x, ad.position.y - from.y);
    expect(went > .3 && went <= 1.05, "Downed, a wolf crawls half a tile a second: " + std::to_string(went));
    expect(ad.posture == "lying" && ad.downedLeft > 0, "lying still");
}

// Pace in a fight (doc 33): the wheel's pace sets how far a turn's move goes; running costs stamina a tile; stamina
// comes back a little each turn, by strength; an exhausted wolf walks.
void paceAndStamina()
{
    World w;
    auto& b = duel(w);
    auto* fa = b.fighter("player-ad");
    auto* ad = w.entity("player-ad");
    const auto farthest = [&] {
        int far = 0;
        for (const auto& [x, y] : w.battleReach("player-ad"))
            far = std::max(far, test::apart(x, y, fa->x, fa->y));
        return far;
    };
    ad->stamina = 100;
    w.setPace("player-ad", 0);
    const int walking = farthest();
    w.setPace("player-ad", 10);
    const int sprinting = farthest();
    expect(walking >= 1 && sprinting >= walking * 2, "A sprint goes far further than a walk: " + std::to_string(walking) + " v " +
           std::to_string(sprinting));
    ad->stamina = 5;
    expect(farthest() < sprinting && farthest() >= walking, "Short of breath, only as far as it pays for (a walk is free)");
    ad->stamina = 100;
    std::pair<int, int> to{fa->x, fa->y};
    for (const auto& t : w.battleReach("player-ad"))
        if (test::apart(t.first, t.second, fa->x, fa->y) > test::apart(to.first, to.second, fa->x, fa->y))
            to = t;
    expect(w.battleMove("player-ad", to.first, to.second).ok, "She sprints");
    const double spent = 100 - ad->stamina, tiles = double(fa->walk.size());
    expect(std::abs(spent - tiles * battle::tileStamina(10)) < 1e-9 && spent > 0,
           "and it costs her breath, by the tile: " + std::to_string(spent));
    for (int i = 0; i < 60 && !fa->walk.empty(); ++i)
        w.tick(.1);
    expect(fa->x == to.first && fa->y == to.second, "She gets there");
    // Exhausted, she walks.
    ad->exhausted = true;
    w.battleAct("player-ad", "wait");
    expect(battle::staminaPerTurn(0, 80) > battle::staminaPerTurn(0, 20) && battle::staminaPerTurn(60, 50) < battle::staminaPerTurn(0, 50),
           "Stamina back a turn: more for the strong, less for the hurt");
    expect(battle::moveRange(50, 0, 0) < battle::moveRange(50, 0, 5) && battle::moveRange(50, 0, 5) < battle::moveRange(50, 0, 10),
           "Range by pace");
}

// Resting a turn (doc 33): no move, twice the stamina back at the next; and the combat injuries (doc 38): a hard bite
// bleeds, a very hard blow staggers.
void restAndCombatInjuries()
{
    World w;
    auto& b = duel(w);
    auto* fa = b.fighter("player-ad");
    auto* fb = b.fighter("player-bo");
    auto* ad = w.entity("player-ad");
    ad->stamina = 30;
    expect(w.battleAct("player-ad", "rest").ok && fa->resting && fa->moved && fa->acted, "Ad rests: no move and no action this turn");
    expect(!w.battleMove("player-ad", fa->x + 1, fa->y).ok, "she can't move after resting");
    expect(!w.battleAct("player-ad", "bite", "player-bo").ok, "nor bite");
    expect(test::acting(&b, "player-ad") && w.battleFace("player-ad", (fa->facing + 1) % 8).ok,
           "but her turn goes on: she can turn, and write, till its time or End turn");
    w.battleAct("player-ad", "wait");
    for (int i = 0; i < 600 && !fa->acting; ++i)
    {
        if (fb->acting)
            w.battleAct("player-bo", "wait");
        w.tick(.1);
    }
    expect(fa->acting && !fa->resting, "Her next turn comes");
    expect(std::abs(ad->stamina - (30 + 2 * battle::staminaPerTurn(ad->hurt, ad->strength))) < 1e-6,
           "with twice the stamina back: " + std::to_string(ad->stamina));
    expect(!w.battleMove("player-ad", fa->x + 99, fa->y).ok && !fa->moved, "a new turn: her move is hers again");
    w.battleAct("player-ad", "wait");
    for (int i = 0; i < 600 && !fa->acting; ++i)
    {
        if (fb->acting)
            w.battleAct("player-bo", "wait");
        w.tick(.1);
    }
    const double before = ad->stamina;
    w.battleAct("player-ad", "wait");
    for (int i = 0; i < 600 && !fa->acting; ++i)
    {
        if (fb->acting)
            w.battleAct("player-bo", "wait");
        w.tick(.1);
    }
    expect(std::abs(ad->stamina - std::min(100.0, before + battle::staminaPerTurn(ad->hurt, ad->strength))) < 1e-6,
           "Not resting again: the usual back (rest is chosen each turn)");
    // A hard bite bleeds; a very hard blow staggers.
    auto* bo = w.entity("player-bo");
    const double hurt0 = bo->hurt;
    fb->meter = 50;
    w.hurtFighter(b, *fb, 26, battle::DownedBite, "player-ad", true);
    expect(fb->bleeding == battle::BleedTurns, "A bite of 26: Bo bleeds");
    expect(fb->staggered == 2 && fb->meter == 50 - battle::StaggerSetback, "and staggers: his bar set back");
    w.battleAct("player-ad", "wait");
    for (int i = 0; i < 600 && !fb->acting; ++i)
    {
        if (fa->acting)
            w.battleAct("player-ad", "wait");
        w.tick(.1);
    }
    expect(std::abs(bo->hurt - (hurt0 + 26 + battle::BleedDamage)) < 1e-6 && fb->bleeding == battle::BleedTurns - 1 && fb->staggered == 0,
           "At his turn he bleeds, and is no longer staggered: " + std::to_string(bo->hurt));
    w.hurtFighter(b, *fb, 10, battle::DownedBite, "player-ad", true);
    expect(fb->bleeding == battle::BleedTurns - 1, "A light bite doesn't start it again");
}

// A turn's three parts (doc 33): move, action and facing. With all three used the turn ends by itself, a moment
// after the last; turning again puts it off. Faced first, the walk keeps that facing.
void threePartTurns()
{
    World w;
    auto& b = duel(w);
    auto* fa = b.fighter("player-ad");
    w.entity("player-ad")->pace = 5;
    const int chosen = (fa->facing + 3) % 8;
    expect(w.battleFace("player-ad", chosen).ok && fa->faced, "Ad faces first: one part");
    std::pair<int, int> to{fa->x, fa->y};
    for (const auto& t : w.battleReach("player-ad"))
        if (test::apart(t.first, t.second, fa->x, fa->y) > test::apart(to.first, to.second, fa->x, fa->y))
            to = t;
    expect(w.battleMove("player-ad", to.first, to.second).ok, "then moves: two");
    for (int i = 0; i < 60 && !fa->walk.empty(); ++i)
        w.tick(.1);
    expect(fa->facing == chosen, "She walked there still facing the way she chose");
    expect(test::acting(&b, "player-ad"), "Two parts: her turn goes on");
    expect(w.battleAct("player-ad", "rest").ok == false, "(no rest once she has moved)");
    // Her action: offering a truce.
    expect(w.battleAct("player-ad", "truce").ok && fa->acted, "an action: three");
    w.tick(.5);
    expect(test::acting(&b, "player-ad"), "a moment to settle her facing");
    expect(w.battleFace("player-ad", (chosen + 1) % 8).ok, "she turns again");
    w.tick(1.2);
    expect(test::acting(&b, "player-ad"), "which puts the end off");
    for (int i = 0; i < 10 && fa->acting; ++i)
        w.tick(.1);
    expect(!fa->acting, "then all three used, her turn ends by itself");
}

void barsFillInRealTime()
{
    World w;
    auto& b = duel(w);
    auto* fa = b.fighter("player-ad");
    auto* fb = b.fighter("player-bo");
    // Ad is acting; Bo let his turn go, and his bar is filling from its head start.
    expect(fa->acting && !fb->acting && fb->meter == 40, "Ad acts; Bo's bar fills again from 40");
    const auto reach = w.battleReach("player-ad");
    const auto [tx, ty] = reach.back();
    w.battleMove("player-ad", tx, ty);
    const double bo0 = fb->meter;
    w.tick(1);
    const double boPerSecond = battle::meterGain(effectiveDexterity(*w.entity("player-bo"))) * battle::MeterPerSecond;
    expect(std::abs(fb->meter - bo0 - boPerSecond) < 1, "Bo's bar fills in real time while Ad acts");
    for (int i = 0; i < 60 && !fa->walk.empty(); ++i)
        w.tick(.1);
    expect(fa->x == tx && fa->y == ty, "She walks where she was going");
    const int walked = fa->facing;
    expect(w.battleFace("player-ad", (walked + 2) % 8).ok && fa->facing == (walked + 2) % 8,
           "She faced the way she walked; turning by hand after it stands (doc 33)");
    expect(w.battleAct("player-ad", "wait").ok && fa->meter == 20 && !fa->acting,
           "Ending early: her bar starts again at once (a head start for not acting)");
    // The moment Bo's bar is full he acts, whoever else is acting.
    for (int i = 0; i < 400 && !fb->acting; ++i)
        w.tick(.1);
    expect(fb->acting, "Bo's bar full: his turn, at once");
    for (int i = 0; i < int(battle::TurnSeconds * 10) + 5; ++i)
        w.tick(.1);
    expect(!fb->acting && fb->timeouts == 1, "A turn lasts its fifteen seconds");
}

void dodgingTheFire()
{
    // The fire's countdown is in seconds, for everyone to see; a wolf whose bar fills in time steps out of it.
    World w;
    auto& b = duel(w);
    auto* ad = w.entity("player-ad");
    w.giveGift("player-ad", "fire", true);
    auto* fa = b.fighter("player-ad");
    auto* fb = b.fighter("player-bo");
    w.entity("player-bo")->dexterity = 100;             // A quick wolf.
    fb->x = fa->x + 2;
    fb->y = fa->y;
    fb->meter = 95;                                       // About to act.
    const auto r = w.battleAct("player-ad", "flame", std::to_string(fb->x) + "," + std::to_string(fb->y));
    expect(r.ok && b.casts.size() == 1, "Ad gathers fire at Bo: " + r.message);
    const double wait = b.casts[0].firesAt - b.casts[0].castAt;
    expect(std::abs(wait - battle::QuickenedFlame.charge / (1 + ad->wisdom / 200)) < 1e-9 && wait > 2 && wait < 3,
           "It goes off in about two and a half seconds: " + std::to_string(wait));
    for (int i = 0; i < 20 && !fb->acting; ++i)
        w.tick(.1);
    expect(fb->acting, "Bo's bar fills first");
    const auto& cone = b.casts[0].tiles;
    std::pair<int, int> out{-1, -1};
    for (const auto& [x, y] : w.battleReach("player-bo"))
        if (std::find(cone.begin(), cone.end(), std::pair<int, int>{x, y}) == cone.end())
            out = {x, y};
    expect(out.first >= 0 && w.battleMove("player-bo", out.first, out.second).ok, "He steps out of the cone");
    const double hurt = w.entity("player-bo")->hurt;
    for (int i = 0; i < 50 && !b.casts.empty(); ++i)
        w.tick(.1);
    expect(b.casts.empty() && w.entity("player-bo")->hurt == hurt && fb->burning == 0, "The fire goes off where he was: he is untouched");
}

void smiths()
{
    // Greyfen's smith, Brann, and the demo's, Ash: they sell dull bronze swords (and Brann a little cheap ironwork,
    // Docs/Design/39), never meals.
    World town;
    expect(town.loadWorldFile(RATW_SOURCE_DIR "/Data/Worlds/Greyfen/world.ratw").ok, "Greyfen loads");
    auto& soc = town.society();
    expect(soc.merchant("brann") && soc.smith("brann") && !soc.smith("wren"), "Brann is a smith; Wren is not");
    const auto iron = soc.wares("brann");
    expect(iron.front() == "sword" && std::find(iron.begin(), iron.end(), "meal") == iron.end(), "a smith deals in swords");
    expect(Society::stock(*soc.account(soc.tillOf("brann")), "sword") == Society::SmithSwords, "and has a few on hand (in its till)");
    expect(std::string(Society::itemName("sword")) == "Dull bronze sword", "a dull bronze sword");
    auto& ada = town.addPlayer("player-ada", "Ada");
    const auto* brann = town.entity("brann");
    ada.cellId = brann->cellId;
    ada.position = {brann->position.x + 1, brann->position.y};
    soc.create("player-ada", "herbs", 1, "test");
    town.society().shift("treasury", "player-ada", "", 0, 100, "test: a purse for a sword");
    expect(!soc.quote("player-ada", "brann", "herbs", 1, false).ok, "Brann won't buy herbs");
    const auto bought = soc.trade("player-ada", "brann", "sword", 1, true);
    expect(bought.ok && Society::stock(*soc.account("player-ada"), "sword") == 1, "Ada buys a sword: " + bought.message);
    // Herbs, a meal and a sword: three kinds of goods, and the save still holds.
    soc.create("player-ada", "meal", 1, "test");
    const auto saved = town.save();
    {
        // And through the checkpoint document (where a purse once held at most two kinds of goods).
        checkpoint::ServerState server;
        PersistedWorld back;
        std::string problem;
        const auto doc = checkpoint::encode(saved, server, {}, 0);
        expect(checkpoint::decode(doc, back, server, problem), "The checkpoint reads back: " + problem);
    }
    World again;
    expect(again.loadWorldFile(RATW_SOURCE_DIR "/Data/Worlds/Greyfen/world.ratw").ok, "Greyfen loads again");
    expect(again.restore(saved).ok, "A purse with herbs, a meal and a sword is saved and restored");
    expect(Society::stock(*again.society().account("player-ada"), "sword") == 1, "the sword with it");
    World demo;
    expect(demo.society().smith("npc_smith") && Society::stock(*demo.society().account("npc_smith"), "sword") > 0,
           "In the demo world, Ash keeps a forge too");
}

// From the playtest of October 4 (doc 33, "Playtest fixes").
void playtestFixes()
{
    World w;
    quiet(w);
    auto& ada = wolf(w, "ada");
    std::string resident;
    for (const auto& [id, e] : w.entities())
        if (e.npc && !e.transient && e.cellId == ada.cellId && e.age >= battle::YoungestFighter)
        {
            resident = id;
            break;
        }
    expect(!resident.empty(), "a resident to try it on");
    auto* npc = w.entity(resident);
    npc->leaderId.clear();
    ada.position = {npc->position.x - 1, npc->position.y};
    auto r = w.attack("ada", resident);
    expect(r.ok, "Ada goes for them: " + r.message);
    test::takeGround(w, "ada");   // (Everyone ready: past the positioning phase, doc 40.)
    auto& b = fight(w, "ada");
    // The one who starts it strikes first: those set on wait out her first turn, however long she takes.
    for (int i = 0; i < 60; ++i)
        w.tick(.1);
    expect(test::acting(&b, "ada") && ada.hurt == 0, "Six seconds in, nobody has struck at her before her first turn");
    expect(b.opening == "ada", "She has the opening");
    expect(w.battleAct("ada", "wait").ok && b.opening.empty(), "Her first turn done, the opening is gone");
    // The flee message says which way out.
    for (int i = 0; i < 400 && !test::acting(&b, "ada"); ++i)
        w.tick(.1);
    if (test::acting(&b, "ada") && !b.onEdge(b.fighter("ada")->x, b.fighter("ada")->y))
    {
        r = w.battleAct("ada", "flee");
        expect(!r.ok && r.message.find("tiles to the") != std::string::npos, "Not at the edge: told how far, and which way: " + r.message);
    }
    // Gone and back: her turns are hers again, not skipped as away.
    w.linger("ada");
    expect(b.fighter("ada")->away, "Gone from the world, she is away");
    w.stopLingering("ada");
    expect(!b.fighter("ada")->away && !ada.lingering, "Back again, she is not");
    // An away player says they're back.
    b.fighter("ada")->away = true;
    r = w.battleAct("ada", "back");
    expect(r.ok && !b.fighter("ada")->away, "\"I'm back\" brings an away player back: " + r.message);
    // Injury slows a wolf in the world too: the speed above a walk, and badly hurt, the walk itself.
    Entity well;
    well.pace = 10;
    well.stamina = 100;
    Entity hurt = well;
    hurt.hurt = 50;
    Entity limping = well;
    limping.hurt = 80;
    expect(paceSpeed(hurt) < paceSpeed(well) - 1, "Hurt, a wolf runs slower");
    well.pace = hurt.pace = limping.pace = 0;
    expect(paceSpeed(hurt) == paceSpeed(well) && paceSpeed(limping) < paceSpeed(well), "Limping, it walks slower too");
}

// A duel on terms (doc 37): first blood, until one yields, or to the death; yielding at any time; a fight left.
// Doc 85, Phase 8: the events a live world story may listen for (World::setWatchedEvents): a wolf downed, an item knocked
// loose, picked up, a wolf back on their feet. Written only while watched; the same fight unwatched writes none of them.
void storyWatchedFightEvents()
{
    for (const bool watched : {false, true})
    {
        World w;
        std::vector<WorldEvent> seen;
        w.setEventWatcher([&](const WorldEvent& e) { seen.push_back(e); });
        if (watched)
            w.setWatchedEvents({"wolf downed", "wolf revived", "item dropped", "item picked up"});
        auto& b = duel(w);
        auto* ad = w.entity("player-ad");
        auto* bo = w.entity("player-bo");
        expect(w.society().create("player-bo", "sword", 1, "test"), "Bo's sword");
        bo->mouth = "sword";
        bo->hurt = 99.5;
        for (int i = 0; i < 4000 && bo->downedLeft <= 0; ++i)
        {
            ad->hurt = 0;
            ad->stamina = 100;
            ad->exhausted = false;
            test::playTurn(w, "player-ad");
            if (test::acting(&b, "player-bo"))
                w.battleAct("player-bo", "wait");
            w.tick(.1);
        }
        expect(bo->downedLeft > 0, "Bo goes down");
        const auto of = [&](const std::string& kind) {
            return std::count_if(seen.begin(), seen.end(), [&](const WorldEvent& e) { return e.kind == kind; });
        };
        if (watched)
        {
            const auto down = std::find_if(seen.begin(), seen.end(), [](const WorldEvent& e) { return e.kind == "wolf downed"; });
            expect(down != seen.end() && down->actor == "player-bo" && down->target == "player-ad" && down->detail == b.id && down->x >= 0,
                   "wolf downed: Bo, by Ad, in the fight, where he fell");
            const auto drop = std::find_if(seen.begin(), seen.end(), [](const WorldEvent& e) { return e.kind == "item dropped"; });
            expect(drop != seen.end() && drop->actor == "player-bo" && drop->item == "sword" && drop->quantity == 1,
                   "item dropped: Bo's sword, knocked loose");
        }
        for (int i = 0; i < 400 && w.groundItems().empty(); ++i)
        {
            ad->hurt = 0;
            test::playTurn(w, "player-ad");
            w.tick(.25);
        }
        expect(w.groundItems().size() == 1, "the sword lies on the ground after the fight");
        const auto g = w.groundItems()[0];
        ad->cellId = g.cellId;
        ad->position = {g.x + .5, g.y};
        expect(w.takeItem("player-ad", g.id).ok, "Ad picks it up");
        for (int i = 0; i < 4000 && bo->downedLeft > 0; ++i)
            w.tick(.25);
        expect(bo->downedLeft <= 0, "Bo gets up in time");
        if (watched)
        {
            const auto up = std::find_if(seen.begin(), seen.end(), [](const WorldEvent& e) { return e.kind == "item picked up"; });
            expect(up != seen.end() && up->actor == "player-ad" && up->item == "sword" && up->quantity == 1 && up->cell == g.cellId,
                   "item picked up: Ad, the sword, where it lay");
            const auto back = std::find_if(seen.begin(), seen.end(), [](const WorldEvent& e) { return e.kind == "wolf revived"; });
            expect(back != seen.end() && back->actor == "player-bo", "wolf revived: Bo, on his own");
            expect(of("wolf downed") == 1 && of("wolf revived") == 1 && of("item picked up") == 1, "each once");
        }
        else
            expect(of("wolf downed") + of("wolf revived") + of("item dropped") + of("item picked up") == 0 && of("downed") == 1,
                   "unwatched: none of them (the fight's own downed, as ever)");
    }
}

Battle& duelOn(World& w, const std::string& terms)
{
    quiet(w);
    auto& ad = w.addPlayer("player-ad", "Ad");
    auto& bo = w.addPlayer("player-bo", "Bo");
    bo.cellId = ad.cellId;
    bo.position = {ad.position.x + 1.2, ad.position.y};
    expect(w.attack("player-ad", "player-bo", terms).ok && w.challengeTo("player-bo")->terms == (terms.empty() ? "yield" : terms),
           "a challenge on its terms");
    w.answerChallenge("player-bo", true);
    test::takeGround(w, "player-ad");   // (Everyone ready: past the positioning phase, doc 40.)
    auto* b = const_cast<Battle*>(w.battleOf("player-ad"));
    expect(b && b->terms == (terms.empty() ? "yield" : terms), "a duel on them");
    w.tick(.05);
    return *b;
}

void dueTerms()
{
    {
        // Until one yields (the default): a blow that would down Bo has him yield instead, on his feet, not bleeding.
        World w;
        auto& b = duelOn(w, "");
        auto* bo = w.entity("player-bo");
        bo->hurt = 99.5;
        w.hurtFighter(b, *b.fighter("player-bo"), 12, battle::DownedBite, "player-ad", true);
        expect(b.fighter("player-bo")->status == "yielded" && bo->downedLeft <= 0 && bo->hurt < 100, "Bo yields instead of going down");
        expect(b.over && b.banner.find("Bo yields") == 0, "and the fight is over: " + b.banner);
    }
    {
        // First blood: the first wound ends it.
        World w;
        auto& b = duelOn(w, "blood");
        w.hurtFighter(b, *b.fighter("player-bo"), 6, battle::DownedBite, "player-ad", true);
        expect(b.fighter("player-bo")->status == "yielded" && b.over && b.banner.find("First blood") == 0, "First blood: " + b.banner);
    }
    {
        // To the death: doc 33's rules.
        World w;
        auto& b = duelOn(w, "death");
        w.entity("player-bo")->hurt = 95;
        w.hurtFighter(b, *b.fighter("player-bo"), 12, battle::DownedBite, "player-ad", true);
        expect(b.fighter("player-bo")->status == "downed" && w.entity("player-bo")->downedLeft > 0, "To the death, Bo goes down and bleeds");
    }
    {
        // Yielding at any time: offered, then accepted or refused by a player on the other side; silence is a no.
        World w;
        auto& b = duelOn(w, "death");
        auto r = w.battleAct("player-bo", "yield");
        expect(r.ok && b.yieldBy == "player-bo", "Bo offers to yield, his turn or not: " + r.message);
        expect(!w.answerYield("player-bo", true).ok, "it isn't his to answer");
        expect(w.answerYield("player-ad", false).ok && b.yieldBy.empty() && !b.over, "Ad presses on");
        w.battleAct("player-bo", "yield");
        for (int i = 0; i < int(battle::YieldSeconds * 10) + 5; ++i)
            w.tick(.1);
        expect(b.yieldBy.empty() && !b.over, "unanswered, the offer lapses");
        w.battleAct("player-bo", "yield");
        expect(w.answerYield("player-ad", true).ok && b.over && b.fighter("player-bo")->status == "yielded", "Ad spares him: " + b.banner);
    }
    {
        // Every player in it away, and no NPC to fight on: the fight lapses after a while.
        World w;
        auto& b = duelOn(w, "");
        b.fighter("player-ad")->away = b.fighter("player-bo")->away = true;
        for (int i = 0; i < int(battle::LapseSeconds * 10) + 20 && !b.over; ++i)
            w.tick(.1);
        expect(b.over && b.truced, "it lapses: " + b.banner);
    }
}

// A spar (doc 53, 5): ends at yield; nothing bleeds or burns; a blade strikes blunted; a hard blow leaves a minor bruise
// at worst and never a lasting mark; it can't be joined, only watched.
void sparring()
{
    {
        World w;
        auto& b = duelOn(w, "spar");
        auto* bo = w.entity("player-bo");
        auto& fb = *b.fighter("player-bo");
        // Forty hard blows' worth of injury rolls: one minor bruise at most, nothing lasting.
        for (int k = 0; k < 40; ++k)
        {
            b.seq = std::uint64_t(k);
            w.injureOnBlow(b, fb, 40, battle::DownedBite, "player-ad");
        }
        int lasting = 0, acute = 0;
        bool minor = true;
        for (const auto& i : bo->injuries)
            if (i.kind == "lasting")
                ++lasting;
            else
            {
                ++acute;
                minor = minor && i.type == "bruised_ribs" && i.severity == 1;
            }
        expect(lasting == 0 && acute == 1 && minor, "40-damage blows in a spar: one minor bruise, nothing lasting (" + std::to_string(acute) + " acute, " +
                                                        std::to_string(lasting) + " lasting)");
        // The same rolls in a duel until one yields leave a lasting mark.
        World y;
        auto& d = duelOn(y, "");
        for (int k = 0; k < 40; ++k)
        {
            d.seq = std::uint64_t(k);
            y.injureOnBlow(d, *d.fighter("player-bo"), 40, battle::DownedBite, "player-ad");
        }
        bool marked = false;
        for (const auto& i : y.entity("player-bo")->injuries)
            marked = marked || i.kind == "lasting";
        expect(marked, "(where a duel would leave a lasting mark)");
        // No bleeding from a hard bite; a blade's blow halved.
        w.hurtFighter(b, fb, 30, battle::DownedBite, "player-ad", true);
        expect(fb.bleeding == 0 && std::abs(bo->hurt - 30) < 1e-6, "a hard bite: no bleeding");
        w.entity("player-ad")->mouth = "sword";
        w.hurtFighter(b, fb, 20, battle::DownedBite, "player-ad", true);
        expect(std::abs(bo->hurt - 40) < 1e-6, "a blade strikes blunted: half: " + std::to_string(bo->hurt));
        // Burning goes out at the turn's start without a burn.
        fb.burning = 3;
        const double before = bo->hurt;
        if (test::acting(&b, "player-bo"))
            w.battleAct("player-bo", "wait");
        for (int i = 0; i < 3000 && !test::acting(&b, "player-bo"); ++i)
        {
            if (test::acting(&b, "player-ad"))
                w.battleAct("player-ad", "wait");
            w.tick(.1);
        }
        expect(fb.burning == 0 && std::abs(bo->hurt - before) < 1e-6, "nothing burns in a spar: burning " + std::to_string(fb.burning) + ", hurt " + std::to_string(bo->hurt) + " from " + std::to_string(before) + (test::acting(&b, "player-bo") ? " (his turn)" : " (not his turn)"));
        // A third may watch, not join.
        auto& cy = w.addPlayer("player-cy", "Cy");
        cy.cellId = bo->cellId;
        cy.position = {bo->position.x, bo->position.y + 1.5};
        expect(w.observeBattle("player-cy", b.id).ok, "Cy watches");
        expect(!w.joinBattle("player-cy", b.id, 0).ok, "but may not join a spar");
        // At 100 it ends at yield, on his feet.
        bo->hurt = 95;
        w.hurtFighter(b, fb, 12, battle::DownedBite, "player-ad", true);
        expect(fb.status == "yielded" && bo->downedLeft <= 0 && b.over, "Bo yields, on his feet: " + b.banner);
    }
    {
        // Auto-decline (doc 40) declines spars too.
        World w;
        quiet(w);
        auto& ad = w.addPlayer("player-ad", "Ad");
        auto& bo = w.addPlayer("player-bo", "Bo");
        bo.cellId = ad.cellId;
        bo.position = {ad.position.x + 1.2, ad.position.y};
        bo.noPvp = true;
        expect(!w.challenge("player-ad", "player-bo", "spar").ok, "one who auto-declines declines a spar");
    }
}

// Pace (doc 37, phase 5): no dead air, and planning one's turn while one's bar fills.
void planningAhead()
{
    {
        // No dead air: with no player deciding and no fire gathering, every bar fills faster.
        World w;
        auto& b = duel(w);
        auto* fb = b.fighter("player-bo");
        expect(w.meterHaste(b) == 1, "Ad deciding: the bars fill as ever");
        w.battleAct("player-ad", "wait");
        expect(!fb->acting && w.meterHaste(b) == battle::Haste, "no one deciding: faster");
        const double bo0 = fb->meter;
        w.tick(1);
        const double perSecond = battle::meterGain(effectiveDexterity(*w.entity("player-bo"))) * battle::MeterPerSecond;
        expect(std::abs(fb->meter - bo0 - perSecond * battle::Haste) < 1, "Bo's bar fills " + std::to_string(fb->meter - bo0) + " in a second");
        b.casts.push_back({});
        expect(w.meterHaste(b) == 1, "while fire gathers, as ever (time to step out of it)");
    }
    {
        // A move and a bite planned while Bo's bar fills, played as his turn comes; the rest of the turn is his.
        World w;
        auto& b = duel(w);
        auto* fa = b.fighter("player-ad");
        auto* fb = b.fighter("player-bo");
        expect(w.battleReach("player-bo").empty() && !w.planReach("player-bo").empty(), "Bo can't move now, but sees where his next turn reaches");
        std::pair<int, int> to{-1, -1};
        for (const auto& [x, y] : w.planReach("player-bo"))
            if (test::apart(x, y, fa->x, fa->y) == 1 && (x != fb->x || y != fb->y))
                to = {x, y};
        expect(to.first >= 0, "a tile beside Ad");
        expect(!w.planMove("player-bo", fa->x + 40, fa->y).ok, "not out of his reach");
        expect(w.planMove("player-bo", to.first, to.second).ok && w.planAct("player-bo", "bite", "player-ad").ok, "Bo plans: there, then bite Ad");
        expect(!w.planAct("player-bo", "bite", "player-bo").ok && !w.planAct("player-bo", "dance", "").ok, "(only what can be planned)");
        expect(!w.planAct("player-ad", "bite", "player-bo").ok, "Ad, taking her turn, does it now instead");
        expect(!w.battleAct("player-bo", "bite", "player-ad").ok, "and it is still not his turn");
        w.battleAct("player-ad", "wait");
        for (int i = 0; i < 400 && !fb->acting; ++i)
        {
            w.tick(.1);
            if (fa->acting)
                w.battleAct("player-ad", "wait");
        }
        expect(fb->acting && !fb->moved, "his turn comes");
        expect(!w.planMove("player-bo", to.first, to.second).ok, "(no planning in one's own turn)");
        for (int i = 0; i < 60 && (!fb->plan.empty() || !fb->walk.empty()); ++i)
            w.tick(.1);
        expect(fb->x == to.first && fb->y == to.second && fb->moved && fb->acted, "he went there and bit");
        expect(std::any_of(b.log.begin(), b.log.end(), [](const BattleLine& l) { return l.actor == "player-bo" && (l.kind == "hit" || l.kind == "graze" || l.kind == "miss"); }),
               "the bite is in the log");
        expect(fb->acting, "his turn is still his (to turn, to write)");
        for (int i = 0; i < int(battle::TurnSeconds * 10) + 5 && fb->acting; ++i)
            w.tick(.1);
        expect(!fb->acting && fb->timeouts == 0, "a turn used, left to run out, is not a turn let pass");
    }
    {
        // A bite planned at a foe out of reach steps in first, as a click on them does.
        World w;
        auto& b = duel(w);
        auto* fa = b.fighter("player-ad");
        auto* fb = b.fighter("player-bo");
        w.battleAct("player-ad", "wait");
        std::pair<int, int> far{-1, -1};
        for (const auto& [x, y] : w.planReach("player-bo"))
            if (test::apart(x, y, fb->x, fb->y) >= 2 && test::apart(x, y, fa->x, fa->y) >= 2)
                far = {x, y};
        expect(far.first >= 0, "room to stand apart");
        fa->x = far.first;                          // (Ad stands off, where Bo's move reaches.)
        fa->y = far.second;
        expect(w.planAct("player-bo", "bite", "player-ad").ok, "Bo plans a bite at Ad, out of reach");
        expect(w.unplan("player-bo", "act").ok && fb->plan.empty(), "takes it back");
        w.planAct("player-bo", "bite", "player-ad");
        for (int i = 0; i < 400 && (!fb->acting || !fb->plan.empty() || !fb->walk.empty()); ++i)
        {
            w.tick(.1);
            if (fa->acting)
                w.battleAct("player-ad", "wait");
        }
        expect(test::apart(fb->x, fb->y, fa->x, fa->y) == 1 && fb->acted, "he steps in and bites");
    }
}

// Choices (doc 37, phase 6): Guard, Shove.
void guardAndShove()
{
    {
        // On guard: harder to hit, and turning to meet the blow (no back or side to it).
        World w;
        auto& b = duel(w);
        auto* fa = b.fighter("player-ad");
        auto* fb = b.fighter("player-bo");
        fb->facing = battle::octant(fb->x - fa->x, fb->y - fa->y);      // Bo's back to Ad.
        const double behind = w.strikeChance(*fa, *fb);
        fb->guarding = true;
        const double guarded = w.strikeChance(*fa, *fb);
        auto headOn = *fb;
        headOn.guarding = false;
        headOn.facing = battle::octant(fa->x - fb->x, fa->y - fb->y);
        const double front = w.strikeChance(*fa, headOn);
        expect(guarded < behind && std::abs(guarded - std::clamp(front - battle::GuardDodge, .2, .95)) < .051,
               "on guard, no blow from behind, and 20 less than head on: " + std::to_string(behind) + " → " + std::to_string(guarded));
        w.battleAct("player-ad", "bite", "player-bo");
        expect(fb->facing == battle::octant(fa->x - fb->x, fa->y - fb->y), "and Bo turned to meet it");
        fb->guarding = false;
        // Guard is an action; it lasts until one's next turn.
        w.battleAct("player-ad", "wait");
        untilTurnOf(w, "player-bo", {"player-ad"});
        expect(w.battleAct("player-bo", "guard").ok && fb->guarding && fb->acted, "Bo stands on guard: his action");
        expect(!w.battleAct("player-bo", "bite", "player-ad").ok, "(no blow as well)");
        w.battleAct("player-bo", "wait");
        expect(fb->guarding, "still on guard after his turn");
        untilTurnOf(w, "player-bo", {"player-ad"});
        expect(!fb->guarding, "until his next turn");
    }
    {
        // A shove: an adjacent wolf a tile straight back, strength against strength.
        World w;
        auto& b = duel(w);
        auto* fa = b.fighter("player-ad");
        auto* fb = b.fighter("player-bo");
        w.entity("player-ad")->strength = 100;                 // (Sure to push.)
        w.entity("player-bo")->strength = 10;
        const int bx = fb->x, by = fb->y, dx = fb->x - fa->x, dy = fb->y - fa->y;
        expect(test::apart(fa->x, fa->y, fb->x, fb->y) == 1, "side by side");
        const double stamina = w.entity("player-ad")->stamina;
        const auto r = w.battleAct("player-ad", "shove", "player-bo");
        expect(r.ok && fa->acted && w.entity("player-ad")->stamina == stamina - battle::ShoveStamina, "Ad shoves: her action, and breath: " + r.message);
        const bool moved = fb->x == bx + dx && fb->y == by + dy;
        expect(moved || b.log.back().text.find("nowhere") != std::string::npos, "Bo goes back a tile (or had nowhere to go): " + b.log.back().text);
        expect(!w.battleAct("player-ad", "shove", "player-bo").ok, "(once: it was her action)");
        w.battleAct("player-ad", "wait");
        // Not from afar.
        untilTurnOf(w, "player-ad", {"player-bo"});
        fb->x = fa->x + 3;
        fb->y = fa->y;
        expect(!w.battleAct("player-ad", "shove", "player-bo").ok, "a shove needs them next to you");
    }
}

// Armour by hit zone (doc 35, Part 8): a blow lands where the side it comes at allows, and only the armour there
// counts; never all of it is stopped; heavy armour slows the bar.
void armourInFights()
{
    World w;
    auto& b = duel(w);
    auto* bo = w.entity("player-bo");
    expect(battle::throughArmour(*bo, "throat", 12, "thrust") == 12, "No armour: the whole blow");
    bo->worn["neck"] = "steel_gorget";                          // Protect 4 on the throat (doc 47; doc 49's balance pass).
    expect(battle::throughArmour(*bo, "throat", 12, "thrust") == 8, "a throat guard: a bite on the throat does 8");
    expect(battle::throughArmour(*bo, "body", 12, "thrust") == 12 && battle::throughArmour(*bo, "head", 12, "thrust") == 12,
           "but on the shoulder or the face, all 12");
    expect(std::abs(battle::expectedThrough(*bo, 0, 12, "thrust") - 10.8) < 1e-9, "head on, a bite does 10.8 on average (the throat 30% of the time)");
    expect(battle::expectedThrough(*bo, 2, 12, "thrust") > battle::expectedThrough(*bo, 0, 12, "thrust"), "from behind, the throat is rarely reached");
    bo->worn["body"] = "brigandine_coat";                      // Protect 4, +2 against thrusts, DEX −5.
    expect(battle::armourAt(*bo, "body", "thrust") == 6 && battle::armourAt(*bo, "body", "cut") == 4, "a brigandine: 6 against a bite, 4 a cut");
    expect(battle::throughArmour(*bo, "body", 20, "cut") == 16 && battle::throughArmour(*bo, "body", 12, "thrust", 2) == 8, "a cut does 16; pierce goes through");
    expect(battle::throughArmour(*bo, "body", 4, "thrust") == 1, "a quarter always gets through");
    expect(battle::armourPieceAt(*bo, "body") == "Brigandine coat" && battle::armourPieceAt(*bo, "legs").empty(), "the piece on each zone");
    for (int q = 0; q < 3; ++q)
    {
        bool head = false;
        for (const auto& z : battle::hitZones(q))
            head = head || std::string(z.zone) == "head";
        expect(head == (q < 2), "the head is struck from in front or the side, never from behind");
    }
    // In the fight: bites head on land on the throat (the gorget taking some) or elsewhere (all of it), and say where.
    bo->worn.erase("body");
    auto* fb = b.fighter("player-bo");
    auto* fa = b.fighter("player-ad");
    bool throat = false, elsewhere = false;
    for (int i = 0; i < 60 && !(throat && elsewhere); ++i)
    {
        fb->facing = battle::octant(fa->x - fb->x, fa->y - fb->y);
        bo->hurt = 0;
        w.entity("player-ad")->stamina = 100;
        fa->acted = false;
        w.battleAct("player-ad", "bite", "player-bo");
        const auto& line = b.log.back().text;
        throat = throat || line.find(" on the throat, the steel gorget taking ") != std::string::npos;
        elsewhere = elsewhere || ((line.find(" on the face (") != std::string::npos || line.find(" on the shoulder (") != std::string::npos ||
                                   line.find(" on a foreleg (") != std::string::npos));
    }
    expect(throat && elsewhere, "bites land on the gorget, and where there is no armour");
    bo->worn["body"] = "brigandine_coat";
    bo->worn["paws"] = "splinted_greaves";
    expect(battle::armourDex(*bo) == -8, "the armour weighs on the bar: DEX −8 (with the gorget's −1)");
    const double gain = fb->meter;
    w.tick(1);
    const double armoured = battle::meterGain(effectiveDexterity(*bo), -8) * battle::MeterPerSecond;
    expect(std::abs(fb->meter - gain - armoured) < .5, "his bar fills as DEX 8 lower");
}

// Sneaking (doc 40): noticing by sight in a field of view, noise by pace, scent down the wind and cover; stalking; an
// ambush on game or a resident unaware of its attacker.
namespace sneak
{
// An open wild cell (grass, a tree or shrub here and there, the wind blowing east), with a resident.
World wilds(bool pocket = false)
{
    std::ostringstream cell;
    cell << "id: wilds\nname: The Wilds\ndescription: Woods and meadow.\nworld: 0 0 0\nsize: 80 60\noutdoors: true\n"
            "weather: clear\nwind: 0 0.5 0\nlighting: 1 1 warm\ngrid:\n";
    for (int y = 0; y < 60; ++y)
    {
        std::string row;
        for (int x = 0; x < 80; ++x)
            row += x == 50 && y == 30 ? '"' : pocket && x >= 31 && x <= 33 && y >= 26 && y <= 28 && !(x == 32 && y == 27) ? '#' : ',';
        cell << row << '\n';
    }
    std::map<std::string, std::string> files;
    files["cells/wilds.cell"] = cell.str();
    files["world.ratw"] =
        "RATW_WORLD 2\ncell \"wilds\" \"cells/wilds.cell\"\nterritory \"wilds\" \"wilds\" \"-\" 0\nspawn \"wilds\" 40.5 30.5\n"
        "economy 1000 100 50 10 12\n"
        "resident \"sorrel\" \"Sorrel\" \"civilian\" \"tending the herb garden\" \"A gardener.\" \"Hello.\" 38 \"timber\" \"female\" "
        "\"average\" \"piebald\" 4 3 0 8 1 8 17 \"-\" 30 0 1 \"wilds\" 20.5 20.5 \"wilds\" 20.5 20.5 \"wilds\" 20.5 20.5\n";
    World w;
    const auto loaded = w.loadWorldFiles(files, "wilds");
    expect(loaded.ok, "the wilds load: " + loaded.message);
    return w;
}

void noticing()
{
    World w = wilds();
    auto& ash = w.addPlayer("ash", "Ash");
    ash.cellId = "wilds";
    ash.position = {40.5, 30.5};
    for (int i = 0; i < 40 && !w.inBattle("ash"); ++i)
        if (!w.startHunt("ash").ok)
            w.tick(1);
    auto* b = const_cast<Battle*>(w.battleOf("ash"));
    expect(b && b->hunt, "Ash goes hunting");
    test::takeGround(w, "ash");   // (Everyone ready: past the positioning phase, doc 40.)
    BattleFighter* game = nullptr;
    for (auto& f : b->fighters)
        if (!w.animalOf(f.id).empty())
            game = &f;
    expect(game, "game in the hunt");
    auto* hunter = b->fighter("ash");
    expect(w.awareness(*b, game->id, "ash") < battle::AwareSuspicious, "it starts unaware of her");
    // Placed for the tests: the animal at 30,30; she five tiles off; the wind blows east.
    game->x = 30;
    game->y = 30;
    const auto at = [&](int x, int y, int facing, bool stalking) {
        hunter->x = x;
        hunter->y = y;
        game->facing = facing;
        hunter->stalking = stalking;
    };
    at(35, 30, 4, false);                                       // East of it, behind it (it faces west), downwind, still.
    expect(w.arenaNotice(*b, *game, *hunter, false) < .05, "behind it, still, the wind carrying her scent away: unnoticed");
    at(25, 30, 0, false);                                       // West of it, behind it (it faces east), upwind.
    expect(w.arenaNotice(*b, *game, *hunter, false) > .3, "behind it but upwind: it smells her");
    at(35, 30, 0, false);                                       // East of it, in front, standing.
    const double seen = w.arenaNotice(*b, *game, *hunter, false);
    expect(seen > .5, "in front of it, standing: seen");
    at(35, 30, 2, false);                                       // East of it, to its side (it faces south).
    expect(w.arenaNotice(*b, *game, *hunter, false) < seen, "to its side: half as well");
    hunter->x = 39;                                             // Nine tiles off, in front.
    game->facing = 0;
    hunter->stalking = false;
    const double standing = w.arenaNotice(*b, *game, *hunter, false);
    hunter->stalking = true;
    expect(w.arenaNotice(*b, *game, *hunter, false) < standing, "stalking, a crouch is seen only closer");
    at(35, 30, 4, false);                                       // Behind and downwind again: only noise can give her away.
    w.entity("ash")->pace = 10;
    expect(w.arenaNotice(*b, *game, *hunter, true) > .5, "sprinting, she is heard five tiles off");
    hunter->stalking = true;
    expect(w.arenaNotice(*b, *game, *hunter, true) < .05, "stalking, not");
    // Cover: crouched in tall grass, against crouched on bare ground, both four tiles in front of it.
    game->x = 46;
    game->y = 30;
    game->facing = 0;                                           // Facing her (east).
    hunter->x = 50;
    hunter->y = 30;                                             // In the tall grass at 50,30.
    hunter->stalking = true;
    const auto* c = w.cell("wilds");
    expect(c && c->tile(50, 30)->glyph == '"', "(tall grass)");
    const double covered = w.arenaNotice(*b, *game, *hunter, false);
    hunter->y = 31;                                             // The same, on bare ground.
    game->y = 31;
    const double open = w.arenaNotice(*b, *game, *hunter, false);
    expect(covered < open, "crouched in tall grass, less seen: " + std::to_string(open) + " → " + std::to_string(covered));
    hunter->y = 30;
    game->y = 30;
    // Stalking: half the move, twice as slow.
    hunter->stalking = false;
    for (int i = 0; i < 400 && !hunter->acting; ++i)
        w.tick(.1);
    const auto full = w.battleReach("ash").size();
    expect(w.battleAct("ash", "stalk").ok && hunter->stalking, "she drops to stalk, on her turn");
    expect(w.battleReach("ash").size() < full, "and her move is shorter");
    // An ambush: next to it, behind it and downwind, unnoticed; the first blow is struck from hiding.
    game->x = hunter->x - 1;
    game->y = hunter->y;
    game->facing = 4;                                           // Facing west, away from her.
    b->aware[{game->id, "ash"}] = 0;
    expect(w.ambushing(*b, *hunter, *game), "it hasn't noticed her: an ambush");
    auto headOn = *game;
    headOn.facing = 0;
    b->aware[{game->id, "ash"}] = battle::AwareKept;
    const double plain = w.strikeChance(*hunter, *game);
    b->aware[{game->id, "ash"}] = 0;
    expect(w.strikeChance(*hunter, *game) > plain, "likelier to land than the same blow on one that knows");
    w.entity("ash")->stamina = 100;
    w.battleAct("ash", "bite", game->id);
    expect(std::any_of(b->log.begin(), b->log.end(), [](const BattleLine& l) { return l.kind == "ambush"; }), "struck from hiding");
    expect(b->over || w.awareness(*b, game->id, "ash") >= battle::AwareAlert, "and after it, it knows");
}

void ambushAResident()
{
    for (const bool behind : {true, false})
    {
        World w = wilds();
        auto* sorrel = w.entity("sorrel");
        expect(sorrel, "Sorrel lives here");
        sorrel->position = {20.5, 20.5};
        sorrel->facing = 0;                                     // Facing east.
        sorrel->leaderId = "test-frozen";
        auto& ash = w.addPlayer("ash", "Ash");
        ash.cellId = "wilds";
        ash.position = {behind ? 18.5 : 22.5, 20.5};            // Behind her (west, upwind: the wind blows east)… or before her.
        ash.posture = "crouching";
        if (auto* c = w.cell("wilds"))
            c->wind = {0, 0, false};                            // (Still air, so only sight and noise count.)
        const auto r = w.attack("ash", "sorrel", "");
        expect(r.ok, "Ash goes for Sorrel: " + r.message);
        test::takeGround(w, "ash");   // (Everyone ready: past the positioning phase, doc 40.)
        const auto* b = w.battleOf("ash");
        expect(b, "a fight");
        const auto* s = b->fighter("sorrel");
        expect(b->fighter("ash")->stalking, "crouched as she went in: stalking");
        if (behind)
        {
            expect(s->meter == 0 && s->facing == 0, "from behind, Sorrel is taken unawares: her bar empty, still facing away");
            expect(std::any_of(b->log.begin(), b->log.end(), [](const BattleLine& l) { return l.kind == "ambush"; }), "never saw her coming");
            expect(w.ambushing(*b, *b->fighter("ash"), *s), "and Ash's first blow is an ambush");
        }
        else
            expect(s->meter == 100 && !w.ambushing(*b, *b->fighter("ash"), *s), "in front of her, no ambush");
    }
}

// Phase 2 (doc 40): residents noticing players out of a fight; a voice giving a sneak away; a theft unnoticed; a
// stalking bandit lost from a player's sight.
void inTheWorld()
{
    World w = wilds();
    if (auto* c = w.cell("wilds"))
        c->wind = {0, 0, false};                                // (Still air: sight and noise only.)
    auto* sorrel = w.entity("sorrel");
    sorrel->leaderId = "test-frozen";
    sorrel->position = {20.5, 20.5};
    sorrel->facing = 0;                                         // Facing east.
    auto& ash = w.addPlayer("ash", "Ash");
    ash.cellId = "wilds";
    const auto settle = [&] {
        for (int i = 0; i < 12; ++i)
        {
            sorrel->position = {20.5, 20.5};
            sorrel->facing = 0;
            sorrel->velocity = {};
            ash.velocity = {};
            w.tick(.1);
        }
    };
    // Crouched behind her, still: she never knows.
    ash.position = {17.5, 20.5};
    ash.posture = "crouching";
    settle();
    expect(w.residentAwareness("sorrel", "ash") < battle::AwareSuspicious, "crouched behind Sorrel, still: she doesn't know");
    // A theft from there goes unnoticed: no one names her.
    ash.position = {19.6, 20.5};
    w.takeNotices();
    w.steal("ash", "sorrel");
    const auto* inc = w.crime().incidents.empty() ? nullptr : &w.crime().incidents.back();
    expect(!inc || std::none_of(inc->witnesses.begin(), inc->witnesses.end(), [](const auto& x) { return x.identified; }),
           "a theft from behind, unnoticed: no one can name her");
    // Speaking aloud gives her away.
    w.heardVoice("sorrel", "ash");
    expect(w.residentAwareness("sorrel", "ash") >= battle::AwareAlert, "she speaks aloud: Sorrel knows she is there");
    // Creeping about in front of her: "Who's there?", then seen.
    World w2 = wilds();
    if (auto* c = w2.cell("wilds"))
        c->wind = {0, 0, false};
    auto* s2 = w2.entity("sorrel");
    s2->leaderId = "test-frozen";
    auto& ada = w2.addPlayer("ada", "Ada");
    ada.cellId = "wilds";
    ada.position = {28.5, 20.5};                                // Eight tiles in front of her, crouched in the open.
    ada.posture = "crouching";
    bool asked = false, backed = false;
    for (int i = 0; i < 40 && w2.residentAwareness("sorrel", "ada") < battle::AwareAlert; ++i)
    {
        s2->position = {20.5, 20.5};
        s2->facing = 0;
        s2->velocity = {};
        ada.position.x -= .1;                                   // Creeping closer.
        ada.velocity = {-.3, 0};
        w2.tick(.1);
        for (const auto& [who, text] : w2.takeNotices())
        {
            asked = asked || (who == "ada" && text.find("Who's there?") != std::string::npos);
            backed = backed || (who == "ada" && text.find("backs away") != std::string::npos);
        }
    }
    expect(asked, "creeping up in front of her: \"Who's there?\"");
    expect(w2.residentAwareness("sorrel", "ada") >= battle::AwareAlert, "and then she sees her");
    for (const auto& [who, text] : w2.takeNotices())
        backed = backed || (who == "ada" && text.find("backs away") != std::string::npos);
    expect(backed, "and backs away from a prowler");
}

void aBanditStalks()
{
    // A bandit coming at a player's back stalks; the player may lose sight of it (a "?" where it was), and catching it
    // again sharpens an ear or a nose.
    World w = wilds();
    if (auto* c = w.cell("wilds"))
        c->wind = {0, 0, false};
    auto& ash = w.addPlayer("ash", "Ash");
    ash.cellId = "wilds";
    ash.position = {40.5, 30.5};
    expect(w.testFight("ash").ok, "a bandit comes at Ash");
    test::takeGround(w, "ash");   // (Everyone ready: past the positioning phase, doc 40.)
    auto* b = const_cast<Battle*>(w.battleOf("ash"));
    std::string bandit;
    for (const auto& f : b->fighters)
        if (f.id != "ash")
            bandit = f.id;
    bool stalked = false, lost = false;
    for (int i = 0; i < 1200 && !b->over; ++i)
    {
        auto* me = b->fighter("ash");
        const auto* them = b->fighter(bandit);
        if (!me || !them)
            break;
        if (me->acting)
        {
            me->facing = (battle::octant(them->x - me->x, them->y - me->y) + 4) % 8;   // Her back to it, still.
            w.battleAct("ash", "wait");
        }
        stalked = stalked || them->stalking;
        lost = lost || (w.awareness(*b, "ash", bandit) < battle::AwareAlert && b->seenAt.count({"ash", bandit}));
        if (lost && stalked)
            break;
        w.tick(.1);
    }
    expect(stalked, "the bandit stalks up on her back");
    expect(lost, "and she loses sight of it (only where it was last seen)");
}

// How a fight starts (doc 40): from up to 12 tiles; auto-decline PvP; the sides take their ground (their own half, not
// a walled-off pocket) until ready; a crouched wolf coming in unseen is hidden from the other side until it strikes;
// a latecomer comes in seen; a wolf cut off is put back, or, the last of its side, loses it.
void fightStart()
{
    World w = wilds(true);
    if (auto* c = w.cell("wilds"))
        c->wind = {0, 0, false};
    auto& ada = w.addPlayer("ada", "Ada");
    auto& bo = w.addPlayer("bo", "Bo");
    for (auto* e : {&ada, &bo})
        e->cellId = "wilds";
    ada.position = {30.5, 30.5};
    bo.position = {45.5, 30.5};
    expect(!w.attack("ada", "bo").ok, "fifteen tiles off: too far to start a fight");
    bo.position = {40.5, 30.5};
    expect(w.setNoPvp("bo", true).ok && !w.attack("ada", "bo").ok, "Bo auto-declines: no challenge reaches him");
    w.setNoPvp("bo", false);
    expect(w.attack("ada", "bo").ok && w.answerChallenge("bo", true).ok, "ten tiles off, a challenge, accepted");
    auto* b = const_cast<Battle*>(w.battleOf("ada"));
    expect(b && b->placing(), "the sides take their ground first");
    auto* fa = b->fighter("ada");
    auto* fb = b->fighter("bo");
    expect(w.halfOf(*b, fa->x, fa->y) == fa->side && w.halfOf(*b, fb->x, fb->y) == fb->side, "each on its own half");
    expect(w.placeFighter("ada", 28, 31).ok && fa->x == 28 && fa->y == 31, "Ada takes her ground");
    expect(!w.placeFighter("ada", 42, 30).ok, "not on the other side's");
    expect(!w.placeFighter("ada", 32, 27).ok && !w.placeable(*b, *fa, 32, 27), "nor walled off where she couldn't reach the fight");
    expect(w.battleFace("ada", 2).ok && fa->facing == 2, "she may turn while placing");
    w.tick(.5);
    expect(b->placing() && !fa->acting && fa->meter == 100, "no turns, no bars while they place");
    // A party mate crouched far behind Bo, come in while they place: hidden from Ada.
    auto& cy = w.addPlayer("cy", "Cy");
    cy.cellId = "wilds";
    cy.position = {52.5, 30.5};
    cy.posture = "crouching";
    expect(w.joinBattle("cy", b->id, fb->side).ok, "Cy comes in on Bo's side");
    auto* fc = b->fighter("cy");
    expect(fc->stalking && fc->unseen && w.awareness(*b, "ada", "cy") < battle::AwareSuspicious, "crouched, unnoticed: hidden from Ada");
    expect(w.halfOf(*b, fc->x, fc->y) == fc->side, "and on his side's half");
    // Ready: the fight begins.
    w.readyToFight("ada", true);
    w.readyToFight("bo", true);
    w.readyToFight("cy", true);
    w.tick(.1);
    expect(!b->placing() && std::any_of(b->log.begin(), b->log.end(), [](const BattleLine& l) { return l.kind == "begin"; }), "all ready: it begins");
    // A latecomer comes in seen, crouched or not.
    auto& dee = w.addPlayer("dee", "Dee");
    dee.cellId = "wilds";
    dee.position = {50.5, 33.5};
    dee.posture = "crouching";
    fb = b->fighter("bo");                          // (Cy's coming in moved the fighters: fetch Bo afresh.)
    expect(w.joinBattle("dee", b->id, fb->side).ok, "Dee joins later");
    expect(!b->fighter("dee")->stalking && !b->fighter("dee")->unseen, "and isn't sneaking: she is seen");
    // Cy strikes: found.
    fc = b->fighter("cy");
    fa = b->fighter("ada");
    fc->x = fa->x + 1;
    fc->y = fa->y;
    fc->acting = true;
    fc->moved = true;
    w.entity("cy")->stamina = 100;
    w.battleAct("cy", "bite", "ada");
    expect(!fc->unseen && std::any_of(b->log.begin(), b->log.end(), [](const BattleLine& l) { return l.text.find("comes out of hiding") != std::string::npos; }),
           "his first blow gives him away to her side");
    // Cut off: Bo, placed in the walled pocket, is put back at his turn; Ada there, the last of hers, loses it.
    for (const auto& id : {"ada", "bo", "cy", "dee"})
        if (test::acting(b, id))
            w.battleAct(id, "wait");                            // (Everyone's turn over: Bo's next one is the test.)
    fb = b->fighter("bo");
    fb->x = 32;
    fb->y = 27;
    expect(!w.reachesFoe(*b, *fb), "walled in, Bo can't reach a foe");
    for (int i = 0; i < 600 && !(fb->acting); ++i)
    {
        w.tick(.1);
        fb = b->fighter("bo");
        for (const auto& id : {"ada", "cy", "dee"})
            if (test::acting(b, id))
                w.battleAct(id, "wait");
    }
    expect(w.reachesFoe(*b, *b->fighter("bo")) && !(b->fighter("bo")->x == 32 && b->fighter("bo")->y == 27), "at his turn he is put back into the fight");
    if (test::acting(b, "ada"))
        w.battleAct("ada", "wait");
    fa = b->fighter("ada");
    fa->x = 32;
    fa->y = 27;
    for (int i = 0; i < 600 && !b->over; ++i)
    {
        w.tick(.1);
        for (const auto& id : {"bo", "cy", "dee"})
            if (test::acting(b, id))
                w.battleAct(id, "wait");
    }
    expect(b->over && b->fighter("ada")->status == "fled", "Ada, the last of her side and walled off, loses it: " + b->banner);
}

void sneakingInOnAResident()
{
    // An attacker sneaking up, crouched and unnoticed, is hidden from the resident: it doesn't go for what it hasn't seen.
    World w = wilds();
    if (auto* c = w.cell("wilds"))
        c->wind = {0, 0, false};
    auto* sorrel = w.entity("sorrel");
    sorrel->leaderId = "test-frozen";
    sorrel->position = {20.5, 20.5};
    sorrel->facing = 0;                                         // Facing east.
    auto& ash = w.addPlayer("ash", "Ash");
    ash.cellId = "wilds";
    ash.position = {12.5, 20.5};                                // Eight tiles behind her.
    ash.posture = "crouching";
    expect(w.attack("ash", "sorrel", "").ok, "Ash sets on her from eight tiles");
    const auto* b = w.battleOf("ash");
    expect(b && b->fighter("ash")->unseen, "unseen: hidden from Sorrel");
    expect(w.awareness(*b, "sorrel", "ash") < battle::AwareSuspicious, "who has no idea she is there");
}
} // namespace sneak

// Aiming for a hit zone (doc 40): there if the side allows (no head from behind), a little less likely to land.
void aiming()
{
    World w;
    auto& b = duel(w);
    auto* fa = b.fighter("player-ad");
    auto* fb = b.fighter("player-bo");
    fb->facing = battle::octant(fa->x - fb->x, fa->y - fb->y);     // Head on.
    w.entity("player-ad")->dexterity = 50;                         // (Not so quick the chance is at its cap.)
    const double plain = w.strikeChance(*fa, *fb);
    expect(!w.battleAct("player-ad", "aim", "tail").ok, "no aiming for the tail");
    expect(w.battleAct("player-ad", "aim", "throat").ok && fa->aim == "throat", "Ad aims for the throat");
    fa->aim.clear();
    fa->aim = "throat";
    expect(w.strikeChance(*fa, *fb) < plain || plain <= .2, "a little less likely to land");
    int throat = 0, landed = 0;
    for (int i = 0; i < 30; ++i)
    {
        fb->facing = battle::octant(fa->x - fb->x, fa->y - fb->y);
        w.entity("player-bo")->hurt = 0;
        w.entity("player-ad")->stamina = 100;
        fa->acted = false;
        w.battleAct("player-ad", "bite", "player-bo");
        const auto& line = b.log.back().text;
        if (line.find(" on ") != std::string::npos)
        {
            ++landed;
            throat += line.find(" on the throat") != std::string::npos;
        }
    }
    expect(landed > 0 && throat == landed, "every blow that lands, on the throat");
    // From behind, the head can't be reached: it lands where it may.
    expect(w.battleAct("player-ad", "aim", "head").ok, "Ad aims for the head");
    bool head = false;
    for (int i = 0; i < 30; ++i)
    {
        fb->facing = battle::octant(fb->x - fa->x, fb->y - fa->y);     // Bo's back to her.
        w.entity("player-bo")->hurt = 0;
        w.entity("player-ad")->stamina = 100;
        fa->acted = false;
        w.battleAct("player-ad", "bite", "player-bo");
        head = head || b.log.back().text.find(" on the head") != std::string::npos || b.log.back().text.find(" on the face") != std::string::npos;
    }
    expect(!head, "from behind, never the head");
    expect(w.battleAct("player-ad", "aim", "").ok && fa->aim.empty(), "and wherever it lands again");
}

void rules()
{
    expect(battle::moveRange(50, 0) == 5, "DEX 50, unhurt: five tiles");
    expect(battle::moveRange(50, 99) == 2 && battle::moveRange(0, 100) == 1, "Hurt moves less, never none");
    expect(battle::meterGain(50) == 11 && battle::meterGain(100) > battle::meterGain(50) &&
               std::abs(battle::meterGain(100) - (11 + 50 * practice::fighting().wolves.meterPerDex)) < 1e-9 &&
               battle::meterGain(100, 0, true) == 16,
           "The meter fills by dexterity (a wolf's by fighting.json's slope; an animal's as before)");
    // Doc 49's balance pass: a plain new wolf fights as before; growing shows on the wolves' slopes, and animals keep theirs.
    const auto& fs = practice::fighting();
    expect(fs.wolves.hitPerSkill > 0 && fs.wolves.hitPerSkill < fs.animals.hitPerSkill && fs.animals.blowPerStr == .008,
           "Wolves' skill counts for less than it did; animals' strength as it was");
    expect(battle::octant(1, 0) == 0 && battle::octant(0, 1) == 2 && battle::octant(-1, 0) == 4, "Facings");
    expect(battle::octantGap(0, 4) == 4 && battle::octantGap(7, 1) == 2, "Facing gaps wrap");
    const auto guard = battle::temperament("guard", false, 30, true);
    const auto old = battle::temperament("cook", false, 70, true);
    expect(guard.kind == "aggressive" && guard.skill == 70 && guard.fleeBelow == 10, "Guards press in");
    expect(old.kind == "timid" && old.skill == 10 && old.fleeBelow == 80, "An old cook is timid, and runs early");
    expect(battle::temperament("bandit", true, 30, true).kind == "aggressive", "Bandits are aggressive");
}
} // namespace

// The Dev Console's team fight (/fight-test-team-1): the player and two allies, made up for it, against three weak
// bandits; the allies fight beside the player, and allies and bandits alike are gone once it is over.
void devConsoleTeamFight()
{
    World w;
    quiet(w);
    auto& ada = wolf(w, "ada");
    const auto started = w.testFightTeam("ada");
    test::takeGround(w, "ada");   // (Everyone ready: past the positioning phase, doc 40.)
    expect(started.ok, "A team fight starts where Ada stands: " + started.message);
    auto* b = &fight(w, "ada");
    const int side = b->fighter("ada")->side;
    std::vector<std::string> allies, bandits;
    for (const auto& f : b->fighters)
        if (f.id != "ada")
            (f.side == side ? allies : bandits).push_back(f.id);
    expect(allies.size() == 2 && bandits.size() == 3, "Ada and two allies against three bandits: " + std::to_string(allies.size()) + " v " +
                                                      std::to_string(bandits.size()));
    for (const auto& id : bandits)
    {
        expect(w.hostile(id) && World::testCamp(b->camp), "each bandit, of the test camp: " + id);
        expect(w.temperamentOf(*w.entity(id)).skill <= 30, "and weak");
    }
    for (const auto& id : allies)
    {
        const auto* e = w.entity(id);
        expect(e && e->npc && !w.hostile(id) && !e->name.empty(), "each ally a named passer-by, not hostile: " + (e ? e->name : id));
        expect(w.temperamentOf(*e).kind == "aggressive", "who stands and fights");
        const auto* f = b->fighter(id);
        expect(test::apart(f->x, f->y, b->fighter("ada")->x, b->fighter("ada")->y) <= 3, "beside Ada: " + std::to_string(test::apart(f->x, f->y, b->fighter("ada")->x, b->fighter("ada")->y)));
    }
    expect(!w.testFightTeam("ada").ok, "One test fight at a time");
    // Ada waits: her allies fight the bandits.
    bool alliesStruck = false;
    for (int i = 0; i < 6000 && w.battleOf("ada") && !w.battleOf("ada")->over; ++i)
    {
        b = const_cast<Battle*>(w.battleOf("ada"));
        for (const auto& line : b->log)
            alliesStruck = alliesStruck || (std::find(allies.begin(), allies.end(), line.actor) != allies.end() &&
                                            (line.kind == "hit" || line.kind == "graze" || line.kind == "miss"));
        if (test::acting(b, "ada"))
            w.battleAct("ada", "wait");
        ada.hurt = 0;                               // (Not a test of Ada losing.)
        w.tick(.1);
    }
    expect(alliesStruck, "Ada's allies go for the bandits");
    expect(w.battleOf("ada") && w.battleOf("ada")->over, "and the fight comes to an end");
    for (int i = 0; i < 100; ++i)
        w.tick(.1);
    expect(!w.inBattle("ada"), "Back in the world");
    for (int i = 0; i < 60; ++i)
        w.tick(.5);
    for (const auto& id : allies)
        expect(!w.entity(id), "the ally is gone with the fight: " + id);
    for (const auto& id : bandits)
        expect(!w.entity(id), "the bandit too: " + id);
    for (const auto& c : w.roads().camps)
        expect(!World::testCamp(c.id), "and the camp");
}

// The Dev Console's fights (a player marked Dungeon Master): one weak bandit on the far side of the arena, with a clear
// way to the player; ended as a draw on the player's word; and nothing left of the bandit or its camp afterwards.
void devConsoleFights()
{
    World w;
    quiet(w);
    auto& ada = wolf(w, "ada");
    expect(!w.endFightInDraw("ada").ok, "No fight to end yet");
    const auto started = w.testFight("ada");
    test::takeGround(w, "ada");   // (Everyone ready: past the positioning phase, doc 40.)
    expect(started.ok, "A test fight starts where Ada stands: " + started.message);
    const auto bandit = started.targetId;
    auto* b = &fight(w, "ada");
    expect(b->fighters.size() == 2 && b->fighter(bandit) && b->fighter(bandit)->side != b->fighter("ada")->side,
           "Ada against one bandit, and nobody else");
    expect(World::testCamp(b->camp), "a test camp's bandit");
    const auto* me = b->fighter("ada");
    const auto* them = b->fighter(bandit);
    const int start = test::apart(me->x, me->y, them->x, them->y);
    expect(start > int(battle::StartReach) + 2, "on the far side of the arena: " + std::to_string(start) + " tiles off");
    expect(!w.testFight("ada").ok, "One test fight at a time");
    // A clear way: waiting, Ada is reached (round the tavern's tables, by the way there is).
    int closest = start;
    for (int i = 0; i < 3000 && closest > 1; ++i)
    {
        if ((b = const_cast<Battle*>(w.battleOf("ada"))) == nullptr || b->over)
            break;
        if (test::acting(b, "ada"))
            w.battleAct("ada", "wait");
        w.tick(.1);
        if ((b = const_cast<Battle*>(w.battleOf("ada"))) && b->fighter(bandit))
            closest = std::min(closest, test::apart(b->fighter("ada")->x, b->fighter("ada")->y, b->fighter(bandit)->x, b->fighter(bandit)->y));
    }
    expect(closest <= 1, "The bandit closes the distance to Ada (closest " + std::to_string(closest) + ")");
    // Ended as a draw, on Ada's word.
    ada.hurt = 0;
    expect(w.endFightInDraw("ada").ok, "Ada calls it a draw");
    b = &fight(w, "ada");
    expect(b->over && b->truced && b->banner.find("draw") != std::string::npos, "The fight is over, a draw: " + b->banner);
    expect(!w.endFightInDraw("ada").ok, "and can't be ended twice");
    for (int i = 0; i < 100; ++i)
        w.tick(.1);
    expect(!w.inBattle("ada"), "Back in the world");
    for (int i = 0; i < 60; ++i)
        w.tick(.5);
    expect(!w.entity(bandit), "The test bandit is gone with its fight");
    for (const auto& c : w.roads().camps)
        expect(!World::testCamp(c.id), "and so is its camp");
    expect(ada.downedLeft <= 0 && !ada.dead, "Ada is none the worse");
    expect(w.testFight("ada").ok, "Another can be started");
    test::takeGround(w, "ada");   // (Everyone ready: past the positioning phase, doc 40.)

    // On raised ground (a hillside, a valley floor above the sea): every tile two steps up, so nothing is at height 0.
    World hill;
    quiet(hill);
    auto& bo = wolf(hill, "ada");
    for (auto& t : hill.cell(bo.cellId)->tiles)
        t.height += 2;
    const auto onHill = hill.testFight("ada");
    test::takeGround(hill, "ada");   // (Everyone ready: past the positioning phase, doc 40.)
    expect(onHill.ok, "A test fight starts on raised ground too: " + onHill.message);
    const auto* hb = hill.battleOf("ada");
    const auto* hm = hb ? hb->fighter("ada") : nullptr;
    const auto* ht = hb ? hb->fighter(onHill.targetId) : nullptr;
    expect(hm && ht && test::apart(hm->x, hm->y, ht->x, ht->y) > int(battle::StartReach) + 2, "the bandit across the arena there as well");
    int near = 1000;
    for (int i = 0; i < 3000 && near > 1; ++i)
    {
        hb = hill.battleOf("ada");
        if (!hb || hb->over)
            break;
        if (test::acting(hb, "ada"))
            hill.battleAct("ada", "wait");
        hill.tick(.1);
        if ((hb = hill.battleOf("ada")) && hb->fighter(onHill.targetId))
            near = std::min(near, test::apart(hb->fighter("ada")->x, hb->fighter("ada")->y, hb->fighter(onHill.targetId)->x,
                                              hb->fighter(onHill.targetId)->y));
    }
    expect(near <= 1, "and it reaches Ada up there (closest " + std::to_string(near) + ")");
}

// The end screen's figures (doc 51, Phase 5): counted where things happen, so a fight longer than its 60-line log still
// counts every blow, and its whole log (up to 200 lines) goes with its scene.
void fightTally()
{
    World w;
    quiet(w);
    auto& ada = wolf(w, "ada");
    wolf(w, "bo", 1.2);
    ada.dexterity = 90;
    w.attack("ada", "bo", "death");
    w.answerChallenge("bo", true);
    test::takeGround(w, "ada");
    auto& b = fight(w, "ada");
    auto& bo = *w.entity("bo");
    int guards = 0;
    for (int i = 0; i < 4000 && !b.over && b.told.size() < 90; ++i)
    {
        test::playTurn(w, "ada");
        if (w.battleOf("bo") && test::acting(w.battleOf("bo"), "bo"))
        {
            w.battleAct("bo", "guard");
            ++guards;
        }
        bo.hurt = std::min(bo.hurt, 50.0);         // (Keep him up: a long fight.)
        w.tick(.1);
    }
    expect(b.told.size() > battle::BattleLogKept && b.log.size() <= battle::BattleLogKept,
           "a long fight: its whole log kept beside the last 60: " + std::to_string(b.told.size()));
    int bites = 0;
    for (const auto& line : b.told)
        bites += line.find(" bites ") != std::string::npos || line.find(" grazes ") != std::string::npos;
    const auto* a = b.fighter("ada");
    const auto* d = b.fighter("bo");
    expect(a->tally.landed == bites && bites > 0, "every blow that landed counted, past the log's 60 lines: " +
           std::to_string(a->tally.landed) + " of " + std::to_string(bites));
    expect(std::abs(a->tally.dealt - d->tally.taken) < 1e-6 && d->tally.taken > 0, "what she dealt is what he took");
    expect(d->tally.guarded > 0 && d->tally.guarded <= guards, "his turns on guard counted");
}


// Doc 86, C10: a story's foes. In Greyfen, with the Watch on patrol: a foe set on is no crime and the guard on duty takes
// the wolf's side; the leader down breaks the band, 'foe defeated' once with the wolves who fought; the downed carried off,
// never left to die; time running out is 'foe fled'; a hunting foe comes for a wolf; a resident made a foe is downed, not
// killed (unless the story says), and themselves again after.
namespace foefights
{
World greyfen()
{
    World world;
    const auto loaded = world.loadWorldFile(RATW_SOURCE_DIR "/Data/Worlds/Greyfen/world.ratw");
    expect(loaded.ok, "Greyfen loads: " + loaded.message);
    world.setTimeOfDay(11);
    for (int i = 0; i < 240 && world.society().resident("sloe")->task != "patrol"; ++i)
        world.tick(1);
    return world;
}
// An open tile `ring` tiles or more from (x, y) in the cell, off any doorway.
Vec2 openNear(World& w, const std::string& cell, Vec2 at, int ring)
{
    for (int r = ring; r < ring + 8; ++r)
        for (int dy = -r; dy <= r; ++dy)
            for (int dx = -r; dx <= r; ++dx)
                if (std::max(std::abs(dx), std::abs(dy)) == r)
                {
                    const Vec2 p{std::floor(at.x) + dx + .5, std::floor(at.y) + dy + .5};
                    if (w.openGround(cell, p))
                        return p;
                }
    return {-1, -1};
}
World::StoryFoeSpec spec(World& w, const std::string& foe, const std::string& cell, Vec2 at, const std::string& tier, int band)
{
    World::StoryFoeSpec s;
    s.camp = "foe_0badf00d_" + foe;
    s.foe = foe;
    s.run = "world-run";
    s.name = "The Grey Captain";
    s.cell = cell;
    s.x = at.x;
    s.y = at.y;
    s.tier = tier;
    s.band = band;
    s.until = w.time() + 3600;
    return s;
}
void up(Entity& e)
{
    e.hurt = 0;
    e.downedLeft = 0;
    e.state.clear();
    e.posture = "standing";
}
int count(const std::vector<WorldEvent>& seen, const std::string& kind)
{
    return int(std::count_if(seen.begin(), seen.end(), [&](const WorldEvent& e) { return e.kind == kind; }));
}
// Plays the fight to its end: the wolves by battle_play's turn, everyone else as the game plays them.
void playOut(World& w, const std::vector<std::string>& wolves, std::vector<WorldEvent>& seen, double limit = 900)
{
    for (const auto& id : wolves)
        test::takeGround(w, id);
    for (double t = 0; t < limit; t += .1)
    {
        bool fighting = false;
        for (const auto& id : wolves)
            if (const auto* b = w.battleOf(id); b && !b->over)
            {
                fighting = true;
                test::playTurn(w, id);
            }
        w.tick(.1);
        for (auto& e : w.takeEvents())
            seen.push_back(e);
        if (!fighting && std::none_of(wolves.begin(), wolves.end(), [&](const std::string& id) { return w.inBattle(id); }))
            break;
    }
}

void storyFoes()
{
    auto w = greyfen();
    std::vector<WorldEvent> seen;
    w.takeEvents();
    auto* sloe = w.entity("sloe");
    expect(w.guardOnDuty("sloe"), "Sloe is on duty");
    sloe->leaderId = "test-frozen";
    const auto cell = sloe->cellId;
    const auto at = openNear(w, cell, sloe->position, 3);
    expect(at.x > 0, "open ground near Sloe");

    // ---- refusals.
    auto s = spec(w, "captain", cell, at, "tough", 2);
    expect(!w.addStoryFoe({}).ok, "a foe needs its camp and id");
    expect(!w.addStoryFoe([&] { auto b = s; b.tier = "mighty"; return b; }()).ok, "tough, fierce or champion");
    expect(!w.addStoryFoe([&] { auto b = s; b.band = 9; return b; }()).ok, "0 to 8 followers");
    expect(!w.addStoryFoe([&] { auto b = s; b.until = w.time(); return b; }()).ok, "a while");
    expect(!w.addStoryFoe([&] { auto b = s; b.x = 9999; return b; }()).ok, "a tile of the place");
    expect(w.storyFoes().empty(), "none made");

    // ---- made: a leader and two followers, kind foe, of the story's camp; never a camp of the world's.
    auto r = w.addStoryFoe(s);
    expect(r.ok, "the foe comes: " + r.message);
    const std::string camp = s.camp, leader = "road:" + camp + ":0";
    expect(!w.addStoryFoe(s).ok, "once");
    const auto* lead = w.entity(leader);
    expect(lead && lead->name == "The Grey Captain" && w.entity("road:" + camp + ":2") &&
               w.entity("road:" + camp + ":1")->name == "one of The Grey Captain's band" && w.foeLeader(leader) &&
               !w.foeLeader("road:" + camp + ":1") && w.storyFoeOf(leader)->spec.camp == camp && w.hostile(leader),
           "the leader and the band, of the foe's camp");
    expect(w.temperamentOf(*lead).skill == ratw::foes::strength("tough")->skill && w.temperamentOf(*lead).kind == "aggressive" &&
               w.temperamentOf(*w.entity("road:" + camp + ":1")).skill == ratw::foes::strength("follower")->skill,
           "as strong as foes.json says");

    // ---- set on: no crime; the guard on duty takes the wolf's side; the band comes in against her.
    auto& ada = w.addPlayer("ada", "Ada");
    ada.cellId = cell;
    ada.position = openNear(w, cell, at, 2);
    ada.fightingSkill = 150;
    for (const auto& [slot, item] : std::vector<std::pair<std::string, std::string>>{
             {"body", "mail_coat"}, {"throat", "steel_gorget"}, {"head", "kettle_helm"}, {"paws", "splinted_greaves"}})
        ada.worn[slot] = item;
    sloe->position = openNear(w, cell, ada.position, 1);
    const auto incidents = w.crime().incidents.size();
    r = w.attack("ada", leader);
    expect(r.ok, "Ada sets on the Captain: " + r.message);
    const auto* b = w.battleOf("ada");
    expect(b && b->camp == camp && b->incident.empty() && w.crime().incidents.size() == incidents && !w.warrantFor("ada"),
           "no assault, no warrant: a story's foe");
    expect(b->fighter("sloe") && b->fighter("sloe")->side == b->fighter("ada")->side, "Sloe, on duty, takes Ada's side");
    expect(b->fighter("road:" + camp + ":1") && b->fighter("road:" + camp + ":1")->side == b->fighter(leader)->side, "the band is in it");
    for (const auto& f : b->fighters)                         // (The band weak: the leader is the last of them to fall.)
        if (f.id != leader && w.storyFoeOf(f.id))
            w.entity(f.id)->hurt = 95;
    playOut(w, {"ada"}, seen);
    expect(count(seen, "foe defeated") == 1, "'foe defeated' once: " + std::to_string(count(seen, "foe defeated")));
    const auto beaten = std::find_if(seen.begin(), seen.end(), [](const WorldEvent& e) { return e.kind == "foe defeated"; });
    expect(beaten->target == "captain" && beaten->detail == "The Grey Captain" && beaten->quantity == 1 && beaten->cell == cell && beaten->x >= 0,
           "its target the story's id for the foe, its name, one wolf who fought");
    expect(count(seen, "foe downed") <= 2 && count(seen, "bandit falls") == 0, "a follower down is 'foe downed', never 'bandit falls'");
    expect(count(seen, "death") == 0, "nobody dies of it");
    for (double t = 0; t < 2 && w.storyFoe(camp); t += .1)
        w.tick(.1);
    expect(!w.storyFoe(camp) && w.storyFoeEndedHow(camp) == "beaten" && !w.entity(leader) && !w.entity("road:" + camp + ":1") &&
               std::none_of(w.roads().camps.begin(), w.roads().camps.end(), [&](const BanditCamp& c) { return c.id == camp; }),
           "beaten, the foe and their band are gone, and the camp with them");
    expect(count(seen, "foe fled") == 0 && count(seen, "camp cleared") == 0, "no 'foe fled', no camp cleared");
    expect(!w.entity("ada")->dead && w.society().realBalanced(), "Ada robbed of nothing");

    // ---- time out: 'foe fled' (time), and they are gone.
    seen.clear();
    auto later = spec(w, "hakon", cell, openNear(w, cell, at, 6), "fierce", 1);
    later.until = w.time() + 30;
    ada.position = openNear(w, cell, {1, 1}, 0);              // (Far off: nothing starts.)
    while (w.inBattle("ada"))
        w.tick(.1);
    expect(w.addStoryFoe(later).ok, "Hakon comes for half a minute");
    for (double t = 0; t < 40; t += .5)
    {
        w.tick(.5);
        for (auto& e : w.takeEvents())
            seen.push_back(e);
    }
    const auto fled = std::find_if(seen.begin(), seen.end(), [](const WorldEvent& e) { return e.kind == "foe fled"; });
    expect(fled != seen.end() && fled->target == "hakon" && fled->item == "time" && fled->detail == "The Grey Captain" && !w.storyFoe(later.camp) &&
               !w.entity("road:" + later.camp + ":0"),
           "time runs out: 'foe fled', and they are gone");

    // ---- a hunting foe comes for the nearest wolf within 12 tiles; sent away mid-fight, no event.
    seen.clear();
    auto hunter = spec(w, "rider", cell, openNear(w, cell, at, 1), "tough", 0);
    hunter.stance = "hunts";
    ada.position = openNear(w, cell, {hunter.x, hunter.y}, 8);
    ada.downedLeft = 0;
    ada.hurt = 0;
    up(ada);
    for (int i = 0; i < 400 && w.inBattle("ada"); ++i)
        w.tick(.1);
    expect(w.addStoryFoe(hunter).ok, "a hunting rider");
    for (double t = 0; t < 30 && !w.inBattle("ada"); t += .25)
        w.tick(.25);
    expect(w.inBattle("ada") && w.battleOf("ada")->camp == hunter.camp, "the rider comes for Ada");
    expect(!w.endStoryFoe(hunter.camp, "time"), "never ended by time mid-fight");
    expect(w.endStoryFoe(hunter.camp, {}, true) && !w.storyFoe(hunter.camp) && !w.entity("road:" + hunter.camp + ":0"), "sent away even mid-fight");
    for (int i = 0; i < 600 && w.inBattle("ada"); ++i)
        w.tick(.1);
    expect(!w.inBattle("ada"), "the fight ends with its foe gone");
    for (auto& e : w.takeEvents())
        seen.push_back(e);
    expect(count(seen, "foe fled") == 0 && count(seen, "foe defeated") == 0, "sent away: no event");

    // ---- a resident made a foe: never a protected one; downed, not killed; themselves again.
    auto outlaw = spec(w, "wren", cell, at, "tough", 1);
    outlaw.camp = "foe_0badf00d_npc-wren";
    outlaw.npc = "wren";
    std::set<std::string> guarded{"wren"};
    w.setProtected([&](const std::string& id) { return guarded.count(id) > 0; });
    expect(!w.outlawResident(outlaw).ok, "a protected resident is refused");
    guarded.clear();
    auto* wren = w.entity("wren");
    wren->leaderId = "someone";
    expect(!w.outlawResident(outlaw).ok, "one away with a party is refused");
    wren->leaderId.clear();
    r = w.outlawResident(outlaw);
    expect(r.ok, "Wren turns on the wolves: " + r.message);
    wren->leaderId = "test-frozen";
    expect(w.storyFoeOf("wren") && w.foeLeader("wren") && w.entity("road:" + outlaw.camp + ":1"), "Wren leads a band of one");
    // Ada fights her (the band weak): played out, then a moment for the foe to be let go of.
    const auto fightWren = [&](const World::StoryFoeSpec& as) {
        ada.cellId = wren->cellId;
        ada.position = openNear(w, wren->cellId, wren->position, 1);
        up(ada);
        const auto before = w.crime().incidents.size();
        for (int i = 0; i < 300 && !w.attack("ada", "wren").ok; ++i)
            w.tick(.1);                                       // (Ada finds her feet after the last fight first.)
        seen.clear();
        expect(w.battleOf("ada") && w.battleOf("ada")->incident.empty() && w.crime().incidents.size() == before, "set on, no crime");
        for (const auto& f : w.battleOf("ada")->fighters)
            if (f.id != "wren" && w.storyFoeOf(f.id))
                w.entity(f.id)->hurt = 95;
        playOut(w, {"ada"}, seen);
        for (double t = 0; t < 2 && w.storyFoe(as.camp); t += .1)
            w.tick(.1);
        for (auto& e : w.takeEvents())
            seen.push_back(e);
    };
    fightWren(outlaw);
    // (Tough, she runs when badly hurt: 'foe fled', fled; then she is herself again.)
    const auto ran = std::find_if(seen.begin(), seen.end(), [](const WorldEvent& e) { return e.kind == "foe fled"; });
    expect(ran != seen.end() && ran->target == "wren" && ran->item == "fled" && count(seen, "foe defeated") == 0, "Wren breaks off: 'foe fled', fled");
    expect(!w.storyFoe(outlaw.camp) && !w.storyFoeOf("wren") && !w.entity("road:" + outlaw.camp + ":1") && !wren->dead,
           "Wren is herself again; her band gone");
    // (A champion never runs: downed, not killed, and up again after the fight.)
    wren->hurt = 0;
    outlaw.tier = "champion";
    outlaw.until = w.time() + 3600;
    wren->leaderId.clear();
    expect(w.outlawResident(outlaw).ok, "Wren a foe again, a champion");
    wren->leaderId = "test-frozen";
    fightWren(outlaw);
    const auto down = std::find_if(seen.begin(), seen.end(), [](const WorldEvent& e) { return e.kind == "foe defeated"; });
    expect(down != seen.end() && down->target == "wren" && down->detail == wren->name && count(seen, "foe defeated") == 1,
           "'foe defeated' once, with the resident's id");
    expect(!wren->dead && wren->downedLeft <= 0 && count(seen, "death") == 0, "Wren is downed, not killed, and up again after");
    expect(!w.storyFoe(outlaw.camp) && w.storyFoeEndedHow(outlaw.camp) == "beaten" && !w.storyFoeOf("wren"), "and herself again");
    // (The story saying she may die: she does, and 'death' follows.)
    wren->hurt = 0;
    outlaw.lethal = true;
    outlaw.until = w.time() + 3600;
    wren->leaderId.clear();
    expect(w.outlawResident(outlaw).ok, "Wren a foe a third time, who may die");
    wren->leaderId = "test-frozen";
    fightWren(outlaw);
    expect(count(seen, "foe defeated") == 1 && wren->dead && count(seen, "death") == 1, "killed if beaten: she dies of it");
    expect(!w.outlawResident(outlaw).ok, "and the dead are refused");
    // (End of slice, doc 86: a resident made a foe who dies outside a fight, of old age or a Dungeon Master's word, is
    // 'foe fled' (gone): the story hears it and never waits on them for ever.)
    std::string other;
    for (const auto& [id, e] : w.entities())
        if (e.npc && !e.dead && id != "wren" && id != "sloe" && w.society().resident(id) && e.leaderId.empty() && other.empty())
        {
            auto as = spec(w, id, e.cellId, e.position, "tough", 0);
            as.camp = "foe_0badf00d_npc-" + id;
            as.npc = id;
            if (w.outlawResident(as).ok)
                other = id;
        }
    expect(!other.empty() && w.storyFoeOf(other), "another resident made a foe: " + other);
    seen.clear();
    w.setDead(other, true);
    for (double t = 0; t < 2 && w.storyFoe("foe_0badf00d_npc-" + other); t += .1)
        w.tick(.1);
    for (auto& e : w.takeEvents())
        seen.push_back(e);
    const auto gone = std::find_if(seen.begin(), seen.end(), [](const WorldEvent& e) { return e.kind == "foe fled"; });
    expect(gone != seen.end() && gone->target == other && gone->item == "gone" && !w.storyFoe("foe_0badf00d_npc-" + other),
           "dead outside a fight: 'foe fled' (gone), and let go of");
}

// After review (doc 86, Phase 7): a leader of the story's own who breaks off is 'foe fled' (fled); a story's foe asks no purse
// and is never paid off; a resident made a foe is held where they were made one, their band beside them; a story that ends
// mid-fight takes the resident out of it and on their feet; every foe event carries the run's mark.
std::pair<int, int> farEdge(const Battle& b, const std::string& from)
{
    // The arena's edge tile farthest from everyone on the other side of `from`.
    const auto* me = b.fighter(from);
    std::pair<int, int> best{-1, -1};
    int far = -1;
    for (int y = b.y0; y < b.y0 + b.h; ++y)
        for (int x = b.x0; x < b.x0 + b.w; ++x)
        {
            if (!b.onEdge(x, y))
                continue;
            int near = 1 << 20;
            for (const auto& o : b.fighters)
                if (o.side != me->side)
                    near = std::min(near, std::max(std::abs(o.x - x), std::abs(o.y - y)));
            if (near > far)
                far = near, best = {x, y};
        }
    return best;
}
void ready(World& w, Entity& ada)
{
    for (int i = 0; i < 600 && w.inBattle("ada"); ++i)
        w.tick(.1);
    up(ada);
    ada.stamina = 100;
    for (int i = 0; i < 100; ++i)                             // (Finding her feet after the last fight.)
        w.tick(.1);
}
void afterReview()
{
    auto w = greyfen();
    std::vector<WorldEvent> seen;
    w.takeEvents();
    auto* sloe = w.entity("sloe");
    sloe->leaderId = "test-frozen";
    const auto cell = sloe->cellId;
    const auto at = openNear(w, cell, sloe->position, 3);
    const auto mark = std::int64_t(ratw::foes::runMark("world-run"));
    auto& ada = w.addPlayer("ada", "Ada");
    ada.cellId = cell;
    ada.fightingSkill = 150;
    for (const auto& [slot, item] : std::vector<std::pair<std::string, std::string>>{
             {"body", "mail_coat"}, {"throat", "steel_gorget"}, {"head", "kettle_helm"}, {"paws", "splinted_greaves"}})
        ada.worn[slot] = item;

    // ---- a foe.add leader who breaks off: 'foe fled' (fled), the run's mark on it; the foe ended "fled".
    auto s = spec(w, "captain", cell, at, "tough", 0);
    expect(w.addStoryFoe(s).ok, "the Captain comes");
    const std::string leader = "road:" + s.camp + ":0";
    ada.position = openNear(w, cell, at, 1);
    auto r = w.attack("ada", leader);
    expect(r.ok, "Ada sets on the Captain: " + r.message);
    {
        auto* b = const_cast<Battle*>(w.battleOf("ada"));
        auto* lf = b->fighter(leader);
        const auto [ex, ey] = farEdge(*b, leader);
        expect(ex >= 0, "an edge of the arena to run from");
        lf->x = ex;
        lf->y = ey;
        lf->acting = true;                                    // (His turn, at the edge, nobody beside him: he goes.)
        r = w.battleAct(leader, "flee");
        expect(r.ok && lf->status == "fled", "the Captain breaks off: " + r.message);
    }
    for (double t = 0; t < 20 && (w.inBattle("ada") || w.storyFoe(s.camp)); t += .1)
    {
        w.tick(.1);
        for (auto& e : w.takeEvents())
            seen.push_back(e);
    }
    const auto fled = std::find_if(seen.begin(), seen.end(), [](const WorldEvent& e) { return e.kind == "foe fled"; });
    expect(fled != seen.end() && fled->target == "captain" && fled->item == "fled" && fled->coins == mark,
           "'foe fled' (fled) for a leader of the story's own, with the run's mark");
    expect(!w.storyFoe(s.camp) && w.storyFoeEndedHow(s.camp) == "fled" && !w.entity(leader), "and the foe ended fled, gone");

    // ---- a story's foe asks no purse: after a fight it survives, nothing to pay and nobody to pay.
    seen.clear();
    ready(w, ada);
    w.society().openAccount("ada");
    auto warden = spec(w, "warden", cell, openNear(w, cell, at, 2), "champion", 0);
    expect(w.addStoryFoe(warden).ok, "the Warden comes");
    const std::string wardenId = "road:" + warden.camp + ":0";
    ada.position = openNear(w, cell, {warden.x, warden.y}, 1);
    r = w.attack("ada", wardenId);
    expect(r.ok, "Ada sets on the Warden: " + r.message);
    expect(w.banditDemand("ada") == 0, "no purse asked in the fight");
    expect(w.endFightInDraw("ada").ok, "called a draw");
    for (int i = 0; i < 600 && w.inBattle("ada"); ++i)
        w.tick(.1);
    expect(w.storyFoe(warden.camp) && w.entity(wardenId), "the Warden stands");
    expect(w.banditDemand("ada") == 0, "and asks nothing of Ada");
    r = w.payBandits("ada", wardenId);
    expect(!r.ok && r.message == "Nobody is asking you for anything.", "a story's foe is never paid off: " + r.message);
    expect(!w.society().account("bandits:" + warden.camp), "no loot account");
    expect(w.endStoryFoe(warden.camp, {}), "sent away");

    // ---- a story ends mid-fight: the resident made a foe is out of it, on their feet, let go; and between the leader's fall
    // and the fight's end too (no foe then to get them up).
    auto outlaw = spec(w, "wren", cell, at, "champion", 0);
    outlaw.camp = "foe_0badf00d_npc-wren";
    outlaw.npc = "wren";
    auto* wren = w.entity("wren");
    const auto playUntil = [&](const std::string& kind, double limit) {
        test::takeGround(w, "ada");
        for (double t = 0; t < limit; t += .1)
        {
            if (const auto* b = w.battleOf("ada"); b && !b->over)
                test::playTurn(w, "ada");
            w.tick(.1);
            bool hit = false;
            for (auto& e : w.takeEvents())
            {
                hit |= e.kind == kind;
                seen.push_back(e);
            }
            if (hit || !w.inBattle("ada"))
                return hit;
        }
        return false;
    };
    ready(w, ada);
    wren->hurt = 0;
    outlaw.until = w.time() + 3600;
    expect(w.outlawResident(outlaw).ok, "Wren a foe");
    expect(wren->sceneDirected && wren->activity == "standing against the wolves", "held where she stands while a foe");
    ada.cellId = wren->cellId;
    ada.position = openNear(w, wren->cellId, wren->position, 1);
    r = w.attack("ada", "wren");
    expect(r.ok, "Ada sets on Wren: " + r.message);
    for (int i = 0; i < 30; ++i)
        w.tick(.1);
    expect(w.inBattle("wren"), "they fight");
    expect(w.endStoryFoe(outlaw.camp, {}, true), "the story ends mid-fight");
    expect(!w.battleOf("wren") && !w.storyFoeOf("wren") && wren->downedLeft <= 0 && !wren->dead && !wren->sceneDirected,
           "Wren out of the fight, herself again, let go");
    for (int i = 0; i < 600 && w.inBattle("ada"); ++i)
        w.tick(.1);
    expect(!w.inBattle("ada") && !wren->dead, "the fight ends, and nobody fights a plain resident on");
    seen.clear();
    ready(w, ada);
    wren->hurt = 80;                                          // (Soon down.)
    outlaw.until = w.time() + 3600;
    expect(w.outlawResident(outlaw).ok, "Wren a foe again");
    ada.cellId = wren->cellId;
    ada.position = openNear(w, wren->cellId, wren->position, 1);
    r = w.attack("ada", "wren");
    expect(r.ok, "Ada sets on Wren again: " + r.message);
    expect(playUntil("foe defeated", 900), "Wren is beaten");
    const auto beaten = std::find_if(seen.begin(), seen.end(), [](const WorldEvent& e) { return e.kind == "foe defeated"; });
    expect(beaten->coins == mark, "'foe defeated' carries the run's mark");
    expect(w.battleOf("wren") && wren->downedLeft >= 1e5, "down, the fight over and not yet finished");
    expect(w.endStoryFoe(outlaw.camp, {}, true), "the story ends then");
    expect(!w.battleOf("wren") && wren->downedLeft <= 0 && !wren->dead, "Wren on her feet, out of it: never lying down for good");
    for (int i = 0; i < 600 && w.inBattle("ada"); ++i)
        w.tick(.1);
    // (One left lying so with no foe and no fight, a restart say, gets up.)
    wren->downedLeft = 1e6;
    w.tick(.5);
    expect(wren->downedLeft <= 0 && !wren->dead, "nobody lies a lifetime in the road");

    // ---- a resident made a foe at the end of her day keeps her ground, her band beside her, and goes home after.
    auto evening = greyfen();
    evening.setTimeOfDay(17.4);
    evening.tick(1);
    auto* her = evening.entity("wren");
    auto late = spec(evening, "wren", her->cellId, her->position, "tough", 1);
    late.camp = "foe_0badf00d_npc-wren";
    late.npc = "wren";
    late.until = evening.time() + 2400;
    expect(evening.outlawResident(late).ok, "Wren a foe at the day's end");
    const auto where = her->position;
    const auto whereCell = her->cellId;
    for (int i = 0; i < 1800; ++i)
        evening.tick(1);
    const auto* band = evening.entity("road:" + late.camp + ":1");
    expect(her->cellId == whereCell && std::hypot(her->position.x - where.x, her->position.y - where.y) < 1.5 && her->sceneDirected,
           "half an hour on, she keeps the ground where she was made a foe");
    expect(band && band->cellId == her->cellId && std::hypot(band->position.x - her->position.x, band->position.y - her->position.y) < 4,
           "her follower beside her");
    for (int i = 0; i < 900 && evening.storyFoe(late.camp); ++i)
        evening.tick(1);
    expect(!evening.storyFoe(late.camp) && !her->sceneDirected && her->activity != "standing against the wolves", "her time up, she is let go");
}

void hemlockUnwinnable()
{
    // Wildwood Trackers Act IV Path A: Hemlock is mechanically unwinnable — heals through every blow in dead silence,
    // binds opponents in crimson blood threads, then withholds the killing blow, releases them uninjured, and vanishes.
    auto w = greyfen();
    w.takeEvents();
    auto* sloe = w.entity("sloe");
    sloe->leaderId = "test-frozen";
    const auto cell = sloe->cellId;
    const auto at = openNear(w, cell, sloe->position, 3);
    auto& ada = w.addPlayer("ada", "Ada");
    ada.cellId = cell;
    ada.position = {at.x + 1.0, at.y};

    auto s = spec(w, "hemlock_unwinnable", cell, at, "champion", 0);
    s.name = "Hemlock, the Silent General";
    expect(w.addStoryFoe(s).ok, "Hemlock enters the field");
    const std::string leader = "road:" + s.camp + ":0";
    expect(w.attack("ada", leader).ok, "Ada attacks Hemlock");
    test::takeGround(w, "ada");
    auto* b = const_cast<Battle*>(w.battleOf("ada"));
    expect(b != nullptr, "Hemlock battle active");

    // Striking Hemlock cannot wound him: crimson threads knit the blow shut immediately.
    w.hurtFighter(*b, *b->fighter(leader), 85.0, battle::DownedBite, "ada", true);
    expect(w.entity(leader)->hurt == 0.0 && b->fighter(leader)->status == "fighting",
           "Hemlock heals silently through massive blows and cannot be defeated");

    // Let Hemlock take his silent crimson-thread turns until Ada is immobilized at his paws.
    for (int i = 0; i < 600 && w.inBattle("ada"); ++i)
    {
        if (const auto* cur = w.battleOf("ada"); cur && test::acting(cur, "ada"))
            w.battleAct("ada", "wait");
        w.tick(.1);
    }
    expect(!w.inBattle("ada"), "Hemlock encounter ends cleanly once Ada is immobilized");
    expect(ada.downedLeft <= 0 && ada.injuries.empty(), "Hemlock withholds the killing blow and releases Ada without lasting injury");
    expect(w.entity(leader) == nullptr, "Hemlock vanishes silently into the mountain fog");
    const auto evs = w.takeEvents();
    const bool fled = std::any_of(evs.begin(), evs.end(), [](const WorldEvent& e) {
        return e.kind == "foe fled" && e.actor == "ada" && e.target == "hemlock_unwinnable";
    });
    expect(fled, "Hemlock's silent mercy emits foe fled (hemlock_unwinnable) for Path A completion");
}
} // namespace foefights

int main()
{
    try
    {
        rules();
        challengeAndTurns();
        downedAndBackToTheWorld();
        gettingUpInAFight();
        restAndRepeatedDowns();
        watchingJoiningFleeing();
        aTimidResidentRuns();
        downedIsSaved();
        facingAndTruce();
        theSword();
        storyWatchedFightEvents();
        gearTiers();
        spikedCollar();
        theFlame();
        giftFamilies();
        crawling();
        smiths();
        barsFillInRealTime();
        paceAndStamina();
        restAndCombatInjuries();
        threePartTurns();
        dodgingTheFire();
        playtestFixes();
        dueTerms();
        sparring();
        planningAhead();
        guardAndShove();
        armourInFights();
        sneak::noticing();
        sneak::ambushAResident();
        sneak::inTheWorld();
        sneak::aBanditStalks();
        aiming();
        sneak::fightStart();
        sneak::sneakingInOnAResident();
        devConsoleFights();
        fightTally();
        devConsoleTeamFight();
        foefights::storyFoes();
        foefights::afterReview();
        foefights::hemlockUnwinnable();
    }
    catch (const std::exception& e)
    {
        std::cerr << "FAILED after " << checks << " checks: " << e.what() << "\n";
        return 1;
    }
    std::cout << "Battle tests passed: " << checks << " checks.\n";
    return 0;
}
