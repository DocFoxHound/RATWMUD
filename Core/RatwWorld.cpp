#include "RatwWorld.h"

#include "RatwItems.h"
#include "RatwJsonDoc.h"
#include "RatwSight.h"
#include "RatwStep.h"

#include <algorithm>
#include <utility>
#include <mutex>
#include <deque>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <functional>
#include <limits>
#include <optional>
#include <queue>
#include <set>
#include <sstream>
#include <string_view>
#include <unordered_map>
#include <thread>

// A small lambda called from several places in a hot loop, made part of the loop (roadWay's relax).
#if defined(__GNUC__)
#define RATW_INLINE __attribute__((always_inline))
#else
#define RATW_INLINE
#endif

namespace ratw
{
using namespace std::string_view_literals;
namespace
{
// Walking's own numbers live with walking (RatwStep.h), which the browser shares.
constexpr double Radius = step::Radius;
constexpr double DaySeconds = calendar::SecondsPerDay;
constexpr int NavScale = 4;
// Weighted A*: trusting the straight-line estimate this much more explores a small fraction of a large cell's
// million-node grid, for routes at most this much longer than the shortest (in practice barely longer at all).
constexpr double SearchGreed = 2.0;
constexpr std::size_t SmoothLookahead = 40; // Waypoints a smoothed path may skip in one straight line.
// Residents plan their routes a few a tick (planWantedRoutes): at most this many searches in one tick, and no new
// one once this much search work (nodes expanded) has been done in it.
constexpr int RouteSearchesPerTick = 8;                // At most, in one step; RouteBudgetMs decides first.
constexpr double RouteBudgetMs = 3;
constexpr std::size_t RouteNodesPerTick = 30000;
constexpr double Epsilon = 1e-7;
constexpr double CrawlSpeed = 0.5;             // Tiles a second, Downed (Docs/Design/33-combat.md).
constexpr double Pi = 3.14159265358979323846;
constexpr double TurnSpeed = Pi; // Radians per second: 180 degrees.
calendar::Weather skyWeather(Weather value)
{
    // The sky model only knows how much moonlight each kind lets through; cloud cover passes like rain, dust like fog.
    switch (value) { case Weather::Rain: case Weather::Storm: case Weather::Overcast: return calendar::Weather::Rain;
        case Weather::Snow: return calendar::Weather::Snow;
        case Weather::Fog: case Weather::Sandstorm: return calendar::Weather::Fog; default: return calendar::Weather::Clear; }
}
double length(Vec2 a)
{
    return std::hypot(a.x, a.y);
}
double distance(Vec2 a, Vec2 b)
{
    return length({a.x - b.x, a.y - b.y});
}
Vec2 normalized(Vec2 v)
{
    const auto n = length(v);
    return n > Epsilon ? Vec2{v.x / n, v.y / n} : Vec2{};
}
bool finite(Vec2 v)
{
    return std::isfinite(v.x) && std::isfinite(v.y);
}
double clamp01(double x)
{
    return std::max(0.0, std::min(1.0, x));
}
bool validLighting(const Lighting& light)
{
    return std::isfinite(light.artificial) && light.artificial >= 0 && light.artificial <= 1 &&
           std::isfinite(light.daylightAccess) && light.daylightAccess >= 0 && light.daylightAccess <= 1 &&
           (light.tone == "warm" || light.tone == "neutral" || light.tone == "cool");
}
// A place's remembered ground as the World Map shows it: what was never seen there blank.
std::vector<char> shownGlyphs(const CellMemory& m)
{
    auto out = m.glyphs;
    for (std::size_t index = 0; index < out.size(); ++index)
        if (index >= m.observed.size() || !m.observed[index])
            out[index] = ' ';
    return out;
}
double clarity(double d, double clear)
{
    if (clear <= Epsilon || d >= clear * 2.0)
        return 0.0;
    return d <= clear ? 1.0 : clamp01(2.0 - d / clear);
}
bool stablePosture(const std::string& posture)
{
    return posture == "standing" || posture == "sitting" || posture == "lying" || posture == "crouching";
}
void clearTransientMotion(Entity& e)
{
    e.path.clear();
    e.input = {};
    e.velocity = {};
    e.turning = false;
    e.turnTarget = e.facing;
    // A reload can finish a physical posture change, never a travel intention.
    if (e.posture == "rising")
        e.posture = e.postureTarget;
    e.postureRemaining = 0.0;
    e.postureTarget.clear();
    e.transitioned = false;
    e.staminaRate = 0.0;
}
Tile fromGlyph(char g)
{
    Tile t;
    t.glyph = g;
    if (const auto* info = terrainInfo(g))
    {
        t.terrain = info->kind;
        t.solid = info->solid;
        t.opaque = info->opaque;
        t.height = info->height;
        t.stature = info->stature;
        t.hides = info->hides;
        t.movementCost = info->cost;
    }
    return t;
}
void fillRect(Cell& c, int x0, int y0, int x1, int y1, char glyph)
{
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
            if (auto* t = c.tile(x, y))
                *t = fromGlyph(glyph);
}
Cell room(std::string id, std::string name, int w, int h, bool outside = false)
{
    Cell c;
    c.id = std::move(id);
    c.name = std::move(name);
    c.width = w;
    c.height = h;
    c.outdoors = outside;
    if (outside)
        c.wind = {0.0, .5, true};
    c.tiles.resize(static_cast<std::size_t>(w * h), fromGlyph(outside ? ',' : '.'));
    fillRect(c, 0, 0, w - 1, 0, '#');
    fillRect(c, 0, h - 1, w - 1, h - 1, '#');
    fillRect(c, 0, 0, 0, h - 1, '#');
    fillRect(c, w - 1, 0, w - 1, h - 1, '#');
    return c;
}
bool doorCovers(const Door& door, Vec2 p)
{
    return int(std::floor(p.x)) == int(std::floor(door.position.x)) &&
           int(std::floor(p.y)) == int(std::floor(door.position.y));
}

constexpr double MaxScentDistance = 64.0;
struct AirRoute
{
    double distance = -1.0;
    Vec2 bearing;
};

// Air ignores low furniture, but cannot cross opaque walls or closed doors.
// The route field is lazy and shared across all scents in one observer query.
// It is a bounded air-path approximation, not a fluid/plume simulation.
class AirRoutes
{
  public:
    // `doors`: the cell's own doors (World::doorsIn), not the world's.
    AirRoutes(const Cell& c, const std::vector<Door*>& doors, Vec2 origin)
        : c_(c), origin_(origin), open_(c.tiles.size(), false)
    {
        for (std::size_t i = 0; i < c.tiles.size(); ++i)
            open_[i] = !c.tiles[i].opaque && c.tiles[i].terrain != Terrain::Wall;
        for (const Door* door : doors)
        {
            const auto& d = *door;
            if (d.cellId == c.id && !d.open && inside(d.position))
                open_[index(int(d.position.x), int(d.position.y))] = false;
        }
    }

    AirRoute route(Vec2 target)
    {
        if (!inside(origin_) || !inside(target) || distance(origin_, target) > MaxScentDistance ||
            !open(int(origin_.x), int(origin_.y)) || !open(int(target.x), int(target.y)))
            return {};
        if (clear(target))
            return {distance(origin_, target), {target.x - origin_.x, target.y - origin_.y}};
        if (distances_.empty())
            build();
        const auto i = index(int(target.x), int(target.y));
        const double last = distance({std::floor(target.x) + .5, std::floor(target.y) + .5}, target);
        return std::isfinite(distances_[i]) && distances_[i] + last <= MaxScentDistance
                   ? AirRoute{distances_[i] + last, bearings_[i]}
                   : AirRoute{};
    }

  private:
    const Cell& c_;
    Vec2 origin_;
    std::vector<bool> open_;
    std::vector<double> distances_;
    std::vector<Vec2> bearings_;

    std::size_t index(int x, int y) const
    {
        return static_cast<std::size_t>(y * c_.width + x);
    }
    bool inside(Vec2 p) const
    {
        return finite(p) && p.x >= 0 && p.y >= 0 && p.x < c_.width && p.y < c_.height;
    }
    bool open(int x, int y) const
    {
        return x >= 0 && y >= 0 && x < c_.width && y < c_.height && index(x, y) < open_.size() && open_[index(x, y)];
    }
    bool clear(Vec2 target) const
    {
        const int samples = std::max(1, int(std::ceil(distance(origin_, target) / .12)));
        int lastX = int(origin_.x), lastY = int(origin_.y);
        for (int n = 1; n <= samples; ++n)
        {
            const double t = double(n) / samples;
            const int x = int(origin_.x + (target.x - origin_.x) * t);
            const int y = int(origin_.y + (target.y - origin_.y) * t);
            if (!open(x, y) || (x != lastX && y != lastY && (!open(x, lastY) || !open(lastX, y))))
                return false;
            lastX = x;
            lastY = y;
        }
        return true;
    }
    void build()
    {
        distances_.assign(c_.tiles.size(), std::numeric_limits<double>::infinity());
        bearings_.resize(c_.tiles.size());
        using Entry = std::pair<double, std::size_t>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> pending;
        const auto start = index(int(origin_.x), int(origin_.y));
        distances_[start] = distance(origin_, {std::floor(origin_.x) + .5, std::floor(origin_.y) + .5});
        pending.push({distances_[start], start});
        while (!pending.empty())
        {
            const auto current = pending.top();
            pending.pop();
            if (current.first > distances_[current.second])
                continue;
            const int x = int(current.second % static_cast<std::size_t>(c_.width));
            const int y = int(current.second / static_cast<std::size_t>(c_.width));
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                {
                    if ((!dx && !dy) || !open(x + dx, y + dy) || (dx && dy && (!open(x + dx, y) || !open(x, y + dy))))
                        continue;
                    const double nextDistance = current.first + (dx && dy ? std::sqrt(2.0) : 1.0);
                    const auto next = index(x + dx, y + dy);
                    if (nextDistance >= distances_[next] || nextDistance > MaxScentDistance)
                        continue;
                    distances_[next] = nextDistance;
                    bearings_[next] = current.second == start ? Vec2{x + dx + .5 - origin_.x, y + dy + .5 - origin_.y}
                                                              : bearings_[current.second];
                    pending.push({nextDistance, next});
                }
        }
    }
};

struct ScentDetection
{
    double clarity = 0;
    Vec2 bearing;
    bool windborne = false;
};
ScentDetection detectScent(const Entity& observer, const Entity& source, Wind wind, double scentFactor, AirRoutes& air)
{
    if (observer.id == source.id || observer.cellId != source.cellId || !std::isfinite(observer.smell) ||
        !std::isfinite(observer.noseHealth) || !std::isfinite(observer.scentSkill))
        return {};
    const double sensitivity = std::max(0.0, observer.smell) * clamp01(observer.noseHealth) *
                               (observer.injuries.empty() ? 1.0 : injury::effects(observer.injuries).smell) *
                               (1.0 + .75 * clamp01(observer.scentSkill / 100.0));
    if (sensitivity <= Epsilon)
        return {};
    const Vec2 sourceToObserver =
        normalized({observer.position.x - source.position.x, observer.position.y - source.position.y});
    const double alignment =
        std::max(0.0, sourceToObserver.x * std::cos(wind.direction) + sourceToObserver.y * std::sin(wind.direction));
    const double carry = wind.strength * alignment * alignment;
    const double full = std::min(MaxScentDistance, (1.0 + 10.0 * carry) * sensitivity * scentFactor);
    const double limit = std::min(MaxScentDistance, (3.0 + 30.0 * carry) * sensitivity * scentFactor);
    if (distance(observer.position, source.position) >= limit)
        return {};
    const auto route = air.route(source.position);
    if (route.distance < 0 || route.distance >= limit)
        return {};
    const double strength = route.distance <= full ? 1.0 : clamp01((limit - route.distance) / (limit - full));
    return {strength, route.bearing, wind.strength > .05 && alignment > .35};
}
} // namespace

Tile tileFromGlyph(char glyph)
{
    return fromGlyph(glyph);
}

const std::vector<TerrainInfo>& terrainCatalog()
{
    static const std::vector<TerrainInfo> catalog = {
#define RATW_TERRAIN(code, kind, solid, opaque, height, stature, hides, cost, ramp, way, glyph, ascii, fg, bg, name)    \
    {char(code), Terrain::kind, solid, opaque, height, stature, hides, cost, ramp, way, char16_t(glyph), char(ascii), fg, bg, name},
#include "RatwTerrainCatalog.inc"
#undef RATW_TERRAIN
    };
    return catalog;
}

const TerrainInfo* terrainInfo(char code)
{
    static const auto index = [] {
        std::array<const TerrainInfo*, 128> table{};
        for (const auto& info : terrainCatalog())
            table[static_cast<unsigned char>(info.code)] = &info;
        return table;
    }();
    const auto slot = static_cast<unsigned char>(code);
    return slot < index.size() ? index[slot] : nullptr;
}

bool roadTerrain(char code)
{
    const auto* info = terrainInfo(code);
    return info && info->way && !info->solid;
}

double routeWeight(char code, double cost)
{
    return roadTerrain(code) || cost <= 1.0 ? cost : cost * OffRoad;
}

const char* weatherName(Weather w)
{
    switch (w)
    {
    case Weather::Rain:
        return "rain";
    case Weather::Fog:
        return "fog";
    case Weather::Snow:
        return "snow";
    case Weather::Overcast:
        return "overcast";
    case Weather::Storm:
        return "storm";
    case Weather::Sandstorm:
        return "sandstorm";
    default:
        return "clear";
    }
}
bool parseWeather(const std::string& name, Weather& out)
{
    for (int i = 0; i < WeatherKinds; ++i)
        if (name == weatherName(static_cast<Weather>(i)))
        {
            out = static_cast<Weather>(i);
            return true;
        }
    return false;
}
const char* knowledgeName(Knowledge k)
{
    switch (k)
    {
    case Knowledge::Visited:
        return "visited";
    case Knowledge::Glimpsed:
        return "glimpsed";
    default:
        return "unknown";
    }
}
const char* voiceName(Voice v)
{
    switch (v)
    {
    case Voice::Whisper:
        return "whisper";
    case Voice::Yell:
        return "yell";
    default:
        return "speak";
    }
}

const char* paceName(int pace)
{
    if (pace <= 0)
        return "walk";
    if (pace <= 5)
        return "trot";
    if (pace <= 8)
        return "run";
    return "sprint";
}

int effectivePace(const Entity& actor)
{
    return std::min(step::effectivePace(actor.posture == "standing", actor.exhausted, actor.stamina, actor.pace), actor.loadPace);
}

// A posture taken at once, without the timed rise only full simulation advances (for offstage NPCs).
void settle(Entity& e, const char* posture)
{
    e.posture = posture;
    e.postureRemaining = 0;
    e.postureTarget.clear();
}

double paceSpeed(const Entity& actor)
{
    // Injury takes off the speed above a walk (doc 33): a wolf who lost a fight limps away from it. Badly hurt
    // (75+), the walk itself slows and the last two notches of a sprint are gone.
    const bool limping = actor.hurt >= 75;
    const int pace = limping ? std::min(effectivePace(actor), 8) : effectivePace(actor);
    const double full = step::paceSpeed(clamp01(effectiveDexterity(actor) / 100.0), pace);
    // Injuries that outlast a fight (doc 38): a hurt leg takes off the speed above a walk, and a badly hurt one the walk.
    const auto hurt = injury::effects(actor.injuries);
    double spd = (limping || hurt.slowWalk ? 2.0 : step::WalkSpeed) +
                 (full - step::WalkSpeed) * battle::injuryFactor(std::clamp(actor.hurt, 0.0, 100.0)) * hurt.sprint;
    // Severe acute injuries (2+ moderate/severe wounds, or explicit injured speedCap) cap movement speed at half at most!
    int acuteModerate = 0;
    for (const auto& inj : actor.injuries)
        if (inj.kind == "acute" && injury::severityNow(inj) >= 2)
            ++acuteModerate;
    double cap = std::clamp(actor.speedCap, 0.2, 1.0);
    if (acuteModerate >= 2 || hurt.slowWalk)
        cap = std::min(cap, 0.5);
    return spd * cap;
}

World::World()
{
    createDemo();
}
void World::createDemo()
{
    Cell tavern = room("tavern", "The Bent Bough", 32, 24);
    tavern.description = "Warm ash and steeping juniper cling to the rafters. Low tables and broad resting mats gather "
                         "around the hearth.";
    fillRect(tavern, 5, 4, 13, 4, '=');
    fillRect(tavern, 5, 9, 7, 10, 'T');
    fillRect(tavern, 11, 16, 13, 17, 'T');
    fillRect(tavern, 22, 16, 24, 17, 'T');
    fillRect(tavern, 6, 18, 7, 19, 'T');
    fillRect(tavern, 23, 1, 23, 9, '#');
    fillRect(tavern, 23, 9, 30, 9, '#');
    *tavern.tile(23, 6) = fromGlyph('+');
    *tavern.tile(16, 23) = fromGlyph('+');
    *tavern.tile(28, 4) = fromGlyph('^');
    Cell exterior = room("exterior", "Juniper Yard", 40, 28, true);
    exterior.worldY = 24;
    exterior.weather = Weather::Rain;
    exterior.description = "A broad packed-earth path winds between juniper thickets and a stone-lined spring.";
    fillRect(exterior, 14, 1, 18, 26, '.');
    fillRect(exterior, 1, 12, 38, 15, '.');
    fillRect(exterior, 26, 15, 29, 18, '~');
    fillRect(exterior, 7, 5, 10, 6, '#');
    fillRect(exterior, 25, 7, 26, 9, '#');
    fillRect(exterior, 14, 18, 18, 18, ':');
    fillRect(exterior, 14, 19, 18, 20, '^');
    *exterior.tile(16, 0) = fromGlyph('+');
    Cell loft = room("loft", "The Quiet Loft", 20, 14);
    loft.worldZ = 1;
    loft.description =
        "Below the sloped roof, dry herbs and old paper scent a quiet resting place above the common room.";
    fillRect(loft, 4, 4, 6, 4, 'T');
    fillRect(loft, 12, 7, 14, 8, 'T');
    *loft.tile(3, 10) = fromGlyph('^');
    cells_.emplace(tavern.id, tavern);
    cells_.emplace(exterior.id, exterior);
    cells_.emplace(loft.id, loft);
    for (auto& entry : cells_) entry.second.region = "demo_reach";
    Door main;
    main.id = "door_main";
    main.name = "Yard door";
    main.cellId = "tavern";
    main.position = {16.5, 23.5};
    main.portal = main.boundary = true;
    main.targetCell = "exterior";
    main.arrival = {16.5, 1.5};
    main.linkedDoor = "door_yard";
    doors_[main.id] = main;
    Door yard = main;
    yard.id = "door_yard";
    yard.name = "Hearth door";
    yard.cellId = "exterior";
    yard.position = {16.5, 0.5};
    yard.targetCell = "tavern";
    yard.arrival = {16.5, 22.5};
    yard.linkedDoor = "door_main";
    doors_[yard.id] = yard;
    Door pantry;
    pantry.id = "door_pantry";
    pantry.name = "Pantry door";
    pantry.cellId = "tavern";
    pantry.position = {23.5, 6.5};
    doors_[pantry.id] = pantry;
    Door upper;
    upper.id = "stairs_up";
    upper.name = "Loft steps";
    upper.cellId = "tavern";
    upper.position = {28.5, 4.5};
    upper.open = true;
    upper.portal = true;
    upper.targetCell = "loft";
    upper.arrival = {3.5, 9.5};
    upper.linkedDoor = "stairs_down";
    doors_[upper.id] = upper;
    Door down = upper;
    down.id = "stairs_down";
    down.name = "Common-room steps";
    down.cellId = "loft";
    down.position = {3.5, 10.5};
    down.targetCell = "tavern";
    down.arrival = {28.5, 5.5};
    down.linkedDoor = "stairs_up";
    doors_[down.id] = down;
    // Demo landmarks in Juniper Yard for instant wolf-sense exploration & testing.
    {
        Landmark cairn;
        cairn.id = "demo_spring_cairn";
        cairn.name = "The Weeping Cairn";
        cairn.kind = "cairn";
        cairn.cellId = "exterior";
        cairn.x = 24.5;
        cairn.y = 14.5;
        cairn.glyph = "\xe2\x8c\x96"; // ⌖
        cairn.radius = 6.0;
        cairn.scentSummary = "crushed juniper, wet slate, and beeswax";
        cairn.scentText = "Up close, the stones hold layers of rain-washed juniper needles, melted beeswax from a recent traveler's taper, and a faint smear of iron-rust along the eastern face—someone paused here before heading down the ridge.";
        cairn.scentRange = 28.0;
        cairn.scentStrength = 2;
        cairn.lookText = "Stacked river stones lean beside the stone-lined spring, a deep claw-notch cut into the cap-stone pointing east.";
        cairn.listenText = "Cold spring water threads steadily under the roots beneath the stones.";
        cairn.searchText = "Wedged dry beneath the flat base stone lies a knotted leather cord stamped with a quarry tally-mark.";
        addLandmark(std::move(cairn));
    }
    struct Resident
    {
        const char* id;
        const char* name;
        const char* cell;
        Vec2 p;
        const char* description;
        const char* activity;
        int color;
    };
    const Resident residents[] = {
        {"npc_keeper",
         "Rowan",
         "tavern",
         {9.5, 6.5},
         "A broad, ash-gray wolf, patient and attentive, with a worn herb pouch at the shoulder.",
         "tending the hearth",
         3},
        {"npc_scout",
         "Bracken",
         "tavern",
         {19.5, 12.5},
         "A lean russet wolf with alert ears, a rain-dark harness, and an irrepressible curiosity.",
         "watching the room",
         9},
        {"npc_cook",
         "Moss",
         "tavern",
         {26.5, 6.5},
         "A stocky cream-coated wolf who treats food and hospitality with equal seriousness.",
         "sorting stores",
         12},
        {"npc_porter",
         "Flint",
         "exterior",
         {17.5, 7.5},
         "A charcoal wolf in a sturdy pack harness, practical and quietly sociable.",
         "checking the path",
         20},
        {"npc_smith",
         "Ash",
         "exterior",
         {11.5, 14.5},
         "A scarred silver wolf carrying a neatly balanced roll of tools.",
         "mending a harness clasp",
         23},
        {"npc_scribe",
         "Vale",
         "loft",
         {8.5, 6.5},
         "A pale, soft-spoken wolf with ink-stained writing tools in a fitted side pouch.",
         "studying old accounts",
         28}};
    for (const auto& r : residents)
    {
        Entity e;
        e.id = r.id;
        e.name = r.name;
        e.cellId = r.cell;
        e.position = r.p;
        e.npc = true;
        e.age = std::string(r.id) == "npc_scribe" ? 71 : std::string(r.id) == "npc_smith" ? 57 : 32;
        e.lastBirthdayDay = calendarDays_;
        e.description = r.description;
        e.activity = r.activity;
        e.speakingColor = r.color;
        entities_[e.id] = e;
    }
    rebuildFixtureIndex();
}

void World::rebuildFixtureIndex()
{
    blockingFixtures_.clear();
    blockingDoors_.clear();
    doorsIn_.clear();
    portalsIn_.clear();
    portalsNear_.clear();
    portalGrid_.clear();
    doorsAtTile_.clear();
    neighborCache_.clear();
    stepsCache_.clear();
    routeNodes_.clear();
    routeRanks_.clear();
    for (auto& entry : doors_)
        doorsIn_[entry.second.cellId].push_back(&entry.second);
    for (const auto& entry : doors_)
    {
        const auto& d = entry.second;
        if (!d.passage && d.id.rfind("stairs_", 0) != 0)
        {
            const std::pair<int, int> at{int(std::floor(d.position.x)), int(std::floor(d.position.y))};
            blockingFixtures_[d.cellId][at].push_back(d.id);
            blockingDoors_[d.cellId][at].push_back(&d);
        }
    }
    indexBeside();
}

namespace
{
// Whether `b`'s ground lies within `band` tiles of `a`'s edges, outdoors at the same level, without overlapping it.
bool besideOf(const Cell& a, const Cell& b, int band)
{
    if (&a == &b || !a.outdoors || !b.outdoors || a.width <= 0 || b.width <= 0 || std::abs(a.worldZ - b.worldZ) > .01)
        return false;
    const double ax = a.worldX, ay = a.worldY, bx = b.worldX, by = b.worldY;
    const bool overlaps = bx < ax + a.width && bx + b.width > ax && by < ay + a.height && by + b.height > ay;
    return !overlaps && bx < ax + a.width + band && bx + b.width > ax - band && by < ay + a.height + band && by + b.height > ay - band;
}
} // namespace

void World::indexBeside()
{
    // By where the cells lie, not by their doors: the ground beside an edge is the next cell's, seam or none.
    besideIndex_.clear();
    std::vector<const Cell*> outdoors;
    for (const auto& [id, c] : cells_)
        if (c.outdoors)
            outdoors.push_back(&c);
    for (const Cell* a : outdoors)
        for (const Cell* b : outdoors)
            if (besideOf(*a, *b, Fringe::Band))
                besideIndex_[a->id].push_back({b->id, int(std::lround(b->worldX - a->worldX)), int(std::lround(b->worldY - a->worldY))});
}

void World::indexBeside(const std::string& cellId)
{
    // One cell put in by hand: its own list, and its place in its neighbours'.
    for (auto& [id, list] : besideIndex_)
        list.erase(std::remove_if(list.begin(), list.end(), [&](const Beside& b) { return b.id == cellId; }), list.end());
    besideIndex_.erase(cellId);
    const auto* a = cell(cellId);
    if (!a || !a->outdoors)
        return;
    for (const auto& [id, b] : cells_)
        if (besideOf(*a, b, Fringe::Band))
        {
            besideIndex_[a->id].push_back({b.id, int(std::lround(b.worldX - a->worldX)), int(std::lround(b.worldY - a->worldY))});
            besideIndex_[b.id].push_back({a->id, int(std::lround(a->worldX - b.worldX)), int(std::lround(a->worldY - b.worldY))});
        }
}

const std::vector<World::Beside>& World::besideCells(const std::string& cellId) const
{
    static const std::vector<Beside> none;
    const auto found = besideIndex_.find(cellId);
    return found == besideIndex_.end() ? none : found->second;
}

void World::indexSeams(const std::string& cellId, const std::vector<std::string>& seamIds)
{
    // What rebuildFixtureIndex() would give, for the one cell whose seams just arrived: its door list in ID order.
    // Seams are open passages, so they never block sight or movement (blockingFixtures_), and every one leads where
    // the cell's exits already said, so neither its neighbours nor any route changes (see firstSteps()). A seam
    // that leads somewhere else means the manifest is out of step: then everything is rebuilt, as it used to be.
    const auto exits = exits_.find(cellId);
    portalGrid_.erase(cellId);
    doorsAtTile_.erase(cellId);
    auto& list = doorsIn_[cellId];
    for (const auto& id : seamIds)
    {
        auto& d = doors_.at(id);
        if (exits == exits_.end() || !exits->second.count(d.targetCell))
        {
            rebuildFixtureIndex();
            return;
        }
        list.push_back(&d);
    }
    std::sort(list.begin(), list.end(), [](const Door* a, const Door* b) { return a->id < b->id; });
}

bool World::blockedByDoor(const std::string& cellId, Vec2 point) const
{
    const auto blockers = blockingDoors_.find(cellId);
    if (blockers == blockingDoors_.end())
        return false;
    const auto tile = blockers->second.find({int(std::floor(point.x)), int(std::floor(point.y))});
    if (tile == blockers->second.end())
        return false;
    for (const Door* d : tile->second)
        if (!d->open)
            return true;
    return false;
}

bool World::inDoorway(const std::string& cellId, Vec2 point) const
{
    const auto blockers = blockingDoors_.find(cellId);
    return blockers != blockingDoors_.end() && blockers->second.count({int(std::floor(point.x)), int(std::floor(point.y))}) > 0;
}

Entity& World::addPlayer(const std::string& id, const std::string& name)
{
    return addPlayer(id, name, spawnCell_, spawnPosition_);
}

Entity& World::addPlayer(const std::string& id, const std::string& name, const std::string& cell, Vec2 position)
{
    auto existing = entities_.find(id);
    if (existing != entities_.end())
        return existing->second;
    // Never in a place without its ground (a streamed cell that can't be read): the spawn instead, which a streamed
    // world keeps loaded (stream()), so a wolf always stands on tiles.
    const bool there = cells_.count(cell) > 0 && ensureLoaded(cell).ok;
    if (!there)
        ensureLoaded(spawnCell_);
    Entity e;
    e.id = id;
    e.name = name;
    e.cellId = there ? cell : spawnCell_;
    e.position = there ? position : spawnPosition_;
    e.description = "A wolf whose story is still being written.";
    e.lastBirthdayDay = calendarDays_;
    society_.addPlayer(id);
    auto& stored = entities_.emplace(id, e).first->second;
    observe(id);
    return stored;
}
const std::vector<const Entity*>& World::entitiesIn(const std::string& cellId) const
{
    if (index_.dirty || index_.tick != ticks_ || index_.size != entities_.size())
    {
        for (auto& [cell, list] : index_.cells)
            list.clear();
        for (const auto& [id, e] : entities_)
            index_.cells[e.cellId].push_back(&e);
        index_.dirty = false;
        index_.tick = ticks_;
        index_.size = entities_.size();
    }
    static const std::vector<const Entity*> none;
    const auto found = index_.cells.find(cellId);
    return found == index_.cells.end() ? none : found->second;
}

void World::prepareReading() const
{
    entitiesIn(std::string());
    society_.prepareReading();
    society_.prepareMarket();                       // (Doc 79: the shop lists' lazy tables, only while staged.)
}

void World::observeAll(const std::vector<std::string>& observerIds)
{
    // The shared maps get their entries here, so on the threads each observer only changes its own.
    for (const auto& id : observerIds)
        if (const auto* o = entity(id); o && !o->npc && cell(o->cellId))
        {
            memories_[id][o->cellId];
            views_[id];
            mapHeld_[id];
        }
    if (parallel_)
        parallel_(observerIds.size(), [&](std::size_t i) { observe(observerIds[i]); });
    else
        for (const auto& id : observerIds)
            observe(id);
}

bool World::removePlayer(const std::string& id)
{
    const auto it = entities_.find(id);
    if (it == entities_.end() || it->second.npc)
        return false;
    entities_.erase(it);
    index_.dirty = true;
    pendingPortals_.erase(id);
    travels_.erase(id);
    lastObserved_.erase(id);
    mapHeld_.erase(id);
    travelLegCells_.erase(id);
    travelRetryAt_.erase(id);
    travelProgress_.erase(id);
    return true;
}
Entity* World::entity(const std::string& id)
{
    const auto it = entities_.find(id);
    if (it == entities_.end())
        return nullptr;
    entitiesChanged();                              // (Whoever has it may make it awake, onstage or not: gathered again.)
    return &it->second;
}
const Entity* World::entity(const std::string& id) const
{
    const auto it = entities_.find(id);
    return it == entities_.end() ? nullptr : &it->second;
}
Cell* World::cell(const std::string& id)
{
    if (cellsById_.owner == this && cellsById_.size == cells_.size())
    {
        const auto it = cellsById_.at.find(id);
        return it == cellsById_.at.end() ? nullptr : it->second;
    }
    const auto it = cells_.find(id);
    return it == cells_.end() ? nullptr : &it->second;
}
const Cell* World::cell(const std::string& id) const
{
    if (cellsById_.owner == this && cellsById_.size == cells_.size())
    {
        const auto it = cellsById_.at.find(id);
        return it == cellsById_.at.end() ? nullptr : it->second;
    }
    const auto it = cells_.find(id);
    return it == cells_.end() ? nullptr : &it->second;
}
void World::indexCells()
{
    if (cellsById_.owner == this && cellsById_.size == cells_.size())
        return;
    cellsById_.owner = nullptr;
    cellsById_.at.clear();
    cellsById_.at.reserve(cells_.size());
    for (auto& [id, c] : cells_)
        cellsById_.at.emplace(id, &c);
    cellsById_.size = cells_.size();
    cellsById_.owner = this;
}
const std::vector<Door*>& World::doorsIn(const std::string& cellId) const
{
    static const std::vector<Door*> none;
    const auto found = doorsIn_.find(cellId);
    return found == doorsIn_.end() ? none : found->second;
}

const std::vector<Door*>* World::doorsAt(const std::string& cellId, Vec2 p) const
{
    auto grid = doorsAtTile_.find(cellId);
    if (grid == doorsAtTile_.end())
    {
        std::map<std::pair<int, int>, std::vector<Door*>> tiles;
        for (Door* d : doorsIn(cellId))
            tiles[{int(std::floor(d->position.x)), int(std::floor(d->position.y))}].push_back(d);
        grid = doorsAtTile_.emplace(cellId, std::move(tiles)).first;
    }
    const auto found = grid->second.find({int(std::floor(p.x)), int(std::floor(p.y))});
    return found == grid->second.end() ? nullptr : &found->second;
}

const std::vector<std::string>& World::neighborList(const std::string& cellId) const
{
    auto found = neighborCache_.find(cellId);
    if (found == neighborCache_.end())
    {
        const auto all = neighbors(cellId);
        found = neighborCache_.emplace(cellId, std::vector<std::string>(all.begin(), all.end())).first;
    }
    return found->second;
}

std::set<std::string> World::neighbors(const std::string& cellId) const
{
    std::set<std::string> out;
    for (const auto* d : doorsIn(cellId))
        if (d->portal)
            out.insert(d->targetCell);
    const auto seams = exits_.find(cellId);
    if (seams != exits_.end())
        out.insert(seams->second.begin(), seams->second.end());
    return out;
}

const std::map<std::string, std::string>& World::cachedSteps(const std::string& from, const std::string& avoid) const
{
    if (!avoid.empty())
    {
        const auto key = from + '\n' + avoid;       // (No cell's ID holds a line break.)
        auto found = stepsCache_.find(key);
        if (found == stepsCache_.end())
            found = stepsCache_.emplace(key, firstSteps(from, avoid)).first;
        return found->second;
    }
    auto found = stepsCache_.find(from);
    if (found == stepsCache_.end())
        found = stepsCache_.emplace(from, firstSteps(from)).first;
    return found->second;
}

int World::routeRank(const std::string& cellId) const
{
    // Each cell's place among the world's cells in id order (cells_ is kept sorted), for a route search's ties; -1 for a
    // name that is no cell. Made again when the cells or the doors change.
    if (routeRanks_.empty() || routeRanksOf_ != cells_.size())
    {
        routeRanks_.clear();
        routeRanks_.reserve(cells_.size() * 2 + 16);
        routeNames_.clear();
        routeNames_.reserve(cells_.size());
        for (const auto& [id, c] : cells_)
        {
            routeRanks_.emplace(id, int(routeNames_.size()));
            routeNames_.push_back(id);
        }
        routeRanksOf_ = cells_.size();
        routeNodes_.clear();                        // (They hold ranks.)
    }
    const auto found = routeRanks_.find(cellId);
    return found == routeRanks_.end() ? -1 : found->second;
}

const World::RouteNode& World::routeNode(int rank) const
{
    // What a route search reads of a cell, kept until the doors or the roads change: its doors that lead anywhere its
    // seams don't (a city cell has well over a thousand seam records when loaded, each a way its exits already give), in
    // their order, and its seams, each with whether a road goes that way. A seam streaming in or out is never one of
    // the doors, and changes nothing here.
    if (const auto found = routeNodes_.find(rank); found != routeNodes_.end())
        return found->second;
    const std::string cellId = routeNames_[std::size_t(rank)];   // (A copy: routeRank below may make the ranks again.)
    RouteNode node;
    const auto seams = exits_.find(cellId);
    for (const auto* d : doorsIn(cellId))
        if (d->portal && !(d->passage && d->boundary && seams != exits_.end() && seams->second.count(d->targetCell)))
            node.doors.push_back({d->id, d->targetCell, routeRank(d->targetCell), d->passage && d->boundary, roadLink(cellId, d->targetCell)});
    if (seams != exits_.end())
        for (const auto& next : seams->second)
            node.seams.push_back({std::string(), next, routeRank(next), true, roadLink(cellId, next)});
    return routeNodes_.emplace(rank, std::move(node)).first->second;
}

std::map<std::string, std::string> World::firstSteps(const std::string& from, const std::string& avoid) const
{
    // The cheapest way (indexRoads): a step through a door or along a road counts 1, one overland OverlandCost, so
    // travellers keep to the roads unless one is blocked or none goes their way. Ties go the same way every time: the
    // cheaper first, then the cell whose id sorts first.
    // (Over each cell's place in id order and each cell's ways kept (routeNode), not over maps of names and every door
    // record: the same steps, in a fraction of the time. A cold search of the whole map was about 1.5 ms, and a fresh
    // world's first passes, or a market's routes found again, ran a hundred of them in one tick. The repair after doc
    // 79's Phases 4 and 5 merged.)
    const int fromRank = routeRank(from);           // (The ranks made first, if they are to be.)
    const int known = int(routeNames_.size());
    std::vector<const std::string*> names;          // (The cells in id order, then any name that is no cell.)
    names.reserve(routeNames_.size() + 4);
    for (const auto& name : routeNames_)
        names.push_back(&name);
    std::unordered_map<std::string, int> others;
    const auto numberOf = [&](const std::string& name, int rank) {
        if (rank >= 0)
            return rank;
        const auto [at, added] = others.try_emplace(name, int(names.size()));
        if (added)
            names.push_back(&at->first);
        return at->second;
    };
    std::vector<int> cost(names.size(), std::numeric_limits<int>::max()), firstOf(names.size(), -1);
    std::vector<char> done(names.size(), 0);
    const auto grow = [&] {
        if (cost.size() < names.size())
        {
            cost.resize(names.size(), std::numeric_limits<int>::max());
            firstOf.resize(names.size(), -1);
            done.resize(names.size(), 0);
        }
    };
    const int origin = numberOf(from, fromRank);
    grow();
    cost[std::size_t(origin)] = 0;
    using Pending = std::pair<int, int>;            // (Cost, place.)
    const auto later = [&](const Pending& a, const Pending& b) {
        if (a.first != b.first)
            return a.first > b.first;
        if (a.second < known && b.second < known)
            return a.second > b.second;             // (Places in id order: as their names compare.)
        return *names[std::size_t(a.second)] > *names[std::size_t(b.second)];
    };
    std::priority_queue<Pending, std::vector<Pending>, decltype(later)> pending(later);
    pending.push({0, origin});
    static const RouteNode Nowhere;
    while (!pending.empty())
    {
        const auto [spent, at] = pending.top();
        pending.pop();
        if (done[std::size_t(at)])
            continue;
        done[std::size_t(at)] = 1;
        const std::string& current = *names[std::size_t(at)];
        // (Dead ends are few: only a place one leaves from is asked about them.)
        bool deadFrom = false;
        if (!deadEnds_.empty())
            if (const auto d = deadEnds_.lower_bound({current, std::string()}); d != deadEnds_.end() && d->first == current)
                deadFrom = true;
        const auto visit = [&](const RouteWay& way, bool road) {
            if ((!avoid.empty() && way.to == avoid) || (deadFrom && deadEnds_.count({current, way.to})))
                return;
            const int n = numberOf(way.to, way.rank);
            grow();
            if (done[std::size_t(n)])
                return;
            const int total = spent + (road ? 1 : OverlandCost);
            if (cost[std::size_t(n)] <= total)
                return;
            cost[std::size_t(n)] = total;
            firstOf[std::size_t(n)] = at == origin ? n : firstOf[std::size_t(at)];
            pending.push({total, n});
        };
        // A streamed cell's seams are in its exits whether or not it is loaded; its loaded seam records are left
        // to them, so a route never depends on which cells happen to be in memory (and loading one changes none).
        // (A name that is no cell has no doors or seams of its own: nothing leads on from it.)
        const auto& node = at < known ? routeNode(at) : Nowhere;
        for (const auto& way : node.doors)
            if (const auto* d = door(way.id); d && d->portal && !d->locked)   // (Locked or not, as it is now.)
                visit(way, !way.seam || way.road);
        for (const auto& way : node.seams)
            visit(way, way.road);
    }
    std::map<std::string, std::string> first;
    for (std::size_t i = 0; i < names.size(); ++i)   // (Cells in id order first: each goes in at the end.)
        if (cost[i] != std::numeric_limits<int>::max())
            first.emplace_hint(i < std::size_t(known) ? first.end() : first.lower_bound(*names[i]), *names[i],
                               firstOf[i] < 0 ? std::string() : *names[std::size_t(firstOf[i])]);
    return first;
}

const Door* World::door(const std::string& id) const
{
    const auto it = doors_.find(id);
    return it == doors_.end() ? nullptr : &it->second;
}

Result World::setDoorState(const std::string& id, int open, int locked)
{
    const auto it = doors_.find(id);
    if (it == doors_.end() || it->second.passage || it->second.boundary || id.rfind("stairs_", 0) == 0)
        return {false, "No such door.", id};
    auto& d = it->second;
    auto* other = !d.linkedDoor.empty() && doors_.count(d.linkedDoor) ? &doors_.at(d.linkedDoor) : nullptr;
    if (open == 1 && (locked == 1 || (locked == -1 && d.locked)))
        return {false, d.name + " is locked.", id};
    for (auto* side : {&d, other})
    {
        if (!side)
            continue;
        if (locked != -1)
            side->locked = locked == 1;
        if (open != -1)
            side->open = open == 1;
        if (locked == 1)
            side->open = false;
    }
    return {true, d.name + (d.locked ? " is locked." : d.open ? " stands open." : " is shut."), id};
}

namespace
{
constexpr double FreeStep = 0.5, RampStep = 1.0;
bool ramp(const Tile* t)
{
    return t && (t->terrain == Terrain::Slope || t->terrain == Terrain::Stairs);
}
step::Ground groundOf(const Tile& t)
{
    return {t.solid, t.height, ramp(&t), t.movementCost};
}
bool stepAllowed(const Tile* from, const Tile& to)
{
    const auto ground = from ? groundOf(*from) : step::Ground{};
    return step::stepAllowed(from ? &ground : nullptr, groundOf(to));
}
// Whether a walker may stand at `p`, stepping there from `from`: step::passable for one cell, with the tiles closed
// doors stand in (`closedTiles`, empty for none) shut.
bool footprintClear(const Cell& c, const std::vector<char>& closedTiles, Vec2 p, const Tile* from)
{
    const bool anyClosed = !closedTiles.empty();
    // The footprint is tiny (Radius): nearly always all five points are on one tile, and one look will do.
    const int cx = int(std::floor(p.x)), cy = int(std::floor(p.y));
    if (int(std::floor(p.x - Radius)) == cx && int(std::floor(p.x + Radius)) == cx &&
        int(std::floor(p.y - Radius)) == cy && int(std::floor(p.y + Radius)) == cy)
    {
        const auto* t = c.tile(cx, cy);
        return t && !t->solid && stepAllowed(from, *t) && !(anyClosed && closedTiles[std::size_t(cy * c.width + cx)]);
    }
    const Tile* centre = nullptr;
    for (Vec2 s : {p, Vec2{p.x - Radius, p.y}, Vec2{p.x + Radius, p.y}, Vec2{p.x, p.y - Radius}, Vec2{p.x, p.y + Radius}})
    {
        const int tx = int(std::floor(s.x)), ty = int(std::floor(s.y));
        const auto* t = c.tile(tx, ty);
        if (!t || t->solid || !stepAllowed(from, *t))
            return false;
        if (anyClosed && closedTiles[std::size_t(ty * c.width + tx)])
            return false;
        if (!centre)
            centre = t;                     // The first sample is the centre: it must be stood on (step::passable).
        else if (!stepAllowed(centre, *t))
            return false;
    }
    return true;
}
// What a step on a tile costs a path: its movement cost, or (keeping to the roads) its routeWeight.
double pathWeight(const Tile& t, bool roads)
{
    return roads ? routeWeight(t.glyph, t.movementCost) : t.movementCost;
}
// Remove the visible zigzag of a searched path, preserving static clearance and approximately preserving the cost the
// search chose (by pathWeight). Looking a bounded way ahead and stopping at the first blocked line keeps this linear in
// the path's length; long city walks made it cubic.
void smoothPath(const Cell& c, const std::vector<char>& closedTiles, Vec2 origin, std::vector<Vec2>& path, bool roads,
                std::size_t lookahead)
{
    std::vector<Vec2> smooth;
    Vec2 anchor = origin;
    std::size_t first = 0;
    while (first < path.size())
    {
        std::size_t chosen = first;
        double routeCost = 0;
        Vec2 priorWaypoint = anchor;
        for (std::size_t candidate = first; candidate < path.size() && candidate < first + lookahead; ++candidate)
        {
            const auto* rt = c.tile(int(path[candidate].x), int(path[candidate].y));
            routeCost += distance(priorWaypoint, path[candidate]) * pathWeight(*rt, roads);
            priorWaypoint = path[candidate];
            const int samples = std::max(1, int(std::ceil(distance(anchor, path[candidate]) / .1)));
            Vec2 prior = anchor;
            double directCost = 0;
            bool clear = true;
            for (int sample = 1; sample <= samples; ++sample)
            {
                const double f = double(sample) / samples;
                const Vec2 p{anchor.x + (path[candidate].x - anchor.x) * f, anchor.y + (path[candidate].y - anchor.y) * f};
                const auto* pt = c.tile(int(prior.x), int(prior.y));
                if (!pt || !footprintClear(c, closedTiles, p, pt))
                {
                    clear = false;
                    break;
                }
                const auto* nt = c.tile(int(p.x), int(p.y));
                directCost += distance(prior, p) * pathWeight(*nt, roads);
                prior = p;
            }
            if (!clear)
                break;
            if (directCost <= routeCost + .025)
                chosen = candidate;
        }
        smooth.push_back(path[chosen]);
        anchor = path[chosen];
        first = chosen + 1;
    }
    path = std::move(smooth);
}
} // namespace

// A cell as walking sees it (RatwStep.h): its tiles, and its closed doors.
class World::WalkingGrid final : public step::Grid
{
  public:
    WalkingGrid(const World& world, const Cell& c) : cell_(c)
    {
        // The cell's structures and doors, looked up once rather than at each of a step's five samples.
        if (const auto found = world.obstacles.find(c.id); found != world.obstacles.end())
            obstacles_ = &found->second;
        if (const auto found = world.blockingDoors_.find(c.id); found != world.blockingDoors_.end())
            blockers_ = &found->second;
    }
    bool ground(int x, int y, step::Ground& out) const override
    {
        const auto* t = cell_.tile(x, y);
        if (t)
        {
            out = groundOf(*t);
            // A Chapter's built structure stands here (Docs/Design/32, 5.7).
            if (obstacles_ && obstacles_->count({x, y}))
                out.solid = true;
        }
        return t != nullptr;
    }
    bool closedDoor(int x, int y) const override
    {
        if (!blockers_)
            return false;
        const auto tile = blockers_->find({x, y});
        if (tile == blockers_->end())
            return false;
        for (const Door* d : tile->second)
            if (!d->open)
                return true;
        return false;
    }

  private:
    const Cell& cell_;
    const std::set<std::pair<int, int>>* obstacles_ = nullptr;
    const std::map<std::pair<int, int>, std::vector<const Door*>>* blockers_ = nullptr;
};

bool World::passable(const std::string& cellId, Vec2 p, const Tile* from) const
{
    const auto* c = cell(cellId);
    if (!c || !finite(p))
        return false;
    const auto start = from ? groundOf(*from) : step::Ground{};
    return step::passable(WalkingGrid(*this, *c), {p.x, p.y}, from ? &start : nullptr);
}

bool World::standable(const std::string& cellId, Vec2 p) const
{
    const auto* c = cell(cellId);
    const auto* t = c && finite(p) ? c->tile(int(std::floor(p.x)), int(std::floor(p.y))) : nullptr;
    return t && passable(cellId, p, t);
}

bool World::stepBetween(const std::string& cellId, int x, int y, int nx, int ny) const
{
    const auto* c = cell(cellId);
    const auto* from = c ? c->tile(x, y) : nullptr;
    return from && standable(cellId, {nx + .5, ny + .5}) && passable(cellId, {nx + .5, ny + .5}, from);
}

int World::regionAt(const Cell& c, Vec2 point) const
{
    const int x = int(std::floor(point.x)), y = int(std::floor(point.y));
    const auto* map = regionMap(c);
    return !map || x < 0 || y < 0 || x >= c.width || y >= c.height ? -1 : (*map)[std::size_t(y * c.width + x)];
}

const std::vector<int>* World::regionMap(const Cell& c) const
{
    if (!c.loaded || c.tiles.size() != std::size_t(c.width * c.height))
        return nullptr;
    if (const auto kept = regions_.find(c.id); ticking_ && kept != regions_.end() && kept->second.checkedTick == ticks_ &&
                                               kept->second.region.size() == c.tiles.size())
        return &kept->second.region;
    // Each tile mixed on its own and the mixes summed: no chain from one tile to the next, so a 256-square cell
    // (65,536 tiles, checked once a tick wherever residents look for a spot) takes microseconds, not a tenth of a
    // millisecond. Still keyed by place: the same tiles elsewhere give a different sum.
    std::uint64_t checksum = 1469598103934665603ULL;
    {
        const auto* tiles = c.tiles.data();
        const std::size_t count = c.tiles.size();
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto& t = tiles[i];
            const double twice = t.height * 2;
            const auto half = std::int64_t(twice + (twice < 0 ? -.5 : .5));     // (llround's half steps.)
            std::uint64_t x = (std::uint64_t(static_cast<unsigned char>(t.glyph)) | (t.solid ? 256ULL : 0) |
                               (std::uint64_t(half + 64) << 9)) ^ (std::uint64_t(i) * 0x9E3779B97F4A7C15ULL);
            x *= 0xBF58476D1CE4E5B9ULL;
            x ^= x >> 31;
            sum += x;
        }
        checksum = (checksum ^ sum) * 1099511628211ULL;
    }
    // Chapters' buildings stand in the way as walls do; the checksum keys the routes kept, so they are found again.
    const std::set<std::pair<int, int>>* blocks = nullptr;
    if (const auto found = obstacles.find(c.id); found != obstacles.end() && !found->second.empty())
        blocks = &found->second;
    if (blocks)
        for (const auto& [bx, by] : *blocks)
            checksum = (checksum ^ (std::uint64_t(std::uint32_t(bx)) << 32 | std::uint32_t(by)) ^ 0x9e3779b97f4a7c15ULL) * 1099511628211ULL;
    const auto solidAt = [&](int i) { return c.tiles[std::size_t(i)].solid || (blocks && blocks->count({i % c.width, i / c.width})); };
    auto& r = regions_[c.id];
    r.checkedTick = ticking_ ? ticks_ : 0;
    if (r.region.size() != c.tiles.size() || r.checksum != checksum)
    {
        // New ground: what was known of its connections may no longer hold.
        bool forgot = false;
        for (auto it = deadEnds_.begin(); it != deadEnds_.end();)
            if (it->first == c.id || it->second == c.id)
                deadEndPockets_.erase(*it), it = deadEnds_.erase(it), forgot = true;
            else
                ++it;
        if (forgot)
        {
            stepsCache_.clear();
            ++deadEndsRevision_;
        }
        r.checksum = checksum;
        r.region.assign(c.tiles.size(), -1);
        int next = 0;
        std::vector<int> frontier;
        for (int start = 0; start < int(c.tiles.size()); ++start)
        {
            if (r.region[start] >= 0 || solidAt(start))
                continue;
            r.region[start] = next;
            frontier.assign(1, start);
            while (!frontier.empty())
            {
                const int i = frontier.back();
                frontier.pop_back();
                const int ix = i % c.width, iy = i / c.width;
                for (const auto [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}})
                {
                    const int nx = ix + dx, ny = iy + dy, n = ny * c.width + nx;
                    if (nx < 0 || ny < 0 || nx >= c.width || ny >= c.height || r.region[n] >= 0 || solidAt(n) ||
                        !stepAllowed(&c.tiles[i], c.tiles[n]))
                        continue;
                    r.region[n] = next;
                    frontier.push_back(n);
                }
            }
            ++next;
        }
        std::vector<std::size_t> sizes(std::size_t(next), 0);
        for (const int k : r.region)
            if (k >= 0)
                ++sizes[std::size_t(k)];
        r.main = sizes.empty() ? -1 : int(std::max_element(sizes.begin(), sizes.end()) - sizes.begin());
    }
    return &r.region;
}

int World::mainRegion(const Cell& c) const
{
    return regionMap(c) ? regions_.at(c.id).main : -1;
}

bool World::lineOfSight(const std::string& cellId, Vec2 from, Vec2 to) const
{
    return sightClearance(cellId, from, to) > 0;
}
double World::sightClearance(const std::string& cellId, Vec2 from, Vec2 to) const
{
    const auto* c = cell(cellId);
    if (!c)
        return 0;
    const auto fixtures = blockingFixtures_.find(cellId);
    return clearance(*c, fixtures == blockingFixtures_.end() ? nullptr : &fixtures->second, nullptr, from, to);
}
double World::clearance(const Cell& cell, const FixtureTiles* fixtures, const std::vector<char>* fixtureMask, Vec2 from,
                        Vec2 to) const
{
    // The shared rule (RatwSight.h, which the page runs too), over this cell and its closable fixtures.
    struct Grid
    {
        const World& world;
        const Cell& cell;
        const FixtureTiles* fixtures;
        const std::vector<char>* mask;
        const Tile* tile(int x, int y) const { return cell.tile(x, y); }
        bool closedAt(int x, int y, double px, double py) const
        {
            const bool fixture = mask ? (*mask)[std::size_t(y * cell.width + x)] != 0 : fixtures && fixtures->count({x, y});
            return fixture && world.blockedByDoor(cell.id, {px, py});
        }
    };
    return sight::clearance(Grid{*this, cell, fixtures, fixtureMask}, cell.width, cell.height, from.x, from.y, to.x, to.y);
}

double World::sightRange(const Entity& o) const
{
    return 27.0 * std::max(0.0, o.vision) * ageVisionFactor(o) * clamp01(o.eyeHealth) * environmentAt(o.cellId, o.position).sight *
           (o.injuries.empty() ? 1.0 : injury::effects(o.injuries).vision);   // (Injuries, doc 38.)
}
bool World::visiblePoint(const Entity& o, Vec2 p) const
{
    return visiblePoint(o, p, sightRange(o));
}
bool World::visiblePoint(const Entity& o, Vec2 p, double range) const
{
    return distance(o.position, p) <= range && lineOfSight(o.cellId, o.position, p);
}
bool World::bandShown(const Entity& o, const Cell& c) const
{
    const int reach = Fringe::Near;
    return c.outdoors && !besideCells(c.id).empty() &&
           !(o.position.x > reach && o.position.y > reach && o.position.x < c.width - reach && o.position.y < c.height - reach);
}
screen::Rect World::screenOf(const Entity& o) const
{
    const auto* c = cell(o.cellId);
    return c ? screen::around(o.position.x, o.position.y, c->width, c->height, bandShown(o, *c) ? Fringe::Band : 0) : screen::Rect{};
}
bool World::onScreen(const Entity& o, Vec2 p) const
{
    return screenOf(o).holds(p.x, p.y);
}
bool World::sneaking(const Entity& e) const
{
    if (e.posture == "crouching")
        return true;
    if (!battles_.empty())                          // In a fight (doc 40): stalking, or come into it unnoticed.
        if (const auto* b = battleOf(e.id))
            if (const auto* f = b->fighter(e.id))
                return f->stalking || f->unseen;
    return false;
}
bool World::shown(const Entity& o, const Entity& s, double range, const screen::Rect& screen) const
{
    if (o.id == s.id)
        return true;
    if (o.cellId != s.cellId || !screen.holds(s.position.x, s.position.y))
        return false;
    if (s.transient && !animals_.empty() && animals_.count(s.id))
        return false;                               // Game lives only in its hunt, seen there (doc 41), never in the world.
    // Party members can ALWAYS see their party mates (including sneaking mates and mates stepping around a corner)!
    if (partyTogether_ && partyTogether_(o.id, s.id))
        return true;
    // Land and buildings stay visible on the screen (screenMask), while other characters require clear line of sight
    // (walls, roofs, closed doors, hills, and dense woods hide wolves so Smell & Listen track unseen movement).
    const bool sameBattle = !battles_.empty() && battleOf(o.id) && battleOf(o.id) == battleOf(s.id);
    if (!sameBattle && distance(o.position, s.position) > 1.5 && !lineOfSight(o.cellId, o.position, s.position))
        return false;
    // One hiding is made out only within sight range along a clear line, by stealth & skill (doc 40).
    return !sneaking(s) || visionClarity(o, s, range) > 0;
}
bool World::shown(const std::string& observerId, const std::string& sourceId) const
{
    const auto* o = entity(observerId);
    const auto* s = entity(sourceId);
    if (!o || !s)
        return false;
    return o->id == s->id || (o->cellId == s->cellId && shown(*o, *s, sightRange(*o), screenOf(*o)));
}
std::vector<World::ShownBeside> World::shownBeside(const Entity& o, const screen::Rect& screen) const
{
    std::vector<ShownBeside> out;
    const auto* c = cell(o.cellId);
    if (!c || !bandShown(o, *c))
        return out;
    for (const auto& b : besideCells(c->id))
    {
        const auto* n = cell(b.id);
        if (!n || !inBand(o, *c, b.dx, b.dy, n->width, n->height))
            continue;
        for (const Entity* s : entitiesIn(b.id))
        {
            if (s->cellId != b.id || s->id == o.id)
                continue;
            const Vec2 at{s->position.x + b.dx, s->position.y + b.dy};
            if (!screen.holds(at.x, at.y) || (at.x >= 0 && at.y >= 0 && at.x < c->width && at.y < c->height))
                continue;                           // (Off the screen; or, where cells overlap, over its own ground.)
            const bool mate = partyTogether_ && partyTogether_(o.id, s->id);
            if ((!mate && sneaking(*s)) || (s->transient && !animals_.empty() && animals_.count(s->id)))
                continue;
            const Vec2 seamEdge{
                std::clamp(at.x, 0.2, std::max(0.2, double(c->width) - 0.2)),
                std::clamp(at.y, 0.2, std::max(0.2, double(c->height) - 0.2)),
            };
            if (!mate && distance(o.position, seamEdge) > 1.5 && !lineOfSight(o.cellId, o.position, seamEdge))
                continue;
            out.push_back({s, at});
        }
    }
    return out;
}
bool World::shownAcross(const std::string& observerId, const std::string& sourceId) const
{
    const auto* o = entity(observerId);
    const auto* s = entity(sourceId);
    if (!o || !s || o->npc || o->cellId == s->cellId)
        return false;
    for (const auto& b : shownBeside(*o, screenOf(*o)))
        if (b.entity == s)
            return true;
    return false;
}
std::vector<char> World::screenMask(const Entity& o, const Cell& c, Beyond* beyond) const
{
    // The whole screen (doc 80): every tile of the rectangle round the wolf, whatever stands between, however dark.
    std::vector<char> out(c.tiles.size(), 0);
    if (beyond)
        *beyond = {};
    if (o.cellId != c.id || c.tiles.size() != std::size_t(c.width) * std::size_t(c.height))
        return out;                                // (A cell whose tiles are not loaded shows nothing.)
    const auto r = screen::around(o.position.x, o.position.y, c.width, c.height, bandShown(o, c) ? Fringe::Band : 0);
    const int x0 = std::max(0, r.x0), x1 = std::min(c.width - 1, r.x1);
    const int y0 = std::max(0, r.y0), y1 = std::min(c.height - 1, r.y1);
    if (x0 <= x1)
        for (int y = y0; y <= y1; ++y)
            std::fill_n(out.begin() + long(y) * c.width + x0, x1 - x0 + 1, char(1));
    // Past the cell's edges (doc 70, "Sight across seams"): the rest of the rectangle, over whatever ground the cells
    // beside it have there (observe and fringeOf look that up).
    if (beyond && (r.x0 < 0 || r.y0 < 0 || r.x1 >= c.width || r.y1 >= c.height))
    {
        beyond->x0 = r.x0;
        beyond->y0 = r.y0;
        beyond->width = r.x1 - r.x0 + 1;
        beyond->height = r.y1 - r.y0 + 1;
        beyond->visible.assign(std::size_t(beyond->width) * std::size_t(beyond->height), 1);
    }
    return out;
}

World::View World::viewKey(const Entity& o, const Cell& c) const
{
    // By the tile the observer stands on (doc 31, Phase 4.4): the screen moves with it a tile at a time. A door
    // opening or closing there (an open way on the screen glimpses the place beyond: observe). Which cells beside it
    // have their ground in memory (doc 70): one coming or going changes what is shown past a seam. (Its sight range
    // no longer shapes it: doc 80.)
    std::uint64_t doors = 1469598103934665603ULL;
    for (const Door* d : doorsIn(c.id))
        if (!d->passage)
            doors = (doors ^ std::uint64_t(d->open)) * 1099511628211ULL;
    std::uint64_t beside = 1469598103934665603ULL;
    if (c.outdoors)
        for (const auto& b : besideCells(c.id))
            if (const auto* n = cell(b.id))
                beside = (beside ^ std::hash<std::string>{}(b.id) ^ (n->loaded ? n->tiles.size() : 0)) * 1099511628211ULL;
    return {c.id, std::llround(std::floor(o.position.x)), std::llround(std::floor(o.position.y)), 0, doors,
            std::uint64_t(c.tiles.size()), beside, {}, {}, false, nullptr, false};
}
const std::vector<char>& World::viewOf(const Entity& o, const Cell& c, bool* fresh) const
{
    const View key = viewKey(o, c);
    auto& v = views_[o.id];
    const bool same = v.cellId == key.cellId && v.x == key.x && v.y == key.y && v.doors == key.doors && v.tiles == key.tiles &&
                      v.beside == key.beside && v.visible.size() == c.tiles.size();
    if (!same)
    {
        v = key;
        v.visible = screenMask(o, c, &v.beyond);
    }
    if (fresh)
        *fresh = !same;
    return v.visible;
}
void World::prepareViews(const std::vector<std::string>& observerIds) const
{
    // One after another: a view is a rectangle marked in place now (doc 80), not thousands of rays worth a thread.
    for (const auto& id : observerIds)
    {
        const auto* o = entity(id);
        const auto* c = o ? cell(o->cellId) : nullptr;
        if (o && c)
            viewOf(*o, *c);
    }
}
bool World::visiblePortal(const Entity& o, const Door& d) const
{
    return d.cellId == o.cellId && d.portal && d.open && visiblePoint(o, d.position);
}

// The route thread (doc 31, Phase 5): searches handed over by findPath, on copies of the cells' ground, one after
// another in the order asked. take() hands back what's done.
class World::RouteWorker
{
  public:
    struct Job
    {
        PathKey key;
        std::shared_ptr<const Cell> cell;
        Vec2 from, goal;
        bool allowClosed;
        std::vector<char> closedTiles;
        bool roads = false;                         // Keeping to the roads (roadWalk).
    };
    struct Done
    {
        PathKey key;
        std::vector<Vec2> path;
        std::size_t expanded;
        double ms;
    };
    RouteWorker() : thread_([this] { work(); }) {}
    ~RouteWorker()
    {
        {
            std::lock_guard<std::mutex> guard(lock_);
            stopping_ = true;
        }
        wake_.notify_one();
        thread_.join();
    }
    void add(Job job)
    {
        {
            std::lock_guard<std::mutex> guard(lock_);
            jobs_.push_back(std::move(job));
        }
        wake_.notify_one();
    }
    std::vector<Done> take()
    {
        std::lock_guard<std::mutex> guard(lock_);
        return std::exchange(done_, {});
    }

  private:
    void work()
    {
        NavScratch nav;
        for (;;)
        {
            Job job;
            {
                std::unique_lock<std::mutex> guard(lock_);
                wake_.wait(guard, [&] { return stopping_ || !jobs_.empty(); });
                if (stopping_)
                    return;
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
            std::size_t expanded = 0;
            const auto begun = std::chrono::steady_clock::now();
            std::vector<Vec2> path;
            if (job.roads)
                path = roadAstar(*job.cell, job.from, job.goal, job.allowClosed, job.closedTiles, nav, expanded);
            if (path.empty())
                path = astar(*job.cell, job.from, job.goal, job.allowClosed, job.closedTiles, nav, expanded);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count();
            std::lock_guard<std::mutex> guard(lock_);
            done_.push_back({std::move(job.key), std::move(path), expanded, ms});
        }
    }
    std::mutex lock_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
    std::vector<Done> done_;
    bool stopping_ = false;
    std::thread thread_;                            // Last: started once everything it uses is.
};

void World::setRoutesOffThread(bool on)
{
    if (on && !routes_.worker)
        routes_.worker = std::make_shared<RouteWorker>();
    else if (!on)
    {
        routes_.worker.reset();
        routes_.requested.clear();
        routes_.waiting.clear();
    }
}

void World::takeRoutes()
{
    if (!routes_.worker)
        return;
    for (auto& done : routes_.worker->take())
    {
        routes_.requested.erase(done.key);
        profile_.routeNodes += done.expanded;
        profile_.largestRoute = std::max(profile_.largestRoute, done.expanded);
        if (done.ms > profile_.slowestRoute)
        {
            profile_.slowestRoute = done.ms;
            profile_.slowestRouteCell = done.key.cellId;
            profile_.slowestRouteNodes = done.expanded;
            profile_.slowestRouteWaypoints = done.path.size();
        }
        if (pathCache_.size() >= PathsKept)
            pathCache_.clear();
        pathCache_[std::move(done.key)] = std::move(done.path);
    }
}

std::vector<Vec2> World::findPath(const Entity& a, Vec2 goal, bool allowClosed) const
{
    const auto* c = cell(a.cellId);
    const auto* regions = c && finite(goal) && finite(a.position) ? regionMap(*c) : nullptr;
    if (!regions)
        return searchPath(a, goal, allowClosed);
    std::uint64_t closed = 1469598103934665603ULL;
    if (const auto fixtures = blockingFixtures_.find(a.cellId); !allowClosed && fixtures != blockingFixtures_.end())
        for (const auto& [at, ids] : fixtures->second)
            for (const auto& id : ids)
                if (const auto* d = door(id); d && !d->open)
                    for (const unsigned char ch : id + '\n')
                        closed = (closed ^ ch) * 1099511628211ULL;
    PathKey key{a.cellId, a.position.x, a.position.y, goal.x, goal.y, allowClosed, regions_.at(c->id).checksum, closed,
                roadWalk(a, *c, goal)};
    if (const auto found = pathCache_.find(key); found != pathCache_.end())
    {
        ++pathHits_;
        return found->second;
    }
    if (routeAsync_ && routes_.worker)
    {
        // A resident's route, searched on the route thread. One at a time: the permissive retry (moveTo) waits for
        // the plain route to come back first.
        if (routePending_)
            return {};
        std::vector<char> closedTiles;
        if (searchable(a, goal, allowClosed, closedTiles))
        {
            routePending_ = true;
            routes_.last = key;
            if (routes_.requested.insert(key).second)
            {
                ++pathMisses_;
                auto& ground = routeCells_[c->id];
                if (!ground.second || ground.first != key.ground)
                {
                    auto copy = std::make_shared<Cell>();
                    copy->id = c->id;
                    copy->width = c->width;
                    copy->height = c->height;
                    copy->tiles = c->tiles;
                    ground = {key.ground, std::move(copy)};
                }
                routes_.worker->add({key, ground.second, a.position, goal, allowClosed, std::move(closedTiles), key.roads});
            }
            return {};
        }
    }
    ++pathMisses_;
    auto path = searchPath(a, goal, allowClosed);
    if (pathCache_.size() >= PathsKept)
        pathCache_.clear();                         // Simple and rare: the everyday ways are soon found again.
    pathCache_.emplace(std::move(key), path);
    return path;
}

std::vector<Vec2> World::searchPath(const Entity& a, Vec2 goal, bool allowClosed) const
{
    std::vector<char> closedTiles;
    if (!searchable(a, goal, allowClosed, closedTiles))
        return {};
    const auto& c = *cell(a.cellId);
    if (roadWalk(a, c, goal))
        if (auto path = roadAstar(c, a.position, goal, allowClosed, closedTiles, nav_, searchExpanded_); !path.empty())
            return path;
    return astar(c, a.position, goal, allowClosed, closedTiles, nav_, searchExpanded_);
}

bool World::roadWalk(const Entity& a, const Cell& c, Vec2 goal) const
{
    constexpr double RoadTrip = 16;
    return a.npc && c.outdoors && roadMaps_.count(c.id) && distance(a.position, goal) >= RoadTrip;
}

bool World::searchable(const Entity& a, Vec2 goal, bool allowClosed, std::vector<char>& closedTiles) const
{
    const auto* c = cell(a.cellId);
    if (!c || !finite(goal))
        return false;
    if (goal.x < 0 || goal.y < 0 || goal.x >= c->width || goal.y >= c->height || a.position.x < 0 || a.position.y < 0 ||
        a.position.x >= c->width || a.position.y >= c->height)
        return false;
    const int w = c->width * NavScale, h = c->height * NavScale;
    auto index = [w, h](Vec2 p) {
        const int x = int(std::floor(p.x * NavScale)), y = int(std::floor(p.y * NavScale));
        return x < 0 || y < 0 || x >= w || y >= h ? -1 : y * w + x;
    };
    if (index(a.position) < 0 || index(goal) < 0)
        return false;
    // A goal in another region can never be reached: say so at once instead of searching everything reachable.
    if (const int from = regionAt(*c, a.position), to = regionAt(*c, goal); from >= 0 && to >= 0 && from != to)
        return false;
    // passable() for this one cell, with its lookups done once: a search asks millions of times on a large cell.
    // The tiles a closed door stands in, as a flat mask, rather than looking every sample up among the fixtures.
    closedTiles.clear();
    if (const auto fixtures = blockingFixtures_.find(a.cellId); !allowClosed && fixtures != blockingFixtures_.end())
        for (const auto& [at, ids] : fixtures->second)
            if (at.first >= 0 && at.second >= 0 && at.first < c->width && at.second < c->height)
                for (const auto& id : ids)
                    if (const auto* d = door(id); d && !d->open)
                    {
                        closedTiles.resize(c->tiles.size(), 0);
                        closedTiles[std::size_t(at.second * c->width + at.first)] = 1;
                    }
    // Doorways and stairs into other places, open: a step onto one is a step through it (throughDoor), so a route
    // crosses none it isn't making for, not even a corner of one (as closed ones are shut, above). Never the tile the
    // walker stands on or makes for. (Ridgemere 3, 2026-11-20: a shopkeeper come down the stairs set off for the street
    // door past the stairs' foot, clipped its corner, was taken up again, came down, and so on, all day; and a route
    // across a room could cut over the stairs in its floor.)
    const int ownX = int(std::floor(a.position.x)), ownY = int(std::floor(a.position.y));
    const int goalX = int(std::floor(goal.x)), goalY = int(std::floor(goal.y));
    for (const Door* d : portalsOf(a.cellId))
        if (d->open && !d->boundary && d->targetCell != a.cellId)
        {
            const int dx = int(std::floor(d->position.x)), dy = int(std::floor(d->position.y));
            if (dx >= 0 && dy >= 0 && dx < c->width && dy < c->height && !(dx == ownX && dy == ownY) && !(dx == goalX && dy == goalY))
            {
                closedTiles.resize(c->tiles.size(), 0);
                closedTiles[std::size_t(dy * c->width + dx)] = 1;
            }
        }
    // Chapters' buildings (Docs/Design/32, 5.7), shut like closed doors whatever allowClosed says; never the tiles the
    // walker stands on or makes for, so one caught by a new building can still step out of it.
    if (const auto found = obstacles.find(a.cellId); found != obstacles.end())
        for (const auto& [bx, by] : found->second)
            if (bx >= 0 && by >= 0 && bx < c->width && by < c->height &&
                !(bx == int(std::floor(a.position.x)) && by == int(std::floor(a.position.y))) &&
                !(bx == int(std::floor(goal.x)) && by == int(std::floor(goal.y))))
            {
                closedTiles.resize(c->tiles.size(), 0);
                closedTiles[std::size_t(by * c->width + bx)] = 1;
            }
    return true;
}

// The search itself (doc 31, Phase 5): over a cell's ground, with doors closed where `closedTiles` says, in `nav`'s
// scratch, counting the nodes it expands into `expanded`. Only reads the cell: the route worker runs it on a copy.
std::vector<Vec2> World::astar(const Cell& cell, Vec2 origin, Vec2 goal, bool allowClosed, const std::vector<char>& closedTiles,
                               NavScratch& nav, std::size_t& expanded)
{
    const auto* c = &cell;
    const int w = c->width * NavScale, h = c->height * NavScale;
    auto pos = [w](int i) { return Vec2{(i % w + .5) / NavScale, (i / w + .5) / NavScale}; };
    auto index = [w, h](Vec2 p) {
        const int x = int(std::floor(p.x * NavScale)), y = int(std::floor(p.y * NavScale));
        return x < 0 || y < 0 || x >= w || y >= h ? -1 : y * w + x;
    };
    const int start = index(origin), end = index(goal);
    if (start < 0 || end < 0)
        return {};
    const bool anyClosed = !closedTiles.empty();
    auto allowed = [&](Vec2 p, const Tile* from) { return footprintClear(*c, closedTiles, p, from); };
    // allowed() for a node's centre, which the search asks of each node many times over (once for every neighbour
    // it is reached from, and again for diagonal corners). A node's footprint is five points on at most five tiles;
    // what they are is found once per search. Off ramps, a step is allowed when no footprint tile rises or falls
    // more than FreeStep from where the step starts, which is so exactly when the lowest and highest of them don't
    // (the rise is steady in the height on either side of it); with a ramp in play it is asked in full as before.
    enum : std::uint8_t { FootprintBlocked = 1, FootprintRamp = 2 };
    auto allowedNode = [&](int node, Vec2 p, const Tile* from) {
        if (nav.footprintSearch[std::size_t(node)] != nav.search)
        {
            std::uint8_t flags = 0;
            double low = std::numeric_limits<double>::infinity(), high = -low;
            const Tile* centre = nullptr;
            for (Vec2 s :
                 {p, Vec2{p.x - Radius, p.y}, Vec2{p.x + Radius, p.y}, Vec2{p.x, p.y - Radius}, Vec2{p.x, p.y + Radius}})
            {
                const int tx = int(std::floor(s.x)), ty = int(std::floor(s.y));
                const auto* t = c->tile(tx, ty);
                if (!t || t->solid || (anyClosed && closedTiles[std::size_t(ty * c->width + tx)]) ||
                    (centre && !stepAllowed(centre, *t)))
                {
                    flags |= FootprintBlocked;      // (Also where it couldn't stand: see step::passable.)
                    break;
                }
                if (!centre)
                    centre = t;
                if (ramp(t))
                    flags |= FootprintRamp;
                low = std::min(low, t->height);
                high = std::max(high, t->height);
            }
            nav.footprintSearch[std::size_t(node)] = nav.search;
            nav.footprintFlags[std::size_t(node)] = flags;
            nav.footprintLow[std::size_t(node)] = low;
            nav.footprintHigh[std::size_t(node)] = high;
        }
        const auto flags = nav.footprintFlags[std::size_t(node)];
        if (flags & FootprintBlocked)
            return false;
        if ((flags & FootprintRamp) || !from || ramp(from))
            return allowed(p, from);
        const double base = from->height;
        return std::abs(nav.footprintHigh[std::size_t(node)] - base) <= FreeStep + 1e-6 &&
               std::abs(nav.footprintLow[std::size_t(node)] - base) <= FreeStep + 1e-6;
    };
    const auto* dest = c->tile(int(goal.x), int(goal.y));
    if (!dest || !allowed(goal, dest))
        return {};
    using QueueItem = std::pair<double, int>;
    std::priority_queue<QueueItem, std::vector<QueueItem>, std::greater<QueueItem>> open;
    const auto nodes = static_cast<std::size_t>(w * h);
    if (nav.seen.size() < nodes)
    {
        nav.g.resize(nodes);
        nav.previous.resize(nodes);
        nav.seen.assign(nodes, 0);
        nav.closed.assign(nodes, 0);
        nav.footprintSearch.assign(nodes, 0);
        nav.footprintFlags.resize(nodes);
        nav.footprintLow.resize(nodes);
        nav.footprintHigh.resize(nodes);
        nav.search = 0;
    }
    if (++nav.search == 0)
    {
        std::fill(nav.seen.begin(), nav.seen.end(), 0);
        std::fill(nav.closed.begin(), nav.closed.end(), 0);
        std::fill(nav.footprintSearch.begin(), nav.footprintSearch.end(), 0);
        nav.search = 1;
    }
    const std::uint32_t search = nav.search;
    auto gOf = [&](int i) { return nav.seen[i] == search ? nav.g[i] : std::numeric_limits<double>::infinity(); };
    auto previousOf = [&](int i) { return nav.seen[i] == search ? nav.previous[i] : -1; };
    auto isClosed = [&](int i) { return nav.closed[i] == search; };
    nav.seen[start] = search;
    nav.g[start] = 0;
    nav.previous[start] = -1;
    open.push({SearchGreed * distance(pos(start), goal), start});
    while (!open.empty())
    {
        const int current = open.top().second;
        open.pop();
        if (isClosed(current))
            continue;
        if (current == end)
            break;
        nav.closed[current] = search;
        ++expanded;
        const Vec2 p = pos(current);
        const auto* tile = c->tile(int(p.x), int(p.y));
        if (!tile)
            continue;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
            {
                if (!dx && !dy)
                    continue;
                const int nx = current % w + dx, ny = current / w + dy;
                if (nx < 0 || ny < 0 || nx >= w || ny >= h)
                    continue;
                const int next = ny * w + nx;
                const Vec2 q = pos(next);
                if (isClosed(next) || !allowedNode(next, q, tile))
                    continue;
                // The diagonal's corners: {p.x, q.y} is the node in this column and the next row, and so on.
                if (dx && dy &&
                    (!allowedNode(ny * w + current % w, {p.x, q.y}, tile) || !allowedNode(current / w * w + nx, {q.x, p.y}, tile)))
                    continue;
                const auto* nt = c->tile(int(q.x), int(q.y));
                const double cost = distance(p, q) * nt->movementCost + std::abs(nt->height - tile->height) * .3;
                const double through = gOf(current) + cost;
                if (through + Epsilon < gOf(next))
                {
                    nav.seen[next] = search;
                    nav.g[next] = through;
                    nav.previous[next] = current;
                    open.push({through + SearchGreed * distance(q, goal), next});
                }
            }
    }
    if (start != end && previousOf(end) < 0)
        return {};
    std::vector<Vec2> path;
    for (int i = end; i != start; i = previousOf(i))
    {
        if (i < 0)
            return {};
        path.push_back(pos(i));
    }
    std::reverse(path.begin(), path.end());
    if (path.empty() || distance(path.back(), goal) > .01)
        path.push_back(goal);
    if (!allowClosed && path.size() > 1)
        smoothPath(*c, closedTiles, origin, path, false, SmoothLookahead);   // (The quarter-grid zigzag.)
    return path;
}

// An NPC's long walk outdoors (roadWalk): A* on whole tiles, 8-connected, by the same step rules as astar, each step
// costing its routeWeight, so the way keeps to the roads where they go the right way. A cell has a sixteenth as many
// tiles as quarter-tile nodes, so this is cheaper than astar's search for the same walk, though its estimate is nearly
// exact (RoadGreed) where astar's is doubled.
std::vector<Vec2> World::roadAstar(const Cell& cell, Vec2 origin, Vec2 goal, bool allowClosed, const std::vector<char>& closedTiles,
                                   NavScratch& nav, std::size_t& expanded)
{
    constexpr double RoadGreed = 1.1;
    constexpr std::size_t RoadLookahead = 24;       // Tiles a smoothed path may skip in one straight line.
    const auto& c = cell;
    const int w = c.width, h = c.height;
    const int sx = int(std::floor(origin.x)), sy = int(std::floor(origin.y));
    const int gx = int(std::floor(goal.x)), gy = int(std::floor(goal.y));
    if (sx < 0 || sy < 0 || sx >= w || sy >= h || gx < 0 || gy < 0 || gx >= w || gy >= h)
        return {};
    const auto* dest = c.tile(gx, gy);
    if (!dest || !footprintClear(c, closedTiles, goal, dest))
        return {};
    const bool anyClosed = !closedTiles.empty();
    const auto open = [&](int x, int y) -> const Tile* {
        const auto* t = c.tile(x, y);
        return t && !t->solid && !(anyClosed && closedTiles[std::size_t(y * w + x)]) ? t : nullptr;
    };
    const auto nodes = static_cast<std::size_t>(w * h);
    if (nav.seen.size() < nodes)
    {
        nav.g.resize(nodes);
        nav.previous.resize(nodes);
        nav.seen.assign(nodes, 0);
        nav.closed.assign(nodes, 0);
        nav.footprintSearch.assign(nodes, 0);
        nav.footprintFlags.resize(nodes);
        nav.footprintLow.resize(nodes);
        nav.footprintHigh.resize(nodes);
        nav.search = 0;
    }
    if (++nav.search == 0)
    {
        std::fill(nav.seen.begin(), nav.seen.end(), 0);
        std::fill(nav.closed.begin(), nav.closed.end(), 0);
        std::fill(nav.footprintSearch.begin(), nav.footprintSearch.end(), 0);
        nav.search = 1;
    }
    const std::uint32_t search = nav.search;
    const auto estimate = [&](int x, int y) {
        const double dx = std::abs(x - gx), dy = std::abs(y - gy);
        return RoadGreed * (std::max(dx, dy) + (std::sqrt(2.0) - 1) * std::min(dx, dy));
    };
    const int start = sy * w + sx, end = gy * w + gx;
    using QueueItem = std::pair<double, int>;
    std::priority_queue<QueueItem, std::vector<QueueItem>, std::greater<QueueItem>> queue;
    nav.seen[std::size_t(start)] = search;
    nav.g[std::size_t(start)] = 0;
    nav.previous[std::size_t(start)] = -1;
    queue.push({estimate(sx, sy), start});
    bool found = start == end;
    while (!queue.empty() && !found)
    {
        const int current = queue.top().second;
        queue.pop();
        if (nav.closed[std::size_t(current)] == search)
            continue;
        if (current == end)
        {
            found = true;
            break;
        }
        nav.closed[std::size_t(current)] = search;
        ++expanded;
        const int x = current % w, y = current / w;
        const auto* tile = c.tile(x, y);
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
            {
                if (!dx && !dy)
                    continue;
                const int nx = x + dx, ny = y + dy;
                if (nx < 0 || ny < 0 || nx >= w || ny >= h)
                    continue;
                const int next = ny * w + nx;
                if (nav.closed[std::size_t(next)] == search)
                    continue;
                const auto* nt = open(nx, ny);
                if (!nt || !stepAllowed(tile, *nt))
                    continue;
                if (dx && dy)
                {
                    // The diagonal's corners: both tiles beside it open, and stepped to from here.
                    const auto *a = open(x, ny), *b = open(nx, y);
                    if (!a || !b || !stepAllowed(tile, *a) || !stepAllowed(tile, *b))
                        continue;
                }
                const double cost = std::hypot(dx, dy) * pathWeight(*nt, true) + std::abs(nt->height - tile->height) * .3;
                const double through = nav.g[std::size_t(current)] + cost;
                if (nav.seen[std::size_t(next)] != search || through + Epsilon < nav.g[std::size_t(next)])
                {
                    nav.seen[std::size_t(next)] = search;
                    nav.g[std::size_t(next)] = through;
                    nav.previous[std::size_t(next)] = current;
                    queue.push({through + estimate(nx, ny), next});
                }
            }
    }
    if (!found)
        return {};
    std::vector<Vec2> path;
    for (int i = end; i != start; i = nav.previous[std::size_t(i)])
    {
        if (i < 0)
            return {};
        if (i != end)
            path.push_back({i % w + .5, i / w + .5});
    }
    std::reverse(path.begin(), path.end());
    path.push_back(goal);
    if (!allowClosed && path.size() > 1)
        smoothPath(c, closedTiles, origin, path, true, RoadLookahead);
    return path;
}

Result World::move(const std::string& id, double dx, double dy)
{
    auto* a = entity(id);
    if (!a)
        return {false, "Unknown actor.", {}};
    if (a->dead)
        return {false, "You are dead.", {}};
    if (!finite({dx, dy}))
        return {false, "Movement must be finite.", {}};
    if (!issuingTravel_ && length({dx, dy}) > Epsilon)
        cancelTravel(id);
    else if (!issuingTravel_ && travelState(id).active)
        return {true, "Travel continues.", {}};
    a->path.clear();
    crossClickGoals_.erase(id);
    pendingPortals_.erase(id);
    a->input = length({dx, dy}) > 1.0 ? normalized({dx, dy}) : Vec2{dx, dy};
    if (length(a->input) > Epsilon)
    {
        a->turning = false;
        prepareMovement(*a);
    }
    else
        a->velocity = {};
    a->transitioned = false;
    return {true, "Movement accepted.", {}};
}
void World::setClientWalks(const std::string& id, bool on)
{
    auto* a = entity(id);
    if (!a || a->npc || a->clientWalks == on)
        return;
    a->clientWalks = on;
    a->input = {};
    a->path.clear();
    a->velocity = {};
    a->poseBudget = 0;
    a->poseRefilled = -1;
    a->poseStrikes = 0;
}

World::PoseCheck World::placeByClient(const std::string& id, std::uint32_t seq, double x, double y, double facing, double ix, double iy)
{
    PoseCheck r;
    auto* a = entity(id);
    if (!a || a->npc || a->dead || !a->clientWalks)
    {
        r.reason = "not walking freely";
        return r;
    }
    if (seq <= a->poseSeq)
    {
        r.accepted = true;                         // Already had: late or repeated.
        return r;
    }
    const auto refuse = [&](const char* why) {
        ++a->poseStrikes;
        r.reason = why;
        return r;
    };
    const auto* c = cell(a->cellId);
    const Vec2 to{x, y};
    if (!c || !finite(to) || !std::isfinite(facing))
        return refuse("not a place");
    if (a->postureRemaining > 0 || a->posture == "sitting" || a->posture == "lying" || a->posture == "rising")
        return refuse("not on its feet");
    if (travelState(id).active)
        return refuse("travelling");
    const auto* startTile = c->tile(int(std::floor(a->position.x)), int(std::floor(a->position.y)));
    const auto* endTile = c->tile(int(std::floor(to.x)), int(std::floor(to.y)));
    if (!startTile || !endTile)
        return refuse("off the ground");
    // The most generous speed the ground allows between the two (the easier tile), in this weather.
    const double speed = step::groundSpeed(paceSpeed(*a), std::min(startTile->movementCost, endTile->movementCost),
                                           a->posture == "crouching", false, environmentAt(c->id, a->position).movement);
    const double cap = speed * PoseMargin * .5 + PoseSlack;
    if (a->poseRefilled < 0)
        a->poseBudget = cap;
    else
        a->poseBudget = std::min(cap, a->poseBudget + speed * PoseMargin * std::max(0.0, time_ - a->poseRefilled));
    a->poseRefilled = time_;
    const double moved = distance(a->position, to);
    if (moved > a->poseBudget + .05)
        return refuse("farther than it could go");
    const auto start = groundOf(*startTile);
    const WalkingGrid grid(*this, *c);
    if (!step::passable(grid, {to.x, to.y}, &start))
        return refuse("not a place it can stand");
    // The way there: straight, or (as walking slides along a wall) along one axis and then the other.
    const auto clear = [&](std::initializer_list<Vec2> corners) {
        Vec2 from = a->position;
        for (const Vec2 next : corners)
        {
            const int steps = std::max(1, int(std::ceil(distance(from, next) / .2)));
            for (int i = 1; i <= steps; ++i)
            {
                const Vec2 p{from.x + (next.x - from.x) * i / steps, from.y + (next.y - from.y) * i / steps};
                const auto* under = c->tile(int(std::floor(from.x)), int(std::floor(from.y)));
                const auto ground = under ? groundOf(*under) : step::Ground{};
                if (!step::passable(grid, {p.x, p.y}, under ? &ground : nullptr))
                    return false;
            }
            from = next;
        }
        return true;
    };
    if (!clear({to}) && !clear({Vec2{to.x, a->position.y}, to}) && !clear({Vec2{a->position.x, to.y}, to}))
        return refuse("through something solid");
    const Vec2 was = a->position;
    a->facing = std::remainder(facing, 2.0 * Pi);
    a->turning = false;
    a->input = {};
    a->poseBudget -= moved;
    a->clientMoved += moved;
    const double since = a->lastPoseAt < 0 ? .05 : std::max(.05, time_ - a->lastPoseAt);
    a->velocity = {(to.x - was.x) / since, (to.y - was.y) / since};
    a->lastPoseAt = time_;
    a->poseSeq = seq;
    a->poseStrikes = 0;
    a->transitioned = false;
    r.accepted = true;
    // Heading into a door or over an edge: through it, as the server's own walking would take it, judged (as
    // walking judges it) from where the wolf was toward where it is going.
    const Vec2 heading = normalized({ix, iy});
    if (finite(heading) && length(heading) > Epsilon)
    {
        const double travel = speed * .05;
        double movedTime = 0;
        if (throughDoor(*a, *c, heading, {to.x + heading.x * travel, to.y + heading.y * travel}, travel, speed, movedTime))
        {
            r.crossed = true;
            a->poseBudget = 0;
            a->poseRefilled = -1;
            return r;
        }
    }
    a->position = to;
    return r;
}

bool World::pursued(const std::string& id) const
{
    for (const auto& [guard, whom] : pursuits_)
        if (whom == id)
            return true;
    return false;
}

bool World::foughtWithin(const std::string& id, double seconds) const
{
    for (const auto& [pair, open] : fights_)
        if (time_ - open.second <= seconds)
        {
            const auto bar = pair.find('|');
            if (pair.compare(0, bar, id) == 0 || pair.compare(bar + 1, std::string::npos, id) == 0)
                return true;
        }
    return false;
}

bool World::offendedWithin(const std::string& id, double seconds) const
{
    for (auto it = crime_.incidents.rbegin(); it != crime_.incidents.rend(); ++it)
    {
        if (time_ - it->time > seconds)
            break;
        if (it->offender == id)
            return true;
    }
    return false;
}

Result World::setDead(const std::string& id, bool dead)
{
    auto* a = entity(id);
    if (!a)
        return {false, "Unknown actor.", {}};
    if (a->dead == dead)
        return {false, dead ? a->name + " is already dead." : a->name + " is not dead.", {}};
    stop(id);
    a->dead = dead;
    a->posture = dead ? "lying" : "standing";
    a->postureTarget.clear();
    a->postureRemaining = 0;
    a->state = dead ? "dead" : "";
    a->activity = dead ? "dead" : "";
    a->typing = false;
    recordEvent({dead ? "death" : "revival", id, {}, {}, 0, 0, {}, 0, 0, {}});
    if (a->npc || society_.account(id))
    {
        if (dead)
        {
            const auto world = careerWorld();
            careerNotes(society_.died(id, calendarDays_, &world));
        }
        else
            careerNotes(society_.revived(id));
        if (dead)
            // Those who were close grieve: the family for days, friends a little while.
            for (const auto& [otherId, other] : entities_)
            {
                if (otherId == id || other.dead || !other.npc)
                    continue;
                const auto* b = bonds_.find(otherId, id);
                const bool kin = society_.family(otherId, id);
                if (kin || (b && (b->affinity >= 20 || b->familiarity >= 40)))
                {
                    society_.mourn(otherId, id, calendarDays_ + (kin ? 5 : 2));
                    recordEvent({"mourning", otherId, id, {}, 0, 0, {}, 0, 0, kin ? "family" : "friend"});
                }
            }
    }
    return {true, dead ? a->name + " is dead." : a->name + " lives again.", {}};
}

Result World::adoptResident(const World& candidate, const std::string& id)
{
    const auto* spec = candidate.society_.spec(id);
    const auto it = entities_.find(id);
    if (it != entities_.end() && !it->second.npc)
        return {false, "That is a player character, not an NPC.", {}};
    if (!society_.adoptResident(candidate.society_, id))
        return {false, "No such NPC.", {}};
    if (!spec)
    {
        // Gone from the world, or unplaced (doc 66, 2): no body either way; an unplaced NPC is still in the roster.
        const auto* away = candidate.society_.unplaced(id);
        const std::string name = it != entities_.end() ? it->second.name : away ? away->name : id;
        if (it != entities_.end())
            entities_.erase(it);
        index_.dirty = true;
        pendingPortals_.erase(id);
        travels_.erase(id);
        if (!away)
            bonds_.forget(id);
        return {true, away ? name + " is unplaced: off the map until given a home." : name + " has left the world.", {}};
    }
    const auto* fresh = candidate.entity(id);
    if (!fresh)
        return {false, "The candidate world has no body for " + id + ".", {}};
    if (it == entities_.end())
    {
        // A newcomer, or an unplaced NPC given a home (doc 66, 2): they arrive at home, whatever the hour.
        auto e = *fresh;
        e.cellId = spec->home.cell;
        e.position = {spec->home.x, spec->home.y};
        entities_[id] = std::move(e);
        index_.dirty = true;
        return {true, spec->name + " has joined the world.", {}};
    }
    auto& e = it->second;
    e.name = fresh->name;
    e.description = fresh->description;
    e.appearance = fresh->appearance;
    e.speakingColor = fresh->speakingColor;
    if (!e.dead)
    {
        e.activity = fresh->activity;
        stop(id);                                   // Re-plan with the new schedule and places.
    }
    return {true, spec->name + " is updated.", {}};
}

void World::adoptLayers(const World& candidate)
{
    society_.adoptLayers(candidate.society_);
}

void World::adoptFactions(const World& candidate)
{
    factions_ = candidate.factions_;
    for (auto& [id, place] : cells_)
    {
        const auto* other = candidate.cell(id);
        place.factionClaims = other ? other->factionClaims : std::vector<std::string>{};
    }
}

void World::holdForScene(const std::string& id)
{
    if (auto* viewer = entity(id))
        viewer->sceneHoldTick = ticks_ + 1;
    stop(id);
    setClientWalks(id, false);
    if (auto* fight = battleFor(id))
        if (auto* fighter = fight->fighter(id))
        {
            fighter->walk.clear();
            fighter->plan = {};
        }
}

Result World::stop(const std::string& id)
{
    auto* a = entity(id);
    if (!a)
        return {false, "Unknown actor.", {}};
    if (!issuingTravel_)
        cancelTravel(id);
    a->path.clear();
    crossClickGoals_.erase(id);
    a->input = {};
    a->velocity = {};
    pendingPortals_.erase(id);
    return {true, "Stopped.", {}};
}
Result World::setPace(const std::string& id, int pace)
{
    auto* a = entity(id);
    if (!a)
        return {false, "Unknown actor.", {}};
    if (pace < 0 || pace > 10)
        return {false, "Pace must be a notch from 0 to 10.", {}};
    a->pace = pace;
    return {true, std::string("Travel pace: ") + paceName(pace) + " (" + std::to_string(pace) + "/10).", {}};
}
Result World::face(const std::string& id, double x, double y)
{
    auto* a = entity(id);
    if (!a || !finite({x, y}))
        return {false, "Invalid facing target.", {}};
    if (length(a->input) > Epsilon || !a->path.empty() || length(a->velocity) > Epsilon || pendingPortals_.count(id))
        return {false, "Stop moving to face a point.", {}};
    if (!issuingTravel_)
        cancelTravel(id);
    if (distance(a->position, {x, y}) > Epsilon)
    {
        a->turnTarget = std::atan2(y - a->position.y, x - a->position.x);
        a->turning = std::abs(std::remainder(a->turnTarget - a->facing, 2.0 * Pi)) > Epsilon;
    }
    return {true, "Turning toward that direction.", {}};
}
void World::prepareMovement(Entity& a)
{
    if (a.downedLeft > 0)
        return;                                     // Downed: it crawls, lying down (doc 33).
    // Repeated held input must not restart an in-progress rise.
    if (a.posture == "sitting" || a.posture == "lying")
    {
        a.postureRemaining = a.posture == "sitting" ? .65 : .45;
        a.postureTarget = a.posture == "sitting" ? "standing" : "crouching";
        a.posture = "rising";
        a.velocity = {};
    }
}
Result World::setPosture(const std::string& id, const std::string& posture)
{
    auto* a = entity(id);
    if (!a || !stablePosture(posture))
        return {false, "Invalid posture.", {}};
    stop(id);
    if (a->sceneDirected && a->offstage)
    {
        // Offstage residents skip the animation integrator, as when their schedule settles them to sleep.
        settle(*a, posture.c_str());
        return {true, "Posture changed.", {}};
    }
    if ((a->posture == "rising" && a->postureTarget == posture) || a->posture == posture)
        return {true, a->posture == "rising" ? "Already changing posture." : "Posture unchanged.", {}};
    double duration = 0.0;
    if (posture == "standing")
        duration = a->posture == "lying" ? 1.0 : a->posture == "crouching" ? .5 : .65;
    else if (posture == "crouching")
        duration = a->posture == "lying" ? .45 : a->posture == "sitting" ? .65 : 0.0;
    a->postureRemaining = duration;
    a->postureTarget = duration > 0.0 ? posture : std::string{};
    a->posture = duration > 0.0 ? "rising" : posture;
    return {true, duration > 0.0 ? "Changing posture." : "Posture changed.", {}};
}
Result World::moveTo(const std::string& id, double x, double y)
{
    auto* a = entity(id);
    if (!a || !finite({x, y}))
        return {false, "Invalid destination.", {}};
    if (a->dead)
        return {false, "You are dead.", {}};
    const auto* c = cell(a->cellId);
    if (!c)
        return {false, "Missing cell.", {}};
    if (!issuingTravel_)
        cancelTravel(id);
    crossClickGoals_.erase(id);
    a->input = {};
    a->path.clear();
    a->velocity = {};
    a->transitioned = false;
    a->turning = false;
    pendingPortals_.erase(id);
    Vec2 requested{x, y};
    Vec2 goal = requested;
    const Door* exit = nullptr;
    // A click on the ground round an outdoor cell (doc 70): the neighbours' own ground, drawn on past the seam (doc 80).
    const bool fringeClick = c->outdoors && (x < 0 || y < 0 || x >= c->width || y >= c->height);
    // A click on, or just beyond, a boundary portal expresses a crossing. (Not a click carried on over a seam just
    // crossed: a spot by the edge it came over is where it is going, not back.)
    static const std::vector<Door*> noDoors;
    for (const Door* door : onwardClick_ ? noDoors : doorsIn(a->cellId))
    {
        const auto& d = *door;
        if (!d.boundary)
            continue;
        const bool horizontal =
            d.edge == 'N' || d.edge == 'S' || (d.edge == '-' && (d.position.y < 1 || d.position.y > c->height - 1));
        const double lateral = horizontal ? x : y;
        const double anchor = horizontal ? d.position.x : d.position.y;
        const bool along = d.passage ? std::floor(lateral) == std::floor(anchor) : std::abs(lateral - anchor) < .48;
        const bool edge = d.edge == 'N'   ? y <= 1
                          : d.edge == 'S' ? y >= c->height - 1
                          : d.edge == 'W' ? x <= 1
                          : d.edge == 'E'
                              ? x >= c->width - 1
                              : (d.position.y < 1 && y <= 1) || (d.position.y > c->height - 1 && y >= c->height - 1) ||
                                    (d.position.x < 1 && x <= 1) || (d.position.x > c->width - 1 && x >= c->width - 1);
        if (along && edge)
        {
            exit = &d;
            goal = d.position;
            break;
        }
    }
    // The fringe is real neighbouring ground: a click there walks to a seam the wolf can reach that leads on to the
    // clicked tile (planSeamClick), and on to it after the crossing; or says plainly why it can't be reached. (Just
    // beyond a door in the edge, a gate, it is that door, as above.)
    std::pair<std::string, Vec2> across;
    if (fringeClick && !(exit && !exit->passage))
    {
        const auto plan = planSeamClick(*a, *c, requested);
        if (!plan.seam)
            return {false, plan.problem, {}};
        exit = plan.seam;
        goal = plan.seam->position;
        if (!plan.next.empty())
            across = {plan.next, plan.onward};
    }
    // A click on a door itself, on its own tile (the user, 2026-11-14: "I can't click into a doorway"), walks into it as
    // the keys do (throughDoor): to the open ground beside it, then on into it, so an open doorway or stairs is gone
    // through and a closed door the wolf may open (not locked) is pushed open on arrival, even where the door stands in
    // a wall the route search won't enter. A click past a closed door still only goes as far as it; a locked one is
    // approached, as before.
    for (const Door* door : doorsIn(a->cellId))
        if (door->portal && !door->locked && (a->npc || !playerDoorLocked(*door, a->id)) &&
            !(door->passage && door->boundary) && cell(door->targetCell) &&
            std::floor(x) == std::floor(door->position.x) && std::floor(y) == std::floor(door->position.y) &&
            (!door->open || findPath(*a, goal).empty()))
        {
            const int dx = int(std::floor(door->position.x)), dy = int(std::floor(door->position.y));
            std::vector<Vec2> best;
            bool found = false;
            double shortest = 1e18;
            for (const auto& [sx, sy] : {std::pair{0, 1}, {0, -1}, {1, 0}, {-1, 0}})
            {
                const Vec2 beside{dx + sx + .5, dy + sy + .5};
                if (!passable(a->cellId, beside, c->tile(dx + sx, dy + sy)))
                    continue;
                const bool there = distance(a->position, beside) < .05;
                auto route = there ? std::vector<Vec2>{} : findPath(*a, beside);
                if (!there && route.empty())
                    continue;
                double length = 0;
                Vec2 from = a->position;
                for (const auto& p : route)
                    length += distance(from, p), from = p;
                if (length < shortest)
                    shortest = length, best = std::move(route), found = true;
            }
            if (!found)
                break;
            best.push_back(door->position);
            a->path = std::move(best);
            prepareMovement(*a);
            return {true, "Heading through " + door->name + ".", door->id};
        }
    auto path = findPath(*a, goal);
    if (path.empty())
    {
        auto permissive = findPath(*a, goal, true);
        Vec2 from = a->position;
        for (const auto& p : permissive)
        {
            // Each step is judged from the one before it: on slopes and stairs the ground changes along the way.
            const auto* t = c->tile(int(from.x), int(from.y));
            from = p;
            if (!passable(a->cellId, p, t))
            {
                for (const Door* d : doorsIn(a->cellId))
                    if (!d->open && distance(d->position, p) < 1.1)
                    {
                        a->path = path;
                        if (!a->path.empty())
                            prepareMovement(*a);
                        return {true, "Approaching the closed " + d->name + ". Choose Open to continue.", d->id};
                    }
                break;
            }
            path.push_back(p);
        }
        // Said plainly (the user, 2026-11-20, of "No reachable route to that point"): ground nothing stands on, or
        // ground walled off from here.
        const bool blocked = !fringeClick && goal.x >= 0 && goal.y >= 0 && goal.x < c->width && goal.y < c->height &&
                             regionMap(*c) && regionAt(*c, goal) < 0;
        return {false, blocked ? "That ground is blocked: nothing can stand there."
                               : "There is no way through to there from here: walls, water or rock stand between.", {}};
    }
    if (exit && exit->open)
    {
        Vec2 beyond = exit->position;
        if (exit->edge == 'N' || (exit->edge == '-' && exit->position.y < 1))
            beyond.y = -.15;
        else if (exit->edge == 'S' || (exit->edge == '-' && exit->position.y > c->height - 1))
            beyond.y = c->height + .15;
        else if (exit->edge == 'W' || (exit->edge == '-' && exit->position.x < 1))
            beyond.x = -.15;
        else
            beyond.x = c->width + .15;
        path.push_back(beyond);
    }
    a->path = std::move(path);
    if (!across.first.empty())
        crossClickGoals_[id] = across;
    prepareMovement(*a);
    return {true, "Following a route.", {}};
}

World::SeamPlan World::planSeamClick(const Entity& a, const Cell& c, Vec2 local) const
{
    // A click on the ground round the cell (doc 70; the whole screen is drawn since doc 80, so the next cell's ground is
    // there to click). Before (Ridgemere 3, the user 2026-11-20: "I couldn't path beyond the edge of a cell despite
    // seeing it"), the seam nearest the click sideways was taken whether the wolf could reach it or not (one in a walled
    // yard: "No reachable route"), and a click into the cell across a corner, where four meet, found no seam at all.
    // Now: every seam on the side(s) facing the click that leads on toward it -- into the cell clicked, or into the
    // cell beside that one, for a second crossing -- that stands in the wolf's own region (World::regionAt: joined
    // ground) and comes out where the clicked tile can be reached (when that cell's ground is in memory), nearest by
    // the way there and on; the route search then runs on the best few only.
    constexpr int Tries = 3;
    SeamPlan plan;
    const int band = Fringe::Band;
    if (local.x < -band || local.y < -band || local.x >= c.width + band || local.y >= c.height + band)
    {
        plan.problem = "That ground is too far past the edge to pick a way to. Walk nearer first.";
        return plan;
    }
    const Vec2 world{c.worldX + local.x, c.worldY + local.y};
    const auto holds = [&](const Cell& n) {
        return world.x >= n.worldX && world.y >= n.worldY && world.x < n.worldX + n.width && world.y < n.worldY + n.height;
    };
    const Cell* target = nullptr;
    for (const auto& b : besideCells(c.id))
        if (const auto* n = cell(b.id); n && holds(*n))
        {
            target = n;
            break;
        }
    if (!target)
    {
        plan.problem = "There is no ground there to walk on: that is past the edge of the land.";
        return plan;
    }
    const Vec2 there{world.x - target->worldX, world.y - target->worldY};
    // The clicked tile's joined ground in its own cell; -2 when that cell isn't in memory (nothing to check it by).
    const int goalRegion = regionMap(*target) ? regionAt(*target, there) : -2;
    if (goalRegion == -1)
    {
        plan.problem = "That ground is blocked: nothing can stand there.";
        return plan;
    }
    const int from = regionAt(c, a.position);
    struct Option
    {
        const Door* seam;
        const Cell* next;
        double estimate;
    };
    std::vector<Option> options;
    std::map<const Cell*, std::set<int>> onToGoal;  // A cell's regions with a seam on into the clicked tile's (a corner).
    bool anySeam = false;
    for (const Door* door : doorsIn(c.id))
    {
        const auto& d = *door;
        if (!d.boundary || !d.passage || !d.open)
            continue;
        const bool facing = d.edge == 'N' ? local.y < 0 : d.edge == 'S' ? local.y >= c.height :
                            d.edge == 'W' ? local.x < 0 : d.edge == 'E' ? local.x >= c.width : false;
        const auto* next = facing ? cell(d.targetCell) : nullptr;
        if (!next || !next->outdoors || std::abs(next->worldZ - c.worldZ) > .01)
            continue;
        const bool direct = next == target;
        // Round a corner: the clicked tile lies in the ground round the next cell, past its own edge.
        if (!direct && (world.x < next->worldX - band || world.y < next->worldY - band ||
                        world.x >= next->worldX + next->width + band || world.y >= next->worldY + next->height + band))
            continue;
        anySeam = true;
        if (from >= 0 && regionAt(c, d.position) != from)
            continue;                               // Not to be reached from here: a walled yard, the far bank.
        if (goalRegion >= 0)
        {
            if (direct)
            {
                if (regionAt(*target, d.arrival) != goalRegion)
                    continue;                       // It comes out where the clicked tile can't be reached.
            }
            else if (regionMap(*next))
            {
                auto [ways, fresh] = onToGoal.try_emplace(next);
                if (fresh)
                    for (const Door* on : doorsIn(next->id))
                        if (on->boundary && on->passage && on->open && on->targetCell == target->id &&
                            regionAt(*target, on->arrival) == goalRegion)
                            ways->second.insert(regionAt(*next, on->position));
                if (!ways->second.count(regionAt(*next, d.arrival)))
                    continue;
            }
        }
        const Vec2 seamAt{c.worldX + d.position.x, c.worldY + d.position.y};
        options.push_back({&d, next, distance(a.position, d.position) + distance(seamAt, world)});
    }
    if (options.empty())
    {
        plan.problem = anySeam ? "There is no way through to there from here: walls, water or rock stand between."
                               : "There is no way across to that ground from this side.";
        return plan;
    }
    const auto best = options.begin() + std::min<std::ptrdiff_t>(Tries, std::ptrdiff_t(options.size()));
    std::partial_sort(options.begin(), best, options.end(),
                      [](const Option& l, const Option& r) { return l.estimate < r.estimate; });
    const Option* chosen = &options.front();
    for (auto it = options.begin(); it != best; ++it)
        if (distance(a.position, it->seam->position) < .05 || !findPath(a, it->seam->position).empty())
        {
            chosen = &*it;
            break;
        }
    plan.seam = chosen->seam;
    const Vec2 onward{world.x - chosen->next->worldX, world.y - chosen->next->worldY};
    // A click just over the border names the crossing itself: the wolf stops where it comes out.
    const double inward = chosen->seam->edge == 'N' ? chosen->next->height - onward.y : chosen->seam->edge == 'S' ? onward.y :
                          chosen->seam->edge == 'W' ? chosen->next->width - onward.x : onward.x;
    if (chosen->next != target || inward >= 1)
    {
        plan.next = chosen->next->id;
        plan.onward = onward;
    }
    return plan;
}

void World::transition(Entity& a, const Door& d)
{
    index_.dirty = true;
    if (const auto* held = custodyOf(a.id); held && d.targetCell != held->cell)
    {
        if (!a.npc)
            notice(a.id, "The door is barred. The watch holds you here a while yet.");
        stop(a.id);
        return;
    }
    // A place a Chapter rents is locked to all but its members and guests (Docs/Design/32, 5.2).
    if (!a.npc && mayEnter && !mayEnter(a.id, d.targetCell))
    {
        notice(a.id, "The door is locked.");
        stop(a.id);
        return;
    }
    if (!a.npc && beforeDoorTransition && beforeDoorTransition(a.id, d))
        return;
    if (!ensureLoaded(d.targetCell).ok)
        return;
    const auto* destination = cell(d.targetCell);
    if (!destination)
        return;
    const auto click = crossClickGoals_.find(a.id);
    const bool goOn = click != crossClickGoals_.end() && click->second.first == d.targetCell;
    const Vec2 onward = goOn ? click->second.second : Vec2{};
    crossClickGoals_.erase(a.id);
    Vec2 arrival = d.arrival;
    if (d.passage && d.boundary && d.edge != '-')
    {
        // Retain the lateral crossing coordinate, not the center of each
        // authoring tile. Never copy an unsafe offset into the destination.
        if (d.edge == 'N' || d.edge == 'S')
            arrival.x += a.position.x - d.position.x;
        else
            arrival.y += a.position.y - d.position.y;
        const auto* anchor = destination->tile(int(d.arrival.x), int(d.arrival.y));
        if (!anchor || !passable(d.targetCell, arrival, anchor))
            arrival = d.arrival;
    }
    a.cellId = d.targetCell;
    a.position = arrival;
    a.velocity = {};
    a.input = {};
    a.path.clear();
    a.turning = false;
    pendingPortals_.erase(a.id);
    a.transitioned = true;
    if (!a.npc)
        observe(a.id);
    if (goOn)
    {
        // On to the clicked tile: in this cell, or past its edge again (a click round a corner: planSeamClick).
        const bool was = std::exchange(onwardClick_, true);
        const auto result = moveTo(a.id, onward.x, onward.y);
        onwardClick_ = was;
        if (!result.ok)
            notice(a.id, result.message);
    }
}

void World::setStoryOpenDoors(const std::set<std::string>& ids)
{
    storyOpenDoors_.clear();
    for (const auto& id : ids)
        if (const auto it = doors_.find(id); it != doors_.end() && !privateHome(it->second))
        {
            storyOpenDoors_.insert(id);
            if (!it->second.linkedDoor.empty())
                storyOpenDoors_.insert(it->second.linkedDoor);
        }
}

bool World::privateHome(const Door& d) const
{
    // (The interior behind it: the side that is indoors, with every room its stairs, passages and inner doors reach
    // without going out of doors (none of those is ever locked to wolves): a lodging house's empty ground floor is the
    // way into the homes above it, and a shop's flat is up the stairs from its work.)
    const auto* there = cell(d.targetCell);
    const auto* here = cell(d.cellId);
    const std::string inside = there && !there->outdoors ? d.targetCell : here && !here->outdoors ? d.cellId : std::string();
    if (inside.empty())
        return false;
    std::set<std::string> rooms{inside};
    for (std::vector<std::string> todo{inside}; !todo.empty();)
    {
        const auto room = todo.back();
        todo.pop_back();
        for (const auto* p : doorsIn(room))
            if (const auto* next = cell(p->targetCell); next && !next->outdoors && rooms.insert(p->targetCell).second)
                todo.push_back(p->targetCell);
    }
    bool home = false;
    for (const auto& r : society_.authored().residents)
    {
        if (rooms.count(r.work.cell))
            return false;
        home = home || rooms.count(r.home.cell);
    }
    for (const auto& position : society_.positions())
        if (rooms.count(position.work.cell))
            return false;
    // (A resident who has moved house lives where their life says.)
    for (const auto& [id, life] : society_.state().residents)
        home = home || rooms.count(life.homeCell);
    return home;
}

bool World::playerDoorLocked(const Door& d, const std::string& who) const
{
    // (A door a live story holds open, doc 86: open to wolves while it holds it.)
    if (!storyOpenDoors_.empty() && storyOpenDoors_.count(d.id))
        return false;
    if (!who.empty() && allowStoryDoor && allowStoryDoor(who, d.targetCell))
        return false;
    // Wilderness exploration ruins, hideaways, and vaults (exp_int_*) use their own d.locked state, never shop hours.
    if (d.targetCell.rfind("exp_int_", 0) == 0)
        return false;
    // The authored city and cn_ community interiors share the same public-door
    // rule.  The outward door remains usable when a shop's shift ends.
    if ((d.cellId.rfind("w_ridgemere_", 0) != 0 && d.targetCell.rfind("cn_", 0) != 0) ||
        !d.portal || d.boundary || !cell(d.cellId) || !cell(d.cellId)->outdoors ||
        !cell(d.targetCell) || cell(d.targetCell)->outdoors)
        return false;
    const auto& name = cell(d.targetCell)->name;
    const auto endsIn = [&](const std::string& suffix) {
        return d.targetCell.size() >= suffix.size() &&
               d.targetCell.compare(d.targetCell.size() - suffix.size(), suffix.size(), suffix) == 0;
    };
    if (endsIn("_inn") || endsIn("_alehouse") || endsIn("_tavern") ||
        d.targetCell == "r2_the_knucklebones" || d.targetCell == "r2_the_administrative_wing" ||
        d.targetCell == "r2_the_antechamber" ||
        d.targetCell == "r2_the_keep" || d.targetCell == "rm_the_watch_house" ||
        d.targetCell == "rm_the_harbourmaster_s_office" || d.targetCell == "r2_the_records_office" ||
        d.targetCell == "r2_the_cathedral_of_ridgemere" || d.targetCell == "r2_the_cathedral_of_ridgemere_crypt" ||
        d.targetCell == "warden_outpost_hall" || d.targetCell == "wildwood_trackers_lodge")
        return false;
    // Abbey infirmaries, Houses of Mending, healers, and apothecaries keep their doors open day and night
    // so injured wolves arriving after dark can always get tended!
    if (d.targetCell == "rm_the_house_of_mending" || d.targetCell == "rm_the_sump_infirmary" ||
        d.targetCell == "rm_hollis_physic" || d.targetCell == "r2_the_abbey_infirmary" ||
        name.find("Infirmary") != std::string::npos || name.find("Mending") != std::string::npos ||
        name.find("Healer") != std::string::npos || name.find("Physic") != std::string::npos ||
        name.find("Apothecary") != std::string::npos)
        return false;
    const double hour = std::fmod(calendarDays_ * 24., 24.);
    for (const auto& position : society_.positions())
    {
        if (position.role != "merchant" || position.work.cell != d.targetCell)
            continue;
        if (name.find("Inn") != std::string::npos ||
            name.find("Tavern") != std::string::npos ||
            name.find("Alehouse") != std::string::npos ||
            position.title.find("taproom") != std::string::npos ||
                             position.title.find("keeping the inn") != std::string::npos ||
                             position.title.find("lodging") != std::string::npos)
            return false;
        const double start = position.startHour, end = position.endHour;
        if (start < end ? (hour >= start && hour < end) : (hour >= start || hour < end))
            return false;
    }
    return true;
}

Result World::interact(const std::string& id, const std::string& target, const std::string& verb)
{
    auto* a = entity(id);
    if (!a)
        return {false, "Unknown actor.", target};
    const auto di = doors_.find(target);
    if (di != doors_.end())
    {
        auto& d = di->second;
        if (d.passage && d.boundary)
            return {false, "That seam is crossed by movement, not interaction.", target};
        // A player looks at whatever its screen shows (doc 80); to use a thing it must still have a clear line to it,
        // as an NPC must to see it at all.
        if (d.cellId != a->cellId || (a->npc ? !visiblePoint(*a, d.position) : !onScreen(*a, d.position)))
            return {false, "You cannot see that here.", target};
        const bool locked = d.locked || (!a->npc && playerDoorLocked(d, a->id));
        if (verb == "inspect")
            return {true, d.name + (locked ? " is locked." : d.open ? " is open." : " is closed."), target};
        if (distance(a->position, d.position) > d.reach)
            return {false, "Move closer to " + d.name + ".", target};
        if (!a->npc && !visiblePoint(*a, d.position))
            return {false, "You cannot reach that from here.", target};
        if (verb == "knock")
            return {true, "You knock against " + d.name + ".", target};
        if (verb == "listen")
            return {true,
                    d.open ? "Sounds drift through the opening." : "Muted sounds pass through the closed barrier.",
                    target};
        if (verb == "open" || (verb == "enter" && d.portal && d.open))
        {
            if (locked)
            {
                if (!a->npc && storyListens("door locked"))   // (Doc 85, Phase 8: a story's watched doors.)
                    recordEvent({"door locked", id, d.id, d.cellId, 0, 0, {}, 0, 0, d.name});
                return {false, "It is locked.", target};
            }
            if (!d.open && !a->npc && storyListens("door opened"))
                recordEvent({"door opened", id, d.id, d.cellId, 0, 0, {}, 0, 0, d.name});
            d.open = true;
            if (!d.linkedDoor.empty() && doors_.count(d.linkedDoor))
                doors_.at(d.linkedDoor).open = true;
            // Opening the barrier named by a journey is the requested manual
            // intervention, not a replacement movement command. The ordinary
            // local-click rule still stops and requires a new destination.
            const auto travel = travels_.find(id);
            const bool continueTravel =
                travel != travels_.end() && travel->second.active && travel->second.nextDoor == target;
            const bool wasIssuingTravel = issuingTravel_;
            issuingTravel_ = issuingTravel_ || continueTravel;
            stop(id);
            issuingTravel_ = wasIssuingTravel;
            if (d.portal)
            {
                prepareMovement(*a);
                if (a->postureRemaining > Epsilon)
                {
                    pendingPortals_[id] = target;
                    return {true, "Changing posture before entering " + cells_.at(d.targetCell).name + ".", target};
                }
                transition(*a, d);
                return {true, "You enter " + cells_.at(d.targetCell).name + ".", target};
            }
            return {true,
                    "You open " + d.name +
                        (continueTravel ? ". Your journey can continue." : ". Choose a new destination to continue."),
                    target};
        }
        if (verb == "close")
        {
            if (d.passage || d.id.find("stairs_") == 0)
                return {false, "The steps have no door to close.", target};
            for (const auto& e : entities_)
                if (e.second.cellId == d.cellId && doorCovers(d, e.second.position))
                    return {false, "Someone is crossing the threshold.", target};
            if (!d.linkedDoor.empty())
            {
                const auto& other = doors_.at(d.linkedDoor);
                for (const auto& e : entities_)
                    if (e.second.cellId == other.cellId && doorCovers(other, e.second.position))
                        return {false, "Someone is crossing the far threshold.", target};
            }
            if (d.open && !a->npc && storyListens("door closed"))
                recordEvent({"door closed", id, d.id, d.cellId, 0, 0, {}, 0, 0, d.name});
            d.open = false;
            if (!d.linkedDoor.empty() && doors_.count(d.linkedDoor))
                doors_.at(d.linkedDoor).open = false;
            stop(id);
            return {true, "You close " + d.name + ".", target};
        }
        return {false, "That action is unavailable.", target};
    }
    const auto* other = entity(target);
    if (other && verb == "inspect" && !a->npc && shownAcross(id, target))
        return {true,
                other->name + ": " + other->description + " Currently " + other->posture + (other->state.empty() ? "." : "; " + other->state),
                target};
    if (other && (a->npc ? visionClarity(id, target) > 0.0 : shown(id, target)))
    {
        if (verb == "inspect")
            return {true,
                    other->name + ": " + other->description + " Currently " + other->posture +
                        (other->state.empty() ? "." : "; " + other->state),
                    target};
        if (verb == "speak")
            return {true, "Address " + other->name + " in your roleplay post.", target};
    }
    return {false, "No available interaction with that target.", target};
}

std::vector<std::string> World::actions(const std::string& id, const std::string& target) const
{
    const auto* a = entity(id);
    if (!a)
        return {};
    const auto* d = door(target);
    if (d && !(d->passage && d->boundary) && d->cellId == a->cellId &&
        (a->npc ? visiblePoint(*a, d->position) : onScreen(*a, d->position)))
    {
        std::vector<std::string> out{"inspect"};
        if (distance(a->position, d->position) <= d->reach && (a->npc || visiblePoint(*a, d->position)))
        {
            out.push_back("listen");
            if (!d->passage && d->id.find("stairs_") != 0)
                out.push_back("knock");
            if (d->locked || (!a->npc && playerDoorLocked(*d, a->id)))
                return out;
            if (!d->open)
                out.push_back("open");
            else
            {
                if (d->portal)
                    out.push_back("enter");
                if (!d->passage && d->id.find("stairs_") != 0)
                    out.push_back("close");
            }
        }
        return out;
    }
    const auto* e = entity(target);
    if (e && (a->npc ? visionClarity(id, target) > 0.0 : shown(id, target)))
        return {"inspect", "speak"};
    if (e && shownAcross(id, target))
        return {"inspect"};                         // (Past a seam: to be looked at, doc 80.)
    return {};
}

// Bodies keep any two walkers a body's width apart (step::BodyRadius, separate()), and a walker passes a turn of its
// path only on reaching it, heading straight for it. So of several making for the same turn at once (the tile a seam is
// crossed by, a corner of a street) only one could ever stand on it, and the rest pressed round it; and two coming head
// on along one line (a street's row of tile middles) pushed each other straight back. Either way they held one another
// for good, a knot at a seam or a pair face to face, for game hours, while those caught went hungry (doc 64, Phase 13:
// the residents near players' bodies). So a walker that has come no nearer its next turn for a couple of seconds goes
// on to the turn after, within a tile of it; further off, a resident steps aside, a body's width to its right (or its
// left), and on from there. Only a resident, and only held by a body (pressed by one in the last moment: separate()):
// a player's path is its own to walk, and one stopped by the ground alone (a wall slides it, and its path is cleared)
// isn't held. On the last leg of its path it doesn't drop the turn (its goal), and steps aside only from one walking
// into it, face to face: queued behind one standing still (at a counter, in a doorway, behind its leader) it waits
// where it is; it shuffled from side to side every couple of seconds (the stage review, doc 64, Phase 13). What
// happens at the end of a path is for whoever sent it (a resident's own spot by a goal others share, a door's reach).
void World::heldOff(Entity& a)
{
    constexpr double HeldOff = 2.0;                 // Seconds without coming nearer.
    constexpr double Within = step::BodyRadius * 4; // Two bodies' widths: as far out as a knot round a turn holds anyone.
    constexpr double Headway = .01;                 // Nearer by less than this is not getting on.
    constexpr double Break = .25;                   // Not walking toward it for longer than this, it begins again.
    constexpr double Aside = step::BodyRadius * 2;
    constexpr double Pressed = 1.1;                 // Pressed this lately (a tick of a second at most since): held by a body.
    if (a.path.empty() || !a.npc)
        return;
    const Vec2 turn = a.path.front();
    const double off = distance(a.position, turn);
    const bool afresh = time_ - a.heldAt > Break || turn.x != a.heldTurn.x || turn.y != a.heldTurn.y;
    a.heldAt = time_;
    if (afresh || off < a.heldNearest - Headway)
    {
        a.heldTurn = turn;
        a.heldNearest = off;
        a.heldSince = time_;
        return;
    }
    if (time_ - a.heldSince < HeldOff || time_ - a.pressedAt > Pressed)
        return;
    a.heldSince = time_;                            // (Whatever it tries now has a couple of seconds of its own.)
    if (off <= Within)
    {
        // Its last turn, held off it this close: as near as it will get. The walk ends here, and whoever sent it
        // looks again from where it stands: a resident making for the ground in front of a door (to open it on
        // arrival) opens it from here, within reach, and goes through; one making for a spot others stand on takes
        // a spot of its own beside it. (A household setting off at once, pressed round the one tile in front of its
        // door, waited there for good, all day, in every town: Ridgemere 3, 2026-11-20.) Not an actor in a scene:
        // its director walks it.
        if (a.path.size() > 1)
            a.path.erase(a.path.begin());           // (The next turn is new: its clock begins next step.)
        else if (!a.sceneDirected)
            a.path.clear();
        return;
    }
    const auto* c = cell(a.cellId);
    const auto* here = c ? c->tile(int(std::floor(a.position.x)), int(std::floor(a.position.y))) : nullptr;
    if (!here || (a.path.size() == 1 && time_ - a.pressedByWalkerAt > Pressed))
        return;
    const Vec2 ahead{(turn.x - a.position.x) / off, (turn.y - a.position.y) / off};
    // (Its right as it faces, then its left: y runs south. In a lane a tile wide, half as far: two side by side fill
    // it, and pass.)
    for (const double by : {Aside, Aside / 2})
        for (const double side : {1.0, -1.0})
        {
            const Vec2 aside{a.position.x - ahead.y * side * by, a.position.y + ahead.x * side * by};
            if (passable(a.cellId, aside, here))
            {
                a.path.insert(a.path.begin(), aside);
                return;
            }
        }
}

void World::integrate(Entity& a, double dt)
{
    refreshLoad(a);                                 // (What it carries, before how fast it may go.)
    if (a.stamina <= Epsilon)
        a.exhausted = true;
    const double elapsed = dt;
    double movedTime = 0.0;
    const Vec2 origin = a.position;
    const auto originCell = a.cellId;
    bool walked = false;                            // (Along a path, this step: heldOff.)
    a.velocity = {};
    // A navigation step can consume several short waypoints. Account for
    // elapsed recovery exactly once, and charge only the time corresponding
    // to accepted translation, not a blocked input or a portal teleport.
    const auto advanceMotion = [&]() {
        // Standing still with nothing under way (most of those awake, most steps): nothing below would change.
        if (!a.turning && a.postureRemaining <= 0.0 && a.path.empty() && length(a.input) < Epsilon &&
            (pendingPortals_.empty() || !pendingPortals_.count(a.id)))
            return;
        const auto* c = cell(a.cellId);
        if (!c)
            return;
        if (a.turning)
        {
            const double difference = std::remainder(a.turnTarget - a.facing, 2.0 * Pi);
            const double turn = TurnSpeed * dt;
            if (std::abs(difference) <= turn + Epsilon)
            {
                a.facing = a.turnTarget;
                a.turning = false;
            }
            else
                a.facing = std::remainder(a.facing + std::copysign(turn, difference), 2.0 * Pi);
        }
        // Transition time consumes simulation time before any movement is allowed.
        if (a.postureRemaining > 0.0)
        {
            const double consumed = std::min(dt, a.postureRemaining);
            a.postureRemaining -= consumed;
            dt -= consumed;
            if (a.postureRemaining <= Epsilon)
            {
                a.postureRemaining = 0.0;
                a.posture = a.postureTarget;
                a.postureTarget.clear();
            }
            if (a.postureRemaining > 0.0)
                return;
        }
        const auto pending = pendingPortals_.find(a.id);
        if (pending != pendingPortals_.end())
        {
            const auto* d = door(pending->second);
            pendingPortals_.erase(pending);
            if (d && d->portal && d->open && (a.npc || !playerDoorLocked(*d, a.id)) && d->cellId == a.cellId &&
                distance(a.position, d->position) <= d->reach)
                transition(a, *d);
            return;
        }
        if (a.clientWalks)
            return;                                // Its client walks it (placeByClient).
        while (dt > Epsilon)
        {
            Vec2 direction = a.input;
            while (!a.path.empty() && distance(a.position, a.path.front()) < Epsilon)
                a.path.erase(a.path.begin());
            if (!a.path.empty())
                direction = normalized({a.path.front().x - a.position.x, a.path.front().y - a.position.y});
            if (length(direction) < Epsilon)
                return;
            a.turning = false;
            // Also cover authoritative scripts that assign an NPC path directly.
            prepareMovement(a);
            if (a.postureRemaining > 0.0)
                return;
            const auto* startTile = c->tile(int(a.position.x), int(a.position.y));
            if (!startTile)
                return;
            walked = walked || !a.path.empty();
            const double speed = a.downedLeft > 0 ? CrawlSpeed
                                                  : step::groundSpeed(paceSpeed(a), startTile->movementCost, a.posture == "crouching",
                                                                      a.npc, movementAt(c->id, a.position));
            double travel = speed * dt;
            if (!a.path.empty())
                travel = std::min(travel, distance(a.position, a.path.front()));
            const Vec2 delta{direction.x * travel, direction.y * travel};
            const Vec2 proposed{a.position.x + delta.x, a.position.y + delta.y};
            if (throughDoor(a, *c, direction, proposed, travel, speed, movedTime))
                return;
            bool blocked = false;
            const auto start = groundOf(*startTile);
            const auto slid = step::slide(WalkingGrid(*this, *c), {a.position.x, a.position.y}, {proposed.x, proposed.y}, &start, blocked);
            Vec2 accepted{slid.x, slid.y};
            if (blocked && length({accepted.x - a.position.x, accepted.y - a.position.y}) <= Epsilon &&
                !passable(a.cellId, a.position, startTile))
            {
                // Standing somewhere it may not stand (a corner it was let into before step::passable knew better,
                // in an older save), it can't step anywhere: back to the middle of its own tile, which is sound.
                const Vec2 middle{std::floor(a.position.x) + .5, std::floor(a.position.y) + .5};
                if (passable(a.cellId, middle, startTile))
                {
                    accepted = middle;
                    blocked = false;
                }
            }
            if (blocked && !a.path.empty())
            {
                a.path.clear();                    // A route invalidated by a newly closed door must not resume by itself.
                crossClickGoals_.erase(a.id);
            }
            const Vec2 actual{accepted.x - a.position.x, accepted.y - a.position.y};
            if (length(actual) > Epsilon)
            {
                a.facing = std::atan2(actual.y, actual.x);
                a.position = accepted;
                movedTime += length(actual) / speed;
            }
            if (a.path.empty() || distance(a.position, a.path.front()) >= Epsilon)
                return;
            a.path.erase(a.path.begin());
            dt -= travel / speed;
            if (a.path.empty())
                return;
        }
    };
    advanceMotion();
    if (walked && a.cellId == originCell)
        heldOff(a);
    if (a.clientWalks)
    {
        // What its client walked since the last tick is what moving cost; still for a moment, and it stands still.
        if (const auto* c = cell(a.cellId); c && a.clientMoved > 0)
            if (const auto* t = c->tile(int(a.position.x), int(a.position.y)))
                movedTime = std::min(elapsed, a.clientMoved / std::max(.1, step::groundSpeed(paceSpeed(a), t->movementCost,
                                                                         a.posture == "crouching", false, 1)));
        a.clientMoved = 0;
        if (a.lastPoseAt < 0 || time_ - a.lastPoseAt > .25)
            a.velocity = {};
    }
    else if (a.cellId == originCell && elapsed > Epsilon)
        a.velocity = {(a.position.x - origin.x) / elapsed, (a.position.y - origin.y) / elapsed};
    updateStamina(a, elapsed, movedTime);
    if (!a.npc && movedTime > 0)
        practiseMoving(a, movedTime);
}

void World::practiseMoving(Entity& a, double movedTime)
{
    // Walking under a heavy load trains strength, running far stamina (doc 49): each 100 and 200 tiles, counted here.
    const double tiles = paceSpeed(a) * movedTime;
    if (a.loadDrain > 1)
        a.practice->carried += tiles;
    if (effectivePace(a) >= 7)
        a.practice->ran += tiles;
    if (a.practice->carried >= 100)
    {
        a.practice->carried -= 100;
        practise(a.id, "load.carry");
    }
    if (a.practice->ran >= 200)
    {
        a.practice->ran -= 200;
        practise(a.id, "run.far");
    }
}

bool World::throughDoor(Entity& a, const Cell& c, Vec2 direction, Vec2 proposed, double travel, double speed, double& movedTime)
{
    // An NPC crosses an open boundary only where its route leads out through that edge: walking along an
    // edge it has just arrived by must not tip it back into the cell it came from.
    const auto leaving = [&](char edge) {
        if (!a.npc || edge == '-')
            return true;
        if (a.path.empty())
            return false;
        const auto end = a.path.back();
        return edge == 'N' ? end.y < 0 : edge == 'S' ? end.y > c.height : edge == 'W' ? end.x < 0 : end.x > c.width;
    };
    // Crossing an edge needs the step to end within a body of that edge; most steps are nowhere near one.
    const bool nearEdge = proposed.y < 1 || proposed.y >= c.height - 1 || proposed.x < 1 ||
                          proposed.x >= c.width - 1;
    static const std::vector<Door*> NoDoors;
    for (const Door* door : nearEdge ? doorsIn(a.cellId) : NoDoors)
    {
        const auto& d = *door;
        if (!d.portal || !d.boundary || !d.open || !leaving(d.edge))
            continue;
        const bool routedOut = d.passage && !a.path.empty() && distance(a.position, d.position) < .6 &&
                               (d.edge == 'N' ? a.path.back().y < 0 && direction.y < 0
                                : d.edge == 'S' ? a.path.back().y > c.height && direction.y > 0
                                : d.edge == 'W' ? a.path.back().x < 0 && direction.x < 0
                                : d.edge == 'E' ? a.path.back().x > c.width && direction.x > 0 : false);
        const bool crossed = routedOut || (d.edge == 'N'   ? proposed.y < Radius
                             : d.edge == 'S' ? proposed.y >= c.height - Radius
                             : d.edge == 'W' ? proposed.x < Radius
                             : d.edge == 'E'
                                 ? proposed.x >= c.width - Radius
                                 : (d.position.y < 1 && proposed.y < Radius) ||
                                       (d.position.y > c.height - 1 && proposed.y >= c.height - Radius) ||
                                       (d.position.x < 1 && proposed.x < Radius) ||
                                       (d.position.x > c.width - 1 && proposed.x >= c.width - Radius));
        const bool horizontal = d.edge == 'N' || d.edge == 'S' ||
                                (d.edge == '-' && (d.position.y < 1 || d.position.y > c.height - 1));
        const double lateral = horizontal ? proposed.x : proposed.y;
        const double anchor = horizontal ? d.position.x : d.position.y;
        const bool aligned =
            d.passage ? std::floor(lateral) == std::floor(anchor) : std::abs(lateral - anchor) < .43;
        if (crossed && aligned)
        {
            const double component = horizontal ? direction.y : direction.x;
            const double coordinate = horizontal ? a.position.y : a.position.x;
            const double limit = component < 0 ? Radius : (horizontal ? c.height : c.width) - Radius;
            if (std::abs(component) > Epsilon)
                movedTime += std::clamp((limit - coordinate) / component, 0.0, travel) / speed;
            a.facing = std::atan2(direction.y, direction.x);
            transition(a, d);
            return true;
        }
    }
    // Walking into any door takes the walker through it: stepping onto an
    // open doorway or stair, or pushing into a closed, unlocked door.
    // Locked doors still block; the arrival tile sits beside the far door.
    const Vec2 lead{proposed.x + direction.x * Radius, proposed.y + direction.y * Radius};
    const auto* ahead = doorsAt(a.cellId, lead);        // (Only a door on the tile ahead can cover it.)
    for (Door* door : ahead ? *ahead : NoDoors)
    {
        auto& d = *door;
        if (!d.portal || d.locked || (!a.npc && playerDoorLocked(d, a.id)) || (d.passage && d.boundary) ||
            !doorCovers(d, lead) || doorCovers(d, a.position) || !cell(d.targetCell))
            continue;
        if (!d.open)
        {
            if (!a.npc && storyListens("door opened"))
                recordEvent({"door opened", a.id, d.id, d.cellId, 0, 0, {}, 0, 0, d.name});
            d.open = true;
            if (!d.linkedDoor.empty() && doors_.count(d.linkedDoor))
                doors_.at(d.linkedDoor).open = true;
        }
        movedTime += travel / speed;
        a.facing = std::atan2(direction.y, direction.x);
        transition(a, d);
        return true;
    }
    return false;
}

void World::updateStamina(Entity& a, double dt, double movedTime)
{
    // Stamina the attribute (doc 49: `endurance`, 1 at 50) quickens the bar's return and eases running's drain.
    const bool player = !a.npc;
    step::updateStamina(a.stamina, a.exhausted, a.staminaRate, effectivePace(a), dt, movedTime,
                        a.loadDrain * (player ? practice::staminaDrain(a.endurance) : 1.0),
                        (a.injuries.empty() ? 1.0 : injury::effects(a.injuries).recovery) * (player ? practice::staminaRecovery(a.endurance) : 1.0) *
                            (1 + .1 * fedFactor(a)));   // (Fed: a tenth faster, doc 55, 6.)
}

namespace
{
// `text` as a JSON string of at most `limit` characters: valid UTF-8 only, control characters escaped.
void jsonText(std::string& out, const std::string& text, std::size_t limit)
{
    out += '"';
    std::size_t characters = 0;
    for (std::size_t i = 0; i < text.size() && characters < limit;)
    {
        const auto byte = static_cast<unsigned char>(text[i]);
        const std::size_t length = json::utf8Length(text, i);   // (Strictly: no overlong form or surrogate either.)
        if (!length)
        {
            ++i;                                    // Not UTF-8: left out.
            continue;
        }
        if (byte == '"' || byte == '\\')
            out += '\\', out += char(byte);
        else if (byte < 0x20)
        {
            static const char* hex = "0123456789abcdef";
            out += "\\u00";
            out += hex[byte >> 4];
            out += hex[byte & 15];
        }
        else
            out.append(text, i, length);
        i += length;
        ++characters;
    }
    out += '"';
}
} // namespace

std::string eventsJson(const std::vector<WorldEvent>& events)
{
    std::string out = "[";
    for (const auto& e : events)
    {
        if (out.size() > 1)
            out += ',';
        out += "{\"kind\":";
        jsonText(out, e.kind.empty() ? std::string("event") : e.kind, 40);
        out += ",\"actor\":";
        jsonText(out, e.actor, 80);
        out += ",\"target\":";
        jsonText(out, e.target, 80);
        out += ",\"cell\":";
        jsonText(out, e.cell, 80);
        if (!e.cell.empty() && e.x >= 0 && e.y >= 0)
            out += ",\"x\":" + std::to_string(e.x) + ",\"y\":" + std::to_string(e.y);
        out += ",\"item\":";
        jsonText(out, e.item, 40);
        out += ",\"detail\":";
        jsonText(out, e.detail, 400);
        std::ostringstream numbers;
        numbers.precision(17);
        numbers << ",\"time\":" << (std::isfinite(e.time) ? e.time : 0.0) << ",\"day\":" << (std::isfinite(e.day) ? e.day : 0.0)
                << ",\"quantity\":" << e.quantity << ",\"coins\":" << e.coins << '}';
        out += numbers.str();
    }
    return out + "]";
}

std::pair<int, int> World::eventTile(const Entity& who) const
{
    // During a battle the visible world lineup is stationary. The arena uses the cell's tile coordinates.
    if (const auto* b = battleOf(who.id))
        if (const auto* f = b->fighter(who.id)) return {f->x, f->y};
    return {int(std::floor(who.position.x)), int(std::floor(who.position.y))};
}

void World::recordEvent(WorldEvent event)
{
    event.time = time_;
    event.day = calendarDays_;
    if (const auto* who = entity(event.actor))
    {
        if (event.cell.empty()) event.cell = who->cellId;
        if (event.x < 0 && event.y < 0 && !who->offstage && who->cellId == event.cell)
            std::tie(event.x, event.y) = eventTile(*who);
    }
    bondsFromEvent(event);
    rumoursFromEvent(event);
    noteNews(event);
    if (eventWatcher_)
        eventWatcher_(event);
    if (event.kind == "hunted" || event.kind == "bandit falls" || event.kind == "foe downed" ||
        event.kind == "poi smelled" || event.kind == "poi examined" || event.kind == "poi searched")
    {
        if (missionEvents_.size() < 512)
            missionEvents_.push_back(event);
    }
    events_.push_back(std::move(event));
    if (events_.size() > EventsKept + EventsKept / 4)   // Trimmed in batches, not one at a time off the front.
    {
        const auto excess = events_.size() - EventsKept;
        events_.erase(events_.begin(), events_.begin() + std::ptrdiff_t(excess));
        droppedEvents_ += excess;
    }
    if (!pendingEvents_.empty())
    {
        auto more = std::move(pendingEvents_);    // (A promise kept, say: its rumour and its deed, doc 56.)
        pendingEvents_.clear();
        for (auto& m : more)
            recordEvent(std::move(m));
    }
}

void World::bondsFromEvent(const WorldEvent& given)
{
    // A shop's till (doc 46, Phase 2) deals for its keeper: a sale to it, or a wage from it, is the keeper's dealing.
    const auto keeperOf = [&](const std::string& id) {
        if (given.kind != "economy" || id.rfind("till:", 0) != 0)
            return id;
        const auto held = society_.state().careers.positions.find(id.substr(5));
        return held != society_.state().careers.positions.end() && !held->second.holder.empty() ? held->second.holder : id;
    };
    WorldEvent e = given;
    e.actor = keeperOf(given.actor);
    e.target = keeperOf(given.target);
    // Only between living characters: the treasury, "outside", the herb patch and the dead have no feelings.
    const auto* actor = entity(e.actor);
    const auto* target = entity(e.target);
    if (e.actor == e.target || !actor || !target || actor->dead || target->dead || actor->transient || target->transient)
        return;
    const double day = calendarDays_;
    // A promise between these two is kept by dealing honestly with the other: trade, payment, a gift, help.
    if (e.kind == "economy" || e.kind == "gift" || e.kind == "help")
        for (auto& p : promises_)
            if (p.status == "open" && ((p.by == e.actor && p.to == e.target) || (p.by == e.target && p.to == e.actor)))
            {
                p.status = "kept";
                bonds_.change(p.to, p.by, {2, 6, 1, 0, 1}, day);
                pendingEvents_.push_back({"promise kept", p.by, p.to, e.cell, 0, 0, {}, 0, 0, p.what});   // (Recorded below: doc 56.)
            }
    // First impressions (doc 55, 7): a resident who hardly knows a Well-groomed wolf (familiarity under 25) warms a
    // quarter faster (an eighth if self-groomed).
    const auto impressed = [&](double affinity, double trust) {
        for (const auto& [resident, wolf] : {std::pair{actor, target}, std::pair{target, actor}})
            if (resident->npc && !wolf->npc)
                if (const double f = groomedFactor(*wolf); f > 0)
                    if (const auto* bond = bonds_.find(resident->id, wolf->id); !bond || bond->familiarity < 25)
                        bonds_.change(resident->id, wolf->id, {affinity * .25 * f, trust * .25 * f, 0, 0, 0}, day);
    };
    if (e.kind == "economy")
    {
        // A sale or a wage honestly paid: they know each other a little better and trust a little more.
        bonds_.mutual(e.actor, e.target, {.5, .5, 1, 0, 0}, day);
        impressed(.5, .5);
    }
    else if (e.kind == "conversation")
    {
        bonds_.mutual(e.actor, e.target, {.2, 0, .5, 0, 0}, day);
        impressed(.2, 0);
    }
    else if (e.kind == "help" || e.kind == "gift")
        bonds_.change(e.target, e.actor, {5, 3, 2, 0, 1}, day);        // The one helped warms to the helper.
    else if (e.kind == "harm")
    {
        bonds_.change(e.target, e.actor, {-20, -20, 2, 15, 0}, day);   // The one harmed.
        bonds_.change(e.actor, e.target, {0, 0, 2, 0, 0}, day);
    }
}

void World::tendBonds()
{
    const auto hour = std::int64_t(std::floor(calendarDays_ * 24));
    if (hour == bondHour_)
        return;
    bondHour_ = hour;
    // An hour spent at home with the household, or at work with the others working there: familiarity grows, and a
    // little liking. A crowded bunkhouse doesn't make everyone close to everyone: each knows only a few nearby.
    std::map<std::string, std::vector<const Entity*>> together;
    for (const auto& [id, e] : entities_)
    {
        if (!e.npc || e.dead)
            continue;
        const auto* life = society_.resident(id);
        const auto* spec = society_.spec(id);
        if (life && (life->task == "festival" || life->task == "at the market" || life->task == "resting" ||
                     life->task == "at church"))
            together["out " + e.cellId].push_back(&e);         // A crowd, or friends on a day off (Phase 9).
        else if (life && e.cellId == life->homeCell)
            together["home " + life->homeCell].push_back(&e);
        else if (spec && e.cellId == spec->work.cell)
            together["work " + spec->work.cell].push_back(&e);
    }
    constexpr std::size_t Close = 3;
    for (const auto& [place, people] : together)
        for (std::size_t i = 0; i < people.size(); ++i)
            for (std::size_t k = 1; k <= std::min(Close, people.size() - 1); ++k)
            {
                const auto* other = people[(i + k + std::size_t(hour)) % people.size()];
                if (other != people[i])
                    bonds_.change(people[i]->id, other->id, place.rfind("out ", 0) == 0 ? BondChange{.5, .15, 1.5, 0, 0} : BondChange{.3, .1, 1, 0, 0},
                                  calendarDays_);
            }
    const auto day = std::int64_t(std::floor(calendarDays_));
    if (day != bondDay_)
    {
        if (bondDay_ >= 0)
            bonds_.fade(calendarDays_);
        bondDay_ = day;
        careerNotes(society_.tendCareers(calendarDays_, careerWorld()));
        tendPromises();
        tendMarriages();
        tendOldAge();
    }
}

void World::promise(const std::string& by, const std::string& to, const std::string& what, double days)
{
    if (by.empty() || to.empty() || by == to || what.empty() || !std::isfinite(days) || days <= 0)
        return;
    promises_.push_back({by, to, json::utf8Prefix(what, 200), calendarDays_, calendarDays_ + std::min(days, 30.0), "open"});
    // Settled promises are history (the event log keeps them); a few hundred open ones are plenty.
    promises_.erase(std::remove_if(promises_.begin(), promises_.end(), [&](const Promise& p) {
                        return p.status != "open" && calendarDays_ - p.due > 30;
                    }),
                    promises_.end());
    if (promises_.size() > 2000)
        promises_.erase(promises_.begin(), promises_.begin() + std::ptrdiff_t(promises_.size() - 2000));
}

void World::tendPromises()
{
    for (auto& p : promises_)
        if (p.status == "open" && calendarDays_ >= p.due)
        {
            p.status = "broken";
            bonds_.change(p.to, p.by, {-4, -10, 0, 0, -2}, calendarDays_);
            recordEvent({"promise broken", p.by, p.to, {}, 0, 0, {}, 0, 0, p.what});
        }
}

std::string World::promisesBetween(const std::string& npc, const std::string& other, const std::string& otherName) const
{
    std::string out;
    for (const auto& p : promises_)
    {
        if (p.status != "open" || !((p.by == npc && p.to == other) || (p.by == other && p.to == npc)))
            continue;
        const int days = int(std::ceil(p.due - calendarDays_));
        out += (out.empty() ? "" : " ") + std::string(p.by == npc ? "You promised " + otherName : otherName + " promised you") +
               ": " + p.what + " (due in " + std::to_string(std::max(0, days)) + " day" + (days == 1 ? "" : "s") + ").";
    }
    return out;
}

void World::tendOldAge()
{
    std::vector<std::string> gone;
    const auto day = std::uint64_t(std::max(0.0, std::floor(calendarDays_)));
    for (const auto& [id, e] : entities_)
    {
        if (!e.npc || e.dead || e.transient || !society_.resident(id))
            continue;
        if (const auto* spec = society_.spec(id); spec && spec->protectedNpc)
            continue;
        if (storySpared_.count(id))
            continue;                               // (A story spares them: doc 86, C11.)
        // A year's chance by age (doc 64, Phase 8: Gompertz, doc 63's model): DeathA * e^(DeathB * age), and more for
        // the very young; about 1% at forty, 7% at sixty, 15% at seventy, a third at eighty. A day's share of it.
        const double yearly = std::min(1., Society::DeathA * std::exp(Society::DeathB * e.age) + (e.age < 5 ? Society::InfantDeath : 0.));
        const double daily = 1 - std::pow(1 - yearly, 1.0 / calendar::DaysPerYear);
        std::uint64_t h = 1469598103934665603ULL;
        for (const unsigned char c : "old age|" + id + "|" + std::to_string(day))
            h = (h ^ c) * 1099511628211ULL;
        h ^= h >> 33;
        if (double(h % 1000000) / 1000000.0 < daily)
            gone.push_back(id);
    }
    for (const auto& id : gone)
        if (setDead(id, true).ok)
            recordEvent({"old age", id, {}, {}, 0, 0, {}, 0, 0, entity(id) && entity(id)->age >= 60 ? "died of old age" : "died"});
}

void World::tendMarriages()
{
    // Once a game week, two unmarried adults who like each other a great deal and know each other well may marry;
    // one moves in with the other. Not every such pair, and not all at once.
    const auto week = std::int64_t(std::floor(calendarDays_ / 7));
    if (week == marriageWeek_)
        return;
    marriageWeek_ = week;
    for (const auto& [id, e] : entities_)
    {
        if (!e.npc || e.dead || e.age < 18 || e.age > 60 || society_.spouse(id) || !society_.resident(id))
            continue;
        const auto* mine = bonds_.of(id);
        if (!mine)
            continue;
        for (const auto& [other, b] : *mine)
        {
            const auto* o = entity(other);
            const auto* back = bonds_.find(other, id);
            if (!(id < other) || !o || !o->npc || o->dead || o->age < 18 || o->age > 60 || society_.spouse(other) ||
                !society_.resident(other) || !back || b.affinity < 50 || back->affinity < 50 || b.familiarity < 60 ||
                back->familiarity < 60 || society_.family(id, other) ||
                (std::hash<std::string>{}(id + other) + std::uint64_t(week)) % 3 != 0)
                continue;
            // The one from the smaller household moves (the younger, if they are alike).
            int here = 0, there = 0;
            for (const auto& [someone, life] : society_.state().residents)
                here += society_.household(someone, id), there += society_.household(someone, other);
            const bool iMove = here < there || (here == there && e.age < o->age);
            const auto& mover = iMove ? id : other;
            const auto* stay = society_.resident(iMove ? other : id);
            double x = stay->homeX, y = stay->homeY;
            if (!society_.marry(id, other))
                continue;
            if (freeSpotNear(stay->homeCell, x, y))
                society_.moveHome(mover, stay->homeCell, x, y);
            recordEvent({"marriage", id, other, {}, 0, 0, {}, 0, 0, entity(mover)->name + " moves in"});
            break;
        }
    }
}

bool World::freeSpotNear(const std::string& cellId, double& x, double& y,
                         const std::set<std::pair<std::string, std::pair<int, int>>>* given)
{
    if (!ensureLoaded(cellId).ok)
        return false;
    const auto* c = cell(cellId);
    if (!c)
        return false;
    std::set<std::pair<int, int>> homes;
    for (const auto& [id, life] : society_.state().residents)
        if (life.homeCell == cellId)
            homes.insert({int(std::floor(life.homeX)), int(std::floor(life.homeY))});
    const int cx = int(std::floor(x)), cy = int(std::floor(y));
    for (int ring = 1; ring <= 4; ++ring)
        for (int dy = -ring; dy <= ring; ++dy)
            for (int dx = -ring; dx <= ring; ++dx)
            {
                if (std::max(std::abs(dx), std::abs(dy)) != ring)
                    continue;
                const int tx = cx + dx, ty = cy + dy;
                const auto* t = c->tile(tx, ty);
                if (!t || t->solid || homes.count({tx, ty}) || blockedByDoor(cellId, {tx + .5, ty + .5}) ||
                    (given && given->count({cellId, {tx, ty}})))
                    continue;
                x = tx + .5;
                y = ty + .5;
                return true;
            }
    return false;
}

std::vector<ResidentRequest> World::takeResidentRequests(std::size_t most)
{
    auto requests = society_.takeRequests(most);
    std::set<std::pair<std::string, std::pair<int, int>>> given;
    for (auto& r : requests)
        if (!freeSpotNear(r.home.cell, r.home.x, r.home.y, &given))
            r.home = {};                             // The host will find them somewhere to stay.
        else
            given.insert({r.home.cell, {int(std::floor(r.home.x)), int(std::floor(r.home.y))}});
    return requests;
}

int World::makeRequestedResidents(std::vector<ResidentRequest>* madeOnes, std::size_t most)
{
    int made = 0;
    // (A pass's worth: a fresh world's 206 farm folk made in one tick took about 135 ms; the repair after doc 79's Phases 4
    // and 5 merged. The rest are made on the next calls, in the order asked for.)
    for (const auto& request : takeResidentRequests(most))
    {
        if (request.kind == "arrival" || request.kind == "farm")
        {
            if (arriveResident(request).ok)
            {
                ++made;
                if (madeOnes)
                    madeOnes->push_back(request);
            }
            continue;
        }
        // A child, like its mother (only births are ever made: the user, 2026-11-01).
        const auto* model = society_.spec(request.templateId);
        const auto* body = entity(request.templateId);
        if (request.kind != "birth" || !model || !body)
        {
            society_.birthFailed(request);
            continue;
        }
        std::string id;
        for (int n = int(society_.state().residents.size()); id.empty() || society_.spec(id) || entity(id); ++n)
            id = "born_" + std::to_string(n);
        ResidentSpec r = *model;
        r.id = id;
        r.name = request.name;
        r.role = "civilian";
        r.workLabel = "-";
        r.age = request.age;
        r.home = r.work = r.evening = request.home.cell.empty() ? model->home : request.home;
        r.route.clear();
        r.wander.clear();
        r.paid = false;
        r.herbs = 0;
        r.meals = 1;
        r.joinable = r.protectedNpc = r.watch = false;
        r.description = "A young wolf, born here to " + model->name + "'s family.";
        r.backstory = "Born in the world, not written.";
        // Not its mother's personality (a son once inherited "she counts things"): its mantle card's (doc 84 §12.5),
        // and no greeting (the window speaks from the mantle).
        if (!request.personality.empty())
            r.personality = request.personality, r.greeting.clear();
        if (!request.sex.empty())
            r.appearance.sex = request.sex;          // (Not the mother's: a son or a daughter, half and half.)
        if (!society_.addResident(r, 0))
        {
            society_.birthFailed(request);
            continue;
        }
        Entity e = *body;
        e.id = id;
        e.name = r.name;
        e.age = r.age;
        e.lastBirthdayDay = calendarDays_;
        e.description = r.description;
        e.appearance = r.appearance;
        e.activity = r.workLabel;
        e.dead = false;
        e.cellId = r.home.cell;
        e.position = {r.home.x, r.home.y};
        e.path.clear();
        e.velocity = {};
        entities_[id] = e;
        index_.dirty = true;
        welcomeResident(request, id);
        ++made;
        if (madeOnes)
            madeOnes->push_back(request);
    }
    return made;
}

Result World::arriveResident(const ResidentRequest& request)
{
    // From the world's own list (doc 66, 2: unplaced, no body): placed at the home found for it, and given a body there
    // as the loader gives a resident one.
    if ((request.kind != "arrival" && request.kind != "farm") || entity(request.templateId))
        return {false, "No such NPC waits in the Country.", request.templateId};
    auto placed = request;
    if (request.kind == "farm" && request.workLabel != "-")
    {
        // Placed by the farms' rule (doc 71, Phase C) at a post of its own: its work an open tile in a place the world has
        // (else beside it), and a market keeper's customers on the first open tile beside the counter, as the loader puts
        // an authored merchant's.
        if (!cell(placed.work.cell) || !ensureLoaded(placed.work.cell).ok)
            return {false, "Their work isn't in this world.", request.templateId};
        const auto* c = cell(placed.work.cell);
        if (const auto* t = c->tile(int(placed.work.x), int(placed.work.y)); !t || t->solid)
            if (!freeSpotNear(placed.work.cell, placed.work.x, placed.work.y))
                return {false, "There is nowhere to stand at their work.", request.templateId};
        if (placed.role == "merchant")
        {
            for (const auto& [dx, dy] : {std::pair{0, 1}, {0, -1}, {1, 0}, {-1, 0}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}})
                if (const auto* t = c->tile(int(placed.work.x) + dx, int(placed.work.y) + dy); t && !t->solid)
                {
                    placed.serve = {placed.work.cell, placed.work.x + dx, placed.work.y + dy};
                    break;
                }
            if (placed.serve.cell.empty())
                return {false, "Their counter has no room for customers.", request.templateId};
        }
    }
    if (!society_.arrive(placed))
        return {false, "No such NPC waits in the Country.", request.templateId};
    if (request.kind == "farm")
        homesReady_ = false;                         // (A new home's stores and beds: furnishHomes again.)
    const auto* r = society_.spec(request.templateId);
    Entity e;
    e.id = r->id;
    e.name = r->name;
    e.npc = true;
    e.age = r->age;
    e.lastBirthdayDay = calendarDays_;
    e.description = r->description;
    e.activity = r->workLabel;
    e.speakingColor = r->speakingColor;
    e.appearance = r->appearance;
    e.cellId = r->home.cell;
    e.position = {r->home.x, r->home.y};
    entities_[e.id] = e;
    index_.dirty = true;
    return welcomeResident(request, e.id);
}

std::vector<std::pair<std::string, CountryWords>> World::mendCountryWords()
{
    auto mended = society_.mendCountryWords();
    for (const auto& [id, words] : mended)
        if (const auto e = entities_.find(id); e != entities_.end())
            e->second.description = words.description;
    return mended;
}

Result World::welcomeResident(const ResidentRequest& request, const std::string& id)
{
    if (!entity(id))
        return {false, "No such resident.", id};
    const auto note = society_.welcome(request, id);
    careerNotes({note});
    return {note.kind != "refused", note.detail, id};
}

CareerWorld World::careerWorld() const
{
    CareerWorld w;
    // Offline player characters are alive; so is anyone whose body isn't dead.
    w.alive = [this](const std::string& id) {
        const auto* e = entity(id);
        return e ? !e->dead : playerAccountId(id);
    };
    w.age = [this](const std::string& id) {
        const auto* e = entity(id);
        return e ? e->age : 30;
    };
    w.regard = [this](const std::string& who, const std::string& ofWhom) {
        const auto* b = bonds_.find(who, ofWhom);
        return b ? std::clamp(b->familiarity * .4 + b->affinity * .4 + b->trust * .2, 0.0, 100.0) : 0.0;
    };
    w.lodgings = [this](const std::string& workCell) {
        // The communal lodgings (Society::communalHome's "lodging") within reach of the work, the emptiest first: a spot
        // in the middle of each (the host finds a free one near it).
        std::vector<std::pair<int, Spot>> found;
        const auto* work = cell(workCell);
        for (const auto& [id, c] : cells_)
        {
            if (id.find("lodging") == std::string::npos || c.width <= 0 || c.height <= 0 ||
                (work && !work->region.empty() && work->region != "unassigned" && c.region != work->region))
                continue;
            int living = 0;
            for (const auto& [who, life] : society_.state().residents)
                if (const auto* e = entity(who); life.homeCell == id && e && !e->dead)
                    ++living;
            found.push_back({living, Spot{id, c.width / 2 + .5, c.height / 2 + .5}});
        }
        std::sort(found.begin(), found.end(),
                  [](const auto& a, const auto& b) { return std::tie(a.first, a.second.cell) < std::tie(b.first, b.second.cell); });
        std::vector<Spot> spots;
        for (const auto& f : found)
            spots.push_back(f.second);
        return spots;
    };
    w.place = [this](const std::string& cellId) { return cell(cellId) != nullptr; };
    // Doc 84 §12 (Phase 10): the mantle pools by place, where one grew up, and who knew one well.
    w.townOf = [this](const std::string& cellId) { return townIdOf(cellId); };
    w.dialectOfTown = [this](const std::string& town) { return dialectPoolOf(town); };
    w.dialectOfCell = [this](const std::string& cellId) { return dialectPoolOf(townIdOf(cellId)); };
    w.originOf = [this](const std::string& id) {
        std::pair<std::string, std::string> out;
        if (entity(id))
            talkOrigin(id, out.first, out.second);
        else if (const auto own = talkOrigins_.find(id); own != talkOrigins_.end())
            out = own->second;                       // (One of the Country's: their voice row's.)
        return out;
    };
    w.knownBy = [this](const std::string& id) {
        std::vector<std::string> out;
        for (const auto& [other, e] : entities_)
            if (other != id && e.npc && !e.dead)
                if (const auto* b = bonds_.find(other, id); b && b->familiarity >= 40)
                    out.push_back(other);
        return out;
    };
    w.near = [this](const std::string& workCell, const std::string& homeCell) {
        const auto* work = cell(workCell);
        const auto* home = cell(homeCell);
        const auto known = [](const Cell* c) { return c && !c->region.empty() && c->region != "unassigned"; };
        return !known(work) || !known(home) || work->region == home->region;
    };
    return w;
}

void World::careerNotes(const std::vector<CareerNote>& notes)
{
    for (const auto& n : notes)
        recordEvent({n.kind, n.actor, n.target, {}, 0, 0, {}, 0, 0, n.detail});
    absorbJournal();                                // Inheritances are ledger entries.
}

Result World::apprentice(const std::string& player, const std::string& master)
{
    const auto* p = entity(player);
    const auto* m = entity(master);
    const auto* job = society_.jobOf(master);
    if (!p || p->npc || !m || !m->npc || m->dead || !job)
        return {false, "They have no trade to teach.", master};
    const auto note = society_.apprentice(player, job->id, careerWorld(), calendarDays_);
    if (note.kind != "apprenticeship")
        return {false, note.detail, master};
    careerNotes({note});
    return {true, m->name + " takes you on as an apprentice: " + job->title + ".", master};
}

Result World::appointResident(const std::string& positionId, const std::string& resident)
{
    const auto note = society_.appoint(positionId, resident, careerWorld(), calendarDays_);
    if (note.kind == "refused")
        return {false, note.detail, resident};
    careerNotes({note});
    return {true, note.detail, resident};
}

Result World::postResident(const std::string& positionId, const std::string& resident)
{
    const auto* e = entity(resident);
    if (!e || !e->npc || e->dead)
        return {false, "No such resident (living) to take it.", resident};
    const auto note = society_.swapPost(positionId, resident, careerWorld(), calendarDays_);
    if (note.kind == "refused")
        return {false, note.detail, resident};
    if (note.kind == "held")
        return {true, e->name + " holds that post already.", resident};
    careerNotes({note});
    const auto* p = society_.position(positionId);
    return {true, e->name + " takes the post " + (p ? p->title : positionId) + ".", resident};
}

Result World::queueResident(const std::string& resident, const std::string& town)
{
    if (std::none_of(towns_.begin(), towns_.end(), [&](const auto& t) { return t.id == town; }))
        return {false, "No such town: " + town + ".", resident};
    const auto note = society_.queueResident(resident, town);
    if (note.kind == "refused")
        return {false, note.detail, resident};
    const auto* r = society_.unplaced(resident);
    const auto name = r ? r->name : resident;
    if (note.kind == "held")
        return {true, name + " is in line there already.", resident};   // (Not always first: the newest a story names is.)
    return {true, name + " is first in line for the next post that falls vacant in " + town + ".", resident};
}

Result World::apprenticeResident(const std::string& positionId, const std::string& youth)
{
    const auto note = society_.apprenticeTo(positionId, youth, careerWorld(), calendarDays_);
    if (note.kind == "refused")
        return {false, note.detail, youth};
    careerNotes({note});
    return {true, note.detail, youth};
}

std::vector<WorldEvent> World::takeEvents()
{
    absorbJournal();
    std::vector<WorldEvent> out;
    out.swap(events_);
    return out;
}

std::vector<WorldEvent> World::takeMissionEvents()
{
    std::vector<WorldEvent> out;
    out.swap(missionEvents_);
    return out;
}

void World::absorbJournal()
{
    for (auto& entry : society_.takeJournal())
    {
        WorldEvent e;
        e.kind = "economy";
        e.detail = entry.kind;
        e.actor = entry.from;
        e.target = entry.to;
        e.item = entry.item;
        e.quantity = entry.quantity;
        e.coins = entry.coins;
        recordEvent(std::move(e));
    }
    // The staged economy's provisions (doc 79, 6.6): the economy event's familiarity step, direct, between a household's
    // member and its food keeper. No WorldEvent: the event store doesn't fill, no promise is kept, no gift remembered.
    for (const auto& [member, keeper] : society_.takeProvisions())
        if (const auto *a = entity(member), *b = entity(keeper); a && b && !a->dead && !b->dead && member != keeper)
            bonds_.mutual(member, keeper, {.5, .5, 1, 0, 0}, calendarDays_);
}

std::size_t World::offstageCount() const
{
    std::size_t n = 0;
    for (const auto& entry : entities_)
        n += entry.second.offstage;
    return n;
}

const std::vector<const Door*>& World::portalsOf(const std::string& cellId) const
{
    auto portals = portalsIn_.find(cellId);
    if (portals == portalsIn_.end())
    {
        std::vector<const Door*> list;
        for (const Door* d : doorsIn(cellId))
            if (d->portal && !(d->passage && d->boundary))
                list.push_back(d);
        portals = portalsIn_.emplace(cellId, std::move(list)).first;
    }
    return portals->second;
}

void World::nearCells(const Entity& e, std::set<std::string>& out, bool cellToo) const
{
    // A door further off than this is a building the entity can neither see into nor reach within a few seconds.
    constexpr double NearDoor = 24.0;
    const auto seams = exits_.find(e.cellId);
    if (cellToo)
    {
        out.insert(e.cellId);
        if (seams != exits_.end())
            out.insert(seams->second.begin(), seams->second.end());
        if (seams == exits_.end())                  // A world wholly in memory: its seams are ordinary records.
            for (const Door* d : doorsIn(e.cellId))
                if (d->portal && d->passage && d->boundary)
                    out.insert(d->targetCell);
    }
    const auto& portals = portalsOf(e.cellId);
    // By square a little wider than NearDoor: only those in the squares around it can be near enough (a city cell has
    // a hundred).
    constexpr double Square = NearDoor + 1;
    auto grid = portalsNear_.find(e.cellId);
    if (grid == portalsNear_.end())
    {
        std::map<std::pair<long, long>, std::vector<const Door*>> squares;
        for (const Door* d : portals)
            squares[{long(std::floor(d->position.x / Square)), long(std::floor(d->position.y / Square))}].push_back(d);
        grid = portalsNear_.emplace(e.cellId, std::move(squares)).first;
    }
    const long sx = long(std::floor(e.position.x / Square)), sy = long(std::floor(e.position.y / Square));
    for (long dy = -1; dy <= 1; ++dy)
        for (long dx = -1; dx <= 1; ++dx)
            if (const auto found = grid->second.find({sx + dx, sy + dy}); found != grid->second.end())
                for (const Door* d : found->second)
                    if (distance(e.position, d->position) <= NearDoor)
                        out.insert(d->targetCell);
}

std::set<std::string> World::stageCells() const
{
    std::set<std::string> stage;
    for (const auto& entry : players())
        if (!entry.second.npc)
            nearCells(entry.second, stage);
    return stage;
}

void World::placeOnStage(Entity& e, const std::set<std::string>& stage)
{
    // Companions go where their leader goes, always in full.
    const bool off = e.leaderId.empty() && e.state != "following"sv && !stage.count(e.cellId);
    if (off == e.offstage)
        return;
    // Either way the NPC stands where it is, which is a place it could stand: walking only ever reaches such
    // places, and offstage hops only ever end on them. Whatever it was doing, it plans again from there.
    e.offstage = off;
    entitiesChanged();
    legs_.erase(e.id);
    pathRetryAt_.erase(e.id);
    routes_.waiting.erase(e.id);
    pendingPortals_.erase(e.id);
    e.path.clear();
    e.input = {};
    e.velocity = {};
    e.turning = false;
    if (e.posture == "rising"sv)
        settle(e, e.postureTarget.empty() ? "standing" : e.postureTarget.c_str());
    if (!off)
        ensureLoaded(e.cellId);
}

void World::moveOffstage(Entity& e, const std::string& task, const std::string& goalCell, Vec2 goal)
{
    // How much longer walking a route takes than a straight line, on average.
    constexpr double Detour = 1.3;
    auto& leg = legs_[e.id];
    if (!leg.goalCell.empty() && (leg.goalCell != goalCell || distance(leg.goal, goal) > 1e-9))
        leg = {};
    double setOff = time_;                          // When the next leg begins.
    if (!leg.goalCell.empty())
    {
        if (time_ < leg.arriveAt)
        {
            // Along the road, where it is by now: seen from afar (the DM's map) and wherever it is caught up with.
            if (!leg.way.empty() && leg.arriveAt > leg.setOff)
                e.position = alongWay(leg.from, leg.way, (time_ - leg.setOff) / (leg.arriveAt - leg.setOff));
            return;
        }
        const bool there = !leg.crossing;           // (The last leg ends at the goal.)
        if (leg.crossing)
        {
            e.cellId = leg.intoCell;
            e.position = leg.arrival;
        }
        else
            e.position = leg.to;
        setOff = leg.arriveAt;
        leg = {};
        if (there)
            return;
        // Over the crossing, on at once from when it was reached: looked at only every few seconds (the unseen's
        // step, Society::UnseenStep), a walker loses no time between legs.
    }
    // Along the roads, where the cell has them (roadWay): a little longer than the way's straight runs.
    constexpr double RoadDetour = 1.1;
    const double speed = std::max(.5, paceSpeed(e));
    const auto timed = [&](Vec2 to, const std::vector<Vec2>& way) {
        if (way.empty())
            return distance(e.position, to) * Detour / speed;
        double length = 0;
        Vec2 at = e.position;
        for (const Vec2 p : way)
            length += distance(at, p), at = p;
        return length * RoadDetour / speed;
    };
    if (e.cellId == goalCell)
    {
        // (A harness's economy run walks the unseen straight, the way's time by its line: setStraightOffstage.)
        auto way = straightOffstage_ ? std::vector<Vec2>{} : roadWay(e.cellId, e.position, {goal}).way;
        leg = {goalCell, goal, false, {}, goal, {}, setOff + timed(goal, way), std::move(way), e.position, setOff};
        return;
    }
    const auto& steps = cachedSteps(e.cellId);
    const auto step = steps.find(goalCell);
    if (step == steps.end())
    {
        e.activity = task + " — route unavailable";
        return;
    }
    const std::string next = step->second;   // A copy: pocket()'s regionMap may clear stepsCache_ under `step`.
    // The nearest way into the next cell: a door, or a crossing of the shared edge (known from the first time this
    // cell was in memory; if it never has been, it is loaded once to learn them).
    // Ways landing in a pocket of the next cell (a strip cut off from the rest) come last, where the cell is in memory
    // to tell: residents set down in one, onstage, could find no way on, and piled up there.
    const auto pocket = [&](const Door& way) {
        const auto* there = cell(way.targetCell);
        if (!there || !regionMap(*there))
            return false;
        const int arrives = regionAt(*there, way.arrival);
        const int wanted = way.targetCell == goalCell ? regionAt(*there, goal) : mainRegion(*there);
        return arrives >= 0 && wanted >= 0 && arrives != wanted;
    };
    // Along a road into the next cell, its crossing on the road (indexRoads): the traveller keeps to the road.
    const bool byRoad = roadLink(e.cellId, next);
    const auto nearest = [&]() -> const Door* {
        const Door* best = nullptr;
        bool bestPocket = false, bestRoad = false;
        const auto consider = [&](const Door& way) {
            if (!way.portal || way.locked || way.targetCell != next)
                return;
            const bool inPocket = pocket(way);
            const bool road = byRoad && roadSeams_.count(way.id) > 0;
            if (!best || (bestPocket && !inPocket) || (bestPocket == inPocket && road && !bestRoad) ||
                (bestPocket == inPocket && road == bestRoad &&
                 distance(e.position, way.position) < distance(e.position, best->position) - 1e-9))
            {
                best = &way;
                bestPocket = inPocket;
                bestRoad = road;
            }
        };
        for (const Door* way : doorsIn(e.cellId))
            consider(*way);
        const auto* here = cell(e.cellId);
        if (here && !here->loaded)
            if (const auto known = seamAnchors_.find(e.cellId); known != seamAnchors_.end())
                for (const auto& way : known->second)
                    consider(way);
        return best;
    };
    const Door* way = nearest();
    if (!way && !seamAnchors_.count(e.cellId) && ensureLoaded(e.cellId).ok)
        way = nearest();
    if (!way)
    {
        e.activity = task + " — route unavailable";
        return;
    }
    // The road may lead to a better crossing than the nearest: the crossings on a road into the next cell are weighed
    // with it, by the way there along the roads, and the cheapest taken.
    std::vector<Vec2> along;
    if (!straightOffstage_ && roadMaps_.count(e.cellId))
    {
        std::vector<const Door*> ways{way};
        const auto consider = [&](const Door& other) {
            if (&other != way && other.portal && !other.locked && other.targetCell == next && roadSeams_.count(other.id) &&
                !pocket(other))
                ways.push_back(&other);
        };
        for (const Door* other : doorsIn(e.cellId))
            consider(*other);
        if (const auto* here = cell(e.cellId); here && !here->loaded)
            if (const auto known = seamAnchors_.find(e.cellId); known != seamAnchors_.end())
                for (const auto& other : known->second)
                    consider(other);
        std::vector<Vec2> targets;
        for (const Door* option : ways)
            targets.push_back(option->position);
        auto planned = roadWay(e.cellId, e.position, targets);
        if (planned.which < ways.size())
        {
            way = ways[planned.which];
            along = std::move(planned.way);
        }
    }
    leg = {goalCell, goal, true, way->targetCell, way->position, way->arrival, setOff + timed(way->position, along), along,
           e.position, setOff};
}

Vec2 World::alongWay(Vec2 from, const std::vector<Vec2>& way, double fraction)
{
    double total = 0;
    Vec2 at = from;
    for (const Vec2 p : way)
        total += distance(at, p), at = p;
    double left = std::clamp(fraction, 0.0, 1.0) * total;
    at = from;
    for (const Vec2 p : way)
    {
        const double d = distance(at, p);
        if (d >= left && d > 0)
            return {at.x + (p.x - at.x) * left / d, at.y + (p.y - at.y) * left / d};
        left -= d;
        at = p;
    }
    return at;
}

void World::RoadMap::walkGrid()
{
    const int pw = width + 2;
    walk.assign(std::size_t(std::max(0, pw)) * std::size_t(std::max(0, height + 2)), 0);
    for (int y = 0; y < height; ++y)
    {
        const auto* row = &weight[std::size_t(y) * std::size_t(width)];
        auto* into = &walk[std::size_t(y + 1) * std::size_t(pw) + 1];
        for (int x = 0; x < width; ++x)
            into[x] = row[x] > 0;
    }
}

World::RoadWay World::roadWay(const std::string& cellId, Vec2 from, const std::vector<Vec2>& targets) const
{
    constexpr std::size_t Lookahead = 32;           // Tiles a straight run may skip.
    const auto found = roadMaps_.find(cellId);
    if (found == roadMaps_.end() || targets.empty())
        return {};
    const auto& m = *found->second;
    const int w = m.width, h = m.height;
    if (w <= 0 || h <= 0)
        return {};
    const auto tileOf = [&](Vec2 p) {
        const int x = std::clamp(int(std::floor(p.x)), 0, w - 1), y = std::clamp(int(std::floor(p.y)), 0, h - 1);
        return y * w + x;
    };
    const int start = tileOf(from);
    std::uint64_t which = 1469598103934665603ULL;
    for (const Vec2 t : targets)
        which = (which ^ std::uint64_t(tileOf(t))) * 1099511628211ULL;
    const auto key = std::make_tuple(cellId, start % w, start / w, which);
    if (const auto known = roadWays_.find(key); known != roadWays_.end())
    {
        // (The same tiles, but the walker stands where it stands and the target is exactly where it is.)
        auto way = known->second;
        if (way.which < targets.size() && !way.way.empty())
            way.way.back() = targets[way.which];
        return way;
    }
    // What a step on each tile weighs (tenths), and what a straight and a diagonal step onto it cost (the step's length
    // times the tile's weight).
    static const auto Tenths = [] {
        std::array<double, 256> t{};
        for (int i = 0; i < 256; ++i)
            t[std::size_t(i)] = double(std::uint8_t(i)) / 10.0;
        return t;
    }();
    static const auto Steps = [] {
        const double straight = std::hypot(1, 0), diagonal = std::hypot(1, 1);
        std::array<std::array<double, 256>, 2> t{};
        for (int i = 0; i < 256; ++i)
        {
            t[0][std::size_t(i)] = straight * (i ? Tenths[std::size_t(i)] : 1.0);
            t[1][std::size_t(i)] = diagonal * (i ? Tenths[std::size_t(i)] : 1.0);
        }
        return t;
    }();
    auto& s = roadScratch_;
    const std::size_t area = std::size_t(w) * std::size_t(h);
    if (s.g.size() < area)
    {
        s.g.resize(area, std::numeric_limits<float>::infinity());
        s.previous.resize(area, -1);
        s.wanted.resize(area, 0);
        s.target.resize(area, 0);
    }
    for (std::size_t i = 0; i < targets.size(); ++i)
        if (const int t = tileOf(targets[i]); !s.wanted[std::size_t(t)])
            s.wanted[std::size_t(t)] = 1, s.target[std::size_t(t)] = i;
    const auto weight = [&](int i) { return Tenths[m.weight[std::size_t(i)]]; };
    // Which tiles may be walked, on a grid with a border of none around the cell's (so a tile's neighbours need no
    // looking at the map's edges): the map's own (RoadMap::walk), copied only when the last call's was another map's.
    // Where it starts and where it may end may be on tiles not to be walked (a door's step): they count as made ground,
    // for this call (shut again at its end).
    const int pw = w + 2;
    auto& walk = s.walk;
    if (s.walkOf != found->second)
    {
        walk = m.walk;
        s.walkOf = found->second;
    }
    const auto bordered = [&](int i) { return std::size_t(i / w + 1) * std::size_t(pw) + std::size_t(i % w + 1); };
    s.opened.clear();
    const auto open = [&](int i) {
        if (auto& tile = walk[bordered(i)]; !tile)
            tile = 1, s.opened.push_back(bordered(i));
    };
    open(start);
    for (const Vec2 t : targets)
        open(tileOf(t));
    auto& g = s.g;
    auto& previous = s.previous;
    // The tiles to look at, cheapest first and then by index: each one's key, its cost's bits over the tile (costs are
    // never negative, so the keys sort as the costs and tiles do), the cheapest taken out first. Kept in slots by tenths
    // of their cost (a bucket queue): a key put in costs at least what was last taken out (a step adds to it), and no
    // more than a step's most (a diagonal at the dearest weight, 25.5: 361 tenths) beyond it, so the slots ahead of the
    // last taken out, round to it again, hold every key in order of their tenths; the least of the first slot holding any
    // is the least of all, the next a heap would give.
    static_assert(RoadScratch::Slots > 362, "a step's dearest tenths, and one, fit in the slots");
    auto& slots = s.slots;
    slots.resize(RoadScratch::Slots);
    for (auto& slot : slots)
        slot.clear();
    s.queued = 0;
    std::size_t tenth = 0;                          // The tenths of the cost last taken out.
    const auto push = [&](float cost, int tile) RATW_INLINE {
        std::uint32_t bits;
        std::memcpy(&bits, &cost, sizeof bits);
        slots[std::size_t(double(cost) * 10) % RoadScratch::Slots].push_back(std::uint64_t(bits) << 32 | std::uint32_t(tile));
        ++s.queued;
    };
    const auto pop = [&] {
        while (slots[tenth % RoadScratch::Slots].empty())
            ++tenth;
        auto& slot = slots[tenth % RoadScratch::Slots];
        const auto least = std::min_element(slot.begin(), slot.end());
        const std::uint64_t top = *least;
        *least = slot.back();
        slot.pop_back();
        --s.queued;
        return top;
    };
    g[std::size_t(start)] = 0;
    s.touched.push_back(start);
    push(0.f, start);
    int reached = -1;
    while (s.queued > 0)
    {
        const std::uint64_t top = pop();
        const auto bits = std::uint32_t(top >> 32);
        float cost;
        std::memcpy(&cost, &bits, sizeof cost);
        const int current = int(std::uint32_t(top));
        if (cost > g[std::size_t(current)])
            continue;
        if (s.wanted[std::size_t(current)])
        {
            reached = current;
            break;
        }
        const auto relax = [&](int next, bool diagonal) RATW_INLINE {
            const double step = Steps[diagonal][m.weight[std::size_t(next)]];
            if (const float through = float(cost + step); through < g[std::size_t(next)])
            {
                if (g[std::size_t(next)] == std::numeric_limits<float>::infinity())
                    s.touched.push_back(next);
                g[std::size_t(next)] = through;
                previous[std::size_t(next)] = current;
                push(through, next);
            }
        };
        // The eight around it, row by row: those to be walked (off the map, the border: never), a diagonal only with
        // both the tiles beside it open.
        const int x = current % w, y = current / w;
        const std::uint8_t* at = &walk[std::size_t(y + 1) * std::size_t(pw) + std::size_t(x + 1)];
        const bool up = at[-pw], down = at[pw], left = at[-1], right = at[1];
        if (at[-pw - 1] && up && left)
            relax(current - w - 1, true);
        if (up)
            relax(current - w, false);
        if (at[-pw + 1] && up && right)
            relax(current - w + 1, true);
        if (left)
            relax(current - 1, false);
        if (right)
            relax(current + 1, false);
        if (at[pw - 1] && down && left)
            relax(current + w - 1, true);
        if (down)
            relax(current + w, false);
        if (at[pw + 1] && down && right)
            relax(current + w + 1, true);
    }
    RoadWay result;
    if (reached >= 0)
    {
        result.which = s.target[std::size_t(reached)];
        std::vector<int> tiles;
        for (int i = reached; i >= 0 && i != start; i = previous[std::size_t(i)])
            tiles.push_back(i);
        std::reverse(tiles.begin(), tiles.end());
        // Straight runs: from each corner, on to the furthest tile ahead in a clear line no dearer than the way.
        const auto centre = [&](int i) { return Vec2{i % w + .5, i / w + .5}; };
        Vec2 anchor = from;
        std::size_t first = 0;
        while (first < tiles.size())
        {
            std::size_t chosen = first;
            double routeCost = 0;
            Vec2 prior = anchor;
            for (std::size_t k = first; k < tiles.size() && k < first + Lookahead; ++k)
            {
                const Vec2 p = centre(tiles[k]);
                routeCost += distance(prior, p) * (m.weight[std::size_t(tiles[k])] ? weight(tiles[k]) : 1.0);
                prior = p;
                const double span = distance(anchor, p);
                const int samples = std::max(1, int(std::ceil(span / .25)));
                const double each = span / samples;
                double direct = 0;
                bool clear = true;
                for (int sample = 1; sample <= samples && clear; ++sample)
                {
                    // (tileOf, its column and row kept for the walk grid's border.)
                    const double f = double(sample) / samples;
                    const int tx = std::clamp(int(std::floor(anchor.x + (p.x - anchor.x) * f)), 0, w - 1),
                              ty = std::clamp(int(std::floor(anchor.y + (p.y - anchor.y) * f)), 0, h - 1), t = ty * w + tx;
                    clear = walk[std::size_t(ty + 1) * std::size_t(pw) + std::size_t(tx + 1)] != 0;
                    direct += each * (m.weight[std::size_t(t)] ? weight(t) : 1.0);
                }
                if (!clear)
                    break;
                if (direct <= routeCost + .05)
                    chosen = k;
            }
            anchor = centre(tiles[chosen]);
            result.way.push_back(anchor);
            first = chosen + 1;
        }
        if (result.way.empty())
            result.way.push_back(targets[result.which]);
        else
            result.way.back() = targets[result.which];
    }
    for (const int t : s.touched)
        g[std::size_t(t)] = std::numeric_limits<float>::infinity(), previous[std::size_t(t)] = -1;
    s.touched.clear();
    for (const auto b : s.opened)
        walk[b] = 0;
    for (const Vec2 t : targets)
        s.wanted[std::size_t(tileOf(t))] = 0;
    if (roadWays_.size() >= roadWaysKept_)
        roadWays_.clear();
    roadWays_.emplace(key, result);
    return result;
}

const Door* World::roadCrossing(const std::string& walker, const std::string& cellId, Vec2 from, const std::vector<const Door*>& ways)
{
    if (ways.empty())
        return nullptr;
    if (ways.size() == 1 || !roadMaps_.count(cellId))
        return ways.front();
    auto& kept = crossings_[walker];
    if (std::get<0>(kept) == cellId && std::get<1>(kept) == ways.front()->targetCell)
        for (const Door* way : ways)
            if (way->id == std::get<2>(kept))
                return way;
    std::vector<Vec2> targets;
    for (const Door* way : ways)
        targets.push_back(way->position);
    const auto best = roadWay(cellId, from, targets);
    const Door* chosen = best.which < ways.size() ? ways[best.which] : ways.front();
    kept = {cellId, ways.front()->targetCell, chosen->id};
    return chosen;
}

bool World::nearPortal(const std::string& cellId, Vec2 p, double within) const
{
    constexpr double Square = 2.0;                  // No wider than `within` is ever asked to be.
    auto grid = portalGrid_.find(cellId);
    if (grid == portalGrid_.end())
    {
        std::map<std::pair<long, long>, std::vector<const Door*>> squares;
        for (const Door* d : doorsIn(cellId))
            if (d->portal)
                squares[{long(std::floor(d->position.x / Square)), long(std::floor(d->position.y / Square))}].push_back(d);
        grid = portalGrid_.emplace(cellId, std::move(squares)).first;
    }
    const long x = long(std::floor(p.x / Square)), y = long(std::floor(p.y / Square));
    for (long dy = -1; dy <= 1; ++dy)
        for (long dx = -1; dx <= 1; ++dx)
            if (const auto found = grid->second.find({x + dx, y + dy}); found != grid->second.end())
                for (const Door* d : found->second)
                    if (distance(p, d->position) < within)
                        return true;
    return false;
}

namespace
{
bool isAwake(const Entity& e)
{
    return e.dead || !e.offstage || !e.npc || !e.gift.empty() || e.tendUntil > 0 || e.downedLeft > 0;
}

// RATW_CHECK_KEPT set: every kept list is held against a fresh look each time it is used, and a difference stops the
// program (what is kept must hold everyone a fresh look would find, in the same order).
const bool CheckKept = std::getenv("RATW_CHECK_KEPT") != nullptr;

template <class Kept, class Fresh>
void checkKept(const char* what, const Kept& kept, const Fresh& fresh)
{
    auto at = kept.begin();
    for (const auto* entry : fresh)
    {
        while (at != kept.end() && *at != entry)
            ++at;
        if (at == kept.end())
        {
            std::fprintf(stderr, "kept %s list is missing %s\n", what, entry->first.c_str());
            std::abort();
        }
        ++at;
    }
}
}

void World::gatherAwake()
{
    // Kept from the last gathering while the entities are the same ones and nothing has marked them.
    const auto generation = entities_.generation();
    if (!awakeMarked_.set.exchange(false, std::memory_order_relaxed) && generation == awakeOf_)
    {
        if (CheckKept)
        {
            std::vector<const EntityMap::value_type*> fresh;
            for (const auto& entry : entities_.inOrder())
                if (isAwake(entry.second))
                    fresh.push_back(&entry);
            checkKept("awake", awake_, fresh);
        }
        return;
    }
    awakeOf_ = generation;
    awake_.clear();
    for (auto& entry : entities_.inOrder())
        if (isAwake(entry.second))
            awake_.push_back(&entry);
}

bool World::anyoneOnstage() const
{
    for (const auto& entry : onstage())
        if (!entry.second.offstage && !entry.second.dead)
            return true;
    return false;
}

std::uint64_t World::legsDigest() const
{
    std::uint64_t h = 1469598103934665603ULL;
    const auto mix = [&](const void* data, std::size_t size) {
        for (std::size_t b = 0; b < size; ++b)
            h = (h ^ static_cast<const unsigned char*>(data)[b]) * 1099511628211ULL;
    };
    const auto text = [&](const std::string& t) { mix(t.data(), t.size() + 1); };
    for (const auto& [id, leg] : legs_)
    {
        text(id);
        text(leg.goalCell);
        text(leg.intoCell);
        mix(&leg.crossing, 1);
        for (const double v : {leg.goal.x, leg.goal.y, leg.to.x, leg.to.y, leg.arrival.x, leg.arrival.y, leg.arriveAt, leg.from.x,
                               leg.from.y, leg.setOff})
            mix(&v, sizeof v);
        for (const auto& p : leg.way)
        {
            mix(&p.x, sizeof p.x);
            mix(&p.y, sizeof p.y);
        }
    }
    return h;
}

void World::keepLists() const
{
    const auto generation = entities_.generation();
    if (!listsMarked_.set.exchange(false, std::memory_order_relaxed) && generation == listsOf_)
    {
        if (CheckKept)
        {
            std::vector<const EntityMap::value_type*> players, onstage;
            for (const auto& entry : entities_.inOrder())
            {
                if (!entry.second.npc)
                    players.push_back(&entry);
                if (!entry.second.offstage)
                    onstage.push_back(&entry);
            }
            checkKept("players", players_, players);
            checkKept("onstage", onstage_, onstage);
        }
        return;
    }
    listsOf_ = generation;
    players_.clear();
    onstage_.clear();
    for (auto& entry : entities_.inOrder())
    {
        if (!entry.second.npc)
            players_.push_back(&entry);
        if (!entry.second.offstage)
            onstage_.push_back(&entry);
    }
}

void World::separate(double dt)
{
    // Bodies (step::BodyRadius): no two wolves in a cell stand closer than a body's width. Each step, every pair
    // that overlaps is pushed apart, half each, so a wolf walking into another nudges it aside and is slowed by it;
    // a crowd presses and gives way. Two who can't be moved: a wolf lying downed (a body on the ground), and a
    // player whose page walks it (the page nudges its own wolf: Client/src/game/state.ts); the other takes it all.
    // Only characters in the same cell push each other apart. Grouping them by cell first, keeping ID order within
    // each group, visits the same pairs in the same order as comparing everyone with everyone.
    constexpr double Body = step::BodyRadius * 2;
    auto& byCell = separateScratch_;
    // Grouped by a hash of the cell (cells don't touch, so the groups' order doesn't matter), the name only where two
    // hashes meet: the same groups, in the same ID order within each, without comparing names at every step.
    // The same wolves in the same cells as at the last step (the usual case: the awake change only with the schedules,
    // and cells only on crossing): the same groups, kept.
    auto& who = separateNow_;
    who.clear();
    for (auto& entry : awake())
        if (!entry.second.offstage && !entry.second.dead && (battles_.empty() || !inBattle(entry.first)))
            who.push_back(&entry.second);           // (Nobody pushes a wolf frozen in a fight's lineup.)
    bool same = who == separateWho_;
    for (std::size_t i = 0; same && i < who.size(); ++i)
        same = who[i]->cellId == separateCells_[i];
    if (!same)
    {
        byCell.clear();
        auto& keyed = separateKeys_;
        keyed.clear();
        const std::hash<std::string> hashOf;
        for (Entity* e : who)
            keyed.push_back({hashOf(e->cellId), e});
        std::stable_sort(keyed.begin(), keyed.end(), [](const auto& x, const auto& y) {
            return x.first != y.first ? x.first < y.first : x.second->cellId < y.second->cellId;
        });
        for (const auto& k : keyed)
            byCell.push_back(k.second);
        separateWho_ = who;
        separateCells_.clear();
        for (const Entity* e : who)
            separateCells_.push_back(e->cellId);
    }
    const auto fixed = [this](const Entity& e) {
        return e.downedLeft > 0 || e.clientWalks || e.sceneHoldTick == ticks_;
    };
    // At rest: going nowhere (no route, no keys). Two at rest press together a little and settle there (Rest of a
    // body's width apart) rather than pushing every step in a corner or a crowd with nowhere to go; anyone walking
    // still nudges them a full body's width.
    constexpr double Rest = .8;
    const auto resting = [](const Entity& e) { return e.path.empty() && std::abs(e.input.x) < 1e-9 && std::abs(e.input.y) < 1e-9; };
    for (int pass = 0; pass < 2; ++pass)
        for (std::size_t first = 0, end = 0; first < byCell.size(); first = end)
        {
            end = first + 1;
            while (end < byCell.size() && byCell[end]->cellId == byCell[first]->cellId)
                ++end;
            // A crowd is bucketed by where each stood as this pass began, and only pairs in touching buckets are
            // compared, still in the same order. Each push is at most MaxPush, so across one pass nobody moves
            // anywhere near Slack; a pair further apart than a bucket at the start can't touch before it ends.
            const double maxPush = std::min(.2, 4 * dt);
            const double slack = std::max(.25, 4 * maxPush), bucket = Body + slack;
            constexpr std::size_t Crowd = 24;
            std::vector<std::size_t> later;
            const bool crowded = end - first > Crowd;
            const auto* c = cell(byCell[first]->cellId);
            if (!c)
                continue;
            // A bucket as one number (x and y, offset to stay positive, in 32 bits each), so the crowd's buckets are a
            // sorted list rather than a map built afresh every pass.
            const auto bucketOf = [bucket](Vec2 p) {
                return (std::uint64_t(std::uint32_t(long(std::floor(p.x / bucket)) + (1L << 30))) << 32) |
                       std::uint32_t(long(std::floor(p.y / bucket)) + (1L << 30));
            };
            auto& buckets = separateBuckets_;
            auto& startBucket = separateStart_;
            buckets.clear();
            startBucket.clear();
            // Or, as a crowd mostly is, over a few hundred buckets across: a grid of them over where the crowd stands,
            // each a list of its own (in ID order), with a margin of empty buckets all round.
            auto& head = separateHead_;
            auto& next = separateNext_;
            long left = 0, top = 0, across = 0;
            bool grid = false;
            const auto xOf = [](std::uint64_t key) { return long(key >> 32) - (1L << 30); };
            const auto yOf = [](std::uint64_t key) { return long(key & 0xffffffffu) - (1L << 30); };
            const auto slot = [&](std::uint64_t key) { return (yOf(key) - top + 1) * across + xOf(key) - left + 1; };
            if (crowded)
            {
                long right = 0, bottom = 0;
                for (std::size_t k = first; k < end; ++k)
                {
                    startBucket.push_back(bucketOf(byCell[k]->position));
                    const long x = xOf(startBucket.back()), y = yOf(startBucket.back());
                    left = k == first ? x : std::min(left, x);
                    right = k == first ? x : std::max(right, x);
                    top = k == first ? y : std::min(top, y);
                    bottom = k == first ? y : std::max(bottom, y);
                }
                across = right - left + 3;
                const long down = bottom - top + 3;
                grid = across * down <= (1L << 18);           // (A cell 256 tiles across is some 110,000.)
                if (grid)
                {
                    if (head.size() < std::size_t(across * down))
                        head.resize(std::size_t(across * down), -1);
                    next.resize(end - first);
                    for (std::size_t k = end; k-- > first;)  // (Last first, so each list runs in ID order.)
                    {
                        const auto b = std::size_t(slot(startBucket[k - first]));
                        next[k - first] = head[b];
                        head[b] = int(k - first);
                    }
                }
                else
                {
                    for (std::size_t k = first; k < end; ++k)
                        buckets.push_back({startBucket[k - first], k});
                    std::sort(buckets.begin(), buckets.end());
                }
            }
            const WalkingGrid walking(*this, *c);
            const auto passableHere = [&](Vec2 p, const Tile* from) {   // (passable(), with the cell and its grid at hand.)
                const auto start = groundOf(*from);
                return finite(p) && step::passable(walking, {p.x, p.y}, &start);
            };
            for (std::size_t i = first; i < end; ++i)
            {
                later.clear();
                if (grid)
                {
                    const long at = slot(startBucket[i - first]);
                    for (const long row : {at - across, at, at + across})
                        for (long b = row - 1; b <= row + 1; ++b)
                            for (int m = head[std::size_t(b)]; m >= 0; m = next[std::size_t(m)])
                                if (first + std::size_t(m) > i)
                                    later.push_back(first + std::size_t(m));
                    std::sort(later.begin(), later.end());
                }
                else if (crowded)
                {
                    // The three buckets of a column (y-1 to y+1) lie together in the sorted list: one search each.
                    const std::uint64_t home = startBucket[i - first];
                    for (std::int64_t dx = -1; dx <= 1; ++dx)
                    {
                        const std::uint64_t column = home + std::uint64_t(dx * (std::int64_t(1) << 32));
                        for (auto it = std::lower_bound(buckets.begin(), buckets.end(), std::pair<std::uint64_t, std::size_t>{column - 1, 0});
                             it != buckets.end() && it->first <= column + 1; ++it)
                            if (it->second > i)
                                later.push_back(it->second);
                    }
                    std::sort(later.begin(), later.end());
                }
                else
                    for (std::size_t j = i + 1; j < end; ++j)
                        later.push_back(j);
                for (const auto j : later)
                {
                    auto& a = *byCell[i];
                    auto& b = *byCell[j];
                    const double apart = resting(a) && resting(b) ? Body * Rest : Body;
                    const double ex = a.position.x - b.position.x, ey = a.position.y - b.position.y;
                    if (ex * ex + ey * ey >= apart * apart)
                        continue;               // (Mostly: the square first, the root only for those touching.)
                    const double d = distance(a.position, b.position);
                    if (d >= apart)
                        continue;               // (Pushes never cross a door or a cell's edge: passable() is this cell.)
                    a.pressedAt = b.pressedAt = time_;   // (Held by a body, not the ground: heldOff.)
                    if (!resting(b))
                        a.pressedByWalkerAt = time_;
                    if (!resting(a))
                        b.pressedByWalkerAt = time_;
                    const bool aFixed = fixed(a), bFixed = fixed(b);
                    if (aFixed && bFixed)
                        continue;
                    Vec2 n;
                    if (d > Epsilon)
                        n = {(a.position.x - b.position.x) / d, (a.position.y - b.position.y) / d};
                    else
                    {
                        // On the very same spot: apart along a direction fixed by who they are, so it's the same
                        // every time.
                        std::uint64_t h = 1469598103934665603ULL;
                        for (const unsigned char ch : a.id + '|' + b.id)
                            h = (h ^ ch) * 1099511628211ULL;
                        const double angle = double(h % 6283) / 1000.0;
                        n = {std::cos(angle), std::sin(angle)};
                    }
                    const double overlap = apart - d;
                    const double shareA = aFixed ? 0 : bFixed ? 1 : .5, shareB = 1 - shareA;
                    const auto* ta = c->tile(int(a.position.x), int(a.position.y));
                    const auto* tb = c->tile(int(b.position.x), int(b.position.y));
                    const double pushA = std::min(overlap * shareA, maxPush), pushB = std::min(overlap * shareB, maxPush);
                    const Vec2 pa{a.position.x + n.x * pushA, a.position.y + n.y * pushA},
                        pb{b.position.x - n.x * pushB, b.position.y - n.y * pushB};
                    // Never into a wall or up a step too high: one against a wall leaves it to the other.
                    const bool aMoves = pushA > 0 && ta && passableHere(pa, ta);
                    const bool bMoves = pushB > 0 && tb && passableHere(pb, tb);
                    if (aMoves)
                        a.position = pa;
                    if (bMoves)
                        b.position = pb;
                    if (aMoves != bMoves && !aFixed && !bFixed)
                    {
                        // One couldn't give way: the other takes the rest.
                        auto& mover = aMoves ? a : b;
                        const double sign = aMoves ? 1 : -1, more = std::min(overlap * .5, maxPush);
                        const Vec2 further{mover.position.x + sign * n.x * more, mover.position.y + sign * n.y * more};
                        const auto* tm = c->tile(int(mover.position.x), int(mover.position.y));
                        if (tm && passableHere(further, tm))
                            mover.position = further;
                    }
                }
            }
            if (grid)
                for (std::size_t k = first; k < end; ++k)
                    head[std::size_t(slot(startBucket[k - first]))] = -1;   // (Empty again for the next crowd.)
        }
}

Result World::relocateResident(const std::string& id, const std::string& destination, double x, double y)
{
    ensureLoaded(destination);
    auto* actor = entity(id);
    const auto* targetCell = cell(destination);
    const auto* life = society_.resident(id);
    // Ordinary residents: the demo's "resident" role, or an authored world's civilians (doc 32: settling at a Hold).
    if (!actor || !actor->npc || !life || (life->role != "resident" && life->role != "civilian") || !actor->leaderId.empty() ||
        actor->state == "following" || !targetCell || !std::isfinite(x) || !std::isfinite(y) ||
        x < .5 || y < .5 || x > targetCell->width - .5 || y > targetCell->height - .5)
        return {false, "Choose an existing, non-recruited resident and a traversable home; essential jobs are protected.", id};
    const auto* tile = targetCell->tile(int(x), int(y));
    if (!tile || !passable(destination, {x, y}, tile))
        return {false, "The proposed home is blocked.", id};
    if (!cachedSteps(actor->cellId).count(destination) || (actor->cellId == destination &&
        distance(actor->position, {x, y}) > .35 && findPath(*actor, {x, y}, true).empty()))
        return {false, "No authored route reaches the proposed home.", id};
    if (!society_.relocate(id, destination, x, y)) return {false, "Resident already relocating or invalid home.", id};
    stop(id);
    recordEvent({"relocation", id, {}, {}, 0, 0, {}, 0, 0, "new home in " + destination});
    return {true, "Relocation accepted; the resident must physically arrive before the home changes.", id};
}

Result World::teleport(const std::string& id, const std::string& cellId, double x, double y)
{
    auto* a = entity(id);
    if (!a)
        return {false, "They aren't in the world.", id};
    if (inBattle(id))
        return {false, a->name + " is in a fight.", id};
    if (!ensureLoaded(cellId).ok)
        return {false, "No such place.", id};
    const auto* destination = cell(cellId);
    if (!destination || !std::isfinite(x) || !std::isfinite(y) || x < 0 || y < 0 || x >= destination->width || y >= destination->height)
        return {false, "That isn't a tile of " + (destination ? destination->name : cellId) + ".", id};
    const Vec2 at{std::floor(x) + .5, std::floor(y) + .5};
    const auto* tile = destination->tile(int(at.x), int(at.y));
    if (!tile || tile->solid || !passable(cellId, at, tile))
        return {false, "No one can stand there.", id};
    stop(id);
    a->cellId = cellId;
    a->position = at;
    a->velocity = {};
    a->input = {};
    a->path.clear();
    a->turning = false;
    pendingPortals_.erase(id);
    a->transitioned = true;
    if (!a->npc)
        observe(id);
    return {true, a->name + " is now in " + destination->name + ".", id};
}

void World::advanceClock(double seconds)
{
    // As a tick's steps move the clock (World::tick), with nothing else of the tick: the frozen simulator's world.
    while (seconds > Epsilon)
    {
        const double step = std::min(seconds, 60.0);
        seconds -= step;
        time_ += step;
        calendarDays_ = std::min(calendar::MaxGameDays, calendarDays_ + step / DaySeconds);
        const auto slot = std::int64_t(std::floor(calendarDays_ * 4));
        if (slot != climateSlot_)
            climateSlot_ = slot;
        refreshWeatherField();
    }
}

void World::restage()
{
    if (!tiered())
        return;
    const auto stage = stageCells();
    for (auto& entry : entities_.inOrder())
        if (entry.second.npc)
            placeOnStage(entry.second, stage);
}

bool World::replayPlace(const std::string& id, const std::string& cellId, Vec2 at, bool moving, const std::string& posture,
                        bool offstage)
{
    auto* e = entity(id);
    if (!e || !ensureLoaded(cellId).ok || !cell(cellId))
        return false;
    e->cellId = cellId;
    e->position = at;
    e->path.clear();
    e->input = {};
    e->turning = false;
    e->velocity = moving ? Vec2{.5, 0} : Vec2{};    // (Walking: the director passes over them, as over anyone walking.)
    if (!posture.empty() && stablePosture(posture))
        e->posture = posture;
    e->offstage = offstage;
    return true;
}

Result World::addVisitor(const std::string& id, const std::string& name, const std::string& description, const Appearance& look,
                         const std::string& cellId, double x, double y, double minutes)
{
    if (id.empty() || entity(id))
        return {false, "Someone already has that ID.", id};
    if (name.empty() || name.size() > 60)
        return {false, "Give them a name (up to 60 letters).", id};
    if (!std::isfinite(minutes) || minutes < 1 || minutes > 24 * 60)
        return {false, "They stay between a minute and a day.", id};
    if (!ensureLoaded(cellId).ok || !cell(cellId))
        return {false, "No such place.", id};
    const auto* place = cell(cellId);
    if (!std::isfinite(x) || !std::isfinite(y) || x < 0 || y < 0 || x >= place->width || y >= place->height)
        return {false, "That isn't a tile of " + place->name + ".", id};
    const Vec2 at{std::floor(x) + .5, std::floor(y) + .5};
    const auto* tile = place->tile(int(at.x), int(at.y));
    if (!tile || tile->solid || !passable(cellId, at, tile))
        return {false, "No one can stand there.", id};
    Entity e;
    e.id = id;
    e.name = name;
    e.description = description.empty() ? "A stranger, passing through." : description;
    e.appearance = look;
    e.cellId = cellId;
    e.position = at;
    e.npc = true;
    e.transient = true;
    e.age = 30;
    entities_[id] = std::move(e);
    index_.dirty = true;
    visitors_[id] = time_ + minutes * 60;
    return {true, name + " is in " + place->name + " for " + std::to_string(int(minutes)) + " minutes.", id};
}

Result World::sendVisitorAway(const std::string& id)
{
    if (!visitors_.erase(id))
        return {false, "They aren't a temporary visitor.", id};
    if (entity(id))
        removeRoadFolk(id);                         // (Takes anyone out of the world and its indexes.)
    return {true, "They are gone.", id};
}

void World::updateSchedules()
{
    scheduleStage_ = 0;
    continueSchedules(1e18);                        // All of it, now.
}

bool World::continueSchedules(double budgetMs)
{
    using Clock = std::chrono::steady_clock;
    // (No clock at all when nothing needs it: deterministic, by count, with the profile's clocks off.)
    const bool clocked = !deterministic_ || profiling_;
    const auto begun = clocked ? Clock::now() : Clock::time_point{};
    const auto spent = [&] {
        return !deterministic_ && std::chrono::duration<double, std::milli>(Clock::now() - begun).count() >= budgetMs;
    };
    while (scheduleStage_ >= 0)
    {
        if (scheduleStage_ > 0 && spent())
            return false;                           // The rest next step.
        const int stage = std::min(scheduleStage_, 5);
        const auto stageBegun = profiling_ ? Clock::now() : Clock::time_point{};
        struct StageTime
        {
            double& into;
            Clock::time_point begun;
            bool timed;
            ~StageTime()
            {
                if (timed)
                    into += std::chrono::duration<double, std::milli>(Clock::now() - begun).count();
            }
        } stageTime{profile_.stages[stage], stageBegun, profiling_};
        switch (scheduleStage_)
        {
        case 0:
        {
            if (!homesReady_)
                furnishHomes();
            // Where everyone is, for the society, only when it has someone to decide for: anyone a player may see
            // (onstage) every second, the unseen every Society::UnseenStep seconds.
            // Birthdays: nobody's is due while the earliest last one (as of the last look over the same entities) was
            // under a year ago. A birthday only ever moves later; anyone new makes a new generation.
            const bool due = entities_.generation() != agesOf_ || !(calendarDays_ - firstBirthday_ + 1e-8 < calendar::DaysPerYear);
            if (due || CheckKept)
            {
                firstBirthday_ = std::numeric_limits<double>::infinity();
                for (auto& pair : entities_.inOrder())
                {
                    if (advanceAge(pair.second, calendarDays_) && !due)
                    {
                        std::fprintf(stderr, "kept birthdays missed %s's\n", pair.first.c_str());
                        std::abort();
                    }
                    const double last = pair.second.lastBirthdayDay;
                    firstBirthday_ = last >= 0 ? std::min(firstBirthday_, last) : -std::numeric_limits<double>::infinity();
                }
                agesOf_ = entities_.generation();
            }
            bool anySeen = false;
            for (const auto& pair : onstage())
                anySeen = anySeen || (pair.second.npc && !pair.second.offstage && !pair.second.dead);
            static const std::map<std::string, LifeBody> noBodies;
            const bool withBodies = society_.needsBodies(.5, calendarDays_, anySeen);
            if (withBodies)
            {
                // The living, in ID order (the dead keep no schedule: no work, no hunger, no walking): written over the
                // last ones in place while they are the same people, else made afresh.
                const auto bodyOf = [](const Entity& e, LifeBody& b) {
                    b.cell = e.cellId;
                    b.x = e.position.x;
                    b.y = e.position.y;
                    b.companion = !e.leaderId.empty() || e.state == "following"sv;
                    b.age = e.age;
                    b.unseen = e.offstage;
                };
                auto kept = bodies_.begin();
                bool same = true;
                for (const auto& pair : entities_.inOrder())
                {
                    if (pair.second.dead)
                        continue;
                    if (kept == bodies_.end() || kept->first != pair.first)
                    {
                        same = false;
                        break;
                    }
                    bodyOf(pair.second, kept->second);
                    ++kept;
                }
                if (!same || kept != bodies_.end())
                {
                    bodies_.clear();
                    for (const auto& pair : entities_.inOrder())
                        if (!pair.second.dead)
                            bodyOf(pair.second, bodies_.emplace_hint(bodies_.end(), pair.first, LifeBody{})->second);
                }
            }
            planDays();
            ensureTradePoints();                    // (Doc 79, 5.1: the markets, found again after a load or a roster move.)
            const bool decided = society_.decidesWithin(.5);
            society_.tick(.5, calendarDays_, int(calendar::calendarAt(calendarDays_).season), withBodies ? bodies_ : noBodies);
            unseenErrands_ = decided && society_.unseenDecided();   // (The unseen go about what they decided, below.)
            absorbJournal();
            ++scheduleStage_;
            break;
        }
        case 1:
            tendBonds();
            ++scheduleStage_;
            break;
        case 2:
            tendRoads();
            ++scheduleStage_;
            break;
        case 3:
            tendCrime();
            tendStreet();                           // (Doc 79, Phase 6: beggars, alms, runners, the dole, sleepers.)
            errandCursor_.clear();
            errandStage_ = tiered() ? stageCells() : std::set<std::string>{};
            ++scheduleStage_;
            break;
        case 4:
        {
            // When a shift changes, a whole town sets off at once: routes are not planned here; whoever needs one
            // waits for planWantedRoutes, a few a tick. The errands go a resident at a time, in ID order from where
            // the last step stopped.
            RouteBudget budget{0, searchExpanded_, 0, 0, true};
            int sinceCheck = 0;
            if (errandCursor_.empty())
            {
                // First, who is on the stage (the cells near players) and who isn't: each by where it stands. Then the
                // cells anyone on the stage stands in: elsewhere a goal is nobody else's (spotNear, spotTaken), and is
                // not asked about.
                if (tiered())
                {
                    // With nobody's stage anywhere (no player: an economy run), an NPC offstage stays offstage unless
                    // it keeps with a leader: those alone are looked at (placeOnStage would leave the rest as they are).
                    const bool noStage = errandStage_.empty();
                    for (auto& entry : entities_.inOrder())
                    {
                        auto& e = entry.second;
                        if (e.npc && !(noStage && e.offstage && e.leaderId.empty() && e.state != "following"sv))
                            placeOnStage(e, errandStage_);
                    }
                }
                standing_.clear();
                errandsOnstage_ = false;
                for (const auto& entry : onstage())
                    if (!entry.second.offstage && !entry.second.dead)
                    {
                        standing_.insert(entry.second.cellId);
                        errandsOnstage_ = errandsOnstage_ || entry.second.npc;
                    }
            }
            // Those keeping up with something that moves go about it every pass, seen or not: a caravan's escorts, the
            // watch after someone, a thief after its mark.
            following_.clear();
            for (const auto& c : roads_.caravans)
            {
                if (c.status == "travelling"sv)
                    following_.insert(c.escorts.begin(), c.escorts.end());
                if (!c.driver.empty() && c.status != "arrived"sv)
                    following_.insert(c.driver);    // (Its carter keeps with it: doc 79, D26.)
            }
            for (const auto& entry : pursuits_)
                following_.insert(entry.first);
            for (const auto& entry : marks_)
                following_.insert(entry.first);
            if (!unseenErrands_ && !errandsOnstage_ && following_.empty())
            {
                ++scheduleStage_;                   // (Nobody's errand this pass: no one on the stage, and not the unseen's step.)
                break;
            }
            indexErrands();                         // (Who has work on the roads, as things stand this pass.)
            // (Each one's life, walked alongside: both go in ID order.)
            const auto& lives = society_.state().residents;
            auto lifeAt = lives.upper_bound(errandCursor_);
            for (auto it = entities_.upper_bound(errandCursor_); it != entities_.end(); ++it)
            {
                // (The clock looked at every 4: a Country keeper's or hand's errand is about a millisecond, and 32 of them
                // ran a shift change's tick 10 ms past its budget. Never in a deterministic run: spent() is then false.)
                if (++sinceCheck >= 4)
                {
                    sinceCheck = 0;
                    if (spent())
                        return false;               // On from here next step.
                }
                errandCursor_ = it->first;
                auto& e = it->second;
                if (e.offstage && !unseenErrands_ && !following_.count(it->first))
                    continue;                       // Out of sight: on the unseen's step (Society::UnseenStep).
                if (e.transient || e.sceneDirected)
                    continue;                       // Road folk and the actors in a scene have their own routes.
                while (lifeAt != lives.end() && lifeAt->first < it->first)
                    ++lifeAt;
                const auto* life = lifeAt != lives.end() && lifeAt->first == it->first ? &lifeAt->second : nullptr;
                // (One with no home has no goal of its own, but may beg or sleep by a warm wall: doc 79, Phase 6.)
                if (!e.npc || !life || (life->goalCell.empty() && !beggars_.count(it->first) && !warmWall_.count(it->first)) ||
                    !e.leaderId.empty() || e.state == "following"sv) continue;
                if (e.state == "beaten down"sv || e.downedLeft > 0 || inBattle(it->first)) continue;   // Lying where they fell, or fighting.
                // The watch and the gaol, then work on the road, come before the day's plan. (The plan's own words are
                // read where they are; an errand's are its own.)
                std::string errandTask, errandReason, errandCell;
                Vec2 target{life->goalX, life->goalY};
                const bool onErrand = crimeErrand(it->first, errandTask, errandReason, errandCell, target) ||
                                      errand(it->first, *life, errandTask, errandReason, errandCell, target);
                const std::string& task = onErrand ? errandTask : life->task;
                const std::string& reason = onErrand ? errandReason : life->reason;
                const std::string& goalCell = onErrand ? errandCell : life->goalCell;
                if (goalCell.empty())
                    continue;                       // (One with no home and no errand: it stays where it is.)
                // "task — reason" (built only when it has changed).
                static const std::string Dash = " — ";
                if (e.activity.size() != task.size() + Dash.size() + reason.size() || e.activity.compare(0, task.size(), task) != 0 ||
                    e.activity.compare(task.size(), Dash.size(), Dash) != 0 ||
                    e.activity.compare(task.size() + Dash.size(), reason.size(), reason) != 0)
                {
                    stop(e.id);
                    e.activity = task + Dash + reason;
                }
                // Bodies: no two stand on one point. Awake outdoor NPCs (market folk, wharf hands, townsfolk)
                // gently stroll around their post every ~25-35s instead of standing frozen like statues all day.
                const bool sleeping = task == "sleep"sv || task == "sleeping by the warm wall"sv;
                if (!e.offstage && !sleeping && !onErrand && e.state != "talking"sv)
                {
                    if (const auto* gc = cell(goalCell); gc && gc->outdoors && e.cellId == goalCell && distance(e.position, target) <= 8.5)
                    {
                        const std::size_t idHash = std::hash<std::string>{}(e.id);
                        const long long period = 24 + static_cast<long long>(idHash % 15);
                        const long long phase = static_cast<long long>((idHash >> 8) % static_cast<std::size_t>(period));
                        const long long bucket = (static_cast<long long>(time_) + phase) / period;
                        const std::size_t h = std::hash<std::string>{}(e.id + "|" + std::to_string(bucket));
                        if ((h % 10) < 7)
                        {
                            const double angle = double((h >> 4) % 360) * 0.017453292519943295;
                            const double dist = 2.0 + double((h >> 13) % 45) * 0.1;
                            const Vec2 cand{std::floor(target.x + std::cos(angle) * dist) + 0.5,
                                            std::floor(target.y + std::sin(angle) * dist) + 0.5};
                            if (standable(goalCell, cand) && !spotTaken(e, goalCell, cand))
                                target = cand;
                        }
                    }
                }
                const bool crowded = standing_.count(goalCell) > 0;   // (Anyone on the stage there to take its spot.)
                const bool close = e.cellId == goalCell && distance(e.position, target) <= 3;
                // There already, on the goal or near enough with it taken, needs no spot of their own looked for (each
                // look is up to seventeen places, each checked against everyone in the cell): only those still coming.
                bool arrived = e.cellId == goalCell &&
                               (distance(e.position, target) <= .35 ||
                                (distance(e.position, target) <= 1.2 && crowded && spotTaken(e, goalCell, target)));
                Vec2 spot = target;
                if (!arrived)
                {
                    spot = close && crowded ? spotNear(e, goalCell, target) : target;
                    arrived = e.cellId == goalCell && distance(e.position, spot) <= .35;
                }
                if (arrived && !e.path.empty())
                    stop(e.id);
                if (arrived)
                {
                    if (sleeping && e.posture != "lying"sv)
                    {
                        if (e.offstage)
                            settle(e, "lying");
                        else
                            setPosture(e.id, "lying");
                    }
                    continue;
                }
                if (onErrand && e.offstage && ridesAlong(e, goalCell, spot))
                    continue;                       // (A carter unseen with his wagon unseen: beside it, as it goes.)
                headFor(e, task, goalCell, spot, budget);
            }
            ++scheduleStage_;
            break;
        }
        default:
            if (tiered())
            {
                // What streaming keeps in memory until the next update: the surroundings of everyone onstage.
                tierWanted_.clear();
                const std::string* last = nullptr;  // (The cell itself and its seams once for a run of those in it.)
                for (const auto& entry : onstage())
                    if (!entry.second.offstage)
                    {
                        nearCells(entry.second, tierWanted_, !last || *last != entry.second.cellId);
                        last = &entry.second.cellId;
                    }
            }
            scheduleStage_ = -1;
            break;
        }
    }
    return true;
}

void World::furnishHomes()
{
    // Every home indoors has its stores: a household living in a cell that is outdoors (a camp, the open road) has none.
    homesReady_ = true;
    std::set<std::string> homes;
    for (const auto& [id, life] : society_.state().residents)
        if (const auto* c = cell(life.homeCell); c && !c->outdoors)
            homes.insert(life.homeCell);
    society_.furnishHomes(homes);
    for (const auto& home : homes)
        if (const auto* c = cell(home); c && c->loaded)
        {
            placeHomeStores(home);
            placeBeds(home);
        }
    society_.setHomeStores(homeStoreSpots_);
    society_.setBeds(beds_);
}

std::vector<std::pair<int, int>> World::bedTiles(const std::string& cellId) const
{
    std::vector<std::pair<int, int>> out;
    const auto* c = cell(cellId);
    if (!c || !c->loaded)
        return out;
    for (int y = 0; y < c->height; ++y)
        for (int x = 0; x < c->width; ++x)
            if (const auto* t = c->tile(x, y); t && !t->solid && (t->glyph == 'b' || t->glyph == 'z'))
                out.push_back({x, y});
    return out;
}

std::vector<std::pair<int, int>> World::spareBeds(const std::string& cellId) const
{
    // A home's beds nobody of the household is given (placeBeds): what its head may let (doc 54, 4).
    std::set<std::pair<int, int>> taken;
    for (const auto& [id, spot] : beds_)
        if (spot.cell == cellId)
            taken.insert({int(std::floor(spot.x)), int(std::floor(spot.y))});
    for (const auto& [id, life] : society_.state().residents)
        if (life.homeCell == cellId)
            taken.insert({int(std::floor(life.homeX)), int(std::floor(life.homeY))});
    std::vector<std::pair<int, int>> out;
    for (const auto& t : bedTiles(cellId))
        if (!taken.count(t))
            out.push_back(t);
    return out;
}

std::vector<std::string> World::placeBeds(const std::string& cellId)
{
    // Up to four to a bed (doc 36). Each sleeps on the bed their home spot is on while it has room, else on the
    // nearest bed in the home with room, else where they were (the floor). One alone on a bed has its middle; two to
    // four have its quarters, half a tile apart, so their bodies don't press.
    const auto* c = cell(cellId);
    std::vector<std::string> set;
    if (!c || !c->loaded || c->outdoors)
        return set;
    const auto isBed = [](const Tile* t) { return t && !t->solid && (t->glyph == 'b' || t->glyph == 'z'); };
    std::vector<std::pair<int, int>> beds;
    for (int y = 0; y < c->height; ++y)
        for (int x = 0; x < c->width; ++x)
            if (isBed(c->tile(x, y)))
                beds.push_back({x, y});
    if (beds.empty())
        return set;
    std::map<std::pair<int, int>, std::vector<std::string>> sleepers;
    std::vector<std::pair<std::string, Vec2>> members;
    for (const auto& [id, life] : society_.state().residents)
        if (life.homeCell == cellId)
            members.push_back({id, {life.homeX, life.homeY}});
    std::vector<std::pair<std::string, Vec2>> waiting;
    for (const auto& [id, home] : members)
    {
        const std::pair<int, int> tile{int(std::floor(home.x)), int(std::floor(home.y))};
        if (isBed(c->tile(tile.first, tile.second)) && sleepers[tile].size() < 4)
            sleepers[tile].push_back(id);
        else
            waiting.push_back({id, home});
    }
    for (const auto& [id, home] : waiting)
    {
        const std::pair<int, int>* nearest = nullptr;
        for (const auto& b : beds)
            if (sleepers[b].size() < 4 &&
                (!nearest || distance(home, {b.first + .5, b.second + .5}) < distance(home, {nearest->first + .5, nearest->second + .5})))
                nearest = &b;
        if (nearest)
            sleepers[*nearest].push_back(id);
    }
    for (const auto& [tile, ids] : sleepers)
        for (std::size_t k = 0; k < ids.size(); ++k)
        {
            Vec2 at{tile.first + .5, tile.second + .5};
            if (ids.size() > 1)
                at = {tile.first + (k % 2 ? .75 : .25), tile.second + (k / 2 ? .75 : .25)};
            beds_[ids[k]] = {cellId, at.x, at.y};
            set.push_back(ids[k]);
        }
    return set;
}

void World::placeHomeStores(const std::string& cellId)
{
    // Along the walls, clear of doors and of where the household sleeps: the larder first (the one that matters
    // most in a small room), then the chest, the wardrobe and the woodpile, each its own tile, a step apart. Chosen
    // the same way every time, so a home's stores stand where they stood.
    const auto* c = cell(cellId);
    if (!c || !c->loaded || c->outdoors || homeStoreSpots_.count(cellId) || !society_.account(Society::homeStore(cellId, "larder")))
        return;
    std::vector<Vec2> beds;
    for (const auto& [id, life] : society_.state().residents)
        if (life.homeCell == cellId)
            beds.push_back({life.homeX, life.homeY});
    const auto& here = doorsIn(cellId);
    struct Candidate
    {
        std::uint64_t order;
        Vec2 at;
    };
    std::vector<Candidate> candidates;
    for (int y = 0; y < c->height; ++y)
        for (int x = 0; x < c->width; ++x)
        {
            const auto* t = c->tile(x, y);
            if (!t || t->solid || t->terrain == Terrain::Water)
                continue;
            int walls = 0;
            for (const auto [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}})
            {
                const auto* n = c->tile(x + dx, y + dy);
                walls += !n || n->solid;
            }
            const Vec2 at{x + .5, y + .5};
            const auto* ground = c->tile(x, y);
            if (!walls || walls >= 3 || !passable(cellId, at, ground))
                continue;                           // Against a wall, not boxed into a nook nobody could reach.
            bool clear = true;
            for (const Door* d : here)
                clear = clear && distance(d->position, at) >= 2;
            for (const auto& b : beds)
                clear = clear && distance(b, at) >= 1.5;
            if (!clear)
                continue;
            std::uint64_t h = 1469598103934665603ULL;
            for (const unsigned char ch : cellId + ":" + std::to_string(x) + "," + std::to_string(y))
                h = (h ^ ch) * 1099511628211ULL;
            candidates.push_back({h, at});
        }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.order < b.order; });
    auto& spots = homeStoreSpots_[cellId];
    std::size_t next = 0;
    for (const char* kind : Society::StoreKinds)
        for (; next < candidates.size(); ++next)
        {
            const Vec2 at = candidates[next].at;
            bool apart = true;
            for (const auto& [placed, spot] : spots)
                apart = apart && distance({spot.x, spot.y}, at) >= 1.5;
            if (!apart)
                continue;
            spots[kind] = {cellId, at.x, at.y};
            ++next;
            break;
        }
}

Vec2 World::spotNear(const Entity& e, const std::string& goalCell, Vec2 target) const
{
    // The goal itself while nobody stands on it; else a spot of its own by it (a shop counter, a well, shared): one of
    // the places on two rings around it, chosen by who it is, the first from there it can stand on (and walk to: the
    // same region).
    // (Whether anyone stands there first: it is cheap, and mostly nobody does, while the region map may be rebuilt.)
    const auto* c = cell(goalCell);
    if (!c || !c->loaded || !spotTaken(e, goalCell, target) || !regionMap(*c))
        return target;
    std::uint64_t h = 1469598103934665603ULL;
    for (const unsigned char ch : e.id)
        h = (h ^ ch) * 1099511628211ULL;
    constexpr int Spots = 17;                       // The goal, six at .55, ten at 1.
    const int region = regionAt(*c, target);
    for (int k = 0; k < Spots; ++k)
    {
        const int i = int((h + std::uint64_t(k)) % Spots);
        Vec2 p = target;
        if (i >= 1 && i <= 6)
            p = {target.x + .55 * std::cos(i * Pi / 3), target.y + .55 * std::sin(i * Pi / 3)};
        else if (i > 6)
            p = {target.x + std::cos((i - 7) * Pi / 5 + .3), target.y + std::sin((i - 7) * Pi / 5 + .3)};
        const auto* t = c->tile(int(std::floor(p.x)), int(std::floor(p.y)));
        if (t && passable(goalCell, p, t) && (region < 0 || regionAt(*c, p) == region) && !spotTaken(e, goalCell, p))
            return p;
    }
    return target;
}

bool World::spotTaken(const Entity& e, const std::string& cellId, Vec2 spot) const
{
    for (const Entity* other : entitiesIn(cellId))
        if (!other->offstage && !other->dead && other != &e && other->cellId == cellId &&   // (The flags first: cheap,
            distance(other->position, spot) < step::BodyRadius * 2)                           // and mostly offstage.)
            return true;
    return false;
}

void World::planWantedRoutes()
{
    const auto planBegun = std::chrono::steady_clock::now();
    struct PlanTime
    {
        double& into;
        std::chrono::steady_clock::time_point begun;
        ~PlanTime() { into += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count(); }
    } planTime{profile_.stages[6], planBegun};
    // In turn from where the last tick stopped, so no one waits behind the same few; by time (doc 31, Phase 5): as
    // many as fit in RouteBudgetMs, a long search alone, cheap ones several to a step.
    using Clock = std::chrono::steady_clock;
    const auto begun = Clock::now();
    RouteBudget budget{0, searchExpanded_, RouteSearchesPerTick, RouteNodesPerTick, true};
    auto it = routeWanted_.upper_bound(routeCursor_);
    for (std::size_t looked = 0, total = routeWanted_.size(); looked < total && !routeWanted_.empty(); ++looked)
    {
        if (budget.searches >= budget.maxSearches || searchExpanded_ - budget.expandedBefore >= budget.maxNodes ||
            (budget.searches > 0 && !deterministic_ && std::chrono::duration<double, std::milli>(Clock::now() - begun).count() >= RouteBudgetMs))
            break;
        if (it == routeWanted_.end())
            it = routeWanted_.begin();
        if (const auto waits = routes_.waiting.find(it->first); waits != routes_.waiting.end())
        {
            // Their route is still being searched on the route thread: nothing to do for them yet.
            if (routes_.requested.count(waits->second))
            {
                ++it;
                continue;
            }
            routes_.waiting.erase(waits);
        }
        const std::string id = it->first;
        const RouteWant want = it->second;
        it = routeWanted_.erase(it);
        routeCursor_ = id;
        auto* e = entity(id);
        if (!e || e->dead || e->offstage || !e->path.empty() || !e->leaderId.empty())
            continue;
        headFor(*e, want.task, want.goalCell, want.target, budget);
        it = routeWanted_.upper_bound(id);
    }
}

void World::sceneHold(const std::string& id, bool hold, int pace)
{
    auto* e = entity(id);
    if (!e) return;
    if (!inBattle(id) && e->leaderId.empty()) stop(id);
    legs_.erase(id);
    routeWanted_.erase(id);
    pathRetryAt_.erase(id);
    e->sceneDirected = hold;
    e->pace = pace;
}

std::vector<Vec2> World::cinematicPath(const std::string& cell, Vec2 from, Vec2 to)
{
    if (!ensureLoaded(cell).ok || !standable(cell, to)) return {};
    if (distance(from, to) < .05) return {to};
    Entity shadow;
    shadow.cellId = cell;
    shadow.position = from;
    return findPath(shadow, to);
}

void World::sceneWalk(Entity& e, const std::string& cell, Vec2 tile)
{
    // Many troops may set off together. Use the same bounded route queue as other onstage residents.
    if (!e.offstage)
    {
        if (e.path.empty()) routeWanted_.try_emplace(e.id, RouteWant{"on a story errand", cell, tile});
        return;
    }
    RouteBudget budget;
    headFor(e, "on a story errand", cell, tile, budget);
}

void World::headFor(Entity& e, const std::string& task, const std::string& goalCell, Vec2 target, RouteBudget& budget)
{
    if (e.offstage)
    {
        if (e.posture == "lying" || e.posture == "sitting")
            settle(e, "standing");
        moveOffstage(e, task, goalCell, target);
        return;
    }
    if (e.posture == "lying" || e.posture == "sitting") setPosture(e.id, "standing");
    if (!e.path.empty()) return;
    // A failed search on a large cell explores everything reachable; don't repeat it every half second.
    if (const auto wait = pathRetryAt_.find(e.id); wait != pathRetryAt_.end() && time_ < wait->second) return;
    const auto seek = [&](Vec2 goal) {
        if (budget.searches >= budget.maxSearches || searchExpanded_ - budget.expandedBefore >= budget.maxNodes)
        {
            if (budget.defer)
                routeWanted_[e.id] = {task, goalCell, target};
            return Result{false, "Waiting to set off.", {}};
        }
        routeWanted_.erase(e.id);
        const auto expandedAt = searchExpanded_;
        const auto searchBegin = std::chrono::steady_clock::now();
        routeAsync_ = bool(routes_.worker);
        routePending_ = false;
        auto result = moveTo(e.id, goal.x, goal.y);
        routeAsync_ = false;
        if (routePending_)
        {
            // Being searched on the route thread: asked again next tick, when it may be in the path cache.
            routeWanted_[e.id] = {task, goalCell, target};
            routes_.waiting[e.id] = routes_.last;
            return Result{false, "Waiting to set off.", {}};
        }
        ++budget.searches;
        ++profile_.routeSearches;
        const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - searchBegin).count();
        profile_.routeNodes += searchExpanded_ - expandedAt;
        profile_.largestRoute = std::max(profile_.largestRoute, searchExpanded_ - expandedAt);
        if (took > profile_.slowestRoute)
        {
            profile_.slowestRoute = took;
            profile_.slowestRouteCell = e.cellId;
            profile_.slowestRouteNodes = searchExpanded_ - expandedAt;
            profile_.slowestRouteWaypoints = e.path.size();
        }
        if (e.path.empty() && !door(result.targetId))
            pathRetryAt_[e.id] = time_ + 5.0;
        else
            pathRetryAt_.erase(e.id);
        return result;
    };
    const auto* current = cell(e.cellId);
    const auto* regions = current ? regionMap(*current) : nullptr;
    const auto regionOf = [&](Vec2 p) {
        const int x = int(std::floor(p.x)), y = int(std::floor(p.y));
        return !regions || x < 0 || y < 0 || x >= current->width || y >= current->height
                   ? -1 : (*regions)[std::size_t(y * current->width + x)];
    };
    const int region = regionOf(e.position);
    const int goalRegion = e.cellId == goalCell ? regionOf(target) : -1;
    if (e.cellId == goalCell && (region < 0 || goalRegion < 0 || region == goalRegion))
    {
        auto result = seek(target);
        if (const auto* barrier = door(result.targetId))
            if (!barrier->locked && distance(e.position, barrier->position) <= barrier->reach)
                interact(e.id, barrier->id, "open");
        return;
    }
    // A goal in a part of its cell no way leads into at all (a spot upstairs in a room no stair reaches): as near to
    // it as the rest of the cell goes, not out and in again for good (doc 64, Phase 13: a resident of Greatly House
    // did, all night). Its cell is judged by its body on the way there (landsWell), and once in, the nearest tile of
    // the part it stands in is sought.
    std::map<std::pair<std::string, int>, bool> into;   // (By cell and part, once a pass: a city cell's ways are many.)
    const auto waysInto = [&](const std::string& id, const auto& c, int part) {
        const auto [known, fresh] = into.try_emplace({id, part}, false);
        if (fresh)
            known->second = std::any_of(doorsIn(id).begin(), doorsIn(id).end(), [&](const Door* way) {
                return way->portal && !way->locked && regionAt(c, way->position) == part;
            });
        return known->second;
    };
    if (e.cellId == goalCell && region >= 0 && current && !waysInto(goalCell, *current, goalRegion))
    {
        Vec2 nearest = e.position;
        double best = distance(e.position, target);
        for (int y = 0; y < current->height; ++y)
            for (int x = 0; x < current->width; ++x)
                if (const Vec2 p{x + .5, y + .5}; (*regions)[std::size_t(y * current->width + x)] == region && distance(p, target) < best - 1e-9)
                    nearest = p, best = distance(p, target);
        if (distance(e.position, nearest) > .35)
            seek(nearest);
        else
            pathRetryAt_[e.id] = time_ + 5.0;       // (There: not looked for again every pass.)
        return;
    }
    // Residents know their authored work/home routes, not player exploration: the next cell toward the goal,
    // then the first way into it (in ID order, as ever). In the goal cell but cut off from the goal (below), the way
    // on is out and back in.
    // Bound into the pocket of a dead end (its part of the cell beyond, or a door of it: a cottage on the strip), in
    // by the cell it was found from, and by way of that cell from elsewhere: routes leave the dead end out, and from
    // round the other side the pocket can't be reached (doc 64, Phase 13, the roads' review: a walker passing through
    // found it, and a one-door house's household, coming home round it into the body of the cell, went out and round
    // again, all night). In the body of the cell beyond, out to a neighbour whose way there doesn't come back (below).
    std::string pocketed, pocketFrom;                   // (The next cell, so; and, in the cell beyond, the one it was found from.)
    // The goal's part of its cell, looked up before the dead ends are gone through: new ground there (a Chapter's tent
    // put up or taken down) forgets the dead ends touching it (regionMap), and one of them may be the one being looked
    // at (doc 64, Phase 13, round 6: the roads' review, read after it was freed).
    int goalPart = -1;
    if (const auto* goal = cell(goalCell);
        goal && std::any_of(deadEndPockets_.begin(), deadEndPockets_.end(), [&](const auto& kept) { return kept.first.second == goalCell; }))
        goalPart = regionAt(*goal, target);
    for (const auto& [edge, end] : deadEndPockets_)
        if (end.beyond.count(goalCell) || (edge.second == goalCell && goalPart >= 0 && end.parts.count(goalPart)))
        {
            if (e.cellId == edge.second)
                pocketFrom = edge.first;
            else if (e.cellId == goalCell)
                continue;
            else if (e.cellId == edge.first)
                pocketed = edge.second;
            else if (const auto& to = cachedSteps(e.cellId); to.count(edge.first))
            {
                // Not by way of the cell beyond, where another way round goes: from its body every neighbour's way
                // there may come back through it, and the walker went in and out again (round 6, the roads' review).
                const auto& round = cachedSteps(e.cellId, edge.second);
                pocketed = to.at(edge.first) == edge.second && round.count(edge.first) ? round.at(edge.first) : to.at(edge.first);
            }
            if (!pocketed.empty() || !pocketFrom.empty())
                break;
        }
    auto step = cachedSteps(e.cellId).find(goalCell);
    if (step == cachedSteps(e.cellId).end() && pocketed.empty()) { e.activity = task + " — route unavailable"; return; }
    std::string next = e.cellId == goalCell ? std::string() : !pocketed.empty() ? pocketed : step->second;
    // Where a way comes out matters as much as where it starts. A seam can land on a strip of the next cell that a
    // step or a wall cuts off from the rest, with no way on from it; residents were stranded there for good, and
    // piled up. So a way is judged by where it lands, when the cell beyond is in memory to tell: in the goal's own
    // region (the goal cell), or in the body of the cell (its largest region) on the way through; best of all, on the
    // way through, in a part of it its way on leaves from. A city cell can be cut in two (a river, a wall), and its
    // body be the half with no way on: residents crossed into it, found no way on, crossed back and in again, for game
    // hours (doc 64, Phase 13), going hungry.
    // A pocket is a part of the cell beyond that nothing leads on from but back here; a part with ways of its own (a
    // district of the city behind its body, where a House's door opens) is not one. Told by that cell's ways, by part:
    // a way on is a seam to another cell, or a door to somewhere with a way out of its own, not only back into this
    // part or back here (doc 64, Phase 13 review: a strip whose one door was a house's, that house's only way out, was
    // taken for a way on, and crossed onto and back again).
    std::map<std::pair<std::string, int>, bool> shut;
    const auto pocket = [&](const Door& way, int arrives) {
        const auto [known, fresh] = shut.try_emplace({way.targetCell, arrives}, true);
        if (fresh)
            if (const auto* there = cell(way.targetCell))
            {
                const auto beyond = [&](const Door& on) {
                    if (on.boundary)
                        return true;
                    for (const Door* out : doorsIn(on.targetCell))
                        if (out->portal && !out->locked && out->targetCell != way.cellId &&
                            (out->targetCell != way.targetCell || regionAt(*there, out->arrival) != arrives))
                            return true;
                    return false;
                };
                for (const Door* on : doorsIn(way.targetCell))
                    if (on->portal && !on->locked && on->targetCell != way.cellId && regionAt(*there, on->position) == arrives &&
                        beyond(*on))
                    {
                        known->second = false;
                        break;
                    }
            }
        return known->second;
    };
    const auto landsWell = [&](const Door& way) {       // 2: lands well; 1: can't tell, or where it may go on; 0: in a pocket.
        const auto* there = cell(way.targetCell);
        if (!there || !regionMap(*there))
            return 1;
        const int arrives = regionAt(*there, way.arrival);
        const int aim = way.targetCell == goalCell ? regionAt(*there, target) : -1;
        const int wanted = aim >= 0 && waysInto(way.targetCell, *there, aim) ? aim : mainRegion(*there);
        return arrives < 0 || wanted < 0 ? 1 : arrives == wanted ? 2 : pocket(way, arrives) ? 0 : 1;
    };
    // The regions of `through` its usable ways into `toward` leave from, of those landing best, and never in a pocket
    // (none known unless it is in memory). (Doc 64, Phase 13 review: those landing anywhere but a pocket, a way on into
    // the wrong part of the goal's cell was taken over one into the right part, and walked out of and in again.)
    const auto regionsToward = [&](const std::string& through, const std::string& toward, std::vector<int>& out) {
        out.clear();
        const auto* c = cell(through);
        if (!c || toward.empty() || !regionMap(*c))
            return;
        int best = 1;
        for (const Door* way : doorsIn(through))
            if (way->portal && !way->locked && way->targetCell == toward)
                if (const int r = regionAt(*c, way->position); r >= 0)
                    if (const int lands = landsWell(*way); lands >= best)
                    {
                        if (lands > best)
                            out.clear(), best = lands;
                        if (std::find(out.begin(), out.end(), r) == out.end())
                            out.push_back(r);
                    }
    };
    std::vector<int> onward;                            // The next cell's, toward the goal (choose(), below).
    const auto landing = [&](const Door& way) {         // 3: where its way on is; else as landsWell.
        const auto* there = cell(way.targetCell);
        if (there && way.targetCell == next && !onward.empty() && regionMap(*there))
            if (const int arrives = regionAt(*there, way.arrival);
                arrives >= 0 && std::find(onward.begin(), onward.end(), arrives) != onward.end())
                return 3;
        return landsWell(way);
    };
    // The nearest way into the next cell (a street door, or the closest tile of a shared edge) of those landing best.
    // Only ways this resident can walk to count: behind a wall, the nearest point of an edge may be unreachable.
    // With no way into it from here (a pocket, or cut off from the goal), the nearest way anywhere that lands well.
    const auto usable = [&](const Door* way) {
        return way->portal && !way->locked && (region < 0 || regionOf(way->position) < 0 || regionOf(way->position) == region);
    };
    const auto nearer = [&](const Door* way, const Door* than) {
        return !than || distance(e.position, way->position) < distance(e.position, than->position) - 1e-9;
    };
    const Door* d = nullptr;
    int ranked = -1;
    // Along a road, the crossing on the road first (indexRoads), of those landing as well.
    const auto onRoad = [&](const Door* way) { return way && roadSeams_.count(way->id) > 0 && roadLink(e.cellId, way->targetCell); };
    const auto choose = [&] {
        d = nullptr;
        ranked = -1;
        onward.clear();
        if (!next.empty() && next != goalCell)
            if (const auto& on = cachedSteps(next); on.count(goalCell))
            {
                const std::string toward = on.at(goalCell);   // (A copy: new ground beyond clears the routes kept, regionMap.)
                regionsToward(next, toward, onward);
            }
        for (const Door* way : doorsIn(e.cellId))
            if (usable(way) && way->targetCell == next && !next.empty())
                if (const int lands = landing(*way);
                    lands > ranked || (lands == ranked && (onRoad(way) > onRoad(d) || (onRoad(way) == onRoad(d) && nearer(way, d)))))
                    d = way, ranked = lands;
        // The road may lead to a better crossing than the nearest: those on a road into the next cell, landing as well,
        // are weighed with it by the way there along the roads (roadCrossing), and the cheapest kept to.
        if (d && ranked > 0 && roadMaps_.count(e.cellId))
        {
            std::vector<const Door*> ways{d};
            for (const Door* way : doorsIn(e.cellId))
                if (way != d && roadSeams_.count(way->id) && way->targetCell == next && usable(way) && landing(*way) == ranked)
                    ways.push_back(way);
            d = roadCrossing(e.id, e.cellId, e.position, ways);
        }
    };
    choose();
    if (d && ranked == 0 && next != goalCell && region >= 0 && current && region == mainRegion(*current))
    {
        // From the body of this cell every way into the next lands in a pocket: that connection leads nowhere. Route
        // around it (once found, for everyone), and choose again. Only on the way through, and only for a true pocket:
        // judged by one walker's goal (a spot upstairs in a room no stair reaches), or by a part of the next cell
        // other than its body, it cut a House off from the street, and its floors from each other, for everyone
        // (doc 64, Phase 13: a household offstage, never getting home to eat).
        // (Its pocket gathered first, then kept: regionAt may forget dead ends, as above.)
        PocketEnd end;
        if (const auto* there = cell(next))
            for (const Door* way : doorsIn(e.cellId))
                if (usable(way) && way->targetCell == next)
                    if (const int part = regionAt(*there, way->arrival); part >= 0 && end.parts.insert(part).second)
                        for (const Door* on : doorsIn(next))
                            if (on->portal && !on->locked && on->targetCell != e.cellId && regionAt(*there, on->position) == part)
                                end.beyond.insert(on->targetCell);
        if (deadEnds_.insert({e.cellId, next}).second)
            ++deadEndsRevision_;
        auto& kept = deadEndPockets_[{e.cellId, next}];
        kept.parts.insert(end.parts.begin(), end.parts.end());
        kept.beyond.insert(end.beyond.begin(), end.beyond.end());
        stepsCache_.clear();
        step = cachedSteps(e.cellId).find(goalCell);
        if (step == cachedSteps(e.cellId).end()) { e.activity = task + " — route unavailable"; return; }
        next = step->second;
        choose();
    }
    // A way into the next cell that lands neither where its way on is nor in its body, from a part of this cell other
    // than its body whose ways all land so where another part's land well: out, and in again by that part, by a way
    // landing in the body of a cell in memory with a way back to it (below); else on by this way, as before, not out
    // by the nearest way that lands well (into a house or a shed whose way on is back) (doc 64, Phase 13, round 5: a
    // boy out of Greatly House onto a lane of the city's north-east, its ways west landing on a strip of the next cell
    // with none to his door, crossed onto it and back, all night; the strip's ways out all land in parts of their
    // cells, and the nearest was back). (Not from the body of the cell, nor out into a cell not in memory: a hand in
    // the body of the city's south-east, so sent out east into the hills offstage, was hopped back in at once, and
    // again, for hours.)
    bool misplaced = false;
    if (d && ranked == 1 && !next.empty() && next != goalCell && region >= 0 && current && region != mainRegion(*current))
    {
        std::vector<int> better;
        regionsToward(e.cellId, next, better);
        misplaced = !better.empty() && std::find(better.begin(), better.end(), region) == better.end();
    }
    if (!d || ranked == 0 || misplaced)
    {
        // In the wrong part of this cell (no way on from here, or cut off from the goal): out, and in again where the
        // way on is. Out first to a neighbour with a way back in to that part, where it is in memory to tell (and it is
        // chosen on arrival, above); else out by the nearest way that lands well.
        std::vector<int> wanted;
        if (e.cellId == goalCell)
        {
            if (goalRegion >= 0)
                wanted.push_back(goalRegion);
        }
        else
            regionsToward(e.cellId, next, wanted);
        // Whether, from where a way out lands, its cell has a way back in to the part wanted: told by this cell's own
        // ways to it, from that part (ways come in pairs, each landing where the other leaves), so the cell beside
        // needn't be in memory; and, when it is, from the part of it the way out lands in. By cell and part.
        std::map<std::pair<std::string, int>, bool> backIn;
        const auto leadsBack = [&](const Door& way) {
            const auto* beside = cell(way.targetCell);
            const int lands = beside ? regionAt(*beside, way.arrival) : -1;
            const auto [known, fresh] = backIn.try_emplace({way.targetCell, lands}, false);
            if (fresh)
                for (const Door* pair : doorsIn(e.cellId))
                    if (pair->portal && !pair->locked && pair->targetCell == way.targetCell &&
                        std::find(wanted.begin(), wanted.end(), regionOf(pair->position)) != wanted.end() &&
                        (lands < 0 || regionAt(*beside, pair->arrival) == lands))
                    {
                        known->second = true;
                        break;
                    }
            return known->second;
        };
        const Door* out = nullptr;
        if ((!d || misplaced) && region >= 0 && !wanted.empty() && std::find(wanted.begin(), wanted.end(), region) == wanted.end())
            for (const Door* way : doorsIn(e.cellId))
                if (usable(way) && way->targetCell != e.cellId && nearer(way, out) && landing(*way) > (misplaced ? 1 : 0) &&
                    leadsBack(*way))
                    out = way;
        // In the cell beyond a dead end, bound into its pocket (above), and no way back in to it from a neighbour: out
        // to one whose way to the cell it was found from doesn't come back through here.
        if (!out && !pocketFrom.empty() && !misplaced)
            for (const Door* way : doorsIn(e.cellId))
                if (usable(way) && way->targetCell != e.cellId && nearer(way, out) && landing(*way) == 2)
                    if (const auto& on = cachedSteps(way->targetCell);
                        way->targetCell == pocketFrom || (on.count(pocketFrom) && on.at(pocketFrom) != e.cellId))
                        out = way;
        // None: to one with any way there not through here, however long (as it goes on from there, above), not one
        // whose way comes straight back (round 6, the roads' review: every neighbour's cheapest way was back through).
        if (!out && !pocketFrom.empty() && !misplaced)
            for (const Door* way : doorsIn(e.cellId))
                if (usable(way) && way->targetCell != e.cellId && nearer(way, out) && landing(*way) == 2 &&
                    cachedSteps(way->targetCell, e.cellId).count(pocketFrom))
                    out = way;
        if (!out && !misplaced)
            for (const Door* way : doorsIn(e.cellId))
                if (usable(way) && way->targetCell != e.cellId && nearer(way, out) && landing(*way) == 2)
                    out = way;
        if (out)
            d = out;
    }
    if (!d || ranked == 0)
    {
        // No walking way out at all: pockets come in pairs across a seam (an edge tile on each side, cut off from its
        // own cell by a step), and someone set down in one (arriving from offstage, say) can only cross to the other.
        // They clamber to the nearest open ground of the cell's body: beside them, or, where solid features (trees,
        // rocks) hem the pocket in, over them, up to six tiles off. Never through a wall or over a cliff.
        if (current && region >= 0 && region != mainRegion(*current) && (e.cellId != goalCell || region != goalRegion))
        {
            const int body = mainRegion(*current);
            const int w = current->width;
            const int cx = int(std::floor(e.position.x)), cy = int(std::floor(e.position.y));
            std::map<int, int> steps{{cy * w + cx, 0}};
            std::deque<std::pair<int, int>> open{{cx, cy}};
            while (!open.empty())
            {
                const auto [x, y] = open.front();
                open.pop_front();
                const int taken = steps[y * w + x];
                const Vec2 p{x + .5, y + .5};
                const auto* t = current->tile(x, y);
                if (taken > 0 && !t->solid && regionOf(p) == body && !blockedByDoor(e.cellId, p))
                {
                    e.position = p;
                    e.path.clear();
                    e.velocity = {};
                    pathRetryAt_.erase(e.id);
                    return;
                }
                if (taken >= 6)
                    continue;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                    {
                        // Only open ground and features are clambered over.
                        const auto* n = current->tile(x + dx, y + dy);
                        if (!n || n->terrain == Terrain::Cliff || (n->solid && n->terrain != Terrain::Feature))
                            continue;
                        if (steps.emplace((y + dy) * w + x + dx, taken + 1).second)
                            open.push_back({x + dx, y + dy});
                    }
            }
        }
        if (!d)
        {
            // Nothing better: out by any way at all, even one whose far side can't be judged (the cell beyond not in
            // memory). A pocket entered over a seam is left back over it; waiting here would be for good.
            for (const Door* way : doorsIn(e.cellId))
                if (usable(way) && way->targetCell != e.cellId && nearer(way, d))
                    d = way;
            if (!d)
                return;
        }
    }
    if (d->boundary && d->open && d->edge != '-')
    {
        // Aim just past the shared edge: a corner tile belongs to two edges, and its centre alone is ambiguous.
        const auto* here = cell(e.cellId);
        Vec2 aim = d->position;
        if (d->edge == 'N') aim.y = -.15; else if (d->edge == 'S') aim.y = here->height + .15;
        else if (d->edge == 'W') aim.x = -.15; else aim.x = here->width + .15;
        seek(aim);
    }
    else if (distance(e.position, d->position) <= d->reach && visiblePoint(e, d->position))
        interact(e.id, d->id, d->open ? "enter" : "open");   // (Through; or held, tried again on the next pass, as ever.)
    else
    {
        // Walking up to it: from further off, or from within reach of a door it can't see (beside it, past the corner
        // of its wall, at night). Doc 64's Phase 13 found residents left there, pushed off their way by others' bodies,
        // trying the door again and again where they stood, for good. A closed door's own tile is blocked, so a search
        // for it always fails; aim for the ground just in front of it instead, and open it on arrival (above).
        Vec2 approach = d->position;
        if (!d->open)
        {
            const auto* here = cell(e.cellId);
            const auto* doorTile = here ? here->tile(int(std::floor(d->position.x)), int(std::floor(d->position.y))) : nullptr;
            double best = std::numeric_limits<double>::infinity();
            for (const Vec2 side : {Vec2{1, 0}, Vec2{-1, 0}, Vec2{0, 1}, Vec2{0, -1}})
            {
                // Right up against the door: at night a wolf may see little more than a tile.
                const Vec2 front{std::floor(d->position.x) + .5 + side.x * .6, std::floor(d->position.y) + .5 + side.y * .6};
                if (passable(e.cellId, front, doorTile) && distance(e.position, front) < best)
                {
                    best = distance(e.position, front);
                    approach = front;
                }
            }
        }
        auto result = seek(approach);
        if (const auto* barrier = door(result.targetId))
            if (!barrier->locked && distance(e.position, barrier->position) <= barrier->reach)
                interact(e.id, barrier->id, "open");
    }
}

void World::tick(double dt)
{
    if (!std::isfinite(dt) || dt <= 0)
        return;
    takeRoutes();
    for (auto v = visitors_.begin(); v != visitors_.end();)        // Temporary folk whose time is up go (addVisitor).
        if (time_ >= v->second || !entity(v->first))
        {
            const auto id = (v++)->first;
            sendVisitorAway(id);
        }
        else
            ++v;
    // Bounded steps prevent tunneling. The hosting server should use 1/30 s;
    // even delayed input cannot tunnel through an entire terrain feature.
    dt = std::min(dt, 60.0);
    const double elapsed = dt;
    ++ticks_;
    ticking_ = true;
    struct Done { bool& flag; ~Done() { flag = false; } } done{ticking_};
    using Clock = std::chrono::steady_clock;
    double tickStreaming = 0, tickSchedules = 0, tickMovement = 0, tickSeparation = 0, tickViews = 0;
    // (The profile's clocks, unless they are off: setProfiling.)
    const bool timed = profiling_;
    const auto stamp = [timed] { return timed ? Clock::now() : Clock::time_point{}; };
    const auto since = [timed](Clock::time_point start) {
        return timed ? std::chrono::duration<double, std::milli>(Clock::now() - start).count() : 0.0;
    };
    auto mark = stamp();
    stream();
    tickStreaming += since(mark);
    bool regather = true;                           // (gatherAwake: at the first step, and after any schedules.)
    while (dt > Epsilon)
    {
        const double step = std::min(dt, 1.0 / 30.0);
        time_ += step;
        calendarDays_ = std::min(calendar::MaxGameDays, calendarDays_ + step / DaySeconds);
        const auto slot = std::int64_t(std::floor(calendarDays_ * 4));
        if (slot != climateSlot_)
            climateSlot_ = slot;
        refreshWeatherField();                     // The regional field, every 15 game minutes (RatwWeather.cpp).
        scheduleAccumulator_ += step;
        if (scheduleAccumulator_ + 1e-9 >= .5)
        {
            // A new half hour of schedules: the last one's chain finished first (never left behind), then this one
            // begun, as far as the step's budget goes (doc 31, Phase 5).
            mark = stamp();
            if (scheduleStage_ >= 0)
                continueSchedules(1e18);
            scheduleStage_ = 0;
            continueSchedules(ScheduleBudgetMs);
            tickSchedules += since(mark);
            scheduleAccumulator_ = std::max(0., scheduleAccumulator_ - .5);
            regather = true;
        }
        else if (scheduleStage_ >= 0)
        {
            mark = stamp();
            continueSchedules(ScheduleBudgetMs);
            tickSchedules += since(mark);
            regather = true;
        }
        else if (!routeWanted_.empty())
        {
            mark = stamp();
            planWantedRoutes();
            tickSchedules += since(mark);
            regather = true;
        }
        mark = stamp();
        if (regather)
            gatherAwake();                          // (The schedules may have changed who; nothing below does.)
        regather = false;
        // Record lagging scent-trail breadcrumbs every 1.2s for moving wolves (kept 26s for slow Scent reveal).
        if (time_ - trailSampleAt_ >= 1.2)
        {
            trailSampleAt_ = time_;
            for (const auto* pair : awake_)
            {
                const auto& e = pair->second;
                if (e.dead || e.offstage)
                    continue;
                if (std::hypot(e.velocity.x, e.velocity.y) < 0.15 && e.path.empty())
                    continue;
                auto& q = wolfTrails_[e.id];
                if (q.empty() || q.back().cellId != e.cellId ||
                    std::hypot(q.back().x - e.position.x, q.back().y - e.position.y) >= 0.7)
                {
                    q.push_back({e.cellId, e.position.x, e.position.y, time_});
                    while (q.size() > 16)
                        q.pop_front();
                }
            }
            for (auto it = wolfTrails_.begin(); it != wolfTrails_.end();)
            {
                while (!it->second.empty() && time_ - it->second.front().at > 26.0)
                    it->second.pop_front();
                it = it->second.empty() ? wolfTrails_.erase(it) : std::next(it);
            }
        }
        for (auto& entry : awake())
        {
            if (entry.second.dead)
            {
                entry.second.velocity = {};
                entry.second.input = {};
                entry.second.path.clear();
                continue;
            }
            if (entry.second.offstage)
                continue;                           // Offstage NPCs don't walk (see moveOffstage()).
            if ((entry.second.downedLeft > 0 && entry.second.npc) || entry.second.lingering ||
                (!battles_.empty() && inBattle(entry.first)))
            {
                // In a fight's arena (or gone, its body left in one): the wolf stands in its lineup. A resident left
                // Downed lies where it fell; a player Downed may crawl (below).
                entry.second.velocity = {};
                entry.second.input = {};
                entry.second.path.clear();
                continue;
            }
            updateTravel(entry.second);
            integrate(entry.second, step);
        }
        tickMovement += since(mark);
        mark = stamp();
        separate(step);
        tickSeparation += since(mark);
        dt -= step;
    }
    tendDowned(elapsed);                            // Down, out of a fight: the timer, getting up, being tended.
    restPlayers(elapsed);                           // Lying or sitting still: rest (doc 38).
    tendBattles(elapsed);                           // Turns in the arenas (RatwBattle.cpp).
    tendStoryFoes();                                // A story's foes: their hunt, their time, a beaten one gone (doc 86, C10).
    tendHunts();                                    // Game wandering into hunts, and gone from them (RatwHunt.cpp).
    tendWardenHunts(elapsed);                       // Quickened Maverick rumors, trail spottings, and Warden proximity alerts.
    tendTrailCases(elapsed);                        // Social & scent NPC investigation rumor gossip spread.
    tendJoints(elapsed);                            // Wolves working together: who has left, joints ended (doc 53).
    if (!occasions_.empty())
        tendOccasions(elapsed);                     // Weddings and funerals: who stands witness (doc 55, 6).
    if (!talkFacing_.empty())
        tendTalkers();                              // Residents facing whom they talk with (doc 53, 4).
    tendAwareness();                                // Residents noticing players near them (doc 40, RatwBattle.cpp).
    tendWear();                                     // Clothes wearing with the days (RatwDurability.cpp).
    tendMarks();                                    // Noses catching a maker's scent on stolen goods (RatwMarks.cpp).
    mark = stamp();
    // A player's map memory takes in what they see as they go. A view is thousands of sight rays, so it is taken
    // on arriving in each tile rather than every tick; the server's snapshots (five a second) also observe from
    // exactly where the player stands, so everything a player is shown is remembered.
    std::vector<std::string> looking;
    for (const auto& entry : players())
        if (!entry.second.npc)
        {
            const auto& e = entry.second;
            const ObservedTile here{e.cellId, int(std::floor(e.position.x)), int(std::floor(e.position.y))};
            auto& last = lastObserved_[entry.first];
            if (last.cellId == here.cellId && last.x == here.x && last.y == here.y)
                continue;
            last = here;
            looking.push_back(entry.first);
        }
    prepareViews(looking);
    observeAll(looking);                            // (On the game's pool, where it has one: doc 31, Phase 4.)
    absorbJournal();                                // Whatever the host did to the society directly.
    tickViews += since(mark);
    const auto add = [](TickProfile::Part& part, double ms) {
        part.total += ms;
        part.worst = std::max(part.worst, ms);
    };
    add(profile_.streaming, tickStreaming);
    add(profile_.schedules, tickSchedules);
    add(profile_.movement, tickMovement);
    add(profile_.separation, tickSeparation);
    add(profile_.views, tickViews);
    const double last[] = {tickStreaming, tickSchedules, tickMovement, tickSeparation, tickViews};
    std::copy(std::begin(last), std::end(last), profile_.last);
    ++profile_.ticks;
}

double World::visionClarity(const std::string& observerId, const std::string& sourceId) const
{
    const auto* o = entity(observerId);
    const auto* s = entity(sourceId);
    if (!o || !s)
        return 0;
    if (o->id == s->id)
        return 1;
    return o->cellId == s->cellId ? visionClarity(*o, *s, sightRange(*o)) : 0;
}
double World::visionClarity(const Entity& o, const Entity& s, double range) const
{
    if (o.id == s.id)
        return 1;
    if (s.transient && !animals_.empty() && animals_.count(s.id))
        return 0;                                   // Game lives only in its hunt, seen there (doc 41), never in the world.
    if (o.cellId != s.cellId || distance(o.position, s.position) > range)
        return 0;
    // Party mates can always see each other clearly, even while crouching/sneaking or stepping behind cover.
    const bool mate = partyTogether_ && partyTogether_(o.id, s.id);
    // A wolf behind a tree's trunk or in ferns is hidden, as it always was (RatwSight.h, bodySeen), though the ground
    // there shows on the map.
    const double seen = sight::bodySeen(sightClearance(o.cellId, o.position, s.position));
    if (!mate && seen <= 0)
        return 0;
    if (!mate && s.posture == "crouching")
    {
        const double detectionRange = (7.0 - 4.0 * clamp01(s.sneakSkill / 100.0)) * (range / 27.0);
        if (distance(o.position, s.position) >= detectionRange)
            return 0;
    }
    return clarity(distance(o.position, s.position), range * .5) * (mate ? std::max(0.5, seen) : seen);
}
double World::hearingSensitivity(const Entity& o) const
{
    return std::max(0.0, o.hearing) * ageHearingFactor(o) * clamp01(o.earHealth) * (1.0 + .75 * clamp01(o.hearingSkill / 100.0)) *
           (o.injuries.empty() ? 1.0 : injury::effects(o.injuries).hearing);
}

double World::hearingClarity(const std::string& observerId, const std::string& sourceId, Voice voice) const
{
    const auto* o = entity(observerId);
    const auto* s = entity(sourceId);
    if (!o || !s)
        return 0;
    if (o->id == s->id)
        return 1;
    const double sensitivity = hearingSensitivity(*o);
    if (sensitivity <= Epsilon)
        return 0;
    double range = (voice == Voice::Whisper ? 2.0 : voice == Voice::Yell ? 32.0 : 16.0) * sensitivity;
    const auto* oc = cell(o->cellId);
    const auto* sc = cell(s->cellId);
    if (!oc || !sc)
        return 0;
    range *= environmentAt(oc->id, o->position).hearing;
    if (o->cellId == s->cellId)
    {
        if (sight::bodySeen(sightClearance(o->cellId, o->position, s->position)) <= 0)
            range *= .38;                           // (Out of sight: behind a wall, a rise, a tree.)
        const auto* ot = oc->tile(int(o->position.x), int(o->position.y));
        const auto* st = sc->tile(int(s->position.x), int(s->position.y));
        return clarity(distance(o->position, s->position) + (ot && st ? std::abs(ot->height - st->height) : 0.0),
                       range);
    }
    if (voice != Voice::Yell)
        return 0;
    double best = 0;
    for (const Door* door : doorsIn(s->cellId))
    {
        const auto& d = *door;
        if (!d.portal || d.targetCell != o->cellId)
            continue;
        double route = distance(s->position, d.position) + distance(o->position, d.arrival) + 2.0;
        double transmission = d.open ? .80 : .24;
        if (sight::bodySeen(sightClearance(s->cellId, s->position, d.position)) <= 0)
            transmission *= .45;
        if (sight::bodySeen(sightClearance(o->cellId, d.arrival, o->position)) <= 0)
            transmission *= .45;
        best = std::max(best, clarity(route, range * transmission * environmentAt(sc->id, s->position).hearing));
    }
    return best;
}
double World::movementAudibility(const std::string& observerId, const std::string& sourceId) const
{
    const auto* o = entity(observerId);
    const auto* s = entity(sourceId);
    if (!o || !s || o->cellId != s->cellId || length(s->velocity) <= Epsilon)
        return 0.0;
    if (o->id == s->id)
        return 1.0;
    const auto* c = cell(o->cellId);
    if (!c)
        return 0.0;
    const double sensitivity =
        std::max(0.0, o->hearing) * ageHearingFactor(*o) * clamp01(o->earHealth) * (1.0 + .75 * clamp01(o->hearingSkill / 100.0)) *
        (o->injuries.empty() ? 1.0 : injury::effects(o->injuries).hearing);
    const double sourceRange = s->posture == "crouching" ? 2.5 - 1.7 * clamp01(s->sneakSkill / 100.0) : 6.0;
    double range = sourceRange * sensitivity;
    range *= environmentAt(c->id, o->position).hearing;
    if (sight::bodySeen(sightClearance(o->cellId, o->position, s->position)) <= 0)
        range *= .38;                               // (Out of sight: a trunk or ferns between, as much as a wall.)
    const auto* ot = c->tile(int(o->position.x), int(o->position.y));
    const auto* st = c->tile(int(s->position.x), int(s->position.y));
    const double separation = distance(o->position, s->position) + (ot && st ? std::abs(ot->height - st->height) : 0);
    return clarity(separation, range);
}
SensoryResult World::perceive(const std::string& observer, const std::string& source, Voice voice) const
{
    const double visual = visionClarity(observer, source);
    return {hearingClarity(observer, source, voice), visual, visual > 0.0, scentClarity(observer, source)};
}
Environment World::environmentAt(const std::string& cellId) const
{
    const auto* c = cell(cellId);
    return environmentAt(cellId, c ? Vec2{c->width * .5, c->height * .5} : Vec2{});
}

double World::movementAt(const std::string& cellId, Vec2 at) const
{
    // environmentAt's movement alone (walking asks for it at every step): the weather where it is, and nothing else.
    const auto* c = cell(cellId);
    if (!c || !c->outdoors)
        return 1.0;
    auto here = weatherAt(cellId, at);
    if (const auto found = shelters.find(cellId);
        found != shelters.end() && found->second.count({int(std::floor(at.x)), int(std::floor(at.y))}))
        here.intensity *= .25;
    double movement = 1.0;
    switch (here.kind)
    {
    case Weather::Rain: movement = .85; break;
    case Weather::Snow: movement = .70; break;
    case Weather::Storm: movement = .75; break;
    case Weather::Sandstorm: movement = .65; break;
    default: break;
    }
    return 1.0 + (movement - 1.0) * here.intensity;
}

Environment World::environmentAt(const std::string& cellId, Vec2 at) const
{
    Environment out;
    out.date = calendar::calendarAt(calendarDays_);
    out.hour = out.date.hour;
    out.daylight = out.date.daylight;
    out.phase = out.date.period;
    const auto* c = cell(cellId);
    if (!c)
        return out;
    if (!c->outdoors)
    {
        // A roof blocks weather, not darkness. Daylight access represents
        // windows/openings at whole-cell scale, rather than rays through doors.
        out.artificialLight = c->lighting.artificial;
        out.daylightAccess = c->lighting.daylightAccess;
        out.lightingTone = c->lighting.tone;
        const double natural = out.daylight * out.daylightAccess;
        const double strongest = std::max(out.artificialLight, natural);
        out.illumination = std::max(.08, strongest);
        out.sight = out.illumination;
        // A bright day-lit tavern needs no amber overlay. As daylight fades,
        // its artificial light becomes atmospheric, without losing visibility.
        out.glowStrength = out.artificialLight * (1.0 - natural);
        out.lightSource = strongest <= Epsilon                                 ? "dark"
                          : out.artificialLight > Epsilon && natural > Epsilon ? "mixed"
                          : out.artificialLight > Epsilon                      ? "artificial"
                                                                               : "daylight";
        return out;
    }

    // These are legible game-balance factors, not a meteorological model.
    // Darkness changes sight only: it does not damage hearing or smell and
    // never secretly changes a selected gait or stamina recovery.
    // The weather where it was asked for (doc 29, phase 7): each effect as strong as the weather is there.
    auto here = weatherAt(*c, at);
    // In the lee of a Chapter's tent or hall (Docs/Design/32, 5.7), the weather is a quarter as strong.
    if (const auto found = shelters.find(cellId);
        found != shelters.end() && found->second.count({int(std::floor(at.x)), int(std::floor(at.y))}))
        here.intensity *= .25;
    out.weather = here.kind;
    out.intensity = here.intensity;
    const double clearLight = calendar::skyAt(calendarDays_, calendar::Weather::Clear).outdoorIllumination;
    out.illumination = clearLight + (calendar::skyAt(calendarDays_, skyWeather(here.kind)).outdoorIllumination - clearLight) * here.intensity;
    out.lightSource = out.daylight <= Epsilon ? "night sky" : "daylight";
    out.sight = out.illumination;
    const double baseSight = out.sight;
    switch (here.kind)
    {
    case Weather::Rain:
        out.sight *= .78;
        out.hearing = .72;
        out.scent = .65;
        out.movement = .85;
        break;
    case Weather::Snow:
        out.sight *= .65;
        out.hearing = .85;
        out.scent = .80;
        out.movement = .70;
        break;
    case Weather::Fog:
        out.sight *= .40;
        out.scent = 1.05; // Small humidity bonus; no automatic hearing penalty.
        break;
    case Weather::Overcast:
        out.sight *= .92; // Flat grey light only; the senses are otherwise untouched.
        break;
    case Weather::Storm:
        out.sight *= .60;
        out.hearing = .50;
        out.scent = .55;
        out.movement = .75;
        break;
    case Weather::Sandstorm:
        out.sight *= .30;
        out.hearing = .60;
        out.scent = .35;
        out.movement = .65;
        break;
    default:
        break;
    }
    const auto scaled = [&](double full) { return 1.0 + (full - 1.0) * here.intensity; };
    out.sight = baseSight * scaled(baseSight > Epsilon ? out.sight / baseSight : 1.0);
    out.hearing = scaled(out.hearing);
    out.scent = scaled(out.scent);
    out.movement = scaled(out.movement);
    out.hearing *= 1.0 - .25 * windAt(cellId).strength;
    return out;
}
Result World::setTimeOfDay(double hour)
{
    if (!std::isfinite(hour) || hour < 0 || hour >= 24)
        return {false, "Time of day requires a finite hour from zero up to, but not including, 24.", {}};
    const double elapsedHours = std::fmod(time_, DaySeconds) * 24.0 / DaySeconds;
    clockOffsetHours_ = std::fmod(hour - elapsedHours + 24.0, 24.0);
    calendarDays_ = std::floor(calendarDays_) + hour / 24.;
    climateSlot_ = -1;
    refreshWeatherField(true);
    return {true, "Time of day updated.", {}};
}
Result World::advanceCalendar(double days)
{
    if (!std::isfinite(days) || days < 0 || days > 36500 || calendarDays_ + days > calendar::MaxGameDays)
        return {false, "Calendar advance must be finite, forward and no more than 100 years.", {}};
    calendarDays_ += days;
    climateSlot_ = -1;
    for (auto& e : entities_) advanceAge(e.second, calendarDays_);
    refreshWeatherField(true);
    return {true, "Shared calendar advanced.", {}};
}
Result World::useSeasonalWeather(const std::string& id)
{
    auto* c = cell(id);
    if (!c || !c->outdoors) return {false, "Seasonal weather requires an outdoor cell.", id};
    c->seasonalWeather = true;
    refreshWeatherField(true);
    return {true, "Seasonal weather enabled.", id};
}
Result World::trade(const std::string& player, const std::string& trader, const std::string& item, int quantity, bool buy,
                    const std::string& holder)
{
    const auto* p = entity(player);
    const auto* m = entity(trader);
    const auto* life = society_.resident(trader);
    if (!p || p->npc || !m || !society_.merchant(trader) || p->cellId != m->cellId ||
        distance(p->position, m->position) > 2. || visionClarity(player, trader) <= 0)
        return {false, "No accessible trader is within reach.", {}};
    if (m->posture == "lying" || (life && life->task == "sleep")) return {false, "The trader is sleeping.", trader};
    ensureTradePoints();                            // (Doc 79: the markets, while staged.)
    auto result = society_.trade(player, trader, item, quantity, buy, holder);
    absorbJournal();
    return {result.ok, result.message, trader};
}
Result World::gather(const std::string& player)
{
    const auto* p = entity(player);
    if (!p || p->npc || herbCell_.empty() || p->cellId != herbCell_ || distance(p->position, herbPatch_) > 1.7 ||
        !visiblePoint(*p, herbPatch_)) return {false, "Approach the visible herb patch to gather.", {}};
    auto result = society_.gather(player);
    absorbJournal();
    return {result.ok, result.message, {}};
}
Result World::eat(const std::string& player)
{
    auto* p = entity(player);
    if (!p || p->npc) return {false, "No controlled character.", {}};
    auto result = society_.eat(player);
    absorbJournal();
    if (result.ok)
    {
        p->stamina = std::min(100., p->stamina + 10.);
        if (p->stamina >= step::ExhaustionRecovery) p->exhausted = false;
        fed(*p);                                    // Fed, and perhaps a shared meal (doc 55, 6).
    }
    return {result.ok, result.message, {}};
}
Result World::setLighting(const std::string& cellId, double artificial, double daylightAccess, const std::string& tone)
{
    auto* c = cell(cellId);
    const Lighting light{artificial, daylightAccess, tone};
    if (!c || !validLighting(light))
        return {false, "Lighting requires a known cell, levels from zero to one, and a warm, neutral, or cool tone.",
                cellId};
    c->lighting = light;
    return {true, "Cell lighting updated.", cellId};
}
Wind World::windAt(const std::string& cellId) const
{
    const auto* c = cell(cellId);
    if (!c || !c->outdoors)
        return {};
    Wind wind = c->wind;
    if (wind.variable && wind.strength > 0)
    {
        // A stable per-cell phase and the persisted clock avoid gust resets on
        // restart. No random state or platform-specific string hash is used.
        std::uint32_t hash = 2166136261u;
        for (unsigned char ch : c->id)
            hash = (hash ^ ch) * 16777619u;
        const double phase = double(hash % 10000) * (2.0 * Pi / 10000.0);
        wind.direction += .20 * std::sin(time_ / 43.0 + phase);
        wind.strength = clamp01(wind.strength * (1.0 + .18 * std::sin(time_ / 11.0 + phase)));
    }
    wind.direction = std::remainder(wind.direction, 2.0 * Pi);
    return wind;
}
Result World::setWind(const std::string& cellId, double direction, double strength, bool variable)
{
    auto* c = cell(cellId);
    if (!c || !std::isfinite(direction) || !std::isfinite(strength) || strength < 0 || strength > 1)
        return {false, "Wind requires a known cell, finite heading, and strength from zero to one.", cellId};
    if (!c->outdoors && strength > 0)
        return {false, "Indoor air is calm in this prototype.", cellId};
    c->wind = c->outdoors ? Wind{std::remainder(direction, 2.0 * Pi), strength, variable} : Wind{};
    return {true, "Wind updated.", cellId};
}
double World::scentClarity(const std::string& observerId, const std::string& sourceId) const
{
    const auto* observer = entity(observerId);
    const auto* source = entity(sourceId);
    if (!observer || !source || observer->cellId != source->cellId || observerId == sourceId)
        return 0;
    if (scentMasked(*source))
        return 0;                                   // Masking oil (RatwMarks.cpp).
    const auto* c = cell(observer->cellId);
    if (!c)
        return 0;
    AirRoutes air(*c, doorsIn(c->id), observer->position);
    return detectScent(*observer, *source, windAt(c->id), environmentAt(c->id, observer->position).scent, air).clarity *
           scentScale(*source);                     // (Groomed: less of it, doc 55, 7.)
}
const Landmark* World::landmark(const std::string& id) const
{
    const auto it = landmarkIndex_.find(id);
    return it == landmarkIndex_.end() ? nullptr : &landmarks_[it->second];
}

std::vector<const Landmark*> World::landmarksInCell(const std::string& cellId) const
{
    std::vector<const Landmark*> out;
    for (const auto& lm : landmarks_)
        if (lm.cellId == cellId)
            out.push_back(&lm);
    return out;
}

void World::addLandmark(Landmark landmark)
{
    if (landmark.id.empty() || landmark.cellId.empty())
        return;
    const auto it = landmarkIndex_.find(landmark.id);
    if (it != landmarkIndex_.end())
    {
        landmarks_[it->second] = std::move(landmark);
        return;
    }
    landmarkIndex_[landmark.id] = landmarks_.size();
    landmarks_.push_back(std::move(landmark));
}

bool World::removeLandmark(const std::string& id)
{
    const auto it = landmarkIndex_.find(id);
    if (it == landmarkIndex_.end())
        return false;
    landmarks_.erase(landmarks_.begin() + static_cast<std::ptrdiff_t>(it->second));
    landmarkIndex_.clear();
    for (std::size_t i = 0; i < landmarks_.size(); ++i)
        landmarkIndex_[landmarks_[i].id] = i;
    return true;
}

void World::pruneExpiredLandmarks()
{
    bool removed = false;
    for (auto it = landmarks_.begin(); it != landmarks_.end();)
    {
        if (it->expiresAt > 0.0 && time_ >= it->expiresAt)
        {
            it = landmarks_.erase(it);
            removed = true;
        }
        else
            ++it;
    }
    if (removed)
    {
        landmarkIndex_.clear();
        for (std::size_t i = 0; i < landmarks_.size(); ++i)
            landmarkIndex_[landmarks_[i].id] = i;
    }
}

int World::countAuthorLandmarks(const std::string& authorId) const
{
    int count = 0;
    for (const auto& lm : landmarks_)
        if (!authorId.empty() && lm.authorId == authorId)
            ++count;
    return count;
}

std::string World::oldestAuthorLandmark(const std::string& authorId) const
{
    std::string oldest;
    double bestExpiry = 1e30;
    for (const auto& lm : landmarks_)
    {
        if (!authorId.empty() && lm.authorId == authorId && (oldest.empty() || lm.expiresAt < bestExpiry))
        {
            oldest = lm.id;
            bestExpiry = lm.expiresAt;
        }
    }
    return oldest;
}

std::vector<LandmarkScentHit> World::landmarkScentHits(const std::string& observerId) const
{
    const auto* observer = entity(observerId);
    if (!observer || observer->smell <= 0 || observer->noseHealth <= 0)
        return {};
    const auto* c = cell(observer->cellId);
    if (!c)
        return {};
    const auto wind = windAt(c->id);
    const double scentFactor = environmentAt(c->id, observer->position).scent;
    const double nosePower = observer->smell * observer->noseHealth * (1.0 + 0.75 * observer->scentSkill / 100.0) *
                             std::max(0.25, scentFactor);
    std::vector<LandmarkScentHit> out;
    for (const auto& lm : landmarks_)
    {
        if (lm.cellId != observer->cellId || lm.scentRange <= 0 || lm.scentSummary.empty())
            continue;
        const double dx = lm.x - observer->position.x;
        const double dy = lm.y - observer->position.y;
        const double dist = std::hypot(dx, dy);
        // Wind carries scent from landmark -> observer: positive dot with wind heading boosts reach up to +45%.
        const double windMag = wind.strength;
        double windAlign = 0.0;
        if (windMag > 0.05 && dist >= 0.01)
        {
            const double wx = std::cos(wind.direction);
            const double wy = std::sin(wind.direction);
            // Vector from landmark to observer is (-dx, -dy)
            windAlign = ((-dx) * wx + (-dy) * wy) / dist;
        }
        const double windBoost = windMag > 0.05 ? (1.0 + 0.45 * windAlign * std::min(1.0, windMag)) : 1.0;
        const double effectiveRange = lm.scentRange * std::clamp(nosePower, 0.4, 2.2) * std::max(0.55, windBoost);
        if (dist > effectiveRange)
            continue;
        const double clarity = std::clamp(1.0 - dist / effectiveRange, 0.05, 1.0);
        const double angle = dist >= 0.01 ? std::atan2(dy, dx) : 0.0;
        const int sector = (int(std::floor((angle + Pi / 8.0) / (Pi / 4.0))) + 8) % 8;
        const int strength = std::clamp(int(std::round(clarity * lm.scentStrength)), 1, 3);
        out.push_back({lm.id, lm.name, lm.kind, lm.scentSummary, sector, strength, windAlign > 0.2 && windMag > 0.1, dist, clarity});
    }
    std::sort(out.begin(), out.end(), [](const LandmarkScentHit& a, const LandmarkScentHit& b) { return a.clarity > b.clarity; });
    return out;
}

std::vector<ScentInterestPoint> World::scentInterestWolves(const std::string& observerId, bool activeSweep) const
{
    const auto* observer = entity(observerId);
    if (!observer || observer->npc || observer->smell <= 0 || observer->noseHealth <= 0)
        return {};
    const auto* c = cell(observer->cellId);
    if (!c)
        return {};
    // Requires either high scent skill or an active /smell sweep to resolve approximate locations on the map.
    const double skill = clamp01(observer->scentSkill / 100.0);
    if (!activeSweep && skill < 0.25)
        return {};
    std::optional<AirRoutes> air;
    const auto wind = windAt(c->id);
    const double scentFactor = environmentAt(c->id, observer->position).scent;
    const double range = sightRange(*observer);
    const auto onScreen = screenOf(*observer);
    const std::int64_t bucket = std::int64_t(std::floor(time_ / 4.0));
    std::vector<ScentInterestPoint> out;
    for (const auto& [otherId, other] : entities_)
    {
        if (otherId == observerId || other.cellId != observer->cellId || other.dead)
            continue;
        if (shown(*observer, other, range, onScreen))
            continue; // Already visible on screen — no scent-interest stand-in needed.
        if (scentMasked(other))
            continue;
        if (!air)
            air.emplace(*c, doorsIn(c->id), observer->position);
        auto scent = detectScent(*observer, other, wind, scentFactor, *air);
        scent.clarity *= scentScale(other) * (activeSweep ? 1.25 : 1.0);
        if (scent.clarity <= (activeSweep ? 0.14 : 0.28))
            continue;
        // Client uses this purely for faint wind-borne air ribbons & sensory whisper (never as a radar blob on the enemy's tile!).
        const std::size_t h1 = std::hash<std::string>{}(otherId + ":" + std::to_string(bucket));
        const std::size_t h2 = std::hash<std::string>{}(otherId + "#" + std::to_string(bucket));
        const double ang = double(h1 % 3600) * (2.0 * Pi / 3600.0);
        const double jitterMax = std::clamp(3.8 - 1.5 * skill - 0.9 * clamp01(scent.clarity), 1.4, 4.0);
        const double jitterR = jitterMax * (0.45 + 0.55 * (double(h2 % 1000) / 1000.0));
        const double wx = std::cos(wind.direction) * wind.strength;
        const double wy = std::sin(wind.direction) * wind.strength;
        const double ax = std::clamp(other.position.x + wx * 2.2 + std::cos(ang) * jitterR, 0.5, std::max(0.5, double(c->width) - 0.5));
        const double ay = std::clamp(other.position.y + wy * 2.2 + std::sin(ang) * jitterR, 0.5, std::max(0.5, double(c->height) - 0.5));
        const int strength = scent.clarity > .66 ? 3 : scent.clarity > .33 ? 2 : 1;
        out.push_back({"scent_w_" + std::to_string(h1 & 0xffffff), sneaking(other) ? "hiding_wolf" : "wolf", ax, ay, strength, scent.windborne, 0.0});
        if (out.size() >= 10)
            break;
    }
    return out;
}

std::vector<ScentInterestPoint> World::wolfTrailPoints(const std::string& observerId, bool activeSweep) const
{
    const auto* observer = entity(observerId);
    if (!observer || observer->npc || observer->smell <= 0 || observer->noseHealth <= 0)
        return {};
    const auto* c = cell(observer->cellId);
    if (!c)
        return {};
    const double skill = clamp01(observer->scentSkill / 100.0);
    if (!activeSweep && skill < 0.2)
        return {};
    const auto wind = windAt(c->id);
    const double envScent = environmentAt(c->id, observer->position).scent;
    const double maxDist = (activeSweep ? 26.0 : 16.0) * (0.65 + 0.55 * skill) *
                           std::clamp(envScent, activeSweep ? 0.72 : 0.4, 1.5);
    std::vector<ScentInterestPoint> out;
    for (const auto& [wolfId, trail] : wolfTrails_)
    {
        if (wolfId == observerId)
            continue;
        const auto* wolf = entity(wolfId);
        if (!wolf || wolf->dead || scentMasked(*wolf))
            continue;
        const double scale = scentScale(*wolf);
        if (scale <= 0.05)
            continue;
        for (const auto& s : trail)
        {
            if (s.cellId != observer->cellId)
                continue;
            const double age = time_ - s.at;
            // Strictly time-delayed fading trail behind where the wolf WAS (3.6s..28s, drifting gently downwind).
            if (age < 3.6 || age > 28.0)
                continue;
            const double dx = s.x - observer->position.x, dy = s.y - observer->position.y;
            const double dist = std::hypot(dx, dy);
            const double wx = std::cos(wind.direction) * wind.strength;
            const double wy = std::sin(wind.direction) * wind.strength;
            const double windDot = dist > 0.01 ? ((dx / dist) * (-wx) + (dy / dist) * (-wy)) : 0.0;
            const double reach = maxDist * (1.0 + 0.35 * std::max(0.0, windDot)) * scale;
            if (dist > reach)
                continue;
            const std::size_t h = std::hash<std::string>{}(wolfId + "@" + std::to_string(std::int64_t(s.at * 2.0)));
            const double ang = double(h % 3600) * (2.0 * Pi / 3600.0);
            const double fuzz = std::clamp(1.8 - 0.9 * skill, 0.45, 1.8) * (0.45 + 0.55 * (double((h >> 8) % 100) / 100.0));
            const double drift = 0.4 + age * 0.09;
            const double px = std::clamp(s.x + wx * drift + std::cos(ang) * fuzz, 0.5, std::max(0.5, double(c->width) - 0.5));
            const double py = std::clamp(s.y + wy * drift + std::sin(ang) * fuzz, 0.5, std::max(0.5, double(c->height) - 0.5));
            const double fresh = clamp01(1.0 - (age - 3.6) / 24.4);
            const int strength = fresh > 0.66 ? 3 : fresh > 0.33 ? 2 : 1;
            out.push_back({"scent_tr_" + std::to_string(h & 0xffffff), "wolf_trail", px, py, strength, windDot > 0.2, age});
        }
    }
    if (out.size() > 32)
    {
        std::sort(out.begin(), out.end(), [](const ScentInterestPoint& a, const ScentInterestPoint& b) {
            return a.age < b.age;
        });
        out.resize(32);
    }
    return out;
}

std::vector<SoundPulse> World::audibleSounds(const std::string& observerId) const
{
    const auto* observer = entity(observerId);
    if (!observer || observer->npc || observer->hearing <= 0 || observer->earHealth <= 0)
        return {};
    const double envHear = environmentAt(observer->cellId, observer->position).hearing;
    const double maxRange = 28.0 * std::clamp(observer->hearing, 0.4, 1.5) * clamp01(observer->earHealth) * std::clamp(envHear, 0.45, 1.4);
    std::vector<SoundPulse> out;
    for (const Entity* other : entitiesIn(observer->cellId))
    {
        if (!other || other->id == observerId || other->dead || other->offstage)
            continue;
        if (other->transient && !animals_.empty() && animals_.count(other->id))
            continue;
        const double dist = distance(observer->position, other->position);
        if (dist > maxRange)
            continue;
        const bool fighting = inBattle(other->id);
        const bool speaking = other->speakingUntil > time_;
        const bool moving = std::hypot(other->velocity.x, other->velocity.y) > 0.15 || !other->path.empty();
        if (!fighting && !speaking && !moving)
            continue;
        std::string kind = fighting ? "fight" : speaking ? "voice" : "step";
        double loud = fighting ? 1.0 : speaking ? 0.85 : (sneaking(*other) ? 0.28 : (other->pace >= 2 ? 0.92 : 0.62));
        out.push_back({other->position.x, other->position.y, loud, std::move(kind)});
        if (out.size() >= 24)
            break;
    }
    return out;
}

bool World::createInstanceCell(const std::string& cellId, const std::string& name, const std::vector<std::string>& rows,
                               bool outdoors, Weather weather, double windDir, double windStrength,
                               const std::string& description)
{
    if (cellId.empty() || rows.empty() || rows.front().empty())
        return false;
    Cell c;
    c.id = cellId;
    c.name = name;
    c.description = description.empty()
                        ? "Rain lashes the crooked eaves and slick cobbles of Ridgemere's Sump."
                        : description;
    c.outdoors = outdoors;
    c.region = "Ridgemere";
    c.weather = weather;
    c.usual = weather;
    c.seasonalWeather = false;
    c.wind = {windDir, windStrength, false};
    c.width = int(rows.front().size());
    c.height = int(rows.size());
    c.loaded = true;
    c.runtimeInstance = true;
    c.tiles.reserve(std::size_t(c.width) * std::size_t(c.height));
    for (const auto& row : rows)
    {
        if (int(row.size()) != c.width)
            return false;
        for (char glyph : row)
            c.tiles.push_back(terrainInfo(glyph) ? fromGlyph(glyph) : fromGlyph('.'));
    }
    cells_[cellId] = std::move(c);
    cellsById_ = {};
    views_.clear();
    entitiesChanged();
    return true;
}

bool World::cloneInstanceRegion(const std::string& sourceCellId, const std::string& cellId, const std::string& name,
                                const std::string& description, int x0, int y0, int width, int height,
                                Weather weather, double windDir, double windStrength)
{
    const auto* src = cell(sourceCellId);
    if (!src || cellId.empty() || width <= 0 || height <= 0 || x0 < 0 || y0 < 0 ||
        x0 + width > src->width || y0 + height > src->height)
        return false;
    Cell c;
    c.id = cellId;
    c.name = name.empty() ? src->name : name;
    c.description = description.empty() ? src->description : description;
    c.outdoors = src->outdoors;
    c.region = (src->region.empty() || src->region == "unassigned") ? std::string("Ridgemere") : src->region;
    c.weather = weather;
    c.usual = weather;
    c.seasonalWeather = false;
    c.wind = {windDir, windStrength, false};
    c.width = width;
    c.height = height;
    c.loaded = true;
    c.runtimeInstance = true;
    c.tiles.reserve(std::size_t(width) * std::size_t(height));
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (const auto* t = src->tile(x0 + x, y0 + y))
                c.tiles.push_back(*t);
            else
                c.tiles.push_back(fromGlyph('.'));
    cells_[cellId] = std::move(c);
    cellsById_ = {};
    views_.clear();
    entitiesChanged();
    return true;
}

bool World::cloneIndoorInstance(const std::string& sourceCellId, const std::string& cellId)
{
    if (cellId.empty() || !ensureLoaded(sourceCellId).ok)
        return false;
    const auto* src = cell(sourceCellId);
    if (!src || src->outdoors)
        return false;
    Cell c = *src;
    c.id = cellId;
    c.loaded = true;
    c.runtimeInstance = true;
    cells_[cellId] = std::move(c);
    cellsById_ = {};

    // Copy outward doors from the source indoor cell so players leave cleanly back onto the real street.
    std::vector<Door> newDoors;
    for (const Door* orig : doorsIn(sourceCellId))
    {
        if (!orig || !orig->portal)
            continue;
        Door d = *orig;
        d.id = "inst_door_" + cellId + "_" + orig->id;
        d.cellId = cellId;
        d.linkedDoor.clear();
        d.locked = false;
        d.open = true;
        newDoors.push_back(std::move(d));
    }
    for (auto& d : newDoors)
    {
        const std::string did = d.id;
        doors_[did] = std::move(d);
    }
    rebuildFixtureIndex();
    views_.clear();
    entitiesChanged();
    return true;
}

bool World::setInstanceTile(const std::string& cellId, int x, int y, char glyph)
{
    auto it = cells_.find(cellId);
    if (it == cells_.end())
        return false;
    auto* t = it->second.tile(x, y);
    if (!t || !terrainInfo(glyph))
        return false;
    const double prevHeight = t->height;
    *t = fromGlyph(glyph);
    if (t->height == 0.0 && prevHeight != 0.0)
        t->height = prevHeight;
    views_.clear();
    return true;
}

void World::removeInstanceCell(const std::string& cellId)
{
    if (cellId.empty())
        return;
    std::vector<std::string> doomed;
    for (const auto& [id, e] : entities_)
        if (e.cellId == cellId && e.transient)
            doomed.push_back(id);
    for (const auto& id : doomed)
        removeInstanceNpc(id);
    landmarks_.erase(std::remove_if(landmarks_.begin(), landmarks_.end(),
                                    [&](const Landmark& l) { return l.cellId == cellId; }),
                     landmarks_.end());
    landmarkIndex_.clear();
    for (std::size_t i = 0; i < landmarks_.size(); ++i)
        landmarkIndex_[landmarks_[i].id] = i;
    containers_.erase(std::remove_if(containers_.begin(), containers_.end(),
                                     [&](const WorldContainer& ct) { return ct.cellId == cellId; }),
                      containers_.end());
    for (auto it = doors_.begin(); it != doors_.end();)
    {
        if (it->second.cellId == cellId)
            it = doors_.erase(it);
        else
            ++it;
    }
    cells_.erase(cellId);
    cellsById_ = {};
    rebuildFixtureIndex();
    views_.clear();
    entitiesChanged();
}

Entity& World::addInstanceNpc(const std::string& id, const std::string& name, const std::string& cellId, Vec2 pos,
                              double facing, const Appearance& look)
{
    Entity e;
    e.id = id;
    e.name = name;
    e.cellId = cellId;
    e.position = pos;
    e.facing = facing;
    e.turnTarget = facing;
    e.npc = true;
    e.transient = true;
    e.offstage = false;
    e.age = 28;
    e.appearance = look;
    e.speakingColor = int(std::hash<std::string>{}(id) % 32);
    e.stamina = 100.0;
    entities_[id] = std::move(e);
    entitiesChanged();
    return entities_.at(id);
}

void World::removeInstanceNpc(const std::string& id)
{
    wolfTrails_.erase(id);
    entities_.erase(id);
    entitiesChanged();
}

bool World::inVisionCone(const Entity& watcher, const Entity& target) const
{
    if (watcher.cellId != target.cellId || watcher.dead || watcher.downedLeft > 0 || watcher.visionConeRange <= 0.0 ||
        watcher.visionConeAngle <= 0.0)
        return false;
    const double dx = target.position.x - watcher.position.x;
    const double dy = target.position.y - watcher.position.y;
    const double dist = std::hypot(dx, dy);
    const double effectiveRange = target.posture == "crouching" ? watcher.visionConeRange * 0.86 : watcher.visionConeRange;
    if (dist > effectiveRange)
        return false;
    if (dist > 0.35)
    {
        const double ang = std::atan2(dy, dx);
        const double diff = std::abs(std::remainder(ang - watcher.facing, 2.0 * Pi));
        if (diff > watcher.visionConeAngle)
            return false;
    }
    if (!lineOfSight(watcher.cellId, watcher.position, target.position))
        return false;
    // Match the rendered vision cone 1-to-1: solid cover (crates, barrels, tables, pillars, walls) blocks sight!
    if (const auto* c = cell(watcher.cellId); c && dist > 0.35)
    {
        const double ux = dx / dist, uy = dy / dist;
        for (double d = 0.35; d < dist - 0.25; d += 0.25)
        {
            const int tx = int(std::floor(watcher.position.x + ux * d));
            const int ty = int(std::floor(watcher.position.y + uy * d));
            const auto* t = c->tile(tx, ty);
            if (t && (t->opaque || t->solid))
                return false;
        }
    }
    return true;
}

Result World::startTutorialBattle(const std::string& attacker, const std::string& target)
{
    return startScriptedBattle(attacker, target, {});
}

Result World::startScriptedBattle(const std::string& attacker, const std::string& target,
                                  const std::vector<std::string>& extraFoes)
{
    settleUntil_.erase(attacker);
    settleUntil_.erase(target);
    const auto* attEnt = entity(attacker);
    const std::string foeLeader = (attEnt && !attEnt->npc) ? target : attacker;
    for (const auto& fid : extraFoes)
    {
        settleUntil_.erase(fid);
        if (auto* fe = entity(fid); fe && fe->npc && fid != attacker && fid != target)
            fe->leaderId = foeLeader;
    }
    // Use real "death" ("until one goes down") terms so defeated foes genuinely go DOWN on the cobbles
    // instead of yielding & standing right back up! (No assault crime occurs inside inst_ cells.)
    // Keep brisk pace by default (players can press P anytime to toggle Roleplay Pace).
    return startBattle(attacker, target, false, "death");
}

bool World::findWalkableNear(const std::string& cellId, Vec2 preferred, Vec2& out)
{
    if (!ensureLoaded(cellId).ok)
        return false;
    const auto* c = cell(cellId);
    if (!c || c->width <= 0 || c->height <= 0)
        return false;
    const int cx = std::clamp(int(std::floor(preferred.x)), 0, c->width - 1);
    const int cy = std::clamp(int(std::floor(preferred.y)), 0, c->height - 1);
    const auto okTile = [&](int tx, int ty) -> bool {
        if (tx < 0 || ty < 0 || tx >= c->width || ty >= c->height)
            return false;
        const auto* t = c->tile(tx, ty);
        if (!t || t->solid)
            return false;
        const Vec2 at{tx + 0.5, ty + 0.5};
        return passable(cellId, at, t);
    };
    const int maxR = std::max(c->width, c->height);
    for (int r = 0; r <= std::min(maxR, 36); ++r)
    {
        for (int dy = -r; dy <= r; ++dy)
        {
            for (int dx = -r; dx <= r; ++dx)
            {
                if (std::abs(dx) != r && std::abs(dy) != r)
                    continue;
                if (okTile(cx + dx, cy + dy))
                {
                    out = {cx + dx + 0.5, cy + dy + 0.5};
                    return true;
                }
            }
        }
    }
    for (int ty = 1; ty < c->height - 1; ++ty)
        for (int tx = 1; tx < c->width - 1; ++tx)
            if (okTile(tx, ty))
            {
                out = {tx + 0.5, ty + 0.5};
                return true;
            }
    return false;
}

void World::endTutorialBattle(const std::string& playerId)
{
    if (auto* b = battleFor(playerId))
    {
        const std::string bid = b->id;
        if (!b->over)
        {
            b->over = true;
            b->banner = "The alley scuffle breaks off";
        }
        finishBattle(*b);
        battles_.erase(std::remove_if(battles_.begin(), battles_.end(),
                                      [&](const Battle& x) { return x.id == bid; }),
                       battles_.end());
        entitiesChanged();
    }
}

void World::reviveTutorialEntity(const std::string& id, double health)
{
    if (auto* e = entity(id))
    {
        standUp(*e, health);
        e->stamina = 100.0;
        e->exhausted = false;
        e->injuries.clear();
    }
}

WorldContainer& World::addContainer(WorldContainer container)
{
    for (auto& existing : containers_)
    {
        if (existing.id == container.id)
        {
            existing = std::move(container);
            return existing;
        }
    }
    containers_.push_back(std::move(container));
    return containers_.back();
}

const WorldContainer* World::container(const std::string& id) const
{
    for (const auto& ct : containers_)
        if (ct.id == id)
            return &ct;
    return nullptr;
}

std::vector<const WorldContainer*> World::containersIn(const std::string& cellId) const
{
    std::vector<const WorldContainer*> out;
    for (const auto& ct : containers_)
        if (ct.cellId == cellId)
            out.push_back(&ct);
    return out;
}

Result World::takeFromContainer(const std::string& entityId, const std::string& containerId,
                                const std::string& itemId, bool takeAll)
{
    auto* e = entity(entityId);
    if (!e || e->dead)
        return {false, "No such character.", {}};
    auto it = std::find_if(containers_.begin(), containers_.end(),
                           [&](const WorldContainer& ct) { return ct.id == containerId; });
    if (it == containers_.end() || it->cellId != e->cellId)
        return {false, "There is no such container here.", {}};
    if (std::hypot(e->position.x - it->x, e->position.y - it->y) > 2.9)
        return {false, "Move closer to open " + it->name + ".", {}};
    if (it->locked)
        return {false, it->name + " is locked.", {}};
    if (it->items.empty())
        return {false, it->name + " is empty.", {}};

    std::vector<std::string> takenNames;
    auto grantItem = [&](const std::string& id, int qty) {
        if (qty <= 0)
            return false;
        if (!society_.canCreate(entityId, id, qty))
            return false;
        society_.create(entityId, id, qty, "taken from " + it->name);
        // Only auto-equip wearable gear when the container explicitly requests it (default false so guided
        // tutorials and normal chests place items in Belongings for the player to equip themselves!).
        if (it->autoEquip)
        {
            if (const auto* wear = items::wearable(id))
            {
                for (const auto& slot : items::slotsFor(*wear))
                {
                    if (!e->worn.count(slot) || e->worn[slot].empty())
                    {
                        e->worn[slot] = id;
                        break;
                    }
                }
            }
        }
        const auto* cat = items::good(id);
        std::string label = cat && !cat->name.empty() ? cat->name : id;
        if (qty > 1)
            label += " (x" + std::to_string(qty) + ")";
        takenNames.push_back(std::move(label));
        return true;
    };

    if (takeAll)
    {
        for (auto itemIt = it->items.begin(); itemIt != it->items.end();)
        {
            if (grantItem(itemIt->first, itemIt->second))
                itemIt = it->items.erase(itemIt);
            else
                ++itemIt;
        }
    }
    else
    {
        auto itemIt = std::find_if(it->items.begin(), it->items.end(),
                                   [&](const auto& p) { return p.first == itemId; });
        if (itemIt == it->items.end())
            return {false, "That item is no longer in " + it->name + ".", {}};
        if (grantItem(itemIt->first, itemIt->second))
            it->items.erase(itemIt);
    }

    if (takenNames.empty())
        return {false, "Could not take anything from " + it->name + ".", {}};
    refreshLoad(*e);
    std::string summary;
    for (std::size_t i = 0; i < takenNames.size(); ++i)
    {
        if (i > 0)
            summary += (i + 1 == takenNames.size() ? " and " : ", ");
        summary += takenNames[i];
    }
    return {true, "You take " + summary + " from " + it->name + ".", containerId};
}

std::vector<ScentCue> World::scentCues(const std::string& observerId) const
{
    const auto* observer = entity(observerId);
    if (!observer)
        return {};
    const auto* c = cell(observer->cellId);
    if (!c)
        return {};
    // The air map covers the whole cell: made only once someone unseen is here to be smelled.
    std::optional<AirRoutes> air;
    const auto wind = windAt(c->id);
    const double scentFactor = environmentAt(c->id, observer->position).scent;
    std::map<int, ScentCue> sectors;
    const double range = sightRange(*observer);
    const auto onScreen = screenOf(*observer);
    for (const auto& entry : entities_)
    {
        if (entry.first == observerId || entry.second.cellId != observer->cellId)
            continue;
        if (observer->npc ? visionClarity(*observer, entry.second, range) > 0 : shown(*observer, entry.second, range, onScreen))
            continue;                               // (A player smells out only those its screen doesn't show: doc 80.)
        if (scentMasked(entry.second))
            continue;                               // (Masking oil: nothing to smell. Doc 55 found it missing here.)
        if (!air)
            air.emplace(*c, doorsIn(c->id), observer->position);
        auto scent = detectScent(*observer, entry.second, wind, scentFactor, *air);
        scent.clarity *= scentScale(entry.second);  // (Groomed: less of it, doc 55, 7.)
        if (scent.clarity <= 0)
            continue;
        const double angle = std::atan2(scent.bearing.y, scent.bearing.x);
        const int sector = (int(std::floor((angle + Pi / 8.0) / (Pi / 4.0))) + 8) % 8;
        auto& cue = sectors[sector];
        cue.sector = sector;
        cue.strength = std::max(cue.strength, scent.clarity > .66 ? 3 : scent.clarity > .33 ? 2 : 1);
        cue.windborne = cue.windborne || scent.windborne;
    }
    std::vector<ScentCue> out;
    for (const auto& entry : sectors)
        out.push_back(entry.second);
    // Also surface downwind / nearby landmark scents as distinct landmark compass cues (players only).
    if (!observer->npc)
    {
        std::map<int, ScentCue> lmSectors;
        for (const auto& hit : landmarkScentHits(observerId))
        {
            if (hit.distance < 3.0)
                continue; // Already standing right on top of it.
            auto& cue = lmSectors[hit.sector];
            cue.sector = hit.sector;
            cue.strength = std::max(cue.strength, hit.strength);
            cue.windborne = cue.windborne || hit.windborne;
            cue.landmark = true;
        }
        for (const auto& entry : lmSectors)
            out.push_back(entry.second);
    }
    return out;
}
void World::setWeather(const std::string& id, Weather weather)
{
    if (static_cast<int>(weather) >= 0 && static_cast<int>(weather) < WeatherKinds)
        if (auto* c = cell(id))
        {
            c->weather = weather;
            c->seasonalWeather = false;
        }
}

void World::observe(const std::string& observerId)
{
    const auto* o = entity(observerId);
    if (!o || o->npc)
        return;
    const auto* c = cell(o->cellId);
    // A cell without its ground in memory has nothing to show, and what the wolf remembers of it stays as it was.
    // (No wolf is ever left in one: addPlayer, enterCharacter, restore and every move load the place first.)
    if (!c || !c->loaded || c->tiles.size() != std::size_t(c->width) * std::size_t(c->height))
        return;
    auto& book = memories_[observerId];
    auto& memory = book[c->id];
    memory.knowledge = Knowledge::Visited;
    memory.cellId = c->id;
    memory.name = c->name;
    memory.width = c->width;
    memory.height = c->height;
    memory.worldX = c->worldX;
    memory.worldY = c->worldY;
    memory.worldZ = c->worldZ;
    memory.glyphs.resize(c->tiles.size(), ' ');
    memory.observed.resize(c->tiles.size(), false);
    bool fresh = false;
    const auto& visible = viewOf(*o, *c, &fresh);
    auto& view = views_[observerId];
    // The places beside it that its World Map keeps as they were (mapHeld_), let go of once the band no longer carries
    // them, or the wolf is in another place.
    auto& held = mapHeld_[observerId];
    if (held.cellId != c->id)
    {
        held.cellId = c->id;
        held.glyphs.clear();
    }
    for (const auto& b : besideCells(c->id))
        if (const auto kept = held.glyphs.find(b.id); kept != held.glyphs.end())
            if (const auto* n = cell(b.id); !n || !inBand(*o, *c, b.dx, b.dy, n->width, n->height))
                held.glyphs.erase(kept);
    if (!fresh && view.remembered && memory.observed.size() == c->tiles.size())
        return;                                     // Nothing on its screen has changed since the last look.
    view.remembered = true;                         // (A view made ahead by prepareViews() hasn't been taken in.)
    // What is on its screen is what it remembers (doc 80): only the screen's rows and columns are gone through.
    const auto shownNow = screenOf(*o);
    for (int y = std::max(0, shownNow.y0); y <= std::min(c->height - 1, shownNow.y1); ++y)
        for (int x = std::max(0, shownNow.x0); x <= std::min(c->width - 1, shownNow.x1); ++x)
            if (const auto index = std::size_t(y) * std::size_t(c->width) + std::size_t(x); visible[index])
            {
                memory.glyphs[index] = c->tiles[index].glyph;
                memory.observed[index] = true;
            }
    // What it shows past the edges (doc 70): remembered in the cells beside, which it has glimpsed, not visited.
    if (const auto& beyond = view.beyond; !beyond.visible.empty())
        for (const auto& b : besideCells(c->id))
        {
            const auto* n = cell(b.id);
            if (!n || !n->loaded || n->tiles.size() != std::size_t(n->width) * std::size_t(n->height))
                continue;
            CellMemory* there = nullptr;
            const int x0 = std::max(beyond.x0, b.dx), x1 = std::min(beyond.x0 + beyond.width, b.dx + n->width);
            const int y0 = std::max(beyond.y0, b.dy), y1 = std::min(beyond.y0 + beyond.height, b.dy + n->height);
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x)
                {
                    if (!beyond.at(x, y))
                        continue;
                    if (!there)
                    {
                        there = &book[n->id];
                        // What the World Map shows of it stays as it was while the band carries what is new.
                        if (!held.glyphs.count(n->id) && inBand(*o, *c, b.dx, b.dy, n->width, n->height))
                            held.glyphs.emplace(n->id, shownGlyphs(*there));
                        if (there->knowledge == Knowledge::Unknown)
                            there->knowledge = Knowledge::Glimpsed;
                        there->cellId = n->id;
                        there->name = n->name;
                        there->width = n->width;
                        there->height = n->height;
                        there->worldX = n->worldX;
                        there->worldY = n->worldY;
                        there->worldZ = n->worldZ;
                        there->glyphs.resize(n->tiles.size(), ' ');
                        there->observed.resize(n->tiles.size(), false);
                    }
                    const auto index = std::size_t((y - b.dy) * n->width + (x - b.dx));
                    there->glyphs[index] = n->tiles[index].glyph;
                    there->observed[index] = true;
                }
        }
    for (const Door* door : doorsIn(o->cellId))
    {
        const auto& d = *door;
        // An open way on its screen (doc 80): the place it leads to is glimpsed.
        if (!d.portal || !d.open || !shownNow.holds(d.position.x, d.position.y))
            continue;
        const auto* adjacent = cell(d.targetCell);
        if (!adjacent)
            continue;
        auto& glimpse = book[adjacent->id];
        if (glimpse.knowledge == Knowledge::Unknown)
            glimpse.knowledge = Knowledge::Glimpsed;
        glimpse.cellId = adjacent->id;
        glimpse.name = adjacent->name;
        glimpse.width = adjacent->width;
        glimpse.height = adjacent->height;
        glimpse.worldX = adjacent->worldX;
        glimpse.worldY = adjacent->worldY;
        glimpse.worldZ = adjacent->worldZ;
    }
}
bool World::inBand(const Entity& o, const Cell& c, int dx, int dy, int width, int height)
{
    const double reach = Fringe::Near;
    if (o.position.x > reach && o.position.y > reach && o.position.x < c.width - reach && o.position.y < c.height - reach)
        return false;
    // Its screen (doc 80), with the band round the cell, reaches that cell's ground.
    const auto r = screen::around(o.position.x, o.position.y, c.width, c.height, Fringe::Band);
    return r.x0 < dx + width && r.x1 >= dx && r.y0 < dy + height && r.y1 >= dy;
}
std::shared_ptr<const Fringe> World::fringeOf(const Entity& o, const Cell& c, const Beyond& beyond) const
{
    // The band round the cell (doc 70): what the wolf's screen shows there now, else what it remembers, from the
    // cells beside it. Only near an edge, where the local map can show it.
    const int band = Fringe::Band;
    const auto& beside = besideCells(c.id);        // (None indoors.)
    if (!bandShown(o, c))
        return nullptr;
    auto made = std::make_shared<Fringe>();
    auto& out = *made;
    const auto size = std::size_t(2 * band * (c.width + 2 * band) + 2 * band * c.height);
    out.width = band;
    out.glyphs.assign(size, ' ');
    out.seen.assign(size, '0');
    out.heights.assign(size, 0.0f);
    const auto& book = memories(o.id);
    for (const auto& b : beside)
    {
        const auto* n = cell(b.id);
        if (!n)
            continue;
        if (!inBand(o, c, b.dx, b.dy, n->width, n->height))
            continue;                               // (A cell beside a far edge isn't on the map yet: left blank.)
        const auto known = book.find(b.id);
        const CellMemory* memory = known == book.end() ? nullptr : &known->second;
        const bool ground = n->loaded && n->tiles.size() == std::size_t(n->width) * std::size_t(n->height);
        if (!ground && (!memory || memory->observed.empty()))
            continue;
        const int x0 = std::max(-band, b.dx), x1 = std::min(c.width + band, b.dx + n->width);
        const int y0 = std::max(-band, b.dy), y1 = std::min(c.height + band, b.dy + n->height);
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x)
            {
                if (y >= 0 && y < c.height && x >= 0 && x < c.width)
                {
                    x = c.width - 1;                // (Past the cell itself.)
                    continue;
                }
                const long at = bandIndex(band, c.width, c.height, x, y);
                const auto i = std::size_t((y - b.dy) * n->width + (x - b.dx));
                if (at < 0)
                    continue;
                if (ground && beyond.at(x, y))
                {
                    out.glyphs[std::size_t(at)] = n->tiles[i].glyph;
                    out.seen[std::size_t(at)] = '2';
                    out.heights[std::size_t(at)] = float(n->tiles[i].height);
                }
                else if (memory && i < memory->observed.size() && memory->observed[i])
                {
                    out.glyphs[std::size_t(at)] = memory->glyphs[i];
                    out.seen[std::size_t(at)] = '1';
                    out.heights[std::size_t(at)] = ground ? float(n->tiles[i].height) : 0.0f;
                }
            }
    }
    return made;
}

const std::map<std::string, CellMemory>& World::memories(const std::string& id) const
{
    static const std::map<std::string, CellMemory> empty;
    const auto it = memories_.find(id);
    return it == memories_.end() ? empty : it->second;
}
Snapshot World::snapshot(const std::string& observerId, bool withTiles, bool observeFirst)
{
    Snapshot out;
    out.time = time_;
    const auto* o = entity(observerId);
    if (!o)
        return out;
    if (observeFirst)
        observe(observerId);
    const auto* c = cell(o->cellId);
    if (!c)
        return out;
    out.self = *o;
    out.self.path.clear();
    out.self.input = {};
    if (withTiles)
        out.cell = *c;
    else
    {
        // The header: everything but the tiles.
        out.cell.id = c->id; out.cell.name = c->name; out.cell.description = c->description;
        out.cell.width = c->width; out.cell.height = c->height;
        out.cell.worldX = c->worldX; out.cell.worldY = c->worldY; out.cell.worldZ = c->worldZ;
        out.cell.outdoors = c->outdoors; out.cell.weather = c->weather; out.cell.wind = c->wind; out.cell.lighting = c->lighting;
        out.cell.seasonalWeather = c->seasonalWeather; out.cell.region = c->region; out.cell.chapter = c->chapter;
        out.cell.factionClaims = c->factionClaims; out.cell.loaded = c->loaded;
        out.source = c;
    }
    out.cell.wind = windAt(c->id);
    out.environment = environmentAt(c->id, o->position);
    out.scentCues = scentCues(observerId);
    // A cell whose ground isn't in memory (none should hold a wolf: see observe()) shows only what is remembered.
    const auto size = std::size_t(c->width) * std::size_t(c->height);
    const bool ground = c->loaded && c->tiles.size() == size;
    if (withTiles && !ground)
        out.cell.tiles.assign(size, Tile{});
    out.visibleTiles.resize(size);
    out.rememberedTiles.resize(size);
    const auto& book = memories(observerId);
    const auto remembered = book.find(c->id);
    const CellMemory emptyMemory;
    const auto& memory = remembered == book.end() ? emptyMemory : remembered->second;
    if (!withTiles && remembered != book.end())
        out.memory = &remembered->second;
    static const std::vector<char> nothing;
    const auto& seen = ground ? viewOf(*o, *c) : nothing;
    if (ground)
    {
        // The ground round the cell: made again only when the view is (what the wolf sees and remembers there).
        auto& v = views_.at(observerId);
        if (!v.fringeReady)
        {
            v.fringe = fringeOf(*o, *c, v.beyond);
            v.fringeReady = true;
        }
        out.fringe = v.fringe;
    }
    for (int y = 0; y < c->height; ++y)
        for (int x = 0; x < c->width; ++x)
        {
            const auto i = static_cast<std::size_t>(y * c->width + x);
            const bool visible = i < seen.size() && seen[i];
            out.visibleTiles[i] = visible;
            out.rememberedTiles[i] = !visible && i < memory.observed.size() && memory.observed[i];
            if (!visible && withTiles)
            {
                out.cell.tiles[i] = Tile{};
                out.cell.tiles[i].glyph = out.rememberedTiles[i] ? memory.glyphs[i] : ' ';
            }
        }
    // Everyone on the screen but those hiding from it (doc 80; shown()): the range once for the whole view, for the
    // sneaks alone (doc 31, Phase 4).
    const double range = sightRange(*o);
    const auto onScreen = screenOf(*o);
    for (const Entity* other : entitiesIn(o->cellId))  // Its own cell's wolves, not the world's.
    {
        if (other->cellId != o->cellId)
            continue;
        const bool sent = shown(*o, *other, range, onScreen);
        if (other->id != observerId && !other->npc && !sent && movementAudibility(observerId, other->id) > 0)
            out.movementHeard = true;
        if (sent)
        {
            Entity visible = *other;
            visible.path.clear();
            visible.input = {};
            out.entities.push_back(std::move(visible));
        }
    }
    // And those on the screen past a seam, placed in this cell's tiles (its cellId says they are beside it).
    if (!o->npc)
        for (const auto& b : shownBeside(*o, onScreen))
        {
            Entity visible = *b.entity;
            visible.position = b.position;
            visible.path.clear();
            visible.input = {};
            out.entities.push_back(std::move(visible));
        }
    for (const Door* door : doorsIn(o->cellId))
        if (!(door->passage && door->boundary) && onScreen.holds(door->position.x, door->position.y))
        {
            Door visible = *door;
            if (!o->npc && playerDoorLocked(*door, o->id))
                visible.locked = true;
            // Target anchors/paired fixture IDs are server topology, not UI data.
            visible.arrival = {};
            visible.linkedDoor.clear();
            const auto destinationMemory = book.find(visible.targetCell);
            if (visible.portal &&
                (destinationMemory == book.end() || destinationMemory->second.knowledge == Knowledge::Unknown))
                visible.targetCell.clear();
            out.doors.push_back(std::move(visible));
        }
    std::set<std::string> adjacent{c->id}, currentlyVisible{c->id};
    for (const Door* door : doorsIn(o->cellId))
        if (door->portal)
        {
            adjacent.insert(door->targetCell);
            // (An open way on the screen: a city cell has hundreds of doors.)
            if (door->cellId == o->cellId && door->open && onScreen.holds(door->position.x, door->position.y))
                currentlyVisible.insert(door->targetCell);
        }
    // And every known place outdoors within a day's walk at the same height (doc 29, phase 8): the minimap shows the
    // country around, placed where it truly is, not only the next cells through a door.
    if (c->outdoors)
    {
        const double px = c->worldX + o->position.x, py = c->worldY + o->position.y;
        for (const auto& [id, memory] : book)
        {
            const auto* place = cell(id);
            if (!place || !place->outdoors || memory.knowledge == Knowledge::Unknown || std::abs(memory.worldZ - c->worldZ) > .01)
                continue;
            const double nx = std::clamp(px, memory.worldX, memory.worldX + memory.width);
            const double ny = std::clamp(py, memory.worldY, memory.worldY + memory.height);
            if (std::hypot(nx - px, ny - py) <= 512)
                adjacent.insert(id);
        }
    }
    const auto keeping = mapHeld_.find(observerId);
    const MapHeld* held = keeping != mapHeld_.end() && keeping->second.cellId == c->id ? &keeping->second : nullptr;
    for (const auto& id : adjacent)
    {
        const auto known = book.find(id);
        if (known == book.end() || known->second.knowledge == Knowledge::Unknown)
            continue;
        const auto& m = known->second;
        MapCell mc;
        mc.id = id;
        mc.name = m.name;
        mc.width = m.width;
        mc.height = m.height;
        mc.worldX = m.worldX;
        mc.worldY = m.worldY;
        mc.worldZ = m.worldZ;
        mc.knowledge = m.knowledge;
        mc.current = id == c->id;
        mc.visible = currentlyVisible.count(id) != 0;
        // The current cell's glyphs are its rows, which the client already has: never sent twice. A place only
        // glimpsed has what was seen of it past a seam (doc 70); one beside it, near, as the map last had it, while
        // what is new there goes in the band (mapHeld_).
        if (id != c->id)
        {
            const auto kept = held ? held->glyphs.find(id) : MapHeld::Glyphs::const_iterator{};
            if (held && kept != held->glyphs.end())
                mc.rememberedGlyphs = kept->second;
            else if (!m.glyphs.empty())
                mc.rememberedGlyphs = shownGlyphs(m);
        }
        out.worldMap.push_back(std::move(mc));
    }
    for (const auto& a : out.worldMap)
        for (const auto& b : out.worldMap)
            if (a.visible && b.visible && std::abs(a.worldX - b.worldX) < .01 && std::abs(a.worldY - b.worldY) < .01 &&
                std::abs(a.worldZ - b.worldZ) > .01)
                out.isometric = true;
    return out;
}

PersistedWorld World::save() const
{
    PersistedWorld out;
    out.time = time_;
    out.clockOffsetHours = clockOffsetHours_;
    out.calendarDays = calendarDays_;
    out.hasSociety = true;
    out.society = society_.state();
    out.memories = memories_;
    out.bonds = bonds_.save();
    out.promises = promises_;
    out.roads = roads_;
    out.crime = crime_;
    out.festivals = festivals_;
    out.news = news_;
    out.townNews = townNews_;
    out.talkLedger = talkLedger_.save();
    out.roads.beliefs.clear();
    for (const auto& [holder, mine] : beliefs_)
        out.roads.beliefs.insert(out.roads.beliefs.end(), mine.begin(), mine.end());
    for (const auto& entry : entities_)
    {
        if (entry.second.transient)
            continue;                               // Road folk come back from the roads' own state.
        Entity e = entry.second;
        clearTransientMotion(e);
        e.typing = false;
        e.speakingUntil = 0;
        if (e.npc)
            out.npcs.push_back(std::move(e));
        else
            out.players.push_back(std::move(e));
    }
    for (const auto& entry : doors_)
        if (!(entry.second.passage && entry.second.boundary))
            out.doorStates[entry.first] = entry.second.open;
    for (const auto& entry : cells_)
    {
        out.weather[entry.first] = entry.second.weather;
        out.winds[entry.first] = entry.second.wind;
        out.lighting[entry.first] = entry.second.lighting;
        out.seasonalWeather[entry.first] = entry.second.seasonalWeather;
    }
    out.fronts = fronts_;
    return out;
}
Result World::restore(const PersistedWorld& saved)
{
    // A world rebuilt since the save (its settlements generated again: Docs/Design/39): what the save says of places and
    // doors the world no longer has is let go, as a resident whose home is gone goes back to their authored bed.
    // Everything else is checked as strictly as ever.
    PersistedWorld state = saved;
    const auto gone = [&](const std::string& id) { return !cell(id); };
    for (auto* places : {&state.seasonalWeather})
        for (auto it = places->begin(); it != places->end();)
            it = gone(it->first) ? places->erase(it) : std::next(it);
    for (auto it = state.weather.begin(); it != state.weather.end();)
        it = gone(it->first) ? state.weather.erase(it) : std::next(it);
    for (auto it = state.winds.begin(); it != state.winds.end();)
        it = gone(it->first) ? state.winds.erase(it) : std::next(it);
    for (auto it = state.lighting.begin(); it != state.lighting.end();)
        it = gone(it->first) ? state.lighting.erase(it) : std::next(it);
    for (auto& [observer, places] : state.memories)
        for (auto it = places.begin(); it != places.end();)
            it = gone(it->first) ? places.erase(it) : std::next(it);
    for (auto it = state.doorStates.begin(); it != state.doorStates.end();)
        it = !doors_.count(it->first) && it->first.rfind("seam_", 0) != 0 ? state.doorStates.erase(it) : std::next(it);
    // A player who stood in a place the world no longer has (the whole world may have been replaced: Docs/Design/60)
    // wakes at the spawn. (One placed wrongly in a place that is there is refused below, as ever.)
    for (auto& e : state.players)
        if (gone(e.cellId))
        {
            e.cellId = spawnCell_;
            e.position = spawnPosition_;
        }
    if (streamed())
        ensureLoaded(spawnCell_);
    // Beyond this bound double precision can no longer support useful frame
    // time and conversion of schedule epochs can overflow an integer.
    if (!std::isfinite(state.time) || state.time < 0 || state.time > 1e12)
        return {false, "Invalid saved clock.", {}};
    if (!std::isfinite(state.clockOffsetHours) || state.clockOffsetHours < 0 || state.clockOffsetHours >= 24)
        return {false, "Invalid saved time-of-day offset.", {}};
    if (!std::isfinite(state.calendarDays) || state.calendarDays < -1 || state.calendarDays > calendar::MaxGameDays ||
        (state.calendarDays < 0 && state.calendarDays != -1)) return {false, "Invalid saved calendar.", {}};
    const double restoredDays = state.calendarDays >= 0 ? state.calendarDays :
        std::fmod(state.clockOffsetHours + std::fmod(state.time, 7200.) * 24. / 7200., 24.) / 24.;
    if (streamed())
    {
        // A player whose place can't be read wakes at the spawn too: a wolf is never in a cell without its ground.
        for (auto& e : state.players)
            if (!ensureLoaded(e.cellId).ok)
            {
                e.cellId = spawnCell_;
                e.position = spawnPosition_;
            }
        for (const auto& e : state.npcs)
            ensureLoaded(e.cellId);
        if (state.hasSociety)
            for (const auto& resident : state.society.residents)
            {
                ensureLoaded(resident.second.homeCell);
                if (!resident.second.relocationCell.empty())
                    ensureLoaded(resident.second.relocationCell);
            }
    }
    Society restoredSociety = society_; // Carries the authored population to validate against.
    restoredSociety.reset(society_.roster());
    if (state.hasSociety && !restoredSociety.restore(state.society)) return {false, "Invalid saved society or money ledger.", {}};
    Bonds restoredBonds;
    if (!restoredBonds.restore(state.bonds)) return {false, "Invalid saved bonds.", {}};
    if (state.hasSociety &&
        (state.society.enabled != society_.state().enabled || restoredSociety.roster() != society_.roster()))
        return {false, "Society does not match authored world.", {}};
    if (state.hasSociety && state.society.budgetDay > std::floor(restoredDays)) return {false, "Society budget is in the future.", {}};
    std::vector<std::string> residentIds;
    for (const auto& resident : restoredSociety.state().residents)
        residentIds.push_back(resident.first);
    for (const auto& id : residentIds)
    {
        const auto validHome = [&](const std::string& cellId, double x, double y) {
            const auto* c = cell(cellId);
            if (!c || !std::isfinite(x) || !std::isfinite(y) || x < .5 || y < .5 ||
                x > c->width - .5 || y > c->height - .5) return false;
            const auto* t = c->tile(int(x), int(y)); return t && !t->solid;
        };
        const auto usable = [&] {
            const auto& life = *restoredSociety.resident(id);
            return validHome(life.homeCell, life.homeX, life.homeY) &&
                   (life.relocationCell.empty() || validHome(life.relocationCell, life.relocationX, life.relocationY));
        };
        // A home the world no longer has (the building was rebuilt or moved): back to the authored bed.
        if (!usable() && !(restoredSociety.rehome(id) && usable()))
            return {false, "Saved resident home or relocation is invalid.", id};
    }
    for (const auto& e : state.players)
    {
        if (state.hasSociety && (e.id.rfind("player-", 0) == 0 || e.id.rfind("wolf-", 0) == 0) &&
            !restoredSociety.account(e.id))
            return {false, "Saved character has no economy account.", e.id};
        if (!state.hasSociety) restoredSociety.addPlayer(e.id);
    }
    for (const auto& mode : state.seasonalWeather) if (!cell(mode.first)) return {false, "Unknown weather mode cell.", mode.first};
    std::map<std::string, bool> effectiveDoors;
    for (const auto& d : doors_)
        effectiveDoors[d.first] = d.second.open;
    for (const auto& d : state.doorStates)
    {
        if (!doors_.count(d.first))
        {
            if (d.first.rfind("seam_", 0) == 0)
                continue;                  // Older saves kept seams (always open); streamed cells may not be loaded.
            return {false, "Unknown saved fixture.", d.first};
        }
        effectiveDoors[d.first] = d.second;
    }
    for (const auto& entry : doors_)
    {
        const auto& d = entry.second;
        if (!d.linkedDoor.empty() && effectiveDoors.count(d.linkedDoor) &&
            effectiveDoors[d.id] != effectiveDoors[d.linkedDoor])
            return {false, "Linked door states disagree.", d.id};
        if ((d.passage || d.id.find("stairs_") == 0) && !effectiveDoors[d.id])
            return {false, "Steps cannot be closed.", d.id};
    }
    auto validActor = [&](const Entity& e) {
        const auto* c = cell(e.cellId);
        if (!validAppearance(e.appearance)) return false;
        if (e.age < 0 || e.age > 10000 || !std::isfinite(e.lastBirthdayDay) || e.lastBirthdayDay < -1 ||
            e.lastBirthdayDay > calendar::MaxGameDays || e.lastBirthdayDay > restoredDays + 1 || (e.lastBirthdayDay < 0 && e.lastBirthdayDay != -1) ||
            !std::isfinite(e.strength) || e.strength < 0 || e.strength > 100 || !std::isfinite(e.wisdom) ||
            e.wisdom < 0 || e.wisdom > 100 || e.ageNoticePending < 0 || e.ageNoticePending > 10000) return false;
        if (!c || !finite(e.position) || e.position.x < 0 || e.position.y < 0 || e.position.x >= c->width ||
            e.position.y >= c->height || !std::isfinite(e.facing) || !std::isfinite(e.hearing) ||
            !std::isfinite(e.vision) || !std::isfinite(e.earHealth) || !std::isfinite(e.eyeHealth) || e.hearing < 0 ||
            e.vision < 0 || e.earHealth < 0 || e.earHealth > 1 || e.eyeHealth < 0 || e.eyeHealth > 1 ||
            !std::isfinite(e.turnTarget) || !std::isfinite(e.sneakSkill) || !std::isfinite(e.hearingSkill) ||
            e.sneakSkill < 0 || e.sneakSkill > 100 || e.hearingSkill < 0 || e.hearingSkill > 100 ||
            !std::isfinite(e.smell) || !std::isfinite(e.noseHealth) || !std::isfinite(e.scentSkill) || e.smell < 0 ||
            e.noseHealth < 0 || e.noseHealth > 1 || e.scentSkill < 0 || e.scentSkill > 100 ||
            !std::isfinite(e.dexterity) || e.dexterity < 0 || e.dexterity > 100 || !std::isfinite(e.stamina) ||
            e.stamina < 0 || e.stamina > 100 || e.pace < 0 || e.pace > 10 || !std::isfinite(e.staminaRate) ||
            e.staminaRate < -step::SprintDrain - Epsilon || e.staminaRate > step::StaminaRecovery + Epsilon ||
            (e.exhausted && e.stamina > step::ExhaustionRecovery) || !std::isfinite(e.postureRemaining) ||
            e.postureRemaining < 0 || e.postureRemaining > 1.0 ||
            (e.posture != "rising" && !stablePosture(e.posture)) ||
            (e.posture == "rising" &&
             (e.postureRemaining <= 0 || (e.postureTarget != "standing" && e.postureTarget != "crouching"))) ||
            (e.posture != "rising" && (e.postureRemaining != 0 || !e.postureTarget.empty())) || e.speakingColor < 0 ||
            e.speakingColor > 31)
            return false;
        for (Vec2 p : {e.position, Vec2{e.position.x - Radius, e.position.y}, Vec2{e.position.x + Radius, e.position.y},
                       Vec2{e.position.x, e.position.y - Radius}, Vec2{e.position.x, e.position.y + Radius}})
        {
            const auto* t = c->tile(int(std::floor(p.x)), int(std::floor(p.y)));
            if (!t || t->solid)
                return false;
            for (const Door* d : doorsIn(e.cellId))
                if (!effectiveDoors[d->id] && doorCovers(*d, p))
                    return false;
        }
        return true;
    };
    // A map published since the save (Docs/Design/78, M0b and M8): a wolf, online or away, whose saved tile the new map
    // makes solid, covers with a closed door or leaves outside a resized place wakes at the spawn, as one from a place
    // gone does; no map edit can stop a world starting. Anything malformed (no such number, a bad body) is still refused.
    constexpr double MaxSavedTile = 65536;
    const auto standsNowhere = [&](const Entity& e) {
        const auto* c = cell(e.cellId);
        if (!c || !finite(e.position))
            return false;
        if (e.position.x < 0 || e.position.y < 0 || e.position.x >= MaxSavedTile || e.position.y >= MaxSavedTile)
            return false;                           // (No place was ever that wide: a corrupt save, refused below.)
        if (e.position.x >= c->width || e.position.y >= c->height)
            return true;                            // (A place made smaller.)
        for (Vec2 p : {e.position, Vec2{e.position.x - Radius, e.position.y}, Vec2{e.position.x + Radius, e.position.y},
                       Vec2{e.position.x, e.position.y - Radius}, Vec2{e.position.x, e.position.y + Radius}})
        {
            const auto* t = c->tile(int(std::floor(p.x)), int(std::floor(p.y)));
            if (!t || t->solid)
                return true;
            for (const Door* d : doorsIn(e.cellId))
                if (!effectiveDoors[d->id] && doorCovers(*d, p))
                    return true;
        }
        return false;
    };
    std::set<std::string> ids;
    for (auto& e : state.players)
    {
        if (standsNowhere(e))
        {
            e.cellId = spawnCell_;
            e.position = spawnPosition_;
        }
        if (e.id.empty() || e.npc || !ids.insert(e.id).second || (entity(e.id) && entity(e.id)->npc) || !validActor(e))
            return {false, "Invalid saved player.", e.id};
    }
    // The world may have been rebuilt since the checkpoint: an NPC it no longer has is dropped, and one who stood
    // where a place no longer is (or is now built over) keeps the authored body. Anything malformed still rejects
    // the whole checkpoint.
    std::vector<const Entity*> keptNpcs;
    std::set<std::string> rebuilt;
    const auto placeable = [&](const Entity& e) {
        const auto* c = cell(e.cellId);
        if (!c || !finite(e.position) || e.position.x < 0 || e.position.y < 0 || e.position.x >= c->width ||
            e.position.y >= c->height)
            return false;
        // Its whole footprint, not only the middle: an NPC offstage is saved wherever its last hop ended.
        for (Vec2 p : {e.position, Vec2{e.position.x - Radius, e.position.y}, Vec2{e.position.x + Radius, e.position.y},
                       Vec2{e.position.x, e.position.y - Radius}, Vec2{e.position.x, e.position.y + Radius}})
        {
            const auto* t = c->tile(int(std::floor(p.x)), int(std::floor(p.y)));
            if (!t || t->solid)
                return false;
            for (const Door* d : doorsIn(e.cellId))
                if (!effectiveDoors[d->id] && doorCovers(*d, p))
                    return false;
        }
        return true;
    };
    for (const auto& e : state.npcs)
    {
        if (e.transient || e.id.rfind("road:", 0) == 0)
            continue;                                         // Road folk are never restored as they were.
        if (e.npc && !entity(e.id) && state.hasSociety && !restoredSociety.resident(e.id))
            continue;                                         // A resident the world no longer has.
        if (!e.npc || !entity(e.id) || !entity(e.id)->npc || !ids.insert(e.id).second)
            return {false, "Invalid saved NPC.", e.id};
        if (!placeable(e) && validAppearance(e.appearance))
        {
            rebuilt.insert(e.id);
            continue;
        }
        if (!validActor(e))
            return {false, "Invalid saved NPC.", e.id};
        keptNpcs.push_back(&e);
    }
    if (state.hasSociety)
        for (const auto& life : restoredSociety.state().residents)
        {
            const bool newcomer = !state.society.residents.count(life.first);
            if (!ids.count(life.first) && !rebuilt.count(life.first) &&
                !(newcomer && entity(life.first) && entity(life.first)->npc))
                return {false, "Saved resident has no physical character record.", life.first};
        }
    for (const auto& owner : state.memories)
        for (const auto& entry : owner.second)
        {
            const auto& m = entry.second;
            const auto* c = cell(entry.first);
            const auto tier = static_cast<int>(m.knowledge);
            if (owner.first.empty() || !c || m.cellId != entry.first || tier < 0 || tier > 2 || m.width <= 0 ||
                m.height <= 0 || m.width > 4096 || m.height > 4096 || !std::isfinite(m.worldX) ||
                !std::isfinite(m.worldY) || !std::isfinite(m.worldZ) || m.glyphs.size() != m.observed.size() ||
                // A place outdoors glimpsed past a seam (doc 70) keeps what was seen of it, as a visited one does.
                (m.knowledge == Knowledge::Visited
                     ? m.glyphs.size() != static_cast<std::size_t>(m.width * m.height)
                     : !m.glyphs.empty() && (!c->outdoors || m.glyphs.size() != static_cast<std::size_t>(m.width * m.height))))
                return {false, "Invalid saved map memory.", entry.first};
            for (std::size_t index = 0; index < m.glyphs.size(); ++index)
                if (!m.observed[index] && m.glyphs[index] != ' ')
                    return {false, "Unobserved map detail in saved memory.", entry.first};
        }
    for (const auto& w : state.weather)
        if (!cell(w.first) || static_cast<int>(w.second) < 0 || static_cast<int>(w.second) >= WeatherKinds)
            return {false, "Invalid saved weather.", w.first};
    for (const auto& w : state.winds)
        if (!cell(w.first) || !std::isfinite(w.second.direction) || !std::isfinite(w.second.strength) ||
            w.second.strength < 0 || w.second.strength > 1 || (!cell(w.first)->outdoors && w.second.strength != 0))
            return {false, "Invalid saved wind.", w.first};
    for (const auto& light : state.lighting)
        if (!cell(light.first) || !validLighting(light.second))
            return {false, "Invalid saved lighting.", light.first};
    index_.dirty = true;
    for (auto it = entities_.begin(); it != entities_.end();)
        if (!it->second.npc || it->second.transient)
            it = entities_.erase(it);
        else
            ++it;
    for (auto e : state.players)
    {
        advanceAge(e, restoredDays);
        clearTransientMotion(e);
        e.typing = false;
        e.speakingUntil = 0;
        entities_[e.id] = std::move(e);
    }
    for (const auto* kept : keptNpcs)
    {
        auto e = *kept;
        // Their name and description come from the world as authored (a renamed or redescribed resident stays
        // changed); everything else, appearance included, from the save.
        if (const auto* authored = entity(e.id))
        {
            e.name = authored->name;
            e.description = authored->description;
        }
        advanceAge(e, restoredDays);
        clearTransientMotion(e);
        e.typing = false;
        e.speakingUntil = 0;
        entities_[e.id] = std::move(e);
    }
    // A resident new since the save (written since, or an unplaced NPC given a home: doc 66, 2) arrives at home.
    if (state.hasSociety)
        for (const auto& [id, life] : restoredSociety.state().residents)
            if (!state.society.residents.count(id) && !ids.count(id) && !rebuilt.count(id))
                if (const auto e = entities_.find(id); e != entities_.end() && e->second.npc && cell(life.homeCell))
                {
                    e->second.cellId = life.homeCell;
                    e->second.position = {life.homeX, life.homeY};
                }
    for (const auto& d : state.doorStates)
        if (doors_.count(d.first))
            doors_[d.first].open = d.second;
    for (const auto& w : state.weather)
        if (cells_.count(w.first))
        {
            cells_[w.first].weather = w.second;
            cells_[w.first].seasonalWeather = false; // Safe legacy/manual mode.
        }
    for (const auto& mode : state.seasonalWeather) cells_[mode.first].seasonalWeather = mode.second;
    fieldStamp_ = std::numeric_limits<std::int64_t>::min();   // The field is worked out again for the restored moment.
    for (const auto& w : state.winds)
        cells_[w.first].wind = {std::remainder(w.second.direction, 2.0 * Pi), w.second.strength, w.second.variable};
    for (const auto& light : state.lighting)
        cells_[light.first].lighting = light.second;
    time_ = state.time;
    clockOffsetHours_ = state.clockOffsetHours;
    calendarDays_ = restoredDays;
    society_ = std::move(restoredSociety);
    // (Whether the save had run staged before, read off the save itself: restoring rebuilds bands, so the state after it
    // can't tell. Doc 79, 14: a world staged for the first time says so once, at start.)
    restoredStaged_ = state.hasSociety && !(state.society.board.empty() && state.society.staged.empty());
    society_.setParallel(parallel_);
    society_.resumeAt(calendarDays_);               // (Its clocks at the saved moment before any tick: Review A.)
    climateSlot_ = std::int64_t(std::floor(calendarDays_ * 4));
    fronts_ = state.fronts;
    for (const auto& f : fronts_)
        if (f.id.rfind("front-", 0) == 0)
            frontNext_ = std::max(frontNext_, std::uint64_t(std::strtoull(f.id.c_str() + 6, nullptr, 10)) + 1);
    refreshWeatherField(true);
    memories_ = state.memories;
    lastObserved_.clear();
    mapHeld_.clear();
    bonds_ = std::move(restoredBonds);
    // The roads as saved; a caravan whose load is gone (an older save) is dropped. Towns are worked out again.
    roads_ = state.roads;
    crime_ = state.crime;
    festivals_ = state.festivals;
    news_ = state.news;                              // (An older save has none: doc 84, defect 10.)
    townNews_ = state.townNews;
    talkLedger_.load(state.talkLedger);              // (An older save has none: an empty ledger.)
    ++festivalsChanged_;
    squaresDay_ = -1;
    pursuits_.clear();
    worldAware_.clear();                            // (Sneaking, doc 40.)
    lookings_.clear();
    confrontations_.clear();
    marks_.clear();
    markMotive_.clear();                            // (Street life, doc 79, Phase 6: found again from the day's lots.)
    theftPlanDay_ = -1;
    beggars_.clear();
    beggarWhere_.clear();
    beggarsSeen_.clear();
    beggarsSeenDay_ = -1;
    runners_.clear();
    warmWall_.clear();
    dolePriests_.clear();
    doleTakers_.clear();                            // (The dole's queue isn't saved: a household not yet served is served again.)
    doleHomes_.clear();
    doleSteps_.clear();
    doleListHour_ = -1;
    streetReady_ = false;
    streetHour_ = streetMinute_ = -1;
    watchedAt_ = -1;
    fights_.clear();
    crimeHour_ = -1;
    // (Doc 79, Phase 4: a wagon carries no account, so it outlives a restart; one whose ends are gone, or an older save's
    // with the old economy's account, is settled once the markets are found again, below: dropOrphanedRoads.)
    beliefs_.clear();
    for (const auto& b : state.roads.beliefs)
        if (std::isfinite(b.confidence) && b.confidence > 0 && b.confidence <= 1)
            beliefs_[b.holder].push_back(b);
    roads_.beliefs.clear();
    townsReady_ = false;
    tradePointsReady_ = false;
    homesReady_ = false;
    folk_.clear();
    encounters_.clear();
    spared_.clear();
    battles_.clear();
    challenges_.clear();
    settleUntil_.clear();
    promises_.clear();
    for (const auto& p : state.promises)
        if (!p.by.empty() && !p.to.empty() && p.by.size() <= 80 && p.to.size() <= 80 && p.what.size() <= 200 &&
            std::isfinite(p.made) && std::isfinite(p.due) && (p.status == "open" || p.status == "kept" || p.status == "broken"))
            promises_.push_back(p);
    scheduleAccumulator_ = 0;
    routeWanted_.clear();
    routes_.waiting.clear();
    routeCursor_.clear();
    pendingPortals_.clear();
    travels_.clear();
    travelLegCells_.clear();
    travelRetryAt_.clear();
    travelProgress_.clear();
    furnishHomes();                                 // A save from before home storage gets it now (doc 36).
    // The markets at once, while staged (doc 79, 5.1): Society's restore worked the households out before the world had
    // found them, so their markets, food shops and provisions are worked out again on the world's (setTradePoints).
    ensureTradePoints();
    // The roads on those markets (doc 79, Phase 4): a caravan whose ends are gone dropped, its letters reopened or refunded,
    // an older save's wagon home empty, contracts whose market is gone refunded.
    campsSeeded_ = false;
    roadMarketsKey_ = ~0ULL;
    dropOrphanedRoads();
    dropOrphanedShips();                            // (Phase 5: a port deleted, its ships with it.)
    dropOrphanedEvents();                           // (Phase 7: a market deleted, its staged events with it.)
    holdBoardToCalendar();
    return {true, "Saved world restored.", {}};
}

Result World::loadCellFile(const std::string& path)
{
    std::error_code error;
    const auto bytes = std::filesystem::file_size(path, error);
    if (error || bytes > 4 * 1024 * 1024)
        return {false, "Missing or oversized cell file.", path};
    std::ifstream file(path);
    if (!file)
        return {false, "Cannot open cell file.", path};
    return loadCell(file, path);
}

Result World::loadCellText(const std::string& text, const std::string& label)
{
    if (text.size() > 4 * 1024 * 1024)
        return {false, "Missing or oversized cell file.", label};
    std::istringstream file(text);
    return loadCell(file, label);
}

Result World::loadCell(std::istream& file, const std::string& path)
{
    Cell candidate;
    const auto parsed = parseCell(file, path, candidate, false);
    if (!parsed.ok)
        return parsed;
    for (const auto& entry : entities_)
        if (entry.second.cellId == candidate.id)
        {
            const auto p = entry.second.position;
            for (const Vec2 sample : {p, Vec2{p.x - Radius, p.y}, Vec2{p.x + Radius, p.y}, Vec2{p.x, p.y - Radius},
                                      Vec2{p.x, p.y + Radius}})
            {
                const auto* tile = candidate.tile(int(std::floor(sample.x)), int(std::floor(sample.y)));
                if (!tile || tile->solid)
                    return {false, "Cell replacement would strand an actor.", entry.first};
            }
        }
    for (const auto& entry : doors_)
    {
        const auto& d = entry.second;
        for (const auto& anchor : {std::make_pair(d.cellId, d.position), std::make_pair(d.targetCell, d.arrival)})
            if (anchor.first == candidate.id)
            {
                if (!finite(anchor.second) || anchor.second.x < 0 || anchor.second.y < 0 ||
                    anchor.second.x >= candidate.width || anchor.second.y >= candidate.height)
                    return {false, "Cell replacement would invalidate a portal anchor.", d.id};
                const auto* tile = candidate.tile(int(anchor.second.x), int(anchor.second.y));
                if (!tile || tile->solid)
                    return {false, "Cell replacement would invalidate a portal anchor.", d.id};
            }
    }
    // A cell put in by hand: what was kept of its file is let go (read afresh, should it ever stream in again).
    auto& kept = parsed_.kept;
    kept.erase(std::remove_if(kept.begin(), kept.end(), [&](const auto& k) { return k.id == candidate.id; }), kept.end());
    const auto id = candidate.id;
    cells_[id] = std::move(candidate);
    indexBeside(id);
    return {true, "Cell loaded.", path};
}

namespace
{
// "X Y H" as the exporter writes it: two small whole numbers and a height of whole or half units ("3", "-1.5",
// "2.0"). Those read exactly as a stream would read them; anything else is left to the stream (returns false).
bool fastHeight(const std::string& value, int& x, int& y, double& height)
{
    std::size_t at = 0;
    const auto whole = [&](int& out) {
        const std::size_t start = at;
        int number = 0;
        while (at < value.size() && at - start < 4 && value[at] >= '0' && value[at] <= '9')
            number = number * 10 + (value[at++] - '0');
        out = number;
        return at > start && (at == value.size() || value[at] < '0' || value[at] > '9');
    };
    if (!whole(x) || at >= value.size() || value[at++] != ' ' || !whole(y) || at >= value.size() || value[at++] != ' ')
        return false;
    const bool negative = at < value.size() && value[at] == '-';
    if (negative)
        ++at;
    int units = 0;
    if (!whole(units) || units > 16)
        return false;
    double half = 0;
    if (at < value.size())
    {
        if (value[at] != '.' || at + 2 != value.size() || (value[at + 1] != '0' && value[at + 1] != '5'))
            return false;
        half = value[at + 1] == '5' ? .5 : 0;
    }
    height = negative ? -(units + half) : units + half;
    return true;
}
} // namespace

Result World::parseCell(std::istream& file, const std::string& path, Cell& candidate, bool headerOnly) const
{
    std::string line;
    int sizeW = 0, sizeH = 0;
    std::vector<std::string> rows;
    std::set<std::string> headers;
    // Height overrides, and which tiles already have one (a large cell has tens of thousands of them).
    struct HeightOverride
    {
        int x, y;
        double height;
    };
    std::vector<HeightOverride> heights;
    std::vector<bool> heightSet;
    bool inGrid = false;
    bool authoredWind = false;
    while (std::getline(file, line))
    {
        if (line.size() > 32768)
            return {false, "Cell line exceeds the supported length.", path};
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        for (unsigned char ch : line)
            if (ch < 32 || ch == 127)
                return {false, "Control character in cell content.", path};
        if (inGrid)
        {
            if (line.empty() || line.size() > 512 || rows.size() >= 512)
                return {false, "Invalid cell grid dimensions.", path};
            rows.push_back(line);
            continue;
        }
        if (line == "grid:")
        {
            inGrid = true;
            if (headerOnly)
                break;
            continue;
        }
        const auto colon = line.find(':');
        if (colon == std::string::npos)
            return {false, "Unknown cell header syntax.", path};
        const std::string key = line.substr(0, colon);
        std::string value = line.substr(colon + 1);
        if (!value.empty() && value.front() == ' ')
            value.erase(value.begin());
        if (key != "height" && !headers.insert(key).second)
            return {false, "Duplicate cell header.", path};
        if (key == "id")
            candidate.id = value;
        else if (key == "name")
        {
            if (value.empty() || value.size() > 512)
                return {false, "Invalid cell name.", path};
            candidate.name = value;
        }
        else if (key == "description")
        {
            if (value.size() > 16384)
                return {false, "Cell description is too long.", path};
            candidate.description = value;
        }
        else if (key == "outdoors")
        {
            if (value != "true" && value != "false")
                return {false, "Invalid outdoors flag.", path};
            candidate.outdoors = value == "true";
        }
        else if (key == "world")
        {
            std::istringstream numbers(value);
            numbers >> candidate.worldX >> candidate.worldY >> candidate.worldZ;
            if (!numbers || !(numbers >> std::ws).eof() || !std::isfinite(candidate.worldX) ||
                !std::isfinite(candidate.worldY) || !std::isfinite(candidate.worldZ) ||
                std::abs(candidate.worldX) > 1e9 || std::abs(candidate.worldY) > 1e9 ||
                std::abs(candidate.worldZ) > 1e6)
                return {false, "Invalid world position.", path};
        }
        else if (key == "weather")
        {
            if (!parseWeather(value, candidate.weather))
                return {false, "Unknown weather value.", path};
            candidate.usual = candidate.weather;
        }
        else if (key == "wind")
        {
            int variable = -1;
            std::istringstream numbers(value);
            numbers >> candidate.wind.direction >> candidate.wind.strength >> variable;
            if (!numbers || !(numbers >> std::ws).eof() || !std::isfinite(candidate.wind.direction) ||
                !std::isfinite(candidate.wind.strength) || candidate.wind.strength < 0 || candidate.wind.strength > 1 ||
                (variable != 0 && variable != 1))
                return {false, "Invalid cell wind.", path};
            candidate.wind.direction = std::remainder(candidate.wind.direction, 2.0 * Pi);
            candidate.wind.variable = variable == 1;
            authoredWind = true;
        }
        else if (key == "lighting")
        {
            std::istringstream values(value);
            values >> candidate.lighting.artificial >> candidate.lighting.daylightAccess >> candidate.lighting.tone;
            if (!values || !(values >> std::ws).eof() || !validLighting(candidate.lighting))
                return {false, "Invalid cell lighting.", path};
        }
        else if (key == "size")
        {
            std::istringstream numbers(value);
            numbers >> sizeW >> sizeH;
            if (!numbers || !(numbers >> std::ws).eof() || sizeW < 4 || sizeH < 4 || sizeW > 256 || sizeH > 256)
                return {false, "Invalid cell size.", path};
        }
        else if (key == "height")
        {
            int x = -1, y = -1;
            double height = 0;
            if (!fastHeight(value, x, y, height))
            {
                std::istringstream numbers(value);
                numbers >> x >> y >> height;
                if (!numbers || !(numbers >> std::ws).eof())
                    return {false, "Invalid or duplicate height override.", path};
            }
            if (x < 0 || y < 0 || x >= 512 || y >= 512 || !std::isfinite(height) || height < -16 || height > 16 ||
                std::abs(height * 2 - std::round(height * 2)) > 1e-8)
                return {false, "Invalid or duplicate height override.", path};
            if (heightSet.empty())
                heightSet.assign(512 * 512, false);
            if (heightSet[std::size_t(y) * 512 + std::size_t(x)])
                return {false, "Invalid or duplicate height override.", path};
            heightSet[std::size_t(y) * 512 + std::size_t(x)] = true;
            heights.push_back({x, y, height});
        }
        else
            return {false, "Unknown cell header.", path};
    }
    const bool validId = !candidate.id.empty() && candidate.id.size() <= 48 && candidate.id.front() >= 'a' &&
                         candidate.id.front() <= 'z' &&
                         std::all_of(candidate.id.begin(), candidate.id.end(), [](char ch) {
                             return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
                         });
    if (headerOnly)
    {
        // A streamed cell's header: its size is given, its tiles come later.
        if (!validId || !headers.count("name") || !headers.count("world") || !headers.count("outdoors") ||
            !headers.count("weather") || !sizeW || !sizeH)
            return {false, "Invalid streamed cell header.", path};
        candidate.width = sizeW;
        candidate.height = sizeH;
        candidate.loaded = false;
    }
    else
    {
        if (!file.eof() || !validId || !headers.count("name") || !headers.count("world") || !headers.count("outdoors") ||
            !headers.count("weather") || !inGrid || rows.empty() || rows.size() > 512 || rows.front().empty() ||
            rows.front().size() > 512)
            return {false, "Invalid cell dimensions.", path};
        candidate.width = int(rows.front().size());
        candidate.height = int(rows.size());
        if (sizeW && (sizeW != candidate.width || sizeH != candidate.height))
            return {false, "Cell size header disagrees with its grid.", path};
        candidate.tiles.reserve(rows.size() * rows.front().size());
        for (const auto& row : rows)
        {
            if (row.size() != rows.front().size())
                return {false, "Cell rows have different widths.", path};
            for (char glyph : row)
            {
                if (!terrainInfo(glyph))
                    return {false, "Unknown terrain glyph.", path};
                candidate.tiles.push_back(fromGlyph(glyph));
            }
        }
        for (const auto& height : heights)
        {
            auto* tile = candidate.tile(height.x, height.y);
            if (!tile)
                return {false, "Height override is outside its cell.", path};
            tile->height = height.height;
        }
    }
    if (authoredWind && !candidate.outdoors && candidate.wind.strength != 0)
        return {false, "Indoor cells cannot have outdoor wind.", path};
    if (candidate.outdoors && !authoredWind)
        candidate.wind = {0.0, .5, true};
    return {true, "Cell read.", path};
}

std::size_t World::loadedCells() const
{
    return std::size_t(std::count_if(cells_.begin(), cells_.end(), [](const auto& c) { return c.second.loaded; }));
}

void World::stream(double idle)
{
    if (!streamed())
        return;
    // Runs every tick, so it only does real work when someone has changed cells or an unload check is due.
    // The cells characters are in; offstage NPCs need none (they travel without the ground in memory).
    std::set<std::string> occupied;
    const std::string* last = nullptr;              // (Neighbours in ID order are often in one cell: not asked again.)
    for (const auto& entry : onstage())
        if (!entry.second.offstage && (!last || *last != entry.second.cellId))
        {
            occupied.insert(entry.second.cellId);
            last = &entry.second.cellId;
        }
    // And the cells a player stands near enough to see into (doc 70, "Sight across seams"): by a corner, the one
    // across it, which no seam joins to its own. (A step further than it sees, so the ground is there as it shows.)
    std::set<std::string> overlooked;
    for (const auto& entry : players())
        if (const auto* c = entry.second.npc ? nullptr : cell(entry.second.cellId);
            c && c->outdoors && !besideCells(c->id).empty())
        {
            // (Those its screen reaches, doc 80: the band then shows their ground as it is.)
            for (const auto& b : besideCells(c->id))
                if (const auto* n = cell(b.id); n && inBand(entry.second, *c, b.dx, b.dy, n->width, n->height))
                    overlooked.insert(b.id);
        }
    const bool due = time_ >= streamCheck_;
    if (!due && !streamBehind_ && occupied == streamOccupied_ && overlooked == streamOverlooked_)
        return;
    std::set<std::string> wanted = occupied;
    wanted.insert(overlooked.begin(), overlooked.end());
    // The spawn is never let go: it is where a wolf is put whose own place can't be loaded (addPlayer).
    if (cells_.count(spawnCell_))
        wanted.insert(spawnCell_);
    // At once: the cells someone stands in or sees into, the spawn, and the cells over the edge from anyone onstage
    // standing within SeamNear tiles of it (the ground a few steps away). The rest are the surroundings, loaded ahead of
    // need, at most StreamLoadsATick places and StreamTilesATick tiles a tick (one at least): a crossing loads the place
    // it goes into anyway (transition). So a village whose people step out of doors at 7:00 brings the realm's cells
    // round its green in over a few ticks, not six of them, 6.5 ms each, in one (doc 79, Phase 11: a 46 ms tick in 6-8).
    std::set<std::string> now = wanted;
    for (const auto& entry : onstage())
    {
        const auto& e = entry.second;
        if (e.offstage)
            continue;
        const auto* c = cell(e.cellId);
        if (!c || !c->outdoors)
            continue;
        if (e.position.x > SeamNear && e.position.y > SeamNear && e.position.x < c->width - SeamNear &&
            e.position.y < c->height - SeamNear)
            continue;                               // (Far from every edge: nothing over one is near.)
        for (const auto& b : besideCells(c->id))
            if (const auto* n = cell(b.id))
            {
                const double ox = std::max({0.0, b.dx - e.position.x, e.position.x - (b.dx + n->width)});
                const double oy = std::max({0.0, b.dy - e.position.y, e.position.y - (b.dy + n->height)});
                if (std::hypot(ox, oy) <= SeamNear)
                    now.insert(b.id);
            }
    }
    if (tiered())
        wanted.insert(tierWanted_.begin(), tierWanted_.end());   // Worked out each schedule update.
    else
        for (const auto& id : occupied)
        {
            const auto& next = neighborList(id);
            wanted.insert(next.begin(), next.end());
        }
    std::size_t ahead = 0, tiles = 0;
    streamBehind_ = false;
    // A place that won't load (its file unreadable) is tried again only after a wait, doubling each time; a failed try
    // takes nothing from the tick's places and tiles, so the next place in line still loads (Phase 11's repair: one bad
    // cell was tried every tick, kept stream() running in full and held back the place after it).
    const auto load = [&](const std::string& id, const Cell* c) {
        ensureLoaded(id);
        if (!c)
            return false;
        if (c->loaded)
        {
            streamFailed_.erase(id);
            return true;
        }
        auto& retry = streamFailed_[id];
        retry.wait = retry.wait <= 0 ? StreamRetryFirst : std::min(StreamRetryMost, 2 * retry.wait);
        retry.at = time_ + retry.wait;
        return false;
    };
    for (const auto& id : wanted)
    {
        needed_[id] = time_;
        const auto* c = cell(id);
        if (c && !c->loaded)
            if (const auto failed = streamFailed_.find(id); failed != streamFailed_.end() && time_ < failed->second.at)
                continue;                           // (Waiting to be tried again.)
        if (!c || c->loaded || now.count(id))
        {
            load(id, c);
            continue;
        }
        const auto size = std::size_t(std::max(0, c->width)) * std::size_t(std::max(0, c->height));
        if (ahead == 0 || (ahead < StreamLoadsATick && tiles + size <= StreamTilesATick))
        {
            if (load(id, c))
            {
                ++ahead;
                tiles += size;
            }
        }
        else
            streamBehind_ = true;                   // (The rest next tick.)
    }
    streamOccupied_ = std::move(occupied);
    streamOverlooked_ = std::move(overlooked);
    if (!due)
        return;
    streamCheck_ = time_ + 10.0;
    std::vector<std::string> idle_;
    for (const auto& entry : cells_)
        if (entry.second.loaded && !entry.second.runtimeInstance && !wanted.count(entry.first) &&
            time_ - needed_[entry.first] >= idle)
            idle_.push_back(entry.first);
    for (const auto& id : idle_)
        unload(id);
}

std::vector<std::string> World::cellsSoonNeeded() const
{
    std::set<std::string> out;
    if (!streamed())
        return {};
    for (const auto& [id, c] : cells_)
        if (c.loaded)
            for (const auto& next : neighborList(id))
                if (const auto* n = cell(next); n && !n->loaded)
                    out.insert(next);
    return {out.begin(), out.end()};
}

void World::unload(const std::string& cellId)
{
    auto* c = cell(cellId);
    if (!c || !c->loaded || c->runtimeInstance || !streamed())
        return;
    // This cell's seams leave doors_ and its door list; nothing else refers to them (see indexSeams()).
    const auto exits = exits_.find(cellId);
    portalGrid_.erase(cellId);
    doorsAtTile_.erase(cellId);
    bool unexpected = false;
    auto& here = doorsIn_[cellId];
    std::vector<Door*> kept;
    for (Door* d : here)
        if (d->passage && d->boundary)
        {
            unexpected |= exits == exits_.end() || !exits->second.count(d->targetCell);
            const std::string id = d->id;
            if (doors_.erase(id) && streamedSeams_ > 0)
                --streamedSeams_;           // (Not a change to what any door walk sees: doorsKey.)
        }
        else
            kept.push_back(d);
    here = std::move(kept);
    if (unexpected)
        rebuildFixtureIndex();
    c->tiles.clear();
    c->tiles.shrink_to_fit();
    c->loaded = false;
    needed_.erase(cellId);
}

} // namespace ratw
