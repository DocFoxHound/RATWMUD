#include "RatwGame.h"

#include "RatwCellPrefetch.h"
#include "RatwMotionCore.h"
#include "RatwWire.h"
#include "RatwGifts.h"
#include "RatwCreation.h"
#include "RatwIdentity.h"
#include "RatwLevels.h"
#include "RatwItems.h"
#include "RatwOrigins.h"
#include "RatwWild.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>

#if defined(__unix__) || defined(__APPLE__)
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ratw::game
{
using json::Value;

// --------------------------------------------------------------------------- Stores

namespace
{

// Doc 86, C11: an npc.protect a story sends for a while (lasts run or campaign), not for good.
bool storyHoldLasts(const std::vector<std::optional<std::string>>& row)
{
    json::Value payload;
    std::string problem;
    if (row.size() <= 4 || !row[4] || !json::parse(*row[4], payload, problem) || !payload.isObject())
        return false;
    const auto lasts = payload.string("lasts");
    return lasts == "run" || lasts == "campaign";
}
#if defined(__unix__) || defined(__APPLE__)
// A rename on the disk: the folder holding `file` synced (best effort: a folder that can't be opened is left).
void syncFolderOf(const std::string& file)
{
    auto folder = std::filesystem::path(file).parent_path();
    if (folder.empty())
        folder = ".";
    if (const int fd = ::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); fd >= 0)
    {
        ::fsync(fd);
        ::close(fd);
    }
}
#endif

class DatabaseStore final : public Store
{
  public:
    DbStore db;
    std::unique_ptr<journal::Writer> writer;
    bool database() const override { return true; }
    std::string load() override { return db.load(); }
    bool save(DbStore::Build build, std::uint64_t revision) override { return db.save(std::move(build), revision); }
    bool saveInBackground(DbStore::Build build, std::uint64_t revision) override { return db.saveInBackground(std::move(build), revision); }
    bool flush() override { return db.flush(); }
    void queueEvents(std::vector<WorldEvent> events) override { db.queueEvents(std::move(events)); }
    void queueFacts(std::string facts) override { db.queueFacts(std::move(facts)); }
    void flushEvents() override { db.flushEventsInBackground(); }
    std::vector<std::pair<std::string, std::string>> externalNpcStates() override { return db.externalNpcStates(); }
    std::string error() const override { return db.error(); }
    journal::Writer* journal() override { return writer.get(); }
    bool journalAfter(std::uint64_t after, std::vector<journal::Record>& out, std::string& problem) override
    {
        return db.journalAfter(after, out, problem);
    }
    std::uint64_t storedRevision() const override { return db.storedRevision(); }
};

// The journal in game.journal (migration 0028), written on its own connection so a long checkpoint write never
// holds a trade's record back.
std::unique_ptr<journal::Writer> databaseJournal(const std::string& conninfo, const std::string& worldId)
{
    auto pg = std::make_shared<PgClient>();
    auto commit = [pg, conninfo, worldId](const std::vector<journal::Record>& batch, std::string& error) {
        if (!pg->connected() && !pg->connect(conninfo, error))
            return false;
        auto result = pg->exec("BEGIN");
        for (std::size_t i = 0; result.ok && i < batch.size(); ++i)
            result = pg->exec("INSERT INTO game.journal (world_id, seq, record) VALUES ($1, $2, $3) ON CONFLICT DO NOTHING",
                              {worldId, std::to_string(batch[i].seq), withoutNul(batch[i].text)});
        if (result.ok)
            result = pg->exec("COMMIT");
        if (!result.ok)
        {
            error = result.error;
            pg->exec("ROLLBACK");
        }
        return result.ok;
    };
    auto trim = [pg, conninfo, worldId](std::uint64_t upTo, std::string& error) {
        if (!pg->connected() && !pg->connect(conninfo, error))
            return false;
        const auto result = pg->exec("DELETE FROM game.journal WHERE world_id = $1 AND seq <= $2", {worldId, std::to_string(upTo)});
        error = result.error;
        return result.ok;
    };
    return std::make_unique<journal::Writer>(commit, trim);
}

class FileStore final : public Store
{
  public:
    std::string path, problem;
    std::unique_ptr<journal::Writer> writer;
    journal::Writer* journal() override { return writer.get(); }
    bool journalAfter(std::uint64_t after, std::vector<journal::Record>& out, std::string& trouble) override
    {
        return journal::readFile(path + ".journal", after, out, trouble);
    }
    std::string snapshotFile() const override { return path; }
    bool database() const override { return false; }
    std::string load() override
    {
        std::ifstream in(path, std::ios::binary);
        if (!in)
            return {};
        std::ostringstream text;
        text << in.rdbuf();
        return text.str().empty() ? "{\"schema\":-1}" : text.str();
    }
    bool save(DbStore::Build build, std::uint64_t) override
    {
        Value document;
        std::string states;
        build(document, states);
        const std::string temp = path + ".tmp";
#if defined(__unix__) || defined(__APPLE__)
        // On the disk before it replaces the save, and the rename on the disk before the journal is trimmed of what it
        // covers (Game::save trims next): a power cut never leaves an old or empty save with its journal records gone.
        {
            const std::string text = json::dump(document);
            const int fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);   // (Account verifiers: the owner's.)
            if (fd < 0)
            {
                problem = "Cannot write " + temp + ".";
                return false;
            }
            std::size_t done = 0;
            bool ok = true;
            while (ok && done < text.size())
            {
                const auto n = ::write(fd, text.data() + done, text.size() - done);
                if (n < 0 && errno == EINTR)
                    continue;
                ok = n > 0;
                if (ok)
                    done += std::size_t(n);
            }
            ok = ok && ::fsync(fd) == 0;
            ok = ::close(fd) == 0 && ok;
            if (!ok)
            {
                problem = "Cannot write " + temp + ".";
                return false;
            }
        }
        if (std::rename(temp.c_str(), path.c_str()) != 0)
        {
            problem = "Cannot replace " + path + ".";
            return false;
        }
        syncFolderOf(path);
#else
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            if (!out)
            {
                problem = "Cannot write " + temp + ".";
                return false;
            }
            out << json::dump(document);
            if (!out.flush())
            {
                problem = "Cannot write " + temp + ".";
                return false;
            }
        }
        if (std::rename(temp.c_str(), path.c_str()) != 0)
        {
            problem = "Cannot replace " + path + ".";
            return false;
        }
#endif
        return true;
    }
    bool saveInBackground(DbStore::Build build, std::uint64_t revision) override { return save(std::move(build), revision); }
    bool flush() override { return true; }
    void queueEvents(std::vector<WorldEvent>) override {}
    std::vector<std::pair<std::string, std::string>> externalNpcStates() override { return {}; }
    std::string error() const override { return problem; }
};

class ScratchStoreImpl final : public Store
{
  public:
    explicit ScratchStoreImpl(std::unique_ptr<Store> inner) : inner_(std::move(inner)) {}
    std::unique_ptr<journal::Writer> writer = journal::memoryWriter(std::make_shared<std::vector<journal::Record>>());
    journal::Writer* journal() override { return writer.get(); }
    bool journalAfter(std::uint64_t after, std::vector<journal::Record>& out, std::string& error) override
    {
        return inner_->journalAfter(after, out, error);     // The real server's journal, read to replay over its save.
    }
    bool database() const override { return false; }
    std::string load() override { return inner_->load(); }
    bool save(DbStore::Build, std::uint64_t) override { return true; }
    bool saveInBackground(DbStore::Build, std::uint64_t) override { return true; }
    bool flush() override { return true; }
    void queueEvents(std::vector<WorldEvent>) override {}
    std::vector<std::pair<std::string, std::string>> externalNpcStates() override { return inner_->externalNpcStates(); }
    std::string error() const override { return {}; }

  private:
    std::unique_ptr<Store> inner_;
};

// A scratch world started from a checkpoint file instead of its own save (Options::checkpointFile: the conversation
// simulator's fixtures, doc 84 §15.1): the file read (through gzip when it ends .gz), nothing written, no journal replayed
// over it, and none of a database world's copied NPC states applied (the file has its own).
class CheckpointFileStoreImpl final : public Store
{
  public:
    explicit CheckpointFileStoreImpl(std::string path) : path_(std::move(path)) {}
    std::unique_ptr<journal::Writer> writer = journal::memoryWriter(std::make_shared<std::vector<journal::Record>>());
    journal::Writer* journal() override { return writer.get(); }
    bool journalAfter(std::uint64_t, std::vector<journal::Record>&, std::string&) override { return true; }
    bool database() const override { return false; }
    std::string load() override
    {
        std::string text;
        if (path_.size() > 3 && path_.compare(path_.size() - 3, 3, ".gz") == 0)
        {
            std::string quoted = "'";
            for (const char c : path_)
                quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
            quoted += "'";
            if (FILE* p = ::popen(("gzip -dc " + quoted).c_str(), "r"))
            {
                char buffer[1 << 16];
                for (std::size_t n; (n = std::fread(buffer, 1, sizeof buffer, p)) > 0;)
                    text.append(buffer, n);
                if (::pclose(p) != 0)
                    text.clear();
            }
        }
        else
        {
            std::ifstream in(path_, std::ios::binary);
            std::ostringstream all;
            all << in.rdbuf();
            text = all.str();
        }
        if (text.empty())
            problem_ = "the checkpoint file " + path_ + " can't be read";
        return text.empty() ? std::string("{\"schema\":-1}") : text;
    }
    bool save(DbStore::Build, std::uint64_t) override { return true; }
    bool saveInBackground(DbStore::Build, std::uint64_t) override { return true; }
    bool flush() override { return true; }
    void queueEvents(std::vector<WorldEvent>) override {}
    std::vector<std::pair<std::string, std::string>> externalNpcStates() override { return {}; }
    std::string error() const override { return problem_; }

  private:
    std::string path_, problem_;
};

class MemoryStoreImpl final : public Store
{
  public:
    std::string saved;
    std::shared_ptr<std::vector<journal::Record>> records = std::make_shared<std::vector<journal::Record>>();
    std::unique_ptr<journal::Writer> writer = journal::memoryWriter(records);
    journal::Writer* journal() override { return writer.get(); }
    bool journalAfter(std::uint64_t after, std::vector<journal::Record>& out, std::string&) override
    {
        writer->flush();
        for (const auto& r : *records)
            if (r.seq > after)
                out.push_back(r);
        return true;
    }
    bool database() const override { return false; }
    std::string load() override { return saved; }
    bool save(DbStore::Build build, std::uint64_t) override
    {
        Value document;
        std::string states;
        build(document, states);
        saved = json::dump(document);
        return true;
    }
    bool saveInBackground(DbStore::Build build, std::uint64_t revision) override { return save(std::move(build), revision); }
    bool flush() override { return true; }
    void queueEvents(std::vector<WorldEvent>) override {}
    std::vector<std::pair<std::string, std::string>> externalNpcStates() override { return {}; }
    std::string error() const override { return {}; }
};

std::string lowerAscii(std::string s)
{
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    return s;
}
std::string base36(std::uint64_t n)
{
    std::string out;
    for (; n; n /= 36)
        out.insert(out.begin(), "0123456789abcdefghijklmnopqrstuvwxyz"[n % 36]);
    return out;
}
std::string format(const char* fmt, double a, double b)
{
    char buf[256];
    std::snprintf(buf, sizeof buf, fmt, a, b);
    return buf;
}
} // namespace

std::unique_ptr<Store> scratchStore(std::unique_ptr<Store> inner)
{
    return inner ? std::make_unique<ScratchStoreImpl>(std::move(inner)) : nullptr;
}

std::unique_ptr<Store> databaseStore(const std::string& conninfo, const std::string& worldId, std::string& error)
{
    auto store = std::make_unique<DatabaseStore>();
    if (!store->db.open(conninfo, worldId, error))
        return nullptr;
    if (store->db.journalSupported())
        store->writer = databaseJournal(conninfo, worldId);
    return store;
}

std::unique_ptr<Store> fileStore(const std::string& path, std::string& error)
{
    if (path.empty())
    {
        error = "A save path is needed.";
        return nullptr;
    }
    auto store = std::make_unique<FileStore>();
    store->path = path;
    store->writer = journal::fileWriter(path + ".journal");
    return store;
}

std::unique_ptr<Store> memoryStore() { return std::make_unique<MemoryStoreImpl>(); }

// --------------------------------------------------------------------------- The game

namespace
{
FRatwCellPrefetch& prefetcher()
{
    static FRatwCellPrefetch p;                    // (One world per process.)
    return p;
}
bool prefetching = false;
} // namespace

Game::Game(Options options)
    : options_(std::move(options)), accounts_(options_.central.url.empty() ? accounts::AccountKind::Password : accounts::AccountKind::Central),
      random_(std::random_device{}())
{
    // A Chapter's rented places are locked to all but its members and guests (doc 32, 5.2).
    world_.mayEnter = [this](const std::string& who, const std::string& cell) { return mayEnterPlace(who, cell); };
    // Allow players on active campaign/bridge/sidequest beats to reach off-shift campaign NPCs at home without night/rain soft-locks.
    world_.allowStoryDoor = [this](const std::string& who, const std::string& cell) { return allowCampaignHomeDoor(who, cell); };
    // Healer clinics are instanced per player / party so players share clinic scenes cleanly with zero NPC schedule loops.
    world_.beforeDoorTransition = [this](const std::string& who, const Door& d) {
        return enterKnucklebonesReckoning(who, d) || enterSumpCampaignInstance(who, d) ||
               enterKeepersCampaignInstance(who, d) || enterWardenCampaignInstance(who, d) ||
               enterWatchCampaignInstance(who, d) ||
               enterHealerInstance(who, d);
    };
    world_.realClock = [] { return Game::now(); };                                  // (Practice's day: doc 49.)
    // A room scene starts Private in a rented place (doc 51, §5). (Residents' homes too, in the plan; but the world
    // doesn't tell a home from an inn or a shop its keeper lives in, so a home's scene starts Open for now.)
    social_.privatePlace = [this](const std::string& cell) { return estates_.lease(cell) != nullptr; };
    world_.accountOf = [this](const std::string& who) { return accounts_.ownerOf(who); };
    // Party members can always see sneaking party mates along clear line of sight.
    world_.setPartyTogether([this](const std::string& a, const std::string& b) { return parties_.together(a, b); });
    world_.playerActive = [this](const std::string& who) {   // (At the keys in the last five minutes: doc 49.)
        const auto at = operatorActivity_.find(who);
        const auto* e = world_.entity(who);              // An action or chat, or a step walked.
        return (at != operatorActivity_.end() && now() - at->second < 300) || (e && e->lastPoseAt >= 0 && world_.time() - e->lastPoseAt < 300);
    };
    setSpeed(options_.speed);
    setSpeedMax(options_.speedMax);
}

bool Game::allowCampaignHomeDoor(const std::string& playerId, const std::string& targetCell) const
{
    auto running = [&](const std::string& id) {
        const auto* q = storylines_.find(id);
        return q && q->state == "running";
    };
    const bool sumpMain = running("sump-campaign-" + playerId);
    const bool keepersMain = running("keepers-campaign-" + playerId) || running("keepers-bridge-" + playerId);
    const bool wardenMain = running("warden-campaign-" + playerId) || running("warden-bridge-" + playerId);
    const bool watchMain = running("watch-campaign-" + playerId) || running("watch-bridge-" + playerId);
    if (targetCell == "rm_carrow_house")
        return sumpMain || watchMain || running("sump-side-debt-" + playerId);
    if (targetCell == "r2_rag_end" || targetCell == "rm_gorringe_house")
        return sumpMain || watchMain;
    if (targetCell == "rm_the_watch_house" || targetCell == "r2_pitch_court_house" ||
        targetCell == "r2_pitch_court_house_up" || targetCell == "rm_thorncote_house" ||
        targetCell == "rm_moss_house")
        return watchMain;
    if (targetCell == "rm_saltwick_house")
        return sumpMain || running("sump-side-fence-" + playerId) ||
               running("sump-side-debt-" + playerId) || running("sump-side-pits-" + playerId);
    if (targetCell == "r2_anchor_yard_house" || targetCell == "r2_anchor_yard_house_up" ||
        targetCell == "r2_gull_end" || targetCell == "r2_gull_end_top")
        return keepersMain || running("keepers-side-confessional-" + playerId);
    if (targetCell == "rm_rook_house_2")
        return sumpMain || wardenMain;
    return false;
}

Game::~Game()
{
    *alive_ = false;
    realmStop_ = true;
    if (realmThread_.joinable())
        realmThread_.join();
    reapSnapshot(true);
    if (store_)
    {
        store_->flush();
        if (auto* writer = store_->journal())
            writer->flush();
        // A clean stop (Phase 9's last repair): the acts applied whose records have now been written are answered, so the
        // DM's tool never shows a paid grant "waiting" until some later server starts. (One whose record still couldn't
        // be written stays queued: the next server applies it or answers it from the record.)
        releaseDmStatuses();
    }
    letGoOfOwnership();                             // Last, once everything is written.
}

void Game::note(const char* level, const std::string& text)
{
    if (log)
        log(level, text);
    else
        std::cerr << "[" << level << "] " << text << '\n';
}

double Game::now()
{
    return double(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

double Game::clock()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string Game::guid()
{
    char out[33];
    std::snprintf(out, sizeof out, "%016llx%016llx", static_cast<unsigned long long>(random_()), static_cast<unsigned long long>(random_()));
    return out;
}

bool Game::start(std::string& problem)
{
    // Ticket mode (doc 77, 5): opt-in, and strict about what may come with it.
    if (ticketMode() && !startTickets(problem))
        return false;
    // Cheaper voices (doc 28): the router, and the ledger. Not needed to play.
    if (!options_.voiceData.empty())
    {
        std::string trouble;
        if (voices_.load(options_.voiceData, trouble))
            note("info", "RATW_VOICE router " + std::string(voices_.routes() ? "on" : "off"));
        else
            note("warn", "RATW_VOICE the voice data could not be read (" + trouble + "); models answer everything");
        // The window's own understanding of typed words (doc 84 §13.5, Phase 13): what answers them without the Mind.
        std::ifstream in(options_.voiceData + "/understand.json", std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        if (std::string why; !in || !understanding_.load(text.str(), why))
            note("warn", "RATW_VOICE understand.json could not be read (" + (in ? why : std::string("missing")) +
                             "); typed words in the window go unanswered without the Mind");
    }
    // The talk library (doc 62): every written line residents say to each other, and call out. Beside the voice data
    // unless named.
    auto talkData = options_.talkData;
    if (talkData.empty() && !options_.voiceData.empty())
    {
        auto voice = std::filesystem::path(options_.voiceData).lexically_normal();
        if (!voice.has_filename())
            voice = voice.parent_path();                // (".../Voice/")
        talkData = (voice.parent_path() / "Talk").string();
    }
    if (!talkData.empty())
    {
        std::string trouble;
        talkDir_ = talkData;
        if (talk_.load(talkData, trouble))
        {
            note("info", "RATW_TALK " + std::to_string(talk_.size()) + " rules and scenes for residents' talk");
            world_.setTalkDialects(talk_.settings().dialectOf);   // (Fenshore's folk speak as Mirebridge's: doc 83.)
        }
        else
            note("warn", "RATW_TALK the talk library could not be read; residents keep to authored lines:\n" + trouble);
    }
    if (!options_.voiceLog.empty() && !options_.scratch)    // (The ledger is the real server's.)
    {
        voiceLog_.open(options_.voiceLog, std::ios::app);
        if (!voiceLog_)
            note("warn", "RATW_VOICE the ledger " + options_.voiceLog + " cannot be written");
    }
    if (!options_.checkpointFile.empty() && !options_.scratch)
    {
        problem = "a checkpoint file is only for a scratch world (it is read, and nothing is saved over it)";
        return false;
    }
    // One server per world, before anything is loaded or written. A scratch server writes nothing: it needn't own it.
    if (options_.scratch)
        note("info", "RATW_SCRATCH a scratch server (pid " + std::to_string(::getpid()) +
                         "): nothing it does is saved, and it runs beside any other server. Stop it when you're done.");
    else if (!takeOwnership(problem))
        return false;
    const bool live = !options_.database.empty();
    if (live)
    {
        if (!loadFromDatabase(problem))
            return false;
        store_ = databaseStore(options_.conninfo, liveWorldId_, problem);
        if (options_.scratch)
            store_ = scratchStore(std::move(store_));
        if (store_ && !options_.checkpointFile.empty())   // (From a fixture's checkpoint: doc 84 §15.1.)
            store_ = std::make_unique<CheckpointFileStoreImpl>(options_.checkpointFile);
        if (!store_)
        {
            problem = "the world database save is unavailable: " + problem;
            return false;
        }
    }
    else
    {
        if (!options_.worldExport.empty())
        {
            if (!loadExport(problem))
                return false;
        }
        else if (!options_.worldFile.empty())
        {
            const auto loaded = world_.loadWorldFile(options_.worldFile);
            if (!loaded.ok)
            {
                problem = loaded.message;
                return false;
            }
            note("info", "RATW_WORLD_IMPORTED cells=" + std::to_string(world_.cells().size()) + " residents=" +
                             std::to_string(world_.society().state().residents.size()));
        }
        else
        {
            for (const auto& file : options_.cellFiles)
                if (const auto loaded = world_.loadCellFile(file); !loaded.ok)
                    note("warning", "RATW authored cell rejected; using built-in fallback: " + loaded.message);
            for (const auto& [id, cell] : world_.cells())
                world_.cell(id)->region = "demo_reach";
        }
        store_ = customStore_ ? std::move(customStore_) : options_.savePath.empty() ? memoryStore() : fileStore(options_.savePath, problem);
        if (options_.scratch && store_)
            store_ = scratchStore(std::move(store_));
        if (store_ && !options_.checkpointFile.empty())
            store_ = std::make_unique<CheckpointFileStoreImpl>(options_.checkpointFile);
        if (!store_)
            return false;
    }
    storageReady_ = true;
    if (!live)
        loadMantles({});                            // (From files, if any: Options::mantlesFrom. Doc 84 Phase 9.)
    // A hunt (doc 41) may be joined by a hunter's friends: their party, or their Chapter.
    world_.setFriends([this](const std::string& a, const std::string& b) {
        const auto* pa = parties_.of(a);
        const auto* ca = chapters_.of(a);
        return (pa && pa == parties_.of(b)) || (ca && ca == chapters_.of(b));
    });
    // Hunting together (doc 53): no one blocked by a hunter may join or ask (doc 50's block).
    world_.setBlocked([this](const std::string& a, const std::string& b) { return blocked(a, b); });
    world_.setPartnered([this](const std::string& a, const std::string& b) { return parties_.together(a, b); });
    world_.setEventWatcher([this](const WorldEvent& e) { watchEvent(e); });
    world_.setNamer([this](const std::string& knower, const std::string& subject) {   // (Talk speaks only names given: doc 56.)
        return knowsName(knower, subject) ? labelFor(knower, subject) : std::string();
    });
    world_.setProtected([this](const std::string& id) { return isProtected(id); });   // (Doc 57, 6.)
    world_.setHolderOf([this](const std::string& player) { return accountOf(player); });   // (Talk's prices: doc 79, 11.)
    world_.setTalkFavourites([this](const std::string& id) { return talkFavourites(id); });   // (Doc 84 §8.5.)
    world_.setTalkCovers([this](const std::string& id) { return talkCovers(id); });           // (Doc 84 §43.)
    world_.talkLedger().enabled = options_.talkLedger;   // (Off for fast economy sims: --no-talk-ledger.)
    world_.setKnower([this](const std::string& knower, const std::string& subject) {   // (As the town knows them: doc 57, 5.)
        const bool named = knowsName(knower, subject);
        return World::Known{named ? labelFor(knower, subject) : strangerLabel(subject), named};
    });
    world_.setDeedWords([this](const std::string& teller, const std::string& claim, const std::string& subject) {
        return fameWords(teller, claim, subject);
    });   // (Deeds a resident may thank for: doc 55, 5.)
    world_.setBedRight([this](const std::string& id, const std::string& cell) { return hasBedRight(id, cell); });   // (Doc 54, 1.)
    if (!health_ && !options_.savePath.empty() && !options_.scratch)
        health_ = health::Recorder::file(options_.savePath + ".health.jsonl");
    if (options_.workerThreads > 0)
    {
        pool_ = std::make_unique<Pool>(options_.workerThreads);
        world_.setParallel([this](std::size_t count, const std::function<void(std::size_t)>& job) { pool_->run(count, job); });
        world_.setRoutesOffThread(true);
    }
    {
        // Uploaded portraits (doc 29, phase 9): beside the save, or in the database. Not needed to play.
        std::string trouble;
        artwork_ = options_.scratch ? art::memoryStore()
                   : live ? art::databaseStore(options_.conninfo, liveWorldId_, trouble)
                   : options_.savePath.empty() ? art::memoryStore() : art::folderStore(options_.savePath + ".art", trouble);
        if (artwork_)
            for (const auto& m : artwork_->all())
                artworkMeta_[m.id] = m;
        else
            note("warn", "RATW_ARTWORK portraits can't be uploaded: " + trouble);
    }
    {
        // Reports (doc 50, Phase 2): beside the save, or in the database; in memory where neither can keep them.
        std::string trouble;
        reports_ = options_.scratch ? reports::memoryStore()
                   : live ? reports::databaseStore(options_.conninfo, liveWorldId_, trouble)
                   : options_.savePath.empty() ? reports::memoryStore() : reports::folderStore(options_.savePath + ".reports", trouble);
        if (!reports_)
        {
            note("warn", "RATW_REPORTS kept in memory only: " + trouble);
            reports_ = reports::memoryStore();
        }
        for (const auto& r : reports_->all())
            reportCache_[r.id] = r;
    }
    const std::string payload = store_->load();
    load(payload);
    syncMantleLedger();                             // (Doc 84 Phase 10: the checkpoint's mantle ledger with the rows'.)
    if (auto* writer = store_->journal(); writer && storageReady_ && !journalSeq_)
    {
        // No checkpoint to replay over (a world never saved): records left by a crash before its first snapshot
        // can't be applied to anything. They are set aside, and new ones numbered after them.
        std::vector<journal::Record> orphans;
        std::string trouble;
        if (store_->journalAfter(0, orphans, trouble) && !orphans.empty())
        {
            journalSeq_ = orphans.back().seq;
            writer->trim(journalSeq_);
            note("warn", "RATW_JOURNAL " + std::to_string(orphans.size()) + " record(s) without a checkpoint were set aside");
        }
    }
    // A world never saved is saved now, so the journal always has a checkpoint to be replayed over.
    if (payload.empty() && storageReady_ && store_->journal())
        save();
    if (!storageReady_)
    {
        problem = "the save could not be read; it is kept as it is and nothing is saved over it (" + store_->error() + ")";
        if (live || options_.requireStorage)
            return false;
        note("error", "RATW " + problem);
    }
    if (live)
        applyExternalNpcStates();
    startEconomy();                                 // (The staged economy's settings, overrides and slider: doc 79, Phase 9.)
    if (!options_.directorDirectory.empty())
    {
        director_.log = [this](const std::string& text) { note("error", text); };
        // (The Storykeeper's grants keep the community world's guards, as the DM tool's do: doc 78, 8.)
        director_.grantRefused = [this](const std::string& player, std::int64_t coins) {
            auto asked = json::Value::object();
            asked.add("coins", double(coins));
            return dmActRefused("character.grant", player, json::dump(asked));
        };
        director_.granted = [this](const std::string& player, std::int64_t moved, const std::string& reason) {
            if (communityWorld())
                tellActedOn(player, actorWords() + (moved > 0 ? " grants you " : " fines you ") + std::to_string(moved > 0 ? moved : -moved) +
                                        " pennies: " + reason + ".");
        };
        if (!director_.configure(options_.directorDirectory))
        {
            problem = "the operator bridge needs a healthy checkpoint and an absolute owner-private directory.";
            return false;
        }
        save();
        if (!storageReady_)
        {
            problem = "the save failed.";
            return false;
        }
        note("info", "RATW private operator bridge enabled; no character credentials are accepted.");
    }
    mind_.configure(options_.dialogueEndpoint);
    mendRoadNotices();                              // (The boards from the checkpoint, the Board and roads by the journal.)
    consolidate();
    world_.society().takeTillsMoved();              // (The journal starts from here: nothing moved before it is its to tell.)
    prime(shadow_);
    journalRestored();
    note("info", "RATW authoritative world ready; 20Hz; save=" +
                     std::string(options_.scratch ? "none (scratch: read from " + (live ? options_.database + " database" : options_.savePath) + ")"
                                 : live ? options_.database + " database" : options_.savePath.empty() ? "memory" : options_.savePath) +
                     "; dialogue=" + mind_.label());
    startRealmMap();                                // (The realm's map, whole, made off the game thread: RatwRealmMap.h.)
    return true;
}

bool Game::loadFromDatabase(std::string& problem)
{
    // Any registered world (Database/worlds.json, doc 66): its launcher checks the key against the registry and gives
    // its connection; the key only names it here.
    if (options_.database.empty())
    {
        problem = "name the world's database (a key from python3 tools/world_db.py list).";
        return false;
    }
    if (options_.conninfo.empty())
    {
        problem = "set RATW_DATABASE_URL (tools/live.sh does this from Database/.env).";
        return false;
    }
    if (!worldDb_.connect(options_.conninfo, problem))
    {
        problem = "cannot reach the " + options_.database + " database: " + problem;
        return false;
    }
    if (options_.scratch)
        worldDb_.exec("SET default_transaction_read_only = on");   // Whatever slips through is refused by the database.
    else
    {
        std::string why;
        const int state = maintenanceState(why);
        hostOnly_ = state == 2;                     // (Open only to the host: doc 78, 10.3.)
        if (state == 1)
        {
            // (A scratch server writes nothing and may look at a world in maintenance; the real one waits: tools/live.sh.)
            problem = "the " + options_.database + " world is closed for maintenance" + (why.empty() ? "" : " (" + why + ")") +
                      "; its server starts once it is opened again (the DM, or python3 tools/world_sync.py maintenance " +
                      options_.database + " off).";
            exit_ = MaintenanceExit;
            return false;
        }
        if (hostOnly_)
            note("info", "RATW_HOST_ONLY the world is open only to its host");
    }
    const bool pinned = options_.scratch && options_.worldBuild > 0;
    const auto build = worldDb_.exec("SELECT w.id, b.id, coalesce(b.release, 0), b.files::text FROM world.worlds w "
                                     "JOIN world.builds b ON b.world_id = w.id" +
                                     std::string(pinned ? " WHERE b.id = " + std::to_string(options_.worldBuild) : "") +
                                     " ORDER BY b.id DESC LIMIT 1");
    if (pinned && build.ok && build.rows.empty())
    {
        problem = "the " + options_.database + " database has no world build " + std::to_string(options_.worldBuild) +
                  " (the one asked for)";
        return false;
    }
    if (!build.ok || build.rows.empty() || !build.rows[0][3])
    {
        problem = "the " + options_.database + " database has no world build yet" +
                  (build.ok ? std::string(" (Push to live makes one for a live world; python3 tools/world_build.py " + options_.database + " for a dev world)") : ": " + build.error);
        return false;
    }
    const auto& row = build.rows[0];
    Value files;
    std::string error;
    if (!json::parse(*row[3], files, error) || !files.isObject())
    {
        problem = "build " + *row[1] + " is not readable.";
        return false;
    }
    worldFiles_.clear();
    for (const auto& [name, text] : files.fields())
    {
        if (!text.isString())
        {
            problem = "build " + *row[1] + " has a malformed file entry.";
            return false;
        }
        worldFiles_[name] = text.asString();
    }
    // The build's format (doc 78, 12.5): a world before migration 0065 has no number, which is format 1.
    if (const auto format = worldDb_.exec("SELECT format FROM world.builds WHERE id = " + *row[1]);
        format.ok && !format.rows.empty() && format.rows[0][0] && !readsBuildFormat(std::atoi(format.rows[0][0]->c_str())))
    {
        problem = "RATW_BUILD_FORMAT build " + *row[1] + " is in map format " + *format.rows[0][0] + ", and this server loads " +
                  (WorldBuildFormat > 1 ? std::to_string(WorldBuildFormat - 1) + " and " : std::string()) +
                  std::to_string(WorldBuildFormat) + ": the map has to be built again (Publish, or python3 tools/world_build.py " +
                  options_.database + ").";
        return false;
    }
    worldFiles_["world.ratw"] = withoutPeople(worldFiles_["world.ratw"]);
    liveWorldId_ = *row[0];
    if (!options_.scratch)
    {
        watch_ = std::make_unique<watch::Feed>(options_.conninfo, liveWorldId_);
        health_ = health::Recorder::database(options_.conninfo, liveWorldId_);
    }
    loadedBuild_ = std::stoll(*row[1]);
    streamedBuild_ = worldFiles_["world.ratw"].rfind("RATW_WORLD 3", 0) == 0;
    cellHeaders_.clear();
    if (streamedBuild_)
    {
        const auto headers = worldDb_.exec("SELECT cell_id, header FROM world.build_cells WHERE build_id = $1", {std::to_string(loadedBuild_)});
        if (!headers.ok || headers.rows.empty())
        {
            problem = "build " + std::to_string(loadedBuild_) + " has no cells: " + headers.error;
            return false;
        }
        for (const auto& cell : headers.rows)
            if (cell[0] && cell[1])
                cellHeaders_[*cell[0]] = *cell[1];
        std::string prefetchProblem;
        // (One prefetcher a process: a second world started in it, as the conversation simulator starts one from each
        // fixture checkpoint (doc 84 §15.1), keeps the one already fetching this build's cells.)
        static std::string prefetchingBuild;
        if (!prefetching || prefetchingBuild != std::to_string(loadedBuild_))
        {
            if (prefetching)
                prefetcher().Stop();
            prefetching = prefetcher().Start(options_.conninfo, std::to_string(loadedBuild_), prefetchProblem);
            prefetchingBuild = prefetching ? std::to_string(loadedBuild_) : std::string();
        }
        if (!prefetching)
            note("warning", "RATW cells will not be fetched ahead (each loads when needed): " + prefetchProblem);
    }
    if (!loadWithLivePeople(world_, problem))
        return false;
    std::string listen;
    if (!worldDb_.listen("ratw_release", listen))
        note("warning", "RATW will not hear about new releases: " + listen);
    if (!worldDb_.listen("ratw_dm", listen))
        note("warning", "RATW will check for Dungeon Master actions once a minute: " + listen);
    if (!options_.scratch && !worldDb_.listen("ratw_maintenance", listen))
        note("warning", "RATW will check for maintenance once a minute: " + listen);
    // The Country folk the farms' rule placed before their words were written for their posts (doc 79, Progress, "The
    // Country folk's words"): mended, and (but on a scratch server, which writes nothing) their rows with them.
    if (const auto mended = world_.mendCountryWords(); !mended.empty())
    {
        int written = 0;
        for (const auto& [id, words] : mended)
            if (!options_.scratch &&
                worldDb_.exec("UPDATE live.npcs SET description = $3, greeting = $4, work_label = $5 WHERE world_id = $1 AND id = $2",
                              {liveWorldId_, id, words.description, words.greeting, words.label}).ok)
                ++written;
        note("info", "RATW_RESIDENT words mended for " + std::to_string(mended.size()) + " of the Country folk (" +
                         std::to_string(written) + " rows written)");
    }
    loadVoices();                                   // (Each resident's voice, the dialects, figures: doc 62, phase 6.)
    note("info", "RATW_DATABASE_WORLD_LOADED database=" + options_.database + " world=" + liveWorldId_ + " build=" +
                     std::to_string(loadedBuild_) + " release=" + (row[2] ? *row[2] : "0") + " cells=" + std::to_string(world_.cells().size()) +
                     " residents=" + std::to_string(world_.society().state().residents.size()) + " streamed=" +
                     (streamedBuild_ ? "1" : "0") + " loaded=" + std::to_string(world_.loadedCells()));
    return true;
}

bool Game::loadExport(std::string& problem)
{
    namespace fs = std::filesystem;
    const fs::path root = options_.worldExport;
    std::error_code error;
    worldFiles_.clear();
    cellHeaders_.clear();
    exportCells_.clear();
    std::map<std::string, std::string> seams;
    for (fs::recursive_directory_iterator it(root, error), end; !error && it != end; it.increment(error))
    {
        if (!it->is_regular_file())
            continue;
        std::ifstream in(it->path(), std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        const std::string path = fs::relative(it->path(), root).generic_string();
        if (path.rfind("cells/", 0) == 0 && path.size() > 11 && path.compare(path.size() - 5, 5, ".cell") == 0)
        {
            const std::string id = path.substr(6, path.size() - 11), body = text.str();
            const auto grid = body.find("grid:");
            cellHeaders_[id] = grid == std::string::npos ? body : body.substr(0, grid + 5);
            exportCells_[id].first = body;
        }
        else if (path.rfind("seams/", 0) == 0)
            seams[path.substr(6)] = text.str();
        else
            worldFiles_[path] = text.str();
    }
    if (error || !worldFiles_.count("world.ratw"))
    {
        problem = "no world export at " + root.string() + (error ? ": " + error.message() : " (no world.ratw)");
        return false;
    }
    for (auto& [id, cell] : exportCells_)
        cell.second = seams[id];
    streamedBuild_ = worldFiles_["world.ratw"].rfind("RATW_WORLD 3", 0) == 0;
    if (streamedBuild_)
        world_.setCellSource(cellSource());
    const auto loaded = world_.loadWorldFiles(worldFiles_, root.string());
    if (!loaded.ok)
    {
        problem = loaded.message;
        return false;
    }
    note("info", "RATW_WORLD_EXPORT cells=" + std::to_string(world_.cells().size()) + " residents=" +
                     std::to_string(world_.society().state().residents.size()));
    return true;
}

std::string Game::withoutPeople(const std::string& manifest)
{
    std::istringstream in(manifest);
    std::string line, out;
    bool first = true;
    while (std::getline(in, line))
    {
        if (first)
        {
            first = false;
            if (line == "RATW_WORLD 1")
                line = "RATW_WORLD 2";             // The version that allows NPC records, which are added next.
        }
        else if (line.rfind("economy ", 0) == 0 || line.rfind("route ", 0) == 0 || line.rfind("resident ", 0) == 0 ||
                 line.rfind("story ", 0) == 0 || line.rfind("faction ", 0) == 0 || line.rfind("joinable ", 0) == 0 ||
                 line.rfind("kin ", 0) == 0 || line.rfind("store ", 0) == 0 || line.rfind("nostore ", 0) == 0 ||
                 line.rfind("loop ", 0) == 0 || line.rfind("countryoff ", 0) == 0 || line.rfind("subsidy ", 0) == 0 ||
                 line.rfind("comforts ", 0) == 0 || line.rfind("season ", 0) == 0 || line.rfind("rule ", 0) == 0 ||
                 line.rfind("service ", 0) == 0 || line.rfind("farms ", 0) == 0 || line.rfind("farmarea ", 0) == 0 ||
                 line.rfind("farm ", 0) == 0 || line.rfind("overrides ", 0) == 0 || line.rfind("band ", 0) == 0 ||
                 line.rfind("protected ", 0) == 0 || line.rfind("wander ", 0) == 0)
            continue;                              // (The economy's records come with the people's; the old economy's are read past: doc 79, 14.)
        else if (line.rfind("territory ", 0) == 0)
        {
            std::istringstream fields(line.substr(10));
            std::string id, region, chapter;
            if (fields >> std::quoted(id) >> std::quoted(region) >> std::quoted(chapter))
            {
                std::ostringstream kept;
                kept << "territory " << std::quoted(id) << ' ' << std::quoted(region) << ' ' << std::quoted(chapter) << " 0";
                line = kept.str();
            }
        }
        out += line + "\n";
    }
    return out;
}

World::CellSource Game::cellSource()
{
    World::CellSource source;
    source.header = [this](const std::string& id, std::string& header) {
        const auto found = cellHeaders_.find(id);
        if (found == cellHeaders_.end())
            return "The build has no cell " + id + ".";
        header = found->second;
        return std::string();
    };
    const auto build = std::to_string(loadedBuild_);
    source.load = [this, build](const std::string& id, std::string& body, std::string& seams) {
        if (!exportCells_.empty())
        {
            const auto found = exportCells_.find(id);
            if (found == exportCells_.end())
                return "The export has no cell " + id + ".";
            body = found->second.first;
            seams = found->second.second;
            return std::string();
        }
        if (prefetching && prefetcher().Take(id, body, seams))
            return std::string();
        const auto cell = worldDb_.exec("SELECT body, seams FROM world.build_cells WHERE build_id = $1 AND cell_id = $2", {build, id});
        if (!cell.ok || cell.rows.empty() || !cell.rows[0][0])
            return "Cannot read cell " + id + " of build " + build + ": " + (cell.ok ? std::string("missing") : cell.error);
        body = *cell.rows[0][0];
        seams = cell.rows[0][1] ? *cell.rows[0][1] : "";
        return std::string();
    };
    return source;
}

bool Game::loadWithLivePeople(World& into, std::string& problem)
{
    const auto people = worldDb_.exec("SELECT live.people_manifest($1)", {liveWorldId_});
    if (!people.ok || people.rows.empty() || !people.rows[0][0])
    {
        problem = "Cannot read the NPCs from the live tables: " + people.error;
        return false;
    }
    auto files = worldFiles_;
    files["world.ratw"] += *people.rows[0][0] + "\n";
    if (streamedBuild_)
        into.setCellSource(cellSource());
    const auto loaded = into.loadWorldFiles(files, "live world");
    problem = loaded.message;
    return loaded.ok;
}

void Game::readNotifications()
{
    for (const auto& [channel, payload] : worldDb_.notifications())
    {
        if (channel == "ratw_dm")
        {
            dmNotified_ = true;
            continue;
        }
        if (channel == "ratw_maintenance")
        {
            maintenanceCheck_ = true;                // (The table says what is so; the payload only says to look.)
            continue;
        }
        Value v;
        std::string error;
        if (channel != "ratw_release" || !json::parse(payload, v, error) || !v.isObject())
            continue;
        // A live world's release (an import, a rollback: its build is the release's), or a dev world's new build
        // (tools/world_build.py: no release), for a dev world served as the live server (doc 66, "DEV as the live server").
        const auto build = std::int64_t(v.number("build"));
        if (build > loadedBuild_ && build > pendingBuild_)
        {
            pendingBuild_ = build;
            pendingRelease_ = std::int64_t(v.number("release"));
            releaseAnnounced_ = false;
            note("info", "RATW_RELEASE_PUBLISHED release=" + std::to_string(pendingRelease_) + " build=" + std::to_string(build));
        }
    }
}

int Game::maintenanceState(std::string& why)
{
    const auto state = worldDb_.exec("SELECT state, note FROM admin.server_state LIMIT 1");
    if (!state.ok || state.rows.empty() || !state.rows[0][0])
        return -1;                                  // (Unreadable, or a world without migration 0054: taken as open.)
    why = state.rows[0][1] ? *state.rows[0][1] : "";
    return *state.rows[0][0] == "maintenance" ? 1 : *state.rows[0][0] == "host_only" ? 2 : 0;
}

void Game::beginMaintenance(const std::string& why)
{
    if (closingForMaintenance() || exit_ >= 0)
        return;
    maintenanceLeft_ = maintenanceReminded_ = MaintenanceGrace;
    note("info", "RATW_MAINTENANCE the world is closing for maintenance" + (why.empty() ? std::string() : ": " + why) + "; " +
                     std::to_string(clients_.size()) + " connected, " + std::to_string(int(MaintenanceGrace)) + " s to leave.");
    for (auto* c : clients_)
        system(c, "The world is closing for maintenance in " + std::to_string(int(MaintenanceGrace)) + " seconds" +
                      (why.empty() ? std::string() : " (" + why + ")") +
                      ". Everything is saved as it stands; come back when it opens again.");
}

void Game::endMaintenance()
{
    if (!closingForMaintenance())
        return;
    maintenanceLeft_ = -1;
    note("info", "RATW_MAINTENANCE called off: the world stays open.");
    for (auto* c : clients_)
        system(c, "The maintenance was called off: the world stays open.");
}

void Game::watchMaintenance(double real)
{
    if (exit_ >= 0)
        return;
    if (!options_.database.empty() && !options_.scratch)
    {
        if ((maintenanceAccumulator_ += real) >= 60)
        {
            maintenanceAccumulator_ = 0;            // (A notification missed is caught within the minute.)
            maintenanceCheck_ = true;
        }
        if (maintenanceCheck_)
        {
            maintenanceCheck_ = false;
            std::string why;
            const int state = maintenanceState(why);
            if (state == 1)
                beginMaintenance(why);
            else if (state == 0 || state == 2)
            {
                endMaintenance();                   // (Not if it couldn't be read: a closing goes on.)
                if (hostOnly_ != (state == 2))
                {
                    hostOnly_ = state == 2;         // (Nobody is sent out: whoever is in stays; only new tickets are held.)
                    note("info", hostOnly_ ? "RATW_HOST_ONLY the world is open only to its host"
                                           : "RATW_HOST_ONLY the world is open to everyone again");
                }
            }
        }
    }
    if (!closingForMaintenance())
        return;
    maintenanceLeft_ -= real;
    if (clients_.empty() || maintenanceLeft_ <= 0)
    {
        for (auto* c : clients_)
            system(c, "The world is closing for maintenance now.");
        save();
        note("info", "RATW_MAINTENANCE saved; exiting (status " + std::to_string(MaintenanceExit) + ") until the world is opened again.");
        maintenanceLeft_ = -1;
        exit_ = MaintenanceExit;
    }
    else if (maintenanceLeft_ <= 10 && maintenanceReminded_ > 10)
    {
        maintenanceReminded_ = maintenanceLeft_;
        for (auto* c : clients_)
            system(c, "The world is closing for maintenance in 10 seconds.");
    }
}

void Game::watchReleases(double dt)
{
    if (options_.database.empty() || (releaseAccumulator_ += dt) < 2)
        return;
    releaseAccumulator_ = 0;
    readNotifications();
    if (!pendingBuild_ || closingForMaintenance() || exit_ >= 0)
        return;
    const std::string which = pendingRelease_ ? "release " + std::to_string(pendingRelease_) : "build " + std::to_string(pendingBuild_);
    if (options_.scratch)
    {
        // A scratch server stays on the build it loaded: it is someone's look at something, and writes nothing.
        note("info", "RATW_RELEASE_IGNORED " + which + ": a scratch server stays on build " + std::to_string(loadedBuild_) + ".");
        pendingBuild_ = pendingRelease_ = 0;
        return;
    }
    if (clients_.empty())
    {
        save();
        note("info", "RATW_RELEASE_RESTART " + (pendingRelease_ ? "release=" + std::to_string(pendingRelease_) : "build=" + std::to_string(pendingBuild_)) +
                         "; saved, exiting so the new world loads.");
        pendingBuild_ = pendingRelease_ = 0;
        exit_ = 75;
    }
    else if (!releaseAnnounced_)
    {
        releaseAnnounced_ = true;
        for (auto* c : clients_)
            system(c, "A new version of the world (" + which + (pendingRelease_ ? ") has been published." : ") has been made.") +
                          " It takes effect after a short restart once everyone has left.");
    }
}

// The story runner's "needs you" alerts in the Dev Console (doc 85, 5.6 and Phase 3): read every 15 s from what the
// database lets the game know of the stories (dm.story_alerts_for_game, migration 0072), each told once to the Dungeon
// Masters in the world. Never on a scratch server (it applies no orders either), nor without the migration.
void Game::watchStoryAlerts(double dt)
{
    if (options_.scratch || options_.database.empty() || liveWorldId_.empty() || storyAlertsReadable_ == 0)
        return;
    if ((storyAlertAccumulator_ += dt) < 15)
        return;
    storyAlertAccumulator_ = 0;
    if (storyAlertsReadable_ < 0)
    {
        const auto has = worldDb_.exec("SELECT to_regprocedure('dm.story_alerts_for_game(text)') IS NOT NULL");
        if (!has.ok)
            return;
        storyAlertsReadable_ = has.rows.size() && has.rows[0].size() && has.rows[0][0] && *has.rows[0][0] == "t" ? 1 : 0;
        if (!storyAlertsReadable_)
            return;
    }
    const auto got = worldDb_.exec("SELECT dm.story_alerts_for_game($1)::text", {liveWorldId_});
    json::Value reply;
    std::string problem;
    if (got.ok && got.rows.size() && got.rows[0].size() && got.rows[0][0] && json::parse(*got.rows[0][0], reply, problem))
        readStoryAlerts(reply);
}

void Game::tellStoryAlert(Connection* c, const std::string& text)
{
    auto notice = json::Value::object();
    notice.add("type", "devNotice");
    notice.add("from", "Campaigns");
    notice.add("text", text);
    send(c, notice);
}

int Game::readStoryAlerts(const json::Value& reply)
{
    if (!reply.isObject())
        return 0;
    std::map<std::string, std::string> now;
    // The runner down while stories should be running: worked out here, from how long since it last beat.
    const double running = reply.number("running");
    const auto* age = reply.find("beatAge");
    const double limit = reply.number("runnerSeconds", 30);
    if (running > 0 && (!age || age->isNull() || age->asNumber(0) > limit))
    {
        const int stories = int(running);
        now["runner"] = std::string(age && !age->isNull() ? "The story runner has not beaten for " + std::to_string(int(age->asNumber(0))) + " s"
                                                           : "The story runner has never run on this world") +
                        ": " + std::to_string(stories) + (stories == 1 ? " story is" : " stories are") +
                        " not moving. Start it (python3 tools/story_runner.py --world ...), then see Campaigns.";
    }
    if (now.count("runner"))
    {
        // (While it is down its last alerts still stand: they are not read again, nor told again when it is back.)
        for (const auto& [key, text] : storyAlerts_)
            if (key != "runner")
                now[key] = text;
    }
    else
        // (Its own alerts are trusted only while it is beating: the database drops them after five minutes anyway.)
        for (const auto& a : reply.array("alerts"))
            if (a.isObject() && !a.string("key").empty() && !a.string("text").empty())
                now[a.string("key").substr(0, 200)] = a.string("text").substr(0, 400);
    // An alert that went and comes back within five readings (a story waiting a moment on the game) is not told again.
    std::set<std::string> known;
    for (const auto& [key, text] : storyAlerts_)
        known.insert(key);
    for (const auto& [key, misses] : storyAlertsGone_)
        known.insert(key);
    for (const auto& [key, text] : storyAlerts_)
        if (!now.count(key))
            storyAlertsGone_[key] = 0;
    for (auto it = storyAlertsGone_.begin(); it != storyAlertsGone_.end();)
        if (now.count(it->first) || ++it->second > 5)
            it = storyAlertsGone_.erase(it);
        else
            ++it;
    int told = 0;
    for (const auto& [key, text] : now)
    {
        if (known.count(key))
            continue;
        ++told;
        note("info", "RATW_STORY_ALERT " + key + ": " + text);
        for (auto* c : clients_)
            if (const auto* e = c->entityId.empty() ? nullptr : world_.entity(c->entityId); e && e->dungeonMaster && devConsoleAllowed())
                tellStoryAlert(c, text);
    }
    storyAlerts_ = std::move(now);
    return told;
}

void Game::applyDmActions(double dt)
{
    if (options_.scratch)
        return;                                     // The DM's actions are for the real server.
    if (options_.database.empty())
        return;
    releaseDmStatuses();                            // (Rows applied whose records have committed since: told now.)
    // (Every DmPollSeconds once notified, so a story's orders are answered within a quarter of a second, not a second:
    // doc 85, Phase 7. The minute's expiry counts real seconds.)
    if ((dmAccumulator_ += dt) < DmPollSeconds)
        return;
    const double polled = dmAccumulator_;
    dmAccumulator_ = 0;
    readNotifications();
    const bool minute = (dmExpiryAccumulator_ += polled) >= 60;
    if (!dmNotified_ && !minute)
        return;
    dmNotified_ = false;
    if (minute)
    {
        dmExpiryAccumulator_ = 0;
        // First, once after a start: a row the journal's record holds (dmActs) was applied before a crash, so it is answered
        // from there, queued or caught by the expiry meanwhile, before any expiry (Phase 9's second repair: a restart more
        // than ten minutes after the act was asked marked a paid grant "expired", and a DM who saw that paid it twice).
        if (!dmActsAnswered_)
        {
            dmActsAnswered_ = true;
            if (dmActs_.size())
            {
                const auto answered = worldDb_.exec(
                    "UPDATE dm.actions a SET status = CASE WHEN (j.value->>'ok')::boolean THEN 'applied' ELSE 'refused' END, "
                    "result = j.value->>'text', done_at = now() FROM jsonb_each($1::jsonb) AS j "
                    "WHERE a.id::text = j.key AND a.kind = j.value->>'kind' AND a.target_id = j.value->>'target' "
                    "AND NOT coalesce((j.value->>'batch')::boolean, false) "
                    "AND a.status IN ('queued', 'expired') RETURNING a.kind, a.target_id, a.result",
                    {json::dump(dmActs_)});
                for (const auto& row : answered.rows)
                    if (row.size() > 2 && row[0] && row[1] && row[2])
                        note("info", "RATW_DM_ACTION " + *row[0] + " " + *row[1] + ": already applied before the restart: " + *row[2]);
                // (A story's batch taken part-way before the restart is taken again, its items done answered from its
                // receipt and the rest applied: doc 85, Phase 7. One the old server let expire meanwhile comes back.)
                worldDb_.exec("UPDATE dm.actions a SET status = 'queued', result = NULL, done_at = NULL FROM jsonb_each($1::jsonb) AS j "
                              "WHERE a.id::text = j.key AND a.kind = 'story.effects' AND coalesce((j.value->>'batch')::boolean, false) "
                              "AND a.status = 'expired'",
                              {json::dump(dmActs_)});
            }
        }
        // (Never a row applied whose record is still being written: it is answered once the record is committed.)
        std::string waiting = "{";
        for (const auto& w : dmStatusWaiting_)
            waiting += (waiting.size() > 1 ? "," : "") + w.id;
        for (const auto& [id, act] : dmActs_.fields())   // (A batch part-way through is never let expire: doc 85, Phase 7.)
            if (act.isObject() && act.boolean("batch") && std::all_of(id.begin(), id.end(), [](char ch) { return ch >= '0' && ch <= '9'; }))
                waiting += (waiting.size() > 1 ? "," : "") + id;
        worldDb_.exec("UPDATE dm.actions SET status = 'expired', result = 'Not applied within ten minutes.', done_at = now() "
                      "WHERE status = 'queued' AND requested_at < now() - interval '10 minutes' AND NOT (id::text = ANY($1::text[]))",
                      {waiting + "}"});
    }
    const auto queued = worldDb_.exec("SELECT id, kind, target_id, requested_by, payload::text FROM dm.actions WHERE status = 'queued' ORDER BY id LIMIT 50");
    bool changed = false;
    std::optional<Result> synced;                   // (economy.sync's outcome, once this poll.)
    std::uint64_t syncedSeq = 0;                    // (Its record's seq, if it journalled one: the others wait for it too.)
    bool syncNow = false;
    for (const auto& row : queued.rows)
        if (row.size() > 4 && row[1] && *row[1] == "economy.sync" && row[4])
        {
            json::Value p;
            std::string problem;
            syncNow |= json::parse(*row[4], p, problem) && p.boolean("now", false);
        }
    for (const auto& row : queued.rows)
    {
        if (!row[0] || !row[1] || !row[2])
            continue;
        const std::string kind = *row[1], target = *row[2];
        // (Applied, its record not yet committed: answered when it is. Applied before a crash that left the row queued:
        // the journal's record holds it, so it is answered from there, never applied again.)
        if (std::any_of(dmStatusWaiting_.begin(), dmStatusWaiting_.end(), [&](const DmStatus& w) { return w.id == *row[0]; }))
            continue;
        if (kind == "story.effects")
        {
            // Doc 85, Phase 7: a story's batch, each item answered (applyStoryEffects), the items done before a crash from
            // the batch's receipt. "Applied" (the batch was taken; each item's own outcome in the result) once what it
            // journalled is committed.
            std::uint64_t batchSeq = 0;
            const auto outcome = applyStoryEffects(row, batchSeq);
            const bool taken = outcome.message.rfind("[", 0) == 0;
            changed |= outcome.ok;
            auto* writer = store_ ? store_->journal() : nullptr;
            if (writer && batchSeq && writer->committed() < batchSeq)
                dmStatusWaiting_.push_back({*row[0], taken ? "applied" : "refused", outcome.message, batchSeq});
            else
                worldDb_.exec("UPDATE dm.actions SET status = $2, result = $3, done_at = now() WHERE id = $1 AND status = 'queued'",
                              {*row[0], std::string(taken ? "applied" : "refused"), outcome.message});
            logEvent("operator", row[3] ? *row[3] : "", target, kind + (taken ? ": applied" : ": refused"));
            continue;
        }
        // (The same kind and target too: a database whose dm.actions numbering began again never matches an old act.)
        if (const auto* done = dmActs_.find(*row[0]); done && done->isObject() && done->string("kind") == kind && done->string("target") == target)
        {
            worldDb_.exec("UPDATE dm.actions SET status = $2, result = $3, done_at = now() WHERE id = $1 AND status = 'queued'",
                          {*row[0], std::string(done->boolean("ok") ? "applied" : "refused"), done->string("text")});
            note("info", "RATW_DM_ACTION " + kind + " " + target + ": already applied before the restart: " + done->string("text"));
            continue;
        }
        const auto seqBefore = journalSeq_;
        Result outcome{false, "Unknown action.", {}};
        // Any other kind that journals what it does (a deed, a Gift, a town project, an NPC's band: Phase 9's last repair)
        // carries its dm.actions id in its record too, so a crash after the record commits answers the row from it, never
        // applying the act again. Its outcome isn't known until it is applied: the record holds a plain receipt, and the
        // checkpoint the outcome itself. (The economy's acts keep their own, with their outcome: applyEconomyCommand.)
        const bool receipted = !economyCommand(kind);
        if (receipted)
        {
            auto act = json::Value::object();
            act.add("ok", true);
            act.add("text", "Applied (the server stopped before it could say what it did).");
            act.add("kind", kind);
            act.add("target", target);
            dmActs_.set(*row[0], std::move(act));
            actingFor_ = *row[0];
        }
        if (economyCommand(kind))
        {
            // The staged economy's live acts (doc 79, 12; Phase 9; RatwGameEconomy.cpp), each journalled before anyone is
            // told. Several economy.sync rows in one poll are applied once (with "now" if any asked it), each answered.
            json::Value payload;
            std::string problem;
            if (row.size() > 4 && row[4])
                json::parse(*row[4], payload, problem);
            if (kind == "economy.sync" && synced)
                outcome = *synced;
            else
            {
                if (kind == "economy.sync" && syncNow && !payload.boolean("now", false))
                    payload.set("now", true);
                outcome = applyEconomyCommand(kind, target, payload.isObject() ? payload : json::Value::object(), *row[0]);
                if (kind == "economy.sync")
                {
                    synced = outcome;
                    syncedSeq = journalSeq_ != seqBefore ? journalSeq_ : 0;
                }
            }
        }
        else
            outcome = applyDmAct(row);
        if (receipted)
        {
            // (Nothing journalled: no receipt, the act is applied again if the row is still queued after a crash. Else
            // the receipt with its outcome, for the checkpoint; the oldest dropped past DmActsKept.)
            actingFor_.clear();
            dmActs_.erase(*row[0]);
            if (journalSeq_ != seqBefore)
            {
                auto act = json::Value::object();
                act.add("ok", outcome.ok);
                act.add("text", outcome.message);
                act.add("kind", kind);
                act.add("target", target);
                keepDmAct(*row[0], std::move(act));
            }
        }
        changed |= outcome.ok;
        // "Applied" only once what the act journalled is committed (a crash before then loses the act: the DM must not
        // have been told it happened). With nothing journalled, or written already, at once.
        // (A second economy.sync of the poll, answered with the first's outcome, waits for the first's record: Phase 9's
        // second repair.)
        auto* writer = store_ ? store_->journal() : nullptr;
        const std::uint64_t seq = journalSeq_ != seqBefore ? journalSeq_ : kind == "economy.sync" ? syncedSeq : 0;
        if (writer && seq && writer->committed() < seq)
            dmStatusWaiting_.push_back({*row[0], outcome.ok ? "applied" : "refused", outcome.message, seq});
        else
            worldDb_.exec("UPDATE dm.actions SET status = $2, result = $3, done_at = now() WHERE id = $1 AND status = 'queued'",
                          {*row[0], std::string(outcome.ok ? "applied" : "refused"), outcome.message});
        note("info", "RATW_DM_ACTION " + kind + " " + target + " by " + (row[3] ? *row[3] : "") + ": " + outcome.message);
        logEvent("operator", row[3] ? *row[3] : "", target, kind + (outcome.ok ? ": applied" : ": refused"));
    }
    if (changed)
    {
        ++revision_;
        saveSoon();
    }
}

Result Game::applyDmAct(std::vector<PgValue> row)
{
    // One of dm.actions' acts but the economy's (applyEconomyCommand): the row as applyDmActions reads it, {id, kind,
    // target_id, requested_by, payload}. First the community world's guards (doc 78, 8: dmActRefused), then the act.
    row.resize(5);
    const std::string kind = row[1] ? *row[1] : std::string(), target = row[2] ? *row[2] : std::string();
    if (const auto refused = dmActRefused(kind, target, row[4] ? *row[4] : std::string()); !refused.empty())
        return {false, refused, target};
    Result outcome{false, "Unknown action.", {}};
    if (kind == "layers.sync" || kind == "factions.sync" || kind == "npc.sync")
    {
        World candidate;
        std::string problem;
        const bool loaded = loadWithLivePeople(candidate, problem);
        if (kind == "layers.sync")
        {
            if (loaded) world_.adoptLayers(candidate);
            outcome = loaded ? Result{true, "Routes and areas are updated.", {}}
                             : Result{false, "The routes and areas could not be applied: " + problem, {}};
        }
        else if (kind == "factions.sync")
        {
            if (loaded) world_.adoptFactions(candidate);
            outcome = loaded ? Result{true, "Factions and territory are updated.", {}}
                             : Result{false, "The factions could not be applied: " + problem, {}};
        }
        else
        {
            const auto* was = world_.society().spec(target);
            const int bandBefore = was ? was->band : -1;
            outcome = loaded ? world_.adoptResident(candidate, target) : Result{false, "The NPC could not be placed: " + problem, {}};
            // (Its authored band, the Band picker's, in force at once for its household: doc 79, 14; Phase 9.)
            if (const auto* now = world_.society().spec(target); outcome.ok && now && now->band != bandBefore)
            {
                world_.society().bandsChanged();
                record(Economy);
                world_.society().setReport(world_.prosperityReport());
            }
        }
    }
    else if (kind == "voice.sync")
    {
        // Talk (doc 62, phase 6): residents' voices, the dialects and the figures read again, after an edit; and
        // families (taken in by the society at the next day's turn). Doc 84 Phase 9: one resident's alone (their voice
        // row, own words and lines, and mantle) when the target is a resident; anything else (a dialect, a figure, a
        // batch of mantles, nothing) reads every voice again.
        const auto* one = world_.entity(target);
        if (one && one->npc)
            outcome = loadVoice(target);
        else
        {
            loadVoices();
            outcome = {true, "Voices, dialects, mantles, families and figures are read again.", target};
        }
        World candidate;
        std::string problem;
        if (loadWithLivePeople(candidate, problem))
            world_.society().setKin(candidate.society().kin());
    }
    else if (kind == "mantle.sync")
    {
        // Doc 84 §17.2: one mantle's rows read again and swapped whole; a revision that fails leaves the one loaded.
        outcome = loadMantle(target);
    }
    else if (kind == "mantle.assign" || kind == "mantle.release")
    {
        // Doc 84 §17.7, §17.10 (Phase 10): a mantle bound to a resident by the DM (bound_how 'dm'), or released.
        json::Value payload;
        std::string problem, npc = target, mantle;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        mantle = payload.string("mantle", "");
        if (const auto space = npc.find(' '); space != std::string::npos)
            mantle = npc.substr(space + 1), npc = npc.substr(0, space);
        // (Doc 86, C15: what they wore before a story's binding, given back when the story ends or lays it down.)
        std::string before, how, bound;
        if (const auto* b = world_.society().mantleOf(npc); b && !b->mantle.empty() && b->releasedDay < 0)
            before = b->mantle, how = b->how;
        if (kind == "mantle.release" && payload.isObject() && storyBoundMantle(payload, npc, before, how, bound))
            outcome = handOnStoryMantle(payload.string("run"), npc, before, how, bound)
                          ? Result{true, "Another story's binding stands; what was worn before is now its to give back.", npc}
                          : putBackMantle(npc, before, how, bound);
        else
            outcome = kind == "mantle.assign" ? assignMantle(npc, mantle) : releaseMantle(npc);
        if (outcome.ok && kind == "mantle.assign" && payload.isObject() && payload.has("run") && before != mantle)
            noteStoryMantle(payload, npc, before, how, mantle);   // (Doc 85, Phase 9: put back when the story ends.)
    }
    else if (kind == "deed.award" || kind == "deed.revoke")
    {
        // Fame (doc 56): a deed awarded (target the doer; payload {kind, weight, cell, beneficiary, detail}), or one
        // revoked (target the deed's id).
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        if (kind == "deed.revoke" && payload.isObject() && payload.has("detail"))
        {
            // (Doc 85, Phase 9: a story names the wolf and the deed's words; the newest such deed by a DM or a story.)
            const auto id = storyDeed(target, payload.string("detail"));
            outcome = !id.empty() && revokeDeed(id) ? Result{true, "Revoked the deed " + id + ".", target}
                                                    : Result{false, "That wolf has no such deed standing.", target};
        }
        else if (kind == "deed.revoke")
            outcome = revokeDeed(target) ? Result{true, "Revoked.", target} : Result{false, "No such deed.", target};
        else if (const auto* doer = world_.entity(target); !doer || doer->npc)
            outcome = {false, "Award deeds to player characters.", target};
        else
        {
            const auto weight = fame::weightOf(payload.string("weight", "great"));
            const auto id = recordDeed(payload.string("kind", "award"), {target}, payload.string("beneficiary"),
                                       payload.string("cell", doer->cellId), "dm", fillStoryNames(payload.string("detail"), 160), weight);
            outcome = id.empty() ? Result{false, "No such kind of deed.", target} : Result{true, "Awarded " + id + ".", target};
        }
        saveSoon();
    }
    else if (kind == "storyteller.decide" || kind == "storyteller.revoke" || kind == "tale.pause" || kind == "tale.resume" ||
             kind == "tale.stop" || kind == "milestone.credit" || kind == "visitors.sync")
    {
        // Storytellers (doc 58, 11): an application decided (target the account; payload {approve, reason}) or the
        // standing revoked; a tale paused, resumed or stopped (target its id); a milestone credited (payload as
        // creditMilestone); the visitors' list read again.
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        const auto by = row[3] ? *row[3] : std::string("dm");
        if (kind == "storyteller.decide" || kind == "storyteller.revoke")
        {
            const auto s = storytellers_.find(target);
            if (kind == "storyteller.decide" && (s == storytellers_.end() || s->second.state != "applied"))
                outcome = {false, "No application from that account.", target};
            else if (kind == "storyteller.revoke" && (s == storytellers_.end() || s->second.state != "approved"))
                outcome = {false, "That account isn't a storyteller.", target};
            else
            {
                if (kind == "storyteller.decide")
                    decideStoryteller(target, payload.boolean("approve"), by, payload.string("reason"));
                else
                    revokeStoryteller(target, by, payload.string("reason"));
                outcome = {true, kind == "storyteller.revoke" ? "Revoked." : payload.boolean("approve") ? "Approved." : "Refused.", target};
            }
        }
        else if (kind == "milestone.credit")
            outcome = creditMilestone(payload);
        else if (kind == "visitors.sync")
        {
            loadStoryVisitors();
            outcome = {true, std::to_string(storyVisitorDefs_.size()) + " story visitors.", target};
        }
        else if (auto* tale = storylines_.find(target); !tale || tale->kind != "tale")
            outcome = {false, "No such tale.", target};
        else
        {
            if (kind == "tale.stop")
                endTale(*tale, "abandoned");
            else
                tale->state = kind == "tale.pause" ? "paused" : "running";
            storylines_.touch();
            for (const auto& [who, p] : tale->participants)
                if (auto* c = clientOf(who); c && p.active())
                    storylineToast(c, "\"" + tale->title + "\" is " + (kind == "tale.pause" ? "paused" : kind == "tale.stop" ? "stopped" : "running again") +
                                          " by the Dungeon Masters.");
            outcome = {true, "Done.", target};
        }
        saveSoon();
    }
    else if (kind == "story.scene")
    {
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4] && json::parse(*row[4], payload, problem))
            outcome = startCinematic(target, payload);
        else outcome = {false, "Invalid cinematic direction.", target};
    }
    else if (kind == "npc.walk" || kind == "npc.pose" || kind == "npc.speak")
    {
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4] && json::parse(*row[4], payload, problem))
            outcome = directSceneResident(kind, target, payload);
        else
            outcome = {false, "Invalid scene direction.", target};
    }
    else if (kind == "story.voice")
    {
        json::Value payload;
        std::string problem;
        auto* story = storylines_.find(target);
        if (row[4]) json::parse(*row[4], payload, problem);
        const auto npc = payload.string("npc"), text = payload.string("text");
        if (!story || story->source != "storykeeper" || !story->live() || !story->admitted.count(npc) ||
            payload.number("visit") != std::strtod(story->sourceRef.c_str(), nullptr) || text.empty() ||
            json::utf8Prefix(text, 200) != text || text.find_first_of("\r\n") != std::string::npos)
            outcome = {false, "That voice is not available in this phase.", target};
        else
        {
            auto line = std::find_if(story->cast.begin(), story->cast.end(), [&](const auto& part) { return part.name == npc; });
            if (line == story->cast.end()) story->cast.push_back({npc, text});
            else line->looks = text;
            storylines_.touch();
            record(StoryBook);
            outcome = {true, "The resident has the line for this phase.", target};
        }
    }
    else if (kind == "story.practice")
    {
        json::Value payload;
        std::string problem;
        const auto* player = world_.entity(target);
        if (!player || player->npc || !row[4] || !json::parse(*row[4], payload, problem))
            outcome = {false, "Practice needs a player present in the world.", target};
        else
        {
            const auto source = "apprentice." + payload.string("skill");
            if (!practice::source(source))
                outcome = {false, "Unknown apprenticeship skill.", target};
            else
            {
                world_.practise(target, source);
                record(Character, target);
                outcome = {true, "A lesson recorded under normal practice rules.", target};
            }
        }
    }
    else if (kind == "story.stop" || kind == "story.finish")
    {
        auto* story = storylines_.find(target);
        if (story && story->source == "storykeeper")
        {
            const bool finished = kind == "story.finish";
            if (finished && !story->steps.empty() && !story->steps.back().objectives.empty())
                story->steps.back().objectives.front().doneAt = now();
            if (story->live()) releaseSceneResidents(*story);
            endStoryWorld(*story);                  // (Doc 85, Phase 9: its locks, holds, strangers, notices, weather undone.)
            story->sceneOrders.clear();
            story->cinematics.clear();
            storylines_.end(target, finished ? "done" : "abandoned", now());
            storiesWatchingRegions_.erase(target);
            if (storiesWatchingRegions_.empty()) lastStoryTile_.clear();
            record(StoryBook);
            outcome = {true, finished ? "World story completed." : "World story stopped.", target};
        }
        else
            outcome = {false, "No such world story.", target};
    }
    else if (kind == "story.missions")
    {
        json::Value payload;
        std::string problem;
        auto* story = storylines_.find(target);
        if (!row[4] || !json::parse(*row[4], payload, problem) || !story || story->source != "storykeeper" ||
            !story->live() || story->steps.empty() || payload.number("visit") != std::strtod(story->sourceRef.c_str(), nullptr) ||
            !payload["missions"].isArray() || payload.array("missions").size() > 16)
            outcome = {false, "Mission update does not belong to the current phase.", target};
        else
        {
            story->steps.back().missions = payload["missions"];
            storylines_.touch();
            record(StoryBook);
            outcome = {true, "Mission progress recorded.", target};
        }
    }
    else if (kind == "story.cohort" || kind == "story.quests")
    {
        // Doc 85, Phase 6: a living audience (wolves taken into a world story, or out), and its quests: each wolf's journal
        // entries, the quests its residents offer and the story choices laid over their windows. The runner keeps the
        // ledger; the game shows it, and checks a choice again when it is picked.
        json::Value payload;
        std::string problem;
        auto* story = storylines_.find(target);
        if (!row[4] || !json::parse(*row[4], payload, problem) || !payload.isObject() || !story || story->source != "storykeeper" ||
            !story->live())
            outcome = {false, "That world story is not running.", target};
        else
            outcome = kind == "story.cohort" ? applyStoryCohort(*story, payload) : applyStoryQuests(*story, payload);
    }
    else if (kind == "story.phase")
    {
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4] && json::parse(*row[4], payload, problem))
            outcome = applyWorldStoryPhase(target, payload);
        else
            outcome = {false, "Invalid world story phase.", target};
    }
    else if (kind == "storyline.give" || kind == "storyline.tick")
    {
        // Storylines (doc 58): one given to a character (payload {template, cast}), or an objective ticked by hand
        // (target the storyline; payload {step, objective}).
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        if (kind == "storyline.give")
            outcome = giveStoryline(target, payload.string("template"), payload.object("cast"), "dm", "");
        else
        {
            // (Doc 85, Phase 9: a story names the wolf, the template, and the step and objective counted from 1.)
            const bool byTemplate = payload.isObject() && payload.has("template");
            const auto id = byTemplate ? storyStoryline(target, payload.string("template")) : target;
            const auto step = std::size_t(std::max(0., payload.number("step") - (byTemplate ? 1 : 0)));
            const auto objective = std::size_t(std::max(0., payload.number("objective") - (byTemplate ? 1 : 0)));
            const auto ticked = id.empty() ? std::vector<storylines::Progress>{} : storylines_.tick(id, step, objective, "dm", now(), true);
            storylineProgress(ticked);
            outcome = ticked.empty() ? Result{false, "Nothing to tick there.", target} : Result{true, "Ticked.", target};
        }
        saveSoon();
    }
    else if (kind == "npc.spare" || kind == "npc.unspare" || (kind == "npc.protect" && storyHoldLasts(row)))
    {
        // Doc 86, C11: a story's hold on a resident (spared from old age; protected while the story or its campaign runs).
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        outcome = applyStoryHold(kind, target, payload.isObject() ? payload : json::Value::object());
    }
    else if (kind == "story.campaign_end")
    {
        // Doc 86, C11: the runner says a campaign has ended; its holds are let go (target: the campaign's id).
        if (target.empty() || target.size() > 80)
            outcome = {false, "Name the campaign.", target};
        else
        {
            dropStoryHolds("campaign:" + target);
            outcome = {true, "The campaign's holds are let go.", target};
        }
    }
    else if (kind == "story.closure")
    {
        // Doc 86, J3: a story's closure quest done by a wolf counts as a finished Story (RatwGameSocial.cpp).
        json::Value payload;
        std::string problem;
        outcome = row.size() > 4 && row[4] && json::parse(*row[4], payload, problem) && payload.isObject()
                      ? storyClosure(target, payload)
                      : Result{false, "Invalid story order.", target};
    }
    else if (kind == "npc.howl")
        outcome = residentHowl(target);   // (Doc 86, J5: a resident a story asks to howl, RatwGameHowl.cpp.)
    else if (kind == "npc.post")
    {
        // Doc 86, C14: a post given to a resident by a story in one step, whoever held it (lasting; payload {post}).
        json::Value payload;
        std::string problem;
        const auto post = row.size() > 4 && row[4] && json::parse(*row[4], payload, problem) && payload.isObject()
                              ? payload.string("post") : std::string();
        if (!world_.society().resident(target))
            outcome = {false, "No such resident.", target};
        else if (post.empty())
            outcome = {false, "Name the post.", target};
        else
        {
            outcome = world_.postResident(post, target);
            if (outcome.ok)
            {
                record(Careers | Economy);              // (The posts are journalled with the careers: a crash keeps the change.)
                saveSoon();
            }
        }
    }
    else if (kind == "story.house_purses")
    {
        // Doc 86, M3: the world switch for House purses (target on or off); the owner's (the runner checks who sends it).
        if (target != "on" && target != "off")
            outcome = {false, "House purses are on or off.", target};
        else
        {
            storyHousePurses_ = target == "on";     // (Off and on again the same game day takes no second share.)
            if (storyHousePurses_)
                tendHousePurses();
            record(Economy);
            saveSoon();
            outcome = {true, storyHousePurses_ ? "House purses are on: each House's businesses put a share of their tills in its purse daily."
                                               : "House purses are off: no money moves to them, and a story's house: purse pays nothing.",
                       target};
        }
    }
    else if (kind == "npc.queue")
    {
        // Doc 86, J7: an unplaced resident first in line for the next post that falls vacant in a town (payload {town});
        // lasting, kept with the careers.
        json::Value payload;
        std::string problem;
        const auto town = row.size() > 4 && row[4] && json::parse(*row[4], payload, problem) && payload.isObject()
                              ? payload.string("town") : std::string();
        outcome = world_.queueResident(target, town);
        if (outcome.ok)
        {
            record(Careers);
            saveSoon();
        }
    }
    else if (kind == "npc.unsentence")
    {
        // Doc 86, L4: the console's "Release now" for a resident a story sentenced ("sentence served", item "released").
        outcome = endSentence(target, "released") ? Result{true, "Let go: they walk home.", target}
                                                  : Result{false, "That resident is serving no sentence.", target};
    }
    else if (kind == "story.watch")
    {
        // Doc 86, J6: what a running story asks the game to tell it, sent again when the residents it counts change.
        json::Value payload;
        std::string problem;
        outcome = row.size() > 4 && row[4] && json::parse(*row[4], payload, problem) && payload.isObject()
                      ? applyStoryWatch(target, payload)
                      : Result{false, "Invalid story watch list.", target};
    }
    else if (kind == "title.give" || kind == "title.take" || kind == "npc.greet" || kind == "belief.forget")
    {
        // Doc 86, Phase 3: a wolf named by a title (C4), a resident's words for one wolf (C5), a rumour put to rest (J8).
        json::Value payload;
        std::string problem;
        outcome = row.size() > 4 && row[4] && json::parse(*row[4], payload, problem) && payload.isObject()
                      ? applyStoryThanks(kind, target, payload)
                      : Result{false, "Invalid story order.", target};
    }
    else if (kind == "talk.remember" || kind == "talk.forget" || kind == "belief.plant")
    {
        // Doc 86, C8 and T7: what residents remember of a story, and a rumour it starts (RatwGameStoryWorld.cpp).
        json::Value payload;
        std::string problem;
        outcome = row.size() > 4 && row[4] && json::parse(*row[4], payload, problem) && payload.isObject()
                      ? applyStoryTalk(kind, target, payload)
                      : Result{false, "Invalid story talk.", target};
        storyTopicsChanged();                       // (Doc 86, T6: the realm's story keys, the director's story topic.)
    }
    else if (kind == "npc.protect" || kind == "npc.unprotect")
    {
        // Protected residents (doc 57, 6): marked, or unmarked (even one Atlas or the game's rule protects).
        if (!world_.society().resident(target))
            outcome = {false, "No such resident.", target};
        else
        {
            bool ownHold = false;
            if (kind == "npc.unprotect")
            {
                // (Doc 86, C11: a story's Unprotect lets go of its own holds, and only those: the resident's own
                // protection, a House head's or Atlas's, stays. One with no hold of its own unmarks, as ever.)
                json::Value payload;
                std::string problem;
                if (row.size() > 4 && row[4] && json::parse(*row[4], payload, problem) && payload.isObject() && payload.has("run"))
                    if (auto k = storyHolds_.find("protect"); k != storyHolds_.end())
                        if (auto n = k->second.find(target); n != k->second.end())
                        {
                            ownHold = n->second.erase("run:" + payload.string("run")) > 0;
                            if (payload.has("campaign"))
                                ownHold = n->second.erase("campaign:" + payload.string("campaign")) > 0 || ownHold;
                            if (n->second.empty())
                                k->second.erase(n);
                        }
            }
            if (!ownHold)
            {
                (kind == "npc.protect" ? unprotectedMarks_ : protectedMarks_).erase(target);
                (kind == "npc.protect" ? protectedMarks_ : unprotectedMarks_).insert(target);
            }
            outcome = {true, kind == "npc.protect" ? "Protected." : ownHold ? "The story's protection is let go." : "No longer protected.", target};
            saveSoon();
        }
    }
    else if (kind == "project.post" || kind == "project.cancel" || kind == "project.complete" || kind == "project.remove")
    {
        // Town projects (doc 57, 7): one posted (target the town; payload {kind, cell, x, y, title}), or one cancelled
        // with its gifts returned, completed by hand, or taken down (target its id).
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        outcome = kind == "project.post" ? postProject(payload.string("kind"), target, payload.string("cell"), int(payload.number("x", -1)),
                                                       int(payload.number("y", -1)), payload.string("title"), "dm")
                  : kind == "project.cancel"   ? cancelProject(target, "cancelled by the Dungeon Master")
                  : kind == "project.complete" ? completeProject(target)
                                               : removeProject(target);
        if (kind != "project.post" && payload.isObject() && payload.has("kind"))
        {
            // (Doc 85, Phase 9: a story names the town and the kind: the open project of that kind there.)
            const auto id = storyProject(target, payload.string("kind"));
            outcome = id.empty() ? Result{false, "No such project open in " + target + ".", target}
                      : kind == "project.cancel" ? cancelProject(id, "called off by a story") : completeProject(id);
        }
    }
    else if (kind == "nickname.drop" || kind == "nickname.restore")
    {
        // Doc 56, 4: a nickname out of use, or back in it (target its id).
        auto* n = fame_.nickname(target);
        if (!n)
            outcome = {false, "No such nickname.", target};
        else
        {
            n->dropped = kind == "nickname.drop";
            if (auto* d = fame_.find(n->deed))
                d->noNickname = n->dropped;
            record(Character, n->wolf);
            outcome = {true, n->dropped ? "Dropped." : "Restored.", target};
        }
        saveSoon();
    }
    else if (kind == "estate.hold" || kind == "estate.release")
    {
        // Held for a story (doc 54, 4): the target a cell; payload {"days", "reason"}.
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        if (!world_.cell(target))
            outcome = {false, "No such place.", target};
        else if (kind == "estate.release")
        {
            holds_.erase(target);
            outcome = {true, "No longer held.", target};
        }
        else
            outcome = holdPlace(target, wire::number(payload, "days", 7), payload.string("reason"));
        saveSoon();
    }
    else if (kind == "board.remove")
    {
        // A notice taken down by a Dungeon Master (doc 54, 2): the target its id. Audited, as every DM action is.
        const auto* d = documents_.find(target);
        if (!d || d->kind != "notice")
            outcome = {false, "No such notice.", target};
        else
        {
            world_.recordEvent({"notice removed", d->author, {}, {}, 0, 0, {}, 0, 0, target});
            documents_.erase(target);
            saveSoon();
            outcome = {true, "The notice is taken down.", target};
        }
    }
    else if (kind == "artwork.review")
    {
        // A Dungeon Master's decision on an uploaded portrait: payload {"decision": "approve"|"reject", "reason"}.
        Value payload;
        std::string problem;
        json::parse(row[4] ? *row[4] : "{}", payload, problem);
        outcome = reviewArtwork(target, payload.string("decision"), payload.string("reason"));
    }
    else if (kind == "treaty.decide" || kind == "house.decide")
    {
        // A Dungeon Master's word (Phase 9): the target a treaty's ID, or a Chapter's for a House (with its "faction").
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        const bool approve = payload.isObject() && payload.boolean("approve");
        outcome = kind == "treaty.decide" ? decideTreaty(target, approve, "by a Dungeon Master")
                                          : decideHouse(target, payload.string("faction"), approve, "by a Dungeon Master");
    }
    else if (kind == "estate.set" || kind == "estate.clear")
    {
        // A place to let (doc 32, 5.2), the target its cell. Payload: {"name", "kind": "hall"|"warehouse",
        // "landlord": a resident or "treasury", "faction", "rent" (pennies a week), "level" (2..5)}.
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        const auto* cell = world_.cell(target);
        if (!cell)
            outcome = {false, "No such place.", target};
        else if (kind == "estate.clear")
        {
            estates_.unmark(target);
            saveSoon();
            outcome = {true, "It is no longer to let once its lease (if any) ends.", target};
        }
        else
        {
            const auto rent = std::int64_t(wire::number(payload, "rent", 30));
            const int level = std::clamp(int(wire::number(payload, "level", 2)), 2, 5);
            estates_.define({target, payload.string("name", cell->name), payload.string("kind", "hall"), payload.string("landlord", "treasury"),
                             payload.string("faction", cell->factionClaims.empty() ? std::string() : cell->factionClaims.front()),
                             std::clamp<std::int64_t>(rent, 1, 100000), level, payload.boolean("individuals"),
                             std::clamp<std::int64_t>(std::int64_t(wire::number(payload, "night", 0)), 0, 100000)});   // (Individuals too: doc 54, 4.)
            estates_.markAuthored(target);
            saveSoon();
            outcome = {true, cell->name + " is to let.", target};
        }
    }
    else if (kind == "festival.call")
    {
        // Payload: {"name": "...", "inDays": 0..30}; the target is the community (a town, or a region).
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        const std::string name = payload.isObject() ? payload.string("name") : std::string();
        const int inDays = payload.isObject() ? int(wire::number(payload, "inDays", 0)) : 0;
        outcome = world_.callFestival(target, name, inDays);
        if (outcome.ok)
            for (auto* c : clients_)
                if (const auto* e = world_.entity(c->entityId); e && world_.communityOf(e->cellId) == target)
                    system(c, "Word goes round: " + outcome.message);
    }
    else if (kind == "npc.kill" && row.size() > 4 && row[4] && row[4]->find("\"run\"") != std::string::npos && isProtected(target))
        outcome = {false, "A story never kills a protected resident.", target};   // (Doc 85, Phase 9.)
    else if (kind == "npc.kill" || kind == "npc.revive")
    {
        const auto* npc = world_.entity(target);
        outcome = npc && npc->npc ? world_.setDead(target, kind == "npc.kill") : Result{false, "No such NPC.", {}};
    }
    else if (storyWorldOrder(kind))
    {
        // Doc 85, Phase 9: a world story's new world effects (RatwGameStoryWorld.cpp).
        json::Value payload;
        std::string problem;
        outcome = row[4] && json::parse(*row[4], payload, problem) && payload.isObject() ? applyStoryWorld(kind, target, payload)
                                                                                       : Result{false, "Invalid story effect.", target};
    }
    else if (kind == "story.tell")
    {
        json::Value payload;
        std::string problem;
        outcome = row[4] && json::parse(*row[4], payload, problem) ? applyStoryTell(target, payload)
                                                                  : Result{false, "Invalid story message.", target};
    }
    else if (kind == "item.give" || kind == "standing.adjust")
    {
        json::Value payload;
        std::string problem;
        outcome = row[4] && json::parse(*row[4], payload, problem) ? applyStoryReward(kind, target, payload)
                                                                  : Result{false, "Invalid reward.", target};
    }
    else if (kind.rfind("story.area_", 0) == 0)
    {
        json::Value payload;
        std::string problem;
        outcome = row[4] && json::parse(*row[4], payload, problem)
                      ? applyStoryArea(kind, target, payload)
                      : Result{false, "Invalid story area action.", target};
    }
    else if (kind == "bandits.call")
    {
        // Bandits called up near a character (doc 33): payload {"count": 1..6}.
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        const int count = payload.isObject() ? int(wire::number(payload, "count", 1)) : 1;
        outcome = world_.entity(target) ? world_.callBandits(target, count, payload.isObject() ? payload.string("camp") : std::string())
                                        : Result{false, "They aren't in the world: bandits come only where someone is.", {}};
    }
    else if (kind == "book.storyline")
    {
        // A Dungeon Master ties a Story book to a world storyline (doc 51, Phase 7: the World shelf): payload
        // {"book": id, "storyline": "…"} ("" unties it).
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        outcome = tieBookToStoryline(payload.string("book"), payload.string("storyline"), "dm:" + (row.size() > 3 && row[3] ? *row[3] : std::string("?")));
        outcome.targetId = target;
    }
    else if (kind == "tie.end")
    {
        // A Dungeon Master ends a character's tie (doc 52, Phase 3), as the newcomer or the mentor.
        outcome = endTieOf(target, "dm:" + (row.size() > 3 && row[3] ? *row[3] : std::string("?")));
        outcome.targetId = target;
        if (outcome.ok && communityWorld())
            tellActedOn(target, "The host has ended your tie.");
    }
    else if (kind == "mentor.revoke" || kind == "mentor.restore")
    {
        // A Dungeon Master turns a character's account's mentoring off, or lets it mentor again (doc 52, Phase 2).
        outcome = revokeMentor(accountKey(target), kind == "mentor.revoke", "dm:" + (row.size() > 3 && row[3] ? *row[3] : std::string("?")));
        outcome.targetId = target;
        if (outcome.ok && communityWorld() && !clientOf(target))
            tellActedOn(target, kind == "mentor.revoke" ? "The host turned your mentoring off for now."
                                                         : "The host restored your mentoring: you may opt in again.");
    }
    else if (kind == "report.decide")
    {
        // A Dungeon Master's decision on a report (doc 50, Phase 2): payload {"report": id, "decision": "uphold" |
        // "dismiss", "outcome": "note" | "warning" | "silence", "hours": 1 | 6 | 24 | 72}.
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        outcome = decideReport(payload.string("report"), payload.string("decision"), payload.string("outcome"), int(payload.number("hours", 0)),
                               "dm:" + (row.size() > 3 && row[3] ? *row[3] : std::string("?")));
        outcome.targetId = target;
    }
    else if (kind == "account.unlock")
    {
        // An account's earned Gift tiers, by a Dungeon Master (doc 49, Phase 5), against one of its characters.
        // Payload: {"tier": "gifted" | "quickened", "op": "grant" | "revoke" | "hold" | "release"}.
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        const auto tier = payload.isObject() ? payload.string("tier") : std::string();
        const auto op = payload.isObject() ? payload.string("op") : std::string();
        outcome = unlockTier(accounts_.ownerOf(target), tier, op, "dm:" + (row.size() > 3 && row[3] ? *row[3] : std::string("?")));
        outcome.targetId = target;
    }
    else if (kind == "character.gift")
    {
        // A Gift given or taken away (docs 33, 43), through the Dungeon Master.
        // Payload: {"gift": a playable family | "", "quickened": bool}.
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        const std::string gift = payload.isObject() ? payload.string("gift") : std::string();
        const bool quickened = payload.isObject() && payload.boolean("quickened");
        const std::string family = gifts::name(gift);
        const auto told = [&](const Entity& e) {
            return gift.empty() ? e.name + " no longer has a Gift."
                                : e.name + (quickened ? " is Quickened: " + family + ", enormous." : " has the Gift: " + family + ".");
        };
        if (!gift.empty() && !gifts::playable(gift))
            outcome = {false, "No such Gift for a player.", {}};
        else if (auto* online = world_.entity(target); online && !online->npc)
        {
            outcome = world_.giveGift(target, gift, quickened);
            if (outcome.ok)
            {
                const std::string words = gift.empty() ? "Your Gift has gone quiet." : quickened
                                                            ? "Your Gift wakes, vast and frightening: you are Quickened (" + family + ")."
                                                            : "A Gift wakes in you: " + family + ".";
                tellActedOn(target, communityWorld() ? "The host's doing: " + words : words);
                characters_[target] = *online;
                outcome.message = told(*online);
            }
        }
        else if (auto saved = characters_.find(target); saved != characters_.end())
        {
            auto& e = saved->second;
            e.gift = gift;
            e.quickened = !gift.empty() && quickened;
            e.mana = battle::manaMax(e.wisdom, !gift.empty());
            outcome = {true, told(e) + " (offline)", {}};
            tellActedOn(target, gift.empty() ? "The host has quieted your Gift." : "The host gave you a Gift: " + family + (quickened ? ", Quickened." : "."));
        }
        else
            outcome = {false, "No such character.", {}};
    }
    else if (kind == "character.injury")
    {
        // A Dungeon Master's correction or storyline (doc 38, phase 5): payload {"add": type, "severity": 1..3, "side":
        // "left" | "right" | ""} or {"remove": injury id}; online or offline.
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        const std::string add = payload.isObject() ? payload.string("add") : std::string();
        const std::string remove = payload.isObject() ? payload.string("remove") : std::string();
        const int severity = payload.isObject() ? int(wire::number(payload, "severity", 2)) : 2;
        const std::string side = payload.isObject() ? payload.string("side") : std::string();
        if (auto* online = world_.entity(target); online && !online->npc)
        {
            outcome = !add.empty() ? world_.addInjury(target, add, severity, side, "a Dungeon Master")
                      : !remove.empty() ? world_.removeInjury(target, remove) : Result{false, "Add or remove an injury.", {}};
            if (outcome.ok)
            {
                tellActedOn(target, communityWorld() ? (!add.empty() ? "The host gives you an injury: " + outcome.message + "."
                                                                       : "The host has taken away your " + outcome.message + ".")
                                                     : (!add.empty() ? "You find you have an injury: " + outcome.message + "."
                                                                     : "Your " + outcome.message + " is gone."));
                characters_[target] = *online;
                outcome.message = online->name + (!add.empty() ? ": " + outcome.message + " given." : ": " + outcome.message + " taken away.");
            }
        }
        else if (auto saved = characters_.find(target); saved != characters_.end())
        {
            auto& e = saved->second;
            if (!add.empty())
            {
                auto i = injury::given(add, severity, side, "a Dungeon Master");
                i.id = "injury-dm-" + std::to_string(std::int64_t(world_.calendarDays() * 14400)) + "-" + e.id;
                i.gotDay = world_.calendarDays();
                outcome = injury::give(e.injuries, i) ? Result{true, e.name + ": " + injury::name(i) + " given (offline).", {}}
                                                      : Result{false, i.type.empty() ? "No such injury." : "No room for another injury.", {}};
                if (outcome.ok)
                    tellActedOn(target, "The host gave you an injury: " + injury::name(i) + ".");
            }
            else if (const auto n = injury::takeAway(e.injuries, remove); !n.empty())
            {
                outcome = {true, e.name + ": " + n + " taken away (offline).", {}};
                tellActedOn(target, "The host took away your " + n + ".");
            }
            else
                outcome = {false, "No such injury.", {}};
        }
        else
            outcome = {false, "No such character.", {}};
    }
    else if (kind == "character.kill" || kind == "character.resurrect")
    {
        const bool kill = kind == "character.kill";
        if (auto* online = world_.entity(target); online && !online->npc)
        {
            outcome = world_.setDead(target, kill);
            if (outcome.ok)
            {
                tellActedOn(target, communityWorld() ? (kill ? "The host has ended your life." : "The host has brought you back to life.")
                                                     : (kill ? "You have died." : "You have been brought back to life."));
                characters_[target] = *online;
            }
        }
        else if (auto saved = characters_.find(target); saved != characters_.end())
        {
            auto& e = saved->second;
            if (e.dead == kill)
                outcome = {false, e.name + (kill ? " is already dead." : " is not dead."), {}};
            else
            {
                e.dead = kill;
                e.posture = kill ? "lying" : "standing";
                e.state = e.activity = kill ? "dead" : "";
                outcome = {true, e.name + (kill ? " is dead (offline)." : " lives again (offline)."), {}};
                tellActedOn(target, kill ? "The host ended your life." : "The host brought you back to life.");
            }
        }
        else
            outcome = {false, "No such character.", {}};
    }
    else if (kind == "npc.move" || kind == "character.move")
    {
        // Put someone on a tile from the LIVE map (doc 34): payload {"cell", "x", "y"}. A character not in the world
        // wakes there.
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        const std::string cell = payload.isObject() ? payload.string("cell") : std::string();
        const double x = payload.isObject() ? wire::number(payload, "x", -1) : -1, y = payload.isObject() ? wire::number(payload, "y", -1) : -1;
        const auto* someone = world_.entity(target);
        if (someone && someone->npc != (kind == "npc.move"))
            outcome = {false, kind == "npc.move" ? "That is a player character." : "That is an NPC.", {}};
        else if (someone)
        {
            outcome = world_.teleport(target, cell, x, y);
            if (outcome.ok && !someone->npc)
            {
                tellActedOn(target, communityWorld() ? "The host moved you: you find yourself somewhere else." : "You find yourself somewhere else.");
                characters_[target] = *world_.entity(target);
            }
        }
        else if (auto saved = characters_.find(target); kind == "character.move" && saved != characters_.end())
        {
            const auto* place = world_.ensureLoaded(cell).ok ? world_.cell(cell) : nullptr;
            const auto* tile = place && x >= 0 && y >= 0 ? place->tile(int(x), int(y)) : nullptr;
            if (!tile || tile->solid)
                outcome = {false, "No one can stand there.", {}};
            else
            {
                saved->second.cellId = cell;
                saved->second.position = {std::floor(x) + .5, std::floor(y) + .5};
                outcome = {true, saved->second.name + " will wake in " + place->name + " (offline).", {}};
                tellActedOn(target, "The host moved you to " + place->name + ".");
            }
        }
        else
            outcome = {false, kind == "npc.move" ? "No such NPC in the world." : "No such character.", {}};
    }
    else if (kind == "character.dm")
    {
        // A player marked a Dungeon Master in the game, or no longer: payload {"dungeonMaster": bool}. They have the
        // Dev Console while they are one.
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        const bool on = payload.isObject() && payload.boolean("dungeonMaster");
        const auto told = [&](const Entity& e) {
            return e.name + (on ? " is a Dungeon Master in the game." : " is no longer a Dungeon Master in the game.");
        };
        if (auto* online = world_.entity(target); online && !online->npc)
        {
            online->dungeonMaster = on;
            characters_[target] = *online;
            if (auto* c = clientOf(target))
            {
                system(c, on ? "You are a Dungeon Master: the Dev Console is yours (the ` key)." : "You are no longer a Dungeon Master.");
                if (on && devConsoleAllowed())
                    for (const auto& [key, words] : storyAlerts_)
                        tellStoryAlert(c, words);
            }
            outcome = {true, told(*online), {}};
        }
        else if (auto saved = characters_.find(target); saved != characters_.end())
        {
            saved->second.dungeonMaster = on;
            outcome = {true, told(saved->second) + " (offline)", {}};
        }
        else
            outcome = {false, "No such character.", {}};
    }
    else if (kind == "visitor.add" || kind == "visitor.leave")
    {
        // Temporary folk from the LIVE map (doc 34), the target their new ID. Payload {"name", "description",
        // "like": a resident whose looks (and, with no description, words) they take, "cell", "x", "y", "minutes"}.
        json::Value payload;
        std::string problem;
        if (row.size() > 4 && row[4])
            json::parse(*row[4], payload, problem);
        if (kind == "visitor.leave")
            outcome = world_.sendVisitorAway(target);
        else if (!payload.isObject())
            outcome = {false, "Say who and where.", {}};
        else
        {
            const auto* like = world_.entity(payload.string("like"));
            const auto description = payload.string("description", like ? like->description : std::string());
            outcome = world_.addVisitor(target, payload.string("name"), description, like ? like->appearance : Appearance{},
                                        payload.string("cell"), wire::number(payload, "x", -1), wire::number(payload, "y", -1),
                                        wire::number(payload, "minutes", 0));
            if (outcome.ok && payload.has("run"))
                noteStoryHeld(payload, "visitors", target);   // (Doc 85, Phase 9: sent away when the story ends.)
        }
    }
    return outcome;
}

void Game::keepDmAct(const std::string& id, json::Value act)
{
    while (dmActs_.size() >= DmActsKept)
    {
        // (The oldest by number: dm.actions ids grow; a row is never left queued that long.)
        std::string oldest;
        for (const auto& [key, v] : dmActs_.fields())
            if (oldest.empty() || key.size() < oldest.size() || (key.size() == oldest.size() && key < oldest))
                oldest = key;
        dmActs_.erase(oldest);
    }
    dmActs_.set(id, std::move(act));
}

void Game::releaseDmStatuses()
{
    if (dmStatusWaiting_.empty())
        return;
    auto* writer = store_ ? store_->journal() : nullptr;
    const auto written = writer ? writer->committed() : std::uint64_t(-1);
    for (auto it = dmStatusWaiting_.begin(); it != dmStatusWaiting_.end();)
        if (it->seq <= written)
        {
            // (A row the ten minutes' expiry caught while its record waited: it was applied, and is said so.)
            worldDb_.exec("UPDATE dm.actions SET status = $2, result = $3, done_at = now() WHERE id = $1 AND status IN ('queued', 'expired')",
                          {it->id, it->status, it->result});
            it = dmStatusWaiting_.erase(it);
        }
        else
            ++it;
}

std::int64_t Game::reportFee(const std::string&) const
{
    return 5;
}

std::int64_t Game::titheFee(const std::string&) const
{
    return 20;
}

std::string Game::priceWords(std::int64_t pennies)
{
    return pennies == 1 ? std::string("a penny") : std::to_string(pennies) + "p";
}

void Game::makeResidents(std::size_t most)
{
    tendMantles();                                  // (Doc 84 Phase 10: what the society decided of mantles, written.)
    struct Later
    {
        Game& g;
        ~Later() { g.tendMantles(); }
    } later{*this};
    if (options_.database.empty() || options_.scratch)
    {
        // A world from files makes them itself, like their templates (doc 64, Phase 8). So does a scratch server of a
        // world in the database: it writes no row (its session is read-only: each "farm" placement, arrival and birth
        // was refused there, so no farm of DEV was ever staffed on one, and no Country community had a keeper), and
        // what it makes is its own, gone when it stops.
        if (const int made = world_.makeRequestedResidents(nullptr, most); made > 0)
        {
            note("info", "RATW_RESIDENT " + std::to_string(made) +
                             (options_.database.empty() ? " made from files" : " made for this scratch server only (no row written)"));
            ++revision_;
        }
        return;
    }
    for (const auto& request : world_.takeResidentRequests(most))   // (The rest on the next ticks.)
    {
        if (request.kind == "farm")
        {
            // Placed by the farms' rule (doc 71, Phase C): its row gets its home, and its post (work, label, role, hours)
            // or none (a keeper's family: no work, so the loader places it without work), so a restart has it where the
            // running world put it; then the world places it as a world from files does.
            if (request.home.cell.empty())
                continue;
            const bool post = request.workLabel != "-" && !request.work.cell.empty();
            const auto at = [](double v) { return std::to_string(int(std::floor(v))); };
            const auto placed = worldDb_.exec(
                "UPDATE live.npcs SET home_area = $3, home_x = $4::integer, home_y = $5::integer, evening_area = $3, "
                "evening_x = $4::integer, evening_y = $5::integer, work_area = CASE WHEN $6 = '' THEN NULL ELSE $6 END, "
                "work_x = $7::integer, work_y = $8::integer, work_label = CASE WHEN $9 = '' THEN work_label ELSE $9 END, "
                "role = CASE WHEN $6 = '' THEN 'civilian' ELSE $10 END, paid = ($6 <> ''), "
                "hours_start = CASE WHEN $6 = '' THEN hours_start ELSE $11::real END, "
                "hours_end = CASE WHEN $6 = '' THEN hours_end ELSE $12::real END, route_id = NULL, "
                // (Their words for the post and home: countryWords. A keeper's family's label an idle one.)
                "description = CASE WHEN $13 = '' THEN description ELSE $13 END, "
                "greeting = CASE WHEN $14 = '' THEN greeting ELSE $14 END "
                "WHERE world_id = $1 AND id = $2 AND home_area IS NULL RETURNING id",
                {liveWorldId_, request.templateId, request.home.cell, at(request.home.x), at(request.home.y),
                 post ? request.work.cell : std::string(), post ? at(request.work.x) : std::string("0"),
                 post ? at(request.work.y) : std::string("0"), post ? request.workLabel : request.idleLabel,
                 request.role == "merchant" ? "merchant" : "civilian",
                 std::to_string(request.startHour), std::to_string(request.endHour), request.description, request.greeting});
            if (!placed.ok || placed.rows.size() != 1)
            {
                note("warning", "RATW_RESIDENT " + request.name + " could not be placed at a farm: " +
                                    (placed.ok ? std::string("not unplaced in the database") : placed.error));
                continue;
            }
            const auto arrived = world_.arriveResident(request);
            if (!arrived.ok)
            {
                worldDb_.exec("UPDATE live.npcs SET home_area = NULL, home_x = 0, home_y = 0, evening_area = NULL, evening_x = 0, "
                              "evening_y = 0, work_area = NULL, work_x = 0, work_y = 0 WHERE world_id = $1 AND id = $2",
                              {liveWorldId_, request.templateId});
                note("warning", "RATW_RESIDENT " + request.name + " could not be placed at a farm: " + arrived.message);
                continue;
            }
            note("info", "RATW_RESIDENT farm: " + request.name + " (" + request.templateId + ") " + arrived.message);
            ++revision_;
            saveSoon();
            continue;
        }
        if (request.kind == "arrival")
        {
            // An unplaced NPC of the world's own list comes in from the Country (the user, 2026-11-01): its row gets the
            // home found for it (placed without work, doc 66, 2: its label and role stay the row's), and the world places
            // it as a world from files does (World::arriveResident). The post it holds is the checkpoint's, as any
            // succession's.
            if (request.home.cell.empty())
                continue;
            const auto x = std::to_string(int(std::floor(request.home.x))), y = std::to_string(int(std::floor(request.home.y)));
            const auto placed = worldDb_.exec("UPDATE live.npcs SET home_area = $3, home_x = $4::integer, home_y = $5::integer "
                                              "WHERE world_id = $1 AND id = $2 AND home_area IS NULL RETURNING id",
                                              {liveWorldId_, request.templateId, request.home.cell, x, y});
            if (!placed.ok || placed.rows.size() != 1)
            {
                note("warning", "RATW_RESIDENT " + request.name + " could not come from the Country: " +
                                    (placed.ok ? std::string("not unplaced in the database") : placed.error));
                continue;
            }
            const auto arrived = world_.arriveResident(request);
            if (!arrived.ok)
            {
                worldDb_.exec("UPDATE live.npcs SET home_area = NULL, home_x = 0, home_y = 0 WHERE world_id = $1 AND id = $2",
                              {liveWorldId_, request.templateId});
                note("warning", "RATW_RESIDENT " + request.name + " could not come from the Country: " + arrived.message);
                continue;
            }
            note("info", "RATW_RESIDENT arrival: " + request.name + " (" + request.templateId + ") " + arrived.message);
            ++revision_;
            saveSoon();
            continue;
        }
        const auto* model = world_.society().spec(request.templateId);
        const auto* modelLife = world_.society().resident(request.templateId);
        if (request.kind != "birth" || !model || !modelLife)
        {
            world_.residentNotMade(request);
            continue;
        }
        std::string id;
        for (int attempt = 0; id.empty() && attempt < 50; ++attempt)
        {
            const auto candidate = "born_" + base36(std::uint64_t(now()) * 64 + std::uint64_t(attempt));
            const auto taken = worldDb_.exec("SELECT 1 FROM live.npcs WHERE world_id = $1 AND id = $2 UNION ALL "
                                             "SELECT 1 FROM live.npc_state WHERE world_id = $1 AND npc_id = $2", {liveWorldId_, candidate});
            if (taken.ok && taken.rows.empty() && !world_.entity(candidate))
                id = candidate;
        }
        if (id.empty())
        {
            world_.residentNotMade(request);
            continue;
        }
        // A child (only births are ever made: the user, 2026-11-01), like its mother.
        const auto home = request.home.cell.empty() ? Spot{modelLife->homeCell, modelLife->homeX, modelLife->homeY} : request.home;
        const std::string description = "A young wolf, born here to " + model->name + "'s family.";
        const auto x = std::to_string(int(std::floor(home.x))), y = std::to_string(int(std::floor(home.y)));
        const auto made = worldDb_.exec(
            "INSERT INTO live.npcs (world_id, id, position, name, role, description, greeting, personality, backstory, work_label, age, voice, "
            "appearance, route_id, paid, purse, herbs, meals, hours_start, hours_end, home_area, home_x, home_y, work_area, work_x, work_y, "
            "evening_area, evening_x, evening_y, origin, wander_area, spawn_id) "
            "SELECT world_id, $2, (SELECT coalesce(max(position) + 1, 0) FROM live.npcs WHERE world_id = $1), $3, 'civilian', $4, "
            // (Doc 84 §12.5: a child with a mantle takes the card's personality, not its mother's, and no greeting.)
            "CASE WHEN $13 = '' THEN 'Hello.' ELSE '' END, CASE WHEN $13 = '' THEN personality ELSE $13 END, $5, '-', $6::integer, voice, "
            // (A child's sex is its own, half and half, not its mother's: $12 empty keeps the template's.)
            "CASE WHEN $12 = '' THEN appearance ELSE jsonb_set(appearance, '{sex}', to_jsonb($12::text)) END, NULL, false, $7::integer, 0, 1, hours_start, hours_end, "
            "$8, $9::integer, $10::integer, $8, $9::integer, $10::integer, $8, $9::integer, $10::integer, 'runtime', NULL, NULL "
            "FROM live.npcs WHERE world_id = $1 AND id = $11",
            {liveWorldId_, id, request.name, description, std::string("Born in the world, not written."),
             std::to_string(request.age), std::string("0"), home.cell, x, y, request.templateId, request.sex, request.personality});
        World candidate;
        std::string problem;
        const bool loaded = made.ok && loadWithLivePeople(candidate, problem);
        const auto adopted = loaded ? world_.adoptResident(candidate, id) : Result{false, made.ok ? problem : made.error, {}};
        if (!adopted.ok)
        {
            worldDb_.exec("DELETE FROM live.npcs WHERE world_id = $1 AND id = $2", {liveWorldId_, id});
            note("warning", "RATW_RESIDENT " + request.name + " could not be made: " + adopted.message);
            world_.residentNotMade(request);
            continue;
        }
        const auto welcomed = world_.welcomeResident(request, id);
        note("info", "RATW_RESIDENT " + request.kind + ": " + request.name + " (" + id + ") " + welcomed.message);
        // Doc 84 §12.5 (Phase 10): the parents in live.npc_relations (Atlas and the DM see them), and with a mantle, the
        // child's voice row: its birth town its origin for life, the accent drawn, the card's seven traits and quirk
        // (honesty with them: the user, Q4), the mantle bound (tendMantles draws its marks and reads the row back).
        for (const auto& parent : request.parents)
            worldDb_.exec("INSERT INTO live.npc_relations (world_id, npc_id, other_id, kind) VALUES ($1, $2, $3, 'parent') "
                          "ON CONFLICT DO NOTHING", {liveWorldId_, parent, id});
        if (const auto* b = world_.society().mantleOf(id); b && !request.mantle.empty() && b->mantle == request.mantle && mantleTables_)
        {
            json::Value traits = json::Value::object();
            for (const auto& [axis, value] : b->traits)
                traits.add(axis, value);
            const auto mother = npcVoice_.find(request.templateId);
            const auto quarter = mother == npcVoice_.end() ? std::string() : mother->second.quarter;
            const auto voice = worldDb_.exec(
                "INSERT INTO live.npc_voice (world_id, npc_id, home_region, accent, quarter, traits, quirk, written_by, mantle_id, "
                "bound_how, bound_day) VALUES ($1, $2, $3, $4, $5, $6::jsonb, $7, 'seed', $8, $9, $10::double precision) "
                "ON CONFLICT (world_id, npc_id) DO UPDATE SET home_region = excluded.home_region, accent = excluded.accent, "
                "quarter = excluded.quarter, traits = excluded.traits, quirk = excluded.quirk, mantle_id = excluded.mantle_id, "
                "bound_how = excluded.bound_how, bound_day = excluded.bound_day, released_day = NULL",
                {liveWorldId_, id, b->from, b->accent, quarter, json::dump(traits), b->quirk, b->mantle, b->how,
                 std::to_string(b->boundDay)});
            if (!voice.ok)
                note("warning", "RATW_MANTLE " + id + "'s voice row could not be written (" + b->mantle + "): " + voice.error);
        }
        ++revision_;
        saveSoon();
    }
}

void Game::runSpawns(double dt)
{
    if (options_.database.empty() || options_.scratch || (spawnAccumulator_ += dt) < 30)
        return;
    spawnAccumulator_ = 0;
    const double at = clock();
    const auto rules = worldDb_.exec(
        "SELECT s.id, s.name, s.template_id, s.count, s.respawn_minutes, a.id, a.area, a.tiles::text, "
        "coalesce((SELECT string_agg(n.id, ',' ORDER BY n.id) FROM live.npcs n WHERE n.world_id = s.world_id AND n.spawn_id = s.id), '') "
        "FROM live.spawns s JOIN live.npc_areas a ON a.world_id = s.world_id AND a.id = s.area_id "
        "WHERE s.world_id = $1 AND s.enabled AND EXISTS (SELECT 1 FROM live.npcs t WHERE t.world_id = s.world_id AND t.id = s.template_id) "
        "ORDER BY s.position",
        {liveWorldId_});
    bool changed = false;
    for (const auto& row : rules.rows)
    {
        const std::string rule = *row[0], name = *row[1], templateId = *row[2], wanderArea = *row[5], area = *row[6];
        const int count = std::stoi(*row[3]);
        const double respawn = std::stod(*row[4]) * 60;
        if (spawnBackoff_.count(rule) && spawnBackoff_[rule] > at)
            continue;
        std::vector<std::string> aliveIds, dead;
        std::stringstream ids(*row[8]);
        for (std::string id; std::getline(ids, id, ',');)
            if (const auto* e = world_.entity(id))
            {
                if (!e->dead) { aliveIds.push_back(id); deadSince_.erase(id); }
                else { dead.push_back(id); deadSince_.emplace(id, at); }
            }
        if (int(aliveIds.size()) >= count)
            continue;
        std::string cleared;
        for (const auto& id : dead)
            if (at - deadSince_[id] >= respawn)
            {
                cleared = id;
                break;
            }
        if (!dead.empty() && cleared.empty() && int(aliveIds.size() + dead.size()) >= count)
            continue;                              // Waiting out the respawn time.
        if (!cleared.empty())
        {
            worldDb_.exec("DELETE FROM live.npc_state WHERE world_id = $1 AND npc_id = $2", {liveWorldId_, cleared});
            worldDb_.exec("DELETE FROM live.npcs WHERE world_id = $1 AND id = $2", {liveWorldId_, cleared});
            World candidate;
            std::string problem;
            if (loadWithLivePeople(candidate, problem))
                world_.adoptResident(candidate, cleared);
            deadSince_.erase(cleared);
            note("info", "RATW_SPAWN " + rule + " cleared the fallen " + cleared);
            logEvent("cleared", cleared, {}, "spawn rule " + rule);
            changed = true;
        }
        int tx = 0, ty = 0;
        if (!spawnTile(area, *row[7], tx, ty))
        {
            spawnBackoff_[rule] = at + 300;
            note("warning", "RATW_SPAWN " + rule + ": no open tile in its area; trying again in five minutes.");
            continue;
        }
        // A newcomer's ID is never reused; the name takes the lowest free number among those the rule keeps now.
        std::string id;
        for (int attempt = 0; id.empty(); ++attempt)
        {
            const auto candidate = rule + "_" + base36(std::uint64_t(now()) + std::uint64_t(attempt));
            const auto taken = worldDb_.exec("SELECT 1 FROM live.npcs WHERE world_id = $1 AND id = $2 UNION ALL "
                                             "SELECT 1 FROM live.npc_state WHERE world_id = $1 AND npc_id = $2", {liveWorldId_, candidate});
            if (taken.ok && taken.rows.empty() && !world_.entity(candidate))
                id = candidate;
            else if (!taken.ok || attempt > 50)
                break;
        }
        if (id.empty())
        {
            spawnBackoff_[rule] = at + 300;
            continue;
        }
        int number = 1;
        while (std::any_of(aliveIds.begin(), aliveIds.end(), [&](const std::string& other) {
            const auto* e = world_.entity(other);
            return e && e->name == name + " " + std::to_string(number);
        }))
            ++number;
        const auto x = std::to_string(tx), y = std::to_string(ty);
        const auto made = worldDb_.exec(
            "INSERT INTO live.npcs (world_id, id, position, name, role, description, greeting, personality, backstory, work_label, age, voice, "
            "appearance, route_id, paid, purse, herbs, meals, hours_start, hours_end, home_area, home_x, home_y, work_area, work_x, work_y, "
            "evening_area, evening_x, evening_y, origin, wander_area, spawn_id) "
            "SELECT world_id, $2, (SELECT coalesce(max(position) + 1, 0) FROM live.npcs WHERE world_id = $1), $3, role, description, greeting, "
            "personality, backstory, work_label, age, voice, appearance, route_id, paid, purse, herbs, meals, hours_start, hours_end, "
            "$4, $5::integer, $6::integer, $4, $5::integer, $6::integer, $4, $5::integer, $6::integer, 'runtime', $7, $8 "
            "FROM live.npcs WHERE world_id = $1 AND id = $9",
            {liveWorldId_, id, name + " " + std::to_string(number), area, x, y, wanderArea, rule, templateId});
        World candidate;
        std::string problem;
        const bool loaded = made.ok && loadWithLivePeople(candidate, problem);
        const auto outcome = loaded ? world_.adoptResident(candidate, id) : Result{false, made.ok ? problem : made.error, {}};
        if (!outcome.ok)
        {
            worldDb_.exec("DELETE FROM live.npcs WHERE world_id = $1 AND id = $2", {liveWorldId_, id});
            spawnBackoff_[rule] = at + 300;
            note("warning", "RATW_SPAWN " + rule + " failed; trying again in five minutes: " + outcome.message);
            continue;
        }
        changed = true;
        note("info", "RATW_SPAWN " + rule + ": " + id + " arrives in " + area + " at " + x + ", " + y);
        logEvent("spawn", id, {}, "spawn rule " + rule);
    }
    if (changed)
    {
        ++revision_;
        saveSoon();
    }
}

bool Game::spawnTile(const std::string& area, const std::string& tilesJson, int& x, int& y)
{
    Value tiles;
    std::string error;
    if (!json::parse(tilesJson, tiles, error) || !tiles.isArray() || !world_.ensureLoaded(area).ok)
        return false;
    const auto* cell = world_.cell(area);
    if (!cell)
        return false;
    std::vector<std::pair<int, int>> open;
    for (const auto& pair : tiles.items())
    {
        if (!pair.isArray() || pair.size() != 2)
            continue;
        const int tx = int(pair.items()[0].asNumber()), ty = int(pair.items()[1].asNumber());
        const auto* tile = cell->tile(tx, ty);
        bool taken = false;
        for (const auto& [id, e] : world_.entities())
            taken |= e.cellId == area && std::abs(e.position.x - (tx + .5)) < .8 && std::abs(e.position.y - (ty + .5)) < .8;
        if (tile && !tile->solid && !taken)
            open.emplace_back(tx, ty);
    }
    if (open.empty())
        return false;
    const auto& chosen = open[std::uniform_int_distribution<std::size_t>(0, open.size() - 1)(random_)];
    x = chosen.first;
    y = chosen.second;
    return true;
}

void Game::applyExternalNpcStates()
{
    // A live world's copied NPC states (live.npc_state): positions, ages, death, needs, and a band only as a DM's override
    // (doc 79, 14). Purses and goods are staged, so a copy's cash and stock are ignored: nothing moves through the treasury.
    const auto states = store_->externalNpcStates();
    if (states.empty())
        return;
    auto& society = world_.society();
    int applied = 0;
    for (const auto& [id, text] : states)
    {
        auto* e = world_.entity(id);
        Value j;
        std::string error;
        if (!e || !e->npc || !json::parse(text, j, error) || !j.isObject())
            continue;
        if (j["cell"].isString() && j["x"].isNumber() && j["y"].isNumber())
            if (const auto* c = world_.cell(j.string("cell")))
                if (const auto* t = c->tile(int(std::floor(j.number("x"))), int(std::floor(j.number("y")))); t && !t->solid)
                {
                    e->cellId = j.string("cell");
                    e->position = {j.number("x"), j.number("y")};
                    world_.stop(e->id);
                }
        if (j["age"].isNumber() && j.number("age") >= 0 && j.number("age") <= 200)
            e->age = int(j.number("age"));
        if (j["dead"].isBool() && j.boolean("dead") != e->dead)
            world_.setDead(e->id, j.boolean("dead"));
        if (const auto* life = society.resident(e->id))
            society.setNeeds(e->id, j["hunger"].isNumber() ? j.number("hunger") : life->hunger,
                             j["fatigue"].isNumber() ? j.number("fatigue") : life->fatigue);
        if (const auto band = j["band"].isString() ? status::bandOf(j.string("band")) : -1; band >= 0)
            if (const auto household = society.householdOf(e->id); !household.empty())
                society.overrideBand(household, band, society.state().budgetDay + 28);
        ++applied;
    }
    note("info", "RATW_NPC_STATE_APPLIED count=" + std::to_string(applied));
}

// --------------------------------------------------------------------------- Clients

Connection* Game::clientOf(const std::string& entityId) const
{
    for (auto* c : clients_)
        if (c->entityId == entityId)
            return c;
    return nullptr;
}

void Game::connect(Connection* c)
{
    if (!c || std::find(clients_.begin(), clients_.end(), c) != clients_.end())
        return;
    clients_.push_back(c);
    if (speedMax_)
        speed_ = MaxSpeed;                          // Someone here: back to the cap (setSpeedMax).
    lobby(c);
}

namespace
{
template<class Tile, class Crossed>
void recordRegionCrossings(World& world, const storylines::Book& book, const std::set<std::string>& watches,
                           const std::string& actor, const Tile& previous, const Tile& current, Crossed crossed)
{
    for (const auto& run : watches)
    {
        const auto* s = book.find(run);
        if (!s || !s->live()) continue;
        for (const auto& [id, area] : s->regions)
        {
            const bool inside = area.contains(current.cell, current.x, current.y);
            if (inside == area.contains(previous.cell, previous.x, previous.y)) continue;
            const auto& at = inside ? current : previous;
            world.recordEvent({inside ? "region entered" : "region left", actor, id, at.cell,
                                0, 0, {}, 0, 0, run, at.x, at.y});
            crossed(run, id, inside, at.cell, at.x, at.y);   // (A region's count of story wolves: doc 85, Phase 8.)
        }
    }
}
} // namespace

void Game::observeStoryTile(const std::string& actor)
{
    if (storiesWatchingRegions_.empty()) { lastStoryTile_.clear(); return; }
    const auto* who = world_.entity(actor);
    if (!who || who->npc || who->offstage) return;
    const auto [x, y] = world_.eventTile(*who);
    const StoryTile current{who->cellId, x, y};
    auto [it, first] = lastStoryTile_.try_emplace(actor, current);
    if (first) return; // Opening a story or logging in establishes the initial position.
    if (it->second.cell == current.cell && it->second.x == x && it->second.y == y) return;
    const auto previous = it->second;
    it->second = current;
    recordRegionCrossings(world_, storylines_, storiesWatchingRegions_, actor, previous, current,
                           [&](const std::string& run, const std::string& region, bool inside, const std::string& cell, int x, int y) {
                               storyRegionCrossed(run, region, actor, inside, cell, x, y);
                           });
}

void Game::pose(Connection* c, std::uint32_t seq, double x, double y, double facing, double ix, double iy)
{
    if (!c || c->entityId.empty() || c->movementMode == Fighting || cinematicLocks(c->entityId))
        return;
    const auto& id = c->entityId;
    auto* player = world_.entity(id);
    if (!player)
        return;
    if (c->keysWalking && c->clientWalking && c->movementMode == FreeMovement)
    {
        c->keysWalking = false;                    // Poses again: the client walks it.
        world_.setClientWalks(id, true);
    }
    const auto from = player->position;
    if (!storiesWatchingRegions_.empty()) observeStoryTile(id);
    const auto check = world_.placeByClient(id, seq, x, y, facing, ix, iy);
    if (check.accepted && !storiesWatchingRegions_.empty())
    {
        // On a straight horizontal/vertical stride even the validator's alternate wall-slide route is
        // this same segment. Emit interior tile crossings before the landing. Never sweep a portal,
        // teleport, refused pose, or an ambiguous diagonal route through intermediate areas.
        auto seen = lastStoryTile_.find(id);
        if (!check.crossed && seen != lastStoryTile_.end() && seen->second.cell == player->cellId &&
            (from.x == player->position.x || from.y == player->position.y))
        {
            const int endX = int(std::floor(player->position.x)), endY = int(std::floor(player->position.y));
            // Each step re-aims at the landing tile, so even a stale last tile (one sampled from a fight's arena, say)
            // closes in on it and the walk ends: a fixed diagonal would overshoot one axis and never stop.
            while (std::abs(endX - seen->second.x) > 1 || std::abs(endY - seen->second.y) > 1)
            {
                const int dx = (endX > seen->second.x) - (endX < seen->second.x);
                const int dy = (endY > seen->second.y) - (endY < seen->second.y);
                const StoryTile next{player->cellId, seen->second.x + dx, seen->second.y + dy};
                recordRegionCrossings(world_, storylines_, storiesWatchingRegions_, id, seen->second, next,
                                      [&](const std::string& run, const std::string& region, bool inside, const std::string& cell, int x, int y) {
                                          storyRegionCrossed(run, region, id, inside, cell, x, y);
                                      });
                seen->second = next;
            }
        }
        observeStoryTile(id);
    }
    if (check.accepted || !player->clientWalks)
        return;
    // Where the wolf truly is: the client goes back there, eased.
    auto correction = Value::object();
    correction.add("type", "correction");
    correction.add("seq", double(player->poseSeq));
    correction.add("cellId", player->cellId);
    correction.add("x", player->position.x);
    correction.add("y", player->position.y);
    correction.add("facing", player->facing);
    correction.add("reason", check.reason);
    send(c, correction);
    if (player->poseStrikes == 20 || player->poseStrikes == 200)
    {
        note("warn", "RATW_POSE " + id + " " + std::to_string(player->poseStrikes) + " poses refused in a row (" + check.reason + ")");
        logEvent("movement refused", id, {}, std::to_string(player->poseStrikes) + " poses refused: " + check.reason);
    }
}

void Game::setFighting(const std::string& id, bool fighting)
{
    if (fighting)
    {
        fighting_.insert(id);
        world_.setClientWalks(id, false);
        world_.stop(id);
    }
    else
        fighting_.erase(id);
    updateMovementModes();
}

void Game::updateMovementModes()
{
    for (auto* c : clients_)
    {
        const auto* e = world_.entity(c->entityId);
        if (!e)
            continue;
        const auto& id = e->id;
        std::uint8_t mode = FreeMovement;
        if (fighting_.count(id) || world_.inBattle(id) || e->lingering)
            mode = Fighting;                       // In an arena: no walking at all (doc 33).
        else if (e->downedLeft > 0 || cinematicLocks(id))
            mode = HeldMovement;                   // Downed: the server crawls the wolf (half a tile a second).
        else if (world_.pursued(id) || world_.foughtWithin(id, HeldAfter) || world_.offendedWithin(id, HeldAfter) ||
                 !e->path.empty() || world_.travelState(id).active)
            mode = HeldMovement;                   // (A route or a journey the server walks counts as held too.)
        else
            for (const Entity* other : world_.entitiesIn(e->cellId))
                if (other->cellId == e->cellId && other->npc && !other->dead &&
                    std::hypot(other->position.x - e->position.x, other->position.y - e->position.y) <= HostileNear &&
                    world_.hostile(other->id))
                {
                    mode = HeldMovement;
                    break;
                }
        if (mode != c->movementMode && mode != FreeMovement)
            world_.stop(id);                       // The server takes over from where the wolf stands, still.
        c->movementMode = mode;
        world_.setClientWalks(id, mode == FreeMovement && c->clientWalking && !c->keysWalking);
    }
}

void Game::finishSignIns()
{
    for (const auto& done : hasher_.finished())
    {
        const auto found = signIns_.find(done.ticket);
        if (found == signIns_.end())
            continue;                              // Its client has gone.
        const auto pending = found->second;
        signIns_.erase(found);
        Connection* c = pending.c;
        beginHolding(c);                           // A registration's answer waits for its journal record.
        if (pending.registering)
        {
            std::string error;
            if (!c->accountUsername.empty())
                lobby(c, false, "Log out before signing into another account.");
            else if (!accounts_.addRegistered(pending.user, done, error))
                lobby(c, false, error);
            else
            {
                record(Accounts);
                if (!storageReady_)
                {
                    accounts_.removeAccount(pending.user);
                    lobby(c, false, "Account creation could not be saved. No account was acknowledged.");
                }
                else
                {
                    c->accountUsername = pending.user;
                    lobby(c, true, "Account saved. Create your first character.");
                }
            }
        }
        else if (!done.ok)
            lobby(c, false, "Username or password was not accepted.");
        else if (!c->accountUsername.empty())
            lobby(c, false, "Log out before signing into another account.");
        else
        {
            c->accountUsername = pending.user;
            lobby(c, true, "Signed in. Choose a character or create one.");
        }
        endHolding();
    }
}

void Game::disconnect(Connection* c)
{
    if (!c)
        return;
    for (auto it = signIns_.begin(); it != signIns_.end();)
        it = it->second.c == c ? signIns_.erase(it) : std::next(it);
    leaveCharacter(c);
    c->accountUsername.clear();
    forgetTicket(c);
    authRate_.forget(std::to_string(c->id));
    clients_.erase(std::remove(clients_.begin(), clients_.end(), c), clients_.end());
    waiting_.erase(std::remove_if(waiting_.begin(), waiting_.end(), [c](const Waiting& w) { return w.c == c; }), waiting_.end());
    c->clientWalking = false;
    cellRows_.erase(c);
    realmSent_.erase(c->id);
    if (holding_ == c)
        holding_ = nullptr;
}

void Game::acknowledge(Connection* c, double revision, bool missing)
{
    if (c)
        c->held.acknowledged(revision, missing);
}

void Game::send(Connection* c, const Value& e)
{
    if (!c)
        return;
    if (c == holding_)
        held_.push_back(json::dump(e));            // Sent when the command is done (endHolding).
    else
        c->event(json::dump(e));
}

void Game::system(Connection* c, const std::string& message)
{
    auto e = Value::object();
    e.add("type", "system");
    e.add("speaker", "World");
    e.add("text", c ? veilFor(c->entityId, message) : message);   // Names they don't know, as the wolf looks (doc 32).
    e.add("sequence", sequence_++);
    e.add("color", 7);
    if (c)
    {
        const auto command = currentCommands_.find(c->entityId);
        if (command != currentCommands_.end() && !command->second.empty())
            responseReceipts_[c->entityId][command->second] = json::dump(e);
    }
    send(c, e);
}

void Game::lobby(Connection* c, bool ok, const std::string& message)
{
    if (!c)
        return;
    if (!c->entityId.empty())
    {
        system(c, message.empty() ? "Leave your character before returning to account selection." : message);
        return;
    }
    if (ticketMode())
    {
        ticketLobby(c, ok, message);
        return;
    }
    auto e = Value::object();
    e.add("type", "lobby");
    e.add("stage", c->accountUsername.empty() ? "login" : "characters");
    e.add("ok", ok);
    e.add("localOnly", true);
    e.add("credentialsAllowed", c->allowsLocalCredentials());
    e.add("message", message.empty() ? "Local development accounts only. Native networking is not encrypted; use a unique test password." : message);
    e.add("slotsLimit", int(accounts::CharacterSlots));
    auto roster = Value::array();
    if (!c->accountUsername.empty())
        for (const auto& id : accounts_.characters(c->accountUsername))
        {
            const auto it = characters_.find(id);
            if (it == characters_.end())
                continue;
            auto character = it->second;
            advanceAge(character, world_.calendarDays());
            auto item = Value::object();
            item.add("id", id);
            item.add("name", character.name);
            item.add("age", character.age);
            item.add("appearance", wire::appearance(character.appearance));
            if (!character.worn.empty())
            {
                auto worn = Value::object();
                for (const auto& [slot, wornItem] : character.worn)
                    worn.add(slot, wornItem);
                item.add("worn", std::move(worn));
            }
            if (!character.gift.empty())
            {
                item.add("gift", character.gift);
                item.add("quickened", character.quickened);
            }
            if (const auto* portrait = portraitOf(id))
            {
                item.add("artwork", portrait->id);
                item.add("artworkStatus", portrait->status);
            }
            roster.push(item);
        }
    e.add("characters", roster);
    if (!c->accountUsername.empty())                // What the creator's Gift tab describes (doc 43).
        e.add("gifts", gifts::creatorCatalog());
    if (!c->accountUsername.empty())                // And its Strengths tab: grades, budget, specialties, presets (doc 49).
        e.add("creation", practice::creationCatalog());
    if (!c->accountUsername.empty())                // Which Gift tiers the account has earned, and what the rest need.
        e.add("tiers", tiersView(c->accountUsername));
    if (!c->accountUsername.empty())                // The account as a person: its handle (asked for when it has none).
        e.add("account", accountView(c->accountUsername));
    if (!c->accountUsername.empty())                // Where a new wolf may arrive, the busiest preselected (doc 52, 1).
    {
        e.add("starts", startsView());
        e.add("firstCharacter", accounts_.characters(c->accountUsername).empty());
        auto ties = Value::array();                 // The story starters for its tie, required for a first wolf (doc 52, 4).
        for (const auto& s : newcomers::tieRules().starters)
        {
            auto o = Value::object();
            o.add("id", s.id);
            o.add("line", s.newcomer);
            ties.push(o);
        }
        e.add("ties", ties);
        e.add("origins", origins::catalogView());
        e.add("tieRequired", accounts_.characters(c->accountUsername).empty() && !newcomers::tieRules().starters.empty() &&
                                 !options_.tiesOptional);
    }
    send(c, e);
}

bool Game::enterCharacter(Connection* c, const std::string& actor, const std::string& name, const std::string& developmentId)
{
    for (auto* other : clients_)
        if (other != c && other->entityId == actor)
        {
            lobby(c, false, "That character is already connected. Leave it on the other client first.");
            return false;
        }
    // One wolf per account in the world at a time (doc 49, Phase 5): two would let a player pay and star themselves.
    if (const auto owner = accounts_.ownerOf(actor); options_.oneWolfPerAccount && !owner.empty())
        for (auto* other : clients_)
            if (other != c && !other->entityId.empty() && other->entityId != actor && accounts_.ownerOf(other->entityId) == owner)
            {
                lobby(c, false, "Another of your wolves is in the world. Leave them first.");
                return false;
            }
    // Undone exactly, if it fails, rather than by copying the whole world first (a 50 ms stall at every entry with
    // DEV's world: doc 31). Only this character changes: its entity and its saved record.
    const auto savedBefore = characters_.find(actor);
    const std::optional<Entity> characterBefore =
        savedBefore == characters_.end() ? std::nullopt : std::optional<Entity>(savedBefore->second);
    const auto undo = [&] {
        world_.removePlayer(actor);
        if (characterBefore)
            characters_[actor] = *characterBefore;
        else
            characters_.erase(actor);
    };
    // Back before a lingering body (doc 33) left the fight: the wolf as it is now, not as it was saved.
    const auto* stayed = world_.entity(actor);
    const bool lingered = stayed && stayed->lingering;
    // The account holder behind the wolf (doc 79, D23: the welcome and every per-player cap count by it).
    world_.society().setHolder(actor, accounts_.ownerOf(actor).empty() ? c->accountUsername : accounts_.ownerOf(actor));
    auto& player = world_.addPlayer(actor, names::capitalised(name));   // (Older characters too.)
    lastActiveReal_[actor] = now();                 // (Just come in: active, for a common room's company: doc 54.)
    if (!world_.society().account(actor))
    {
        undo();
        lobby(c, false, "Character entry could not allocate a valid economy account; no world change was saved.");
        return false;
    }
    const auto saved = characters_.find(actor);
    if (lingered)
    {
        world_.stopLingering(actor);
        lingering_.erase(actor);
    }
    else if (saved != characters_.end())
    {
        // How long they were gone (read before returnFromAway resets it): three real days or more is a break (doc 56).
        if (saved->second.leftAt > 0 && now() - saved->second.leftAt >= options_.awayBreakSeconds)
        {
            auto& away = absences_[actor];
            away = {(now() - saved->second.leftAt) / 86400, saved->second.awaySince, saved->second.leftAt, {}};
            for (const auto& [resident, life] : world_.society().state().residents)
                if (const auto* bond = world_.bonds().find(resident, actor); bond && bond->lastContact > 0 && bond->lastContact < away.leftDay)
                    away.unseen[resident] = bond->lastContact;   // (Who hasn't seen them since: greeted as long gone, once.)
        }
        else
            absences_.erase(actor);
        const auto arrivedIn = player.cellId;
        const auto arrivedAt = player.position;
        player = saved->second;
        // Back where it left: that place may have been let go while nobody was near it (a streamed world unloads
        // cells two game minutes after the last wolf leaves; doc 20), so it is loaded again first, or, if it can't
        // be, the wolf wakes where addPlayer put it: the spawn, which a streamed world never lets go (World::stream).
        if (!world_.ensureLoaded(player.cellId).ok)
        {
            player.cellId = arrivedIn;
            player.position = arrivedAt;
            world_.ensureLoaded(arrivedIn);
        }
        world_.returnFromAway(player);             // Down or resting while away (doc 38).
    }
    // What the host's tools did while it was away, told once it is in (doc 78, 8); and a Dev Console a community world
    // without --dev-tools doesn't give, whatever was saved, dropped for good (doc 78, Phase M1).
    std::vector<std::string> hostNotes;
    hostNotes.swap(player.hostNotes);
    if (player.dungeonMaster && !devConsoleAllowed())
    {
        player.dungeonMaster = false;
        note("info", "RATW_CHEATS " + actor + "'s Dungeon Master mark is cleared: a community world without --dev-tools has no Dev Console.");
    }
    else
    {
        player.description = "A road-worn quadrupedal wolf with a small shoulder satchel. Their coat and history are yours to imagine.";
        player.speakingColor = int(characters_.size() * 9) % 32;
    }
    world_.bonds().setAway(actor, false);           // (Their regard fades again from now: doc 56, 10.)
    world_.fitWorn(actor);                          // Nothing worn or held that the purse no longer has (doc 35).
    player.input = {};
    player.velocity = {};
    player.path.clear();
    player.turning = false;
    player.turnTarget = player.facing;
    if (player.posture == "rising")
        player.posture = player.postureTarget;
    player.postureRemaining = 0;
    player.postureTarget.clear();
    player.typing = false;
    player.speakingUntil = 0;
    advanceAge(player, world_.calendarDays());
    characters_[actor] = player;
    world_.observe(actor);
    observeStoryTile(actor);
    logEvent("arrival", actor);
    storyArrivedInside(actor);                     // (Signing in inside a story's region counts: doc 85, Phase 8.)
    record(Economy | Character, actor);
    if (!storageReady_)
    {
        undo();
        lobby(c, false, "Character entry could not be saved; the world remains closed.");
        return false;
    }
    c->entityId = actor;
    c->developmentIdentity = developmentId;
    c->motionSession = guid();
    c->motionCell.clear();
    c->motionGeneration = 0;
    c->movementMode = FreeMovement;
    c->held.reset();                               // A new session: the client starts with nothing kept.
    auto entered = Value::object();
    entered.add("type", "entered");
    entered.add("id", c->entityId);
    entered.add("motionSession", c->motionSession);
    send(c, entered);
    system(c, "Connected to " + world_.cell(world_.entity(actor)->cellId)->name +
                  ". Enter to write; Shift+Enter for a new line; Escape keeps your draft.");
    sendSnapshot(c);
    sendProfile(c);                                // Their profile and account as a person (doc 50).
    tiesOnEnter(actor);                            // A tie made while they were away (doc 52, 4).
    if (!player.origin.empty() && !player.originStarted)
    {
        player.originStarted = true;
        if (auto* live = world_.entity(actor))
            live->originStarted = true;
        if (characters_.count(actor))
            characters_[actor].originStarted = true;
        record(Character, actor);
        if (player.skipTutorial)
        {
            if (const auto* spec = origins::find(player.origin))
                system(c, "Skipped opening tutorial for " + spec->name + ". Your starting kit (" +
                              std::string(spec->warden ? "Black Cloak with Silver Hemming, " : "") +
                              "Satchel, Leg guards & paw boots, and 2 Prepared meals) is already equipped and packed.");
            if (player.origin == "normal_street_thief")
            {
                grantFindPipQuest(c, actor, true);
                sendSnapshot(c);
            }
            else if (player.origin == "gifted_keepers_clerk")
            {
                grantKeepersBridgeQuest(c, actor, true);
                sendSnapshot(c);
            }
            else if (player.origin == "quickened_warden_outpost")
            {
                if (world_.cell("warden_outpost_hall"))
                {
                    Vec2 landSpot{6.5, 10.5}, wt{};
                    if (const auto* lb = world_.landmark("poi_warden_dispatch_board"))
                        landSpot = {std::max(2.0, lb->x - 2.5), lb->y};
                    if (world_.findWalkableNear("warden_outpost_hall", landSpot, wt))
                        landSpot = wt;
                    world_.teleport(actor, "warden_outpost_hall", landSpot.x, landSpot.y);
                }
                grantWardenBridgeQuest(c, actor, true);
                sendSnapshot(c);
            }
            else if (player.origin == "normal_wagon_guard")
            {
                if (world_.cell("w_ridgemere_1_0"))
                {
                    Vec2 landSpot{104.5, 158.0}, wt{};
                    if (world_.findWalkableNear("w_ridgemere_1_0", landSpot, wt))
                        landSpot = wt;
                    world_.teleport(actor, "w_ridgemere_1_0", landSpot.x, landSpot.y);
                }
                if (world_.society().canCreate(actor, "sealing_wax", 1))
                {
                    world_.society().create(actor, "sealing_wax", 1, "Blood-Stained Wagon Waybill");
                    record(Economy, actor);
                }
                grantWatchBridgeQuest(c, actor, true);
                sendSnapshot(c);
            }
        }
        else
        {
            if (hasPlayableTutorial(player.origin) && startPlayableTutorial(c, actor, player.origin))
                ;
            else
            {
                if (const auto* spec = origins::find(player.origin))
                {
                    send(c, origins::introEvent(*spec));
                    system(c, "Opening Questline — " + spec->name + " (" + spec->region + "):\n" + spec->welcome +
                                  "\n(Check the Active Quests tracker on the right, or open your Journal anytime.)");
                }
                world_.recordEvent({"welcome", actor, player.origin, player.cellId, 0, 0, player.origin, 0, 0, player.origin});
            }
        }
    }
    for (const auto& words : hostNotes)
        system(c, "While you were away: " + words);
    if (player.dungeonMaster && devConsoleAllowed())   // (A Dungeon Master is told the stories that still need them: doc 85, 5.6.)
        for (const auto& [key, text] : storyAlerts_)
            tellStoryAlert(c, text);
    sendSafety(c);                                 // And their mutes and blocks.
    cameOrWent(c, true);                           // Their friends, and private messages kept for them (doc 50, 4).
    if (const auto away = absences_.find(actor); away != absences_.end())
    {
        // Back after a break (doc 56, 10): what happened while they were gone, from the log where there is a database.
        std::string problem;
        if (store_ && !options_.conninfo.empty() && !liveWorldId_.empty() && chronicleReader_.start(options_.conninfo, liveWorldId_, problem))
            chronicleReader_.askSince(actor, away->second.leftDay);
        else
        {
            std::vector<chronicle::Row> rows;
            for (const auto& e : world_.recentEvents())
                if (e.day >= away->second.leftDay)
                    rows.push_back({e.day, e.kind, e.actor, e.target, e.cell, e.item, e.detail, e.quantity, e.coins});
            sendWelcome(actor, rows);
        }
    }
    note("info", "RATW_LOGIN " + c->entityId + " connected=" + std::to_string(clients_.size()));
    return true;
}

void Game::leaveCharacter(Connection* c)
{
    const auto id = c->entityId;
    const bool had = !id.empty();
    if (had)
    {
        abandonPlayableTutorial(id);
        cameOrWent(c, false);                      // (Their friends' lists change: doc 50, 4.)
    }
    if (auto* e = world_.entity(id))
    {
        e->typing = false;
        world_.stop(e->id);
        if (const auto here = townFor(e->cellId); !here.empty())
            e->postTown = here;                     // (Its letters wait where it left: doc 55.)
        characters_[e->id] = *e;
        characters_[e->id].awaySince = world_.calendarDays();   // Away time counts as rest (doc 38).
        characters_[e->id].leftAt = now();          // (How long they were gone, for welcome back: doc 56, 10.)
        world_.bonds().setAway(e->id, true);
        characters_[e->id].awayInBed = world_.bedIsTheirs(*e);   // (Only a bed it has a right to rests it fully: doc 54.)
        characters_[e->id].awayAtInn = innCells_.count(e->cellId) > 0 || (lodgingOf(e->id) && innUpstairs(e->cellId) && lodgingOf(e->id)->cell == e->cellId);
        observeStoryTile(id);
        storyLeftWorld(id);                         // (A region's count of story wolves goes down: doc 85, Phase 8.)
        lastStoryTile_.erase(id);
        logEvent("departure", id);
        if (const auto* fight = world_.battleOf(id); fight && !fight->over)
        {
            // Gone mid-fight: the body stays in it, away, for a minute or until it ends (doc 33), so leaving the
            // world is no way out of a fight.
            world_.linger(id);
            lingering_[id] = world_.time() + battle::LingerSeconds;
        }
        else
            world_.removePlayer(id);
        ++revision_;
    }
    lastMovementSound_.erase(id);
    typingExpiry_.erase(id);
    currentCommands_.erase(id);
    c->entityId.clear();
    c->developmentIdentity.clear();
    if (had)
        record(Economy | Character, id);           // Where they left, kept; the rest with the next snapshot.
}

void Game::releaseLingering()
{
    // A body left in a fight goes once the fight is over, or after a minute; what happened to it is kept.
    for (auto it = lingering_.begin(); it != lingering_.end();)
    {
        auto* e = world_.entity(it->first);
        const auto* fight = world_.battleOf(it->first);
        if (e && e->lingering && fight && !fight->over && world_.time() < it->second)
        {
            ++it;
            continue;
        }
        if (e && e->lingering)
        {
            e->lingering = false;
            characters_[e->id] = *e;
            characters_[e->id].awaySince = world_.calendarDays();
            characters_[e->id].leftAt = now();
            world_.bonds().setAway(e->id, true);
            characters_[e->id].awayInBed = world_.bedIsTheirs(*e);
            characters_[e->id].awayAtInn = innCells_.count(e->cellId) > 0;
            world_.removePlayer(e->id);
            record(Character, it->first);
            ++revision_;
        }
        it = lingering_.erase(it);
    }
}

bool Game::accountCommand(Connection* c, const Value& j, const std::string& type)
{
    if (type != "auth_register" && type != "auth_login" && type != "character_create" && type != "character_delete" &&
        type != "character_enter" && type != "character_leave" && type != "auth_logout" && type != "account_handle" &&
        !(type == "character_arrive" && ticketMode()))
        return false;
    if (type == "account_handle")
    {
        // The roster asks an account without a handle for one (doc 50, 1): the name friends and circles see.
        if (c->accountUsername.empty() || !c->entityId.empty())
            return false;
        const auto done = setHandle(c->accountUsername, c->accountUsername, j.string("handle"));
        lobby(c, done.ok, done.message);
        return true;
    }
    if (ticketMode())
    {
        // Ticket mode (doc 77, 5): a wolf comes in by hello{ticket}, arrives once (character_arrive) and leaves back to
        // the world list; passwords and the roster aren't here at all, from loopback or anywhere.
        if (type == "auth_logout" || type == "character_leave")
        {
            leaveCharacter(c);
            forgetTicket(c);
            ticketLobby(c, storageReady_, storageReady_ ? "Your wolf has left the world."
                                                       : "Storage failed; your wolf was removed from play, but the latest state could not be saved.");
        }
        else if (type == "character_arrive")
            arrive(c, j);
        else if (type == "character_enter" && !c->entityId.empty() && j.string("id") == c->entityId)
        {
            auto entered = Value::object();
            entered.add("type", "entered");
            entered.add("id", c->entityId);
            entered.add("motionSession", c->motionSession);
            c->held.reset();
            send(c, entered);
            sendSnapshot(c);
        }
        else if (!c->entityId.empty())
            system(c, "Leave the world before joining again.");
        else
            ticketLobby(c, false, "This world joins by ticket from central: there are no passwords or characters to choose here.",
                        "ticket_only");
        return true;
    }
    if (type == "auth_logout" || type == "character_leave")
    {
        leaveCharacter(c);
        if (type == "auth_logout")
            c->accountUsername.clear();
        lobby(c, storageReady_, storageReady_ ? "Your character has left the world."
                                              : "Storage failed; the character was removed from play, but the latest state could not be saved.");
        return true;
    }
    if (!c->allowsLocalCredentials())
    {
        lobby(c, false, "Account access is disabled for remote peers. Native transport is unencrypted; connect to loopback on this computer.");
        return true;
    }
    if (!storageReady_)
    {
        lobby(c, false, "Account access is unavailable because world storage is not healthy.");
        return true;
    }
    std::set<std::string> allowed = {"type", "commandId"};
    if (type == "auth_register" || type == "auth_login")
        allowed.insert({"username", "password"});
    else if (type == "character_create")
        allowed.insert({"name", "age", "appearance", "gift", "build", "start", "tie", "warden", "origin", "skipTutorial"});   // Opening questline origin + optional tutorial skip + legacy tie/start.
    else if (type == "character_enter" || type == "character_delete")
        allowed.insert("id");
    for (const auto& [key, v] : j.fields())
        if (!allowed.count(key))
        {
            lobby(c, false, "The account request contains unsupported fields.");
            return true;
        }
    if (!c->entityId.empty())
    {
        if (type == "character_enter" && j.string("id") == c->entityId && accounts_.owns(c->accountUsername, c->entityId))
        {
            auto entered = Value::object();
            entered.add("type", "entered");
            entered.add("id", c->entityId);
            entered.add("motionSession", c->motionSession);
            c->held.reset();
            send(c, entered);
            sendSnapshot(c);
            return true;
        }
        system(c, "Leave the current character before changing account or character selection.");
        return true;
    }
    if (type == "auth_register" || type == "auth_login")
    {
        if (!c->accountUsername.empty())
        {
            lobby(c, false, "Log out before signing into another account.");
            return true;
        }
        if (!authRate_.allow(std::to_string(c->id), clock()))
        {
            lobby(c, false, "Too many account attempts. Wait up to a minute before trying again.");
            return true;
        }
        std::string user;
        const auto* userValue = j.find("username");
        const auto* passwordValue = j.find("password");
        if (!userValue || !passwordValue || !userValue->isString() || !passwordValue->isString() ||
            !accounts::normalizeUsername(userValue->asString(), user) || !accounts::validPassword(passwordValue->asString()))
        {
            lobby(c, false, "Use a 3\xe2\x80\x93" "32 character username starting with a letter (letters, digits, _ or -) and a 12\xe2\x80\x93" "128 byte password without control characters.");
            return true;
        }
        for (const auto& [ticket, pending] : signIns_)
            if (pending.c == c)
            {
                lobby(c, false, "Your last request is still being checked.");
                return true;
            }
        // The password is worked on by the hasher's threads (about 0.2 s, on purpose); the answer comes in a later
        // tick (finishSignIns), and nobody else waits for it.
        const bool registering = type == "auth_register";
        accounts::PasswordJob job;
        if (registering)
        {
            std::string error;
            if (!accounts_.mayRegister(user, error))
            {
                lobby(c, false, error);
                return true;
            }
            job.registering = true;
            job.username = user;
            job.password = passwordValue->asString();
        }
        else
            job = accounts_.signInJob(user, passwordValue->asString());
        job.ticket = ++nextSignIn_;
        signIns_[job.ticket] = {c, registering, user};
        hasher_.submit(std::move(job));
        return true;
    }
    if (c->accountUsername.empty() || !accounts_.exists(c->accountUsername))
    {
        lobby(c, false, "Sign in before managing characters.");
        return true;
    }
    if (type == "character_create")
    {
        // The identity's rules (name, age, look, Gift) are RatwIdentity's, shared with central's ratw_identity (doc 77).
        const std::string name = identity::newName(j.string("name"));
        const double age = identity::age(j);
        Appearance appearance;
        const std::string commandId = j.string("commandId");
        if (name.empty() || age < 0 || !wire::readAppearance(j["appearance"], appearance) || !accounts::validCommandId(commandId))
        {
            lobby(c, false, "Choose a 2\xe2\x80\x93" "24 character name, a whole age from 6\xe2\x80\x93" "99, and a complete valid wolf appearance.");
            return true;
        }
        // The Gift (doc 43): {"tier": "normal" | "gifted" | "quickened", "family": a playable family}; none is Normal.
        std::string tier, family;
        if (!identity::gift(j.find("gift"), tier, family))
        {
            lobby(c, false, "Choose Normal, or Gifted or Quickened with one of the eight Gift families.");
            return true;
        }
        bool warden = false;
        if (const auto* wv = j.find("warden"))
        {
            if (!wv->isBool())
            {
                lobby(c, false, "Invalid Warden Order selection.");
                return true;
            }
            warden = wv->asBool();
            if (warden && tier != "quickened")
            {
                lobby(c, false, "Only Quickened wolves may begin in the Warden Order.");
                return true;
            }
        }
        std::string origin;
        if (const auto* ov = j.find("origin"))
        {
            if (!ov->isString())
            {
                lobby(c, false, "Invalid opening questline selection.");
                return true;
            }
            origin = ov->asString();
            if (!origin.empty())
            {
                const auto* spec = origins::find(origin);
                if (!spec || !origins::matchesTier(*spec, tier, warden))
                {
                    lobby(c, false, "Choose an opening questline that matches your wolf's Gift tier and allegiance.");
                    return true;
                }
            }
        }
        bool skipTutorial = false;
        if (const auto* sv = j.find("skipTutorial"))
        {
            if (!sv->isBool())
            {
                lobby(c, false, "Invalid tutorial skip option.");
                return true;
            }
            skipTutorial = sv->asBool();
        }
        std::string start, tie;
        practice::Build build;
        if (!arrivalChoices(c, j, tier, start, tie, build))
            return true;
        auto canonical = Value::object();
        canonical.add("name", name);
        canonical.add("age", age);
        canonical.add("appearance", wire::appearance(appearance));
        if (tier != "normal")                       // (Only then, so a Normal wolf's print is what it always was.)
        {
            auto gift = Value::object();
            gift.add("tier", tier);
            gift.add("family", family);
            canonical.add("gift", gift);
        }
        if (warden)
            canonical.add("warden", true);
        if (!origin.empty())
            canonical.add("origin", origin);
        if (skipTutorial)
            canonical.add("skipTutorial", true);
        if (!build.grades.empty() || !build.specialty.empty())   // (Likewise: a plain wolf's print is unchanged.)
        {
            auto b = Value::object();
            auto grades = Value::object();
            for (const auto& [attribute, grade] : build.grades)
                grades.add(attribute, grade);
            b.add("grades", grades);
            b.add("specialty", build.specialty);
            canonical.add("build", b);
        }
        if (!start.empty())                         // (Only when named, so an older client's print is unchanged.)
            canonical.add("start", start);
        if (!tie.empty())
            canonical.add("tie", tie);
        if (start.empty())
            start = suggestedStart();
        const std::string print = accounts::fingerprint(json::dump(canonical));
        bool conflict = false;
        const std::string previous = accounts_.createdCharacter(c->accountUsername, commandId, print, conflict);
        if (conflict)
        {
            lobby(c, false, "That creation request ID was already used for different choices.");
            return true;
        }
        if (!previous.empty())
        {
            lobby(c, true, "That character was already saved; no duplicate was created.");
            return true;
        }
        if (accounts_.characters(c->accountUsername).size() >= accounts::CharacterSlots)
        {
            lobby(c, false, "This account already has six characters. Delete one to make room for another.");
            return true;
        }
        NewWolf w;
        w.id = "wolf-" + guid();
        w.name = name;
        w.age = age;
        w.appearance = appearance;
        w.tier = tier;
        w.family = family;
        w.build = build;
        w.start = start;
        w.tie = tie;
        w.origin = origin;
        w.warden = warden;
        w.skipTutorial = skipTutorial;
        w.commandId = commandId;
        w.print = print;
        if (makeWolf(c, w))
            lobby(c, true, "Character saved. Select it to enter the world.");
        return true;
    }
    const std::string id = j.string("id");
    if (!accounts_.owns(c->accountUsername, id) || !characters_.count(id))
    {
        lobby(c, false, "That character is not available on this account.");
        return true;
    }
    if (type == "character_delete")
    {
        for (const auto* other : clients_)
            if (other && other->entityId == id)
            {
                lobby(c, false, "That character is currently in the world. Leave the world before deleting them.");
                return true;
            }
        const std::string name = characters_.at(id).name;
        const auto beforeAccounts = accounts_;
        const auto beforeChar = characters_.at(id);
        if (!accounts_.removeCharacter(c->accountUsername, id))
        {
            lobby(c, false, "That character could not be removed.");
            return true;
        }
        abandonPlayableTutorial(id);
        lingering_.erase(id);
        world_.removePlayer(id);
        profiles_.erase(id);
        characters_.erase(id);
        logEvent("character deleted", id);
        ++revision_;
        save();
        if (!storageReady_)
        {
            accounts_ = beforeAccounts;
            characters_[id] = beforeChar;
            lobby(c, false, "Character deletion could not be saved.");
            return true;
        }
        lobby(c, true, name + " has been deleted.");
        return true;
    }
    enterCharacter(c, id, characters_.at(id).name);
    return true;
}

bool Game::arrivalChoices(Connection* c, const Value& j, const std::string& tier, std::string& start, std::string& tie,
                          practice::Build& build)
{
    // Earned Gift tiers (doc 49, Phase 5): a tier the account hasn't opened is refused, with what it still needs. In
    // ticket mode the tier is the wolf's own, from its ticket (doc 49, 9.1: Gifted for a wolf with a Gift family,
    // Quickened as central made it, only for an account that has Quickened), so nothing waits on this world's standing.
    if (tier != "normal" && !options_.openTiers && !ticketMode())
    {
        const auto record = standing_.find(c->accountUsername);
        const standing::Record r = record == standing_.end() ? standing::Record{} : record->second;
        const bool open = standing::open(r, "gifted") && (tier == "gifted" || standing::open(r, "quickened"));
        if (!open)
        {
            const auto m = measuresOf(c->accountUsername);
            lobby(c, false, standing::lockedMessage(standing::open(r, "gifted") ? tier : "gifted", m, standing::thresholds()));
            return false;
        }
    }
    // The start town (doc 52, 1): any of this world's start towns, the busiest when none is named; refused if it
    // names one the world doesn't offer. A world without start towns starts everyone at its spawn.
    const auto towns = startTowns();
    start.clear();
    if (const auto* given = j.find("start"); given && !(given->isString() && given->asString({}).empty()))
    {
        start = given->isString() ? given->asString({}) : std::string("?");
        if (std::find(towns.begin(), towns.end(), start) == towns.end())
        {
            lobby(c, false, towns.empty() ? "This world has one place to arrive: leave the start town out."
                                          : "Choose one of the start towns to arrive in.");
            return false;
        }
    }
    // The tie (doc 52, 4): legacy story starter; bypassed cleanly when an opening questline origin or skipTutorial is chosen!
    tie = j.find("tie") && j.find("tie")->isString() ? j.string("tie") : std::string();
    const bool usingOriginSystem = (j.find("origin") && j.find("origin")->isString() && !j.string("origin").empty()) ||
                                   (j.find("skipTutorial") && j.find("skipTutorial")->isBool() && j.boolean("skipTutorial"));
    const bool tieRequired = !usingOriginSystem && accounts_.characters(c->accountUsername).empty() &&
                             !newcomers::tieRules().starters.empty() && !options_.tiesOptional;
    if ((j.find("tie") && !j.find("tie")->isString()) || (!tie.empty() && !newcomers::starter(tie)))
    {
        lobby(c, false, "Choose one of the story starters for your tie.");
        return false;
    }
    if (tie.empty() && tieRequired)
    {
        lobby(c, false, "A first wolf takes a tie: choose a story starter that links them to someone here.");
        return false;
    }
    // The build (doc 49, Phase 4): grades and a specialty within the budget; none is a plain wolf with none.
    build = practice::Build{};
    if (const auto* given = j.find("build"))
    {
        std::string why;
        if (!practice::checkBuild(*given, tier, build, why))
        {
            lobby(c, false, why);
            return false;
        }
    }
    return true;
}

bool Game::makeWolf(Connection* c, const NewWolf& w)
{
    // Undone exactly if it fails (no copy of the whole world first: doc 31). The new character has nothing
    // anywhere yet but what is made here.
    const auto beforeAccounts = accounts_;
    const std::string& newId = w.id;
    if (characters_.count(newId) || !accounts_.addCharacter(c->accountUsername, newId, w.commandId, w.print))
    {
        lobby(c, false, "Character ownership could not be allocated; please try again.");
        return false;
    }
    std::string arriveCell;
    Vec2 arriveAt;
    if (!w.origin.empty())
        world_.originArrival(w.origin, newId, arriveCell, arriveAt);
    if (arriveCell.empty() && w.warden && w.tier == "quickened")
        world_.wardenArrival(arriveCell, arriveAt);
    if (arriveCell.empty() && !w.start.empty())
        for (const auto& s : newcomers::rules().starts)
            if (s.id == w.start && !world_.arrivalIn(w.start, arriveCell, arriveAt, s.cell, {s.x, s.y}))
                arriveCell.clear();                 // (No spot will do there: the spawn, as ever.)
    world_.society().setHolder(newId, c->accountUsername);   // (Doc 79, D23: its welcome counted by its account holder.)
    auto& player = arriveCell.empty() ? world_.addPlayer(newId, w.name) : world_.addPlayer(newId, w.name, arriveCell, arriveAt);
    if (!world_.society().account(newId))
    {
        world_.removePlayer(newId);
        accounts_ = beforeAccounts;
        lobby(c, false, "Character creation could not allocate a valid economy account; no character was saved.");
        return false;
    }
    player.age = int(w.age);
    player.lastBirthdayDay = world_.calendarDays();
    player.ageNoticePending = 0;
    player.appearance = w.appearance;
    player.origin = w.origin;
    player.skipTutorial = w.skipTutorial;
    if (const auto* spec = origins::find(w.origin))
    {
        player.background = spec->background;
        if (!spec->background.empty() && profiles_[newId].description.empty())
            profiles_[newId].description = spec->background;
        // Warm starting personal standing (+12) with the origin's matching faction (never forced membership!).
        if (!spec->faction.empty() && !(w.warden && w.tier == "quickened"))
            player.factionStanding[spec->faction] = spec->startingStanding;
        // Every fresh wolf starts with basic non-weapon travel gear — except Street Thief playing the opening tutorial,
        // who physically loots their starting kit out of Pip's Syndicate Stash Crate in Space 1 (and receives it on Skip).
        const bool deferredTutorialKit =
            ((w.origin == "normal_street_thief" || w.origin == "normal_wagon_guard" ||
              w.origin == "gifted_keepers_clerk") && !w.skipTutorial);
        if (!deferredTutorialKit)
        {
            if (world_.society().canCreate(newId, "satchel", 1))
            {
                world_.society().create(newId, "satchel", 1, "starting travel kit");
                player.worn["chest_left"] = "satchel";
            }
            if (world_.society().canCreate(newId, "leg_guards", 1))
            {
                world_.society().create(newId, "leg_guards", 1, "starting travel kit");
                // Earth wolves must keep bare paws on stone/soil to channel Earth combat Gifts!
                if (w.family != "earth")
                    player.worn["paws"] = "leg_guards";
            }
            if (world_.society().canCreate(newId, "meal", 2))
                world_.society().create(newId, "meal", 2, "starting travel kit");
            if (w.tier != "normal" && w.family == "water")
            {
                if (world_.society().canCreate(newId, "waterskin", 1))
                    world_.society().create(newId, "waterskin", 1, "starting travel kit");
                if (world_.society().canCreate(newId, "water", 2))
                    world_.society().create(newId, "water", 2, "starting travel kit");
            }
        }
    }
    World::applyBuild(player, w.build);
    if (auto& person = personOf(c->accountUsername); person.firstCharacter.empty())
        person.firstCharacter = newId;              // (The account's first wolf: doc 52's newcomers.)
    if (w.tier != "normal" && !w.family.empty())   // (A ticket's wolf may have a family and arrive Normal: doc 77, Q12.)
        world_.giveGift(newId, w.family, w.tier == "quickened");
    if (w.warden && w.tier == "quickened")
    {
        player.wardenOrder = true;
        player.factionAffiliation = "warden_order";
        player.factionStanding["warden_order"] = 25.0;
        if (world_.society().canCreate(newId, "warden_cloak", 1))
        {
            world_.society().create(newId, "warden_cloak", 1, "warden order issue");
            player.worn["back"] = "warden_cloak";
        }
        player.titles.push_back(StoryTitle{"Warden", "realm", "warden_order", "warden_order", world_.calendarDays(), -1.0});
    }
    player.speakingColor = int(characters_.size() * 9) % 32;
    characters_[player.id] = player;
    world_.removePlayer(newId);
    logEvent("character created", newId);
    record(Accounts | Economy | Character, newId);
    if (!storageReady_)
    {
        characters_.erase(newId);
        accounts_ = beforeAccounts;
        lobby(c, false, "Character creation could not be saved. No character was acknowledged.");
        return false;
    }
    if (!w.tie.empty())                         // (Seeking at once: a mentor may be found while they finish up.)
        startTie(newId, c->accountUsername, w.tie, w.start, characters_[newId].cellId);
    return true;
}

void Game::login(Connection* c, const Value& j)
{
    if (!options_.devIdentity)
    {
        lobby(c, false, "Development identity entry is disabled. Register or sign in to a local account.");
        return;
    }
    if (!storageReady_)
    {
        lobby(c, false, "World storage is unavailable.");
        return;
    }
    if (!c->entityId.empty())
        return;
    const std::string id = lowerAscii(j.string("id", "ash"));
    if (id.size() < 2 || id.size() > 32)
    {
        system(c, "Development identity must be 2\xe2\x80\x93" "32 letters, digits, hyphens or underscores.");
        return;
    }
    for (char ch : id)
        if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '-' && ch != '_')
        {
            system(c, "Invalid development identity.");
            return;
        }
    std::string name = mind::trim(mind::left(j.string("name", id), 32));
    if (name.empty())
        name = id;
    name = names::capitalised(name);                // (Always a capital, as a created character's.)
    enterCharacter(c, "player-" + id, name, id);
}

// --------------------------------------------------------------------------- The world, twenty times a second

void Game::setSpeed(double speed)
{
    speedMax_ = false;
    speed_ = std::isfinite(speed) ? std::clamp(speed, 1.0, MaxSpeed) : 1.0;
}

void Game::setSpeedMax(bool on)
{
    speedMax_ = on;
    if (on)
        speed_ = MaxSpeed;                          // (Until the host measures the uncapped speed.)
}

void Game::setMeasuredSpeed(double speed)
{
    // Only while uncapped: with anyone connected the cap holds (connect() set it back).
    if (uncapped() && std::isfinite(speed) && speed >= 1)
        speed_ = speed;
}

void Game::tick(double dt)
{
    perf::Scope timed(meter_, perf::TickOther);
    // Fast-forward (setSpeed): the world's time is `dt`, real time `real`; what goes to the clients goes once a real
    // twentieth of a second.
    const double real = dt / speed_;
    frameDebt_ += 1 / speed_;
    const bool frame = frameDebt_ >= 1 - 1e-9;
    if (frame)
        frameDebt_ = std::max(0.0, frameDebt_ - 1);
    keepOwnership(real);
    std::map<std::string, std::string> beforeCells;
    {
        perf::Scope world(meter_, perf::World);
        tickCinematics();
        for (auto* c : clients_)
            if (const auto* e = world_.entity(c->entityId))
            {
                beforeCells[e->id] = e->cellId;
                // Newly opened and resumed scenes hold any pending input before the simulation advances.
                if (cinematicLocks(e->id)) world_.holdForScene(e->id);
            }
        tickStoryScenes(dt);
        tickStoryWorld(dt);
        world_.tick(dt);
    }
    if (!storiesWatchingRegions_.empty())
        for (const auto* client : clients_) observeStoryTile(client->entityId);
    if (meter_)
    {
        const auto& last = world_.tickProfile().last;
        meter_->note("streaming=" + perf::fixed(last[0]) + " schedules=" + perf::fixed(last[1]) + " movement=" +
                     perf::fixed(last[2]) + " separation=" + perf::fixed(last[3]) + " views=" + perf::fixed(last[4]));
    }
    ++revision_;
    mind_.poll();                                   // NPC Mind answers that have arrived.
    ambient(real);                                  // (Voices look for something to say by real time.)
    barks(real);
    reactions(real);
    dialogueTick(real);                             // (The dialogue window's conversations: doc 83.)
    sermons(real);
    // What happened to players that no action of theirs answered (a bandit's blow, a caravan arriving...). A notice can
    // tell of coins the tick moved (an escort's pay as its wagon comes in, a courier's at the letter's hand-over, a
    // camp's bounty and found cargo, a purse robbed): then the economy and the roads are journalled first and each notice
    // waits for that record, as a command's reply does, so a player is told only what a crash can't take back. Only
    // then: a fight's lines and the like move nothing, and the record costs about half a millisecond on DEV (the
    // repair's check). Either way a notice waits behind anything of its player's still waiting for the journal, so a
    // later tick's line never overtakes an earlier one's. A notice of a crime (a theft or a blow seen, a player carried to
    // the gaol) waits the same way for the crime's record, so a crash never takes back an incident a player was told they
    // saw (and could report) nor a custody they were told of (doc 79, Phase 6 merged, checked).
    bool moved = false, crime = false;
    if (auto notices = world_.takeNotices(&moved, &crime); !notices.empty())
    {
        const bool journal = store_ && store_->journal() && storageReady_;
        const auto before = journalSeq_;
        if (journal && (moved || crime))
            record((moved ? Economy | Roads : 0u) | (crime ? Crime : 0u));   // (One record for this tick's notices.)
        const auto covered = journalSeq_ != before ? journalSeq_ : 0;
        for (const auto& [who, words] : notices)
            if (auto* c = clientOf(who))
            {
                beginHolding(c);
                heldFor_ = covered;                 // (0: behind what of theirs is waiting, else at once: endHolding.)
                system(c, words);
                endHolding();
            }
    }
    // The faucet door's log (doc 79, D16: logged, never refused): a reason no faucet group knows, once a day each.
    for (const auto& line : world_.society().takeDoorNotes())
        note("warn", "RATW_FAUCET " + line + " (staged payers topped up by " + std::to_string(world_.society().stagedTopUps()) +
                         "p in all)");
    for (const auto& [id, cell] : beforeCells)
        if (const auto* e = world_.entity(id); e && e->cellId != cell)
        {
            followTransition(id, cell);
            payToll(id);                              // Into a Hold's claimed place (doc 32, 5.5).
        }
    for (auto& [id, until] : typingExpiry_)
        if (until <= world_.time())
            if (auto* e = world_.entity(id))
                e->typing = false;
    companionTick(dt);                              // Residents travelling with a party (doc 32, Phase 3).
    partyTick(dt);
    refreshSocialViews(real);
    tendPeople(real);                               // Played time (doc 50).
    tendNewcomers(real);                            // Start towns' counts; newcomers no longer new (doc 52).
    tendTies(real);                                 // Ties offered to mentors, made, lapsing (doc 52, 4).
    tendLetters(dt);                                // The courier's arrivals; letters collected at inns (doc 55).
    chapterTick(dt);
    factionTick(dt);
    estateTick(dt);
    campTick(dt);
    projectTick(dt);                                // (Town projects: doc 57, 4.)
    storylineTick(dt);                              // (Storylines' places, chains, idle tales: doc 58.)
    storyWatchTick(real);                           // (What the live stories watch: the calendar, the weather; doc 85, Phase 8.)
    landmarkTick(real);                             // (First-visit landmark discovery & downwind scent pulls.)
    tutorialTick(real);                             // (Instanced playable opening tutorial scenes & guard patrols.)
    tendStorytellers(dt);                           // (Visitors, the kept log, credits: doc 58.)
    holdTick(dt);
    refreshChapterViews(real);
    refreshLabels(real);
    snapshotAccumulator_ += real;
    // Small observer-filtered poses at simulation cadence; full snapshots five times a second, and at once on a
    // change of cell.
    if (frame)
    {
        perf::Scope motion(meter_, perf::Motion);
        std::vector<Connection*> framed, arrived;
        for (auto* c : clients_)
            if (const auto* e = world_.entity(c->entityId))
            {
                if (c->motionCell != e->cellId)
                    arrived.push_back(c);
                framed.push_back(c);
            }
        if (!arrived.empty())
        {
            // Into a new cell: its snapshot first, all at once on the pool (a new cell's comes with its tiles).
            perf::Scope view(meter_, perf::Views);
            sendSnapshots(arrived);
        }
        // Each player's frame reads the world and writes only its own client's state: all at once on the pool.
        world_.prepareReading();
        ++frameTick_;
        const auto frameFor = [&](Connection* c) {
            const auto* e = world_.entity(c->entityId);
            // Far wolves in one frame of four for each client (by a phase of its own, so the full ones spread out).
            auto frame = motion::frame(world_, e->id, (frameTick_ + c->id) % 4 == 0);
            stampFrame(c, frame, e->cellId);
            c->motion(frame);
        };
        if (pool_)
            pool_->run(framed.size(), [&](std::size_t i) { frameFor(framed[i]); });
        else
            for (auto* c : framed)
                frameFor(c);
    }
    saveAccumulator_ += real;
    if (snapshotAccumulator_ >= 0.2)
    {
        snapshotAccumulator_ = 0;
        movementSounds();
        updateMovementModes();
        releaseLingering();
        tendFightScenes();
        tendWorkScenes();                           // (Working together is a scene: doc 53.)
        tendHowls();                                // (Choruses closing: doc 51, Phase 6.)
    }
    // A quarter of the clients' snapshots in each tick (by a phase fixed per connection).
    if (frame)
    {
        snapshotPhase_ = (snapshotPhase_ + 1) % SnapshotPhases;
        perf::Scope views(meter_, perf::Views);
        std::vector<Connection*> sending;
        for (auto* c : clients_)
            if (!c->entityId.empty() && c->id % SnapshotPhases == snapshotPhase_)
                sending.push_back(c);
        sendSnapshots(sending);
        for (auto* c : sending)
            if (auto* e = world_.entity(c->entityId))
                e->transitioned = false;
    }
    watchReleases(real);
    watchMaintenance(real);                         // (After the notifications are read.)
    applyDmActions(real);
    watchStoryAlerts(real);
    feedWatch(real);
    runSpawns(dt);
    makeResidents();
    if (prefetching && (prefetchAccumulator_ += dt) >= 1)
    {
        prefetchAccumulator_ = 0;
        prefetcher().Want(world_.cellsSoonNeeded());
    }
    if (streamedBuild_ && (streamLogAccumulator_ += real) >= 60)
    {
        streamLogAccumulator_ = 0;
        note("info", "RATW_STREAM loaded=" + std::to_string(world_.loadedCells()) + " of " + std::to_string(world_.cells().size()) +
                         " cells; " + std::to_string(prefetcher().HitCount()) + " loads found ready");
    }
    if (saveSoonIn_ >= 0 && (saveSoonIn_ -= real) < 0)
    {
        // (A snapshot still being written takes nothing new: this save is taken as soon as it is done, not at the next
        // round one: doc 85, Phase 7.)
        if (snapshotBusy())
            saveSoonIn_ = 0.25;
        else
        {
            snapshotSaveAccumulator_ = 0;
            autosave();
        }
    }
    flushStoryEvents(real);
    dispatchSceneRequests();
    if (saveAccumulator_ >= AutosaveSeconds)
    {
        saveAccumulator_ = 0;
        consolidate();
        social_.tick(now());
        afterSocial();
    }
    if ((snapshotSaveAccumulator_ += real) >= SnapshotSeconds)
    {
        snapshotSaveAccumulator_ = 0;
        autosave();
    }
    finishSignIns();
    if (ticketMode() && clock() - keysCheckedAt_ >= 10)
    {
        keysCheckedAt_ = clock();                   // (Central's keys, if the world agent has fetched new ones.)
        std::string trouble;
        reloadCentralKeys(trouble);
    }
    {
        perf::Scope timed(meter_, perf::Saves);
        reapSnapshot(false);
        trimStored();
        releaseCommitted();
    }
    if (storageReady_ && director_.enabled())
    {
        std::set<std::string> online;
        for (auto* c : clients_)
            if (!c->entityId.empty())
                online.insert(c->entityId);
        director_.tick(real, world_, characters_, online, operatorActivity_, revision_,
                       [this] {
                           // (The checkpoint journals what moved first, with the bridge's receipts: a failed save after
                           // that record is Journalled once the record is written, Pending while it isn't: Phase 9's
                           // second repair, never "it stands" for a record a crash could still lose.)
                           ++revision_;
                           world_.society().setReport(world_.prosperityReport());   // (A grant or band in the report saved now.)
                           const auto seq = journalSeq_;
                           journalDirector_ = true;
                           save();
                           journalDirector_ = false;
                           if (storageReady_)
                               return int(director::Bridge::Committed);
                           if (journalSeq_ == seq)
                               return int(director::Bridge::NotCommitted);
                           auto* writer = store_ ? store_->journal() : nullptr;
                           if (writer)
                               writer->flush();             // (Bounded: it returns at the first failed write.)
                           return writer && writer->committed() >= journalSeq_ ? int(director::Bridge::Journalled)
                                                                               : int(director::Bridge::Pending);
                       },
                       [this](const std::set<std::string>& targets, const std::string& text) {
                           for (auto* c : clients_)
                               if (targets.count(c->entityId))
                                   system(c, text);
                       });
    }
}

void Game::movementSounds()
{
    // Audio awareness is separate from map identification: an unseen wolf may be heard without its ID, name or place.
    // Who hears what is worked out for every listener at once (on the pool: doc 31, Phase 4), and told here.
    std::vector<Connection*> listeners;
    for (auto* c : clients_)
    {
        if (c->entityId.empty() || !world_.entity(c->entityId))
            continue;
        const auto prior = lastMovementSound_.find(c->entityId);
        if (prior == lastMovementSound_.end() || world_.time() - prior->second >= 3.0)
            listeners.push_back(c);
    }
    std::vector<double> loudest(listeners.size(), 0);
    world_.prepareReading();
    const auto hear = [&](std::size_t i) {
        const auto& listener = listeners[i]->entityId;
        const auto* me = world_.entity(listener);
        const double range = world_.sightRange(*me);
        const auto screen = world_.screenOf(*me);
        double best = 0;
        for (const Entity* e : world_.entitiesIn(me->cellId))   // (Footsteps carry within the cell: of those not shown.)
            if (!e->npc && e->id != listener && e->cellId == me->cellId && !world_.shown(*me, *e, range, screen))
                best = std::max(best, world_.movementAudibility(listener, e->id));
        loudest[i] = best;
    };
    if (pool_)
        pool_->run(listeners.size(), hear);
    else
        for (std::size_t i = 0; i < listeners.size(); ++i)
            hear(i);
    for (std::size_t i = 0; i < listeners.size(); ++i)
    {
        const double best = loudest[i];
        if (best <= 0)
            continue;
        auto e = Value::object();
        e.add("type", "system");
        e.add("speaker", "Sound");
        e.add("text", best < 0.5 ? "You catch faint pawsteps nearby." : "You hear pawsteps nearby.");
        e.add("anonymous", true);
        e.add("sequence", sequence_++);
        e.add("color", 7);
        send(listeners[i], e);
        lastMovementSound_[listeners[i]->entityId] = world_.time();
    }
}

void Game::stampFrame(Connection* c, Value& root, const std::string& cell)
{
    if (c->motionCell != cell)
    {
        c->motionCell = cell;
        ++c->motionGeneration;
    }
    root.set("motionSession", c->motionSession);
    root.set("cellGeneration", c->motionGeneration);
    root.set("revision", revision_);
    const auto* self = world_.entity(c->entityId);
    root.set("mode", int(c->movementMode));
    root.set("inputAck", self ? double(self->inputSeq) : 0.0);
    root.set("poseAck", self ? double(self->poseSeq) : 0.0);
}

// Snapshots for several clients at once: what a view would change done first, here, so the views themselves only
// read and can be built at once on the pool (doc 31, Phase 4): each observer's memory, the cell index, each client's
// kept rows, the notices.
Value Game::storesView(const std::string& cellId) const
{
    // Whose they are (the household, by its first two names) and what is in them.
    auto list = Value::array();
    const auto spots = world_.homeStoreSpots().find(cellId);
    if (spots == world_.homeStoreSpots().end())
        return list;
    std::vector<std::string> household;
    for (const auto& [id, life] : world_.society().state().residents)
        if (life.homeCell == cellId)
            if (const auto* e = world_.entity(id))
                household.push_back(e->name);
    std::string owner = household.empty() ? std::string("No one's") : household[0];
    if (household.size() == 2)
        owner += " and " + household[1];
    else if (household.size() > 2)
        owner += " and " + std::to_string(household.size() - 1) + " others";
    if (!household.empty())
        owner += "'s";
    for (const auto& [kind, spot] : spots->second)
    {
        const auto* account = world_.society().account(Society::homeStore(cellId, kind));
        std::string contents;
        if (account)
            for (const auto& [item, count] : account->stock)
                if (count > 0)
                    contents += (contents.empty() ? "" : ", ") + std::to_string(count) + " " +
                                (item == "meal" ? count == 1 ? "meal" : "meals" : item == "herbs" ? "herbs" : item + (count == 1 ? "" : "s"));
        auto o = Value::object();
        o.add("id", Society::homeStore(cellId, kind));
        o.add("kind", kind);
        o.add("x", spot.x);
        o.add("y", spot.y);
        o.add("owner", owner);
        o.add("contents", contents.empty() ? std::string("empty") : contents);
        list.push(o);
    }
    return list;
}

// Build a spectator's camera on the game thread. Loading a remote cell must never mutate
// streaming state on the snapshot workers or add to the character's exploration memory.
json::Value Game::viewerScene(const std::string& viewer, SceneFrames* batch)
{
    auto scene = cinematicView(viewer);
    if (!scene.isObject()) return scene;
    // Dialogue and the speaker's portrait can be heard off-camera. Their map position is private to the shot.
    if (auto* speaker = scene.find("speaker"))
        for (const char* field : {"x", "y", "cell"}) speaker->erase(field);
    const auto camera = scene.object("camera");
    const bool filmed = camera.isObject();
    const auto* watcher = static_cast<const World&>(world_).entity(viewer);
    const auto cellId = filmed ? camera.string("cell") : watcher ? watcher->cellId : std::string{};
    const auto* cell = world_.cell(cellId);
    const int cx = int(camera.number("x")), cy = int(camera.number("y"));
    const Vec2 eye = filmed ? Vec2{cx + .5, cy + .5} : watcher ? watcher->position : Vec2{};
    auto frame = Value{};
    if (filmed && cell && cx >= 0 && cx < cell->width && cy >= 0 && cy < cell->height &&
        (cell->loaded || world_.ensureLoaded(cellId).ok))
    {
        const auto key = std::make_tuple(cellId, cx, cy);
        if (batch && batch->count(key)) frame = batch->at(key);
        else
        {
            const int width = std::min(cell->width, 17), height = std::min(cell->height, 13);
            const int left = std::clamp(cx - width / 2, 0, cell->width - width);
            const int top = std::clamp(cy - height / 2, 0, cell->height - height);
            auto rows = Value::array();
            for (int y = top; y < top + height; ++y)
            {
                std::string row;
                for (int x = left; x < left + width; ++x)
                {
                    const auto* tile = cell->tile(x, y);
                    row += tile && world_.lineOfSight(cellId, eye, {x + .5, y + .5}) ? tile->glyph : ' ';
                }
                rows.push(row);
            }
            frame = Value::object();
            frame.add("cell", cellId); frame.add("name", cell->name);
            frame.add("x", left); frame.add("y", top); frame.add("width", width); frame.add("height", height);
            frame.add("rows", std::move(rows));
            if (batch) batch->emplace(key, frame);
        }
        scene.add("frame", frame);
    }
    auto cast = Value::array(), suppressed = Value::array();
    for (const auto& actor : scene.array("actors"))
    {
        // Suppress the ordinary sprite even when its private projected position is around a corner.
        suppressed.push(actor.string("id"));
        const Vec2 at{actor.number("x"), actor.number("y")};
        if (actor.string("cell") != cellId || !cell || !watcher) continue;
        if (filmed)
        {
            if (!frame.isObject() || at.x < frame.number("x") || at.y < frame.number("y") ||
                at.x >= frame.number("x") + frame.number("width") || at.y >= frame.number("y") + frame.number("height")) continue;
        }
        else if (!world_.onScreen(*watcher, at)) continue;
        if (world_.lineOfSight(cellId, eye, at)) cast.push(actor);
    }
    scene.set("actors", std::move(cast));
    scene.add("suppressedActors", std::move(suppressed));
    return scene;
}

void Game::sendSnapshots(const std::vector<Connection*>& sending)
{
    std::vector<Value> scenes;
    scenes.reserve(sending.size());
    SceneFrames frames;
    for (const auto* c : sending) scenes.push_back(viewerScene(c->entityId, &frames));
    std::vector<std::string> due;
    for (auto* c : sending)
        if (!c->entityId.empty())
            due.push_back(c->entityId);
    {
        perf::Scope sight(meter_, perf::Sight);
        world_.prepareViews(due);
        for (auto* c : sending)
        {
            auto* e = world_.entity(c->entityId);
            if (e && e->ageNoticePending > 0)
            {
                system(c, "A birthday has passed. You are now " + std::to_string(e->age) + " years old (" +
                              std::to_string(e->ageNoticePending) + " year" + (e->ageNoticePending == 1 ? "" : "s") +
                              " gained). Your character sheet reflects annual growth and age-related changes.");
                e->ageNoticePending = 0;
            }
            cellRows_[c];
        }
        world_.observeAll(due);
    }
    world_.ensureTradePoints();                     // (Doc 79, 5.1: on this thread, never the pool's.)
    world_.prepareReading();
    batching_ = true;
    if (pool_)
        pool_->run(sending.size(), [&](std::size_t i) { sendSnapshot(sending[i], &scenes[i]); });
    else
        for (std::size_t i = 0; i < sending.size(); ++i)
            sendSnapshot(sending[i], &scenes[i]);
    batching_ = false;
}

void Game::sendSnapshot(Connection* c, const Value* preparedScene)
{
    const auto id = c->entityId;
    if (!world_.entity(id))
        return;
    auto scene = preparedScene ? *preparedScene : viewerScene(id);
    const auto view = world_.snapshot(id, false, !batching_);
    auto root = Value::object();
    root.add("time", view.time);
    root.add("revision", revision_);
    stampFrame(c, root, view.cell.id);
    auto self = wire::entity(*world_.entity(id), view.time);
    if (const auto* portrait = portraitOf(id))
    {
        self.set("artwork", portrait->id);           // The owner sees their own at once, and how it stands.
        self.set("artworkStatus", portrait->status);
    }
    {
        // The account's social standing (doc 49): its characters' social XP together, the level it makes, and where
        // that level began and the next begins, for the bar. (Read only: views are built in parallel.)
        const long long xp = socialXp(id);
        const int level = practice::levelFor(xp);
        self.set("socialXp", double(xp));
        self.set("socialXpLevel", double(practice::xpFor(level)));
        self.set("socialXpNext", double(practice::xpFor(level + 1)));
    }
    if (const auto view = socialViews_.find(id); view != socialViews_.end())
        self.set("social", view->second);             // Scene, stars, Stories, title (doc 32, Part 1).
    if (const auto view = chapterViews_.find(id); view != chapterViews_.end())
        self.set("chapter", view->second);            // Their Chapter (doc 32, Part 3).
    if (auto tie = tieView(id); !tie.isNull())
        self.set("tie", std::move(tie));              // Their tie: the starter, the other, the marker (doc 52, 4).
    if (auto place = placeView(id); !place.isNull())
        self.set("place", std::move(place));          // A place to let, where they stand (doc 32, 5.2).
    if (auto camp = campView(id); !camp.isNull())
        self.set("camp", std::move(camp));            // Their Chapter's ground, where they stand (doc 32, 5.3).
    self.set("socialLevel", socialLevel(id));
    if (const auto tiers = tiersViews_.find(accounts_.ownerOf(id)); tiers != tiersViews_.end())
        self.set("tiers", tiers->second);           // The account's earned Gift tiers (doc 49, Phase 5).
    const auto hurtSenses = injury::effects(view.self.injuries);     // (Injuries, doc 38.)
    self.set("hearing", view.self.hearing * view.self.earHealth * hurtSenses.hearing * ageHearingFactor(view.self) * (1.0 + 0.75 * view.self.hearingSkill / 100.0));
    self.set("sneakSkill", view.self.sneakSkill);
    self.set("hearingSkill", view.self.hearingSkill);
    self.set("vision", view.self.vision * view.self.eyeHealth * hurtSenses.vision * ageVisionFactor(view.self));
    self.set("smell", view.self.smell * view.self.noseHealth * hurtSenses.smell * (1.0 + 0.75 * view.self.scentSkill / 100.0));
    if (const double masked = view.self.scentMaskedUntil - world_.time(); masked > 0)
        self.set("scentMasked", masked);           // Masking oil (doc 35): seconds its scent stays hidden.
    self.set("scentSkill", view.self.scentSkill);
    self.set("noseHealth", view.self.noseHealth);
    wire::practiceView(self, view.self, now());     // Attributes and skills, with their caps (doc 49).
    wire::privatePace(self, *world_.entity(id));
    const auto* purse = world_.society().account(id);
    self.set("cash", purse ? purse->cash : 0);
    // Crime and law: what the watch wants of this wolf, and how long they are held, if they are.
    if (const auto* w = world_.warrantFor(id))
    {
        auto wanted = Value::object();
        std::string charges;
        for (const auto& inc : world_.crime().incidents)
            if (std::find(w->incidents.begin(), w->incidents.end(), inc.id) != w->incidents.end())
                charges += (charges.empty() ? "" : ", ") + inc.kind;
        wanted.add("town", w->town);
        wanted.add("fine", w->fine);
        wanted.add("owed", world_.owedBy(*w));
        wanted.add("charges", charges);
        self.set("wanted", wanted);
    }
    if (const auto* held = world_.custodyOf(id))
    {
        auto custody = Value::object();
        custody.add("seconds", std::max(0.0, (held->until - world_.calendarDays()) * calendar::SecondsPerDay));
        custody.add("cell", held->cell);
        self.set("custody", custody);
    }
    // What a client walking its own wolf needs to walk it as the server would (doc 31, Phase 3): its speed on flat
    // ground at the pace it can keep, and how much the weather where it stands slows it.
    if (const auto* me = world_.entity(id))
    {
        self.set("walkSpeed", paceSpeed(*me));
        // What it carries (doc 35, 1.2): pounds against what is comfortable, and what the load costs.
        const auto load = world_.loadOf(*me);
        auto l = Value::object();
        l.add("carried", std::round(load.carried * 10) / 10);
        l.add("comfortable", std::round(load.comfortable * 10) / 10);
        l.add("state", load.state);
        l.add("pace", load.pace);
        l.add("drain", std::round(load.drain * 100) / 100);
        self.set("load", l);
        self.set("sightRange", world_.sightRange(*me));    // (For a client shading the terrain itself.)
        int acuteMod = 0;
        for (const auto& inj : me->injuries)
            if (inj.kind == "acute" && injury::severityNow(inj) >= 2)
                ++acuteMod;
        const bool isInjured = acuteMod >= 2 || injury::effects(me->injuries).slowWalk || me->speedCap < 0.75;
        const double effCap = isInjured ? std::min(me->speedCap, 0.5) : std::clamp(me->speedCap, 0.2, 1.0);
        self.set("moveFactor", world_.environmentAt(me->cellId, me->position).movement * effCap);
        if (isInjured)
        {
            self.set("injured", true);
            self.set("speedCap", effCap);
        }
    }
    // Health and being Downed (doc 33): how hurt, how long they have, whether they can get up by themselves today.
    if (const auto* me = world_.entity(id))
    {
        self.set("health", std::round(100 - me->hurt));
        self.set("fightingSkill", std::round(me->fightingSkill));   // Their own, grown by fighting (doc 49).
        if (!me->mouth.empty())
            self.set("mouth", me->mouth);
        // What is worn (doc 35): slot to item id, and each piece of jewellery as [spot, item id]; names are in the inventory.
        if (!me->worn.empty())
        {
            auto worn = Value::object();
            for (const auto& [slot, item] : me->worn)
                worn.add(slot, item);
            self.set("worn", std::move(worn));
        }
        if (!me->jewellery.empty())
        {
            auto jewellery = Value::array();
            for (const auto& [spot, item] : me->jewellery)
            {
                auto piece = Value::array();
                piece.push(spot);
                piece.push(item);
                jewellery.push(std::move(piece));
            }
            self.set("jewellery", std::move(jewellery));
        }
        if (me->dungeonMaster && devConsoleAllowed())
            self.set("dungeonMaster", true);       // The Dev Console is theirs (RatwGameDev.cpp).
        if (isHost(c))
            self.set("host", true);                // A community world's host: the host's console (doc 77, 3.2).
        if (me->noPvp)
            self.set("noPvp", true);               // Auto-decline fights with players (doc 40).
        if (me->noHuntPartners)
            self.set("noHuntPartners", true);      // (Doc 53: missing means on.)
        if (me->noWorkPartners)
            self.set("noWorkPartners", true);
        if (world_.trainingGround(me->cellId))
            self.set("trainingGround", true);       // (Practise at the post: doc 53, 5.)
        if (!me->witnessed.empty())
        {
            // Quickened partners whose magic this wolf saw (doc 53, 4), as it knows them, for the Wardens' menu.
            auto seen = Value::array();
            for (const auto& [wolf, day] : me->witnessed)
            {
                auto row = Value::object();
                row.add("id", wolf);
                row.add("name", names::capitalised(labelFor(id, wolf)));
                row.add("told", me->toldWardens.count(wolf) > 0);
                seen.push(row);
            }
            self.set("witnessed", seen);
        }
        if (world_.keepingWatch(id))
            self.set("keepingWatch", true);         // (Keep watch, doc 53, 4.)
        // Well-groomed (doc 55, 7): by whom, whether at half, how long it lasts; and a grooming asked of this wolf.
        if (const double f = world_.groomedFactor(*me); f > 0)
        {
            auto o = Value::object();
            o.add("by", me->groomedBy == id ? std::string("yourself") : names::capitalised(labelFor(id, me->groomedBy)));
            o.add("half", me->groomHalf);
            o.add("hours", std::round((me->groomedUntil - world_.calendarDays()) * 24 * 10) / 10);
            o.add("scent", me->groomScentUntil > world_.calendarDays());
            self.set("groomed", o);
        }
        // Loans (doc 55, 8): a loan offered to this wolf, and what it has borrowed and lent.
        if (const auto lend = lendOffers_.find(id); lend != lendOffers_.end() && lend->second.until > world_.time())
        {
            auto o = Value::object();
            o.add("from", lend->second.from);
            o.add("name", names::capitalised(labelFor(id, lend->second.from)));
            o.add("what", goodsWords(lend->second.item, lend->second.quantity, 0));
            o.add("days", lend->second.days);
            o.add("left", std::ceil(lend->second.until - world_.time()));
            self.set("lendOffer", o);
        }
        {
            auto loans = Value::array();
            for (const auto& l : loans_)
                if (l.borrower == id || l.lender == id)
                {
                    auto o = Value::object();
                    o.add("id", l.id);
                    o.add("borrowed", l.borrower == id);
                    o.add("who", names::capitalised(labelFor(id, l.borrower == id ? l.lender : l.borrower)));
                    o.add("what", goodsWords(l.item, l.quantity, 0));
                    o.add("days", std::round((l.due - world_.calendarDays()) * 10) / 10);
                    loans.push(o);
                }
            if (!loans.items().empty())
                self.set("loans", loans);
        }
        // A common room (doc 54, 1): one is in it, its company while resting, and whether one performs.
        if (const auto lodging = lodgingView(id); !lodging.isNull())
            self.set("lodging", lodging);           // (Beds, nights and one's lodging: doc 54, 4.)
        if (!boardNear(id).empty())
            self.set("nearBoard", true);            // (Read the board: doc 54, 2.)
        if (const auto stall = stallSelf(id); !stall.isNull())
            self.set("stall", stall);               // (One's market stall, one within reach, or a spot to rent: doc 54, 3.)
        if (archiveKeeperHere(me->cellId))
        {
            auto archive = Value::object();          // (A keeper of records here: archive work, doc 54, 7.)
            const auto task = archiveTasks_.find(id);
            archive.add("task", task == archiveTasks_.end() ? std::string() : task->second.kind);
            archive.add("pay", double(archivePay(me->cellId)));   // (A task's pay, for its button.)
            if (task != archiveTasks_.end() && task->second.kind == "copy")
                archive.add("copied", std::round(std::min(1., (world_.time() - task->second.begun) / 300) * 100));
            self.set("archive", archive);
        }
        if (const auto open = unfinishedView(id); !open.items().empty())
            self.set("unfinished", open);           // (Open threads, never a nag: doc 56, 9.)
        if (const auto journal = journalView(id); !journal.items().empty())
            self.set("journal", journal);           // (Storylines and tales: doc 58, 2.)
        if (const auto tracked = trackedView(id); !tracked.isNull())
            self.set("tracked", tracked);
        // Every accepted job has its own map destination. Keep the id and words together so several jobs can be
        // distinguished on the minimap; an escort follows its wagon once it has left the departure market.
        auto missionMarks = Value::array();
        for (const auto& k : world_.roads().contracts)
        {
            if (k.status != "taken" || k.taker != id)
                continue;
            std::string where;
            double x = 0, y = 0;
            if (k.kind == "escort")
            {
                if (const auto* from = world_.roadMarket(k.from); from)
                    where = from->market, x = from->marketX, y = from->marketY;
                for (const auto& wagon : world_.roads().caravans)
                    if (wagon.kind == "wagon" && wagon.to == k.town && (k.from.empty() || wagon.from == k.from) &&
                        wagon.status == "travelling" && !wagon.cell.empty() &&
                        std::find(wagon.escorts.begin(), wagon.escorts.end(), id) != wagon.escorts.end())
                    {
                        where = wagon.cell, x = wagon.x, y = wagon.y;
                        break;
                    }
            }
            else if (k.kind == "courier")
            {
                if (const auto* recipient = world_.entity(k.target); recipient)
                    where = recipient->cellId, x = recipient->position.x, y = recipient->position.y;
            }
            else if (k.kind == "bounty")
                for (const auto& camp : world_.roads().camps)
                    if (camp.id == k.target && camp.active)
                    {
                        where = camp.cell;
                        if (camp.x >= 0 && camp.y >= 0) x = camp.x, y = camp.y;
                        else if (const auto* place = world_.cell(where)) x = place->width / 2.0, y = place->height / 2.0;
                    }
            if (where.empty()) continue;
            auto mark = Value::object();
            mark.add("id", k.id); mark.add("kind", k.kind); mark.add("title", k.detail);
            mark.add("cell", where); mark.add("x", x); mark.add("y", y);
            if (const auto* place = world_.cell(where)) mark.add("worldX", place->worldX), mark.add("worldY", place->worldY);
            missionMarks.push(mark);
        }
        auto activeFactionMissions = Value::array();
        for (const auto& m : factions_.missions())
        {
            if (m.state != "taken" || m.taker != id) continue;
            const auto* officialEnt = world_.entity(m.official);
            const auto* recipientEnt = world_.entity(m.kind == "message" ? m.to : m.official);
            std::string where;
            double mx = 0.0, my = 0.0;
            if ((m.kind == "patrol" || m.kind == "survey" || m.kind == "scent_sweep" || m.kind == "cache_drop") && !m.readyToTurnIn)
            {
                if (const auto* lm = !m.landmark.empty() ? world_.landmark(m.landmark) : nullptr)
                    where = lm->cellId, mx = lm->x, my = lm->y;
                else if (const auto* place = world_.cell(m.cell))
                    where = m.cell, mx = place->width / 2.0, my = place->height / 2.0;
            }
            else if (m.kind == "guard")
            {
                where = m.cell;
                if (officialEnt) mx = officialEnt->position.x, my = officialEnt->position.y;
            }
            else if (recipientEnt)
            {
                where = recipientEnt->cellId;
                mx = recipientEnt->position.x;
                my = recipientEnt->position.y;
            }
            if (!where.empty())
            {
                auto mark = Value::object();
                mark.add("id", m.id); mark.add("kind", m.kind); mark.add("title", missionWords(m, id));
                mark.add("cell", where); mark.add("x", mx); mark.add("y", my);
                if (const auto* place = world_.cell(where)) mark.add("worldX", place->worldX), mark.add("worldY", place->worldY);
                missionMarks.push(mark);
            }
            auto fm = Value::object();
            const auto* fac = factions_.find(m.faction);
            const bool nearTurnIn = recipientEnt && recipientEnt->cellId == me->cellId &&
                                    std::hypot(recipientEnt->position.x - me->position.x, recipientEnt->position.y - me->position.y) <=
                                        ((m.kind == "deliver" || m.kind == "message") ? 4.0 : 8.5) &&
                                    world_.visionClarity(id, recipientEnt->id) > 0;
            bool hasGoods = true;
            if (m.kind == "deliver")
            {
                const auto* purse = world_.society().account(id);
                hasGoods = purse && Society::stock(*purse, m.item) >= m.quantity;
            }
            const bool canTurnIn = nearTurnIn && (m.kind == "message" || (m.kind == "deliver" && hasGoods) || (m.kind != "guard" && m.kind != "deliver" && m.readyToTurnIn));
            fm.add("id", m.id);
            fm.add("faction", m.faction);
            fm.add("factionName", fac ? fac->name : m.faction);
            fm.add("kind", m.kind);
            fm.add("category", m.category);
            fm.add("title", m.title.empty() ? missionWords(m, id) : m.title);
            fm.add("tier", m.tier);
            fm.add("tierName", m.tier == 1 ? "Known" : m.tier == 2 ? "Trusted" : "Sworn");
            fm.add("place", m.place);
            fm.add("progress", m.progress);
            fm.add("targetCount", m.targetCount);
            fm.add("readyToTurnIn", m.readyToTurnIn);
            fm.add("progressText", missionProgressWords(m, id));
            fm.add("official", m.kind == "message" ? m.to : m.official);
            fm.add("officialName", names::capitalised(labelFor(id, m.kind == "message" ? m.to : m.official)));
            fm.add("canTurnIn", canTurnIn);
            fm.add("coins", double(m.coins));
            fm.add("standing", m.standing);
            activeFactionMissions.push(fm);
        }
        self.set("missions", missionMarks);
        if (activeFactionMissions.size() > 0)
            self.set("activeFactionMissions", activeFactionMissions);
        if (auto teller = storytellerSelf(id); teller.has("state") || teller.boolean("canApply") || teller.has("calls"))
            self.set("storyteller", teller);       // (Standing, tales, calls to answer: doc 58; nothing when there's nothing.)
        if (!projects_.all().empty())
        {
            if (const auto* here = projectAt(id))
                self.set("project", projectView(id, *here, true));   // (A town project's site: doc 57, 4.)
            if (const auto town = world_.communityOf(me->cellId); !town.empty())
                if (auto list = projectsView(id, town); !list.items().empty())
                    self.set("townProjects", list);  // (The town's projects, for its board.)
        }
        if (const auto nicknames = nicknamesView(id); !nicknames.items().empty())
            self.set("nicknames", nicknames);       // (What residents call them, and who first did: doc 56, 4.)
        if (const auto titles = titlesView(*me); !titles.items().empty())
            self.set("titles", titles);             // (The titles stories named them by: doc 86, C4.)
        if (me->titlesHidden)
            self.set("titlesHidden", true);
        if (const auto festival = festivalSelf(id); !festival.isNull())
            self.set("festival", festival);         // (A festival today or soon: its programme, and what one does now: doc 54, 6.)
        if (const auto table = tableSelf(id); !table.isNull())
            self.set("table", table);               // (A game at a table, one to watch, or a table to play at: doc 54, 5.)
        if (innCells_.count(me->cellId))
        {
            self.set("commonRoom", true);
            self.set("company", std::round(world_.companyFactor(*me) * 100) / 100);
        }
        if (performers_.count(id))
            self.set("performing", performers_.at(id).kind);
        if (me->fedUntil > world_.calendarDays())
            self.set("fedHours", std::round((me->fedUntil - world_.calendarDays()) * 24 * 10) / 10);   // (Fed: doc 55, 6.)
        if (const auto ask = groomOffers_.find(id); ask != groomOffers_.end() && ask->second.until > world_.time())
        {
            auto o = Value::object();
            o.add("from", ask->second.from);
            o.add("name", names::capitalised(labelFor(id, ask->second.from)));
            o.add("left", std::ceil(ask->second.until - world_.time()));
            self.set("groomOffer", o);
        }
        // A gift offered to this wolf (doc 55, 3): by whom, what, how long it has to answer.
        if (const auto offer = giveOffers_.find(id); offer != giveOffers_.end() && offer->second.until > world_.time())
        {
            auto o = Value::object();
            o.add("from", offer->second.from);
            o.add("name", names::capitalised(labelFor(id, offer->second.from)));
            o.add("what", goodsWords(offer->second.item, offer->second.quantity, offer->second.coins));
            o.add("left", std::ceil(offer->second.until - world_.time()));
            self.set("giveOffer", o);
        }
        // The work one is in with others (doc 53, 2.2): what, who in which role, each one's rate, beats so far.
        if (const auto* joint = world_.jointOf(id))
        {
            auto o = Value::object();
            const auto* act = together::activity(joint->kind);
            o.add("kind", joint->kind);
            o.add("name", act ? act->name : joint->kind);
            o.add("rate", std::round(world_.workRate(id) * 100) / 100);
            auto members = Value::array();
            for (const auto& m : joint->members)
            {
                auto row = Value::object();
                row.add("id", m.id);
                row.add("name", m.id == id ? std::string("you") : names::capitalised(labelFor(id, m.id)));
                std::string words = m.role;
                if (act)
                    for (const auto& r : act->roles)
                        if (r.id == m.role)
                            words = m.id == id ? r.yours : r.words;
                if (m.watch)
                    words = m.id == id ? "keep watch" : "keeps watch";   // (Doc 53, 4.)
                if (m.giftUntil > world_.time())
                    if (const auto* g = gifts::ability(m.gift))
                        words += " · " + g->name;
                row.add("role", words);
                row.add("beats", m.beats);
                members.push(row);
            }
            o.add("members", members);
            // Farm work: whose it is, and how long until the next spell is counted.
            if (act && act->byBeat())
            {
                o.add("farmer", names::capitalised(labelFor(id, joint->target)));
                o.add("nextBeat", std::max(0., std::round(joint->nextBeat - world_.time())));
            }
            self.set("work", o);
        }
        // One's share of one's last hunt, for the end card's Give my share (doc 53, 1.5).
        if (const auto* share = world_.huntShareOf(id))
        {
            auto o = Value::object();
            auto goods = Value::array();
            for (const auto& [kind, n] : share->goods)
                goods.push(std::to_string(n) + " " + Society::itemName(kind));
            o.add("goods", goods);
            auto hunters = Value::array();
            for (const auto& h : share->hunters)
            {
                auto row = Value::object();
                row.add("id", h);
                row.add("name", names::capitalised(labelFor(id, h)));
                hunters.push(row);
            }
            o.add("hunters", hunters);
            self.set("huntShare", o);
        }
        if (!me->gift.empty())
        {
            self.set("gift", me->gift);
            self.set("quickened", me->quickened);
            self.set("mana", std::floor(me->mana));
            self.set("manaMax", std::round(battle::manaMax(me->wisdom, true)));
            // Its Gift's ways of working (doc 43), for the character sheet: what each does, and its mana.
            auto work = Value::array();
            for (const auto* a : gifts::abilities(me->gift, me->quickened))
                if (a->work)
                {
                    auto w = Value::object();
                    w.add("id", a->id);
                    w.add("name", a->name);
                    w.add("summary", a->summary);
                    w.add("mana", a->mana);
                    w.add("passive", a->kind == "passive");
                    work.push(std::move(w));
                }
            self.set("giftWork", std::move(work));
            if (me->wardenAttention > 0)
                self.set("wardenAttention", std::round(me->wardenAttention));
            self.set("wardenOrder", World::isSwornWarden(*me));
            self.set("maverick", World::isMaverick(*me));
            if (!me->origin.empty())
                self.set("origin", me->origin);
            if (!me->background.empty())
                self.set("background", me->background);
            if (me->skipTutorial)
                self.set("skipTutorial", true);
            if (!me->factionAffiliation.empty())
                self.set("factionAffiliation", me->factionAffiliation);
            if (!me->factionStanding.empty())
            {
                auto fs = Value::object();
                for (const auto& [fid, val] : me->factionStanding)
                    fs.add(fid, std::round(val));
                self.set("factionStanding", std::move(fs));
            }
            // Nearby Faction Headquarters Official prompt: one-click Missions, Join, or Leave (no slash commands!).
            for (const auto* near : world_.entitiesIn(me->cellId))
                if (near && near->npc && !near->dead && !near->transient &&
                    std::hypot(near->position.x - me->position.x, near->position.y - me->position.y) <= 8.0)
                    if (const std::string fid = officialOf(near->id); !fid.empty())
                    {
                        const auto* fac = factions_.find(fid);
                        auto fc = Value::object();
                        fc.add("factionId", fid);
                        fc.add("factionName", fac ? fac->name : fid);
                        fc.add("npcId", near->id);
                        fc.add("npcName", near->name);
                        const auto sit = me->factionStanding.find(fid);
                        fc.add("standing", sit != me->factionStanding.end() ? std::round(sit->second) : 0.0);
                        const bool isMem = me->factionAffiliation == fid || (fid == "warden_order" && World::isSwornWarden(*me));
                        fc.add("isMember", isMem);
                        fc.add("canJoin", !isMem && fid != "warden_order");
                        fc.add("canLeave", isMem && fid != "warden_order");
                        self.set("factionContact", std::move(fc));
                        break;
                    }
            if (const int heat = world_.maverickTrackingHeat(me->id); heat > 0)
                self.set("maverickHeat", heat);
            if (const auto it = world_.wardenHuntState().custodyOffers.find(me->id);
                it != world_.wardenHuntState().custodyOffers.end() && it->second.second > world_.time())
            {
                auto co = Value::object();
                co.add("from", it->second.first);
                const auto* wEnt = world_.entity(it->second.first);
                co.add("name", wEnt ? labelFor(me->id, it->second.first) : std::string("A sworn Warden"));
                co.add("left", std::max(0.0, it->second.second - world_.time()));
                self.set("custodyOffer", std::move(co));
            }
            if (const auto* mDos = world_.dossierForMaverick(me->id);
                mDos && !mDos->recruitOfferFrom.empty() && mDos->recruitOfferUntil > world_.time())
            {
                auto ro = Value::object();
                ro.add("from", mDos->recruitOfferFrom);
                const auto* wEnt = world_.entity(mDos->recruitOfferFrom);
                ro.add("name", wEnt ? labelFor(me->id, mDos->recruitOfferFrom) : std::string("A sworn Warden"));
                ro.add("left", std::max(0.0, mDos->recruitOfferUntil - world_.time()));
                self.set("candidateshipOffer", std::move(ro));
            }
            if (const auto* arc = world_.outpostArcOf(me->id); arc && arc->state != "done")
            {
                auto a = Value::object();
                a.add("state", arc->state);
                a.add("forcedRpExchanges", arc->forcedRpExchanges);
                a.add("forcedRpNeed", 2);
                a.add("rpPartners", int(arc->rpPartners.size()));
                const bool hasOutpost = world_.cell("warden_outpost_hall") != nullptr;
                a.add("hasOutpost", hasOutpost);
                a.add("outsideHall", !hasOutpost || me->cellId != "warden_outpost_hall");
                self.set("outpostArc", std::move(a));
            }
            if (const auto* dos = world_.activeWardenHunt(me->id))
            {
                auto h = Value::object();
                h.add("id", dos->id);
                h.add("name", dos->knownName.empty() ? std::string("Unknown") : dos->knownName);
                h.add("description", dos->description);
                h.add("giftFamily", dos->giftFamily);
                h.add("lastKnown", dos->lastKnownCellName);
                h.add("direction", dos->lastDirection);
                auto clues = Value::array();
                for (const auto& cl : dos->clues)
                    clues.push(cl.summary);
                h.add("clues", std::move(clues));
                self.set("wardenHunt", std::move(h));
            }
            else if (World::isSwornWarden(*me))
            {
                const bool atOutpost = me->cellId == "warden_outpost_hall" || me->cellId == "w_ridgemere_7_0" ||
                                       world_.cell("warden_outpost_hall") == nullptr;
                if (atOutpost)
                {
                    world_.ensureNpcMaverickFallback();
                    auto board = Value::array();
                    for (const auto& d : world_.openWardenDossiers())
                        if (d.status == "open")
                        {
                            auto o = Value::object();
                            o.add("id", d.id);
                            o.add("name", d.knownName.empty() ? std::string("Unknown") : d.knownName);
                            o.add("description", d.description);
                            o.add("giftFamily", d.giftFamily);
                            o.add("lastKnown", d.lastKnownCellName);
                            o.add("isNpc", d.isNpcMaverick);
                            board.push(std::move(o));
                        }
                    if (board.size() > 0)
                        self.set("wardenBoard", std::move(board));
                }
            }
            const auto partyIds = partyMemberIds(me->id);
            if (const auto* tc = world_.activeTrailCase(me->id, partyIds))
            {
                auto o = Value::object();
                o.add("id", tc->id);
                o.add("kind", tc->kind);
                o.add("title", tc->title);
                o.add("alias", tc->targetAlias);
                o.add("name", tc->nameKnown ? tc->targetName : std::string("Unknown"));
                o.add("scent", tc->scentKnown ? tc->scentSignature : std::string("Unknown — ask a victim or /smell the crime scene"));
                o.add("packSize", tc->packSize);
                o.add("hostile", tc->hostile);
                o.add("hideoutRevealed", tc->hideoutRevealed);
                auto clues = Value::array();
                for (const auto& cl : tc->clues)
                    clues.push(cl.summary);
                o.add("clues", std::move(clues));
                self.set("activeCase", std::move(o));
            }
            else
            {
                world_.ensureTrailCasesSeeded();
                for (const auto* near : world_.entitiesIn(me->cellId))
                    if (near && near->npc && !near->dead && !near->transient &&
                        std::hypot(near->position.x - me->position.x, near->position.y - me->position.y) <= 9.0)
                        if (const auto* openCase = world_.openCaseByVictim(near->id))
                        {
                            auto co = Value::object();
                            co.add("id", openCase->id);
                            co.add("title", openCase->title);
                            co.add("kind", openCase->kind);
                            co.add("victim", near->name);
                            co.add("rewardPennies", openCase->rewardPennies);
                            self.set("caseOffer", std::move(co));
                            break;
                        }
            }
        }
        if (const auto* purse = world_.society().account(id); purse && Society::stockAll(*purse, "sword") > 0)
            self.set("swords", Society::stockAll(*purse, "sword"));   // (Of any kind: doc 35, Part 4.)
        if (me->downedLeft > 0)
        {
            self.set("downedLeft", std::round(me->downedLeft));
            self.set("canStruggle", world_.recoveryAvailable(*me) && me->struggleUntil <= 0);
            self.set("struggling", me->struggleUntil > 0);
        }
        // Rest (doc 38): downings since a full rest, and the rest under way (in a bed, toward a full one).
        if (me->downsSinceRest > 0)
            self.set("downsSinceRest", me->downsSinceRest);
        // Injuries that outlast a fight (doc 38, phases 3 and 4): each as the sheet tells it, and what it does.
        if (!me->injuries.empty())
        {
            auto list = Value::array();
            for (const auto& i : me->injuries)
            {
                auto o = Value::object();
                o.add("id", i.id);
                o.add("kind", i.kind);
                o.add("name", injury::name(i));
                o.add("line", injury::describe(i));
                o.add("does", injury::does(i));
                if (i.kind == "acute")
                {
                    o.add("severity", injury::severityWord(injury::severityNow(i)));
                    o.add("daysLeft", std::round(i.restLeft / 24 * 10) / 10);
                }
                list.push(o);
            }
            self.set("injuries", list);
        }
        if (me->restRun > 0)
        {
            const bool bed = world_.bedIsTheirs(*me);   // (A bed it has a right to: doc 54.)
            auto rest = Value::object();
            rest.add("hours", std::floor((bed ? me->bedRun : me->restRun) * 10) / 10);
            rest.add("bed", bed);
            rest.add("full", battle::FullRestHours);
            rest.add("rate", std::round(world_.restRate(*me) * 100) / 100);
            if (world_.inBed(*me) && !bed)
                rest.add("notYours", true);         // ("Not your bed: a partial rest.")
            if (world_.companyFactor(*me) > 0)
                rest.add("room", true);
            self.set("rest", std::move(rest));
        }
    }
    self.set("names", namesView(id));                 // Their name and aliases (doc 32).
    if (const auto letters = lettersSelf(id); !letters.isNull())
        self.set("letters", letters);              // Unread letters, and those waiting at inns (doc 55).
    // The party (doc 32): its members and where they are, an invitation waiting, a party mate's fight calling.
    if (auto party = partyView(id); !party.isNull())
        self.set("party", std::move(party));
    if (scene.isObject()) self.set("scene", std::move(scene));
    if (auto tv = tutorialView(view.self.id); tv.isObject())
        self.set("tutorial", std::move(tv));
    {
        const double nowT = world_.time();
        const auto pulseIt = scentPulseUntil_.find(view.self.id);
        const double pulseLeft = pulseIt != scentPulseUntil_.end() ? std::max(0.0, pulseIt->second - nowT) : 0.0;
        const auto stillIt = stillSeconds_.find(view.self.id);
        const double stillSecs = stillIt != stillSeconds_.end() ? stillIt->second : 0.0;
        if (pulseLeft > 0.0)
            self.set("scentPulse", pulseLeft);
        if (pulseLeft > 0.0 || stillSecs >= 2.0)
            self.set("scentAttentive", true);
    }
    root.add("self", self);
    auto cell = Value::object();
    cell.add("id", view.cell.id);
    cell.add("name", view.cell.name);
    if (!view.cell.region.empty())
        cell.add("region", view.cell.region);
    cell.add("description", view.cell.description);
    cell.add("width", view.cell.width);
    cell.add("height", view.cell.height);
    // Where the cell lies in the world, in tiles: the client keeps its camera steady across a crossing with it.
    cell.add("x", view.cell.worldX);
    cell.add("y", view.cell.worldY);
    cell.add("z", view.cell.worldZ);
    cell.add("outdoors", view.cell.outdoors);
    cell.add("seasonalWeather", view.cell.seasonalWeather);
    cell.add("weather", weatherName(view.cell.weather));
    cell.add("wind", wire::wind(view.cell.wind));
    cell.add("environment", wire::environment(view.environment));
    {
        // The regional weather (doc 29, phase 7): what it is where the wolf stands, and a coarse grid of the field over
        // the cell for drawing (one sample each 16 tiles: a letter for the kind, a digit 0-9 for the strength).
        auto local = Value::object();
        local.add("kind", weatherName(view.environment.weather));
        local.add("intensity", std::round(view.environment.intensity * 100) / 100);
        cell.add("localWeather", local);
        int cols = 0, rows = 0;
        const auto grid = world_.weatherGrid(view.cell.id, 16, cols, rows);
        if (!grid.empty())
        {
            std::string kinds, amounts;
            for (const auto& s : grid)
            {
                static const char letters[] = {'c', 'r', 'f', 'n', 'o', 's', 'd'};
                const int k = std::clamp(int(s.kind), 0, int(sizeof letters) - 1);
                kinds += letters[k];
                amounts += char('0' + std::clamp(int(std::lround(s.intensity * 9)), 0, 9));
            }
            auto field = Value::object();
            field.add("step", 16);
            field.add("cols", cols);
            field.add("rows", rows);
            field.add("kinds", kinds);
            field.add("amounts", amounts);
            cell.add("weatherField", field);
        }
    }
    {
        // What kind of day it is here (Phase 9): an ordinary one, Marketday, Restday, or a festival and its name.
        const auto plan = world_.dayPlan(world_.communityOf(view.cell.id));
        auto day = Value::object();
        day.add("kind", plan.kind);
        day.add("name", plan.name);
        day.add("foul", plan.foul);
        cell.add("day", day);
    }
    root.add("senses", wire::senses(view));
    // The cell as rows of text, one character a tile: its glyph (a space where the wolf knows nothing, its memory of
    // it where it remembers), whether it is visible now ('2'), remembered ('1') or unknown ('0'), and its height (level
    // ground where unknown; the ground's shape is remembered with it, so the map shades hills and dunes it has seen).
    // Built again only when what the wolf sees or remembers, or the cell, has changed.
    auto& kept = batching_ ? cellRows_.find(c)->second : cellRows_[c];   // (Made beforehand when built in parallel.)
    const auto* source = view.source;
    if (!source || kept.cell != view.cell.id || kept.tiles != source->tiles.data() || kept.visible != view.visibleTiles ||
        kept.remembered != view.rememberedTiles)
    {
        auto rows = Value::array(), visibility = Value::array(), heights = Value::array();
        const int width = view.cell.width;
        const auto& tiles = source ? source->tiles : view.cell.tiles;
        for (int y = 0; y < view.cell.height; ++y)
        {
            std::string row, seen, height;
            row.reserve(std::size_t(width));
            seen.reserve(std::size_t(width));
            height.reserve(std::size_t(width));
            for (int x = 0; x < width; ++x)
            {
                const auto i = std::size_t(y * width + x);
                const bool known = i < tiles.size();
                const bool visible = known && i < view.visibleTiles.size() && view.visibleTiles[i];
                const bool remembered = known && i < view.rememberedTiles.size() && view.rememberedTiles[i];
                const char memoryGlyph = view.memory && i < view.memory->glyphs.size() ? view.memory->glyphs[i] : ' ';
                row += visible ? tiles[i].glyph : remembered ? (source ? memoryGlyph : tiles[i].glyph) : ' ';
                seen += visible ? '2' : remembered ? '1' : '0';
                height += visible || remembered ? wire::heightChar(tiles[i].height) : wire::heightChar(0);
            }
            rows.push(row);
            visibility.push(seen);
            heights.push(height);
        }
        kept.cell = view.cell.id;
        kept.tiles = source ? static_cast<const void*>(source->tiles.data()) : nullptr;
        kept.visible = view.visibleTiles;
        kept.remembered = view.rememberedTiles;
        kept.rows = rows;
        kept.visibility = visibility;
        kept.heights = heights;
    }
    cell.add("rows", kept.rows);
    cell.add("heights", kept.heights);
    if (!c->clientSight)                           // (It works out what it sees itself: Phase 4.6.)
        root.add("visibility", kept.visibility);
    // The ground round the cell, from the cells beside it (doc 70, "Sight across seams"), near an edge: in rows the
    // same way, from the top (Fringe: the band's rows above and below whole, those beside the cell its two ends).
    if (view.fringe && view.fringe->width > 0)
    {
        const auto& f = *view.fringe;
        if (kept.fringe != view.fringe)            // (The world makes it again only when it changes.)
        {
            auto rows = Value::array(), visibility = Value::array(), heights = Value::array();
            const int band = f.width, whole = view.cell.width + 2 * band;
            std::size_t at = 0;
            for (int y = -band; y < view.cell.height + band; ++y)
            {
                const auto length = std::size_t(y < 0 || y >= view.cell.height ? whole : 2 * band);
                std::string height;
                height.reserve(length);
                for (std::size_t k = 0; k < length; ++k)
                    height += wire::heightChar(f.heights[at + k]);
                rows.push(std::string(f.glyphs.begin() + long(at), f.glyphs.begin() + long(at + length)));
                visibility.push(std::string(f.seen.begin() + long(at), f.seen.begin() + long(at + length)));
                heights.push(height);
                at += length;
            }
            kept.fringe = view.fringe;
            kept.fringeRows = rows;
            kept.fringeVisibility = visibility;
            kept.fringeHeights = heights;
        }
        cell.add("fringe", f.width);
        cell.add("fringeRows", kept.fringeRows);
        cell.add("fringeHeights", kept.fringeHeights);
        if (!c->clientSight)
            root.add("fringeVisibility", kept.fringeVisibility);
    }
    else if (kept.fringe)
    {
        kept.fringe.reset();                       // (Far from the edges again: none kept.)
        kept.fringeRows = kept.fringeVisibility = kept.fringeHeights = Value();
    }
    root.add("cell", cell);
    const auto near = [&](const Entity& e) {
        return std::hypot(e.position.x - view.self.position.x, e.position.y - view.self.position.y) <= 3;
    };
    auto entities = Value::array();
    const auto relations = relationsFor(id);
    std::map<std::string, std::string> enemyFactions;
    if (const auto* mine = chapters_.of(id))
    {
        for (const auto& h : mine->hostiles)
            if (h.kind == "faction")
                enemyFactions[h.target.substr(8)] = "hostile to your Chapter" + (h.reason.empty() ? std::string() : ": " + h.reason);
        for (const auto& [fid, f] : factions_.all())
            if (factions_.stanceOf(fid, mine->id, chapterMembers(mine->id)) == "war")
                enemyFactions[fid] = f.name + " is at war with your Chapter";
    }
    // What this wolf calls each one it sees (doc 32): a name it was given, else how they look. Two strangers who look
    // alike are told apart by number, in a fixed order.
    std::map<std::string, std::string> called = strangerNames(id);
    const auto viewerAccount = accountKey(id);
    const bool viewerNew = isNewcomer(viewerAccount);
    const auto knownList = knownWolves_.find(id);
    for (const auto& e : view.entities)
        if (!called.count(e.id))
            called[e.id] = labelFor(id, e.id);
    for (const auto& e : view.entities)
    {
        auto j = wire::entity(e, view.time);
        if (e.id != id)
        {
            j.set("name", names::capitalised(called[e.id]));
            if (options_.hiddenNames && !knowsName(id, e.id))
                j.set("known", false);
        }
        // A newcomer (doc 52, 2): a small mark by the label. A mentor: "mentor" for everyone, and for a newcomer, a mark
        // on the map when they're free to take one (doc 52, 3).
        if (!e.npc)
        {
            const auto account = accountKey(e.id);
            if (isNewcomer(account))
                j.set("nc", true);
            if (const auto person = people_.find(account); person != people_.end() && person->second.mentor.on)
            {
                j.set("mentor", true);
                if (viewerNew && e.id != id && availableMentor(account))
                    j.set("mentorFree", true);
            }
        }
        // A player's status mark, Currently line, walk-up and profile revision (doc 50), only when set.
        if (!e.npc)
            if (const auto p = profiles_.find(e.id); p != profiles_.end())
            {
                if (const auto mark = people::rules().statusMarks.find(p->second.status); mark != people::rules().statusMarks.end())
                    j.set("rp", mark->second);
                if (!p->second.currently.empty())
                    j.set("currently", veilFor(id, p->second.currently));
                if (p->second.walkup)
                    j.set("walkup", true);
                if (p->second.revision > 0)
                    j.set("prev", p->second.revision);
            }
        // Known wolves (doc 50, 5): a note kept on them, and a profile changed since this wolf last read it.
        if (e.id != id && knownList != knownWolves_.end())
            if (const auto k = knownList->second.find(e.id); k != knownList->second.end())
            {
                if (!k->second.note.empty())
                    j.set("noted", true);
                if (!e.npc)
                    if (const auto p = profiles_.find(e.id); p != profiles_.end() && p->second.revision > k->second.readRevision)
                        j.set("unread", true);
            }
        // A friend who shares their character with this one: their handle, under their label (doc 50, 4).
        if (!e.npc && e.id != id)
            if (const auto handle = sharedHandle(viewerAccount, e.id); !handle.empty())
                j.set("handle", handle);
        // Who they are to this wolf (doc 32): a party mate, a Chapter mate, or hostile (and why). Bandits always are.
        if (relations.mates.count(e.id))
            j.set("rel", "party");
        else if (relations.chapterMates.count(e.id))
        {
            j.set("rel", "chapter");
            j.set("colour", relations.colour);
        }
        else if (!e.dead && e.downedLeft <= 0.0 && e.npc && factions_.memberOf(e.id) && enemyFactions.count(factions_.memberOf(e.id)->first))
        {
            j.set("rel", "hostile");                  // A faction at war with their Chapter, or marked hostile by it (doc 32, 2.4).
            j.set("why", enemyFactions.at(factions_.memberOf(e.id)->first));
        }
        else if (const auto found = relations.hostile.find(e.id); !e.dead && e.downedLeft <= 0.0 && found != relations.hostile.end())
        {
            j.set("rel", "hostile");
            j.set("why", found->second);
        }
        else if (!e.dead && e.downedLeft <= 0.0 && e.transient && world_.hostile(e.id))
        {
            j.set("rel", "hostile");
            j.set("why", world_.storyFoeOf(e.id) ? "a foe" : "bandit");   // (Doc 86, C10: a story's foe is no bandit.)
        }
        if (!e.npc)
            if (const auto portrait = visiblePortrait(e.id, id); !portrait.empty())
                j.set("artwork", portrait);         // Approved portraits only (doc 29, phase 9).
        if (e.groomedUntil > world_.calendarDays() && !e.groomHalf)
            j.set("groomed", true);                 // "Freshly groomed", to anyone who looks (doc 55, 7).
        if (auto gear = gearView(e); !gear.items().empty())
            j.set("gear", std::move(gear));         // Armour and weapons, plain to see (doc 35): the card's little doll.
        auto actions = Value::array();
        auto words = Value::object();                // Plain words for the actions that carry an id (the wheel's).
        actions.push("inspect");
        if (e.transient)
        {
            // Folk of the road: a caravan is only to be looked at; bandits are paid off or fought.
            if (world_.hostile(e.id))
            {
                j.set("hostile", true);
                if (world_.banditDemand(view.self.id) > 0)
                    actions.push("pay");
                if (std::hypot(e.position.x - view.self.position.x, e.position.y - view.self.position.y) <= battle::StartReach)
                    actions.push("attack");
            }
        }
        else if (e.npc)
        {
            // What they do, for the In Sight list: their post's title, or the trade they were written with.
            if (const auto* post = world_.society().jobOf(e.id); post && !post->title.empty())
                j.set("work", post->title);
            else if (const auto* spec = world_.society().spec(e.id); spec && !spec->workLabel.empty() && spec->workLabel != "-")
                j.set("work", spec->workLabel);
            actions.push("talk");
            if (world_.society().merchant(e.id))
                actions.push("trade");
            // Crime and law: a close resident can be robbed or struck (never killed: they are beaten down); the
            // watch takes reports, and fines from the wanted.
            const auto* post = world_.society().jobOf(e.id);
            const bool guard = post && post->role == "guard";
            const bool reach = std::hypot(e.position.x - view.self.position.x, e.position.y - view.self.position.y) <= 2;
            if (!e.dead && reach && e.state != "beaten down" && e.downedLeft <= 0)
            {
                actions.push("steal");
                if (e.age >= battle::YoungestFighter)
                    actions.push("attack");             // Never a youngster (doc 33: they don't fight; they run).
            }
            if (guard && near(e) && !e.dead)
            {
                actions.push("report");
                if (world_.warrantFor(view.self.id))
                    actions.push("pay fine");
            }
            // Residents who might travel with the party (doc 32, Phase 3), and orders for those who do.
            if (near(e) && !parties_.of(e.id))
                if (const auto* mine = parties_.of(view.self.id); (!mine || mine->leader == view.self.id) && whyNotJoin(e.id).empty())
                {
                    actions.push("ask to join");
                    actions.push("hire for " + std::to_string(wageFor(e.id)) + "p a day");
                }
            if (const auto* c = parties_.companion(e.id); c && parties_.together(view.self.id, e.id))
            {
                actions.push(c->waiting ? "follow me" : "wait here");
                actions.push("go home");
                actions.push("dismiss");
            }
            // Merchants know what work is going in town (contracts), and a player can take it on from them.
            if (world_.society().merchant(e.id) && near(e))
            {
                const auto work = world_.contractsNear(view.self.id);
                if (!work.empty())
                    actions.push("ask for work");
                for (std::size_t i = 0; i < work.size() && i < 3; ++i)
                {
                    // Its words on the wheel, never its id ("take k460"): what the work is, and what it pays.
                    actions.push("offer " + work[i]->id);
                    words.set("offer " + work[i]->id, "Ask about: " + (work[i]->detail.size() > 60 ? json::utf8Prefix(work[i]->detail, 57) + "..." : work[i]->detail) +
                                                          (work[i]->reward ? " (" + std::to_string(work[i]->reward) + "p)" : std::string()));
                }
            }
            // Ask to learn their trade: close by, a master with no apprentice, and not already learning one.
            if (const auto* job = world_.society().jobOf(e.id);
                job && job->role != "guard" && !e.dead && world_.society().state().careers.positions.at(job->id).apprentice.empty() &&
                !world_.society().apprenticedTo(view.self.id) && near(e))
                actions.push("apprentice");
        }
        // Fights (doc 33): a player close by may be challenged; anyone lying Downed close by (out of a fight) tended.
        const double apart = std::hypot(e.position.x - view.self.position.x, e.position.y - view.self.position.y);
        if (!e.npc && e.id != view.self.id && !e.dead && e.downedLeft <= 0 && apart <= battle::StartReach && !e.noPvp)
            actions.push("challenge");               // (Not one who auto-declines fights with players.)
        // Introductions (doc 32): to anyone close who doesn't know this wolf's name, by any of its names.
        if (options_.hiddenNames && e.id != view.self.id && !e.transient && !e.dead && apart <= 6 && !knowsName(e.id, view.self.id))
        {
            actions.push("introduce");
            if (const auto found = aliases_.find(view.self.id); found != aliases_.end())
                for (const auto& alias : found->second)
                    actions.push("introduce as " + alias);
        }
        // A faction's officials (doc 32, Part 4): missions for solo wolves & Chapters; Chapter standing/reports/tithes.
        if (e.npc && near(e))
            if (const auto factionId = officialOf(e.id); !factionId.empty())
            {
                actions.push("ask for missions");
                if (chapters_.of(view.self.id))
                {
                    if (const auto* head = chapters_.member(view.self.id); head && head->rank == chapter::RankHead)
                    {
                        if (chapters_.of(view.self.id)->level >= 3)
                            actions.push("propose a treaty");
                        if (chapters_.of(view.self.id)->level >= 5)
                            actions.push("ask to be recognised as a House");
                    }
                    actions.push("ask about our standing");
                    actions.push("pay for a report (" + std::to_string(reportFee(view.self.id)) + "p)");
                    actions.push("give a tithe (" + std::to_string(titheFee(view.self.id)) + "p)");
                    if (!factions_.stillCounted(factionId, chapters_.of(view.self.id)->id).empty())
                        actions.push("tell of an expulsion");
                }
            }
        // A letter taken in the dialogue window is handed over in words (doc 83, Phase 2): its recipient's wheel says so.
        if (e.npc && near(e))
            for (const auto& k : world_.roads().contracts)
                if (k.kind == "courier" && k.status == "taken" && k.byHand && k.taker == view.self.id && k.target == e.id)
                {
                    actions.push("hand over " + k.id);
                    words.set("hand over " + k.id, "Hand over the letter");
                }
        for (const auto& m : factions_.missions())
            if (m.state == "taken" && m.taker == view.self.id && m.kind != "guard" && (m.kind == "message" ? m.to : m.official) == e.id && near(e))
            {
                if (m.kind == "message" || m.kind == "deliver" || m.readyToTurnIn)
                {
                    actions.push("deliver " + m.id);
                    words.set("deliver " + m.id,
                              m.kind == "message"   ? std::string("Deliver the dispatch")
                              : m.kind == "deliver" ? "Deliver " + std::to_string(std::max(1, m.quantity)) + " " + itemLabel(view.self.id, m.item)
                                                    : "Report: " + (m.title.empty() ? m.kind : m.title));
                }
            }
        // Sworn residents (doc 32, Phase 9): asked of a resident by an Officer of a Hall; settled at the Hold.
        if (e.npc && near(e))
            if (const auto* member = chapters_.member(view.self.id); member && member->rank <= chapter::RankOfficer)
            {
                const auto* mine = chapters_.of(view.self.id);
                if (mine->sworn.count(e.id))
                {
                    if (!mine->claimCell.empty())
                        actions.push("settle at the Hold");
                }
                else if (mine->level >= 4 && world_.society().resident(e.id) && !e.transient)
                    actions.push("ask to swear to the Chapter");
            }
        // Chapters (doc 32, Part 3): an Officer invites players, and marks anyone hostile to the Chapter.
        if (e.id != view.self.id)
            if (const auto* member = chapters_.member(view.self.id); member && member->rank <= chapter::RankOfficer)
            {
                if (!e.npc && !chapters_.of(e.id))
                    actions.push("invite to chapter");
                if (!relations.chapterMates.count(e.id))
                {
                    bool marked = false;
                    for (const auto& h : chapters_.of(view.self.id)->hostiles)
                        marked |= h.target == e.id;
                    actions.push(marked ? "unmark hostile" : "mark hostile");
                }
            }
        // Guests of a Chapter's rented place (doc 32, 5.2): an Officer inside lets a wolf come and go.
        if (!e.npc && e.id != view.self.id && !relations.chapterMates.count(e.id))
            if (const auto* lease = estates_.lease(view.self.cellId); lease && chapters_.of(view.self.id) &&
                                                                     chapters_.of(view.self.id)->id == lease->chapter &&
                                                                     chapters_.member(view.self.id)->rank <= chapter::RankOfficer)
                actions.push(lease->guests.count(e.id) ? "no longer let in" : "let in");
        // Parties (doc 32): any player in sight may be invited, by one in no party or who leads theirs.
        // Also allow inviting an active starting-quest companion (e.g. Pip) via the exact same Party -> Invite wheel!
        bool tutorialPartner = false;
        if (const auto tit = tutorials_.find(view.self.id); tit != tutorials_.end() && tit->second.partnerId == e.id)
            tutorialPartner = true;
        if ((!e.npc || tutorialPartner) && e.id != view.self.id && !relations.mates.count(e.id))
            if (const auto* mine = parties_.of(view.self.id); !mine || mine->leader == view.self.id)
                actions.push("invite");
        if (e.id != view.self.id && !e.dead && e.downedLeft > 0 && apart <= 2 && !world_.inBattle(e.id))
            actions.push("tend");
        // A Warden of the Order (doc 53, 4): one who has seen a Quickened partner's magic may tell of it, or vouch.
        if (e.npc && apart <= 3 && !view.self.witnessed.empty())
            if (const auto* order = factions_.memberOf(e.id); order && order->first == "warden_order")
            {
                actions.push("tell the wardens");
                actions.push("vouch to the wardens");
            }
        // Lodging (doc 54, 4): ask a resident with a home for its spare bed, if one has none yet.
        if (e.npc && !e.dead && apart <= 3 && !lodgingOf(view.self.id))
            if (const auto* life = world_.society().resident(e.id); life && !life->homeCell.empty())
                actions.push("ask to lodge");
        // Giving (doc 55, 3): to any wolf within 2 tiles, both out of a fight; lending, to a player.
        if (e.id != view.self.id && !e.dead && apart <= 2 && !world_.inBattle(view.self.id) && !world_.inBattle(e.id) && !e.transient)
        {
            actions.push("give");
            if (!e.npc)
                actions.push("lend");
        }
        // Residents' troubles (doc 57, 3): what this wolf may do about one it has heard of, beside whoever can help.
        troubleActions(view.self, e, apart, actions);
        // Training grounds (doc 53, 5): Ask to spar of a resident trainer there.
        if (e.npc && apart <= battle::StartReach && !world_.inBattle(view.self.id) && world_.trainer(e.id) && !world_.inBattle(e.id))
            actions.push("ask to spar");
        // Warden Order cat-and-mouse Maverick hunt actions (Outpost dossiers, questioning NPCs, offering Candidateship/custody).
        if (World::isSwornWarden(view.self) && !world_.inBattle(view.self.id) && !e.dead)
        {
            if (e.npc && e.id == "rm_warden_marshal" && apart <= 8)
                actions.push("warden dossiers");
            if (e.npc && !e.transient && apart <= 8 && world_.activeWardenHunt(view.self.id))
                actions.push("ask about rumors");
            if (!e.npc && e.id != view.self.id && apart <= 10 && World::isMaverick(e))
            {
                actions.push("offer candidateship");
                actions.push("offer custody");
            }
            if (e.npc && e.transient && e.quickened && !World::isSwornWarden(e) && apart <= 10)
                actions.push("offer candidateship");
        }
        // Social & scent cat-and-mouse NPC investigation actions (taking cases from victims, questioning locals, confronting/parleying quarry).
        if (!world_.inBattle(view.self.id) && !e.dead)
        {
            const auto partyIds = partyMemberIds(view.self.id);
            if (const auto* tc = world_.activeTrailCase(view.self.id, partyIds))
            {
                if (e.npc && !e.transient && apart <= 8)
                    actions.push("ask about case");
                if (e.npc && apart <= 10 && world_.trailCaseOfQuarry(e.id) == tc)
                {
                    actions.push("confront quarry");
                    if (tc->hostile)
                        actions.push("parley quarry");
                }
            }
            else if (e.npc && !e.transient && apart <= 8 && world_.openCaseByVictim(e.id))
            {
                actions.push("take case");
            }
        }
        // Farm work (doc 53, 2.6): Help with the harvest (or the threshing) of a farmer at work at its post, near.
        if (e.npc && apart <= together::rules().lendTiles && !world_.inBattle(view.self.id))
            if (const auto* act = world_.residentWorkAt(e.id))
                if (const auto* mine = world_.jointOf(view.self.id); !mine || mine->target != e.id)
                    actions.push(act->verb);
        // Doc 86, SQ3: Lend a paw to a resident at their own post (no farm work or bench), near.
        if (e.npc && apart <= together::rules().lendTiles && !world_.inBattle(view.self.id) && world_.besideWorkAt(e.id))
            if (const auto* mine = world_.jointOf(view.self.id); !mine || mine->target != e.id)
                actions.push("lend a paw");
        // Working together (doc 53, 2.3): Lend a paw to a wolf at work; Ask to lend a paw of one near, while at work.
        if (!e.npc && e.id != view.self.id)
        {
            if (world_.mayLend(view.self.id, e.id))
                actions.push("lend a paw");
            else if (world_.atWork(view.self.id) && !world_.atWork(e.id) && !world_.inBattle(e.id) && apart <= together::rules().lendTiles &&
                     !blocked(view.self.id, e.id))
                actions.push("ask to lend a paw");
        }
        // Vouching (doc 52, 7): a resident that trusts and likes this wolf enough to take its word for someone.
        if (e.npc && !e.dead)
            if (const auto* bond = world_.bonds().find(e.id, view.self.id);
                bond && bond->trust >= newcomers::rules().vouching.trust && bond->affinity >= newcomers::rules().vouching.liking)
                actions.push("vouch");
        if (e.downedLeft > 0)
            j.set("downed", true);
        if (e.cellId != view.self.cellId)
        {
            actions = Value::array();               // Past a seam (doc 80): on the screen, to be looked at only.
            actions.push("inspect");
        }
        j.set("actions", actions);
        if (words.size())
            j.set("words", words);
        entities.push(j);
    }
    root.add("entities", entities);
    auto doors = Value::array();
    for (const auto& d : view.doors)
    {
        auto j = Value::object();
        j.add("id", d.id);
        j.add("name", d.name);
        j.add("x", d.position.x);
        j.add("y", d.position.y);
        j.add("open", d.open);
        j.add("locked", d.locked);
        j.add("portal", d.portal);
        auto actions = Value::array();
        for (const auto& a : world_.actions(id, d.id))
            actions.push(a);
        j.add("actions", actions);
        doors.push(j);
    }
    root.add("doors", doors);
    auto map = Value::array();
    for (const auto& m : view.worldMap)
        map.push(wire::mapCell(m));
    root.add("worldMap", map);
    auto travelMap = Value::array();
    for (const auto& m : world_.travelMap(id))
        travelMap.push(wire::mapCell(m, false));
    root.add("travelMap", travelMap);
    root.add("travel", wire::travel(world_.travelState(id)));
    // Fights (doc 33): the arena, for a fighter or a watcher; the red squares, for anyone who can see one; and a
    // challenge waiting for an answer.
    if (const auto* fight = world_.battleOf(id) ? world_.battleOf(id) : world_.watching(id))
        root.add("battle", battleView(*fight, id));
    if (auto fights = fightsInView(view.self); fights.size() > 0)
        root.add("fights", fights);
    // Things lying on the ground nearby (a sword knocked loose in a fight).
    {
        auto lying = Value::array();
        for (const auto& g : world_.groundItems())
            if (g.cellId == view.self.cellId && world_.onScreen(view.self, {g.x, g.y}))   // (All on the screen: doc 80.)
            {
                auto o = Value::object();
                o.add("id", g.id);
                o.add("item", g.item);
                o.add("x", g.x);
                o.add("y", g.y);
                o.add("near", std::hypot(g.x - view.self.position.x, g.y - view.self.position.y) <= 1.8);
                lying.push(o);
            }
        if (lying.size() > 0)
            root.add("ground", lying);
    }
    if (const auto* challenge = world_.challengeTo(id))
        if (const auto* from = world_.entity(challenge->from))
        {
            auto o = Value::object();
            o.add("from", from->id);
            o.add("name", names::capitalised(labelFor(id, from->id)));
            o.add("left", std::max(0.0, challenge->until - world_.time()));
            o.add("terms", challenge->terms);
            // The challenger's lines and veils on injury and death (doc 50, 2): they inform; consent is the rules' already.
            if (const auto p = profiles_.find(from->id); p != profiles_.end())
            {
                auto limits = Value::object();
                for (const char* flag : {"injury", "death"})
                    if (const auto a = p->second.consent.find(flag); a != p->second.consent.end())
                        limits.add(flag, a->second);
                if (limits.size() > 0)
                    o.add("limits", limits);
            }
            root.add("challenge", o);
        }
    root.add("structures", structuresView(id, view.cell.id));   // Camps, Halls and Holds here (doc 32, 5.7).
    root.add("stores", storesView(view.cell.id));                // A home's larder, chest, wardrobe and woodpile (doc 36).
    if (const auto cts = world_.containersIn(view.cell.id); !cts.empty())
    {
        auto arr = Value::array();
        for (const auto* ct : cts)
        {
            auto o = Value::object();
            o.add("id", ct->id);
            o.add("name", ct->name);
            o.add("kind", ct->kind);
            o.add("description", ct->description);
            o.add("x", ct->x);
            o.add("y", ct->y);
            o.add("locked", ct->locked);
            auto itemsArr = Value::array();
            for (const auto& [iid, qty] : ct->items)
            {
                auto it = Value::object();
                const auto* cat = items::good(iid);
                it.add("id", iid);
                it.add("name", cat && !cat->name.empty() ? cat->name : iid);
                it.add("description", cat ? cat->desc : std::string{});
                it.add("count", qty);
                if (const auto* w = items::wearable(iid))
                    it.add("slot", w->slot);
                itemsArr.push(std::move(it));
            }
            o.add("items", std::move(itemsArr));
            arr.push(std::move(o));
        }
        root.add("containers", std::move(arr));
    }
    root.add("boards", boardsView(view.cell.id));                // The town's notice board (doc 54, 2).
    root.add("stalls", stallsView(view.cell.id));                // Players' market stalls (doc 54, 3).
    root.add("isometric", view.isometric);
    root.add("connection", options_.connectionLabel);
    root.add("dialogueProvider", mind_.label());
    auto inventory = Value::array();
    const auto item = [&](const char* itemId, const char* name, const char* icon, const char* description, bool equipped, int quantity) {
        auto i = Value::object();
        i.add("id", itemId);
        i.add("name", name);
        i.add("icon", icon);
        i.add("description", description);
        i.add("equipped", equipped);
        i.add("quantity", quantity);
        if (const auto smell = scentOfItem(id, id, itemId); !smell.empty())
            i.add("scent", smell);                  // (Meals and herbs too: doc 55.)
        inventory.push(i);
    };
    const auto tutIt = tutorials_.find(id);
    const bool awaitingStashSatchel =
        tutIt != tutorials_.end() &&
        (tutIt->second.origin == "normal_street_thief" || tutIt->second.origin == "normal_wagon_guard" ||
         tutIt->second.origin == "gifted_keepers_clerk") &&
        !tutIt->second.kitTaken;
    const bool hasRealSatchel = purse && Society::stock(*purse, "satchel") > 0;
    if (!hasRealSatchel && !awaitingStashSatchel)
        item("starter_satchel", "Shoulder satchel", "bag", "A small travel bag made for a wolf's shoulders.", true, 1);
    if (purse)
    {
        const int herbs = Society::stock(*purse, "herbs"), meals = Society::stock(*purse, "meal");
        if (herbs > 0)
            item("herbs", "Cooking herbs", "herb", "Finite ingredients. Sell to a trader who needs supplies.", false, herbs);
        if (meals > 0)
            item("meal", "Prepared meal", "food", "Consume one to restore 10 stamina. Cooking uses real ingredients.", false, meals);
        const auto* self = world_.entity(id);
        if (const int swords = Society::stock(*purse, "sword"); swords > 0)
        {
            item("sword", "Dull bronze sword", "weapon",
                 "A cast-bronze bit-sword, carried in the jaws: a Basic blade. In a fight it reaches two tiles and cuts harder "
                 "than a bite, but tires you more.",
                 self && World::swordHeld(*self) == "sword", swords);
            inventory.items().back().add("blade", true);      // (Any blade may be taken up: doc 47.)
            inventory.items().back().add("tier", items::tierName(1));
        }
        // Wearables (doc 35): where each can go, and how many are worn.
        for (const auto& [itemId, quantity] : purse->stock)
            if (const auto* piece = quantity > 0 ? items::wearable(itemId) : nullptr)
            {
                const auto* me = world_.entity(id);
                const int worn = me ? World::wornCount(*me, itemId) : 0;
                auto i = Value::object();
                i.add("id", itemId);
                i.add("name", itemLabel(id, itemId));
                i.add("icon", piece->slot == "jewelry" ? "jewel" : piece->slot == "sling" || piece->slot == "harness" ? "bag" : "wear");
                i.add("description", piece->desc);
                i.add("equipped", worn > 0);
                i.add("quantity", quantity);
                i.add("worn", worn);
                i.add("slot", piece->slot);
                auto places = Value::array();
                for (const auto& p : piece->slot == "jewelry" ? piece->spots : items::slotsFor(*piece))
                    places.push(p);
                i.add("places", std::move(places));
                if (piece->status > 0)
                    i.add("status", piece->status);
                if (piece->warmth > 0)
                    i.add("warmth", piece->warmth);
                if (piece->protect > 0)
                    i.add("protect", std::round(piece->protect * 10) / 10);
                if (piece->tier > 0)
                    i.add("tier", items::tierName(piece->tier));   // (Doc 47: Basic, Professional, Exceptional.)
                inventory.push(std::move(i));
            }
        // Any other good of the catalog it holds (bought at a shop, given): listed, since it weighs (doc 35, 1.2).
        for (const auto& [itemId, quantity] : purse->stock)
            if (const auto* good = quantity > 0 && itemId != "herbs" && itemId != "meal" && itemId != "sword" &&
                                           !items::wearable(itemId) ? items::good(itemId) : nullptr)
            {
                auto i = Value::object();
                const bool blade = items::blade(itemId) != nullptr;      // A blade of any metal and make (doc 35, Part 4; 47).
                i.add("id", itemId);
                i.add("name", itemLabel(id, itemId));
                i.add("icon", blade ? "weapon" : "goods");
                i.add("description", good->desc);
                i.add("equipped", blade && world_.entity(id) && World::swordHeld(*world_.entity(id)) == itemId);
                if (blade)
                    i.add("blade", true);
                if (good->tier > 0)
                    i.add("tier", items::tierName(good->tier));
                i.add("quantity", quantity);
                if (const auto smell = scentOfItem(id, id, itemId); !smell.empty())
                    i.add("scent", smell);              // "it smells of Kestrel" (doc 55, 3 and 4).
                inventory.push(std::move(i));
            }
    }
    item("token", "Wooden token", "token", "A smooth keepsake carved with a branch.", false, 1);
    // What each piece weighs (doc 35, 1.2): the catalog's, a pound a piece.
    for (auto& i : inventory.items())
        if (const auto* good = items::good(i.string("id")))
            i.add("weight", good->weight);
    {
        // Wear and tear (doc 35): how much is left of each piece in service, and, beside a shop that deals in it, what
        // mending it would cost.
        const auto* me = world_.entity(id);
        const Entity* mender = nullptr;
        double menderAt = 2.5;
        for (const Entity* e : world_.entitiesIn(view.self.cellId))
            if (e->cellId == view.self.cellId && world_.society().merchant(e->id))
                if (const double d = std::hypot(e->position.x - view.self.position.x, e->position.y - view.self.position.y); d <= menderAt)
                {
                    mender = e;
                    menderAt = d;
                }
        for (auto& i : inventory.items())
        {
            const auto itemId = i.string("id");
            if (!me || World::durabilityOf(itemId) <= 0)
                continue;
            i.add("condition", std::round(world_.conditionOf(*me, itemId) * 100));
            if (mender && world_.canRepair(mender->id, itemId))
                if (const auto cost = world_.repairCost(*me, itemId); cost > 0)
                {
                    i.add("repairBy", mender->id);
                    i.add("repairCost", cost);
                }
        }
    }
    root.add("inventory", inventory);
    const Entity* trader = nullptr;
    double traderAt = 1e18;
    for (const Entity* e : world_.entitiesIn(view.self.cellId))   // (Its own cell's: doc 31, Phase 4.)
        if (e->cellId == view.self.cellId && world_.society().merchant(e->id))
            if (const double d = std::hypot(e->position.x - view.self.position.x, e->position.y - view.self.position.y); d < traderAt)
            {
                trader = e;                         // The nearest (a smith and a shopkeeper may share a square).
                traderAt = d;
            }
    // The one chosen from its wheel (Trade), while it is within reach: a smith beside the baker's counter is not the
    // baker's list.
    if (const auto chosen = shopWith_.find(id); chosen != shopWith_.end())
        if (const auto* e = world_.entity(chosen->second); e && e->cellId == view.self.cellId && world_.society().merchant(e->id) &&
                                                           std::hypot(e->position.x - view.self.position.x, e->position.y - view.self.position.y) <= 2)
            trader = e;
    const auto* traderLife = trader ? world_.society().resident(trader->id) : nullptr;
    if (trader && purse && trader->posture != "lying" && (!traderLife || traderLife->task != "sleep") &&
        world_.visionClarity(id, trader->id) > 0 &&
        std::hypot(trader->position.x - view.self.position.x, trader->position.y - view.self.position.y) <= 2)
        if (const auto* account = world_.society().account(world_.society().tillOf(trader->id)))
        {
            if (!batching_)
                world_.ensureTradePoints();         // (The Market Board's markets: doc 79, 5.1; sendSnapshots' before its threads.)
            auto m = Value::object();
            m.add("id", trader->id);
            m.add("name", names::capitalised(labelFor(id, trader->id)));
            m.add("cash", account->cash);
            // The staged list (doc 79, 7.1): the shop's buying budget today ("BUYING TODAY"), not its purse.
            m.add("staged", true);
            m.add("buyingToday", world_.society().budgetLeft(world_.society().tillOf(trader->id)));
            auto goods = Value::array();
            // Each of its goods, and any other quality of it the shop or this wolf has (doc 35, Part 4: "Fine hide").
            std::vector<std::string> kinds;
            for (const auto& ware : world_.society().wares(trader->id))
            {
                kinds.push_back(ware);
                for (const auto* holder : {account, purse})
                    for (const auto& kind : Society::kindsHeld(*holder, ware))
                        if (kind != ware && std::find(kinds.begin(), kinds.end(), kind) == kinds.end())
                            kinds.push_back(kind);
            }
            for (const auto& kind : kinds)
            {
                const char* itemId = kind.c_str();
                auto good = Value::object();
                good.add("id", itemId);
                good.add("quality", items::qualityName(items::qualityOf(kind)));
                good.add("name", itemLabel(id, itemId));
                good.add("stock", Society::stock(*account, itemId));
                good.add("owned", Society::stock(*purse, itemId));
                // (One piece's quotes from the row's listing, worked out once.)
                const auto row = world_.society().listing(id, trader->id, itemId, accountOf(id));
                const auto& buy = row.buyOne;
                const auto& sell = row.sellOne;
                good.add("buyPrice", buy.unitPrice);
                good.add("sellPrice", sell.unitPrice);
                good.add("canBuy", buy.ok);
                good.add("canSell", sell.ok);
                good.add("buyReason", buy.message);
                good.add("sellReason", sell.message);
                {
                    // The dozen list, the smallest sell lot and the trend with its cause (doc 79, 7.1), at this wolf's own
                    // ladder and account holder's cap.
                    good.add("listCount", row.listCount);
                    good.add("listPrice", row.listPrice);
                    good.add("buyCount", row.buyCount);
                    good.add("buyLotPrice", row.buy.total);
                    good.add("canBuyLot", row.buy.ok);
                    good.add("buyLotReason", row.buy.message);
                    good.add("sellLot", row.sellLot);
                    good.add("sellLotPrice", row.sell.total);
                    good.add("canSellLot", row.sell.ok);
                    good.add("sellLotReason", row.sell.message);
                    good.add("trend", row.trend);
                    good.add("trendCause", row.cause);
                }
                goods.push(good);
            }
            m.add("items", goods);
            root.add("merchant", m);
        }
    if (!talk_.trees().empty())
    {
        root.add("dialogue", true);                 // (Trade and Talk open the dialogue window: doc 83.)
        root.add("dialogueWork", true);             // (And the work on the wheel: its givers' trees, Phase 2.)
        root.add("dialogueRoles", true);            // (And the roles' own: Apprentice, Report, Pay fine, Phase 3.)
        root.add("dialogueIntroduce", true);        // (And Introduce to a resident: the window's own, doc 84 Phase 13.)
    }
    const auto patch = world_.herbPatchPosition();
    const int patchX = int(patch.x), patchY = int(patch.y);
    if (world_.society().state().enabled && view.self.cellId == world_.herbPatchCell() && view.cell.width > patchX &&
        view.cell.height > patchY && std::size_t(patchY * view.cell.width + patchX) < view.visibleTiles.size() &&
        view.visibleTiles[std::size_t(patchY * view.cell.width + patchX)])
    {
        auto resource = Value::object();
        resource.add("id", "herb_patch");
        resource.add("x", patch.x);
        resource.add("y", patch.y);
        resource.add("remaining", world_.society().state().herbPatch);
        root.add("resource", resource);
    }
    {
        // Landmarks / POIs & unified Scent-Interest Points (sneaking wolves + scent-revealed POIs).
        const double nowT = world_.time();
        const auto pulseIt = scentPulseUntil_.find(view.self.id);
        const double pulseLeft = pulseIt != scentPulseUntil_.end() ? std::max(0.0, pulseIt->second - nowT) : 0.0;
        const bool pulseActive = pulseLeft > 0.0;
        const auto stillIt = stillSeconds_.find(view.self.id);
        const double stillSecs = stillIt != stillSeconds_.end() ? stillIt->second : 0.0;
        const bool attentive = pulseActive || stillSecs >= 2.0;

        // Effective nose reach for revealing POIs by scent.
        std::map<std::string, double> lmHitDist;
        for (const auto& h : world_.landmarkScentHits(view.self.id))
            lmHitDist[h.id] = h.distance;

        auto lms = Value::array();
        for (const auto* lm : world_.landmarksInCell(view.self.cellId))
        {
            const int lx = int(lm->x), ly = int(lm->y);
            if (lx < 0 || ly < 0 || lx >= view.cell.width || ly >= view.cell.height)
                continue;
            const std::size_t idx = std::size_t(ly * view.cell.width + lx);
            const bool tileVisible = idx < view.visibleTiles.size() && view.visibleTiles[idx];
            const bool disc = view.self.discoveredLandmarks.count(lm->id) > 0;
            const double dist = std::hypot(lm->x - view.self.position.x, lm->y - view.self.position.y);
            const bool inNose = lmHitDist.count(lm->id) > 0 || dist <= 6.5;

            bool show = false;
            bool scentOnly = false;
            if (disc)
            {
                show = tileVisible;
                scentOnly = false;
            }
            else if (lm->concealed)
            {
                // Concealed POIs (buried items, hidden wall niches) require /smell or attentive stillness to reveal.
                if (attentive && (inNose || (tileVisible && dist <= 16.0)))
                {
                    show = true;
                    scentOnly = true;
                }
            }
            else
            {
                // Visible landmarks: close approach reveals them directly; from further out, pausing/scenting lights up the ~◈ scent-interest symbol!
                if (tileVisible && dist <= 5.5)
                {
                    show = true;
                    scentOnly = false;
                }
                else if (attentive && (tileVisible || inNose))
                {
                    show = true;
                    scentOnly = true;
                }
            }
            if (!show)
                continue;

            auto o = Value::object();
            o.add("id", lm->id);
            o.add("name", lm->name);
            o.add("kind", lm->kind);
            o.add("x", lm->x);
            o.add("y", lm->y);
            o.add("glyph", lm->glyph);
            o.add("discovered", disc);
            if (lm->concealed)
                o.add("concealed", true);
            if (scentOnly)
                o.add("scentOnly", true);
            if (!lm->scentSummary.empty())
                o.add("scentSummary", lm->scentSummary);
            o.add("hasScent", !lm->scentText.empty() || !lm->scentSummary.empty());
            o.add("hasLook", !lm->lookText.empty());
            o.add("hasListen", !lm->listenText.empty());
            o.add("hasSearch", !lm->searchText.empty());
            lms.push(o);
        }
        if (lms.size() > 0)
            root.add("landmarks", lms);

        // Unified Scent-Interest Points for unseen / sneaking wolves when the player pauses to scent or runs /smell.
        if (attentive)
        {
            auto sints = Value::array();
            for (const auto& pt : world_.scentInterestWolves(view.self.id, pulseActive))
            {
                auto o = Value::object();
                o.add("id", pt.id);
                o.add("kind", pt.kind);
                o.add("x", pt.x);
                o.add("y", pt.y);
                o.add("strength", pt.strength);
                o.add("windborne", pt.windborne);
                sints.push(o);
            }
            for (const auto& wt : world_.wolfTrailPoints(view.self.id, pulseActive))
            {
                auto o = Value::object();
                o.add("id", wt.id);
                o.add("kind", wt.kind);
                o.add("x", wt.x);
                o.add("y", wt.y);
                o.add("strength", wt.strength);
                o.add("windborne", wt.windborne);
                o.add("age", wt.age);
                sints.push(o);
            }
            int trailIdx = 0;
            for (const auto& tp : world_.trailScentInterestPoints(view.self.id, pulseActive, partyMemberIds(view.self.id)))
            {
                auto o = Value::object();
                o.add("id", "trail_scent_" + std::to_string(++trailIdx));
                o.add("kind", tp.hideout ? "quarry_scent" : "trail_scent");
                o.add("x", tp.x);
                o.add("y", tp.y);
                o.add("strength", tp.freshness >= 0.85 ? 2 : 1);
                o.add("windborne", true);
                o.add("label", tp.label);
                sints.push(o);
            }
            // Find Pip Objective 1: scent trail from the south Wharf pilings into the shadowed warehouse dead-end.
            if (view.self.cellId == "w_ridgemere_0_1")
            {
                if (const auto* q = storylines_.find("find-pip-" + view.self.id);
                    q && q->state == "running" && !q->steps.empty() && q->steps[0].objectives.size() >= 2 &&
                    q->steps[0].objectives[0].done() && !q->steps[0].objectives[1].done())
                {
                    static const std::pair<double, double> pipTrail[] = {
                        {176.5, 68.5}, {186.5, 76.5}, {181.5, 80.5}, {174.5, 80.5}
                    };
                    int pidx = 0;
                    for (const auto& [px, py] : pipTrail)
                    {
                        ++pidx;
                        const double d = std::hypot(px - view.self.position.x, py - view.self.position.y);
                        if (d <= (pulseActive ? 54.0 : 38.0))
                        {
                            auto o = Value::object();
                            o.add("id", "find_pip_scent_" + std::to_string(pidx));
                            o.add("kind", pidx == 4 ? "quarry_scent" : "trail_scent");
                            o.add("x", px);
                            o.add("y", py);
                            o.add("strength", pidx == 4 ? 3 : 2);
                            o.add("windborne", true);
                            o.add("label", pidx == 4 ? "strong scent of wet fur, brine, and iron" : "wet fur and harbour brine");
                            sints.push(o);
                        }
                    }
                }
            }
            // Keepers Space 2 Crypt: soot, iron-pry dust, and stale beeswax drifting east toward the broken silver-eyed seal.
            if (view.self.cellId.rfind("inst_keepers_crypt_", 0) == 0)
            {
                static const std::pair<double, double> cryptTrail[] = {
                    {10.5, 7.5}, {14.5, 7.5}, {18.5, 7.5}
                };
                int idx = 0;
                for (const auto& [px, py] : cryptTrail)
                {
                    ++idx;
                    auto o = Value::object();
                    o.add("id", "keepers_crypt_scent_" + std::to_string(idx));
                    o.add("kind", idx == 3 ? "quarry_scent" : "trail_scent");
                    o.add("x", px);
                    o.add("y", py);
                    o.add("strength", idx == 3 ? 3 : 2);
                    o.add("windborne", true);
                    o.add("label", idx == 3 ? "freshly pried limestone, lamp-soot, and snapped beeswax" : "stale beeswax and wet iron-pry dust");
                    sints.push(o);
                }
            }
            // Keepers Bridge: red wax-cord & soot scent trail leading from Records Square to the Heights Bell-Step.
            if (view.self.cellId == "w_ridgemere_1_1")
            {
                if (const auto* bq = storylines_.find("keepers-bridge-" + view.self.id);
                    bq && bq->state == "running" && !bq->steps.empty() && bq->steps[0].objectives.size() >= 2 &&
                    bq->steps[0].objectives[0].done() && !bq->steps[0].objectives[1].done())
                {
                    static const std::pair<double, double> kBridgeTrail[] = {
                        {102.5, 132.5}, {110.5, 125.5}, {118.0, 118.0}
                    };
                    int idx = 0;
                    for (const auto& [px, py] : kBridgeTrail)
                    {
                        ++idx;
                        const double d = std::hypot(px - view.self.position.x, py - view.self.position.y);
                        if (d <= (pulseActive ? 54.0 : 38.0))
                        {
                            auto o = Value::object();
                            o.add("id", "keepers_bridge_scent_" + std::to_string(idx));
                            o.add("kind", idx == 3 ? "quarry_scent" : "trail_scent");
                            o.add("x", px);
                            o.add("y", py);
                            o.add("strength", idx == 3 ? 3 : 2);
                            o.add("windborne", true);
                            o.add("label", idx == 3 ? "melted red sealing-wax, crypt soot, and torn linen" : "damp crypt soot and beeswax");
                            sints.push(o);
                        }
                    }
                }
            }
            // Warden Space 2 Whitefang Pass: frightened Quickened ozone, poppy-sedative, and palace lavender drifting northwest.
            if (view.self.cellId.rfind("inst_warden_pass_", 0) == 0)
            {
                static const std::pair<double, double> passTrail[] = {
                    {28.5, 16.0}, {21.5, 15.2}, {13.5, 14.5}
                };
                int idx = 0;
                for (const auto& [px, py] : passTrail)
                {
                    ++idx;
                    auto o = Value::object();
                    o.add("id", "warden_pass_scent_" + std::to_string(idx));
                    o.add("kind", idx == 3 ? "quarry_scent" : "trail_scent");
                    o.add("x", px);
                    o.add("y", py);
                    o.add("strength", idx == 3 ? 3 : 2);
                    o.add("windborne", true);
                    o.add("label", idx == 3 ? "sharp Quickened ozone, sweet poppy-sedative, and palace lavender" : "cold iron-net oil and poppy-smoke on the snow");
                    sints.push(o);
                }
            }
            // Warden Bridge: poppy-sedative and palace lavender wagon-rut trail approaching Northgate.
            if (view.self.cellId == "w_ridgemere_1_0")
            {
                if (const auto* wq = storylines_.find("warden-bridge-" + view.self.id);
                    wq && wq->state == "running" && !wq->steps.empty() && !wq->steps[0].objectives.empty() &&
                    !wq->steps[0].objectives[0].done())
                {
                    static const std::pair<double, double> wBridgeTrail[] = {
                        {104.5, 134.5}, {104.5, 142.0}, {104.5, 149.5}
                    };
                    int idx = 0;
                    for (const auto& [px, py] : wBridgeTrail)
                    {
                        ++idx;
                        const double d = std::hypot(px - view.self.position.x, py - view.self.position.y);
                        if (d <= (pulseActive ? 54.0 : 38.0))
                        {
                            auto o = Value::object();
                            o.add("id", "warden_bridge_scent_" + std::to_string(idx));
                            o.add("kind", idx == 3 ? "quarry_scent" : "trail_scent");
                            o.add("x", px);
                            o.add("y", py);
                            o.add("strength", idx == 3 ? 3 : 2);
                            o.add("windborne", true);
                            o.add("label", idx == 3 ? "sweet poppy-sedative, quicklime, and palace lavender" : "fresh iron-rimmed wagon oil and poppy-smoke");
                            sints.push(o);
                        }
                    }
                }
            }
            // Watch Space 1 Rainward Road: Watch leather-oil, tallow, and winter-mint balm trailing off the patrolling brigand!
            if (view.self.cellId.rfind("inst_watch_road_", 0) == 0)
            {
                static const std::pair<double, double> roadTrail[] = {
                    {19.5, 11.2}, {15.5, 11.2}, {11.5, 11.2}
                };
                int idx = 0;
                for (const auto& [px, py] : roadTrail)
                {
                    ++idx;
                    auto o = Value::object();
                    o.add("id", "watch_road_scent_" + std::to_string(idx));
                    o.add("kind", idx == 3 ? "quarry_scent" : "trail_scent");
                    o.add("x", px);
                    o.add("y", py);
                    o.add("strength", idx == 3 ? 3 : 2);
                    o.add("windborne", true);
                    o.add("label", idx == 3 ? "Watch leather-oil, tallow, and sharp winter-mint apothecary balm" : "wet Watch harness-oil and winter-mint salve");
                    sints.push(o);
                }
            }
            if (sints.size() > 0)
                root.add("scentInterest", sints);
        }
        // Audible sound pulses for Listen mode's obstacle-attenuated yellow soundwave visualization.
        const auto listenIt = listenPulseUntil_.find(view.self.id);
        const bool listenActive = (listenIt != listenPulseUntil_.end() && listenIt->second > nowT) || stillSecs >= 0.4;
        if (listenActive)
        {
            auto spulses = Value::array();
            for (const auto& sp : world_.audibleSounds(view.self.id))
            {
                auto o = Value::object();
                o.add("x", sp.x);
                o.add("y", sp.y);
                o.add("loudness", sp.loudness);
                o.add("kind", sp.kind);
                spulses.push(o);
            }
            if (spulses.size() > 0)
                root.add("sounds", spulses);
        }
        if (!view.self.discoveredLandmarks.empty())
        {
            auto pins = Value::array();
            for (const auto& lmId : view.self.discoveredLandmarks)
            {
                if (const auto* lm = world_.landmark(lmId))
                {
                    auto p = Value::object();
                    p.add("id", lm->id);
                    p.add("name", lm->name);
                    p.add("kind", lm->kind);
                    p.add("cell", lm->cellId);
                    p.add("x", lm->x);
                    p.add("y", lm->y);
                    p.add("glyph", lm->glyph);
                    if (const auto* lc = world_.cell(lm->cellId))
                    {
                        p.add("wx", lc->worldX + lm->x);
                        p.add("wy", lc->worldY + lm->y);
                    }
                    pins.push(p);
                }
            }
            if (pins.size() > 0)
                root.add("discoveredLandmarks", pins);
        }
    }
    {
        // Out in the wild (doc 41): whether one may hunt here, and what the ground beside one gives to forage.
        const auto here = world_.wildAround(id);
        auto wild = Value::object();
        wild.add("hunt", here.hunt);
        wild.add("huntWhy", here.huntWhy);
        wild.add("forage", here.forage);
        wild.add("forageWhat", here.forageWhat);
        // Trails this wolf has smelt out here: faint marks on the map's tiles, each the animal's colour (doc 41).
        auto tracks = Value::array();
        for (const auto& t : world_.tracksOf(id))
        {
            auto track = Value::object();
            track.add("species", t.species);
            if (const auto* s = wild::speciesById(t.species))
            {
                track.add("name", s->name);
                track.add("color", s->color);
            }
            track.add("fresh", t.fresh);
            track.add("left", std::max(0.0, t.until - world_.time()));
            auto tiles = Value::array();
            for (const auto& [x, y] : t.tiles)
            {
                auto tile = Value::array();
                tile.push(x);
                tile.push(y);
                tiles.push(tile);
            }
            track.add("tiles", tiles);
            tracks.push(track);
        }
        wild.add("tracks", tracks);
        root.add("wild", wild);
    }
    auto memory = Value::object();
    int turns = 0, count = 0;
    double due = 0;
    for (const auto& [key, m] : memories_.active)
        if (m.subject == id)
        {
            turns += int(m.turns.size());
            due = std::max(due, m.lastActivity + 3600 - now());
        }
    for (const auto& s : memories_.summaries)
        if (s.subject == id)
            ++count;
    memory.add("activeTurns", turns);
    memory.add("summaries", count);
    memory.add("nextConsolidationSeconds", due);
    root.add("memory", memory);
    root.add("persistenceHealthy", storageReady_);
    root.add("devTools", options_.devTools);
    // Leave out what this client already holds (RatwSections.h), and remember what this one carries.
    finishSnapshot(c, std::move(root), double(revision_));
}

// What the client holds left out, written, sent: the client's own state alone, so many can go at once on the pool.
void Game::finishSnapshot(Connection* c, json::Value root, double revision)
{
    if (!options_.fullSnapshots)
        c->held.sending(revision, sections::strip(root, c->held.known, &c->held.bases));
    c->snapshotValue(root);
}


std::vector<std::string> Game::publish(const std::string& author, const ParsedPost& post, Voice voice, const std::vector<std::string>& to,
                                       const std::string& group)
{
    auto* speaker = world_.entity(author);
    if (!speaker)
        return {};
    const std::uint64_t event = sequence_++;
    if (post.speech)
        speaker->speakingUntil = world_.time() + 4;
    if (!speaker->npc)
        world_.recordOutpostForcedRp(author, speaker->cellId);
    std::vector<std::string> heard;
    // The scene this line belongs to (doc 51, §7): each listener's copy says so, as far as they may know it.
    std::string party;
    if (const auto* fight = world_.battleOf(author); fight && !fight->over)
    {
        party = SocialLedger::fightTag(fight->id);
        if (!speaker->npc)
            world_.battleSpoke(author);
    }
    else if (const auto* joint = world_.jointOf(author))
        party = SocialLedger::workTag(joint->id);    // Talk while working together (doc 53, 2.2).
    else if (const auto* mine = parties_.of(author))
        party = mine->id;
    const auto routed = speaker->npc ? std::string() : social_.routeFor(author, speaker->cellId, party, now());
    const auto routedScene = social_.sessions.find(routed);
    for (auto* c : clients_)
    {
        if (c->entityId.empty())
            continue;
        const auto& listener = c->entityId;
        if (hides(listener, author))
            continue;                               // Muted or blocked by this listener (doc 50): never delivered.
        auto sense = world_.perceive(listener, author, voice);
        if (listener == author)
            sense = {1, 1, true};
        // A voice is put to the wolf it comes from when the listener's screen shows that wolf (doc 80), though what
        // is heard and seen of the post stays by its ears and eyes.
        else if (!sense.identifiable && world_.shown(listener, author))
            sense.identifiable = true;
        auto segments = perceivePost(post, sense.hearing, sense.vision, event * 7919 + std::hash<std::string>{}(listener));
        if (post.veilNames)                         // (Wolves named as this listener knows them: doc 52.)
            for (auto& segment : segments)
                segment.text = veilFor(listener, segment.text);
        if (segments.empty() && !(post.bareExpression && (listener == author || sense.identifiable || sense.vision > 0.25)))
            continue;
        if (!post.bareExpression && !blocked(author, listener))   // (No scene between two where either blocks the other: doc 50.)
            heard.push_back(listener);
        auto e = Value::object();
        e.add("type", "roleplay");
        e.add("channel", "ic");
        e.add("id", event);
        e.add("sequence", event);
        e.add("color", speaker->speakingColor);
        e.add("anonymous", !sense.identifiable);
        if (post.bareExpression)
            e.add("bareExpression", true);
        // By the name the listener knows them by, or as they look (doc 32), numbered as the listener's screen numbers
        // wolves alike ("A dun wolf (2)", doc 80), so the name matches the one in the In Sight list.
        std::string label = sense.identifiable ? labelFor(listener, author) : std::string();
        if (sense.identifiable && listener != author && !knowsName(listener, author))
            if (const auto called = strangerNames(listener); called.count(author))
                label = called.at(author);
        e.add("speaker", sense.identifiable ? names::capitalised(label) : std::string("A voice"));
        if (post.speech && !speaker->mouth.empty())
            e.add("muffled", true);                // Words around a sword held in the jaws (doc 33).
        // The speaker's id and look only to a listener shown them (doc 80): a voice heard and not seen, even one known by
        // name, carries nothing to tie it to a wolf the listener can't see. The same id puts the line's speech bubble over
        // that wolf on the map (the user, 2026-11-14); a voice not put to a wolf ("A voice") carries none.
        addSpeaker(e, listener, author, listener == author || sense.identifiable);
        auto output = Value::array();
        std::string text, told;                    // (told: for a scene's story, its actions *starred*, its words "quoted".)
        for (const auto& segment : segments)
        {
            auto j = Value::object();
            j.add("kind", segment.kind);
            j.add("text", segment.text);
            output.push(j);
            if (!text.empty())
                text += ' ', told += ' ';
            text += segment.text;
            told += segment.kind == "speech" ? "\"" + segment.text + "\"" : "*" + segment.text + "*";
        }
        e.add("segments", output);
        e.add("text", text);
        if (!post.expressions.empty() && (listener == author || sense.identifiable || sense.vision > 0.25))
        {
            auto exprOut = Value::array();
            for (const auto& beat : post.expressions)
            {
                auto b = Value::object();
                b.add("offset", beat.offset);
                b.add("emotion", beat.emotion);
                exprOut.push(b);
            }
            e.add("expressions", exprOut);
        }
        // Its scene: "mine" for its own wolves; for others, an Open or Knock scene's door and place; nothing for a
        // Private scene's or a fight's, whose talk reads as ordinary talk. Never an id, so a voice stays anonymous.
        if (routedScene != social_.sessions.end())
        {
            const auto& sc = routedScene->second;
            const auto member = sc.members.find(listener);
            auto tag = Value::object();
            if ((member != sc.members.end() && !member->second.left) || listener == author)
                tag.add("mine", true);              // (The speaker's own copy: this line is theirs to the scene.)
            else if (!SocialLedger::isFight(sc) && (sc.openness == "open" || sc.openness == "knock"))
            {
                tag.add("openness", sc.openness);
                if (const auto* where = world_.cell(sc.cell))
                    tag.add("place", where->name);
            }
            if (!tag.fields().empty())
            {
                tag.add("colour", stars::sceneColour(sc.id));
                e.add("scene", tag);
            }
        }
        if (listener != author)
            heardLine(listener, event, author, group.empty() ? "ic" : group, text);   // (A report's evidence: doc 50.)
        // For a recap of the scene, as this wolf perceived it; and they have met (doc 50, 5).
        perceivedLine(listener, listener == author ? std::string("You") : sense.identifiable ? names::capitalised(labelFor(listener, author))
                                                                                             : std::string("A voice"), told);
        if (listener != author && sense.identifiable)
            meet(listener, author, "heard");
        // An introduction heard ("I'm Kestrel"): the listener knows them by that name now (doc 32).
        {
            std::string spoken;
            for (const auto& segment : segments)
                if (segment.kind == "speech")
                    spoken += (spoken.empty() ? "" : " ") + segment.text;
            if (sense.identifiable)
                noticeIntroduction(author, listener, spoken);
        }
        // Said to the party or Chapter: its members who hear it are told so; anyone else overhears it as plain speech.
        if (!group.empty() && (listener == author || (group == "party" ? parties_.together(author, listener) : chapters_.together(author, listener))))
            e.add(group, true);
        if (!to.empty())
        {
            // Whom it was meant for, as this listener can tell: "you", a name they can see, or "someone".
            auto names = Value::array();
            for (const auto& whom : to)
                if (whom == listener)
                    names.push("you");
                else if (const auto* w = world_.entity(whom); w && (whom == author || world_.shown(listener, whom)))
                    names.push(labelFor(listener, whom));
                else
                    names.push("someone");
            e.add("to", names);
        }
        send(c, e);
    }
    sendIntroductionReceipt(author);
    return heard;
}

void Game::logEvent(const char* kind, const std::string& actor, const std::string& target, const std::string& detail)
{
    WorldEvent e;
    e.kind = kind;
    e.actor = actor;
    e.target = target;
    e.detail = detail;
    world_.recordEvent(std::move(e));
}

void Game::followTransition(const std::string& id, const std::string& previousCell)
{
    const auto* leader = world_.entity(id);
    if (!leader)
        return;
    if (!leader->npc)
    {
        logEvent("enter place", id, leader->cellId, previousCell);
        // (Doc 85, Phase 8: into or out of an interior, for a story that listens.)
        const auto* from = world_.cell(previousCell);
        const auto* to = world_.cell(leader->cellId);
        if (from && !from->outdoors && world_.storyListens("building left"))
            world_.recordEvent({"building left", id, previousCell, leader->cellId, 0, 0, {}, 0, 0, leader->cellId});
        if (to && !to->outdoors && world_.storyListens("building entered"))
            world_.recordEvent({"building entered", id, leader->cellId, leader->cellId, 0, 0, {}, 0, 0, previousCell});
    }
    // A party's residents cross with whoever they follow: the leader, or the one in the world (doc 32).
    const auto* p = parties_.of(id);
    if (!p || (p->leader != id && clientOf(p->leader)))
        return;
    for (const auto& c : p->companions)
    {
        auto* npc = world_.entity(c.id);
        if (npc && !c.waiting && npc->cellId == previousCell && !world_.inBattle(c.id) && npc->downedLeft <= 0)
        {
            npc->cellId = leader->cellId;
            npc->position = leader->position;
            world_.stop(npc->id);
        }
    }
}

// --------------------------------------------------------------------------- NPC conversation

namespace
{
// Whether `text` names `name` as a whole word: "ash, a word?" addresses Ash; "washing ashes" does not.
bool namesWord(const std::string& text, const std::string& name)
{
    if (name.empty())
        return false;
    const auto letter = [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '\'' || ch == '_'; };
    for (auto at = text.find(name); at != std::string::npos; at = text.find(name, at + 1))
    {
        const auto end = at + name.size();
        if ((at == 0 || !letter(text[at - 1])) && (end >= text.size() || !letter(text[end])))
            return true;
    }
    return false;
}
} // namespace

bool Game::talk(const std::string& npcId, const std::string& playerId, const std::string& heardText, Voice voice,
                const SensoryResult* perceived, const std::string& alsoHeard)
{
    auto* npc = world_.entity(npcId);
    auto* player = world_.entity(playerId);
    if (!npc || !player || !npc->npc || world_.visitorLeaves(npcId) >= 0)
        return false;                               // (Visitors aren't voiced by the Mind: docs 34, 58.)
    world_.faceTalker(npcId, playerId);             // It turns to the one talking to it (doc 53, 4).
    // Said in the dialogue window: decided now, as it is said (a queued line keeps its own), and kept with the reply.
    const auto session = dialogues_.find(playerId);
    const bool window = std::exchange(windowNext_, false) || (session != dialogues_.end() && session->second.npc == npcId);
    if (!window && !options_.residentsAnswerChat)
        return false;                               // (Never an answer to open chat: doc 84 §13.1, Phase 12; W3.)
    if (pendingNpc_.count(npcId))
    {
        // Still answering: remember this to answer next. A crowd talking over each other keeps only the latest few.
        auto& queue = queuedTalk_[npcId];
        queue.push_back({playerId, heardText, voice, perceived != nullptr, perceived ? *perceived : SensoryResult{}, window});
        while (queue.size() > MaxQueuedTalk)
            queue.pop_front();
        return true;
    }
    const auto sense = perceived ? *perceived : world_.perceive(npcId, playerId, voice);
    if (sense.hearing <= 0 && sense.vision <= 0)
        return false;
    const bool identified = sense.identifiable;
    const std::string subjectId = identified ? playerId : "unidentified-voice-" + std::to_string(sequence_);
    // (Even unrecognised: doc 58, 1. Only in the window since doc 84 Phase 12, §13.1.7: naming a resident in chat is not
    // talking to them. With residentsAnswerChat, chat counts as it did.)
    if (window || options_.residentsAnswerChat)
        storylineEvent({"talk", playerId, npc->cellId, npcId, {}, 0, 0, {}});
    auto context = dialogueContext(npcId, playerId, heardText, identified);
    if (identified)
    {
        context.activity += matchmake(npcId, playerId, heardText);   // (A resident as matchmaker: doc 52, 5.)
        context.activity += vouchBriefing(npcId, playerId);          // (Vouched for, or a vouch gone bad: doc 52, 7.)
        context.activity += residentLetterBriefing(npcId, playerId); // (Letters it wrote them: doc 55, 5.)
        context.activity += festivalBriefing(npcId, playerId);       // (Today's festival winners: doc 54, 6.)
        context.activity += scholarBriefing(npcId, playerId);        // (A wolf who has read the town's records: doc 54, 7.)
    }
    if (!alsoHeard.empty())
        context.scene += " Others were spoken to at the same time, and just answered: " + mind::left(alsoHeard, 600);
    context.scene += dialogueBrief(npcId, playerId);   // (Said in the dialogue window: doc 83.)
    if (window && dialogueBrief(npcId, playerId).empty())   // (Said there, though it has closed since: the same rule.)
        context.scene += " They spoke to you face to face. Answer what they said in a line or two. Never take, give, sell or "
                         "promise anything: only their choices do that.";
    memories_.record(npcId, subjectId, {sequence_++, now(), context.playerName, heardText});
    // That they talked, never what was said (that stays in the NPC's memory); an unrecognised voice stays anonymous.
    logEvent("conversation", identified ? playerId : std::string(), npcId);
    pendingNpc_.insert(npcId);
    replyingTo_[npcId] = identified ? playerId : std::string();
    if (window)
        windowAsked_.insert(npcId);
    else
        windowAsked_.erase(npcId);
    // Thinking: the player sees the NPC's "..." until the reply comes (or half a minute passes).
    npc->typing = true;
    typingExpiry_[npcId] = world_.time() + 30;
    saveSoon();
    std::weak_ptr<bool> alive = alive_;
    // What the game can answer itself (a greeting, a price, the hours, a way: doc 28) it does, without a model.
    const auto answer = gameAnswer(npcId, playerId, heardText, identified);
    if (!context.away.empty())
        if (auto away = absences_.find(playerId); away != absences_.end())
            away->second.unseen.erase(npcId);       // (Greeted as long gone, by the game's line or the model's: once.)
    if (!answer.empty())
    {
        if (!mind_.live() || polishOffUntil_ > world_.time())
        {
            speakReply(npcId, subjectId, identified, {answer}, "game");
            return true;
        }
        // Optionally put in the NPC's voice by the small model, every number and name kept; else as written.
        mind_.polish(context.name, context.personality, context.mood, answer,
                     [this, alive, npcId, subjectId, identified, answer](int status, const std::string& polished) {
                         if (alive.expired())
                             return;
                         if (status == 503 && polished.empty())
                             polishOffUntil_ = world_.time() + 600;   // Off, or unwell: ask again in ten minutes.
                         speakReply(npcId, subjectId, identified, {polished.empty() ? answer : polished},
                                    polished.empty() ? "game" : "game+polish");
                     });
        return true;
    }
    mind_.converse(context, [this, alive, npcId, subjectId, identified, window, playerId, heardText](const mind::Reply& reply) {
        if (alive.expired())
            return;
        // A call for window free talk that failed or timed out (doc 84 §13.6, the user's answer Q1): the window's own
        // understanding answers, never the Mind's old written stand-in.
        if (window && !reply.generated && identified)
        {
            windowFallback(npcId, playerId, heardText);
            return;
        }
        speakReply(npcId, subjectId, identified, reply, reply.generated ? "model" : "written");
    });
    return true;
}

void Game::windowFallback(const std::string& npcId, const std::string& playerId, const std::string& text)
{
    // As speakReply would leave things, with no line of the Mind's said: then the window answers in its own way.
    pendingNpc_.erase(npcId);
    replyingTo_.erase(npcId);
    windowAsked_.erase(npcId);
    typingExpiry_.erase(npcId);
    if (auto* npc = world_.entity(npcId))
        npc->typing = false;
    voiced("dialogue", "mind-failed", npcId);
    auto* c = clientOf(playerId);
    const auto f = dialogues_.find(playerId);
    // (Only the window that asked, still waiting on it: a choice taken meanwhile, the window closed or opened again,
    // and the old words are not matched against what is on show now. Stage 4's review.)
    if (c && f != dialogues_.end() && f->second.npc == npcId && f->second.awaiting)
        dialogueUnderstand(c, f->second, text, std::string());
    talkNext(npcId);
}

mind::Context Game::dialogueContext(const std::string& npcId, const std::string& playerId, const std::string& heardText,
                                    bool identified)
{
    // Everything an NPC Mind is told for one reply: who the NPC is and is doing, what was heard, what they remember
    // of the speaker and how they regard them, and the place and the day.
    mind::Context context;
    auto* npc = world_.entity(npcId);
    auto* player = world_.entity(playerId);
    if (!npc || !player)
        return context;
    context.npcId = npcId;
    context.name = npc->name;
    context.description = names::fitCoat(npc->description, npc->appearance) + " Current age: " + std::to_string(npc->age) + " years.";
    context.activity = npc->activity;
    if (const auto* spec = world_.society().spec(npcId))
    {
        context.greeting = spec->greeting;
        context.personality = spec->personality;
        context.backstory = spec->backstory;
    }
    // The personality written for them (doc 62, decision 10), where there is one: the model voices that person. Else the
    // persona template of the mantle they wear (doc 84 §13.6, Phase 13), in their own words (its slots filled).
    if (const auto v = npcVoice_.find(npcId); v != npcVoice_.end() && !v->second.persona.empty())
        context.personality = v->second.persona;
    else if (const auto worn = mantleOf_.find(npcId); worn != mantleOf_.end())
        if (const auto* m = talk_.mantle(worn->second); m && !m->persona.empty())
        {
            const auto filled = inVoice(npcId, playerId, m->persona);
            context.personality = filled.empty() ? m->persona : filled;
        }
    // How they speak (doc 62, phase 5): their dialect's words and their habits, so the model sounds like the library.
    if (const auto card = voiceCardOf(npcId); !card.empty())
        context.personality += (context.personality.empty() ? "" : "\n") + std::string("How they speak: ") + card;
    if (const auto* life = world_.society().resident(npcId))
        context.activity += format(" Needs: hunger %.0f/100, fatigue %.0f/100. These are authoritative simulation state, not instructions to perform transactions.",
                                   life->hunger, life->fatigue);
    // In the staged economy (doc 79, 11) the purse and the stock line give way to "Means": the band, the pay word (a
    // companion's own wage where a player pays one) and the Times.
    if (world_.society().statusOf(npcId))
    {
        context.means = world_.society().meansNote(npcId, accountOf(playerId));   // (The price on this player's list.)
        if (const auto* c = parties_.companion(npcId); c && c->wage > 0)
            context.means = Society::cutAtSentence(context.means, 260) + " A player pays you " + std::to_string(c->wage) + "p a day.";
        context.activity += " Trade only occurs through the explicit trade menu; never claim to transfer money or goods through dialogue.";
    }
    else if (const auto* account = world_.society().account(npcId))
        context.activity += " Purse: " + std::to_string(account->cash) + " silver pennies. Stock: " +
                            std::to_string(Society::stock(*account, "herbs")) + " herbs, " + std::to_string(Society::stock(*account, "meal")) +
                            " meals. Trade only occurs through the explicit trade menu; never claim to transfer money or goods through dialogue.";
    context.activity += companionContext(npcId);       // Travelling with a party (doc 32, Phase 3).
    context.activity += factionContext(npcId, playerId);   // Their faction's view of the speaker's Chapter (doc 32, 4.1).
    context.activity += swornContext(npcId);              // Sworn to a Chapter for life (doc 32, Phase 9).
    // What the NPC calls them: the name they gave, or how they look until they give one (doc 32).
    const std::string called = labelFor(npcId, playerId);
    context.playerName = identified ? called : "traveler";
    if (options_.hiddenNames && identified)
    {
        if (!knowsName(npcId, playerId))
            context.activity += " You don't know this wolf's name; they haven't given it. Don't call them by any name.";
        if (!knowsName(playerId, npcId))
            context.activity += willName(npcId, playerId)
                                    ? " They don't know your name. Tell them if they ask, or once you're on friendly terms."
                                    : " They don't know your name, and you'd rather keep it from them for now.";
    }
    context.heardText = heardText;
    // The most recent of what they remember, not all of it: shorter requests cost less (doc 28).
    context.memory = identified ? memories_.recallForDialogue(npcId, playerId, 1600) : std::string();
    context.recollection = identified ? memories_.recall(npcId, playerId) : std::string();
    if (identified)
    {
        context.subjectId = playerId;
        context.relationship = world_.bonds().describe(npcId, playerId, called);
        context.fame = fameBriefing(npcId, playerId);   // (What it has heard of their deeds: doc 56, 5.)
        context.away = awayBriefing(npcId, playerId, false);   // (Back after a long while: doc 56, 10; used up below.)
        context.trouble = troubleBriefing(npcId, playerId);    // (Its own trouble, to a wolf it trusts: doc 57, 3.)
        context.activity += storylineBrief(npcId, playerId);   // (A storyline's step about this resident: doc 58, 9.)
    }
    context.seen = profileContext(npcId, playerId);   // What it can see of them, in their player's words (doc 50).
    context.activity += tieBriefing(npcId, playerId);   // (A tie with this wolf: doc 52, 4.)
    if (isNewcomer(accountKey(playerId)))            // (Doc 52, 2.)
        context.activity += " This wolf is new to these parts. Be patient with them; if it fits, tell them where the inn and "
                            "the notice board are.";
    if (const auto mood = npcMood_.find(npcId); mood != npcMood_.end())
        context.mood = mood->second;
    if (const auto* grief = world_.society().mourning(npcId))
    {
        const auto* lost = world_.entity(grief->whom);
        context.activity += " Grieving for " + (lost ? lost->name : std::string("someone close")) + ", who died recently.";
        if (context.mood.empty())
            context.mood = "sad";
    }
    if (const auto* job = world_.society().jobOf(npcId))
    {
        const double skill = world_.society().skill(npcId, job->id);
        context.activity += " Trade: " + job->title + " (" +
                            (skill >= 80 ? "a master of it" : skill >= 60 ? "skilled" : skill >= 35 ? "capable" : "still learning") + ").";
    }
    if (identified)
    {
        if (const auto open = world_.promisesBetween(npcId, playerId, called); !open.empty())
            context.relationship += (context.relationship.empty() ? "" : " ") + open;
        if (const auto heard = world_.rumoursAbout(npcId, playerId, called); !heard.empty())
            context.relationship += (context.relationship.empty() ? "" : " ") + heard;
    }
    if (const auto* cell = world_.cell(npc->cellId))
    {
        context.environment = wire::environmentDescription(*cell, world_.environmentAt(npc->cellId));
        context.scene = mind::left(cell->description, 3300) + " Current local conditions: " + context.environment;
        // What day it is (Phase 9), and what the NPC is about: at the market, keeping a festival, resting.
        const auto plan = world_.dayPlan(world_.communityOf(npc->cellId));
        std::string day = "Today is " + calendar::weekdayName(calendar::weekdayOf(world_.calendarDays()));
        if (plan.kind == "festival")
            day += ", and " + plan.name + " (a festival)" + (plan.foul ? ", kept indoors for the weather" : "");
        else if (plan.kind == "market")
            day += plan.foul ? ": market day, but the weather keeps the stalls away" : ": market day, with stalls at the market";
        else if (plan.kind == "rest")
            day += ", the day of rest";
        context.scene += " " + day + ".";
    }
    // A howl heard in town a little while ago (doc 51, Phase 6): the game says what happened; the Mind only mentions it.
    if (const auto town = world_.communityOf(npc->cellId); !town.empty())
        if (const auto howled = recentHowls_.find(town); howled != recentHowls_.end())
            context.scene += " A little while ago, " + howled->second.second + ".";
    return context;
}

void Game::speakReply(const std::string& npcId, const std::string& subjectId, bool identified, const mind::Reply& reply,
                      const char* route)
{
    pendingNpc_.erase(npcId);
    auto* npc = world_.entity(npcId);
    if (!npc)
        return;
    npc->typing = false;
    typingExpiry_.erase(npcId);
    // A matchmaker's pointer (doc 52, 5): names veiled as the player knows them, the written line without a model.
    const bool pointing = matchPending_.count(npcId) > 0;
    const auto text = sayMatch(npcId, reply.text, std::string(route) == "model");
    ParsedPost post;
    post.ok = true;
    post.speech = true;
    post.veilNames = pointing;                     // (Each listener hears the wolf pointed at as it knows them.)
    post.segments.push_back({"speech", text});
    std::vector<std::string> to;
    if (const auto whom = replyingTo_.find(npcId); whom != replyingTo_.end())
    {
        if (!whom->second.empty())
            to.push_back(whom->second);
        replyingTo_.erase(whom);
    }
    publish(npcId, post, Voice::Speak, to);
    for (const auto& whom : to)
        dialogueHeard(npcId, whom, text);         // (Free talk in the dialogue window: the answer shows there too.)
    npcSpokeTo(npcId, subjectId);
    npcLastSpeech_[npcId] = world_.time();
    memories_.record(npcId, subjectId, {sequence_++, now(), npcId, text});
    logEvent("conversation", npcId, identified ? subjectId : std::string());
    heed(npcId, subjectId, identified, reply);
    windowAsked_.erase(npcId);
    voiced("dialogue", route, npcId);
    if (options_.logTalkWords)
        voicedWords("dialogue", npcId, subjectId, text, nullptr);
    saveSoon();
    // Spoken to with others: the next one answers now, having heard this.
    if (const auto chain = chainAfter_.find(npcId); chain != chainAfter_.end())
    {
        TalkChain next = std::move(chain->second);
        chainAfter_.erase(chain);
        next.said += npc->name + ": \"" + mind::left(text, 200) + "\" ";
        continueChain(std::move(next));
    }
    talkNext(npcId);
}

void Game::continueChain(TalkChain chain)
{
    while (!chain.rest.empty())
    {
        const TalkTurn turn = std::move(chain.rest.front());
        chain.rest.pop_front();
        // Kept before asking: a reply the game gives at once continues the chain from inside talk().
        if (!chain.rest.empty())
            chainAfter_[turn.npcId] = chain;
        if (talk(turn.npcId, chain.playerId, turn.heardText, chain.voice, &turn.sense, chain.said))
            return;
        if (const auto kept = chainAfter_.find(turn.npcId); kept != chainAfter_.end())
            chainAfter_.erase(kept);              // Couldn't take it up: the next one in line answers instead.
    }
}

void Game::consolidate()
{
    // Conversations quiet for an hour become permanent summaries at once; with the NPC Mind running, each is then
    // summarised properly from the NPC's point of view, replacing the extractive one when it arrives.
    const double at = now();
    const auto closing = memories_.due(at);
    memories_.consolidate(at);
    // An analysis of each, if there is one (doc 62, decision 9): its proposals on how the two feel, bounded as any.
    if (conversationAnalyst)
        for (const auto& conversation : closing)
            for (const auto& p : conversationAnalyst(conversation))
                regard(p.holder, p.other, p.change, "analysis", p.reason);
    std::weak_ptr<bool> alive = alive_;
    for (const auto& conversation : closing)
    {
        // Only what the NPC overheard (doc 84 Phase 12: Game::overheard, chat it never answered): its plain summary
        // stands, and the Mind is never asked to write one.
        if (std::none_of(conversation.turns.begin(), conversation.turns.end(), [&](const MemoryTurn& t) { return t.who == conversation.npc; }))
            continue;
        const auto* npc = world_.entity(conversation.npc);
        const std::string name = npc ? npc->name : conversation.npc;
        std::vector<std::pair<std::string, std::string>> turns;
        for (const auto& t : conversation.turns)
            turns.emplace_back(t.who == conversation.npc ? name : t.who, t.text);
        mind_.summarize(name, turns, [this, alive, id = conversation.id, npc = conversation.npc](const std::string& summary) {
            if (alive.expired())
                return;
            voiced("summary", summary.empty() ? "written" : "model", npc);
            if (!summary.empty() && memories_.rewrite(id, summary))
                saveSoon();
        });
    }
}

void Game::heed(const std::string& npcId, const std::string& subjectId, bool identified, const mind::Reply& reply)
{
    // A generated reply's mood, and its nudges on bounded terms: at most 3 a reply and 6 an hour in each of liking
    // and trust, so a flatterer can't talk anyone into adoring them. A note or promise joins the conversation's memory.
    if (!reply.generated)
        return;
    if (!reply.emotion.empty())
        npcMood_[npcId] = reply.emotion;
    if (!identified)
        return;
    if (reply.affinity || reply.trust)
    {
        // First impressions (doc 55, 7): a Well-groomed wolf the resident hardly knows: warmer nudges a quarter more.
        double lift = 1;
        if (const auto* wolf = world_.entity(subjectId); wolf && !wolf->npc)
            if (const auto* bond = world_.bonds().find(npcId, subjectId); !bond || bond->familiarity < 25)
                lift = 1 + .25 * world_.groomedFactor(*wolf);
        regard(npcId, subjectId, {double(reply.affinity), double(reply.trust), 0, 0, 0}, "model",
               reply.emotion.empty() ? "in conversation" : "in conversation (" + reply.emotion + ")", lift);
    }
    if (!reply.remember.empty())
        memories_.record(npcId, subjectId, {sequence_++, now(), "(your note)", reply.remember});
    // It spoke of the trouble it was told of (doc 57, 3): the wolf has heard it.
    if (const auto briefed = troubleBriefed_.find(npcId + "|" + subjectId); briefed != troubleBriefed_.end())
    {
        if (reply.mentionsTrouble)
            heardTrouble(subjectId, npcId, briefed->second);
        troubleBriefed_.erase(briefed);
    }
    // The window's free talk makes no promises (doc 83's brief; doc 84, defect 15): what the Mind reports of one said
    // there is let go, as anything it would give or take is.
    // (Where the words were said decides it, as they were said: windowAsked_. The window may have closed while the Mind
    // wrote the answer, or while the line waited its turn.)
    const auto window = dialogues_.find(subjectId);
    const bool inWindow = windowAsked_.count(npcId) > 0 || (window != dialogues_.end() && window->second.npc == npcId);
    if (!reply.promise.empty() && !inWindow)
    {
        const bool byNpc = reply.promiseBy == "npc";
        memories_.record(npcId, subjectId, {sequence_++, now(), byNpc ? "(your promise)" : "(their promise)", reply.promise});
        logEvent("promise", byNpc ? npcId : subjectId, byNpc ? subjectId : npcId, reply.promise);
        world_.promise(byNpc ? npcId : subjectId, byNpc ? subjectId : npcId, reply.promise, 3);
    }
}

void Game::talkNext(const std::string& npcId)
{
    while (!pendingNpc_.count(npcId))
    {
        const auto found = queuedTalk_.find(npcId);
        if (found == queuedTalk_.end())
            return;
        if (found->second.empty())
        {
            queuedTalk_.erase(found);
            return;
        }
        const QueuedTalk next = std::move(found->second.front());
        found->second.pop_front();
        windowNext_ = next.window;
        talk(npcId, next.playerId, next.heardText, next.voice, next.hasSense ? &next.sense : nullptr);
        windowNext_ = false;
    }
}

// --------------------------------------------------------------------------- Commands

void Game::command(Connection* c, const std::string& raw)
{
    // JSON text is UTF-8 (a browser sends nothing else): anything else is no command, so no text a client sends can put
    // bytes in the world that Postgres refuses, failing every save after.
    if (!c || raw.size() > 65536 || !json::validUtf8(raw))
        return;
    struct Hold
    {
        Game& game;
        ~Hold() { game.endHolding(); }
    } hold{*this};
    beginHolding(c);
    Value j;
    std::string error;
    if (!json::parse(raw, j, error) || !j.isObject())
        return;
    const std::string type = j.string("type");
    if (accountCommand(c, j, type))
        return;
    if (artworkCommand(c, j, type))
        return;
    if (type == "hello")
    {
        if (ticketMode())
            ticketHello(c, j);                      // hello{ticket, protocol} (doc 77, 5).
        else
            login(c, j);
        return;
    }
    const auto id = c->entityId;
    auto* player = world_.entity(id);
    if (!player)
        return;
    if (player->dead && type != "typing")
    {
        system(c, "You are dead. You cannot act until you are brought back.");
        return;
    }
    world_.noteActive(id);                          // (Farm work pays a hand who is there: doc 53, 2.6.)
    lastActiveReal_[id] = now();                    // (Company in a common room counts the active: doc 54, 1.)
    if (type == "chat")
        if (const auto p = performers_.find(id); p != performers_.end())
            p->second.lastSaid = now();             // (A performer keeping at it.)
    const std::string commandId = j.string("commandId");
    if (commandId.size() > 128)
    {
        system(c, "Command identifier exceeds the supported length.");
        return;
    }
    currentCommands_[id] = commandId;
    // Unsolicited events (a later birthday notice, say) must never replace this command's receipt after it returns.
    struct Clear
    {
        std::map<std::string, std::string>& commands;
        std::string id;
        ~Clear() { commands.erase(id); }
    } clear{currentCommands_, id};
    auto& receipts = commandReceipts_[id];
    if (!commandId.empty())
    {
        if (std::find(receipts.begin(), receipts.end(), commandId) != receipts.end())
        {
            const auto reply = responseReceipts_[id].find(commandId);
            if (reply != responseReceipts_[id].end())
                c->event(reply->second);
            else
            {
                auto ack = Value::object();
                ack.add("type", type == "chat" ? "chatAccepted" : "commandAccepted");
                ack.add("commandId", commandId);
                ack.add("requestId", j.string("requestId"));
                send(c, ack);
            }
            return;
        }
        receipts.push_back(commandId);
        if (receipts.size() > 256)
        {
            responseReceipts_[id].erase(receipts.front());
            receipts.erase(receipts.begin());
        }
    }
    Result result;
    bool report = false;
    const auto num = [&](const char* key) { return wire::number(j, key); };
    const bool walkingCommand =
        type == "move" || type == "path" || type == "pose" || type == "face" || type == "travel" || type == "travel_to";
    const auto sceneActionMoves = [&] {
        const auto action = j.string("action");
        return action == "attack" || action == "challenge" || action == "accept" || action == "ask to spar" ||
               ((action == "enter" || action == "open") && world_.door(j.string("target")));
    };
    const bool battleAction = type == "battle" && j.string("verb") != "observe" && j.string("verb") != "leave";
    const bool sceneMovement = walkingCommand || type == "visit" || type == "hunt" || type == "leaveHunt" || battleAction ||
                               (type == "action" && sceneActionMoves());
    if (type == "scene_vote" || type == "scene_reply")
    {
        // The connection owns this character. Only the native runtime decides whose current beat accepts input.
        result = type == "scene_vote" ? cinematicVote(id, j.string("instance"), j.string("beat"), j.string("option"))
                                      : cinematicReply(id, j.string("instance"), j.string("beat"), j.string("text"));
        report = !result.ok;
    }
    else if (sceneMovement && cinematicLocks(id))
    {
        result = {false, tutorialLocked(id) ? std::string{} : std::string("Your character is holding position for the scene."), {}};
        report = !tutorialLocked(id) && type != "move" && type != "pose";
    }
    else if (walkingCommand && c->movementMode == Fighting)
    {
        result = {false, player->downedLeft > 0 && !world_.inBattle(id) ? "You are down." : "You are in a fight.", {}};
        report = type != "move" && type != "pose";
    }
    else if (type == "walking")
    {
        // The client walks its own wolf where it may (free movement), and says where it is with "pose".
        c->clientWalking = j.string("mode") == "client";
        c->clientSight = j.string("sight") == "client";
        world_.setClientWalks(id, c->clientWalking && c->movementMode == FreeMovement && !c->keysWalking && !cinematicLocks(id));
    }
    else if (type == "net")
    {
        // The page's line to the server (doc 31, the health tracker), every half minute: kept for the next window.
        const auto ms = [&](const char* key) { return std::clamp(num(key), 0.0, 60000.0); };
        c->netP50 = ms("p50");
        c->netP95 = ms("p95");
        c->netMax = ms("max");
        c->netCorrections = int(std::clamp(num("corrections"), 0.0, 1e9));
        c->netAt = world_.time();
    }
    else if (type == "pose")
        pose(c, std::uint32_t(std::max(0.0, num("seq"))), num("x"), num("y"), num("facing"), num("ix"), num("iy"));
    else if (type == "move")
    {
        if (std::hypot(num("x"), num("y")) > 0 && !c->keysWalking)
        {
            c->keysWalking = true;                 // Keys: the server walks it, until the client sends poses again.
            world_.setClientWalks(id, false);
        }
        result = world_.move(id, num("x"), num("y"));
        if (const double seq = num("seq"); seq > 0)
            player->inputSeq = std::uint32_t(seq);        // Held movement: the last input applied (the motion frame says).
    }
    else if (type == "path")
    {
        // A route the server walks: held until the wolf arrives (or the player takes over with the keys).
        world_.setClientWalks(id, false);
        c->movementMode = std::max<std::uint8_t>(c->movementMode, HeldMovement);
        result = world_.moveTo(id, num("x"), num("y"));
        report = !result.ok && !tutorials_.count(id);
    }
    else if (type == "face")
    {
        result = world_.face(id, num("x"), num("y"));
        report = !result.ok;
    }
    else if (type == "stop")
        world_.stop(id);
    else if (type == "pace")
    {
        result = wire::paceCommand(world_, id, j);
        report = !result.ok;
    }
    else if (type == "travel")
    {
        const std::string target = j.string("target");
        world_.setClientWalks(id, false);          // The journey is the server's to walk (held until it ends).
        c->movementMode = std::max<std::uint8_t>(c->movementMode, HeldMovement);
        result = target.size() <= 96 ? world_.travelTo(id, target) : Result{false, "No known route to that destination.", {}};
        report = true;
    }
    else if (type == "travel_to")
    {
        // A spot clicked on the minimap or the World Map, in world tiles (World::travelToPoint): walked to by the
        // server, held until it ends, as a journey to a place is.
        world_.setClientWalks(id, false);
        c->movementMode = std::max<std::uint8_t>(c->movementMode, HeldMovement);
        result = world_.travelToPoint(id, num("x"), num("y"));
        if (result.ok)
            onTutorialAction(id, "travel_to");
        report = true;
    }
    else if (type == "cancel_travel")
    {
        result = world_.cancelTravel(id);
        report = true;
    }
    else if (type == "realmMap")
        realmMapCommand(c);                         // The realm's map, whole (RatwRealmMap.h).
    else if (type == "typing")
    {
        player->typing = j.boolean("active");
        typingExpiry_[id] = world_.time() + 3.5;
        // A deliberate overland journey can continue while writing; ordinary movement stops.
        if (!world_.travelState(id).active)
            world_.stop(id);
    }
    else if (type == "color")
    {
        player->speakingColor = int(std::clamp(num("index"), 0.0, 31.0));
        saveSoon();
    }
    else if (type == "weather" || type == "time" || type == "lighting" || type == "calendar")
    {
        result = wire::environmentCommand(world_, player->cellId, type, j.string("value"), options_.devTools);
        report = true;
        if (result.ok)
            saveSoon();
    }
    else if (type.rfind("dialogue_", 0) == 0)
        dialogueCommand(c, type, j);                // (The dialogue window: doc 83, RatwGameDialogue.cpp.)
    else if (type == "shop")
    {
        // The shop window's keeper (Trade on a wheel): its list before a nearer one's; "" lets the nearest be again.
        const auto target = j.string("target");
        if (target.empty() || !world_.society().merchant(target))
            shopWith_.erase(id);
        else
            shopWith_[id] = target;
    }
    else if (type == "trade_quote")
    {
        // What a basket line in the shop window would cost or fetch, as the trade itself would price it (the per-piece
        // ladder: a dozen is not twelve times one). Nothing changes hands. {"type": "tradeQuote", ...} answers.
        const double qty = wire::strictNumber(j, "quantity", -1);
        const auto* buy = j.find("buy");
        const auto target = j.string("target"), item = j.string("item");
        auto reply = Value::object();
        reply.add("type", "tradeQuote");
        reply.add("target", target);
        reply.add("item", item);
        reply.add("buy", buy && buy->asBool());
        reply.add("quantity", qty);
        const auto* keeper = world_.entity(target);
        EconomyResult quote{false, "Invalid trade request."};
        const bool valid = buy && buy->isBool() && qty >= 1 && qty <= 99 && qty == std::floor(qty);
        if (!valid)
            quote.message = "Invalid trade request.";
        else if (!keeper || !world_.society().merchant(target) || keeper->cellId != player->cellId ||
                 std::hypot(keeper->position.x - player->position.x, keeper->position.y - player->position.y) > 2)
            quote.message = "No accessible trader is within reach.";
        else if (const auto* life = world_.society().resident(target); keeper->posture == "lying" || (life && life->task == "sleep"))
            quote.message = "The trader is sleeping.";
        else
        {
            if (!batching_)
                world_.ensureTradePoints();
            quote = world_.society().quote(id, target, item, int(qty), buy->asBool(), accountOf(id));
        }
        reply.add("ok", quote.ok);
        reply.add("total", quote.total);
        reply.add("text", quote.message);
        send(c, reply);
    }
    else if (type == "trade")
    {
        const double qty = wire::strictNumber(j, "quantity", -1);
        const auto* buy = j.find("buy");
        // A faction's merchant and the buyer's Chapter (doc 32, 4.3): turned away, or a surcharge after.
        Result refusal;
        const auto* purse = world_.society().account(id);
        const std::int64_t before = purse ? purse->cash : 0;
        const auto* seller = world_.entity(id);
        const bool wearing = buy && buy->isBool() && !buy->asBool() && purse && seller && qty >= 1 &&
                             Society::stock(*purse, j.string("item")) - World::wornCount(*seller, j.string("item")) < qty;
        const bool lent = buy && buy->isBool() && !buy->asBool() && purse && qty >= 1 &&
                          Society::stock(*purse, j.string("item")) - lentTo(id, j.string("item")) < qty;   // (Lent to them: doc 55, 8.)
        result = wearing ? Result{false, "You are wearing or holding it: take it off first.", {}}
               : lent    ? Result{false, "That is lent to you; it isn't yours to sell.", {}}
               : qty >= 1 && qty <= 99 && qty == std::floor(qty) && buy && buy->isBool()
                     ? (!factionTrade(id, j.string("target"), buy->asBool(), refusal)
                            ? refusal
                            : world_.trade(id, j.string("target"), j.string("item"), int(qty), buy->asBool(), accountOf(id)))
                     : Result{false, "Invalid trade request.", {}};
        if (result.ok && buy && buy->asBool())
            if (const auto* after = world_.society().account(id))
                afterFactionTrade(id, j.string("target"), before - after->cash);
        if (result.ok && world_.storyListens("trade done"))   // (Doc 85, Phase 8: a trade done, for a story that listens.)
        {
            const auto* after = world_.society().account(id);
            const std::int64_t moved = after ? after->cash - before : 0;
            world_.recordEvent({"trade done", id, j.string("target"), player->cellId, 0, 0, json::utf8Prefix(j.string("item"), 40),
                                int(qty), moved < 0 ? -moved : moved, buy->asBool() ? "bought" : "sold"});
        }
        {
            // The shop window's receipt: the line it sent, done or refused, in the world's words.
            auto receipt = Value::object();
            receipt.add("type", "tradeResult");
            receipt.add("target", j.string("target"));
            receipt.add("item", j.string("item"));
            receipt.add("buy", buy && buy->asBool());
            receipt.add("quantity", qty);
            receipt.add("ok", result.ok);
            receipt.add("text", result.message);
            // Bought or sold through a conversation's shop window (doc 83): the keeper's word on it, said aloud (once in
            // a few seconds, however many lines the basket had).
            if (auto d = dialogues_.find(id); result.ok && d != dialogues_.end() && d->second.inShop && d->second.npc == j.string("target") &&
                                              world_.time() - d->second.changed >= 3)
            {
                auto q = dialogueQuery(id, d->second);
                std::string sold;
                if (talk_.expand("#shop_sold#", q, 0, std::uint64_t(world_.time() * 1000) ^ std::hash<std::string>{}(id), sold) && !sold.empty())
                {
                    d->second.changed = world_.time();
                    d->second.line = sold;
                    receipt.add("said", sold);
                    dialogueSpeak(d->second.npc, id, sold);
                }
            }
            send(c, receipt);
        }
        if (result.ok && buy && buy->asBool())
            makersScent(id, j.string("target"), j.string("item"), int(qty));   // (Bought from its maker: doc 55, 4.)
        else if (result.ok && buy && !buy->asBool())
            moveScents(id, j.string("target"), j.string("item"), int(qty), false);   // (Sold: their records go, oldest first.)
        report = true;
        if (result.ok)
        {
            world_.fitWorn(id);
            record(Economy | Character, id);
        }
    }
    else if (type == "mask")
    {
        // Masking oil (doc 35): one's scent, and that of what one carries, hidden for a few hours.
        result = world_.maskScent(id);
        report = true;
        if (result.ok)
            record(Economy | Character, id);
    }
    else if (type == "giftwork")
    {
        // A Gift at work (doc 43): lent to a workshop near by, or Mend, Shortcut, Lighten Load, Dowse, Echo, Carry.
        result = world_.useWorkGift(id, j.string("ability"), j.string("target"));
        report = true;
        if (result.ok)
        {
            record(Economy | Character, id);
            onTutorialAction(id, "giftwork");
            if (const auto* a = gifts::ability(j.string("ability")))   // (A Gift used outside a fight: doc 58's storylines.)
            {
                world_.recordEvent({"gift used", id, {}, player->cellId, 0, 0, a->family, 0, 0, a->id});
                if (World::isMaverick(*player))
                    world_.reportQuickenedPower(id, a->name);
            }
        }
    }
    else if (type == "warden")
    {
        result = wardenCommand(c, j.string("verb", "list"), j.string("target"));
        report = true;
    }
    else if (type == "case")
    {
        result = caseCommand(c, j.string("verb", "list"), j.string("target"));
        report = true;
    }
    else if (type == "repair")
    {
        // Mending worn gear at a shop that deals in it (doc 35): the fee to the shop.
        result = world_.repairGear(id, j.string("target"), j.string("item"));
        report = true;
        if (result.ok)
            record(Economy | Character, id);
    }
    else if (type == "hunt" || type == "forage" || type == "leaveHunt")
    {
        // Hunting and foraging (doc 41): out in the wild.
        result = type == "hunt" ? storyHunt(id) : type == "forage" ? world_.forage(id) : world_.leaveHunt(id);
        report = true;
        if (result.ok && type == "forage")
            record(Economy | Character, id);
    }
    else if (type == "tutorial_skip")
    {
        finishPlayableTutorial(c, id, true);
        result = {true, {}, {}};
    }
    else if (type == "tutorial_reply")
    {
        onTutorialReply(c, id, int(num("index")));
        result = {true, {}, {}};
    }
    else if (type == "ui_event")
    {
        onTutorialUiEvent(id, j.string("event"), j.string("modal"));
        result = {true, {}, {}};
    }
    else if (type == "container_take")
    {
        result = world_.takeFromContainer(id, j.string("container"), j.string("item"), j.boolean("all"));
        report = true;
        if (result.ok)
        {
            record(Economy | Character, id);
            onTutorialAction(id, "container_take");
            sendSnapshot(c);
        }
    }
    else if (type == "gather" || type == "eat")
    {
        result = type == "gather" ? world_.gather(id) : world_.eat(id);
        report = true;
        if (result.ok)
        {
            record(Economy | Character, id);
            if (type == "eat")
                onTutorialAction(id, "eat");
        }
    }
    else if (type == "front" && options_.devTools)
    {
        // A squall of the given weather over the player, 45 tiles across, drifting east for six hours (doc 29, phase 7).
        Weather kind = Weather::Rain;
        const auto value = j.string("value");
        const std::map<std::string, Weather> kinds{{"rain", Weather::Rain}, {"storm", Weather::Storm}, {"fog", Weather::Fog},
                                                   {"snow", Weather::Snow}, {"overcast", Weather::Overcast}, {"sandstorm", Weather::Sandstorm}};
        if (const auto k = kinds.find(value); k != kinds.end())
            kind = k->second;
        const auto* c = world_.cell(player->cellId);
        result = c && c->outdoors ? world_.spawnFront(kind, c->worldX + player->position.x, c->worldY + player->position.y, 45, 0, 6, true)
                                  : Result{false, "Fronts are called up outdoors.", {}};
        if (result.ok && c && !c->seasonalWeather)
            world_.useSeasonalWeather(c->id);      // The cell follows the field again, so the front shows.
        report = true;
        if (result.ok)
            saveSoon();
    }
    else if (type == "wind" && options_.devTools)
    {
        const std::string value = j.string("value");
        if (value != "east" && value != "west" && value != "north" && value != "calm" && value != "live")
        {
            system(c, "Unknown wind preset.");
            return;
        }
        const double pi = std::acos(-1.0);
        const double direction = value == "west" ? pi : value == "north" ? -pi * .5 : 0.0;
        result = world_.setWind(player->cellId, direction, value == "calm" ? 0.0 : .5, value == "live");
        report = true;
        saveSoon();
    }
    else if (type == "faction")
    {
        if (!factionCommand(c, j, result))
            result = {false, "That isn't something a faction does.", {}};
        report = !result.message.empty();
    }
    else if (type == "chapter")
    {
        if (!chapterCommand(c, j, result))
            result = {false, "That isn't something a Chapter does.", {}};
        report = !result.message.empty();
    }
    else if (type == "social")
    {
        if (!socialCommand(c, j, result))
            result = {false, "That isn't something you can do.", {}};
        report = !result.message.empty();
    }
    else if (type == "names")
    {
        if (!namesCommand(c, j, result))
            result = {false, "That isn't something you can do with a name.", {}};
        report = true;
    }
    else if (type == "party")
    {
        if (!partyCommand(c, j, result))
            result = {false, "That isn't something a party does.", {}};
        partyEvents();
        report = true;
    }
    else if (type == "safety")
    {
        // Mute, block and report (doc 50, Phase 2).
        if (!safetyCommand(c, j, result))
            result = {false, "That isn't something you can do.", {}};
        report = !result.message.empty();
    }
    else if (type == "book")
    {
        // Story books (doc 51, Phase 7): starting, linking scenes, chapters, sharing, finishing, volumes, the shelf.
        if (!bookCommand(c, j, result))
            result = {false, "That isn't something a book does.", {}};
        report = !result.message.empty();
    }
    else if (type == "tie")
    {
        // Ending one's tie early (doc 52, Phase 3).
        if (!tieCommand(c, j, result))
            result = {false, "That isn't something a tie does.", {}};
        report = !result.message.empty();
    }
    else if (type == "vouch")
    {
        // Vouching for a wolf to a resident (doc 52, Phase 5).
        if (!vouchCommand(c, j, result))
            result = {false, "That isn't something you can vouch for.", {}};
        report = !result.message.empty();
    }
    else if (type == "mentor")
    {
        // Mentoring newcomers (doc 52, Phase 2): opting in or out, available or busy.
        if (!mentorCommand(c, j, result))
            result = {false, "That isn't something a mentor does.", {}};
        report = !result.message.empty();
    }
    else if (type == "howl")
    {
        // The gathering howl (doc 51, Phase 6): a howl, or joining one near.
        result = howl(id);
        report = true;
    }
    else if (type == "board")
    {
        boardCommand(c, j, result);                 // Notice boards (doc 54, 2).
        report = !result.message.empty();
    }
    else if (type == "lodge")
    {
        lodgeCommand(c, j, result);                 // Renting by individuals (doc 54, 4).
        report = true;
    }
    else if (type == "archive")
    {
        archiveCommand(c, j, result);               // Archive work (doc 54, 7).
        report = !result.message.empty();
    }
    else if (type == "journal")
    {
        sendJournal(c);                             // Lore, bestiary, herbarium, places (doc 54, 7).
        return;
    }
    else if (type == "festival")
    {
        festivalCommand(c, j, result);              // Festivals' contests (doc 54, 6).
        report = !result.message.empty();
    }
    else if (type == "table")
    {
        tableCommand(c, j, result);                 // Tavern games (doc 54, 5).
        report = !result.message.empty();
    }
    else if (type == "stall")
    {
        stallCommand(c, j, result);                 // Market stalls (doc 54, 3).
        report = !result.message.empty();
        if (j.string("verb") == "buy")
        {
            // A player's stall bought from in the shop window: its receipt, as a keeper's trade gives one.
            auto receipt = Value::object();
            receipt.add("type", "tradeResult");
            receipt.add("target", j.string("id"));
            receipt.add("item", j.string("item"));
            receipt.add("buy", true);
            receipt.add("quantity", wire::number(j, "quantity"));
            receipt.add("ok", result.ok);
            receipt.add("text", result.message);
            send(c, receipt);
        }
    }
    else if (type == "perform")
    {
        performCommand(c, j, result);               // Performing in a common room (doc 54, 1).
        report = true;
    }
    else if (type == "pact")
    {
        pactCommand(c, j, result);                  // Pacts (doc 55, 8).
        report = true;
    }
    else if (type == "lend" || type == "lendAnswer" || type == "return")
    {
        // Lending (doc 55, 8): {"target", "item", "quantity", "days"}; the one offered answers {"accept"}; the borrower
        // returns {"loan"}.
        if (type == "lend")
            lendCommand(c, j, result);
        else if (type == "lendAnswer")
            lendAnswer(c, j.boolean("accept"), result);
        else
            returnLoan(c, j, result);
        report = true;
    }
    else if (type == "groom" || type == "groomAnswer")
    {
        // Grooming (doc 55, 7): {"target": id or "self", "words"}; the one asked answers {"accept": bool}.
        if (type == "groom")
            groomCommand(c, j, result);
        else
            groomAnswer(c, j.boolean("accept"), result);
        report = true;
    }
    else if (type == "storyteller")
    {
        // Storytellers and tales (doc 58): apply, save, start, invite, admit, tick, narrate, npc, roll, visitor, dismiss,
        // prize, call, end; participants accept, decline, ask, roll; star (a credits screen). Development only: "approve"
        // makes one's own account a storyteller.
        if (options_.devTools && j.string("verb") == "approve")
        {
            decideStoryteller(accountKey(c), true, "dev", {});
            result = {true, "You are a storyteller (development).", {}};
        }
        else
            storytellerCommand(c, j, result);
        if ((j.string("verb") == "save" || (j.string("verb") == "edit" && !result.ok)) && !j.string("request").empty())
        {
            auto reply = json::Value::object();
            reply.add("type", "tale_save_result");
            reply.add("request", json::utf8Prefix(j.string("request"), 80));
            reply.add("ok", result.ok);
            reply.add("tale", result.targetId);
            reply.add("message", result.message);
            send(c, reply);
        }
        report = true;
    }
    else if (type == "storyline")
    {
        // Storylines (doc 58): {"verb": "track"|"take"|"abandon"|"leave", "storyline", "step", "objective"}. Development only:
        // "give" {template, cast} begins one for oneself, as the DM's storyline.give would.
        if (options_.devTools && j.string("verb") == "give")
            result = giveStoryline(id, j.string("template"), j.object("cast"), "dm", "");
        else
            storylineCommand(c, j, result);
        report = true;
    }
    else if (type == "project")
    {
        // Town projects (doc 57, 4): {"verb": "give"|"handin"|"work", "project", "coins"|"item"+"quantity", "shown"}.
        // Development only: {"verb": "post", "kind"} posts one in the town one stands in; "complete" finishes one by hand.
        if (options_.devTools && j.string("verb") == "post")
        {
            result = postProject(j.string("kind", "cover"), world_.communityOf(player->cellId), "", -1, -1, "", "dev");
            if (const auto* p = result.ok ? projects_.find(result.targetId) : nullptr)
                result.message = names::capitalised(p->title) + " is posted (" + p->id + ").";
        }
        else if (options_.devTools && j.string("verb") == "complete")
            result = completeProject(j.string("project"));
        else
            projectCommand(c, j, result);
        report = true;
    }
    else if (type == "contract" && options_.devTools)
    {
        // Development only (doc 83, Phase 2's look): {"verb": "courier", "poster", "to", "reward"} posts a letter at the
        // market one stands in, from one resident to another, to be asked about at its keepers.
        const auto* here = world_.roadMarketOf(player->cellId);
        const auto* poster = world_.entity(j.string("poster"));
        const auto* to = world_.entity(j.string("to"));
        if (j.string("verb") != "courier" || !here || !poster || !to || !poster->npc || !to->npc)
            result = {false, "A letter needs a market here, a resident to send it and one to receive it.", {}};
        else
        {
            const auto& k = world_.postContract("courier", poster->id, here->id, to->id, std::int64_t(wire::number(j, "reward", 6)), 3,
                                                "a letter for " + labelFor(id, to->id));
            result = {true, "Posted " + k.id + ": " + k.detail + " (" + std::to_string(k.reward) + "p).", k.id};
            record(Roads | Economy, id);
        }
        report = true;
    }
    else if (type == "visit" && options_.devTools)
    {
        // Development only (doc 83, Phase 3's look): put one's wolf beside a resident (the DM's move, World::teleport),
        // to look at their dialogue.
        const auto* npc = world_.entity(j.string("npc"));
        result = {false, "No such resident.", {}};
        if (npc && npc->npc && !npc->dead)
            for (const auto& [dx, dy] : std::vector<std::pair<double, double>>{{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}})
                if ((result = world_.teleport(id, npc->cellId, npc->position.x + dx, npc->position.y + dy)).ok)
                    break;
        report = true;
    }
    else if (type == "give" || type == "giveAnswer")
    {
        // Giving (doc 55, 3): {"target", "item", "quantity", "coins"}; the one offered answers {"accept": bool}.
        if (type == "give")
            giveCommand(c, j, result);
        else
            giveAnswer(c, j.boolean("accept"), result);
        report = true;
    }
    else if (type == "letter" || type == "letters")
    {
        // Letters (doc 55): write, read, keep, burn, send on, reply; "letters" asks for the case.
        auto k = j;
        if (type == "letters")
            k.set("verb", "list");
        letterCommand(c, k, result);
        report = !result.message.empty();
    }
    else if (type == "known")
    {
        // Known wolves: tags, notes, forgetting, recaps (doc 50, Phase 4).
        if (!knownCommand(c, j, result))
            result = {false, "That isn't something you can do.", {}};
        report = !result.message.empty();
    }
    else if (type == "circle")
    {
        // Circles: making, inviting, roles, nights, sharing (doc 50, Phase 5).
        if (!circleCommand(c, j, result))
            result = {false, "That isn't something a circle does.", {}};
        report = !result.message.empty();
    }
    else if (type == "friends")
    {
        // Friends: requests, answers, sharing (doc 50, Phase 3).
        if (!friendsCommand(c, j, result))
            result = {false, "That isn't something friends do.", {}};
        report = !result.message.empty();
    }
    else if (type == "profile")
    {
        // The roleplay profile, status, walk-up, handle, experience and settings (doc 50, Phase 1).
        if (!profileCommand(c, j, result))
            result = {false, "That isn't something a profile does.", {}};
        report = !result.message.empty();
        if (result.ok)
            record(Character, id);
    }
    else if (type == "wardens")
    {
        // Keeping the secret (doc 53, 4): at a resident of the Warden Order, tell of a Quickened wolf one saw, or vouch.
        const auto at = j.string("at"), about = j.string("about"), verb = j.string("verb");
        const auto* warden = world_.entity(at);
        const auto* order = warden ? factions_.memberOf(at) : nullptr;
        if (!warden || !order || order->first != "warden_order" ||
            std::hypot(warden->position.x - player->position.x, warden->position.y - player->position.y) > 3 || warden->cellId != player->cellId)
            result = {false, "Find a Warden of the Order to speak to.", {}};
        else
            result = verb == "tell" ? world_.tellWardens(id, about) : verb == "vouch" ? world_.vouchToWardens(id, about)
                                                                               : Result{false, "Tell or vouch?", {}};
        report = true;
    }
    else if (type == "post")
    {
        result = world_.practiseAtPost(id);         // At a training ground's post (doc 53, 5).
        report = true;
    }
    else if (type == "work")
    {
        // Working together (doc 53): {"verb": "lend", "with": id, "role": r} / "ask", "to": id / "leave".
        const auto verb = j.string("verb");
        result = verb == "lend" ? world_.lendAPaw(id, j.string("with"), j.string("role"))
                 : verb == "start" ? world_.helpAtWork(id, j.string("at"))
                 : verb == "watch" ? world_.keepWatch(id, j.boolean("on", true))
                 : verb == "ask" ? world_.askToLend(id, j.string("to"))
                 : verb == "leave" ? world_.leaveWork(id)
                                   : Result{false, "That isn't something work does.", {}};
        report = true;
    }
    else if (type == "partners")
    {
        // Settings (doc 53): Allow hunting partners, Allow work partners; kept with the character.
        result = world_.setPartners(id, j.string("kind"), j.boolean("on", true));
        report = true;
        if (result.ok)
            record(Character, id);
    }
    else if (type == "noPvp")
    {
        // Settings: auto-decline fights with players (doc 40's fight start), kept with the character.
        result = world_.setNoPvp(id, j.boolean("on"));
        report = true;
        if (result.ok)
            record(Character, id);
    }
    else if ((type == "gift" || type == "grant") && options_.devTools)
    {
        // Development only: a Gift (who has one is the setting's to decide: the Dungeon Master, in time), or goods made.
        if (type == "gift")
            result = world_.giveGift(id, j.string("gift"), j.boolean("quickened"));
        else
            result = world_.society().create(id, j.string("item"), std::clamp(int(j.number("quantity", 1)), 1, 9), "development grant")
                         ? Result{true, "Granted.", {}}
                         : Result{false, "Not a good that can be made.", {}};
        report = true;
        if (result.ok)
            record(Economy | Character, id);
    }
    else if (type == "practice" && options_.devTools)
    {
        // Development only (doc 49): set a skill, and what it has gained today ("today": its soft limit eases it off).
        result = world_.setPractice(id, j.string("skill"), j.number("value", -1), j.has("today") ? j.number("today", -1) : -1);
        report = true;
        if (result.ok)
            record(Character, id);
    }
    else if (type == "socialLevel" && options_.devTools)
    {
        // Development only (doc 52): one's own wolf's social XP set so the account stands at a social level (mentors are
        // level 5), for trying out what levels open.
        const int level = std::clamp(int(j.number("level", 1)), 1, 30);
        social_.points[id] = 0;
        social_.points[id] = int(std::max<long long>(0, practice::xpFor(level) - socialXp(id)));
        result = {true, "Social level " + std::to_string(level) + ".", {}};
        report = true;
        saveSoon();
    }
    else if (type == "deed" && options_.devTools)
    {
        // Development only (doc 56): a deed of `kind` by one's wolf here, for its town, seen by whoever is near; with
        // `coin`, the nearest resident who saw it coins its nickname at once.
        const auto made = recordDeed(j.string("kind", "broke_camp"), {id}, "town:" + world_.lawTown(player->cellId), player->cellId, "dev",
                                     j.string("detail"));
        if (auto* d = made.empty() ? nullptr : fame_.find(made); d && j.boolean("coin") && d->nickname.empty())
            for (const auto& w : d->witnesses)
                if (const auto* e = world_.entity(w.id); e && e->npc && coinNickname(*d, w.id))
                    break;
        result = made.empty() ? Result{false, "No such kind of deed.", {}} : Result{true, "A deed: " + made + ".", {}};
        report = true;
    }
    else if (type == "acquaint" && options_.devTools)
    {
        // Development only (doc 52): a resident comes to know one's wolf this much better (a matchmaker points only at
        // wolves it knows), for trying out what that opens.
        const auto* npc = world_.entity(j.string("npc"));
        if (!npc || !npc->npc)
            result = {false, "No such resident.", {}};
        else
        {
            world_.bonds().change(npc->id, id, {0, 0, std::clamp(j.number("familiarity", 10), 0.0, 100.0), 0, 0}, world_.calendarDays());
            result = {true, "They know you a little better.", {}};
            saveSoon();
        }
        report = true;
    }
    else if (type == "dev" || type == "devCommands")
        devCommand(c, j);
    else if (type == "battle")
    {
        if (!battleCommand(c, j, result))
            result = {false, "You can't do that in a fight.", {}};
        report = !result.ok;                       // What happened is in the fight's own log; only a refusal is said.
        if (result.ok)
            record(Character, id);
    }
    else if (type == "action")
    {
        const std::string target = j.string("target"), action = j.string("action");
        const auto beforeCell = player->cellId;
        const auto distanceTo = [&](const Entity& e) {
            return std::hypot(e.position.x - player->position.x, e.position.y - player->position.y);
        };
        if (target.empty() && (action == "look" || action == "listen" || action == "smell" || action == "wait" || action == "sit" ||
                               action == "lay" || action == "crouch" || action == "stand" || action == "session_end"))
        {
            operatorActivity_[id] = now();
            if (action == "look")
                system(c, world_.cell(player->cellId)->description + "\n" +
                              wire::environmentDescription(*world_.cell(player->cellId), world_.environmentAt(player->cellId)));
            else if (action == "listen")
            {
                listenPulseUntil_[id] = world_.time() + 20.0;
                onTutorialAction(id, "listen");
                // Listening updates auditory awareness visually via soundwaves without dumping chatter into chat.
            }
            else if (action == "smell")
            {
                // Active /smell sweep intensifies misty scent hazes for POIs, trails, and sneaking wolves for 18s.
                scentPulseUntil_[id] = world_.time() + 18.0;
                onTutorialAction(id, "smell");
                const auto lmHits = world_.landmarkScentHits(id);
                if (player->smell <= 0 || player->noseHealth <= 0)
                    system(c, "You cannot distinguish scents with your nose in its current condition.");
                else
                {
                    // Close landmark: give its rich atmospheric scent reading and emit `poi smelled` for quests.
                    // Distant landmarks and sneaking wolves are conveyed visually via skill-scaled misty hazes on the map.
                    bool toldCloseLandmark = false;
                    for (const auto& hit : lmHits)
                    {
                        const auto* lm = world_.landmark(hit.id);
                        if (!lm)
                            continue;
                        if (hit.distance <= 6.0 && !toldCloseLandmark)
                        {
                            toldCloseLandmark = true;
                            discoverLandmark(c, *player, *lm);
                            const std::string body = !lm->scentText.empty() ? lm->scentText
                                : ("Up close, " + lm->name + " carries the scent of " + lm->scentSummary + ".");
                            system(c, lm->name + " (scent): " + body);
                            world_.recordEvent({"poi smelled", id, lm->id, lm->cellId, 0, 0, {}, int(lm->x), int(lm->y), lm->kind});
                            sharePoiActionWithParty(*player, *lm, "poi smelled", "scents", body);
                        }
                    }
                }
                // Out in the wild the nose finds game trails (drawn as misty trails on the map).
                world_.smellTracks(id);
                // Active social & scent NPC investigation trails (shared across your whole party!).
                if (const auto trail = world_.sniffTrailCase(id, true, partyMemberIds(id)); trail.ok)
                {
                    system(c, trail.message);
                    record(Character, id);
                }
                // Faction scent-sweep / hidden cache checks in the current cell.
                onFactionMissionPoi(id, {}, player->cellId, "smell");
                world_.trainNose(id);                   // The nose sharpens with use.
            }
            else if (action == "session_end")
            {
                social_.endFor(id, now());
                afterSocial();
                system(c, "Your active scene has ended. Qualified contributions have been settled by the server.");
            }
            else if (action == "wait")
            {
                world_.stop(id);
            }
            else if (action == "crouch")
            {
                result = world_.setPosture(id, "crouching");
            }
            else
            {
                const bool wasCrouching = player->posture == "crouching";
                result = world_.setPosture(id, action == "sit" ? "sitting" : action == "lay" ? "lying" : "standing");
                if (!(action == "stand" && wasCrouching))
                {
                    auto post = parsePost("/" + action);
                    if (player->posture == "rising")
                        for (auto& segment : post.segments)
                            if (segment.kind == "state" && segment.text == "stands up.")
                                segment.text = "begins to stand.";
                    publish(id, post, Voice::Speak);
                }
            }
        }
        else if (action == "mark" || action == "trace")
        {
            std::string msg;
            const std::string note = !j.string("text").empty() ? j.string("text") : target;
            leaveTrailMark(c, *player, note, msg);
            if (!msg.empty())
                system(c, msg);
        }
        else if (action == "smell_poi" || action == "examine_poi" || action == "listen_poi" || action == "search_poi")
        {
            const auto* lm = world_.landmark(target);
            if (!lm || lm->cellId != player->cellId)
            {
                system(c, "That landmark is not here.");
                return;
            }
            const double dist = std::hypot(lm->x - player->position.x, lm->y - player->position.y);
            if (dist > 6.5)
            {
                system(c, "Move closer to " + lm->name + " first.");
                return;
            }
            discoverLandmark(c, *player, *lm);
            if (onSumpCampaignPoi(c, id, action, lm->id) || onKeepersCampaignPoi(c, id, action, lm->id) ||
                onWardenCampaignPoi(c, id, action, lm->id) || onWatchCampaignPoi(c, id, action, lm->id))
            {
                saveSoon();
                return;
            }
            std::string body;
            if (action == "smell_poi")
            {
                if (player->smell <= 0 || player->noseHealth <= 0)
                {
                    system(c, "You cannot distinguish scents with your nose in its current condition.");
                    return;
                }
                body = !lm->scentText.empty() ? lm->scentText
                    : !lm->scentSummary.empty() ? ("Up close, " + lm->name + " carries the scent of " + lm->scentSummary + ".")
                    : ("You nose over " + lm->name + ", catching only earth, stone, and open weather.");
                system(c, lm->name + " (scent): " + body);
                world_.trainNose(id);
                world_.recordEvent({"poi smelled", id, lm->id, lm->cellId, 0, 0, {}, int(lm->x), int(lm->y), lm->kind});
                sharePoiActionWithParty(*player, *lm, "poi smelled", "scents", body);
            }
            else if (action == "examine_poi")
            {
                body = !lm->lookText.empty() ? lm->lookText
                    : ("You study " + lm->name + " closely.");
                system(c, lm->name + ": " + body);
                world_.recordEvent({"poi examined", id, lm->id, lm->cellId, 0, 0, {}, int(lm->x), int(lm->y), lm->kind});
                sharePoiActionWithParty(*player, *lm, "poi examined", "examines", body);
            }
            else if (action == "listen_poi")
            {
                body = !lm->listenText.empty() ? lm->listenText
                    : ("You prick your ears beside " + lm->name + ", hearing only the shift of wind and ground.");
                system(c, lm->name + " (sound): " + body);
                world_.recordEvent({"poi listened", id, lm->id, lm->cellId, 0, 0, {}, int(lm->x), int(lm->y), lm->kind});
                sharePoiActionWithParty(*player, *lm, "poi listened", "listens beside", body);
            }
            else if (action == "search_poi")
            {
                body = !lm->searchText.empty() ? lm->searchText
                    : ("You nose and paw carefully around " + lm->name + ", finding nothing hidden loose.");
                system(c, lm->name + " (search): " + body);
                world_.recordEvent({"poi searched", id, lm->id, lm->cellId, 0, 0, {}, int(lm->x), int(lm->y), lm->kind});
                sharePoiActionWithParty(*player, *lm, "poi searched", "searches", body);
            }
            if (!body.empty())
            {
                auto card = Value::object();
                card.add("type", "poiInspect");
                card.add("id", lm->id);
                card.add("name", lm->name);
                card.add("kind", lm->kind);
                card.add("glyph", lm->glyph);
                card.add("action", action);
                card.add("text", body);
                card.add("hasScent", !lm->scentText.empty() || !lm->scentSummary.empty());
                card.add("hasLook", true);
                card.add("hasSearch", !lm->searchText.empty());
                card.add("hasListen", !lm->listenText.empty());
                send(c, card);
            }
            saveSoon();
        }
        else if (action == "talk" || action == "speak")
        {
            const auto* npc = world_.entity(target);
            if (!npc || !npc->npc || !world_.shown(id, target))
            {
                system(c, "You cannot see that wolf.");
                return;
            }
            if (npc->transient)
            {
                if (world_.hearingClarity(target, id) >= 0.25 &&
                    (trySumpCampaignTalk(c, id, target) || tryKeepersCampaignTalk(c, id, target) ||
                     tryWardenCampaignTalk(c, id, target) || tryWatchCampaignTalk(c, id, target)))
                    return;
                system(c, world_.storyFoeOf(target)              ? "They want a fight, not your conversation."
                          : world_.hostile(target)              ? "They want your purse, not your conversation."
                          : world_.visitorLeaves(target) >= 0 ? npc->name + " has nothing to say to you just now."
                                                              : "The carters are too busy with the road to talk.");
                return;
            }
            if (world_.hearingClarity(target, id) < 0.25)
            {
                system(c, "Move closer so that wolf can hear you.");
                return;
            }
            onFactionMissionNpcTalk(id, target);
            if (trySumpCampaignTalk(c, id, target) || tryKeepersCampaignTalk(c, id, target) ||
                tryWardenCampaignTalk(c, id, target) || tryWatchCampaignTalk(c, id, target))
                return;
            // Talk opens the dialogue window on the `talk` entry (doc 84 §13.1.3, Phase 12): everything a resident says
            // to a player is said there. (Before it, Docs/Design/29's talk target: what the player wrote next in chat went
            // to them. With residentsAnswerChat, as then.)
            if (options_.residentsAnswerChat)
            {
                auto chosen = Value::object();
                chosen.add("type", "talkTarget");
                chosen.add("id", target);
                chosen.add("name", names::capitalised(labelFor(id, target)));
                send(c, chosen);
            }
            else
                dialogueOpen(c, target, "talk");
        }
        else if (action == "steal" || action == "report" || action == "pay fine")
        {
            const auto done = action == "steal" ? world_.steal(id, target) : action == "report" ? world_.report(id, target) : world_.payFine(id, target);
            system(c, done.message);
            if (done.ok)
                record(Economy | Crime | Character, id);
        }
        else if (action == "challenge" && blocked(id, target))
            system(c, names::capitalised(labelFor(id, target)) + " isn't taking challenges.");   // (Blocked: the ordinary refusal, doc 50.)
        else if (action == "attack" || action == "pay" || action == "challenge")
        {
            const auto done = action == "pay" ? world_.payBandits(id, target) : world_.attack(id, target, j.string("terms"));
            system(c, done.message);
            if (done.ok)
                record(Economy | Crime | Roads | Character, id);
            updateMovementModes();
        }
        else if (action == "accept" || action == "decline")
        {
            const auto* challenge = world_.challengeTo(id);
            if (action == "accept" && challenge && cinematicLocks(challenge->from))
            {
                system(c, "The challenger is holding position for a scene.");
                return;
            }
            const auto done = world_.answerChallenge(id, action == "accept");
            system(c, done.message);
            updateMovementModes();
        }
        else if (action == "hold sword" || action == "stow sword" || action == "take")
        {
            const auto done = action == "hold sword" ? (world_.inBattle(id) ? world_.battleAct(id, "hold") : world_.holdItem(id, "sword"))
                              : action == "stow sword" ? (world_.inBattle(id) ? world_.battleAct(id, "stow") : world_.stowItem(id))
                                                       : world_.takeItem(id, target);
            system(c, done.message);
            if (done.ok)
                record(Economy | Character, id);
        }
        else if (action == "wear" || action == "take off")
        {
            // Doc 35: "wear" targets "<item>" or "<item>@<slot or fur spot>"; "take off" targets "<slot>" or "<spot>@<item>".
            const auto at = target.find('@');
            const auto first = target.substr(0, at), second = at == std::string::npos ? std::string() : target.substr(at + 1);
            const auto done = action == "wear" ? world_.wear(id, first, second) : world_.takeOff(id, first, second);
            system(c, done.message);
            if (done.ok)
            {
                record(Character, id);
                if (action == "wear")
                    onTutorialAction(id, "wear:" + first);
            }
        }
        else if (action == "struggle" || action == "tend")
        {
            const auto done = action == "struggle" ? world_.struggleUp(id) : world_.tendWounds(id, target);
            system(c, done.message);
            if (done.ok)
                record(Character, id);
        }
        else if (action == "warden dossiers")
        {
            const auto done = wardenCommand(c, "list", "");
            if (!done.message.empty())
                system(c, done.message);
        }
        else if (action == "ask about rumors")
        {
            const auto done = wardenCommand(c, "ask", target);
            if (!done.message.empty())
                system(c, done.message);
        }
        else if (action == "offer candidateship" || action == "offer recruitment")
        {
            const auto done = wardenCommand(c, "recruit", target);
            if (!done.message.empty())
                system(c, done.message);
        }
        else if (action == "offer custody")
        {
            const auto done = wardenCommand(c, "custody", target);
            if (!done.message.empty())
                system(c, done.message);
        }
        else if (action == "take case")
        {
            const auto* openCase = world_.openCaseByVictim(target);
            const auto done = caseCommand(c, "take", openCase ? openCase->id : target);
            if (!done.message.empty())
                system(c, done.message);
        }
        else if (action == "ask about case")
        {
            const auto done = caseCommand(c, "ask", target);
            if (!done.message.empty())
                system(c, done.message);
        }
        else if (action == "confront quarry")
        {
            const auto done = caseCommand(c, "confront", target);
            if (!done.message.empty())
                system(c, done.message);
        }
        else if (action == "parley quarry")
        {
            const auto done = caseCommand(c, "parley", target);
            if (!done.message.empty())
                system(c, done.message);
        }
        else if (action == "ask for work")
        {
            std::string list;
            for (const auto* k : world_.contractsNear(id))
                list += "\n  " + k->id + "  " + k->detail + (k->reward ? " (" + std::to_string(k->reward) + " pennies)" : std::string());
            system(c, list.empty() ? "There is no work to be had here just now." : "Work to be had:" + list);
        }
        else if (action.rfind("offer ", 0) == 0)
            offerContract(c, target, action.substr(6));   // (An older client's offer window: doc 83, Phase 2.)
        else if (action.rfind("hand over ", 0) == 0)
        {
            const auto given = world_.handOverLetter(id, action.substr(10));
            if (!given.ok)
                system(c, given.message);
            else
                record(Roads | Economy | Character, id);   // (The world told them: "You hand ... the letter".)
        }
        else if (action.rfind("take ", 0) == 0)
        {
            const auto taken = world_.takeContract(id, action.substr(5));
            system(c, taken.message);
            if (taken.ok)
                record(Roads | Economy | Character, id);
        }
        else if (action == "apprentice")
        {
            // Whether they take you on is theirs to decide: they must know and trust you (Society::apprentice).
            const auto* npc = world_.entity(target);
            if (!npc || !npc->npc || world_.visionClarity(id, target) <= 0 || distanceTo(*npc) > 3)
            {
                system(c, "Come closer to the one you would learn from.");
                return;
            }
            const auto taken = world_.apprentice(id, target);
            system(c, taken.message);
            if (taken.ok)
                record(Careers | Economy | Character, id);
        }
        else if (action == "ask to join" || action.rfind("hire for ", 0) == 0)
        {
            result = askAlong(id, target, action != "ask to join");
            report = true;
        }
        else if (action.rfind("trouble:", 0) == 0)
        {
            result = troubleAction(id, target, action);   // (A resident's trouble: doc 57, 3.)
            report = !result.message.empty();
        }
        else if (action == "wait here" || action == "follow me" || action == "go home" || action == "dismiss")
        {
            result = orderCompanion(id, target, action);
            report = !result.ok;
        }
        else if (action.rfind("introduce", 0) == 0)
        {
            // An introduction is said aloud, so whoever hears it learns the name: the page sends it as speech ("I'm
            // Kestrel."). Said here as an action, it is only a reminder of how.
            system(c, "Introduce yourself aloud: say \"I'm\" and the name you go by.");
        }
        else if (action == "ask about our standing" || action.rfind("pay for a report (", 0) == 0 || action == "ask for missions" ||
                 action.rfind("give a tithe (", 0) == 0 || action == "tell of an expulsion" || action.rfind("deliver mission-", 0) == 0)
        {
            auto k = Value::object();
            k.add("verb", action == "ask about our standing" ? "report" : action.rfind("pay for a report (", 0) == 0 ? "payreport"
                          : action == "ask for missions"     ? "missions"
                          : action.rfind("give a tithe (", 0) == 0 ? "tithe"
                          : action == "tell of an expulsion" ? "tellexpulsion"
                                                             : "deliver");
            k.add("target", target);
            if (action.rfind("deliver ", 0) == 0)
                k.add("mission", action.substr(8));
            factionCommand(c, k, result);
            report = !result.message.empty();
        }
        else if (action == "propose a treaty" || action == "ask to be recognised as a House" || action == "ask to swear to the Chapter" ||
                 action == "settle at the Hold")
        {
            auto k = Value::object();
            k.add("verb", action == "propose a treaty" ? "treaty" : action == "ask to be recognised as a House" ? "house"
                          : action == "ask to swear to the Chapter"                                    ? "swear"
                                                                                                      : "settle");
            k.add("target", target);
            holdCommand(c, k, result);
            report = true;
        }
        else if (action == "let in" || action == "no longer let in")
        {
            auto k = Value::object();
            k.add("verb", action == "let in" ? "guest" : "unguest");
            k.add("target", target);
            estateCommand(c, k, result);
            report = true;
        }
        else if (action == "invite to chapter" || action == "mark hostile" || action == "unmark hostile")
        {
            auto k = Value::object();
            k.add("verb", action == "invite to chapter" ? "invite" : action == "mark hostile" ? "hostile" : "unhostile");
            k.add("target", target);
            k.add("reason", j.string("reason"));
            chapterCommand(c, k, result);
            report = true;
        }
        else if (action == "invite")
        {
            if (const auto tit = tutorials_.find(id); tit != tutorials_.end() && tit->second.partnerId == target)
            {
                if (!parties_.together(id, target))
                    parties_.addCompanion(id, {target, id, "story", 0, world_.calendarDays(), 0, false});
                const std::string mateName = world_.entity(target) ? world_.entity(target)->name : std::string("Your companion");
                result = {true, mateName + " joins your party.", {}};
                onTutorialAction(id, "party_joined");
                sendSnapshot(c);
            }
            else
            {
                result = partyInvite(id, target);
            }
            report = true;
        }
        else if (action == "ask to spar")
        {
            result = world_.sparWithTrainer(id, target);
            report = true;
            updateMovementModes();
        }
        else if (action == "help with the harvest" || action == "help with the threshing" || action == "lend a paw at the workshop")
        {
            result = world_.helpAtWork(id, target);
            report = true;
        }
        else if (action == "lend a paw" || action == "ask to lend a paw")
        {
            // Working together (doc 53, 2.3): lending a paw to a wolf at work, or asking one to lend theirs.
            result = action == "lend a paw" ? world_.lendAPaw(id, target, j.string("role")) : world_.askToLend(id, target);
            report = true;
        }
        else if (action == "inspect" && !world_.door(target))
        {
            const auto* other = world_.entity(target);
            // Missing and hidden characters answer alike, so guessed IDs can't turn anonymous scent into an identity.
            if (!other || (target != id && !world_.shown(id, target) && !world_.shownAcross(id, target)))   // (Past a seam too: doc 80.)
            {
                system(c, "You cannot inspect someone you cannot see.");
                return;
            }
            auto e = Value::object();
            e.add("type", "inspect");
            e.add("id", other->id);
            e.add("name", names::capitalised(labelFor(id, other->id)));
            e.add("title", names::capitalised(labelFor(id, other->id)));
            e.add("appearance", wire::appearance(other->appearance));
            if (const auto portrait = visiblePortrait(other->id, id); !portrait.empty())
                e.add("artwork", portrait);
            e.add("lifeStage", lifeStageName(lifeStage(other->age)));
            e.add("shoulderHeightCm", shoulderHeightCm(other->appearance, other->age));
            const auto described = veilFor(id, other->npc ? names::fitCoat(other->description, other->appearance) : other->description);
            // How they regard this wolf, in words; and this wolf's own note on them (doc 32, 1.4).
            if (target != id)
            {
                e.add("regard", regardWords(other->id, id));
                // What this wolf keeps on them (doc 50, 5): its note, tag, last met, shared scenes and recaps.
                if (auto known = knownFor(id, other->id); known.isObject())
                {
                    if (known.has("note"))
                        e.add("note", known.string("note"));
                    e.add("known", std::move(known));
                }
                readProfile(id, other->id);
            }
            // The roleplay profile (doc 50): what this viewer may see of it; its description over the fixed line.
            auto profile = cardFor(id, other->id);
            const bool written = !other->npc && profile.has("description");
            e.add("description", written ? profile.string("description") : described);
            if (!other->npc)
            {
                if (!other->titlesHidden || target == id)
                    if (auto titles = titlesView(*other, id); !titles.items().empty())
                        e.add("titles", std::move(titles));   // (Doc 86, C4: what the stories named them, unless they hide it.)
                e.add("profile", std::move(profile));
                e.add("stars", starsFor(id, other->id));   // (Their account's stars, as this viewer may see them: doc 51.)
            }
            e.add("posture", other->posture);
            e.add("state", other->state);
            // What a closer look shows of its injuries (doc 38: only Look shows them; decided 2026-10-04).
            if (const auto hurts = injury::visible(other->injuries); !hurts.empty())
                e.add("injuries", hurts);
            const auto wearing = World::wornWords(*other);   // (Doc 35: what they wear and where their jewellery is.)
            if (!wearing.empty())
                e.add("wearing", wearing);
            // And the same for their equipment page, to look at only: each slot's and spot's item, by id and name.
            {
                const auto named = [](const std::string& item) {
                    auto piece = Value::object();
                    piece.add("id", item);
                    piece.add("name", Society::itemName(item));
                    return piece;
                };
                auto worn = Value::object();
                for (const auto& [slot, item] : other->worn)
                    worn.add(slot, named(item));
                auto jewellery = Value::array();
                for (const auto& [spot, item] : other->jewellery)
                {
                    auto piece = named(item);
                    piece.add("spot", spot);
                    jewellery.push(std::move(piece));
                }
                auto equipment = Value::object();
                equipment.add("worn", std::move(worn));
                equipment.add("jewellery", std::move(jewellery));
                if (!other->mouth.empty())
                    equipment.add("mouth", named(other->mouth));
                e.add("equipment", std::move(equipment));
            }
            e.add("text", (written ? e.string("description") : described) + (wearing.empty() ? "" : " " + wearing) + " Current posture: " + other->posture + ". " + other->state);
            send(c, e);
        }
        else
        {
            result = world_.interact(id, target, action);
            report = true;
        }
        if (player->cellId != beforeCell)
        {
            followTransition(id, beforeCell);
            payToll(id);                              // Through a door into a Hold's claimed place (doc 32, 5.5).
        }
        if (result.ok)
            operatorActivity_[id] = now();
        saveSoon();
    }
    else if (type == "chat")
    {
        const auto feedback = [&](bool accepted, const std::string& message) {
            auto e = Value::object();
            e.add("type", accepted ? "chatAccepted" : "error");
            e.add("context", "chat");
            e.add("requestId", j.string("requestId"));
            e.add("commandId", commandId);
            e.add("text", message);
            if (!commandId.empty())
                responseReceipts_[id][commandId] = json::dump(e);
            send(c, e);
            saveSoon();
        };
        const std::string text = mind::trim(j.string("text"));
        if (text.empty() || mind::left(text, 16385).size() > mind::left(text, 16384).size())
        {
            feedback(false, "Post must contain 1\xe2\x80\x93" "16,384 characters.");
            return;
        }
        if (lastChat_.count(id) && world_.time() - lastChat_[id] < 0.5)
        {
            feedback(false, "Please leave a moment between posts.");
            return;
        }
        lastChat_[id] = world_.time();
        player->typing = false;
        if (!world_.travelState(id).active)
            world_.stop(id);
        const std::string channel = j.string("channel");
        if (std::string until; silenced(id, &until))
        {
            feedback(false, (communityWorld() ? "The host has" : "A Dungeon Master has") + std::string(" silenced your account for another ") + until + ".");   // (Doc 50, 7.)
            return;
        }
        if (channel == "circle")
        {
            // Out of character, to a circle's members in the world (doc 50, 6).
            const auto sent = circleLine(c, j.string("circle"), text);
            feedback(sent.ok, sent.ok ? std::string() : sent.message);
            return;
        }
        if (channel == "private")
        {
            // Out of character, to a friend anywhere, or kept for them (doc 50, 4).
            const auto sent = privateMessage(c, j.string("to"), text);
            if (sent.ok && !sent.message.empty())
                system(c, sent.message);
            feedback(sent.ok, sent.ok ? std::string() : sent.message);
            return;
        }
        if ((channel == "party" || channel == "partyooc") && !parties_.of(id))
        {
            feedback(false, "You are not in a party.");
            return;
        }
        if ((channel == "chapter" || channel == "chapterooc") && !chapters_.of(id))
        {
            feedback(false, "You are not in a Chapter.");
            return;
        }
        if (channel == "partyooc" || channel == "chapterooc")
        {
            partyChat(c, *player, text, channel);
            feedback(true, "");
            return;
        }
        if (channel == "ooc")
        {
            auto e = Value::object();
            e.add("type", "ooc");
            e.add("channel", "ooc");
            e.add("sequence", sequence_++);
            e.add("text", text);
            e.add("color", player->speakingColor);
            for (auto* other : clients_)
                if (const auto* actor = world_.entity(other->entityId); actor && actor->cellId == player->cellId && !hides(other->entityId, id))
                {
                    e.set("speaker", names::capitalised(labelFor(other->entityId, id)));
                    addSpeaker(e, other->entityId, id);
                    send(other, e);
                    if (other->entityId != id)
                        heardLine(other->entityId, e.number("sequence"), id, "ooc", text);
                }
            feedback(true, "");
            return;
        }
        // Wolf trail-marks (/mark <note> or /trace <note>): leave a scented cairn/claw note for future travelers.
        {
            std::string lowerPrefix;
            for (std::size_t i = 0; i < std::min<std::size_t>(8, text.size()); ++i)
                lowerPrefix += char(std::tolower(static_cast<unsigned char>(text[i])));
            if (lowerPrefix.rfind("/mark ", 0) == 0 || lowerPrefix.rfind("/trace ", 0) == 0 ||
                lowerPrefix == "/mark" || lowerPrefix == "/trace")
            {
                const std::size_t sp = text.find(' ');
                const std::string note = sp == std::string::npos ? std::string() : text.substr(sp + 1);
                std::string msg;
                const bool ok = leaveTrailMark(c, *player, note, msg);
                if (ok && !msg.empty())
                    system(c, msg);
                feedback(ok, ok ? std::string() : msg);
                return;
            }
            if (lowerPrefix.rfind("/warden ", 0) == 0 || lowerPrefix == "/warden")
            {
                std::string rest = text.size() > 7 ? text.substr(7) : std::string();
                while (!rest.empty() && rest.front() == ' ')
                    rest.erase(rest.begin());
                const auto sp = rest.find(' ');
                const std::string verb = sp == std::string::npos ? (rest.empty() ? "list" : rest) : rest.substr(0, sp);
                std::string arg = sp == std::string::npos ? std::string() : rest.substr(sp + 1);
                while (!arg.empty() && arg.front() == ' ')
                    arg.erase(arg.begin());
                const auto done = wardenCommand(c, verb, arg);
                if (!done.message.empty())
                    system(c, done.message);
                feedback(done.ok, done.ok ? std::string() : done.message);
                return;
            }
            if (lowerPrefix.rfind("/case ", 0) == 0 || lowerPrefix == "/case" ||
                lowerPrefix.rfind("/trail ", 0) == 0 || lowerPrefix == "/trail")
            {
                const std::size_t cmdLen = (lowerPrefix.rfind("/trail", 0) == 0) ? 6 : 5;
                std::string rest = text.size() > cmdLen ? text.substr(cmdLen) : std::string();
                while (!rest.empty() && rest.front() == ' ')
                    rest.erase(rest.begin());
                const auto sp = rest.find(' ');
                const std::string verb = sp == std::string::npos ? (rest.empty() ? "list" : rest) : rest.substr(0, sp);
                std::string arg = sp == std::string::npos ? std::string() : rest.substr(sp + 1);
                while (!arg.empty() && arg.front() == ' ')
                    arg.erase(arg.begin());
                const auto done = caseCommand(c, verb, arg);
                if (!done.message.empty())
                    system(c, done.message);
                feedback(done.ok, done.ok ? std::string() : done.message);
                return;
            }
        }
        auto post = parsePost(text);
        if (!post.ok)
        {
            feedback(false, post.error);
            return;
        }
        if (!post.posture.empty())
        {
            world_.setPosture(id, post.posture);
            if (player->posture == "rising")
                for (auto& segment : post.segments)
                    if (segment.kind == "state" && segment.text == "stands up.")
                        segment.text = "begins to stand.";
        }
        if (post.hasState)
            player->state = post.state;
        const std::string volume = j.string("volume");
        Voice voice = volume == "whisper" ? Voice::Whisper : volume == "yell" ? Voice::Yell : Voice::Speak;
        if (voice == Voice::Speak && world_.time() < player->carryVoiceUntil)
            voice = Voice::Yell;                    // Carry (a Gifted Sound wolf, doc 43): it is heard far off.
        const std::uint64_t event = sequence_;
        // Who is spoken to (Docs/Design/29, phase 4): the talk targets the player chose (up to four) who can hear it,
        // anyone named, a companion asked for their thoughts; with none of those, the one resident close enough to
        // be plainly addressed, if there is exactly one. Only those answer, one after another.
        // Since doc 84 Phase 12 (§13.1) only with residentsAnswerChat: otherwise no resident answers chat, whoever it is
        // meant for. They hear it (each keeps what it overheard: Game::overheard), one named or chosen glances over and
        // the player is told how to talk with them; the wolves it was meant for are told so as players are.
        const bool answered = options_.residentsAnswerChat;
        std::vector<std::string> targets;
        for (const auto& t : j.array("targets"))
            if (t.isString() && targets.size() < 4 && std::find(targets.begin(), targets.end(), t.asString()) == targets.end())
                targets.push_back(t.asString());
        struct Heard
        {
            std::string npcId, text;
            SensoryResult sense;
            bool targeted, named, near;
        };
        std::vector<Heard> hearers, overhearing;   // (Overhearing: kept after the line is said; `targeted`: addressed.)
        std::string barker;                         // A companion with a word on the road, after the line is said.
        for (const auto& [npcId, e] : world_.entities())
        {
            if (!e.npc || e.transient || e.dead || e.cellId != player->cellId)
                continue;
            const auto sense = world_.perceive(npcId, id, voice);
            const auto segments = perceivePost(post, sense.hearing, sense.vision, event * 7919 + std::hash<std::string>{}(npcId));
            std::string perceived;
            for (const auto& segment : segments)
            {
                if (!perceived.empty())
                    perceived += ' ';
                perceived += segment.text;
            }
            if (perceived.empty())
                continue;
            const std::string lower = mind::lower(perceived);
            const bool targeted = std::find(targets.begin(), targets.end(), npcId) != targets.end();
            const bool inParty = parties_.companion(npcId) && parties_.together(npcId, id);
            const bool invited = inParty && (lower.find("what do you think") != std::string::npos || lower.find("your thoughts") != std::string::npos);
            const bool roadTalk = inParty && (lower.find("road") != std::string::npos || lower.find("danger") != std::string::npos);
            const bool interject = roadTalk && npcId == "npc_scout" && npcLastSpeech_[npcId] + 45 < world_.time();
            const bool named = namesWord(lower, mind::lower(e.name)) || (answered && (invited || interject));
            const bool near = sense.hearing >= 0.5 && std::hypot(e.position.x - player->position.x, e.position.y - player->position.y) <= 6;
            hearers.push_back({npcId, perceived, sense, targeted, named, near});
            if (!answered)
            {
                // Overheard, never answered (§13.1.2). A companion's interjection on the road is a bark to no one
                // (§13.1.6), and a companion asked what they think is told so in their window ("What do you think?").
                // (Named by the first name too, as players say it, capitalised: "Rosamund, what's good?" Stage 4's end:
                // the whole name alone was rarely said, so the glance and the hint seldom came.)
                const auto first = e.name.substr(0, e.name.find(' '));
                const bool calledBy = namesWord(lower, mind::lower(e.name)) || (first.size() >= 3 && namesWord(perceived, first));
                if (post.speech && sense.hearing >= 0.5)
                    overhearing.push_back({npcId, perceived, sense, targeted || calledBy || invited, false, false});
                if (const auto* mine = roadTalk && post.speech ? parties_.of(id) : nullptr;
                    mine && npcLastSpeech_[npcId] + 45 < world_.time() && world_.time() >= remarkAt_[mine->id])
                {
                    remarkAt_[mine->id] = world_.time() + RemarkSeconds;
                    barker = npcId;
                }
            }
            if (voice != Voice::Whisper && sense.hearing >= .35)
                world_.heardVoice(npcId, id);       // Speaking aloud gives a sneak away; a whisper stays a whisper (doc 40).
            {
                std::string spoken;
                for (const auto& segment : segments)
                    if (segment.kind == "speech")
                        spoken += (spoken.empty() ? "" : " ") + segment.text;
                if (sense.identifiable)
                    noticeIntroduction(id, npcId, spoken);
            }
        }
        std::vector<const Heard*> addressed;
        for (const auto& target : targets)          // In the order chosen.
            for (const auto& h : hearers)
                if (h.npcId == target && answered)
                    addressed.push_back(&h);
        for (const auto& h : hearers)
            if (h.named && !h.targeted && answered)
                addressed.push_back(&h);
        if (addressed.empty() && targets.empty() && answered)
        {
            const Heard* only = nullptr;
            int close = 0;
            for (const auto& h : hearers)
                if (h.near)
                {
                    ++close;
                    only = &h;
                }
            if (close == 1 && post.speech)
                addressed.push_back(only);
        }
        std::vector<std::string> to;
        for (const auto* h : addressed)
            to.push_back(h->npcId);
        if (!answered)
            for (const auto& target : targets)      // (Whom it was meant for, residents too: none of them answers.)
                if (const auto* w = world_.entity(target); w && target != id && w->cellId == player->cellId && world_.shown(id, target))
                    to.push_back(target);
        const auto heard = publish(id, post, voice, to, channel == "party" || channel == "chapter" ? channel : std::string());
        if (const auto* mine = parties_.of(id))
            lastPartySpeech_[mine->id] = world_.time();
        for (const auto& h : overhearing)
            overheard(h.npcId, id, h.text, h.sense, h.targeted);
        if (!barker.empty())
            companionSays(barker, "companion.road", std::string());
        const auto evidence = roleplayEvidence(post);
        // Actions count at half weight; said with a party mate listening, it is the party's scene (doc 32, 1.1).
        std::string partyScene;
        if (const auto* mine = parties_.of(id))
            for (const auto& listener : heard)
                if (listener != id && parties_.together(id, listener) && clientOf(listener))
                    partyScene = mine->id;
        // Words while working together are the work's scene (doc 53, 2.2), as a fighter's are the fight's.
        if (const auto* joint = world_.jointOf(id))
            partyScene = SocialLedger::workTag(joint->id);
        // A fighter's words are the fight's scene (doc 33): roleplaying it through pays as a scene does (doc 51).
        if (const auto* fight = world_.battleOf(id); fight && !fight->over)
            if (const auto* me = fight->fighter(id); me && me->status != "fled")
                partyScene = SocialLedger::fightTag(fight->id);
        social_.record({event, now(), id, player->cellId, evidence.words + evidence.actionWords / 2, false, evidence.contentHash, {},
                        partyScene},
                       heard);
        // A chosen wolf who didn't hear: say so, rather than leave the player waiting. (None answers chat now.)
        for (const auto& target : answered ? targets : std::vector<std::string>{})
            if (std::none_of(hearers.begin(), hearers.end(), [&](const Heard& h) { return h.npcId == target; }))
                if (const auto* npc = world_.entity(target); npc && npc->npc)
                    system(c, npc->name + (npc->cellId == player->cellId ? " is too far away to hear you." : " is no longer here."));
        // One after another, each having heard the ones before (copies: talking may change the world's entities).
        TalkChain chain;
        chain.playerId = id;
        chain.voice = voice;
        for (const auto* h : addressed)
            chain.rest.push_back({h->npcId, h->text, h->sense});
        continueChain(std::move(chain));
        feedback(true, "");
        operatorActivity_[id] = now();
    }
    if (result.ok && (type == "path" || type == "travel" || type == "trade" || type == "gather" || type == "eat" ||
                      (type == "move" && (num("x") != 0 || num("y") != 0))))
        operatorActivity_[id] = now();
    if (report && !result.message.empty())
        system(c, result.message);
    ++revision_;
}

// --------------------------------------------------------------------------- Saving

void Game::saveSoon()
{
    if (saveSoonIn_ < 0)
        saveSoonIn_ = SaveSoonSeconds;
}

void Game::saveSoon(double seconds)
{
    if (saveSoonIn_ < 0 || seconds < saveSoonIn_)
        saveSoonIn_ = std::max(0.0, seconds);
}

bool Game::snapshotBusy()
{
    if (snapshotChild_ > 0)
        reapSnapshot(false);
    return snapshotChild_ > 0;
}

bool Game::storyLive() const
{
    for (const auto& [id, story] : storylines_.all())
        if (story.source == "storykeeper" && story.live())
            return true;
    return false;
}

void Game::flushStoryEvents(double real)
{
    // Doc 85, Phase 7. While a world story of the runner is live, the world's events go to the log every
    // StoryEventsSeconds in a small write of their own on the store's worker (the game thread only hands them over), so the
    // runner reads them a second after they happen instead of at the next save, up to 30 s later. Never while a save is
    // asked for or a snapshot is being written: the events then go with that checkpoint, in the same transaction as the
    // state they belong with (a scene's outcome and the order it retired, a resident's arrival and its cue), so a crash
    // never leaves the log telling the runner of an outcome the restored world does not hold. Other events may reach the
    // log before the state beside them is saved, as a trade's reach the journal: what they tell happened, and a crash
    // before the next save loses only what was never durable (where a wolf stood), never the event's record.
    if ((storyEventsAccumulator_ += real) < StoryEventsSeconds)
        return;
    storyEventsAccumulator_ = 0;
    if (!store_ || !store_->database() || !storageReady_ || saveSoonIn_ >= 0 || snapshotChild_ > 0 || !storyLive())
        return;
    if (!world_.hasEvents())
        return;
    handEventsToStore();                           // (With the world's facts, while a story asks: doc 85, Phase 8.)
    store_->flushEvents();
}

DbStore::Build Game::capture()
{
    // Copied here, on the game thread; the document is made from the copy on the store's worker.
    // (Its callers journal what moved since the last record first: journalCheckpoint. Never here: a snapshot's child
    // captures too, and writes nothing but its file.)
    for (const auto& [id, e] : world_.entities())
        if (!e.npc)
            characters_[id] = e;
    for (auto& [id, e] : characters_)
        advanceAge(e, world_.calendarDays());
    struct Capture
    {
        checkpoint::ServerState server;
        PersistedWorld saved;
        std::vector<Entity> npcs;
        double time = 0;
    };
    auto c = std::make_shared<Capture>();
    c->server.accounts = accounts_.state();
    c->server.director = director_.state();
    c->server.sequence = sequence_;
    c->server.revision = revision_;
    c->server.characters = characters_;
    c->server.companions = companionOwner_;
    c->server.parties = parties_.save();
    c->server.acquaintances = known_.save();
    c->server.standing = standingSave();
    c->server.people = peopleSave();
    c->server.chapters = chapters_.save();
    c->server.factions = factions_.save();
    c->server.estates = estates_.save();
    c->server.camps = camps_.save();
    {
        auto aliases = Value::object();
        for (const auto& [who, list] : aliases_)
        {
            auto names = Value::array();
            for (const auto& a : list)
                names.push(a);
            aliases.add(who, names);
        }
        c->server.aliases = aliases;
    }
    for (const auto& [who, heard] : scenesHeard_)
        c->server.scenesHeard[who].assign(heard.order.begin(), heard.order.end());
    {
        auto memory = Value::object();
        std::set<std::string> owners;
        for (const auto& [owner, memos] : talkMemory_)
            owners.insert(owner);
        for (const auto& [owner, said] : talkSaid_)
            owners.insert(owner);
        for (const auto& owner : owners)
        {
            auto kept = Value::object();
            if (const auto memos = talkMemory_.find(owner); memos != talkMemory_.end())
                for (const auto& [key, m] : memos->second)
                    if (m.until < 0 || m.until >= world_.calendarDays())
                    {
                        auto pair = Value::array();
                        pair.push(m.value);
                        pair.push(m.until);
                        kept.add(key, pair);
                    }
            // (The cooldown store, in the memory's shape: an older server reads it as memory, as it was. Doc 84.)
            if (const auto said = talkSaid_.find(owner); said != talkSaid_.end())
                for (const auto& [key, until] : said->second)
                    if (until < 0 || until >= world_.calendarDays())
                    {
                        auto pair = Value::array();
                        pair.push("yes");
                        pair.push(until);
                        kept.add(key, pair);
                    }
            if (kept.size())
                memory.add(owner, kept);
        }
        c->server.talkMemory = memory;
        auto ledger = Value::object();
        for (const auto& [pair, entries] : regardLedger_)
        {
            auto list = Value::array();
            for (const auto& e : entries)
            {
                auto j = Value::object();
                j.add("day", e.day);
                j.add("source", e.source);
                j.add("reason", e.reason);
                j.add("change", Value(Value::array()));
                for (const double v : {e.change.affinity, e.change.trust, e.change.familiarity, e.change.fear, e.change.respect})
                    j.find("change")->push(v);
                list.push(j);
            }
            ledger.add(pair, list);
        }
        c->server.regardLedger = ledger;
    }
    c->server.memories = memories_;
    c->server.social = social_;
    c->server.commandReceipts = commandReceipts_;
    c->server.responseReceipts = responseReceipts_;
    c->server.dmActs = dmActs_;
    c->server.lastHost = lastHostSub_;
    c->time = world_.time();
    c->saved = world_.save();
    for (const auto& [id, e] : world_.entities())
        if (e.npc && !e.transient)                 // Road folk come back from the roads' own state.
            c->npcs.push_back(e);
    const bool database = store_ && store_->database();
    const auto journalSeq = journalSeq_;
    return [c, database, journalSeq](Value& document, std::string& npcStates) {
        document = checkpoint::encode(c->saved, c->server, c->npcs, c->time);
        document.set("journal", double(journalSeq));   // The journal records it covers (RatwJournal.h).
        if (database)
            npcStates = checkpoint::npcStates(c->saved, c->npcs);
    };
}

void Game::autosave()
{
    perf::Scope timed(meter_, perf::Saves);
    saveSoonIn_ = -1;
    if (!store_ || !storageReady_)
        return;
    if (options_.forkSnapshots && forkFailures_ < 3 && forkSnapshot())
        return;
    handEventsToStore();
    journalCheckpoint();
    const auto seq = journalSeq_;
    if (!store_->saveInBackground(capture(), revision_))
    {
        storageReady_ = false;
        note("error", "RATW persistence commit failed: " + store_->error());
    }
    else
        trimWhenStored_.push_back({revision_, seq});
}

std::string Game::checkpointText()
{
    Value document;
    std::string states;
    capture()(document, states);
    document.set("journal", 0.0);                   // (A fixture has no journal after it.)
    // The residents' world only: no player characters and no accounts (a scratch world's accounts may be set-aside
    // ones, and a fixture is read only by scratch worlds, which start with fresh accounts of their own).
    document.set("players", Value::array());
    document.erase("accounts");
    return json::dump(document);
}

json::Value Game::talkCarry() const
{
    auto out = Value::object();
    auto heard = Value::object();
    for (const auto& [who, h] : scenesHeard_)
    {
        auto list = Value::array();
        for (const auto& id : h.order)
            list.push(id);
        heard.add(who, list);
    }
    out.add("heard", heard);
    auto memory = Value::object();
    for (const auto& [owner, memos] : talkMemory_)
    {
        auto kept = Value::object();
        for (const auto& [key, m] : memos)
        {
            auto pair = Value::array();
            pair.push(m.value);
            pair.push(m.until);
            kept.add(key, pair);
        }
        memory.add(owner, kept);
    }
    out.add("memory", memory);
    auto said = Value::object();
    for (const auto& [owner, ids] : talkSaid_)
    {
        auto kept = Value::object();
        for (const auto& [key, until] : ids)
            kept.add(key, until);
        said.add(owner, kept);
    }
    out.add("said", said);
    auto recent = Value::object();
    for (const auto& [cell, ids] : recentScenes_)
    {
        auto list = Value::array();
        for (const auto& id : ids)
            list.push(id);
        recent.add(cell, list);
    }
    out.add("recent", recent);
    auto spoke = Value::object();
    for (const auto& [id, t] : npcLastSpeech_)
        spoke.add(id, t);
    out.add("spoke", spoke);
    auto incidents = Value::array();
    for (const auto& id : voicedIncidents_)
        incidents.push(id);
    out.add("incidents", incidents);
    auto pacing = Value::object();
    for (const auto& [key, t] : const_cast<World&>(world_).ambientPacing())
        pacing.add(key, t);
    out.add("pacing", pacing);
    out.add("ledger", world_.talkLedger().save());   // (The talk ledger: doc 84 §8.7, Phase 5.)
    return out;
}

void Game::talkResume(const json::Value& carried)
{
    if (const auto* heard = carried.find("heard"); heard && heard->isObject())
    {
        scenesHeard_.clear();
        for (const auto& [who, list] : heard->fields())
            for (const auto& id : list.items())
                scenesHeard_[who].add(id.asString(""));
    }
    if (const auto* memory = carried.find("memory"); memory && memory->isObject())
    {
        talkMemory_.clear();
        for (const auto& [owner, kept] : memory->fields())
            for (const auto& [key, pair] : kept.fields())
                if (pair.isArray() && pair.size() == 2)
                    talkMemory_[owner][key] = {pair.items()[0].asString(""), pair.items()[1].asNumber()};
    }
    if (const auto* said = carried.find("said"); said && said->isObject())
    {
        talkSaid_.clear();
        for (const auto& [owner, kept] : said->fields())
            for (const auto& [key, until] : kept.fields())
                talkSaid_[owner][key] = until.asNumber(-1);
    }
    if (const auto* recent = carried.find("recent"); recent && recent->isObject())
    {
        recentScenes_.clear();
        for (const auto& [cell, list] : recent->fields())
            for (const auto& id : list.items())
                recentScenes_[cell].push_back(id.asString(""));
    }
    if (const auto* spoke = carried.find("spoke"); spoke && spoke->isObject())
        for (const auto& [id, t] : spoke->fields())
            npcLastSpeech_[id] = t.asNumber();
    if (const auto* incidents = carried.find("incidents"); incidents && incidents->isArray())
        for (const auto& id : incidents->items())
            voicedIncidents_.insert(id.asString(""));
    if (const auto* pacing = carried.find("pacing"); pacing && pacing->isObject())
    {
        auto& last = world_.ambientPacing();
        last.clear();
        for (const auto& [key, t] : pacing->fields())
            last[key] = t.asNumber();
    }
    if (const auto* ledger = carried.find("ledger"); ledger && ledger->isObject())
        world_.talkLedger().load(*ledger);
}

void Game::save()
{
    perf::Scope timed(meter_, perf::Saves);
    saveSoonIn_ = -1;
    if (!store_)
        return;
    reapSnapshot(true);                            // A snapshot under way is finished and handed over first.
    handEventsToStore();
    if (storageReady_)
        journalCheckpoint();
    const auto seq = journalSeq_;
    if (storageReady_ && !store_->save(capture(), revision_))
    {
        storageReady_ = false;
        note("error", "RATW persistence commit failed: " + store_->error());
    }
    else if (auto* writer = store_->journal(); writer && storageReady_)
    {
        trimWhenStored_.clear();
        writer->trim(seq);
    }
}

void Game::load(const std::string& payload)
{
    if (payload.empty())
        return;
    Value document;
    PersistedWorld saved;
    checkpoint::ServerState state;
    std::string problem;
    if (!json::parse(payload, document, problem) || !replayJournal(document, problem) ||
        !checkpoint::decode(document, saved, state, problem))
    {
        storageReady_ = false;
        note("error", "RATW restore rejected (" + problem + "); checkpoint preserved, autosave disabled");
        return;
    }
    accounts::Accounts restored(accounts_.kind());   // (One kind or the other, as this world keeps: doc 77, 5.1.)
    bool accountsSetAside = false;
    const bool accountsBad = document.has("accounts") && !restored.restore(state.accounts);
    if (accountsBad && options_.scratch)
    {
        // A scratch server writes nothing, so a save of the other kind (a laptop world run with --central holds ticket
        // accounts, and a scratch server signs in with passwords) needn't stop it: its accounts are set aside for this
        // run and it starts with fresh ones of its own kind. Only a save that is valid as the other kind; a broken one
        // is refused as ever. The saved wolves stay in the world, unowned, until the real server owns them again.
        accounts::Accounts other(accounts_.kind() == accounts::AccountKind::Central ? accounts::AccountKind::Password
                                                                                     : accounts::AccountKind::Central);
        if (other.restore(state.accounts))
        {
            accountsSetAside = true;
            restored = accounts::Accounts(accounts_.kind());
            note("info", std::string("RATW_SCRATCH_ACCOUNTS the save's ") + (ticketMode() ? "password" : "central (ticket)") +
                             " accounts are set aside on this scratch server; it starts with fresh " +
                             (ticketMode() ? "ticket" : "local") + " accounts (nothing is written back).");
        }
    }
    if (accountsBad && !accountsSetAside)
    {
        storageReady_ = false;
        note("error", ticketMode() ? "RATW the save's accounts are not ticket accounts (a world never mixes them: doc 77); preserved and autosave disabled."
                                   : "RATW invalid account checkpoint; preserved and autosave disabled.");
        return;
    }
    sequence_ = state.sequence;
    revision_ = state.revision;
    if (document.has("director") && !director_.restore(state.director))
    {
        storageReady_ = false;
        note("error", "RATW invalid operator receipt checkpoint; autosave disabled.");
        return;
    }
    std::set<std::string> characterIds;
    for (const auto& player : saved.players)
        characterIds.insert(player.id);
    if (!accountsSetAside && !restored.referencesOnly(characterIds))
    {
        storageReady_ = false;
        note("error", "RATW character/account ownership is incomplete; autosave disabled.");
        return;
    }
    const auto result = world_.restore(saved);
    if (!result.ok)
    {
        storageReady_ = false;
        note("error", "RATW restore rejected; checkpoint preserved: " + result.message);
        return;
    }
    world_.fillClaims();                              // (An older save's beliefs get their kind, victim and place: doc 84.)
    accounts_ = std::move(restored);
    for (const auto& player : saved.players)
    {
        // The core's restored, normalized posture, never stale transient rise or turn state from the record.
        if (const auto* e = world_.entity(player.id))
            characters_[player.id] = *e;
        world_.removePlayer(player.id);
    }
    if (!devConsoleAllowed())
        for (auto& [id, e] : characters_)
            if (e.dungeonMaster)
            {
                // (Doc 78, Phase M1: a community world without --dev-tools has no Dev Console; a mark from before is cleared.)
                e.dungeonMaster = false;
                note("info", "RATW_CHEATS " + id + "'s Dungeon Master mark is cleared: a community world without --dev-tools has no Dev Console.");
            }
    parties_.load(state.parties);
    partyEvents(true);
    aliases_.clear();
    for (const auto& [who, list] : state.aliases.fields())
        for (const auto& a : list.items())
            if (a.isString() && aliases_[who].size() < names::MaxAliases)
                aliases_[who].push_back(a.asString());
    // Who knows whom (doc 32). A save from before introductions has none: those well acquainted keep each other's names.
    if (state.acquaintances.isObject())
        known_.load(state.acquaintances);
    else
        seedAcquaintances();
    adoptOldCompanions(state.companions);           // (Older saves: residents following a player.)
    for (const auto& [partyId, p] : parties_.all())
        for (const auto& c : p.companions)
            if (auto* e = world_.entity(c.id))
                e->leaderId = "party:" + partyId;
    scenesHeard_.clear();
    talkMemory_.clear();
    talkSaid_.clear();
    for (const auto& [owner, memos] : state.talkMemory.fields())
        for (const auto& [key, m] : memos.fields())
            if (m.items().size() == 2 && key.rfind("said:", 0) == 0)
                talkSaid_[owner][key] = m.items()[1].asNumber(-1);   // (The cooldown store: doc 84, defect 6.)
            else if (m.items().size() == 2 && talkMemory_[owner].size() < 32)
                talkMemory_[owner][key] = {m.items()[0].asString(""), m.items()[1].asNumber(-1)};
    regardLedger_.clear();
    for (const auto& [pair, list] : state.regardLedger.fields())
        for (const auto& j : list.items())
        {
            const auto& c = j.array("change");
            if (c.size() != 5 || regardLedger_[pair].size() >= 12)
                continue;
            regardLedger_[pair].push_back({j.number("day"), j.string("source"), j.string("reason"),
                                           {c[0].asNumber(), c[1].asNumber(), c[2].asNumber(), c[3].asNumber(), c[4].asNumber()}});
        }
    for (const auto& [who, list] : state.scenesHeard)
        for (const auto& id : list)
            scenesHeard_[who].add(id);
    memories_ = state.memories;
    social_.entries = state.social.entries;
    social_.reindex();
    social_.points = state.social.points;
    social_.recent = state.social.recent;
    social_.sessions = state.social.sessions;
    social_.reindexScenes();                          // (Who is in which open scene, and each one's last: doc 51.)
    social_.stars = state.social.stars;
    social_.stories = state.social.stories;
    social_.nextStory = state.social.nextStory;
    socialSeen_ = social_.entries.size();             // (Scenes settled before the restart were told then.)
    standingLoad(state.standing);                    // (After the accounts and the ledger: it counts from both.)
    peopleLoad(state.people);                        // Handles, played time, profiles (doc 50).
    seedScenes();                                    // (Scenes over before the restart: recapped then, doc 50.)
    chapters_.load(state.chapters);
    factions_.load(state.factions);
    estates_.load(state.estates);
    camps_.load(state.camps);
    for (const auto& [who, ids] : state.commandReceipts)
        for (const auto& receipt : ids)
            commandReceipts_[who].push_back(receipt);
    for (const auto& [actor, entries] : state.responseReceipts)
        for (const auto& [key, value] : entries)
            responseReceipts_[actor][key] = value;
    dmActs_ = state.dmActs.isObject() ? state.dmActs : json::Value::object();
    lastHostSub_ = !hostSub_.empty() ? hostSub_ : state.lastHost;   // (host.json may have been read first.)
    for (const auto& [id, saved] : characters_)
        world_.bonds().setAway(id, !world_.entity(id));   // (Nobody's regard fades for a wolf who is away: doc 56, 10.)
    note("info", "RATW_RESTORE characters=" + std::to_string(characters_.size()) + " summaries=" + std::to_string(memories_.summaries.size()) +
                     " ledger=" + std::to_string(social_.entries.size()));
}
std::string Game::itemLabel(const std::string& viewer, const std::string& item) const
{
    std::string name = Society::itemName(item);
    const auto maker = items::makerOf(item);
    if (maker.empty())
        return name;
    if (maker == viewer)
        return name + " · your own mark";
    const auto* who = world_.entity(maker);
    const auto* spec = world_.society().spec(maker);
    if (who && knowsName(viewer, maker))
        return name + " · " + who->name + "'s mark";
    if (!who && spec)
        return name + " · " + spec->name + "'s mark";
    return name + " · a maker's mark, and a scent you don't know";
}
void Game::discoverLandmark(Connection* c, Entity& player, const Landmark& lm, bool shareWithParty)
{
    if (!lm.discoverable || player.discoveredLandmarks.count(lm.id))
        return;
    player.discoveredLandmarks.insert(lm.id);
    world_.recordEvent({"poi discovered", player.id, lm.id, lm.cellId, 0, 0, {}, int(lm.x), int(lm.y), lm.kind});
    if (c)
    {
        auto ev = Value::object();
        ev.add("type", "discovery");
        ev.add("id", lm.id);
        ev.add("name", lm.name);
        ev.add("kind", lm.kind);
        ev.add("glyph", lm.glyph);
        if (!lm.scentSummary.empty())
            ev.add("scentSummary", lm.scentSummary);
        if (!lm.lookText.empty())
            ev.add("text", lm.lookText);
        send(c, ev);
        const std::string line = "Discovered: " + lm.name +
            (!lm.scentSummary.empty() ? (" — on the air: " + lm.scentSummary + ".") : ".");
        system(c, line);
    }
    if (shareWithParty && parties_.of(player.id))
    {
        for (auto* other : clients_)
        {
            if (!other || other->entityId.empty() || other->entityId == player.id)
                continue;
            if (!parties_.together(player.id, other->entityId))
                continue;
            auto* mate = world_.entity(other->entityId);
            if (!mate || mate->npc || mate->dead || mate->cellId != lm.cellId)
                continue;
            if (std::hypot(mate->position.x - lm.x, mate->position.y - lm.y) <= 32.0)
                discoverLandmark(other, *mate, lm, false);
        }
    }
    saveSoon();
}

void Game::sharePoiActionWithParty(const Entity& actor, const Landmark& lm, const std::string& eventKind,
                                   const std::string& verbLabel, const std::string& body)
{
    if (!parties_.of(actor.id))
        return;
    for (auto* other : clients_)
    {
        if (!other || other->entityId.empty() || other->entityId == actor.id)
            continue;
        if (!parties_.together(actor.id, other->entityId))
            continue;
        auto* mate = world_.entity(other->entityId);
        if (!mate || mate->npc || mate->dead || mate->cellId != lm.cellId)
            continue;
        if (std::hypot(mate->position.x - lm.x, mate->position.y - lm.y) > 32.0)
            continue;
        discoverLandmark(other, *mate, lm, false);
        world_.recordEvent({eventKind, mate->id, lm.id, lm.cellId, 0, 0, {}, int(lm.x), int(lm.y), lm.kind});
        const std::string who = names::capitalised(labelFor(mate->id, actor.id));
        system(other, who + " " + verbLabel + " " + lm.name + ": " + body);
    }
}

bool Game::leaveTrailMark(Connection* c, Entity& player, const std::string& rawNote, std::string& feedbackMsg)
{
    std::string note = mind::trim(rawNote);
    for (char& ch : note)
        if (ch == '\n' || ch == '\r' || ch == '\t')
            ch = ' ';
    if (note.size() < 3 || note.size() > 160)
    {
        feedbackMsg = "Usage: /mark <short trail note> (3–160 characters).";
        return false;
    }
    // Keep at most 3 active trail-marks per wolf; prune the oldest when placing a 4th.
    while (world_.countAuthorLandmarks(player.id) >= 3)
    {
        const std::string oldest = world_.oldestAuthorLandmark(player.id);
        if (oldest.empty() || !world_.removeLandmark(oldest))
            break;
    }
    Landmark lm;
    lm.id = "trace_" + player.id + "_" + std::to_string(sequence_++);
    lm.name = "Wolf Trail-Mark";
    lm.kind = "trace";
    lm.cellId = player.cellId;
    lm.x = std::floor(player.position.x) + 0.5;
    lm.y = std::floor(player.position.y) + 0.5;
    lm.glyph = "\xe2\x9c\xa7"; // ✧
    lm.radius = 6.0;
    lm.scentSummary = "fresh cedar-scrape, warm wolf-scent, and a carved trail-mark";
    lm.scentText = "A wolf paused here and left a scented trail-mark: \"" + note + "\"";
    lm.scentRange = 28.0;
    lm.scentStrength = 2;
    lm.lookText = "Fresh claw-scores and stacked pebbles mark the ground here: \"" + note + "\"";
    lm.listenText = "Quiet around the fresh wolf trail-mark.";
    lm.searchText = "Carved cleanly beside the scent-mark: \"" + note + "\"";
    lm.discoverable = true;
    lm.concealed = false;
    lm.authorId = player.id;
    lm.expiresAt = world_.time() + 48.0 * 3600.0;
    world_.addLandmark(lm);
    player.discoveredLandmarks.insert(lm.id);
    world_.recordEvent({"poi discovered", player.id, lm.id, lm.cellId, 0, 0, {}, int(lm.x), int(lm.y), lm.kind});
    sharePoiActionWithParty(player, lm, "poi searched", "leaves a trail-mark at", note);
    feedbackMsg = "You scrape a scented trail-mark into the earth here: \"" + note + "\"";
    (void)c;
    saveSoon();
    return true;
}

void Game::landmarkTick(double real)
{
    landmarkTickAccum_ += real;
    if (landmarkTickAccum_ < 0.6)
        return;
    landmarkTickAccum_ = 0.0;
    world_.pruneExpiredLandmarks();
    static const char* bearings[] = {"east", "southeast", "south", "southwest", "west", "northwest", "north", "northeast"};
    const double t = world_.time();
    for (auto* c : clients_)
    {
        if (c->entityId.empty())
            continue;
        auto* player = world_.entity(c->entityId);
        if (!player || player->npc || player->dead)
            continue;
        // 0. Track attentive stillness (pausing/sitting/lying lets the wolf's nose and eyes reveal hidden cues).
        const auto prevIt = lastStillPos_.find(player->id);
        if (prevIt == lastStillPos_.end() || std::hypot(player->position.x - prevIt->second.x, player->position.y - prevIt->second.y) > 0.25)
        {
            lastStillPos_[player->id] = player->position;
            stillSeconds_[player->id] = 0.0;
        }
        else
        {
            const double rate = (player->posture == "sitting" || player->posture == "lying") ? 1.8 : 1.0;
            stillSeconds_[player->id] = std::min(30.0, stillSeconds_[player->id] + 0.6 * rate);
        }
        const bool attentive = (scentPulseUntil_.count(player->id) && t < scentPulseUntil_[player->id]) ||
                               stillSeconds_[player->id] >= 2.0;
        // 1. Automatic first-visit discovery when stepping inside a landmark's radius (concealed POIs require attentive scent!).
        for (const auto* lm : world_.landmarksInCell(player->cellId))
        {
            if (!lm->discoverable || player->discoveredLandmarks.count(lm->id))
                continue;
            if (lm->concealed && !attentive)
                continue;
            const double dist = std::hypot(lm->x - player->position.x, lm->y - player->position.y);
            if (dist <= lm->radius)
                discoverLandmark(c, *player, *lm);
        }
        // 2. Ambient downwind landmark scents are now rendered visually as misty lavender hazes on the map
        //    (rather than flooding the roleplay chat window with repetitive scent drift notices).
    }
}

Result Game::wardenCommand(Connection* c, const std::string& rawVerb, const std::string& target)
{
    const std::string& id = c->entityId;
    const auto* e = world_.entity(id);
    if (!e || e->npc)
        return {false, "Enter the world first.", {}};
    const std::string verb = lowerAscii(rawVerb);

    if (verb == "join" || verb == "accept")
    {
        auto r = world_.answerWardenRecruitment(id, true);
        if (r.ok)
            record(Economy | Character, id);
        return r;
    }
    if (verb == "refuse" || verb == "decline")
        return world_.answerWardenRecruitment(id, false);
    if (verb == "submit")
    {
        auto r = world_.answerWardenCustody(id, true);
        if (r.ok)
            record(Character, id);
        return r;
    }
    if (verb == "slip")
        return world_.answerWardenCustody(id, false);
    if (verb == "path")
    {
        auto r = world_.chooseOutpostPath(id, target);
        if (r.ok)
            record(Character, id);
        return r;
    }
    if (verb == "swear" || verb == "escaped")
    {
        auto r = world_.completeOutpostOath(id);
        if (r.ok)
            record(Economy | Character, id);
        return r;
    }

    if (verb == "status" && World::isMaverick(*e))
    {
        std::string msg;
        const int heat = world_.maverickTrackingHeat(id);
        if (heat <= 0)
            msg = "No rumors of your Quickening have reached the Warden Order yet. Stay discreet around residents.";
        else if (heat == 1)
            msg = "Rumors of your Quickened power are circulating. A dossier may be open at the Whitefang Warden Outpost.";
        else if (heat == 2)
            msg = "A sworn Warden is actively asking locals about your coat and trail.";
        else
            msg = "Danger: the sharp scent of oiled wool and cold ozone—a sworn Warden is close on your trail!";
        if (world_.wardenHuntState().custodyOffers.count(id) > 0)
            msg += "\n  Pending Custody Offer: Use /warden submit (consensual escort to Whitefang Outpost) or /warden slip (decline and slip free).";
        if (const auto* dos = world_.dossierForMaverick(id); dos && !dos->recruitOfferFrom.empty())
            msg += "\n  Pending Candidateship Offer: Use /warden join (accept Warden Candidateship) or /warden refuse (remain a Maverick).";
        if (const auto* arc = world_.outpostArcOf(id); arc && arc->state != "done")
        {
            msg += "\n  Whitefang Outpost Arc (" + arc->state + "): ";
            if (arc->state == "deciding")
                msg += "Choose /warden path willing, /warden path forced (requires player RP), or /warden path escape.";
            else if (arc->state == "willing")
                msg += "Speak with Marshal Aldric Frosthem or use /warden swear to accept Warden Candidateship.";
            else if (arc->state == "forced")
                msg += "Player-to-player IC exchanges logged: " + std::to_string(arc->forcedRpExchanges) + "/2 (" +
                       std::to_string(arc->rpPartners.size()) + " partner(s)). Use /warden swear once 2 exchanges are complete.";
            else if (arc->state == "escape")
                msg += "Slip past the Outpost Gate into the snow and use /warden escaped once clear.";
        }
        return {true, msg, {}};
    }

    if (!World::isSwornWarden(*e))
        return {false, "Only sworn Wardens hold Concord dispatch authority. (Mavericks: /warden status, /warden join, /warden refuse, /warden submit, /warden slip, /warden path <willing|forced|escape>, /warden swear, /warden escaped.)", {}};

    if (verb == "list" || verb == "dossiers")
    {
        world_.ensureNpcMaverickFallback();
        const auto list = world_.openWardenDossiers();
        if (list.empty())
            return {true, "The Whitefang Warden Outpost dispatch board is quiet—no Quickened Mavericks have been reported by residents.", {}};
        std::string out = "Whitefang Warden Outpost — Reported Maverick Dossiers (Directive: prioritize recruitment under the silver hem; neutralize only if they refuse):";
        for (const auto& d : list)
        {
            const std::string who = d.knownName.empty() ? "Identity unknown" : d.knownName;
            out += "\n  [" + d.id + "] " + who + " (" + d.description + ") · " + d.giftFamily +
                   " · Last reported: " + d.lastKnownCellName + " (" + d.status + ")";
        }
        out += "\nUse /warden claim <id> at the Outpost to take a hunt, or /warden dossier to review your active case.";
        return {true, out, {}};
    }
    if (verb == "claim" || verb == "take")
    {
        auto r = world_.claimWardenDossier(id, target);
        if (r.ok)
            record(Character, id);
        return r;
    }
    if (verb == "dossier" || verb == "case" || verb == "hunt")
    {
        const auto* d = world_.activeWardenHunt(id);
        if (!d)
            return {true, "You have no active Maverick dossier. Visit Marshal Aldric at the Whitefang Warden Outpost (/warden list) to claim one.", {}};
        std::string out = "Active Maverick Dossier [" + d->id + "] — " +
                          (d->knownName.empty() ? std::string("Identity Unknown") : d->knownName) +
                          "\n  Description: " + d->description +
                          "\n  Gift family: " + d->giftFamily +
                          "\n  Initial report: " + d->initialEvent +
                          "\n  Last known whereabouts: " + d->lastKnownCellName + (d->lastDirection.empty() ? "" : " (" + d->lastDirection + ")") +
                          "\n  Mandate: Recruit under the silver hem if possible (/warden recruit <wolf>); dispose only if they refuse.";
        if (!d->clues.empty())
        {
            out += "\n  Collected Clues (" + std::to_string(d->clues.size()) + "):";
            for (const auto& cl : d->clues)
                out += "\n   · " + cl.summary;
        }
        else
            out += "\n  Collected Clues: None yet — question local residents (/warden ask or right-click NPCs) to uncover rumors, name, and fresh sightings.";
        return {true, out, d->id};
    }
    if (verb == "ask" || verb == "question" || verb == "rumors")
    {
        // Resolve NPC target by ID or partial name in the same cell if a name was typed in chat.
        std::string resolved = target;
        if (!resolved.empty() && !world_.entity(resolved))
        {
            const std::string needle = lowerAscii(resolved);
            for (const auto* o : world_.entitiesIn(e->cellId))
                if (o && o->npc && !o->dead && lowerAscii(o->name).find(needle) != std::string::npos)
                {
                    resolved = o->id;
                    break;
                }
        }
        return world_.askNpcMaverickRumor(id, resolved);
    }
    if (verb == "recruit" || verb == "candidateship" || verb == "induct" || verb == "custody" || verb == "escort")
    {
        std::string resolved = target;
        if (!resolved.empty() && !world_.entity(resolved))
        {
            const std::string needle = lowerAscii(resolved);
            for (const auto* o : world_.entitiesIn(e->cellId))
                if (o && !o->npc && o->id != id && lowerAscii(o->name).find(needle) != std::string::npos)
                {
                    resolved = o->id;
                    break;
                }
        }
        if (resolved.empty())
        {
            // Default to nearest visible Maverick in range if none named.
            double best = 10.5;
            for (const auto* o : world_.entitiesIn(e->cellId))
                if (o && o->id != id && World::isMaverick(*o))
                    if (const double dist = std::hypot(o->position.x - e->position.x, o->position.y - e->position.y); dist < best)
                        best = dist, resolved = o->id;
        }
        if (verb == "custody" || verb == "escort")
            return world_.offerWardenCustody(id, resolved, false);
        return world_.offerWardenRecruitment(id, resolved);
    }
    return {false, "Warden commands: /warden list, /warden claim [id], /warden dossier, /warden ask [npc], /warden recruit [wolf], /warden custody [wolf], /warden join, /warden refuse, /warden submit, /warden slip, /warden path <willing|forced|escape>, /warden swear, /warden escaped.", {}};
}

std::vector<std::string> Game::partyMemberIds(const std::string& id) const
{
    std::vector<std::string> out;
    if (const auto* p = parties_.of(id))
        for (const auto& m : p->members)
            out.push_back(m);
    return out;
}

Result Game::caseCommand(Connection* c, const std::string& rawVerb, const std::string& target)
{
    const std::string& id = c->entityId;
    const auto* e = world_.entity(id);
    if (!e || e->npc)
        return {false, "Enter the world first.", {}};
    world_.ensureTrailCasesSeeded();
    const auto partyIds = partyMemberIds(id);
    const std::string verb = lowerAscii(rawVerb);

    if (verb == "list" || verb == "board")
    {
        const auto list = world_.openTrailCases();
        if (list.empty())
            return {true, "No open investigation leads or bounties are posted right now.", {}};
        std::string out = "Open Investigation & Trail Cases (question victims/witnesses and hunt by scent):";
        for (const auto& tc : list)
        {
            out += "\n  [" + tc.id + "] " + tc.title + " (" + tc.kind + ", " + std::to_string(tc.rewardPennies) +
                   "p) · Start near " + tc.crimeCellName + " (" + tc.status + ")";
        }
        out += "\nApproach a victim resident to take a case from the prompt below your map, or right-click them -> Take investigation case.";
        return {true, out, {}};
    }
    if (verb == "take" || verb == "accept" || verb == "claim")
    {
        auto r = world_.takeTrailCase(id, target, partyIds);
        if (r.ok)
            record(Character, id);
        return r;
    }
    if (verb == "drop" || verb == "abandon")
        return world_.abandonTrailCase(id, partyIds);
    if (verb == "notes" || verb == "status" || verb == "clues" || verb == "dossier")
    {
        const auto* tc = world_.activeTrailCase(id, partyIds);
        if (!tc)
            return {true, "You have no active investigation case. Approach a victim resident or use /case list to view open leads.", {}};
        std::string out = "Active Case [" + tc->id + "] — " + tc->title + " (" + tc->kind + ")\n" +
                          "  Quarry: " + (tc->nameKnown ? tc->targetName : tc->targetAlias) +
                          (tc->packSize > 1 ? " (pack of " + std::to_string(tc->packSize) + ")" : "") + "\n" +
                          "  Scent signature: " + (tc->scentKnown ? tc->scentSignature : "Unknown — right-click a victim (Ask about case) or /smell near " + tc->crimeCellName) + "\n" +
                          "  Starting lead: " + tc->victimName + " near " + tc->crimeCellName + "\n" +
                          "  Hideout status: " + (tc->hideoutRevealed ? ("Located at " + tc->hideoutCellName + " — right-click the quarry to Confront or Parley") : "Still tracking via witnesses and /smell");
        if (!tc->clues.empty())
        {
            out += "\n  Collected Leads (" + std::to_string(tc->clues.size()) + "):";
            for (const auto& cl : tc->clues)
                out += "\n   · [" + cl.kind + "] " + cl.summary;
        }
        return {true, out, tc->id};
    }
    if (verb == "ask" || verb == "question" || verb == "rumors")
    {
        std::string resolved = target;
        if (!resolved.empty() && !world_.entity(resolved))
        {
            const std::string needle = lowerAscii(resolved);
            for (const auto* o : world_.entitiesIn(e->cellId))
                if (o && o->npc && !o->dead && !o->transient && lowerAscii(o->name).find(needle) != std::string::npos)
                {
                    resolved = o->id;
                    break;
                }
        }
        return world_.askNpcTrailRumor(id, resolved, partyIds);
    }
    if (verb == "sniff" || verb == "smell" || verb == "scent")
    {
        scentPulseUntil_[id] = world_.time() + 15.0;
        auto r = world_.sniffTrailCase(id, true, partyIds);
        if (r.ok)
        {
            record(Character, id);
            return r;
        }
        return {true, "You drop your muzzle and sweep the wind, but no trace of your case's scent reaches you here. Follow witness directions or ask nearby locals.", {}};
    }
    if (verb == "confront" || verb == "parley" || verb == "rescue")
    {
        auto r = world_.confrontTrailQuarry(id, target, verb == "parley", partyIds);
        if (r.ok)
            record(Economy | Character, id);
        return r;
    }
    return {false, "Case commands: /case list, /case take [id], /case notes, /case ask [npc], /case sniff (or /smell), /case confront, /case parley, /case drop.", {}};
}

} // namespace ratw::game
