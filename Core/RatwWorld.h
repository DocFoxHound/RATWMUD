#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include "RatwTogether.h"

#include <functional>
#include <iosfwd>
#include <limits>
#include <map>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
#include "RatwAppearance.h"
#include "RatwBattle.h"
#include "RatwInjury.h"
#include "RatwCold.h"
#include "RatwPractice.h"
#include "RatwBonds.h"
#include "RatwCrime.h"
#include "RatwWardenHunt.h"
#include "RatwTrails.h"
#include "RatwSchedules.h"
#include "RatwAmbient.h"
#include "RatwTalkLedger.h"
#include "RatwRoads.h"
#include "RatwCalendar.h"
#include "RatwSociety.h"
#include "RatwScreen.h"

// Engine-independent, deterministic authoritative simulation. Positions are in
// terrain-tile units, with x right and y down. Facing is radians, east == zero.
namespace ratw::items
{
struct Item;
}
namespace ratw::wild
{
struct Species;
}

namespace ratw
{

struct Vec2
{
    double x = 0.0, y = 0.0;
};
enum class Terrain
{
    Floor,
    Wall,
    Grass,
    Water,
    Table,
    Counter,
    Stairs,
    Slope,
    Cliff,
    Feature // Trees, furniture, statues and the like: the catalog gives their rules.
};
// Saved by number: append new kinds, never reorder.
enum class Weather
{
    Clear,
    Rain,
    Fog,
    Snow,
    Overcast,
    Storm,
    Sandstorm
};
constexpr int WeatherKinds = 7;
enum class Voice
{
    Whisper,
    Speak,
    Yell
};
enum class Knowledge
{
    Unknown,
    Glimpsed,
    Visited
};

struct Tile
{
    char glyph = '.';
    Terrain terrain = Terrain::Floor;
    bool solid = false;
    bool opaque = false;
    double height = 0.0;
    double stature = 0.0; // How far the tile stands above its ground, for sight: a tree, a shelf, a boulder.
    double hides = 1.0;   // How much of what lies beyond that stature hides, a tile's depth of it (RatwSight.h).
    double movementCost = 1.0;
};

// One entry of the terrain catalog (Data/Terrain/terrain.json). Tiles are stored as `code` and drawn
// as the Unicode `glyph`, or as `ascii` where Unicode is unavailable.
struct TerrainInfo
{
    char code;
    Terrain kind;
    bool solid, opaque;
    double height, stature, hides, cost;
    bool ramp;
    bool way;            // A road, street, path or bridge: what NPCs walking overland keep to (roadTerrain).
    char16_t glyph;
    char ascii;
    std::uint32_t fg, bg;
    const char* name;
};

struct Wind
{
    // Airflow heading, not meteorological "from": east == 0, south == pi/2.
    double direction = 0.0, strength = 0.0;
    bool variable = false;
};

// Whole-cell authored interior light, independent of whether a roof shelters
// the cell. Values are normalized, and outdoor cells ignore this profile.
struct Lighting
{
    double artificial = 1.0, daylightAccess = 1.0;
    std::string tone = "warm";
};

// Shared authoritative conditions, not a client-only weather overlay. Factors
// multiply otherwise healthy senses/base movement; sight includes illumination.
// Shelter is currently authored per whole cell, not per roof tile.
// The regional weather field (Docs/Design/29-client-polish.md, phase 7): weather systems that drift across the world
// on the prevailing wind, strongest at their middle and fading toward their edge, born and dying over hours.
struct WeatherSystem
{
    std::string id;                     // "<anchor cell>:<slot>" for the world's own; "front-<n>" for one called up.
    Weather kind = Weather::Rain;
    double x = 0, y = 0;                // Where its middle was when it was born (world tiles).
    double radius = 300, peak = 1;      // Reach in tiles; strength at its middle, 0..1.
    double vx = 0, vy = 0;              // Drift, tiles a game day.
    double born = 0, life = .5;         // Calendar days.
    // The world's own (not a front called up): its rain falls as snow where the land is cold enough (warmthAt), and
    // as rain where it isn't, whichever it set out as.
    bool byClimate = false;
    // Born over arid country: its (rare) rain falls there. Rain the wind brings in from greener country dries out over
    // it (drynessAt: the rain shadow, doc 70).
    bool arid = false;
};
// The weather at a point: the strongest kind there and how strong (0..1), and the next strongest (where two meet).
struct WeatherSample
{
    Weather kind = Weather::Clear;
    double intensity = 0;
    Weather second = Weather::Clear;
    double secondIntensity = 0;
};

struct Environment
{
    double hour = 12.0, daylight = 1.0, illumination = 1.0;
    double sight = 1.0, hearing = 1.0, scent = 1.0, movement = 1.0;
    std::string phase = "day";
    double artificialLight = 0.0, daylightAccess = 1.0, glowStrength = 0.0;
    std::string lightingTone = "neutral", lightSource = "daylight";
    calendar::Calendar date;
    Weather weather = Weather::Clear;   // Where it was asked for: the kind, and how strong (0 indoors).
    double intensity = 0;
};

// What an outdoor cell's land is, for its climate (RatwWeather.cpp): the shares of it under snow and ice, marsh, sand.
struct CellGround
{
    double snow = 0, marsh = 0, sand = 0;
};

struct Cell
{
    std::string id, name, description;
    int width = 0, height = 0;
    double worldX = 0.0, worldY = 0.0, worldZ = 0.0;
    bool outdoors = false;
    Weather weather = Weather::Clear;
    Weather usual = Weather::Clear;  // The weather its author gave it (its `weather:` header): its climate, kept as it was.
    Wind wind; // Base wind; windAt() adds deterministic outdoor variation.
    Lighting lighting;
    bool seasonalWeather = true;
    std::string region = "unassigned", chapter;
    std::vector<std::string> factionClaims;
    std::vector<Tile> tiles;
    // False while a streamed cell's tiles and seams are not in memory; its header (everything above) always is.
    bool loaded = true;
    // True for runtime-created or cloned instance cells that have no backing file in CellSource and must never be evicted by stream()/unload().
    bool runtimeInstance = false;
    // In the header so it inlines: sight and walking ask for tiles millions of times a second (doc 31, Phase 4).
    const Tile* tile(int x, int y) const
    {
        if (x < 0 || y < 0 || x >= width || y >= height)
            return nullptr;
        const auto index = static_cast<std::size_t>(y * width + x);
        return index < tiles.size() ? &tiles[index] : nullptr;
    }
    Tile* tile(int x, int y) { return const_cast<Tile*>(static_cast<const Cell&>(*this).tile(x, y)); }
};

struct FactionDefinition { std::string id, name, color; };
struct ChapterDefinition { std::string id, name; };
// A place to let, as Atlas authors it (Docs/Design/32, 5.2): kind "hall" or "warehouse", a landlord (a resident or
// "treasury"), the rent in pennies a game week, and the Chapter level it needs.
struct Letting
{
    std::string cell, kind, landlord;
    std::int64_t rent = 0;
    int level = 2;
};

// Who made or gave a player's goods (Docs/Design/55-letters-gifts-favours.md, 3 and 4): beside the stack, not in the
// item's id. `count` of `item` came from `maker` (made `madeDay`) and/or `giver` (given `givenDay`); "" for none.
// An occasion residents host (doc 55, 6): a wedding, a funeral; where and when, its hosts, the players invited, who
// said they'd come, and who stood witness. Hosts are sent there by errand (World::errand).
struct Occasion
{
    std::string id, kind, community, cell;
    double x = 0, y = 0, start = 0, end = 0;        // Calendar days.
    std::vector<std::string> hosts;
    std::set<std::string> invited, coming, witnesses;
    bool invitesSent = false;
};

// A title a story named a wolf by (doc 86, C4): known in the realm or one town ("realm", "town:<id>"), by which program and
// run, since and until (calendar days; until < 0: for good).
struct StoryTitle
{
    std::string title, known, by, run;
    double since = 0, until = -1;
};

struct ScentRecord
{
    std::string item, maker, giver;
    int count = 0;
    double madeDay = -1, givenDay = -1;
};

struct Entity
{
    // (First, together: what every tick's passes over all entities look at, so a pass over a world of residents who
    // are all offstage reads one cache line of each. Each is described where it was: below, by its neighbours.)
    bool npc = false;
    bool dead = false;                            // Dead characters lie where they fell and cannot move or act until
                                                  // brought back (Dungeon Master).
    // Simulation tier (see World::setTiered), never saved: an NPC far from every player lives its day in timed
    // steps from one known-good place to the next instead of walking every tile.
    bool offstage = false;
    bool transient = false;                       // Folk of the road (a caravan's wagon, bandits), made from the roads'
                                                  // state as needed and never saved themselves.
    bool lingering = false;                       // (With the fights, below.)
    bool clientWalks = false;                     // (With free movement, below.)
    double hurt = 0.0, downedLeft = 0.0;          // (Described below, where `hurt` was.)
    double struggleUntil = 0.0, tendUntil = 0.0;  // Getting up, and tending someone, out of a fight (not saved).
    std::string gift;                             // (With `mouth`, below.)
    std::string id, name, cellId;
    Vec2 position, velocity;
    double facing = 0.0;
    // Directional sight cone for patrolling guards / stealth encounters (0 = inactive).
    double visionConeRange = 0.0, visionConeAngle = 0.0;
    // Optional speed cap (1.0 = full speed; 0.5 = injured/staggering half-speed cap).
    double speedCap = 1.0;
    // Stationary turns are authoritative, shortest-arc, and rate limited.
    double turnTarget = 0.0;
    bool turning = false;
    double hearing = 1.0, vision = 1.0;
    double earHealth = 1.0, eyeHealth = 1.0;
    double sneakSkill = 0.0, hearingSkill = 0.0; // Skill values in [0, 100].
    double smell = 1.0, noseHealth = 1.0, scentSkill = 0.0;
    double dexterity = 50.0, stamina = 100.0; // Server-owned, [0,100].
    bool sceneDirected = false;                   // Rebuilt from the world story book after loading.
    int pace = 0;                             // Requested travel pace, 0 (walk) .. 10 (sprint).
    bool exhausted = false;                   // Recovery hysteresis; never a client speed override.
    double staminaRate = 0.0;                 // Last simulation step's net change per second.
    int age = 18;
    Cold<Appearance> appearance;              // (Out of line: RatwCold.h. `->` to read a part.)
    double strength = 50.0, wisdom = 30.0;
    // What carrying asks of a player (doc 35, 1.2): the fastest pace its load allows and how much faster running tires
    // it. Worked out from its purse every tick (World::refreshLoad); not saved. Residents carry freely.
    int loadPace = 10;
    double loadDrain = 1.0;
    // Acute and lasting injuries (Docs/Design/38-injuries.md, phases 3 and 4): players' only, saved with them. What they
    // do is worked out from the list where it matters (injury::effects).
    std::vector<Injury> injuries;
    double lastBirthdayDay = -1.0; // Legacy/new records anchor on first observation of the shared calendar.
    int ageNoticePending = 0;
    std::string posture = "standing", state, description, activity, leaderId;
    // A rise never translates the actor; retained movement resumes afterward.
    double postureRemaining = 0.0;
    std::string postureTarget;
    int speakingColor = 0;
    // `hurt` (at the top): how badly hurt (0..100): health is 100 − hurt. At 100 a character is Downed
    // (Docs/Design/33-combat.md): lying, with `downedLeft` seconds until a player gets up (doc 38), or an NPC dies,
    // unless they struggle up (once a game day) or someone tends them.
    double recoveryUsed = -1.0;               // The game day (whole) the self-recovery was last used; -1 never.
    // Rest (doc 38): a player's downings since their last full rest, which stretch the next one; the rest they have had
    // without a break, anywhere (`restRun`) and lying in a bed (`bedRun`), in game hours; the calendar day of their last
    // full rest. `awaySince`: the calendar day they left the world, while gone (-1 while here), and whether they left
    // lying in a bed.
    int downsSinceRest = 0;
    double restRun = 0.0, bedRun = 0.0, fullRestDay = -1.0, awaySince = -1.0;
    bool awayInBed = false;
    double leftAt = 0;                              // When its player last left the world (Unix seconds; doc 56, 10). Saved.
    std::string tending;
    // Fights (doc 33): what is held in the mouth ("" or "sword"); a Gift ("" or "fire"), Quickened or not, and its mana;
    // fighting skill (0..100: NPCs' comes from their trade, a player's grows by fighting).
    // All saved. `lingering`: the player has gone but their body stays in a fight a while.
    std::string mouth;
    double wardenAttention = 0;     // Quickened magic others saw (doc 43): for the Wardens, later. Saved.
    // Keeping the secret (doc 53, 4): Quickened wolves whose magic this wolf saw as a partner (the wolf to the day last
    // seen), those it has told the Wardens of (once each), and the day it last vouched for one. Saved; IDs only.
    std::map<std::string, double> witnessed;
    std::set<std::string> toldWardens;
    double vouchedDay = -1e9;
    // Vouching's risk (doc 53, 4; doc 52's shape): whom it last vouched for, and its standing with the Wardens, which
    // falls if that wolf draws their attention again within the month. At -2 they no longer take its word. Saved.
    std::string vouchedFor;
    double wardenStanding = 0;
    // Where its letters wait (doc 55, 2): the town it last left the world in or had a full rest in. Saved.
    std::string postTown;
    // Whose scent its goods carry (doc 55, 3 and 4): at most 60 records, newest last; players only. Saved.
    std::vector<ScentRecord> scents;
    // Grooming (doc 55, 7), in calendar days: Well-groomed until (24 game hours, or the next full rest), whether at half
    // (self-groomed: 2 game hours), its lesser scent until (2 game hours), by whom; the day it last groomed another and
    // itself. Saved.
    double groomedUntil = -1, groomScentUntil = -1, groomedOtherDay = -1e9, groomedSelfDay = -1e9;
    bool groomHalf = false;
    std::string groomedBy;
    // Meals (doc 55, 6), in calendar days: Fed until (2 game hours, 4 for a shared meal), and when it last ate. Saved.
    double fedUntil = -1, ateAt = -1;
    // Away at an inn (doc 54, 1): it left the world in an inn's common room or a bed it has there; rested practice
    // builds half again as fast for that absence. Saved.
    bool awayAtInn = false;
    // Work Gifts in use (doc 43), until these world seconds: Lighten Load (carries half again), Carry (speech carries
    // as a yell). Not saved: they are short.
    double lightLoadUntil = 0, carryVoiceUntil = 0;
    // What is worn (doc 35, 1.1): a wear slot ("head", "neck", "chest_left"...) to a catalog item, and each piece of
    // jewellery with the fur spot it is clipped at. Saved. The goods stay in the purse; wearing marks them.
    std::map<std::string, std::string> worn;
    // Which sword is in the jaws when `mouth` is "sword" (doc 35, Part 4: "sword~fine"; "" for the common one), and how
    // much use each kind of gear in service has had (by item id: wear and tear, doc 35 phase 9). Saved.
    std::string swordKind;
    std::map<std::string, double> wear;
    std::map<std::string, double> gameSkills;  // Tavern games (doc 54, 5): 0..100 a game, grown by playing. Saved.
    // The journal (doc 54, 7): lore fragments read at archives, in order; species brought down (first day, count);
    // forage goods found (first day, "season, ground"); the cells it has been in. Saved.
    std::vector<std::string> lore;
    // Titles stories named it by (doc 86, C4): at most 8, oldest first; players only. Saved. Hidden from its card by its
    // player's choice (D3), never from residents.
    std::vector<StoryTitle> titles;
    bool titlesHidden = false;
    std::map<std::string, std::pair<double, int>> bestiary;
    std::map<std::string, std::pair<double, std::string>> herbarium;
    std::set<std::string> places;
    std::set<std::string> discoveredLandmarks; // World landmarks / POIs this wolf has found (saved).
    double scentMaskedUntil = 0;    // Masking oil (doc 35): its scent, and what it carries, hidden until then (world seconds). Saved.
    bool noPvp = false;             // Auto-decline fights with players (doc 40's fight start): no one may challenge them. Saved.
    // Doc 53: "Allow hunting partners" and "Allow work partners" off (on by default). Saved.
    bool noHuntPartners = false, noWorkPartners = false;
    std::vector<std::pair<std::string, std::string>> jewellery;     // (spot, item)
    bool quickened = false;
    bool wardenOrder = false;                     // Sworn to the Concord's Warden Order (Quickened wolves only). Saved.
    std::string origin;                           // Opening questline origin ID (Data/Social/origins.json). Saved.
    std::string background;                       // Editable RP background text (never locked; /background). Saved.
    bool skipTutorial = false;                    // Veteran player opted to pass on the opening tutorial questline. Saved.
    bool originStarted = false;                   // Whether the opening questline has been started on first entry. Saved.
    std::string factionAffiliation;               // Voluntary personal faction membership (auto-set ONLY for Wardens). Saved.
    std::map<std::string, double> factionStanding; // Personal standing (-100..100) per faction (warm +12 from origin). Saved.
    bool dungeonMaster = false;                   // A player a Dungeon Master marked as one: they have the Dev Console.
    // What the host's tools did to this wolf while it was away (Docs/Design/78, 8: Game::tellActedOn), told when it
    // next comes in, then cleared. At most a few lines. Saved.
    std::vector<std::string> hostNotes;
    double mana = 0.0, fightingSkill = 50.0;
    bool typing = false;
    double speakingUntil = 0.0;
    std::vector<Vec2> path;
    // Held off the next turn of its path by others' bodies (World::heldOff, doc 64's Phase 13), never saved: that turn,
    // the nearest it has come to it, since when, and when it last walked toward it; and when another body last pressed
    // on it (World::separate), and one walking.
    Vec2 heldTurn;
    double heldNearest = 0, heldSince = 0, heldAt = -1;
    double pressedAt = -1e9, pressedByWalkerAt = -1e9;
    std::uint64_t sceneHoldTick = 0;               // Transient. A locked viewer stays planted through this simulation tick.
    Vec2 input;
    // Set by an accepted transition; UI must release/reissue held movement.
    bool transitioned = false;
    // Free movement (Docs/Design/31-responsiveness.md, Phase 3), never saved: `clientWalks` (at the top), the player's
    // client walks this wolf and says where it is (World::placeByClient), checked against walking's rules; the world no
    // longer walks it.
    double clientMoved = 0;                       // Distance accepted since the last tick (for stamina).
    double poseBudget = 0, poseRefilled = -1;     // How far poses may still go, refilled at walking speed.
    double lastPoseAt = -1;                       // When the last pose was accepted.
    int poseStrikes = 0;                          // Poses refused since the last one accepted.
    std::uint32_t poseSeq = 0;                    // The last pose accepted.
    std::uint32_t inputSeq = 0;                   // Held movement: the last input applied.
    // Practice (Docs/Design/49-characters-and-earned-gifts.md): a player's grades (an attribute to "weak" or "strong";
    // plain when absent) and specialty, chosen at creation (its Phase 4); trade skills by family ("craft", "labour"...);
    // stamina the attribute (`endurance`, which Phase 4 puts to work); which of the plan's migrations it has had; and
    // what practice keeps (RatwPractice.h). Saved, but for the parts PracticeState says aren't.
    std::map<std::string, std::string> grades;
    std::string specialty;
    std::map<std::string, double> skills;
    double endurance = 50.0;
    int progressVersion = 0;
    Cold<PracticeState> practice;             // (Out of line: RatwCold.h.)
};

// The world's entities by ID: a std::map that also keeps a list of them in ID order, for the passes over all of them
// every tick (World::tick; Docs/Design/31-responsiveness.md, "Fast-forward"). Walking a list of pointers is many times
// quicker than walking the tree. The list is made again after anything is added or taken away, so a pass that adds or
// takes away entities walks the map itself.
class EntityMap : public std::map<std::string, Entity>
{
    using Base = std::map<std::string, Entity>;

  public:
    EntityMap() = default;
    EntityMap(const EntityMap& other) : Base(other) {}
    EntityMap(EntityMap&& other) noexcept : Base(std::move(other)) { other.stale_ = true; }
    EntityMap& operator=(const EntityMap& other)
    {
        Base::operator=(other);
        stale_ = true;
        return *this;
    }
    EntityMap& operator=(EntityMap&& other) noexcept
    {
        Base::operator=(std::move(other));
        stale_ = other.stale_ = true;
        return *this;
    }
    Entity& operator[](const std::string& id)
    {
        stale_ = true;                              // (Added, or handed out to be written over whole.)
        return Base::operator[](id);
    }
    Entity& operator[](std::string&& id)
    {
        stale_ = true;                              // (Added, or handed out to be written over whole.)
        return Base::operator[](std::move(id));
    }
    template <class... Args>
    auto emplace(Args&&... args)
    {
        stale_ = true;
        return Base::emplace(std::forward<Args>(args)...);
    }
    template <class... Args>
    auto try_emplace(Args&&... args)
    {
        stale_ = true;
        return Base::try_emplace(std::forward<Args>(args)...);
    }
    template <class... Args>
    auto insert(Args&&... args)
    {
        stale_ = true;
        return Base::insert(std::forward<Args>(args)...);
    }
    template <class... Args>
    auto erase(Args&&... args)
    {
        stale_ = true;
        return Base::erase(std::forward<Args>(args)...);
    }
    void clear() noexcept
    {
        Base::clear();
        stale_ = true;
    }
    // Every entity in ID order, to walk like the map (`for (auto& [id, e] : entities_.inOrder())`), by a pass that
    // neither adds nor takes away any.
    struct InOrder
    {
        struct It
        {
            value_type* const* at;
            value_type& operator*() const { return **at; }
            It& operator++()
            {
                ++at;
                return *this;
            }
            bool operator!=(const It& other) const { return at != other.at; }
        };
        value_type* const* first;
        value_type* const* last;
        It begin() const { return {first}; }
        It end() const { return {last}; }
    };
    InOrder inOrder() const
    {
        if (stale_)
        {
            order_.clear();
            order_.reserve(size());
            for (auto& entry : const_cast<EntityMap&>(*this))
                order_.push_back(&entry);
            stale_ = false;
            generation_ = ++generations_;
        }
        return {order_.data(), order_.data() + order_.size()};
    }
    // Which order inOrder() last made, a number no other order of any map shares: what is kept from the entities
    // (World::awake_, players_, onstage_) holds while it stays the same.
    std::uint64_t generation() const
    {
        inOrder();
        return generation_;
    }

