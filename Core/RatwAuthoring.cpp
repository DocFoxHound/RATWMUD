#include "RatwWorld.h"
#include "RatwJsonDoc.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iterator>
#include <set>
#include <sstream>
#include <string_view>
#include <tuple>

namespace ratw
{
namespace
{
namespace fs = std::filesystem;
constexpr std::size_t MaxCells = 256, MaxDoors = 65536, MaxTiles = 262144;
// A manifest line at most; the overrides line's JSON may be longer (doc 79, 14; migration 0061's own bound).
constexpr std::size_t LineMost = 16384, OverridesMost = 65536 + 10;
// The economy's records, which are skipped with a warning rather than refused (doc 79, 14), the old economy's too.
bool economyRecord(std::string_view kind)
{
    for (const char* k : {"economy", "loop", "season", "service", "rule", "overrides", "band", "store", "nostore", "subsidy",
                          "comforts", "countryoff", "farms", "farmarea", "farm"})
        if (kind == k)
            return true;
    return false;
}
// Whether a line leaves a quoted field open (an odd count of quotes, a backslash escaping the next character, as
// std::quoted): a rule's, a service's or a season's name with a line break in it splits its record over two lines or
// more (doc 79, Phase 9's last repair; migration 0061 never prints such a name, a world file written otherwise may).
bool leavesQuoteOpen(std::string_view line)
{
    bool open = false;
    for (std::size_t i = 0; i < line.size(); ++i)
    {
        if (line[i] == '\\')
            ++i;
        else if (line[i] == '"')
            open = !open;
    }
    return open;
}
bool namedEconomyRecord(std::string_view kind) { return kind == "rule" || kind == "service" || kind == "season"; }
constexpr std::size_t SplitMost = 8;            // The lines a split record's tail is looked for, at most.
// A streamed world (RATW_WORLD 3) names its cells with "area" records and loads their tiles on demand.
constexpr std::size_t MaxAreas = 4000000;
bool identifier(const std::string& text, std::size_t limit)
{
    return !text.empty() && text.size() <= limit && text.front() >= 'a' && text.front() <= 'z' &&
           std::all_of(text.begin(), text.end(),
                       [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; });
}
bool displayName(const std::string& value)
{
    std::size_t index = 0, count = 0; bool visible = false;
    while (index < value.size())
    {
        const auto lead = static_cast<unsigned char>(value[index++]);
        unsigned cp = lead, minimum = 0; int extra = 0;
        if (lead >= 0xc2 && lead <= 0xdf) { cp = lead & 0x1f; extra = 1; minimum = 0x80; }
        else if (lead >= 0xe0 && lead <= 0xef) { cp = lead & 0x0f; extra = 2; minimum = 0x800; }
        else if (lead >= 0xf0 && lead <= 0xf4) { cp = lead & 0x07; extra = 3; minimum = 0x10000; }
        else if (lead >= 0x80) return false;
        for (int n = 0; n < extra; ++n)
        {
            if (index >= value.size()) return false;
            const auto next = static_cast<unsigned char>(value[index++]);
            if ((next & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (next & 0x3f);
        }
        if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff) || cp < 32 || cp == 127 || ++count > 120) return false;
        const bool space = cp == 32 || cp == 0x85 || cp == 0xa0 || cp == 0x1680 ||
            (cp >= 0x2000 && cp <= 0x200a) || cp == 0x2028 || cp == 0x2029 || cp == 0x202f ||
            cp == 0x205f || cp == 0x3000 || cp == 0xfeff;
        visible |= !space;
    }
    return visible;
}
bool quoted(std::istringstream& input, std::string& value)
{
    input >> std::ws;
    if (input.peek() != '"')
        return false;
    input >> std::quoted(value);
    return bool(input) &&
           std::none_of(value.begin(), value.end(), [](unsigned char ch) { return ch < 32 || ch == 127; });
}
bool end(std::istringstream& input)
{
    return bool(input) && (input >> std::ws).eof();
}
bool flag(int value)
{
    return value == 0 || value == 1;
}
bool center(const Cell& cell, Vec2 p)
{
    return std::isfinite(p.x) && std::isfinite(p.y) && p.x >= .5 && p.y >= .5 && p.x <= cell.width - .5 &&
           p.y <= cell.height - .5 && std::abs(p.x - std::floor(p.x) - .5) < 1e-8 &&
           std::abs(p.y - std::floor(p.y) - .5) < 1e-8;
}
bool near(double a, double b)
{
    return std::abs(a - b) < 1e-8;
}
bool same(Vec2 a, Vec2 b)
{
    return near(a.x, b.x) && near(a.y, b.y);
}
char opposite(char edge)
{
    switch (edge)
    {
    case 'N':
        return 'S';
    case 'S':
        return 'N';
    case 'E':
        return 'W';
    case 'W':
        return 'E';
    default:
        return '-';
    }
}
bool onEdge(const Cell& cell, const Door& door)
{
    return door.edge == 'N'   ? near(door.position.y, .5)
           : door.edge == 'S' ? near(door.position.y, cell.height - .5)
           : door.edge == 'W' ? near(door.position.x, .5)
           : door.edge == 'E' ? near(door.position.x, cell.width - .5)
                              : false;
}
// One "door" record after its keyword, as the manifest (and a streamed cell's seams) write it.
bool parseDoor(std::istringstream& fields, Door& door)
{
    int open = -1, locked = -1, boundary = -1, passage = -1;
    std::string edge;
    if (!quoted(fields, door.id) || !quoted(fields, door.name) || !quoted(fields, door.cellId))
        return false;
    fields >> door.position.x >> door.position.y;
    if (!quoted(fields, door.targetCell))
        return false;
    fields >> door.arrival.x >> door.arrival.y;
    if (!quoted(fields, door.linkedDoor))
        return false;
    fields >> open >> locked >> boundary >> passage;
    if (!quoted(fields, edge) || !end(fields) || !identifier(door.id, 160) || !identifier(door.cellId, 48) ||
        !identifier(door.targetCell, 48) || !identifier(door.linkedDoor, 160) || door.name.empty() ||
        door.name.size() > 512 || !flag(open) || !flag(locked) || !flag(boundary) || !flag(passage) ||
        edge.size() != 1 || std::string("NESW-").find(edge[0]) == std::string::npos)
        return false;
    door.open = open == 1;
    door.locked = locked == 1;
    door.boundary = boundary == 1;
    door.passage = passage == 1;
    door.edge = edge[0];
    door.portal = true;
    return true;
}
bool contained(const fs::path& root, const fs::path& path)
{
    auto filePart = path.begin();
    for (auto rootPart = root.begin(); rootPart != root.end(); ++rootPart, ++filePart)
        if (filePart == path.end() || *rootPart != *filePart)
            return false;
    return filePart != path.end();
}
// The economy's records (doc 79, 14; Phase 9): read leniently (one that won't do is skipped with a warning, never a
// refusal), by the world's manifest and, alone, by economy.sync (World::readEconomy: no resident read again).
struct EconomyRecords
{
    AuthoredRoster& roster;
    std::function<void(const std::string&)> warn;
    bool economy = false, loop = false, overrides = false, causeOverridden = false;

