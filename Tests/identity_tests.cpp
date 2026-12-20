// A wolf's identity (Core/RatwIdentity.h; Docs/Design/77-central-accounts-and-hosted-worlds.md, 4.1): the shared rules,
// then ratw_identity (central's check) driven the way central drives it, one JSON line in and one out.
//   identity_tests [PATH_TO_RATW_IDENTITY]
#include "RatwIdentity.h"
#include "RatwJsonDoc.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <vector>

using namespace ratw;
namespace
{
int checks = 0;
void expect(bool condition, const std::string& message)
{
    ++checks;
    if (!condition)
        throw std::runtime_error(message);
}

json::Value parsed(const std::string& text)
{
    json::Value v;
    std::string error;
    expect(json::parse(text, v, error), "JSON: " + error + " in " + text);
    return v;
}

const std::string Look = R"({"species":"timber","sex":"female","stature":"average","pattern":"solid","baseColor":3,)"
                         R"("gradientColor":1,"markingColor":2,"gradientAmount":0.4,"patternAmount":0.2})";

void theRules()
{
    expect(identity::name("  ash tallow ") == "Ash tallow", "a name is trimmed and capitalised");
    expect(identity::name("A").empty(), "one character is too short");
    expect(identity::name(std::string(33, 'a')).empty(), "33 characters is too long");
    expect(identity::name("Ash\x01").empty(), "control characters are refused");
    // A new wolf's name is at most 24 characters (the user, 2026-11-14); a wolf made before keeps a longer one.
    expect(identity::NewNameMost == 24, "the new name limit is 24");
    expect(identity::newName(std::string(24, 'a')) == "A" + std::string(23, 'a'), "24 characters make a new name");
    expect(identity::newName(std::string(25, 'a')).empty(), "25 characters are too many for a new wolf");
    expect(identity::name(std::string(25, 'a')) == "A" + std::string(24, 'a'), "but an older wolf's 25 still reads");
    expect(identity::newName("  " + std::string(24, 'b') + "  ") == "B" + std::string(23, 'b'), "counted after trimming");
    expect(identity::newName("\xc3\xa9" + std::string(23, 'x')).size() == 25, "a letter beyond ASCII counts one");
    expect(identity::age(parsed(R"({"age": 6})")) == 6 && identity::age(parsed(R"({"age": 99})")) == 99, "6 and 99");
    for (const char* bad : {R"({"age": 5})", R"({"age": 100})", R"({"age": 7.5})", R"({"age": "7"})", R"({})"})
        expect(identity::age(parsed(bad)) < 0, std::string("age refused: ") + bad);
    std::string tier, family;
    expect(identity::gift(nullptr, tier, family) && tier == "normal" && family.empty(), "no Gift is Normal");
    const auto gift = [&](const char* text) {
        const auto v = parsed(text);
        return identity::gift(&v, tier, family);
    };
    expect(gift(R"({"tier":"quickened","family":"fire"})") && tier == "quickened" && family == "fire", "Quickened Fire");
    expect(!gift(R"({"tier":"gifted"})"), "a tier needs a family");
    expect(!gift(R"({"tier":"normal","family":"fire"})"), "Normal has no family");
    expect(!gift(R"({"tier":"gifted","family":"death_walker"})"), "Death Walkers are NPCs only");
    expect(!gift(R"({"tier":"gifted","family":"fire","x":"y"})"), "nothing else in a Gift");
    const auto fam = [&](const char* text) {
        const auto v = parsed(text);
        return identity::family(v.find("f"), family);
    };
    expect(fam(R"({})") && family.empty(), "no family");
    expect(fam(R"({"f": null})") && fam(R"({"f": ""})") && family.empty(), "null or empty is none");
    expect(fam(R"({"f": "seer"})") && family == "seer", "a playable family");
    expect(!fam(R"({"f": "death_walker"})") && !fam(R"({"f": "nope"})") && !fam(R"({"f": 3})"), "others refused");
}

// Runs ratw_identity on the lines and returns its replies.
std::vector<json::Value> run(const std::string& command, const std::vector<std::string>& lines)
{
    char in[] = "/tmp/ratw_identity_inXXXXXX";
    const int fd = mkstemp(in);
    expect(fd >= 0, "temp file");
    {
        std::ofstream f(in);
        for (const auto& l : lines)
            f << l << '\n';
    }
    close(fd);
    FILE* p = popen(("'" + command + "' < " + in).c_str(), "r");
    expect(p != nullptr, "ratw_identity starts");
    std::string out;
    char buffer[4096];
    while (std::size_t n = fread(buffer, 1, sizeof buffer, p))
        out.append(buffer, n);
    expect(pclose(p) == 0, "ratw_identity exits 0");
    unlink(in);
    std::vector<json::Value> replies;
    std::size_t start = 0;
    for (std::size_t end; (end = out.find('\n', start)) != std::string::npos; start = end + 1)
        replies.push_back(parsed(out.substr(start, end - start)));
    expect(replies.size() == lines.size(), "one reply per request");
    return replies;
}

void theCommand(const std::string& command)
{
    const auto r = run(command, {
        R"({"check":"version"})",
        R"({"check":"wolf","wolf":{"name":" ash tallow","age":7,"appearance":)" + Look + R"(,"family":"fire"}})",
        R"({"check":"wolf","wolf":{"name":"Ash","age":7,"appearance":)" + Look + "}}",
        R"({"check":"wolf","wolf":{"name":"Ash","age":5,"appearance":)" + Look + "}}",
        R"({"check":"wolf","wolf":{"name":"Ash","age":7,"appearance":{"species":"timber"}}})",
        R"({"check":"wolf","wolf":{"name":"Ash","age":7,"appearance":)" + Look + R"(,"family":"death_walker"}})",
        R"({"check":"wolf","wolf":{"name":"Ash","age":7,"appearance":)" + Look + R"(,"level":40}})",
        R"({"check":"look","appearance":{"species":"timber","sex":"other","stature":"average","pattern":"solid","baseColor":3,"gradientColor":1,"markingColor":2,"gradientAmount":0.4,"patternAmount":0.2}})",
        R"({"check":"look","appearance":)" + Look + "}",
        R"({"check":"profile","fields":{"description":"A grey wolf.","motto":"Onward"}})",
        R"({"check":"profile","fields":{"glances":"no"}})",
        R"({"check":"build","build":{"grades":{"strength":"strong","wisdom":"weak"},"specialty":"tracker"}})",
        R"({"check":"build","build":{"grades":{"strength":"mighty"}}})",
        R"({"check":"build","tier":"gifted","build":{}})",
        "not json",
        R"({"check":"nothing"})",
        R"({"check":"rules"})",
        // The painted look (doc 81): palette ids only.
        R"({"check":"look","appearance":)" + Look.substr(0, Look.size() - 1) + R"(,"build":"lean","fur":{"coat":["russet","tan","cream"],"eyes":"hazel","zones":{"legs":["silver","mist","snow"]}}}})",
        R"({"check":"look","appearance":)" + Look.substr(0, Look.size() - 1) + R"(,"fur":{"coat":["russet","tan","#39ff14"],"eyes":"hazel"}}})",
        R"({"check":"wolf","wolf":{"name":"Ash","age":7,"appearance":)" + Look.substr(0, Look.size() - 1) + R"(,"fur":{"coat":["russet","tan","neon"],"eyes":"hazel"}}}})",
        // The build is a size (small, medium, large); the older names still read; nothing else does.
        R"({"check":"look","appearance":)" + Look.substr(0, Look.size() - 1) + R"(,"build":"large","fur":{"coat":["russet","tan","cream"],"eyes":"hazel"}}})",
        R"({"check":"look","appearance":)" + Look.substr(0, Look.size() - 1) + R"(,"build":"huge"}})",
        // 22-23: the name limit for a new wolf; 24-28: a wolf's own strengths and tie (the character editor).
        R"({"check":"wolf","wolf":{"name":"Abcdefghijklmnopqrstuvwx","age":7,"appearance":)" + Look + "}}",
        R"({"check":"wolf","wolf":{"name":"Abcdefghijklmnopqrstuvwxy","age":7,"appearance":)" + Look + "}}",
        R"({"check":"choices","choices":{"grades":{"strength":"strong","wisdom":"weak","hearing":"plain"},"tie":"river"}})",
        R"({"check":"choices","family":"fire","choices":{}})",
        R"({"check":"choices","choices":{"tie":"no_such_starter"}})",
        R"({"check":"choices","choices":{"grades":{},"specialty":"tracker"}})",
        R"({"check":"choices","choices":{"grades":{"strength":"strong","smell":"strong","hearing":"strong"}}})",
    });
    expect(r[0].boolean("ok") && r[0].number("version") == 1, "version");
    const auto& wolf = r[1]["wolf"];
    expect(r[1].boolean("ok") && wolf.string("name") == "Ash tallow" && wolf.number("age") == 7 && wolf.string("sex") == "female" &&
               wolf.string("family") == "fire" && wolf["appearance"].string("species") == "timber",
           "a good wolf, canonical: " + json::dump(r[1]));
    expect(r[2].boolean("ok") && r[2]["wolf"].string("family").empty(), "no family is fine");
    for (int i : {3, 4, 5, 6})
        expect(!r[i].boolean("ok") && !r[i].string("error").empty(), "refused: " + std::to_string(i) + " " + json::dump(r[i]));
    expect(!r[7].boolean("ok"), "male or female only");
    expect(r[8].boolean("ok") && r[8].string("sex") == "female", "a look");
    expect(r[9].boolean("ok") && r[9]["profile"].string("description") == "A grey wolf." && r[9]["profile"].string("motto") == "Onward",
           "a profile: " + json::dump(r[9]));
    expect(!r[10].boolean("ok"), "a bad profile field");
    expect(r[11].boolean("ok") && r[11]["build"]["grades"].string("strength") == "strong" &&
               r[11]["build"].string("specialty") == "tracker",
           "a build: " + json::dump(r[11]));
    expect(!r[12].boolean("ok"), "an unknown grade");
    expect(!r[13].boolean("ok"), "a tier needs a family");
    expect(!r[14].boolean("ok") && !r[15].boolean("ok"), "not JSON, an unknown check");
    expect(r[17].boolean("ok") && r[17]["appearance"].string("build") == "lean" && r[17]["appearance"]["fur"].string("eyes") == "hazel" &&
               r[17]["appearance"]["fur"]["coat"].items().size() == 3 && r[17]["appearance"]["fur"]["zones"]["legs"].items().size() == 3,
           "a painted look, kept whole: " + json::dump(r[17]));
    expect(!r[18].boolean("ok") && !r[19].boolean("ok"), "a look or a wolf with fur off the palette is refused");
    expect(r[20].boolean("ok") && r[20]["appearance"].string("build") == "large" && !r[21].boolean("ok"), "a size is a build; an unknown build is refused: " + json::dump(r[20]));
    // The creator's rules for central's GET /rules: the families, as a world's lobby sends them.
    const auto& families = r[16]["gifts"]["families"];
    expect(r[16].boolean("ok") && families.isArray() && families.size() == 8, "the rules: eight families " + json::dump(r[16]).substr(0, 200));
    bool fire = false;
    for (const auto& f : families.items())
        fire = fire || (f.string("id") == "fire" && f["gifted"].isObject() && f["quickened"].isObject());
    expect(fire, "a family with its gifted and quickened sides");
    // ...the strengths and the story starters, the name limit and the earned tiers' thresholds (the character editor).
    expect(r[16]["creation"]["attributes"].isArray() && r[16]["creation"]["attributes"].size() == 7, "the rules: seven attributes");
    expect(r[16]["ties"].isArray() && r[16]["ties"].size() > 0 && !r[16]["ties"].items()[0].string("line").empty(), "the rules: the ties");
    expect(r[16]["origins"].isArray() && r[16]["origins"].size() >= 17 && !r[16]["origins"].items()[0].string("name").empty(), "the rules: the origins");
    expect(r[16].number("nameMost") == 24, "the rules: the name limit");
    expect(r[16]["unlocks"]["quickened"].number("hours") > r[16]["unlocks"]["gifted"].number("hours") ||
               r[16]["unlocks"]["quickened"].number("level") > r[16]["unlocks"]["gifted"].number("level"),
           "the rules: the tiers' thresholds");
    expect(r[22].boolean("ok") && r[22]["wolf"].string("name").size() == 24, "a 24-character name is made: " + json::dump(r[22]));
    expect(!r[23].boolean("ok") && r[23].string("error").find("2\xe2\x80\x93" "24") != std::string::npos, "25 characters are refused: " + json::dump(r[23]));
    const auto& choices = r[24]["choices"];
    expect(r[24].boolean("ok") && choices["grades"].string("strength") == "strong" && choices["grades"].string("wisdom") == "weak" &&
               !choices["grades"].has("hearing") && choices.string("tie") == "river", "a wolf's choices, canonical: " + json::dump(r[24]));
    expect(r[25].boolean("ok") && r[25]["choices"].string("tie").empty(), "none is fine, with a family too");
    expect(!r[26].boolean("ok") && !r[27].boolean("ok"), "an unknown tie, and a specialty, are refused");
    expect(!r[28].boolean("ok"), "a build over the budget is refused: " + json::dump(r[28]));
}
} // namespace

int main(int argc, char** argv)
{
    try
    {
        theRules();
        if (argc > 1)
            theCommand(argv[1]);
        std::cout << "identity_tests: " << checks << " checks passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "identity_tests FAILED after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
