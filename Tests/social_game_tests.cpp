// The individual social game (Docs/Design/32-parties-chapters-factions.md, Part 1): actions at half weight, a party's
// own scene, Gold Stars, Stories and Story Stars in the ledger (Core/RatwSocialCore.h); then through the game: the
// scene a player sees, a star given, regard and a private note in Look, a name about town, and a restart.
#include "RatwFactionMissions.h"
#include "RatwGame.h"
#include "RatwOrigins.h"
#include "RatwSocialCore.h"

#include <cmath>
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

json::Value parsed(const std::string& text)
{
    json::Value v;
    std::string error;
    expect(json::parse(text, v, error), "JSON: " + error);
    return v;
}

const char* const Lines[] = {
    "The river rose in the night and took the lower bridge with it, so we came the long way round by the mill.",
    "Then you will have seen the miller's dog, the grey one that guards the ford and barks at every passing cart.",
    "We did, and it followed us halfway to the crossroads before it lost interest and wandered back home again.",
    "That dog has walked that road longer than I have been alive, and it still thinks the whole valley is its own.",
    "Perhaps it is right; the miller certainly behaves as though the valley answers to him and his bad-tempered dog.",
    "He lent us his cart once when the rain came, so I will not hear a word against him, whatever his temper.",
};

// A two-wolf exchange that qualifies (two turns, 35 words and a reply each), in `cell`, said as `party` ("" for none).
std::string converse(SocialLedger& l, const std::string& a, const std::string& b, double at, std::uint64_t& event,
                     const std::string& cell = "tavern", const std::string& party = {})
{
    for (int i = 0; i < 6; ++i)
    {
        const auto& who = i % 2 ? b : a;
        const auto& other = i % 2 ? a : b;
        SocialPost p{event++, at + i * 5, who, cell, 21, false, std::hash<std::string>{}(Lines[i]) + event, {}, party};
        l.record(p, {who, other});
    }
    for (const auto& [id, s] : l.sessions)
        if (s.ended == 0 && s.members.count(a))
            return id;
    return {};
}

// ------------------------------------------------------------------ The ledger alone

void actionsAndPartyScenes()
{
    const auto evidence = roleplayEvidence(parsePost("/action leans in close and listens to every word."));
    expect(evidence.words == 0 && evidence.actionWords == 8, "an action's words are counted apart (" +
                                                                 std::to_string(evidence.actionWords) + ")");
    expect(roleplayEvidence(parsePost("/me is tired")).actionWords == 0, "a state set with /me counts for nothing");
    SocialLedger l;
    std::uint64_t event = 1;
    // Party mates in earshot: their own scene at once, no A-B-A.
    SocialPost first{event++, 100, "ada", "tavern", 12, false, 11, {}, "party-1"};
    l.record(first, {"ada", "bo"});
    expect(l.sessions.size() == 1 && l.sessions.begin()->second.party == "party-1", "a party scene opens on the first line");
    // Strangers talking in the same room don't join it, and don't make it theirs.
    l.record({event++, 103, "cy", "tavern", 12, false, 12, {}, ""}, {"cy", "di"});
    l.record({event++, 106, "di", "tavern", 12, false, 13, {}, ""}, {"di", "cy"});
    l.record({event++, 109, "cy", "tavern", 12, false, 14, {}, ""}, {"cy", "di"});
    int cellScenes = 0;
    for (const auto& [id, s] : l.sessions)
        cellScenes += s.party.empty() && s.members.count("cy") && !s.members.count("ada");
    expect(cellScenes == 1 && !l.sessions.begin()->second.members.count("cy"), "the room's own scene forms apart from the party's");
    // A party's scene starts Private (doc 51): a stranger answering the party doesn't join it.
    std::string partyScene;
    for (const auto& [id, s] : l.sessions)
        if (s.party == "party-1")
            partyScene = id;
    expect(l.sessions[partyScene].openness == "private", "a party's scene starts private");
    l.record({event++, 112, "ada", "tavern", 12, false, 15, {}, "party-1"}, {"ada", "bo", "ed"});
    l.record({event++, 115, "ed", "tavern", 12, false, 16, {}, ""}, {"ed", "ada"});
    expect(!l.sessions[partyScene].members.count("ed"), "private: someone answering the party stays out of it");
    // Made Open, it takes one who answers a member (heard them lately, and is heard by them).
    expect(l.setOpenness("ada", partyScene, "open", 140).ok, "Ada opens it");
    l.record({event++, 141, "ada", "tavern", 12, false, 17, {}, "party-1"}, {"ada", "bo", "fi"});
    l.record({event++, 144, "fi", "tavern", 12, false, 18, {}, ""}, {"fi", "ada"});
    expect(l.sessions[partyScene].members.count("fi"), "open: someone answering the party joins its scene");
}

// A fight is a scene of its own (doc 33): those who talk it through are paid a scene's ordinary pay (the user,
// 2026-10-07, doc 51), and each may give a Gold Star to each of the others.
void fightScenes()
{
    SocialLedger l;
    std::uint64_t event = 1;
    const double t = 5000;
    for (const char* who : {"ada", "bo", "cy"})
        l.joinFight("b1", "field", who, t);
    const auto scene = SocialLedger::fightScene("b1");
    expect(l.sessions.count(scene) && l.sessions[scene].members.size() == 3 && SocialLedger::isFight(l.sessions[scene]),
           "the fight's scene has its fighters in it from the start");
    // Ada and Bo talk it through (their words carry the fight's tag); Cy fights in silence.
    const auto talk = converse(l, "ada", "bo", t + 1, event, "field", SocialLedger::fightTag("b1"));
    expect(talk == scene, "their words are the fight's scene, not a scene of their own");
    expect(l.endFor("ada", t + 50) == 0 && l.sessions[scene].ended == 0, "a fight's scene ends with the fight, not a scene-end");
    l.settleFight("b1", {"ada", "bo", "cy"}, t + 60);
    const int talked = 20;
    expect(l.paidFor("ada", scene) == talked && l.paidFor("bo", scene) == talked,
           "talking it through: a scene's ordinary pay: " + std::to_string(l.paidFor("ada", scene)));
    expect(l.paidFor("cy", scene) == 0 && l.receiptsOf("cy").size() == 1,
           "fighting in silence pays no social XP (it teaches fighting: doc 49), but leaves a receipt, so stars still come");
    expect(l.settleFight("b1", {"ada"}, t + 70) == 0 && l.paidFor("ada", scene) == talked, "never paid twice");
    // Stars: one to each of the others, as many as took part.
    expect(l.star("cy", "ada", scene, t + 80).ok && l.star("cy", "bo", scene, t + 81).ok, "Cy stars both of them");
    expect(!l.star("cy", "ada", scene, t + 82).ok, "but each only once");
    expect(l.star("ada", "cy", scene, t + 83).ok, "and the silent fighter can be starred too");
    // One who took no part in it (fewer than two turns, no words) is not paid.
    SocialLedger m;
    m.joinFight("b2", "field", "di", t);
    m.joinFight("b2", "field", "ed", t);
    m.settleFight("b2", {"di"}, t + 30);
    expect(m.receiptsOf("di").size() == 1 && m.receiptsOf("ed").empty(), "only those who took their turns have the fight's receipt");
}

// Working together is a scene of its own (doc 53, 2.2): its members in it from the start; those who talk it through are
// paid when the work ends, and working in silence pays nothing.
void workScenes()
{
    SocialLedger l;
    std::uint64_t event = 1;
    const double t = 7000;
    for (const char* who : {"ada", "bo", "cy"})
        l.joinWork("j1", "wilds", who, t);
    const auto scene = SocialLedger::workScene("j1");
    expect(l.sessions.count(scene) && l.sessions[scene].members.size() == 3 && SocialLedger::isWork(l.sessions[scene]) &&
               l.sessions[scene].openness == "open",
           "the work's scene, open, with its members in it from the start");
    const auto talk = converse(l, "ada", "bo", t + 1, event, "wilds", SocialLedger::workTag("j1"));
    expect(talk == scene, "their words while working are the work's scene");
    l.settleWork("j1", t + 60);
    expect(l.paidFor("ada", scene) == 20 && l.paidFor("bo", scene) == 20, "talking it through pays: " + std::to_string(l.paidFor("ada", scene)));
    expect(l.paidFor("cy", scene) == 0, "working in silence pays nothing");
    expect(l.settleWork("j1", t + 70) == 0 && l.paidFor("ada", scene) == 20, "never paid twice");
}

