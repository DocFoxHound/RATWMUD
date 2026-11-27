// Poses and emotions (Docs/Design/87-poses-and-emotions.md): the states as the GUI paints them, the gait for a pace,
// the emotion a player chooses (checked, sent to everyone who sees the wolf, kept across a save), and the brief poses
// (/playful, /rollover) that last only while standing still.
#include "RatwGame.h"
#include "RatwPose.h"
#include "RatwWire.h"

#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unistd.h>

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

struct Client final : game::Connection
{
    std::vector<json::Value> events, snapshots;
    sections::Cache cache;
    void event(const std::string& text) override
    {
        json::Value v;
        std::string error;
        expect(json::parse(text, v, error), "events are JSON: " + error);
        events.push_back(v);
    }
    void snapshot(const std::string& text) override
    {
        json::Value v;
        std::string error;
        expect(json::parse(text, v, error), "snapshots are JSON: " + error);
        expect(sections::fill(v, cache), "a snapshot can be filled from what the client holds");
        snapshots.push_back(v);
    }
    void motion(const json::Value&) override {}
    bool allowsLocalCredentials() const override { return true; }
    std::string said() const
    {
        std::string all;
        for (const auto& e : events)
            all += e.string("text") + "\n";
        return all;
    }
    // The wolf with this id in the latest snapshot (itself as `self`), or null.
    const json::Value* seen(const std::string& id) const
    {
        if (snapshots.empty())
            return nullptr;
        const auto& s = snapshots.back();
        if (s["self"].string("id") == id)
            return &s["self"];
        for (const auto& e : s.array("entities"))
            if (e.string("id") == id)
                return &e;
        return nullptr;
    }
};

std::string cmd(std::initializer_list<std::pair<const char*, json::Value>> fields)
{
    auto o = json::Value::object();
    for (const auto& [k, v] : fields)
        o.add(k, v);
    return json::dump(o);
}

void run(game::Game& g, std::initializer_list<Client*> clients, double seconds)
{
    for (double t = 0; t < seconds; t += .05)
    {
        g.tick(.05);
        for (auto* c : clients)
            if (!c->snapshots.empty())
                g.acknowledge(c, c->snapshots.back().number("revision"), false);
    }
}

void theStates()
{
    Entity e;
    e.id = "w";
    e.posture = "standing";
    expect(pose::of(e, false, 0) == "standing", "still and standing: standing");
    // The gait is the pace's (owner's rule): walking 0-3, jogging 4-6, running 7-9, sprinting at 10 only.
    e.velocity = {1, 0};
    const std::pair<int, const char*> gaits[] = {{0, "walking"}, {1, "walking"}, {3, "walking"}, {4, "jogging"}, {6, "jogging"},
                                                 {7, "running"}, {9, "running"}, {10, "sprinting"}};
    for (const auto& [pace, want] : gaits)
    {
        e.pace = pace;
        expect(pose::of(e, false, 0) == want, "pace " + std::to_string(pace) + " is " + want + ", not " + pose::of(e, false, 0));
    }
    // The pace it really makes: exhausted is a walk, a heavy load caps it, a bad limp stops the sprint.
    e.exhausted = true;
    expect(pose::of(e, false, 0) == "walking", "exhausted: walking whatever the pace asked");
    e.exhausted = false;
    e.loadPace = 5;
    expect(pose::of(e, false, 0) == "jogging", "a heavy load: the pace it allows");
    e.loadPace = 10;
    e.hurt = 80;
    expect(pose::of(e, false, 0) == "running", "limping badly: no sprint");
    e.hurt = 0;
    e.velocity = {};
    e.path.push_back({3, 3});
    expect(pose::of(e, false, 0) == "sprinting", "walking a path counts as moving");
    e.path.clear();
    // Walked by its own page (doc 31): moving while its poses move it, though its velocity lasts only to the next tick.
    e.clientWalks = true;
    e.clientMovedAt = 20;
    e.pace = 5;
    expect(pose::of(e, false, 20.1) == "jogging", "walked by its page: moving while its poses move it");
    expect(pose::of(e, false, 20 + pose::MovingSeconds + .05) == "standing", "and standing once they stop");
    e.clientWalks = false;
    expect(pose::of(e, false, 20.1) == "standing", "(only a wolf its page walks)");
    e.pace = 10;
    // Postures.
    e.posture = "sitting";
    expect(pose::of(e, false, 0) == "sitting", "sitting");
    e.posture = "crouching";
    expect(pose::of(e, false, 0) == "stalking", "crouching still: stalking");
    e.velocity = {.5, 0};
    expect(pose::of(e, false, 0) == "stalking", "and sneaking along");
    e.velocity = {};
    e.posture = "lying";
    expect(pose::of(e, false, 0) == "lying", "lying");
    expect(pose::of(e, true, 0) == "sleeping", "lying asleep: sleeping");
    e.posture = "rising";
    e.postureTarget = "standing";
    expect(pose::of(e, false, 0) == "standing", "rising: what it rises to");
    e.posture = "standing";
    e.postureTarget.clear();
    // Downed or dead: knocked out, whatever else.
    e.downedLeft = 30;
    expect(pose::of(e, true, 0) == "knocked_out", "downed: knocked out");
    e.downedLeft = 0;
    e.dead = true;
    e.velocity = {1, 0};
    expect(pose::of(e, false, 0) == "knocked_out", "dead: knocked out");
    e.dead = false;
    e.velocity = {};
    // A gesture: only standing still where it began, until it ends.
    e.gesture = "playful";
    e.gestureUntil = 10;
    e.gestureAt = e.position;
    expect(pose::of(e, false, 5) == "playful", "the play-bow while it lasts");
    expect(pose::of(e, false, 11) == "standing", "and not after");
    e.position.x += 1;
    expect(pose::of(e, false, 5) == "standing", "nor once it has moved off");
    e.position.x -= 1;
    e.posture = "sitting";
    expect(pose::of(e, false, 5) == "sitting", "nor sitting");
    e.posture = "standing";
    e.gesture = "roll";
    expect(pose::of(e, false, 5) == "roll", "rolling over");
    // The emotions.
    for (const char* ok : {"neutral", "happy", "sad", "angry", "scared", "dominant", "threatening", "hurt", "tired", "surprised"})
        expect(pose::validEmotion(ok), std::string(ok) + " is an emotion");
    for (const char* no : {"", "angry_scared", "ANGRY", "playful", "joyful"})
        expect(!pose::validEmotion(no), std::string("'") + no + "' is not");
}

