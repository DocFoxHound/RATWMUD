#include "RatwWire.h"
#include "RatwItems.h"
#include "RatwCalendar.h"
#include "RatwGifts.h"
#include "RatwStep.h"

#include <algorithm>
#include <initializer_list>
#include <cmath>
#include <set>
#include <tuple>

namespace ratw::wire
{
double strictNumber(const Value& o, const std::string& key, double fallback)
{
    const auto* v = o.find(key);
    return v && v->isNumber() && std::isfinite(v->asNumber()) ? v->asNumber() : fallback;
}

double number(const Value& o, const std::string& key, double fallback) { return strictNumber(o, key, fallback); }

Value appearance(const Appearance& a)
{
    auto o = Value::object();
    o.add("species", a.species);
    o.add("sex", a.sex);
    o.add("stature", a.stature);
    o.add("pattern", a.pattern);
    o.add("baseColor", a.baseColor);
    o.add("gradientColor", a.gradientColor);
    o.add("markingColor", a.markingColor);
    o.add("gradientAmount", a.gradientAmount);
    o.add("patternAmount", a.patternAmount);
    // Phase 9's choices, only when made (an older appearance keeps its nine fields).
    for (const auto& [key, value] : {std::pair<const char*, const std::string*>{"coat", &a.coat}, {"gradientTint", &a.gradientTint},
                                     {"markingTint", &a.markingTint}, {"eyes", &a.eyes}, {"build", &a.build}})
        if (!value->empty())
            o.add(key, *value);
    if (!a.markings.empty())
    {
        auto list = Value::array();
        for (const auto& m : a.markings)
        {
            auto j = Value::object();
            j.add("mask", m.mask);
            j.add("color", m.color);
            j.add("opacity", m.opacity);
            list.push(j);
        }
        o.add("markings", list);
    }
    // The layered doll look (doc 81), only when chosen: 5 (or legacy 3) coat fur ids, eyes, optional claws,
    // optional per-layer overrides, and optional legacy zones.
    if (a.fur.chosen())
    {
        const auto three = [](const FurCoat& coat) {
            auto list = Value::array();
            list.push(coat.dark);
            list.push(coat.mid);
            list.push(coat.light);
            return list;
        };
        auto fur = Value::object();
        if (a.fur.shades.size() == 5)
        {
            auto list = Value::array();
            for (const auto& s : a.fur.shades)
                list.push(s);
            fur.add("coat", list);
        }
        else
            fur.add("coat", three(a.fur.coat));
        fur.add("eyes", a.fur.eyes);
        if (!a.fur.claws.empty())
            fur.add("claws", a.fur.claws);
        if (!a.fur.zones.empty())
        {
            auto zones = Value::object();
            for (const auto& [zone, coat] : a.fur.zones)
                zones.add(zone, three(coat));
            fur.add("zones", zones);
        }
        if (!a.fur.layers.empty())
        {
            auto layers = Value::object();
            for (const auto& [layer, colour] : a.fur.layers)
                layers.add(layer, colour);
            fur.add("layers", layers);
        }
        o.add("fur", fur);
    }
    return o;
}

namespace
{
// Three palette ids, as they are kept for legacy coats/zones: ["dark", "mid", "light"].
bool readFurCoat(const Value& list, FurCoat& out)
{
    if (!list.isArray() || list.items().size() != 3)
        return false;
    for (const auto& id : list.items())
        if (!id.isString() || id.asString().empty() || id.asString().size() > 16)
            return false;
    out = {list.items()[0].asString(), list.items()[1].asString(), list.items()[2].asString()};
    return true;
}

bool readFur(const Value& o, Fur& out)
{
    if (!o.isObject() || o.size() < 2 || o.size() > 5)
        return false;
    for (const auto& [key, _] : o.fields())
        if (key != "coat" && key != "eyes" && key != "claws" && key != "zones" && key != "layers")
            return false;
    const auto* eyes = o.find("eyes");
    const auto* coat = o.find("coat");
    if (!eyes || !eyes->isString() || eyes->asString().size() > 16 || !coat || !coat->isArray())
        return false;
    if (coat->items().size() == 3)
    {
        if (!readFurCoat(*coat, out.coat))
            return false;
    }
    else if (coat->items().size() == 5)
    {
        out.shades.clear();
        for (const auto& id : coat->items())
        {
            if (!id.isString() || id.asString().empty() || id.asString().size() > 16)
                return false;
            out.shades.push_back(id.asString());
        }
        out.coat = {out.shades[0], out.shades[2], out.shades[4]};
    }
    else
        return false;
    out.eyes = eyes->asString();
    if (const auto* claws = o.find("claws"))
    {
        if (!claws->isString() || claws->asString().empty() || claws->asString().size() > 16)
            return false;
        out.claws = claws->asString();
    }
    if (const auto* zones = o.find("zones"))
    {
        if (!zones->isObject() || zones->size() == 0 || zones->size() > 16)
            return false;                           // (No empty "zones": one look has one form.)
        for (const auto& [zone, zcoat] : zones->fields())
            if (zone.empty() || zone.size() > 16 || out.zones.count(zone) || !readFurCoat(zcoat, out.zones[zone]))
                return false;
    }
    if (const auto* layers = o.find("layers"))
    {
        if (!layers->isObject() || layers->size() == 0 || layers->size() > 46)
            return false;                           // (No empty "layers": one look has one form.)
        for (const auto& [layer, col] : layers->fields())
            if (layer.empty() || layer.size() > 16 || out.layers.count(layer) || !col.isString() || col.asString().empty() || col.asString().size() > 16)
                return false;
            else
                out.layers[layer] = col.asString();
    }
    return true;
}
} // namespace

bool readAppearance(const Value& o, Appearance& out)
{
    // The nine fields every appearance has, phase 9's optional ones and the painted look (doc 81); nothing else.
    static const std::set<std::string> optional{"coat", "gradientTint", "markingTint", "eyes", "build", "markings", "fur"};
    if (!o.isObject() || o.size() < 9 || o.size() > 9 + optional.size())
        return false;
    for (const auto& [key, value] : o.fields())
        if (optional.count(key) == 0 && key != "species" && key != "sex" && key != "stature" && key != "pattern" && key != "baseColor" &&
            key != "gradientColor" && key != "markingColor" && key != "gradientAmount" && key != "patternAmount")
            return false;
    Appearance a;
    for (const auto& [key, into] : {std::pair<const char*, std::string*>{"coat", &a.coat}, {"gradientTint", &a.gradientTint},
                                    {"markingTint", &a.markingTint}, {"eyes", &a.eyes}, {"build", &a.build}})
        if (const auto* v = o.find(key))
        {
            if (!v->isString() || v->asString().size() > 16)
                return false;
            *into = v->asString();
        }
    if (const auto* list = o.find("markings"))
    {
        if (!list->isArray() || list->items().size() > MaxMarkings)
            return false;
        for (const auto& m : list->items())
        {
            if (!m.isObject() || m.size() != 3 || !m["mask"].isString() || !m["color"].isString())
                return false;
            Marking mark{m.string("mask"), m.string("color"), strictNumber(m, "opacity", -1)};
            a.markings.push_back(mark);
        }
    }
    if (const auto* fur = o.find("fur"); fur && !readFur(*fur, a.fur))
        return false;
    const auto id = [&](const char* key, std::string& into) {
        const auto* v = o.find(key);
        if (!v || !v->isString() || v->asString().empty() || v->asString().size() > 16)
            return false;
        for (char c : v->asString())
            if (c < 'a' || c > 'z')
                return false;
        into = v->asString();
        return true;
    };
    if (!id("species", a.species) || !id("sex", a.sex) || !id("stature", a.stature) || !id("pattern", a.pattern))
        return false;
    const auto color = [&](const char* key, int& into) {
        const double n = strictNumber(o, key, -1);
        if (n < 0 || n >= CoatColorCount || n != std::floor(n))
            return false;
        into = int(n);
        return true;
    };
    if (!color("baseColor", a.baseColor) || !color("gradientColor", a.gradientColor) || !color("markingColor", a.markingColor))
        return false;
    a.gradientAmount = strictNumber(o, "gradientAmount", -1);
    a.patternAmount = strictNumber(o, "patternAmount", -1);
    if (!validAppearance(a))
        return false;
    out = a;
    return true;
}

Appearance readAppearance(const Value& o)
{
    Appearance a;
    if (!readAppearance(o, a))
        a.species.clear();
    return a;
}

Value entity(const Entity& e, double time)
{
    auto o = Value::object();
    o.add("id", e.id);
    o.add("name", e.name);
    o.add("cell", e.cellId);
    if (e.dead)
        o.add("dead", true);
    o.add("x", e.position.x);
    o.add("y", e.position.y);
    o.add("facing", e.facing);
    if (e.visionConeRange > 0.0 && e.visionConeAngle > 0.0)
    {
        o.add("visionConeRange", e.visionConeRange);
        o.add("visionConeAngle", e.visionConeAngle);
    }
    o.add("turning", e.turning);
    o.add("moving", std::abs(e.velocity.x) + std::abs(e.velocity.y) > .001 || std::abs(e.input.x) + std::abs(e.input.y) > .001 ||
                        !e.path.empty());
    o.add("postureRemaining", e.postureRemaining);
    o.add("postureTarget", e.postureTarget);
    o.add("npc", e.npc);
    o.add("appearance", appearance(e.appearance));
    o.add("lifeStage", lifeStageName(lifeStage(e.age)));
    o.add("shoulderHeightCm", shoulderHeightCm(e.appearance, e.age));
    o.add("color", e.speakingColor);
    o.add("posture", e.posture);
    o.add("state", e.state);
    o.add("description", e.description);
    o.add("activity", e.activity);
    o.add("typing", e.typing);
    o.add("speaking", e.speakingUntil > time);
    o.add("speakingRemaining", std::max(0.0, e.speakingUntil - time));
    o.add("transitioned", e.transitioned);
    return o;
}

Value persistEntity(const Entity& e, double time)
{
    auto o = entity(e, time);
    o.add("age", e.age);
    o.add("strength", e.strength);
    o.add("wisdom", e.wisdom);
    o.add("lastBirthdayDay", e.lastBirthdayDay);
    o.add("ageNoticePending", e.ageNoticePending);
    o.add("hearing", e.hearing);
    o.add("vision", e.vision);
    o.add("earHealth", e.earHealth);
    o.add("eyeHealth", e.eyeHealth);
    o.add("sneakSkill", e.sneakSkill);
    o.add("hearingSkill", e.hearingSkill);
    o.add("smell", e.smell);
    o.add("noseHealth", e.noseHealth);
    o.add("scentSkill", e.scentSkill);
    o.add("dexterity", e.dexterity);
    o.add("stamina", e.stamina);
    o.add("pace", e.pace);
    o.add("exhausted", e.exhausted);
    if (e.hurt > 0)
        o.add("hurt", e.hurt);
    if (e.downedLeft > 0)
        o.add("downedLeft", e.downedLeft);
    if (e.recoveryUsed >= 0)
        o.add("recoveryUsed", e.recoveryUsed);
    if (e.downsSinceRest > 0)
        o.add("downsSinceRest", double(e.downsSinceRest));
    if (e.restRun > 0)
        o.add("restRun", e.restRun);
    if (e.bedRun > 0)
        o.add("bedRun", e.bedRun);
    if (e.fullRestDay >= 0)
        o.add("fullRestDay", e.fullRestDay);
    if (e.awaySince >= 0)
    {
        o.add("awaySince", e.awaySince);
        o.add("awayInBed", e.awayInBed);
    }
    if (!e.mouth.empty())
        o.add("mouth", e.mouth);
    if (!e.swordKind.empty())
        o.add("swordKind", e.swordKind);
    if (e.scentMaskedUntil > 0)
        o.add("scentMaskedUntil", e.scentMaskedUntil);
    if (e.noPvp)
        o.add("noPvp", true);
    if (e.noHuntPartners)
        o.add("noHuntPartners", true);              // (Doc 53: missing means on.)
    if (e.noWorkPartners)
        o.add("noWorkPartners", true);
    if (!e.wear.empty())
    {
        auto wear = Value::object();
        for (const auto& [item, used] : e.wear)
            wear.add(item, used);
        o.add("wear", wear);
    }
    if (!e.worn.empty())
    {
        auto worn = Value::object();
        for (const auto& [slot, item] : e.worn)
            worn.add(slot, item);
        o.add("worn", worn);
    }
    if (!e.injuries.empty())
    {
        // Acute and lasting injuries (doc 38).
        auto injuries = Value::array();
        for (const auto& i : e.injuries)
        {
            auto j = Value::object();
            j.add("id", i.id);
            j.add("kind", i.kind);
            j.add("type", i.type);
            if (!i.side.empty())
                j.add("side", i.side);
            j.add("cause", i.cause);
            if (!i.from.empty())
                j.add("from", i.from);
            j.add("severity", i.severity);
            if (i.kind == "acute")
            {
                j.add("restLeft", i.restLeft);
                j.add("restFull", i.restFull);
            }
            j.add("gotDay", i.gotDay);
            if (i.cleaned)
                j.add("cleaned", true);             // (Licked clean: doc 55.)
            injuries.push(j);
        }
        o.add("injuries", injuries);
    }
    if (!e.jewellery.empty())
    {
        auto jewellery = Value::array();
        for (const auto& [spot, item] : e.jewellery)
        {
            auto piece = Value::array();
            piece.push(spot);
            piece.push(item);
            jewellery.push(piece);
        }
        o.add("jewellery", jewellery);
    }
    if (!e.gift.empty())
    {
        o.add("gift", e.gift);
        o.add("quickened", e.quickened);
        o.add("mana", e.mana);
    }
    if (e.wardenOrder)
        o.add("wardenOrder", true);
    if (!e.origin.empty())
        o.add("origin", e.origin);
    if (!e.background.empty())
        o.add("background", e.background);
    if (e.skipTutorial)
        o.add("skipTutorial", true);
    if (e.originStarted)
        o.add("originStarted", true);
    if (!e.factionAffiliation.empty())
        o.add("factionAffiliation", e.factionAffiliation);
    if (!e.factionStanding.empty())
    {
        auto fs = Value::object();
        for (const auto& [fid, val] : e.factionStanding)
            fs.add(fid, val);
        o.add("factionStanding", std::move(fs));
    }
    if (e.wardenAttention > 0)
        o.add("wardenAttention", e.wardenAttention);    // Quickened magic others saw (doc 43).
    if (!e.witnessed.empty())
    {
        auto w = Value::object();                      // Keeping the secret (doc 53, 4): IDs and days only.
        for (const auto& [wolf, day] : e.witnessed)
            w.add(wolf, day);
        o.add("witnessed", w);
    }
    if (!e.toldWardens.empty())
    {
        auto t = Value::array();
        for (const auto& wolf : e.toldWardens)
            t.push(wolf);
        o.add("toldWardens", t);
    }
    if (e.vouchedDay > -1e8)
        o.add("vouchedDay", e.vouchedDay);
    if (!e.vouchedFor.empty())
        o.add("vouchedFor", e.vouchedFor);
    if (e.wardenStanding != 0)
        o.add("wardenStanding", e.wardenStanding);
    if (!e.postTown.empty())
        o.add("postTown", e.postTown);              // (Where its letters wait: doc 55.)
    if (e.leftAt > 0)
        o.add("leftAt", e.leftAt);                 // (When its player last left: doc 56, 10.)
    if (!e.lore.empty())
    {
        auto lore = Value::array();                // The journal (doc 54, 7).
        for (const auto& id : e.lore)
            lore.push(id);
        o.add("lore", lore);
    }
    if (!e.titles.empty())
    {
        auto titles = Value::array();              // Titles stories named it by (doc 86, C4).
        for (const auto& t : e.titles)
        {
            auto j = Value::object();
            j.add("title", t.title);
            j.add("known", t.known);
            j.add("by", t.by);
            j.add("run", t.run);
            j.add("since", t.since);
            j.add("until", t.until);
            titles.push(j);
        }
        o.add("titles", titles);
    }
    if (e.titlesHidden)
        o.add("titlesHidden", true);
    if (!e.bestiary.empty())
    {
        auto b = Value::object();
        for (const auto& [species, seen] : e.bestiary)
        {
            auto s = Value::array();
            s.push(seen.first);
            s.push(seen.second);
            b.add(species, s);
        }
        o.add("bestiary", b);
    }
    if (!e.herbarium.empty())
    {
        auto h = Value::object();
        for (const auto& [item, found] : e.herbarium)
        {
            auto f = Value::array();
            f.push(found.first);
            f.push(found.second);
            h.add(item, f);
        }
        o.add("herbarium", h);
    }
    if (!e.places.empty())
    {
        auto p = Value::array();
        for (const auto& cell : e.places)
            p.push(cell);
        o.add("places", p);
    }
    if (!e.discoveredLandmarks.empty())
    {
        auto dl = Value::array();
        for (const auto& lm : e.discoveredLandmarks)
            dl.push(lm);
        o.add("discoveredLandmarks", dl);
    }
    if (!e.gameSkills.empty())
    {
        auto skills = Value::object();             // Tavern games (doc 54, 5).
        for (const auto& [game, skill] : e.gameSkills)
            skills.add(game, skill);
        o.add("gameSkills", skills);
    }
    if (e.groomedUntil > 0)
    {
        o.add("groomedUntil", e.groomedUntil);     // Grooming (doc 55, 7).
        o.add("groomScentUntil", e.groomScentUntil);
        o.add("groomHalf", e.groomHalf);
        o.add("groomedBy", e.groomedBy);
    }
    if (e.groomedOtherDay > -1e8)
        o.add("groomedOtherDay", e.groomedOtherDay);
    if (e.fedUntil > 0)
        o.add("fedUntil", e.fedUntil), o.add("ateAt", e.ateAt);   // (Meals: doc 55, 6.)
    if (e.awayAtInn)
        o.add("awayAtInn", true);                   // (Away at an inn: doc 54, 1.)
    if (e.groomedSelfDay > -1e8)
        o.add("groomedSelfDay", e.groomedSelfDay);
    if (!e.scents.empty())
    {
        auto list = Value::array();                // Whose scent its goods carry (doc 55): ids and days.
        for (const auto& r : e.scents)
        {
            auto s = Value::object();
            s.add("item", r.item);
            if (!r.maker.empty())
                s.add("maker", r.maker), s.add("madeDay", r.madeDay);
            if (!r.giver.empty())
                s.add("giver", r.giver), s.add("givenDay", r.givenDay);
            s.add("count", r.count);
            list.push(s);
        }
        o.add("scents", list);
    }
    if (e.fightingSkill != 50)
        o.add("fightingSkill", e.fightingSkill);
    if (e.dungeonMaster)
        o.add("dungeonMaster", true);
    if (!e.hostNotes.empty())
    {
        auto notes = Value::array();
        for (const auto& n : e.hostNotes)
            notes.push(n);
        o.add("hostNotes", notes);
    }
    // Practice (doc 49): grades, specialty, trade skills, stamina the attribute, migrations had, and the day's practice.
    if (!e.grades.empty())
    {
        auto grades = Value::object();
        for (const auto& [attribute, grade] : e.grades)
            grades.add(attribute, grade);
        o.add("grades", grades);
    }
    if (!e.specialty.empty())
        o.add("specialty", e.specialty);
    if (!e.skills.empty())
    {
        auto skills = Value::object();
        for (const auto& [skill, value] : e.skills)
            skills.add(skill, value);
        o.add("skills", skills);
    }
    if (e.endurance != 50)
        o.add("endurance", e.endurance);
    if (e.progressVersion > 0)
        o.add("progressVersion", double(e.progressVersion));
    if (!e.practice->days.empty() || e.practice->rested > 0 || e.practice->lastGainAt >= 0)
    {
        auto practice = Value::object();
        auto days = Value::object();
        for (const auto& [skill, day] : e.practice->days)
        {
            auto row = Value::array();
            row.push(day.start);
            row.push(day.gained);
            days.add(skill, row);
        }
        practice.add("days", days);
        if (e.practice->rested > 0)
            practice.add("rested", e.practice->rested);
        if (e.practice->lastGainAt >= 0)
            practice.add("lastGainAt", e.practice->lastGainAt);
        o.add("practice", practice);
    }
    return o;
}

Entity readEntity(const Value& o)
{
    Entity e;
    e.id = o.string("id");
    e.name = o.string("name");
    e.cellId = o.string("cell");
    e.position = {number(o, "x"), number(o, "y")};
    e.facing = number(o, "facing");
    e.npc = o.boolean("npc");
    // Legacy records omit appearance; malformed provided objects must not become the valid default.
    if (o.has("appearance"))
        e.appearance = readAppearance(o["appearance"]);
    e.speakingColor = int(std::clamp(number(o, "color"), 0.0, 31.0));
    e.posture = o.string("posture", "standing");
    e.state = o.string("state");
    e.description = o.string("description");
    e.activity = o.string("activity");
    e.hearing = number(o, "hearing", 1);
    e.vision = number(o, "vision", 1);
    e.earHealth = number(o, "earHealth", 1);
    e.eyeHealth = number(o, "eyeHealth", 1);
    const auto marked = [&](const char* key, double absent) { return number(o, key, o.has(key) ? -1.0 : absent); };
    e.sneakSkill = marked("sneakSkill", 0);
    e.hearingSkill = marked("hearingSkill", 0);
    e.smell = marked("smell", 1);
    e.noseHealth = marked("noseHealth", 1);
    e.scentSkill = marked("scentSkill", 0);
    e.dexterity = strictNumber(o, "dexterity", o.has("dexterity") ? -1.0 : 50.0);
    const auto aging = [&](const char* key, double absent) { return strictNumber(o, key, o.has(key) ? -2.0 : absent); };
    const double age = aging("age", 18), notices = aging("ageNoticePending", 0);
    e.age = age >= 0 && age <= 10000 && age == std::floor(age) ? int(age) : -1;
    e.ageNoticePending = notices >= 0 && notices <= 10000 && notices == std::floor(notices) ? int(notices) : -1;
    e.strength = aging("strength", 50);
    e.wisdom = aging("wisdom", 30);
    e.lastBirthdayDay = aging("lastBirthdayDay", -1);
    e.stamina = strictNumber(o, "stamina", o.has("stamina") ? -1.0 : 100.0);
    const double pace = strictNumber(o, "pace", o.has("pace") ? -1.0 : 0.0);
    e.pace = pace >= 0 && pace <= 10 && pace == std::floor(pace) ? int(pace) : -1;
    e.exhausted = o.boolean("exhausted");
    e.dead = o.boolean("dead");
    if (o.has("exhausted") && !o["exhausted"].isBool())
        e.stamina = -1;                            // Malformed fatigue state rejects the complete save.
    if (const double hurt = strictNumber(o, "hurt", o.has("hurt") ? -1.0 : 0.0); hurt >= 0 && hurt <= 100)
        e.hurt = hurt;
    else
        e.stamina = -1;                            // So does a malformed injury.
    if (const double left = strictNumber(o, "downedLeft", o.has("downedLeft") ? -1.0 : 0.0); left >= 0 && left <= 86400)
        e.downedLeft = left;
    else
        e.stamina = -1;
    e.recoveryUsed = strictNumber(o, "recoveryUsed", -1.0);
    e.downsSinceRest = std::clamp(int(strictNumber(o, "downsSinceRest", 0.0)), 0, 99);
    e.restRun = std::clamp(strictNumber(o, "restRun", 0.0), 0.0, 1e6);
    e.bedRun = std::clamp(strictNumber(o, "bedRun", 0.0), 0.0, 1e6);
    e.fullRestDay = strictNumber(o, "fullRestDay", -1.0);
    e.awaySince = strictNumber(o, "awaySince", -1.0);
    e.awayInBed = o.boolean("awayInBed");
    e.mouth = o.string("mouth");
    // What is worn (doc 35): only what fits where it is said to be; whether the purse still has it is checked on joining.
    for (const auto& [slot, item] : o.object("worn").fields())
        if (const auto* piece = items::wearable(item.asString({})); piece && items::wearSlot(slot))
        {
            const auto fits = items::slotsFor(*piece);
            if (std::find(fits.begin(), fits.end(), slot) != fits.end())
                e.worn[slot] = item.asString({});       // (As saved: a masterwork keeps its maker's mark.)
        }
    for (const auto& piece : o.array("jewellery"))
        if (piece.isArray() && piece.items().size() == 2 && e.jewellery.size() < items::MaxJewellery)
            if (const auto* item = items::wearable(piece.items()[1].asString({})); item && items::spotAllowed(*item, piece.items()[0].asString({})))
                e.jewellery.emplace_back(piece.items()[0].asString({}), piece.items()[1].asString({}));
    if (!e.mouth.empty() && e.mouth != "sword")
        e.mouth.clear();
    // The sword's kind, if it is one; the wear on gear, for goods that exist, within bounds.
    if (const auto kind = o.string("swordKind"); e.mouth == "sword" && items::blade(kind))
        e.swordKind = kind;
    e.scentMaskedUntil = std::max(0.0, strictNumber(o, "scentMaskedUntil", 0.0));
    e.noPvp = !e.npc && o.boolean("noPvp");
    e.noHuntPartners = !e.npc && o.boolean("noHuntPartners");
    e.noWorkPartners = !e.npc && o.boolean("noWorkPartners");
    for (const auto& [item, used] : o.object("wear").fields())
        if (items::good(item) && used.asNumber(-1) >= 0 && used.asNumber(-1) <= 100000 && e.wear.size() < 64)
            e.wear[item] = used.asNumber(0);
    // Injuries (doc 38): only known kinds, within bounds; anything else is dropped rather than refusing the save.
    for (const auto& j : o.array("injuries"))
    {
        if (!j.isObject() || e.injuries.size() >= injury::MostKept)
            continue;
        Injury i;
        i.id = json::utf8Prefix(j.string("id"), 96);
        i.type = j.string("type");
        i.kind = injury::lasting(i.type) ? "lasting" : "acute";
        i.side = j.string("side") == "left" || j.string("side") == "right" ? j.string("side") : "";
        i.cause = json::utf8Prefix(j.string("cause"), 16);
        i.from = json::utf8Prefix(j.string("from"), 80);
        i.severity = std::clamp(int(strictNumber(j, "severity", 1)), 1, 3);
        i.restFull = std::clamp(strictNumber(j, "restFull", 0), 0.0, 24.0 * 60);
        i.restLeft = std::clamp(strictNumber(j, "restLeft", 0), 0.0, i.restFull);
        i.gotDay = std::max(0.0, strictNumber(j, "gotDay", 0));
        i.cleaned = j.boolean("cleaned");
        if (i.id.empty() || !injury::known(i.type) || j.string("kind") != i.kind || (i.kind == "acute" && i.restLeft <= 0))
            continue;
        e.injuries.push_back(std::move(i));
    }
    e.gift = o.string("gift");
    if (!e.gift.empty() && !gifts::known(e.gift))         // (A family in Data/Gifts: doc 43.)
        e.gift.clear();
    e.quickened = o.boolean("quickened");
    e.wardenOrder = o.boolean("wardenOrder");
    e.origin = o.string("origin");
    e.background = o.string("background");
    e.skipTutorial = o.boolean("skipTutorial");
    e.originStarted = o.boolean("originStarted");
    e.factionAffiliation = o.string("factionAffiliation");
    for (const auto& [fid, val] : o.object("factionStanding").fields())
        if (val.isNumber() && fid.size() <= 64 && e.factionStanding.size() < 64)
            e.factionStanding[fid] = std::clamp(val.asNumber(0), -100.0, 100.0);
    e.wardenAttention = std::clamp(strictNumber(o, "wardenAttention", 0.0), 0.0, 1e9);
    for (const auto& [wolf, day] : o.object("witnessed").fields())
        if (day.isNumber() && wolf.size() <= 128 && e.witnessed.size() < 500)
            e.witnessed[wolf] = day.asNumber(0);
    for (const auto& wolf : o.array("toldWardens"))
        if (wolf.isString() && e.toldWardens.size() < 500)
            e.toldWardens.insert(wolf.asString());
    e.vouchedDay = strictNumber(o, "vouchedDay", -1e9);
    e.vouchedFor = json::utf8Prefix(o.string("vouchedFor"), 128);
    e.wardenStanding = std::clamp(strictNumber(o, "wardenStanding", 0.0), -100.0, 100.0);
    e.postTown = json::utf8Prefix(o.string("postTown"), 128);
    e.leftAt = std::max(0.0, strictNumber(o, "leftAt", 0));
    for (const auto& id : o.array("lore"))
        if (id.isString() && e.lore.size() < 500)
            e.lore.push_back(json::utf8Prefix(id.asString(), 64));
    for (const auto& t : o.array("titles"))
        if (t.isObject() && !t.string("title").empty() && e.titles.size() < 8)
            e.titles.push_back({json::utf8Prefix(t.string("title"), 60), json::utf8Prefix(t.string("known", "realm"), 80),
                                json::utf8Prefix(t.string("by"), 80), json::utf8Prefix(t.string("run"), 80), t.number("since"), t.number("until", -1)});
    e.titlesHidden = !e.npc && o.boolean("titlesHidden");
    for (const auto& [species, seen] : o.object("bestiary").fields())
        if (seen.isArray() && seen.items().size() == 2 && e.bestiary.size() < 200)
            e.bestiary[json::utf8Prefix(species, 64)] = {seen.items()[0].asNumber(), int(seen.items()[1].asNumber())};
    for (const auto& [item, found] : o.object("herbarium").fields())
        if (found.isArray() && found.items().size() == 2 && e.herbarium.size() < 200)
            e.herbarium[json::utf8Prefix(item, 64)] = {found.items()[0].asNumber(), json::utf8Prefix(found.items()[1].asString(std::string()), 96)};
    for (const auto& cell : o.array("places"))
        if (cell.isString() && e.places.size() < 5000)
            e.places.insert(json::utf8Prefix(cell.asString(), 128));
    for (const auto& lm : o.array("discoveredLandmarks"))
        if (lm.isString() && e.discoveredLandmarks.size() < 5000)
            e.discoveredLandmarks.insert(json::utf8Prefix(lm.asString(), 128));
    for (const auto& [game, skill] : o.object("gameSkills").fields())
        if (skill.isNumber() && e.gameSkills.size() < 8 && game.size() <= 32)
            e.gameSkills[game] = std::clamp(skill.asNumber(), 0., 100.);
    e.groomedUntil = strictNumber(o, "groomedUntil", -1);
    e.groomScentUntil = strictNumber(o, "groomScentUntil", -1);
    e.groomHalf = o.boolean("groomHalf");
    e.groomedBy = json::utf8Prefix(o.string("groomedBy"), 128);
    e.groomedOtherDay = strictNumber(o, "groomedOtherDay", -1e9);
    e.groomedSelfDay = strictNumber(o, "groomedSelfDay", -1e9);
    e.fedUntil = strictNumber(o, "fedUntil", -1);
    e.awayAtInn = o.boolean("awayAtInn");
    e.ateAt = strictNumber(o, "ateAt", -1);
    for (const auto& s : o.array("scents"))
        if (s.isObject() && e.scents.size() < 60 && !s.string("item").empty() && s.number("count") > 0)
            e.scents.push_back({json::utf8Prefix(s.string("item"), 128), json::utf8Prefix(s.string("maker"), 128), json::utf8Prefix(s.string("giver"), 128),
                                std::clamp(int(s.number("count")), 1, 9999), s.number("madeDay", -1), s.number("givenDay", -1)});
    e.dungeonMaster = !e.npc && o.boolean("dungeonMaster");
    for (const auto& n : o.array("hostNotes"))
        if (n.isString() && !e.npc && e.hostNotes.size() < 6)
            e.hostNotes.push_back(json::utf8Prefix(n.asString(), 300));
    e.mana = std::clamp(strictNumber(o, "mana", 0.0), 0.0, 100.0);
    e.fightingSkill = std::clamp(strictNumber(o, "fightingSkill", 50.0), 0.0, 100.0);
    // Practice (doc 49): only known attributes and trade skills, within bounds; what doesn't fit is dropped rather than
    // refusing the save.
    for (const auto& [attribute, grade] : o.object("grades").fields())
        if (const auto* s = practice::skill(attribute); s && s->attribute && (grade.asString({}) == "weak" || grade.asString({}) == "strong"))
            e.grades[attribute] = grade.asString({});
    e.specialty = json::utf8Prefix(o.string("specialty"), 32);
    for (const auto& [skill, value] : o.object("skills").fields())
        if (const auto* s = practice::skill(skill); s && !s->attribute && s->field.empty() && value.isNumber())
            e.skills[skill] = std::clamp(value.asNumber(0), 0.0, 100.0);
    e.endurance = std::clamp(strictNumber(o, "endurance", 50.0), 0.0, 100.0);
    e.progressVersion = std::clamp(int(strictNumber(o, "progressVersion", 0.0)), 0, 1000);
    const auto& practised = o.object("practice");
    for (const auto& [skill, day] : practised.object("days").fields())
        if (practice::skill(skill) && day.isArray() && day.items().size() == 2 && day.items()[0].isNumber() && day.items()[1].isNumber())
            e.practice->days[skill] = {day.items()[0].asNumber(0), std::clamp(day.items()[1].asNumber(0), 0.0, 1e6)};
    e.practice->rested = std::clamp(strictNumber(practised, "rested", 0.0), 0.0, 1e6);
    e.practice->lastGainAt = strictNumber(practised, "lastGainAt", -1.0);
    e.postureTarget = o.string("postureTarget");
    e.postureRemaining = number(o, "postureRemaining");
    e.turnTarget = e.facing;                       // Input, paths and manual turn intents are never reloaded.
    return e;
}

void practiceView(Value& o, const Entity& e, double now)
{
    auto attributes = Value::array(), skills = Value::array();
    const auto& rules = practice::rules();
    for (const auto& s : practice::skills())
    {
        auto row = Value::object();
        row.add("id", s.id);
        row.add("name", s.name);
        const double value = World::practiceValue(e, s), cap = World::practiceCap(e, s);
        row.add("value", value);
        row.add("cap", cap);
        if (s.percent)
            row.add("percent", true);
        if (s.attribute)
        {
            row.add("short", s.shortName);
            const auto grade = e.grades.find(s.id);
            row.add("grade", grade == e.grades.end() ? std::string("plain") : grade->second);
            attributes.push(row);
            continue;
        }
        if (const auto* sp = practice::specialty(e.specialty); sp && sp->skill == s.id)
            row.add("specialty", true);
        // Easing off: today's gains have reached the soft limit (and the rolling day hasn't come round).
        if (const auto day = e.practice->days.find(s.id); day != e.practice->days.end() && now - day->second.start < rules.softDay &&
                                                          now >= day->second.start && day->second.gained >= s.softPerDay)
            row.add("easing", true);
        skills.push(row);
    }
    o.set("attributes", attributes);
    o.set("skills", skills);
    o.set("restedPractice", e.practice->rested);
}

void privatePace(Value& o, const Entity& e)
{
    o.set("age", e.age);
    o.set("strength", e.strength);
    o.set("wisdom", e.wisdom);
    o.set("effectiveDexterity", effectiveDexterity(e));
    o.set("dexterity", e.dexterity);
    o.set("stamina", e.stamina);
    o.set("pace", e.pace);
    o.set("effectivePace", effectivePace(e));
    o.set("paceName", paceName(effectivePace(e)));
    o.set("staminaRate", e.staminaRate);
    o.set("staminaRecovery", step::StaminaRecovery * (e.npc ? 1.0 : practice::staminaRecovery(e.endurance)));   // (A second: doc 49.)
    o.set("exhausted", e.exhausted);
    auto sprint = e;
    sprint.pace = 10;
    sprint.exhausted = false;
    sprint.posture = "standing";
    o.set("topSpeed", paceSpeed(sprint));
    o.set("currentSpeed", std::sqrt(e.velocity.x * e.velocity.x + e.velocity.y * e.velocity.y));
}

Value mapCell(const MapCell& m, bool includeGlyphs)
{
    auto o = Value::object();
    o.add("id", m.id);
    o.add("name", m.name);
    o.add("width", m.width);
    o.add("height", m.height);
    o.add("x", m.worldX);
    o.add("y", m.worldY);
    o.add("z", m.worldZ);
    o.add("knowledge", knowledgeName(m.knowledge));
    o.add("current", m.current);
    o.add("visible", m.visible);
    if (includeGlyphs)
        o.add("glyphs", std::string(m.rememberedGlyphs.begin(), m.rememberedGlyphs.end()));
    return o;
}

Value travel(const TravelState& t)
{
    auto o = Value::object();
    o.add("active", t.active);
    o.add("paused", t.paused);
    o.add("destination", t.destination);
    o.add("status", t.status);
    o.add("nextDoor", t.nextDoor);
    auto route = Value::array();
    for (const auto& id : t.route)
        route.push(id);
    o.add("route", route);
    if (t.toPoint)
    {
        // A spot on the map (World::travelToPoint): where it ends, and the way planned there, in world tiles.
        auto goal = Value::array();
        goal.push(t.goal.x);
        goal.push(t.goal.y);
        o.add("goal", goal);
        auto line = Value::array();
        for (const auto& p : t.line)
        {
            line.push(std::round(p.x * 10) / 10);
            line.push(std::round(p.y * 10) / 10);
        }
        o.add("line", line);
    }
    return o;
}

Value wind(const Wind& w)
{
    auto o = Value::object();
    o.add("direction", w.direction);
    o.add("strength", w.strength);
    o.add("variable", w.variable);
    return o;
}

Wind readWind(const Value& o)
{
    Wind w;
    w.direction = number(o, "direction");
    w.strength = number(o, "strength", -1);
    w.variable = o.boolean("variable");
    if (!o.isObject() || !o["direction"].isNumber() || !o["variable"].isBool())
        w.strength = -1;                           // Core restore rejects the entire invalid record.
    return w;
}

Value environment(const Environment& e)
{
    auto o = Value::object(), date = Value::object();
    date.add("absoluteDays", e.date.absoluteDays);
    date.add("year", e.date.year);
    date.add("dayOfYear", e.date.dayOfYear);
    date.add("dayOfSeason", e.date.dayOfSeason);
    date.add("season", calendar::seasonName(e.date.season));
    date.add("weekday", calendar::weekdayName(calendar::weekdayOf(e.date.absoluteDays)));
    date.add("moonName", e.date.moonName);
    date.add("moonPhase", e.date.moonPhase);
    date.add("moonIllumination", e.date.moonIllumination);
    o.add("calendar", date);
    o.add("hour", e.hour);
    o.add("phase", e.phase);
    o.add("daylight", e.daylight);
    o.add("illumination", e.illumination);
    o.add("sight", e.sight);
    o.add("hearing", e.hearing);
    o.add("scent", e.scent);
    o.add("movement", e.movement);
    o.add("artificialLight", e.artificialLight);
    o.add("daylightAccess", e.daylightAccess);
    o.add("glowStrength", e.glowStrength);
    o.add("lightingTone", e.lightingTone);
    o.add("lightSource", e.lightSource);
    return o;
}

Value lighting(const Lighting& l)
{
    auto o = Value::object();
    o.add("artificial", l.artificial);
    o.add("daylightAccess", l.daylightAccess);
    o.add("tone", l.tone);
    return o;
}

Lighting readLighting(const Value& o)
{
    Lighting l;
    l.artificial = strictNumber(o, "artificial", -1);
    l.daylightAccess = strictNumber(o, "daylightAccess", -1);
    l.tone = o.string("tone");
    if (!o.isObject() || o.size() != 3)
        l.artificial = -1;
    return l;                                      // Core validation rejects the entire record if malformed.
}

std::string environmentDescription(const Cell& cell, const Environment& e)
{
    const std::string time = e.phase;
    if (!cell.outdoors)
    {
        const char* light = e.lightSource == "dark" ? "The room is unlit and dark; ears and nose remain useful."
                            : e.illumination < .6   ? "The room is dimly lit, limiting distant vision."
                            : e.glowStrength > .1 && e.lightingTone == "warm" ? "Warm artificial light keeps the room clearly visible."
                            : e.lightSource == "daylight" || e.glowStrength < .1 ? "Daylight keeps the room clearly visible."
                                                                                 : "Artificial light keeps the room clearly visible.";
        return "It is " + time + ". " + light + " This room is sheltered from outdoor weather.";
    }
    const char* conditions;
    // The weather where it was asked for (doc 29, phase 7), else the cell's.
    const Weather kind = e.weather != Weather::Clear || e.intensity > 0 ? e.weather : cell.weather;
    switch (kind)
    {
    case Weather::Rain: conditions = "Rain blurs the distance, masks quieter sounds, scatters airborne scent, and slows the footing."; break;
    case Weather::Snow: conditions = "Snow veils the distance, muffles sound, weakens airborne scent, and makes travel slower."; break;
    case Weather::Fog: conditions = "Fog conceals the distance. Ears and nose can still find what the eyes cannot."; break;
    case Weather::Overcast: conditions = "Low cloud flattens the light; the distance is grey but plain to see."; break;
    case Weather::Storm:
        conditions = "A storm lashes the ground. Thunder drowns quiet sounds, rain strips the air of scent, and the footing is treacherous.";
        break;
    case Weather::Sandstorm: conditions = "Driven sand blinds the eyes, clogs the nose and hisses over every quieter sound."; break;
    default:
        conditions = e.phase == "night" ? "The sky is clear, but darkness conceals distant movement."
                                        : "The sky is clear; the changing light shapes what you can see.";
    }
    std::string strength;
    if (kind != Weather::Clear && kind != Weather::Overcast && e.intensity > 0)
        strength = e.intensity < .35 ? " Here it is only light, at the edge of it." : e.intensity > .8 ? " Here it is at its heaviest." : "";
    return "It is " + time + ". " + conditions + strength;
}

double readClockOffset(const Value& o)
{
    return o.has("clockOffsetHours") ? strictNumber(o, "clockOffsetHours", -1) : 12.0;
}

char heightChar(double height)
{
    return char('0' + std::clamp(int(std::lround(height * 2.0)) + 32, 0, 64));
}

double heightFromChar(char c)
{
    return c >= '0' && c <= 'p' ? (int(c - '0') - 32) / 2.0 : 0.0;
}

Weather readWeather(const Value& v)
{
    const double n = v.isNumber() ? v.asNumber() : -1;
    if (!std::isfinite(n) || n < 0 || n >= WeatherKinds || std::floor(n) != n)
        return static_cast<Weather>(-1);
    return static_cast<Weather>(int(n));
}

Value senses(const Snapshot& snapshot)
{
    auto o = Value::object(), cues = Value::array();
    for (const auto& cue : snapshot.scentCues)
    {
        auto j = Value::object();
        j.add("sector", cue.sector);
        j.add("strength", cue.strength);
        j.add("windborne", cue.windborne);
        if (cue.landmark)
            j.add("landmark", true);
        cues.push(j);
    }
    o.add("scentCues", cues);
    o.add("movementHeard", snapshot.movementHeard);
    return o;
}

Result paceCommand(World& world, const std::string& id, const Value& o)
{
    const double pace = strictNumber(o, "pace", -1);
    if (pace < 0 || pace > 10 || pace != std::floor(pace))
        return {false, "Pace must be a whole step from 0 to 10.", {}};
    return world.setPace(id, int(pace));
}

Result environmentCommand(World& world, const std::string& cellId, const std::string& type, const std::string& value, bool devTools)
{
    if (!devTools)
        return {false, "Environment controls are available only in development sessions.", cellId};
    if (type == "calendar")
    {
        if (value == "season")
        {
            // To the first day of the next season (farm work's seasons, doc 53, are tried this way).
            const auto now = calendar::calendarAt(world.calendarDays()).season;
            Result step{false, "Unknown calendar step.", cellId};
            for (int day = 0; day < 120 && calendar::calendarAt(world.calendarDays()).season == now; ++day)
                step = world.advanceCalendar(1);
            return step;
        }
        return value == "day" ? world.advanceCalendar(1) : value == "year" ? world.advanceCalendar(365)
                                                                            : Result{false, "Unknown calendar step.", cellId};
    }
    if (type == "weather" && value == "seasonal")
        return world.useSeasonalWeather(cellId);
    if (type == "lighting")
    {
        if (value != "warm" && value != "unlit" && value != "daylit" && value != "cool")
            return {false, "Unknown lighting preset.", cellId};
        return world.setLighting(cellId, value == "unlit" || value == "daylit" ? 0.0 : 1.0, value == "unlit" ? 0.0 : 1.0,
                                 value == "cool" ? "cool" : "warm");
    }
    if (type == "time")
    {
        if (value != "dawn" && value != "day" && value != "dusk" && value != "night")
            return {false, "Unknown time-of-day preset.", cellId};
        return world.setTimeOfDay(value == "dawn" ? 6.0 : value == "day" ? 12.0 : value == "dusk" ? 18.0 : 0.0);
    }
    Weather weather = Weather::Clear;
    if (type != "weather" || !world.cell(cellId) || !parseWeather(value, weather))
        return {false, "Unknown weather preset or cell.", cellId};
    world.setWeather(cellId, weather);
    return {true, "Weather updated.", cellId};
}

// --------------------------------------------------------------------------- The society

Value economyAccount(const EconomyAccount& a)
{
    auto j = Value::object(), stock = Value::object();
    j.add("cash", a.cash);
    for (const auto& [item, n] : a.stock)
        stock.add(item, n);
    j.add("stock", stock);
    return j;
}

Value economyLedger(const std::vector<EconomyEntry>& entries)
{
    auto ledger = Value::array();
    for (const auto& e : entries)
    {
        auto j = Value::object();
        j.add("sequence", e.sequence); j.add("day", e.day); j.add("coins", e.coins); j.add("quantity", e.quantity);
        j.add("kind", e.kind); j.add("from", e.from); j.add("to", e.to); j.add("item", e.item);
        ledger.push(j);
    }
    return ledger;
}

Value careerPosition(const PositionState& p)
{
    auto j = Value::object();
    j.add("holder", p.holder); j.add("apprentice", p.apprentice); j.add("lastHolder", p.lastHolder);
    j.add("vacantSince", p.vacantSince);
    return j;
}

Value society(const SocietyState& s)
{
    auto o = Value::object();
    o.add("enabled", s.enabled);
    o.add("nextEntry", s.nextEntry);
    o.add("budgetDay", s.budgetDay);
    o.add("herbPatch", s.herbPatch);
    o.add("decisionRemainder", s.decisionRemainder);
    auto accounts = Value::object();
    for (const auto& [id, a] : s.accounts)
        accounts.add(id, economyAccount(a));
    o.add("accounts", accounts);
    auto residents = Value::object();
    for (const auto& [id, r] : s.residents)
    {
        auto j = Value::object();
        j.add("role", r.role); j.add("task", r.task); j.add("reason", r.reason); j.add("goalCell", r.goalCell);
        j.add("hunger", r.hunger); j.add("fatigue", r.fatigue); j.add("progress", r.progress); j.add("goalX", r.goalX);
        j.add("goalY", r.goalY); j.add("wagesToday", r.wagesToday);
        j.add("homeCell", r.homeCell); j.add("relocationCell", r.relocationCell);
        j.add("homeX", r.homeX); j.add("homeY", r.homeY); j.add("relocationX", r.relocationX); j.add("relocationY", r.relocationY);
        residents.add(id, j);
    }
    o.add("residents", residents);
    o.add("ledger", economyLedger(s.ledger));
    auto careers = Value::object(), positions = Value::object(), skill = Value::object(), mourning = Value::object(),
         estates = Value::object();
    careers.add("day", double(s.careers.day));
    for (const auto& [id, p] : s.careers.positions)
        positions.add(id, careerPosition(p));
    for (const auto& [key, v] : s.careers.skill)
        skill.add(key, v);
    for (const auto& [id, m] : s.careers.mourning)
    {
        auto j = Value::object();
        j.add("until", m.until); j.add("whom", m.whom);
        mourning.add(id, j);
    }
    for (const auto& [id, day] : s.careers.estates)
        estates.add(id, day);
    careers.add("positions", positions); careers.add("skill", skill); careers.add("mourning", mourning); careers.add("estates", estates);
    auto spouses = Value::object(), parents = Value::object(), lastBirth = Value::object(), births = Value::object();
    for (const auto& [id, other] : s.careers.spouses)
        spouses.add(id, other);
    for (const auto& [child, of] : s.careers.parents)
    {
        auto list = Value::array();
        for (const auto& p : of)
            list.push(p);
        parents.add(child, list);
    }
    for (const auto& [key, day] : s.careers.lastBirth)
        lastBirth.add(key, day);
    for (const auto& [key, n] : s.careers.births)
        births.add(key, n);
    careers.add("spouses", spouses); careers.add("parents", parents); careers.add("lastBirth", lastBirth); careers.add("births", births);
    // The children owed for the dead (births follow deaths: doc 68, Progress), by the dead, due when. (Since then; a save
    // with "population", the old towns' numbers, reads past it.)
    auto owed = Value::object();
    for (const auto& [dead, day] : s.careers.birthsOwed)
        owed.add(dead, day);
    careers.add("birthsOwed", owed);
    if (!s.careers.queued.empty())   // (Doc 86, J7: the unplaced a story put first in line, by town.)
    {
        auto queued = Value::object();
        for (const auto& [town, who] : s.careers.queued)
        {
            auto list = Value::array();
            for (const auto& id : who)
                list.push(id);
            queued.add(town, list);
        }
        careers.add("queued", queued);
    }
    // The mantle ledger (doc 84 §12, §17.8): who wears or wore which mantle, only while there is one (an older save
    // reads as none).
    if (!s.careers.mantles.empty())
    {
        auto mantles = Value::object();
        for (const auto& [wearer, b] : s.careers.mantles)
        {
            auto j = Value::object();
            j.add("mantle", b.mantle); j.add("how", b.how); j.add("boundDay", b.boundDay); j.add("releasedDay", b.releasedDay);
            if (!b.knownBy.empty())
            {
                auto list = Value::array();
                for (const auto& k : b.knownBy)
                    list.push(k);
                j.add("knownBy", list);
            }
            if (!b.echoOf.empty()) j.add("echoOf", b.echoOf);
            if (!b.dialect.empty()) j.add("dialect", b.dialect);
            if (!b.markDialect.empty()) j.add("markDialect", b.markDialect);
            if (!b.marks.empty())
            {
                auto marks = Value::object();
                for (const auto& [k, v] : b.marks)
                    marks.add(k, v);
                j.add("marks", marks);
            }
            if (b.born)
            {
                j.add("born", true); j.add("from", b.from); j.add("accent", b.accent); j.add("quirk", b.quirk);
                auto traits = Value::object();
                for (const auto& [k, v] : b.traits)
                    traits.add(k, v);
                j.add("traits", traits);
            }
            mantles.add(wearer, j);
        }
        careers.add("mantles", mantles);
    }
    o.add("careers", careers);
    if (!s.board.empty())
        o.add("board", market::encode(s.board));   // (The Market Board, doc 79, Phase 1: only while staged has moved it.)
    // The staged economy's state (doc 79, Phase 2), when there is any: a save without it reads as nothing staged yet.
    if (!s.staged.empty())
        o.add("staged", stagedValue(s.staged));
    // The Prosperity report (doc 79, 12; Phase 9: World::prosperityReport), for the DM's tab: opaque, as it was set.
    if (s.report.isObject())
        o.add("report", s.report);
    return o;
}

Value stagedTallies(const std::map<std::string, StagedState::Tally>& reasons)
{
    auto h = Value::object();
    for (const auto& [reason, t] : reasons)
    {
        auto j = Value::array();
        j.push(double(t.made)); j.push(double(t.sunk)); j.push(double(t.goodsMade)); j.push(double(t.goodsSunk));
        h.add(reason, j);
    }
    return h;
}

Value stagedBusiness(const StagedState::Business& b)
{
    auto j = Value::object(), sold = Value::array(), players = Value::array();
    for (std::size_t i = 0; i < 2; ++i)
    {
        sold.push(b.soldBefore[i]);
        players.push(b.playersBefore[i]);
    }
    j.add("day", double(b.day)); j.add("sold", b.sold); j.add("players", b.players);
    j.add("soldBefore", sold); j.add("playersBefore", players);
    j.add("outEarly", b.outEarly); j.add("outEarlyBefore", b.outEarlyBefore);
    j.add("failing", b.failing); j.add("word", b.word);
    if (b.judged > 0)
        j.add("judged", b.judged);
    return j;
}

Value stagedChanges(const StagedState& st, const std::vector<std::pair<std::int64_t, std::string>>& changed)
{
    auto out = Value::array();
    const auto set = [&](std::initializer_list<std::string> keys, Value value) {
        auto at = Value::array();
        for (const auto& k : keys)
            at.push(k);
        auto change = Value::object();
        change.add("set", std::move(at));
        change.add("value", std::move(value));
        out.push(std::move(change));
    };
    for (const auto& [day, holder] : changed)
    {
        if (const auto d = st.faucets.find(day); d != st.faucets.end())
            if (const auto h = d->second.find(holder); h != d->second.end())
                set({"society", "staged", "faucets", std::to_string(day), holder}, stagedTallies(h->second));
        if (const auto w = st.welcomed.find(holder); w != st.welcomed.end())
            set({"society", "staged", "welcomed", holder}, double(w->second));
    }
    return out;
}

Value stagedDiff(const StagedState& was, const StagedState& now)
{
    auto out = Value::array();
    const auto at = [](const char* map, const std::string& key) {
        auto a = Value::array();
        a.push(std::string("society")); a.push(std::string("staged")); a.push(std::string(map));
        if (!key.empty())
            a.push(key);
        return a;
    };
    const auto set = [&](Value where, Value value) {
        auto change = Value::object();
        change.add("set", std::move(where));
        change.add("value", std::move(value));
        out.push(std::move(change));
    };
    const auto erase = [&](Value where) {
        auto change = Value::object();
        change.add("erase", std::move(where));
        out.push(std::move(change));
    };
    // One map: a set for each key new or changed, an erase for each key gone.
    const auto diff = [&](const char* name, const auto& before, const auto& after, auto same, auto value) {
        for (const auto& [key, v] : after)
            if (const auto old = before.find(key); old == before.end() || !same(old->second, v))
                set(at(name, key), value(v));
        for (const auto& [key, v] : before)
            if (!after.count(key))
                erase(at(name, key));
    };
    const auto equal = [](const auto& a, const auto& b) { return a == b; };
    const auto number = [](std::int64_t n) { return Value(double(n)); };
    diff("bands", was.bands, now.bands,
         [](const StagedState::Band& a, const StagedState::Band& b) { return a.band == b.band && a.since == b.since && a.liftedUntil == b.liftedUntil; },
         [](const StagedState::Band& b) {
             auto j = Value::object();
             j.add("band", b.band); j.add("since", double(b.since)); j.add("liftedUntil", double(b.liftedUntil));
             return j;
         });
    diff("overrides", was.overrides, now.overrides,
         [](const StagedState::Override& a, const StagedState::Override& b) { return a.band == b.band && a.until == b.until; },
         [](const StagedState::Override& v) {
             auto j = Value::object();
             j.add("band", v.band); j.add("until", double(v.until));
             return j;
         });
    diff("holds", was.holds, now.holds, equal, number);
    diff("lean", was.lean, now.lean, equal, number);
    diff("escrowSource", was.escrowSource, now.escrowSource, equal, number);
    diff("quarantine", was.quarantine, now.quarantine, equal, [](const std::map<std::string, int>& goods) {
        auto j = Value::object();
        for (const auto& [item, n] : goods)
            j.add(item, n);
        return j;
    });
    diff("given", was.given, now.given, equal, [](const std::map<std::string, int>& goods) {
        auto j = Value::object();
        for (const auto& [item, n] : goods)
            j.add(item, n);
        return j;
    });
    diff("events", was.events, now.events,
         [](const std::vector<StagedState::Event>& a, const std::vector<StagedState::Event>& b) {
             return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const StagedState::Event& x, const StagedState::Event& y) {
                 return x.kind == y.kind && x.day == y.day && x.weight == y.weight;
             });
         },
         [](const std::vector<StagedState::Event>& list) {
             auto a = Value::array();
             for (const auto& e : list)
             {
                 auto j = Value::object();
                 j.add("kind", e.kind); j.add("day", double(e.day)); j.add("weight", e.weight);
                 a.push(j);
             }
             return a;
         });
    // Street life (Phase 6): the shops' business. (The dole and the fed households' fame are not journalled: the dole's
    // bread is a raw add to staged wallets and a fame deed is kept only by the checkpoint, so each goes with what it marks.
    // After a crash a household not yet given its bread is given it again, and a deed lost can be earned again.)
    diff("business", was.business, now.business, equal, [](const StagedState::Business& b) { return stagedBusiness(b); });
    for (const auto& [name, a, b] : {std::tuple{"hour", was.hour, now.hour},
                                     std::tuple{"day", was.day, now.day}})
        if (a != b)
            set(at(name, ""), double(b));
    return out;
}

