#pragma once
// Cat-and-mouse social & scent NPC investigation system:
// - Works for any quarry archetype: brigand gangs, solo outlaws/saboteurs, missing wolves/couriers, or smugglers.
// - Relies heavily on BOTH social investigation (finding victims, following gossip chains from bystanders to victims
//   and eyewitnesses, uncovering the target's look, alias, real name, and heading) AND wolf scent mechanics
//   (learning the target's distinctive scent signature from victims or crime scenes, using /smell and scentSkill
//   to pick up multi-hop scent trails and ~◈ scent-interest points, and tracking the quarry to their hideout).
// - Supports hostile confrontations (combat against a solo outlaw or brigand pack, or social parley/surrender)
//   and peaceful resolutions (finding and guiding home missing wolves).
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ratw
{
struct TrailScentNode
{
    std::string cellId;
    std::string cellName;
    double x = 0;
    double y = 0;
    double freshness = 0.8;         // 0.3..1.0; fresher scents carry further on the wind.
    std::string nextCellHint;       // Human-readable region/place the trail leads toward.
    std::string nextDirection;      // Compass heading from this node.
    std::string detail;             // Vivid nose reading when inspected/sniffed.
    bool isHideout = false;         // Final lair/shelter node where the quarry lurks.
    bool discovered = false;        // Marked true once sniffed by the investigator.
};

struct TrailRumor
{
    std::string caseId;
    std::string role = "rumor";     // "victim", "eyewitness", or "rumor" (secondhand gossip).
    std::string spokeBy;            // Name of the NPC this gossip came from (for chaining back to victims).
    std::string knownName;          // Target's real name (empty unless this NPC actually knows it).
    std::string description;        // Target's physical coat/markings description.
    std::string scentDetail;        // Target's scent signature (victims & sharp-nosed witnesses).
    std::string lastCellId;
    std::string lastCellName;
    std::string directionHint;
    std::string clueText;           // Direct quote/testimony from this NPC.
    double seenAt = 0;
};

struct TrailClue
{
    std::string kind;               // "victim", "eyewitness", "rumor", "scent"
    std::string source;             // NPC name or cell/scent landmark
    std::string cellName;
    std::string summary;
    double at = 0;
};

struct TrailScentInterest
{
    double x = 0;
    double y = 0;
    double freshness = 0.7;
    std::string label;
    bool hideout = false;
};

struct TrailCase
{
    std::string id;                 // "case-1", "case-2", ...
    std::string kind;               // "brigands", "outlaw", "missing", "smuggler"
    std::string title;
    std::string summary;
    bool hostile = true;            // True for brigands/outlaws/smugglers; false for missing wolves.
    std::string status = "open";    // "open", "active", "resolved"
    std::string investigatorId;

    // Quarry identity & scent profile
    std::string targetName;         // True name (hidden until a witness reveals it)
    std::string targetAlias;        // Known street/board handle (e.g. "The Soot-Pawed Brigand")
    std::string targetDescription;
    std::string scentSignature;     // e.g. "burnt pine-pitch, sour apple cider, and rusting iron"
    int packSize = 1;               // 1 = solo wolf; 2-3 = brigand band
    bool nameKnown = false;
    bool scentKnown = false;
    bool hideoutRevealed = false;

    // Key geography & starting victim
    std::string victimNpcId;
    std::string victimName;
    std::string crimeCellId;
    std::string crimeCellName;
    std::string hideoutCellId;
    std::string hideoutCellName;
    double hideoutX = 0;
    double hideoutY = 0;

    // Rewards
    int rewardPennies = 45;
    std::string faction;

    // Live trail & collected clues
    std::vector<TrailScentNode> scentNodes;
    std::vector<TrailClue> clues;
    std::set<std::string> questionedNpcs;
    std::vector<std::string> spawnedQuarryIds;
};

struct TrailHuntState
{
    bool seeded = false;
    int nextCase = 0;
    double gossipAccum = 0;
    // caseId -> TrailCase
    std::map<std::string, TrailCase> cases;
    // npcId -> (caseId -> TrailRumor)
    std::map<std::string, std::map<std::string, TrailRumor>> npcRumors;
};
} // namespace ratw