void theWireKeepsIt()
{
    Entity e;
    e.id = "player-x";
    e.name = "X";
    e.emotion = "threatening";
    const auto saved = wire::persistEntity(e, 0);
    expect(saved.string("emotion") == "threatening", "saved with the character");
    expect(wire::readEntity(saved).emotion == "threatening", "and read back");
    expect(wire::entity(e, 0).string("emotion") == "threatening", "sent with the wolf");
    e.emotion.clear();
    expect(!wire::entity(e, 0).has("emotion"), "neutral is left out");
    auto odd = wire::persistEntity(e, 0);
    odd.set("emotion", "furious");
    expect(wire::readEntity(odd).emotion.empty(), "an emotion it doesn't know reads as neutral");
    odd.set("emotion", "neutral");
    expect(wire::readEntity(odd).emotion.empty(), "and so does 'neutral'");
}

void inTheGame()
{
    game::Options o;
    o.tiesOptional = true;
    o.hiddenNames = false;
    o.devIdentity = true;
    game::Game g(o);
    std::string problem;
    expect(g.start(problem), "the demo world starts: " + problem);
    Client ash, bo;
    ash.id = 1;
    bo.id = 2;
    g.connect(&ash);
    g.connect(&bo);
    g.command(&ash, cmd({{"type", "hello"}, {"id", "ash"}, {"name", "Ash"}}));
    g.command(&bo, cmd({{"type", "hello"}, {"id", "bo"}, {"name", "Bo"}}));
    const std::string a = ash.entityId, b = bo.entityId;
    expect(!a.empty() && !b.empty(), "two wolves enter");
    auto* wolfA = g.world().entity(a);
    auto* wolfB = g.world().entity(b);
    wolfB->cellId = wolfA->cellId;
    wolfB->position = {wolfA->position.x + 1.5, wolfA->position.y};
    run(g, {&ash, &bo}, .5);
    expect(ash.seen(a) && ash.seen(a)->string("pose") == "standing" && !ash.seen(a)->has("emotion"),
           "a new wolf stands, neutral");
    // An emotion: its own, and everyone who sees it.
    g.command(&ash, cmd({{"type", "emotion"}, {"emotion", "angry"}}));
    run(g, {&ash, &bo}, .5);
    expect(wolfA->emotion == "angry", "chosen");
    expect(ash.seen(a)->string("emotion") == "angry", "its own snapshot says so");
    expect(bo.seen(a) && bo.seen(a)->string("emotion") == "angry" && bo.seen(a)->string("pose") == "standing",
           "and another who sees it");
    // A wrong one is refused, and the last kept.
    g.command(&ash, cmd({{"type", "emotion"}, {"emotion", "angry_scared"}}));
    expect(wolfA->emotion == "angry" && ash.said().find("no such mood") != std::string::npos, "an unknown emotion refused");
    // Never changed by the game: hurt and tired as they may be, it stays what was chosen.
    wolfA->hurt = 60;
    wolfA->stamina = 3;
    run(g, {&ash, &bo}, .3);
    expect(wolfA->emotion == "angry" && ash.seen(a)->string("emotion") == "angry", "hurt and tired, still angry: only the player changes it");
    wolfA->hurt = 0;
    wolfA->stamina = 100;
    // Sitting, and the gait at a pace, as others see it.
    g.command(&ash, cmd({{"type", "action"}, {"action", "sit"}}));
    run(g, {&ash, &bo}, .5);
    expect(bo.seen(a)->string("pose") == "sitting", "sitting, seen by another");
    g.command(&ash, cmd({{"type", "action"}, {"action", "stand"}}));
    run(g, {&ash, &bo}, 1.2);
    g.command(&ash, cmd({{"type", "pace"}, {"pace", 10}}));
    g.command(&ash, cmd({{"type", "move"}, {"x", 1}, {"y", 0}}));
    run(g, {&ash, &bo}, .3);
    expect(ash.seen(a)->string("pose") == "sprinting", "moving at pace 10: sprinting (" + ash.seen(a)->string("pose") + ")");
    expect(!bo.seen(a) || bo.seen(a)->string("pose") == "sprinting", "and so to another (who sees only the gait, not the pace)");
    expect(!bo.seen(a) || !bo.seen(a)->has("pace"), "others aren't sent the pace itself");
    g.command(&ash, cmd({{"type", "stop"}}));
    g.command(&ash, cmd({{"type", "move"}, {"x", 0}, {"y", 0}}));
    run(g, {&ash, &bo}, .5);
    // A brief pose: refused moving, held standing still, gone when it moves.
    g.command(&ash, cmd({{"type", "gesture"}, {"gesture", "playful"}}));
    run(g, {&ash, &bo}, .3);
    expect(ash.seen(a)->string("pose") == "playful", "the play-bow (" + ash.seen(a)->string("pose") + ")");
    g.command(&ash, cmd({{"type", "move"}, {"x", 1}, {"y", 0}}));
    run(g, {&ash, &bo}, .3);
    g.command(&ash, cmd({{"type", "move"}, {"x", 0}, {"y", 0}}));
    g.command(&ash, cmd({{"type", "stop"}}));
    run(g, {&ash, &bo}, .5);
    expect(ash.seen(a)->string("pose") == "standing", "moving ends it");
    g.command(&ash, cmd({{"type", "gesture"}, {"gesture", "roll"}}));
    run(g, {&ash, &bo}, pose::GestureSeconds + .5);
    expect(ash.seen(a)->string("pose") == "standing", "and so does time");
    g.command(&ash, cmd({{"type", "action"}, {"action", "lay"}}));
    run(g, {&ash, &bo}, .3);
    g.command(&ash, cmd({{"type", "gesture"}, {"gesture", "roll"}}));
    expect(ash.said().find("Stand still first.") != std::string::npos, "not lying down");
    g.command(&ash, cmd({{"type", "gesture"}, {"gesture", "backflip"}}));
    expect(ash.said().find("There's no such pose.") != std::string::npos, "nor a pose it doesn't know");
    // Neutral clears it.
    g.command(&ash, cmd({{"type", "emotion"}, {"emotion", "neutral"}}));
    run(g, {&ash, &bo}, .3);
    expect(wolfA->emotion.empty() && !ash.seen(a)->has("emotion"), "neutral clears it");
}