Value stagedValue(const StagedState& st)
{
    auto o = Value::object(), bands = Value::object(), overrides = Value::object(), holds = Value::object(),
         lean = Value::object(), source = Value::object(), events = Value::object(), faucets = Value::object(),
         welcomed = Value::object();
    for (const auto& [key, b] : st.bands)
    {
        auto j = Value::object();
        j.add("band", b.band); j.add("since", double(b.since)); j.add("liftedUntil", double(b.liftedUntil));
        bands.add(key, j);
    }
    for (const auto& [key, v] : st.overrides)
    {
        auto j = Value::object();
        j.add("band", v.band); j.add("until", double(v.until));
        overrides.add(key, j);
    }
    for (const auto& [into, from] : {std::pair{&holds, &st.holds}, std::pair{&lean, &st.lean}, std::pair{&source, &st.escrowSource},
                                     std::pair{&welcomed, &st.welcomed}})
        for (const auto& [key, n] : *from)
            into->add(key, double(n));
    for (const auto& [id, list] : st.events)
    {
        auto a = Value::array();
        for (const auto& e : list)
        {
            auto j = Value::object();
            j.add("kind", e.kind); j.add("day", double(e.day)); j.add("weight", e.weight);
            a.push(j);
        }
        events.add(id, a);
    }
    for (const auto& [day, holders] : st.faucets)
    {
        auto d = Value::object();
        for (const auto& [holder, reasons] : holders)
            d.add(holder, stagedTallies(reasons));
        faucets.add(std::to_string(day), d);
    }
    o.add("bands", bands); o.add("overrides", overrides); o.add("holds", holds); o.add("lean", lean);
    o.add("escrowSource", source); o.add("events", events); o.add("faucets", faucets); o.add("welcomed", welcomed);
    // Street life (Phase 6), each only while it has something: an older build reads past them.
    if (!st.dole.empty() || !st.fed.empty())
    {
        auto dole = Value::object(), fed = Value::object();
        for (const auto& [key, day] : st.dole)
            dole.add(key, double(day));
        for (const auto& [key, day] : st.fed)
            fed.add(key, double(day));
        o.add("dole", dole);
        o.add("fed", fed);
    }
    if (!st.business.empty())
    {
        auto business = Value::object();
        for (const auto& [till, b] : st.business)
            business.add(till, stagedBusiness(b));
        o.add("business", business);
    }
    if (!st.quarantine.empty())
    {
        // Goods the world no longer knows, set aside in real and escrow accounts (doc 79, 14).
        auto quarantine = Value::object();
        for (const auto& [id, goods] : st.quarantine)
        {
            auto j = Value::object();
            for (const auto& [item, n] : goods)
                j.add(item, n);
            quarantine.add(id, j);
        }
        o.add("quarantine", quarantine);
    }
    if (!st.given.empty())
    {
        // A player's goods a resident still holds, which the nightly trim never takes (doc 79, Phase 11's repair).
        auto given = Value::object();
        for (const auto& [id, goods] : st.given)
        {
            auto j = Value::object();
            for (const auto& [item, n] : goods)
                j.add(item, n);
            given.add(id, j);
        }
        o.add("given", given);
    }
    o.add("hour", double(st.hour)); o.add("day", double(st.day));
    return o;
}