  private:
    mutable std::vector<value_type*> order_;
    mutable bool stale_ = true;
    mutable std::uint64_t generation_ = 0;
    static inline std::atomic<std::uint64_t> generations_{0};
};

struct Door
{
    std::string id, name, cellId;
    Vec2 position;
    bool open = false;
    bool locked = false;
    bool portal = false;
    bool boundary = false;
    bool passage = false; // Permanently open; boundary passages are invisible transport seams.
    char edge = '-';      // Explicit boundary orientation; '-' retains legacy door behavior.
    std::string targetCell, linkedDoor;
    Vec2 arrival;
    double reach = 1.7;
};

struct CellMemory
{
    Knowledge knowledge = Knowledge::Unknown;
    std::string cellId, name;
    int width = 0, height = 0;
    double worldX = 0, worldY = 0, worldZ = 0;
    // Only individually observed tiles are retained, including in visited cells.
    std::vector<char> glyphs;
    std::vector<bool> observed;
};

struct MapCell
{
    std::string id, name;
    int width = 0, height = 0;
    double worldX = 0, worldY = 0, worldZ = 0;
    Knowledge knowledge = Knowledge::Unknown;
    bool current = false, visible = false;
    // Empty for coarse glimpses. Remembered detail contains no entity state.
    std::vector<char> rememberedGlyphs;
};

struct ScentCue
{
    // Eight broad bearings: E, SE, S, SW, W, NW, N, NE. No source metadata.
    int sector = 0, strength = 1; // Strength category 1..3, never distance.
    bool windborne = false;
    bool landmark = false;        // True when this compass arc comes from a scented landmark/POI off the road.
};

/** An inspectable world landmark / point of interest authored in Atlas (world.landmarks).
 *  Wolf-first design: carries windborne scent pulls off the road, deep close-up smelling, visual examination,
 *  listening, searching, first-visit discovery, and Story Maker event triggers (poi discovered/smelled/examined/searched). */
struct Landmark
{
    std::string id, name, kind = "landmark", cellId;
    double x = 0, y = 0;
    std::string glyph = "\xe2\x97\x88"; // ◈
    double radius = 8.0;
    std::string scentSummary;           // Carried on the wind: "cold woodsmoke and wet iron"
    std::string scentText;              // Deep close-up nose reading (who passed, age, trail lead, hidden clues)
    double scentRange = 36.0;           // Ambient scent reach in tiles (boosted downwind, 0 = odorless)
    int scentStrength = 2;              // 1 faint, 2 distinct, 3 strong
    std::string lookText;               // Visual Examine reading
    std::string listenText;             // Optional Listen reading
    std::string searchText;             // Optional Search reading
    std::string storyHint;              // Optional linked Story Maker program id
    bool discoverable = true;
    bool concealed = false;             // True = buried/hidden; requires /smell or sitting still to reveal
    std::string authorId;               // Non-empty for player-left trail-marks (/mark)
    double expiresAt = 0.0;             // World seconds when a transient trace fades (0 = permanent)
};

struct ScentInterestPoint
{
    std::string id;
    std::string kind;                   // "wolf", "hiding_wolf", or "wolf_trail"
    double x = 0, y = 0;                // Approximate jittered position (never exact live wallhack)
    int strength = 1;                   // 1 faint, 2 distinct, 3 strong
    bool windborne = false;
    double age = 0.0;                   // Seconds since a trail scent puff was left behind
};

struct SoundPulse
{
    double x = 0, y = 0;
    double loudness = 0.6;              // 0..1 (step, voice, fight)
    std::string kind;                   // "step", "voice", "fight"
};

struct LandmarkScentHit
{
    std::string id, name, kind, summary;
    int sector = 0, strength = 1;
    bool windborne = false;
    double distance = 0;
    double clarity = 0;
};

struct WorldContainer
{
    std::string id, cellId, name, kind, description;
    double x = 0.0, y = 0.0;
    bool locked = false;
    bool autoEquip = false;
    std::vector<std::pair<std::string, int>> items;
};

// The ground beyond a cell's edges, from the cells beside it outdoors at the same level (Docs/Design/70-the-realm.md,
// "Sight across seams"): a band `width` tiles wide all round, so the map runs on over a seam. In rows from the top,
// as `bandIndex` numbers them: the `width` rows above the cell and the `width` below it whole (the band, the cell's
// width, the band), and each row beside the cell only its `width` tiles at each end. Empty (width 0) indoors, with
// nothing beside the cell, or while the wolf is far from every edge.
struct Fringe
{
    static constexpr int Band = 48;      // How far beyond the cell's edges it reaches.
    static constexpr int Near = 96;      // How near an edge a wolf must be for it to be sent: half the widest local map
                                         // (screen::HalfWidth, RatwScreen.h: its screen then never reaches an edge).
    int width = 0;
    std::vector<char> glyphs;            // What is known there: ' ' nothing,
    std::vector<char> seen;              // '2' on its screen now, '1' remembered, '0' unknown;
    std::vector<float> heights;          // its height where known (0 elsewhere).
};
// Where tile (x, y), in a `width` x `height` cell's own coordinates, lies in its band `band` wide; -1 inside the cell
// or beyond the band.
inline long bandIndex(int band, int width, int height, int x, int y)
{
    const long whole = long(width) + 2L * band;
    if (band <= 0 || x < -band || y < -band || x >= width + band || y >= height + band)
        return -1;
    if (y < 0)
        return long(y + band) * whole + (x + band);
    if (y >= height)
        return long(band) * whole + long(height) * 2 * band + long(y - height) * whole + (x + band);
    if (x >= 0 && x < width)
        return -1;
    return long(band) * whole + long(y) * 2 * band + (x < 0 ? x + band : band + x - width);
}

struct Snapshot
{
    double time = 0;
    Environment environment;
    Entity self;
    Cell cell; // Tiles off the screen have blank glyphs (or the remembered one) and no terrain properties.
    // The tiles on the player's screen (doc 80: all of them, whatever the wolf's line of sight), and those off it
    // that it remembers.
    std::vector<bool> visibleTiles, rememberedTiles;
    // The ground round the cell, from the cells beside it (null for none): the same one, shared, until what the screen
    // shows or the wolf remembers there changes.
    std::shared_ptr<const Fringe> fringe;
    std::vector<Entity> entities;  // Includes self; everyone on the screen but those hiding from it (World::shown).
    std::vector<Door> doors;       // The fixtures on the screen only.
    std::vector<MapCell> worldMap; // Current plus first-degree known neighbors.
    bool isometric = false;
    std::vector<ScentCue> scentCues; // Aggregated unseen wolves, no identities.
    bool movementHeard = false;      // Anonymous unseen player movement only.
    // A snapshot taken without tiles (World::snapshot's `withTiles` false: doc 31, Phase 4) leaves `cell` its header
    // and points at the live cell and the observer's memory of it instead, for the caller to read at once.
    const Cell* source = nullptr;
    const CellMemory* memory = nullptr;
};

struct Result
{
    bool ok = false;
    std::string message, targetId;
};
struct TravelState
{
    bool active = false, paused = false;
    std::string destination, status, nextDoor;
    std::vector<std::string> route; // Visited cells only; no hidden map geometry.
    // A journey to a spot clicked on the minimap or the World Map (World::travelToPoint; the realm's map is public, so
    // unvisited ground is allowed): where it ends and the way planned there, in world tiles, for the maps to draw.
    bool toPoint = false;
    Vec2 goal{};
    std::vector<Vec2> line;
};
struct SensoryResult
{
    double hearing = 0.0, vision = 0.0;
    bool identifiable = false;
    double scent = 0.0; // Scent alone never establishes identity.
};

// Something that happened, for the world's event log (game.events): what, who, to whom, where and when. It says
// that a conversation took place, never what was said.
struct WorldEvent
{
    std::string kind, actor, target, cell;
    double time = 0, day = 0;                     // World seconds and calendar days.
    std::string item;
    int quantity = 0;
    std::int64_t coins = 0;
    std::string detail;
    int x = -1, y = -1; // Event tile in cell, when known. A missing location never means tile (0, 0).
};

// Events as the JSON array game.record_events takes (migration 0021): text cut to the table's limits on whole
// UTF-8 characters, anything that isn't valid UTF-8 dropped, so no event can make a save fail.
std::string eventsJson(const std::vector<WorldEvent>& events);

// A promise made in conversation (Docs/Design/26-living-npcs.md), kept track of by the world: kept if the one who
// made it trades with, pays, gives to or helps the other before it is due; broken if it falls due first.
struct Promise
{
    std::string by, to, what;
    double made = 0, due = 0;       // Calendar days.
    std::string status = "open";    // "open", "kept" or "broken".
};

struct PersistedWorld
{
    double time = 0;
    double clockOffsetHours = 12.0; // Legacy saves start from the noon epoch.
    double calendarDays = -1.0; // Absent legacy calendar preserves old phase; no retroactive age rewards.
    std::map<std::string, bool> seasonalWeather;
    std::vector<WeatherSystem> fronts;  // Weather called up by the DM or a developer (the world's own isn't saved).
    bool hasSociety = false;
    SocietyState society;
    std::vector<Entity> players;
    std::vector<Entity> npcs;
    std::map<std::string, bool> doorStates;
    std::map<std::string, Weather> weather;
    std::map<std::string, Wind> winds;
    std::map<std::string, Lighting> lighting;
    std::map<std::string, std::map<std::string, CellMemory>> memories;
    std::vector<SavedBond> bonds;
    std::vector<Promise> promises;
    RoadsState roads;
    CrimeState crime;
    std::vector<CalledFestival> festivals;          // Called by the Dungeon Master (Phase 9).
    // What residents and towns have to tell (the ambient talk's news: doc 84, defect 10), kept across a restart.
    std::map<std::string, std::vector<AmbientNews>> news;
    std::map<std::string, std::vector<TownNews>> townNews;
    // The talk ledger (doc 84 §8.7, Phase 5): what residents talked of, with whom, how it went.
    json::Value talkLedger;
};

class World
{
  public:
    World();
    Entity& addPlayer(const std::string& id, const std::string& name);
    // A new player placed at a given cell and spot instead of the spawn (doc 52's start towns).
    Entity& addPlayer(const std::string& id, const std::string& name, const std::string& cell, Vec2 position);
    // Where a new character arrives in a town (doc 52, 1): the spawn for the town that holds it; else beside the town's
    // market merchant; else `cell` and `position` (the data file's) where someone could stand there. False if none
    // will do, or there is no such town: then the spawn.
    bool arrivalIn(const std::string& townId, std::string& cellOut, Vec2& positionOut, const std::string& cell = {},
                   Vec2 position = {});
    // Where a newly created Warden Order wolf arrives (Ridgemere's Royal Records Office, else Sump Infirmary, else false).
    bool wardenArrival(std::string& cellOut, Vec2& positionOut);
    // Where a newly created wolf with a chosen opening origin arrives (supports randomized multi-site origins like Soldier).
    bool originArrival(const std::string& originId, const std::string& seedKey, std::string& cellOut, Vec2& positionOut);
    // Cat-and-mouse Quickened Maverick rumor & Warden hunt system (RatwWardenHunt.cpp).
    static bool isSwornWarden(const Entity& e);
    static bool isMaverick(const Entity& e);
    std::string wolfLookDescription(const Entity& e) const;
    int reportQuickenedPower(const std::string& maverickId, const std::string& abilityName,
                             const std::vector<std::string>& npcWitnesses = {});
    void tendWardenHunts(double dt);
    void ensureNpcMaverickFallback();
    std::vector<WardenDossier> openWardenDossiers() const;
    const WardenDossier* activeWardenHunt(const std::string& wardenId) const;
    const WardenDossier* dossierForMaverick(const std::string& maverickId) const;
    int maverickTrackingHeat(const std::string& maverickId) const;
    Result claimWardenDossier(const std::string& wardenId, const std::string& dossierId = {});
    Result askNpcMaverickRumor(const std::string& wardenId, const std::string& npcId = {});
    Result offerWardenRecruitment(const std::string& wardenId, const std::string& maverickId);
    Result answerWardenRecruitment(const std::string& maverickId, bool accept);
    Result offerWardenCustody(const std::string& wardenId, const std::string& maverickId, bool fromBattleLoss = false);
    Result answerWardenCustody(const std::string& maverickId, bool submit);
    Result chooseOutpostPath(const std::string& maverickId, const std::string& path);
    Result completeOutpostOath(const std::string& maverickId);
    void recordOutpostForcedRp(const std::string& speakerId, const std::string& cellId);
    const MaverickOutpostArc* outpostArcOf(const std::string& maverickId) const;
    void checkWardenHuntCombatEnd(const Battle& b);
    const WardenHuntState& wardenHuntState() const { return wardenHunt_; }
    // Cat-and-mouse social & scent NPC investigation system (RatwTrails.cpp).
    void ensureTrailCasesSeeded();
    void tendTrailCases(double dt);
    std::vector<TrailCase> openTrailCases() const;
    const TrailCase* openCaseByVictim(const std::string& npcId) const;
    const TrailCase* activeTrailCase(const std::string& playerId, const std::vector<std::string>& party = {}) const;
    const TrailCase* trailCaseOfQuarry(const std::string& npcId) const;
    Result takeTrailCase(const std::string& playerId, const std::string& caseId = {}, const std::vector<std::string>& party = {});
    Result abandonTrailCase(const std::string& playerId, const std::vector<std::string>& party = {});
    Result askNpcTrailRumor(const std::string& playerId, const std::string& npcId = {}, const std::vector<std::string>& party = {});
    Result sniffTrailCase(const std::string& playerId, bool activePulse = true, const std::vector<std::string>& party = {});
    std::vector<TrailScentInterest> trailScentInterestPoints(const std::string& playerId, bool activePulse, const std::vector<std::string>& party = {}) const;
    Result confrontTrailQuarry(const std::string& playerId, const std::string& targetNpcId = {}, bool parley = false, const std::vector<std::string>& party = {});
    void checkTrailCombatEnd(const Battle& b);
    const TrailHuntState& trailHuntState() const { return trailHunt_; }
    bool removePlayer(const std::string& id);
    Entity* entity(const std::string& id);
    const Entity* entity(const std::string& id) const;
    const Cell* cell(const std::string& id) const;
    Cell* cell(const std::string& id);
    const std::map<std::string, Cell>& cells() const
    {
        return cells_;
    }
    const std::map<std::string, Entity>& entities() const
    {
        return entities_;
    }
    // The entities in a cell (doc 31, Phase 4): an index rebuilt each tick, and whenever one is added, erased or goes
    // through a door, so a view or a motion frame looks at its own cell, not the whole world. A caller still skips one
    // whose cellId is no longer that cell (moved by something the index didn't hear of, until the next rebuild).
    const std::vector<const Entity*>& entitiesIn(const std::string& cellId) const;
    // Builds the lazy indexes views read (entitiesIn's, the doors in each cell), so views built on several threads at once
    // only read them (doc 31, Phase 4). Call it after the world last changed and before the views.
    void prepareReading() const;
    // How work is spread over threads (the game's pool: doc 31, Phase 4): run(count, job) calls job(i) for every i
    // below count and returns when all are done. Unset, the world makes its own threads where it uses them.
    using Parallel = std::function<void(std::size_t, const std::function<void(std::size_t)>&)>;
    void setParallel(Parallel run)
    {
        parallel_ = std::move(run);
        society_.setParallel(parallel_);            // (The residents decide on it too.)
    }
    // observe() for several observers at once (on the parallel runner): each writes only its own memory and view.
    void observeAll(const std::vector<std::string>& observerIds);
    const std::map<std::string, Door>& doors() const
    {
        return doors_;
    }
    // A key that changes when the doors that lead into buildings change (for caches of walks through them: the district,
    // the street outside, an entrance), but not when a streamed cell's seams come and go: seams only join outdoor cells,
    // and every such walk stops at the first one.
    std::size_t doorsKey() const
    {
        return streamedSeams_ < doors_.size() ? doors_.size() - streamedSeams_ : 0;
    }
    const Door* door(const std::string& id) const;
    // A door set by a story (doc 85, Phase 9): open (-1 leaves it, 0 shuts, 1 opens) and locked (-1, 0, 1), both sides of
    // it alike. Locking shuts it; opening a locked door is refused. False for no such door, or a passage or stairs.
    Result setDoorState(const std::string& id, int open, int locked);
    // The doors a live story holds open to wolves (doc 86, "Story doors open to wolves"): door.unlock and door.open, kept
    // until the story shuts or locks the door, or the run ends. playerDoorLocked passes them, both sides alike, but never a private home's (privateHome).
    // Replaced whole (Game::refreshStoryWatch); an unknown id is skipped.
    void setStoryOpenDoors(const std::set<std::string>& ids);
    bool storyOpenDoor(const std::string& id) const { return storyOpenDoors_.count(id) > 0; }
    // Whether a door leads into a private home: the interior behind it, with every room its stairs, passages and inner
    // doors reach, is some resident's home and nobody's work (a shop with a flat above is a workplace, not a private home;
    // a lodging house's ground floor, with homes up its stairs and no work, is one).
    bool privateHome(const Door& door) const;
    // Whether a wolf finds this door locked (its own lock, or a closed shop or a house: playerDoorLocked).
    bool lockedToWolves(const Door& door) const { return door.locked || playerDoorLocked(door); }
    // The doors, stairs and seams in one cell, in ID order (an index over doors(); rebuilt when doors change).
    const std::vector<Door*>& doorsIn(const std::string& cellId) const;
    // Cells one step away through any portal (seams, doors, stairs), locked or not.
    std::set<std::string> neighbors(const std::string& cellId) const;
    // Where a place indoors meets the street: the outdoor cell and the spot of the door from it that leads in (up a
    // floor or two, out through the floors below), for showing someone inside "at the building" on a map. False for a
    // place with no way out found (or one outdoors: it is its own street). Found once a cell, again when the doors change.
    bool streetDoor(const std::string& cellId, std::string& outside, Vec2& at) const;
    // Streamed worlds: the cells not in memory next to ones that are, the ones someone may need next. A host can
    // fetch their files ahead of time so that loading one (ensureLoaded) waits on nothing.
    std::vector<std::string> cellsSoonNeeded() const;
    double time() const
    {
        return time_;
    }
    double calendarDays() const { return calendarDays_; }
    Society& society() { return society_; }
    const Society& society() const { return society_; }
    bool restoredStaged() const { return restoredStaged_; }   // The restored save had a Board or staged state.
    const std::map<std::string, FactionDefinition>& factions() const { return factions_; }
    const std::map<std::string, ChapterDefinition>& chapters() const { return chapters_; }
    const std::map<std::string, Letting>& lettings() const { return lettings_; }
    void sceneHold(const std::string& id, bool hold, int pace);
    // Plan the route a scene-local actor can walk in one cell, without moving a world entity.
    std::vector<Vec2> cinematicPath(const std::string& cell, Vec2 from, Vec2 to);
    void sceneWalk(Entity& actor, const std::string& cell, Vec2 tile);
    Result relocateResident(const std::string& npc, const std::string& destination, double x, double y);
    // A Dungeon Master's move (doc 34, the LIVE map): someone in the world put straight onto an open tile of any place,
    // where they carry on. Not someone in a fight, or a tile they couldn't stand on.
    Result teleport(const std::string& id, const std::string& cellId, double x, double y);
    // The conversation simulator (Docs/Design/84 §15.1; Tests/talk_sim.cpp), never the game's own path: the world's clock
    // and calendar moved on with nothing else run (its frozen mode: the weather's field follows the hour); the ambient
    // director's pacing (when each resident and each place last talked), carried from one snapshot's world to the next;
    // and someone put back where, and as, a recorded run had them (moving: walking somewhere, so not free to talk).
    void advanceClock(double seconds);
    std::map<std::string, double>& ambientPacing() { return ambientLast_; }
    // The cells near players (the stage: World::setTiered), and every NPC put on or off it by where they stand now, as
    // a tick's errands step does (no one walks: they stand where they are). Nothing when the world isn't tiered.
    std::set<std::string> playerStage() const { return tiered() ? stageCells() : std::set<std::string>{}; }
    void restage();
    // What the talk library calls a place (here.place: market, tavern, chapel, home, work, street...), as a resident
    // standing there would be told.
    std::string placeKindOf(const std::string& cellId) const;
    bool replayPlace(const std::string& id, const std::string& cellId, Vec2 at, bool moving, const std::string& posture,
                     bool offstage);
    // Temporary folk a Dungeon Master brings in from the LIVE map (doc 34): a stranger standing where put, who leaves
    // when their time is up (1 minute to a day of world time). Never saved; looked at, not talked to (yet: briefs are
    // doc 34 Part 6). `look` is how they look, often a copy of a resident's.
    Result addVisitor(const std::string& id, const std::string& name, const std::string& description, const Appearance& look,
                      const std::string& cellId, double x, double y, double minutes);
    Result sendVisitorAway(const std::string& id);
    // A visitor a storyteller brought on stage (doc 58, 5): fights, theft, trade and recruiting refuse it; the Mind never
    // answers it; Look marks it. (A DM's visitors share the refusals.)
    void markStoryVisitor(const std::string& id) { storyVisitors_.insert(id); }
    bool isStoryVisitor(const std::string& id) const { return storyVisitors_.count(id) > 0; }
    // When a temporary visitor leaves (world seconds), or a negative number for anyone else.
    double visitorLeaves(const std::string& id) const { const auto v = visitors_.find(id); return v == visitors_.end() ? -1 : v->second; }
    double worldTime() const { return time_; }
    // Whether a resident could walk from one place to another, through unlocked portals.
    bool canWalkBetween(const std::string& from, const std::string& to) const { return from == to || cachedSteps(from).count(to) > 0; }
    Result advanceCalendar(double days); // Explicit developer/test jump, never a client-authorized normal action.
    Result useSeasonalWeather(const std::string& cellId);
    // `holder`: the player's account holder (doc 79: the Market Board's per-holder caps; empty, the player).
    Result trade(const std::string& player, const std::string& merchant, const std::string& item, int quantity, bool buy,
                 const std::string& holder = {});
    // The markets for the Market Board (doc 79, 5.1; RatwMarket.cpp): found while staged, again after a load or when the
    // roster moves, and handed to the society.
    void ensureTradePoints();
    std::uint64_t tradePointsBuilt() const { return tradePointsBuilt_; }   // (How often it has found them.)
    Result gather(const std::string& player);
    // Hunting and foraging (Docs/Design/41-hunting-and-foraging.md; RatwHunt.cpp). Out in the wild a wolf may forage
    // the ground beside it, or set out to hunt: a fight in an arena whose other side is animals, found by the ground
    // there, how hard it has been hunted lately and how many are playing. Only a hunter's party or Chapter may join.
    struct WildHere
    {
        bool hunt = false, forage = false;
        bool wild = false;                          // Outdoors and in no town: a story's staged animal is met here (doc 86, L1).
        std::string huntWhy, forageWhat;            // Why not; what is to be foraged here ("the trees, the grass").
    };
    WildHere wildAround(const std::string& player) const;
    // `only`: the game to find (species ids), for the Dev Console's /hunt and tests; empty, what the ground gives.
    // `staged`: animals a story staged for this hunt (doc 86, L1), added to what the ground gives. Outdoors and in no town
    // they are met even where the ground is too built up or bare to give any game of its own; never in a town or indoors.
    Result startHunt(const std::string& player, const std::vector<std::string>& only = {}, const std::vector<std::string>& staged = {});
    // Hunting together (Docs/Design/53-hunting-and-working-together.md, Phase 2). Anyone may join a hunt while its
    // starter allows hunting partners (the user: only the starter's setting counts); its party, Chapter and companions
    // always; never one blocked by a hunter. A closed hunt may be asked into (30 s for a hunter to let them in), and a
    // hunter may invite a wolf within 20 tiles. A kill is shared equally among those taking part.
    struct HuntAsk
    {
        std::string battle, from;
        double until = 0;
    };
    struct HuntShare                                // One's share of one's last hunt, for Give my share (the end card).
    {
        std::string battle;
        std::map<std::string, int> goods;
        std::vector<std::string> hunters;           // The others who took part, to give it to.
        double until = 0;
    };
    bool mayJoinHunt(const Battle& b, const std::string& id) const;
    bool mayAskHunt(const Battle& b, const std::string& id) const;
    Result askToJoinHunt(const std::string& id, const std::string& battleId);
    Result answerHuntAsk(const std::string& hunter, const std::string& asker, bool letIn);
    Result inviteToHunt(const std::string& hunter, const std::string& target);
    Result giveHuntShare(const std::string& from, const std::string& to);
    Result setPartners(const std::string& id, const std::string& kind, bool on);
    void setBlocked(std::function<bool(const std::string& a, const std::string& b)> blocked) { blocked_ = std::move(blocked); }
    // Party mates (doc 32), wired by Game: partners who see a Quickened wolf's magic keep its secret (doc 53, 4).
    void setPartnered(std::function<bool(const std::string& a, const std::string& b)> partnered) { partnered_ = std::move(partnered); }
    bool partners(const std::string& a, const std::string& b) const;
    // At a resident of the Warden Order (Game checks who): tell the Wardens of a Quickened wolf one saw (+3 attention, once
    // a witness and wolf), or vouch for it (-1, once a game month a witness).
    Result tellWardens(const std::string& witness, const std::string& wolf);
    Result vouchToWardens(const std::string& witness, const std::string& wolf);
    // A Quickened wolf's Warden attention rose: whoever vouched for it within the month loses standing with them.
    void attentionRose(const std::string& wolf);
    const std::vector<HuntAsk>& huntAsks() const { return huntAsks_; }
    std::vector<std::string> huntNearby(const std::string& hunter) const;
    std::string huntStarterOf(const std::string& battleId) const;
    int huntTaken(const Battle& b) const;
    const HuntShare* huntShareOf(const std::string& id) const;
    bool huntInvited(const std::string& battleId, const std::string& id) const;
    // Working together (doc 53, 2; RatwTogether.cpp): a wolf at work (foraging lately, or in a joint) may be lent a paw
    // by one within 6 tiles while its Allow work partners is on, or when it asked them; never between a blocked pair.
    // Each member works at the joint's rate (together::rate) and the goods are shared exactly.
    Result lendAPaw(const std::string& helper, const std::string& worker, const std::string& role = {});
    Result askToLend(const std::string& worker, const std::string& target);
    Result leaveWork(const std::string& id);
    bool atWork(const std::string& id) const;
    bool mayLend(const std::string& helper, const std::string& worker) const;
    bool askedToLend(const std::string& worker, const std::string& helper) const;
    const together::JointWork* jointOf(const std::string& id) const;
    double workRate(const std::string& id) const;
    double workLabour(const std::string& jointId) const;
    const std::map<std::string, together::JointWork>& joints() const { return joints_; }
    // Farm work (doc 53, 2.6): the work a resident farmer is at in its post this season (the harvest in autumn,
    // threshing in winter), or null; a player near starts or joins it beside the farmer; each beat (a spell) a player
    // who was there brings in its rate times a share of a spell's yield for the farm and is paid the town's hand wage a
    // spell times its rate, from the farm's till. No work when the till can't pay or the barn is full.
    const together::Activity* residentWorkAt(const std::string& farmer) const;
    Result helpAtWork(const std::string& player, const std::string& farmer);
    // Doc 86, SQ3: lending a paw to a resident at their own post, in their hours, when it is no farm work or bench (those
    // are helpAtWork's): "beside", its beats by the clock, no wage and nothing of theirs made faster; once a game day for
    // a wolf and a resident. Its end writes `together` {actor the wolf, target the resident, item "beside", quantity the
    // beats}. besideWorkAt: that work, or null (not at their post, or one that is farm work or a bench).
    const together::Activity* besideWorkAt(const std::string& resident) const;
    Result lendToResident(const std::string& helper, const std::string& resident);
    // A player did something (moved, spoke, any command): farm work, paid by the beat, needs a hand who is there.
    void noteActive(const std::string& player);
    // Gifted and Quickened at work (doc 53, 4): a work Gift the joint's activity takes (Winnow and Dry at threshing)
    // lifts it for a beat, on an angle of its own; Keep watch, in a joint in the wild, is an angle any wolf may take
    // (a Quickened wolf's): a creeping bandit must get past the watcher too, and it can't be taken unawares.
    bool jointTakesGift(const std::string& id, const std::string& ability) const;
    Result giftOnJoint(const std::string& id, const std::string& ability);
    Result keepWatch(const std::string& id, bool on);
    bool keepingWatch(const std::string& id) const;
    // Talker and doer (doc 53, 4): a resident a wolf talks to faces it until `seconds` after the last line, standing
    // still; so a partner behind the resident goes unseen (a theft's watchfulness, doc 40's cone).
    void faceTalker(const std::string& resident, const std::string& talker, double seconds = 20);
    std::string facingTalker(const std::string& resident) const;
    void tendTalkers();
    // The wolves keeping watch over `id` (in its joint), itself first if it is one.
    std::vector<std::string> watchersOver(const std::string& id) const;
    Result forage(const std::string& player);
    Result leaveHunt(const std::string& player);     // Gives up the hunt, wherever one stands in it.
    // Wear and tear (doc 35; RatwDurability.cpp): how much use a good takes (0: it doesn't wear), how much is left of
    // the one in service (1 new, 0 worn out), which sword is in the jaws ("" for none), and mending at a shop.
    // The nose (RatwMarks.cpp): how keen one is (the physical `smell`, its health and the skill; it sharpens with use),
    // whether a wolf's scent is masked, masking it, and the masterworks a nose makes out on those near by.
    static double noseAcuity(const Entity& e);
    bool scentMasked(const Entity& e) const;
    // Grooming's effects (doc 55, 7): 1 groomed by another, 0.5 self-groomed, 0 not; and the wolf's scent scale (0
    // masked, 0.6 groomed by another, 0.8 self-groomed, else 1), which multiplies how far it is smelt.
    double groomedFactor(const Entity& e) const;
    // A scent record on a player's goods (doc 55, 3 and 4): `quantity` of `item` made by `maker` and/or given by
    // `giver`; at most 60, oldest dropped. Residents keep none.
    void addScent(const std::string& who, const std::string& item, int quantity, const std::string& maker, const std::string& giver);
    // Meals (doc 55, 6): Fed (stamina back a tenth faster, rest healing 5% faster); shared with a wolf within 2 tiles who
    // ate in the last 10 game minutes, it lasts twice as long, and the two grow closer once a game day.
    double fedFactor(const Entity& e) const { return e.fedUntil > calendarDays_ ? 1. : 0.; }
    void fed(Entity& e);
    // Occasions (doc 55, 6; RatwOccasions.cpp): planned from a marriage (the next Restday, 11:00 at the church) or a death
    // (the next morning, 10:00); invitations are Game's; the invited present at the hour stand witness (the hosts warm
    // to them by 5).
    const std::vector<Occasion>& occasions() const { return occasions_; }
    Occasion* occasion(const std::string& id);
    void planOccasion(const std::string& kind, const std::vector<std::string>& hosts, const std::string& about);
    void tendOccasions(double dt);
    double scentScale(const Entity& e) const;
    // A grooming done: `groomer` groomed `groomed` (or itself). Well-groomed, the lesser scent, a severe acute injury
    // licked clean, and the bond for both (once a pair a game day).
    void applyGrooming(const std::string& groomer, const std::string& groomed);
    void trainNose(const std::string& id);
    Result maskScent(const std::string& player);
    struct MarkSmelt
    {
        std::string holder, item;                   // Who carries it, and the marked good ("sword~masterwork@sorrel").
    };
    std::vector<MarkSmelt> marksSmelt(const std::string& player) const;
    static int durabilityOf(const std::string& item);
    double conditionOf(const Entity& e, const std::string& item) const;
    static std::string swordHeld(const Entity& e);
    // The blade in the jaws, as the catalog has it (doc 47: its blow, what a swing costs), or null with none held.
    static const items::Item* bladeHeld(const Entity& e);
    // The watch's issue (doc 47): a guard on the job wears the Professional kit, and in a fight holds an iron sword; one
    // no longer of the watch gives it back. Not theirs: never in the purse, so never sold, looted or left on the ground.
    void kitOut(Entity& e, bool fighting);
    bool canRepair(const std::string& merchant, const std::string& item) const;
    std::int64_t repairCost(const Entity& e, const std::string& item) const;
    Result repairGear(const std::string& player, const std::string& merchant, const std::string& item);
    // Tracks (doc 41): smelling the ground out in the wild finds game trails near by, as faint marks on the map, for a
    // while. A hunt begun near a trail is likelier to find what made it (and, a fresh one, sure to).
    struct Track
    {
        std::string cell, species;
        std::vector<std::pair<int, int>> tiles;
        bool fresh = false;
        double until = 0;                           // World seconds.
    };
    Result smellTracks(const std::string& player);
    std::vector<Track> tracksOf(const std::string& player) const;   // In the wolf's own cell, still to be seen.
    // An animal in a hunt: its species ("" for anyone else), and whether it has yet to notice a hunter (doc 40's seam).
    std::string animalOf(const std::string& id) const;
    bool animalUnaware(const std::string& id) const;
    // Doc 53: an animal's state ("grazing", "watching", "fleeing", "calming"; "" for none), whom it watches, and the
    // chance it dodges a bite from this wolf (or −1 for one that doesn't run: the fight's own odds), with why in words.
    std::string animalState(const std::string& id) const;
    std::string animalWatching(const std::string& id) const;
    double huntDodge(const BattleFighter& biter, const BattleFighter& animal, std::string* why = nullptr) const;
    bool huntWaiting(const std::string& hunter) const;
    // Who counts as a hunter's friend, to join their hunt (the game knows parties and Chapters).
    void setFriends(std::function<bool(const std::string& a, const std::string& b)> friends) { friends_ = std::move(friends); }
    // How hard a cell has been hunted lately: kills, fading over the days (doc 41).
    double huntPressure(const std::string& cellId) const;
    Result eat(const std::string& player);