    // True when `command` is an economy record (read, or skipped with a warning); a `band` record is the resident's.
    bool read(const std::string& command, std::istringstream& fields)
    {
        if (command == "economy")
        {
            // The treasury and its stores to begin with: "economy T SH SM" once (since migration 0061; an older line's two
            // more numbers, the daily herbs and meals the capital's caravans once carried, are read past: doc 66, Phase 5).
            // Clamped; a malformed or second line skipped.
            long long n[5] = {-1, -1, -1, 0, 0};
            fields >> n[0] >> n[1] >> n[2];
            bool done = end(fields);
            if (!done && fields)
            {
                fields >> n[3] >> n[4];
                done = end(fields);
            }
            if (economy)
                warn("a second economy record skipped");
            else if (!done)
                warn("a malformed economy record skipped");
            else
            {
                auto& e = roster.economy;
                e.treasury = std::clamp<long long>(n[0], 0, 1000000);
                e.storeHerbs = int(std::clamp<long long>(n[1], 0, 10000));
                e.storeMeals = int(std::clamp<long long>(n[2], 0, 10000));
                economy = true;
            }
        }
        else if (command == "loop")
        {
            // The city's loop's record (doc 68, 9): "loop needs on|off ..." once. Of it only the needs stay (doc 79, 14); the
            // rest (the Country, reserve, toll, carriage, wages) is read past. A malformed or second line skipped.
            std::string word, needs;
            fields >> word >> needs;
            if (loop)
                warn("a second loop record skipped");
            else if (word != "needs" || (needs != "on" && needs != "off"))
                warn("a malformed loop record skipped");
            else
            {
                roster.economy.needsPaused = needs == "off";
                loop = true;
            }
        }
        else if (command == "store" || command == "subsidy" || command == "comforts" || command == "farms" || command == "farmarea" ||
                 command == "farm" || command == "countryoff" || command == "nostore")
        {
            // The old economy's records (the store room, the subsidies, the comforts, the farms' money, the Country's goods,
            // doc 79, 14): skipped, never a refusal, so a world written before the staged economy still loads.
        }
        else if (command == "rule")
        {
            // A rule as this world has it (migration 0058): rule "<name>" N. Lenient (doc 79, 14): a name items::Rules no
            // longer has (the old economy's) or a malformed value is skipped, a value out of range clamped (the slider's
            // target to its step of 5), a second record of a name ignored. And the slider's cause (Phase 9), the one rule
            // that is words: rule "prosperityCause" "<words>" (or its bare words, as 0060's manifest prints them); the
            // overrides line's wins over it.
            std::string name;
            if (!quoted(fields, name))
                warn("a malformed rule record skipped");
            else if (name == "prosperityCause")
            {
                std::string words;
                fields >> std::ws;
                if (fields.peek() == '"')
                {
                    if (!quoted(fields, words) || !end(fields))
                        words.clear();
                }
                else
                    std::getline(fields, words);
                while (!words.empty() && words.back() == ' ')
                    words.pop_back();
                if (!market::plainWords(words, 80))
                    warn("the rule prosperityCause skipped: not plain words of 80 bytes at most");
                else if (!causeOverridden && !roster.economy.overrides.causeSet)
                {
                    roster.economy.overrides.cause = words;
                    roster.economy.overrides.causeSet = true;
                }
            }
            else
            {
                long long value = 0;
                fields >> value;
                const auto* info = items::ruleInfo(name);
                if (!info)
                    warn("the rule " + name + " skipped: the game has no such rule");
                else if (!fields || !end(fields))
                    warn("the rule " + name + " skipped: not a whole number");
                else
                {
                    int v = int(std::clamp<long long>(value, info->low, info->high));
                    if (name == "prosperity")
                        v = int(std::lround(double(v) / 5.)) * 5;
                    if (!roster.economy.rules.emplace(name, v).second)
                        warn("a second rule " + name + " ignored");
                }
            }
        }
        else if (command == "service")
        {
            // A city service as this world has it (doc 68, Progress, "First fixes"; migration 0058), once a service:
            // service "<id>" on|off price N every DAYS, clamped. One Data/Economy/market.json no longer lists is kept and
            // does nothing; a malformed line is skipped, a second of an id ignored.
            std::string id, onOff, w[2];
            long long price = -1, every = -1;
            if (!quoted(fields, id) || !identifier(id, 48))
                warn("a malformed service record skipped");
            else if (fields >> onOff >> w[0] >> price >> w[1] >> every;
                     !fields || !end(fields) || (onOff != "on" && onOff != "off") || w[0] != "price" || w[1] != "every")
                warn("the service " + id + " skipped: malformed");
            else if (!roster.economy.services
                          .emplace(id, EconomySpec::Service{onOff == "on", int(std::clamp<long long>(price, 1, 100000)),
                                                            int(std::clamp<long long>(every, 1, 3650))})
                          .second)
                warn("a second service " + id + " ignored");
        }
        else if (command == "season")
        {
            // A season group as this world has it (doc 68, Progress, "Seasons"; migration 0057), once a group: since 0061
            // season "<group>" price SP SU AU WI shelf SP SU AU WI (percent by season); an older line's supply and normal
            // (even printed empty, as 0060's manifest printed a group without them) are read past. Clamped: price 10-1000,
            // shelf 0-1000. A group Data/Economy/market.json no longer has is kept and does nothing; a malformed line is
            // skipped, a second of a group ignored.
            std::string group;
            if (!quoted(fields, group) || !identifier(group, 40))
                warn("a malformed season record skipped");
            else
            {
                std::map<std::string, std::vector<double>> parts;
                std::string word, key;
                bool bad = false;
                while (fields >> word)
                {
                    if (word == "supply" || word == "price" || word == "shelf" || word == "normal")
                    {
                        if (parts.count(word))
                            bad = true;
                        key = word;
                        parts[key];
                        continue;
                    }
                    char* stop = nullptr;
                    const double v = std::strtod(word.c_str(), &stop);
                    if (key.empty() || *stop || !std::isfinite(v))
                    {
                        bad = true;
                        break;
                    }
                    parts[key].push_back(v);
                }
                EconomySpec::Season season;
                const auto four = [&](const char* k, std::array<int, 4>& into, int low, int high) {
                    const auto found = parts.find(k);
                    if (found == parts.end() || found->second.size() != 4)
                        return false;
                    for (std::size_t i = 0; i < 4; ++i)
                        into[i] = int(std::lround(std::clamp(found->second[i], double(low), double(high))));   // (1e30: high.)
                    return true;
                };
                if (bad || !four("price", season.price, 10, 1000) || !four("shelf", season.shelf, 0, 1000))
                    warn("the season " + group + " skipped: malformed");
                else if (!roster.economy.seasons.emplace(group, season).second)
                    warn("a second season " + group + " ignored");
            }
        }
        else if (command == "overrides")
        {
            // A host's overrides (doc 79, 12; Phase 9; migration 0061): one JSON object of live.economy.rules' words and
            // tables (prosperityCause, neverImported, status, market), 65536 bytes at most. Bad JSON skipped, unknown keys
            // skipped, a second line ignored; its cause wins over a rule record's. Society::adoptOverrides checks the rest.
            std::string text;
            std::getline(fields >> std::ws, text);
            json::Value v;
            std::string problem;
            if (overrides)
                warn("a second overrides record ignored");
            else if (!json::parse(text, v, problem) || !v.isObject())
                warn("the overrides record skipped: not a JSON object" + (problem.empty() ? std::string() : " (" + problem + ")"));
            else
            {
                overrides = true;
                auto& o = roster.economy.overrides;
                for (const auto& [key, value] : v.fields())
                {
                    if (key == "prosperityCause")
                    {
                        if (const auto words = value.asString({}); value.isString() && (words.empty() || market::plainWords(words, 80)))
                            o.cause = words, o.causeSet = true, causeOverridden = true;
                        else
                            warn("overrides: prosperityCause skipped: not plain words of 80 bytes at most");
                    }
                    else if (key == "neverImported")
                    {
                        if (!value.isArray())
                        {
                            warn("overrides: neverImported skipped: not a list");
                            continue;
                        }
                        o.neverImported.clear();
                        for (const auto& g : value.items())
                            if (g.isString())
                                o.neverImported.push_back(g.asString());
                        o.neverSet = true;
                    }
                    else if (key == "status" || key == "market")
                    {
                        if (!value.isObject())
                            warn("overrides: " + key + " skipped: not an object");
                        else
                            (key == "status" ? o.status : o.market) = value;
                    }
                    else
                        warn("overrides: " + key + " skipped: unknown");
                }
            }
        }
        else
            return false;
        return true;
    }
};
// Rigid 90° clockwise rotation helpers for aligning indoor building layouts to match their exterior street door wall.
void rotatePointCW(Vec2& p, int w, int h, int steps)
{
    steps = ((steps % 4) + 4) % 4;
    if (steps == 1)
        p = {double(h) - p.y, p.x};
    else if (steps == 2)
        p = {double(w) - p.x, double(h) - p.y};
    else if (steps == 3)
        p = {p.y, double(w) - p.x};
}

void rotateSpotCW(Spot& s, int w, int h, int steps)
{
    Vec2 p{s.x, s.y};
    rotatePointCW(p, w, h, steps);
    s.x = p.x;
    s.y = p.y;
}

void rotateCellTilesCW(Cell& c, int steps)
{
    steps = ((steps % 4) + 4) % 4;
    if (steps == 0)
        return;
    const int w = c.width, h = c.height;
    const int nw = (steps % 2 == 1) ? h : w;
    const int nh = (steps % 2 == 1) ? w : h;
    if (c.tiles.size() == std::size_t(w) * std::size_t(h) && w > 0 && h > 0)
    {
        std::vector<Tile> out(std::size_t(nw) * std::size_t(nh));
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                int nx = x, ny = y;
                if (steps == 1)
                {
                    nx = h - 1 - y;
                    ny = x;
                }
                else if (steps == 2)
                {
                    nx = w - 1 - x;
                    ny = h - 1 - y;
                }
                else if (steps == 3)
                {
                    nx = y;
                    ny = w - 1 - x;
                }
                out[std::size_t(ny) * std::size_t(nw) + std::size_t(nx)] = c.tiles[std::size_t(y) * std::size_t(w) + std::size_t(x)];
            }
        }
        c.tiles = std::move(out);
    }
    c.width = nw;
    c.height = nh;
}

// Wall index: 0=N, 1=E, 2=S, 3=W (clockwise order so rotating 90° CW is simply (w + steps) % 4).
int nearestWallIndex(int w, int h, double x, double y)
{
    const int ix = int(std::floor(x)), iy = int(std::floor(y));
    const int dN = std::max(0, iy);
    const int dS = std::max(0, h - 1 - iy);
    const int dW = std::max(0, ix);
    const int dE = std::max(0, w - 1 - ix);
    int best = 0, bestD = dN;
    if (dE < bestD) { best = 1; bestD = dE; }
    if (dS < bestD) { best = 2; bestD = dS; }
    if (dW < bestD) { best = 3; bestD = dW; }
    return best;
}

// Expected interior wall when entering an outdoor door whose outward linked arrival sits on the street beside it.
int expectedInteriorWall(const Door& extDoor, const Door& linkedIntDoor)
{
    const double dx = extDoor.position.x - linkedIntDoor.arrival.x;
    const double dy = extDoor.position.y - linkedIntDoor.arrival.y;
    if (std::abs(dx) < 0.2 && std::abs(dy) < 0.2)
        return -1;
    // Walking NORTH into a building (dy < 0) enters through its SOUTH wall (2).
    // Walking SOUTH into a building (dy > 0) enters through its NORTH wall (0).
    // Walking EAST into a building (dx > 0) enters through its WEST wall (3).
    // Walking WEST into a building (dx < 0) enters through its EAST wall (1).
    if (std::abs(dx) >= std::abs(dy))
        return dx > 0 ? 3 : 1;
    return dy > 0 ? 0 : 2;
}
} // namespace

Result World::ensureLoaded(const std::string& cellId)
{
    auto found = cells_.find(cellId);
    if (found == cells_.end())
        return {false, "Unknown cell.", cellId};
    if (found->second.loaded)
        return {true, "Cell already loaded.", cellId};
    if (!source_.load)
        return {false, "No source for streamed cells.", cellId};
    // As read and parsed when last loaded, where it is still kept (parsed_); else afresh, and kept.
    constexpr std::size_t CellsKept = 32, TilesKept = std::size_t(1) << 21;
    std::string seams;
    Cell full;
    auto& kept = parsed_.kept;
    const auto known = std::find_if(kept.begin(), kept.end(), [&](const auto& k) { return k.id == cellId; });
    if (known != kept.end())
    {
        known->used = ++parsed_.uses;
        seams = known->seams;
        full = known->cell;
    }
    else
    {
        std::string text;
        const auto problem = source_.load(cellId, text, seams);
        if (!problem.empty())
            return {false, problem, cellId};
        std::istringstream input(text);
        const auto read = parseCell(input, cellId, full, false);
        if (!read.ok)
            return read;
        if (const auto rotIt = cellRotations_.find(cellId); rotIt != cellRotations_.end() && rotIt->second != 0)
            rotateCellTilesCW(full, rotIt->second);
        std::size_t tiles = full.tiles.size();
        for (const auto& k : kept)
            tiles += k.cell.tiles.size();
        while (!kept.empty() && (kept.size() >= CellsKept || tiles > TilesKept))
        {
            const auto oldest = std::min_element(kept.begin(), kept.end(), [](const auto& a, const auto& b) { return a.used < b.used; });
            tiles -= oldest->cell.tiles.size();
            kept.erase(oldest);
        }
        if (tiles <= TilesKept)
            kept.push_back({cellId, seams, full, ++parsed_.uses});
    }
    auto& area = found->second;
    if (full.id != cellId || full.width != area.width || full.height != area.height)
        return {false, "A streamed cell disagrees with its header.", cellId};
    // Seams: this cell's side of each open boundary, checked against its own tiles and the far cell's header.
    std::vector<Door> sides;
    std::istringstream lines(seams);
    std::string line;
    while (std::getline(lines, line))
    {
        if (line.empty())
            continue;
        std::istringstream fields(line);
        std::string command;
        fields >> command;
        Door d;
        if (command != "door" || !parseDoor(fields, d) || d.cellId != cellId || !d.passage || !d.boundary || !d.open ||
            d.locked || doors_.count(d.id))
            return {false, "Invalid seam in a streamed cell.", cellId};
        const auto* far = cell(d.targetCell);
        const auto* tile = full.tile(int(d.position.x), int(d.position.y));
        if (!far || d.targetCell == cellId || !center(full, d.position) || !center(*far, d.arrival) || !onEdge(full, d) ||
            !tile || tile->solid)
            return {false, "A seam in a streamed cell has a bad anchor: " + d.id, cellId};
        sides.push_back(std::move(d));
    }
    // The header's live state (weather, wind, light, territory) was kept up while the tiles were away.
    area.tiles = std::move(full.tiles);
    area.loaded = true;
    seamAnchors_[cellId] = sides;                   // Kept after the cell unloads (see moveOffstage()).
    std::vector<std::string> seamIds;
    for (auto& d : sides)
    {
        seamIds.push_back(d.id);
        const auto id = d.id;
        streamedSeams_ += doors_.emplace(id, std::move(d)).second;
    }
    indexSeams(cellId, seamIds);
    if (homesReady_ && !area.outdoors && !homeStoreSpots_.count(cellId))
    {
        placeHomeStores(cellId);                    // A home's stores and beds once its interior is in memory (doc 36).
        const auto slept = placeBeds(cellId);
        society_.setHomeStoresOf(cellId, homeStoreSpots_);   // (This home's alone: the rest are the society's already.)
        society_.setBedsOf(slept, beds_);
    }
    return {true, "Cell loaded.", cellId};
}