StagedState readStaged(const Value& o)
{
    // Lenient (doc 79, 14): only what is sound is kept; the rest reads as not staged yet.
    StagedState st;
    if (!o.isObject())
        return st;
    const auto whole = [](const Value& v, double low, double high, std::int64_t& into) {
        if (v.isNumber() && std::isfinite(v.asNumber()) && v.asNumber() >= low && v.asNumber() <= high && v.asNumber() == std::floor(v.asNumber()))
        {
            into = std::int64_t(v.asNumber());
            return true;
        }
        return false;
    };
    const auto keyOk = [](const std::string& k) { return !k.empty() && k.size() <= 200; };
    for (const auto& [key, b] : o.object("bands").fields())
    {
        StagedState::Band band;
        std::int64_t n = 0;
        if (!keyOk(key) || !whole(b["band"], 0, status::Bands - 1, n) || st.bands.size() >= MaxResidents)
            continue;
        band.band = int(n);
        whole(b["since"], 0, 365000000, band.since);
        whole(b["liftedUntil"], -1, 365000000, band.liftedUntil);
        st.bands[key] = band;
    }
    for (const auto& [key, b] : o.object("overrides").fields())
    {
        StagedState::Override v;
        std::int64_t n = 0;
        if (keyOk(key) && whole(b["band"], 0, status::Bands - 1, n) && whole(b["until"], 0, 365000000, v.until) && st.overrides.size() < MaxResidents)
            v.band = int(n), st.overrides[key] = v;
    }
    for (const auto& [key, into, high] : {std::tuple{"holds", &st.holds, 365000000.}, std::tuple{"lean", &st.lean, 365000000.},
                                          std::tuple{"escrowSource", &st.escrowSource, 1e9}, std::tuple{"welcomed", &st.welcomed, 365000000.}})
        for (const auto& [id, v] : o.object(key).fields())
        {
            std::int64_t n = 0;
            if (keyOk(id) && into->size() < MaxAccounts && whole(v, 0, high, n))
                (*into)[id] = n;
        }
    for (const auto& [id, list] : o.object("events").fields())
        if (keyOk(id) && list.isArray() && st.events.size() < MaxResidents)
            for (const auto& e : list.items())
            {
                StagedState::Event ev;
                ev.kind = e.string("kind");
                const auto& w = e["weight"];
                if (ev.kind.empty() || ev.kind.size() > 40 || !whole(e["day"], 0, 365000000, ev.day) || !w.isNumber() ||
                    !std::isfinite(w.asNumber()) || st.events[id].size() >= 12)
                    continue;
                ev.weight = std::clamp(w.asNumber(), -5., 5.);
                st.events[id].push_back(ev);
            }
    for (const auto& [dayText, holders] : o.object("faucets").fields())
    {
        char* end = nullptr;
        const double day = std::strtod(dayText.c_str(), &end);
        if (!end || *end || !std::isfinite(day) || day < 0 || day > 365000000 || st.faucets.size() >= 64)
            continue;
        for (const auto& [holder, reasons] : holders.fields())
            if (keyOk(holder))
                for (const auto& [reason, t] : reasons.fields())
                {
                    const auto& v = t.items();
                    StagedState::Tally tally;
                    if (reason.empty() || reason.size() > 80 || !t.isArray() || v.size() != 4 || !whole(v[0], 0, 1e12, tally.made) ||
                        !whole(v[1], 0, 1e12, tally.sunk) || !whole(v[2], 0, 1e12, tally.goodsMade) || !whole(v[3], 0, 1e12, tally.goodsSunk))
                        continue;
                    st.faucets[std::int64_t(day)][holder][reason] = tally;
                }
    }
    for (const auto& [id, goods] : o.object("quarantine").fields())
        if (keyOk(id) && st.quarantine.size() < MaxAccounts)
            for (const auto& [item, n] : goods.fields())
            {
                std::int64_t count = 0;
                if (!item.empty() && item.size() <= 80 && whole(n, 1, 10000, count) && st.quarantine[id].size() < 256)
                    st.quarantine[id][item] = int(count);
            }
    for (const auto& [id, goods] : o.object("given").fields())
        if (keyOk(id) && st.given.size() < MaxResidents)
            for (const auto& [item, n] : goods.fields())
            {
                std::int64_t count = 0;
                if (!item.empty() && item.size() <= 80 && whole(n, 1, 10000, count) && st.given[id].size() < MaxGoodsKinds)
                    st.given[id][item] = int(count);
            }
    // Street life (Phase 6; none in an older save): the dole, the fed households' fame, the shops' business.
    for (const auto& [key, into] : {std::pair{"dole", &st.dole}, std::pair{"fed", &st.fed}})
        for (const auto& [id, v] : o.object(key).fields())
        {
            std::int64_t n = 0;
            if (keyOk(id) && into->size() < MaxResidents && whole(v, 0, 365000000, n))
                (*into)[id] = n;
        }
    for (const auto& [till, b] : o.object("business").fields())
    {
        StagedState::Business x;
        std::int64_t n = 0;
        if (!keyOk(till) || !b.isObject() || st.business.size() >= MaxAccounts || !whole(b["day"], -1, 365000000, x.day))
            continue;
        const auto count = [&](const Value& v) { return whole(v, 0, 1000000, n) ? int(n) : 0; };
        x.sold = count(b["sold"]);
        x.players = count(b["players"]);
        const auto& sb = b.array("soldBefore");
        const auto& pb = b.array("playersBefore");
        for (std::size_t i = 0; i < 2; ++i)
        {
            x.soldBefore[i] = i < sb.size() ? count(sb[i]) : 0;
            x.playersBefore[i] = i < pb.size() ? count(pb[i]) : 0;
        }
        x.outEarly = b.boolean("outEarly", false);
        x.outEarlyBefore = b.boolean("outEarlyBefore", false);
        x.failing = whole(b["failing"], 0, 365000000, n) ? int(std::min<std::int64_t>(n, 1000)) : 0;
        x.judged = whole(b["judged"], 0, 365000000, n) ? int(std::min<std::int64_t>(n, 1000)) : 0;
        const auto word = b.string("word");
        x.word = word == "thriving" || word == "steady" || word == "failing" ? word : std::string();
        st.business[till] = x;
    }
    // (A "slider" here, from before the Board held the one slider, is ignored: lenient.)
    whole(o["hour"], -1, 24. * 365000000, st.hour);
    whole(o["day"], -1, 365000000, st.day);
    return st;
}

