// Cat-and-mouse social & scent NPC investigation engine (RatwTrails.h).
#include "RatwWorld.h"

#include "RatwBattle.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace ratw
{
namespace
{
std::string bearingBetween(double dx, double dy)
{
    if (std::hypot(dx, dy) < 2.5)
        return "right beneath your paws";
    const double angle = std::atan2(dy, dx);
    const int oct = ((int(std::lround(angle / (3.14159265358979323846 / 4.0))) % 8) + 8) % 8;
    static constexpr const char* const Dirs[8] = {
        "east", "south-east", "south", "south-west",
        "west", "north-west", "north", "north-east",
    };
    return std::string("to the ") + Dirs[oct];
}

std::string distanceWords(double dist)
{
    if (dist <= 4.0)
        return "strong and right underfoot";
    if (dist <= 12.0)
        return "sharp and close by";
    if (dist <= 26.0)
        return "clear on the breeze";
    return "faint from afar";
}

bool ownsOrSharesCase(const TrailCase& c, const std::string& playerId, const std::vector<std::string>& party)
{
    if (c.status != "active")
        return false;
    if (c.investigatorId == playerId)
        return true;
    return std::find(party.begin(), party.end(), c.investigatorId) != party.end();
}
} // namespace

void World::ensureTrailCasesSeeded()
{
    if (trailHunt_.seeded)
        return;
    trailHunt_.seeded = true;

    // Helper to register a case and seed its initial victim + eyewitness rumors.
    auto addCase = [&](TrailCase c, const std::vector<std::pair<std::string, TrailRumor>>& seeds) {
        c.id = "case-" + std::to_string(++trailHunt_.nextCase);
        const std::string cid = c.id;
        trailHunt_.cases[cid] = std::move(c);
        for (const auto& [nid, rum] : seeds)
            if (entity(nid))
            {
                TrailRumor copy = rum;
                copy.caseId = cid;
                copy.seenAt = time_;
                trailHunt_.npcRumors[nid][cid] = std::move(copy);
            }
    };

    // 1. Live Ridgemere 3 world: seed four rich multi-cell cases across brigands, outlaws, missing wolves, and smugglers!
    const bool isRidgemere = cells_.count("w_ridgemere_1_1") > 0 || cells_.count("w_ridgemere_0_1") > 0;
    if (isRidgemere)
    {
        // Case 1: Brigand Band ("The Soot-Pawed Brigand Band")
        {
            TrailCase c;
            c.kind = "brigands";
            c.title = "The Soot-Pawed Brigand Band";
            c.summary = "A pack of three brigands ambushed a salt-cart outside Ridgemere's Commons and vanished down the southern road. Find the victim, question locals who heard the rumors, and track their sharp pitch-and-cider scent to their hideout.";
            c.hostile = true;
            c.targetName = "Rusk Cinderjaw";
            c.targetAlias = "The Soot-Pawed Brigand";
            c.targetDescription = "a scarred iron-grey timber wolf with soot-blackened forepaws and a notched left ear, flanked by two wiry road-cutthroats";
            c.scentSignature = "burnt pine-pitch, sour apple cider, and rusting iron";
            c.packSize = 3;
            c.victimNpcId = "rm_orla_rainworth";
            c.victimName = entity("rm_orla_rainworth") ? entity("rm_orla_rainworth")->name : "Orla Rainworth";
            c.crimeCellId = "w_ridgemere_1_1";
            c.crimeCellName = cellLabel("w_ridgemere_1_1");
            c.hideoutCellId = "w_ridgemere_2_6";
            c.hideoutCellName = cellLabel("w_ridgemere_2_6");
            c.hideoutX = 41.0;
            c.hideoutY = 26.0;
            c.rewardPennies = 65;
            c.faction = "watch";
            c.scentNodes = {
                {"w_ridgemere_1_1", cellLabel("w_ridgemere_1_1"), 120.0, 120.0, 0.9,
                 cellLabel("w_ridgemere_2_2"), "south-east",
                 "Smashed salt-cask staves and heavy paw-prints reeking of burnt pine-pitch, sour apple cider, and rusting iron—leading south-east toward the Split Milestone.", false, false},
                {"w_ridgemere_2_2", cellLabel("w_ridgemere_2_2"), 62.0, 163.0, 0.85,
                 cellLabel("w_ridgemere_2_6"), "south",
                 "Three distinct sets of muddy tracks paused by the Split Milestone; stale sour cider and hot pine-pitch cling to the brambles heading south toward the Hollow Watchtower.", false, false},
                {"w_ridgemere_2_6", cellLabel("w_ridgemere_2_6"), 41.0, 26.0, 1.0,
                 cellLabel("w_ridgemere_2_6"), "inside the ruined tower yard",
                 "Thick smoke of burnt pine-pitch, sour cider lees, and oiled iron blades pools right around the Hollow Watchtower—the brigand pack is holed up here!", true, false},
            };

            std::vector<std::pair<std::string, TrailRumor>> seeds;
            if (entity("rm_orla_rainworth"))
            {
                TrailRumor v;
                v.role = "victim";
                v.description = c.targetDescription;
                v.scentDetail = c.scentSignature;
                v.lastCellId = "w_ridgemere_1_1";
                v.lastCellName = c.crimeCellName;
                v.directionHint = "heading south-east past the Split Milestone";
                v.clueText = "They jumped my salt-cart at dusk—three of them, led by a soot-pawed grey wolf with a notched ear! I'll never forget the stench: burnt pine-pitch, sour apple cider, and rusting iron. They bolted south-east toward the Split Milestone.";
                seeds.push_back({"rm_orla_rainworth", v});
            }
            if (entity("rmx_ivo_wainwright"))
            {
                TrailRumor w;
                w.role = "eyewitness";
                w.knownName = c.targetName;
                w.description = c.targetDescription;
                w.scentDetail = c.scentSignature;
                w.lastCellId = "w_ridgemere_2_2";
                w.lastCellName = cellLabel("w_ridgemere_2_2");
                w.directionHint = "heading south toward the Hollow Watchtower";
                w.clueText = "Notched ear and soot-stained paws? That's Rusk Cinderjaw's road-pack! I saw three of them cut past the Split Milestone smelling of sour cider and pitch, making straight south for the Hollow Watchtower.";
                seeds.push_back({"rmx_ivo_wainwright", w});
            }
            addCase(std::move(c), seeds);
        }

        // Case 2: Missing Wolf ("The Missing Apothecary Runner")
        {
            TrailCase c;
            c.kind = "missing";
            c.title = "The Missing Apothecary Runner";
            c.summary = "A young herb-runner vanished between Ridgemere and the eastern road carrying a waxed pouch of fever-herbs. Speak with worried kin, follow sightings, and use your nose to trace lavender, warm beeswax, and cedar smoke before nightfall.";
            c.hostile = false;
            c.targetName = "Bram Willowpaw";
            c.targetAlias = "The Missing Herb-Runner";
            c.targetDescription = "a slight russet-and-cream wolf wearing a patched linen satchel and a sprig of dried lavender tucked by one ear";
            c.scentSignature = "crushed lavender, warm beeswax, and damp cedar smoke";
            c.packSize = 1;
            c.victimNpcId = "rmx_oda_marrowby";
            c.victimName = entity("rmx_oda_marrowby") ? entity("rmx_oda_marrowby")->name : "Oda Marrowby";
            c.crimeCellId = "w_ridgemere_1_1";
            c.crimeCellName = cellLabel("w_ridgemere_1_1");
            c.hideoutCellId = "w_ridgemere_4_3";
            c.hideoutCellName = cellLabel("w_ridgemere_4_3");
            c.hideoutX = 127.0;
            c.hideoutY = 127.0;
            c.rewardPennies = 45;
            c.faction = "houses";
            c.scentNodes = {
                {"w_ridgemere_1_1", cellLabel("w_ridgemere_1_1"), 134.0, 114.0, 0.85,
                 cellLabel("w_ridgemere_3_2"), "east along the Greenholt road",
                 "A dropped twist of waxed twine carrying crisp crushed lavender and warm beeswax—heading east toward the Overturned Lime Cart.", false, false},
                {"w_ridgemere_3_2", cellLabel("w_ridgemere_3_2"), 105.0, 141.0, 0.9,
                 cellLabel("w_ridgemere_4_3"), "south-east into the charcoal woods",
                 "Light, limping paw-prints beside the Overturned Lime Cart; crushed lavender mixes with damp cedar smoke drifting south-east toward the Sunken Charcoal Kiln.", false, false},
                {"w_ridgemere_4_3", cellLabel("w_ridgemere_4_3"), 127.0, 127.0, 1.0,
                 cellLabel("w_ridgemere_4_3"), "sheltering by the old kiln wall",
                 "Warm beeswax, crushed lavender, and freshly sparked cedar smoke curl right beside the Sunken Charcoal Kiln—the missing runner is sheltering just ahead!", true, false},
            };

            std::vector<std::pair<std::string, TrailRumor>> seeds;
            if (entity("rmx_oda_marrowby"))
            {
                TrailRumor v;
                v.role = "victim";
                v.knownName = c.targetName;
                v.description = c.targetDescription;
                v.scentDetail = c.scentSignature;
                v.lastCellId = "w_ridgemere_1_1";
                v.lastCellName = c.crimeCellName;
                v.directionHint = "east toward the Overturned Lime Cart";
                v.clueText = "Please help—young Bram Willowpaw never came back from his herb run! He's slight, russet-and-cream, and his waxed satchel smells unmistakably of crushed lavender, warm beeswax, and cedar smoke. He took the east road toward the Lime Cart.";
                seeds.push_back({"rmx_oda_marrowby", v});
            }
            if (entity("rm_mogens_dripley"))
            {
                TrailRumor w;
                w.role = "eyewitness";
                w.description = c.targetDescription;
                w.scentDetail = c.scentSignature;
                w.lastCellId = "w_ridgemere_3_2";
                w.lastCellName = cellLabel("w_ridgemere_3_2");
                w.directionHint = "limping south-east toward the Sunken Charcoal Kiln";
                w.clueText = "Aye, I saw a small russet wolf favoring a twisted paw near the Overturned Lime Cart, smelling sharp of lavender. He ducked south-east into the trees toward the Sunken Charcoal Kiln to get out of the rain.";
                seeds.push_back({"rm_mogens_dripley", w});
            }
            addCase(std::move(c), seeds);
        }

        // Case 3: Dockside Saboteur / Smuggler ("The Brine-Knife Saboteur")
        {
            TrailCase c;
            c.kind = "smuggler";
            c.title = "The Brine-Knife Saboteur";
            c.summary = "Someone slashed harbour moorings and rifled a Wharf warehouse before slipping down the coast. Question Wharf victims and tavern gossips, then follow the sharp smell of tarred hemp, kelp brine, and spiced rum to their sea-cave.";
            c.hostile = true;
            c.targetName = "Vexis Saltscar";
            c.targetAlias = "The Brine-Knife";
            c.targetDescription = "a damp-coated slate-black wolf with a salt-bleached muzzle scar and a tarred rope knife";
            c.scentSignature = "tarred hemp, rotting kelp brine, and cheap spiced rum";
            c.packSize = 2;
            c.victimNpcId = "rm_theodora_ropemarsh";
            c.victimName = entity("rm_theodora_ropemarsh") ? entity("rm_theodora_ropemarsh")->name : "Theodora Ropemarsh";
            c.crimeCellId = "w_ridgemere_0_1";
            c.crimeCellName = cellLabel("w_ridgemere_0_1");
            c.hideoutCellId = "w_ridgemere_0_7";
            c.hideoutCellName = cellLabel("w_ridgemere_0_7");
            c.hideoutX = 186.0;
            c.hideoutY = 18.0;
            c.rewardPennies = 60;
            c.faction = "watch";
            c.scentNodes = {
                {"w_ridgemere_0_1", cellLabel("w_ridgemere_0_1"), 118.0, 128.0, 0.9,
                 cellLabel("w_ridgemere_0_7"), "south down the rocky coast",
                 "Severed mooring hemp drenched in black tar, rotting kelp brine, and spilled spiced rum—the trail hugs the shoreline south.", false, false},
                {"w_ridgemere_0_7", cellLabel("w_ridgemere_0_7"), 186.0, 18.0, 1.0,
                 cellLabel("w_ridgemere_0_7"), "inside the sea-cave mouth",
                 "Stinging tarred hemp, fresh kelp brine, and warm spiced rum spill straight out of the Smugglers' Sea-Cave—the saboteur and a lookout are hiding inside!", true, false},
            };

            std::vector<std::pair<std::string, TrailRumor>> seeds;
            if (entity("rm_theodora_ropemarsh"))
            {
                TrailRumor v;
                v.role = "victim";
                v.description = c.targetDescription;
                v.scentDetail = c.scentSignature;
                v.lastCellId = "w_ridgemere_0_1";
                v.lastCellName = c.crimeCellName;
                v.directionHint = "slipping south along the tide-rocks";
                v.clueText = "That cutthroat slashed two of our rigging lines and made off with a crate of brass fittings! Slate-black coat, scarred muzzle, reeking of tarred hemp, kelp brine, and spiced rum—ran south down the rocks.";
                seeds.push_back({"rm_theodora_ropemarsh", v});
            }
            if (entity("rm_agnes_millford"))
            {
                TrailRumor w;
                w.role = "eyewitness";
                w.knownName = c.targetName;
                w.description = c.targetDescription;
                w.scentDetail = c.scentSignature;
                w.lastCellId = "w_ridgemere_0_7";
                w.lastCellName = cellLabel("w_ridgemere_0_7");
                w.directionHint = "holed up in the Smugglers' Sea-Cave";
                w.clueText = "Salt-bleached muzzle scar? That's Vexis Saltscar, sure as tides! I saw them hauling a brass-bound crate south toward the Smugglers' Sea-Cave with a hired lookout in tow.";
                seeds.push_back({"rm_agnes_millford", w});
            }
            addCase(std::move(c), seeds);
        }
        return;
    }

    // 2. Generic / Demo / Test world fallback: dynamically build a Brigand Band case AND a Missing Wolf case
    //    using actual awake NPCs in the loaded world so social questioning + scent tracking work everywhere!
    std::vector<const Entity*> npcs;
    for (const auto& [id, e] : entities_)
        if (e.npc && !e.dead && !e.transient)
            npcs.push_back(&e);
    if (npcs.empty())
        return;
    std::sort(npcs.begin(), npcs.end(), [](const Entity* a, const Entity* b) { return a->id < b->id; });

    const Entity* victim1 = npcs[0];
    const Entity* witness1 = npcs.size() > 1 ? npcs[1] : npcs[0];
    const std::string baseCell = victim1->cellId;
    const std::string baseName = cellLabel(baseCell);

    // Fallback Case 1: Brigand Band
    {
        TrailCase c;
        c.kind = "brigands";
        c.title = "The Soot-Pawed Brigand Band";
        c.summary = "A brigand band robbed a local wolf and fled with stolen goods. Find the victim, question witnesses who know their rumors, and follow their burnt-pitch scent to confront them.";
        c.hostile = true;
        c.targetName = "Rusk Cinderjaw";
        c.targetAlias = "The Soot-Pawed Brigand";
        c.targetDescription = "a scarred iron-grey wolf with soot-dark forepaws and a notched left ear";
        c.scentSignature = "burnt pine-pitch, sour apple cider, and rusting iron";
        c.packSize = 2;
        c.victimNpcId = victim1->id;
        c.victimName = victim1->name;
        c.crimeCellId = baseCell;
        c.crimeCellName = baseName;
        c.hideoutCellId = baseCell;
        c.hideoutCellName = baseName;
        c.hideoutX = victim1->position.x + 12.0;
        c.hideoutY = victim1->position.y + 4.0;
        c.rewardPennies = 60;
        c.faction = "watch";
        c.scentNodes = {
            {baseCell, baseName, victim1->position.x + 3.0, victim1->position.y + 1.0, 0.9,
             baseName, "east",
             "Scuffed earth and a spilled cider flask reeking of burnt pine-pitch, sour apple cider, and rusting iron—heading east.", false, false},
            {baseCell, baseName, c.hideoutX, c.hideoutY, 1.0,
             baseName, "right ahead in the brush",
             "Heavy burnt pine-pitch, sour cider, and wet iron blades hang thick right here—the brigands are cornered!", true, false},
        };
        TrailRumor v;
        v.role = "victim";
        v.description = c.targetDescription;
        v.scentDetail = c.scentSignature;
        v.lastCellId = baseCell;
        v.lastCellName = baseName;
        v.directionHint = "heading east";
        v.clueText = "A soot-pawed brigand robbed me right here! They reeked of burnt pine-pitch, sour apple cider, and rusting iron, and ran east.";
        TrailRumor w;
        w.role = "eyewitness";
        w.knownName = c.targetName;
        w.description = c.targetDescription;
        w.scentDetail = c.scentSignature;
        w.lastCellId = baseCell;
        w.lastCellName = baseName;
        w.directionHint = "lurking further east";
        w.clueText = "That notched-ear brigand goes by Rusk Cinderjaw! Saw two of them slip east reeking of pitch and sour cider.";
        std::vector<std::pair<std::string, TrailRumor>> seeds = {{victim1->id, v}};
        if (witness1->id != victim1->id)
            seeds.push_back({witness1->id, w});
        addCase(std::move(c), seeds);
    }

    // Fallback Case 2: Missing Wolf (peaceful rescue!)
    {
        const Entity* victim2 = npcs.size() > 1 ? npcs[1] : npcs[0];
        TrailCase c;
        c.kind = "missing";
        c.title = "The Missing Apothecary Runner";
        c.summary = "A young herb-runner went missing with a waxed satchel of fever-herbs. Question worried locals and follow the scent of crushed lavender and beeswax to find them safely.";
        c.hostile = false;
        c.targetName = "Bram Willowpaw";
        c.targetAlias = "The Missing Herb-Runner";
        c.targetDescription = "a slight russet-and-cream wolf carrying a patched linen herb satchel";
        c.scentSignature = "crushed lavender, warm beeswax, and damp cedar smoke";
        c.packSize = 1;
        c.victimNpcId = victim2->id;
        c.victimName = victim2->name;
        c.crimeCellId = victim2->cellId;
        c.crimeCellName = cellLabel(victim2->cellId);
        c.hideoutCellId = victim2->cellId;
        c.hideoutCellName = cellLabel(victim2->cellId);
        c.hideoutX = victim2->position.x + 8.0;
        c.hideoutY = victim2->position.y + 6.0;
        c.rewardPennies = 45;
        c.faction = "houses";
        c.scentNodes = {
            {victim2->cellId, cellLabel(victim2->cellId), c.hideoutX, c.hideoutY, 1.0,
             cellLabel(victim2->cellId), "sheltering just ahead",
             "Fresh crushed lavender, warm beeswax, and damp cedar smoke curl right here—the missing runner is sheltering close by!", true, false},
        };
        TrailRumor v;
        v.role = "victim";
        v.knownName = c.targetName;
        v.description = c.targetDescription;
        v.scentDetail = c.scentSignature;
        v.lastCellId = victim2->cellId;
        v.lastCellName = cellLabel(victim2->cellId);
        v.directionHint = "south-east";
        v.clueText = "Young Bram Willowpaw went missing! Follow the scent of crushed lavender, warm beeswax, and cedar smoke south-east to bring him home.";
        addCase(std::move(c), {{victim2->id, v}});
    }
}

void World::tendTrailCases(double dt)
{
    ensureTrailCasesSeeded();
    if (trailHunt_.npcRumors.empty() || trailHunt_.cases.empty())
        return;

    // Organic social gossip: victims & eyewitnesses spread secondhand rumors to nearby awake NPCs,
    // remembering WHO told them so players can follow rumor chains right back to victims & witnesses!
    trailHunt_.gossipAccum += dt;
    if (trailHunt_.gossipAccum < 25.0)
        return;
    trailHunt_.gossipAccum = 0;

    std::vector<std::tuple<std::string, std::string, TrailRumor>> toAdd;
    for (const auto& [nid, byCase] : trailHunt_.npcRumors)
    {
        const auto* speaker = entity(nid);
        if (!speaker || speaker->dead || speaker->posture == "lying")
            continue;
        int spread = 0;
        for (const auto* peer : entitiesIn(speaker->cellId))
        {
            if (!peer || !peer->npc || peer->dead || peer->transient || peer->id == nid || peer->posture == "lying")
                continue;
            if (std::hypot(peer->position.x - speaker->position.x, peer->position.y - speaker->position.y) > 15.0)
                continue;
            for (const auto& [cid, rum] : byCase)
            {
                const auto cit = trailHunt_.cases.find(cid);
                if (cit == trailHunt_.cases.end() || cit->second.status == "resolved")
                    continue;
                const auto existing = trailHunt_.npcRumors.find(peer->id);
                if (existing != trailHunt_.npcRumors.end() && existing->second.count(cid) > 0)
                    continue; // Don't downgrade an existing victim or eyewitness into secondhand gossip!
                TrailRumor gossip;
                gossip.caseId = cid;
                gossip.role = "rumor";
                gossip.spokeBy = speaker->name;
                gossip.knownName = rum.knownName;
                gossip.description = rum.description;
                gossip.scentDetail = rum.role == "victim" ? rum.scentDetail : std::string();
                gossip.lastCellId = rum.lastCellId;
                gossip.lastCellName = rum.lastCellName;
                gossip.directionHint = rum.directionHint;
                gossip.seenAt = time_;
                gossip.clueText = "I didn't see it myself, but " + speaker->name + " was telling folk about " +
                                  cit->second.targetAlias + " (" + rum.description + ") near " + rum.lastCellName +
                                  (rum.directionHint.empty() ? "" : " — " + rum.directionHint) +
                                  ". Go speak with " + speaker->name + " directly, or check the scent there!";
                toAdd.emplace_back(peer->id, cid, std::move(gossip));
                if (++spread >= 2)
                    break;
            }
            if (spread >= 2)
                break;
        }
    }
    for (auto& [pid, cid, rum] : toAdd)
        trailHunt_.npcRumors[pid][cid] = std::move(rum);
}

std::vector<TrailCase> World::openTrailCases() const
{
    std::vector<TrailCase> out;
    for (const auto& [cid, c] : trailHunt_.cases)
        if (c.status == "open" || c.status == "active")
            out.push_back(c);
    return out;
}

const TrailCase* World::openCaseByVictim(const std::string& npcId) const
{
    for (const auto& [cid, c] : trailHunt_.cases)
        if (c.status == "open" && c.victimNpcId == npcId)
            return &c;
    return nullptr;
}

const TrailCase* World::activeTrailCase(const std::string& playerId, const std::vector<std::string>& party) const
{
    for (const auto& [cid, c] : trailHunt_.cases)
        if (ownsOrSharesCase(c, playerId, party))
            return &c;
    return nullptr;
}

const TrailCase* World::trailCaseOfQuarry(const std::string& npcId) const
{
    for (const auto& [cid, c] : trailHunt_.cases)
        if (c.status == "active" &&
            std::find(c.spawnedQuarryIds.begin(), c.spawnedQuarryIds.end(), npcId) != c.spawnedQuarryIds.end())
            return &c;
    return nullptr;
}

Result World::takeTrailCase(const std::string& playerId, const std::string& caseId, const std::vector<std::string>& party)
{
    ensureTrailCasesSeeded();
    const auto* p = entity(playerId);
    if (!p || p->npc || p->dead)
        return {false, "Only living wolves may take on an investigation case.", {}};
    if (activeTrailCase(playerId, party))
        return {false, "You (or your party) already have an active investigation case. Resolve it or drop it before taking another.", {}};

    TrailCase* chosen = nullptr;
    if (!caseId.empty())
    {
        if (auto it = trailHunt_.cases.find(caseId); it != trailHunt_.cases.end())
            chosen = &it->second;
    }
    else
    {
        for (auto& [cid, c] : trailHunt_.cases)
            if (c.status == "open")
            {
                chosen = &c;
                break;
            }
    }
    if (!chosen || chosen->status != "open")
        return {false, "No open investigation case matches that request. Approach a victim resident to take an open case.", {}};

    chosen->status = "active";
    chosen->investigatorId = playerId;
    chosen->clues.clear();
    chosen->questionedNpcs.clear();
    chosen->nameKnown = false;
    chosen->scentKnown = false;
    chosen->hideoutRevealed = false;
    for (auto& n : chosen->scentNodes)
        n.discovered = false;

    const std::string msg =
        "Case taken [" + chosen->id + "] — " + chosen->title + " (" + chosen->kind + ")\n" +
        "  Brief: " + chosen->summary + "\n" +
        "  Starting lead: Look for " + chosen->victimName + " or locals who heard the rumors near " + chosen->crimeCellName +
        ". Right-click residents (Ask about case & rumors) to gather testimony, and click Smell to pick up and follow their scent trail!";
    recordEvent({"trouble heard", playerId, chosen->victimNpcId, p->cellId, 0, 0, chosen->id, 0, 0, chosen->title});
    return {true, msg, chosen->id};
}

Result World::abandonTrailCase(const std::string& playerId, const std::vector<std::string>& party)
{
    for (auto& [cid, c] : trailHunt_.cases)
        if (ownsOrSharesCase(c, playerId, party))
        {
            for (const auto& qid : c.spawnedQuarryIds)
                if (!inBattle(qid))
                {
                    entities_.erase(qid);
                    entitiesChanged();
                }
            c.spawnedQuarryIds.clear();
            c.status = "open";
            c.investigatorId.clear();
            c.hideoutRevealed = false;
            return {true, "You set aside case [" + c.id + "] (" + c.title + "), returning it to the open board.", c.id};
        }
    return {false, "You have no active investigation case to drop.", {}};
}

void World::spawnTrailQuarry(TrailCase& c)
{
    if (c.hideoutRevealed && !c.spawnedQuarryIds.empty())
        return;
    c.hideoutRevealed = true;
    // Remove any stale leftovers cleanly before spawning fresh quarry NPCs at the hideout.
    for (const auto& oldId : c.spawnedQuarryIds)
        entities_.erase(oldId);
    c.spawnedQuarryIds.clear();

    const int count = std::max(1, c.packSize);
    for (int i = 0; i < count; ++i)
    {
        Entity q;
        q.id = "trail_" + c.id + "_" + std::to_string(i);
        q.name = (i == 0) ? (c.nameKnown ? c.targetName : c.targetAlias)
                          : (c.kind == "brigands" ? ("Brigand Cutthroat " + std::to_string(i)) : ("Smuggler Lookout " + std::to_string(i)));
        q.description = (i == 0) ? c.targetDescription : "a wary, mud-splashed wolf watching the approaches";
        q.npc = true;
        q.transient = true;
        q.cellId = c.hideoutCellId;
        q.position = {c.hideoutX + i * 1.6, c.hideoutY + (i % 2 ? 1.0 : -0.6)};
        q.age = 28 + i * 3;
        q.strength = c.hostile ? (i == 0 ? 52.0 : 42.0) : 32.0;
        q.fightingSkill = c.hostile ? (i == 0 ? 32.0 : 22.0) : 10.0;
        q.dexterity = c.hostile ? 52.0 : 46.0;
        entities_[q.id] = std::move(q);
        c.spawnedQuarryIds.push_back("trail_" + c.id + "_" + std::to_string(i));
    }
    entitiesChanged();
}

Result World::askNpcTrailRumor(const std::string& playerId, const std::string& npcId, const std::vector<std::string>& party)
{
    ensureTrailCasesSeeded();
    const auto* p = entity(playerId);
    if (!p || p->npc || p->dead)
        return {false, "Only living wolves can question residents.", {}};

    TrailCase* active = nullptr;
    for (auto& [cid, c] : trailHunt_.cases)
        if (ownsOrSharesCase(c, playerId, party))
        {
            active = &c;
            break;
        }
    if (!active)
        return {false, "You have no active investigation case. Right-click a victim resident to take on their case first.", {}};

    const Entity* npc = nullptr;
    if (!npcId.empty())
        npc = entity(npcId);
    else
    {
        double best = 9.0;
        for (const auto* o : entitiesIn(p->cellId))
            if (o && o->npc && !o->dead && !o->transient)
                if (const double dist = std::hypot(o->position.x - p->position.x, o->position.y - p->position.y); dist < best)
                    best = dist, npc = o;
    }
    if (!npc || !npc->npc || npc->dead)
        return {false, "There is no resident nearby to question.", {}};
    if (npc->cellId != p->cellId || std::hypot(npc->position.x - p->position.x, npc->position.y - p->position.y) > 8.5)
        return {false, "Step closer to " + npc->name + " before questioning them.", {}};

    const auto nit = trailHunt_.npcRumors.find(npc->id);
    const TrailRumor* rum = (nit != trailHunt_.npcRumors.end() && nit->second.count(active->id))
                                ? &nit->second.at(active->id)
                                : nullptr;
    if (!rum)
    {
        return {true,
                npc->name + " tilts an ear thoughtfully and shakes their head. \"Can't say I've seen or heard of " +
                    active->targetAlias + ". Try asking folk closer to " + active->crimeCellName +
                    ", or click Smell to pick up their trail by nose.\"",
                {}};
    }

    std::vector<std::string> updates;
    if (!rum->scentDetail.empty() && !active->scentKnown)
    {
        active->scentKnown = true;
        updates.push_back("Scent signature learned: " + active->scentSignature);
    }
    if (!rum->knownName.empty() && !active->nameKnown)
    {
        active->nameKnown = true;
        updates.push_back("Target identified: " + active->targetName);
        // Update spawned leader's name if already revealed!
        if (!active->spawnedQuarryIds.empty())
            if (auto* lead = entity(active->spawnedQuarryIds.front()))
                lead->name = active->targetName;
    }

    const std::string roleLabel = rum->role == "victim" ? "victim" : (rum->role == "eyewitness" ? "eyewitness" : "rumor");
    std::string reply = npc->name + " (" + roleLabel + "): \"" + rum->clueText + "\"";
    if (active->questionedNpcs.insert(npc->id).second || !updates.empty())
    {
        TrailClue cl;
        cl.kind = roleLabel;
        cl.source = npc->name;
        cl.cellName = cellLabel(npc->cellId);
        cl.summary = reply;
        cl.at = time_;
        active->clues.push_back(std::move(cl));
    }

    // If the investigator has pieced together enough leads and is in the hideout cell, reveal the quarry!
    if (!active->hideoutRevealed && active->clues.size() >= 2 && p->cellId == active->hideoutCellId)
    {
        spawnTrailQuarry(*active);
        updates.push_back("Quarry located nearby in " + active->hideoutCellName);
    }

    if (!updates.empty())
    {
        reply += " [Case updated: ";
        for (std::size_t i = 0; i < updates.size(); ++i)
            reply += (i ? "; " : "") + updates[i];
        reply += "]";
    }
    return {true, reply, active->id};
}

Result World::sniffTrailCase(const std::string& playerId, bool /*activePulse*/, const std::vector<std::string>& party)
{
    auto* p = entity(playerId);
    if (!p || p->npc || p->dead)
        return {false, {}, {}};
    if (p->smell <= 0 || p->noseHealth <= 0)
        return {false, "Your nose cannot pick up trail scents in its current condition.", {}};

    TrailCase* active = nullptr;
    for (auto& [cid, c] : trailHunt_.cases)
        if (ownsOrSharesCase(c, playerId, party))
        {
            active = &c;
            break;
        }
    if (!active)
        return {false, {}, {}};

    const double baseReach = 18.0 + p->scentSkill * 0.45;
    TrailScentNode* bestNode = nullptr;
    double bestDist = 1e9;
    for (std::size_t i = 0; i < active->scentNodes.size(); ++i)
    {
        auto& node = active->scentNodes[i];
        if (node.cellId != p->cellId)
            continue;
        // Before learning the target's scent signature from a victim/witness, only the crime scene (node 0)
        // can teach it directly by nose!
        if (!active->scentKnown && i > 0)
            continue;
        const double dist = std::hypot(node.x - p->position.x, node.y - p->position.y);
        const double reach = (i == 0 && !active->scentKnown) ? (16.0 + p->scentSkill * 0.25) : (baseReach * (0.6 + 0.6 * node.freshness));
        if (dist <= reach && dist < bestDist)
        {
            bestDist = dist;
            bestNode = &node;
        }
    }

    if (!bestNode)
        return {false, {}, {}};

    std::vector<std::string> updates;
    if (!active->scentKnown)
    {
        active->scentKnown = true;
        updates.push_back("Scent signature caught: " + active->scentSignature);
    }

    const std::string bearing = bearingBetween(bestNode->x - p->position.x, bestNode->y - p->position.y);
    const std::string strength = distanceWords(bestDist);
    std::ostringstream out;
    out << "Trail Scent [" << active->targetAlias << "] — " << strength << ", " << bearing << ": " << bestNode->detail;
    if (active->packSize > 1 && (p->scentSkill >= 15.0 || bestDist <= 10.0))
        out << " Your nose separates " << active->packSize << " distinct wolf scents moving together.";
    if (!bestNode->isHideout && !bestNode->nextDirection.empty())
        out << " (Follow " << bestNode->nextDirection << " toward " << bestNode->nextCellHint << ".)";

    if (!bestNode->discovered)
    {
        bestNode->discovered = true;
        p->scentSkill = std::min(100.0, p->scentSkill + 1.0);
        TrailClue cl;
        cl.kind = "scent";
        cl.source = bestNode->cellName;
        cl.cellName = bestNode->cellName;
        cl.summary = "Scent lead (" + active->scentSignature + "): " + bestNode->detail;
        cl.at = time_;
        active->clues.push_back(std::move(cl));
        updates.push_back("Scent lead logged (+1 scent skill)");
    }

    // Reaching & sniffing the hideout node reveals the concealed quarry (or brigand pack)!
    if (bestNode->isHideout && !active->hideoutRevealed)
    {
        spawnTrailQuarry(*active);
        updates.push_back(active->hostile
                              ? "Quarry flushed out! Right-click them to Confront (fight) or Parley (demand surrender)"
                              : "Missing wolf found! Right-click them to guide them safely home");
    }

    std::string reply = out.str();
    if (!updates.empty())
    {
        reply += " [";
        for (std::size_t i = 0; i < updates.size(); ++i)
            reply += (i ? "; " : "") + updates[i];
        reply += "]";
    }
    return {true, reply, active->id};
}

std::vector<TrailScentInterest> World::trailScentInterestPoints(const std::string& playerId, bool activePulse,
                                                                 const std::vector<std::string>& party) const
{
    std::vector<TrailScentInterest> out;
    const auto* p = entity(playerId);
    if (!p || p->npc || p->dead || p->smell <= 0 || p->noseHealth <= 0)
        return out;
    const auto* active = activeTrailCase(playerId, party);
    if (!active)
        return out;

    const double reach = (activePulse ? 28.0 : 18.0) + p->scentSkill * 0.5;
    for (std::size_t i = 0; i < active->scentNodes.size(); ++i)
    {
        const auto& node = active->scentNodes[i];
        if (node.cellId != p->cellId)
            continue;
        if (!active->scentKnown && i > 0)
            continue;
        const double dist = std::hypot(node.x - p->position.x, node.y - p->position.y);
        if (dist <= reach)
            out.push_back({node.x, node.y, node.freshness,
                           node.isHideout ? ("Quarry scent: " + active->targetAlias) : ("Trail scent: " + active->scentSignature),
                           node.isHideout});
    }
    return out;
}

Result World::resolveTrailCaseSuccess(TrailCase& c, const std::string& playerId, const std::string& resolutionSummary,
                                      const std::vector<std::string>& party)
{
    c.status = "resolved";
    // Reward the resolving investigator AND every party member who worked the case together!
    std::set<std::string> recipients = {playerId};
    if (!c.investigatorId.empty())
        recipients.insert(c.investigatorId);
    for (const auto& pid : party)
        if (!pid.empty())
            recipients.insert(pid);

    const std::string msg =
        "Case Resolved [" + c.id + "] — " + c.title + "! " + resolutionSummary +
        " Reward: " + std::to_string(c.rewardPennies) + " silver pennies and +2 scent skill.";

    for (const auto& rid : recipients)
    {
        if (auto* pe = entity(rid); pe && !pe->npc)
        {
            pe->scentSkill = std::min(100.0, pe->scentSkill + 2.0);
            if (c.rewardPennies > 0)
            {
                std::string problem;
                society_.grantPlayer(rid, c.rewardPennies, "trail case reward " + c.id, problem);
            }
            if (rid != playerId)
                notice(rid, msg);
            recordEvent({"trouble solved", rid, c.victimNpcId, pe->cellId, double(c.rewardPennies), 0, c.id, 0, 0,
                         resolutionSummary});
        }
    }
    for (const auto& qid : c.spawnedQuarryIds)
        if (!inBattle(qid))
            entities_.erase(qid);
    c.spawnedQuarryIds.clear();
    entitiesChanged();

    // Clear resolved case rumors from NPCs so town gossip stays fresh.
    for (auto& [nid, byCase] : trailHunt_.npcRumors)
        byCase.erase(c.id);

    return {true, msg, c.id};
}

Result World::confrontTrailQuarry(const std::string& playerId, const std::string& targetNpcId, bool parley,
                                  const std::vector<std::string>& party)
{
    auto* p = entity(playerId);
    if (!p || p->npc || p->dead)
        return {false, "Only living wolves can confront a case quarry.", {}};

    TrailCase* active = nullptr;
    for (auto& [cid, c] : trailHunt_.cases)
        if (ownsOrSharesCase(c, playerId, party))
        {
            active = &c;
            break;
        }
    if (!active)
        return {false, "You do not have an active investigation case.", {}};

    // Allow confronting directly if the player has gathered >= 2 clues and is standing at the hideout!
    if (!active->hideoutRevealed && active->clues.size() >= 2 && p->cellId == active->hideoutCellId &&
        std::hypot(active->hideoutX - p->position.x, active->hideoutY - p->position.y) <= 12.0)
        spawnTrailQuarry(*active);

    if (active->spawnedQuarryIds.empty())
        return {false, "You haven't flushed out the quarry yet—right-click locals to gather victim/witness rumors and click Smell to follow their scent trail to their hideout!", {}};

    std::string leadId = targetNpcId;
    if (leadId.empty() || std::find(active->spawnedQuarryIds.begin(), active->spawnedQuarryIds.end(), leadId) == active->spawnedQuarryIds.end())
        leadId = active->spawnedQuarryIds.front();
    const auto* lead = entity(leadId);
    if (!lead || lead->dead)
        return {false, "The quarry is no longer here.", {}};
    if (lead->cellId != p->cellId || std::hypot(lead->position.x - p->position.x, lead->position.y - p->position.y) > 10.0)
        return {false, "Get closer to " + lead->name + " before confronting them.", {}};

    // Peaceful quarry (missing wolves / runaways): guide them safely home!
    if (!active->hostile)
    {
        return resolveTrailCaseSuccess(
            *active, playerId,
            "You found " + active->targetName + " sheltering by " + active->hideoutCellName +
                " using social leads and scent-tracking, and guided them safely back toward " + active->victimName + ".",
            party);
    }

    // Hostile quarry (brigands / outlaws / smugglers): optional social parley OR combat!
    if (parley)
    {
        int alliesNear = 0;
        for (const auto* o : entitiesIn(p->cellId))
            if (o && !o->npc && !o->dead && o->id != playerId &&
                std::hypot(o->position.x - p->position.x, o->position.y - p->position.y) <= 12.0)
                ++alliesNear;
        const bool strongCase = (active->nameKnown && active->clues.size() >= 3) || p->wisdom >= 45.0 || alliesNear >= 1;
        if (strongCase)
        {
            return resolveTrailCaseSuccess(
                *active, playerId,
                "Cornered by your sharp investigation—knowing their trail, scent" +
                    std::string(active->nameKnown ? ", and true name (" + active->targetName + ")" : "") +
                    "—" + lead->name + " drops their weapon and surrenders without bloodshed!",
                party);
        }
        notice(playerId, lead->name + " sneers and refuses to yield—you'll need sharper leverage (their real name & clues, or a packmate) or steel!");
    }

    // Engage the quarry (and any brigand packmates) in combat!
    const auto started = startBattle(playerId, leadId, false);
    if (!started.ok)
        return started;
    if (const auto* fight = battleOf(playerId))
        for (const auto& mateId : active->spawnedQuarryIds)
            if (mateId != leadId)
                joinBattle(mateId, fight->id, 1); // Quarry pack joins side 1 (defender side)!
    return {true,
            "You corner " + lead->name + (active->packSize > 1 ? " and their pack" : "") + "—steel flashes and the fight is on!",
            active->id};
}

void World::checkTrailCombatEnd(const Battle& b)
{
    for (auto& [cid, c] : trailHunt_.cases)
    {
        if (c.status != "active" || c.investigatorId.empty() || c.spawnedQuarryIds.empty())
            continue;
        const auto* invF = b.fighter(c.investigatorId);
        const auto* leadF = b.fighter(c.spawnedQuarryIds.front());
        if (!invF || !leadF || invF->side == leadF->side)
            continue;
        if (invF->status == "fighting" && (leadF->status == "downed" || leadF->status == "dead" || leadF->status == "yielded"))
        {
            const auto res = resolveTrailCaseSuccess(
                c, c.investigatorId,
                "Tracked down and defeated " + (c.nameKnown ? c.targetName : c.targetAlias) +
                    (c.packSize > 1 ? " and their brigand pack" : "") + " at " + c.hideoutCellName + ".");
            notice(c.investigatorId, res.message);
        }
    }
}
} // namespace ratw