Result World::loadWorldFile(const std::string& path)
{
    std::error_code error;
    const fs::path manifest = fs::canonical(path, error);
    if (error || !fs::is_regular_file(manifest, error) || error)
        return {false, "Cannot open authored world manifest.", path};
    const auto bytes = fs::file_size(manifest, error);
    if (error || bytes > 32 * 1024 * 1024)
        return {false, "Authored world manifest is too large.", path};
    const fs::path root = manifest.parent_path();
    std::ifstream input(manifest);
    if (!input)
        return {false, "Cannot read authored world manifest.", path};
    std::set<fs::path> seen;
    return loadWorld(input, [&](const std::string& relative, std::string& text) -> std::string {
        std::error_code failure;
        const fs::path cellPath = fs::canonical(root / fs::path(relative), failure);
        if (failure || !contained(root, cellPath) || !fs::is_regular_file(cellPath, failure) || failure ||
            !seen.insert(cellPath).second)
            return "Cell file is missing, reused, or escapes the world directory.";
        const auto size = fs::file_size(cellPath, failure);
        std::ifstream cell(cellPath, std::ios::binary);
        if (failure || size > 4 * 1024 * 1024 || !cell)
            return "Missing or oversized cell file.";
        text.assign(std::istreambuf_iterator<char>(cell), std::istreambuf_iterator<char>());
        return "";
    }, path);
}

Result World::loadWorldFiles(const std::map<std::string, std::string>& files, const std::string& label)
{
    const auto manifest = files.find("world.ratw");
    if (manifest == files.end())
        return {false, "The build has no world.ratw manifest.", label};
    if (manifest->second.size() > 32 * 1024 * 1024)
        return {false, "Authored world manifest is too large.", label};
    std::set<std::string> seen;
    std::istringstream input(manifest->second);
    return loadWorld(input, [&](const std::string& relative, std::string& text) -> std::string {
        const auto found = files.find(relative);
        if (found == files.end() || !seen.insert(relative).second)
            return "Cell file is missing or reused.";
        text = found->second;
        return "";
    }, label);
}

void World::readEconomyRecords(const std::string& manifest, AuthoredRoster& into)
{
    std::istringstream input(manifest);
    std::string line;
    std::size_t lineNumber = 0;
    EconomyRecords records{into, [&](const std::string& why) { into.warn("line " + std::to_string(lineNumber) + ": " + why); }};
    std::string splitKind;
    std::size_t splitLine = 0;
    while (std::getline(input, line))
    {
        ++lineNumber;
        const std::string_view head(line.data(), std::min(line.find_first_of(" \t"), line.size()));
        // (A split record's tail, as loadWorld skips it: its closing line warned of and never read as a record.)
        if (!splitKind.empty())
        {
            const bool closes = leavesQuoteOpen(line);
            if (lineNumber - splitLine > SplitMost || (!closes && economyRecord(head)))
                splitKind.clear();
            else if (closes)
            {
                records.warn("the rest of a split " + splitKind + " record skipped");
                splitKind.clear();
                continue;
            }
        }
        if (namedEconomyRecord(head) && leavesQuoteOpen(line))
        {
            splitKind = std::string(head);
            splitLine = lineNumber;
        }
        if (!economyRecord(head) || head == "band")
            continue;
        if (line.size() > (head == "overrides" ? OverridesMost : LineMost))
        {
            records.warn(std::string(head) + " record skipped: the line is too long");
            continue;
        }
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (std::any_of(line.begin(), line.end(), [](unsigned char ch) { return (ch < 32 && ch != '\t') || ch == 127; }))
        {
            records.warn(std::string(head) + " record skipped: a control character");
            continue;
        }
        std::istringstream fields(line);
        std::string command;
        fields >> command;
        records.read(command, fields);
    }
}