CareerState readCareers(const Value& o)
{
    CareerState c;
    if (!o.isObject())
        return c;
    if (const auto* day = o.find("day"); day && day->isNumber() && day->asNumber() >= -1 && day->asNumber() < 1e9)
        c.day = std::int64_t(day->asNumber());
    for (const auto& [id, a] : o.object("positions").fields())
        if (a.isObject())
        {
            PositionState p;
            p.holder = a.string("holder"); p.apprentice = a.string("apprentice"); p.lastHolder = a.string("lastHolder");
            if (a["vacantSince"].isNumber()) p.vacantSince = a["vacantSince"].asNumber();
            c.positions[id] = p;
        }
    for (const auto& [key, v] : o.object("skill").fields())
        if (v.isNumber()) c.skill[key] = v.asNumber();
    for (const auto& [id, a] : o.object("mourning").fields())
        if (a.isObject()) c.mourning[id] = {number(a, "until"), a.string("whom")};
    for (const auto& [id, v] : o.object("estates").fields())
        if (v.isNumber()) c.estates[id] = v.asNumber();
    for (const auto& [id, v] : o.object("spouses").fields())
        if (v.isString()) c.spouses[id] = v.asString();
    for (const auto& [child, list] : o.object("parents").fields())
        for (const auto& p : list.items())
            if (p.isString()) c.parents[child].push_back(p.asString());
    for (const auto& [key, v] : o.object("lastBirth").fields())
        if (v.isNumber()) c.lastBirth[key] = v.asNumber();
    for (const auto& [key, v] : o.object("births").fields())
        if (v.isNumber()) c.births[key] = std::clamp(int(v.asNumber()), 0, 3);
    for (const auto& [dead, v] : o.object("birthsOwed").fields())
        if (v.isNumber() && v.asNumber() >= 0 && v.asNumber() < 1e9) c.birthsOwed[dead] = v.asNumber();
    for (const auto& [town, list] : o.object("queued").fields())
        for (const auto& id : list.items())
            if (id.isString() && !id.asString().empty() && c.queued[town].size() < 64) c.queued[town].push_back(id.asString());
    for (const auto& [wearer, a] : o.object("mantles").fields())
    {
        if (!a.isObject() || a.string("mantle").empty())
            continue;
        MantleBinding b;
        b.mantle = a.string("mantle"); b.how = a.string("how");
        if (a["boundDay"].isNumber()) b.boundDay = a["boundDay"].asNumber();
        if (a["releasedDay"].isNumber()) b.releasedDay = a["releasedDay"].asNumber();
        for (const auto& k : a["knownBy"].items())
            if (k.isString()) b.knownBy.push_back(k.asString());
        b.echoOf = a.string("echoOf"); b.dialect = a.string("dialect"); b.markDialect = a.string("markDialect");
        for (const auto& [k, v] : a.object("marks").fields())
            if (v.isString()) b.marks[k] = v.asString();
        b.born = a["born"].isBool() && a["born"].asBool();
        b.from = a.string("from"); b.accent = a.string("accent"); b.quirk = a.string("quirk");
        for (const auto& [k, v] : a.object("traits").fields())
            if (v.isString()) b.traits[k] = v.asString();
        c.mantles[wearer] = std::move(b);
    }
    return c;
}

