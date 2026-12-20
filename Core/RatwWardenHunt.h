#pragma once
// Cat-and-mouse Quickened Maverick rumor & Warden hunt system:
// - Unsworn Quickened wolves ("Mavericks") remain off the Warden Order's radar unless an NPC actually witnesses
//   their Quickened powers.
// - Witnessing NPCs form detailed rumors (appearance, power/event witnessed, whereabouts, and the Maverick's name
//   ONLY if that NPC knows their name), spread gossip to nearby NPCs, and log fresh trail spottings if the
//   Maverick passes openly nearby.
// - Witnessed Quickened powers spawn sparse hunt dossiers at the snowbound Whitefang Warden Outpost
//   (warden_outpost_hall), with heavy emphasis on recruiting the Maverick under the silver hem rather than disposal.
// - Wardens claim dossiers at the Outpost and investigate by questioning NPCs for rumors, descriptions, names,
//   events, and last-seen directions—each clue enriching the Warden's dossier.
// - Mavericks receive escalating atmospheric alerts as witnesses report them, Wardens open a dossier, locals are
//   questioned about their coat, or a hunting Warden closes in on their trail.
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ratw
{
struct MaverickRumor
{
    std::string maverickId;
    std::string description;        // Physical look: species, stature, coat, markings, lasting scars.
    std::string knownName;          // Empty unless this NPC actually knows the Maverick's name (or heard a named rumor).
    std::string giftFamily;         // e.g. "fire", "earth", "blinker".
    std::string powerSeen;          // e.g. "Flamethrower", "Stone Wall".
    std::string eventSummary;       // What happened when witnessed.
    std::string lastCellId;
    std::string lastCellName;
    std::string directionHint;      // Approximate heading/behaviour when last seen.
    double seenAt = 0;              // World seconds when last spotted.
    bool firsthand = false;         // True if witnessed directly; false if secondhand gossip.
};

struct MaverickClue
{
    std::string sourceNpcId;
    std::string sourceNpcName;
    std::string cellId;
    std::string cellName;
    double at = 0;
    bool firsthand = false;
    std::string summary;
};

struct WardenDossier
{
    std::string id;                 // "dos-1", "dos-2", ...
    std::string maverickId;
    std::string status = "open";    // "open", "claimed", "recruited", "disposed"
    std::string assignedWarden;     // Character ID of hunting Warden (empty while "open").
    std::string description;        // Physical description compiled from initial report & questioned NPCs.
    std::string knownName;          // Empty ("Unknown") until a witness or questioned NPC names the Maverick.
    std::string giftFamily;
    std::string initialEvent;
    std::string lastKnownCell;
    std::string lastKnownCellName;
    std::string lastDirection;
    double spawnedAt = 0;
    double lastReportAt = 0;
    std::vector<MaverickClue> clues;
    std::set<std::string> questionedNpcs;
    std::string recruitOfferFrom;   // Non-empty when Warden offered Warden Candidateship in person.
    double recruitOfferUntil = 0;
    bool recruitRefused = false;    // Maverick explicitly refused Candidateship.
    std::string custodyOfferFrom;   // Non-empty when Warden offered consensual custody to the Whitefang Outpost.
    double custodyOfferUntil = 0;
    bool isNpcMaverick = false;     // Solo-friendly NPC Rogue Quickened Maverick fallback when no player Mavericks are active.
    std::string npcHideoutCell;
    double npcHideoutX = 0, npcHideoutY = 0;
    bool npcSpawned = false;
};

struct MaverickOutpostArc
{
    std::string maverickId;
    std::string escortWardenId;
    std::string dossierId;
    std::string state = "deciding";     // "deciding", "willing", "forced", "escape", "done"
    std::set<std::string> rpPartners;   // Distinct human players who roleplayed IC on the "forced" path.
    int forcedRpExchanges = 0;          // Mutual IC exchanges with other players (needs >= 2 for "forced").
    std::string lastRpSpeaker;          // Alternation tracker for genuine back-and-forth RP.
    double startedAt = 0;
};

struct WardenHuntState
{
    int nextDossier = 0;
    double gossipAccum = 0;
    double spotAccum = 0;
    double senseAccum = 0;
    // npcId -> (maverickId -> MaverickRumor)
    std::map<std::string, std::map<std::string, MaverickRumor>> npcRumors;
    // dossierId -> WardenDossier
    std::map<std::string, WardenDossier> dossiers;
    // maverickId -> last world time a tracking alert was sent (prevents spam, preserves tension)
    std::map<std::string, double> lastAlertAt;
    // maverickId -> last proximity heat tier (0 none, 1 dossier/rumors, 2 questioned nearby, 3 close pursuit)
    std::map<std::string, int> trackingHeat;
    // maverickId -> {wardenId, expiresAt} for consent-based Warden Custody offers (e.g. after losing a fight).
    std::map<std::string, std::pair<std::string, double>> custodyOffers;
    // maverickId -> active three-path Outpost roleplay arc (willing / forced / escape).
    std::map<std::string, MaverickOutpostArc> outpostArcs;
};
} // namespace ratw
