#pragma once
// Opening tutorial questlines & starting spawn origins (Data/Social/origins.json):
// Replaces the legacy newcomer tie hook with tier-specific opening quests & distinct map spawns
// for Normal (6), Gifted (5), Quickened Warden (3), and Quickened Maverick (3) wolves.
// Players may freely edit their background anytime (/background) and recurring players may skip the tutorial.
#include "RatwJsonDoc.h"

#include <string>
#include <vector>

namespace ratw::origins
{
struct SpawnSpot
{
    std::string cell;
    double x = 0;
    double y = 0;
    std::string label;
};

struct IntroChoice
{
    std::string label;
    std::string replySpeaker;
    std::string replyText;
};

struct IntroBeat
{
    std::string kicker;
    std::string speaker;
    std::string text;
    std::vector<IntroChoice> choices;
};

struct OriginSpec
{
    std::string id;
    std::string tier;           // "normal", "gifted", "quickened"
    bool warden = false;        // Only meaningful when tier == "quickened"
    std::string name;
    std::string region;
    std::string summary;
    std::string background;     // Editable initial RP background
    std::string faction;        // Matching faction ID (warm +12 standing for non-Wardens; auto-enrolled for Wardens)
    std::string factionName;    // Display name of matching faction
    double startingStanding = 12.0;
    std::string hq;             // Human-readable Headquarters location for missions & joining
    std::vector<std::string> teaches;
    std::vector<std::string> lessons;
    std::vector<std::string> starterKit;
    std::vector<SpawnSpot> spawns;
    std::string welcome;
    std::string questTitle;
    std::string firstObjective;
    std::string firstAction;
    std::string firstActionLabel;
    std::vector<IntroBeat> intro;
};

const std::vector<OriginSpec>& catalog();
const OriginSpec* find(const std::string& id);
bool matchesTier(const OriginSpec& spec, const std::string& tier, bool warden);
json::Value catalogView();
json::Value introEvent(const OriginSpec& spec);
} // namespace ratw::origins
