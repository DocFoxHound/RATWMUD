// ratw_identity: central's check of a wolf's identity (Docs/Design/77-central-accounts-and-hosted-worlds.md, 4.1).
// Central (Central/ratw_central) must accept exactly the wolves a world's creation accepts, so it asks this command,
// built from Core with the game's own rules (RatwIdentity.h, wire::readAppearance, practice::checkBuild,
// people::applyFields), instead of keeping a copy of them in Python.
//
// One JSON request per line on stdin, one JSON reply per line on stdout, until stdin closes (central keeps one running):
//   {"check": "wolf", "wolf": {"name", "age", "appearance", "family"?}}
//       -> {"ok": true, "wolf": {"name", "age", "sex", "appearance", "family"}}: the name as it is kept (trimmed, a
//          capital first), the appearance in the game's own form, the sex out of it, "" for no family.
//   {"check": "look", "appearance": {...}}             -> {"ok": true, "appearance": {...}, "sex": "female" | "male"}
//   {"check": "profile", "profile": {...}?, "fields": {...}}
//       -> {"ok": true, "profile": {...}}: the saved profile (or a new one) with the fields applied, as the game saves it
//   {"check": "build", "tier": "normal"?, "family": ""?, "build": {...}}
//       -> {"ok": true, "build": {"grades": {...}, "specialty": "..."}} (for a world's first arrival, doc 77, Q12 (a))
//   {"check": "choices", "family": ""?, "choices": {"grades"?: {...}, "tie"?: "..."}}
//       -> {"ok": true, "choices": {"grades": {...}, "tie": "..."}}: the wolf's own strengths and tie, kept with it on
//          central and sent at each world's first arrival (the user, 2026-11-14: set in the character editor)
//   {"check": "rules"}                                 -> {"ok": true, "gifts": {...}, "creation": {...}, "ties": [...],
//          "nameMost": 24, "unlocks": {...}}: what the creator shows of the identity's rules (the Gift families, the
//          strengths and the story starters, as a world's lobby sends them; the earned tiers' thresholds), for central's
//          GET /rules (doc 77, 3.1)
//   {"check": "version"}                               -> {"ok": true, "version": 1}
// A refusal is {"ok": false, "error": "..."}, with the words creation uses. A line that isn't JSON is refused the same
// way. Data/ comes from RATW_DATA_DIR, else the working directory or above it, else the source tree.
#include "RatwCreation.h"
#include "RatwGifts.h"
#include "RatwIdentity.h"
#include "RatwJsonDoc.h"
#include "RatwNewcomers.h"
#include "RatwOrigins.h"
#include "RatwPeople.h"
#include "RatwStanding.h"
#include "RatwWire.h"

#include <iostream>
#include <string>

using namespace ratw;
using json::Value;

