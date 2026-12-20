// Cat-and-mouse Quickened Maverick rumor & Warden hunt engine (RatwWardenHunt.h).
#include "RatwWorld.h"

#include "RatwAppearance.h"
#include "RatwBattle.h"
#include "RatwGifts.h"
#include "RatwInjury.h"
#include "RatwItems.h"
#include "RatwNames.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace ratw
{
namespace
{
std::string headingWords(double facing)
{
    const int oct = ((int(std::lround(facing / (3.14159265358979323846 / 4.0))) % 8) + 8) % 8;
    static constexpr const char* const Dirs[8] = {
        "heading east", "heading south-east", "heading south", "heading south-west",
        "heading west", "heading north-west", "heading north", "heading north-east",
    };
    return Dirs[oct];
}

std::string agoWords(double elapsedSeconds)
{
    if (elapsedSeconds < 60)
        return "moments ago";
    const int mins = int(std::round(elapsedSeconds / 60.0));
    if (mins < 60)
        return std::to_string(mins) + (mins == 1 ? " minute ago" : " minutes ago");
    const int hrs = int(std::round(elapsedSeconds / 3600.0));
    return std::to_string(hrs) + (hrs == 1 ? " hour ago" : " hours ago");
}

bool wearingDisguise(const Entity& e)
{
    const auto head = e.worn.find("head");
    if (head != e.worn.end() && (head->second == "wool_hood" || head->second == "mourning_veil" || head->second == "quilted_hood"))
        return true;
    return false;
}
} // namespace

bool World::isSwornWarden(const Entity& e)
{
    if (e.wardenOrder)
        return true;
    if (const auto sh = e.worn.find("shoulders"); sh != e.worn.end() && sh->second == "warden_cloak")
        return true;
    for (const auto& t : e.titles)
        if (t.title == "Warden" || t.title == "Warden Candidate")
            return true;
    return false;
}

bool World::isMaverick(const Entity& e)
{
    return !e.npc && !e.dead && e.quickened && !isSwornWarden(e);
}

std::string World::wolfLookDescription(const Entity& e) const
{
    std::string desc = names::describe(e.appearance, e.age);
    if (desc.empty())
        desc = "a wolf of unremarkable coat";
    // Include any lasting scars or marks to make the rumor vivid and recognizable.
    std::vector<std::string> marks;
    for (const auto& inj : e.injuries)
        if (inj.kind == "lasting")
        {
            std::string n = injury::name(inj);
            if (!n.empty())
            {
                n[0] = char(std::tolower(static_cast<unsigned char>(n[0])));
                marks.push_back("a " + n);
            }
        }
    if (!marks.empty())
        desc += " with " + marks.front();
    return desc;
}

bool World::npcKnowsMaverickName(const std::string& npcId, const std::string& maverickId) const
{
    const auto* b = bonds_.find(npcId, maverickId);
    return b != nullptr && b->familiarity >= 10.0;
}

std::string World::cellLabel(const std::string& cellId) const
{
    if (const auto* c = cell(cellId))
        return c->name.empty() ? cellId : c->name;
    return cellId;
}

int World::reportQuickenedPower(const std::string& maverickId, const std::string& abilityName,
                                const std::vector<std::string>& npcWitnesses)
{
    auto* m = entity(maverickId);
    if (!m || !isMaverick(*m))
        return 0;

    // Gather NPC witnesses: explicit witnesses plus any awake non-transient NPC in line-of-sight nearby.
    std::set<std::string> witnesses;
    for (const auto& id : npcWitnesses)
        if (const auto* o = entity(id); o && o->npc && !o->dead && !o->transient)
            witnesses.insert(id);
    for (const auto* o : entitiesIn(m->cellId))
        if (o && o->npc && !o->dead && !o->transient &&
            std::hypot(o->position.x - m->position.x, o->position.y - m->position.y) <= 28.0 &&
            visionClarity(o->id, maverickId) > 0)
            witnesses.insert(o->id);

    // Crucial rule: ONLY witnessed Quickened powers create rumors and spawn Warden Outpost missions!
    if (witnesses.empty())
        return 0;

    const std::string look = wolfLookDescription(*m);
    const std::string fam = m->gift.empty() ? "unknown" : m->gift;
    const std::string famName = m->gift.empty() ? "Quickened" : gifts::name(m->gift);
    const std::string power = abilityName.empty() ? (famName + " power") : abilityName;
    const std::string place = cellLabel(m->cellId);
    const std::string heading = headingWords(m->facing);
    const std::string evt = "Witnessed using Quickened " + famName + " magic (" + power + ") in " + place;

    std::string reportedName;
    for (const auto& nid : witnesses)
    {
        MaverickRumor r;
        r.maverickId = maverickId;
        r.description = look;
        r.knownName = npcKnowsMaverickName(nid, maverickId) ? m->name : std::string();
        if (!r.knownName.empty() && reportedName.empty())
            reportedName = r.knownName;
        r.giftFamily = fam;
        r.powerSeen = power;
        r.eventSummary = evt;
        r.lastCellId = m->cellId;
        r.lastCellName = place;
        r.directionHint = heading;
        r.seenAt = time_;
        r.firsthand = true;
        wardenHunt_.npcRumors[nid][maverickId] = std::move(r);
    }

    // Spawn or refresh a sparse Warden Outpost dossier (no magical live GPS!).
    WardenDossier* active = nullptr;
    for (auto& [did, d] : wardenHunt_.dossiers)
        if (d.maverickId == maverickId && (d.status == "open" || d.status == "claimed"))
        {
            active = &d;
            break;
        }
    if (!active)
    {
        const std::string did = "dos-" + std::to_string(++wardenHunt_.nextDossier);
        WardenDossier d;
        d.id = did;
        d.maverickId = maverickId;
        d.status = "open";
        d.description = look;
        d.knownName = reportedName; // Empty unless a witness actually knew the Maverick's name!
        d.giftFamily = fam;
        d.initialEvent = evt;
        d.lastKnownCell = m->cellId;
        d.lastKnownCellName = place;
        d.lastDirection = heading;
        d.spawnedAt = time_;
        d.lastReportAt = time_;
        wardenHunt_.dossiers[did] = std::move(d);
        recordEvent({"warden dossier", maverickId, did, m->cellId, 0, 0, fam, int(witnesses.size()), 0, evt});
    }
    else
    {
        active->lastReportAt = time_;
        if (active->knownName.empty() && !reportedName.empty())
            active->knownName = reportedName;
        // Note: while a dossier is "claimed", we intentionally do NOT auto-teleport live GPS updates to the Warden;
        // the Warden must question NPCs along the trail to uncover fresh sightings!
        if (active->status == "open")
        {
            active->lastKnownCell = m->cellId;
            active->lastKnownCellName = place;
            active->lastDirection = heading;
            active->initialEvent = evt;
        }
    }

    // Alert the Maverick immediately that someone witnessed their Quickening!
    wardenHunt_.trackingHeat[maverickId] = std::max(wardenHunt_.trackingHeat[maverickId], 1);
    wardenHunt_.lastAlertAt[maverickId] = time_;
    notice(maverickId,
           "A nearby resident freezes, eyes wide at your Quickened " + famName +
               " power—rumors of your look will spread toward the Whitefang Warden Outpost.");
    return int(witnesses.size());
}

void World::tendWardenHunts(double dt)
{
    // Expire unanswered Candidateship & custody offers cleanly.
    for (auto& [did, d] : wardenHunt_.dossiers)
    {
        if (!d.recruitOfferFrom.empty() && time_ >= d.recruitOfferUntil)
            d.recruitOfferFrom.clear();
        if (!d.custodyOfferFrom.empty() && time_ >= d.custodyOfferUntil)
            d.custodyOfferFrom.clear();
    }
    for (auto it = wardenHunt_.custodyOffers.begin(); it != wardenHunt_.custodyOffers.end();)
        it = (time_ >= it->second.second) ? wardenHunt_.custodyOffers.erase(it) : std::next(it);

    // Automatic Outpost Escape: the moment a Maverick on the 'escape' path steps out of warden_outpost_hall into the snow,
    // their escape completes automatically with zero slash commands needed!
    if (cells_.count("warden_outpost_hall") > 0 && !wardenHunt_.outpostArcs.empty())
    {
        std::vector<std::string> escapedNow;
        for (const auto& [mavId, arc] : wardenHunt_.outpostArcs)
            if (arc.state == "escape")
                if (const auto* m = entity(mavId); m && !m->dead && m->cellId != "warden_outpost_hall")
                    escapedNow.push_back(mavId);
        for (const auto& mavId : escapedNow)
            if (const auto done = completeOutpostOath(mavId); done.ok && !done.message.empty())
                notice(mavId, done.message);
    }

    if (wardenHunt_.npcRumors.empty() && wardenHunt_.dossiers.empty())
        return;

    // 1. Gossip spread: NPCs who know a Maverick rumor pass secondhand versions to nearby awake NPCs.
    wardenHunt_.gossipAccum += dt;
    if (wardenHunt_.gossipAccum >= 25.0)
    {
        wardenHunt_.gossipAccum = 0;
        std::vector<std::tuple<std::string, std::string, MaverickRumor>> toAdd;
        for (const auto& [nid, byMav] : wardenHunt_.npcRumors)
        {
            const auto* speaker = entity(nid);
            if (!speaker || speaker->dead || speaker->posture == "lying")
                continue;
            int spreadCount = 0;
            for (const auto* peer : entitiesIn(speaker->cellId))
            {
                if (!peer || !peer->npc || peer->dead || peer->transient || peer->id == nid || peer->posture == "lying")
                    continue;
                if (std::hypot(peer->position.x - speaker->position.x, peer->position.y - speaker->position.y) > 14.0)
                    continue;
                for (const auto& [mavId, rum] : byMav)
                {
                    if (time_ - rum.seenAt > 86400.0 * 3.0)
                        continue; // Very stale rumor stops spreading.
                    const auto existing = wardenHunt_.npcRumors.find(peer->id);
                    const bool already = existing != wardenHunt_.npcRumors.end() && existing->second.count(mavId) > 0;
                    if (already && existing->second.at(mavId).seenAt >= rum.seenAt &&
                        (!existing->second.at(mavId).knownName.empty() || rum.knownName.empty()))
                        continue;
                    MaverickRumor copy = rum;
                    copy.firsthand = false;
                    // If the listening NPC actually knows this Maverick by name, they connect the description to the name!
                    if (copy.knownName.empty() && npcKnowsMaverickName(peer->id, mavId))
                        if (const auto* mav = entity(mavId))
                            copy.knownName = mav->name;
                    toAdd.emplace_back(peer->id, mavId, std::move(copy));
                    if (++spreadCount >= 2)
                        break;
                }
                if (spreadCount >= 2)
                    break;
            }
        }
        for (auto& [pid, mavId, rum] : toAdd)
            wardenHunt_.npcRumors[pid][mavId] = std::move(rum);
    }

    // 2. Trail spottings: if a Maverick passes openly near an NPC who already heard a rumor about them,
    //    that NPC records a fresh firsthand spotting (where & which way they went!).
    wardenHunt_.spotAccum += dt;
    if (wardenHunt_.spotAccum >= 10.0)
    {
        wardenHunt_.spotAccum = 0;
        for (const auto& [id, e] : entities_)
        {
            if (!isMaverick(e))
                continue;
            // Sneaking/crouching or wearing a concealing hood/veil gives Mavericks real stealth counterplay!
            if (e.posture == "crouching" || wearingDisguise(e))
                continue;
            for (const auto* npc : entitiesIn(e.cellId))
            {
                if (!npc || !npc->npc || npc->dead || npc->transient || npc->posture == "lying")
                    continue;
                auto it = wardenHunt_.npcRumors.find(npc->id);
                if (it == wardenHunt_.npcRumors.end())
                    continue;
                auto rit = it->second.find(id);
                if (rit == it->second.end())
                    continue;
                if (std::hypot(npc->position.x - e.position.x, npc->position.y - e.position.y) > 14.0)
                    continue;
                if (visionClarity(npc->id, id) <= 0.1)
                    continue;
                auto& r = rit->second;
                r.lastCellId = e.cellId;
                r.lastCellName = cellLabel(e.cellId);
                r.directionHint = headingWords(e.facing);
                r.seenAt = time_;
                r.firsthand = true;
                if (r.knownName.empty() && npcKnowsMaverickName(npc->id, id))
                    r.knownName = e.name;
            }
        }
    }

    // 3. Maverick proximity awareness: Mavericks sense when a hunting Warden is closing in!
    wardenHunt_.senseAccum += dt;
    if (wardenHunt_.senseAccum >= 8.0)
    {
        wardenHunt_.senseAccum = 0;
        for (const auto& [did, d] : wardenHunt_.dossiers)
        {
            if (d.status != "claimed" || d.assignedWarden.empty())
                continue;
            const auto* warden = entity(d.assignedWarden);
            const auto* mav = entity(d.maverickId);
            if (!warden || !mav || warden->dead || mav->dead)
                continue;
            const double lastAlert = wardenHunt_.lastAlertAt.count(d.maverickId) ? wardenHunt_.lastAlertAt[d.maverickId] : -1e9;
            if (warden->cellId == mav->cellId)
            {
                const double dist = std::hypot(warden->position.x - mav->position.x, warden->position.y - mav->position.y);
                if (dist <= 18.0)
                {
                    wardenHunt_.trackingHeat[d.maverickId] = 3;
                    if (time_ - lastAlert >= 30.0)
                    {
                        wardenHunt_.lastAlertAt[d.maverickId] = time_;
                        notice(d.maverickId,
                               "Sharp mountain pine, oiled wool, and cold ozone cut through the air—a sworn Warden is close on your trail!");
                    }
                }
                else
                {
                    wardenHunt_.trackingHeat[d.maverickId] = std::max(wardenHunt_.trackingHeat[d.maverickId], 2);
                    if (time_ - lastAlert >= 60.0)
                    {
                        wardenHunt_.lastAlertAt[d.maverickId] = time_;
                        notice(d.maverickId,
                               "Your hackles prickle—a wolf in a black cloak with silver hemming is somewhere in " + cellLabel(mav->cellId) + ".");
                    }
                }
            }
            else if (!communityOf(warden->cellId).empty() && communityOf(warden->cellId) == communityOf(mav->cellId))
            {
                wardenHunt_.trackingHeat[d.maverickId] = std::max(wardenHunt_.trackingHeat[d.maverickId], 2);
            }
        }
    }
}

void World::ensureNpcMaverickFallback()
{
    // If any human-player or NPC Maverick dossier is already open or claimed, keep the board clean.
    for (const auto& [did, d] : wardenHunt_.dossiers)
        if (d.status == "open" || d.status == "claimed")
            return;

    const bool isRidgemere = cells_.count("w_ridgemere_1_1") > 0;
    std::string witnessId, sightCell, hideCell;
    double hideX = 0, hideY = 0;
    if (isRidgemere)
    {
        witnessId = entity("rm_orla_rainworth") ? "rm_orla_rainworth" : std::string();
        sightCell = "w_ridgemere_1_1";
        hideCell = cells_.count("w_ridgemere_6_1") ? "w_ridgemere_6_1" : "w_ridgemere_1_1";
        hideX = 142.0;
        hideY = 108.0;
    }
    else
    {
        for (const auto& [id, e] : entities_)
            if (e.npc && !e.dead && !e.transient)
            {
                witnessId = id;
                sightCell = hideCell = e.cellId;
                hideX = e.position.x + 9.0;
                hideY = e.position.y + 2.0;
                break;
            }
    }
    if (sightCell.empty())
        return;

    const std::string did = "dos-" + std::to_string(++wardenHunt_.nextDossier);
    const std::string npcId = "npc_mav_" + did;
    WardenDossier d;
    d.id = did;
    d.maverickId = npcId;
    d.status = "open";
    d.isNpcMaverick = true;
    d.description = "a lean smoke-grey timber wolf with singed ear-tips and a soot-darkened muzzle";
    d.knownName = ""; // Uncovered when a Warden questions the eyewitness!
    d.giftFamily = "fire";
    d.initialEvent = "Reported flaring Quickened Fire magic near " + cellLabel(sightCell) + " before bolting north";
    d.lastKnownCell = sightCell;
    d.lastKnownCellName = cellLabel(sightCell);
    d.lastDirection = "heading north toward " + cellLabel(hideCell);
    d.npcHideoutCell = hideCell;
    d.npcHideoutX = hideX;
    d.npcHideoutY = hideY;
    d.spawnedAt = d.lastReportAt = time_;
    wardenHunt_.dossiers[did] = d;

    if (!witnessId.empty())
    {
        MaverickRumor r;
        r.maverickId = npcId;
        r.description = d.description;
        r.knownName = "Soren Frostspark";
        r.giftFamily = "fire";
        r.powerSeen = "Flamethrower";
        r.eventSummary = d.initialEvent;
        r.lastCellId = hideCell;
        r.lastCellName = cellLabel(hideCell);
        r.directionHint = "sheltering near " + cellLabel(hideCell);
        r.seenAt = time_;
        r.firsthand = true;
        wardenHunt_.npcRumors[witnessId][npcId] = std::move(r);
    }
}

std::vector<WardenDossier> World::openWardenDossiers() const
{
    std::vector<WardenDossier> out;
    for (const auto& [did, d] : wardenHunt_.dossiers)
        if (d.status == "open" || d.status == "claimed")
            out.push_back(d);
    return out;
}

const WardenDossier* World::activeWardenHunt(const std::string& wardenId) const
{
    for (const auto& [did, d] : wardenHunt_.dossiers)
        if (d.status == "claimed" && d.assignedWarden == wardenId)
            return &d;
    return nullptr;
}

const WardenDossier* World::dossierForMaverick(const std::string& maverickId) const
{
    for (const auto& [did, d] : wardenHunt_.dossiers)
        if (d.maverickId == maverickId && (d.status == "open" || d.status == "claimed"))
            return &d;
    return nullptr;
}

int World::maverickTrackingHeat(const std::string& maverickId) const
{
    const auto it = wardenHunt_.trackingHeat.find(maverickId);
    return it == wardenHunt_.trackingHeat.end() ? 0 : it->second;
}

Result World::claimWardenDossier(const std::string& wardenId, const std::string& dossierId)
{
    const auto* w = entity(wardenId);
    if (!w || w->npc || !isSwornWarden(*w))
        return {false, "Only sworn Wardens of the Order may take dossiers from the Outpost.", {}};
    if (activeWardenHunt(wardenId))
        return {false, "You already hold an active Maverick dossier. Resolve it before taking another.", {}};
    // Must be at the Whitefang Warden Outpost (or in a test world without warden_outpost_hall, anywhere).
    const bool hasOutpost = cells_.count("warden_outpost_hall") > 0;
    if (hasOutpost && w->cellId != "warden_outpost_hall" && w->cellId != "w_ridgemere_7_0")
        return {false, "Return to the Whitefang Warden Outpost in the northern mountains to claim a Maverick dossier.", {}};

    WardenDossier* target = nullptr;
    if (!dossierId.empty())
    {
        if (auto it = wardenHunt_.dossiers.find(dossierId); it != wardenHunt_.dossiers.end())
            target = &it->second;
    }
    else
    {
        for (auto& [did, d] : wardenHunt_.dossiers)
            if (d.status == "open")
            {
                target = &d;
                break;
            }
    }
    if (!target || target->status != "open")
        return {false, "No unclaimed Maverick dossier matches that request at the Outpost board.", {}};

    target->status = "claimed";
    target->assignedWarden = wardenId;
    const std::string who = target->knownName.empty() ? "Identity unknown" : ("Known as " + target->knownName);
    const std::string msg =
        "Dossier " + target->id + " claimed (" + who + " — " + target->description + "). "
        "Last reported near " + target->lastKnownCellName + " (" + target->initialEvent + "). "
        "Order Directive: question local residents for rumors and sightings to track them down. "
        "Prioritize recruiting them under the silver hem; neutralize only if they refuse.";

    // Subtle cat-and-mouse alert to the hunted Maverick!
    wardenHunt_.trackingHeat[target->maverickId] = std::max(wardenHunt_.trackingHeat[target->maverickId], 1);
    wardenHunt_.lastAlertAt[target->maverickId] = time_;
    notice(target->maverickId,
           "A cold unease settles between your shoulders—word along the mountain road says a Warden has claimed a black-wax dossier from the Whitefang Outpost matching your look.");
    recordEvent({"warden hunt claimed", wardenId, target->maverickId, w->cellId, 0, 0, target->id, 0, 0, who});
    return {true, msg, target->id};
}

Result World::askNpcMaverickRumor(const std::string& wardenId, const std::string& npcId)
{
    const auto* w = entity(wardenId);
    if (!w || w->npc || !isSwornWarden(*w))
        return {false, "Only a sworn Warden can question residents under Concord mandate.", {}};
    WardenDossier* dos = nullptr;
    for (auto& [did, d] : wardenHunt_.dossiers)
        if (d.status == "claimed" && d.assignedWarden == wardenId)
        {
            dos = &d;
            break;
        }
    if (!dos)
        return {false, "Claim a Maverick dossier at the Whitefang Warden Outpost before questioning locals.", {}};

    const Entity* npc = nullptr;
    if (!npcId.empty())
        npc = entity(npcId);
    else
    {
        double best = 9.0;
        for (const auto* o : entitiesIn(w->cellId))
            if (o && o->npc && !o->dead && !o->transient)
                if (const double dist = std::hypot(o->position.x - w->position.x, o->position.y - w->position.y); dist < best)
                    best = dist, npc = o;
    }
    if (!npc || !npc->npc || npc->dead)
        return {false, "There is no resident nearby to question.", {}};
    if (npc->cellId != w->cellId || std::hypot(npc->position.x - w->position.x, npc->position.y - w->position.y) > 8.0)
        return {false, "Step closer to " + npc->name + " to question them.", {}};

    const auto nit = wardenHunt_.npcRumors.find(npc->id);
    const MaverickRumor* rum = (nit != wardenHunt_.npcRumors.end() && nit->second.count(dos->maverickId))
                                   ? &nit->second.at(dos->maverickId)
                                   : nullptr;

    // Solo NPC Maverick dossier: questioning an eyewitness spawns the rogue Quickened NPC at their hiding spot!
    if (rum && dos->isNpcMaverick && !dos->npcSpawned && !dos->npcHideoutCell.empty())
    {
        dos->npcSpawned = true;
        Entity rogue;
        rogue.id = dos->maverickId;
        rogue.name = !rum->knownName.empty() ? rum->knownName : "Frost-Spark Maverick";
        rogue.description = dos->description;
        rogue.npc = true;
        rogue.transient = true;
        rogue.quickened = true;
        rogue.gift = dos->giftFamily;
        rogue.cellId = dos->npcHideoutCell;
        rogue.position = {dos->npcHideoutX, dos->npcHideoutY};
        rogue.age = 27;
        rogue.strength = 54;
        rogue.fightingSkill = 36;
        entities_[rogue.id] = std::move(rogue);
        entitiesChanged();
    }

    // Even questioning an NPC who knows the Maverick—or any local in the same town as the Maverick—can spook word back!
    if (const auto* mav = entity(dos->maverickId); mav && !mav->dead)
    {
        const bool samePlace = mav->cellId == w->cellId ||
                               (!communityOf(mav->cellId).empty() && communityOf(mav->cellId) == communityOf(w->cellId));
        if (samePlace || rum != nullptr)
        {
            wardenHunt_.trackingHeat[dos->maverickId] = std::max(wardenHunt_.trackingHeat[dos->maverickId], samePlace ? 2 : 1);
            const double lastAlert = wardenHunt_.lastAlertAt.count(dos->maverickId) ? wardenHunt_.lastAlertAt[dos->maverickId] : -1e9;
            if (time_ - lastAlert >= 20.0)
            {
                wardenHunt_.lastAlertAt[dos->maverickId] = time_;
                notice(dos->maverickId,
                       "Whispered glances follow you—word says a wolf in a black cloak with silver hemming was just questioning locals in " +
                           cellLabel(w->cellId) + " about someone matching your coat.");
            }
        }
    }

    if (!rum)
        return {true, npc->name + " eyes the silver hem of your cloak nervously and shakes their head. \"I haven't seen any Quickened wolf matching that description, Warden.\"", {}};

    // Merge every new piece of intelligence into the Warden's active dossier!
    std::vector<std::string> gained;
    if (!rum->knownName.empty() && dos->knownName.empty())
    {
        dos->knownName = rum->knownName;
        gained.push_back("Name identified: " + rum->knownName);
    }
    if (!rum->description.empty() && rum->description.size() > dos->description.size())
    {
        dos->description = rum->description;
        gained.push_back("Description refined");
    }
    if (!rum->lastCellId.empty() && rum->seenAt >= dos->lastReportAt)
    {
        dos->lastKnownCell = rum->lastCellId;
        dos->lastKnownCellName = rum->lastCellName;
        dos->lastDirection = rum->directionHint;
        dos->lastReportAt = rum->seenAt;
        gained.push_back("Trail updated: " + rum->lastCellName + " (" + rum->directionHint + ")");
    }

    std::ostringstream clueText;
    clueText << npc->name << " (" << (rum->firsthand ? "eyewitness" : "heard rumor") << "): \"";
    if (!rum->knownName.empty())
        clueText << "They go by " << rum->knownName << " — ";
    clueText << rum->description << ". ";
    if (!rum->powerSeen.empty())
        clueText << "Saw " << rum->powerSeen << " (" << gifts::name(rum->giftFamily) << "). ";
    clueText << "Last spotted in " << rum->lastCellName << " (" << rum->directionHint << ", "
             << agoWords(std::max(0.0, time_ - rum->seenAt)) << ").\"";

    const bool isNewSource = dos->questionedNpcs.insert(npc->id).second;
    if (isNewSource || !gained.empty())
    {
        MaverickClue clue;
        clue.sourceNpcId = npc->id;
        clue.sourceNpcName = npc->name;
        clue.cellId = npc->cellId;
        clue.cellName = cellLabel(npc->cellId);
        clue.at = time_;
        clue.firsthand = rum->firsthand;
        clue.summary = clueText.str();
        dos->clues.push_back(std::move(clue));
    }

    std::string reply = clueText.str();
    if (!gained.empty())
    {
        reply += " [Dossier updated: ";
        for (std::size_t i = 0; i < gained.size(); ++i)
            reply += (i ? "; " : "") + gained[i];
        reply += "]";
    }
    return {true, reply, dos->id};
}

Result World::offerWardenRecruitment(const std::string& wardenId, const std::string& maverickId)
{
    auto* w = entity(wardenId);
    auto* m = entity(maverickId);
    if (!w || w->npc || !isSwornWarden(*w))
        return {false, "Only a sworn Warden can offer induction into the Warden Order.", {}};
    const bool isNpcRogue = (m && m->npc && m->transient && m->quickened && !isSwornWarden(*m));
    if (!m || (!isMaverick(*m) && !isNpcRogue))
        return {false, "That wolf is not an unsworn Quickened Maverick.", {}};
    if (w->cellId != m->cellId || std::hypot(w->position.x - m->position.x, w->position.y - m->position.y) > 10.0)
        return {false, "Get closer to " + m->name + " before offering the silver hem.", {}};

    // Solo NPC Rogue Quickened Maverick: evaluates the offer and accepts Warden Candidateship peacefully!
    if (isNpcRogue)
    {
        std::string closedId;
        for (auto& [did, d] : wardenHunt_.dossiers)
            if (d.maverickId == maverickId && (d.status == "open" || d.status == "claimed"))
            {
                d.status = "recruited";
                closedId = did;
                break;
            }
        for (auto& [nid, byMav] : wardenHunt_.npcRumors)
            byMav.erase(maverickId);
        const std::string rogueName = m->name;
        entities_.erase(maverickId);
        entitiesChanged();
        w->wardenStanding = std::clamp(w->wardenStanding + 15.0, -100.0, 100.0);
        recordEvent({"warden recruited", wardenId, maverickId, w->cellId, 0, 0, closedId, 0, 0,
                     "Recruited NPC Quickened Maverick " + rogueName + " as a Warden Candidate."});
        return {true,
                "Exemplary Mandate Complete: " + rogueName + " lowers their blazing hackles, accepts the silver hem as a Warden Candidate, "
                "and agrees to report to Marshal Aldric at the Whitefang Outpost (+15 Warden standing)!",
                closedId};
    }

    // Find active dossier (either claimed by this Warden or open for this Maverick).
    WardenDossier* dos = nullptr;
    for (auto& [did, d] : wardenHunt_.dossiers)
        if (d.maverickId == maverickId && (d.status == "open" || d.status == "claimed"))
        {
            dos = &d;
            break;
        }
    if (!dos)
    {
        // Even an unreported Maverick encountered face-to-face can be offered recruitment by a sworn Warden!
        const std::string did = "dos-" + std::to_string(++wardenHunt_.nextDossier);
        WardenDossier d;
        d.id = did;
        d.maverickId = maverickId;
        d.status = "claimed";
        d.assignedWarden = wardenId;
        d.description = wolfLookDescription(*m);
        d.knownName = m->name;
        d.giftFamily = m->gift;
        d.lastKnownCell = m->cellId;
        d.lastKnownCellName = cellLabel(m->cellId);
        d.spawnedAt = d.lastReportAt = time_;
        wardenHunt_.dossiers[did] = std::move(d);
        dos = &wardenHunt_.dossiers[did];
    }
    else if (dos->status == "open")
    {
        dos->status = "claimed";
        dos->assignedWarden = wardenId;
    }

    dos->recruitOfferFrom = wardenId;
    dos->recruitOfferUntil = time_ + 180.0;
    notice(maverickId,
           w->name + " holds out the silver-hemmed edge of their black cloak, offering you Warden Candidateship in the Warden Order "
                     "(Black Cloak with Silver Hemming and the title 'Warden Candidate'). Answer using the prompt below your map.");
    return {true, "You offer " + m->name + " Warden Candidateship under the silver hem. Waiting for their answer (peaceful recruitment earns the Order's highest commendation).", dos->id};
}

Result World::answerWardenRecruitment(const std::string& maverickId, bool accept)
{
    auto* m = entity(maverickId);
    if (!m || !isMaverick(*m))
        return {false, "You are not a Quickened Maverick with a pending Warden Candidateship offer.", {}};
    WardenDossier* dos = nullptr;
    for (auto& [did, d] : wardenHunt_.dossiers)
        if (d.maverickId == maverickId && !d.recruitOfferFrom.empty() && time_ < d.recruitOfferUntil)
        {
            dos = &d;
            break;
        }
    if (!dos)
        return {false, "No Warden Candidateship offer is currently on the table.", {}};

    const std::string recruiterId = dos->recruitOfferFrom;
    dos->recruitOfferFrom.clear();
    if (!accept)
    {
        dos->recruitRefused = true;
        notice(recruiterId, m->name + " declines Warden Candidateship and remains a Maverick. You may right-click to offer consensual custody or pursue your Concord mandate.");
        return {true, "You decline Warden Candidateship and remain an unbound Maverick.", dos->id};
    }

    // Maverick accepts Warden Candidateship!
    m->wardenOrder = true;
    m->wardenAttention = 0;
    if (society_.canCreate(maverickId, "warden_cloak", 1))
    {
        society_.create(maverickId, "warden_cloak", 1, "warden order candidateship");
        m->worn["shoulders"] = "warden_cloak";
    }
    const bool hasTitle = std::any_of(m->titles.begin(), m->titles.end(),
                                      [](const StoryTitle& t) { return t.title == "Warden Candidate"; });
    if (!hasTitle)
        m->titles.push_back(StoryTitle{"Warden Candidate", "realm", "warden_order", "warden_order", calendarDays_, -1.0});
    dos->status = "recruited";
    wardenHunt_.trackingHeat.erase(maverickId);
    wardenHunt_.custodyOffers.erase(maverickId);
    wardenHunt_.outpostArcs.erase(maverickId);
    // Clear active hunt rumors for this newly sworn Warden Candidate.
    for (auto& [nid, byMav] : wardenHunt_.npcRumors)
        byMav.erase(maverickId);

    if (auto* rec = entity(recruiterId))
        rec->wardenStanding = std::clamp(rec->wardenStanding + 15.0, -100.0, 100.0);
    notice(recruiterId,
           "Exemplary Mandate Complete: " + m->name + " accepted Warden Candidateship under your watch! "
           "The Whitefang Outpost records a full Concord Commendation (+15 Warden standing) for peaceful recruitment.");
    recordEvent({"warden recruited", recruiterId, maverickId, m->cellId, 0, 0, dos->id, 0, 0,
                 "Recruited Quickened Maverick as a Warden Candidate."});
    return {true, "You swear the Candidate's oath and drape the Black Cloak with Silver Hemming over your shoulders. You are now a Warden Candidate of the Order.", dos->id};
}

Result World::offerWardenCustody(const std::string& wardenId, const std::string& maverickId, bool fromBattleLoss)
{
    const auto* w = entity(wardenId);
    const auto* m = entity(maverickId);
    if (!w || w->npc || !isSwornWarden(*w))
        return {false, "Only a sworn Warden can offer roleplay escort to the Whitefang Warden Outpost.", {}};
    if (!m || !isMaverick(*m))
        return {false, "That wolf is not an unsworn Quickened Maverick.", {}};
    if (!fromBattleLoss && (w->cellId != m->cellId || std::hypot(w->position.x - m->position.x, w->position.y - m->position.y) > 10.0))
        return {false, "Step closer to " + m->name + " before offering Warden custody.", {}};

    const double until = time_ + 300.0;
    wardenHunt_.custodyOffers[maverickId] = {wardenId, until};
    std::string dossierId;
    for (auto& [did, d] : wardenHunt_.dossiers)
        if (d.maverickId == maverickId && (d.status == "open" || d.status == "claimed"))
        {
            d.custodyOfferFrom = wardenId;
            d.custodyOfferUntil = until;
            if (d.status == "open")
            {
                d.status = "claimed";
                d.assignedWarden = wardenId;
            }
            dossierId = did;
            break;
        }

    const std::string lead = fromBattleLoss
        ? (w->name + " stands over the bout's end and offers to bind your wounds and escort you into Warden custody at the Whitefang Warden Outpost.")
        : (w->name + " raises the silver hem and offers to escort you into Warden custody at the Whitefang Warden Outpost.");
    notice(maverickId,
           lead + " Custody is roleplay-consensual—you are never forced. Use the prompt below your map to submit to Outpost escort "
           "(opening three paths: Join Willingly, Be Forced into the Order via player RP, or Escape the Order) or slip away free.");
    return {true, "You offer " + m->name + " consensual Warden custody to the Whitefang Outpost. Awaiting their roleplay choice.", dossierId};
}

Result World::answerWardenCustody(const std::string& maverickId, bool submit)
{
    auto* m = entity(maverickId);
    if (!m || !isMaverick(*m))
        return {false, "Only a Quickened Maverick with a pending custody offer may answer it.", {}};
    const auto it = wardenHunt_.custodyOffers.find(maverickId);
    if (it == wardenHunt_.custodyOffers.end() || time_ >= it->second.second)
    {
        if (it != wardenHunt_.custodyOffers.end())
            wardenHunt_.custodyOffers.erase(it);
        return {false, "No Warden custody offer is currently pending.", {}};
    }

    const std::string escortId = it->second.first;
    wardenHunt_.custodyOffers.erase(it);
    WardenDossier* dos = nullptr;
    for (auto& [did, d] : wardenHunt_.dossiers)
        if (d.maverickId == maverickId && (d.status == "open" || d.status == "claimed"))
        {
            d.custodyOfferFrom.clear();
            dos = &d;
            break;
        }

    if (!submit)
    {
        notice(escortId, m->name + " declined custody and slipped clear of your grip—remaining an unbound Maverick.");
        return {true, "You decline Warden custody and slip away free—no collar, no silver hem.", dos ? dos->id : std::string()};
    }

    // Consensual roleplay escort to the Whitefang Warden Outpost!
    stop(maverickId);
    if (m->downedLeft > 0 || m->hurt >= 99.0)
        standUp(*m, battle::TendedHealth, escortId);
    const bool moved = ensureLoaded("warden_outpost_hall").ok;
    if (moved)
    {
        m->cellId = "warden_outpost_hall";
        m->position = {5.5, 8.5};
        m->velocity = {};
        m->path.clear();
        m->input = {};
        m->transitioned = true;
        if (!m->npc)
            observe(maverickId);
    }

    MaverickOutpostArc arc;
    arc.maverickId = maverickId;
    arc.escortWardenId = escortId;
    arc.dossierId = dos ? dos->id : std::string();
    arc.state = "deciding";
    arc.startedAt = time_;
    wardenHunt_.outpostArcs[maverickId] = arc;
    if (dos)
        dos->status = "custody";

    if (auto* w = entity(escortId))
        w->wardenStanding = std::clamp(w->wardenStanding + 5.0, -100.0, 100.0);
    notice(escortId,
           m->name + " consented to Warden custody and has been brought to the Whitefang Warden Outpost (+5 Warden standing). "
           "Meet them inside the Outpost Hall to roleplay their choice: Willing Candidateship, a Forced Hard Oath (requires player-to-player IC roleplay), or an Escape attempt.");
    recordEvent({"warden custody", escortId, maverickId, m->cellId, 0, 0, arc.dossierId, 0, 0,
                 "Maverick entered consensual Warden custody at the Whitefang Outpost."});
    return {true,
            "You are escorted through the mountain snow into the Whitefang Warden Outpost, wounds bound and paws untied. "
            "Use the prompt below your map to choose your path: Join Willingly, Be Forced into the Order (requires in-character roleplay with another player), or Escape the Order.",
            arc.dossierId};
}

Result World::chooseOutpostPath(const std::string& maverickId, const std::string& rawPath)
{
    const auto* m = entity(maverickId);
    if (!m || !isMaverick(*m))
        return {false, "Only an unsworn Quickened Maverick can choose a Whitefang Outpost path.", {}};
    std::string path = rawPath;
    for (char& ch : path)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    if (path != "deciding" && path != "willing" && path != "forced" && path != "escape")
        return {false, "Choose one of the three Outpost paths: Join Willingly, Forced into the Order, or Escape the Order.", {}};

    auto it = wardenHunt_.outpostArcs.find(maverickId);
    if (it == wardenHunt_.outpostArcs.end())
    {
        const bool hasOutpost = cells_.count("warden_outpost_hall") > 0;
        if (hasOutpost && m->cellId != "warden_outpost_hall" && m->cellId != "w_ridgemere_7_0")
            return {false, "You must be at the Whitefang Warden Outpost (or in Warden custody) to begin an Outpost path.", {}};
        MaverickOutpostArc fresh;
        fresh.maverickId = maverickId;
        fresh.startedAt = time_;
        it = wardenHunt_.outpostArcs.emplace(maverickId, std::move(fresh)).first;
    }
    auto& arc = it->second;
    if (arc.state == "done")
        return {false, "Your Whitefang Outpost arc is already concluded.", {}};

    arc.state = path;
    if (path == "deciding")
        return {true, "Choose your Whitefang Outpost path from the prompt below your map.", path};
    if (path == "forced")
    {
        arc.rpPartners.clear();
        arc.forcedRpExchanges = 0;
        arc.lastRpSpeaker.clear();
        return {true,
                "Path chosen: Forced into the Order (Hard Oath). This path cannot be soloed—roleplay in-character with at least one other player here "
                "(2 back-and-forth IC exchanges required) to unlock the Seal Hard Oath button.",
                path};
    }
    if (path == "willing")
        return {true,
                "Path chosen: Join the Order Willingly. Speak with Marshal Aldric Frosthem inside the Outpost Hall or use the Swear Candidate Oath button below your map whenever you are ready.",
                path};
    return {true,
            "Path chosen: Escape the Order. Wait for an opening and slip out through the Outpost Gate into the Whitefang snows—your escape triggers automatically the moment you clear the hall!",
            path};
}

void World::recordOutpostForcedRp(const std::string& speakerId, const std::string& cellId)
{
    const auto* speaker = entity(speakerId);
    if (!speaker || speaker->npc || speaker->dead)
        return;
    for (auto& [mavId, arc] : wardenHunt_.outpostArcs)
    {
        if (arc.state != "forced")
            continue;
        const auto* mav = entity(mavId);
        if (!mav || mav->dead || mav->cellId != cellId)
            continue;
        if (std::hypot(speaker->position.x - mav->position.x, speaker->position.y - mav->position.y) > 20.0)
            continue;

        const int before = arc.forcedRpExchanges;
        if (speakerId != mavId)
        {
            arc.rpPartners.insert(speakerId);
            if (arc.lastRpSpeaker == mavId)
                ++arc.forcedRpExchanges;
            arc.lastRpSpeaker = speakerId;
        }
        else
        {
            // Maverick speaking only advances an exchange if another human player spoke previously!
            if (!arc.lastRpSpeaker.empty() && arc.lastRpSpeaker != mavId)
                ++arc.forcedRpExchanges;
            arc.lastRpSpeaker = mavId;
        }
        if (before < 2 && arc.forcedRpExchanges >= 2 && !arc.rpPartners.empty())
        {
            notice(mavId,
                   "Your in-character confrontation has played out (" + std::to_string(arc.forcedRpExchanges) +
                       "/2 player RP exchanges met). The Seal Hard Oath button below your map is now unlocked.");
            recordEvent({"together", mavId, *arc.rpPartners.begin(), cellId, 0, 0, "warden_forced_rp", arc.forcedRpExchanges, 0,
                         "Completed player-to-player IC roleplay for the Forced Warden Oath."});
        }
    }
}

Result World::completeOutpostOath(const std::string& maverickId)
{
    auto* m = entity(maverickId);
    if (!m || !isMaverick(*m))
        return {false, "Only an unsworn Quickened Maverick on an Outpost path can complete it.", {}};
    auto it = wardenHunt_.outpostArcs.find(maverickId);
    if (it == wardenHunt_.outpostArcs.end() || it->second.state == "done")
        return {false, "You are not currently on a Whitefang Outpost path. Choose one from the prompt below your map.", {}};

    auto& arc = it->second;
    if (arc.state == "deciding")
        return {false, "Choose one of the three Outpost paths from the prompt below your map first.", {}};

    if (arc.state == "escape")
    {
        const bool hasOutpost = cells_.count("warden_outpost_hall") > 0;
        if (hasOutpost && m->cellId == "warden_outpost_hall")
            return {false, "You are still inside the Whitefang Outpost Hall! Slip out through the Outpost Gate into the snow before declaring your escape.", {}};

        arc.state = "done";
        const bool hasTitle = std::any_of(m->titles.begin(), m->titles.end(),
                                          [](const StoryTitle& t) { return t.title == "Unbound Maverick"; });
        if (!hasTitle)
            m->titles.push_back(StoryTitle{"Unbound Maverick", "realm", "warden_outpost_escape", "warden_outpost_escape", calendarDays_, -1.0});
        // Re-open dossier as unclaimed if one was paused in custody—the cat-and-mouse hunt continues on the Maverick's terms.
        if (!arc.dossierId.empty())
            if (auto dit = wardenHunt_.dossiers.find(arc.dossierId); dit != wardenHunt_.dossiers.end() && dit->second.status == "custody")
            {
                dit->second.status = "open";
                dit->second.assignedWarden.clear();
            }
        if (!arc.escortWardenId.empty())
            notice(arc.escortWardenId, m->name + " slipped out of the Whitefang Warden Outpost into the snow and escaped the Order!");
        recordEvent({"warden escaped", maverickId, arc.escortWardenId, m->cellId, 0, 0, arc.dossierId, 0, 0,
                     "Quickened Maverick escaped Whitefang Warden Outpost custody."});
        return {true, "Cold mountain wind hits your face as you break clear of the Whitefang Outpost. You remain free—and earn the title 'Unbound Maverick'.", "escape"};
    }

    // "willing" or "forced" oath into Warden Candidateship
    if (arc.state == "forced" && (arc.rpPartners.empty() || arc.forcedRpExchanges < 2))
    {
        return {false,
                "The Forced Oath path requires real in-character roleplay with another player first (" +
                    std::to_string(arc.forcedRpExchanges) + "/2 back-and-forth IC exchanges logged). "
                    "Play out the scene with a Warden or fellow player, or switch paths from the prompt below your map.",
                {}};
    }

    const std::string chosen = arc.state;
    const std::string escortId = arc.escortWardenId;
    const std::string dossierId = arc.dossierId;
    arc.state = "done";

    m->wardenOrder = true;
    m->wardenAttention = 0;
    if (society_.canCreate(maverickId, "warden_cloak", 1))
    {
        society_.create(maverickId, "warden_cloak", 1, chosen == "forced" ? "warden hard oath" : "warden willing oath");
        m->worn["shoulders"] = "warden_cloak";
    }
    const bool hasTitle = std::any_of(m->titles.begin(), m->titles.end(),
                                      [](const StoryTitle& t) { return t.title == "Warden Candidate"; });
    if (!hasTitle)
        m->titles.push_back(StoryTitle{"Warden Candidate", "realm", "warden_order", "warden_order", calendarDays_, -1.0});
    if (!dossierId.empty())
        if (auto dit = wardenHunt_.dossiers.find(dossierId); dit != wardenHunt_.dossiers.end())
            dit->second.status = "recruited";
    wardenHunt_.trackingHeat.erase(maverickId);
    wardenHunt_.custodyOffers.erase(maverickId);
    for (auto& [nid, byMav] : wardenHunt_.npcRumors)
        byMav.erase(maverickId);

    if (!escortId.empty())
    {
        if (auto* w = entity(escortId))
            w->wardenStanding = std::clamp(w->wardenStanding + (chosen == "willing" ? 15.0 : 10.0), -100.0, 100.0);
        notice(escortId,
               m->name + (chosen == "forced"
                              ? " swore the Hard Oath after in-character confrontation and entered Warden Candidateship (+10 Warden standing)."
                              : " swore into Warden Candidateship willingly at the Whitefang Outpost (+15 Warden standing)."));
    }
    recordEvent({chosen == "forced" ? "warden forced oath" : "warden recruited", escortId, maverickId, m->cellId, 0, 0, dossierId, 0, 0,
                 chosen == "forced" ? "Maverick swore the Hard Oath into Warden Candidateship through player RP."
                                    : "Maverick swore willingly into Warden Candidateship at the Whitefang Outpost."});
    if (chosen == "forced")
        recordEvent({"pact sealed", maverickId, escortId, m->cellId, 0, 0, "warden_hard_oath", 0, 0,
                     "Sealed the Forced Hard Oath into Warden Candidateship."});
    return {true,
            chosen == "forced"
                ? "Through teeth set hard after the confrontation, you swear the Hard Oath and pull on the Black Cloak with Silver Hemming. You are now a Warden Candidate."
                : "Of your own will you swear the Candidate's oath and drape the Black Cloak with Silver Hemming over your shoulders. You are now a Warden Candidate.",
            chosen};
}

const MaverickOutpostArc* World::outpostArcOf(const std::string& maverickId) const
{
    const auto it = wardenHunt_.outpostArcs.find(maverickId);
    return it == wardenHunt_.outpostArcs.end() ? nullptr : &it->second;
}

void World::checkWardenHuntCombatEnd(const Battle& b)
{
    if (b.terms == "spar")
        return; // Friendly sparring never triggers Warden custody or disposal.

    // Check every sworn Warden winner vs. Quickened Maverick loser on opposing sides.
    for (const auto& wf : b.fighters)
    {
        if (wf.status != "fighting")
            continue;
        const auto* w = entity(wf.id);
        if (!w || w->npc || !isSwornWarden(*w))
            continue;
        for (const auto& mf : b.fighters)
        {
            if (mf.side == wf.side)
                continue;
            const auto* m = entity(mf.id);
            const bool isNpcRogue = (m && m->npc && m->transient && m->quickened && !isSwornWarden(*m));
            if (!m || (!isMaverick(*m) && !isNpcRogue))
                continue;
            if (isNpcRogue && (mf.status == "downed" || mf.status == "dead" || mf.status == "yielded"))
            {
                for (auto& [did, d] : wardenHunt_.dossiers)
                    if (d.maverickId == mf.id && (d.status == "open" || d.status == "claimed"))
                    {
                        d.status = "disposed";
                        for (auto& [nid, byMav] : wardenHunt_.npcRumors)
                            byMav.erase(d.maverickId);
                        if (auto* we = entity(wf.id))
                            we->wardenStanding = std::clamp(we->wardenStanding + 5.0, -100.0, 100.0);
                        notice(wf.id,
                               "Dossier " + d.id + " closed (" + m->name + " subdued, +5 Warden standing). Marshal Aldric notes peaceful Candidateship is always preferred.");
                        recordEvent({"warden disposed", wf.id, mf.id, b.cellId, 0, 0, d.id, 0, 0,
                                     "Subdued NPC Quickened Maverick."});
                    }
                continue;
            }
            if (mf.status == "downed" || mf.status == "yielded")
            {
                // Roleplay-consensual custody offer: never force-kidnaps or auto-disposes a player!
                offerWardenCustody(wf.id, mf.id, /*fromBattleLoss=*/true);
            }
            else if (mf.status == "dead")
            {
                for (auto& [did, d] : wardenHunt_.dossiers)
                    if (d.maverickId == mf.id && (d.status == "open" || d.status == "claimed"))
                    {
                        d.status = "disposed";
                        wardenHunt_.trackingHeat.erase(d.maverickId);
                        for (auto& [nid, byMav] : wardenHunt_.npcRumors)
                            byMav.erase(d.maverickId);
                        if (auto* we = entity(wf.id))
                            we->wardenStanding = std::clamp(we->wardenStanding + 5.0, -100.0, 100.0);
                        notice(wf.id,
                               "Dossier " + d.id + " closed (Neutralized, +5 Warden standing). Marshal Aldric notes peaceful Candidateship or Outpost custody is always preferred.");
                        recordEvent({"warden disposed", wf.id, mf.id, b.cellId, 0, 0, d.id, 0, 0,
                                     "Neutralized reported Quickened Maverick."});
                    }
            }
        }
    }
}
} // namespace ratw
