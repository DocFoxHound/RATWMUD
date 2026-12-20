// Factions in play (Docs/Design/32-parties-chapters-factions.md, Part 4; the rules are RatwFactions.cpp): factions,
// their members and relations from the world, a Chapter's standing and how it moves, members' crimes as a burden the
// faction holds, reports asked of its officials, its merchants' prices, its mission boards, and what the NPC Mind and
// each Chapter member are told.
#include "RatwFactionMissions.h"
#include "RatwGame.h"
#include "RatwWire.h"

#include <algorithm>
#include <cmath>

namespace ratw::game
{
using json::Value;

namespace
{
std::string lowered(std::string s)
{
    for (auto& ch : s)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}
} // namespace

void Game::refreshFactions()
{
    // The world's factions; with a database, their kinds, named members and relations from the live tables.
    for (const auto& [id, f] : world_.factions())
        if (!factions_.find(id) || factions_.find(id)->name != f.name)
            factions_.define({id, f.name, f.color, factions_.find(id) ? factions_.find(id)->kind : std::string()});
    if (!options_.database.empty() && !liveWorldId_.empty())
    {
        if (const auto kinds = worldDb_.exec("SELECT id, kind FROM live.factions WHERE world_id = $1", {liveWorldId_}); kinds.ok)
            for (const auto& row : kinds.rows)
                if (row.size() >= 2 && row[0] && row[1])
                    if (const auto* f = factions_.find(*row[0]))
                        factions_.define({f->id, f->name, f->colour, *row[1]});
        if (const auto members = worldDb_.exec("SELECT faction_id, npc_id, rank FROM live.faction_members WHERE world_id = $1", {liveWorldId_});
            members.ok)
            for (const auto& row : members.rows)
                if (row.size() >= 3 && row[0] && row[1])
                    factions_.setMember(*row[1], *row[0], row[2] ? *row[2] : std::string(), true);
        if (const auto relations = worldDb_.exec(
                "SELECT faction_id, other_id, disposition, stance FROM live.faction_relations WHERE world_id = $1", {liveWorldId_});
            relations.ok)
            for (const auto& row : relations.rows)
                if (row.size() >= 4 && row[0] && row[1] && row[2] && row[3])
                    factions_.setRelation(*row[0], *row[1], {std::atoi(row[2]->c_str()), *row[3]});
    }
    // Everyone else: whoever works in a place a faction claims serves that faction (its guards, its traders).
    factions_.clearDerived();
    for (const auto& p : world_.society().positions())
    {
        const auto held = world_.society().state().careers.positions.find(p.id);
        if (held == world_.society().state().careers.positions.end() || held->second.holder.empty())
            continue;
        if (const auto* cell = world_.cell(p.work.cell); cell && !cell->factionClaims.empty())
            if (factions_.find(cell->factionClaims.front()))
                factions_.setMember(held->second.holder, cell->factionClaims.front(), p.role, false);
    }
}

std::string Game::officialOf(const std::string& npcId) const
{
    const auto* member = factions_.memberOf(npcId);
    if (!member)
        return {};
    const auto* job = world_.society().jobOf(npcId);
    const bool post = job && (job->role == "guard" || job->role == "merchant");
    return post || (!member->second.empty() && member->second != "civilian") ? member->first : std::string();
}

std::vector<std::string> Game::chapterMembers(const std::string& chapterId) const
{
    std::vector<std::string> out;
    if (const auto* c = chapters_.byId(chapterId))
        for (const auto& [m, member] : c->members)
            out.push_back(m);
    return out;
}

double Game::standingOf(const std::string& factionId, const std::string& chapterId) const
{
    return factions_.effective(factionId, chapterId, chapterMembers(chapterId));
}

void Game::factionTick(double dt)
{
    // Drain hunt, combat, and landmark events immediately every tick for active recurring faction missions.
    for (const auto& ev : world_.takeMissionEvents())
    {
        if (ev.actor.empty())
            continue;
        if (ev.kind == "hunted" || ev.kind == "bandit falls" || ev.kind == "foe downed")
        {
            std::set<std::string> credited{ev.actor};
            if (const auto* p = parties_.of(ev.actor))
                for (const auto& mId : p->members)
                    if (const auto* pe = world_.entity(mId); pe && !pe->npc && pe->cellId == ev.cell)
                        credited.insert(mId);
            for (const auto& who : credited)
                onFactionMissionHuntKill(who, ev.target);
        }
        else if (ev.kind == "poi smelled")
            onFactionMissionPoi(ev.actor, ev.target, ev.cell, "smell");
        else if (ev.kind == "poi examined")
            onFactionMissionPoi(ev.actor, ev.target, ev.cell, "examine");
        else if (ev.kind == "poi searched")
            onFactionMissionPoi(ev.actor, ev.target, ev.cell, "search");
    }
    factionAccumulator_ += dt;
    if (factionAccumulator_ < 2)
        return;
    factionAccumulator_ = 0;
    if ((factionRefresh_ -= 2) <= 0)
    {
        refreshFactions();
        factionRefresh_ = 60;
    }
    const double day = world_.calendarDays();
    factions_.drift(day);
    factions_.spread(day);
    // Crimes the faction holds against a wolf (4.2a): an incident against one of its own where the offender was seen
    // and known by sight, weighted by kind and how clearly; a conviction by its Watch; and restitution paid.
    for (const auto& inc : world_.crime().incidents)
    {
        if (!factionIncidents_.count(inc.id))
        {
            double seen = 0;
            for (const auto& w : inc.witnesses)
                if (w.identified)
                    seen = std::max(seen, w.clarity);
            const auto* offender = world_.entity(inc.offender);
            const bool player = characters_.count(inc.offender) || (offender && !offender->npc);
            if (seen <= 0 && inc.status == "open")
                continue;                            // (Not yet known by sight: it may still be.)
            factionIncidents_.insert(inc.id);
            if (!player)
                continue;
            const auto* member = factions_.memberOf(inc.victim);
            std::string wronged = member ? member->first : std::string();
            if (wronged.empty())
                if (const auto* cell = world_.cell(inc.cell); cell && !cell->factionClaims.empty())
                    wronged = cell->factionClaims.front();   // Its property: the place it claims.
            if (wronged.empty() || seen <= 0)
                continue;
            const double weight = inc.kind == "assault" ? 6 : inc.kind == "theft" ? 4 : 2;
            factions_.addBurden(wronged, inc.offender, std::round(weight * std::clamp(seen, 0.5, 1.0) + (weight > 4 ? 2 : 0)), inc.id, day);
            chapterViewsDirty_ = true;
        }
        if (inc.status == "charged" && !factionCharged_.count(inc.id))
        {
            factionCharged_.insert(inc.id);
            if (const auto* cell = world_.cell(inc.cell); cell && !cell->factionClaims.empty())
                factions_.addBurden(cell->factionClaims.front(), inc.offender, 2, inc.id + ":conviction", day);
            owing_.insert(inc.offender);
        }
    }
    for (auto it = owing_.begin(); it != owing_.end();)
        if (!world_.warrantFor(*it) && !world_.custodyOf(*it))
        {
            factions_.restitution(*it);
            it = owing_.erase(it);
        }
        else
            ++it;
    if (factionIncidents_.size() > 5000)
        factionIncidents_.clear();
    missionTick(2, day);
}

std::string Game::factionReport(const std::string& askerId, const std::string& officialId, bool paid)
{
    const auto factionId = officialOf(officialId);
    const auto* f = factions_.find(factionId);
    const auto* c = chapters_.of(askerId);
    if (!f || !c)
        return "They have nothing to say to you about that.";
    const double eff = standingOf(factionId, c->id);
    const auto* bond = world_.bonds().find(officialId, askerId);
    if (eff <= -15 || (bond && bond->trust < -20))
        return "\"You know what your wolves did. Ask them.\"";
    if (eff < 15 && !paid)
        return "\"Information isn't free. Five pennies, and I'll tell you what we have on record.\" (Pay for a report.)";
    std::string out = "\"" + f->name + " holds " + c->name + " to be " + lowered(faction::band(eff)) + ".";
    // What weighs on the Chapter: each member (or one sent away whom they haven't heard of) and what was seen.
    auto counted = chapterMembers(c->id);
    for (const auto& m : factions_.stillCounted(factionId, c->id))
        counted.push_back(m);
    int told = 0;
    if (const auto* burdens = factions_.burdensOf(factionId))
        for (const auto& m : counted)
        {
            const auto found = burdens->find(m);
            if (found == burdens->end() || told >= 3)
                continue;
            for (const auto& incId : found->second.incidents)
                for (const auto& inc : world_.crime().incidents)
                {
                    if (inc.id != incId || told >= 3)
                        continue;
                    // As the witnesses knew them: a name if any of them had been given it, else how they looked.
                    std::string who;
                    for (const auto& w : inc.witnesses)
                        if (w.identified && who.empty())
                            who = known_.nameFor(w.id, m);
                    if (who.empty())
                        who = strangerLabel(m) + (inc.witnesses.empty() ? "" : ", wearing your colours");
                    std::string place = inc.cell;
                    if (const auto* cell = world_.cell(inc.cell))
                        place = cell->name;
                    out += " On day " + std::to_string(int(inc.day) + 1) + ", " + inc.kind + " at " + place + ": the one seen was " + who + ".";
                    ++told;
                }
        }
    if (!told)
        out += " Nothing of yours weighs with us.";
    return out + "\"";
}

void Game::missionBoard(const std::string& factionId, const std::string& officialId, double day)
{
    // Up to three open missions per standing tier (Tier 1: Known, Tier 2: Trusted, Tier 3: Sworn), drawn from
    // faction-specific recurring templates (Data/Social/faction_missions.json); they lapse at day's end.
    auto& missions = factions_.missions();
    missions.erase(std::remove_if(missions.begin(), missions.end(),
                                  [&](const faction::Mission& m) { return m.state == "done" || m.state == "expired"; }),
                   missions.end());
    const auto* official = world_.entity(officialId);
    if (!official)
        return;
    // Officials of the faction elsewhere, for dispatches & relays.
    std::vector<std::string> elsewhere;
    for (const auto& [id, e] : world_.entities())
        if (e.npc && id != officialId && e.cellId != official->cellId && officialOf(id) == factionId)
            elsewhere.push_back(id);

    const auto officialCellName = [&]() {
        return world_.cell(official->cellId) ? world_.cell(official->cellId)->name : official->cellId;
    };

    for (int tier = 1; tier <= 3; ++tier)
    {
        const auto templates = faction_missions::forFactionTier(factionId, tier);
        const int targetSlots = templates.empty() ? 2 : std::min<int>(3, int(templates.size()));
        int open = 0;
        std::set<std::string> usedTemplates;
        for (const auto& m : missions)
            if (m.faction == factionId && m.tier == tier && (m.state == "open" || m.state == "taken"))
            {
                if (m.state == "open")
                    ++open;
                if (!m.templateId.empty())
                    usedTemplates.insert(m.templateId);
            }
        for (int n = open; n < targetSlots; ++n)
        {
            faction::Mission m;
            m.id = factions_.nextMissionId();
            m.faction = factionId;
            m.tier = tier;
            m.official = officialId;
            m.expires = std::floor(day) + 1;
            const auto seed = std::hash<std::string>{}(m.id + ":" + std::to_string(int(std::floor(day))));

            const faction_missions::MissionTemplate* chosen = nullptr;
            if (!templates.empty())
            {
                const std::size_t start = seed % templates.size();
                for (std::size_t k = 0; k < templates.size(); ++k)
                {
                    const auto* cand = templates[(start + k) % templates.size()];
                    if (usedTemplates.count(cand->id))
                        continue;
                    if (cand->kind == "message" && elsewhere.empty())
                        continue;
                    chosen = cand;
                    break;
                }
                if (!chosen)
                {
                    for (std::size_t k = 0; k < templates.size(); ++k)
                    {
                        const auto* cand = templates[(start + k) % templates.size()];
                        if (cand->kind == "message" && elsewhere.empty())
                            continue;
                        chosen = cand;
                        break;
                    }
                }
            }

            if (chosen)
            {
                usedTemplates.insert(chosen->id);
                m.templateId = chosen->id;
                m.kind = chosen->kind;
                m.category = chosen->category;
                m.title = chosen->title;
                m.briefing = chosen->briefing;
                m.objective = chosen->objective;
                m.requiresSworn = chosen->requiresSworn;
                m.coins = chosen->coins;
                m.standing = chosen->standing;
                m.renown = chosen->renown;
                m.targetCount = std::max(1, chosen->targetCount);

                if (m.kind == "deliver")
                {
                    m.item = chosen->item.empty() ? "meal" : chosen->item;
                    m.quantity = std::max(1, chosen->quantity);
                    m.cell = official->cellId;
                    m.place = officialCellName();
                }
                else if (m.kind == "message")
                {
                    m.to = elsewhere[seed / 3 % elsewhere.size()];
                    if (const auto* to = world_.entity(m.to); to && world_.cell(to->cellId))
                    {
                        m.cell = to->cellId;
                        m.place = world_.cell(to->cellId)->name;
                    }
                }
                else if (m.kind == "guard")
                {
                    m.cell = official->cellId;
                    m.place = officialCellName();
                    m.seconds = chosen->seconds > 0 ? chosen->seconds : (tier == 1 ? 90 : tier == 2 ? 150 : 240);
                }
                else if (m.kind == "patrol")
                {
                    const bool hasCell = !chosen->cell.empty() && world_.cell(chosen->cell) != nullptr;
                    m.cell = hasCell ? chosen->cell : official->cellId;
                    m.place = hasCell ? (!chosen->place.empty() ? chosen->place : world_.cell(chosen->cell)->name) : officialCellName();
                    m.seconds = chosen->seconds > 0 ? chosen->seconds : (tier == 1 ? 15 : tier == 2 ? 25 : 35);
                }
                else if (m.kind == "survey" || m.kind == "scent_sweep" || m.kind == "cache_drop")
                {
                    const auto* lm = !chosen->landmark.empty() ? world_.landmark(chosen->landmark) : nullptr;
                    const bool hasCell = !chosen->cell.empty() && world_.cell(chosen->cell) != nullptr;
                    if (lm)
                    {
                        m.landmark = lm->id;
                        m.cell = lm->cellId;
                        m.place = !chosen->place.empty() ? chosen->place : lm->name;
                    }
                    else if (hasCell)
                    {
                        m.landmark = chosen->landmark;
                        m.cell = chosen->cell;
                        m.place = !chosen->place.empty() ? chosen->place : world_.cell(chosen->cell)->name;
                    }
                    else
                    {
                        m.cell = official->cellId;
                        m.place = officialCellName();
                    }
                }
                else if (m.kind == "inquire" || m.kind == "hunt")
                {
                    m.cell = official->cellId;
                    m.place = !chosen->place.empty() ? chosen->place : officialCellName();
                }
            }
            else
            {
                // Generic fallback for any custom faction without explicit JSON templates.
                const int pick = int(seed % 3);
                if (pick == 1 && !elsewhere.empty())
                {
                    m.kind = "message";
                    m.category = "Dispatch";
                    m.title = "Sealed Faction Dispatch";
                    m.to = elsewhere[seed / 3 % elsewhere.size()];
                    if (const auto* to = world_.entity(m.to); to && world_.cell(to->cellId))
                    {
                        m.cell = to->cellId;
                        m.place = world_.cell(to->cellId)->name;
                    }
                }
                else if (pick == 2)
                {
                    m.kind = "guard";
                    m.category = "Post Watch";
                    m.title = "Headquarters Post Vigil";
                    m.cell = official->cellId;
                    m.place = officialCellName();
                    m.seconds = tier == 1 ? 90 : tier == 2 ? 150 : 240;
                }
                else
                {
                    m.kind = "deliver";
                    m.category = "Provisioning";
                    m.title = "Faction Supply Run";
                    m.item = seed / 7 % 2 ? "meal" : "herbs";
                    m.quantity = tier == 1 ? 2 : tier == 2 ? 4 : 6;
                    m.cell = official->cellId;
                    m.place = officialCellName();
                }
                m.coins = tier == 1 ? 10 : tier == 2 ? 24 : 44;
                m.standing = tier == 1 ? 4 : tier == 2 ? 7 : 10;
                m.renown = tier == 1 ? 6 : tier == 2 ? 15 : 25;
            }
            missions.push_back(m);
        }
    }
}

bool Game::missionEligible(const std::string& playerId, const faction::Mission& m, std::string* reason) const
{
    const auto* me = world_.entity(playerId);
    const auto* chapter = chapters_.of(playerId);
    double personalStanding = 0.0;
    if (me)
        if (const auto it = me->factionStanding.find(m.faction); it != me->factionStanding.end())
            personalStanding = it->second;
    const bool personalMember = me && (me->factionAffiliation == m.faction || (m.faction == "warden_order" && World::isSwornWarden(*me)));
    const bool swornWarden = me && (World::isSwornWarden(*me) || me->factionAffiliation == "warden_order");

    if (m.requiresSworn && m.faction == "warden_order" && !swornWarden)
    {
        if (reason)
            *reason = "Reserved for sworn Wardens or Candidates of the Warden Order.";
        return false;
    }

    const auto* tspec = faction_missions::tierSpec(m.tier);
    const double soloNeed = tspec ? tspec->standingRequired : (m.tier == 1 ? 10.0 : m.tier == 2 ? 40.0 : 75.0);
    const int chapLevelNeed = tspec ? tspec->chapterLevel : (m.tier + 1);
    const double chapStandNeed = tspec ? tspec->chapterStanding : (m.tier == 1 ? 15.0 : m.tier == 2 ? 40.0 : 75.0);

    const bool soloOk = (m.tier == 1 && personalMember) || personalStanding >= soloNeed;
    bool chapterOk = false;
    if (chapter)
    {
        const double eff = standingOf(m.faction, chapter->id);
        chapterOk = chapter->level >= chapLevelNeed && eff >= chapStandNeed;
    }
    if (soloOk || chapterOk)
    {
        if (reason)
            reason->clear();
        return true;
    }
    if (reason)
    {
        const std::string tierName = tspec ? tspec->name : (m.tier == 1 ? "Known" : m.tier == 2 ? "Trusted" : "Sworn");
        const std::string chapLabel = m.tier == 1 ? "a Known Lodge" : m.tier == 2 ? "a Trusted Company" : "a Sworn Hall";
        *reason = "Requires " + tierName + " standing (+" + std::to_string(int(soloNeed)) + ") or " + chapLabel + ".";
    }
    return false;
}

std::string Game::missionWords(const faction::Mission& m, const std::string& viewer) const
{
    const auto* f = factions_.find(m.faction);
    const auto* tspec = faction_missions::tierSpec(m.tier);
    const std::string tierName = tspec ? tspec->name : (m.tier == 1 ? "Known" : m.tier == 2 ? "Trusted" : "Sworn");
    std::string what;
    if (!m.title.empty())
    {
        what = m.title;
        if (m.kind == "deliver")
            what += " — bring " + std::to_string(m.quantity) + " " + (m.item == "meal" ? "meals" : "bundles of herbs") + " to " + labelFor(viewer, m.official);
        else if (m.kind == "message")
            what += " — deliver to " + labelFor(viewer, m.to) + (m.place.empty() ? "" : " at " + m.place);
        else if (m.kind == "guard")
            what += " — watch " + m.place + " (" + std::to_string(std::max(1, int(std::round(m.seconds)))) + "s)";
        else if (m.kind == "patrol")
            what += " — patrol " + m.place;
        else if (m.kind == "survey")
            what += " — inspect " + m.place;
        else if (m.kind == "scent_sweep")
            what += " — scent-sweep " + m.place;
        else if (m.kind == "cache_drop")
            what += " — check stash at " + m.place;
        else if (m.kind == "inquire")
            what += " — consult " + std::to_string(m.targetCount) + " residents";
        else if (m.kind == "hunt")
            what += " — clear " + std::to_string(m.targetCount) + " wild " + (m.targetCount == 1 ? "threat" : "threats");
    }
    else if (m.kind == "deliver")
        what = "Bring " + std::to_string(m.quantity) + " " + (m.item == "meal" ? "meals" : "bundles of herbs") + " to " + labelFor(viewer, m.official);
    else if (m.kind == "message")
        what = "Carry a sealed letter to " + labelFor(viewer, m.to) + (m.place.empty() ? "" : " at " + m.place);
    else
        what = "Keep watch at " + m.place + " for " + std::to_string(std::max(1, int(std::round(m.seconds)))) + " seconds";
    return what + " (" + (f ? f->name : m.faction) + " · " + tierName + "; " + std::to_string(m.coins) + "p, +" +
           std::to_string(int(m.standing)) + " standing)";
}

std::string Game::missionProgressWords(const faction::Mission& m, const std::string& viewer) const
{
    if (m.readyToTurnIn)
        return "Objective complete — report to " + labelFor(viewer, m.official) + " to claim reward.";
    if (m.kind == "guard")
    {
        const int left = std::max(1, int(std::ceil(m.seconds - m.held)));
        return "Keep watch near " + labelFor(viewer, m.official) + " (" + std::to_string(left) + "s remaining).";
    }
    if (m.kind == "patrol")
    {
        const int left = std::max(1, int(std::ceil(m.seconds - m.held)));
        return m.held > 0 ? "Patrolling " + m.place + " (" + std::to_string(left) + "s remaining)."
                          : "Travel to " + m.place + " and patrol for " + std::to_string(int(m.seconds)) + "s.";
    }
    if (m.kind == "survey")
        return "Inspect " + m.place + " (Examine or Search the landmark).";
    if (m.kind == "scent_sweep")
        return "Scent-sweep " + m.place + " using the SMELL button.";
    if (m.kind == "cache_drop")
        return "Check the hidden drop at " + m.place + " (Search or Smell).";
    if (m.kind == "inquire")
        return "Consult residents (" + std::to_string(m.progress) + "/" + std::to_string(m.targetCount) + " spoken with).";
    if (m.kind == "hunt")
        return "Clear wild threats (" + std::to_string(m.progress) + "/" + std::to_string(m.targetCount) + " defeated).";
    if (m.kind == "message")
        return "Deliver the sealed dispatch to " + labelFor(viewer, m.to) + (m.place.empty() ? "" : " at " + m.place) + ".";
    return "Bring " + std::to_string(m.quantity) + " " + (m.item == "meal" ? "meals" : "bundles of herbs") + " to " + labelFor(viewer, m.official) + ".";
}

void Game::onFactionMissionPoi(const std::string& playerId, const std::string& landmarkId, const std::string& cellId, const std::string& actionKind)
{
    bool changed = false;
    for (auto& m : factions_.missions())
    {
        if (m.state != "taken" || m.taker != playerId || m.readyToTurnIn)
            continue;
        const bool matchesSpot = (!m.landmark.empty() && m.landmark == landmarkId) ||
                                 (!m.cell.empty() && m.cell == cellId && (m.landmark.empty() || !world_.landmark(m.landmark) || actionKind == "smell"));
        if (!matchesSpot)
            continue;
        bool okAction = false;
        if (m.kind == "survey")
            okAction = (actionKind == "examine" || actionKind == "search" || actionKind == "smell");
        else if (m.kind == "scent_sweep")
            okAction = (actionKind == "smell");
        else if (m.kind == "cache_drop")
            okAction = (actionKind == "search" || actionKind == "smell" || actionKind == "examine");
        if (!okAction)
            continue;
        m.progress = m.targetCount;
        m.readyToTurnIn = true;
        changed = true;
        if (auto* cl = clientOf(playerId))
            system(cl, "Faction mission objective complete (" + (m.title.empty() ? m.kind : m.title) +
                           ")! Return to " + labelFor(playerId, m.official) + " to report and claim your reward.");
    }
    if (changed)
        saveSoon();
}

void Game::onFactionMissionNpcTalk(const std::string& playerId, const std::string& npcId)
{
    if (npcId.empty())
        return;
    bool changed = false;
    for (auto& m : factions_.missions())
    {
        if (m.state != "taken" || m.taker != playerId || m.kind != "inquire" || m.readyToTurnIn)
            continue;
        if (npcId == m.official || m.visited.count(npcId))
            continue;
        m.visited.insert(npcId);
        m.progress = int(m.visited.size());
        changed = true;
        if (m.progress >= m.targetCount)
        {
            m.readyToTurnIn = true;
            if (auto* cl = clientOf(playerId))
                system(cl, "Faction inquiry complete (" + (m.title.empty() ? m.kind : m.title) +
                               ")! Return to " + labelFor(playerId, m.official) + " to report and claim your reward.");
        }
        else if (auto* cl = clientOf(playerId))
        {
            system(cl, (m.title.empty() ? std::string("Faction inquiry") : m.title) + ": " +
                           std::to_string(m.progress) + "/" + std::to_string(m.targetCount) + " residents consulted.");
        }
    }
    if (changed)
        saveSoon();
}

void Game::onFactionMissionHuntKill(const std::string& playerId, const std::string& victimLabel)
{
    static_cast<void>(victimLabel);
    bool changed = false;
    for (auto& m : factions_.missions())
    {
        if (m.state != "taken" || m.taker != playerId || m.kind != "hunt" || m.readyToTurnIn)
            continue;
        m.progress = std::min(m.targetCount, m.progress + 1);
        changed = true;
        if (m.progress >= m.targetCount)
        {
            m.readyToTurnIn = true;
            if (auto* cl = clientOf(playerId))
                system(cl, "Faction hunt complete (" + (m.title.empty() ? m.kind : m.title) +
                               ")! Return to " + labelFor(playerId, m.official) + " to claim your reward.");
        }
        else if (auto* cl = clientOf(playerId))
        {
            system(cl, (m.title.empty() ? std::string("Faction hunt") : m.title) + ": " +
                           std::to_string(m.progress) + "/" + std::to_string(m.targetCount) + " threats cleared.");
        }
    }
    if (changed)
        saveSoon();
}

void Game::completeMission(faction::Mission& m, double day)
{
    m.state = "done";
    const auto* c = chapters_.byId(m.chapter);
    if (!m.chapter.empty())
        factions_.change(m.faction, m.chapter, m.standing, "mission", day);
    if (auto* taker = world_.entity(m.taker); taker && !taker->npc)
    {
        taker->factionStanding[m.faction] = std::clamp(taker->factionStanding[m.faction] + m.standing, -100.0, 100.0);
        record(Character, m.taker);
    }
    if (c)
        chapters_.addRenown(m.chapter, "mission", m.renown, m.id, m.taker, now());
    // (Staged: the treasury topped up on demand, the reward held to the day's rewards cap by account holder: doc 79, 9.)
    m.coins = std::min(m.coins, world_.society().faucetRoom(m.taker, "rewardsADay"));
    const bool paid = m.coins > 0 && world_.society().shift("treasury", m.taker, "", 0, m.coins, "faction mission reward");
    if (paid)
        record(Economy, m.taker);
    if (auto* cl = clientOf(m.taker))
        system(cl, "The mission is done" + std::string(paid ? ": " + std::to_string(m.coins) + " pennies paid" : "") + ". The faction will remember it.");
    if (c)
    {
        tellChapter(c->id, "A mission for " + (factions_.find(m.faction) ? factions_.find(m.faction)->name : m.faction) + " is done. +" +
                               std::to_string(m.renown) + " renown.", m.taker);
        chapterAdvanced(c->id);
    }
    chapterViewsDirty_ = true;
    saveSoon();
}

void Game::missionTick(double dt, double day)
{
    for (auto& m : factions_.missions())
    {
        if ((m.state == "open" || m.state == "taken") && day >= m.expires)
        {
            if (m.state == "taken")
                if (auto* cl = clientOf(m.taker))
                    system(cl, "The day is out: the mission lapses.");
            m.state = "expired";
            continue;
        }
        if (m.state == "taken")
        {
            const auto* worker = world_.entity(m.taker);
            const auto* recipient = world_.entity(m.kind == "message" ? m.to : m.official);
            if (!worker || worker->dead || !recipient || recipient->dead)
            {
                m.state = "expired";
                if (auto* cl = clientOf(m.taker)) system(cl, "The mission can no longer be completed.");
                continue;
            }
        }
        // Keeping watch: time in the place counts while the one who took it is there.
        if (m.state == "taken" && m.kind == "guard")
        {
            const auto* e = world_.entity(m.taker);
            const auto* post = world_.entity(m.official);
            if (e && post && clientOf(m.taker) && e->cellId == m.cell && e->downedLeft <= 0 &&
                std::hypot(e->position.x - post->position.x, e->position.y - post->position.y) <= 12)
            {
                m.held += dt;
                if (m.held >= m.seconds) completeMission(m, day);
            }
            else m.held = 0;   // A watch is one continuous stretch near the post.
        }
        // Patrol sweep: spending steady time in the designated patrol area marks it complete for turn-in.
        if (m.state == "taken" && m.kind == "patrol" && !m.readyToTurnIn)
        {
            const auto* e = world_.entity(m.taker);
            if (e && !e->dead && e->downedLeft <= 0 && e->cellId == m.cell)
            {
                m.held += dt;
                if (m.held >= std::max(5.0, m.seconds))
                {
                    m.progress = m.targetCount;
                    m.readyToTurnIn = true;
                    if (auto* cl = clientOf(m.taker))
                        system(cl, "Patrol complete (" + (m.title.empty() ? m.place : m.title) +
                                       ")! Return to " + labelFor(m.taker, m.official) + " to report and claim your reward.");
                    saveSoon();
                }
            }
        }
    }
}

Result Game::takeMission(const std::string& id, const std::string& missionId)
{
    auto* m = factions_.mission(missionId);
    const auto* chapter = chapters_.of(id);
    if (!m || m->state != "open")
        return {false, m && m->taker == id ? "You have taken that on already." : "That mission isn't to be had.", missionId};
    std::string deny;
    if (!missionEligible(id, *m, &deny))
        return {false, deny.empty() ? "You do not yet meet the standing for that mission." : deny, missionId};
    m->state = "taken";
    m->taker = id;
    m->chapter = chapter ? chapter->id : std::string();
    m->progress = 0;
    m->held = 0;
    m->readyToTurnIn = false;
    m->visited.clear();
    saveSoon();
    return {true, "You take it on: " + missionWords(*m, id) + ".", missionId};
}

Result Game::deliverMission(const std::string& id, const std::string& missionId, std::int64_t& paid)
{
    paid = 0;
    auto* m = factions_.mission(missionId);
    const auto* me = world_.entity(id);
    const auto* to = m ? world_.entity(m->kind == "message" ? m->to : m->official) : nullptr;
    if (!m || m->state != "taken" || m->taker != id)
        return {false, "You have no such mission.", missionId};
    const double turnInReach = (m->kind == "deliver" || m->kind == "message") ? 4.0 : 8.5;
    if (!me || !to || to->cellId != me->cellId || std::hypot(to->position.x - me->position.x, to->position.y - me->position.y) > turnInReach ||
        world_.visionClarity(id, to->id) <= 0)
        return {false, "Go to " + labelFor(id, to ? to->id : std::string()) + " first.", missionId};
    if (m->kind == "guard")
        return {false, "Keeping watch is done by staying near the post.", missionId};
    if (m->kind == "deliver")
    {
        if (!world_.society().shift(id, m->official, m->item, m->quantity, 0, "faction mission goods"))
            return {false, "You haven't the goods.", missionId};
        record(Economy, id);
    }
    else if (m->kind != "message" && !m->readyToTurnIn)
    {
        return {false, missionProgressWords(*m, id), missionId};
    }
    const auto before = world_.society().cash(id);
    completeMission(*m, world_.calendarDays());
    paid = std::max<std::int64_t>(0, world_.society().cash(id) - before);
    return {true, "The mission is done.", missionId};
}

Result Game::giveBackMission(const std::string& id, const std::string& missionId)
{
    // Free, with no penalty (the user's answer, doc 83): the mission is back on the board for anyone.
    auto* m = factions_.mission(missionId);
    if (!m || m->state != "taken" || m->taker != id)
        return {false, "That isn't work of yours to give back.", missionId};
    m->state = "open";
    m->taker.clear();
    m->chapter.clear();
    m->held = 0;
    m->progress = 0;
    m->readyToTurnIn = false;
    m->visited.clear();
    chapterViewsDirty_ = true;
    saveSoon();
    return {true, "You give back: " + missionWords(*m, id) + ".", missionId};
}

bool Game::factionCommand(Connection* c, const Value& j, Result& result)
{
    const std::string id = c->entityId, verb = j.string("verb"), target = j.string("target");
    const double day = world_.calendarDays();
    auto* me = world_.entity(id);
    const auto* official = world_.entity(target);
    const auto* chapter = chapters_.of(id);
    const double reach = (verb == "missions" || verb == "join" || verb == "leave") ? 8.5 : 3.0;
    const auto near = [&](const Entity* e) {
        return me && e && e->cellId == me->cellId && std::hypot(e->position.x - me->position.x, e->position.y - me->position.y) <= reach &&
               world_.visionClarity(id, e->id) > 0;
    };
    const auto factionId = official ? officialOf(target) : j.string("faction");
    if (verb == "leave")
    {
        if (!me || me->factionAffiliation.empty())
            result = {false, "You are not currently affiliated with a faction.", {}};
        else if (me->factionAffiliation == "warden_order")
            result = {false, "The Warden Order's oath cannot be dropped casually through a menu.", {}};
        else
        {
            const std::string oldName = factions_.find(me->factionAffiliation) ? factions_.find(me->factionAffiliation)->name : me->factionAffiliation;
            me->factionAffiliation.clear();
            record(Character, id);
            result = {true, "You step away from " + oldName + " (your earned standing remains intact).", {}};
        }
        return true;
    }
    if (verb == "join")
    {
        if (!me || factionId.empty() || !near(official))
        {
            result = {false, "Stand beside an official at the faction's headquarters to join.", target};
            return true;
        }
        if (factionId == "warden_order")
        {
            result = {false, "The Warden Order accepts only Quickened wolves through Warden induction, Candidateship, or the Whitefang Outpost.", target};
            return true;
        }
        const std::string fname = factions_.find(factionId) ? factions_.find(factionId)->name : factionId;
        me->factionAffiliation = factionId;
        me->factionStanding[factionId] = std::max(me->factionStanding[factionId], 15.0);
        record(Character, id);
        result = {true, "You are now affiliated with " + fname + "! You may take their missions here—or leave anytime from their headquarters.", factionId};
        return true;
    }
    if (verb == "abandon" || verb == "giveback")
    {
        result = giveBackMission(id, j.string("mission"));
        return true;
    }
    if (verb != "take" && verb != "deliver" && (!near(official) || factionId.empty()))
    {
        result = {false, "Find one of the faction's officials and go close to them.", target};
        return true;
    }
    if (!chapter && verb != "deliver" && verb != "missions" && verb != "take")
    {
        result = {false, "Factions deal with Chapters, not with one wolf alone.", target};
        return true;
    }
    if (verb == "report" || verb == "payreport")
    {
        bool paid = false;
        if (verb == "payreport")
        {
            // (5p, and a tithe 20p.)
            const auto fee = reportFee(id);
            paid = world_.society().shift(id, target, "", 0, fee, "faction report fee");
            if (!paid)
            {
                result = {false, "You haven't " + std::to_string(fee) + " pennies.", target};
                return true;
            }
            record(Economy, id);
        }
        result = {true, factionReport(id, target, paid), target};
    }
    else if (verb == "tellexpulsion")
    {
        factions_.hear(factionId, chapter->id, day);
        chapterViewsDirty_ = true;
        result = {true, "\"So they're no longer yours. We'll mark it.\"", target};
    }
    else if (verb == "tithe")
    {
        const std::int64_t amount = titheFee(id);
        if (!world_.society().shift(id, "treasury", "", 0, amount, "faction tithe"))
        {
            result = {false, amount == 20 ? "A tithe is twenty pennies." : "A tithe is " + std::to_string(amount) + " pennies.", target};
            return true;
        }
        record(Economy, id);
        const double moved = factions_.change(factionId, chapter->id, 1, "tithe", day, 4);
        chapterViewsDirty_ = true;
        result = {true, moved > 0 ? "\"The faction thanks your Chapter.\"" : "\"Generous. We've had enough of your coin this week, though.\"", target};
    }
    else if (verb == "missions")
    {
        // The board: open to solo wolves and Chapters across 3 standing tiers (Known +10, Trusted +40, Sworn +75).
        missionBoard(factionId, target, day);
        double personal = 0.0;
        if (me)
            if (const auto it = me->factionStanding.find(factionId); it != me->factionStanding.end())
                personal = it->second;
        const bool member = me && (me->factionAffiliation == factionId || (factionId == "warden_order" && World::isSwornWarden(*me)));
        auto e = Value::object();
        e.add("type", "missions");
        e.add("factionId", factionId);
        e.add("faction", factions_.find(factionId) ? factions_.find(factionId)->name : factionId);
        e.add("giver", names::capitalised(labelFor(id, target)));
        e.add("personalStanding", std::round(personal));
        e.add("standingBand", faction::band(personal));
        e.add("affiliated", member);
        if (const auto* giver = world_.entity(target)) e.add("appearance", wire::appearance(giver->appearance));
        auto tiersArr = Value::array();
        for (const auto& t : faction_missions::tiers())
        {
            auto tj = Value::object();
            tj.add("tier", t.tier);
            tj.add("name", t.name);
            tj.add("standingRequired", t.standingRequired);
            tj.add("description", t.description);
            tiersArr.push(tj);
        }
        e.add("tiers", tiersArr);
        auto list = Value::array();
        for (const auto& m : factions_.missions())
        {
            if (m.faction != factionId || (m.state != "open" && m.taker != id))
                continue;
            std::string denyReason;
            const bool allowed = missionEligible(id, m, &denyReason);
            const auto* tspec = faction_missions::tierSpec(m.tier);
            auto o = Value::object();
            o.add("id", m.id);
            o.add("title", m.title.empty() ? missionWords(m, id) : m.title);
            o.add("category", m.category);
            o.add("briefing", m.briefing);
            o.add("objective", m.objective.empty() ? missionProgressWords(m, id) : m.objective);
            o.add("progressText", missionProgressWords(m, id));
            o.add("text", missionWords(m, id));
            o.add("kind", m.kind);
            o.add("place", m.place);
            o.add("cell", m.cell);
            o.add("landmark", m.landmark);
            o.add("tier", m.tier);
            o.add("tierName", tspec ? tspec->name : (m.tier == 1 ? "Known" : m.tier == 2 ? "Trusted" : "Sworn"));
            o.add("standingRequired", tspec ? tspec->standingRequired : (m.tier == 1 ? 10.0 : m.tier == 2 ? 40.0 : 75.0));
            o.add("coins", double(m.coins));
            o.add("reward", double(m.coins));
            o.add("standing", m.standing);
            o.add("renown", m.renown);
            o.add("progress", m.progress);
            o.add("targetCount", m.targetCount);
            o.add("readyToTurnIn", m.readyToTurnIn);
            o.add("state", m.state);
            o.add("allowed", allowed);
            if (!allowed && !denyReason.empty())
                o.add("reason", denyReason);
            list.push(o);
        }
        e.add("missions", list);
        send(c, e);
        result = {true, {}, target};
    }
    else if (verb == "take")
        result = takeMission(id, j.string("mission"));
    else if (verb == "deliver")
    {
        std::int64_t paid = 0;
        result = deliverMission(id, j.string("mission"), paid);
        if (result.ok)
            result.message.clear();                 // (completeMission has told them.)
    }
    else
        return false;
    return true;
}

bool Game::factionTrade(const std::string& playerId, const std::string& merchantId, bool buy, Result& refusal)
{
    // A faction's merchants and a member's Chapter (4.3): Hostile and worse are turned away.
    const auto* member = factions_.memberOf(merchantId);
    const auto* c = chapters_.of(playerId);
    if (!member || !c || !buy)
        return true;
    const double eff = standingOf(member->first, c->id);
    if (eff <= -40)
    {
        refusal = {false, "\"I don't serve the " + c->name + "'s sort.\"", merchantId};
        return false;
    }
    return true;
}

void Game::afterFactionTrade(const std::string& playerId, const std::string& merchantId, std::int64_t spent)
{
    const auto* member = factions_.memberOf(merchantId);
    const auto* c = chapters_.of(playerId);
    if (!member || !c || spent <= 0)
        return;
    const double eff = standingOf(member->first, c->id);
    const double day = world_.calendarDays();
    if (eff <= -15)
    {
        // Distrusted: a quarter more, purse to purse.
        const auto extra = std::max<std::int64_t>(1, (spent + 3) / 4);
        if (world_.society().shift(playerId, merchantId, "", 0, extra, "faction surcharge"))
            if (auto* cl = clientOf(playerId))
                system(cl, "\"For your Chapter's sort, it's " + std::to_string(extra) + " more.\"");
    }
    // Its quartermasters' terms (4.3): a Chapter it trusts pays 15% less, one sworn to it 25% less (given back, purse
    // to purse, after the sale: the trade itself is untouched).
    // Staged (doc 79, 7.8, D28): capped per Chapter a week (the rule factionDiscountMost), so a loop through it wins at
    // most the cap; the merchant's purse topped up to pay it (a staged payer: shift's topUp), never short. The cap is in
    // Society::payFactionDiscount, the one path a discount is paid by.
    auto& society = world_.society();
    const std::int64_t terms = eff >= 40 ? spent * (eff >= 75 ? 25 : 15) / 100 : 0;
    if (const auto back = society.payFactionDiscount(merchantId, playerId, c->id, terms); back > 0)
    {
        if (auto* cl = clientOf(playerId))
            system(cl, "\"For a friend of " + (factions_.find(member->first) ? factions_.find(member->first)->name : member->first) + ", " +
                           std::to_string(back) + " back.\"");
    }
    // Trade with its merchants: +1 a mark... a little at a time, at most 3 a week (4.2).
    factionTradePennies_[member->first + "|" + c->id] += spent;
    auto& pennies = factionTradePennies_[member->first + "|" + c->id];
    while (pennies >= 50)
    {
        pennies -= 50;
        factions_.change(member->first, c->id, 1, "trade", day, 3);
    }
}

void Game::factionScene(const std::string& cellId, const std::string& chapterId)
{
    // A Chapter scene held in a faction's halls (a place it claims): +1, at most 5 a week.
    if (const auto* cell = world_.cell(cellId); cell && !cell->factionClaims.empty())
        factions_.change(cell->factionClaims.front(), chapterId, 1, "scenes in its halls", world_.calendarDays(), 5);
}

std::string Game::factionContext(const std::string& npcId, const std::string& playerId) const
{
    const auto* member = factions_.memberOf(npcId);
    const auto* c = chapters_.of(playerId);
    const auto* f = member ? factions_.find(member->first) : nullptr;
    if (!f || !c)
        return {};
    return " Your faction (" + f->name + ") regards " + c->name + ", whose colours this wolf wears, as " +
           lowered(faction::band(standingOf(f->id, c->id))) + ".";
}

Value Game::standingsView(const std::string& chapterId) const
{
    auto list = Value::array();
    for (const auto& [id, f] : factions_.all())
    {
        const double eff = standingOf(id, chapterId), earned = factions_.earned(id, chapterId);
        auto o = Value::object();
        o.add("id", id);
        o.add("name", f.name);
        o.add("band", faction::band(eff));
        o.add("stance", factions_.stanceOf(id, chapterId, chapterMembers(chapterId)));
        // Never the number, never whose deeds (4.2b): only that something weighs.
        if (std::string(faction::band(eff)) != faction::band(earned))
            o.add("weighs", "Something weighs on your name with " + f.name + ".");
        list.push(o);
    }
    return list;
}
} // namespace ratw::game