SocietyState readSociety(const Value& o)
{
    // Lenient (Docs/Design/79-a-staged-economy.md, 14): `enabled`, `accounts`, `residents`, `ledger`, `nextEntry`,
    // `budgetDay`, `herbPatch` and `decisionRemainder` are required; `careers`, `board` and `staged` optional; anything else
    // (the old economy's `minted`, `sunk`, `exportsRemaining`, `importsRemaining`, `loop`, `orchestrator`...) read past. A
    // staged or dead account's money out of range is read and settled at restore, never a refusal; a broken required
    // field, or a real or escrow account's, marks the save broken (nextEntry 0), which restore refuses.
    SocietyState s;
    if (!o.isObject())
    {
        s.nextEntry = 0;
        return s;
    }
    bool valid = true;
    for (const char* key : {"enabled", "accounts", "residents", "ledger", "nextEntry", "budgetDay", "herbPatch", "decisionRemainder"})
        if (!o.has(key))
            valid = false;
    const auto integer = [&](const Value& j, const char* key, double max) -> std::int64_t {
        const double n = strictNumber(j, key, -1);
        if (n < 0 || n > max || n != std::floor(n)) { valid = false; return 0; }
        return std::int64_t(n);
    };
    const auto real = [&](const Value& j, const char* key) { const double n = strictNumber(j, key, -1); if (n < 0) valid = false; return n; };
    const auto text = [&](const Value& j, const char* key) { const auto* v = j.find(key); if (!v || !v->isString()) valid = false; return v ? v->asString("") : std::string(); };
    if (!o["enabled"].isBool()) valid = false;
    s.enabled = o.boolean("enabled");
    s.nextEntry = integer(o, "nextEntry", 1e12); s.budgetDay = integer(o, "budgetDay", 365000000);
    s.herbPatch = int(integer(o, "herbPatch", 1e6)); s.decisionRemainder = real(o, "decisionRemainder");
    const auto& accounts = o["accounts"];
    const auto& residents = o["residents"];
    if (!accounts.isObject() || accounts.size() > MaxAccounts || !residents.isObject() || residents.size() > MaxResidents)
        valid = false;
    if (accounts.isObject() && accounts.size() <= MaxAccounts)
        for (const auto& [id, a] : accounts.fields())
        {
            EconomyAccount account;
            const auto kind = Society::classify(id);
            const bool real = kind == Society::AccountKind::Real || kind == Society::AccountKind::Escrow;
            const auto& stock = a["stock"];
            if (!a.isObject() || !stock.isObject())
            {
                valid = valid && !real;             // (A staged or dead account broken: dropped, or made again at restore.)
                continue;
            }
            if (real)
            {
                account.cash = integer(a, "cash", 1e9);
                if (stock.size() > MaxGoodsKinds) valid = false;
                if (stock.size() <= MaxGoodsKinds)
                    for (const auto& [item, _] : stock.fields())
                        account.stock[item] = int(integer(stock, item.c_str(), 10000));
            }
            else
            {
                const double cash = a.number("cash", 0);
                account.cash = std::isfinite(cash) ? std::int64_t(std::clamp(std::floor(cash), 0., 1e9)) : 0;
                for (const auto& [item, n] : stock.fields())
                    if (n.isNumber() && std::isfinite(n.asNumber()) && n.asNumber() >= 0)
                        account.stock[item] = int(std::min(std::floor(n.asNumber()), 10000.));
            }
            s.accounts[id] = account;
        }
    if (residents.isObject() && residents.size() <= MaxResidents)
        for (const auto& [id, a] : residents.fields())
        {
            ResidentLife r;
            if (!a.isObject() || (a.size() != 10 && a.size() != 16)) valid = false;
            r.role = text(a, "role"); r.task = text(a, "task"); r.reason = text(a, "reason"); r.goalCell = text(a, "goalCell");
            r.hunger = real(a, "hunger"); r.fatigue = real(a, "fatigue"); r.progress = real(a, "progress");
            r.goalX = real(a, "goalX"); r.goalY = real(a, "goalY"); r.wagesToday = int(integer(a, "wagesToday", Society::PaidSpells));
            if (a.size() == 16)
            {
                r.homeCell = text(a, "homeCell"); r.relocationCell = text(a, "relocationCell");
                r.homeX = real(a, "homeX"); r.homeY = real(a, "homeY");
                r.relocationX = real(a, "relocationX"); r.relocationY = real(a, "relocationY");
            }
            s.residents[id] = r;
        }
    const auto* ledger = o.find("ledger");
    if (!ledger || !ledger->isArray() || ledger->size() > 128)
        valid = false;
    else
        for (const auto& a : ledger->items())
        {
            if (!a.isObject() || a.size() != 8) valid = false;
            EconomyEntry e;
            e.sequence = integer(a, "sequence", 1e12); e.day = integer(a, "day", 365000000);
            e.coins = integer(a, "coins", 1e9); e.quantity = int(integer(a, "quantity", 99));
            e.kind = text(a, "kind"); e.from = text(a, "from"); e.to = text(a, "to"); e.item = text(a, "item");
            s.ledger.push_back(e);
        }
    s.careers = readCareers(o["careers"]);
    s.board = market::decode(o["board"]);           // (Doc 79, Phase 1: lenient, never a refusal; none in an older save.)
    s.staged = readStaged(o["staged"]);             // (Doc 79, Phase 2; none in an older save.)
    if (const auto& report = o["report"]; report.isObject())
        s.report = report;                          // (Phase 9: kept opaque; never read back by the game.)
    if (!valid)
        s.nextEntry = 0;
    return s;
}
} // namespace ratw::wire