namespace
{
constexpr int Version = 1;
constexpr std::size_t MaxLine = 64 * 1024;

Value refuse(const std::string& why)
{
    auto o = Value::object();
    o.add("ok", false);
    o.add("error", why);
    return o;
}

// Only these fields, so a request can't carry something central would store unchecked.
bool only(const Value& o, std::initializer_list<const char*> allowed)
{
    if (!o.isObject())
        return false;
    for (const auto& [key, v] : o.fields())
    {
        bool fine = false;
        for (const char* a : allowed)
            fine = fine || key == a;
        if (!fine)
            return false;
    }
    return true;
}

Value look(const Value& given, Appearance& a)
{
    if (!wire::readAppearance(given, a))
        return refuse("Choose a complete valid wolf appearance.");
    return Value();
}

Value check(const Value& request)
{
    const std::string what = request.string("check");
    if (what == "version")
    {
        auto o = Value::object();
        o.add("ok", true);
        o.add("version", Version);
        return o;
    }
    if (what == "rules")
    {
        auto o = Value::object();
        o.add("ok", true);
        o.add("gifts", gifts::creatorCatalog());
        o.add("creation", practice::creationCatalog());
        auto ties = Value::array();
        for (const auto& starter : newcomers::tieRules().starters)
        {
            auto t = Value::object();
            t.add("id", starter.id);
            t.add("line", starter.newcomer);
            ties.push(t);
        }
        o.add("ties", ties);
        o.add("origins", origins::catalogView());
        o.add("nameMost", identity::NewNameMost);
        // The earned tiers (doc 49): what a world's standing asks of an account before each opens there.
        const auto& t = standing::thresholds();
        auto gifted = Value::object();
        gifted.add("hours", t.giftedHours);
        gifted.add("level", t.giftedLevel);
        gifted.add("scenes", t.giftedScenes);
        auto quickened = Value::object();
        quickened.add("hours", t.quickenedHours);
        quickened.add("level", t.quickenedLevel);
        quickened.add("stars", t.quickenedStars);
        quickened.add("givers", t.quickenedGivers);
        quickened.add("stories", t.quickenedStories);
        auto unlocks = Value::object();
        unlocks.add("gifted", gifted);
        unlocks.add("quickened", quickened);
        o.add("unlocks", unlocks);
        return o;
    }
    if (what == "choices")
    {
        // A wolf's own strengths and tie (no specialty: it did nothing, the user 2026-11-14), checked as a world's
        // arrival checks them: the grades within the budget of a Normal or a Gifted wolf, the tie one of the starters.
        const auto& given = request["choices"];
        if (!only(given, {"grades", "tie", "origin", "skipTutorial", "warden"}))
            return refuse("A wolf's choices are its strengths, opening questline, and tie, and nothing else.");
        std::string family;
        if (!identity::family(request.find("family"), family))
            return refuse("Choose one of the eight Gift families, or none.");
        auto build = Value::object();
        if (const auto* grades = given.find("grades"))
            build.add("grades", *grades);
        practice::Build checked;
        std::string why;
        if (!practice::checkBuild(build, family.empty() ? "normal" : "gifted", checked, why))
            return refuse(why);
        const auto* tieValue = given.find("tie");
        if (tieValue && !tieValue->isString())
            return refuse("Choose one of the story starters for your tie.");
        const std::string tie = tieValue ? tieValue->asString() : std::string();
        if (!tie.empty() && !newcomers::starter(tie))
            return refuse("Choose one of the story starters for your tie.");
        const auto* originValue = given.find("origin");
        if (originValue && !originValue->isString())
            return refuse("Choose one of the opening questlines.");
        const std::string origin = originValue ? originValue->asString() : std::string();
        if (!origin.empty() && !origins::find(origin))
            return refuse("Choose one of the opening questlines.");
        const auto* skipValue = given.find("skipTutorial");
        if (skipValue && !skipValue->isBool())
            return refuse("Invalid tutorial skip option.");
        const auto* wardenValue = given.find("warden");
        if (wardenValue && !wardenValue->isBool())
            return refuse("Invalid Warden allegiance option.");
        auto grades = Value::object();
        for (const auto& [attribute, grade] : checked.grades)
            grades.add(attribute, grade);
        auto out = Value::object();
        out.add("grades", grades);
        out.add("tie", tie);
        if (!origin.empty())
            out.add("origin", origin);
        if (skipValue && skipValue->asBool())
            out.add("skipTutorial", true);
        if (wardenValue && wardenValue->asBool())
            out.add("warden", true);
        auto o = Value::object();
        o.add("ok", true);
        o.add("choices", out);
        return o;
    }
    if (what == "wolf")
    {
        const auto& w = request["wolf"];
        if (!only(w, {"name", "age", "appearance", "family"}))
            return refuse("A wolf is a name, an age, an appearance and a Gift family, and nothing else.");
        const auto* rawName = w.find("name");
        const std::string name = rawName && rawName->isString() ? identity::newName(rawName->asString()) : std::string();
        const double age = identity::age(w);
        Appearance a;
        if (name.empty() || age < 0 || !wire::readAppearance(w["appearance"], a))
            return refuse("Choose a 2\xe2\x80\x93" "24 character name, a whole age from 6\xe2\x80\x93" "99, and a complete valid wolf appearance.");
        std::string family;
        if (!identity::family(w.find("family"), family))
            return refuse("Choose one of the eight Gift families, or none.");
        auto out = Value::object();
        out.add("name", name);
        out.add("age", age);
        out.add("sex", a.sex);
        out.add("appearance", wire::appearance(a));
        out.add("family", family);
        auto o = Value::object();
        o.add("ok", true);
        o.add("wolf", out);
        return o;
    }
    if (what == "look")
    {
        Appearance a;
        if (auto no = look(request["appearance"], a); !no.isNull())
            return no;
        auto o = Value::object();
        o.add("ok", true);
        o.add("appearance", wire::appearance(a));
        o.add("sex", a.sex);
        return o;
    }
    if (what == "profile")
    {
        const auto* saved = request.find("profile");
        if (saved && !saved->isObject() && !saved->isNull())
            return refuse("A saved profile is an object.");
        people::Profile p = saved && saved->isObject() ? people::load(*saved) : people::Profile{};
        std::string why;
        if (!people::applyFields(p, request["fields"], why))
            return refuse(why);
        auto o = Value::object();
        o.add("ok", true);
        o.add("profile", people::save(p));
        return o;
    }
    if (what == "build")
    {
        std::string tier = request.string("tier", "normal"), family = request.string("family");
        auto gift = Value::object();
        gift.add("tier", tier);
        gift.add("family", family);
        std::string t, f;
        if (!identity::gift(&gift, t, f))
            return refuse("Choose Normal, or Gifted or Quickened with one of the eight Gift families.");
        practice::Build build;
        std::string why;
        if (!practice::checkBuild(request["build"], tier, build, why))
            return refuse(why);
        auto grades = Value::object();
        for (const auto& [attribute, grade] : build.grades)
            grades.add(attribute, grade);
        auto b = Value::object();
        b.add("grades", grades);
        b.add("specialty", build.specialty);
        auto o = Value::object();
        o.add("ok", true);
        o.add("build", b);
        return o;
    }
    return refuse("Unknown check: use wolf, look, profile, build, choices, rules or version.");
}
} // namespace

int main(int argc, char** argv)
{
    if (argc > 1)
    {
        std::cerr << "usage: ratw_identity < requests (one JSON request per line; see Server/ratw_identity.cpp)\n";
        return 2;
    }
    std::ios::sync_with_stdio(false);
    std::string line;
    while (std::getline(std::cin, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;
        Value request, reply;
        std::string error;
        if (line.size() > MaxLine)
            reply = refuse("The request is too long.");
        else if (!json::parse(line, request, error) || !request.isObject())
            reply = refuse("The request is not a JSON object.");
        else
            reply = check(request);
        std::cout << json::dump(reply) << '\n' << std::flush;
    }
    return 0;
}