// Openness, joining and knocking (doc 51, Phase 3), in the ledger alone.
void opennessJoiningAndKnocking()
{
    std::uint64_t event = 1;
    const auto post = [&](SocialLedger& l, const std::string& who, double at, std::vector<std::string> hearers) {
        l.record({event++, at, who, "tavern", 12, false, event * 7919, {}, ""}, hearers);
    };
    // A room scene starts Open; Join lets one in, and their next line counts at once, heard or not.
    SocialLedger l;
    const auto scene = converse(l, "ada", "bo", 1000, event);
    expect(l.sessions[scene].openness == "open", "a room scene starts open");
    expect(l.join("cy", scene, 1040).ok, "Cy joins it");
    post(l, "cy", 1041, {"cy"});
    expect(l.sessions[scene].members.count("cy"), "Join: the next line counts, with no A-B-A");
    expect(l.scenesOf("cy").count(scene), "and the index has her in it");
    // Knock: a line heard by its wolves doesn't join it; a knock let in does; turned away waits five minutes.
    expect(!l.setOpenness("ada", scene, "ajar", 1050).ok, "open, knock or private");
    expect(!l.setOpenness("di", scene, "private", 1050).ok, "only its wolves change it");
    expect(l.setOpenness("ada", scene, "private", 1045).ok, "the first change, any time");
    expect(!l.setOpenness("bo", scene, "knock", 1060).ok, "the next not within 30 s of it");
    expect(l.setOpenness("ada", scene, "knock", 1076).ok && l.sessions[scene].openness == "knock", "Ada makes it knock to join");
    expect(!l.join("di", scene, 1051).ok, "no Join on a Knock scene");
    post(l, "di", 1052, {"di", "ada", "bo"});
    expect(!l.sessions[scene].members.count("di"), "heard by its wolves, Di still isn't in it");
    expect(l.knock("di", scene, 1053).ok && !l.knock("di", scene, 1054).ok, "Di knocks, once");
    expect(l.refuse("bo", scene, "di", 1055).ok, "Bo: not now");
    expect(!l.knock("di", scene, 1056).ok && !l.knock("di", scene, 1055 + 299).ok, "turned away: no knocking for five minutes");
    expect(l.knock("di", scene, 1055 + 301).ok, "then a knock again");
    expect(l.admit("ada", scene, "di", 1360).ok, "Ada lets her in");
    post(l, "di", 1362, {"di", "ada"});
    expect(l.sessions[scene].members.count("di"), "let in: her next line counts");
    expect(l.knock("ed", scene, 1400).ok && !l.admit("ada", scene, "ed", 1400 + 121).ok, "a knock lapses after two minutes");
    // Private: no Join, no knock, nobody by themselves.
    expect(l.setOpenness("bo", scene, "private", 1500).ok, "Bo makes it private");
    expect(!l.join("fi", scene, 1501).ok && !l.knock("fi", scene, 1502).ok, "private: no Join, no knock");
    // Several scenes in one place: two strangers beside the private one make their own.
    post(l, "fi", 1503, {"fi", "gu"});
    post(l, "gu", 1506, {"gu", "fi"});
    post(l, "fi", 1509, {"fi", "gu", "ada"});
    int scenesHere = 0;
    for (const auto& sid : l.openIn("tavern"))
        scenesHere += l.sessions[sid].ended == 0;
    expect(scenesHere == 2 && !l.sessions[scene].members.count("fi"), "two scenes in the tavern; the private one keeps to itself");
    // A copy, as a load makes one: indexes rebuilt, routing as before.
    SocialLedger copy;
    copy.sessions = l.sessions;
    copy.reindexScenes();
    expect(copy.scenesOf("ada").count(scene) && copy.openIn("tavern").size() == 2, "indexes rebuilt from the scenes");
    // Ended scenes are kept eight days (players are told seven), then let go; each member's last ended scene is known.
    l.settle(scene, 2000);
    expect(l.lastEnded("ada") == scene && !l.scenesOf("ada").count(scene) && !l.openIn("tavern").count(scene), "ended: out of the indexes");
    l.tick(2000 + 8 * 86400 - 10);
    expect(l.sessions.count(scene), "kept for eight days");
    l.tick(2000 + 8 * 86400 + 10);
    expect(!l.sessions.count(scene) && l.lastEnded("ada").empty(), "then let go");
}

void leavingAScene()
{
    SocialLedger l;
    std::uint64_t event = 1;
    double t = 1000;
    const auto scene = converse(l, "ada", "bo", t, event);
    // Cy says a few words in it and goes.
    l.record({event++, t + 40, "cy", "tavern", 6, false, 77, {}, {}}, {"cy", "ada", "bo"});
    expect(l.sessions[scene].members.count("cy"), "Cy is in the scene");
    int paid = -1;
    expect(l.leave("cy", scene, t + 45, &paid) && paid == 0 && l.paidFor("cy", scene) == 0, "Cy steps out with nothing");
    expect(l.leave("ada", scene, t + 50, &paid) && paid == 20 && l.paidFor("ada", scene) == 20,
           "Ada steps out, qualified with Bo: paid at once");
    expect(l.sessions[scene].ended == 0, "the scene carries on without her");
    expect(!l.leave("ada", scene, t + 51), "she can't step out twice");
    const int words = l.sessions[scene].members["ada"].words;
    l.record({event++, t + 60, "ada", "tavern", 21, false, 99, {}, {}}, {"ada", "bo"});
    expect(l.sessions[scene].members["ada"].words == words, "her words count no more there");
    l.settle(scene, t + 100);
    expect(l.paidFor("bo", scene) == 20, "Bo is paid when it ends: Ada's part still counts for the scene");
    int receipts = 0;
    for (const auto& e : l.entries)
        receipts += e.actor == "ada" && e.session == scene;
    expect(receipts == 1, "and Ada isn't paid twice");
    l.joinFight("b1", "tavern", "ada", t + 200);
    expect(!l.leave("ada", SocialLedger::fightScene("b1"), t + 201), "no stepping out of a fight's scene");
    expect(!l.leave("ada", "no-such-scene", t + 202), "nor out of one that isn't there");
}

void starsAndStories()
{
    SocialLedger l;
    std::uint64_t event = 1;
    double t = 1000;
    const auto one = converse(l, "ada", "bo", t, event);
    expect(!one.empty(), "a scene forms");
    l.settle(one, t + 100);
    expect(l.paidFor("ada", one) == 20 && l.paidFor("bo", one) == 20, "both are paid for it");
    expect(!l.star("ada", "ada", one, t + 110).ok, "no star for oneself");
    expect(!l.star("cy", "ada", one, t + 110).ok, "only those who took part give stars");
    const auto star = l.star("ada", "bo", one, t + 110);
    expect(star.ok && star.amount == 2, "a Gold Star: up to 2");
    expect(!l.star("ada", "bo", one, t + 120).ok, "one star a scene");
    // Stories: begun, agreed, carried on, told.
    const auto proposed = l.propose("ada", one, "The Long Way Round", t + 130);
    expect(proposed.ok && l.stories[proposed.message].state == "pending", "a Story waits for the others' word");
    expect(!l.propose("bo", one, "Again", t + 131).ok, "a scene belongs to one Story");
    expect(l.approve("bo", proposed.message, t + 140).ok && l.stories[proposed.message].state == "active", "two thirds agree: under way");
    expect(!l.close("ada", proposed.message, t + 150).ok, "a Story needs two scenes");
    t += 4000;                              // (Out of the first scene's window.)
    const auto two = converse(l, "bo", "ada", t, event);
    l.settle(two, t + 100);
    expect(!l.extend("bo", proposed.message, two, t + 110).ok, "only whoever began it carries it on");
    expect(l.extend("ada", proposed.message, two, t + 110).ok, "Ada carries it on");
    const int before = l.points["ada"];
    const auto closed = l.close("ada", proposed.message, t + 120);
    const int paid = l.paidFor("ada", one) + l.paidFor("ada", two);
    expect(closed.ok && l.points["ada"] - before == paid / 4 + 1, "told: a quarter of what the scenes paid, and one for continuing");
    const auto storyStar = l.storyStar("bo", "ada", proposed.message, t + 130);
    expect(storyStar.ok && storyStar.amount >= 1, "a Story Star");
    expect(!l.storyStar("bo", "ada", proposed.message, t + 131).ok, "one a Story");
    // A Story nobody agrees to lapses after a day.
    const auto three = converse(l, "ada", "cy", t + 9000, event);
    l.settle(three, t + 9100);
    const auto lonely = l.propose("ada", three, "Unagreed", t + 9200);
    l.tick(t + 9200 + 86401);
    expect(l.stories[lonely.message].state == "expired", "unagreed for a day, it lapses");
    expect(socialTitle(1) == "Stranger" && socialTitle(3) == "Known" && socialTitle(5) == "Familiar Face" && socialTitle(12) == "Notable",
           "titles by level");
}

// ------------------------------------------------------------------ Through the game