    void tick(double dt);
    // Simulation tiers. With them on, an NPC is simulated in full only on the stage (a cell with a player in it, or
    // next to one). Offstage, residents keep their needs, work, trade and schedules exactly as before, but travel as
    // timed hops between known places (their goals, doors and cell crossings) without walking, colliding or needing
    // the cell in memory, so a world's cost follows its players rather than its population. On by default for
    // streamed worlds (the live server); off for small authored worlds, which are always wholly in memory.
    void setTiered(bool on) { tieredSet_ = true; tiered_ = on; }
    bool tiered() const { return tieredSet_ ? tiered_ : streamed(); }
    std::size_t offstageCount() const;
    // Whether anyone alive, player or resident, is onstage (world_check's coarser ticks wait for nobody: doc 69).
    bool anyoneOnstage() const;
    // A fingerprint of the offstage legs under way: who, bound where, and when they arrive (world_check's digest).
    std::uint64_t legsDigest() const;
    // The event log. The world records deaths, revivals, relocations and every economy ledger entry; a host adds
    // its own (arrivals, conversations, spawns...) with recordEvent. takeEvents() hands over everything since the
    // last call, oldest first. Uncollected, at most EventsKept are kept (the oldest are dropped and counted).
    static constexpr std::size_t EventsKept = 50000;
    std::pair<int, int> eventTile(const Entity& who) const;
    void recordEvent(WorldEvent event);
    // Doc 85, Phase 8: the events written only while a live world story listens for them (doors, items picked up and
    // dropped, wolves downed and back up, crimes seen...): the host says which (Game::refreshStoryWatch).
    void setWatchedEvents(std::set<std::string> kinds) { watchedEvents_ = std::move(kinds); }
    bool storyListens(const std::string& kind) const { return !watchedEvents_.empty() && watchedEvents_.count(kind) > 0; }
    // A host's watcher, told of every event as it is recorded (doc 55: residents' letters come from deeds, not scans).
    void setEventWatcher(std::function<void(const WorldEvent&)> watcher) { eventWatcher_ = std::move(watcher); }
    // Names (doc 56, 6): the name `knower` holds for a player character, or "" (the game's: the world doesn't keep
    // names). Talk never speaks a player's true name unless the speaker was given it.
    void setNamer(std::function<std::string(const std::string& knower, const std::string& subject)> namer) { namer_ = std::move(namer); }
    // Deeds in talk (doc 56, 5): for a deed claim ("deed:<id>") a teller holds about `subject`: {how the teller names
    // them (a name or a look), the deed's phrase, a nickname or ""}; an empty phrase when there is nothing to tell.
    struct DeedWords
    {
        std::string subject, phrase, nickname;
        bool byName = false;
    };
    void setDeedWords(std::function<DeedWords(const std::string& teller, const std::string& claim, const std::string& subject)> words)
    {
        deedWords_ = std::move(words);
    }
    // How everyone regards everyone else (see RatwBonds.h). The world moves them by rule, from the events it records
    // and from time spent together; a host may add a conversation's small, clamped nudge.
    const Bonds& bonds() const { return bonds_; }
    Bonds& bonds() { return bonds_; }
    // A player asks the NPC to take them on as an apprentice in the NPC's trade (see Society::apprentice).
    Result apprentice(const std::string& player, const std::string& master);
    // A player's help with a resident's trouble (doc 57, 3): a vacant post given to a resident now, a youth apprenticed now
    // to a position's holder (Society::appoint, apprenticeTo), each logged as the careers' own notes are. ok, or why not.
    Result appointResident(const std::string& positionId, const std::string& resident);
    // Doc 86, C14: a post given to a resident by a story, whoever held it (Society::swapPost); the note recorded.
    Result postResident(const std::string& positionId, const std::string& resident);
    // Doc 86, J7: an unplaced resident first in line for the next post that falls vacant in a town (Society::queueResident).
    Result queueResident(const std::string& resident, const std::string& town);
    // Town projects standing (doc 57, Phase 4; the game hands them over when they change): what each does where, at its
    // strength (1; 0.5 worn under half; none at 0). A watch post counts +2 guards a strength against a raid in its cell
    // and the next, and no bandit camp gathers within two cells of it; a market cover keeps its town's stalls out in foul
    // weather (worn, every other day); within a cell of a waystation caravans press on through a storm.
    struct StandingWorks
    {
        std::map<std::string, double> watchposts;   // Cell -> strength.
        std::map<std::string, double> covers;       // Community -> strength.
        std::map<std::string, double> waystations;  // Cell -> strength.
        bool operator==(const StandingWorks& o) const { return watchposts == o.watchposts && covers == o.covers && waystations == o.waystations; }
    };
    void setStandingWorks(StandingWorks works) { works_ = std::move(works); }
    const StandingWorks& standingWorks() const { return works_; }
    // What a town's projects are proposed from (doc 57, Phase 4): the market days this season its stalls stayed in for foul
    // weather, and the days caravans bound for it waited out storms, by the cell they waited in.
    int foulMarketDays(const std::string& community) const;
    // A camp's odds of robbing a caravan with so many guards in a cell (a watch post's two guards counted), and whether a
    // camp may gather in a cell (none within two cells of a watch post).
    double raidOdds(double strength, double hunger, int guards, const std::string& cellId) const;
    // How a knower names a wolf (doc 57: "as the town knows them"), and whether by a name: the game's.
    struct Known
    {
        std::string words;
        bool byName = false;
    };
    void setKnower(std::function<Known(const std::string& knower, const std::string& subject)> knower) { knower_ = std::move(knower); }
    // Protected residents (doc 57, 6; the game decides who): players can't attack them, and a theft from them takes a meal
    // or herbs but never coin.
    void setProtected(std::function<bool(const std::string& id)> isProtected) { protected_ = std::move(isProtected); }
    bool isProtected(const std::string& id) const { return protected_ && protected_(id); }
    bool campMayGather(const std::string& cellId) const { return watchedNear(cellId, 2) < 1; }
    std::map<std::string, int> stormWaits(const std::string& community) const;
    Result apprenticeResident(const std::string& positionId, const std::string& youth);
    // A promise made in conversation, due in `days`. Keeping it builds the other's trust; breaking it costs more.
    void promise(const std::string& by, const std::string& to, const std::string& what, double days = 3);
    const std::vector<Promise>& promises() const { return promises_; }
    // Open promises between two characters, in words for a conversation (empty if none).
    std::string promisesBetween(const std::string& npc, const std::string& other, const std::string& otherName) const;
    // Residents the society wants (a child in place of one who died, an unplaced NPC from the Country for an empty post),
    // each with a free place to sleep found near the home it asked for. The host makes the child or places the arrival
    // (arriveResident) and then calls welcomeResident with their ID.
    // At most `most` a call (the first asked for; the rest wait in order): a fresh world's first staffing asks for some
    // two hundred at once, and its host makes them over a few ticks (ResidentsAPass, makeRequestedResidents). Each place
    // found is kept from the next ones of the call, so two never share a tile and the places don't hang on how many a
    // call takes (the repair's check: 206 found in one call gave some the same tile; 12 at a time, not).
    std::vector<ResidentRequest> takeResidentRequests(std::size_t most = std::size_t(-1));
    static constexpr std::size_t ResidentsAPass = 12;
    Result welcomeResident(const ResidentRequest& request, const std::string& id);
    // An unplaced NPC come in from the Country (a request "arrival"): a resident at the home found for it, with a body
    // there, its purse from the Country's account (Society::arrive), and the post it came for (welcomeResident). The
    // same on the game server (which first gives its live.npcs row the home) and in a world from files.
    Result arriveResident(const ResidentRequest& request);
    // The Country folk placed before their words were written for their posts (Society::mendCountryWords): their
    // descriptions and greetings mended in the world, returned for the host to write to their rows.
    std::vector<std::pair<std::string, CountryWords>> mendCountryWords();
    // A child the host could not make: owed again (Society::birthFailed), so births still follow deaths one for one.
    void residentNotMade(const ResidentRequest& request) { society_.birthFailed(request); }
    // A world without a database (a world from files, tests) makes the residents asked for itself: a child like its
    // mother, with nothing; an arrival as arriveResident places it. Returns how many it made, and adds each request it
    // fulfilled to `made` when given. The game server calls it every tick for a world from files (Game::makeResidents),
    // and world_check after each of its ticks (doc 69), so a harness run has the server's births and arrivals.
    int makeRequestedResidents(std::vector<ResidentRequest>* made = nullptr, std::size_t most = ResidentsAPass);
    // The roads (RatwRoads.h): towns, caravans, bandit camps, contracts and rumours. Active when the world has two
    // or more towns; a single settlement keeps its one store (the treasury) as before.
    const std::vector<Town>& towns() const { return towns_; }
    const RoadsState& roads() const { return roads_; }
    RoadsState& roads() { return roads_; }                 // For operators (clear a camp, say) and tests.
    const Town* townOf(const std::string& cellId) const;
    // A wagon from one market to another's, carrying `load` (staged goods, for show), with the escorts who took the
    // road's escort and the letters nobody took, driven by a free carter of `from`'s if it has one. The committed
    // departures send theirs (RatwTradeShow.cpp); tests and the Dev Console send one at once. Null if there's no road.
    Caravan* sendCaravan(const Town& from, const Town& to, const std::map<std::string, int>& load);
    // The road layer's markets (Docs/Design/79-a-staged-economy.md, 5.1 and Phase 4; RatwTradeShow.cpp): the Market
    // Board's (ensureTradePoints) as the roads see them, each with where its wagons load and unload (its place and a
    // merchant's spot there) and its treasury as its store; found again as the markets or the roster move. Law stays on
    // the towns (towns(), lawTown). A cell's market: its community's, or the market serving its homes.
    const std::vector<Town>& roadMarkets() const { return roadMarkets_; }
    const Town* roadMarket(const std::string& id) const;
    const Town* roadMarketOf(const std::string& cellId) const;
    std::string marketWords(const std::string& id) const;   // "coldwater" -> "Coldwater".
    // A good in plain words ("nails", "iron ore": the catalogue's name without its pack), and whether such words take
    // "are" ("nails are cheap", "cheese is").
    static std::string goodWords(const std::string& base);
    static bool pluralGood(const std::string& words);
    // A good as a cargo ("hides", "wool blankets", "butter": RatwPort.cpp): goodWords, a thing counted by the piece in
    // the plural; market.json's `wharf.cargoWords` where the catalogue's name won't do.
    static std::string cargoWords(const std::string& base);
    // A market's carters (D26: residents holding a carter's post there), who drive its wagons.
    std::vector<std::string> cartersOf(const std::string& market) const;
    // A committed departure's notice (8.1), for its source's board, or its destination's (`atEnd`), with the calendar's
    // weekday names.
    std::string departureNotice(const market::Departure& d, bool atEnd) const;
    // An area's harvest this season (8.2): 0 poor, 1 fair, 2 good; the DM's override (the Board's) while it holds.
    int harvestOf(const std::string& area) const;
    // The farm carts' ends (8.2): each farm or works with its work room in the world, the market its cart goes to.
    struct CartEnd
    {
        std::size_t farm = 0;                       // In Society::farms().
        std::string farmId, area, name, market, cell;
    };
    const std::vector<CartEnd>& cartEnds() const { return cartEnds_; }
    // A road without a camp gathers one a week at these odds (D14: a little more in hard times and winter, never by
    // players' wealth); a camp's strength is capped by the rule campStrengthMost, a bounty by bountyMost.
    // `market`: the road's far market, whose own Times (5.3) count with the slider; "" the realm's.
    double campGatherOdds(const std::string& market = {}) const;
    double campHardness(const std::string& market) const;
    // The carter driving a caravan, by resident (a wagon's or a cart's while it is out).
    const std::unordered_map<std::string, std::string>& drivers() const { return drivers_; }
    // The port (doc 79, 8.3; Phase 5; RatwPort.cpp). A port is a market with a post of the Wharf's own words
    // (market.json's `wharf.posts`: its office, its cranes, its harbourmaster), and its posts are those and the sea trade's
    // others there (Society::postRules); each by the market its work room is in, else the nearest by path. Found again
    // with the road markets, so a world with none has no ships, no timetable and no ship talk, and one whose port a host
    // deletes loses them at the next load or tick. Ships are never seen (D8): a ship is a line of its port's timetable
    // (market::Board::ships, committed and saved a week ahead), a notice, a crowd at the Wharf and its goods on the Board.
    struct Port
    {
        std::string market;                         // Its market.
        std::string cell;                           // Where most of its posts work.
        std::set<std::string> cells;                // Every cell a Wharf post works in: a crowd while a ship is unloaded.
        int posts = 0, held = 0;
        // What waits for a ship at this market (7.7, D27): market.json's `wharf.imports` its shops set out and its
        // workshops don't make, and whatever else they set out that nothing in the realm makes (no workshop of any
        // market, no farm), less `wharf.never`. None while the DM's rule stops the ships.
        std::vector<std::string> imports;
    };
    const std::vector<Port>& ports() const { return ports_; }
    const Port* port(const std::string& market) const;
    // The ships a port sees in a calendar week (the rule shipsPerWeek, one more or fewer by the slider and the season,
    // seeded by the week and the port, 1 to 6: never Restday's; 0 while the rule is 0), the ship at its pier now, and its
    // timetable in words (the notice on its board; "" with no ship to tell of).
    int shipsInWeek(const std::string& market, std::int64_t week) const;
    const market::Ship* shipIn(const std::string& market) const;
    std::string shipsNotice(const std::string& market) const;
    // A ship still due kept out by a storm, or brought in now (announced causes: the Dungeon Master's ship.storm; tests;
    // world_check's --ship-day). False if there is none of that id still due.
    bool stormShip(const std::string& id);
    bool dockShip(const std::string& id);
    void shipFacts(const std::string& market, std::map<std::string, std::string>& facts) const;   // (Talk's world.ships.)
    // A ship is in at the port this cell's posts are of, and its hands are at work on it.
    bool wharfCrowd(const std::string& cell) const;
    // Staged events and causes (doc 79, 8.4-8.6; Phase 7; RatwEvents.cpp). Each market sees 1 to 3 events a week (the
    // rule eventRate in percent, seeded by the week and the market) of market.json's `events` list it can show (its
    // shops sell or buy the goods; a city's, a port's, a farm cart's, a festival's), committed and saved on the Market
    // Board a week ahead, so a restart shows the same; each with its notice (posted ahead, or as it begins), a crier's
    // line, a crowd where it says, the talk facts world.event, and its goods pressed toward their targets for its days,
    // inside the clamp, with "event" as their cause. Events never touch money, bands or posts; their Times points (5.3)
    // are small. A world with no port, no wagon and no farm still has them, of the goods its shops deal in.
    // The events a market sees in a calendar week (0 while the rule is 0).
    int eventsInWeek(const std::string& market, std::int64_t week) const;
    // The Dungeon Master's (event.add from the Prosperity tab; tests): an event of market.json's list added at a market, on a day
    // of this calendar week or the next (the weeks committed) and an hour still to come (or now: it begins at the next
    // pass), whatever the seeded scheduler rolled; its needs only
    // as its kind must have them (a ship's: the first of the port's due from that day; a cart's: a staffed farm's cart to
    // it). Its id, or "" and why not. An event due or on cancelled (its notice down, its goods left to ease back).
    std::string addStagedEvent(const std::string& market, const std::string& kind, std::int64_t day, double hour, std::string& problem);
    bool cancelStagedEvent(const std::string& id);
    // The DM's Times nudge for a market (points, ±100, for `days`; 0 lifts it) and harvest override for an area (0 poor,
    // 1 fair, 2 good, for `days`), each with its words: posted on the boards where it bears unless the rule
    // overrideNotices is 0 (8.5). False for a market or area the world hasn't got, or words that aren't plain.
    bool nudgeTimes(const std::string& market, int points, double days, const std::string& cause);
    bool overrideHarvest(const std::string& area, int word, double days, const std::string& cause);
    // The DM's harvest override lifted (Phase 9): the event "harvest over", its notice down. False if none was held.
    bool clearHarvest(const std::string& area);
    // The Prosperity report (doc 79, 12; Phase 9; RatwProsperity.cpp): the slider and its cause, each market's Times, bands,
    // hungry, short, would-be thieves, beggars and dole, nudges and resets, the largest pressures, the areas' harvests and
    // the event kinds in force. Worked out at start, each staged morning and after each DM command (Society::setReport).
    json::Value prosperityReport();
    // The road markets, ports and imports found again at the next roads pass (a host's never-imported goods changed).
    void refreshRoadMarkets() { roadMarketsRules_ = -1; }
    // An event's notice in words, and the facts talk reads (world.event, world.event_words, world.event_when: now, soon,
    // past; world.times and world.times_cause) at a market; and whether an event has a crowd in this cell.
    void eventFacts(const std::string& market, std::map<std::string, std::string>& facts) const;
    bool eventCrowd(const std::string& cell) const;
    const market::StagedEvent* stagedEvent(const std::string& id) const;
    // Contracts a player could take where they stand, taking one, and marking one done (a bounty, by whoever ended
    // the camp; the Dungeon Master, for now). Couriers, escorts and supply runs are finished by doing them.
    std::vector<const Contract*> contractsNear(const std::string& player) const;
    Result takeContract(const std::string& player, const std::string& contractId);
    Result takeOfferedContract(const std::string& player, const std::string& contractId);
    Result completeContract(const std::string& contractId, const std::string& by);
    // The dialogue window's work (doc 83, Phase 2): a letter taken by hand, handed to its recipient within reach (paid
    // as a courier's delivery is); and work given back, free (the user, 2026-11-15): open again for anyone, the taker
    // gone from its wagon's escort.
    Result handOverLetter(const std::string& player, const std::string& contractId);
    Result giveBackContract(const std::string& player, const std::string& contractId);
    // Posts work, the reward set aside from the poster's purse at once (no reward if they can't pay).
    // A poster's contract still open or taken, withdrawn (doc 57: a cancelled project's): the reward left in escrow goes
    // back to the poster. False if there is none.
    bool withdrawContract(const std::string& id);
    // (`from`: an escort's road, the market its wagons set out from, known before its posting is told: the carters'
    // notices are written from it.)
    Contract& postContract(const std::string& kind, const std::string& poster, const std::string& town,
                           const std::string& target, std::int64_t reward, double days, const std::string& detail,
                           const std::string& from = {});
    // Staged (doc 79, 9.3): an NPC-posted courier contract is a faucet, at most the status table's courierADay posted a
    // day across the realm. Today's count, and whether another may be posted (always, with the staged economy off).
    // Every NPC courier posting asks first: the letters (tendRoads) and the storyline parcels.
    std::int64_t npcCouriersToday() const;
    bool npcCourierRoom() const;
    // What someone has heard: a claim about a subject, from a source, this sure (0..1). Rumours spread along bonds
    // each day, losing confidence, and between towns with the caravans.
    void believe(const std::string& holder, const std::string& subject, const std::string& claim,
                 const std::string& source, double confidence, const std::string& incident = {}, const std::string& as = {});
    // The same, as a structured claim (doc 84 §7.7): its kind, the second party it names and the cell it is about given
    // (the first form works them out of the free words and the incident: claimOf).
    void believe(const Belief& b);
    // A belief's kind, object and place, where they are empty: from claims.json's matches for its free words, the incident
    // it is about (a theft's victim) and the cell its words name. Older saves' beliefs are filled so as they load.
    void claimOf(Belief& b) const;
    void fillClaims();                              // claimOf over every belief held (after a load, or the table's).
    // A cell in words a resident would use of where it is ("in the Greenholt, out by Glasswater"; doc 84 §7.7), and the
    // place it is near as a name for a line's "out by #topic.where#" ("Glasswater"). Never an id; "" for no such cell.
    std::string placeWords(const std::string& cellId) const;
    std::string placeNear(const std::string& cellId) const;
    // Every belief of this claim dropped (a deed revoked: doc 56).
    void forgetClaim(const std::string& claim);
    // Doc 86, J8: residents (of one town, or everywhere) grow less sure of one kind of claim about a subject: each holder's
    // belief loses `share` percent of its strength, and one at .05 or below is forgotten. Returns how many were touched.
    int doubt(const std::string& subject, const std::string& kind, const std::string& town, int share);
    const std::vector<Belief>* beliefsOf(const std::string& holder) const;
    // What an NPC has heard about someone, in words for a conversation (empty if nothing).
    std::string rumoursAbout(const std::string& npc, const std::string& subject, const std::string& subjectName) const;
    // Fights (Docs/Design/33-combat.md; RatwBattle.cpp). An attack starts a turn-based fight in an arena cut from the
    // cell, or joins the fight the target is already in. A player attacking a player challenges them instead: the
    // fight starts when they accept.
    Result attack(const std::string& attacker, const std::string& target, const std::string& terms = "");
    // The Dev Console (a player marked Dungeon Master): a fight to try things out where they stand, against one weak
    // bandit set on the far side of the arena with a clear way to them; and their fight ended now, as a draw. A test
    // bandit's camp ("camp_dmtest_") goes when the fight does, with no robbery, bounty or camp cleared.
    Result testFight(const std::string& player);
    // The Dev Console's /fight-test-team-1: the player and two allies (passers-by, made up for it) against three weak
    // bandits. Allies and bandits alike go with the fight when it ends.
    Result testFightTeam(const std::string& player);
    Result endFightInDraw(const std::string& player);
    static bool testCamp(const std::string& camp) { return camp.rfind("camp_dmtest_", 0) == 0; }
    // A challenge between players, on its terms ("blood", "yield" or "death"; "" for yield).
    Result challenge(const std::string& from, const std::string& to, const std::string& terms = "");
    // Training grounds (doc 53, 5; Data/Together/training.json): the Warden Training Grounds and the barracks yards.
    // There a resident trainer (a guard on duty, or one whose post trains) spars with a player who asks (no assault),
    // and a wolf with no partner practises at the post.
    bool trainingGround(const std::string& cellId) const;
    bool trainer(const std::string& id) const;
    Result sparWithTrainer(const std::string& player, const std::string& trainerId);
    // A festival tourney's bout (doc 54, 6): the two step into the ring (`at` and the tile beside it) and spar to a
    // yield. Entering the tourney agreed to it, so a wolf who declines challenges still fights its bouts.
    Result tourneyBout(const std::string& a, const std::string& b, const Spot& at);
    Result practiseAtPost(const std::string& player);
    Result answerChallenge(const std::string& player, bool accept);
    const Challenge* challengeTo(const std::string& player) const;
    const std::vector<Battle>& battles() const { return battles_; }
    const Battle* battle(const std::string& battleId) const;
    // The fight a character is in as a fighter (fighting or Downed in it; not fled), or watching; null if none.
    const Battle* battleOf(const std::string& id) const;
    const Battle* watching(const std::string& id) const;
    bool inBattle(const std::string& id) const { return battleOf(id) != nullptr; }
    // A Chapter's structures (Docs/Design/32, 5.7), set by the game: the tiles they block, and the tiles they shelter.
    std::map<std::string, std::set<std::pair<int, int>>> obstacles, shelters;
    // Who may go through a door into a place (Docs/Design/32, 5.2: a Chapter's rented rooms); unset, anyone may.
    std::function<bool(const std::string& who, const std::string& cell)> mayEnter;
    // Optional per-player door unlock for active personal campaign / bridge / sidequest NPC homes (never unlocks for unrelated players).
    std::function<bool(const std::string& who, const std::string& targetCell)> allowStoryDoor;
    // Optional intercept right before a player crosses a door (e.g., routing healer clinics into party-shared instances).
    std::function<bool(const std::string& actorId, const Door& door)> beforeDoorTransition;
    // A fighter's turn: move to a tile (crawl one, when Downed), and act: "bite", "tend", "struggle", "flee", "wait".
    Result battleMove(const std::string& id, int x, int y);
    Result battleAct(const std::string& id, const std::string& action, const std::string& target = {});
    // Gifts in a fight (Docs/Design/43-gifts.md, RatwMagic.cpp). Using one of one's family's fight abilities on one's
    // turn: `target` a fighter's id, a tile "x,y", a way "x,y" (toward that tile), a fighter and a tile "id@x,y", or
    // painted tiles "x,y;x,y;..."; arming a reaction (Slip, Interpose) or not; letting a channelled one go.
    Result useGift(const std::string& id, const std::string& ability, const std::string& target);
    Result armReaction(const std::string& id, const std::string& ability, bool on);
    Result letGo(const std::string& id);
    // What a fighter's Gift offers it now, for the fight screen: each fight ability, how it is aimed, and whether it can
    // be used now (and why not).
    struct GiftOption
    {
        std::string id, name, kind, target, why;
        int range = 0, tiles = 0, cooldown = 0;
        double mana = 0, perTurn = 0, perTile = 0;
        bool ready = false, on = false;
    };
    std::vector<GiftOption> giftOptions(const std::string& id) const;
    // A Trance (doc 45): a Quickened wolf's, at any time in a fight; its level (foes standing for each of its side's, 2 to
    // 5); a Gift's mana pool (less, Trance-fatigued).
    Result enterTrance(const std::string& id);
    double tranceLevel(const Battle& b, const BattleFighter& f) const;
    double manaPool(const Entity& e) const;
    // A Gift knocking a fighter's bar back: once between its own turns (doc 45). False if it was already shaken.
    bool knockBar(BattleFighter& t, double amount, bool weight = false);
    double tranceGain(const BattleFighter& f, double perLevel) const;   // A Trance's part, by its level and the family.
    // The simulator's: a family's Trance depths (at 2:1 .. 5:1; below 0 for the default between), how much deeper a grown
    // Quickened wolf's runs, and how deep among friends.
    // The road ways a world keeps, by cell, start tile and targets, before it lets them all go and finds them afresh
    // (8192 unless asked): a harness may keep more, its thousand walkers' ways found once (no caller since econ_watch
    // went: doc 79, 17).
    // A way kept is one found from another spot of the same tile, so how many are kept moves a walker a little.
    static void setRoadWaysKept(std::size_t ways) { roadWaysKept_ = std::max<std::size_t>(1, ways); }
    // The unseen walk straight, a leg's time by its line and the detour a walk takes (no road way looked for, nor a road's
    // crossing weighed against the nearest): a harness's long run (world_check --fast), where nobody sees them walk and
    // half its time went in finding their ways. The game walks them by the roads.
    static void setStraightOffstage(bool straight) { straightOffstage_ = straight; }
    static void setTranceDepth(const std::string& family, double at2, double at3, double at4, double at5, double grown, double party);
    // A work ability used out of a fight (Mend, Shortcut, Lighten Load...).
    Result useWorkGift(const std::string& id, const std::string& ability, const std::string& target);
    // The effects on a fighter now, for its card: a short name, what it does, and turns left (-1: the fight).
    struct GiftEffect
    {
        std::string id, name, does;
        int turns = -1;
    };
    std::vector<GiftEffect> giftEffects(const Battle& b, const BattleFighter& f) const;
    // How fast a fighter's bar fills in this fight (DEX, armour, injuries, Gifts), with the fight's haste.
    double meterRate(const Battle& b, const BattleFighter& f, double haste) const;
    // Whether a fighter's side can't be flanked (Heat Sense, Stone Armor, Water Screen, Critical Sight: doc 43).
    bool unflankable(const BattleFighter& f) const;
    // Practice (doc 49): the one way an attribute or skill grows, from a source in Data/Progression/skills.json
    // ("nose.use", "sneak.ambush"...). `partner` is the wolf practised with or against (an ID) and `partnerKind`
    // ("player", "resident", "animal", "fierce", "post") with `partnerValue` its skill if known; `occasion` names one
    // occasion (a fight's ID; empty: what comes within a minute of the last is one); `teacher` a teacher by kind
    // ("mentor", "trainer", "master"). Players only. A growth line goes to the player as a notice.
    using PracticeContext = practice::Context;
    void practise(const std::string& who, const std::string& source, const PracticeContext& context = {});
    // A wolf's value of an attribute or skill, and its cap (nullptr/0 for one it can't have).
    static double* practiceSlot(Entity& e, const practice::Skill& s);
    static double practiceValue(const Entity& e, const practice::Skill& s);
    static double practiceCap(const Entity& e, const practice::Skill& s);
    // A new wolf's build (doc 49, Phase 4): its grades' starting attributes and its specialty's starting skill.
    static void applyBuild(Entity& e, const practice::Build& build);
    // Development and tests: set a skill's value and, if `today` >= 0, what it has gained today.
    Result setPractice(const std::string& who, const std::string& skill, double value, double today = -1);
    // Real seconds, for practice's rolling day and rested time (set by the game; the world's own time without it), and
    // the account a character belongs to (set by the game; "" for none), so one account's wolves never teach each other.
    std::function<double()> realClock;
    // Off, nothing grows: simulations that measure the rules (Tests/level_sim.cpp) keep their wolves as made.
    bool practising = true;
    std::function<std::string(const std::string& id)> accountOf;
    // Whether a player is at the keys now (set by the game): passive practice (an apprentice's hours) needs it.
    std::function<bool(const std::string& id)> playerActive;
    // Whether a fighter could stand on an arena tile now: open ground no one stands on or walks to (but `except`).
    bool arenaOpen(const Battle& b, int x, int y, const std::string& except = {}) const;
    // The tiles a fighter may move to now (none when it isn't their turn, or they have moved).
    std::vector<std::pair<int, int>> battleReach(const std::string& id) const;
    // Planning ahead while one's bar fills (doc 37): the tiles one's next turn could reach from here; a tile to go to
    // and an action to take ("bite", "sword", "flame" (target "x,y"), "tend", "roll", "rest", "hold", "stow", "pickup",
    // "flee"), each played as the turn begins; and taking back the move ("move"), the action ("act") or both ("").
    std::vector<std::pair<int, int>> planReach(const std::string& id) const;
    Result planMove(const std::string& id, int x, int y);
    Result planAct(const std::string& id, const std::string& action, const std::string& target);
    Result unplan(const std::string& id, const std::string& part);
    // Sneaking (doc 40): how much one fighter notices another now (0..1: sight in its field of view, cover, a stalker's
    // crouch, the noise of a move, scent down the wind, skill); what an observer has noticed of a target (0 unaware,
    // battle::AwareSuspicious, battle::AwareAlert); whether a blow from `f` takes `t` unawares (an ambush); stalking.
    double arenaNotice(const Battle& b, const BattleFighter& observer, const BattleFighter& target, bool moving) const;
    battle::Senses arenaSenses(const Battle& b, const BattleFighter& observer, const BattleFighter& target, bool moving) const;
    // Out of a fight (doc 40, §2): a resident's awareness of a player near them (kept for near pairs, checked a few times
    // a second); a fresh check of it now (for a theft or a crime's witnesses); a voice heard giving a sneak away.
    double residentAwareness(const std::string& resident, const std::string& player) const;
    double senseInWorld(const std::string& resident, const std::string& player);
    void heardVoice(const std::string& listener, const std::string& speaker);
    // The same by sense, from any two places: for the arena and the open world alike.
    battle::Senses noticeSenses(const Entity& observer, Vec2 at, double facing, const Entity& target, Vec2 targetAt, bool stalking, bool moving,
                                int pace, const std::string& cellId, bool smoked = false) const;
    double awareness(const Battle& b, const std::string& observer, const std::string& target) const;
    bool ambushing(const Battle& b, const BattleFighter& f, const BattleFighter& t) const;
    Result battleStalk(const std::string& id, bool on);
    // Doc 40's fight start: the positioning phase (a wolf placing itself on its side's half, and ready), whether a tile
    // may be placed on by a fighter, and the open ground's connected parts.
    Result placeFighter(const std::string& id, int x, int y);
    Result readyToFight(const std::string& id, bool ready);
    bool placeable(const Battle& b, const BattleFighter& f, int x, int y) const;
    int halfOf(const Battle& b, int x, int y) const;
    bool reachesFoe(const Battle& b, const BattleFighter& f) const;    // On the same open ground as a foe still standing.
    // Auto-decline fights with players: on, no player may challenge this one (fights with residents, bandits, game go on).
    Result setNoPvp(const std::string& id, bool on);
    // How fast the fight's bars fill now: battle::Haste with no player taking a turn and no fire gathering, else 1.
    double meterHaste(const Battle& b) const;
    // Optional roleplay pace in a fight (toggleable anytime; never forced) and free IC speech breather mid-turn.
    Result battleRpPace(const std::string& id);
    void battleSpoke(const std::string& id);
    // The chance a blow from `f` lands on `t` from where they stand now (hit or graze): dexterity, fighting skill and
    // the side or back it comes from (doc 33). The same number the blow is rolled against, for the page's preview.
    double strikeChance(const BattleFighter& f, const BattleFighter& t) const;
    // A fighter hurt (by a blow, fire or burning): down, yielding or bloodied as the fight's terms say (doc 37).
    void hurtFighter(Battle& b, BattleFighter& t, double damage, double downedBase, const std::string& by, bool interrupt);
    // Coming into a fight from the edge of its square: as a fighter on a side, or to watch it.
    Result joinBattle(const std::string& id, const std::string& battleId, int side);
    Result observeBattle(const std::string& id, const std::string& battleId);
    Result leaveObserving(const std::string& id);
    // Out of a fight: struggling up from Downed (the once-a-day self-recovery), and tending someone Downed.
    Result struggleUp(const std::string& id);
    Result tendWounds(const std::string& id, const std::string& target);
    bool downed(const std::string& id) const;
    bool recoveryAvailable(const Entity& e) const;
    battle::Temperament temperamentOf(const Entity& e) const;
    // Turning to face another way, on one's own turn: free (eighths of a turn from east).
    Result battleFace(const std::string& id, int dir);
    // A truce offered, and agreed to (or refused): every fighter still standing must agree.
    Result offerTruce(const std::string& id);
    // Yielding (doc 37): offered at any time; a player on the other side accepts or refuses (an NPC side accepts).
    Result offerYield(const std::string& id);
    Result answerYield(const std::string& id, bool accept);
    Result answerTruce(const std::string& id, bool agree);
    // The mouth slot: holding a sword (one has one), putting it away; taking something lying on the ground.
    Result holdItem(const std::string& id, const std::string& item);
    Result stowItem(const std::string& id);
    Result takeItem(const std::string& id, const std::string& groundId);
    // Something left on the ground for whoever finds it (doc 85, Phase 9: a story's item.place): made into the ground's
    // account and laid at the tile, to be picked up as a fight's ground is.
    Result placeOnGround(const std::string& cellId, int x, int y, const std::string& item);
    // Doc 86, J9: a story's own items taken back as its run ends: out of every purse (wolves', residents', tills, stalls,
    // letters on the road) and off the ground. How many came out of each account (the ground's under GroundAccount).
    std::map<std::string, int> takeBackItems(const std::set<std::string>& items);
    // Wearing (doc 35, Phase 4): putting on a wearable one owns, at a wear slot or (jewellery) a fur spot (`where`
    // empty: the first free place it fits), and taking it off again (`item` picks a piece at a fur spot). Not in a
    // fight. How many of an item one wears (or holds), and letting go of what the purse no longer has.
    Result wear(const std::string& id, const std::string& item, const std::string& where);
    Result takeOff(const std::string& id, const std::string& where, const std::string& item);
    static int wornCount(const Entity& e, const std::string& item);
    // Carrying (doc 35, 1.2): everything in the purse weighs, worn or not. Comfortable up to 12 + STR/4 lb; up to twice
    // that is heavy (the top pace falls a notch a quarter over, and running tires more); beyond, overloaded: a walk,
    // and no starting or joining a fight.
    struct Load
    {
        double carried = 0, comfortable = 0;
        std::string state = "comfortable";            // "comfortable", "heavy" or "overloaded".
        int pace = 10;                                // The fastest pace it allows.
        double drain = 1.0;                           // Running's stamina cost, times this.
    };
    Load loadOf(const Entity& e) const;
    void refreshLoad(Entity& e) const;
    // Why a player may not start or join a fight for what they carry ("" if they may).
    std::string tooLoadedToFight(const std::string& id) const;
    // Injuries that outlast a fight (doc 38, phases 3 and 4; RatwInjury.cpp). From a blow that lands, from going down, and
    // at a fight's end; fighting on hurt sets healing back; rest heals. Players only.
    void injureOnBlow(Battle& b, BattleFighter& t, double damage, double downedBase, const std::string& by);
    void injureOnDown(Battle& b, BattleFighter& f, double overkill, double downedBase, const std::string& by);
    void injureAtEnd(Battle& b);
    void strainOnEntering(const std::string& id);
    void healInjuries(Entity& e, double restHours);
    // A Dungeon Master's correction or storyline (doc 38, phase 5): add an injury of a kind (acute at a severity), or
    // take one away by its id.
    Result addInjury(const std::string& id, const std::string& type, int severity, const std::string& side, const std::string& from);
    Result removeInjury(const std::string& id, const std::string& injuryId);
    // What others see one wearing, in a sentence or two ("" for nothing).
    static std::string wornWords(const Entity& e);
    void fitWorn(const std::string& id);
    // What a resident must keep through the staged economy's nightly trim (Society::StreetHooks::kept, doc 79, Phase 11's
    // repair): what it wears and wields, and the goods an open theft or a warrant of its may have it give back.
    void keptGoods(const std::string& id, std::map<std::string, int>& keep) const;
    const std::vector<GroundItem>& groundItems() const { return ground_; }
    // A Gift, given (the Dungeon Master or a developer: who has one is the setting's to decide).
    Result giveGift(const std::string& id, const std::string& gift, bool quickened);
    // A player gone from the world while fighting: the body stays, away, until the fight ends or a minute passes.
    void linger(const std::string& id);
    // ...and back again in time: their turns are theirs once more, not skipped as away.
    void stopLingering(const std::string& id);
    // Crime and law (RatwCrime.h, Phase 7). A theft from or an assault on a resident is an incident, known only to
    // those who perceived it; they tell the watch, which wants the offender once what it has heard is enough.
    // Players can't steal from or attack each other.
    Result steal(const std::string& thief, const std::string& victim);
    Result report(const std::string& player, const std::string& guard);   // What they saw, told to the watch.
    Result payFine(const std::string& person, const std::string& guard);  // What the watch asks, to a guard.
    const CrimeState& crime() const { return crime_; }
    CrimeState& crime() { return crime_; }                  // For operators and tests.
    // How the day's planned thieves went, counted from the start (world_check --stage; doc 79, Phase 11's repair: no till
    // theft in a month's soak): each thief once a day for each of these, at or after its hour: considered; hunger 55 or
    // more; hungry by the rule (that, and less than a day's food in hand); hungry while the shops were shut (before
    // ShopOpen, from ShopShut); hungry in the shops' hours with no food shop being kept in its market; gone for a food
    // shop's keeper; gone for a pocket. Reading only.
    struct ThiefTally
    {
        long considered = 0, hungerHigh = 0, hungry = 0, hungryShut = 0, hungryNoShop = 0, foodMarks = 0, pocketMarks = 0;
    };
    const ThiefTally& thiefTally() const { return thiefTally_; }
    const Warrant* warrantFor(const std::string& person) const;
    // A warrant made by a story, and one lifted (doc 85, Phase 9: warrant.issue, warrant.clear): a town's watch wants the
    // person for `words` with a fine, as for a crime (its guards stop them); or no longer, what was owed forgiven.
    Result storyWarrant(const std::string& person, const std::string& town, std::int64_t fine, const std::string& words);
    Result liftWarrant(const std::string& person, const std::string& town);
    const Custody* custodyOf(const std::string& person) const;
    std::int64_t owedBy(const Warrant& w) const;             // Restitution and the fine, in pennies.
    bool guardOnDuty(const std::string& id) const;
    std::string lawTown(const std::string& cellId) const;   // Whose Watch keeps the law here ("" for nobody's).
    // The House whose district a cell is in, by the House's name ("Greatly"; "" for none): the first claim by a faction
    // named "House <name>" on the cell, else on the cells its doors lead out to (a flat to its shop, a shop to its
    // street), the nearest first, never past the first outdoor cell (the Crown's charters: Docs/Design/75, 4.2).
    std::string districtHouse(const std::string& cellId) const;
    std::string districtWalk(const std::string& cellId) const;   // (Its walk through the doors, uncached.)
    // Schedules (Phase 9). A cell's community is its town (a region, where there are no town records); "" for none.
    std::string communityOf(const std::string& cellId) const { return lawTown(cellId); }
    DayPlan dayPlan(const std::string& community);          // Today's, as residents live it.
    std::string dayLabel(const std::string& cellId);        // "Marketday", "Restday", "Stoneday · Harvest Home"...
    std::string festivalName(const std::string& community, int season) const;
    // A festival for a community, today (from noon) or some days ahead; `name` "" for the season's own.
    Result callFestival(const std::string& community, const std::string& name, int inDays = 0);
    const std::vector<CalledFestival>& calledFestivals() const { return festivals_; }
    // The ambient director (Phase 10). The exchanges worth voicing now where these players can hear, best first (one
    // a cell), leaving out anyone in `busy` (talking with a player, say) and whoever talked lately.
    std::vector<AmbientPick> ambientPicks(const std::vector<std::string>& listeners, const std::set<std::string>& busy = {});
    // An exchange was voiced: it counts against both and the place for a while, and does what talk does.
    void ambientSpoken(const AmbientPick& pick);
    // The same in two halves, for talk spoken a beat at a time (doc 84 §8.2, Phase 4): ambientBegun counts it against both
    // and the place from now; ambientEnded, as it ends, makes everyone in it a little more familiar (a quarrel's grudge
    // aired sours them, as ever) and records it. What each line does (a claim passed on, its moves' effects on regard)
    // is the game's, as each is said.
    void ambientBegun(const AmbientPick& pick);
    void ambientEnded(const AmbientPick& pick, const std::vector<std::string>& people);
    // One who said they're leaving (a goodbye tagged {leave=yes}) talks no more here for `seconds`: Slice 2's review.
    void ambientLeave(const std::string& id, double seconds);
    // A claim told in talk (doc 84 §8.6): believed as `believe` does, except that from a second, independent source
    // (not the one they had it from, nor one who had it from them: `via` is where the teller had it) it is corroborated:
    // confidence c becomes c + (1 - c) * 0.4, once a source.
    void told(const Belief& b, const std::string& via);
    // A claim denied to its holder by the one it is about, or their kin (§8.6): their confidence times `factor` (0..1).
    void doubted(const std::string& holder, const std::string& subject, const std::string& claim, double factor);
    // The holder's belief of this claim about this subject, if any (the same words, or the same incident, or the same
    // kind about the same second party).
    const Belief* holding(const std::string& holder, const std::string& subject, const std::string& claim,
                          const std::string& incident = {}, const std::string& kind = {}, const std::string& object = {}) const;
    std::string describeRegard(const std::string& holder, const std::string& other) const;
    // The talk ledger (doc 84 §8.7, Phase 5): what residents talked of, with whom, how it went; saved in the checkpoint,
    // pruned each game day. Off (`enabled` false: nothing written) for fast economy sims (--no-talk-ledger).
    TalkLedger& talkLedger() { return talkLedger_; }
    // A resident's own news lately (doc 84 §8.8, Phase 6: a wedding or a loss of their own sets their mood), or null.
    const std::vector<AmbientNews>* ownNews(const std::string& id) const
    {
        const auto found = news_.find(id);
        return found == news_.end() ? nullptr : &found->second;
    }
    const TalkLedger& talkLedger() const { return talkLedger_; }
    std::vector<std::string> guardsOf(const std::string& town) const;
    // Paying off the bandits who have stopped this player (whichever of them `bandit` is).
    Result payBandits(const std::string& player, const std::string& bandit);
    bool hostile(const std::string& id) const;               // A bandit, still standing.
    // Bandits called up near someone (the Dungeon Master: doc 33): a small camp of `count` (1..6) five to ten tiles away,
    // on open ground away from doors; they come out at once, as any camp does when someone is near.
    Result callBandits(const std::string& near, int count, const std::string& name = {});
    // Doc 86, L2: `name` (a story camp's, 3 to 30 of a-z, 0-9 and _) makes the camp camp_story_<name>, joined by a second
    // spawn while it stands and made again once cleared.
    Result storyBandits(const std::string& cellId, int x1, int y1, int x2, int y2, int count, const std::string& name = {});
    Result namedStoryCamp(const std::string& name, const std::string& cellId, Vec2 at, int count, const std::string& near);
    // Doc 86, C10: a story's foes (RatwStoryFoes.cpp). A foe is a story camp (foe_<run8>_<foe>) with a named leader
    // (road:<camp>:0, or a resident made a foe for a while: foe.outlaw) and up to 8 followers (road:<camp>:1..): set on
    // without a crime, the Watch on duty on the wolves' side, the band breaking when the leader falls. Never counted with
    // the world's camps and never saved: the story keeps what makes it again after a restart (the game's held.foes).
    struct StoryFoeSpec
    {
        std::string camp, foe, run, name, description, cell, tier = "tough", stance = "waits";
        std::string npc;                                     // foe.outlaw: the resident (the leader), else empty.
        Appearance look;
        bool hasLook = false, lethal = false;
        double x = -1, y = -1, until = 0;                    // (until: world seconds.)
        int band = 0;
    };
    struct StoryFoe
    {
        StoryFoeSpec spec;
        bool beaten = false, fled = false;
        bool holding = false;                                // foe.outlaw: the resident held where they were made one.
        int pace = 0;                                        // (Their pace before, given back when the foe ends.)
        double beatenAt = -1;
        std::set<std::string> fought;                        // Wolves who fought it, in any of its fights.
    };
    Result addStoryFoe(const StoryFoeSpec& spec);
    Result outlawResident(const StoryFoeSpec& spec);
    // The foe goes, with its band: why "" (sent away, the story's end: no event), "time" or "fled" ('foe fled'). Not while
    // one of them is in a fight (false then, and when there is no such foe).
    bool endStoryFoe(const std::string& camp, const std::string& why, bool evenInAFight = false);
    const StoryFoe* storyFoe(const std::string& camp) const;
    const std::map<std::string, StoryFoe>& storyFoes() const { return storyFoes_; }
    bool storyFoeEnded(const std::string& camp) const { return foesEnded_.count(camp) > 0; }
    // How it ended in this run of the world: "beaten", "fled", "time" or "" (sent away); empty too if it never did.
    std::string storyFoeEndedHow(const std::string& camp) const
    {
        const auto found = foesEnded_.find(camp);
        return found == foesEnded_.end() ? std::string() : found->second;
    }
    static bool storyFoeCamp(const std::string& camp) { return camp.rfind("foe_", 0) == 0; }
    const StoryFoe* storyFoeOf(const std::string& id) const;   // The foe `id` leads or follows (an outlaw resident too).
    bool foeLeader(const std::string& id) const;
    bool foeInFight(const std::string& camp) const;            // One of its band (or its leader) in a fight now.
    // Ground a foe (or anyone) can stand on, off any doorway (for tests and foe_sim to place them).
    bool openGround(const std::string& cellId, Vec2 p) const { return standable(cellId, p) && !nearPortal(cellId, p, 1); }
    std::int64_t banditDemand(const std::string& player) const; // What bandits are asking of them now (0: nothing).
    // Things that happened to a player that no action of theirs answered (a bandit's blow, say), since the last
    // call: (player, words), oldest first. The host shows them to the player. `moved`: whether any of them speaks of coins
    // or goods the tick moved in accounts or on the roads (an escort's pay, a courier's, a bounty, a purse robbed), which
    // the host journals before telling (the repair after doc 79's Phases 4 and 5 merged, its check). `crime`: whether any
    // speaks of an incident, warrant or custody the tick made or settled (a crime seen, a player carried to the gaol), which
    // the host journals with them (doc 79, Phase 6 merged, checked): a crash never takes back a theft the player was told
    // they saw, nor the gaol they were told they are held in.
    std::vector<std::pair<std::string, std::string>> takeNotices(bool* moved = nullptr, bool* crime = nullptr);
    // A notice for a player as a tick gives one (`moved` and `crime` as above): the world's own, and tests'.
    void noticeFor(const std::string& player, std::string words, bool moved = false, bool crime = false)
    {
        notice(player, std::move(words), moved, crime);
    }
    std::vector<WorldEvent> takeEvents();
    std::vector<WorldEvent> takeMissionEvents();
    bool hasEvents() const { return !events_.empty(); }
    std::size_t droppedEvents() const { return droppedEvents_; }
    // Each home's stores (doc 36) placed so far: home cell -> kind -> where it stands.
    const std::map<std::string, std::map<std::string, Spot>>& homeStoreSpots() const { return homeStoreSpots_; }
    const std::map<std::string, Spot>& beds() const { return beds_; }
    // Route searches answered from the path cache, and searched (see findPath).
    std::pair<std::size_t, std::size_t> pathCacheStats() const { return {pathHits_, pathMisses_}; }
    // Residents' route searches on a thread of their own (doc 31, Phase 5): a resident whose route isn't in the path
    // cache waits a tick or two while it is searched, rather than the whole tick waiting on a long search. Off, the
    // search runs at once on the caller (tests, tools). A copy of the world starts with it off.
    void setRoutesOffThread(bool on);
    // Work done by counts alone, never by the clock (for long headless runs): each half-hour's schedules finish in the
    // step that begins them, and route planning stops at its count of searches and nodes, not at RouteBudgetMs. The same
    // world then runs the same way on any machine, however loaded. Off (the server), slow work spreads over steps.
    void setDeterministic(bool on) { deterministic_ = on; }
    // The cells a traveller passes through from one to another (the first and the last among them), by the way routes
    // go (firstSteps: along the roads where there are any); empty with no way.
    std::vector<std::string> routeBetween(const std::string& from, const std::string& to) const;
    bool deterministic() const { return deterministic_; }
    // Brings these players' views up to date together, so observe() and snapshot() (which may run on several
    // threads) find them ready. Changes nothing they would have seen; call it from the thread that owns the world,
    // between ticks. (A view was thousands of sight rays, cast on helper threads; since doc 80 it is the screen's
    // rectangle, marked in place.)
    void prepareViews(const std::vector<std::string>& observerIds) const;
    // Where tick() spends its time, in milliseconds, since the profile was last reset: the total and the worst single
    // tick for each part. For benchmarks and server logs; it changes nothing the simulation does.
    struct TickProfile
    {
        struct Part
        {
            double total = 0, worst = 0;
        };
        Part streaming, schedules, movement, separation, views;
        double last[5] = {};                            // The last tick's: streaming, schedules, movement, separation, views.
        // The schedules by stage (ms in all): society, bonds, roads, crime, errands, streaming's wants, route planning.
        double stages[7] = {};
        std::size_t ticks = 0, routeSearches = 0;
        std::size_t routeNodes = 0, largestRoute = 0;   // Nodes the route searches expanded, and the most in one.
        double slowestRoute = 0;                        // The longest one route search took (ms), and where.
        std::string slowestRouteCell;
        std::size_t slowestRouteNodes = 0, slowestRouteWaypoints = 0;
    };
    const TickProfile& tickProfile() const { return profile_; }
    // Whether tick() keeps the profile's clocks (on: the server and checks; off: a long run that wants every step,
    // world_check's --no-profile, doc 69). Off, the profile's times stay 0; nothing the world does changes, as long as
    // it runs deterministic (the schedules' budgets are then by count, never by the clock).
    void setProfiling(bool on) { profiling_ = on; }
    bool profiling() const { return profiling_; }
    void resetTickProfile() { profile_ = {}; }
    Result move(const std::string& id, double dx, double dy);
    // Free movement (doc 31, Phase 3). Whether a client walks this wolf itself; and a pose it sends, checked from where
    // the wolf stands: no farther than its speed allows (with a margin, from a budget refilled at that speed, so a
    // burst of poses gains nothing), only where it may stand, and never through a wall or a closed door. `ix, iy` is
    // the way it is heading, so pushing into a door or a cell's edge still takes it through (only the server crosses).
    void setClientWalks(const std::string& id, bool on);
    struct PoseCheck
    {
        bool accepted = false, crossed = false;
        std::string reason;                       // Why it was refused.
    };
    PoseCheck placeByClient(const std::string& id, std::uint32_t seq, double x, double y, double facing, double ix, double iy);
    static constexpr double PoseMargin = 1.15, PoseSlack = .1;
    // The moments around a fight, when the server walks a player itself (held movement): pursued by a guard, in a
    // scuffle lately, an offence lately.
    bool pursued(const std::string& id) const;
    bool foughtWithin(const std::string& id, double seconds) const;
    bool offendedWithin(const std::string& id, double seconds) const;
    Result moveTo(const std::string& id, double x, double y);
    Result face(const std::string& id, double x, double y);
    Result setPosture(const std::string& id, const std::string& posture);
    Result stop(const std::string& id);
    void holdForScene(const std::string& id);
    // Doc 86, C11: the residents a story spares from old age (the Game keeps who spares whom; the world only skips them).
    void setStorySpared(std::set<std::string> ids) { storySpared_ = std::move(ids); }
    // Doc 86, T6: the prefixes of the realm keys live stories have residents remember (nh): the `story` topic, one each.
    void setStoryTopics(std::set<std::string> prefixes) { storyTopics_ = std::move(prefixes); }
    const std::set<std::string>& storyTopics() const { return storyTopics_; }
    bool storySpared(const std::string& id) const { return storySpared_.count(id) > 0; }
    // Kills (true) or brings back (false) a character or NPC: stops them and lays them down, or stands them up.
    Result setDead(const std::string& id, bool dead);
    // Live changes (Dungeon Master): makes NPC `id` exactly as `candidate` (a fully validated world loaded from the
    // same build and the current live rows) has them: adds, updates or removes their body and their place in society.
    Result adoptResident(const World& candidate, const std::string& id);
    // Takes patrol routes and wander areas from `candidate`, re-planning every resident.
    void adoptLayers(const World& candidate);
    // Takes the factions and every place's faction claims from `candidate`.
    void adoptFactions(const World& candidate);
    Result setPace(const std::string& id, int pace);
    Result travelTo(const std::string& id, const std::string& destination);
    // To a spot on the minimap or the World Map, in world tiles (the user, 2026-11-20: "the characters should travel all
    // the way there ... follow roads as closely as possible"): across as many cells as it takes, by the roads where they
    // go, on the realm's ground whether visited or not. Planned coarse first (travelGrid: the realm in blocks, a road
    // block cheaper than open country), each cell's leg on its own tiles on arrival (RatwMapTravel.cpp).
    Result travelToPoint(const std::string& id, double worldX, double worldY);
    Result cancelTravel(const std::string& id);
    TravelState travelState(const std::string& id) const;
    std::vector<MapCell> travelMap(const std::string& id) const;
    Result interact(const std::string& id, const std::string& target, const std::string& verb);
    std::vector<std::string> actions(const std::string& id, const std::string& target) const;
    // `withTiles` false: the cell's header only, with `source` and `memory` to read its tiles from (copying a city
    // cell's 65,000 tiles for every view was a large part of a snapshot's cost).
    // `observeFirst` false: the observer's memory was brought up to date already (observe), as views built in parallel
    // need (doc 31, Phase 4: a snapshot then only reads the world).
    Snapshot snapshot(const std::string& observerId, bool withTiles = true, bool observeFirst = true);
    SensoryResult perceive(const std::string& observerId, const std::string& sourceId,
                           Voice voice = Voice::Speak) const;
    bool lineOfSight(const std::string& cellId, Vec2 from, Vec2 to) const;
    // How clear that line is (RatwSight.h, clearance: 0 hidden, 1 open; trunks and low cover between thin it).
    double sightClearance(const std::string& cellId, Vec2 from, Vec2 to) const;
    double hearingClarity(const std::string& observerId, const std::string& sourceId, Voice voice = Voice::Speak) const;
    // How keen a wolf's hearing is (1 a healthy adult's): its hearing, age, ears, skill and injuries (the factor
    // hearingClarity scales its range by; doc 51's howl uses it too).
    double hearingSensitivity(const Entity& e) const;
    double visionClarity(const std::string& observerId, const std::string& sourceId) const;
    // The same with the observer's sight range already known (sightRange): for a view or a motion frame, which ask it
    // of every wolf in the cell (doc 31, Phase 4: the range was worked out three times a wolf).
    double visionClarity(const Entity& observer, const Entity& source, double range) const;
    double sightRange(const Entity& observer) const;
    // What a player is shown (Docs/Design/80-the-whole-screen.md). Its screen: the rectangle of tiles round its wolf
    // (RatwScreen.h), stopping at the edge of the ground there is to show (the cell, and the band round it near an
    // edge outdoors), as the page's map does.
    screen::Rect screenOf(const Entity& observer) const;
    // Whether a wolf is hiding (doc 40): crouched, or in a fight stalking or not yet noticed by the other side. Only
    // these are kept from a player's screen until it makes them out.
    bool sneaking(const Entity& e) const;
    // Whether `source` is sent to the player `observer`: itself; anyone on its screen who isn't hiding; one who is,
    // only once seen as ever (visionClarity > 0: its sight range in this light and weather, a clear line, and within
    // the crouch's detection range by the sneak's skill). Never game outside its hunt (doc 41).
    bool shown(const Entity& observer, const Entity& source, double range, const screen::Rect& screen) const;
    bool shown(const std::string& observerId, const std::string& sourceId) const;
    // The wolves on a player's screen in the cells beside its own (doc 80 across a seam): wherever the band round its
    // cell carries a cell beside it, everyone there on the screen, each with where it stands in the observer's cell's
    // tiles (so crossing the seam changes no one shown). Not one hiding (doc 40: its detection never reaches across
    // a seam, so it is never shown there), nor game outside its hunt. Nothing far from every edge, or indoors.
    struct ShownBeside
    {
        const Entity* entity = nullptr;
        Vec2 position;                              // In the observer's cell's tiles.
    };
    std::vector<ShownBeside> shownBeside(const Entity& observer, const screen::Rect& screen) const;
    // Whether `sourceId` is on `observerId`'s screen in a cell beside its own (shownBeside): to be looked at only.
    bool shownAcross(const std::string& observerId, const std::string& sourceId) const;
    // Whether a point of the observer's cell is on its screen.
    bool onScreen(const Entity& observer, Vec2 point) const;
    // Movement sounds only: this never reduces deliberate spoken voice volume.
    double movementAudibility(const std::string& observerId, const std::string& sourceId) const;
    double scentClarity(const std::string& observerId, const std::string& sourceId) const;
    std::vector<ScentCue> scentCues(const std::string& observerId) const;
    Wind windAt(const std::string& cellId) const;
    Environment environmentAt(const std::string& cellId) const;
    // At a point in the cell: the weather there, as strong as it is there (doc 29, phase 7).
    Environment environmentAt(const std::string& cellId, Vec2 at) const;
    double movementAt(const std::string& cellId, Vec2 at) const;    // environmentAt(cellId, at).movement, alone.
    WeatherSample weatherAt(const std::string& cellId, Vec2 at) const;
    // How warm the land is at a point of the world (world tiles): its cell's climate's warmth, blended across the cells'
    // edges (0 a temperate country's, below it colder). With the season's (seasonalWarmth, below 0 in winter), the
    // world's own rain falls as snow where the sum is below 0.
    double warmthAt(double x, double y) const;
    // How much of the country about a point is arid (0 to 1), blended across the cells' edges as the warmth is: rain,
    // snow and storms the wind brings from elsewhere fade out over it (doc 70: the rain stops at the desert's edge).
    double drynessAt(double x, double y) const;
    double seasonalWarmth() const;
    // The sky at a place, for what's done under it (its own weather there, as weatherAt): -1 indoors, 0 fair, 1 wet
    // (rain), 2 harsh (snow, storm, sandstorm).
    int skyAt(const std::string& cellId, Vec2 at) const;
    // A sample of the field over a cell for the client: one each `step` tiles, row by row.
    std::vector<WeatherSample> weatherGrid(const std::string& cellId, int step, int& cols, int& rows) const;
    const std::vector<WeatherSystem>& weatherSystems() const { return systems_; }
    // Calls up a weather system: its kind, its middle (world tiles), reach, heading (radians, east 0) and hours.
    // `grown`: already at full strength (a developer's front, to see at once), rather than gathering over its first hours.
    Result spawnFront(Weather kind, double x, double y, double radius, double heading, double hours, bool grown = false);
    Result setTimeOfDay(double hour); // Finite [0,24); simulation clock only.
    Result setLighting(const std::string& cellId, double artificial, double daylightAccess, const std::string& tone);
    Result setWind(const std::string& cellId, double direction, double strength, bool variable = false);
    void setWeather(const std::string& cellId, Weather weather);
    void observe(const std::string& observerId);
    const std::map<std::string, CellMemory>& memories(const std::string& observerId) const;
    PersistedWorld save() const;
    Result restore(const PersistedWorld& state);
    // Optional authored map file, format documented in Data/Cells/README.md.
    Result loadCellFile(const std::string& path);
    // The same from text already in memory; `label` names it in messages.
    Result loadCellText(const std::string& text, const std::string& label);
    // Startup-only, atomic replacement from an exported Atlas manifest.
    Result loadWorldFile(const std::string& path);
    // The same from a build held in memory (e.g. read from the world database):
    // "world.ratw" plus the cell files it names, by relative path.
    Result loadWorldFiles(const std::map<std::string, std::string>& files, const std::string& label);
    // The economy's records alone, read from manifest text as loadWorld reads them (leniently, with its warnings), every
    // other record passed over: what economy.sync needs, without reading the world again (doc 79, Phase 9's second
    // repair: a full read stopped the game for seconds on each lever). Into `into.economy` and `into.warnings`.
    static void readEconomyRecords(const std::string& manifest, AuthoredRoster& into);
    // --- Streamed worlds ---------------------------------------------------------------------------------
    // A world too large to hold at once keeps every cell's header (name, size, position, weather...) but a
    // cell's tiles and seams only while someone is in it or next to it. The source gives them by cell ID.
    struct CellSource
    {
        // The cell file up to "grid:", which then says "size: W H"; returns a problem, or "".
        std::function<std::string(const std::string& id, std::string& header)> header;
        // The whole cell file, and its seams as manifest "door" records; returns a problem, or "".
        std::function<std::string(const std::string& id, std::string& cell, std::string& seams)> load;
    };
    // Set before loading a world whose manifest names cells with "area" records (RATW_WORLD 3).
    void setCellSource(CellSource source)
    {
        source_ = std::move(source);
        parsed_ = {};
    }
    bool streamed() const { return static_cast<bool>(source_.load); }
    // Brings a streamed cell's tiles and seams into memory (a no-op for a loaded cell).
    Result ensureLoaded(const std::string& cellId);
    // Loads every cell a character is in or next to; unloads the rest once unneeded for `idle` game seconds.
    void stream(double idle = 120.0);
    // The surroundings (the places near those onstage, not stood in, seen into or a few steps over an edge) loaded ahead
    // of need in a tick at most, places and tiles (one place at least); the rest the next ticks; and how near an edge
    // someone onstage stands for the cell over it to load at once (doc 79, Phase 11).
    static constexpr std::size_t StreamLoadsATick = 8, StreamTilesATick = 256 * 256;
    static constexpr double SeamNear = 16;
    // A place stream() couldn't load is tried again after this many game seconds, the wait doubling to the most.
    static constexpr double StreamRetryFirst = 10, StreamRetryMost = 640;
    std::size_t loadedCells() const;
    const std::string& herbPatchCell() const { return herbCell_; }
    Vec2 herbPatchPosition() const { return herbPatch_; }
    const std::vector<Landmark>& landmarks() const { return landmarks_; }
    const Landmark* landmark(const std::string& id) const;
    std::vector<const Landmark*> landmarksInCell(const std::string& cellId) const;
    void addLandmark(Landmark landmark);
    bool removeLandmark(const std::string& id);
    WorldContainer& addContainer(WorldContainer container);
    const WorldContainer* container(const std::string& id) const;
    std::vector<const WorldContainer*> containersIn(const std::string& cellId) const;
    Result takeFromContainer(const std::string& entityId, const std::string& containerId,
                             const std::string& itemId, bool takeAll = false);
    void pruneExpiredLandmarks();
    int countAuthorLandmarks(const std::string& authorId) const;
    std::string oldestAuthorLandmark(const std::string& authorId) const;
    std::vector<LandmarkScentHit> landmarkScentHits(const std::string& observerId) const;
    // Rough approximate locations of unseen/sneaking wolves when observer pauses to scent or uses /smell.
    std::vector<ScentInterestPoint> scentInterestWolves(const std::string& observerId, bool activeSweep) const;
    // Delayed scent trail breadcrumbs left behind where nearby wolves WERE (2.4..22s ago, never live coords).
    std::vector<ScentInterestPoint> wolfTrailPoints(const std::string& observerId, bool activeSweep) const;
    // Audible movement/voice/fight sound pulses within hearing range for Listen mode's propagating soundwaves.
    std::vector<SoundPulse> audibleSounds(const std::string& observerId) const;
    // Private instanced tutorial cell & NPC helpers + directional NPC vision cone checks.
    bool createInstanceCell(const std::string& cellId, const std::string& name, const std::vector<std::string>& rows,
                            bool outdoors = true, Weather weather = Weather::Rain, double windDir = 0.25, double windStrength = 0.65,
                            const std::string& description = {});
    bool cloneInstanceRegion(const std::string& sourceCellId, const std::string& cellId, const std::string& name,
                             const std::string& description, int x0, int y0, int width, int height,
                             Weather weather = Weather::Rain, double windDir = 0.25, double windStrength = 0.65);
    bool cloneIndoorInstance(const std::string& sourceCellId, const std::string& cellId);
    void removeInstanceCell(const std::string& cellId);
    bool setInstanceTile(const std::string& cellId, int x, int y, char glyph);
    Entity& addInstanceNpc(const std::string& id, const std::string& name, const std::string& cellId, Vec2 pos, double facing,
                           const Appearance& look);
    void removeInstanceNpc(const std::string& id);
    void setPartyTogether(std::function<bool(const std::string&, const std::string&)> fn) { partyTogether_ = std::move(fn); }
    bool findWalkableNear(const std::string& cellId, Vec2 preferred, Vec2& out);
    bool inVisionCone(const Entity& watcher, const Entity& target) const;
    Result startTutorialBattle(const std::string& attacker, const std::string& target);
    Result startScriptedBattle(const std::string& attacker, const std::string& target,
                               const std::vector<std::string>& extraFoes = {});
    void endTutorialBattle(const std::string& playerId);
    void reviveTutorialEntity(const std::string& id, double health);

