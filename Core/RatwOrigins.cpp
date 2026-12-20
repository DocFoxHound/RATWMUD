#include "RatwOrigins.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace ratw::origins
{
namespace
{
std::string readFile(const std::string& path)
{
    std::ifstream in(path);
    if (!in)
        return {};
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::filesystem::path originsFile()
{
    namespace fs = std::filesystem;
    std::error_code ec;
    if (const char* dir = std::getenv("RATW_DATA_DIR"); dir && *dir)
        return fs::path(dir) / "Social" / "origins.json";
    for (auto at = fs::current_path(ec); !ec && !at.empty(); at = at.parent_path())
    {
        if (fs::exists(at / "Data" / "Social" / "origins.json", ec))
            return at / "Data" / "Social" / "origins.json";
        if (at == at.parent_path())
            break;
    }
#ifdef RATW_SOURCE_DIR
    return fs::path(RATW_SOURCE_DIR) / "Data" / "Social" / "origins.json";
#else
    return fs::path("Data") / "Social" / "origins.json";
#endif
}

std::vector<OriginSpec> loadCatalog()
{
    std::vector<OriginSpec> out;
    std::string raw = readFile(originsFile().string());
    if (raw.empty())
        for (const char* path : {"Data/Social/origins.json", "../Data/Social/origins.json", "../../Data/Social/origins.json"})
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
    for (const auto& item : root.array("origins"))
    {
        if (!item.isObject())
            continue;
        OriginSpec spec;
        spec.id = item.string("id");
        spec.tier = item.string("tier", "normal");
        spec.warden = item.boolean("warden", false);
        spec.name = item.string("name");
        spec.region = item.string("region");
        spec.summary = item.string("summary");
        spec.background = item.string("background");
        spec.faction = item.string("faction");
        spec.factionName = item.string("factionName");
        spec.startingStanding = item.number("startingStanding", spec.warden ? 25.0 : 12.0);
        spec.hq = item.string("hq");
        spec.welcome = item.string("welcome");
        spec.questTitle = item.string("questTitle");
        spec.firstObjective = item.string("firstObjective");
        spec.firstAction = item.string("firstAction");
        spec.firstActionLabel = item.string("firstActionLabel");
        for (const auto& beat : item.array("intro"))
            if (beat.isObject() && !beat.string("text").empty())
            {
                IntroBeat parsed{beat.string("kicker"), beat.string("speaker"), beat.string("text"), {}};
                for (const auto& ch : beat.array("choices"))
                    if (ch.isObject() && !ch.string("label").empty() && !ch.string("replyText").empty())
                        parsed.choices.push_back({ch.string("label"), ch.string("replySpeaker"), ch.string("replyText")});
                spec.intro.push_back(std::move(parsed));
            }
        for (const auto& t : item.array("teaches"))
            if (t.isString() && !t.asString().empty())
                spec.teaches.push_back(t.asString());
        for (const auto& l : item.array("lessons"))
            if (l.isString() && !l.asString().empty())
                spec.lessons.push_back(l.asString());
        for (const auto& k : item.array("starterKit"))
            if (k.isString() && !k.asString().empty())
                spec.starterKit.push_back(k.asString());
        for (const auto& sp : item.array("spawns"))
            if (sp.isObject())
                spec.spawns.push_back({sp.string("cell"), sp.number("x", 0), sp.number("y", 0), sp.string("label")});
        if (!spec.id.empty() && !spec.name.empty())
            out.push_back(std::move(spec));
    }
    return out;
}
} // namespace

const std::vector<OriginSpec>& catalog()
{
    static const std::vector<OriginSpec> list = loadCatalog();
    return list;
}

const OriginSpec* find(const std::string& id)
{
    for (const auto& spec : catalog())
        if (spec.id == id)
            return &spec;
    return nullptr;
}

bool matchesTier(const OriginSpec& spec, const std::string& tier, bool warden)
{
    if (spec.tier != tier)
        return false;
    if (tier == "quickened" && spec.warden != warden)
        return false;
    return true;
}

json::Value catalogView()
{
    auto arr = json::Value::array();
    for (const auto& s : catalog())
    {
        auto o = json::Value::object();
        o.add("id", s.id);
        o.add("tier", s.tier);
        o.add("warden", s.warden);
        o.add("name", s.name);
        o.add("region", s.region);
        o.add("summary", s.summary);
        o.add("background", s.background);
        if (!s.faction.empty())
        {
            o.add("faction", s.faction);
            o.add("factionName", s.factionName);
            o.add("startingStanding", s.startingStanding);
            o.add("hq", s.hq);
        }
        auto teaches = json::Value::array();
        for (const auto& t : s.teaches)
            teaches.push(t);
        o.add("teaches", std::move(teaches));
        o.add("spawnCount", int(s.spawns.size()));
        arr.push(std::move(o));
    }
    return arr;
}

json::Value introEvent(const OriginSpec& spec)
{
    auto e = json::Value::object();
    e.add("type", "origin_intro");
    e.add("origin", spec.id);
    e.add("tier", spec.tier);
    e.add("warden", spec.warden);
    e.add("name", spec.name);
    e.add("region", spec.region);
    e.add("factionName", spec.factionName);
    e.add("questTitle", spec.questTitle.empty() ? spec.name : spec.questTitle);
    e.add("firstObjective", spec.firstObjective.empty() ? spec.welcome : spec.firstObjective);
    e.add("firstAction", spec.firstAction);
    e.add("firstActionLabel", spec.firstActionLabel);
    auto lessons = json::Value::array();
    for (const auto& l : spec.lessons)
        lessons.push(l);
    e.add("lessons", std::move(lessons));
    auto kit = json::Value::array();
    for (const auto& k : spec.starterKit)
        kit.push(k);
    e.add("starterKit", std::move(kit));
    auto beats = json::Value::array();
    for (const auto& b : spec.intro)
    {
        auto o = json::Value::object();
        o.add("kicker", b.kicker);
        o.add("speaker", b.speaker);
        o.add("text", b.text);
        if (!b.choices.empty())
        {
            auto choices = json::Value::array();
            for (const auto& ch : b.choices)
            {
                auto co = json::Value::object();
                co.add("label", ch.label);
                co.add("replySpeaker", ch.replySpeaker);
                co.add("replyText", ch.replyText);
                choices.push(std::move(co));
            }
            o.add("choices", std::move(choices));
        }
        beats.push(std::move(o));
    }
    if (beats.items().empty() && !spec.welcome.empty())
    {
        auto o = json::Value::object();
        o.add("kicker", spec.region);
        o.add("speaker", "");
        o.add("text", spec.welcome);
        beats.push(std::move(o));
    }
    e.add("beats", std::move(beats));
    return e;
}
} // namespace ratw::origins
