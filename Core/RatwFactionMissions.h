#pragma once
// Faction-specific recurring mission templates across 3 standing tiers (Data/Social/faction_missions.json).
// Nine live quest types: deliver, message, guard, patrol, survey, scent_sweep, inquire, hunt, cache_drop.
#include "RatwJsonDoc.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ratw::faction_missions
{
struct TierSpec
{
    int tier = 1;
    std::string name;             // "Known", "Trusted", "Sworn"
    double standingRequired = 10; // Solo personal standing threshold
    int chapterLevel = 2;
    double chapterStanding = 15;
    std::string description;
};

struct MissionTemplate
{
    std::string id;
    std::string faction;
    int tier = 1;                 // 1 = Known (+10), 2 = Trusted (+40), 3 = Sworn (+75)
    std::string kind;             // deliver, message, guard, patrol, survey, scent_sweep, inquire, hunt, cache_drop
    std::string category;
    std::string title;
    std::string briefing;
    std::string objective;
    std::string item;
    int quantity = 0;
    std::string landmark;
    std::string cell;
    std::string place;
    double seconds = 0;
    int targetCount = 1;
    std::int64_t coins = 10;
    double standing = 4;
    int renown = 6;
    bool requiresSworn = false;
};

const std::vector<TierSpec>& tiers();
const TierSpec* tierSpec(int tier);
const std::vector<MissionTemplate>& catalog();
std::vector<const MissionTemplate*> forFactionTier(const std::string& factionId, int tier);
const MissionTemplate* find(const std::string& id);
} // namespace ratw::faction_missions