  private:
    std::function<bool(const std::string&, const std::string&)> partyTogether_;
    // Rigid 90° clockwise rotation steps (0..3) applied to indoor cells whose street door disagreed with the exterior wall.
    std::unordered_map<std::string, int> cellRotations_;
    // Reads one cell file named by the manifest into `text`; returns a problem, or "" on success.
    using CellReader = std::function<std::string(const std::string& relative, std::string& text)>;
    Result loadWorld(std::istream& input, const CellReader& readCell, const std::string& path);
    Result loadCell(std::istream& file, const std::string& path);
    // Reads a cell file into `out` (headerOnly: up to "grid:", for a streamed cell's header).
    Result parseCell(std::istream& file, const std::string& path, Cell& out, bool headerOnly) const;
    void unload(const std::string& cellId);
    CellSource source_;
    // The streamed cells last read from source_, as parsed, with their seams' text (ensureLoaded): so a cell unloaded
    // and wanted again is not read and parsed afresh. The least lately used go first. Not copied with the World.
    struct ParsedCells
    {
        struct Kept
        {
            std::string id, seams;
            Cell cell;
            std::uint64_t used = 0;
        };
        std::vector<Kept> kept;
        std::uint64_t uses = 0;
        ParsedCells() = default;
        ParsedCells(const ParsedCells&) {}
        ParsedCells& operator=(const ParsedCells&)
        {
            kept.clear();
            return *this;
        }
    } parsed_;
    // A streamed world's cell graph through seams (explicit doors are always in doors_).
    std::map<std::string, std::set<std::string>> exits_;
    StandingWorks works_;                           // Town projects standing (doc 57).
    std::function<Known(const std::string&, const std::string&)> knower_;
    std::function<bool(const std::string&)> protected_;
    std::map<std::string, std::set<std::int64_t>> foulMarkets_;   // Community -> market days kept in by the weather.
    std::map<std::string, std::map<std::string, std::set<std::int64_t>>> stormWaits_;   // Town -> cell -> days.
    double watchedNear(const std::string& cellId, int within) const;   // The strongest watch post this many cells off.
    // Roads between places (the user, 2026-10-05: travel between towns keeps to the roads, unless they are blocked).
    // The seams that cross on a road (a dirt road, a street, flagstones) on both sides, and each cell's neighbours a
    // road leads to. Worked out once at load from every cell's tiles (indexRoads), so a route never depends on which
    // cells happen to be in memory. Routes count a step along a road as 1 and one overland as OverlandCost.
    std::unordered_set<std::string> roadSeams_;     // (Only ever asked whether a seam is one: hashed.)
    std::map<std::string, std::set<std::string>> roadExits_;
    static constexpr int OverlandCost = 3;
    void indexRoads();
    // Within a cell (the user, 2026-10-12: NPCs keep to the roads, not overland the whole way): each outdoor cell with
    // a road, as a grid of what a step on each tile costs one planning a way (tenths; 0: not to be walked), off the
    // road dearer than on it (routeWeight). Read at load like the seams, so unseen walkers keep to the roads too.
    struct RoadMap
    {
        int width = 0, height = 0;
        std::vector<std::uint8_t> weight;
        // Which tiles may be walked (1: a weight over 0), on a grid with a border of none around the map's, (width + 2)
        // by (height + 2): made with the weights (walkGrid), so roadWay needn't make it again at every call.
        std::vector<std::uint8_t> walk;
        void walkGrid();
    };
    std::map<std::string, std::shared_ptr<const RoadMap>> roadMaps_;
    // The cheapest of `targets` to walk to from `from` on a cell's road map, and the way there (from `from`, straight
    // runs only, ending on the target): `which` is the target's index, or npos where none can be reached.
    struct RoadWay
    {
        std::size_t which = std::size_t(-1);
        std::vector<Vec2> way;
    };
    RoadWay roadWay(const std::string& cellId, Vec2 from, const std::vector<Vec2>& targets) const;
    static Vec2 alongWay(Vec2 from, const std::vector<Vec2>& way, double fraction);   // That far along it (0 to 1).
    mutable std::map<std::tuple<std::string, int, int, std::uint64_t>, RoadWay> roadWays_;   // By cell, start tile, targets.
    static inline bool straightOffstage_ = false;    // (setStraightOffstage.)
    static inline std::size_t roadWaysKept_ = 8192;   // The ways kept before they're all let go (setRoadWaysKept).
    // roadWay's working grids, kept between calls (main thread only) and left as found: g infinite, previous -1, no
    // tile wanted. Not copied with the World.
    struct RoadScratch
    {
        std::vector<float> g;
        std::vector<int> previous;
        std::vector<std::uint8_t> wanted, walk;     // (walk: walkOf's RoadMap::walk, its start and targets opened.)
        std::shared_ptr<const RoadMap> walkOf;      // The map walk was copied from (held: never another at its address).
        std::vector<std::size_t> opened;            // walk's tiles opened for this call, shut again after.
        std::vector<std::size_t> target;            // The first target on each wanted tile.
        std::vector<int> touched;                   // Tiles whose g was set.
        // The tiles to look at, by tenths of their cost (roadWay's bucket queue): slot k % Slots holds the keys of cost
        // k tenths to k + 1 (none further than a step's most ahead of the cheapest, so never two tenths in one slot).
        static constexpr std::size_t Slots = 512;
        std::vector<std::vector<std::uint64_t>> slots;
        std::size_t queued = 0;
        RoadScratch() = default;
        RoadScratch(const RoadScratch&) {}
        RoadScratch& operator=(const RoadScratch&) { return *this; }
    };
    mutable RoadScratch roadScratch_;
    // Of the ways into the next cell, the one the roads make cheapest to reach (the first given, where the cell has no
    // road map); kept for each walker while it stays in that cell bound for the same next one, so it holds to it.
    const Door* roadCrossing(const std::string& walker, const std::string& cellId, Vec2 from, const std::vector<const Door*>& ways);
    std::map<std::string, std::tuple<std::string, std::string, std::string>> crossings_;   // Walker -> cell, next, way.
    // An NPC's walk this long or longer, outdoors in a cell with roads, is planned on whole tiles keeping to the roads
    // (roadAstar), not on the quarter-tile grid.
    bool roadWalk(const Entity& a, const Cell& c, Vec2 goal) const;
    bool roadLink(const std::string& from, const std::string& to) const
    {
        const auto found = roadExits_.find(from);
        return found != roadExits_.end() && found->second.count(to) > 0;
    }
    std::map<std::string, double> needed_;          // Game time each loaded cell was last in use.
    double streamCheck_ = 0.0;
    std::set<std::string> streamOccupied_;          // The cells characters stood in when stream() last looked,
    std::set<std::string> streamOverlooked_;        // and the cells players stood near enough to see into.
    bool streamBehind_ = false;                     // (Surroundings still to load: stream(), StreamLoadsATick a tick.)
    // A place that wouldn't load in stream() (its file unreadable): when to try it again and the wait after that, doubling
    // from StreamRetry to StreamRetryMost, so a bad cell neither takes the tick's budget nor runs stream() in full each tick.
    struct StreamRetry
    {
        double at = 0, wait = 0;
    };
    std::map<std::string, StreamRetry> streamFailed_;
    // Each cell's neighbours (through portals and seams), built on first use and dropped when doors change: a
    // city cell has well over a thousand seam and door records, far too many to walk every tick.
    mutable std::map<std::string, std::vector<std::string>> neighborCache_;
    const std::vector<std::string>& neighborList(const std::string& cellId) const;
    // firstSteps() for each starting cell, kept until doors change: residents ask it every half second. (Those never
    // through a cell, by "from\navoid".)
    mutable std::map<std::string, std::map<std::string, std::string>> stepsCache_;
    // What a route search reads of each cell (firstSteps, routeNode), by its place in id order (routeRank): its doors
    // that aren't one of its seams (by id, with where each leads, whether it is a seam's passage and a road goes that
    // way) and its seams, each with whether a road goes that way; until the doors change (rebuildFixtureIndex) or the
    // roads (indexRoads).
    struct RouteWay
    {
        std::string id, to;                         // (id: a door's; "" for a seam.)
        int rank = -1;                              // (Of `to`: -1 for a name that is no cell.)
        bool seam = false, road = false;
    };
    struct RouteNode
    {
        std::vector<RouteWay> doors, seams;
    };
    mutable std::unordered_map<int, RouteNode> routeNodes_;
    mutable std::unordered_map<std::string, int> routeRanks_;
    mutable std::vector<std::string> routeNames_;
    mutable std::size_t routeRanksOf_ = 0;
    int routeRank(const std::string& cellId) const;
    const RouteNode& routeNode(int rank) const;
    // Connections known to lead nowhere: every way from the body of one cell into the next lands in a pocket of it
    // (found by residents, when both are in memory). Routes leave them out until either cell's ground changes.
    mutable std::set<std::pair<std::string, std::string>> deadEnds_;
    mutable std::uint64_t deadEndsRevision_ = 0;    // (Each found or forgotten: the markets' routes are found again.)
    // What lies in or beyond the pocket of each dead end: its parts of the next cell, and the cells its doors open on
    // (a cottage on the strip). A walker bound there goes in by it all the same (doc 64, Phase 13, the roads' review).
    struct PocketEnd
    {
        std::set<int> parts;
        std::set<std::string> beyond;
    };
    mutable std::map<std::pair<std::string, std::string>, PocketEnd> deadEndPockets_;
    const std::map<std::string, std::string>& cachedSteps(const std::string& from, const std::string& avoid = {}) const;
    std::map<std::string, Cell> cells_;
    std::map<std::string, FactionDefinition> factions_;
    std::map<std::string, ChapterDefinition> chapters_;
    std::map<std::string, Letting> lettings_;
    EntityMap entities_;
    TickProfile profile_;
    std::vector<WorldEvent> events_;
    std::vector<WorldEvent> missionEvents_;
    std::set<std::string> watchedEvents_;
    Bonds bonds_;
    std::vector<Promise> promises_;
    RoadsState roads_;
    std::vector<Town> towns_;
    std::map<std::string, std::string> townOfCell_;
    std::unordered_map<std::string, std::size_t> townIndex_;   // Cell -> its town in towns_ (townOf, asked very often).
    std::unordered_set<std::string> standing_;     // Cells anyone on the stage stands in, for the errands (continueSchedules).
    bool unseenErrands_ = true;                     // Whether this pass's errands include the unseen's (Society::UnseenStep).
    bool errandsOnstage_ = true;                    // Whether any resident is on the stage, this pass.
    // Those the passes over everyone each tick may have something to do for (movement, bodies apart, the Downed, rest):
    // anyone dead, onstage, a player, with a Gift, tending someone or Downed. Not a resident going about its day
    // offstage. Gathered after the schedules (the last to change any of it), in ID order (gatherAwake).
    std::vector<EntityMap::value_type*> awake_;
    void gatherAwake();
    EntityMap::InOrder awake() const { return {awake_.data(), awake_.data() + awake_.size()}; }
    // Who is awake, the players and those onstage, each kept in ID order and gathered again only when the entities have
    // changed since (entities_.generation()) or something has marked them: whatever writes offstage, dead, a Gift,
    // tending or Downed, and whatever is handed an entity to change (entity()). Each may keep one that no longer
    // belongs (a resident done tending, say), and whatever walks it passes over those.
    struct Marked
    {
        std::atomic<bool> set{true};
        Marked() = default;
        Marked(const Marked&) {}                    // (A copy's pointers would be the other world's: gathered afresh.)
        Marked& operator=(const Marked&)
        {
            set = true;
            return *this;
        }
    };
    mutable Marked awakeMarked_, listsMarked_;
    std::uint64_t awakeOf_ = 0;                     // The entities' generation each was gathered from.
    mutable std::uint64_t listsOf_ = 0;
    mutable std::vector<EntityMap::value_type*> players_, onstage_;
    void entitiesChanged() const
    {
        awakeMarked_.set.store(true, std::memory_order_relaxed);
        listsMarked_.set.store(true, std::memory_order_relaxed);
    }
    void keepLists() const;
    EntityMap::InOrder players() const              // Every player (not an NPC), in ID order.
    {
        keepLists();
        return {players_.data(), players_.data() + players_.size()};
    }
    EntityMap::InOrder onstage() const              // Everyone onstage, in ID order.
    {
        keepLists();
        return {onstage_.data(), onstage_.data() + onstage_.size()};
    }
    // Case 0's bodies for the society, kept and written over in place while the living are the same.
    std::map<std::string, LifeBody> bodies_;
    // The earliest last birthday of the entities of generation agesOf_ (-infinity for one not yet anchored).
    double firstBirthday_ = 0;
    std::uint64_t agesOf_ = 0;
    std::unordered_set<std::string> following_;     // Residents keeping up with something that moves, this pass.
    bool townsReady_ = false;
    bool tradePointsReady_ = false;                 // (ensureTradePoints: doc 79, Phase 1.)
    std::uint64_t tradePointsRevision_ = 0, tradePointsDeadEnds_ = 0, tradePointsPrint_ = 0;
    // Home storage (Docs/Design/36-home-storage.md): every household's stores opened and stocked once (homesReady_),
    // and where each home's stand, placed when its interior is first in memory.
    bool homesReady_ = false;
    std::map<std::string, std::map<std::string, Spot>> homeStoreSpots_;
    std::map<std::string, Spot> beds_;              // Each resident's place on a bed at home: up to four to a bed.
    std::vector<std::string> placeBeds(const std::string& cellId);   // (Whose beds it set.)
    void furnishHomes();
    void placeHomeStores(const std::string& cellId);
    std::map<std::string, std::vector<Belief>> beliefs_;   // By holder.
    // The talk ledger (doc 84 §8.7, Phase 5; RatwTalkLedger.h): saved in the checkpoint. Its told set is what
    // corroboration counts (World::told: a second source once), as corroborated_ was before.
    TalkLedger talkLedger_;
    CrimeState crime_;
    // The ambient director (RatwAmbient.cpp): when each resident and place last had an exchange (world seconds), and
    // what has happened in residents' lives lately (a few items each, for two game days).
    std::map<std::string, double> ambientLast_;
    std::map<std::string, std::vector<AmbientNews>> news_;
    std::map<std::string, std::vector<TownNews>> townNews_;      // By town (or region).
    std::map<std::string, std::string> talkDialectOf_;           // (setTalkDialects.)
    std::map<std::string, std::pair<std::string, std::string>> talkOrigins_;   // (setTalkOrigins.)
    void talkOriginWorked(const std::string& id, std::string& from, std::string& accent) const;
    mutable std::vector<std::pair<std::string, int>> talkHomes_; // The places somebody lives and how many, for talkOrigin (once).
    // The street a building's door gives onto, by cell (here.outdoors: doc 84 §7.8), found through the doors once and
    // found again when the doors change.
    mutable std::map<std::string, std::string> outsideOf_;
    mutable std::size_t outsideDoors_ = 0;
    mutable std::map<std::string, std::pair<std::string, Vec2>> streetDoor_;    // (streetDoor: "" for none.)
    mutable std::size_t streetDoors_ = 0;
    // districtHouse's answers by cell, found again when the doors change and each game day (a claim may move): asked
    // for every resident's leader whenever one speaks (doc 84, Phase 1), it walks the doors.
    mutable std::map<std::string, std::string> districtOf_;
    mutable std::size_t districtDoors_ = 0;
    mutable std::int64_t districtDay_ = -1;
    std::string outsideOf(const std::string& cellId) const;
    void noteNews(const WorldEvent& event);
    // News from `who`'s own life, kept a few days to tell (`about`: the other one it concerns, never told it as news).
    void tellNews(const std::string& who, const std::string& kind, const std::string& text, const std::string& about = {});
  public:
    // The victim's own news of a theft or an attack they noticed (doc 84; the slice-end review): the one who did it named
    // only if the victim saw who it was, a traveller as the victim knows them. (From witness(); public for its tests.)
    void victimNews(const Incident& incident, bool identified);
    // The town a cell is in (its id), else the cell's region: the talk library's here.region.
    std::string townIdOf(const std::string& cellId) const;
    // The best thing for `a` to talk of with `b` now (gossip, news, the day...), with its tags and blanks; also asked by
    // talk_check (doc 62). An empty kind if there's nothing.
    AmbientTopic ambientTopic(const std::string& a, const std::string& b);
    // Everything `a` and `b` might talk of now, the likeliest first, each with its owner (`source`): the director's agenda
    // (doc 84 §8.5, Phase 5). ambientTopic is its first.
    std::vector<AmbientTopic> agendaFor(const std::string& a, const std::string& b);
    // Each resident's favourite topics (topics.json's favourites, by their traits; a mantle's from Phase 9): the game's.
    void setTalkFavourites(std::function<std::vector<std::string>(const std::string&)> f) { talkFavourites_ = std::move(f); }
    // The topics a resident's mantle has whole scenes for (doc 84 §43; empty for one who wears none): the game's.
    void setTalkCovers(std::function<std::vector<std::string>(const std::string&)> f) { talkCovers_ = std::move(f); }
    // Every topic ambientTopic weighs for a pair, as it is weighed, its score final (doc 84, Phase 5: talk_sim
    // --dump-topics, the proof that topics.json's numbers are today's). Observation only.
    std::function<void(const std::string& a, const std::string& b, const AmbientTopic& t)> onTopic;
    // The talk library's facts for where `who` stands, now (doc 62): here.place, here.time, here.weather...
    void talkMoment(const std::string& who, std::map<std::string, std::string>& facts);
    // What the town around `who` has been talking of (world.bandits, world.crime, world.herbs_price...), and the place
    // (here.crowd, here.player_near), as the talk library's facts (doc 62).
    void talkTown(const std::string& who, std::map<std::string, std::string>& facts);
    // A topic's subject's and victim's sex (topic.subject_sex, topic.victim_sex: doc 84, Phase 6), where they are known.
    void talkSexes(const std::string& subject, const std::string& victim, std::map<std::string, std::string>& facts) const;
    // Who `a` and `b` are to each other: spouses, family, apprentice, rivals, friends, acquaintances or strangers.
    std::string pairBand(const std::string& a, const std::string& b) const;
    // Where resident `id` grew up (one of the realm's seven regions; "" for none) and how strongly they speak like it
    // ("none", "light", "broad"): the talk library's `from` and `accent` (doc 62, phase 3).
    void talkOrigin(const std::string& id, std::string& from, std::string& accent) const;
    // Each resident's own origin and accent where their live.npc_voice row says one (id -> (from, accent); either may be
    // empty): talkOrigin answers with it (Slice 2's review).
    void setTalkOrigins(std::map<std::string, std::pair<std::string, std::string>> origins);
    // The towns with no dialect of their own and the dialect each speaks (the talk library's settings.json, "dialect_of":
    // doc 83, Phase 4), so their folk have an origin too.
    void setTalkDialects(std::map<std::string, std::string> dialectOf);
    // Doc 84 §12.1 (Phase 10): the mantle pool of a town (its grammar: "plain" for Ridgemere, Fenshore's "mirebridge";
    // "" for a place that is none of the realm's), and the pools as they stand today.
    std::string dialectPoolOf(const std::string& town) const;
    std::vector<MantlePoolHealth> mantlePools() const { return society_.mantlePools(calendarDays_, careerWorld()); }
    // The market's largest moves in shown price where `who` stands (doc 79, 11; Phase 8), as the list shows them to the
    // traveller overhearing (talkHolder_: the listening player's account holder, set by ambientPicks for each listener
    // and by talkFor; else one who has pushed nothing), each read off the nearest shop that sets the good out. At most
    // three. (Worked out once a look for a speaker's shop and cell: talkPricesMemo_.)
    std::vector<Society::PriceMove> talkPrices(const std::string& who) const;
    // The player whose list talk's prices are said at from now (doc 79, 11, T17: the one an exchange was picked for, or
    // a bark heard by), "" for none: the Game sets it around writing what it picked. holderOf: the player's account
    // holder, as the trade menu pushes the Board by it (the Game's).
    void talkFor(const std::string& player) { talkHolder_ = player.empty() ? std::string() : holderOf_ ? holderOf_(player) : player; }
    void setHolderOf(std::function<std::string(const std::string& player)> holderOf) { holderOf_ = std::move(holderOf); }
    // A good as talk says it (topic.item, topic.what, topic.is: "herbs", "a meal", "salt is", "hides are"), its id
    // (topic.good) and its sort (topic.sort: food, drink or goods).
    static void talkGood(const std::string& base, std::map<std::string, std::string>& facts);
  private:
    void sceneTopics(const std::string& a, const std::string& b, const std::function<void(AmbientTopic)>& consider);
    // Every topic the two might talk of, scored, cooled and warmed (topics.json), handed to `take` as it is weighed.
    void weighTopics(const std::string& a, const std::string& b, const std::function<void(AmbientTopic)>& take);
    std::function<std::vector<std::string>(const std::string&)> talkFavourites_, talkCovers_;
    std::string talkHolder_;                        // (See talkFor.)
    std::function<std::string(const std::string&)> holderOf_;
    mutable std::map<std::string, std::vector<Society::PriceMove>>* talkPricesMemo_ = nullptr;   // (While ambientPicks runs.)
    // Schedules (RatwSchedules.cpp).
    std::vector<CalledFestival> festivals_;
    struct MarketSquare
    {
        bool found = false;
        Spot at;
        std::vector<Spot> stalls, crowd;
        // What it was worked out from (square): the market's cell and spot as asked, and the keepers' posts and the homes
        // in the square's cell; and the roster's check it was last found the same at.
        std::string fromCell;
        Vec2 fromSpot;
        std::uint64_t print = 0, checked = 0;
    };
    std::map<std::string, MarketSquare> squares_;                 // By community.
    std::int64_t squaresDay_ = -1, plannedAt_ = -1;   // (squaresDay_ < 0: the squares to work out afresh.)
    std::uint64_t squaresKey_ = ~0ULL, squaresCheck_ = 0;   // The roster's places they were checked at, and that check.
    std::int64_t squaresToday_ = -1;                // (And the day: each is checked again at the day's turn.)
    std::uint64_t squarePrint(const std::string& cellId) const;
    std::uint64_t festivalsChanged_ = 0, plannedFor_ = 0;
    std::set<std::string> festivalsBegun_;                  // "community|day": the festival's event was recorded.
    const MarketSquare& square(const std::string& community);
    void fillSquare(MarketSquare& sq, std::string at, Vec2 where);
    // A city's other markets (doc 60): every other place its stallholders keep built stalls, by community, and where
    // each community's cells are on the map (for the market nearest each). Worked out once a day, by planDays.
    std::map<std::string, std::vector<MarketSquare>> otherSquares_;
    std::shared_ptr<const Markets> markets_;
    std::int64_t marketsDay_ = -1;
    void findMarkets();
    std::map<std::string, Spot> boards_;            // By community: its notice board (doc 54, 2), placed once.