void keptAcrossASave()
{
    const std::string path = "/tmp/ratw-pose-test-" + std::to_string(::getpid()) + ".json";
    std::remove(path.c_str());
    std::string id;
    {
        game::Options o;
        o.tiesOptional = true;
        o.hiddenNames = false;
        o.savePath = path;
        game::Game g(o);
        std::string problem;
        expect(g.start(problem), "starts with a file save: " + problem);
        Client c;
        c.id = 4;
        g.connect(&c);
        g.command(&c, cmd({{"type", "auth_register"}, {"username", "fern"}, {"password", "a long enough password"}}));
        g.settle();
        auto appearance = json::Value::object();
        appearance.add("species", "timber"); appearance.add("sex", "female"); appearance.add("stature", "average");
        appearance.add("pattern", "solid"); appearance.add("baseColor", 1); appearance.add("gradientColor", 1);
        appearance.add("markingColor", 1); appearance.add("gradientAmount", .2); appearance.add("patternAmount", .2);
        g.command(&c, cmd({{"type", "character_create"}, {"name", "Fern"}, {"age", 30}, {"appearance", appearance}, {"commandId", "f1"}}));
        g.settle();
        expect(!c.events.empty(), "a lobby answer");
        json::Value lobby;
        for (auto it = c.events.rbegin(); it != c.events.rend(); ++it)
            if (it->string("type") == "lobby")
            {
                lobby = *it;
                break;
            }
        id = lobby.array("characters")[0].string("id");
        g.command(&c, cmd({{"type", "character_enter"}, {"id", id}}));
        g.settle();
        g.command(&c, cmd({{"type", "emotion"}, {"emotion", "surprised"}}));
        expect(g.world().entity(id) && g.world().entity(id)->emotion == "surprised", "chosen");
        g.disconnect(&c);
        g.save();
    }
    game::Options o;
    o.tiesOptional = true;
    o.hiddenNames = false;
    o.savePath = path;
    game::Game again(o);
    std::string problem;
    expect(again.start(problem), "a second server starts from the file: " + problem);
    expect(again.characters().count(id) && again.characters().at(id).emotion == "surprised", "the emotion is kept across a save");
    std::remove(path.c_str());
}
} // namespace

int main()
{
    try
    {
        theStates();
        theWireKeepsIt();
        inTheGame();
        keptAcrossASave();
    }
    catch (const std::exception& e)
    {
        std::cerr << "FAILED: " << e.what() << "\n";
        return 1;
    }
    std::cout << "pose tests passed (" << checks << " checks)\n";
    return 0;
}