struct Client final : game::Connection
{
    std::vector<json::Value> events, snapshots;
    sections::Cache cache;
    void event(const std::string& text) override { events.push_back(parsed(text)); }
    void snapshot(const std::string& text) override
    {
        auto v = parsed(text);
        expect(sections::fill(v, cache), "a snapshot can be filled");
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
    const json::Value* last(const std::string& type) const
    {
        for (auto it = events.rbegin(); it != events.rend(); ++it)
            if (it->string("type") == type)
                return &*it;
        return nullptr;
    }
    const json::Value& social() const { return snapshots.back()["self"]["social"]; }
};

std::string cmd(std::initializer_list<std::pair<const char*, json::Value>> fields)
{
    auto o = json::Value::object();
    for (const auto& [k, v] : fields)
        o.add(k, v);
    return json::dump(o);
}

struct Two
{
    game::Game g;
    Client ada, bo;
    explicit Two(game::Options o) : g(o)
    {
        std::string problem;
        expect(g.start(problem), "starts: " + problem);
        ada.id = 1;
        bo.id = 2;
        g.connect(&ada);
        g.connect(&bo);
        g.command(&ada, cmd({{"type", "hello"}, {"id", "ada"}, {"name", "Ada"}}));
        g.command(&bo, cmd({{"type", "hello"}, {"id", "bo"}, {"name", "Bo"}}));
        auto* a = g.world().entity(ada.entityId);
        auto* b = g.world().entity(bo.entityId);
        b->cellId = a->cellId;
        b->position = {a->position.x + 1.2, a->position.y};
        tick(.5);
    }
    void tick(double seconds)
    {
        for (double t = 0; t < seconds; t += .05)
        {
            g.tick(.05);
            for (auto* c : {&ada, &bo})
                if (!c->snapshots.empty())
                    g.acknowledge(c, c->snapshots.back().number("revision"), false);
        }
    }
    void say(Client& c, const std::string& text, const char* channel = "")
    {
        g.command(&c, cmd({{"type", "chat"}, {"text", text}, {"channel", channel}}));
        tick(2.2);
    }
};

game::Options options(const std::string& save = {})
{
    game::Options o;
    o.devIdentity = true;
    o.hiddenNames = false;
    o.forkSnapshots = false;
    if (!save.empty())
        o.savePath = save;
    return o;
}

void aSceneSeenAndStarred(const std::string& save)
{
    std::remove(save.c_str());
    {
        Two t(options(save));
        t.g.command(&t.ada, cmd({{"type", "action"}, {"action", "invite"}, {"target", t.bo.entityId}}));
        t.g.command(&t.bo, cmd({{"type", "party"}, {"verb", "accept"}}));
        t.tick(.3);
        // Two rounds each: the ledger takes one line a wolf every two real seconds.
        for (int i = 0; i < 4; ++i)
        {
            if (i == 2)
                ::usleep(2100000);
            t.say(i % 2 ? t.bo : t.ada, std::string("\"") + Lines[i] + "\"", "party");
        }
        t.tick(2.2);
        const auto& scene = t.ada.social()["scene"];
        expect(scene.boolean("party") && scene.array("with").size() == 1 && scene.number("turns") >= 2,
               "Ada sees she is in her party's scene, with Bo: " + json::dump(t.ada.social()) + "\n" + t.ada.said());
        expect(t.ada.social().string("title") == "Stranger", "and her title");
        const auto& scenes = t.ada.social().array("scenes");
        expect(scenes.size() == 1 && scenes[0].boolean("next") && !scenes[0].boolean("fight") && !scenes[0].boolean("quiet") &&
                   scenes[0].number("endsIn") > 1700 && scenes[0].number("needTurns") == 0 && scenes[0].number("needWords") == 0 &&
                   !scenes[0].boolean("needReply") && scenes[0].number("othersShaped") == 1,
               "the scenes she is in: where her words go, what she still needs, when it ends: " + json::dump(t.ada.social()));
        t.g.command(&t.ada, cmd({{"type", "social"}, {"verb", "leave"}, {"session", "no-such-scene"}}));
        expect(t.ada.said().find("You aren't in that scene.") != std::string::npos, "stepping out of a scene she isn't in");
        t.g.command(&t.ada, cmd({{"type", "action"}, {"action", "session_end"}}));
        t.tick(2.2);
        expect(t.ada.said().find("The scene ends. +20 social.") != std::string::npos, "it ends, and pays:\n" + t.ada.said());
        const auto& ended = t.ada.social()["ended"];
        expect(ended.number("xp") == 20 && ended.array("starTargets").size() == 1 && ended.boolean("storyable"),
               "she may star Bo, and begin a Story");
        t.g.command(&t.ada, cmd({{"type", "social"}, {"verb", "star"}, {"session", ended.string("id")}, {"target", t.bo.entityId}}));
        t.tick(2.2);
        expect(t.bo.said().find("gives you a Gold Star (+2 social)") != std::string::npos, "Bo gets her star:\n" + t.bo.said());
        expect(t.ada.social()["ended"].array("starTargets").empty(), "and she has given hers");
        t.g.command(&t.ada, cmd({{"type", "social"}, {"verb", "propose"}, {"session", ended.string("id")}, {"name", "The Mill Road"}}));
        t.tick(2.2);
        expect(t.bo.said().find("would make a Story of your scene") != std::string::npos, "Bo is asked to agree");
        const auto& stories = t.bo.social().array("stories");
        expect(stories.size() == 1 && stories[0].string("state") == "pending" && !stories[0].boolean("mine"), "he sees it waiting");
        t.g.command(&t.bo, cmd({{"type", "social"}, {"verb", "approve"}, {"story", stories[0].string("id")}}));
        t.tick(2.2);
        expect(t.ada.social().array("stories")[0].string("state") == "active", "agreed: under way");
        // Look: how a resident regards her, and a note of her own.
        std::string npc;
        for (const auto& [id, e] : t.g.world().entities())
            if (e.npc && !e.transient && e.cellId == t.g.world().entity(t.ada.entityId)->cellId)
                npc = id;
        {
            const auto* a = t.g.world().entity(t.ada.entityId);
            t.g.world().entity(npc)->position = {a->position.x, a->position.y + 1};
            t.g.world().entity(npc)->leaderId = "test-frozen";
        }
        t.g.world().bonds().change(npc, t.ada.entityId, {40, 30, 20, 0, 0}, t.g.world().calendarDays());
        t.g.command(&t.ada, cmd({{"type", "social"}, {"verb", "note"}, {"target", npc}, {"text", "Owes me a favour."}}));
        t.g.command(&t.ada, cmd({{"type", "action"}, {"action", "inspect"}, {"target", npc}}));
        const auto* look = t.ada.last("inspect");
        expect(look && look->string("regard").find("know you") != std::string::npos &&
                   look->string("regard").find("like you") != std::string::npos && look->string("note") == "Owes me a favour.",
               "Look says how they regard her, and shows her note: " + (look ? json::dump(*look) : t.ada.said()));
        // Her name about town.
        t.g.command(&t.ada, cmd({{"type", "social"}, {"verb", "reputation"}}));
        const auto* rep = t.ada.last("reputation");
        expect(rep && !rep->array("lines").empty() && rep->array("lines")[0].asString().find("known to 1 resident") != std::string::npos,
               "her name about town: " + (rep ? json::dump(*rep) : std::string("none")));
        t.g.save();
    }
    {
        Two t(options(save));
        expect(t.ada.social().array("stories").size() == 1 && t.ada.social().array("stories")[0].string("name") == "The Mill Road",
               "the Story survives a restart");
        std::string npc;
        for (const auto& [id, e] : t.g.world().entities())
            if (e.npc && !e.transient && e.cellId == t.g.world().entity(t.ada.entityId)->cellId)
                npc = id;
        {
            const auto* a = t.g.world().entity(t.ada.entityId);
            t.g.world().entity(npc)->position = {a->position.x, a->position.y + 1};
        }
        t.g.command(&t.ada, cmd({{"type", "action"}, {"action", "inspect"}, {"target", npc}}));
        expect(t.ada.last("inspect") && t.ada.last("inspect")->string("note") == "Owes me a favour.", "and so does her note");
        // (22: his scene and Ada's star. A place first visited pays nothing any more: doc 49.)
        expect(t.bo.snapshots.back()["self"].number("socialXp") == 22, "and Bo's star: " + std::to_string(t.bo.snapshots.back()["self"].number("socialXp")));
    }
    std::remove(save.c_str());
}
void expressionBeats()
{
    expect(resolveExpression("angry") == "anger" && resolveExpression("HAPPY") == "happy" &&
               resolveExpression("neutral") == "normal" && resolveExpression("pose").empty(),
           "resolveExpression maps canonical names and aliases, rejects non-emotions");
    const auto multi = parsePost("/happy Henry was glad to see Jerry, but then remembered /angry that he didn't return his game.");
    expect(multi.ok && !multi.bareExpression && multi.expressions.size() == 2 &&
               multi.expressions[0].offset == 0 && multi.expressions[0].emotion == "happy" &&
               multi.expressions[1].emotion == "anger" && multi.expressions[1].offset > 40,
           "parsePost extracts multi-expression beats and strips tags cleanly");
    expect(multi.segments.size() == 1 &&
               multi.segments[0].text == "Henry was glad to see Jerry, but then remembered that he didn't return his game.",
           "cleaned text has no slash tags or double spaces: " + (multi.segments.empty() ? std::string() : multi.segments[0].text));
    const auto bare = parsePost("  /surprised  ");
    expect(bare.ok && bare.bareExpression && bare.segments.empty() &&
               bare.expressions.size() == 1 && bare.expressions[0].emotion == "surprise",
           "bare /emotion parses as a silent expression cue");

    Two t(options(""));
    t.g.command(&t.ada, cmd({{"type", "chat"}, {"channel", "ic"}, {"volume", "speak"},
                             {"text", "/happy Glad to see you, /angry where is my cloak?"}}));
    const auto* heard = t.bo.last("roleplay");
    expect(heard && heard->string("text") == "Glad to see you, where is my cloak?" &&
               heard->array("expressions").size() == 2 &&
               heard->array("expressions")[0].string("emotion") == "happy" &&
               heard->array("expressions")[1].string("emotion") == "anger",
           "server broadcasts cleaned text and structured expression beats to viewers");

    t.g.world().tick(1.0);
    t.g.command(&t.ada, cmd({{"type", "chat"}, {"channel", "ic"}, {"volume", "speak"}, {"text", "/sad"}}));
    const auto* silent = t.bo.last("roleplay");
    expect(silent && silent->boolean("bareExpression") && silent->string("text").empty() &&
               silent->array("expressions").size() == 1 &&
               silent->array("expressions")[0].string("emotion") == "sad",
           "bare expression broadcasts silent expression cue to visible viewers");
}

void landmarkScentAndDiscovery()
{
    Two t(options(""));
    const auto* cairn = t.g.world().landmark("demo_spring_cairn");
    expect(cairn != nullptr && cairn->cellId == "exterior", "demo world includes demo_spring_cairn landmark");

    // 1. Place Ada downwind-ish within scent range of the cairn and verify landmark scent hits & scentCues.
    if (auto* ada = t.g.world().entity("player-ada"))
    {
        ada->cellId = cairn->cellId;
        ada->position = {cairn->x - 14.0, cairn->y};
    }
    const auto hits = t.g.world().landmarkScentHits("player-ada");
    expect(!hits.empty() && hits[0].id == "demo_spring_cairn", "landmarkScentHits detects demo_spring_cairn from 14 tiles away");
    const auto cues = t.g.world().scentCues("player-ada");
    const bool hasLandmarkCue = std::any_of(cues.begin(), cues.end(), [](const ScentCue& c) { return c.landmark; });
    expect(hasLandmarkCue, "scentCues emits an amber landmark compass cue");

    // 2. Move Ada inside the landmark's discovery radius and tick: triggers automatic discovery banner.
    if (auto* ada = t.g.world().entity("player-ada"))
        ada->position = {cairn->x - 2.0, cairn->y};
    t.g.tick(0.5);
    const auto* disc = t.ada.last("discovery");
    expect(disc != nullptr && disc->string("id") == "demo_spring_cairn" && !disc->string("name").empty(),
           "stepping within landmark radius triggers discovery event");
    expect(t.g.world().entity("player-ada")->discoveredLandmarks.count("demo_spring_cairn") == 1,
           "discovered landmark is recorded on the wolf entity");

    // 3. Close-up smell_poi, examine_poi, search_poi all return rich wolf-first text.
    t.g.command(&t.ada, cmd({{"type", "action"}, {"action", "smell_poi"}, {"target", "demo_spring_cairn"}}));
    const auto* smelled = t.ada.last("system");
    expect(smelled && smelled->string("text").find(cairn->name) != std::string::npos &&
               smelled->string("text").find("(scent)") != std::string::npos,
           "smell_poi returns the landmark's deep scent reading");

    t.g.command(&t.ada, cmd({{"type", "action"}, {"action", "examine_poi"}, {"target", "demo_spring_cairn"}}));
    const auto* examined = t.ada.last("system");
    expect(examined && examined->string("text").find(cairn->name) != std::string::npos,
           "examine_poi returns the landmark's visual description");

    t.g.command(&t.ada, cmd({{"type", "action"}, {"action", "search_poi"}, {"target", "demo_spring_cairn"}}));
    const auto* searched = t.ada.last("system");
    expect(searched && searched->string("text").find(cairn->name) != std::string::npos,
           "search_poi returns the landmark's search discovery");

    // 4. Unified scent-interest point for sneaking wolves: crouching wolf 8 tiles upwind is unseen,
    //    but Ada's active /smell sweep catches Bo's scent downwind and yields a rough scent-interest coordinate.
    if (auto* ada = t.g.world().entity("player-ada"); auto* bo = t.g.world().entity("player-bo"))
    {
        ada->cellId = "exterior";
        ada->position = {22.0, 14.0};
        ada->scentSkill = 75.0;
        bo->cellId = "exterior";
        bo->position = {14.0, 14.0};
        bo->posture = "crouching";
        bo->sneakSkill = 90.0;
    }
    expect(!t.g.world().shown("player-ada", "player-bo"), "skilled crouching wolf 8 tiles away is not visually shown");
    const auto pts = t.g.world().scentInterestWolves("player-ada", true);
    expect(!pts.empty() && pts[0].kind == "wolf" &&
               std::hypot(pts[0].x - 14.0, pts[0].y - 14.0) <= 4.2,
           "active scent sweep locates sneaking wolf roughly via unified scent-interest point");

    // 5. Party-shared exploration: Ada & Bo party up; Ada searches demo_spring_cairn while Bo stands nearby -> Bo shares discovery & search event.
    if (auto* ada = t.g.world().entity("player-ada"); auto* bo = t.g.world().entity("player-bo"))
    {
        ada->cellId = cairn->cellId;
        ada->position = {cairn->x - 1.5, cairn->y};
        bo->cellId = cairn->cellId;
        bo->position = {cairn->x - 6.0, cairn->y};
        bo->posture = "standing";
        bo->discoveredLandmarks.erase("demo_spring_cairn");
    }
    t.g.command(&t.ada, cmd({{"type", "party"}, {"verb", "invite"}, {"target", "player-bo"}}));
    t.g.command(&t.bo, cmd({{"type", "party"}, {"verb", "accept"}}));
    t.g.world().takeEvents();
    t.bo.events.clear();
    t.g.command(&t.ada, cmd({{"type", "action"}, {"action", "search_poi"}, {"target", "demo_spring_cairn"}}));
    expect(t.g.world().entity("player-bo")->discoveredLandmarks.count("demo_spring_cairn") == 1,
           "party mate shares landmark discovery automatically");
    const auto evs = t.g.world().takeEvents();
    bool boSearched = false;
    for (const auto& ev : evs)
        if (ev.kind == "poi searched" && ev.actor == "player-bo" && ev.target == "demo_spring_cairn")
            boSearched = true;
    expect(boSearched, "party mate receives poi searched WorldEvent for quest credit");

    // 6. Player-left trail-marks (/mark): Ada leaves a scented trail note; Bo reads it; capped at 3 marks per wolf.
    t.g.command(&t.ada, cmd({{"type", "chat"}, {"text", "/mark Watch out for the grey boar north of here"}}));
    t.tick(0.6);
    std::string traceId;
    for (const auto& lm : t.g.world().landmarks())
        if (lm.kind == "trace" && lm.authorId == "player-ada")
            traceId = lm.id;
    expect(!traceId.empty(), "/mark creates a player-left scented trail-mark landmark");
    if (auto* bo = t.g.world().entity("player-bo"))
        bo->position = {t.g.world().landmark(traceId)->x - 1.0, t.g.world().landmark(traceId)->y};
    t.bo.events.clear();
    t.g.command(&t.bo, cmd({{"type", "action"}, {"action", "search_poi"}, {"target", traceId}}));
    const auto* boRead = t.bo.last("system");
    expect(boRead && boRead->string("text").find("grey boar north of here") != std::string::npos,
           "another wolf can inspect and read a player-left /mark trail note");
    for (int i = 0; i < 4; ++i)
    {
        t.tick(0.6);
        t.g.command(&t.ada, cmd({{"type", "chat"}, {"text", "/mark Trail note number " + std::to_string(i)}}));
    }
    expect(t.g.world().countAuthorLandmarks("player-ada") == 3,
           "player-left trail-marks stay capped at 3 active marks per wolf");
}

void wardenCharacterCreation()
{
    game::Options o = options("");
    o.devIdentity = false;
    o.openTiers = true;
    o.tiesOptional = true;
    game::Game g(o);
    std::string problem;
    expect(g.start(problem), "warden test game starts: " + problem);

    Client c;
    c.id = 77;
    g.connect(&c);
    g.command(&c, cmd({{"type", "auth_register"}, {"username", "wardentest"}, {"password", "WardenPass12345!"}}));
    for (int i = 0; i < 40; ++i)
    {
        g.tick(0.05);
        if (const auto* l = c.last("lobby"); l && l->boolean("ok") && l->string("stage") == "characters")
            break;
        usleep(10000);
    }
    auto app = json::Value::object();
    app.add("species", "timber");
    app.add("sex", "female");
    app.add("stature", "average");
    app.add("pattern", "solid");
    app.add("baseColor", 2);
    app.add("gradientColor", 0);
    app.add("markingColor", 5);
    app.add("gradientAmount", 0.35);
    app.add("patternAmount", 0.65);

    // 1. Non-Quickened wolf requesting warden=true MUST be refused.
    c.events.clear();
    g.command(&c, cmd({{"type", "character_create"}, {"name", "Bram"}, {"age", 20}, {"appearance", app},
                       {"warden", true}, {"commandId", "cmd-warden-bad"}}));
    const auto* bad = c.last("lobby");
    expect(bad != nullptr && !bad->boolean("ok") &&
               bad->string("message").find("Quickened") != std::string::npos,
           "non-Quickened wolf cannot start in the Warden Order");

    // 2. Quickened wolf requesting warden=true starts wearing Black cloak with silver hemming + title "Warden".
    auto gift = json::Value::object();
    gift.add("tier", "quickened");
    gift.add("family", "fire");
    c.events.clear();
    g.command(&c, cmd({{"type", "character_create"}, {"name", "Valerius"}, {"age", 24}, {"appearance", app},
                       {"gift", gift}, {"warden", true}, {"commandId", "cmd-warden-ok"}}));
    const auto* ok = c.last("lobby");
    expect(ok != nullptr && ok->boolean("ok"), "Quickened wolf can start in the Warden Order");
    const auto& chars = ok->array("characters");
    expect(chars.size() == 1, "one Warden character saved");
    const std::string cid = chars[0].string("id");
    g.command(&c, cmd({{"type", "character_enter"}, {"id", cid}}));
    const auto* e = g.world().entity(cid);
    expect(e != nullptr && e->quickened && e->gift == "fire", "created Warden is Quickened");
    expect(e->worn.count("shoulders") == 1 && e->worn.at("shoulders") == "warden_cloak",
           "created Warden starts wearing Black cloak with silver hemming");
    const auto* acct = g.world().society().account(cid);
    expect(acct != nullptr && acct->stock.count("warden_cloak") == 1 && acct->stock.at("warden_cloak") == 1,
           "created Warden owns warden_cloak in inventory");
    bool hasWardenTitle = false;
    for (const auto& t : e->titles)
        if (t.title == "Warden" && t.known == "realm" && t.until < 0)
            hasWardenTitle = true;
    expect(hasWardenTitle, "created Warden starts with permanent realm title 'Warden'");
}

void battleRpPaceAndSpeechBeat()
{
    Two t(options(""));
    // Challenge and start a fight so we can test RP Pace toggle and free IC speech breather inside turns.
    t.g.command(&t.ada, cmd({{"type", "action"}, {"action", "challenge"}, {"target", "player-bo"}}));
    t.g.command(&t.bo, cmd({{"type", "action"}, {"action", "accept"}}));
    t.g.command(&t.ada, cmd({{"type", "battle"}, {"verb", "ready"}, {"on", true}}));
    t.g.command(&t.bo, cmd({{"type", "battle"}, {"verb", "ready"}, {"on", true}}));
    t.g.tick(0.5);
    const auto* fight = t.g.world().battleOf("player-ada");
    expect(fight != nullptr && !fight->rpPace, "fight starts in brisk pace by default");
    expect(t.g.world().meterHaste(*fight) == battle::Haste || t.g.world().meterHaste(*fight) == 1.0,
           "brisk pace uses normal/haste meter fill");
    // Toggle RP Pace ON: bars slow down and active player turns get extended to 90s.
    t.g.command(&t.ada, cmd({{"type", "battle"}, {"verb", "rppace"}}));
    fight = t.g.world().battleOf("player-ada");
    expect(fight != nullptr && fight->rpPace, "rppace verb toggles RP Pace ON");
    expect(std::abs(t.g.world().meterHaste(*fight) - battle::RpPaceFactor) < 1e-9,
           "RP Pace slows initiative bars cleanly");
    // Toggle RP Pace back OFF to brisk pace.
    t.g.command(&t.bo, cmd({{"type", "battle"}, {"verb", "rppace"}}));
    fight = t.g.world().battleOf("player-ada");
    expect(fight != nullptr && !fight->rpPace, "rppace verb toggles back to brisk pace");
    // Speaking IC during a fight never consumes the turn and sets a brief RP pause on Haste.
    t.g.command(&t.ada, cmd({{"type", "chat"}, {"channel", "ic"}, {"volume", "speak"}, {"text", "/stern \"Hold your blade—hear me out first!\""}}));
    fight = t.g.world().battleOf("player-ada");
    expect(fight != nullptr && fight->rpBeatUntil > t.g.world().time(),
           "speaking IC mid-fight grants a brief RP breath without costing a turn");
}

void maverickRumorAndCatAndMouseHunt()
{
    Two t(options(""));
    // Ada is a sworn Quickened Warden; Bo is an unsworn Quickened Maverick.
    t.g.world().giveGift("player-ada", "seer", true);
    t.g.world().giveGift("player-bo", "fire", true);
    auto* ada = t.g.world().entity("player-ada");
    auto* bo = t.g.world().entity("player-bo");
    expect(ada != nullptr && bo != nullptr, "both wolves exist for Warden hunt test");
    ada->wardenOrder = true;
    expect(World::isSwornWarden(*ada) && World::isMaverick(*bo), "Ada is sworn Warden and Bo is Maverick");

    // Find two resident NPCs in the demo world.
    std::vector<std::string> npcs;
    for (const auto& [id, e] : t.g.world().entities())
        if (e.npc && !e.dead && !e.transient && e.cellId == bo->cellId)
            npcs.push_back(id);
    expect(npcs.size() >= 2, "at least two NPCs in same cell for witness + gossip spread");
    const std::string witnessId = npcs[0], knowerId = npcs[1];

    // 1. Move Bo far from all NPCs -> unwitnessed Quickened power spawns NO dossier!
    bo->position = {1.5, 1.5};
    for (const auto& nid : npcs)
        t.g.world().entity(nid)->position = {50.0, 50.0};
    expect(t.g.world().reportQuickenedPower("player-bo", "Heat Lance") == 0, "unwitnessed power spawns no rumor");
    expect(t.g.world().openWardenDossiers().empty(), "unwitnessed Maverick creates zero Outpost dossiers");

    // 2. Witness sees Bo use Quickened power (witness does NOT know Bo's name yet).
    auto* witness = t.g.world().entity(witnessId);
    auto* knower = t.g.world().entity(knowerId);
    witness->position = {bo->position.x + 2.0, bo->position.y};
    knower->position = {bo->position.x + 12.0, bo->position.y}; // Close to witness for gossip later
    const int seen = t.g.world().reportQuickenedPower("player-bo", "Flamethrower", {witnessId});
    expect(seen >= 1, "witnessed Quickened power creates rumor");
    const auto openList = t.g.world().openWardenDossiers();
    expect(openList.size() == 1 && openList[0].status == "open" && openList[0].knownName.empty(),
           "Outpost dossier spawns open with appearance/power but unknown name");
    expect(t.g.world().maverickTrackingHeat("player-bo") >= 1, "Maverick knows someone saw their Quickening");

    // 3. Second NPC knows Bo by name -> gossip spread connects Bo's real name into the rumor!
    t.g.world().bonds().change(knowerId, "player-bo", {0, 0, 25, 0, 0}, t.g.world().calendarDays());
    t.g.world().tendWardenHunts(30.0); // Triggers rumor gossip propagation
    expect(t.g.world().wardenHuntState().npcRumors.count(knowerId) == 1 &&
               t.g.world().wardenHuntState().npcRumors.at(knowerId).at("player-bo").knownName == bo->name,
           "gossip reaching an NPC who knows the Maverick connects their name into the rumor");

    // 4. Warden Ada claims the dossier and questions both NPCs.
    const auto claimed = t.g.world().claimWardenDossier("player-ada", openList[0].id);
    expect(claimed.ok, "Warden claims Maverick dossier: " + claimed.message);
    ada->position = {witness->position.x + 1.0, witness->position.y};
    const auto ask1 = t.g.world().askNpcMaverickRumor("player-ada", witnessId);
    expect(ask1.ok && ask1.message.find("Flamethrower") != std::string::npos,
           "questioning eyewitness adds power/event clue to dossier");
    ada->position = {knower->position.x + 1.0, knower->position.y};
    const auto ask2 = t.g.world().askNpcMaverickRumor("player-ada", knowerId);
    expect(ask2.ok && ask2.message.find(bo->name) != std::string::npos,
           "questioning NPC who knows Maverick adds their real name to dossier");
    const auto* dos = t.g.world().activeWardenHunt("player-ada");
    expect(dos != nullptr && dos->knownName == bo->name && dos->clues.size() >= 2,
           "Warden dossier now holds Maverick's name and multiple collected clues");
    expect(t.g.world().maverickTrackingHeat("player-bo") >= 2,
           "Maverick senses Warden questioning locals about their trail");

    // 5. Warden confronts Bo and offers recruitment -> Bo accepts and becomes a sworn Warden!
    ada->position = {bo->position.x + 2.0, bo->position.y};
    const auto offer = t.g.world().offerWardenRecruitment("player-ada", "player-bo");
    expect(offer.ok, "Warden offers peaceful Concord recruitment: " + offer.message);
    const auto joined = t.g.world().answerWardenRecruitment("player-bo", true);
    expect(joined.ok, "Maverick accepts Warden recruitment: " + joined.message);
    expect(World::isSwornWarden(*bo) && !World::isMaverick(*bo), "recruited Maverick is now a sworn Warden Candidate");
    expect(bo->worn.count("shoulders") == 1 && bo->worn.at("shoulders") == "warden_cloak",
           "recruited Maverick now wears Black cloak with silver hemming");
    bool hasCandTitle = false;
    for (const auto& ti : bo->titles)
        if (ti.title == "Warden Candidate" && ti.known == "realm" && ti.until < 0)
            hasCandTitle = true;
    expect(hasCandTitle, "offering Candidateship grants permanent realm title 'Warden Candidate'");
    expect(ada->wardenStanding >= 15.0, "recruiting Warden earns exemplary Concord standing (+15)");
    expect(t.g.world().activeWardenHunt("player-ada") == nullptr, "dossier closes cleanly on recruitment");
}

void maverickCustodyAndThreeOutpostPaths()
{
    // Part A: Declining custody (/warden slip) NEVER forces the Maverick; accepting (/warden submit) opens 3 paths;
    // "forced" strictly requires back-and-forth IC roleplay with another human player before /warden swear works!
    {
        Two t(options(""));
        t.g.world().giveGift("player-ada", "seer", true);
        t.g.world().giveGift("player-bo", "fire", true);
        auto* ada = t.g.world().entity("player-ada");
        auto* bo = t.g.world().entity("player-bo");
        ada->wardenOrder = true;
        ada->position = {bo->position.x + 2.0, bo->position.y};

        // 1. Warden offers consensual custody; Bo declines via /warden slip -> stays free, no arc created.
        const auto off1 = t.g.world().offerWardenCustody("player-ada", "player-bo", true);
        expect(off1.ok, "Warden offers consensual custody after battle loss: " + off1.message);
        expect(t.g.world().wardenHuntState().custodyOffers.count("player-bo") == 1, "pending custody offer recorded");
        const auto slip = t.g.world().answerWardenCustody("player-bo", false);
        expect(slip.ok, "Maverick declines custody cleanly via /warden slip");
        expect(t.g.world().outpostArcOf("player-bo") == nullptr, "declining custody never forces an Outpost arc");
        expect(World::isMaverick(*bo), "Maverick remains free after declining custody");

        // 2. Warden offers custody again; Bo consents via /warden submit -> Outpost arc begins in "deciding".
        expect(t.g.world().offerWardenCustody("player-ada", "player-bo", true).ok, "Warden extends second custody offer");
        const auto sub = t.g.world().answerWardenCustody("player-bo", true);
        expect(sub.ok, "Maverick accepts consensual custody via /warden submit: " + sub.message);
        const auto* arc = t.g.world().outpostArcOf("player-bo");
        expect(arc != nullptr && arc->state == "deciding", "Outpost arc opens in 'deciding' state");

        // 3. Bo picks the Forced path -> cannot solo-swear before human-to-human IC roleplay!
        expect(t.g.world().chooseOutpostPath("player-bo", "forced").ok, "Maverick chooses 'forced' Hard Oath path");
        expect(!t.g.world().completeOutpostOath("player-bo").ok, "Forced Oath refused with 0 player RP exchanges");
        // Talking twice alone does NOT satisfy the player-RP requirement!
        t.g.command(&t.bo, cmd({{"type", "chat"}, {"channel", "ic"}, {"volume", "speak"}, {"text", "\"I'll never bend.\""}}));
        t.tick(1.0);
        t.g.command(&t.bo, cmd({{"type", "chat"}, {"channel", "ic"}, {"volume", "speak"}, {"text", "\"Not to anyone.\""}}));
        t.tick(1.0);
        expect(!t.g.world().completeOutpostOath("player-bo").ok, "talking alone cannot cheese Forced Oath player-RP gate");

        // 4. Genuine back-and-forth IC roleplay with Ada (another human player) unlocks /warden swear!
        ada->cellId = bo->cellId;
        ada->position = {bo->position.x + 2.0, bo->position.y};
        t.g.command(&t.ada, cmd({{"type", "chat"}, {"channel", "ic"}, {"volume", "speak"}, {"text", "\"You burned half a pier. Take the silver hem or face Upper Accord.\""}}));
        t.tick(1.0);
        t.g.command(&t.bo, cmd({{"type", "chat"}, {"channel", "ic"}, {"volume", "speak"}, {"text", "\"Fine. Bind me if you think you can hold me.\""}}));
        t.tick(1.0);
        arc = t.g.world().outpostArcOf("player-bo");
        expect(arc != nullptr && arc->forcedRpExchanges >= 2 && arc->rpPartners.count("player-ada") == 1,
               "mutual IC roleplay with another human player fulfills Forced Oath RP gate");
        const auto swore = t.g.world().completeOutpostOath("player-bo");
        expect(swore.ok, "Forced Hard Oath succeeds once player-to-player RP is played out: " + swore.message);
        expect(World::isSwornWarden(*bo) && bo->worn.at("shoulders") == "warden_cloak",
               "Forced Oath inducts Maverick as Warden Candidate with black cloak with silver hemming");
    }

    // Part B: Escape path (/warden path escape + /warden escaped) grants 'Unbound Maverick' and leaves Maverick free!
    {
        Two t(options(""));
        t.g.world().giveGift("player-ada", "seer", true);
        t.g.world().giveGift("player-bo", "blinker", true);
        auto* ada = t.g.world().entity("player-ada");
        auto* bo = t.g.world().entity("player-bo");
        ada->wardenOrder = true;
        ada->position = {bo->position.x + 2.0, bo->position.y};

        expect(t.g.world().offerWardenCustody("player-ada", "player-bo", false).ok, "Warden offers custody for escape test");
        expect(t.g.world().answerWardenCustody("player-bo", true).ok, "Maverick enters consensual custody");
        expect(t.g.world().chooseOutpostPath("player-bo", "escape").ok, "Maverick chooses 'escape' path");
        const auto esc = t.g.world().completeOutpostOath("player-bo");
        expect(esc.ok, "Maverick completes Outpost escape: " + esc.message);
        expect(World::isMaverick(*bo) && !World::isSwornWarden(*bo), "escaped Maverick stays free and unsworn");
        bool hasUnbound = false;
        for (const auto& ti : bo->titles)
            if (ti.title == "Unbound Maverick" && ti.known == "realm" && ti.until < 0)
                hasUnbound = true;
        expect(hasUnbound, "escaping the Order awards permanent realm title 'Unbound Maverick'");
    }
}

void socialAndScentNpcTrailHunts()
{
    Two t(options(""));
    auto* ada = t.g.world().entity("player-ada");
    auto* bo = t.g.world().entity("player-bo");
    expect(ada != nullptr && bo != nullptr, "players ready for social+scent NPC trail hunt");
    t.g.world().ensureTrailCasesSeeded();
    const auto open = t.g.world().openTrailCases();
    expect(open.size() >= 2, "at least 2 NPC trail cases seeded (brigand band + missing wolf)");

    // Part A: Brigand Band case (victims, gossip spread, eyewitness name, /smell trail & ~◈ markers, parley surrender!)
    const auto taken = t.g.world().takeTrailCase("player-ada", "case-1");
    expect(taken.ok, "Ada takes Brigand Band investigation case: " + taken.message);
    const auto* tc = t.g.world().activeTrailCase("player-ada");
    expect(tc != nullptr && tc->kind == "brigands" && !tc->scentKnown && !tc->nameKnown && !tc->hideoutRevealed,
           "brigand case starts with unknown scent, unknown true name, and concealed hideout");

    // 1. Gossip spread: put a third NPC near the victim so secondhand rumors spread with attribution!
    const auto* victim = t.g.world().entity(tc->victimNpcId);
    expect(victim != nullptr, "victim NPC exists in world");
    std::string witnessId, bystanderId;
    for (const auto& [nid, e] : t.g.world().entities())
        if (e.npc && !e.dead && !e.transient && nid != victim->id && e.cellId == victim->cellId)
        {
            if (t.g.world().trailHuntState().npcRumors.count(nid) &&
                t.g.world().trailHuntState().npcRumors.at(nid).count("case-1"))
                witnessId = nid;
            else if (bystanderId.empty())
                bystanderId = nid;
        }
    if (!bystanderId.empty())
    {
        t.g.world().entity(bystanderId)->position = {victim->position.x + 3.0, victim->position.y};
        t.g.world().tendTrailCases(30.0); // Rumors propagate from victim -> bystander!
        ada->position = {t.g.world().entity(bystanderId)->position.x + 1.0, t.g.world().entity(bystanderId)->position.y};
        const auto askGossip = t.g.world().askNpcTrailRumor("player-ada", bystanderId);
        expect(askGossip.ok && askGossip.message.find(victim->name) != std::string::npos,
               "bystander shares secondhand rumor attributing it to the victim so player can follow the social chain");
    }

    // 2. Question victim -> learns scent signature; question eyewitness -> learns true name!
    ada->position = {victim->position.x + 1.0, victim->position.y};
    const auto askVictim = t.g.world().askNpcTrailRumor("player-ada", victim->id);
    expect(askVictim.ok && t.g.world().activeTrailCase("player-ada")->scentKnown,
           "questioning victim reveals brigands' distinctive scent signature");
    if (!witnessId.empty())
    {
        const auto* w = t.g.world().entity(witnessId);
        ada->position = {w->position.x + 1.0, w->position.y};
        const auto askWit = t.g.world().askNpcTrailRumor("player-ada", witnessId);
        expect(askWit.ok && t.g.world().activeTrailCase("player-ada")->nameKnown,
               "questioning eyewitness connects brigand look to real name");
    }

    // 3. Scent trail & ~◈ scent-interest points lead to the hideout and flush out the multi-wolf brigand pack!
    const double skillBefore = ada->scentSkill;
    ada->position = {tc->scentNodes.front().x + 2.0, tc->scentNodes.front().y};
    const auto interests = t.g.world().trailScentInterestPoints("player-ada", true);
    expect(!interests.empty(), "/smell exposes trail scent-interest markers (~◈) for the active case");
    const auto sniff1 = t.g.world().sniffTrailCase("player-ada", true);
    expect(sniff1.ok && ada->scentSkill > skillBefore, "sniffing crime-scene scent logs trail lead and grows scentSkill");

    ada->position = {tc->hideoutX - 2.0, tc->hideoutY};
    const auto sniffHideout = t.g.world().sniffTrailCase("player-ada", true);
    expect(sniffHideout.ok && t.g.world().activeTrailCase("player-ada")->hideoutRevealed,
           "sniffing hideout scent flushes out the concealed brigand band");
    expect(t.g.world().activeTrailCase("player-ada")->spawnedQuarryIds.size() == std::size_t(tc->packSize),
           "full brigand pack spawns at the hideout once tracked down");

    // 4. Bring packmate Bo close and use /case parley to force surrender via social+scent leverage!
    bo->cellId = ada->cellId;
    bo->position = {ada->position.x + 2.0, ada->position.y};
    const auto parley = t.g.world().confrontTrailQuarry("player-ada", {}, /*parley=*/true);
    expect(parley.ok && t.g.world().activeTrailCase("player-ada") == nullptr,
           "social parley with strong investigative clues resolves brigand case cleanly: " + parley.message);

    // Part B: Missing Wolf case (peaceful social + lavender-scent rescue with zero violence!)
    const auto taken2 = t.g.world().takeTrailCase("player-bo", "case-2");
    expect(taken2.ok, "Bo takes Missing Apothecary Runner case: " + taken2.message);
    const auto* tc2 = t.g.world().activeTrailCase("player-bo");
    expect(tc2 != nullptr && !tc2->hostile, "missing wolf case is non-hostile");
    const auto* kin = t.g.world().entity(tc2->victimNpcId);
    bo->position = {kin->position.x + 1.0, kin->position.y};
    expect(t.g.world().askNpcTrailRumor("player-bo", kin->id).ok && t.g.world().activeTrailCase("player-bo")->scentKnown,
           "questioning worried kin teaches lavender/beeswax scent signature");
    bo->position = {tc2->hideoutX - 1.5, tc2->hideoutY};
    expect(t.g.world().sniffTrailCase("player-bo", true).ok && t.g.world().activeTrailCase("player-bo")->hideoutRevealed,
           "scent-tracking lavender/beeswax locates missing herb-runner");
    const auto rescued = t.g.world().confrontTrailQuarry("player-bo", {}, false);
    expect(rescued.ok && t.g.world().activeTrailCase("player-bo") == nullptr && !t.g.world().inBattle("player-bo"),
           "locating missing wolf resolves peacefully without combat: " + rescued.message);
}

void openingQuestOriginsSkipAndBackground()
{
    // 1. Verify catalog counts across all four groups (Normal >= 6, Gifted >= 5, Warden >= 3, Maverick >= 3)
    //    and confirm Normal Soldier has 3 distinct distant ambush spawn sites.
    int nNormal = 0, nGifted = 0, nWarden = 0, nMaverick = 0;
    for (const auto& s : origins::catalog())
    {
        if (s.tier == "normal") ++nNormal;
        else if (s.tier == "gifted") ++nGifted;
        else if (s.tier == "quickened" && s.warden) ++nWarden;
        else if (s.tier == "quickened" && !s.warden) ++nMaverick;
    }
    expect(nNormal >= 6, "Normal wolves have at least 6 opening questlines");
    expect(nGifted >= 5, "Gifted wolves have at least 5 opening questlines");
    expect(nWarden >= 3, "Quickened Wardens have at least 3 opening questlines");
    expect(nMaverick >= 3, "Quickened Mavericks have at least 3 opening questlines");
    const auto* guard = origins::find("normal_wagon_guard");
    expect(guard != nullptr && guard->spawns.size() == 3, "Wagon Escort Guard ambush survivor has 3 varied wagon-wreck sites");

    // 2. End-to-end character creation with origins, tier/allegiance validation, veteran skipTutorial, and editable /background!
    auto opt = options("");
    opt.devIdentity = false;
    opt.openTiers = true;
    opt.tiesOptional = false; // Confirm choosing an origin or skipTutorial cleanly replaces required legacy ties!
    game::Game g(opt);
    std::string problem;
    expect(g.start(problem), "origin test game starts: " + problem);
    Client c;
    c.id = 42;
    g.connect(&c);
    g.command(&c, cmd({{"type", "auth_register"}, {"username", "origin_tester"}, {"password", "StrongOriginPass99!"}}));
    for (int i = 0; i < 40; ++i)
    {
        g.tick(0.05);
        if (const auto* l = c.last("lobby"); l && l->boolean("ok") && l->string("stage") == "characters")
            break;
        usleep(10000);
    }
    expect(c.accountUsername == "origin_tester", "origin test account registered");
    auto look = json::Value::object();
    look.add("species", "timber");
    look.add("sex", "female");
    look.add("stature", "average");
    look.add("pattern", "solid");
    look.add("baseColor", 2);
    look.add("gradientColor", 0);
    look.add("markingColor", 5);
    look.add("gradientAmount", 0.35);
    look.add("patternAmount", 0.65);

    // 2a. Mismatched tier/allegiance origin is rejected.
    c.events.clear();
    g.command(&c, cmd({{"type", "character_create"}, {"commandId", "orig-bad-1"}, {"name", "Badmatch"}, {"age", 20},
                       {"appearance", look}, {"origin", "gifted_platoon_soldier"}}));
    const auto* bad1 = c.last("lobby");
    expect(bad1 != nullptr && !bad1->boolean("ok"), "Normal wolf cannot pick a Gifted opening questline");

    c.events.clear();
    auto qFire = json::Value::object();
    qFire.add("tier", "quickened");
    qFire.add("family", "fire");
    g.command(&c, cmd({{"type", "character_create"}, {"commandId", "orig-bad-2"}, {"name", "Badmav"}, {"age", 20},
                       {"appearance", look}, {"gift", qFire},
                       {"warden", false}, {"origin", "warden_coastal_envoy"}}));
    const auto* bad2 = c.last("lobby");
    expect(bad2 != nullptr && !bad2->boolean("ok"), "Maverick wolf cannot pick a Warden opening questline");

    // 2b. Normal Wagon Escort Guard succeeds WITHOUT legacy tie, seeds background, launches tutorial on entry, and allows /background edit!
    c.events.clear();
    g.command(&c, cmd({{"type", "character_create"}, {"commandId", "orig-guard-1"}, {"name", "Bramble"}, {"age", 24},
                       {"appearance", look}, {"origin", "normal_wagon_guard"}}));
    const auto* ok1 = c.last("lobby");
    std::string guardId;
    if (ok1 && ok1->boolean("ok"))
        for (const auto& ch : ok1->array("characters"))
            if (ch.string("name") == "Bramble")
                guardId = ch.string("id");
    expect(!guardId.empty(), "Normal wolf created with normal_wagon_guard opening questline (no legacy tie needed)");
    c.events.clear();
    g.command(&c, cmd({{"type", "character_enter"}, {"id", guardId}}));
    auto* e1 = g.world().entity(guardId);
    expect(e1 != nullptr && e1->origin == "normal_wagon_guard" && e1->originStarted && !e1->background.empty(),
           "first login launches opening questline and carries editable starting background");
    expect(e1->factionAffiliation.empty() && e1->factionStanding["wharf_caravan_guild"] >= 12.0,
           "non-Warden origin seeds warm +12 starting standing with Wharf & Caravan Guild without forcing membership");

    // Background is seeded straight into the existing Profile description UI and edited via profile.set (no slash command)!
    const auto* prof1 = c.last("profile");
    expect(prof1 != nullptr && prof1->object("own").string("description") == guard->background,
           "origin background seeds into existing Profile description UI");
    auto fields = json::Value::object();
    fields.add("description", "Left the escort roads behind to become a quiet Ridgemere herbalist.");
    c.events.clear();
    g.command(&c, cmd({{"type", "profile"}, {"verb", "set"}, {"fields", fields}}));
    const auto* prof2 = c.last("profile");
    expect(prof2 != nullptr && prof2->object("own").string("description") ==
                                   "Left the escort roads behind to become a quiet Ridgemere herbalist.",
           "Profile description UI freely rewrites character background anytime");
    g.command(&c, cmd({{"type", "character_leave"}}));

    // 2c. Veteran / recurring player creates a Maverick with skipTutorial=true -> enters cleanly without starting tutorial!
    c.events.clear();
    auto qBlink = json::Value::object();
    qBlink.add("tier", "quickened");
    qBlink.add("family", "blinker");
    g.command(&c, cmd({{"type", "character_create"}, {"commandId", "orig-mav-skip"}, {"name", "Kestrel"}, {"age", 28},
                       {"appearance", look}, {"gift", qBlink},
                       {"warden", false}, {"origin", "maverick_alley_spark"}, {"skipTutorial", true}}));
    const auto* ok2 = c.last("lobby");
    std::string mavId;
    if (ok2 && ok2->boolean("ok"))
        for (const auto& ch : ok2->array("characters"))
            if (ch.string("name") == "Kestrel")
                mavId = ch.string("id");
    expect(!mavId.empty(), "Maverick created with maverick_alley_spark and skipTutorial=true");
    g.command(&c, cmd({{"type", "character_enter"}, {"id", mavId}}));
    auto* e2 = g.world().entity(mavId);
    expect(e2 != nullptr && e2->origin == "maverick_alley_spark" && e2->skipTutorial && !e2->originStarted && World::isMaverick(*e2),
           "skipTutorial=true lets recurring players pass on the opening tutorial questline cleanly");
    expect(e2->factionAffiliation.empty() && e2->factionStanding["sump_syndicate"] >= 12.0,
           "Maverick origin starts unsworn with warm +12 Sump Syndicate standing");

    // 2d. Quickened Warden origin auto-assigns warden_order affiliation (+25 standing)!
    g.command(&c, cmd({{"type", "character_leave"}}));
    c.events.clear();
    g.command(&c, cmd({{"type", "character_create"}, {"commandId", "orig-warden-auto"}, {"name", "Vesper"}, {"age", 26},
                       {"appearance", look}, {"gift", qFire},
                       {"warden", true}, {"origin", "warden_coastal_envoy"}}));
    const auto* ok3 = c.last("lobby");
    std::string warId;
    if (ok3 && ok3->boolean("ok"))
        for (const auto& ch : ok3->array("characters"))
            if (ch.string("name") == "Vesper")
                warId = ch.string("id");
    expect(!warId.empty(), "Warden created with warden_coastal_envoy origin");
    g.command(&c, cmd({{"type", "character_enter"}, {"id", warId}}));
    const auto* e3 = g.world().entity(warId);
    expect(e3 != nullptr && e3->factionAffiliation == "warden_order" && e3->factionStanding.at("warden_order") >= 25.0,
           "Quickened Warden automatically starts enrolled in warden_order");
    for (const auto& spec : origins::catalog())
        expect(!spec.faction.empty() && !spec.factionName.empty() && !spec.hq.empty(),
               "every origin names a matching faction and headquarters: " + spec.id);
}

void partyTrailCoopAndSoloNpcMaverick()
{
    // Part A: Party co-op on Trail Cases (shared active case, shared ~◈ scent markers, shared rewards!)
    {
        Two t(options(""));
        auto* ada = t.g.world().entity("player-ada");
        auto* bo = t.g.world().entity("player-bo");
        t.g.world().ensureTrailCasesSeeded();
        const std::vector<std::string> party = {"player-ada", "player-bo"};
        expect(t.g.world().takeTrailCase("player-ada", "case-2", party).ok, "Ada takes Missing Wolf case for the party");
        const auto* shared = t.g.world().activeTrailCase("player-bo", party);
        expect(shared != nullptr && shared->id == "case-2", "party member Bo automatically shares Ada's active Trail Case");
        const auto* kin = t.g.world().entity(shared->victimNpcId);
        bo->position = {kin->position.x + 1.0, kin->position.y};
        expect(t.g.world().askNpcTrailRumor("player-bo", kin->id, party).ok && shared->scentKnown,
               "party member Bo can question victim NPC and unlock scent signature for the whole party");
        bo->position = {shared->hideoutX - 1.5, shared->hideoutY};
        expect(!t.g.world().trailScentInterestPoints("player-bo", true, party).empty(),
               "party member Bo sees shared ~◈ trail scent-interest points");
        expect(t.g.world().sniffTrailCase("player-bo", true, party).ok && shared->hideoutRevealed,
               "party member Bo sniffs out hideout for the shared case");
        const double adaScentBefore = ada->scentSkill;
        const double boScentBefore = bo->scentSkill;
        expect(t.g.world().confrontTrailQuarry("player-bo", {}, false, party).ok,
               "party member Bo resolves shared case peacefully");
        expect(ada->scentSkill > adaScentBefore && bo->scentSkill > boScentBefore,
               "both party members receive scent skill rewards when shared case resolves");
    }

    // Part B: Solo Warden NPC Maverick fallback dossier (playable even with zero player Mavericks online!)
    {
        Two t(options(""));
        t.g.world().giveGift("player-ada", "seer", true);
        auto* ada = t.g.world().entity("player-ada");
        ada->wardenOrder = true;
        t.g.world().ensureNpcMaverickFallback();
        const auto list = t.g.world().openWardenDossiers();
        expect(list.size() == 1 && list[0].isNpcMaverick, "solo NPC Maverick dossier seeds when no player Mavericks exist");
        expect(t.g.world().claimWardenDossier("player-ada", list[0].id).ok, "solo Warden claims NPC Maverick dossier");
        // Find the witnessing NPC and question them -> spawns the transient NPC Maverick!
        std::string witId;
        for (const auto& [nid, byMav] : t.g.world().wardenHuntState().npcRumors)
            if (byMav.count(list[0].maverickId))
                witId = nid;
        expect(!witId.empty(), "NPC Maverick dossier has a resident eyewitness");
        const auto* wit = t.g.world().entity(witId);
        ada->position = {wit->position.x + 1.0, wit->position.y};
        const auto asked = t.g.world().askNpcMaverickRumor("player-ada", witId);
        expect(asked.ok && asked.message.find("Soren Frostspark") != std::string::npos,
               "questioning witness reveals NPC Maverick's name and spawns them at hideout");
        const auto* rogue = t.g.world().entity(list[0].maverickId);
        expect(rogue != nullptr && rogue->npc && rogue->quickened, "transient Quickened NPC Maverick spawned in world");
        ada->cellId = rogue->cellId;
        ada->position = {rogue->position.x + 1.5, rogue->position.y};
        const auto rec = t.g.world().offerWardenRecruitment("player-ada", rogue->id);
        expect(rec.ok && ada->wardenStanding >= 15.0 && t.g.world().activeWardenHunt("player-ada") == nullptr,
               "solo Warden peacefully recruits NPC Maverick into Candidateship (+15 standing): " + rec.message);
    }
}

void factionRecurringMissionsThreeTiers()
{
    // 1. Catalog loads all 75 recurring templates across all 11 factions and 3 standing tiers.
    expect(faction_missions::tiers().size() == 3, "faction missions define 3 standing tiers");
    expect(faction_missions::catalog().size() >= 75, "faction missions catalog has 75+ recurring templates");
    for (const char* fac : {"ridgemere_watch", "council_of_houses", "warden_order", "sump_syndicate",
                            "wildwood_trackers", "wharf_caravan_guild", "old_stones_circle"})
        for (int tier = 1; tier <= 3; ++tier)
            expect(faction_missions::forFactionTier(fac, tier).size() >= 3,
                   std::string("main faction ") + fac + " has 3+ recurring templates at tier " + std::to_string(tier));

    // 2. Live 3-tier mission board, standing gating, and end-to-end field progression (scent_sweep, inquire, hunt, patrol).
    Two t(options(""));
    auto* ada = t.g.world().entity("player-ada");
    expect(ada != nullptr, "Ada exists");

    // Pick a resident in Ada's cell to serve as a Wildwood Trackers official and another resident for inquiries.
    std::string officialId, otherNpcId;
    for (const auto& [nid, ent] : t.g.world().entities())
    {
        if (!ent.npc || ent.dead || ent.transient || ent.cellId != ada->cellId)
            continue;
        if (officialId.empty())
            officialId = nid;
        else if (otherNpcId.empty())
            otherNpcId = nid;
    }
    expect(!officialId.empty() && !otherNpcId.empty(), "two NPCs present in Ada's cell");
    const auto* offEnt = t.g.world().entity(officialId);
    ada->position = {offEnt->position.x + 1.0, offEnt->position.y};

    t.g.factions().define({"wildwood_trackers", "The Wildwood Trackers", "#3e6b48", "npc"});
    t.g.factions().setMember(officialId, "wildwood_trackers", "Master of the Wildwood Trackers", true);
    ada->factionStanding["wildwood_trackers"] = 12.0; // Known (+10), below Trusted (+40) and Sworn (+75)

    t.g.command(&t.ada, cmd({{"type", "faction"}, {"verb", "missions"}, {"target", officialId}}));
    const auto* board = t.ada.last("missions");
    expect(board != nullptr && board->string("factionId") == "wildwood_trackers", "Wildwood Trackers mission board opens");
    const auto& list = board->array("missions");
    int t1Open = 0, t2Locked = 0, t3Locked = 0;
    std::string scentMissionId, huntMissionId, tier2Id, tier3Id;
    for (const auto& m : list)
    {
        const int tier = int(m.number("tier", 1));
        const bool allowed = m.boolean("allowed", false);
        if (tier == 1 && allowed) ++t1Open;
        if (tier == 2 && !allowed) { ++t2Locked; if (tier2Id.empty()) tier2Id = m.string("id"); }
        if (tier == 3 && !allowed) { ++t3Locked; if (tier3Id.empty()) tier3Id = m.string("id"); }
        if (tier == 1 && m.string("kind") == "scent_sweep") scentMissionId = m.string("id");
        if (tier == 1 && m.string("kind") == "hunt") huntMissionId = m.string("id");
    }
    expect(t1Open >= 3 && t2Locked >= 2 && t3Locked >= 2,
           "at +12 standing, Tier 1 missions are unlocked while Tier 2 and Tier 3 are locked");

    // Refused Tier 2 before reaching +40 standing.
    t.g.command(&t.ada, cmd({{"type", "faction"}, {"verb", "take"}, {"mission", tier2Id}}));
    expect(t.g.factions().mission(tier2Id)->state == "open", "Tier 2 mission refused below +40 standing");

    // Take Tier 1 scent_sweep mission, perform SMELL in cell, turn in to official -> gains standing & coins!
    expect(!scentMissionId.empty(), "Wildwood Trackers Tier 1 board includes scent_sweep mission");
    t.g.command(&t.ada, cmd({{"type", "faction"}, {"verb", "take"}, {"mission", scentMissionId}}));
    expect(t.g.factions().mission(scentMissionId)->state == "taken", "Ada takes Tier 1 scent_sweep mission");
    t.g.command(&t.ada, cmd({{"type", "action"}, {"action", "smell"}}));
    expect(t.g.factions().mission(scentMissionId)->readyToTurnIn, "SMELL action completes scent_sweep field objective");
    const double standBefore = ada->factionStanding["wildwood_trackers"];
    t.g.command(&t.ada, cmd({{"type", "faction"}, {"verb", "deliver"}, {"mission", scentMissionId}}));
    expect(t.g.factions().mission(scentMissionId)->state == "done" && ada->factionStanding["wildwood_trackers"] > standBefore,
           "turning in completed scent_sweep awards faction standing");

    // Take Tier 1 hunt mission -> simulate a hunt kill event -> tick -> ready to turn in -> turn in cleanly.
    expect(!huntMissionId.empty(), "Wildwood Trackers Tier 1 board includes hunt mission");
    t.g.command(&t.ada, cmd({{"type", "faction"}, {"verb", "take"}, {"mission", huntMissionId}}));
    t.g.world().recordEvent({"hunted", "player-ada", "deer", ada->cellId, 0, 0, {}, 1, 0, "clean"});
    t.tick(0.2);
    expect(t.g.factions().mission(huntMissionId)->readyToTurnIn, "hunt kill event completes Tier 1 hunt mission");
    t.g.command(&t.ada, cmd({{"type", "faction"}, {"verb", "deliver"}, {"mission", huntMissionId}}));
    expect(t.g.factions().mission(huntMissionId)->state == "done", "hunt mission turns in cleanly");

    // Raise standing to +42 (Trusted) -> Tier 2 unlocks while Tier 3 stays locked; at +76 (Sworn) -> Tier 3 unlocks!
    ada->factionStanding["wildwood_trackers"] = 42.0;
    t.g.command(&t.ada, cmd({{"type", "faction"}, {"verb", "take"}, {"mission", tier2Id}}));
    expect(t.g.factions().mission(tier2Id)->state == "taken", "at +42 standing, Tier 2 (Trusted) mission unlocks");
    t.g.command(&t.ada, cmd({{"type", "faction"}, {"verb", "abandon"}, {"mission", tier2Id}}));
    expect(t.g.factions().mission(tier2Id)->state == "open", "abandon verb returns mission cleanly to board");
    t.g.command(&t.ada, cmd({{"type", "faction"}, {"verb", "take"}, {"mission", tier3Id}}));
    expect(t.g.factions().mission(tier3Id)->state == "open", "Tier 3 remains locked at +42 standing");
    ada->factionStanding["wildwood_trackers"] = 76.0;
    t.g.command(&t.ada, cmd({{"type", "faction"}, {"verb", "take"}, {"mission", tier3Id}}));
    expect(t.g.factions().mission(tier3Id)->state == "taken", "at +76 standing, Tier 3 (Sworn) mission unlocks");
}
} // namespace

int main()
{
    try
    {
        expressionBeats();
        landmarkScentAndDiscovery();
        wardenCharacterCreation();
        battleRpPaceAndSpeechBeat();
        maverickRumorAndCatAndMouseHunt();
        maverickCustodyAndThreeOutpostPaths();
        socialAndScentNpcTrailHunts();
        openingQuestOriginsSkipAndBackground();
        partyTrailCoopAndSoloNpcMaverick();
        factionRecurringMissionsThreeTiers();
        actionsAndPartyScenes();
        fightScenes();
        workScenes();
        leavingAScene();
        opennessJoiningAndKnocking();
        starsAndStories();
        aSceneSeenAndStarred("/tmp/ratw-social-test-" + std::to_string(::getpid()) + ".json");
    }
    catch (const std::exception& e)
    {
        std::cerr << "FAILED after " << checks << " checks: " << e.what() << "\n";
        return 1;
    }
    std::cout << "social game tests: " << checks << " checks passed\n";
    return 0;
}