  public:
    // A town's notice board (doc 54, 2): on open ground 2 to 4 tiles from its square's market point, off its stall spots,
    // the same place every time; null for a community with no square.
    const Spot* boardSpot(const std::string& community);
    // Market stalls (doc 54, 3): a square's built stall spots, and those let to players today ("cell|x|y", by whole
    // tiles), which merchants leave to them: Marketday's plan sends merchants only to the others.
    const std::vector<Spot>& stallSpots(const std::string& community) { return square(community).stalls; }
    // A square's middle (null for a community with none) and where a crowd stands around it (doc 54, 6's festivals).
    const Spot* marketSpot(const std::string& community)
    {
        const auto& sq = square(community);
        return sq.found ? &sq.at : nullptr;
    }
    const std::vector<Spot>& crowdSpots(const std::string& community) { return square(community).crowd; }
    void setLetStalls(std::set<std::string> keys);
    static std::string stallKey(const Spot& s);
    // Tavern games (doc 54, 5): a resident seated at a table stays at its seat until it is let go (an errand before its
    // day's plan; a hungry resident still goes to eat).
    struct Seat
    {
        std::string cell;
        double x = 0, y = 0;
        std::string reason;
    };
    void seatResident(const std::string& id, Seat seat) { seated_[id] = std::move(seat); }
    void unseatResident(const std::string& id) { seated_.erase(id); }
    bool seatedResident(const std::string& id) const { return seated_.count(id) > 0; }
    // Kills on hunts since last asked (doc 54, 6: a festival's hunting contest reads them): who, what, how cleanly.
    struct HuntedNote
    {
        std::string killer, species, grade;
        double day = 0;
    };
    void noteFound(const std::string& player, const std::string& item, const std::string& ground);   // (The herbarium.)
    // The events recorded since they were last taken for saving (the chronicle's in-memory part: doc 56).
    const std::vector<WorldEvent>& recentEvents() const { return events_; }
    std::vector<HuntedNote> takeHunted()
    {
        auto out = std::move(hunted_);
        hunted_.clear();
        return out;
    }
    // A community's places of worship (doc 42, Phase 6): the rooms indoors where its clergy work that have pews built
    // (`p`), else the first room its clergy work in (a hall kept as a chapel); each with its pulpit (its first clergy post's
    // place) and its seats, one wolf to a tile: the open floor beside its pews, else every other tile of its open floor
    // (at most ChapelSeats), the front first. The first is the community's chapel (its dole's steps, its weddings).
    // Worked out each day.
    struct Chapel
    {
        bool found = false;
        Spot pulpit;
        std::vector<Spot> pews;
    };
    static constexpr int ChapelSeats = 60;
    const std::vector<Chapel>& churches(const std::string& community);