Result World::loadWorld(std::istream& input, const CellReader& readCell, const std::string& path)
{

    // Everything is parsed and validated off to the side. A rejection never
    // mutates the running world's maps, entities, remembered views, or clock.
    World candidate;
    candidate.cells_.clear();
    candidate.cellsById_ = {};                      // (Its cells are about to be replaced, perhaps as many again.)
    candidate.factions_.clear();
    candidate.chapters_.clear();
    candidate.entities_.clear();
    candidate.index_.dirty = true;
    candidate.doors_.clear();
    candidate.blockingFixtures_.clear();
    candidate.blockingDoors_.clear();
    candidate.doorsAtTile_.clear();
    candidate.spawnCell_.clear();
    candidate.customWorld_ = true;
    candidate.source_ = source_;
    candidate.tiered_ = tiered_;                    // A tier setting made before loading still holds.
    candidate.tieredSet_ = tieredSet_;
    candidate.setParallel(parallel_);               // So do the threads (the world's and its residents').
    candidate.society_.reset(false);
    candidate.herbCell_.clear();
    candidate.landmarks_.clear();
    candidate.landmarkIndex_.clear();
    AuthoredRoster roster;
    std::set<std::string> residentIds;             // roster.residents by ID, to refuse a duplicate at once.
    bool herbs = false;
    std::vector<std::pair<std::string, Spot>> places;
    std::size_t cellFiles = 0;
    std::map<std::string, std::tuple<std::string, std::string, std::vector<std::string>>> territories;
    std::map<std::string, std::vector<std::string>> liveClaims;
    std::size_t totalTiles = 0, lineNumber = 0;
    bool header = false, spawn = false;
    std::string line;
    auto reject = [&](const std::string& reason) -> Result {
        return {false, "World manifest line " + std::to_string(lineNumber) + ": " + reason, path};
    };
    // The economy's records are lenient (doc 79, 14; Phase 9): one that won't do is skipped with a warning (the roster's,
    // logged at load and counted in economy.sync's outcome), never a refusal, so a host's half-finished edit never stops
    // the world loading. The rest of the file keeps its refusals.
    const auto warn = [&](const std::string& why) { roster.warn("line " + std::to_string(lineNumber) + ": " + why); };
    EconomyRecords economyRecords{roster, warn};
    std::string splitKind;                          // The economy record left with a quote open, while its tail is skipped.
    std::size_t splitLine = 0;
    while (std::getline(input, line))
    {
        ++lineNumber;
        // (The record's kind is cut at its first space or tab: the fields are read with >>, which splits on either.)
        const std::string_view head(line.data(), std::min(line.find_first_of(" \t"), line.size()));
        const bool economyKind = economyRecord(head);
        // A split economy record (its name held a line break: Phase 9's last repair): its first line was skipped as
        // malformed; its tail (up to the line that closes the quote, SplitMost lines at most) is skipped with a warning
        // too, never read as a record of its own and never a refusal of the world. A line in between that is a whole
        // economy record ends the search (the quote was a slip of the hand, not a split).
        if (!splitKind.empty())
        {
            const bool closes = leavesQuoteOpen(line);
            if (lineNumber - splitLine > SplitMost || (!closes && economyKind))
                splitKind.clear();
            else if (closes)
            {
                warn("the rest of a split " + splitKind + " record skipped");
                splitKind.clear();
                continue;
            }
        }
        if (splitKind.empty() && namedEconomyRecord(head) && leavesQuoteOpen(line))
        {
            splitKind = std::string(head);
            splitLine = lineNumber;
        }
        if (line.size() > (head == "overrides" ? OverridesMost : LineMost))
        {
            if (!economyKind)
                return reject("Line is too long.");
            warn(std::string(head) + " record skipped: the line is too long");
            continue;
        }
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;
        if (std::any_of(line.begin(), line.end(), [](unsigned char ch) { return (ch < 32 && ch != '\t') || ch == 127; }))
        {
            if (!economyKind)
                return reject("Control character in manifest.");
            warn(std::string(head) + " record skipped: a control character");
            continue;
        }
        std::istringstream fields(line);
        std::string command;
        fields >> command;
        if (!header)
        {
            int version = 0;
            fields >> version;
            if (command != "RATW_WORLD" || version < 1 || version > 3 || !end(fields))
                return reject("Expected RATW_WORLD 1, 2 or 3.");
            header = true;
            continue;
        }
        if (command == "faction")
        {
            FactionDefinition faction;
            if (!quoted(fields, faction.id) || !quoted(fields, faction.name) || !quoted(fields, faction.color) ||
                !end(fields) || !identifier(faction.id, 48) || !displayName(faction.name) ||
                faction.color.size() != 7 || faction.color.front() != '#' ||
                !std::all_of(faction.color.begin() + 1, faction.color.end(), [](char c) {
                    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }) ||
                candidate.factions_.size() >= 64 || candidate.factions_.count(faction.id))
                return reject("Invalid or duplicate faction definition.");
            candidate.factions_.emplace(faction.id, faction);
        }
        else if (command == "chapter")
        {
            ChapterDefinition chapter;
            if (!quoted(fields, chapter.id) || !quoted(fields, chapter.name) || !end(fields) ||
                !identifier(chapter.id, 48) || !displayName(chapter.name) ||
                candidate.chapters_.size() >= 128 || candidate.chapters_.count(chapter.id))
                return reject("Invalid or duplicate Chapter definition.");
            candidate.chapters_.emplace(chapter.id, chapter);
        }
        else if (command == "territory")
        {
            std::string id, region, chapter;
            int count = -1;
            if (!quoted(fields, id) || !quoted(fields, region) || !quoted(fields, chapter))
                return reject("Malformed territory record.");
            fields >> count;
            if (!fields || count < 0 || count > 64 || !identifier(id, 48) || !identifier(region, 48) ||
                (chapter != "-" && !identifier(chapter, 48)) || territories.count(id) || territories.size() >= MaxAreas)
                return reject("Invalid or duplicate territory record.");
            std::vector<std::string> claims;
            for (int index = 0; index < count; ++index)
            {
                std::string claim;
                if (!quoted(fields, claim) || !identifier(claim, 48) ||
                    std::find(claims.begin(), claims.end(), claim) != claims.end())
                    return reject("Invalid or duplicate faction claim.");
                claims.push_back(claim);
            }
            if (!end(fields)) return reject("Unexpected territory fields.");
            std::sort(claims.begin(), claims.end());
            territories[id] = {region, chapter == "-" ? "" : chapter, claims};
        }
        else if (command == "claims")
        {
            // A place's faction claims as the live tables have them; they replace the territory record's claims.
            std::string id;
            int count = -1;
            if (!quoted(fields, id))
                return reject("Malformed claims record.");
            fields >> count;
            if (!fields || count < 0 || count > 64 || !identifier(id, 48) || liveClaims.count(id) || liveClaims.size() >= MaxAreas)
                return reject("Invalid or duplicate claims record.");
            std::vector<std::string> claims;
            for (int index = 0; index < count; ++index)
            {
                std::string claim;
                if (!quoted(fields, claim) || !identifier(claim, 48) ||
                    std::find(claims.begin(), claims.end(), claim) != claims.end())
                    return reject("Invalid or duplicate faction claim.");
                claims.push_back(claim);
            }
            if (!end(fields)) return reject("Unexpected claims fields.");
            std::sort(claims.begin(), claims.end());
            liveClaims[id] = claims;
        }
        else if (command == "cell")
        {
            std::string id, relative;
            if (!quoted(fields, id) || !quoted(fields, relative) || !end(fields) || !identifier(id, 48) ||
                candidate.cells_.count(id) || candidate.cells_.size() >= MaxCells || relative.size() > 512)
                return reject("Invalid, duplicate, or excessive cell record.");
            const fs::path relativePath(relative);
            if (relative.empty() || relativePath.is_absolute() || relativePath.has_root_path() ||
                relative.find('\\') != std::string::npos || relative.find(':') != std::string::npos)
                return reject("Cell paths must be relative within the exported world directory.");
            for (const auto& segment : relativePath)
                if (segment == ".." || segment == ".")
                    return reject("Cell paths cannot traverse directories.");
            std::string text;
            const auto problem = readCell(relative, text);
            if (!problem.empty())
                return reject(problem);
            const auto loaded = candidate.loadCellText(text, relative);
            if (!loaded.ok)
                return reject(loaded.message);
            const auto* loadedCell = candidate.cell(id);
            if (!loadedCell || candidate.cells_.size() != ++cellFiles)
                return reject("Manifest and cell file identities differ.");
            if (loadedCell->width < 4 || loadedCell->height < 4 || loadedCell->width > 256 || loadedCell->height > 256)
                return reject("Exported cells must be 4 to 256 tiles on each axis.");
            totalTiles += loadedCell->tiles.size();
            if (totalTiles > MaxTiles)
                return reject("World exceeds the 262144 tile import limit.");
        }
        else if (command == "spawn")
        {
            if (spawn || !quoted(fields, candidate.spawnCell_))
                return reject("Duplicate or invalid spawn.");
            fields >> candidate.spawnPosition_.x >> candidate.spawnPosition_.y;
            if (!end(fields))
                return reject("Invalid spawn coordinates.");
            spawn = true;
        }
        else if (command == "door")
        {
            Door door;
            if (!parseDoor(fields, door) || candidate.doors_.count(door.id) || candidate.doors_.size() >= MaxDoors)
                return reject("Invalid, duplicate, or excessive fixture record.");
            candidate.doors_.emplace(door.id, std::move(door));
        }
        else if (command == "area")
        {
            // A streamed cell: its header now, its tiles and seams when someone needs them.
            std::string id, areaHeader;
            if (!quoted(fields, id) || !end(fields) || !identifier(id, 48) || candidate.cells_.count(id) ||
                candidate.cells_.size() >= MaxAreas || !candidate.source_.header || !candidate.source_.load)
                return reject("Invalid, duplicate, or unsourced area record.");
            const auto problem = candidate.source_.header(id, areaHeader);
            if (!problem.empty())
                return reject(problem);
            Cell area;
            std::istringstream text(areaHeader);
            const auto read = candidate.parseCell(text, id, area, true);
            if (!read.ok || area.id != id)
                return reject(read.ok ? "Area header names another cell: " + id : read.message);
            candidate.cells_.emplace(id, std::move(area));
        }
        else if (command == "exits")
        {
            // Which cells a streamed cell's seams lead to, so routes can be planned without loading it.
            std::string id;
            int count = -1;
            if (!quoted(fields, id))
                return reject("Malformed exits record.");
            fields >> count;
            if (!fields || count < 1 || count > 1024 || !identifier(id, 48) || candidate.exits_.count(id))
                return reject("Invalid or duplicate exits record.");
            auto& to = candidate.exits_[id];
            for (int index = 0; index < count; ++index)
            {
                std::string next;
                if (!quoted(fields, next) || !identifier(next, 48) || next == id || !to.insert(next).second)
                    return reject("Invalid exits entry.");
            }
            if (!end(fields)) return reject("Unexpected exits fields.");
        }
        else if (economyRecords.read(command, fields))
        {
        }
        else if (command == "band")
        {
            // A resident's authored band for its household (doc 79, 14: the Band picker; migration 0061): band "<npc>"
            // destitute|poor|comfortable|rich, after its resident. An unknown resident or word skipped.
            std::string id, word;
            const bool read = quoted(fields, id) && (fields >> word) && end(fields);
            const int band = word == "destitute" ? status::Destitute : word == "poor" ? status::Poor
                             : word == "comfortable" ? status::Comfortable : word == "rich" ? status::Rich : -1;
            const auto owner = std::find_if(roster.residents.begin(), roster.residents.end(),
                                            [&](const ResidentSpec& r) { return r.id == id; });
            if (!read)
                warn("a malformed band record skipped");
            else if (owner == roster.residents.end())
                warn("the band of " + id + " skipped: it must follow its resident");
            else if (band < 0)
                warn("the band of " + id + " skipped: no band " + word);
            else
                owner->band = band;
        }
        else if (command == "herbs")
        {
            Spot spot;
            if (herbs || !quoted(fields, spot.cell))
                return reject("Invalid or duplicate herb patch.");
            fields >> spot.x >> spot.y;
            if (!end(fields))
                return reject("Invalid herb patch coordinates.");
            places.push_back({"herb patch", spot});
            candidate.herbCell_ = spot.cell;
            candidate.herbPatch_ = {spot.x, spot.y};
            herbs = true;
        }
        else if (command == "landmark")
        {
            std::string rest;
            std::getline(fields, rest);
            json::Value j;
            std::string jerr;
            if (!json::parse(rest, j, jerr) || !j.isObject())
                return reject("Malformed landmark JSON: " + jerr);
            Landmark lm;
            lm.id = j.string("id");
            lm.name = j.string("name");
            lm.kind = j.string("kind", "landmark");
            lm.cellId = j.string("cell");
            lm.x = j.number("x", 0.0);
            lm.y = j.number("y", 0.0);
            lm.glyph = j.string("glyph", "\xe2\x97\x88");
            lm.radius = std::clamp(j.number("radius", 8.0), 1.0, 64.0);
            lm.scentSummary = j.string("scentSummary");
            lm.scentText = j.string("scentText");
            lm.scentRange = std::clamp(j.number("scentRange", 36.0), 0.0, 160.0);
            lm.scentStrength = std::clamp(int(j.number("scentStrength", 2.0)), 1, 3);
            lm.lookText = j.string("lookText");
            lm.listenText = j.string("listenText");
            lm.searchText = j.string("searchText");
            lm.storyHint = j.string("storyHint");
            lm.discoverable = j.boolean("discoverable", true);
            lm.concealed = j.boolean("concealed", false);
            if (!identifier(lm.id, 64) || lm.name.empty() || lm.cellId.empty())
                return reject("Landmark needs valid id, name and cell.");
            candidate.addLandmark(std::move(lm));
        }
        else if (command == "route")
        {
            PatrolRoute route;
            int count = -1;
            if (!quoted(fields, route.id) || !identifier(route.id, 48) || roster.routes.count(route.id) ||
                roster.routes.size() >= 128)
                return reject("Invalid or duplicate patrol route.");
            fields >> count;
            if (!fields || count < 1 || count > 64)
                return reject("Patrol routes need 1 to 64 posts.");
            for (int index = 0; index < count; ++index)
            {
                Spot post;
                if (!quoted(fields, post.cell))
                    return reject("Malformed patrol post.");
                fields >> post.x >> post.y;
                places.push_back({"route " + route.id, post});
                route.posts.push_back(post);
            }
            if (!end(fields))
                return reject("Unexpected patrol route fields.");
            roster.routes[route.id] = route;
        }
        else if (command == "story")
        {
            std::string id, personality, backstory;
            if (!quoted(fields, id) || !quoted(fields, personality) || !quoted(fields, backstory) || !end(fields) ||
                personality.size() > 4000 || backstory.size() > 12000)
                return reject("Malformed story record.");
            const auto owner = std::find_if(roster.residents.begin(), roster.residents.end(),
                                            [&](const ResidentSpec& r) { return r.id == id; });
            if (owner == roster.residents.end() || !owner->personality.empty() || !owner->backstory.empty())
                return reject("Story must follow its resident, once: " + id);
            owner->personality = personality;
            owner->backstory = backstory;
        }
        else if (command == "joinable")
        {
            // A resident who may travel with a party (Docs/Design/32, 2.3): follows its resident, once.
            std::string id;
            if (!quoted(fields, id) || !end(fields))
                return reject("Malformed joinable record.");
            const auto owner = std::find_if(roster.residents.begin(), roster.residents.end(),
                                            [&](const ResidentSpec& r) { return r.id == id; });
            if (owner == roster.residents.end() || owner->joinable)
                return reject("Joinable must follow its resident, once: " + id);
            owner->joinable = true;
        }
        else if (command == "protected")
        {
            // A resident players can't ruin (Docs/Design/57, 6): follows its resident, once.
            std::string id;
            if (!quoted(fields, id) || !end(fields))
                return reject("Malformed protected record.");
            const auto owner = std::find_if(roster.residents.begin(), roster.residents.end(),
                                            [&](const ResidentSpec& r) { return r.id == id; });
            if (owner == roster.residents.end() || owner->protectedNpc)
                return reject("Protected must follow its resident, once: " + id);
            owner->protectedNpc = true;
        }
        else if (command == "kin")
        {
            // A family (Docs/Design/62-talk.md, decision 8): `a` is `b`'s spouse, or `a` is `b`'s parent. After both.
            std::string a, b, kind;
            if (!quoted(fields, a) || !quoted(fields, b) || !(fields >> kind) || !end(fields) || (kind != "spouse" && kind != "parent") || a == b)
                return reject("Malformed kin record.");
            const auto has = [&](const std::string& id) {
                return std::any_of(roster.residents.begin(), roster.residents.end(), [&](const ResidentSpec& r) { return r.id == id; });
            };
            if (!has(a) || !has(b))
                return reject("Kin must follow both residents: " + a + ", " + b);
            roster.kin.push_back({a, b, kind});
        }
        else if (command == "let")
        {
            // A place to let (Docs/Design/32, 5.2): let "cell" "hall|warehouse" "landlord" rent level.
            Letting l;
            if (!quoted(fields, l.cell) || !quoted(fields, l.kind) || !quoted(fields, l.landlord))
                return reject("Malformed let record.");
            fields >> l.rent >> l.level;
            if (!fields || !end(fields) || !identifier(l.cell, 48) || (l.kind != "hall" && l.kind != "warehouse") ||
                (l.landlord != "treasury" && !identifier(l.landlord, 64)) || l.rent < 1 || l.rent > 100000 || l.level < 2 ||
                l.level > 5 || candidate.lettings_.count(l.cell))
                return reject("Invalid or duplicate let record.");
            candidate.lettings_[l.cell] = l;
        }
        else if (command == "wander")
        {
            std::string id;
            int count = -1;
            if (!quoted(fields, id))
                return reject("Malformed wander record.");
            fields >> count;
            auto resident = std::find_if(roster.residents.begin(), roster.residents.end(),
                                         [&](const ResidentSpec& r) { return r.id == id; });
            if (resident == roster.residents.end() || !fields || count < 1 || count > 4096 || !resident->wander.empty())
                return reject("Wander area for an unknown resident, or a malformed one: " + id);
            for (int index = 0; index < count; ++index)
            {
                Spot spot;
                if (!quoted(fields, spot.cell))
                    return reject("Malformed wander tile.");
                fields >> spot.x >> spot.y;
                resident->wander.push_back(spot);
            }
            if (!end(fields))
                return reject("Unexpected wander fields.");
        }
        else if (command == "resident")
        {
            ResidentSpec r;
            int paid = -1;
            std::string route;
            auto& a = r.appearance;
            if (!quoted(fields, r.id) || !quoted(fields, r.name) || !quoted(fields, r.role) ||
                !quoted(fields, r.workLabel) || !quoted(fields, r.description) || !quoted(fields, r.greeting))
                return reject("Malformed resident text fields.");
            fields >> r.age;
            if (!quoted(fields, a.species) || !quoted(fields, a.sex) || !quoted(fields, a.stature) ||
                !quoted(fields, a.pattern))
                return reject("Malformed resident appearance.");
            fields >> a.baseColor >> a.gradientColor >> a.markingColor >> r.speakingColor >> paid >> r.startHour >>
                r.endHour;
            if (!quoted(fields, route))
                return reject("Malformed resident route.");
            fields >> r.purse >> r.herbs >> r.meals;
            for (Spot* spot : {&r.home, &r.work, &r.evening})
            {
                if (!quoted(fields, spot->cell))
                    return reject("Malformed resident place.");
                fields >> spot->x >> spot->y;
                if (spot->cell == "-")
                    *spot = {};                     // Unset (doc 66, 2): "-" 0 0, never an area ID.
            }
            r.route = route == "-" ? "" : route;
            r.paid = paid == 1;
            if (!end(fields) || !identifier(r.id, 48) || r.id == "treasury" || r.id.rfind("wolf-", 0) == 0 ||
                r.id.rfind("player-", 0) == 0 || !displayName(r.name) ||
                (r.role != "merchant" && r.role != "guard" && r.role != "civilian") || r.workLabel.empty() ||
                r.workLabel.size() > 40 || r.description.size() > 4096 || r.greeting.size() > 1024 || r.age < 0 ||
                r.age > 200 || !validAppearance(a) || r.speakingColor < 0 || r.speakingColor > 31 || !flag(paid) ||
                !std::isfinite(r.startHour) || !std::isfinite(r.endHour) || r.startHour < 0 || r.startHour >= 24 ||
                r.endHour < 0 || r.endHour >= 24 || r.startHour == r.endHour || r.purse < 0 || r.purse > 100000 ||
                r.herbs < 0 || r.herbs > 10000 || r.meals < 0 || r.meals > 10000 ||
                (!r.route.empty() && (r.role == "merchant" || !identifier(r.route, 48))) ||
                roster.residents.size() >= MaxResidents || residentIds.count(r.id))
                return reject("Invalid or duplicate resident: " + r.id);
            residentIds.insert(r.id);
            roster.residents.push_back(std::move(r));   // (Its places are checked below, once it is known to be placed.)
        }
        else if (!splitKind.empty())
            warn("a line inside a split " + splitKind + " record skipped");     // (Between its first line and its last.)
        else
            return reject("Unknown manifest record.");
    }
    if (!input.eof() || !header || !spawn || candidate.cells_.empty())
        return reject("World must contain cells and exactly one spawn.");
    // NPCs without a map (Docs/Design/66-worlds-atlas-and-dm.md, 2). No home: unplaced, an off-map resident with no body,
    // kept aside (roster.unplaced) for when a build or a push gives them one. A home but no work: placed without work,
    // living at home, idle: no job of their own (as one born here), no wage, no patrol; no evening place: home.
    for (auto it = roster.residents.begin(); it != roster.residents.end();)
    {
        auto& r = *it;
        if (r.home.cell.empty())
        {
            roster.unplaced.push_back(std::move(r));
            it = roster.residents.erase(it);
            continue;
        }
        if (r.work.cell.empty())
        {
            r.work = r.home;
            r.workLabel = "-";
            r.paid = false;
            r.route.clear();
            r.watch = r.watch || r.role == "guard";  // (Still one of the Watch, by what it was written as: doc 79, 10.)
            r.role = "civilian";                    // No counter to keep, no post to hold.
        }
        if (r.evening.cell.empty())
            r.evening = r.home;
        for (const auto* spot : {&r.home, &r.work, &r.evening})
            places.push_back({"resident " + r.id, *spot});
        ++it;
    }
    for (const auto& [id, to] : candidate.exits_)
        for (const auto& next : to)
            if (!candidate.cells_.count(id) || !candidate.cells_.count(next))
                return reject("Exits refer to an unknown cell: " + id);
    if (candidate.streamed())
    {
        // Validation reads tiles: load just the cells it looks at. Everything else streams in later.
        std::set<std::string> needed{candidate.spawnCell_};
        for (const auto& record : candidate.doors_)
            needed.insert({record.second.cellId, record.second.targetCell});
        for (const auto& [owner, spot] : places)
            needed.insert(spot.cell);
        for (const auto& r : roster.residents)
            for (const auto& spot : r.wander)
                needed.insert(spot.cell);
        for (const auto& id : needed)
            if (candidate.cells_.count(id))
            {
                const auto loaded = candidate.ensureLoaded(id);
                if (!loaded.ok)
                    return reject(loaded.message);
            }
    }
    for (const auto& territory : territories)
    {
        auto* c = candidate.cell(territory.first);
        const auto& [region, chapter, claims] = territory.second;
        if (!c || (!chapter.empty() && !candidate.chapters_.count(chapter)))
            return reject("Territory references an unknown cell or Chapter.");
        for (const auto& claim : claims) if (!candidate.factions_.count(claim))
            return reject("Territory references an unknown faction.");
        c->region = region; c->chapter = chapter; c->factionClaims = claims;
    }
    for (const auto& [cell, l] : candidate.lettings_)
        if (!candidate.cell(cell) || (l.landlord != "treasury" && !residentIds.count(l.landlord)))
            return reject("A place to let names an unknown place or landlord: " + cell);
    for (const auto& [id, claims] : liveClaims)
    {
        auto* c = candidate.cell(id);
        // The live tables can be ahead of the map: a place a host has made in the map editor and not published yet has
        // its claims there already (doc 78, 10.3; the closing run: a new interior stopped the world starting). Its claims
        // wait with it.
        if (!c)
            continue;
        for (const auto& claim : claims) if (!candidate.factions_.count(claim))
            return reject("Claims reference an unknown faction: " + claim);
        c->factionClaims = claims;
    }

    using Endpoint = std::tuple<std::string, int, int>;
    std::map<Endpoint, std::set<char>> endpoints;
    for (const auto& record : candidate.doors_)
    {
        const auto& door = record.second;
        if (candidate.streamed() && door.passage && door.boundary)
            continue;                       // A streamed cell's seams were checked as it loaded.
        const auto* source = candidate.cell(door.cellId);
        const auto* target = candidate.cell(door.targetCell);
        const auto* paired = candidate.door(door.linkedDoor);
        if (!source || !target || !paired || source == target || !center(*source, door.position) ||
            !center(*target, door.arrival) || !center(*target, paired->position) || !center(*source, paired->arrival))
            return reject("Fixture has a dangling target, self link, or invalid tile-center anchor: " + door.id);
        const auto* tile = source->tile(int(door.position.x), int(door.position.y));
        const auto* arrivalTile = target->tile(int(door.arrival.x), int(door.arrival.y));
        if (!tile || tile->solid || !arrivalTile || arrivalTile->solid)
            return reject("Fixture or arrival is on solid terrain: " + door.id);
        if (paired->linkedDoor != door.id || paired->cellId != door.targetCell || paired->targetCell != door.cellId ||
            paired->open != door.open || paired->locked != door.locked || paired->boundary != door.boundary ||
            paired->passage != door.passage)
            return reject("Fixture pairing or flags are not reciprocal: " + door.id);
        const bool stairs = door.id.rfind("stairs_", 0) == 0;
        if ((stairs || door.passage) && (!door.open || door.locked))
            return reject("Stairs and passages must remain unlocked and open: " + door.id);
        if (stairs != (paired->id.rfind("stairs_", 0) == 0) || (stairs && tile->glyph != '^'))
            return reject("Stair fixtures must be paired steps: " + door.id);
        if (!stairs && !door.passage && tile->glyph != '+')
            return reject("Door fixture requires a + terrain endpoint: " + door.id);
        if (door.boundary != (door.edge != '-'))
            return reject("Boundary fixtures require an explicit edge; interior fixtures cannot set one: " + door.id);
        const Endpoint endpoint{door.cellId, int(door.position.x), int(door.position.y)};
        auto& occupied = endpoints[endpoint];
        if (!occupied.empty() && (!(door.passage && door.boundary) || occupied.count('-')))
            return reject("Fixture endpoint is reused: " + door.id);
        const char occupancy = door.passage && door.boundary ? door.edge : '-';
        if (!occupied.insert(occupancy).second)
            return reject("Fixture edge is reused: " + door.id);

        if (door.passage && door.boundary)
        {
            if (!onEdge(*source, door) || !onEdge(*target, *paired) || opposite(door.edge) != paired->edge ||
                !same(door.arrival, paired->position) || !same(paired->arrival, door.position) ||
                !near(source->worldZ, target->worldZ))
                return reject("Automatic seam anchors, edges or elevation layers disagree: " + door.id);
            const double dx = target->worldX + paired->position.x - source->worldX - door.position.x;
            const double dy = target->worldY + paired->position.y - source->worldY - door.position.y;
            const double expectedX = door.edge == 'E' ? 1 : door.edge == 'W' ? -1 : 0;
            const double expectedY = door.edge == 'S' ? 1 : door.edge == 'N' ? -1 : 0;
            if (!near(dx, expectedX) || !near(dy, expectedY) || std::abs(tile->height - arrivalTile->height) > .55)
                return reject("Automatic seam cells are not adjacent or their height step is too large: " + door.id);
        }
        else
        {
            if (std::abs(door.arrival.x - paired->position.x) + std::abs(door.arrival.y - paired->position.y) != 1.0)
                return reject("Portal arrival must be beside its paired endpoint: " + door.id);
            if (door.boundary && (!onEdge(*source, door) || door.passage))
                return reject("Boundary portal is not on its specified edge: " + door.id);
            const auto* pairedTile = target->tile(int(paired->position.x), int(paired->position.y));
            if (!pairedTile || std::abs(arrivalTile->height - pairedTile->height) > .75)
                return reject("Portal arrival would strand an actor beyond a height step: " + door.id);
        }
    }
    for (const auto& record : candidate.doors_)
    {
        const auto& door = record.second;
        const auto arrivalEndpoint = endpoints.find({door.targetCell, int(door.arrival.x), int(door.arrival.y)});
        if (!(door.passage && door.boundary) && arrivalEndpoint != endpoints.end() &&
            arrivalEndpoint->second.count('-'))
            return reject("Portal arrival collides with another fixture endpoint: " + door.id);
    }
    const auto* spawnCell = candidate.cell(candidate.spawnCell_);
    if (!spawnCell || !center(*spawnCell, candidate.spawnPosition_))
        return reject("Spawn refers to a missing cell or invalid tile center.");
    const auto* spawnTile = spawnCell->tile(int(candidate.spawnPosition_.x), int(candidate.spawnPosition_.y));
    const auto spawnEndpoint =
        endpoints.find({candidate.spawnCell_, int(candidate.spawnPosition_.x), int(candidate.spawnPosition_.y)});
    if (!spawnTile || spawnTile->solid || (spawnEndpoint != endpoints.end() && spawnEndpoint->second.count('-')))
        return reject("Spawn is blocked or coincides with a fixture endpoint.");

    // Authored places must be open tile centers in real cells.
    for (const auto& [owner, spot] : places)
    {
        const auto* c = candidate.cell(spot.cell);
        const auto* t = c && center(*c, {spot.x, spot.y}) ? c->tile(int(spot.x), int(spot.y)) : nullptr;
        if (!t || t->solid)
            return reject("Place for " + owner + " is missing, off-center or on solid terrain.");
    }
    // Painted wander areas may brush walls or furniture: keep only open tile centers in real cells.
    for (auto& r : roster.residents)
    {
        std::vector<Spot> open;
        for (const auto& spot : r.wander)
        {
            const auto* c = candidate.cell(spot.cell);
            const auto* t = c && center(*c, {spot.x, spot.y}) ? c->tile(int(spot.x), int(spot.y)) : nullptr;
            if (t && !t->solid)
                open.push_back(spot);
        }
        r.wander = std::move(open);
    }
    for (auto& r : roster.residents)
    {
        if (!r.route.empty() && !roster.routes.count(r.route))
            return reject("Resident " + r.id + " walks an unknown patrol route.");
        if (r.role != "merchant")
            continue;
        // Customers stand on the first open neighbor of the merchant's counter place.
        const auto* c = candidate.cell(r.work.cell);
        bool found = false;
        for (const auto& [dx, dy] : {std::pair{0, 1}, {0, -1}, {1, 0}, {-1, 0}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}})
        {
            const auto* t = c->tile(int(r.work.x) + dx, int(r.work.y) + dy);
            if (!found && t && !t->solid)
            {
                r.serve = {r.work.cell, r.work.x + dx, r.work.y + dy};
                found = true;
            }
        }
        if (!found)
            return reject("Merchant " + r.id + " has no open tile beside the counter for customers.");
    }
    // Align every indoor building component (including multi-floor stairs) so its street door sits on the exact
    // same compass wall inside the building as on the exterior street facade!
    {
        std::unordered_map<std::string, std::set<std::string>> indoorAdj;
        std::unordered_map<std::string, std::vector<const Door*>> extDoorsInto;
        for (const auto& [did, d] : candidate.doors_)
        {
            if (!d.portal || d.boundary)
                continue;
            const auto ci = candidate.cells_.find(d.cellId);
            const auto ti = candidate.cells_.find(d.targetCell);
            if (ci == candidate.cells_.end() || ti == candidate.cells_.end())
                continue;
            if (!ci->second.outdoors && !ti->second.outdoors)
            {
                indoorAdj[d.cellId].insert(d.targetCell);
                indoorAdj[d.targetCell].insert(d.cellId);
            }
            else if (ci->second.outdoors && !ti->second.outdoors)
            {
                extDoorsInto[d.targetCell].push_back(&d);
            }
        }
        std::set<std::string> visited;
        for (const auto& [cid, cellVal] : candidate.cells_)
        {
            if (cellVal.outdoors || visited.count(cid))
                continue;
            std::vector<std::string> comp;
            std::vector<std::string> stack{cid};
            while (!stack.empty())
            {
                const std::string u = std::move(stack.back());
                stack.pop_back();
                if (!visited.insert(u).second)
                    continue;
                comp.push_back(u);
                if (const auto adj = indoorAdj.find(u); adj != indoorAdj.end())
                    for (const auto& v : adj->second)
                        if (!visited.count(v))
                            stack.push_back(v);
            }
            // Collect (expectedWall, actualWall) across all outdoor doors entering this building component.
            std::vector<std::pair<int, int>> pairs;
            for (const auto& u : comp)
            {
                const auto extIt = extDoorsInto.find(u);
                if (extIt == extDoorsInto.end())
                    continue;
                const auto& tc = candidate.cells_.at(u);
                for (const Door* extD : extIt->second)
                {
                    const auto ldIt = !extD->linkedDoor.empty() ? candidate.doors_.find(extD->linkedDoor) : candidate.doors_.end();
                    if (ldIt == candidate.doors_.end())
                        continue;
                    const int exp = expectedInteriorWall(*extD, ldIt->second);
                    if (exp < 0)
                        continue;
                    const int act = nearestWallIndex(tc.width, tc.height, ldIt->second.position.x, ldIt->second.position.y);
                    pairs.emplace_back(exp, act);
                }
            }
            if (pairs.empty())
                continue;
            int bestRot = 0;
            int bestScore = 0;
            for (const auto& [exp, act] : pairs)
                bestScore += (act == exp);
            for (int r = 1; r <= 3; ++r)
            {
                int score = 0;
                for (const auto& [exp, act] : pairs)
                    score += (((act + r) % 4) == exp);
                if (score > bestScore)
                {
                    bestScore = score;
                    bestRot = r;
                }
            }
            if (bestRot == 0)
                continue;
            // Apply rigid rotation bestRot to every cell, door, arrival, and roster spot in this component!
            std::unordered_map<std::string, std::pair<int, int>> origSize;
            for (const auto& u : comp)
            {
                auto& c = candidate.cells_.at(u);
                origSize[u] = {c.width, c.height};
                candidate.cellRotations_[u] = bestRot;
                rotateCellTilesCW(c, bestRot);
            }
            for (auto& [did, d] : candidate.doors_)
            {
                if (const auto s = origSize.find(d.cellId); s != origSize.end())
                    rotatePointCW(d.position, s->second.first, s->second.second, bestRot);
                if (const auto s = origSize.find(d.targetCell); s != origSize.end())
                    rotatePointCW(d.arrival, s->second.first, s->second.second, bestRot);
            }
            const auto rotSpot = [&](Spot& sp) {
                if (const auto s = origSize.find(sp.cell); s != origSize.end())
                    rotateSpotCW(sp, s->second.first, s->second.second, bestRot);
            };
            for (auto& r : roster.residents)
            {
                rotSpot(r.home);
                rotSpot(r.work);
                rotSpot(r.evening);
                rotSpot(r.serve);
                for (auto& w : r.wander)
                    rotSpot(w);
            }
            for (auto& r : roster.unplaced)
            {
                rotSpot(r.home);
                rotSpot(r.work);
                rotSpot(r.evening);
                rotSpot(r.serve);
                for (auto& w : r.wander)
                    rotSpot(w);
            }
            for (auto& [rid, route] : roster.routes)
                for (auto& p : route.posts)
                    rotSpot(p);
            for (auto& lm : candidate.landmarks_)
            {
                if (const auto s = origSize.find(lm.cellId); s != origSize.end())
                {
                    Vec2 pos{lm.x, lm.y};
                    rotatePointCW(pos, s->second.first, s->second.second, bestRot);
                    lm.x = pos.x;
                    lm.y = pos.y;
                }
            }
        }
    }
    // Landmark placement & sensory text repair pass:
    // 1) Fill in authored sensory copy for Ridgemere 3 faction/campaign landmarks that were exported with blank text.
    // 2) Move known misplaced Ridgemere 3 landmarks onto their real terrain (e.g. Sump Cellar Pits off the Wharf pier
    //    into the Sump warehouse courtyard, Northgate to the actual wall archway, coastal wreck & drowned pier to the shore,
    //    quarry collapse to the Flooded Lime Pit rim, ambush clearing beside the Greenholt road, and separate stacked pairs).
    // 3) Safety-snap any landmark sitting on deep water, solid walls/roofs, an unreachable tile, or an inappropriate pier
    //    over deep water onto the nearest passable tile in its cell.
    {
        struct LandmarkFix
        {
            const char* id;
            const char* cell;
            double oldX, oldY, oldRadius; // Relocate if within oldRadius of (oldX, oldY); <= 0 means don't relocate by coord.
            double newX, newY;
            const char* scentSummary;
            const char* lookText;
            const char* scentText;
            const char* searchText;
            const char* listenText;
        };
        static const LandmarkFix fixes[] = {
            {"poi_whitefang_warden_outpost", "w_ridgemere_7_0", 0, 0, 0, 0, 0,
             "mountain pine, coal-braziers, cold iron, and oiled black wool",
             "Weathered granite bastions rise out of the Whitefang snowdrifts, crowned with twin iron braziers burning low against the mountain wind. Above the ironbound gate stands the three-peaked crest of the Concord; the open doorway just north leads into the outpost hall.",
             "Sharp mountain pine, coal-braziers, cold iron, and the unmistakable tang of oiled black wool.",
             "Tucked into a sheltered niche beside the gatepost sits a waxed snow-runner's tally marking courier arrivals from Upper Accord and sightings down the southern passes toward Highmere and Ridgemere.",
             "Wind keens over the stone parapets, punctuated by the steady crackle of the gate braziers."},
            {"poi_warden_dispatch_board", "warden_outpost_hall", 0, 0, 0, 0, 0,
             "warm beeswax, pine pitch, old parchment, and coastal ink",
             "Heavy slate weights pin black-wax dispatches across a scarred oak table: rider tallies from Upper Accord, Watch reports from Ridgemere, and thin parchment files tracking unsworn Quickened Mavericks spotted in the shires.",
             "Warm beeswax, pine pitch, old parchment, and faint traces of rain-soaked coastal ink.",
             "Marginalia in Marshal Aldric's crisp hand notes the Order's standing priority: every reported Maverick is to be traced through local rumors and recruited under the silver hem if possible—neutralized only if they refuse.",
             "The north hearth pops softly as snow sleets against the high stone slits."},
            {"poi_sump_alley_drain", "w_ridgemere_0_1", 0, 0, 0, 0, 0,
             "wet coal-soot, harbour brine, oiled leather, and hidden copper",
             "Heavy iron bars slick with coal-rain span a sunken storm-runnel beneath the Sump's crooked eaves—too narrow to climb down, though chalk paw-marks scratched under the stone lip show which Watch patrols turn down the Wharf at dusk and which alleys stay quiet.",
             "Wet coal-soot, harbour brine, oiled boot-leather, and the faint tang of copper coins stashed under dry brick.",
             "Behind a loose cobble beside the grate lies a dry hollow dusted with chalk—a street-thief dead-drop used by Sump runners watching the Wharf warehouses.",
             "Rainwater rushes under the iron bars while distant dockhands shout over creaking hawsers."},
            {"poi_heights_bell_step", "w_ridgemere_1_1", 0, 0, 0, 0, 0,
             "warm sealing wax, damp limestone, cedar hearth-smoke, and lavender",
             "Rain-polished limestone steps rise between the Commons and the upper terraces. Beside the bronze bell-post, freshly pressed wax seals mark House petitions, merchant disputes, and public notices.",
             "Warm sealing wax, damp limestone, cedar hearth-smoke from the upper houses, and lavender pomade.",
             "Tucked beneath the bell-post's brass rim sits a neat ledger-strip listing the week's House sponsors and whose word carries weight with Ridgemere's merchants.",
             "The bronze hour-bell hums softly in the drizzle above the murmur of the Commons market."},
            {"poi_hq_sump_syndicate", "r2_the_knucklebones", 0, 0, 0, 0, 0,
             "wet coal-smoke, sour ale, chalk dust, and oiled lock-pins",
             "Codes, tide-marks, and chalk initials fill a black slate bolted beside the hearth—the Sump Syndicate's quiet ledger of dockside jobs and alley favours.",
             "Wet coal-smoke, cheap sour ale, chalk dust, and oiled lock-pins.",
             "Every job chalked here pays cleanly in unmarked silver and builds standing with the Sump Syndicate.",
             "Low voices murmur over dice cups while rain drums against the cellar steps."},
            {"poi_hq_wildwood_lodge", "wildwood_trackers_lodge", 0, 0, 0, 0, 0,
             "fresh cedar shavings, pine resin, cured buckskin, and hearth smoke",
             "Charcoal sketches of Rainwood trails, Greenholt deer runs, and Whitefang passes are pinned under antler pegs across the Wildwood Trackers' dispatch board.",
             "Fresh cedar shavings, pine resin, cured buckskin, and hearth-wood smoke.",
             "Fenn Mossstride's pinned notes welcome solo hunters and packs alike to take on Wildwood Trackers contracts.",
             "Rain patters softly on the cedar-shingle roof above the crackle of the lodge hearth."},
            {"poi_hq_wharf_guild", "rm_the_harbourmaster_s_office", 0, 0, 0, 0, 0,
             "salt spray, dry hemp rope, beeswax seals, and harbour parchment",
             "Wax-sealed bills of lading connect Ridgemere's Wharf to Sunfields, Fenshore, Greenholt, and the Ochre Caravan Pass across the Harbourmaster's shipping desk.",
             "Salt spray, dry hemp rope, beeswax seals, and damp harbour ledger-paper.",
             "Open guild contracts for escort guards, couriers, and traders are posted daily by Dagny Rustcot and the regional factors.",
             "Gull cries and the creak of dock cranes drift through the harbour office shutters."},
            {"poi_hq_old_stones", "r2_the_records_office", 0, 0, 0, 0, 0,
             "dry parchment, charcoal powder, beeswax candles, and granite dust",
             "Linen rubbings from the Ring of Seven Stones, the First Accord Barrow, and drowned coastal shrines cover the Keepers' wide oak study table.",
             "Dry parchment, charcoal powder, beeswax candles, and old granite dust.",
             "Elara Chalkwell posts fieldwork contracts here for scholars, scouts, and curious wolves exploring the realm's ruins.",
             "Quills scratch softly across vellum in the quiet stone hall."},
            {"poi_cathedral_catacombs_mosaic", "r2_the_cathedral_of_ridgemere_crypt", 0, 0, 0, 0, 0,
             "old lime-mortar, cold candle tallow, beeswax, and red ochre pigment",
             "Behind cracked brick and mortar gleams a hidden pre-Concord mosaic: a falling black wolf with silver eyes shattering crimson threads that once bound kneeling wolves. The masonry behind it is solid bedrock—nothing to enter, only what survives in stone.",
             "Old lime-mortar, cold candle tallow, beeswax, and century-old iron-red pigment.",
             "Tucked behind a loose tile sits a red-ribboned scroll fragment written in the dead liturgical script—a lament of captivity, not praise.",
             "Distant choir notes filter down through the flagstones above the silent crypt."},
            {"poi_warden_order_vault", "warden_outpost_hall", 0, 0, 0, 0, 0,
             "cold mountain iron, ozone, cedar-ash, and centuries-old vellum ink",
             "An iron-banded records chest bolted straight to the hall flagstones; silver-stamped black wax seals guard the unredacted Founding Accord between the Dark One's Order and the Concord Hegemony.",
             "Cold mountain iron, ozone, cedar-ash, and centuries-old vellum ink.",
             "Inside lies the unredacted Founding Accord: confirming the Bright One was a Blood Wolf tyrant and the Dark One founded the Wardens to free wolfkind.",
             "Wind howls across the Whitefang battlements outside the thick stone walls."},
            {"poi_palace_undercroft_grate", "r2_the_administrative_wing", 0, 0, 0, 0, 0,
             "sweet poppy resin, lamp oil, damp basement stone, and frightened fur",
             "A heavy bronze floor-grate tucked behind the Royal Secretary's archive cabinets, bolted fast from below. Fresh boot-scuffs and royal-wax shavings ring the iron bars looking down toward subterranean holding cells—no way through the grate itself, only what you can read from above.",
             "Sweet sedative poppy, lamp oil, wet basement stone, and frightened young wolf-scent drifting up from below.",
             "Beneath the rim latch sit duplicate Palace Logistics seals, secret embezzlement ledgers, and iron keys to the holding cells below the throne.",
             "Faint, muffled whimpers and the tramp of heavy unbadged boots echo far below the stone floor."},
            {"poi_sump_fighting_pits", "w_ridgemere_0_1", 122.0, 128.0, 20.0, 218.5, 118.5,
             "wet fur, sour ale, copper pennies, cinder-ash, and clove-smoke",
             "An open, sunken courtyard tucked behind the Sump warehouses. Chalk odds-boards, dented lantern tins, and fresh paw-scuffs ring the rain-slick flagstones around a padlocked iron cellar grate—no doorway leads below, though the yard is thick with clues if you smell, listen, or search around the crates.",
             "Wet fur, sour ale, copper pennies, coal-cinder, and cheap clove-smoke.",
             "Behind a stacked crate sits a Syndicate fence ledger showing brigand raids hitting Sump smuggling routes just as hard as Watch wagons.",
             "Low cheers, clinking silver, and hissed warnings ripple through the surrounding Sump alleys."},
            {"poi_watch_quartermaster_desk", "r2_the_keep", 0, 0, 0, 0, 0,
             "sharp ink, old leather, crushed winter-mint, and silver-moss balm",
             "A scarred oak ledger desk strewn with canary-trap route slips and broken wax. The drawer lock shows fresh brass scratches from a spare key—not forced entry—and the northern pass route is circled in red.",
             "Sharp ink, old leather, and an unmistakable trace of rare crushed winter-mint and silver-moss—an apothecary's balm.",
             "Tucked under the blotter is a folded Watch parchment scrap bearing medicinal herb stains pointing straight to the Keep's own inner advisor.",
             "Boots pace across the flagstones outside the Watch Office door."},
            {"poi_mountain_war_memorial", "w_ridgemere_13_0", 120.0, 120.0, 3.0, 123.5, 116.5,
             "glacier wind, cold granite, rusted steel, and old carrion",
             "A snow-scoured granite monolith rising just above the High-Pass Mammoth Ribs. Deep frost-worn chiseling lists hundreds of wolves who fell in the Concord-Warden War beside a weathered marker where the Silent General keeps his mute vigil.",
             "Bitter glacier wind, cold granite, ancient rusted steel, faint crimson threads, and the unmistakable chill of old carrion.",
             "At the base of the stone marker rest ancient war-tokens and smooth river stones laid in dead silence—ready to either rally weapons against Hemlock or leave him his silent vigil.",
             "Absolute, crushing mountain silence wraps the stone marker—not even the high-pass wind dares break the vigil."},
            {"poi_desert_dark_one_shrine", "w_ridgemere_14_10", 120.0, 120.0, 3.0, 124.5, 121.5,
             "hot dry sand, metallic ozone, dried blood, and old carrion",
             "A half-buried obsidian-and-sandstone altar sheltered beside the Sun-Split Obelisk. Nothing is looted; dust has been brushed cleanly off an old carved chronicle detailing the final days of the Concord-Warden War and the Dark One's silver-eyed rebellion.",
             "Hot dry sand, metallic ozone, fresh blood-stains on the altar, and unmistakable old carrion scent left by a silent visitor.",
             "Examining the brushed-clean sandstone recess reveals both an unredacted pre-Concord chronicle and silent paw-prints leading north toward the Whitefangs.",
             "Dry desert wind hisses across the cracked obelisk face."},
            {"poi_swamp_abbey_scrolls", "w_ridgemere_4_13", 0, 0, 0, 0, 0,
             "peat-bog tannins, oxidized iron, damp vellum, and old carrion",
             "Half-submerged stone arches beside the Sunken Bell-Tower where pre-Concord abbey vaults meet a century-old marsh massacre. Rusted Concord breastplates and shifted bones jut from the peat beside a stone tablet naming the Concord's Blood Wolf field commander: Hemlock.",
             "Peat-bog tannins, oxidized iron, damp vellum, faint crimson threads in the mud, and century-old carrion.",
             "Inside the dry upper niche lie both an antique burial-and-deed scroll naming the Bright One as a mortal Blood Wolf and a war tablet naming Hemlock, the Silent General.",
             "Black marsh water laps softly against the sunken cloister stones."},
            {"poi_quarry_collapse_site", "w_ridgemere_6_3", 120.0, 116.0, 12.0, 160.5, 56.5,
             "crushed wet limestone, raw splintered pine, sweat, and chalk dust",
             "Splintered pine shoring props and fallen limestone blocks spill along the northern rim of the Flooded Lime Pit. The beams are undersized scrap timber—House Greatly's foreman notes show a sudden civic timber-tax gutted their safety budget.",
             "Crushed wet limestone, raw splintered pine, sweat, and chalk dust.",
             "Pinned beneath a broken tally-board is a tax assessment stamped by Ridgemere's Administrative Wing alongside rescued quarry tools.",
             "Loose pebbles trickle down the quarry face into the dark water below."},
            {"poi_canyon_tollbooth", "w_ridgemere_10_11", 0, 0, 0, 0, 0,
             "red canyon dust, sun-warmed leather, brine-kegs, and bribe-silver",
             "A rough timber barricade and canvas awning pitched beside the Ochre Canyon caravan track. Double-column toll ledgers show crooked Watchmen and Sand-Strider thugs skimming twenty percent off every caravan and smuggling water-casks.",
             "Red canyon dust, sun-warmed leather, brine-kegs, and cheap bribe-silver.",
             "Under the toll-bench sit hidden brigand water-casks, falsified House fee receipts, and a bribe roster naming corrupt outpost guards.",
             "Canvas snaps in the hot canyon gusts while distant wagon-wheels creak."},
            {"poi_ridgemere_main_gates", "w_ridgemere_1_0", 120.0, 124.0, 12.0, 104.5, 149.5,
             "rain-wet granite, lantern oil, iron soot, and Watch armour",
             "Ridgemere's fortified Northgate archway and cobbled approach cut straight through the northern stone wall. Iron-shod gate beams, watch-lanterns, and carved parapet stones flank the road where city proclamations are cried—and where sieges break.",
             "Rain-wet granite, lantern oil, iron-work soot, and the iron scent of Watch armour.",
             "Signal-horn racks and defensive ballast stones line the gatehouse parapet, ready for either a rally or a sermon before the whole city.",
             "Guard boots ring steadily across the Northgate flagstones above the murmur of city traffic."},
            {"poi_black_wolf_ambush_site", "w_ridgemere_6_5", 132.0, 116.0, 12.0, 141.5, 52.5,
             "cold pine fog, rusted iron, dried blood, and old carrion",
             "A mist-hung clearing just off the Greenholt road littered with shattered brigand weapons. Twelve armed brigands fell here in total silence—not cut down in a brawl, but killed with their own blades turned inward and faint crimson threads dried across their scruffs.",
             "Cold pine fog, rusted brigand iron, dried crimson thread-blood, and the unmistakable scent of old carrion heading north.",
             "A single massive black-furred pawprint pressed deep into wet clay points silently toward the northern shrines.",
             "Dead, unnatural stillness hangs over the clearing; not even the forest birds call near the edge."},
            // Sculpted coastal/lakeside POIs whose original coords landed inland away from water:
            {"poi_drowned_pier", "w_ridgemere_6_7", 222.5, 202.5, 8.0, 250.5, 248.5, "", "", "", "", ""},
            {"poi_alder_wren_wreck", "w_ridgemere_1_4", 222.5, 94.5, 8.0, 68.5, 248.5, "", "", "", "", ""},
            // Avalanche Mail-Sled sat behind Slate Tarn lake + headwaters river; shift onto open west snowdrift beside the trail:
            {"poi_nw_avalanche_sled", "w_ridgemere_5_0", 122.0, 90.0, 12.0, 34.5, 148.5, "", "", "", "", ""},
            // Overturned Lime Cart sat inside a sealed 11-tile dense forest pocket; shift onto open Rainmere roadside clearing:
            {"poi_lime_cart", "w_ridgemere_3_2", 105.0, 141.0, 12.0, 130.5, 101.5, "", "", "", "", ""},
        };
        const auto isWaterLike = [](char g) { return g == 'W' || g == '~'; };
        const auto isRoofOrWall = [](char g) {
            return g == '#' || g == 'H' || g == 'M' || g == 'I' || g == 'n' || g == 'C' ||
                   g == 'Z' || g == 'L' || g == 'Q' || g == 'V' || g == '[' || g == ']' || g == 'j' || g == '`';
        };
        const auto isWalkableTile = [&](const Cell& c, int tx, int ty) {
            const Tile* t = c.tile(tx, ty);
            if (!t) return false;
            const auto* info = terrainInfo(t->glyph);
            return info && !info->solid && !isWaterLike(t->glyph);
        };
        const auto allowsWaterPier = [](const Landmark& lm) {
            std::string s = lm.name + " " + lm.lookText;
            for (char& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
            return s.find("pier") != std::string::npos || s.find("dock") != std::string::npos ||
                   s.find("wharf") != std::string::npos || s.find("bridge") != std::string::npos ||
                   s.find("boardwalk") != std::string::npos || s.find("harbour") != std::string::npos ||
                   s.find("jetty") != std::string::npos || s.find("quay") != std::string::npos;
        };
        for (auto& lm : candidate.landmarks_)
        {
            for (const auto& fx : fixes)
            {
                if (lm.id != fx.id)
                    continue;
                if (fx.oldRadius > 0.0 && lm.cellId == fx.cell &&
                    std::hypot(lm.x - fx.oldX, lm.y - fx.oldY) <= fx.oldRadius)
                {
                    lm.x = fx.newX;
                    lm.y = fx.newY;
                }
                if (lm.scentSummary.empty() && fx.scentSummary[0]) lm.scentSummary = fx.scentSummary;
                if (lm.lookText.empty() && fx.lookText[0]) lm.lookText = fx.lookText;
                if (lm.scentText.empty() && fx.scentText[0]) lm.scentText = fx.scentText;
                if (lm.searchText.empty() && fx.searchText[0]) lm.searchText = fx.searchText;
                if (lm.listenText.empty() && fx.listenText[0]) lm.listenText = fx.listenText;
                break;
            }
            // Universal terrain sanity check: ensure no landmark sits in deep water, inside a wall/roof,
            // unreachable (0 walkable neighbors), or on a wooden sea-pier when it isn't a waterfront landmark.
            const auto cit = candidate.cells_.find(lm.cellId);
            if (cit == candidate.cells_.end() || !cit->second.loaded)
                continue;
            const Cell& c = cit->second;
            const int lx = std::clamp(int(std::floor(lm.x)), 0, std::max(0, c.width - 1));
            const int ly = std::clamp(int(std::floor(lm.y)), 0, std::max(0, c.height - 1));
            const Tile* cur = c.tile(lx, ly);
            if (!cur)
                continue;
            int adjWalk = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if ((dx || dy) && isWalkableTile(c, lx + dx, ly + dy))
                        ++adjWalk;
            int waterNear = 0;
            if (cur->glyph == '8')
                for (int dy = -4; dy <= 4; ++dy)
                    for (int dx = -4; dx <= 4; ++dx)
                        if (const Tile* nt = c.tile(lx + dx, ly + dy); nt && isWaterLike(nt->glyph))
                            ++waterNear;
            const bool badPier = (cur->glyph == '8' && waterNear >= 10 && !allowsWaterPier(lm));
            const bool badTile = isWaterLike(cur->glyph) || isRoofOrWall(cur->glyph) || adjWalk == 0 || badPier;
            if (badTile)
            {
                bool found = false;
                for (int r = 1; r <= 48 && !found; ++r)
                {
                    for (int dy = -r; dy <= r && !found; ++dy)
                        for (int dx = -r; dx <= r && !found; ++dx)
                        {
                            if (std::max(std::abs(dx), std::abs(dy)) != r)
                                continue;
                            const int nx = lx + dx, ny = ly + dy;
                            if (!isWalkableTile(c, nx, ny))
                                continue;
                            const Tile* nt = c.tile(nx, ny);
                            if (badPier && nt && nt->glyph == '8')
                                continue;
                            int nadj = 0;
                            for (int ay = -1; ay <= 1; ++ay)
                                for (int ax = -1; ax <= 1; ++ax)
                                    if ((ax || ay) && isWalkableTile(c, nx + ax, ny + ay))
                                        ++nadj;
                            if (nadj >= 2)
                            {
                                lm.x = nx + 0.5;
                                lm.y = ny + 0.5;
                                found = true;
                            }
                        }
                }
            }
        }
    }
    for (const auto& r : roster.residents)
    {
        Entity e;
        e.id = r.id;
        e.name = r.name;
        e.npc = true;
        e.age = r.age;
        e.lastBirthdayDay = candidate.calendarDays_;
        e.description = r.description;
        e.activity = r.workLabel;
        e.speakingColor = r.speakingColor;
        e.appearance = r.appearance;
        // The calendar begins at noon: residents on duty then start at work.
        const bool working = r.startHour <= r.endHour ? r.startHour <= 12 && 12 < r.endHour
                                                      : 12 >= r.startHour || 12 < r.endHour;
        const Spot& start = working ? r.work : r.home;
        e.cellId = start.cell;
        e.position = {start.x, start.y};
        candidate.entities_[e.id] = e;
    }
    if (!roster.residents.empty() || !roster.unplaced.empty())
        candidate.society_.configure(roster);
    candidate.rebuildFixtureIndex();
    candidate.talkDialectOf_ = talkDialectOf_;      // (The talk library's, set before the world loads: doc 83.)
    candidate.mayEnter = mayEnter;
    candidate.allowStoryDoor = allowStoryDoor;
    candidate.beforeDoorTransition = beforeDoorTransition;
    candidate.realClock = realClock;
    candidate.accountOf = accountOf;
    candidate.playerActive = playerActive;
    candidate.partyTogether_ = partyTogether_;
    candidate.partnered_ = partnered_;
    *this = std::move(candidate);
    indexRoads();
    furnishHomes();                                 // Every home's stores, from the start (doc 36).
    return {true, "Authored world loaded atomically.", path};
}

