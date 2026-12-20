#include "RatwFactionMissions.h"

#include <cstdlib>
#include <fstream>
#include <sstream>

namespace ratw::faction_missions
{
namespace
{
struct LoadedCatalog
{
    std::vector<TierSpec> tiers;
    std::vector<MissionTemplate> templates;
};

std::string readFile(const std::string& path)
{
    std::ifstream in(path);
    if (!in)
        return {};
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

LoadedCatalog loadAll()
{
    LoadedCatalog out;
    std::vector<std::string> candidates;
    if (const char* dir = std::getenv("RATW_DATA_DIR"); dir && *dir)
        candidates.push_back(std::string(dir) + "/Social/faction_missions.json");
    candidates.push_back("Data/Social/faction_missions.json");
    candidates.push_back("../Data/Social/faction_missions.json");
    candidates.push_back("../../Data/Social/faction_missions.json");
#ifdef RATW_SOURCE_DIR
    candidates.push_back(std::string(RATW_SOURCE_DIR) + "/Data/Social/faction_missions.json");
#endif
    std::string raw;
    for (const auto& path : candidates)
    {
        raw = readFile(path);
        if (!raw.empty())
            break;
    }
    if (raw.empty())
        return out;

    json::Value root;
    std::string err;
    if (!json::parse(raw, root, err) || !root.isObject())
        return out;

    for (const auto& t : root.array("tiers"))
    {
        if (!t.isObject())
            continue;
        TierSpec spec;
        spec.tier = int(t.number("tier", 1));
        spec.name = t.string("name", spec.tier == 1 ? "Known" : spec.tier == 2 ? "Trusted" : "Sworn");
        spec.standingRequired = t.number("standingRequired", spec.tier == 1 ? 10.0 : spec.tier == 2 ? 40.0 : 75.0);
        spec.chapterLevel = int(t.number("chapterLevel", spec.tier + 1));
        spec.chapterStanding = t.number("chapterStanding", spec.tier == 1 ? 15.0 : spec.tier == 2 ? 40.0 : 75.0);
        spec.description = t.string("description");
        out.tiers.push_back(std::move(spec));
    }

    for (const auto& item : root.array("templates"))
    {
        if (!item.isObject())
            continue;
        MissionTemplate tmpl;
        tmpl.id = item.string("id");
        tmpl.faction = item.string("faction");
        tmpl.tier = int(item.number("tier", 1));
        tmpl.kind = item.string("kind", "deliver");
        tmpl.category = item.string("category");
        tmpl.title = item.string("title");
        tmpl.briefing = item.string("briefing");
        tmpl.objective = item.string("objective");
        tmpl.item = item.string("item");
        tmpl.quantity = int(item.number("quantity", 0));
        tmpl.landmark = item.string("landmark");
        tmpl.cell = item.string("cell");
        tmpl.place = item.string("place");
        tmpl.seconds = item.number("seconds", 0);
        tmpl.targetCount = std::max(1, int(item.number("targetCount", 1)));
        tmpl.coins = std::int64_t(item.number("coins", 10));
        tmpl.standing = item.number("standing", tmpl.tier == 1 ? 4.0 : tmpl.tier == 2 ? 7.0 : 10.0);
        tmpl.renown = int(item.number("renown", tmpl.tier == 1 ? 6 : tmpl.tier == 2 ? 15 : 25));
        tmpl.requiresSworn = item.boolean("requiresSworn", false);
        if (!tmpl.id.empty() && !tmpl.faction.empty() && !tmpl.title.empty())
            out.templates.push_back(std::move(tmpl));
    }
    return out;
}

const LoadedCatalog& loaded()
{
    static const LoadedCatalog cat = loadAll();
    return cat;
}
} // namespace

const std::vector<TierSpec>& tiers()
{
    return loaded().tiers;
}

const TierSpec* tierSpec(int tier)
{
    for (const auto& t : tiers())
        if (t.tier == tier)
            return &t;
    return nullptr;
}

const std::vector<MissionTemplate>& catalog()
{
    return loaded().templates;
}

std::vector<const MissionTemplate*> forFactionTier(const std::string& factionId, int tier)
{
    std::vector<const MissionTemplate*> out;
    for (const auto& t : catalog())
        if (t.faction == factionId && t.tier == tier)
            out.push_back(&t);
    return out;
}

const MissionTemplate* find(const std::string& id)
{
    for (const auto& t : catalog())
        if (t.id == id)
            return &t;
    return nullptr;
}
} // namespace ratw::faction_missions