  private:
    std::set<std::string> letStalls_;
    std::map<std::string, Seat> seated_;
    std::vector<HuntedNote> hunted_;
    std::map<std::string, std::vector<Chapel>> chapels_;
    std::int64_t chapelsDay_ = -1;
    const Chapel& chapel(const std::string& community);
    // Restday's places at the service (LifeDay::service), kept for the day and the roster's places.
    std::shared_ptr<const std::unordered_map<std::string, ServicePlace>> service_;
    std::int64_t serviceDay_ = -1;
    std::uint64_t serviceKey_ = 0;
    void seatService(LifeDay& day, std::int64_t today);
    void planDays();
    std::int64_t crimeHour_ = -1;
    std::map<std::string, double> stealReady_;              // When each may try again.
    std::map<std::string, std::pair<std::string, double>> fights_;   // "attacker|target": the incident, the last blow.
    std::map<std::string, std::string> pursuits_;           // Guard: whom they're going to stop.
    // Sneaking (doc 40, §2): residents' awareness of players near them; when it was last checked; guards gone to look
    // into something they half noticed (where, and until when).
    std::map<std::pair<std::string, std::string>, double> worldAware_;
    double awarenessAt_ = -1;
    struct Looking
    {
        std::string cell;
        Vec2 at;
        double until = 0;
        std::string task = "looking into a noise", reason = "something stirred";   // (Or backing away from a prowler.)
    };
    std::map<std::string, Looking> lookings_;
    void tendAwareness();
    struct Confrontation
    {
        std::string guard;
        double deadline = 0;
    };
    std::map<std::string, Confrontation> confrontations_;   // Players told to pay or come along.
    std::map<std::string, std::string> marks_;              // A hungry resident: whom they mean to take a meal from.
    std::map<std::string, std::int64_t> tried_;             // The day each last tried.
    Incident& openIncident(const std::string& kind, const std::string& offender, const std::string& victim);
    Incident* incident(const std::string& id);
    void witness(Incident& inc, double sleight);
    void weigh(Incident& inc);
    void reportTo(Incident& inc, Witness& w, const std::string& guard);
    bool willReport(const Witness& w, const Incident& inc) const;
    void settleWarrant(const Warrant& w, const std::string& guard);
    bool gaolSpot(const std::string& town, std::string& cellId, double& x, double& y);
    void takeIntoCustody(const std::string& person, const std::string& town, const std::string& guard);
    void confront(const std::string& guard, const std::string& person);
    bool crimeErrand(const std::string& resident, std::string& task, std::string& reason, std::string& goalCell, Vec2& goal) const;
    void tendCrime();
    void crimeDaily();
    void chooseMarks();
  public:
    // ---- Street life (Docs/Design/79-a-staged-economy.md, section 10 and 6.6; Phase 6; RatwStreet.cpp) ----
    // The day's thieves by market (10.1: Society::theftDay with the world's say of who may: an adult, never a guard, never
    // one held, not one who tried today), each going, from its hour, for a target that fits its want: a hungry one for a
    // food shop's keeper (steal() then takes food from the till's stock), any other for the pocket of a richer resident
    // where people crowd. Never a player (D11). Worked out at the day's first hour; the same lots give the same day after
    // a restart.
    const Society::TheftDay& theftPlan();
    // Who is out on the street, and where: beggars at the market and the chapel steps (Marketday and Restday by day, at
    // most beggarsACell at one place, places BeggarApart tiles apart), errand-runners walking to a counter for their household (6.6, near players only), rough
    // sleepers by a warm wall (some winter nights) and the priest handing out the Restday dole.
    struct Runner
    {
        std::string household, till;
        Spot at;                                    // The counter.
        double since = 0, atCounter = -1;           // (World time it set out; reached the counter, -1 not yet.)
        std::string ware;                           // A buy besides food (7.7: a buyer at the counter); "" for its food.
    };
    // One come for its household's Restday dole at the chapel steps while a player is near (10.2: "near the chapel ...
    // visible"), in the queue at its place in line, served at the front.
    struct DoleTaker
    {
        std::string household, community;
        Spot at;                                    // Its place in the queue (the front: beside the priest).
        int place = 0;
        double since = 0, atFront = -1;
    };
    const std::map<std::string, Spot>& beggars() const { return beggars_; }
    const std::map<std::string, Runner>& runners() const { return runners_; }
    const std::map<std::string, Spot>& roughSleepers() const { return warmWall_; }
    const std::map<std::string, Spot>& dolePriests() const { return dolePriests_; }
    const std::map<std::string, DoleTaker>& doleTakers() const { return doleTakers_; }
    // Whether a player is in a till's cell (its keeper's shop, or the stall the keeper keeps) or the next one: the
    // standing-still rule's (7.7).
    bool tillWatched(const std::string& till) const;
    // The shop a household's errand-runner goes to for its food (6.6): its own food shop (`till`) while open, else the
    // open one of its market with the food on its shelf nearest the household's door by the street; null for none.
    const Position* runnerShop(const std::string& household, const std::string& till);
    // A household's errand-runner sent to a shop's counter (6.6: its food, `till` set to the shop it goes to), and a buyer
    // for a ware besides food (7.7), each within the runners' caps: the street's hooks, and tests'. False if none goes.
    bool sendRunner(const std::string& household, std::string& till);
    bool sendBuyer(const std::string& household, const std::string& till, const std::string& ware);
    // Where the next errand-runner to a shop stands (6.6, 7.7): its serving spot, or, at a stall the keeper keeps, across
    // the stall from the keeper; ground someone can stand on, never the keeper's own tile nor one another runner to the
    // same cell was given (each a tile of its own: Phase 6 merged, checked).
    Spot counterSpot(const Position& shop) const;
    // A member of the household free to walk to a counter or the chapel now: one without a post at its hours first; never
    // one of the Watch. Empty for none.
    std::string freeMember(const std::string& household) const;
    // The street's step (each schedule pass, after the crime's): the beggars' and sleepers' places each hour, alms, the
    // runners at their counters, the Restday dole.
    void tendStreet();
    // (Seconds a runner stands at the counter: the bites' eight. Most runners at once: in a player's cell, in a market.)
    static constexpr double RunnerSeconds = 8;
    static constexpr int RunnersACell = 2, RunnersAMarket = 12;
    // (The dole's queue: at most DoleQueue on their way or in line at a chapel at once, each DoleSeconds at the front.)
    static constexpr double DoleSeconds = 4;
    static constexpr int DoleQueue = 6;
    // (Beggars' places: at most beggarsACell at one, each this many tiles or more from the next in its cell.)
    static constexpr double BeggarApart = 8;
  private:
    bool streetErrand(const std::string& resident, const ResidentLife& life, std::string& task, std::string& reason,
                      std::string& goalCell, Vec2& goal) const;
    // (Where a cell's first door to the open air comes out, or null; kept for the day.)
    const Spot* doorOut(const std::string& cell);
    bool cellWatched(const std::string& cell) const;
    void tendDole(std::int64_t today, double hod);
    void placeBeggars();
    void placeSleepers();
    const Spot* chapelSteps(const std::string& community);
    // (A free tile beside `at` for one of a row side by side, `at` itself first: ground someone could stand on and step
    // to from `at`'s, on raised streets as on level ones, not in `taken` (cell|x,y); marked taken. In a cell not loaded,
    // by the order alone. `line`: along the row first, as a queue stands.)
    Spot freeBeside(const Spot& at, std::set<std::string>& taken, bool line = false) const;
    std::map<std::string, Spot> beggars_, warmWall_, dolePriests_, chapelSteps_, doorsOut_;
    std::map<std::string, DoleTaker> doleTakers_;
    bool streetReady_ = false;                      // (The society's staged households made when the street was placed.)
    std::map<std::string, std::string> beggarWhere_;   // A beggar's place in words: "at the market", "at the chapel steps".
    // "Beggars today" for the Prosperity report (Phase 9's last repair): the most beggars out at once in each market on
    // the last day anyone could beg (Marketday or Restday, 8:00 to 18:00), and that day. The report is worked out at
    // midnight, when no one begs: it reads this, never beggars_. Not saved: a server that hasn't seen a begging day yet
    // keeps the last report's count (prosperityReport).
    std::map<std::string, int> beggarsSeen_;
    std::int64_t beggarsSeenDay_ = -1;
    void noteBeggars();
    std::map<std::string, std::vector<Spot>> warmPlaces_;   // A market's warm walls (a bakehouse's, a forge's), today's.
    std::map<std::string, Runner> runners_;
    std::int64_t streetHour_ = -1, streetMinute_ = -1, theftPlanDay_ = -1, almsDay_ = -1, chapelStepsDay_ = -1;
    Society::TheftDay theftPlan_;
    std::set<std::string> almsGiven_, dolesGiven_, doleClosed_;
    std::map<std::string, std::set<std::string>> doleHomes_;   // Community -> its households on the dole today (the hour's).
    std::map<std::string, Spot> doleSteps_;         // Community -> where its dole is handed out now (the hour's).
    std::map<std::string, std::vector<Spot>> doleLine_;   // Community -> its queue's places, the front first (the hour's).
    std::int64_t doleListHour_ = -1;
    std::map<std::string, std::string> markMotive_;  // A planned thief going for its mark: "food" or "pocket".
    ThiefTally thiefTally_;
    std::int64_t thiefFlagsDay_ = -1;
    std::map<std::string, int> thiefFlags_;         // (Today's: which of thiefTally_'s each thief has been counted for.)
    mutable std::set<std::string> watchedCells_;
    mutable double watchedAt_ = -1;
    const World* streetHooked_ = nullptr;           // (The society's street hooks point at this world: set again after a move.)
    void gossip();
    void setupTowns();
    void tendRoads();
    void roadsDaily();
    void rumoursFromEvent(const WorldEvent& event);
    // (Returns what `paidTo` was paid: less than the reward, or nothing, where the day's rewards cap holds it. Doc 79, 9.3.)
    std::int64_t settleContract(Contract& c, const std::string& status, const std::string& paidTo);
    std::int64_t deliverLetter(Contract& c);        // (A courier's letter handed over: paid, bonds, told.)
    // Road folk: each one's part, keyed by entity ID ("road:...").
    struct RoadFolk
    {
        std::string kind, of;               // "caravan" or "bandit"; the caravan's or camp's ID.
        double skill = -1;                  // A fighting skill of their own (a test bandit's), else their kind's.
        double hp = 16, share = 1, nextSwing = 0, nextPath = 0;
        std::string lastCell;
        double enteredAt = 0;               // When it came into its cell (a wagon stuck that long is moved on).
    };
    std::map<std::string, RoadFolk> folk_;
    std::map<std::string, StoryFoe> storyFoes_;     // Doc 86, C10: a story's foes, by camp (RatwStoryFoes.cpp).
    std::map<std::string, std::string> foesEnded_;  // Foes gone in this run of the world, and how (beaten, fled, time, "").
    double foesTendedAt_ = -1;
    void tendStoryFoes();
    void foeFightEnds(Battle& b);
    void dropStoryFoe(const std::string& camp, const std::string& how);
    std::map<std::string, double> visitors_;   // Temporary folk (addVisitor): when each leaves, in world seconds.
    std::set<std::string> storyVisitors_;      // Those a storyteller brought (doc 58).
    // Bandits who have stopped a player: asking (a demand) until they pay, get clear, or it comes to blows.
    struct Encounter
    {
        std::string camp, player;
        std::int64_t demand = 0;
        double since = 0;
        bool fighting = false;
        // Creeping up instead of stepping out (doc 40): unseen yet; how much the traveller has noticed of them; whether
        // they have heard something.
        bool creeping = false;
        double spotted = 0;
        bool rustled = false;
    };
    std::vector<Encounter> encounters_;
    std::map<std::string, double> spared_;          // Players bandits leave alone until then (world seconds).
    // Fights (RatwBattle.cpp).
    std::vector<Battle> battles_;
    std::vector<Challenge> challenges_;
    std::map<std::string, double> settleUntil_;     // No new fight for these until then (just back from one).
    std::uint64_t nextBattle_ = 0;
    std::vector<GroundItem> ground_;
    std::uint64_t nextGround_ = 0;
    std::map<std::string, std::set<std::string>> heardFights_;   // Who has been told of a fight they could only hear.
    // Hunting and foraging (RatwHunt.cpp). Animals live only in their hunt: nothing of them is saved.
    struct HuntAnimal
    {
        std::string species, battle;
        bool alert = false;
        double best = 0, fire = 0, total = 0;       // The hardest blow, and the damage done in all and by fire.
        std::string lastBy;                         // Who last struck it (for a kill by its burns).
        bool struckUnaware = false;                 // Its hardest blow fell before it knew (doc 40's ambush): masterwork.
        // Doc 53, Phase 1: "grazing", "watching" (a wolf it noticed, further than its flight distance), "fleeing" (from
        // one that came too close, or bit at it), "calming"; whom it watches and flees; its turns calming; every wolf it
        // has been alert to (masterwork only from one it never saw).
        std::string state = "grazing", watching, from;
        int calm = 0;
        std::set<std::string> saw;
        int noiseX = -1, noiseY = -1;               // Fleeing a noise (Throw Voice, doc 53, 4), not a wolf: from this tile.
    };
    // A hunter in a hunt (doc 53): its last turn that did something (moved, stalked, bit), and whether it lies in wait
    // (it ended its turn crouched without biting: it springs on an animal stepping beside it).
    struct HuntHunter
    {
        int lastActive = -1;
        bool waiting = false;
    };
    std::map<std::string, HuntHunter> huntHunters_;
    // Working together (doc 53, 2): the joints at work and each member's, who each worker has asked to lend a paw, and
    // when each wolf last worked (foraged); never saved.
    std::map<std::string, together::JointWork> joints_;
    std::map<std::string, std::string> jointOf_;
    std::map<std::string, std::set<std::string>> lendAsked_;
    std::map<std::string, double> lastWorked_;
    std::map<std::string, std::int64_t> lentToday_;   // (Doc 86, SQ3: "wolf|resident" -> the game day a paw was last lent.)
    bool residentAtPost(const std::string& id) const;
    double jointsAccumulator_ = 0;
    std::uint64_t jointNext_ = 1;
    void tendJoints(double dt);
    std::string joinJoint(const std::string& jointId, const std::string& helper, const std::string& role);
    void workBeat(together::JointWork& joint);
    void endJoint(const std::string& id);
    void dropFromJoint(const std::string& id);
    // Hunting together (doc 53, Phase 2): each hunt's starter, who was let in or invited, asks waiting, each player's
    // share of its last hunt, the parts the hunters played, the pairs who shared a kill.
    std::map<std::string, std::string> huntStarter_;
    std::map<std::string, std::set<std::string>> huntInvited_;
    std::vector<HuntAsk> huntAsks_;
    std::map<std::string, HuntShare> huntShares_;
    std::map<std::string, std::map<std::string, std::set<std::string>>> huntRoles_;
    std::map<std::string, std::set<std::pair<std::string, std::string>>> huntPairs_;
    std::function<bool(const std::string& a, const std::string& b)> blocked_, partnered_;
    std::function<void(const WorldEvent&)> eventWatcher_;
    std::vector<WorldEvent> pendingEvents_;         // Events an event gave rise to, recorded after it (a promise kept).
    std::function<std::string(const std::string&, const std::string&)> namer_;
    std::function<DeedWords(const std::string&, const std::string&, const std::string&)> deedWords_;
    std::function<bool(const std::string& id, const std::string& cell)> bedRight_;
    std::map<std::string, std::pair<std::string, double>> talkFacing_;   // Resident -> the wolf it faces, until when.
    std::map<std::string, double> groomBondDay_;    // "a|b" -> the game day their grooming last warmed them (doc 55).
    std::map<std::string, double> mealBondDay_;     // "a|b" -> the game day a shared meal last warmed them (doc 55).
    std::vector<Occasion> occasions_;
    std::uint64_t nextOccasion_ = 1;
    double occasionsAccumulator_ = 0;
    bool huntHelperTurn(Battle& b, BattleFighter& f);
    void huntJoined(Battle& b, const std::string& id);
    std::vector<std::string> huntSharers(const Battle& b, const std::string& killer) const;
    std::string pickHuntSpecies(const Battle& b, const std::string& salt) const;
    std::map<std::string, HuntAnimal> animals_;
    std::map<std::string, std::vector<double>> huntKills_;      // Cell -> the game days of its kills.
    std::map<std::string, std::pair<double, double>> huntArrivals_;   // Hunt -> when another may wander in, and how many it expects.
    mutable std::map<std::string, std::map<std::string, double>> groundCache_;   // Cell and block -> its ground (it doesn't change).
    std::map<std::string, std::pair<int, double>> forage_;      // Patch -> pickings taken, the day they were counted.
    // One picking from a forage patch (doc 41: shared by everyone who forages there).
    bool takeFromPatch(const std::string& cellId, int x, int y, int extra = 0);   // extra: pickings more (doc 53).
    std::map<std::string, double> forageNext_;                  // Wolf -> when it may forage again (world seconds).
    std::function<bool(const std::string&, const std::string&)> friends_;
    std::uint64_t nextAnimal_ = 0;
    std::map<std::string, std::vector<Track>> tracks_;            // Wolf -> the trails it has found (not saved).
    double lastWearDay_ = -1;                                     // When clothes last wore with the days.
    double nextMarkCheck_ = 0;                                    // When noses near thieves are next tried.
    void recoverHoard(const BanditCamp& camp, const std::string& to, const std::string& kind);
  private:
    void tendMarks();
    void wearGear(Entity& e, const std::string& item, double amount);
    void wearArmourAt(Entity& e, const std::string& zone, double taken);
    void tendWear();
    bool animalNotices(const Battle& b, const BattleFighter& animal) const;
    bool animalTurn(Battle& b, BattleFighter& f);
    // Doc 53, Phase 1: what an animal that runs makes of the wolves it notices (watching, bolting, calming); a dodge
    // that sends it off; the long run of one bolting; one lying in wait springing on it as it steps past.
    void huntReact(Battle& b, BattleFighter& animal, const BattleFighter* after);
    bool fleeingTurn(Battle& b, BattleFighter& f, HuntAnimal& a, const wild::Species& s, const std::vector<const BattleFighter*>& hunters);
    void huntBolt(Battle& b, BattleFighter& animal, HuntAnimal& a, const std::string& from);
    // A noise at a tile in a hunt (Throw Voice drives, doc 53, 4): game within its flight distance of it flees from the
    // tile; further off within `reach`, it watches that way. How many it moved.
    int huntNoise(Battle& b, int x, int y, int reach);
    void huntAfterTurn(Battle& b, BattleFighter& f);
    void huntMissed(Battle& b, const BattleFighter& biter, BattleFighter& animal);
    void huntStep(Battle& b, BattleFighter& animal);
    int huntReach(const Battle& b, const BattleFighter& f) const;
    double huntBlow(Battle& b, BattleFighter& t, double damage, double downedBase, const std::string& by);
    // Spars (doc 53, 5; RatwTraining.cpp): a blade's blow blunted; what a blow teaches, by partner and ground.
    double sparBlow(const Battle& b, double damage, const std::string& by) const;
    double sparPractice(const Battle& b, const BattleFighter* foe) const;
    std::map<std::string, double> postNext_;       // When each wolf may next practise at the post.
    bool huntKill(Battle& b, BattleFighter& f, const std::string& by);
    void huntBanner(Battle& b);
    void endHunt(Battle& b);
    std::string huntJoinRefusal(const Battle& b, const std::string& id) const;
    void tendHunts();
    std::map<std::string, double> groundIn(const std::string& cellId, int x0, int y0, int w, int h) const;
    double huntExpected(const std::string& cellId, const std::map<std::string, double>& ground) const;
    bool addAnimal(Battle& b, const std::string& species, bool arriving);
    int playersOnline() const;
    Result swordStrike(Battle& b, BattleFighter& f, const std::string& target);
    Result shove(Battle& b, BattleFighter& f, const std::string& target);
    Result castFlame(Battle& b, BattleFighter& f, int x, int y);
    void resolveCast(Battle& b, const BattleCast& cast);
    // Gifts (RatwMagic.cpp): what happens at the start of a fighter's turn (false if the turn is lost); as it steps onto
    // a tile; a gathered Gift going off; a blow coming at a wolf (Slip, Interpose, Riposte: true if it is dealt with);
    // what gets through to it; a hit breaking a held Gift; what blocks a tile; the move's reach and breath; the senses.
    bool magicTurnStart(Battle& b, BattleFighter& f);
    void magicStep(Battle& b, BattleFighter& f);
    void magicResolve(Battle& b, const BattleCast& cast);
    bool magicBlow(Battle& b, BattleFighter& f, BattleFighter*& t, const std::string& weapon, Result& out);
    void magicAfterBlow(Battle& b, BattleFighter& f, BattleFighter& t);
    double magicDamage(const Battle& b, const BattleFighter& t, double damage, bool fire) const;
    void magicHurt(Battle& b, BattleFighter& t);
    bool magicBlocks(const Battle& b, int x, int y) const;
    int magicRange(const Battle& b, const BattleFighter& f, int range) const;
    double magicTileStamina(const Battle& b, const BattleFighter& f, double perTile) const;
    void magicSenses(const Battle& b, const BattleFighter& o, const BattleFighter& t, battle::Senses& s) const;
    double magicStrikeChance(const BattleFighter& f, const BattleFighter& t, double chance) const;
    void magicFightStart(Battle& b);
    void magicFightEnd(Battle& b);                  // (After a Trance: Trance fatigue, doc 45.)
    bool npcGift(Battle& b, BattleFighter& f, const BattleFighter& mark);
    void tendGiftSenses();                          // Danger Sense (Gifted Seers): hidden bandits nearby, told.
    std::map<std::string, double> workGiftAt_;      // Player|ability -> when a work Gift was last used (world seconds).
    std::map<std::string, double> mendedDay_;       // Injury id -> the day it was last Mended.
    std::set<std::pair<std::string, std::string>> dangerTold_;   // Seer, bandit: already warned.
    double giftSensesAt_ = 0;                       // When Danger Sense last looked.
    double progressAt_ = 0;                         // When apprentices' practice was last looked at (doc 49).
    std::map<std::string, std::pair<double, double>> teachers_;   // Who|skill -> (until, factor): a better player near (doc 49).
    double teacherNear(const Entity& e, const practice::Skill& s, double now);
    Result useGiftNow(const std::string& id, const std::string& ability, const std::string& target);   // (useGift's body.)
    void practiseMoving(Entity& a, double movedTime);
    void tendProgress();
    std::string giftWhyNot(const Battle& b, const BattleFighter& f, const std::string& ability) const;
    void overreach(Battle& b, BattleFighter& f, const std::string& family);
    void wardensSee(Battle& b, const BattleFighter& caster);
    bool throwFighter(Battle& b, BattleFighter& t, int dx, int dy, int tiles, const std::string& by, double crash);
    void dropItem(Battle& b, BattleFighter& f);
    void tendFightSurroundings(Battle& b);
    // Fighting skill grows by fighting (doc 49): a blow landed on a foe still able to fight, or standing to a fight's
    // end, is practice of the `source` ("fight.blow", "fight.end"), the foe the partner and the fight the occasion.
    void growSkill(Battle& b, const BattleFighter& learner, const BattleFighter* foe, const char* source);
    Battle* battleFor(const std::string& id);
    Battle* battleById(const std::string& battleId);
    // `terms`: a spar with a resident trainer (doc 53, 5) is no assault.
    Result startBattle(const std::string& attacker, const std::string& target, bool pvp, const std::string& terms = {});
    void enterBattle(Battle& b, const std::string& id, int side, bool full);
    void fitArena(Battle& b);
    void lineUp(Battle& b);
    void tendBattles(double dt);
    void beginTurn(Battle& b, BattleFighter& f);
    void endTurn(Battle& b, BattleFighter& f);
    void npcTurn(Battle& b, BattleFighter& f);
    void playPlan(Battle& b, BattleFighter& f);
    void senseOne(Battle& b, const BattleFighter& observer, const BattleFighter& target, bool moving);
    void sensedBy(Battle& b, const BattleFighter& target);
    void senseFoes(Battle& b, const BattleFighter& observer);
    void sprungOn(Battle& b, const BattleFighter& f, const BattleFighter& t);
    void hideSneakers(Battle& b);
    void revealFighter(Battle& b, BattleFighter& f, const std::string& line);
    void beginPlacing(Battle& b);
    void endPlacing(Battle& b);
    void mapZones(Battle& b) const;
    void unstick(Battle& b, BattleFighter& f);
    std::vector<std::pair<int, int>> reachWith(const Battle& b, const BattleFighter& f, const Entity& e, double stamina, int less = 0) const;
    Result bite(Battle& b, BattleFighter& f, const std::string& target);
    void downFighter(Battle& b, BattleFighter& f, double overkill, double base, const std::string& by);
    void yieldFighter(Battle& b, BattleFighter& f, const std::string& to, const std::string& line);
    void fightLine(Battle& b, const std::string& actor, const std::string& target, const std::string& kind, std::string text);
    void checkOver(Battle& b);
    void finishBattle(Battle& b);
    void leaveArena(Battle& b, BattleFighter& f, bool fleeing);
    std::vector<std::pair<int, int>> reachFrom(const Battle& b, const BattleFighter& f, int range) const;
    // Steps from each arena tile to (x, y), walking as fighters do (eight ways, no corner cut, around others but
    // `mover`): row by row over the arena, -1 where there is no way.
    std::vector<int> stepsTo(const Battle& b, int x, int y, const std::string& mover) const;
    // The tiles a fighter walks to (x, y), in order, not counting where it stands; empty if there is no way.
    std::vector<std::pair<int, int>> walkTo(const Battle& b, const BattleFighter& f, int x, int y) const;
    void walkFighters(Battle& b);
    double stepSeconds(const BattleFighter& f) const;
    void standUp(Entity& e, double health, const std::string& by = {});   // (`by`: who tended them, for "wolf revived".)
    void tendDowned(double dt);
    void fullRest(Entity& e);
    void restPlayers(double dt);