void World::indexRoads()
{
    roadSeams_.clear();
    roadExits_.clear();
    stepsCache_.clear();
    routeNodes_.clear();
    routeRanks_.clear();
    roadMaps_.clear();
    roadWays_.clear();
    crossings_.clear();
    grounds_.clear();
    travelBlocks_.clear();
    travelGrids_.clear();
    climatesFor_ = std::size_t(-1);
    const auto road = [](char code) { return roadTerrain(code); };
    // An outdoor cell's road map, from its glyphs: kept only where there is a road to keep to. And what its land is
    // (for its climate: RatwWeather.cpp): the shares of it under snow and ice, marsh, and sand.
    const auto mapOf = [&](const std::string& id, int width, int height, const auto& glyphAt) {
        auto map = std::make_shared<RoadMap>();
        map->width = width;
        map->height = height;
        map->weight.assign(std::size_t(width) * std::size_t(height), 0);
        bool any = false;
        std::size_t land = 0, snow = 0, marsh = 0, sand = 0;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                const char g = glyphAt(x, y);
                if (g != 'W' && g != '~')
                {
                    ++land;
                    snow += g == '*' || g == 'J' || g == '1' || g == '-';
                    marsh += g == 'w' || g == 'E' || g == 'D';
                    sand += g == '0' || g == ')';             // (Sand, salt flat.)
                }
                const auto* info = terrainInfo(g);
                if (!info || info->solid)
                    continue;
                any = any || road(g);
                map->weight[std::size_t(y) * std::size_t(width) + std::size_t(x)] =
                    std::uint8_t(std::clamp(std::lround(routeWeight(g, info->cost) * 10), 1L, 255L));
            }
        if (land)
            grounds_[id] = {double(snow) / double(land), double(marsh) / double(land), double(sand) / double(land)};
        // Map travel's blocks (travelGrid): a block with a road on it costs a road's step; open country its ground's
        // average cost, dearer off the road (MapTravelOffRoad) and dearer again where little of it is open; a block
        // with almost nothing to stand on (deep water, rock, a building's walls) none.
        {
            const int B = TravelBlock, bw = (width + B - 1) / B, bh = (height + B - 1) / B;
            auto& blocks = travelBlocks_[id];
            blocks.assign(std::size_t(std::max(0, bw)) * std::size_t(std::max(0, bh)), 0);
            for (int by = 0; by < bh; ++by)
                for (int bx = 0; bx < bw; ++bx)
                {
                    int tiles = 0, open = 0, roads = 0;
                    double cost = 0;
                    for (int y = by * B; y < std::min(height, by * B + B); ++y)
                        for (int x = bx * B; x < std::min(width, bx * B + B); ++x)
                        {
                            ++tiles;
                            const char g = glyphAt(x, y);
                            const auto* info = terrainInfo(g);
                            if (g == 'W' || g == '~' || !info || info->solid)
                                continue;
                            ++open;
                            roads += road(g);
                            cost += info->cost;
                        }
                    std::uint8_t value = 0;
                    if (roads >= 2)
                        value = 10;
                    else if (open * 6 >= tiles)
                    {
                        const double tenths = cost / open * MapTravelOffRoad * 10 * (open * 5 >= tiles * 2 ? 1 : 2);
                        value = std::uint8_t(std::clamp(std::lround(tenths), 11L, 255L));
                    }
                    blocks[std::size_t(by * bw + bx)] = value;
                }
        }
        if (any)
        {
            map->walkGrid();
            roadMaps_[id] = std::move(map);
        }
    };
    // Each seam whose own tile is a road, with the seam it pairs with on the far side.
    std::map<std::string, std::pair<std::string, std::string>> onRoad;   // Seam -> (its cell, the far cell).
    std::map<std::string, std::string> pairOf;
    for (const auto& [id, c] : cells_)
    {
        if (c.loaded)
        {
            if (c.outdoors)
                mapOf(id, c.width, c.height, [&](int x, int y) { return c.tile(x, y)->glyph; });
            for (const Door* d : doorsIn(id))
                if (d->boundary && d->passage)
                {
                    pairOf[d->id] = d->linkedDoor;
                    if (const auto* t = c.tile(int(d->position.x), int(d->position.y)); t && road(t->glyph))
                        onRoad[d->id] = {id, d->targetCell};
                }
            continue;
        }
        if (!source_.load)
            continue;
        // A streamed cell not in memory: its tiles and seams read from the build, never loaded.
        std::string text, seams;
        if (!source_.load(id, text, seams).empty())
            continue;
        const auto grid = text.find("grid:");
        if (grid == std::string::npos)
            continue;
        std::vector<std::string_view> rows;
        for (std::size_t at = text.find('\n', grid); at != std::string::npos && at + 1 < text.size();)
        {
            const auto next = text.find('\n', at + 1);
            rows.emplace_back(std::string_view(text).substr(at + 1, (next == std::string::npos ? text.size() : next) - at - 1));
            at = next;
        }
        while (!rows.empty() && rows.back().empty())
            rows.pop_back();
        if (text.find("\noutdoors: true") != std::string::npos && !rows.empty())
        {
            std::size_t width = 0;
            for (const auto& row : rows)
                width = std::max(width, row.size());
            mapOf(id, int(width), int(rows.size()), [&](int x, int y) {
                const auto& row = rows[std::size_t(y)];
                return std::size_t(x) < row.size() ? row[std::size_t(x)] : ' ';
            });
        }
        // Its crossings are learned on the way, as moveOffstage would learn them by loading it: once, never fetched again
        // for that.
        std::istringstream lines(seams);
        std::string line;
        std::vector<Door> sides;
        while (std::getline(lines, line))
        {
            std::istringstream fields(line);
            std::string command;
            Door d;
            if (!(fields >> command) || command != "door" || !parseDoor(fields, d) || d.cellId != id || !d.boundary || !d.passage)
                continue;
            pairOf[d.id] = d.linkedDoor;
            const int x = int(d.position.x), y = int(d.position.y);
            if (y >= 0 && std::size_t(y) < rows.size() && x >= 0 && std::size_t(x) < rows[std::size_t(y)].size() &&
                road(rows[std::size_t(y)][std::size_t(x)]))
                onRoad[d.id] = {id, d.targetCell};
            sides.push_back(std::move(d));
        }
        if (!seamAnchors_.count(id))
            seamAnchors_[id] = std::move(sides);
    }
    for (const auto& [seam, link] : onRoad)
        if (const auto other = pairOf.find(seam); other != pairOf.end() && onRoad.count(other->second))
        {
            roadSeams_.insert(seam);
            roadExits_[link.first].insert(link.second);
        }
}
} // namespace ratw
