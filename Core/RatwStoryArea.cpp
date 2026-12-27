#include "RatwGame.h"
#include "RatwItems.h"
#include "RatwStoryRegion.h"
#include "RatwNames.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>

namespace ratw::game
{
namespace
{
int countField(const json::Value& p, const char* key, int upper)
{
    const auto& value = p[key];
    if (!value.isNumber())
        return 0;
    const double n = value.asNumber();
    return n >= 1 && n <= upper && std::floor(n) == n ? int(n) : 0;
}
} // namespace

Result Game::applyStoryArea(const std::string& kind, const std::string& run, const json::Value& payload)
{
    const auto* release = storylines_.find(run);
    const int visit = countField(payload, "visit", 1000000000);
    if (!visit || !release || release->kind != "world" || release->source != "storykeeper" ||
        !release->live() || release->sourceRef != std::to_string(visit))
        return {false, "This story visit is no longer active.", run};

    const auto area = story::Region::read(payload);
    const auto* cell = area ? world_.cell(area->cell) : nullptr;
    if (!cell || payload.string("region").empty() || area->x2 >= cell->width || area->y2 >= cell->height)
        return {false, "The story area is outside its cell.", run};

    const auto bound = release->regions.find(payload.string("region"));
    if (bound == release->regions.end() || bound->second.cell != area->cell ||
        bound->second.x1 != area->x1 || bound->second.y1 != area->y1 || bound->second.x2 != area->x2 || bound->second.y2 != area->y2)
        return {false, "The requested area differs from the published story.", run};

    if (kind == "story.area_spawn")
    {
        const auto result = world_.storyBandits(area->cell, area->x1, area->y1, area->x2, area->y2, countField(payload, "count", 6),
                                                payload.string("camp"));   // (Doc 86, L2: a camp the story names.)
        if (result.ok)
            record(Roads);
        return result;
    }
    const bool damage = kind == "story.area_damage", item = kind == "story.area_item", buff = kind == "story.area_buff";
    const int points = countField(payload, "points", 99), quantity = countField(payload, "quantity", 100),
              hours = countField(payload, "hours", 168);
    const std::string good = payload.string("item");
    if (!(damage && points) && !(item && quantity && itemValid(good)) && !(buff && hours && payload.string("buff") == "fed"))
        return {false, "Unknown area effect or invalid amount.", run};

    std::vector<std::string> here, full;
    for (const auto& [id, participant] : release->participants)
    {
        const auto* e = world_.entity(id);
        if (!participant.active() || !e || e->npc || e->dead || e->offstage || e->downedLeft > 0)
            continue;
        const auto [x, y] = world_.eventTile(*e);
        if (!area->contains(e->cellId, x, y))
            continue;
        if (!damage && !cheatsOn() && hostsOwnWolf(id))
            continue;
        // A full pack misses this reward alone. Refusing the whole effect would pause the story for everyone, and any
        // one participant could keep it paused by standing in the area with a full pack.
        if (item && !world_.society().canCreate(id, good, quantity))
        {
            full.push_back(id);
            continue;
        }
        here.push_back(id);
    }
    // The server processes one action at a time. Check every pack before granting the first item.
    for (const auto& id : here)
    {
        auto& e = *world_.entity(id);
        if (item)
            world_.society().create(id, good, quantity, "dm grant: story area " + payload.string("region"));
        else if (damage)
            e.hurt = std::max(e.hurt, std::min(99., e.hurt + points));
        else
            e.fedUntil = std::max(e.fedUntil, world_.calendarDays() + hours / 24.);
    }
    // Even an empty area gets a receipt. A replay after a crash must not target a later arrival.
    recordCharacters(item ? Economy : Character, here);
    for (const auto& id : here)
        tellActedOn(id, item ? "You receive " + std::to_string(quantity) + " " + Society::itemName(good) + "."
                         : damage ? "You are hurt in " + payload.string("region") + "." : "You feel well fed.");
    for (const auto& id : full)
        tellActedOn(id, "You have no room to carry " + std::to_string(quantity) + " " + Society::itemName(good) + ".");
    return {true, "Area effect reached " + std::to_string(here.size()) + " participants" +
                      (full.empty() ? std::string(".") : "; " + std::to_string(full.size()) + " had no room."), run};
}
// A story's reward to one wolf (doc 85, Phase 6: a quest's rewards, and a trigger's): an item into the pack (item.give
// {item, quantity 1..20}), or a few points of standing with a faction (standing.adjust {faction, points -10..10, reason}):
// the wolf's Chapter's standing, as a faction's missions move it. Refused when the wolf isn't in the world, the item is
// unknown or the pack full, or the wolf has no Chapter.
Result Game::applyStoryReward(const std::string& kind, const std::string& wolf, const json::Value& payload)
{
    const auto* e = world_.entity(wolf);
    if (!e || e->npc || e->dead)
        return {false, "That wolf is not in the world just now.", wolf};
    if (kind == "item.give")
    {
        const auto good = payload.string("item");
        const int quantity = countField(payload, "quantity", 20);
        if (!quantity || !itemValid(good))
            return {false, "Give a known item, 1 to 20 of it.", wolf};
        std::string name;
        if (items::storyTagged(good))   // (Doc 86, J9: a story's own item, named, and taken back when the run ends unless kept.)
            if (auto refused = storyItemGiven(wolf, good, payload, name); !refused.ok)
                return refused;
        if (!world_.society().canCreate(wolf, good, quantity))
        {
            // (A story's own item is named only once it is given: a refused one leaves no name behind.)
            tellActedOn(wolf, "You have no room to carry " + items::counted(name.empty() ? Society::itemName(good) : name, quantity, items::storyTagged(good)) + ".");
            return {false, "Their pack is full.", wolf};
        }
        world_.society().create(wolf, good, quantity, "dm grant: story reward");
        if (items::storyTagged(good))
            storyItemHeld(good, payload, name);
        recordCharacters(Economy, {wolf});
        tellActedOn(wolf, "You receive " + items::counted(Society::itemName(good), quantity, items::storyTagged(good)) + ".");
        return {true, "Gave " + items::counted(Society::itemName(good), quantity, items::storyTagged(good)) + ".", wolf};
    }
    const auto factionId = payload.string("faction");
    const auto& points = payload["points"];
    const double n = points.asNumber();
    const auto reason = json::utf8Prefix(payload.string("reason"), 80);
    const auto* f = factions_.find(factionId);
    if (!f)
        return {false, "There is no such faction.", wolf};
    if (!points.isNumber() || n < -10 || n > 10 || n == 0 || std::floor(n) != n || reason.empty())
        return {false, "Change standing by -10 to 10 points, with a reason.", wolf};
    const auto* chapter = chapters_.of(wolf);
    if (!chapter)
        return {false, "That wolf has no Chapter to stand with a faction.", wolf};
    const double moved = factions_.change(factionId, chapter->id, n, "story", world_.calendarDays());
    saveSoon();
    tellActedOn(wolf, std::string("Your Chapter's standing with ") + f->name + (moved >= 0 ? " rises" : " falls") + ": " + reason + ".");
    return {true, "Standing with " + f->name + " moved " + std::to_string(int(moved)) + ".", wolf};
}

// A Dungeon Master's words to a world story's wolves (doc 85, Phase 2, story.tell): to all of them, one of them, or the ones
// standing in one of its regions. {visit, text, to: participants | wolf | region, player?, region?, title?}. A wolf in the
// world sees it as a banner and a line; one away is told when back (tellActedOn: on a community world, kept with the wolf).
// Never refused for whoever is away: a message must not pause the story.
Result Game::applyStoryTell(const std::string& run, const json::Value& payload)
{
    const auto* release = storylines_.find(run);
    const int visit = countField(payload, "visit", 1000000000);
    if (!visit || !release || release->kind != "world" || release->source != "storykeeper" || !release->live() ||
        release->sourceRef != std::to_string(visit))
        return {false, "This story visit is no longer active.", run};
    const auto text = fillStoryNames(payload.string("text"), 300), to = payload.string("to");   // (Doc 86, C1b: names for tokens.)
    if (text.empty() || json::utf8Prefix(text, 300) != text || text.find_first_of("\r\n") != std::string::npos)
        return {false, "A story message is one line of up to 300 characters.", run};
    std::optional<story::Region> area;
    if (to == "region")
    {
        area = story::Region::read(payload["region"]);
        const auto bound = release->regions.find(payload["region"].string("id"));
        if (!area || bound == release->regions.end() || bound->second.cell != area->cell || bound->second.x1 != area->x1 ||
            bound->second.y1 != area->y1 || bound->second.x2 != area->x2 || bound->second.y2 != area->y2)
            return {false, "The region differs from the published story.", run};
    }
    else if (to == "wolf" || to == "party")
    {
        const auto found = release->participants.find(payload.string("player"));
        if (found == release->participants.end() || !found->second.active())
            return {false, "That wolf is not in this story.", run};
    }
    else if (to != "participants" && to != "world")
        return {false, "Tell the participants, a wolf, a party, a region or the world.", run};
    // (Doc 85, Phase 9: a line may be said by a resident of the world, named as the wolf knows them.)
    const auto from = payload.string("from");
    const auto* speaker = from.empty() ? nullptr : world_.entity(from);
    if (!from.empty() && (!speaker || !speaker->npc))
        return {false, "The one who says it must be a resident.", run};
    const auto title = payload.string("title", release->title);
    const auto wordsFor = [&](const std::string& wolf) {
        const auto said = speaker ? names::capitalised(labelFor(wolf, from)) + ": \u201c" + text + "\u201d" : text;
        return (title.empty() ? std::string() : "\"" + title + "\": ") + said;
    };
    int told = 0, away = 0;
    if (to == "world" || to == "party")
    {
        // Everyone in the world (an announcement), or the wolf's party in the world (the wolf alone in none); nobody away.
        std::set<std::string> whom;
        if (to == "party")
        {
            whom.insert(payload.string("player"));
            if (const auto* party = parties_.of(payload.string("player")))
                whom.insert(party->members.begin(), party->members.end());
        }
        for (auto* c : clients_)
        {
            const auto* e = world_.entity(c->entityId);
            if (!e || e->npc || (to == "party" && !whom.count(c->entityId)))
                continue;
            if (tutorials_.count(c->entityId))
                continue; // Keep ambient world announcements out of instanced starting cutscenes.
            storylineToast(c, wordsFor(c->entityId));
            ++told;
        }
        if (to == "party" && !clientOf(payload.string("player")))
        {
            tellActedOn(payload.string("player"), wordsFor(payload.string("player")));
            ++away;
        }
        return {true, "Told " + std::to_string(told) + " in the world" + (away ? "; the wolf away, told when back." : "."), run};
    }
    for (const auto& [id, participant] : release->participants)
    {
        if (!participant.active() || (to == "wolf" && id != payload.string("player")))
            continue;
        auto* c = clientOf(id);
        const auto* e = world_.entity(id);
        if (area)
        {
            if (!c || !e || e->npc || e->offstage)
                continue;
            const auto [x, y] = world_.eventTile(*e);
            if (!area->contains(e->cellId, x, y))
                continue;
        }
        if (c && !tutorials_.count(id))
        {
            storylineToast(c, wordsFor(id));
            ++told;
        }
        else
        {
            tellActedOn(id, wordsFor(id));
            ++away;
        }
    }
    return {true, "Told " + std::to_string(told) + " in the world" + (away ? "; " + std::to_string(away) + " away, told when back." : "."), run};
}
} // namespace ratw::game