  public:
    // A player back in the world (doc 38): the time they were away counts down their downed period and rests them.
    void returnFromAway(Entity& e);
    // Lying on a bed or straw (doc 36's `b` and `z` tiles): where a full rest is had (doc 38).
    bool inBed(const Entity& e) const;
    // Taverns (doc 54, 1): a full rest needs a bed the wolf has a right to (its lodging, a paid inn bed, its Chapter's
    // place: the user, 2026-10-08), set by Game; without the check (no game), any bed. A common room (set by Game every
    // few seconds: its active players and whether a performer is there) heals 1.25 rest hours an hour, +10% for each
    // other active player up to +30%, or +30% with a performer; a partial rest.
    void setBedRight(std::function<bool(const std::string& id, const std::string& cell)> right) { bedRight_ = std::move(right); }
    bool bedIsTheirs(const Entity& e) const { return inBed(e) && (!bedRight_ || bedRight_(e.id, e.cellId)); }
    struct CommonRoom
    {
        std::set<std::string> active;
        bool performer = false;
    };
    void setCommonRooms(std::map<std::string, CommonRoom> rooms) { commonRooms_ = std::move(rooms); }
    const CommonRoom* commonRoom(const std::string& cell) const;
    double companyFactor(const Entity& e) const;    // 1 alone; up to 1.3 (0 outside a common room).
    double restRate(const Entity& e) const;         // Rest hours an hour where it stands, if still (doc 38, doc 54).
    // Renting (doc 54, 4): a cell's bed tiles, and those of a home nobody of the household sleeps on (spare beds).
    std::vector<std::pair<int, int>> bedTiles(const std::string& cellId) const;
    std::vector<std::pair<int, int>> spareBeds(const std::string& cellId) const;

  private:
    std::map<std::string, CommonRoom> commonRooms_;

  public:
    int fightPace(const Entity& e) const;           // The pace a fighter moves at: theirs, an NPC's run, or a walk.

  private:
    bool playerDoorLocked(const Door& door, const std::string& who = {}) const;
    std::set<std::string> storyOpenDoors_;          // (setStoryOpenDoors: both sides of each.)
    std::vector<std::pair<std::string, std::string>> notices_;
    bool noticesMoved_ = false;                     // (Any of notices_ told of something moved: takeNotices.)
    bool noticesCrime_ = false;                     // (Any told of an incident, a warrant or custody: takeNotices.)
    std::vector<std::vector<std::string>> roadRoutes_;   // Every road between two markets (cells), for wagons and bandits.
    std::vector<std::pair<std::string, std::string>> roadPairs_;   // Its two markets, each road's.
    // Staged trade (doc 79, Phase 4; RatwTradeShow.cpp).
    std::vector<Town> roadMarkets_;
    std::unordered_map<std::string, std::size_t> marketIndex_;     // Cell -> its market in roadMarkets_.
    std::uint64_t tradePointsBuilt_ = 0;                           // (ensureTradePoints counts each time it finds them.)
    std::uint64_t roadMarketsKey_ = ~0ULL, roadMarketsRoster_ = ~0ULL;
    std::int64_t roadMarketsDay_ = -2;
    int roadMarketsRules_ = -1;                                    // (Whether the wagons and the carts run, by the rules.)
    bool campsSeeded_ = false;
    std::map<std::string, std::vector<std::string>> carters_;     // Market -> its carters.
    std::vector<CartEnd> cartEnds_;
    std::unordered_map<std::string, std::string> drivers_;         // Resident -> the caravan it drives.
    void ensureRoadMarkets();
    std::vector<std::pair<std::string, int>> manifestFor(const std::string& from, const std::string& to, int size,
                                                         const std::string& seed) const;
    void postDepartures(std::int64_t today);
    void rollCarts(std::int64_t today);
    int cartsCarrying(const std::string& market, const std::string& good) const;
    void missedCart(const std::string& market, const std::vector<std::string>& goods, const std::string& cause);
    void setOut();
    Caravan* launchCaravan(Caravan c, const Town& from, const Town& to);
    void launchCart(const market::Departure& d);
    void stagedArrival(Caravan& c);
    void roadsMorning(std::int64_t today);
    void raidCargo(Caravan& c, BanditCamp& camp);
    void dropOrphanedRoads();
    // The port (Phase 5; RatwPort.cpp).
    struct DockHand
    {
        std::string market, title;
        bool hauls = false;                         // (Unloads, works a crane, carries: the rest tally and keep the stores.)
        std::string idle;                           // What it is seen at with no ship in, where its title names ships.
    };
    std::vector<Port> ports_;
    std::unordered_map<std::string, DockHand> dockHands_;          // Resident -> its Wharf post.
    std::map<std::string, std::string> shipsIn_;                   // Port -> the ship at its pier ("the Gull").
    std::set<std::string> shipsWorked_;                            // The ports whose hands are at work on a ship in.
    std::map<std::string, std::pair<std::int64_t, std::string>> shipsPosted_;   // Port -> the day and the words last posted.
    bool shipsChanged_ = true;                                     // (The timetable moved since the notices were posted.)
    // The ships the rule stopped today (shipsPerWeek 0: those still due, dropped), kept the day: the rule set back the
    // same day brings back those whose hour is still to come, as they were (tendPort). Not saved: a restart forgets them.
    std::vector<market::Ship> shipsStopped_;
    std::int64_t shipsStoppedDay_ = -1;
    void findPorts(std::map<std::string, std::set<std::string>>& imports);
    void portMorning(std::int64_t today);
    void rollPorts(std::int64_t today);
    void tendPort();
    void rollShips(const Port& port, std::int64_t week, std::int64_t today);
    void shipDocks(market::Ship& ship);
    void shipSails(market::Ship& ship);
    void shipStormbound(market::Ship& ship);
    void shipsAtWork();
    void postShips();
    void dropOrphanedShips();
    void shipLost(market::Ship& ship);              // (A staged event's lost ship: Phase 7.)
    bool shipToBeLost(const market::Ship& ship) const;
    // Staged events and causes (Phase 7; RatwEvents.cpp).
    void eventsMorning(std::int64_t today);
    bool rollEvents(const Town& market, std::int64_t week, std::int64_t today);
    bool makeEvent(const std::string& market, const market::Data::EventKind& kind, std::int64_t day, const std::string& seed,
                   market::StagedEvent& out, std::string& problem) const;
    void tendEvents();
    void tendCauses();
    void eventBegins(market::StagedEvent& e);
    void eventEnds(market::StagedEvent& e, const char* why);
    void pressEvent(const market::StagedEvent& e);
    bool cartHeld(const std::string& farmId, const std::string& market, std::int64_t day) const;
    std::string cityMarket() const;
    void dropOrphanedEvents();
    void holdBoardToCalendar();                     // (At a restore: the Board's days no further ahead than this calendar allows.)
    bool portErrand(const std::string& resident, const ResidentLife& life, std::string& task, std::string& reason,
                    std::string& goalCell, Vec2& goal) const;
    struct RouteBudget;
    void tendRoadFolk();
    void tendCaravan(Caravan& c, Entity& wagon, RoadFolk& f, RouteBudget& budget);
    void tendCamp(BanditCamp& camp, const std::set<std::string>& stage);
    const Town* town(const std::string& id) const;
    void caravanEntered(Caravan& c, const Entity& wagon);
    void caravanArrived(Caravan& c);
    std::string caravanName(const Caravan& c) const;   // "a wagon bound for Coldwater"...
    std::string caravanLook(const Caravan& c) const;   // Its description: its carter, what it carries.
    Entity& addRoadFolk(const std::string& id, const std::string& name, const std::string& description,
                        const std::string& cellId, Vec2 at, const std::string& kind, const std::string& of);
    void removeRoadFolk(const std::string& id);
    bool withCaravan(const std::string& who, const Entity& wagon) const;
    // A carter out of sight whose wagon (or cart) is out of sight too goes as it goes: set beside it, in its cell, with no
    // way of his own (true: done for this pass). Not while it still waits for him at its yard and he is elsewhere.
    bool ridesAlong(Entity& carter, const std::string& goalCell, Vec2 beside);
    Encounter* encounterWith(const std::string& player);
    void endEncounter(const std::string& camp, double spareFor);
    void clearCamp(BanditCamp& camp, const std::string& by);
    void beaten(Entity& player, BanditCamp& camp);
    BanditCamp* campOf(const std::string& banditId);
    void notice(const std::string& player, std::string words, bool moved = false, bool crime = false)
    {
        notices_.push_back({player, std::move(words)});
        noticesMoved_ = noticesMoved_ || moved;
        noticesCrime_ = noticesCrime_ || crime;
    }
    // Injuries (doc 38): who went down in a fight, and who has had their one lasting injury from it.
    struct FightMarks
    {
        std::set<std::string> downed, marked;
    };
    std::map<std::string, FightMarks> fightMarks_;
    void giveLasting(Battle& b, Entity& e, const std::string& cause, const std::string& by, double chance, const Injury* from);
    std::string injuryCause(double downedBase, const std::string& by) const;
    std::string injurerWords(const std::string& by) const;
    std::uint64_t nextInjury_ = 0;
    std::string injuryId() { return "injury-" + std::to_string(std::int64_t(calendarDays_ * 14400)) + "-" + std::to_string(++nextInjury_) + "-"; }
    void residentsTakeWork();
    // Work on the road a resident has taken (a letter to carry, a caravan to guard): where it takes them now,
    // in place of the day's plan. False if they have none, or it waits (for the morning, say).
    // Who has work on the roads (doc 46's speed pass): a resident's taken contracts, by their places in roads_ (in
    // order), remade at each errand pass (indexErrands), so errand() needn't look through all the land's contracts for
    // each resident.
    std::unordered_map<std::string, std::vector<std::size_t>> errandContracts_;
    void indexErrands();
    bool errand(const std::string& resident, const ResidentLife& life, std::string& task, std::string& reason,
                std::string& goalCell, Vec2& goal) const;
    // Walking (onstage) or hopping (offstage) toward a goal, through the cells in between: what residents do to
    // follow their schedules, and what the road folk do.
    struct RouteBudget
    {
        int searches = 0;
        std::size_t expandedBefore = 0;
        int maxSearches = 6;                    // RouteSearchesPerUpdate
        std::size_t maxNodes = 100000;          // RouteNodesPerUpdate
        bool defer = false;                     // Residents denied a search wait in routeWanted_ for a later tick.
    };
    // Residents waiting to plan a route (Docs/Design/30, phase 5): planned a few a tick rather than all at once in a
    // schedule update, so a town setting off never stalls one tick.
    struct RouteWant
    {
        std::string task, goalCell;
        Vec2 target;
    };
    std::map<std::string, RouteWant> routeWanted_;
    std::string routeCursor_;
    void planWantedRoutes();
    // A resident's own spot by a goal others share, and whether someone stands on it now (bodies: step::BodyRadius).
    Vec2 spotNear(const Entity& e, const std::string& goalCell, Vec2 target) const;
    bool spotTaken(const Entity& e, const std::string& cellId, Vec2 spot) const;
    void headFor(Entity& e, const std::string& task, const std::string& goalCell, Vec2 target, RouteBudget& budget);
    std::int64_t marriageWeek_ = -1;
    void tendPromises();
    void tendMarriages();
    // Old age (the user, 2026-10-13): from seventy a resident may die, likelier each year, so the world's people turn
    // over: children are born to take their place (Society::tendCareers). Not those the DM has protected.
    void tendOldAge();
    std::set<std::string> storyTopics_;             // (Doc 86, T6: the story topic's prefixes.)
    std::set<std::string> storySpared_;             // Residents old age passes by while a story spares them (doc 86, C11).
    // An open, walkable tile near (x, y) in a cell that no resident calls home, for someone new to sleep.
    // `given`: tiles handed out already and not yet anyone's home (a pass's arrivals: takeResidentRequests), left out too.
    bool freeSpotNear(const std::string& cellId, double& x, double& y,
                      const std::set<std::pair<std::string, std::pair<int, int>>>* given = nullptr);
    std::int64_t bondHour_ = -1, bondDay_ = -1;     // The last game hour and day bonds were tended.
    void bondsFromEvent(const WorldEvent& event);
    // The society's ledger entries since last time, as events (and so as bonds) now rather than at the next save.
    void absorbJournal();
    void tendBonds();
    CareerWorld careerWorld() const;
    void careerNotes(const std::vector<CareerNote>& notes);
    std::size_t droppedEvents_ = 0;
    bool tiered_ = false, tieredSet_ = false;
    // An offstage NPC's current hop: from where it stands to `to` (in its cell), done at `arriveAt`; a crossing then
    // puts it at `arrival` in `intoCell`. Kept only while the goal it was planned for stays the same.
    struct OffstageLeg
    {
        std::string goalCell;
        Vec2 goal;
        bool crossing = false;
        std::string intoCell;
        Vec2 to, arrival;
        double arriveAt = 0;
        std::vector<Vec2> way;                      // Along the roads (roadWay), from where it set off; empty: straight.
        Vec2 from;
        double setOff = 0;
    };
    std::map<std::string, OffstageLeg> legs_;
    // Each streamed cell's seams (its side of every crossing into a neighbour), kept from the first time it loaded
    // so that offstage NPCs can cross it later without it being in memory.
    std::map<std::string, std::vector<Door>> seamAnchors_;
    std::size_t streamedSeams_ = 0;                 // Seams in doors_ put there by a streamed cell's loading (doorsKey).
    std::set<std::string> stageCells() const;
    // Where an entity is, the cells across its open edges, and those behind doors near it: what it could see,
    // hear or step into soon. The stage is this around every player; streaming keeps it around everyone onstage.
    void nearCells(const Entity& e, std::set<std::string>& out, bool cellToo = true) const;   // (cellToo: its own and seams.)
    std::set<std::string> tierWanted_;              // Tiers: the cells to keep in memory, as of the last update.
    // Each cell's portals other than open-edge seams (doors, stairs): a city cell has thousands of seam records but
    // a few dozen of these. Built on first use; seams come and go with loading but these don't (rebuildFixtureIndex
    // drops them).
    mutable std::map<std::string, std::vector<const Door*>> portalsIn_;
    const std::vector<const Door*>& portalsOf(const std::string& cellId) const;   // (portalsIn_, built on first use.)
    mutable std::map<std::string, std::map<std::pair<long, long>, std::vector<const Door*>>> portalsNear_;   // (By square.)
    // Each cell's portals (seams included) by 2-tile square, for "is anyone at a doorway" (separate()); rebuilt when
    // the cell's door list changes.
    mutable std::map<std::string, std::map<std::pair<long, long>, std::vector<const Door*>>> portalGrid_;
    bool nearPortal(const std::string& cellId, Vec2 p, double within) const;
    void placeOnStage(Entity& e, const std::set<std::string>& stage);
    void moveOffstage(Entity& e, const std::string& task, const std::string& goalCell, Vec2 goal);
    std::vector<Entity*> separateScratch_;          // separate()'s grouping, kept to avoid reallocating each step.
    // separate()'s other scratch, kept likewise: each wolf with its cell's hash (to group by), and a crowd's buckets
    // as (bucket, index) sorted, with where each began the pass.
    std::vector<std::pair<std::size_t, Entity*>> separateKeys_;
    std::vector<Entity*> separateNow_, separateWho_;    // Who pushed at the last step, and in which cells: separateCells_.
    std::vector<std::string> separateCells_;
    std::vector<std::pair<std::uint64_t, std::size_t>> separateBuckets_;
    std::vector<std::uint64_t> separateStart_;
    std::vector<int> separateHead_, separateNext_;  // A crowd's buckets as a grid: each one's first, and each one's next.
    std::map<std::string, Door> doors_;
    // Only closable fixtures can occlude/collide. Hundreds of open authoring
    // seams must not turn each sight-ray sample into a full-world scan.
    using FixtureTiles = std::map<std::pair<int, int>, std::vector<std::string>>;
    std::unordered_map<std::string, FixtureTiles> blockingFixtures_;
    // The same fixtures as doors (pointers into doors_), for blockedByDoor(), asked for at every step of every walker:
    // no looking each door up by its ID there.
    std::unordered_map<std::string, std::map<std::pair<int, int>, std::vector<const Door*>>> blockingDoors_;
    // Each cell's doors by the tile they stand on (doorsIn_'s order kept), for throughDoor(): a walker steps through
    // only a door on the tile just ahead of it, so it needn't look at every door in a busy cell (hundreds in Ridgemere).
    // Built when first wanted; dropped with portalGrid_ whenever the cell's door list changes.
    mutable std::unordered_map<std::string, std::map<std::pair<int, int>, std::vector<Door*>>> doorsAtTile_;
    const std::vector<Door*>* doorsAt(const std::string& cellId, Vec2 p) const;
    // lineOfSight() with the cell and its fixtures already found: a view casts thousands of rays in one cell.
    // fixtureMask, when given, marks the cell's fixture tiles in place of looking each one up in fixtures.
    double clearance(const Cell& cell, const FixtureTiles* fixtures, const std::vector<char>* fixtureMask, Vec2 from,
                     Vec2 to) const;
    // doors_ by the cell they stand in (pointers into doors_; map nodes never move).
    std::map<std::string, std::vector<Door*>> doorsIn_;
    // Adds a just-loaded cell's seams (already in doors_) to the index without rebuilding it (see ensureLoaded()).
    void indexSeams(const std::string& cellId, const std::vector<std::string>& seamIds);
    // For every cell, the first cell to step into on the way to each reachable cell, through unlocked portals.
    // For every cell, the first cell to step into on the way to each reachable cell, through unlocked portals; never
    // through `avoid`, if one is given.
    std::map<std::string, std::string> firstSteps(const std::string& from, const std::string& avoid = {}) const;
    std::map<std::string, std::map<std::string, CellMemory>> memories_;
    // Where tick() last took each player's view for their map memory (see tick()).
    struct ObservedTile
    {
        std::string cellId;
        int x = 0, y = 0;
    };
    std::map<std::string, ObservedTile> lastObserved_;
    // Explicit portal actions wait for posture changes, but are never saved.
    std::map<std::string, std::string> pendingPortals_;
    // A click on visible ground across an outdoor seam continues to that ground after the crossing (in the next
    // cell's coordinates: past its edge too, when the click was round a corner, for a second crossing).
    std::map<std::string, std::pair<std::string, Vec2>> crossClickGoals_;
    // Set while moveTo carries a click on over a seam it has just crossed: a destination by the edge it arrived over is
    // then that spot, not a crossing back (moveTo's "click on a boundary portal").
    bool onwardClick_ = false;
    // A click on the ground round a cell (doc 70): the seam on this side to walk to, the cell it leads into and where
    // to go on to there; or, with no seam, why that ground can't be reached (moveTo).
    struct SeamPlan
    {
        const Door* seam = nullptr;
        std::string next;
        Vec2 onward{-1, -1};
        std::string problem;
    };
    SeamPlan planSeamClick(const Entity& a, const Cell& c, Vec2 local) const;
    std::map<std::string, TravelState> travels_;
    // Map travel (travelToPoint): the coarse way (world tiles, a block's middle each), how far along it the wolf is, and
    // the leg in hand. Never saved.
    struct MapTravel
    {
        std::string targetCell, lastCell;
        Vec2 target{};                              // In the target cell.
        std::vector<Vec2> coarse;                   // World tiles, from where it set out to the goal.
        std::vector<std::size_t> shown;             // The coarse points kept for the maps (simplified), by index.
        std::size_t progress = 0, aim = 0;          // Nearest coarse point; the one the leg makes for.
        int transitions = 0, replans = 0, coarsePlans = 1;
        bool finalLeg = false, nearOnly = false;
        std::string doorAhead;                      // A closed gate the leg stops short of.
        std::size_t pathShown = std::size_t(-1);
    };
    std::map<std::string, MapTravel> mapTravels_;
    // The realm in blocks of TravelBlock tiles a side, for map travel's coarse plan: each outdoor cell's, from its tiles
    // at load (indexRoads), and the realm's grid at each level made from them when first asked (travelGrid). A block's
    // cost is in tenths a tile: a road block 10, open country dearer, 0 a block nothing can cross.
    static constexpr int TravelBlock = 8;
    std::map<std::string, std::vector<std::uint8_t>> travelBlocks_;
    struct TravelGrid
    {
        long x0 = 0, y0 = 0;                        // Blocks.
        int cols = 0, rows = 0;
        std::vector<std::uint8_t> cost;
    };
    mutable std::map<long, TravelGrid> travelGrids_;
    const TravelGrid& travelGrid(double z) const;
    std::vector<Vec2> coarseRoute(double z, Vec2 from, Vec2 to, std::string& problem) const;
    void updateMapTravel(Entity& actor, TravelState& state);
    bool planMapLeg(Entity& actor, TravelState& state, MapTravel& travel, std::string& problem);
    void showMapLine(const Entity& actor, TravelState& state, MapTravel& travel);
    void endMapTravel(Entity& actor, TravelState& state, const std::string& message);
    // Transient route execution bookkeeping; never restored from a save.
    std::map<std::string, std::string> travelLegCells_;
    std::map<std::string, double> travelRetryAt_;
    std::map<std::string, double> pathRetryAt_;     // A resident whose path search failed waits before searching again.
    // Reused path-search buffers: a 256-tile cell's navigation grid has a million nodes, too many to allocate per
    // search. An entry counts only when its stamp is the current search's.
    struct NavScratch
    {
        std::vector<double> g;
        std::vector<int> previous;
        std::vector<std::uint32_t> seen, closed;
        // What a node's footprint stands on, worked out once per search (see findPath): the search in which it
        // was, whether any of it is blocked, whether any of it is a ramp, and its lowest and highest ground.
        std::vector<std::uint32_t> footprintSearch;
        std::vector<std::uint8_t> footprintFlags;
        std::vector<double> footprintLow, footprintHigh;
        std::uint32_t search = 0;
    };
    mutable NavScratch nav_;
    mutable std::size_t searchExpanded_ = 0;       // Nodes the path searches have expanded (a running count).
    // Which tiles of a cell can reach which (by the step rules, doors taken as open): a region number per tile,
    // kept per cell and rebuilt whenever the cell's ground has changed (a checksum of its tiles says so).
    struct Regions
    {
        std::uint64_t checksum = 0;
        std::vector<int> region;
        int main = -1;                              // The largest region: the body of the cell, beside its pockets.
        std::uint64_t checkedTick = 0;              // Ground doesn't change inside a tick: checksummed once a tick.
    };
    mutable std::map<std::string, Regions> regions_;
    std::uint64_t ticks_ = 0;                       // Ticks begun; `ticking_` while one runs.
    // entitiesIn's index. A copy of the world starts with none (its pointers would be into the other world's entities).
    struct CellIndex
    {
        std::unordered_map<std::string, std::vector<const Entity*>> cells;
        std::uint64_t tick = ~0ULL;
        std::size_t size = 0;
        bool dirty = true;
        CellIndex() = default;
        CellIndex(const CellIndex&) {}
        CellIndex& operator=(const CellIndex&)
        {
            cells.clear();
            dirty = true;
            return *this;
        }
    };
    mutable CellIndex index_;
    Parallel parallel_;
    bool ticking_ = false;
    // The cell's region map, validated once a tick (outside a tick, on every call: it checksums every tile); null for
    // a cell without tiles.
    const std::vector<int>* regionMap(const Cell& cell) const;
    int regionAt(const Cell& cell, Vec2 point) const;
    int mainRegion(const Cell& cell) const;         // -1 without tiles.
    struct TravelProgress
    {
        Vec2 position;
        double checkedAt = 0;
        int stagnant = 0, transitions = 0;
    };
    std::map<std::string, TravelProgress> travelProgress_;
    bool issuingTravel_ = false;
    double time_ = 0.0;
    double clockOffsetHours_ = 12.0;
    double calendarDays_ = .5;
    std::int64_t climateSlot_ = -1;
    std::vector<WeatherSystem> systems_, fronts_;
    std::int64_t fieldStamp_ = std::numeric_limits<std::int64_t>::min();
    std::uint64_t frontNext_ = 1;
    void refreshWeatherField(bool force = false);
    WeatherSample sampleField(double x, double y) const;
    WeatherSample weatherAt(const Cell& c, Vec2 at) const;
    // cells_ by id, for cell(): built on the main thread (indexCells) and used only while it is this World's and
    // cells_ has as many as it was built over (else cells_ itself). Not copied with the World.
    struct CellsById
    {
        const World* owner = nullptr;
        std::size_t size = 0;
        std::unordered_map<std::string, Cell*> at;
        CellsById() = default;
        CellsById(const CellsById&) {}
        CellsById& operator=(const CellsById&)
        {
            owner = nullptr;
            at.clear();
            return *this;
        }
    } cellsById_;
    void indexCells();
    // Climates (the user, 2026-10-12: weather fit for each region, changing gradually between them). What each outdoor
    // cell's ground is (shares of its land under snow and ice, marsh, and sand; read with the roads, indexRoads), each
    // cell's climate (from its usual weather and its ground), and how warm the land is everywhere: each cell's warmth
    // blended across the cells' edges, on a grid of WarmthStep tiles.
    std::map<std::string, CellGround> grounds_;
    std::map<std::string, int> climates_;           // Cell -> climate (RatwWeather.cpp).
    struct WarmthGrid
    {
        double x0 = 0, y0 = 0;
        int cols = 0, rows = 0;
        std::vector<float> values;
        std::vector<float> dry;                     // The share of arid country about each point (drynessAt).
    } warmth_;
    std::size_t climatesFor_ = std::size_t(-1);     // How many cells the climates were worked out for.
    void mapClimates();
    Society society_;
    bool restoredStaged_ = false;
    double scheduleAccumulator_ = 0.0;
    std::string spawnCell_ = "tavern";
    Vec2 spawnPosition_{16.5, 12.5};
    bool customWorld_ = false;
    std::string herbCell_ = "exterior";
    Vec2 herbPatch_{17.5, 7.5};
    std::vector<Landmark> landmarks_;
    std::vector<WorldContainer> containers_;
    struct WolfTrailSample
    {
        std::string cellId;
        double x = 0, y = 0, at = 0;
    };
    std::unordered_map<std::string, std::deque<WolfTrailSample>> wolfTrails_;
    double trailSampleAt_ = 0.0;
    std::map<std::string, std::size_t> landmarkIndex_;
    // Movement from `from` (nullptr: level ground at height 0). Heights are half-tile steps: a
    // half step is free, a full step needs a slope or stairs on either side, anything more is a ledge.
    bool passable(const std::string& cellId, Vec2 p, const Tile* from = nullptr) const;
    // Someone could stand at p, on its own tile's ground, at whatever height that is. (passable() with no `from` asks
    // about stepping up from height 0, which rules out any ground above or below it.)
    bool standable(const std::string& cellId, Vec2 p) const;
    // One fighter's step from tile (x, y) to (nx, ny) of a cell: standable there, and no ledge between.
    bool stepBetween(const std::string& cellId, int x, int y, int nx, int ny) const;
    bool visiblePoint(const Entity& observer, Vec2 point) const;
    bool visiblePoint(const Entity& observer, Vec2 point, double range) const;
    bool visiblePortal(const Entity& observer, const Door& door) const;
    // What a player's screen shows of the cells beside its own (doc 70, "Sight across seams"; doc 80): the screen's
    // rectangle in its own cell's coordinates (so it may start below 0), 1 for each tile of it. Empty while the whole
    // screen lies in its own cell.
    struct Beyond
    {
        int x0 = 0, y0 = 0, width = 0, height = 0;
        std::vector<char> visible;
        bool at(int x, int y) const
        {
            return x >= x0 && y >= y0 && x < x0 + width && y < y0 + height && visible[std::size_t((y - y0) * width + (x - x0))];
        }
    };
    // The tiles of the observer's cell on its screen (1 = shown; doc 80: no line of sight, no range, no light). With
    // `beyond`, also the part of the screen past the cell's edges.
    std::vector<char> screenMask(const Entity& observer, const Cell& cell, Beyond* beyond = nullptr) const;
    // Whether the ground round the observer's cell is shown (the band, fringeOf): outdoors with cells beside it, and
    // the wolf within Fringe::Near of an edge.
    bool bandShown(const Entity& observer, const Cell& cell) const;
    // The outdoor cells at the same level whose ground lies within Fringe::Band of each outdoor cell's edges, and where
    // their (0, 0) is in its tiles; made with the fixture index (rebuildFixtureIndex) and as a cell is put in by hand,
    // so the threads building views only read it.
    struct Beside
    {
        std::string id;
        int dx = 0, dy = 0;
    };
    std::map<std::string, std::vector<Beside>> besideIndex_;
    void indexBeside();
    void indexBeside(const std::string& cellId);
    const std::vector<Beside>& besideCells(const std::string& cellId) const;
    std::shared_ptr<const Fringe> fringeOf(const Entity& observer, const Cell& cell, const Beyond& beyond) const;
    // Whether the band round the observer's cell (fringeOf) carries the cell beside it at (dx, dy), `width` x `height`:
    // the observer is near an edge of its own and its screen reaches that cell.
    static bool inBand(const Entity& observer, const Cell& cell, int dx, int dy, int width, int height);
    // The places beside each player's own as its World Map last had them (snapshot's worldMap), by place: while it is
    // near one, what it sees there goes out in the band, as row edits, and the place's own entry (its whole picture,
    // 64 KB and more, sent whole whenever it changes) is kept as it was; it is given afresh once the wolf moves away
    // or into another place (doc 70).
    struct MapHeld
    {
        using Glyphs = std::map<std::string, std::vector<char>>;
        std::string cellId;                  // The player's own place when these were kept.
        Glyphs glyphs;                       // What its World Map shows of each, unseen tiles blank.
    };
    std::map<std::string, MapHeld> mapHeld_;
    // Each player's view, kept until something that shapes it changes: the cell, the tile they stand on, a door
    // opening or closing there, or a cell beside it loading or going. `fresh` says whether it was just recomputed.
    // (`range`, how far they can see, is no longer part of it: doc 80.)
    struct View
    {
        std::string cellId;
        long long x = 0, y = 0, range = 0;
        std::uint64_t doors = 0, tiles = 0, beside = 0;
        std::vector<char> visible;
        Beyond beyond;
        bool remembered = false;            // Whether observe() has put this view into the map memory yet.
        std::shared_ptr<const Fringe> fringe;   // The ground round the cell as last sent (snapshot), until this changes.
        bool fringeReady = false;
    };
    mutable std::map<std::string, View> views_;
    const std::vector<char>& viewOf(const Entity& observer, const Cell& cell, bool* fresh = nullptr) const;
    // The cache key viewOf() compares (everything but the tiles seen).
    View viewKey(const Entity& observer, const Cell& cell) const;
    std::vector<Vec2> findPath(const Entity& actor, Vec2 goal, bool allowClosed = false) const;
    std::vector<Vec2> searchPath(const Entity& actor, Vec2 goal, bool allowClosed) const;   // findPath, uncached.
    // searchPath's checks before the search: false when no route can exist; else the closed doors' tiles, for astar.
    bool searchable(const Entity& actor, Vec2 goal, bool allowClosed, std::vector<char>& closedTiles) const;
    struct NavScratch;
    static std::vector<Vec2> astar(const Cell& cell, Vec2 origin, Vec2 goal, bool allowClosed, const std::vector<char>& closedTiles,
                                   NavScratch& nav, std::size_t& expanded);
    // The same search on whole tiles, a step off the road counting dearer (routeWeight): an NPC's long walk outdoors.
    // Empty where it finds no way (astar then searches as ever).
    static std::vector<Vec2> roadAstar(const Cell& cell, Vec2 origin, Vec2 goal, bool allowClosed,
                                       const std::vector<char>& closedTiles, NavScratch& nav, std::size_t& expanded);
    // Paths already found, by everything a search depends on: the cell, its ground (the region checksum), which of
    // its doors are closed, the exact start and goal, and whether closed doors may be passed. Residents walk the same
    // ways every day (home, work, the shop); a repeat is a lookup. The same inputs always give the same path.
    struct PathKey
    {
        std::string cellId;
        double startX, startY, goalX, goalY;
        bool allowClosed;
        std::uint64_t ground, closed;
        bool roads = false;                         // Planned keeping to the roads (roadWalk).
        bool operator<(const PathKey& o) const
        {
            return std::tie(cellId, startX, startY, goalX, goalY, allowClosed, ground, closed, roads) <
                   std::tie(o.cellId, o.startX, o.startY, o.goalX, o.goalY, o.allowClosed, o.ground, o.closed, o.roads);
        }
    };
    static constexpr std::size_t PathsKept = 16384;
    mutable std::map<PathKey, std::vector<Vec2>> pathCache_;
    mutable std::size_t pathHits_ = 0, pathMisses_ = 0;
    // The route thread (setRoutesOffThread): findPath, asked from a resident's seek (routeAsync_), hands a missing
    // route to it and says so in routePending_; takeRoutes() puts what it found in the path cache at the start of a tick.
    class RouteWorker;
    struct RouteWorkerSlot
    {
        std::shared_ptr<RouteWorker> worker;
        std::set<PathKey> requested;            // Handed over and not yet back.
        std::map<std::string, PathKey> waiting; // Resident → the route they wait for (skipped until it's back).
        PathKey last;                           // The route findPath last handed over or found waiting.
        RouteWorkerSlot() = default;
        RouteWorkerSlot(const RouteWorkerSlot&) {}
        RouteWorkerSlot& operator=(const RouteWorkerSlot&) { return *this; }
    };
    mutable RouteWorkerSlot routes_;
    mutable bool routeAsync_ = false, routePending_ = false;
    bool deterministic_ = false;
    bool profiling_ = true;                         // (setProfiling.)
    // The ground of each cell as the route thread reads it: a copy, kept while the ground (its checksum) is unchanged.
    mutable std::map<std::string, std::pair<std::uint64_t, std::shared_ptr<const Cell>>> routeCells_;
    void takeRoutes();
    void integrate(Entity& actor, double dt);
    // A walker held by others' bodies, getting no nearer the next turn of its path: on past the turn, or aside.
    void heldOff(Entity& actor);
    void updateStamina(Entity& actor, double dt, double movedTime);
    void updateTravel(Entity& actor);
    void prepareMovement(Entity& actor);
    void transition(Entity& actor, const Door& door);
    // Through a door or over a cell's edge, if walking from where `actor` stands toward `proposed` leads there.
    bool throughDoor(Entity& actor, const Cell& c, Vec2 direction, Vec2 proposed, double travel, double speed, double& movedTime);
    void updateSchedules();
    // The schedules pass as a chain of stages (doc 31, Phase 5): the society's half hour, bonds, roads, crime, then
    // each resident's errand, then what streaming keeps. continueSchedules() runs stages in order until `budgetMs` is
    // spent (a stage is never cut short, but the errands go a resident at a time) and says whether the chain is done;
    // the rest wait for the next step. In a small world the whole chain fits in one step, as before.
    bool continueSchedules(double budgetMs);
    static constexpr double ScheduleBudgetMs = 3;
    int scheduleStage_ = -1;                        // The next stage of the chain under way; -1 for none.
    std::string errandCursor_;                      // The last resident whose errand was seen to.
    std::set<std::string> errandStage_;             // The cells on stage for this chain (tiered).
    void separate(double dt);
    void createDemo();
    void rebuildFixtureIndex();
    bool blockedByDoor(const std::string& cellId, Vec2 point) const;
    bool inDoorway(const std::string& cellId, Vec2 point) const;   // (A door's tile, open or shut.)
    bool npcKnowsMaverickName(const std::string& npcId, const std::string& maverickId) const;
    std::string cellLabel(const std::string& cellId) const;
    WardenHuntState wardenHunt_;
    void spawnTrailQuarry(TrailCase& c);
    Result resolveTrailCaseSuccess(TrailCase& c, const std::string& playerId, const std::string& resolutionSummary,
                                   const std::vector<std::string>& party = {});
    TrailHuntState trailHunt_;

    class WalkingGrid;                                      // A cell as walking (RatwStep.h) sees it.
};

Tile tileFromGlyph(char glyph); // Terrain rules shared by built-in and authored cells.
const TerrainInfo* terrainInfo(char code); // Null for a code the catalog does not know.
// A road to keep to: a tile the terrain catalog marks a way (roads, streets, paths, flagstones, bridges; the user,
// 2026-10-12: whatever is laid as a way is what NPCs prefer, with nothing more to do). World::indexRoads, roadAstar.
bool roadTerrain(char code);
// What a step on a tile costs an NPC planning a long walk (World::roadAstar, the road maps): its own cost on a road or
// made ground, and OffRoad times it on open country (any ground dearer than a floor), so a way along the road wins over
// one straight across the fields unless the road goes far out of the way.
constexpr double OffRoad = 1.8;
// A player's map travel (World::travelToPoint) keeps to the roads harder than that: every step off a road, on any
// ground, counts this many times its cost.
constexpr double MapTravelOffRoad = 2.4;
double routeWeight(char code, double cost);
const std::vector<TerrainInfo>& terrainCatalog();
const char* weatherName(Weather value);
bool parseWeather(const std::string& name, Weather& out); // False for an unknown name; `out` is then unchanged.
// How strong a weather system is at a point on a calendar day: 0 outside its reach or its life (RatwWeather.cpp).
double weatherStrengthAt(const WeatherSystem& system, double x, double y, double day);
const char* knowledgeName(Knowledge value);
const char* voiceName(Voice value);
const char* paceName(int pace);
double paceSpeed(const Entity& actor); // Flat-terrain speed before weather/posture.
int effectivePace(const Entity& actor);
double ageVisionFactor(const Entity& actor);
double ageHearingFactor(const Entity& actor);
double effectiveDexterity(const Entity& actor);
int advanceAge(Entity& actor, double absoluteDay); // Idempotent annual rewards and pending birthday notification.

} // namespace ratw
