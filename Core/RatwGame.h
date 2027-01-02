#pragma once
// The game (Docs/Design/26-living-npcs.md, Phase 6; 27-browser-client.md): the one authority. The server
// (Server/ratw_server.cpp) runs it behind its WebSockets; tests run it directly. It holds the world and its society,
// accounts and characters, commands, snapshots and events, NPC conversation through the NPC Mind, the Dungeon Master's
// actions and spawn rules, saves, and releases. A host (the server, or a test) makes a Connection for each client and
// calls in.
#include "RatwAccountsCore.h"
#include "RatwCheckpoint.h"
#include "RatwDbStore.h"
#include "RatwDirector.h"
#include "RatwJournal.h"
#include "RatwJsonDoc.h"
#include "RatwMind.h"
#include "RatwNames.h"
#include "RatwParty.h"
#include "RatwVoice.h"
#include "RatwTalk.h"
#include "RatwUnderstand.h"
#include "RatwArtwork.h"
#include "RatwChapters.h"
#include "RatwFactions.h"
#include "RatwEstates.h"
#include "RatwCamps.h"
#include "RatwPerf.h"
#include "RatwPg.h"
#include "RatwPool.h"
#include "RatwSections.h"
#include "RatwPeople.h"
#include "RatwReports.h"
#include "RatwStanding.h"
#include "RatwStars.h"
#include "RatwBooks.h"
#include "RatwNewcomers.h"
#include "RatwDocuments.h"
#include "RatwSocialCore.h"
#include "RatwTavernGames.h"
#include "RatwFame.h"
#include "RatwChronicle.h"
#include "RatwTroubles.h"
#include "RatwProjects.h"
#include "RatwStorylines.h"
#include "RatwWatch.h"
#include "RatwHealth.h"
#include "RatwTickets.h"
#include "RatwWorld.h"

#include <atomic>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace ratw::game
{
// One client as the game sees it. The host delivers what the game sends, and keeps the object alive until it has
// called Game::disconnect for it.
class Connection
{
  public:
    virtual ~Connection() = default;
    virtual void event(const std::string& json) = 0;          // Reliable and in order.
    virtual void snapshot(const std::string& json) = 0;       // May be lost; each replaces the last.
    // The snapshot as values, for a host that sends it in a form of its own (the server packs it: RatwPack.h). By
    // default, as JSON text to snapshot(). Called on the game's worker threads, one at a time for any one client.
    virtual void snapshotValue(const json::Value& root) { snapshot(json::dump(root)); }
    virtual void motion(const json::Value& frame) = 0;        // May be lost (the host sends it in binary).
    // Account passwords are accepted only from this computer: the native transport is not encrypted.
    virtual bool allowsLocalCredentials() const = 0;
    // Ends the connection once what is queued for it has been sent: a wolf whose account central has banned is sent
    // out (doc 77, 5.1). The host does it (the server closes the WebSocket); by default nothing happens.
    virtual void closeAfterSending() {}

    std::uint64_t id = 0;                                     // Unique for the life of the server.
    // The account: its username (password mode), or central's id for it from a ticket (ticket mode, doc 77).
    std::string entityId, developmentIdentity, accountUsername;
    // Ticket mode (doc 77, 5): the wolf the ticket admitted, and the identity it carried, until the wolf arrives or
    // leaves; and how many hellos this connection has sent.
    std::string ticketWolf;
    json::Value ticketIdentity;
    std::string ticketTier;                                   // The ticket's `tier`: the wolf's, made on central.
    int hellos = 0;
    std::string motionSession, motionCell;
    int motionGeneration = 0;
    sections::Held held;                                      // What of its snapshots it is known to hold.
    // Movement (Docs/Design/31-responsiveness.md, Phase 3): whether this client walks its own wolf when it may (it
    // asks, with {"type":"walking","mode":"client"}), and the mode the server has it in: 0 free, 1 held (the server
    // walks it: the moments around a fight), 2 fighting (in an arena: no walking at all).
    bool clientWalking = false;
    // It shades the terrain itself (doc 31, Phase 4.6): its snapshots leave the visibility rows out.
    bool clientSight = false;
    // It last walked by keys (a "move"), not by poses: the server walks it until a pose comes (rising from a sit, or a
    // script that drives the wolf by keys).
    bool keysWalking = false;
    std::uint8_t movementMode = 0;
    // Its line to the server as its page last told it (doc 31, the health tracker: {"type":"net"} every 30 s): ping
    // in ms, the middle, the 95th percentile and the worst of the last minute's; corrections ever received; when.
    double netP50 = -1, netP95 = -1, netMax = -1, netAt = -1;
    int netCorrections = 0, netCorrectionsCounted = 0;
};

// Where the game's save lives. The database (DbStore) for a world from the database; a file for a world from files.
class Store
{
  public:
    virtual ~Store() = default;
    virtual bool database() const = 0;
    virtual std::string load() = 0;                           // "" for none yet; {"schema":-1} if unreadable.
    virtual bool save(DbStore::Build build, std::uint64_t revision) = 0;               // Stored before returning.
    virtual bool saveInBackground(DbStore::Build build, std::uint64_t revision) = 0;
    virtual bool flush() = 0;
    virtual void queueEvents(std::vector<WorldEvent> events) = 0;
    // The events queued so far to the log now, without a checkpoint (doc 85, Phase 7); a store without a log: nothing.
    virtual void flushEvents() {}
    // The world's facts for its live stories (doc 85, Phase 8), written with the next write of the events; a store without
    // the table: nothing.
    virtual void queueFacts(std::string) {}
    virtual std::vector<std::pair<std::string, std::string>> externalNpcStates() = 0;
    virtual std::string error() const = 0;
    // The journal of valuable changes (RatwJournal.h; Docs/Design/31-responsiveness.md, Phase 2), and its records after
    // a seq. Null where there is none: valuables are then saved whole, waiting, as before.
    virtual journal::Writer* journal() { return nullptr; }
    virtual bool journalAfter(std::uint64_t, std::vector<journal::Record>&, std::string&) { return true; }
    // The file a forked snapshot writes itself (a world saved to a file); "" for a store that is handed the document.
    virtual std::string snapshotFile() const { return {}; }
    // The highest revision stored so far; a store that stores before save() returns says so at once.
    virtual std::uint64_t storedRevision() const { return UINT64_MAX; }
};
// The database store (game.checkpoints) as a Store.
std::unique_ptr<Store> databaseStore(const std::string& conninfo, const std::string& worldId, std::string& error);
// A private file (owner-only permissions), written whole each time by replacing it.
std::unique_ptr<Store> fileStore(const std::string& path, std::string& error);
// Kept in memory only: for tests.
std::unique_ptr<Store> memoryStore();
// A scratch server's store (Options::scratch): reads its save from `inner`, writes nothing anywhere.
std::unique_ptr<Store> scratchStore(std::unique_ptr<Store> inner);

struct Options
{
    // A world from the database: its key in the world registry (Database/worlds.json: "prod", "dev"...), read with `conninfo` (a libpq connection string). Else a world
    // file (RATW_WORLD manifest, absolute path), else the built-in demo world.
    std::string database, conninfo, worldFile;
    // The registry's kind for `database` ("dev" or "live"; the launcher passes it: --world-kind), "" when unknown or a
    // world from files. A dev world's Dungeon Masters may add goods to a shop's till by hand (/store: doc 67, 6;
    // since doc 79 a plain add, the store room being gone).
    std::string worldKind;
    // The port and address its players connect to (ratw_server's --port, --bind), named in its claim on a database
    // world, so the studio's Play can open the running server's game (0, "": not said).
    int webPort = 0;
    std::string webBind;
    // A world build exported as files (world.ratw and the rest, cells/ID.cell, seams/ID: what tools/world_build.py
    // export writes), played offline with its residents as built: the load test's world. In place of worldFile.
    std::string worldExport;
    std::string savePath;                                     // For a world not from the database.
    std::vector<std::string> cellFiles;                       // For the demo world: authored cell files loaded over it.
    // Whether a save that can't be read (or saved to) stops the server. Always for a database world; a world from files
    // may play on without saving (as the offline demo worlds do), with the save left as it was.
    bool requireStorage = true;
    std::string dialogueEndpoint;                             // The NPC Mind (loopback only); empty for authored lines.
    // Cheaper voices (Docs/Design/28-ai-cost.md): the speech router (a directory with router.json; empty: off), and the
    // ledger of who answered each NPC line (empty: none kept).
    std::string voiceData, voiceLog;
    // The ledger's words too (Docs/Design/84 §15.6, --log-talk-words; tools/server.sh turns it on for DEV worlds): each
    // NPC line's words, the rule or scene it came from and its moves, as records of kind "words" (tools/ai_cost.py
    // doesn't count them). Off: the ledger is as it was, with no words.
    bool logTalkWords = false;
    // The talk ledger (Docs/Design/84 §8.7, Phase 5): what residents talked of, kept in the checkpoint. Off
    // (--no-talk-ledger) for fast economy sims: nothing is written to it.
    bool talkLedger = true;
    // A checkpoint file to start from instead of the world's own save (the conversation simulator's fixtures: doc 84
    // §15.1). Only with `scratch`: read, never written; no journal is replayed over it and a database world's copied
    // NPC states are not applied.
    std::string checkpointFile;
    // The world build to load (world.builds' id), not the newest: a scratch game only (the simulator's fixtures were
    // recorded on one build, and replay on it: doc 84 §15.1, the slice-end review). 0: the newest.
    std::int64_t worldBuild = 0;
    // The talk library (Docs/Design/62-talk.md: Data/Talk): every written line residents say. Empty: Talk beside
    // voiceData (Data/Voice -> Data/Talk); none at all if there's no voiceData either.
    std::string talkData;
    // Mantles from files, not the world database's rows (Docs/Design/84 §9.4, §17.5-17.6, Phase 9): every `ready` .mantle
    // under this directory (an export, or Tests/fixtures/mantles), each worn by the resident it was written for. For
    // worlds without a database, the simulator and the tests; it takes the place of the rows when given. Empty: the rows.
    std::string mantlesFrom;
    // Overheard NPC exchanges written live by the Mind, at most this many an hour; 0 (the default): never, the talk
    // library voices them all.
    int ambientModelCallsPerHour = 0;
    // Whether residents answer what players say in open chat (Docs/Design/84 §13.1, Phase 12; --residents-answer-chat).
    // Off, the default: everything a resident says to a player is said in the dialogue window. Chat is still heard
    // (publish), gives a sneak away, teaches an introduced name and counts toward scenes; a resident within earshot
    // keeps what it overheard (Game::overheard), and one named or chosen glances over and the player is told how to
    // talk with them. On: residents answer chat as they did before Phase 12, and a shopkeeper greets a customer aloud
    // (react.customer) rather than looking up (the tests of what they answer).
    bool residentsAnswerChat = false;
    // Residents' letters (doc 55, 5) polished by the light model: at most this many an hour; 0 (the default): templates.
    int letterModelCallsPerHour = 0;
    // Performing (doc 54, 1): how long a performer may be quiet, and perform at most (real seconds). Tests shorten them.
    double performQuietSeconds = 120, performLongestSeconds = 1800;
    double awayBreakSeconds = 3 * 86400;   // A break, for welcome back (doc 56, 10): three real days.
    std::string directorDirectory;                            // The operator bridge's private directory (RatwDirector.h).
    bool devTools = false, devIdentity = false;               // Development-only commands and "hello" logins.
    // A community world's narrow cheats (world.toml's cheats = "host": Docs/Design/78, 8): the host's tools may give
    // Gifts and tiers (character.gift, account.unlock) and reward the host's own wolves; players get no socket cheats,
    // nobody the Dev Console. Listed "cheats on". Refused on an official world, as --dev-tools is.
    bool hostCheats = false;
    bool fullSnapshots = false;                               // Send every snapshot whole (see RatwSections.h).
    // A scratch server (Docs/Design/20-world-database.md, "Scratch servers"): the world and its save are read as usual,
    // but nothing is ever written back: no saves, journal, DM actions taken, spawns recorded, artwork, LIVE map or
    // health; its database session is read-only besides. It doesn't need to own the world, so it runs beside the
    // real server and any number of other scratch servers.
    bool scratch = false;
    // Snapshots of the world taken by a forked copy of the server, so the game never waits for one (doc 31, Phase 2).
    // For a database or file world; tests turn it off to snapshot in place.
    bool forkSnapshots = true;
    // Worker threads that key, write and compress players' snapshots in parallel after each tick (doc 31, Phase 4); 0
    // (the default, and tests') does it all on the game thread. The server asks for the cores it has, less two.
    unsigned workerThreads = 0;
    std::string connectionLabel = "Authoritative server · 20 Hz";
    // Names hidden until introduced (doc 32, 1.5). Off only for tests written before introductions.
    bool hiddenNames = true;
    // The social level each of a Chapter's three founders needs (doc 32, 3.1; a placeholder). Tests lower it.
    int chapterFoundingLevel = 5;
    // Earned Gift tiers (doc 49, Phase 5): with `openTiers` every account may make Gifted and Quickened wolves (tests,
    // scratch servers: --open-tiers); `oneWolfPerAccount` keeps an account's wolves out of the world together, so
    // nobody pays or stars themselves.
    bool openTiers = false;
    bool oneWolfPerAccount = true;
    // Ties (doc 52, 4): a new account's first wolf must take one; tests of other things make wolves without.
    bool tiesOptional = false;
    double tieLapseSeconds = -1, tieOfferSeconds = -1;        // -1: the rules' own (7 days, 3 minutes). Tests shorten them.
    // Scene recaps (doc 50, 5): how long the lines a member perceived must span for the model to write their recap, in
    // seconds; -1 for the rules' own (5 minutes). Tests lower it.
    double recapModelSeconds = -1;
    // How fast the world runs (Game::setSpeed): 1 as ever, 16 sixteen times as fast.
    double speed = 1;
    // --speed max (Game::setSpeedMax): as fast as the machine goes while nobody is connected, MaxSpeed while anyone is.
    bool speedMax = false;
    // Ticket mode (Docs/Design/77-central-accounts-and-hosted-worlds.md, 5 and 5.1): opt-in, with `url` set (the
    // server's --central). Wolves then join with hello{ticket, protocol} from central, checked here with central's
    // public keys (the file `keysFile`, which the world agent keeps: tools/world_agent.py); they arrive once
    // (character_arrive) and come straight in after. No passwords at all, from loopback or anywhere; no development
    // identities; on an official world no dev tools or open tiers either. Without `url`, everything is as it was.
    struct Central
    {
        std::string url, worldId, keysFile;
        bool official = false;                    // As central lists it: tickets name the kind, and must agree.
        std::string worldName = "A Run Against the World world";
        int playerLimit = 100;                    // Wolves in the world at once.
        // First arrivals (each makes an economy account and a welcome: doc 77, 5.1): at most so many an hour in the
        // world, and an hour for one account. First guesses.
        int arrivalsPerHour = 600, accountArrivalsPerHour = 3;
        // Quickened wolves may join (doc 49, 9.1; --no-quickened-wolves, world.toml's quickened_wolves = false: off).
        // Said in GET /status (`quickenedWolves`), so central lists it and refuses their tickets; refused here too.
        bool quickenedWolves = true;
    } central;
};

// Removes the snapshot folders ("ratw-snapshots-<pid>") in `temp` of this user's database servers that are gone (a crash
// left them, a whole world inside); returns how many. Run as a server makes its own (RatwGameJournal.cpp).
std::size_t sweepSnapshotFolders(const std::string& temp);

class Game
{
  public:
    explicit Game(Options options);
    ~Game();
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    // Where the save of a world not from the database lives, in place of `savePath`: set before start().
    void useStore(std::unique_ptr<Store> store) { customStore_ = std::move(store); }
    // A build's manifest without the people's records (residents, routes, the economy and store room, factions, families),
    // which come from live.people_manifest instead (loadWithLivePeople).
    static std::string withoutPeople(const std::string& manifest);
    // Loads the world and its save. False, with the problem, if the server must not run.
    bool start(std::string& problem);
    // Server health (doc 31, the health tracker; Core/RatwHealth.h): a minute's window as the host's meter saw it, with
    // the world's own parts, players' pings and slow connections; and one tick that ran long. Kept for a world in the
    // database or saved to a file; nowhere for one in memory.
    struct Backlog
    {
        std::size_t largest = 0;                    // Bytes waiting to go to the client with most waiting.
        std::size_t slow = 0;                       // Clients with more than SlowBytes waiting.
        std::size_t dropped = 0;                    // Frames dropped for a client too far behind, ever.
        static constexpr std::size_t SlowBytes = 256 * 1024;
    };
    void healthWindow(const perf::Meter::Window& w, std::size_t clients, const Backlog& backlog);
    void healthSpike(const perf::Meter::Window::Slow& pass);
    static constexpr double SpikeMs = 100;
    // Where notes go (level: "info", "warning", "error"). Standard error until set.
    std::function<void(const char* level, const std::string& text)> log;

    // Ticket mode (Options::central): whether it is on; this world's /status (doc 77, 5.1: world id, name, protocol,
    // build, the client-data hash, players, limit, voices, private, cheats), for the server to serve; the wall clock
    // tickets are checked against (Unix seconds; tests set it before start()); central's keys read again from their
    // file now (false, with why, if they can't be).
    bool ticketMode() const { return !options_.central.url.empty(); }
    json::Value worldStatus() const;
    std::function<double()> ticketClock;
    bool reloadCentralKeys(std::string& problem);
    // Ticket mode's files beside central's keys, in the world agent's directory (the one holding --central-keys; doc 77,
    // 7): online.json, the wolves in the world now, which the agent's heartbeat sends central, written about every 15 s
    // whole and atomically (a temporary file, then a rename); and bans.json, the accounts central has banned as this
    // world sees them (the tickets' `sub`), which the agent writes from each heartbeat's reply and this world reads
    // again when it changes (checked about every 5 s, by size and time as the keys are). A banned account's hello is
    // refused, and its wolf in the world is sent out. The server calls ticketFiles about once a second; nothing happens
    // in password mode. writeOnline and reloadBans do each at once (false, with why, if they couldn't). A scratch server
    // (Options::scratch) reads bans.json but never writes online.json: the directory is the real world's agent's.
    void ticketFiles();
    std::function<double()> ticketFilesClock;       // (Tests: the seconds ticketFiles' periods count; else monotonic.)
    bool writeOnline(std::string& problem);
    // unlocks.json (every ticket world; doc 49, 9.1): {"world", "at", "quickened": [the wolves of every account whose
    // standing here has opened Quickened, the latest first]}, which the agent's heartbeat sends central so the account
    // has Quickened in every world (central takes it from an official world, or an approved one: doc 77). Written when
    // it changes (looked at as online.json is), whole and atomically.
    bool writeUnlocks(std::string& problem);
    // stars.json (every ticket world; doc 77, approved worlds): {"world", "at", "stars": [{"id", "kind", "from", "to",
    // "at", "counted"}]}: the star book's last 30 days of stars between ticket wolves (giver and recipient wolf ids),
    // newest first, at most 1,000, which central matches against the givers' own confirmations. Written as unlocks.json.
    bool writeStars(std::string& problem);
    // Quickened has just opened for this account (earned, or a Dungeon Master's grant): its wolves here are told, with a
    // fanfare where it counts (doc 49, 9.1): on an official world (for the whole account, every world) or a password
    // world (here). A community world's own standing opens nothing on central, so it says nothing.
    void announceQuickened(const std::string& account);
    bool reloadBans(std::string& problem);
    bool bannedByCentral(const std::string& account) const { return centralBans_.count(account) > 0; }
    // The world's host (doc 77, 3.2): host.json in the same directory, {"at", "host": the host account's ticket `sub`
    // here, or null}, written by the agent from each heartbeat's reply and read again when it changes, as bans.json is.
    // Only a community world in ticket mode has a host; every wolf of the host's account has the host commands
    // (RatwGameDev.cpp), never the Dev Console's. A world ban is the host's, by account, kept with the account record
    // (people::AccountRecord::worldBan): refused at hello, the account's wolves here sent out.
    bool communityWorld() const { return ticketMode() && !options_.central.official; }
    bool reloadHost(std::string& problem);
    const std::string& hostAccount() const { return hostSub_; }
    bool isHost(const Connection* c) const;
    bool bannedHere(const std::string& account) const;
    // Who decides what waits on a decision, as a reply names them: "the host" on a community world, else "the
    // Dungeon Masters" (capitalised for a sentence's start).
    std::string deciders(bool capital = false) const;

    void connect(Connection* c);                              // A new client: it is shown the lobby.
    void disconnect(Connection* c);                           // Its character leaves the world first.
    void command(Connection* c, const std::string& json);
    void acknowledge(Connection* c, double revision, bool missing);   // It applied that snapshot (or lacks a part).
    // A client walking its own wolf says where it is (link::Pose; the same as the "pose" command, without the JSON).
    void pose(Connection* c, std::uint32_t seq, double x, double y, double facing, double ix, double iy);
    void tick(double dt);                                     // 20 times a second (dt 0.05), times the speed.
    // Fast-forward: the server ticks `speed` times as often, each tick the same 0.05 s of the world as ever, so nothing
    // is skipped; the world just runs faster than real time (as fast as the machine can, if it can't keep up). What
    // belongs to real time keeps to it: frames and snapshots to the clients, saves, the database polls, the Dungeon
    // Master's director and the NPC Mind's ambient voices (so no more model calls an hour). 1 to MaxSpeed.
    static constexpr double MaxSpeed = 1000;
    void setSpeed(double speed);                    // (Ends setSpeedMax.)
    double speed() const { return speed_; }
    // Max speed (--speed max, /speed max; doc 69): while nobody is connected the cap is lifted and the host ticks as fast
    // as it can (uncapped()), telling the game how fast that really is (setMeasuredSpeed), so what keeps to real time
    // still does; anyone connecting brings it back to MaxSpeed, and leaving it uncapped again.
    void setSpeedMax(bool on);
    bool speedMax() const { return speedMax_; }
    bool uncapped() const { return speedMax_ && clients_.empty(); }
    void setMeasuredSpeed(double speed);
    void save();                                              // Stored before returning.
    // Waits for the journal's records to be written and sends the replies waiting for them (tests and tools; the
    // tick does this as it goes, without waiting).
    void settle();
    // Held for a story (doc 54, 4): what a DM's estate.hold does, for tools and tests.
    Result holdForStory(const std::string& cell, double days, const std::string& reason) { return holdPlace(cell, days, reason); }
    // A character held still by the host (tests): no walking of any kind until released. A fighter in an arena, and
    // anyone Downed, are held so by the world's fights (doc 33) without it.
    void setFighting(const std::string& id, bool fighting);
    enum MovementMode : std::uint8_t
    {
        FreeMovement = 0,
        HeldMovement = 1,
        Fighting = 2,
    };
    // Held around a fight: this close to a standing hostile, or this soon after a blow or an offence.
    static constexpr double HostileNear = 8, HeldAfter = 10;
    // A status the host should exit with, once asked (75: a new release was published and nobody is playing; 76: the
    // world closed for maintenance, or is closed and the server refused to start).
    int exitRequested() const { return exit_; }
    // Maintenance (doc 66, section 4): the world's admin.server_state says maintenance (NOTIFY ratw_maintenance, or the
    // minute's check). Players are told and given MaintenanceGrace seconds (none if nobody is connected); then the
    // world is saved and the host exits with MaintenanceExit. Called off again before then, play goes on.
    static constexpr int MaintenanceExit = 76;
    static constexpr double MaintenanceGrace = 60;
    // Open only to the host (doc 78, 10.3; migration 0065's host_only state): the server runs, and a ticket-mode world
    // admits only its host's tickets (a first look at a new map). Without central there is no host to know: it is open.
    bool hostOnly() const { return hostOnly_; }
    void hostOnly(bool on) { hostOnly_ = on; }      // (The state as read; tests set it.)
    // The build-format number (doc 78, 12.5; world.builds.format, tools/world_build.py's BUILD_FORMAT): this server
    // loads the current format and the one before it, so a format bump doesn't force a rebuild.
    static constexpr int WorldBuildFormat = 1;
    static bool readsBuildFormat(int format) { return format >= 1 && (format == WorldBuildFormat || format == WorldBuildFormat - 1); }
    void beginMaintenance(const std::string& why);
    void endMaintenance();
    bool closingForMaintenance() const { return maintenanceLeft_ >= 0; }
    // Where the game thread's time is counted (Docs/Design/31-responsiveness.md, Phase 1); none by default.
    void setMeter(perf::Meter* meter)
    {
        meter_ = meter;
        worldDb_.meter = meter;
    }
    bool storageReady() const { return storageReady_; }
    World& world() { return world_; }
    const documents::Store& documents() const { return documents_; }   // (Letters and notices: for tests and tools.)
    const party::Parties& parties() const { return parties_; }           // (Parties and who travels with them: for tests.)
    // A character's social standing is its account's (doc 49): the social XP of all the account's characters together
    // (a development identity's wolf, with no account, its own), and the level that makes on standing.json's curve.
    long long socialXp(const std::string& characterId) const;
    int socialLevel(const std::string& characterId) const;
    SocialLedger& ledger() { return social_; }               // The social ledger (doc 08), for tests and tools.
    // Whether either wolf's account blocks the other's (doc 50, 7): the test docs 51-58 call before anything between two.
    bool blocked(const std::string& a, const std::string& b) const;
    // Whether two wolves' accounts are friends (doc 50, 4): doc 51 shows friends the exact star count.
    bool areFriends(const std::string& a, const std::string& b) const;
    // One character's entry on another, as it sees it (doc 50, 5: with all its recaps), or null: for tests and docs 52-56.
    json::Value knownFor(const std::string& owner, const std::string& other) const;
    // Newcomers (doc 52): whether an account is still new (15 hours played or social level 3 ends it, for good), and
    // the start towns this world has, the busiest first-character choice among them, and each one's recent mean.
    bool isNewcomer(const std::string& account) const;
    std::vector<std::string> startTowns() const;
    std::string suggestedStart() const;
    double startTownMean(const std::string& town) const { return townCounts_.mean(town); }
    // Mentors (doc 52, 3): whether an account may mentor (and why not), and a Dungeon Master turning it off or back on.
    bool mayMentor(const std::string& account, std::string& why) const;
    Result revokeMentor(const std::string& account, bool revoke, const std::string& by);
    // Ties (doc 52, 4): every tie by its id, for tests and tools; a Dungeon Master ending a character's tie.
    const std::map<std::string, newcomers::Tie>& ties() const { return ties_; }
    const std::map<std::string, newcomers::Vouch>& vouches() const { return vouches_; }
    Result endTieOf(const std::string& character, const std::string& by);
    // Story books (doc 51, Phase 7): every book, for tests and tools; a DM's tie of one to a world storyline.
    const std::map<std::string, books::Book>& storyBooks() const { return books_; }
    Result tieBookToStoryline(const std::string& book, const std::string& storyline, const std::string& by);
    // The star book (doc 51): every star by the receiving account, and what a viewer sees of a wolf's (exact for its
    // own player and a friend who sees which wolf is theirs, bands for everyone else).
    const stars::Book& starBook() const { return starBook_; }
    stars::Book& starBook() { return starBook_; }            // (For tests and tools, as ledger() is.)
    json::Value starsFor(const std::string& viewer, const std::string& target) const;
    // Every report kept (doc 50), by id: for tests and tools (the DM app reads game.reports itself).
    const std::map<std::string, reports::Report>& reportsKept() const { return reportCache_; }
    Result decideReport(const std::string& id, const std::string& decision, const std::string& outcome, int hours, const std::string& by);
    // Upheld reports against an account in the last `days` days (doc 50): docs 49 and 52 ask.
    int upheldReportsWithin(const std::string& account, int days) const;
    // What a resident is told of a player it answers (doc 50): only what it could perceive of their profile.
    std::string profileContext(const std::string& npc, const std::string& player) const;
    // An account's earned Gift tiers (doc 49, Phase 5): the DM's account.unlock ("grant" or "revoke" a tier, "hold" or
    // "release" new unlocks), and what is open and still needed.
    Result unlockTier(const std::string& account, const std::string& tier, const std::string& op, const std::string& by);
    const json::Value* tiersOf(const std::string& account) const
    {
        const auto it = tiersViews_.find(account);
        return it == tiersViews_.end() ? nullptr : &it->second;
    }
    // Factions in play (doc 32, Part 4): for tests and tools to define factions without a database.
    faction::Factions& factions() { return factions_; }
    chapter::Chapters& chapters() { return chapters_; }
    estate::Estates& estates() { return estates_; }
    camp::Camps& camps() { return camps_; }
    // A Dungeon Master's decision on a treaty or a House (Phase 9); without one within a game day, the faction's rule.
    Result decideTreaty(const std::string& id, bool approve, const std::string& by);
    Result decideHouse(const std::string& chapterId, const std::string& factionId, bool approve, const std::string& by);
    // What the game says itself to what a player said to an NPC (doc 28), "" when a model should answer: for the voice
    // checks and the review page (tools/ai_review.py) as much as for play.
    // `asIntent`: answer as if the router had found that intent (a dialogue tree's `ask player.<intent>`, doc 83).
    std::string gameAnswer(const std::string& npcId, const std::string& playerId, const std::string& heard, bool identified,
                           const std::string& asIntent = {});
    // A conversation in the dialogue window (Docs/Design/83-dialogue-trees.md; Core/RatwGameDialogue.cpp): at most one
    // a player, kept here and never saved (a restart closes it). The server runs the tree; the client shows the node.
    struct DialogueSession
    {
        int id = 0;
        std::string npc, tree, node, entry;
        talk::Facts bound;                          // The item chosen from an `each` (topic.job_title...).
        std::vector<talk::ShownChoice> shown;       // The node's choices as last sent.
        std::string line;                           // The resident's last line.
        std::string mood;                           // The face's mood with it (Phase 5: Game::dialogueMood).
        std::deque<std::pair<std::string, std::string>> history;   // (who, words): "npc" or "you", the last four lines.
        double changed = 0;
        bool asleepAtOpen = false, inShop = false, awaiting = false;   // awaiting: a free line is being answered.
        bool quiet = false;                         // Opened again within seconds: its greeting not said aloud.
        // Doc 84 §13.4 (Phase 13): the move the player made with the choice that led here (an `answers` node answers it),
        // and what was talked of in this window (topics, for the ledger's note when it closes).
        std::string asked;
        std::vector<std::string> topics;
    };
    // What each player has heard (doc 84 §13.4.5, Phase 13): filled when a line asserting a claim is heard (ambient talk
    // in earshot), or one is told in a window (the gossip); it unlocks the window's knowledge choices. Saved in the
    // checkpoint (peopleSave). 32 a player, 14 days.
    struct PlayerClaim
    {
        std::string key, kind, subject, object, place, words, from;   // words: "Wick Marshwade was robbed on the road"
        double day = 0;
    };
    static constexpr std::size_t PlayerClaimsKept = 32;
    static constexpr double PlayerClaimDays = 14;
    void playerHeard(const std::string& playerId, PlayerClaim claim);
    // The claim a player hears, in the words they'd bring it up in ("" when it can't be said): as the player knows the
    // names; to its victim as "...tried to rob you".
    PlayerClaim claimHeard(const std::string& playerId, const Belief& b, const std::string& from, const std::string& toWhom = {}) const;
    const std::map<std::string, std::deque<PlayerClaim>>& playerClaims() const { return playerClaims_; }
    const DialogueSession* dialogueOf(const std::string& playerId) const
    {
        const auto f = dialogues_.find(playerId);
        return f == dialogues_.end() ? nullptr : &f->second;
    }
    // Roleplay experience for a line a player wrote themselves in the dialogue window (doc 83): what it paid (0 for a
    // default line, a near copy of it, a short or repeated one, or over the day's allowance).
    int dialogueExperience(const std::string& playerId, const std::string& npcId, const std::string& said,
                           const std::string& offered);
    // The other roles (doc 83, Phase 3): what a tree knows of the watch, an inn, a master, a priest, a companion, the
    // town and the resident's gossip, as the player stands with this resident now; the places in town one asks the way
    // to (here.places), and the troubles this wolf may do something about (here.troubles).
    void dialogueRoleFacts(const std::string& playerId, const std::string& npcId, talk::Facts& facts);
    // A resident's kind of work in the talk library's words (talk::jobCategory: innkeeper, priest, guard...).
    std::string jobCategoryOf(const std::string& npc) const;
    // What an NPC Mind is told for a reply to what a player said (also for the review page).
    mind::Context dialogueContext(const std::string& npcId, const std::string& playerId, const std::string& heardText,
                                  bool identified);
    const std::map<std::string, Entity>& characters() const { return characters_; }
    // The talk library (doc 62): how many rules and scenes are loaded, and how many a character has heard.
    std::size_t talkLibrarySize() const { return talk_.size(); }
    // The world build a database world loaded (world.builds' id; 0 for an export or a file world).
    std::int64_t loadedBuild() const { return loadedBuild_; }
    const talk::Library& talkLibrary() const { return talk_; }
    // Doc 84 Phase 9: who wears which loaded mantle (resident -> mantle), and one mantle read again (mantle.sync's hot
    // reload: from its rows, or its file under Options::mantlesFrom), or one resident's voice and mantle (voice.sync <npc>).
    const std::map<std::string, std::string>& mantleWearers() const { return mantleOf_; }
    Result loadMantle(const std::string& id);
    // Doc 84 Phase 10: the DM's mantle.assign <npc> (payload {"mantle": id}, or "npc mantle") and mantle.release <npc>.
    Result assignMantle(const std::string& npc, const std::string& mantle, const std::string& how = "dm");
    Result releaseMantle(const std::string& npc);
    Result loadVoice(const std::string& npc);
    // What the talk library is asked when `a` speaks to `b` (to no one: b "") of a concept, here and now: the two
    // speakers, the place and moment, and `facts` (the topic's own) over them.
    talk::Query talkQuery(const std::string& a, const std::string& b, const std::string& concept, const talk::Facts& facts = {});
    // The same for `a` talking to `b` of the best topic the world has for them now (as the ambient director would).
    // `hearer`: the player it's said for, whose list's prices it names (doc 79, 11), "" for none.
    talk::Query talkTopicQuery(const std::string& a, const std::string& b, const std::string& hearer = {});
    // The ambient director in its two halves (Docs/Design/84 §15.1, for the conversation simulator): ambientSpeak says
    // what is due of the exchanges under way and ends those whose two part, fall or are spoken to; ambientStart begins
    // the director's pick for these listeners (player characters' ids), if fewer than three are under way. ambient(dt),
    // run every tick, is the two, with a look every five seconds for the players connected (and setTalkListeners').
    void ambient(double dt);                                  // Picks, voices and speaks NPC-to-NPC exchanges.
    void ambientSpeak(double dt);
    void ambientStart(const std::vector<std::string>& listeners);
    // Listeners nobody plays (the simulator's, placed with World::addPlayer): the director looks for them as for the
    // connected players, and they hear as those do (heard sets). None on a server.
    void setTalkListeners(std::vector<std::string> ids) { talkListeners_ = std::move(ids); }
    // Doc 84 §16 (B1, Phase 4): how long the director takes, in milliseconds: each beat (its facts, the engine's choice,
    // a joiner looked for, an interruption) and each look for a new talk. Kept only when asked for (talk_bench, talk_sim).
    struct TalkTiming
    {
        std::vector<double> beats, looks;
    };
    // The director's timings (B1, doc 84 §16): kept in `timing` from now on (nullptr: no longer). talk_bench, talk_sim.
    void setTalkTiming(std::shared_ptr<TalkTiming> timing) { talkTiming_ = std::move(timing); }
    // Each line of residents' talk as it is spoken (the ambient director's exchanges and multi-line reactions), and
    // each exchange as it ends, with why: the simulator's transcripts (doc 84 §15.1). Unset on a server.
    struct AmbientLine
    {
        std::uint64_t conv = 0;
        int beat = 0;                               // 0 for its first line.
        std::string who, to, text, cell, hearer, topic, claim, route;
        talk::LineInfo info;                        // Entry, alternative and layers ("" entry: a model's or authored).
        std::string subject;                        // The topic's subject (a claim's), if it has one.
        std::string seen;                           // The teller saw it ("yes"), heard it ("no"), or neither applies ("").
        // Phase 4: whether the one spoken to held the topic's claim before the talk began ("yes", "no"; "" when the topic
        // has none): the scorecard's T5.
        std::string knew;
        // Phase 6: the topic's claim kind and kind (topic.claim_kind, topic.kind) as the line was said: T2 judges pity
        // and gladness by them (truth.json's pity and glad).
        std::string claimKind, topicKind;
        // Slice 2's review: the key of what the line is telling, if it is told a listener once (a claim, one's own news,
        // a deed, the town's crime and news; "" else), as the talk now is (it may have turned): K3, line by line.
        std::string toldKey;
    };
    struct AmbientEnd
    {
        std::uint64_t conv = 0;
        std::string teller, listener, cell, hearer, topic, route;
        std::string reason;                         // "done", or why it broke off: "apart", "cell", "gone", "busy", "chat".
        int spoken = 0, written = 0;                // Lines said, of those written.
        std::vector<std::string> chain;             // The rules and scenes it was written from, in order.
        std::string ended;                          // How the talk library's conversation ended (talk::Said::ended).
        // Phase 4: everyone in it (a third who joined last), why the third joined, whether it was broken off with a line
        // that says so (§8.10: the scorecard's marked break), and scene turns dropped when they no longer held.
        std::vector<std::string> people;
        std::string stake;
        bool marked = false;
        int dropped = 0;
    };
    std::function<void(const AmbientLine&)> onAmbientLine;
    std::function<void(const AmbientEnd&)> onAmbientEnd;
    // The checkpoint as it would be saved now, as JSON text (the simulator's fixtures: doc 84 §15.1): no journal, and
    // the residents' world only (no player characters, no accounts).
    std::string checkpointText();
    // What the simulator carries from one fixture snapshot's world to the next: what its listeners have heard, the talk
    // memory (cooldowns, once), places' recent scenes, who spoke last and the director's pacing (World::ambientPacing).
    json::Value talkCarry() const;
    void talkResume(const json::Value& carried);
    // A resident reacting now (doc 62, phase 4: react.fight, react.customer...), to `to` or to no one; false if they're
    // busy or the library has nothing. The game cues these itself (RatwGameTalk.cpp, reactions); tests and the Dungeon
    // Master may too.
    bool react(const std::string& npc, const std::string& to, const std::string& concept);
    // Every change in how one feels about another made by talk, the model, the Dungeon Master or an analysis of a
    // conversation (doc 62, decision 9) goes through here: clamped and budgeted by its source, and kept in the pair's
    // ledger with its reason. (The world's own events, a trade, a theft, a promise broken, keep their path: they are
    // events already, with their kinds.) Sources: "model" (3 a change, 6 an hour a pair, in affinity and trust; warmer
    // by `lift`), "talk" (1 a change, 3 an hour), "analysis" (5 a change, 10 a day), "dm" (any). Returns what was made.
    BondChange regard(const std::string& holder, const std::string& other, BondChange change, const std::string& source,
                      const std::string& reason, double lift = 1);
    struct RegardEntry
    {
        double day = 0;
        std::string source, reason;
        BondChange change;
    };
    // The pair's last changes (twelve), newest last; null if none.
    const std::deque<RegardEntry>* regardLedger(const std::string& holder, const std::string& other) const;
    // An analysis of conversations (doc 62, decision 9: open, the user's call): given a conversation with a player as
    // it closes, what it proposes about how the two feel, with reasons. Empty: none, and nothing changes.
    struct RegardProposal
    {
        std::string holder, other;
        BondChange change;
        std::string reason;
    };
    std::function<std::vector<RegardProposal>(const ActiveMemory& conversation)> conversationAnalyst;
    // A Dungeon Master's decision on an uploaded portrait: "approve" or "reject" (doc 29, phase 9).
    Result reviewArtwork(const std::string& id, const std::string& decision, const std::string& reason);
    const std::map<std::string, art::Meta>& artworks() const { return artworkMeta_; }
    std::size_t scenesHeardBy(const std::string& id) const
    {
        const auto found = scenesHeard_.find(id);
        return found == scenesHeard_.end() ? 0 : found->second.order.size();
    }
    std::size_t clients() const { return clients_.size(); }
    std::uint64_t revision() const { return revision_; }
    // The staged economy's live acts (doc 79, 12; Phase 9; RatwGameEconomy.cpp), as dm.actions kinds: economy.sync,
    // times.nudge, harvest.override, event.add, event.cancel, ship.storm, prices.reset, band.override and character.grant.
    // Each clamps its payload (never refused for a number out of range), applies its hook, journals what it changed
    // (record) before anyone is told, and works out the Prosperity report again. Public for the tests; applyDmActions
    // calls it. `actionId`, the dm.actions row's: the record carries it (dmActs), so a row a crash left queued after its
    // record committed is answered from the record, never applied twice.
    Result applyEconomyCommand(const std::string& kind, const std::string& target, const json::Value& payload,
                               const std::string& actionId = {});
    // Every other dm.actions act, as applyDmActions applies a row {id, kind, target_id, requested_by, payload}: public
    // for the tests, which have no dm.actions table.
    Result applyDmAct(std::vector<PgValue> row);
    // Doc 85, Phase 7: a story's batch (story.effects), each item applied as its own order and answered; those done before a
    // crash answered from the batch's receipt (RatwGameStorylines.cpp). `seq`: the last journal record it wrote, or 0.
    Result applyStoryEffects(const std::vector<PgValue>& row, std::uint64_t& seq);
    // The story runner's "needs you" alerts (Docs/Design/85-story-triggers-and-campaign-control.md, 5.6; Phase 3), as
    // dm.story_alerts_for_game answers them (migration 0072: what the game may know of the stories, and nothing else):
    // {running, beatAge, runnerSeconds, alerts: [{key, text}]}. Each alert new since the last reading is told to every
    // Dungeon Master in the world in the Dev Console (a devNotice), once; the runner down while stories should run is one
    // of them. While the runner is down its last alerts still stand, and an alert that goes for fewer than five readings
    // (about a minute) and comes back is not told again. Returns how many were new. Public for the tests; watchStoryAlerts reads the database every 15 s.
    int readStoryAlerts(const json::Value& reply);
    // The alerts still standing (key, words), as last read: a Dungeon Master who comes in is told these.
    const std::map<std::string, std::string>& storyAlerts() const { return storyAlerts_; }
    // The community world's guards on the host's tools (Docs/Design/78-hosts-run-their-own-worlds.md, 8; Phase M1),
    // enforced here, at the point of use, whatever the tool asked: with cheats off (neither --dev-tools nor
    // --host-cheats), character.gift and account.unlock are refused, character.dm too without --dev-tools, and the
    // host's own wolves (the wolves of host.json's account) get none of the rewards (character.resurrect, deed.award,
    // milestone.credit, estate.set on a place they hold, storyline.give, mentor.restore, a grant: character.grant and
    // the Storykeeper's player_grant; and, since doc 78's R1 review, a heal (character.injury remove) or a move of
    // their wolf, estate.set naming one landlord or on a vacant place a Chapter they lead could take, the host's own
    // storyteller application approved, a House or treaty approved for a Chapter of theirs, and book.storyline tying
    // a book of theirs). The host guarded is host.json's, or while it names none (a broken token, a delisting, a ban:
    // the agent writes null) the last one it named, kept in the checkpoint (lastHost). Why the act is refused, or ""
    // (always "" off community worlds: the user's own worlds keep their Dungeon Masters as they were).
    std::string dmActRefused(const std::string& kind, const std::string& target, const std::string& payload) const;
    // Cheats on (listed so): --dev-tools (every player's socket cheats) or --host-cheats (the host's tools only).
    bool cheatsOn() const { return options_.devTools || options_.hostCheats; }
    // The Dev Console (Entity::dungeonMaster) counts: never on a community world without --dev-tools, whatever was
    // saved (the flag is cleared as the wolf comes in, and at the restore).
    bool devConsoleAllowed() const { return !communityWorld() || options_.devTools; }
    // A wolf of the host's account (host.json, or the last host it named while it names none: guardedHost), on a
    // community world.
    bool hostsOwnWolf(const std::string& characterId) const;
    const std::string& guardedHost() const { return hostSub_.empty() ? lastHostSub_ : hostSub_; }
    bool hostsOwnChapter(const std::string& chapterId) const;   // A Chapter with one of the host's own wolves in it.
    // Who acts, in a player's words: "The host" on a community world, else "A Dungeon Master" (capital first).
    std::string actorWords(bool capital = true) const;
    // A player told that the host's tools acted on their wolf (doc 78, 8: "The host moved you"): at once if it is in
    // the world; else, on a community world, kept with the wolf (Entity::hostNotes) and told when it next comes in.
    void tellActedOn(const std::string& characterId, const std::string& words);
    // The DM's acts the journal holds, by dm.actions id ({ok, text, target}; the last DmActsKept), and the rows whose
    // status waits for their record to commit (tests).
    const json::Value& dmActs() const { return dmActs_; }
    std::size_t dmStatusesWaiting() const { return dmStatusWaiting_.size(); }
    // A snapshot under way finished (tests: a held-open snapshot window closed before the save is looked at).
    void waitForSnapshot() { reapSnapshot(true); }
    static bool economyCommand(const std::string& kind);
    // What economy.sync reads (tests; else the live tables, or the world export read again).
    std::function<bool(EconomySpec&, std::string&)> economyReader;
    const Options& options() const { return options_; }

    // A snapshot of the world every SnapshotSeconds (and SaveSoonSeconds after a change worth keeping); its memory
    // consolidated every AutosaveSeconds.
    static constexpr double AutosaveSeconds = 15, SnapshotSeconds = 30, SaveSoonSeconds = 3;
    // Doc 85, Phase 7: a story's outcome (a scene beat settled, a resident arrived for a story) asks for a save this soon,
    // written in the background, never on the game thread; while a world story is live, the world's events go to the log
    // this often between saves (in their own small write), so the story runner sees them in a second or two; the DM's
    // orders are looked for this often once notified (a story's orders, answered within a quarter of a second).
    static constexpr double StoryOutcomeSeconds = 0.5, StoryEventsSeconds = 1, DmPollSeconds = 0.25;
    // A story's batch of effects (story.effects): at most this many orders in one.
    static constexpr std::size_t StoryEffectsMax = 64;
    static constexpr unsigned SnapshotPhases = 4;

  private:
    Options options_;
    World world_;
    MemoryStore memories_;
    SocialLedger social_;
    std::unique_ptr<Store> store_, customStore_;
    mind::Client mind_;
    accounts::Accounts accounts_;
    accounts::RateLimit authRate_;
    // Ticket mode (doc 77): the checker and its keys' file as last read; when the keys were last asked for again;
    // first arrivals, for their limits (in this world, and by account).
    tickets::Checker tickets_;
    double keysReadAt_ = -1, keysAskedAt_ = -1e9, keysCheckedAt_ = -1e9;
    std::string keysStamp_;
    // Central's banned accounts (bans.json as last read), and when the two files were last written or checked.
    std::set<std::string> centralBans_;
    std::string bansStamp_;
    std::string hostSub_, hostStamp_;                // The host's account here (host.json as last read).
    std::string lastHostSub_;                        // The last host host.json named (the checkpoint's lastHost): guarded only.
    double onlineWrittenAt_ = -1e9, bansCheckedAt_ = -1e9;
    bool onlineFailing_ = false;
    std::string unlocksWritten_;                     // unlocks.json's list as last written ("" before the first).
    bool unlocksFailing_ = false;
    std::string starsWritten_;                       // stars.json's list as last written.
    bool starsFailing_ = false;
    std::filesystem::path agentFile(const std::string& name) const;
    bool writeAgentFile(const std::string& name, const json::Value& doc, std::string& problem);
    void sendOutBanned();
    void sendOut(Connection* c, const std::string& message, const std::string& code);
    std::deque<double> arrivals_;
    std::map<std::string, std::deque<double>> accountArrivals_;
    double ticketNow() const;
    bool startTickets(std::string& problem);
    void ticketHello(Connection* c, const json::Value& j);
    void ticketLobby(Connection* c, bool ok, const std::string& message, const std::string& code = {});
    bool arrive(Connection* c, const json::Value& j);
    void forgetTicket(Connection* c);
    // The rest of a new wolf's making, once its choices are checked: shared by character_create (password mode) and
    // character_arrive (ticket mode). False, with the lobby told, if it couldn't be made; nothing is left behind then.
    struct NewWolf
    {
        std::string id, name, tier, family, start, tie, origin, commandId, print;
        double age = 0;
        Appearance appearance;
        practice::Build build;
        bool warden = false;
        bool skipTutorial = false;
    };
    bool makeWolf(Connection* c, const NewWolf& w);
    // The choices character_create and character_arrive share: the tier against the account's standing (doc 49; in
    // ticket mode Gifted is open to a wolf with a family, which can't arrive Normal, and Quickened is gated), the
    // start town and the tie (doc 52), the build (doc 49). False, with the lobby told, for a choice refused.
    bool arrivalChoices(Connection* c, const json::Value& j, const std::string& tier, std::string& start, std::string& tie,
                        practice::Build& build);
    // Passwords are worked on off this thread (doc 31): a sign-in or registration finishes in a later tick.
    accounts::Hasher hasher_;
    struct PendingSignIn
    {
        Connection* c;
        bool registering;
        std::string user;
    };
    std::map<std::uint64_t, PendingSignIn> signIns_;
    std::uint64_t nextSignIn_ = 0;
    void finishSignIns();
    std::set<std::string> fighting_;
    // Each client's last cell rows, heights and visibility, reused while what it sees and remembers is unchanged
    // (doc 31, Phase 4): building and keying them for a 256x256 city cell every snapshot was most of a view's cost.
    struct CellRows
    {
        std::string cell;
        const void* tiles = nullptr;
        std::vector<bool> visible, remembered;
        json::Value rows, visibility, heights;
        std::shared_ptr<const Fringe> fringe;       // And the ground round the cell (doc 70), as rows the same way.
        json::Value fringeRows, fringeVisibility, fringeHeights;
    };
    std::map<const Connection*, CellRows> cellRows_;
    // The worker pool, and whether the views due this tick are being built on it (they then only read the world).
    std::unique_ptr<Pool> pool_;
    std::uint64_t frameTick_ = 0;
    bool speedMax_ = false;                         // (setSpeedMax.)
    double speed_ = 1, frameDebt_ = 0;              // (setSpeed: a frame to the clients each 1/speed of a tick.)
    bool batching_ = false;
    void finishSnapshot(Connection* c, json::Value root, double revision);
    void updateMovementModes();
    // Fights (RatwGameBattle.cpp): the arena as a fighter or watcher sees it, the red squares an onlooker sees, and
    // the "battle" commands (false: not one of them).
    json::Value battleView(const Battle& b, const std::string& viewer) const;
    json::Value fightsInView(const Entity& self) const;
    bool battleCommand(Connection* c, const json::Value& j, Result& result);
    // The Dev Console's commands, for a player marked Dungeon Master (RatwGameDev.cpp): answered with a "devResult".
    void devCommand(Connection* c, const json::Value& j);
    // The host's commands (RatwGameDev.cpp; doc 77, 3.2), offered through the same console to a community world's host.
    void hostCommand(Connection* c, const json::Value& j);
    std::string hostTarget(const std::string& rest, std::string& wolf, std::string& why) const;
    std::map<std::string, double> lingering_;      // Players gone mid-fight, their bodies kept until then (doc 33).
    void releaseLingering();
    // Parties (RatwGameParty.cpp; doc 32, Part 2): the "party" commands (false: not one of them), an invitation, the
    // party's out-of-character chat, the rules each tick (places kept, fights called into), and what a player sees of
    // their party and who is a party mate or hostile to them.
    party::Parties parties_;
    struct Pull
    {
        std::string battle;
        int side = 0;
        double at = 0;                  // World seconds.
        std::string mate;               // Whose fight it is.
    };
    std::map<std::string, Pull> pulls_;                                  // Who is being called into a fight.
    std::map<std::string, std::set<std::string>> stayedOut_;             // Who won't be called into which fights.
    std::map<std::string, std::map<std::string, double>> foes_;          // A player's recent foes, until when.
    double partyAccumulator_ = 0;
    // Each wolf's party as last written to the world's log (doc 85, Phase 6: "party joined" and "party left", which the
    // stories' runner reads to keep each wolf's party): compared with the parties after each change.
    std::map<std::string, std::string> partyLogged_;
    std::map<std::string, std::string> partyLeaders_;   // Party -> its leader, as last logged (party formed, party ended).
    void partyEvents(bool quiet = false);
    struct Relations
    {
        std::set<std::string> mates, chapterMates;
        std::string colour;                                              // Their Chapter's.
        std::map<std::string, std::string> hostile;                      // Who, and why.
    };
    bool partyCommand(Connection* c, const json::Value& j, Result& result);
    Result partyInvite(const std::string& from, const std::string& to);
    void partyChat(Connection* c, const Entity& speaker, const std::string& text, const std::string& channel = "partyooc");
    void partyTick(double dt);
    Relations relationsFor(const std::string& viewer) const;
    json::Value partyView(const std::string& id) const;
    void tellParty(const std::string& partyId, const std::string& words, const std::string& except = {});
    void tellParty(const std::vector<std::string>& members, const std::string& words, const std::string& except = {});
    std::string nameOf(const std::string& id) const;
    // Names and introductions (RatwGameNames.cpp; doc 32, 1.5): who knows whom by what name, players' aliases, what a
    // viewer calls a wolf (its name, or how it looks), introductions noticed in what was heard, residents giving their
    // names, and the game's own messages veiled for a viewer.
    names::Acquaintances known_;
    std::map<std::string, std::vector<std::string>> aliases_;
    std::map<std::string, std::vector<std::string>> introducedTo_;      // By whom, as one line is heard: for the receipt.
    std::set<std::string> owedName_;                                     // "npc|player": a friendly resident told a name.
    static constexpr double FamiliarEnough = 50;                         // Familiarity at which a resident offers a name.
    std::vector<std::string> namesOf(const std::string& id) const;
    bool knowsName(const std::string& viewer, const std::string& id) const;
    std::string strangerLabel(const std::string& id) const;
    std::string lookOf(const std::string& id, const std::map<std::string, int>* trades) const;
    void refreshLabels(double dt);
    std::map<std::string, std::string> veilMap(const std::string& viewer) const;
    // What this wolf calls each stranger round it (its cell, and any fight it is in or watches): how they look, and
    // where two look alike a number, in a fixed order ("a dun wolf (2)"). The In Sight list, the fight's log and
    // the red squares all use it, so the same wolf is called the same everywhere.
    std::map<std::string, std::string> strangerNames(const std::string& viewer) const;
    std::map<std::string, std::string> labels_;                          // How each wolf looks to a stranger.
    std::map<std::string, std::map<std::string, std::string>> strangers_; // Each player's strangerNames, a second old.
    std::map<std::string, std::string> nameStrangers(const std::string& viewer) const;
    double labelsAccumulator_ = 1;
    std::string labelFor(const std::string& viewer, const std::string& id) const;
    // A good's name as this wolf sees it (doc 35, Part 4): with a masterwork's maker's mark, named if it knows them, else
    // known only by the scent on it.
    std::string itemLabel(const std::string& viewer, const std::string& item) const;
    std::string veilFor(const std::string& viewer, const std::string& text) const;
    bool willName(const std::string& npcId, const std::string& playerId) const;
    // Doc 84 Phase 13, stage 4's review: whether a resident gives its name in the window now (willing, awake, and told the
    // player's name first): the one rule for the wheel's Introduce, the name choices, typed words and the name node.
    bool givesName(const std::string& npcId, const std::string& playerId) const;
    bool learnName(const std::string& knower, const std::string& known, const std::string& name, const std::string& how);
    void noticeIntroduction(const std::string& author, const std::string& listener, const std::string& heard);
    void sendIntroductionReceipt(const std::string& author);
    void npcSpokeTo(const std::string& npcId, const std::string& playerId);
    bool namesCommand(Connection* c, const json::Value& j, Result& result);
    void seedAcquaintances();
    json::Value namesView(const std::string& id) const;
    // Residents travelling with a party (RatwGameCompanions.cpp; doc 32, 2.3): who may come and why, orders, following,
    // wages, leaving, fighting beside the party, growing closer, and a few words of their own.
    double companionAccumulator_ = 0, companionHours_ = 0;
    std::set<std::string> seenIncidents_, warnedWatch_;
    std::map<std::string, std::set<std::string>> sharedDanger_;       // Resident → party players they fought beside.
    struct Moments
    {
        std::string cell;
        bool trouble = false;
        std::set<std::string> hurt;
    };
    std::map<std::string, Moments> companionMoments_;
    std::map<std::string, double> remarkAt_, lastPartySpeech_;        // By party: next remark allowed; last words said.
    static constexpr double RemarkSeconds = 180, QuietSeconds = 600;
    std::string whyNotJoin(const std::string& npcId) const;
    std::int64_t wageFor(const std::string& npcId) const;
    // A companion's few words (doc 84 §13.1.6, Phase 12): a line of the library's `concept` (companion.arrive,
    // .danger, .wait...: Data/Talk/rules/companion.talk), in their dialect, with `facts` (topic.where...); `words` where
    // nothing fits. Said in the window when its player has one open with them, else to the party as a bark.
    void companionSays(const std::string& npcId, const std::string& concept, const std::string& words, const talk::Facts& facts = {});
    Result askAlong(const std::string& playerId, const std::string& npcId, bool hire);
    Result orderCompanion(const std::string& playerId, const std::string& npcId, const std::string& order);
    void releaseCompanions();
    void companionLeaves(const std::string& npcId, const std::string& concept, const std::string& words, const std::string& why);
    void companionTick(double dt);
    void companionRemarks(double t);
    std::string companionContext(const std::string& npcId) const;
    void adoptOldCompanions(const std::map<std::string, std::string>& owners);
    // The individual social game (RatwGameSocial.cpp; doc 32, Part 1): scenes as players see them, Gold Stars and
    // Stories, titles, regard in words, and a name about town. (Private notes are in Known wolves now: doc 50.)
    std::size_t socialSeen_ = 0;
    bool socialViewsDirty_ = true;
    double socialViewsAccumulator_ = 0;
    std::map<std::string, json::Value> socialViews_;                 // By player: worked out on the game thread.
    std::string regardWords(const std::string& holder, const std::string& other) const;
    std::vector<std::string> reputationLines(const std::string& playerId) const;
    void afterSocial();
    void tendFightScenes();                       // Each fight a scene: its players in it; settled when it ends.
    void refreshSocialViews(double dt);
    bool socialCommand(Connection* c, const json::Value& j, Result& result);
    // Known wolves and scene recaps (doc 50, Phase 4; RatwGameKnown.cpp): each character's list of the wolves it has
    // met, by their id, and its recaps; what each player perceived lately (for recaps; in memory only, bounded); the
    // scenes whose ending has been seen, and members seen stepping out; when each pair last met (a throttle); and each
    // character's model recaps today.
    std::map<std::string, std::map<std::string, people::KnownWolf>> knownWolves_;
    std::map<std::string, std::vector<people::Recap>> recaps_;
    struct PerceivedLine
    {
        double at = 0;
        std::string cell, who, text;
    };
    struct Perceived
    {
        std::deque<PerceivedLine> lines;
        std::size_t characters = 0;
    };
    std::map<std::string, Perceived> perceived_;
    std::set<std::string> scenesDone_, scenesLeft_;
    std::map<std::string, double> metAt_;
    std::map<std::string, std::pair<std::int64_t, int>> modelRecaps_;
    // A scene's end card (doc 51, §8): what each wolf noticed for itself when its last scene ended (a first scene
    // with someone, how someone regards it now), by its id and that scene's; the regard it last saw, to tell a change;
    // and the moments in words for a viewer.
    std::map<std::string, std::pair<std::string, std::vector<std::string>>> endedNotes_;
    std::map<std::string, std::string> regardSeen_;
    // The shop each player chose from a wheel (the shop window's Trade): its keeper's list is the one the snapshot sends
    // while that keeper is within reach, before a nearer one's. Player id -> keeper id.
    std::map<std::string, std::string> shopWith_;
    // The dialogue window (doc 83; RatwGameDialogue.cpp).
    std::map<std::string, DialogueSession> dialogues_;
    int dialogueNext_ = 1;
    double dialogueLookIn_ = 0;
    std::map<std::string, double> dialogueOpened_;  // When each player last opened one (dialogueOpen: a quiet reopening).
    // Players speak with residents only in the window (doc 84 §13, Phase 12; RatwGameWindowOnly.cpp). What a resident
    // within earshot overhears of open chat is kept, never answered (overheard); one named or chosen glances over
    // (emote) and the player is told, once in ten minutes for each, how to talk with them (talkHint: "Talk to Myrtle
    // (T)"). A shopkeeper looks up as a customer comes in (cameIn_: here.came_in for 120 s, so the window's greeting
    // fits); a newcomer is welcomed at an inn in the keeper's window (welcomeDue_: newcomer -> innkeeper,
    // here.newcomer). By "npc|player": the last emote and the last hint.
    std::string askedAfter(const std::string& heard, const std::string& npcName) const;
    void overheard(const std::string& npcId, const std::string& playerId, const std::string& heard, const SensoryResult& sense,
                   bool addressed);
    void emote(const std::string& npcId, const std::string& toward, const std::string& words);
    void talkHint(const std::string& playerId, const std::string& npcId);
    std::map<std::string, double> emotedAt_, hintedAt_;
    // What one chat line was about, read once for every resident in earshot (stage 4's review): the line, and by the
    // hearer's name (the router strips a name it is addressed by) what it asked after.
    std::string overheardLine_;
    std::map<std::string, std::string> overheardAsked_;
    std::map<std::string, std::pair<std::string, double>> cameIn_;
    std::map<std::string, std::pair<std::string, double>> welcomeDue_;
    // A welcome due is kept until the newcomer next opens that keeper's window, for six game days (a real day) at most
    // (doc 84 Phase 13: P12's half an hour missed most of them).
    static constexpr double CameInSeconds = 120, HintSeconds = 600, EmoteSeconds = 30, WelcomeSeconds = 6 * 14400;
    // A newcomer opened their innkeeper's window with a welcome due: the wolves here pointed out (aloud, each listener
    // hearing them as it knows them), the introduce prompts, and the words for the window (the newcomer's own labels).
    std::string welcomeInWindow(const std::string& newcomer, const std::string& innkeeper);
    std::vector<std::string> welcomeOthers(const std::vector<std::string>& newcomers, const std::string& innkeeper);
    // The companion tree's "What do you think?" (doc 84 §13.1.6): the companion's view on one of the realm's issues it
    // holds a stance on, from the library's opinion lines (its mantle's first); "" when it has none to give.
    std::string companionOpinion(const std::string& npcId, const std::string& playerId);
    void dialogueCommand(Connection* c, const std::string& type, const json::Value& j);
    // The window's talk and typed words (doc 84 §13.4-13.6, Phase 13; RatwGameWindowTalk.cpp).
    // What the window knows of the player and the resident beyond the role facts (player.*, here.opinions..., the
    // meeting: returning or famous), the new lists' items, a node as this wearer sees it (a mantle's grafts), the
    // resident's line at a node (the wearer's own first, an `answers` node's answer, an `ask`, the tree's floor, never the
    // same line twice running to the same player), the game's own asks (game.match...), and typed words answered: by the
    // NPC Mind when it is connected, else (and when a call fails) by the window's own understanding.
    understand::Understanding understanding_;
    std::map<std::string, std::deque<PlayerClaim>> playerClaims_;
    void playerClaimsSave(json::Value& root) const;
    void playerClaimsLoad(const json::Value& saved);
    void windowFacts(const std::string& playerId, const DialogueSession& d, talk::Facts& facts);
    std::vector<talk::Facts> windowItems(const std::string& playerId, const std::string& npcId, const std::string& list);
    bool windowNode(const std::string& playerId, const DialogueSession& d, const std::string& nodeId, talk::TreeNode& out);
    std::string windowLine(const std::string& playerId, DialogueSession& d, const talk::TreeNode& node, talk::Query& q,
                           std::uint64_t seed, talk::LineInfo& from);
    std::string windowAsk(const std::string& playerId, DialogueSession& d, const std::string& ask, const talk::Query& q);
    std::string windowAnswer(const std::string& playerId, DialogueSession& d, const std::string& move, const talk::Query& q);
    // Typed words without the Mind (§13.5): a choice on show taken, a node, a move answered, or "didn't follow".
    void dialogueUnderstand(Connection* c, DialogueSession& d, const std::string& text, const std::string& note);
    // A choice taken (its number as shown), with the player's words; `spoken`: free words already said aloud that were it.
    void dialogueChoose(Connection* c, DialogueSession& d, int n, std::string words, bool spoken);
    // A call to the Mind for window free talk that failed or timed out: the window's own understanding answers instead.
    void windowFallback(const std::string& npcId, const std::string& playerId, const std::string& text);
    std::string windowPointer(const std::string& npcId, const std::string& playerId, const std::string& heard);
    std::string windowFame(const std::string& npcId, const std::string& playerId);
    understand::Lexicon dialogueLexicon(const std::string& npcId);
    // A template in the resident's own speech (#way_close#, #refuse_gone#: the English the C++ writes, in dialect).
    std::string inVoice(const std::string& npcId, const std::string& playerId, const std::string& text, const talk::Facts& facts = {});
    std::string refusalInVoice(const std::string& npcId, const std::string& playerId, const std::string& why);
    // The talk ledger with players (§13.4.7): what was asked or said in a window, kept between the two.
    void windowNote(const std::string& playerId, const DialogueSession& d);
    std::map<std::string, std::string> windowLast_;   // "npc|player|concept": the last line said there (line rotation)
    // Why a conversation must end now ("" if it goes on): walked away, out of sight, asleep, a fight, downed (doc 83,
    // decision 9). Checked once a second, and on every choice and line the player sends.
    std::string dialogueEnding(const std::string& playerId, const DialogueSession& d) const;
    // A merchant's contract offered in the offer window ({"type": "missionOffer"}), from an older client's "offer kNNN"
    // (a newer one opens the giver's dialogue at the job: doc 83, Phase 2); false (and why) if it can't be asked here.
    bool offerContract(Connection* c, const std::string& giverId, const std::string& contractId);
    // A giver's work in the dialogue window (doc 83, Phase 2). The one place a job is put in words for a player: where,
    // what and how (jobDirections); and its facts for a tree (topic.job_*: title, reward, state, allowed and why, due,
    // risk, progress, the hand-over's words, ready and why), as the viewer stands with this resident now.
    std::string jobDirections(const std::string& viewer, const Contract& k) const;
    std::string jobDirections(const std::string& viewer, const faction::Mission& m) const;
    talk::Facts jobFacts(const std::string& playerId, const std::string& npcId, const std::string& jobId);
    // Missions taken, handed in and given back (the board's take, the wheel's deliver, and the dialogue's: one rule).
    Result takeMission(const std::string& playerId, const std::string& missionId);
    Result deliverMission(const std::string& playerId, const std::string& missionId, std::int64_t& paid);
    Result giveBackMission(const std::string& playerId, const std::string& missionId);
    // Whether a contract is this market's to hear about (given back, asked after): posted for it, or its road's start.
    bool contractOfMarket(const Contract& k, const std::string& npcId) const;
    void dialogueOpen(Connection* c, const std::string& npcId, const std::string& entry);
    bool dialogueGo(Connection* c, DialogueSession& d, const std::string& node, const std::string& note = {});
    void dialogueSend(Connection* c, const DialogueSession& d, const std::string& note = {});
    void dialogueClose(const std::string& playerId, const std::string& why, bool sayBye);
    void dialogueSpeak(const std::string& speaker, const std::string& to, const std::string& words);
    talk::Query dialogueQuery(const std::string& playerId, const DialogueSession& d);
    std::vector<talk::Facts> dialogueItems(const std::string& playerId, const std::string& npcId, const std::string& list);
    void dialogueTick(double dt);
    // A reply to free talk, to show in the window of the player who said it (from speakReply).
    void dialogueHeard(const std::string& npcId, const std::string& playerId, const std::string& text);
    std::string dialogueBrief(const std::string& npcId, const std::string& playerId) const;   // (For the Mind.)
    // The face's mood with a line (doc 83, Phase 5): one of the face slot's moods, or none (Client/src/game/face.ts).
    std::string dialogueMood(const std::string& npcId, const talk::Query& q, const std::string& tagged) const;
    std::vector<talk::Facts> dialoguePlaces(const std::string& npcId, bool voiced = true);
    // The upstairs an innkeeper lets beds in ("<inn>, upstairs" over the inn they keep), "" for none.
    std::string upstairsOf(const std::string& keeper) const;
    // Which way a place is from where a resident stands, in words ("The Frozen Lantern is a short walk to the
    // north-east."), and how far in tiles (-1: they couldn't say). One rule for the router's "where" and a tree's ways.
    // `dir`, when given, gets the compass point alone ("north-east"), for the way in the resident's speech.
    std::string wayWords(const std::string& fromNpc, const std::string& cellId, double& far, std::string* dir = nullptr) const;
    json::Value sceneMoments(const std::string& viewer, const SocialSession& scene) const;
    void meet(const std::string& owner, const std::string& other, const std::string& how);
    void perceivedLine(const std::string& listener, const std::string& who, const std::string& text);
    void tendScenes();
    void seedScenes();
    void endScene(const std::string& member, const SocialSession& s, double end);
    void keepRecap(const std::string& member, people::Recap recap);
    std::string knownName(const std::string& owner, const std::string& other) const;
    json::Value knownView(const std::string& owner, const std::string& other, const people::KnownWolf& k, bool allRecaps) const;
    void sendKnown(Connection* c, const std::string& only = {});
    bool knownCommand(Connection* c, const json::Value& j, Result& result);
    void readProfile(const std::string& owner, const std::string& other);
    void knownSave(json::Value& root) const;
    void knownLoad(const json::Value& saved);
    // Earned Gift tiers (doc 49, Phase 5), by account: what is kept (when each tier opened, how, the DM's hold), what
    // was last measured, and the tiers' view (open or what they still need) for the lobby and the sheet.
    std::map<std::string, standing::Record> standing_;
    std::map<std::string, standing::Measures> measures_;
    std::map<std::string, json::Value> tiersViews_;
    standing::Measures measuresOf(const std::string& account) const;
    void checkUnlocks(const std::string& account);
    json::Value tiersView(const std::string& account) const;
    int upheldReports(const std::string& account) const;     // Doc 50's reports, when they exist: none until then.
    json::Value standingSave() const;
    void standingLoad(const json::Value& saved);
    // People (doc 50, RatwGamePeople.cpp): each account as a person (handle, experience, played time, settings) by
    // account ("dev:<id>" for a development identity), and each character's roleplay profile.
    std::map<std::string, people::AccountRecord> people_;
    std::map<std::string, people::Profile> profiles_;
    double peopleAccumulator_ = 0;
    std::string accountKey(const std::string& characterId) const;
    std::string accountKey(const Connection* c) const;
    people::AccountRecord& personOf(const std::string& account);
    bool profileCommand(Connection* c, const json::Value& j, Result& result);
    Result setHandle(const std::string& account, const std::string& username, const std::string& handle);
    void sendProfile(Connection* c);
    json::Value accountView(const std::string& account) const;
    people::Viewer viewerFacts(const std::string& viewer, const std::string& target) const;
    json::Value cardFor(const std::string& viewer, const std::string& target) const;
    std::string pronounsOf(const std::string& id) const;
    void tendPeople(double dt);
    json::Value peopleSave() const;
    void peopleLoad(const json::Value& saved);
    // Mute, block and report (doc 50, Phase 2; RatwGameSafety.cpp). Marks by the holder's account: a mute aims at a
    // character, a block at an account (found from the character pointed at, whose label is kept for the list).
    struct SafetyMark
    {
        std::string kind, target, character, label;
        double at = 0;
    };
    std::map<std::string, std::vector<SafetyMark>> safety_;
    // The lines each connected player received lately (the last 60, within 30 minutes): a report's evidence. Never saved.
    struct HeardLine
    {
        std::uint64_t seq = 0;
        double at = 0;
        std::string author, channel, text;
    };
    std::map<std::string, std::vector<HeardLine>> heard_;
    std::unique_ptr<reports::Store> reports_;
    std::map<std::string, reports::Report> reportCache_;   // Every report kept, by id (read from the store at start).
    double reportsPurgedAt_ = 0;
    bool hides(const std::string& listener, const std::string& author) const;   // Muted, or blocked, by the listener.
    void heardLine(const std::string& listener, std::uint64_t seq, const std::string& author, const std::string& channel,
                   const std::string& text);
    bool safetyCommand(Connection* c, const json::Value& j, Result& result);
    void sendSafety(Connection* c);
    bool silenced(const std::string& characterId, std::string* until = nullptr) const;
    bool blockedAccounts(const std::string& one, const std::string& two) const;
    // Friends and private messages (doc 50, Phase 3; RatwGameFriends.cpp). Each account's side of each friendship, by
    // the friend's account (when it began, whether this side shares its character); requests waiting; an offline
    // friend's private messages, by the recipient's account; and each account's connection while it has a wolf here.
    std::map<std::string, std::map<std::string, people::FriendLink>> friends_;
    std::vector<people::FriendRequest> friendRequests_;
    std::map<std::string, std::vector<people::PrivateMessage>> inbox_;
    std::map<std::string, Connection*> online_;
    double friendsTendedAt_ = 0;
    Connection* onlineClient(const std::string& account) const;
    std::string handleOf(const std::string& account) const;
    std::string accountByHandle(const std::string& handle) const;
    std::string sharedHandle(const std::string& viewerAccount, const std::string& target) const;
    void befriend(const std::string& one, const std::string& two);
    void unfriend(const std::string& one, const std::string& two);
    bool friendsCommand(Connection* c, const json::Value& j, Result& result);
    void sendFriends(const std::string& account, const std::string& toast = {});
    void cameOrWent(Connection* c, bool here);
    Result privateMessage(Connection* c, const std::string& to, const std::string& text);
    void deliverInbox(Connection* c);
    void tendFriends();
    void friendsSave(json::Value& root) const;
    void friendsLoad(const json::Value& saved);
    // Circles (doc 50, Phase 5; RatwGameCircles.cpp): out-of-character groups of accounts, by id.
    std::map<std::string, people::Circle> circles_;
    stars::Book starBook_;                        // (Doc 51, Phase 1; saved with the people.)
    // The gathering howl (doc 51, Phase 6; RatwGameHowl.cpp): choruses still open (where, when they close, who howled,
    // who has heard), when each wolf last howled (world time; not saved), the game day each pair last grew closer for
    // a chorus, and each town's latest howl, remembered a while for its residents to tell of.
    struct Chorus
    {
        std::string id, cell;
        double wx = 0, wy = 0, wz = 0, started = 0, closes = 0;
        std::vector<std::string> howlers;
        bool indoors = false;
        std::set<std::string> heard;
        int x = -1, y = -1;                 // (Doc 86, J5: the tile of the howl that opened it, for "chorus closed".)
    };
    std::vector<Chorus> choruses_;
    std::map<std::string, double> howledAt_, chorusBondDay_;
    std::map<std::string, std::pair<double, std::string>> recentHowls_;
    Result howl(const std::string& id);
    bool howlFrom(Entity& e, bool resident);   // (Doc 86, J5: a wolf's howl or a resident's; true when it joined a chorus.)
    double howlCooldownLeft(const std::string& id) const;
    void sendHowl(Chorus& chorus);
    void residentsHear(const Chorus& chorus);
    void tendHowls();
    void tendWorkScenes();
    // Newcomers (doc 52; RatwGameNewcomers.cpp): active wolves counted in each start town once a minute (in memory
    // only), and accounts that have stopped being new marked so.
    newcomers::Counts townCounts_;
    double newcomersAccumulator_ = 0;
    void tendNewcomers(double dt);
    json::Value startsView() const;
    double mentorsCheckedAt_ = 0;
    int accountSocialLevel(const std::string& account) const;
    bool mentorCommand(Connection* c, const json::Value& j, Result& result);
    void mentorOff(const std::string& account, const std::string& why);
    void tellAccount(const std::string& account, const std::string& words);
    json::Value mentorView(const std::string& account) const;
    bool availableMentor(const std::string& account) const;
    // Ties (doc 52, 4; RatwGameNewcomers.cpp): every tie by its id; each character's open tie (seeking, offered or
    // active) as the newcomer, and the tie each mentor or resident holds; offers asked once a second, lapses once a
    // minute. (A mentor may still have its own newcomer's tie while it holds one for someone else.)
    std::map<std::string, newcomers::Tie> ties_;
    std::map<std::string, std::string> tieOfCharacter_, heldTieOf_;
    double tiesAccumulator_ = 0, tiesLapsedAt_ = 0;
    void startTie(const std::string& newcomer, const std::string& account, const std::string& starter, const std::string& town,
                  const std::string& arrivalCell);
    void tendTies(double dt);
    bool offerTie(newcomers::Tie& t);
    void tieToResident(newcomers::Tie& t);
    void makeTie(newcomers::Tie& t, const std::string& other, const std::string& otherAccount, bool resident);
    void tellTie(newcomers::Tie& t);
    void closeTie(newcomers::Tie& t, const std::string& state, bool rest);
    void tieKnown(const std::string& owner, const std::string& other, const std::string& line);
    void reindexTies();
    int tieScenes(const newcomers::Tie& t) const;
    std::string lookOfCharacter(const std::string& viewer, const std::string& id) const;
    json::Value tieView(const std::string& character) const;
    std::string tieBriefing(const std::string& npc, const std::string& player) const;
    bool tieCommand(Connection* c, const json::Value& j, Result& result);
    void tiesOnEnter(const std::string& character);
    void tiesSave(json::Value& root) const;
    void tiesLoad(const json::Value& saved);
    // Residents as matchmakers (doc 52, 5; RatwGameNewcomers.cpp): each town's active players (the minute's count), a
    // pointer waiting to be said by each matchmaker, and the limits (by game hour).
    struct PendingMatch
    {
        std::string player, other, who, where, reason;
    };
    std::map<std::string, std::vector<std::string>> townRoster_;
    std::map<std::string, PendingMatch> matchPending_;
    std::map<std::string, std::int64_t> matchedHour_;
    std::map<std::string, std::pair<std::int64_t, int>> matchmakerHour_, pointedHour_;
    bool isMatchmaker(const std::string& npc) const;
    std::string matchmake(const std::string& npc, const std::string& player, const std::string& heard);
    std::string sayMatch(const std::string& npc, const std::string& text, bool modelSaid);
    // A newcomer's first evenings at an inn (doc 52, 6): each character's evenings tried, the last, and done; checked
    // every five seconds. Vouches (doc 52, 7) by id, and how far through the crime incidents they have been followed.
    struct Evening
    {
        int tries = 0;
        double lastDay = -1;
        bool done = false;
    };
    std::map<std::string, Evening> evenings_;
    double eveningsAt_ = 0;
    std::map<std::string, newcomers::Vouch> vouches_;
    std::int64_t vouchCursor_ = 0;
    void tendEvenings();
    std::map<std::string, double> welcomedAt_;
    bool vouchCommand(Connection* c, const json::Value& j, Result& result);
    void tendVouches();
    void breakVouch(newcomers::Vouch& v);
    std::string vouchBriefing(const std::string& npc, const std::string& player);
    void vouchesSave(json::Value& root) const;
    void vouchesLoad(const json::Value& saved);
    // Letters (doc 55, RatwGameLetters.cpp): the document store; writing at an inn or a scriptorium (or a Chapter's own
    // place) to a wolf known by name, the courier's fee to the town's treasury and its hours; delivered to the reader's
    // post town, handed over there or waiting at its inns; read with the writer's scent; kept until burnt.
    documents::Store documents_;
    std::set<std::string> innCells_, scriptoriumCells_;
    double letterPlacesAt_ = -1;
    std::map<std::string, double> lastFullRest_;    // (A full rest sets one's post town.)
    double lettersAccumulator_ = 0, staleCheckedHour_ = -1;
    bool letterCommand(Connection* c, const json::Value& j, Result& result);
    void sendLetters(Connection* c);
    json::Value lettersSelf(const std::string& id) const;
    void tendLetters(double dt);
    void deliverLetter(documents::Document& d, bool atInn);
    void refreshLetterPlaces();
    bool writingPlace(const std::string& id) const;
    bool atInn(const std::string& id) const;
    std::string townFor(const std::string& cellId) const;
    // The community whose notice board serves a cell: its law town's, else its market's on the roads (doc 79, D7: a
    // community stays plain for law, but its board carries its wagons' notices and its contracts).
    std::string boardTownFor(const std::string& cellId) const;
    std::string townWords(const std::string& town) const;
    std::string postTownOf(const std::string& id) const;
    int courierCells(const std::string& fromTown, const std::string& toTown) const;
    std::string scentLine(const std::string& reader, const documents::Document& d) const;
    std::string knownByName(const std::string& writer, const std::string& typed, std::string& problem) const;
    documents::Document* sendLetter(Connection* c, const std::string& toId, std::string text, const std::string& sign, Result& result,
                                    const std::string& replyTo = {}, bool viaCourier = false, const json::Value& enclose = {});
    bool takeEnclosure(documents::Document& d, const std::string& reader, std::string& said);
    void returnEnclosure(documents::Document& d, const std::string& why);
    void orphanedEnclosures();
    // Giving (doc 55, 3; RatwGameGive.cpp): face to face, within 2 tiles, out of a fight; a player accepts within 30 s,
    // a resident takes it unless it dislikes the giver. Conserved (Society::shift, kind "a gift"); a gift warms the
    // receiver (the `gift` event) once a game day a pair. Players' goods carry who made and gave them (Entity::scents).
    struct GiveOffer
    {
        std::string from, item;
        int quantity = 0;
        std::int64_t coins = 0;
        double until = 0;
    };
    std::map<std::string, GiveOffer> giveOffers_;   // By the one offered.
    std::map<std::string, double> giftBondDay_;     // "giver|receiver" -> the game day a gift last warmed.
    bool giveCommand(Connection* c, const json::Value& j, Result& result);
    bool giveAnswer(Connection* c, bool accept, Result& result);
    void tendGives();
    int spareOf(const std::string& who, const std::string& item) const;   // Held and not worn (nor in the jaws).
    std::string giveRefusal(const std::string& giver, const std::string& target, const std::string& item, int quantity, std::int64_t coins) const;
    void gifted(const std::string& giver, const std::string& receiver, const std::string& item, int quantity, std::int64_t coins);
    std::string goodsWords(const std::string& item, int quantity, std::int64_t coins) const;
    // Scent records: moved with goods between players (a giver's own added unless masked), dropped when goods go to a
    // resident or a till; read newest first, within what is held.
    void moveScents(const std::string& from, const std::string& to, const std::string& item, int quantity, bool giverScent);
    void addScent(const std::string& who, const std::string& item, int quantity, const std::string& maker, const std::string& giver);
    std::string scentOfItem(const std::string& viewer, const std::string& owner, const std::string& item, int held = -1) const;
    // The maker's scent (doc 55, 4): a good bought from a shop whose business makes it carries its keeper's scent.
    void makersScent(const std::string& buyer, const std::string& seller, const std::string& item, int quantity);
    // Grooming (doc 55, 7; RatwGameFavours.cpp): asked of a wolf within 1.5 tiles, both still and out of a fight; a
    // player accepts within 30 s, a resident only from a player it likes; fifteen seconds, staying close; once a game
    // day for the groomer (and once for oneself); its line posted as the groomer's action. World::applyGrooming does
    // the rest.
    struct GroomOffer
    {
        std::string from, words;
        double until = 0;
    };
    struct Grooming
    {
        std::string groomer, groomed, words;
        double started = 0;
    };
    std::map<std::string, GroomOffer> groomOffers_;   // By the one asked.
    std::vector<Grooming> groomings_;
    bool groomCommand(Connection* c, const json::Value& j, Result& result);
    bool groomAnswer(Connection* c, bool accept, Result& result);
    void tendGrooming();
    std::string groomRefusal(const std::string& groomer, const std::string& target) const;
    void startGrooming(const std::string& groomer, const std::string& groomed, const std::string& words);
    // Lending gear (doc 55, 8; RatwGameFavours.cpp): an item for 1 to 7 game days to a player who accepts; worn and used,
    // never sold, given or put in a letter; returned within 2 tiles, or carried back by courier at the due day (1p from
    // the borrower); gone, it becomes a debt (Bonds::addOwed) and the lender trusts the borrower less.
    struct Loan
    {
        std::string id, lender, borrower, item;
        int quantity = 0;
        double due = 0;                             // Calendar day.
    };
    struct LendOffer
    {
        std::string from, item;
        int quantity = 0, days = 1;
        double until = 0;
    };
    std::vector<Loan> loans_;
    std::map<std::string, LendOffer> lendOffers_;  // By the one offered.
    std::uint64_t nextLoan_ = 1;
    double loansHour_ = -1;
    bool lendCommand(Connection* c, const json::Value& j, Result& result);
    bool lendAnswer(Connection* c, bool accept, Result& result);
    bool returnLoan(Connection* c, const json::Value& j, Result& result);
    void tendLoans();
    int lentTo(const std::string& borrower, const std::string& item) const;
    void loansSave(json::Value& root) const;
    void loansLoad(const json::Value& saved);
    // Residents' letters (doc 55, 5; RatwResidentLetters.cpp): thanks the day after a deed for a fond resident (one time
    // in three with a few pennies from its own purse), courier work offered first to a player it trusts; at most 3 a
    // game week to a player and one from any resident; templates (Data/Voice/letters.json), polished only when
    // Options::letterModelCallsPerHour allows; the resident's briefing remembers them.
    struct ThanksDue
    {
        std::string resident, player, deed;
        double day = 0;
    };
    struct ResidentLetterSent
    {
        std::string resident, player;
        double day = 0;
    };
    std::vector<ThanksDue> thanksDue_;
    // Who stood witness at a resident's occasion (doc 55, 6): host -> (player, kind, day), for its briefing.
    struct Witnessed
    {
        std::string player, kind;
        double day = 0;
    };
    std::map<std::string, std::vector<Witnessed>> witnessedBy_;
    void inviteToOccasions();
    std::vector<ResidentLetterSent> residentLettersSent_;
    double residentLettersHour_ = -1, letterCallsHour_ = -1;
    int letterCalls_ = 0;
    void watchEvent(const WorldEvent& e);
    void roadNotices(const WorldEvent& e);          // (The carters' notices on the boards: doc 79, 8.1; RatwBoards.cpp.)
    void pinCartersNotice(const std::string& id, const std::string& market, const std::string& text, const std::string& departure);
    void mendRoadNotices();                         // (At a start: the carters' notices as the Board and roads now are.)
    void portNotices(const WorldEvent& e);          // (The ships' timetable on the port's board: doc 79, 8.3; RatwBoards.cpp.)
    // Staged events and causes on the boards (doc 79, 8.4, 8.5; Phase 7; RatwBoards.cpp): an event's notice (posted ahead
    // or as it begins, taken down when it is over or cancelled), the slider's cause in every market, the DM's Times nudges
    // and harvest overrides; and their crier's lines, cried at the market's square in the daytime (a line a player in the
    // square's cell hears: tendCriers). Voices only: a cry not yet cried when the server stops is not cried after it.
    void stagedNotices(const WorldEvent& e);
    void pinStagedNotice(const std::string& id, const std::string& market, const std::string& what, const std::string& text,
                         const std::string& sign, double until = 0);   // (until: down by then too, where it is sooner.)
    void stagedCry(const std::string& market, const std::string& line);
    struct PendingCry
    {
        std::string market, line;
        double until = 0;                           // (Calendar days: a cry not cried by then is dropped.)
    };
    std::vector<PendingCry> pendingCries_;
    void tendStagedCries();
    void yieldStagedCry(const std::string& community);   // (A staged cry gives the crier up to a festival's or a legend's.)
    void tendResidentLetters();
    bool residentLetterRoom(const std::string& resident, const std::string& player) const;
    documents::Document* residentLetter(const std::string& resident, const std::string& player, const std::string& kind, const std::string& text,
                                        const std::string& facts, std::int64_t coins, const std::string& contract);
    std::string residentLetterText(const std::string& kind, const std::string& resident, const std::string& player,
                                   const std::map<std::string, std::string>& blanks) const;
    std::string residentLetterBriefing(const std::string& npc, const std::string& player) const;
    // A letter carried by a friend (doc 55, 8): a courier contract given to a player who knows the recipient, paid the
    // fee in place of the town; and pacts: terms one wolf writes naming another, sealed by both and up to 3 witnesses,
    // a copy each in their letter cases. Nothing enforces a pact.
    std::set<std::string> carried_;                 // Letters in a friend's keeping, by id.
    std::uint64_t nextPact_ = 1;
    bool pactCommand(Connection* c, const json::Value& j, Result& result);
    // Taverns (doc 54, 1; RatwTaverns.cpp): common rooms (the inns' cells) with their company counted every 5 s for the
    // world's rest; performing (sing, a tale, an instrument carried) while the performer keeps at it every 2 minutes, up
    // to 30, then 10 to rest; one performer a room. A full rest needs a bed the wolf has a right to (World::setBedRight).
    struct Performance
    {
        std::string cell, kind;
        double started = 0, lastSaid = 0;
    };
    std::map<std::string, Performance> performers_;
    std::map<std::string, double> performRestUntil_, lastActiveReal_;
    double tavernsAccumulator_ = 0;
    bool performCommand(Connection* c, const json::Value& j, Result& result);
    void tendTaverns(double dt);
    bool hasBedRight(const std::string& id, const std::string& cell) const;
    // Renting by individuals (doc 54, 4; RatwLodgings.cpp): a bed upstairs at an inn (a night to noon, or a week, rent
    // to the inn's till); a lodger's spare bed in a resident's home (a week, to the head's purse); the inn's whole
    // upstairs for a night (to 06:00); a place listed for individuals (a night or a week). Each with a small chest
    // (`let:<id>`). Held for a story, new lodgings are refused and running ones get a week's notice, the rest refunded
    // or owed. A renter of a whole place may open its doors for a night.
    struct Lodging
    {
        std::string id, holder, cell, kind, landlord, account, period, town;
        int x = -1, y = -1;                         // The bed (a bed or a lodger's); -1 for a whole place.
        std::int64_t rent = 0;
        double paidTo = 0, noticeUntil = -1;
        bool open = false;
        std::set<std::string> guests;
    };
    struct Hold
    {
        double until = 0;
        std::string reason;
    };
    std::vector<Lodging> lodgings_;
    std::map<std::string, Hold> holds_;             // By cell.
    std::uint64_t nextLodging_ = 1;
    // `upstairs`: an inn's upstairs to take a bed in from its keeper downstairs (a dialogue's lodge, doc 83, Phase 3),
    // in place of the room the wolf stands in.
    bool lodgeCommand(Connection* c, const json::Value& j, Result& result, const std::string& upstairs = {});
    static std::int64_t innPrice(const std::string& what);   // "bed night", "bed week", "whole": pennies.
    json::Value lodgingView(const std::string& viewer);
    void tendLodgings();
    void endLodging(std::size_t index, const std::string& why, std::int64_t refund);
    const Lodging* lodgingOf(const std::string& holder) const;
    const Lodging* wholeLodgingAt(const std::string& cell) const;
    const estate::Property* innUpstairs(const std::string& cell) const;
    Result holdPlace(const std::string& cell, double days, const std::string& reason);
    void lodgingsSave(json::Value& root) const;
    void lodgingsLoad(const json::Value& saved);
    // Fame (doc 56; RatwGameFame.cpp): good deeds recorded from the world's events (a camp broken, a wolf tended, a
    // promise kept, a letter carried, a caravan escorted, a thief reported and caught, a festival won) and the DM's
    // awards, with their witnesses and the names each knew the doers by. Witnesses, the one it was done for and its
    // household believe it ("deed:<id>"); a notable deed warms each resident once, the first time it ties it to the doer.
    fame::Ledger fame_;
    std::map<std::string, std::vector<std::string>> reportedBy_;   // A crime's incident -> the wolves who told the watch.
    double fameDay_ = -1;
  public:
    // A deed of `kind` (Data/Fame/deeds.json) by these player characters, for `beneficiary` (a resident, "town:<id>" or
    // ""), where `cell` is; `weight` -1 for the kind's own. Its id, or "" if none was made (a kind capped, no doers).
    std::string recordDeed(const std::string& kind, const std::vector<std::string>& doers, const std::string& beneficiary,
                           const std::string& cell, const std::string& source, const std::string& detail = {}, int weight = -1);
    bool revokeDeed(const std::string& id);
    const fame::Ledger& deeds() const { return fame_; }
    // How a resident would speak of a wolf's best-known deed ("the one who broke the camp on the east road"), by name or
    // look, or "" (doc 56, 5: for introductions).
    std::string fameLine(const std::string& knower, const std::string& wolf);
    // What a resident knows of a wolf's deeds, for the Mind (doc 56, 5): at most 400 letters, "" if nothing.
    std::string fameBriefing(const std::string& npc, const std::string& wolf, bool note = true);
    // Nicknames (doc 56, 4): what `npc` calls `wolf` (from the heaviest, newest deed it can tie to them; "" none), and
    // whether it coined it; a wolf asking folk not to use one (true if it was theirs and in use).
    std::string nicknameFor(const std::string& npc, const std::string& wolf, bool* coined = nullptr);
    bool dropNickname(const std::string& wolf, const std::string& id);
    std::string awayBriefingFor(const std::string& npc, const std::string& wolf) { return awayBriefing(npc, wolf, false); }
    // A resident's trouble today (doc 57, 3: worked out now if not today), what its Mind would be told of it for `wolf`
    // ("" short of the trust rule), and the troubles a wolf has heard of (resident -> kind).
    troubles::Trouble troubleNow(const std::string& resident) { return troubleOf(resident); }
    std::string troubleBriefingFor(const std::string& npc, const std::string& wolf) { return troubleBriefing(npc, wolf); }
    std::map<std::string, std::string> troublesHeardBy(const std::string& wolf) const
    {
        std::map<std::string, std::string> out;
        if (const auto heard = troublesHeard_.find(wolf); heard != troublesHeard_.end())
            for (const auto& [npc, h] : heard->second)
                out[npc] = h.kind;
        return out;
    }
    void forgetTroubles() { troubles_.clear(); }    // (Tests: worked out afresh.)
    // Town projects (doc 57, 4; RatwGameProjects.cpp): posted by a town's needs or a Dungeon Master; the DM's hand
    // (cancel with refunds, complete by hand, remove the structure). Each says why not, or ok with the project's id.
    Result postProject(const std::string& kind, const std::string& town, const std::string& cell, int x, int y,
                       const std::string& title, const std::string& by);
    Result cancelProject(const std::string& id, const std::string& why);
    Result completeProject(const std::string& id);
    Result removeProject(const std::string& id);
    const projects::Ledger& projects() const { return projects_; }
    // Storylines (doc 58): one begun from a template for a character (and others in it: a mentor's tie), by a source; the
    // book, for tests and the DM.
    Result giveStoryline(const std::string& character, const std::string& templateId, const json::Value& cast, const std::string& source,
                         const std::string& sourceRef, const std::vector<std::string>& also = {});
    storylines::Book& storylineBook() { return storylines_; }
    // Doc 85, Phase 8: the world's facts as the live stories watch them (the document written to game.story_facts with the
    // events; "" when none asks), and whether a live story listens for a watched event.
    std::string storyFactsJson();
    bool storyWatches(const std::string& kind) const { return storyWatch_.events.count(kind) > 0; }
    // Doc 86, Phase 1b (for tests and the console): whether a resident is protected now, and what the stories hold them by
    // ("spare", "protect") with its owners ("run:<run>", "campaign:<id>"); what the residents remember from the stories.
    bool residentProtected(const std::string& id) const { return isProtected(id); }
    std::set<std::string> storyHoldOwners(const std::string& kind, const std::string& npc) const;
    struct StoryMemo
    {
        std::string value;
        double until = -1;                          // (The world's day it is forgotten.)
        std::string run;
        bool keep = false;                          // (Kept after its run ends, until `until`.)
    };
    const std::map<std::string, std::map<std::string, StoryMemo>>& storyMemory() const { return storyMemory_; }
    // Doc 86, L4: a resident a story sentenced, held at a place indoors for a number of days, even after the story ends
    // (never in Storyline::held, so endStoryWorld leaves it); saved with the checkpoint (people.storySentences).
    struct StorySentence
    {
        std::string place, by, run;                 // by: the story's program id (its storyline's templateId), or the run.
        double x = 0, y = 0;                        // The tile they are kept on.
        double began = 0, until = 0;                // Calendar days.
        int days = 0, pace = 0;
    };
    const std::map<std::string, StorySentence>& storySentences() const { return storySentences_; }
    // Lets a sentenced resident go now (`why` the event's detail: "served" at its end, "released" by a Dungeon Master),
    // with "sentence served". False when they are serving none.
    bool endSentence(const std::string& npc, const std::string& why);
    // Doc 86, C10: the camp a story's foe is (foe_<8 hex of the run>_<its id>; a resident made one is npc-<resident>).
    static std::string storyFoeCampId(const std::string& run, const std::string& foe);
    const std::map<std::string, std::string>& storyItemNames() const { return storyItemNames_; }   // (Doc 86, J9.)
    // Doc 86, Phase 3 (for tests and the window): a story's greeting waiting for one wolf at one resident (C5), and the title a
    // resident uses for a wolf: the newest one known where the resident lives ("" none; C4).
    struct StoryGreet
    {
        std::string text, run;
        double until = 0;                           // (The world's day it lapses.)
    };
    const std::map<std::string, std::map<std::string, StoryGreet>>& storyGreets() const { return storyGreets_; }
    std::string storyTitleFor(const std::string& wolf, const std::string& npc) const;
    // (The card's: newest first, each with where it is known; for another viewer, the names in them veiled as theirs.)
    json::Value titlesView(const Entity& wolf, const std::string& viewer = {}) const;
    bool approvedStoryteller(const std::string& account) const;
    // Open dice (doc 58, 6): "2d6+1" rolled from a seed, in words ("2d6 + 1: 3 + 5 + 1 = 9"); "" with why, past the limits.
    static std::string rollDice(const std::string& spec, const std::string& seed, std::string& error);
    void decideStorytellerFor(const std::string& account, bool approve) { decideStoryteller(account, approve, "test", {}); }   // (Tests.)
    std::string accountOf(const std::string& characterId) const { return accountKey(characterId); }
    void revokeStorytellerFor(const std::string& account) { revokeStoryteller(account, "test", {}); }
    // A world story's milestone credited (doc 58, 7; the DM's milestone.credit): payload {story, milestone, weight,
    // people: [{id, lines}], main}.
    Result creditMilestone(const json::Value& payload);
    // The Dungeon Master's list of story visitors (live.story_visitors; tests set it).
    void setStoryVisitors(const json::Value& list);
    // A storyline step's line for a resident's Mind while it is current (doc 58, 9): "" if none.
    struct StoryTile { std::string cell; int x, y; };
    std::map<std::string, StoryTile> lastStoryTile_;
    std::set<std::string> storiesWatchingRegions_;
    void observeStoryTile(const std::string& actor);
    json::Value cinematicView(const std::string& viewer) const;
    bool cinematicLocks(const std::string& viewer) const;
    Result cinematicVote(const std::string& viewer, const std::string& instance, const std::string& beat, const std::string& option);
    Result cinematicReply(const std::string& viewer, const std::string& instance, const std::string& beat, const std::string& text);
  private:
    Result startCinematic(const std::string& run, const json::Value& payload);
    const json::Value* visibleCinematic(const std::string& viewer) const;
    bool cinematicViewer(const json::Value& instance, const std::string& viewer) const;
    void openCinematicBeat(json::Value& instance, const std::string& beat, double since);
    void tickCinematics();
    bool advanceCinematic(json::Value& instance, double wall);
    Result submitCinematicInput(const std::string& viewer, const std::string& instance, const std::string& beat,
                               const std::string& input, bool reply);
    // Whether this scene holds this viewer still: a participant who joined (a private scene's audience from its start; a
    // public one's by voting or replying, never by walking in), for at most kSceneLockSeconds, and never in a fight.
    bool sceneHolds(const json::Value& instance, const std::string& viewer) const;
    // What was said in each playing scene, newest last (the user, 2026-11-20: in a scene each speaker has their own panel
    // with their face). Kept only in memory, never in a save, so players' typed words stay out of the checkpoint.
    struct SceneLine
    {
        std::uint64_t seq = 0;
        std::string speaker;   // The resident's or the player's entity id.
        std::string role;      // A resident's cast role ("" for a player).
        std::string beat;      // A resident's beat, with its start, so the current line is never listed twice.
        double since = 0;
        std::string text;
    };
    std::map<std::string, std::deque<SceneLine>> sceneLines_;
    std::uint64_t sceneLineSeq_ = 0;
    void noteSceneLine(const std::string& instance, SceneLine line);
  public:
    static constexpr double kSceneLockSeconds = 300;
    Result directSceneResident(const std::string& kind, const std::string& npc, const json::Value& payload);
    void tickStoryScenes(double dt);
    void releaseSceneResidents(const storylines::Storyline& story);
    struct SceneActor
    {
        int previousPace = 0;
        double progressAt = 0;
        std::string cell;
        Vec2 position;
    };
    std::map<std::string, SceneActor> sceneActors_;
    double nextSceneCheck_ = 0;
    Result applyWorldStoryPhase(const std::string& run, const json::Value& payload);
    std::string worldStoryLine(const std::string& npc, const std::string& wolf) const;
    // A world story's quests (doc 85, Phase 6): its living audience (story.cohort), its quests and story choices
    // (story.quests); whether a quest offered by a resident is open to a wolf now (its join rules as the game can check
    // them: participants only, full, the region the wolf must stand in, a copy held or not taken again yet); and the
    // choices a resident's dialogue window shows a wolf for them (offer, hand in, a story choice).
    Result applyStoryCohort(storylines::Storyline& story, const json::Value& payload);
    Result applyStoryQuests(storylines::Storyline& story, const json::Value& payload);
    bool storyOfferOpen(const storylines::Storyline& s, const json::Value& offer, const std::string& wolf) const;
    struct StoryChoice
    {
        std::string kind, run, id, words;           // kind: offer, handin, during (doc 86, C6), choice.
    };
    std::map<std::string, std::int64_t> storyCrowdNoted_;   // Doc 86, N1: a resident's crowded hub noted (game day + 1).
    std::vector<StoryChoice> storyChoicesFor(const std::string& wolf, const std::string& npc) const;
    const json::Value* storyOffer(const std::string& run, const std::string& quest) const;
    std::string storyHome(const talk::Tree& t, const std::string& entry) const;
    bool storyNode(const std::string& playerId, const DialogueSession& d, const std::string& nodeId, talk::TreeNode& out);
    void storyQuestEvent(const char* kind, const std::string& wolf, const std::string& run, const std::string& npc, const std::string& id);
    std::string storylineBrief(const std::string& npc, const std::string& wolf) const;
    void hearTroubleFor(const std::string& wolf, const std::string& npc)   // (Tests: as if the resident had told them.)
    {
        if (const auto& t = troubleOf(npc))
            heardTrouble(wolf, npc, t.kind);
    }
    // Whether a resident's purse is light enough to draw it to a Hold's offer of a home and work (doc 32, 5.5): under 30p.
    bool drawnToAHold(const std::string& npcId) const;
    // A price the game asks, of players and of residents at its tables and festivals (a bed, a notice, a festival's
    // entry, a stake, a courier's fee, a companion's wage...), is in pennies as written, as the catalogue's own prices
    // are. How it is said: "a penny" for one, "5p" for more.
    static std::string priceWords(std::int64_t pennies);
    // A faction official's report (5p) and a Chapter's tithe to the faction (20p), where the wolf stands.
    std::int64_t reportFee(const std::string& who) const;
    std::int64_t titheFee(const std::string& who) const;
    // A Chapter's building's materials (camp::Kind::cost) where it builds.
    std::int64_t buildingCost(const camp::Kind& k, const std::string&) const { return k.cost; }
    std::int64_t archivePay(const std::string& cell, bool half = false) const;   // An archive task's pay there (RatwArchive.cpp).
    // A resident's letter of thanks (doc 55, 5): whether a gift is worth one (5p or more, coins and the
    // goods' catalogue price), and the few pennies it may send with it (a tenth of its purse, 6p at most).
    bool giftWorthThanks(const WorldEvent& e) const;
    std::int64_t thanksGift(const std::string& resident) const;

  private:
    // Doc 56, Phase 2: deeds travel and are recognised.
    struct Recognition
    {
        const fame::Deed* deed = nullptr;
        bool byName = false;
        std::string how;                            // "you saw it", "the town's talk", "Wren told you"...
        double sure = 0;
    };
    std::vector<Recognition> recognise(const std::string& npc, const std::string& wolf, bool warm);
    bool townHeard(const std::string& npc, const fame::Deed& d) const;
    void spreadDeed(fame::Deed& d);
    void fameJoin(const std::string& listener, const std::string& wolf);
    World::DeedWords fameWords(const std::string& teller, const std::string& claim, const std::string& subject);
    std::map<std::string, double> fameMentioned_;   // "npc|deed": the day it spoke of it.
    std::map<std::string, std::string> fameRealised_;   // "npc|wolf": a deed it has just joined to the wolf's name.
    std::map<std::string, double> fameGreeted_;     // "npc|wolf": when its game greeting last named a deed.
    std::map<std::string, double> escortedTo_;      // Town: when a player's escorted caravan last arrived (world seconds).
    void tryNickname(const std::string& deedId);
    bool coinNickname(fame::Deed& d, const std::string& coiner);
    json::Value nicknamesView(const std::string& wolf);
    void fameFromEvent(const WorldEvent& e);
    void tendFame();
    std::string deedPhrase(const std::string& viewer, const fame::Deed& d) const;
    void fameSave(json::Value& root) const;
    void fameLoad(const json::Value& saved);
    // The library and the archive (doc 54, 7; RatwArchive.cpp): work where a keeper of records is at its post (posts from
    // Data/Lore/archives.json): sorting six records by their clues (the server keeps the order and checks it; three
    // tries), or copying at a desk for five minutes, sitting. 2p a task from the town, 4 a game day; each finished task
    // shows the next lore fragment of the archive's town (Data/Lore/fragments.json), else a shared one. The journal:
    // lore, bestiary, herbarium and places; a wolf who has read a town's records is known to its residents as a scholar.
    struct ArchiveTask
    {
        std::string kind, cell, rule;
        std::vector<std::pair<std::string, std::string>> records;   // (id, words), as shown: shuffled.
        std::vector<std::string> answer;             // The ids in order: never sent.
        double begun = 0;                            // World seconds.
        int tries = 0;
    };
    std::map<std::string, ArchiveTask> archiveTasks_;   // By character.
    std::map<std::string, int> archiveToday_;        // "who|day": tasks done today.
    std::map<std::string, std::vector<std::string>> archiveKeepers_;   // By cell: residents holding a records post there.
    double archivesAt_ = -1;
    bool archiveCommand(Connection* c, const json::Value& j, Result& result);
    void tendArchive();
    void refreshArchives();
    bool archiveKeeperHere(const std::string& cell);
    void sendArchiveTask(Connection* c, const ArchiveTask& t);
    void finishArchiveTask(Connection* c, const ArchiveTask& t, bool half, const std::string& how);
    void sendJournal(Connection* c);
    std::string scholarBriefing(const std::string& npc, const std::string& player);
    // Festivals that draw players (doc 54, 6; RatwFestivals.cpp): on a town's festival day, the feast from noon (a meal
    // from the town's store, once), rested time for each hour at the square, and the programme's contests: races at 1,
    // tug-of-war at 2, howling at 3, the sparring tourney at 4, the hunting contest from noon to 5, storytelling at 7.
    // Entry 1p into the contest's pot (`fest:<town>:<day>:<contest>`), two or three residents entering too, and the
    // town adding to the pot from its own purse (the user, 2026-10-08); two thirds to the winner, a third to the second.
    struct Contest
    {
        std::string kind;
        std::vector<std::string> entrants;
        std::map<std::string, std::int64_t> paid;   // Entry pennies, by who paid ("" the town's share).
        bool begun = false, done = false;
        double begunAt = 0, turnAt = 0, marker = 0; // World seconds; a tug's marker (tiles toward team 0).
        std::map<std::string, double> score;        // What ranks them: a race's time, a howl's carry, a kill's worth.
        std::map<std::string, int> mark, team;      // A racer's next mark; a hauler's team (0 or 1).
        std::map<std::string, long> pulledBeat;     // A hauler's last pull on the beat.
        std::map<std::string, std::string> cheered; // Howling: who each cheerer cheered.
        std::map<std::string, std::set<std::string>> givers;   // Storytelling: each teller's star givers.
        std::vector<std::string> bracket, through; // The tourney's wolves in this round, and those through it.
        std::size_t bout = 0;                       // The bout under way (or next) in the round.
        double boutAt = -1;                         // When it began (world seconds); -1 not begun.
        std::string lastLoser;
        std::vector<Spot> marks;                    // The race's marks.
        std::size_t turn = 0;
        long beat = 0;
        std::vector<std::string> winners;           // First, then second.
        std::string result;
    };
    struct Fair
    {
        std::string community, name;
        std::int64_t day = 0;
        std::map<std::string, Contest> contests;
        std::set<std::string> fed, rested;          // Fed at the feast; "who|hour" given rested time.
    };
    std::map<std::string, Fair> fairs_;             // "community|day".
    double fairsAccumulator_ = 0;
    bool festivalCommand(Connection* c, const json::Value& j, Result& result);
    void tendFestivals(double dt);
    json::Value festivalSelf(const std::string& viewer);
    json::Value festivalBoard(const std::string& community);
    std::string festivalOn(const std::string& community, std::int64_t day) const;
    Fair* fairToday(const std::string& community);
    bool atSquare(const Entity& e, const std::string& community);
    void beginContest(Fair& f, Contest& c);
    void runContest(Fair& f, Contest& c);
    void endContest(Fair& f, Contest& c, const std::vector<std::string>& ranked, const std::vector<std::string>& losers = {});
    void festivalStar(const std::string& giver, const std::string& recipient);
    void festivalSay(const std::string& community, const std::vector<std::string>& also, const std::function<std::string(const std::string&)>& line);
    std::string festivalBriefing(const std::string& npc, const std::string& player);
    // Festival criers (doc 56, 7; RatwGameFame.cpp): the town's crier sent to the square to call the season's deeds and
    // nicknames, a line a minute where a player can hear; a legendary deed called in every town at noon the next day.
    struct CrierCall
    {
        std::string community, crier, cell;
        std::vector<std::string> lines;
        std::size_t next = 0;
        double nextAt = 0;
        std::string market;                         // A staged cry's market ("" a festival's or a legend's).
    };
    // The chronicle (doc 56, 8): asked for by the social verb `chronicle` (once in 30 s a character), read from
    // game.events on its own thread where there is a database, else from what is in memory (and said to be partial).
    chronicle::Reader chronicleReader_;
    std::map<std::string, double> chronicleAsked_;  // Character -> when it last asked (real seconds).
    bool chronicleCommand(Connection* c, Result& result);
    void tendChronicle();
    void sendChronicle(const std::string& owner, std::vector<chronicle::Row> rows, bool partial);
    // Welcome back and unfinished business (doc 56, 9-10; RatwGameFame.cpp).
    struct Absence
    {
        double realDays = 0, leftDay = 0, leftAt = 0;   // How long, the calendar day they left, and when (Unix).
        std::map<std::string, double> unseen;       // Residents who last saw them before the break, and when (until they speak).
    };
    std::map<std::string, Absence> absences_;       // Characters back from a break, this session.
    std::map<std::string, std::pair<double, json::Value>> unfinished_;   // Character -> (built at, the list).
    json::Value unfinishedView(const std::string& id);
    std::string awayBriefing(const std::string& npc, const std::string& wolf, bool note = true);
    void sendWelcome(const std::string& id, const std::vector<chronicle::Row>& events);
    std::map<std::string, CrierCall> criers_;       // By community.
    double criedDay_ = -1;
    void festivalCrier(const std::string& community, const std::string& festival);
    void cryLegends();
    void tendCriers();
    // The town's crier (its official, else the innkeeper nearest the square, else its priest); with `market`, the same
    // of those who work at that market (a market plain for law: a staged cry's).
    std::string crierOf(const std::string& community, const std::string& market = {});
    // Residents' troubles (doc 57, 3; RatwGameTroubles.cpp): worked out when a player talks to a resident and kept a game
    // day (nothing scans the population); spoken of only to a wolf the resident trusts (troubles.json's `speak`). A wolf
    // who has heard one keeps it in its unfinished business until it is solved or gone.
    struct TroubleSeen
    {
        troubles::Trouble trouble;
        double day = -1;                            // The calendar day it was worked out.
    };
    std::map<std::string, TroubleSeen> troubles_;   // By resident.
    std::map<std::string, double> idleSince_;       // Resident -> the day it was first found without a post.
    struct TroubleHeard
    {
        std::string kind;
        double day = 0;
    };
    std::map<std::string, std::map<std::string, TroubleHeard>> troublesHeard_;   // Wolf -> resident -> what it heard.
    std::map<std::string, std::string> troubleBriefed_;   // "npc|wolf" -> the kind its Mind was told of for the coming reply.
    troubles::Reads troubleReads();
    const troubles::Trouble& troubleOf(const std::string& resident);
    bool troubleSpoken(const std::string& npc, const std::string& wolf) const;
    std::map<std::string, std::string> troubleBlanks(const std::string& viewer, const troubles::Trouble& t) const;
    std::string troubleBriefing(const std::string& npc, const std::string& wolf);
    std::string troubleSaid(const std::string& npc, const std::string& wolf, std::size_t seed);
    void heardTrouble(const std::string& wolf, const std::string& npc, const std::string& kind);
    void troublesSave(json::Value& root) const;
    void troublesLoad(const json::Value& saved);
    // Protected residents (doc 57, 6): marked in Atlas, heads of great houses, faction members with a rank, and any the
    // Dungeon Master marks; the Dungeon Master may unmark any (npc.unprotect). Kept by the game, not the society.
    std::set<std::string> protectedMarks_, unprotectedMarks_;
    bool isProtected(const std::string& id) const;
    // Solving them (doc 57, Phase 2): the menu's entries for a resident or the employer or master who can help, the
    // action, and its success; a gift that brings a short household to its refill is a solving too.
    std::map<std::string, double> troubleSolvedBy_; // "resident|wolf" -> the day the wolf last solved one of its troubles.
    std::map<std::string, double> troubleRests_;    // "resident|kind" -> the day one was solved (it rests a while).
    void troubleActions(const Entity& self, const Entity& e, double apart, json::Value& actions);
    Result troubleAction(const std::string& wolf, const std::string& target, const std::string& action);
    void troubleSolved(const std::string& wolf, const troubles::Trouble& t, const std::string& deedKind, int weight,
                       std::int64_t coins, const std::string& words);
    troubles::Trouble shortHousehold(const std::string& member);
    // (worth: the gift's, its coins and its goods at the receiver's market's price: doc 79, 6.7.)
    void troubleGiven(const std::string& giver, const troubles::Trouble& before, std::int64_t worth, bool lifted);
    std::string vacancyFor(const std::string& employer, const std::string& resident) const;
    const Position* mastersTrade(const std::string& master) const;
    // Town projects (doc 57, Phase 3; RatwGameProjects.cpp): the ledger, who is working at which (and in what role), the
    // hands posted today, and the daily pass that turns a project's coin into contracts for its materials and hired hands.
    projects::Ledger projects_;
    struct ProjectWorker
    {
        std::string project, role;
    };
    std::map<std::string, ProjectWorker> projectWork_;   // By wolf.
    double projectAccumulator_ = 0, projectDay_ = -1;
    bool projectCommand(Connection* c, const json::Value& j, Result& result);
    void projectTick(double dt);
    bool projectReady(const projects::Project& p) const;
    void finishProject(projects::Project& p);
    void refundProject(projects::Project& p);
    bool placeProject(projects::Project& p);
    void projectsFromEvent(const WorldEvent& e);
    double projectHourValue(const std::string& town) const;
    int projectHas(const projects::Project& p, const std::string& item) const;
    json::Value projectView(const std::string& viewer, const projects::Project& p, bool here);
    // Phase 4: what standing projects do (handed to the world when it changes), their wear and mending, and the
    // proposer that posts a town's projects from its real needs, one town a day at dawn.
    std::string worksKey_;
    std::size_t proposeNext_ = 0;
    double proposedDay_ = -1;
    std::map<std::string, std::vector<std::pair<std::string, double>>> recentRaids_;   // Town -> (cell, day) robbed lately.
    void refreshWorks();
    void wearProjects(double days);
    void proposeProjects();
    static double projectStrength(const projects::Project& p);
    json::Value projectsView(const std::string& viewer, const std::string& town);
    const projects::Project* projectAt(const std::string& viewer) const;
    void projectsSave(json::Value& root) const;
    void projectsLoad(const json::Value& saved);
    // Storylines and the journal (doc 58, 1-3; RatwGameStorylines.cpp): the book, the place probe, the journal views by
    // the book's version, and the contracts already seen done (for a chain's next job).
    storylines::Book storylines_;
    double storylineProbe_ = 0;
    std::map<std::string, std::pair<std::uint64_t, json::Value>> journalViews_;
    std::set<std::string> chainsSeen_;
    storylines::Marker markerFor(const std::string& role, const std::string& id);
    std::string storyWords(const std::string& viewer, std::string text) const;
    void storylineToast(Connection* c, const std::string& text);
    void storylineEvent(const storylines::Event& e);
    void storylineProgress(const std::vector<storylines::Progress>& progress);
    void finishStoryline(const storylines::Storyline& s);
    void storylineTick(double dt);
    json::Value journalView(const std::string& viewer);
    json::Value trackedView(const std::string& viewer) const;
    bool storylineCommand(Connection* c, const json::Value& j, Result& result);
    void storylinesFromEvent(const WorldEvent& e);
    // Where personal storylines come from (doc 58, 3): a tie made, a trouble heard, work well done for a resident.
    void tieStoryline(const newcomers::Tie& t);
    // Storytellers (doc 58, 4-7; RatwGameStoryteller.cpp): standing by account; the kept log (text 30 days); visitors
    // from the DM's list and those on stage; credits screens open to stars.
    struct StorytellerStanding
    {
        std::string state, note, character, decidedBy, reason;   // state: applied, approved, refused, revoked.
        double appliedAt = 0, decidedAt = -1;
    };
    std::map<std::string, StorytellerStanding> storytellers_;
    struct StoryLogEntry
    {
        std::string id, account, character, storyline, kind, target, text, detail;
        double at = 0;
    };
    std::vector<StoryLogEntry> storyLog_;
    std::uint64_t storyLogNext_ = 1;
    std::map<std::string, double> narratedAt_;
    struct StoryVisitorDef
    {
        std::string id, name, description;
        Appearance appearance;
        bool enabled = true;
    };
    std::vector<StoryVisitorDef> storyVisitorDefs_;
    struct StoryVisitorOn
    {
        std::string visitor, tale, teller;
        double until = 0;
    };
    std::map<std::string, StoryVisitorOn> storyVisitorsOn_;
    struct Credits
    {
        std::string id, kind, title, story, storyline, teller;
        std::vector<std::string> people;
        std::map<std::string, std::vector<std::string>> lines;
        std::map<std::string, std::set<std::string>> starred;   // Giver -> whom it starred.
        std::set<std::string> delivered;                         // Shown to (not saved: shown again after a restart).
        double made = 0, until = 0;
    };
    std::map<std::string, Credits> credits_;
    double storytellerAccumulator_ = 0;
    bool storyVisitorsLoaded_ = false;
    void loadStoryVisitors();
    std::string whyNotApply(const std::string& character) const;
    void storyLogAdd(const std::string& character, const std::string& storyline, const std::string& kind, const std::string& target,
                     const std::string& text, const std::string& detail);
    void decideStoryteller(const std::string& account, bool approve, const std::string& by, const std::string& reason);
    void revokeStoryteller(const std::string& account, const std::string& by, const std::string& reason);
    bool castNameTaken(const std::string& name) const;
    bool inTaleScope(const std::string& teller, const std::string& who, const storylines::Storyline& tale) const;
    storylines::Storyline* taleFor(const std::string& character, const std::string& id, bool mine);
    void deliverStory(const storylines::Storyline& tale, const std::string& teller, const std::string& kind, const std::string& name,
                      const std::string& text);
    Result saveTale(const std::string& teller, const json::Value& j);
    bool storytellerCommand(Connection* c, const json::Value& j, Result& result);
    void endTale(storylines::Storyline& tale, const std::string& how);
    Result storyVisitor(const std::string& teller, storylines::Storyline& tale, const json::Value& j);
    Result storyPrize(const std::string& teller, storylines::Storyline& tale, const json::Value& j);
    Result storyCall(const std::string& teller, storylines::Storyline& tale, const json::Value& j);
    void tendStorytellers(double dt);
    void sendCredits(const std::string& viewer, const Credits& cr);
    Result starCredit(const std::string& giver, const std::string& creditsId, const std::string& to);
    json::Value storytellerSelf(const std::string& viewer);
    void storytellersSave(json::Value& root) const;
    void storytellersLoad(const json::Value& saved);
    void endStorylinesOf(const std::string& source, const std::string& ref, const std::string& state, const std::string& who = {});
    void offerChain(const Contract& done);
    bool chainsSeeded_ = false;
    void storylinesSave(json::Value& root) const;
    void storylinesLoad(const json::Value& saved);
    // Tavern games (doc 54, 5; RatwGameTables.cpp; the rules in RatwTavernGames.cpp): at a table (`T`) in a common room
    // or an opened venue, within 1.5 tiles. One starts a game, others join or a resident is asked from the room (awake,
    // not at work, 14 or more, 16 for stakes); the game begins with 2 or more. Liar's Bones may be played for 0 to 5p
    // each, held in `table:<id>` and paid to the winner less a penny to the house (the inn's till). Residents stake only
    // from 30p or more, 3 staked games a game day, a twentieth of the purse at most. Moves show to the table and
    // watchers within 4 tiles; playing sharpens a wolf's skill at the game.
    struct Table
    {
        std::string id, cell, game, house;
        double x = 0, y = 0;                        // The table's tile.
        std::int64_t stake = 0;
        std::vector<std::string> seats;
        bool begun = false;
        double made = 0, lastMove = 0;              // World seconds.
        tavern::Rng rng;
        tavern::Knucklebones knuckles;
        tavern::WolvesAndDeer board;
        tavern::LiarsGame liars;
        std::map<std::string, double> awaySince;    // A seated wolf gone from the table, since.
        std::vector<std::pair<std::string, std::string>> log;   // Who (named as each viewer knows them) and what.
    };
    std::map<std::string, Table> tables_;           // By the table's tile ("cell|x|y").
    std::map<std::string, int> stakedToday_;        // "resident|day": staked games today.
    double tablesAccumulator_ = 0;
    bool tableCommand(Connection* c, const json::Value& j, Result& result);
    void tendTables(double dt);
    json::Value tableSelf(const std::string& viewer);
    std::string tableNear(const Entity& e, int& tx, int& ty);
    void tableSay(Table& t, const std::string& who, const std::string& what);   // "<who><what>" ("" who: as written).
    void endTable(Table& t, int winner, const std::string& why);
    void leaveTable(Table& t, const std::string& who, const std::string& why);
    void residentTurn(Table& t);
    std::string seatName(const std::string& viewer, const std::string& who) const;
    // Market stalls (doc 54, 3; RatwStalls.cpp): on Marketday from 7 to 2 in fair weather, a free stall spot on a city's
    // square rented for the morning (3p to the town); at most 6 a square (half its spots in a small one), one a wolf.
    // Wares go into the stall (`stall:<id>`), so nothing listed is sold elsewhere, given or eaten, each with a price.
    // A sale only while the keeper stands by it and has stirred in the last 10 minutes; at 2 (or in foul weather, the
    // fee returned) the stall clears and its goods go home.
    struct Stall
    {
        std::string id, keeper, community, cell;
        double x = 0, y = 0, day = 0;
        std::int64_t fee = 0, takings = 0;
        std::map<std::string, std::int64_t> prices;  // Each ware's price apiece; the goods themselves in `stall:<id>`.
        bool closed = false;                        // Cleared, with goods still to go home (a full purse).
    };
    std::vector<Stall> stalls_;
    std::uint64_t nextStall_ = 1;
    bool stallCommand(Connection* c, const json::Value& j, Result& result);
    json::Value stallsView(const std::string& cellId);
    json::Value stallSelf(const std::string& viewer);
    void tendStalls();
    void clearStall(Stall& st, const std::string& why, bool refund);
    bool marketOpen(const std::string& community);
    bool keeperPresent(const Stall& st);
    void stallsSave(json::Value& root) const;
    void stallsLoad(const json::Value& saved);
    // Notice boards (doc 54, 2; RatwBoards.cpp): one by each town's square. The work side (the town's contracts) is built
    // when read; the public side holds players' notices (documents of kind "notice"), a penny to the town, seven game
    // days, three a writer and thirty a board; residents answer a seeking (or offering) notice's structured `what`, never
    // its words.
    std::string boardNear(const std::string& player);          // The community whose board is within 2 tiles, or "".
    json::Value boardsView(const std::string& cellId);
    bool boardCommand(Connection* c, const json::Value& j, Result& result);
    void sendBoard(Connection* c, const std::string& community);
    void answerNotice(documents::Document& d);
    std::string noticeAnswerWords(const std::string& viewer, const documents::Document& d) const;
    std::string whatWords(const std::string& what) const;
    double noticesDay_ = -1, noticesHour_ = -1;
    void tendNotices();
    void lettersSave(json::Value& root) const;
    void lettersLoad(const json::Value& saved);
    // Story books (doc 51, Phase 7; RatwGameBooks.cpp): every book by its id, and each character's model calls for
    // books today.
    std::map<std::string, books::Book> books_;
    std::map<std::string, std::pair<std::int64_t, int>> modelBooks_;
    bool canRead(const std::string& viewer, const books::Book& b) const;
    std::string shelfKind(const std::string& viewer, const books::Book& b) const;
    json::Value bookSpine(const std::string& viewer, const books::Book& b) const;
    json::Value bookView(const std::string& viewer, const books::Book& b) const;
    void sendBook(Connection* c, const std::string& id);
    void sendShelf(Connection* c, const std::string& tab, const std::string& filter, int offset);
    Result linkScene(const std::string& who, books::Book& b, const std::string& session, int after);
    void booksSceneEnded(const std::string& member, const SocialSession& s);
    void finishBook(books::Book& b);
    void syncStory(const books::Book& b);
    void tendBooks();
    bool bookCommand(Connection* c, const json::Value& j, Result& result);
    void booksSave(json::Value& root) const;
    void booksLoad(const json::Value& saved);
    void recordStar(const std::string& kind, const std::string& source, const std::string& giver, const std::string& recipient, int xp);
    std::vector<std::string> circlesOf(const std::string& account) const;
    void sendCircles(const std::string& account);
    void circleChanged(const people::Circle& circle);
    bool circleCommand(Connection* c, const json::Value& j, Result& result);
    Result circleLine(Connection* c, const std::string& circle, const std::string& text);
    void tendCircles();
    void circlesSave(json::Value& root) const;
    void circlesLoad(const json::Value& saved);
    void onSettled(const LedgerEntry& entry);
    void markChapterStory(SocialStory& story);
    void onStoryClosed(const SocialStory& story);
    // Chapters (RatwGameChapters.cpp; doc 32, Part 3).
    chapter::Chapters chapters_;
    std::map<std::string, json::Value> chapterViews_;
    bool chapterViewsDirty_ = true;
    double chapterViewsAccumulator_ = 0, chapterAccumulator_ = 0;
    bool chapterCommand(Connection* c, const json::Value& j, Result& result);
    void chapterTick(double dt);
    void refreshChapterViews(double dt);
    void tellChapter(const std::string& chapterId, const std::string& words, const std::string& except = {});
    void chapterAdvanced(const std::string& chapterId);
    // Factions in play (RatwGameFactions.cpp; doc 32, Part 4).
    faction::Factions factions_;
    double factionAccumulator_ = 0, factionRefresh_ = 0;
    std::set<std::string> factionIncidents_, factionCharged_, owing_;
    std::map<std::string, std::int64_t> factionTradePennies_;
    void refreshFactions();
    std::string officialOf(const std::string& npcId) const;
    std::vector<std::string> chapterMembers(const std::string& chapterId) const;
    double standingOf(const std::string& factionId, const std::string& chapterId) const;
    void factionTick(double dt);
    std::string factionReport(const std::string& askerId, const std::string& officialId, bool paid);
    void missionBoard(const std::string& factionId, const std::string& officialId, double day);
    bool missionEligible(const std::string& playerId, const faction::Mission& m, std::string* reason = nullptr) const;
    std::string missionWords(const faction::Mission& m, const std::string& viewer) const;
    std::string missionProgressWords(const faction::Mission& m, const std::string& viewer) const;
    void onFactionMissionPoi(const std::string& playerId, const std::string& landmarkId, const std::string& cellId, const std::string& actionKind);
    void onFactionMissionNpcTalk(const std::string& playerId, const std::string& npcId);
    void onFactionMissionHuntKill(const std::string& playerId, const std::string& victimLabel);
    void completeMission(faction::Mission& m, double day);
    void missionTick(double dt, double day);
    bool factionCommand(Connection* c, const json::Value& j, Result& result);
    bool factionTrade(const std::string& playerId, const std::string& merchantId, bool buy, Result& refusal);
    void afterFactionTrade(const std::string& playerId, const std::string& merchantId, std::int64_t spent);
    void factionScene(const std::string& cellId, const std::string& chapterId);
    std::string factionContext(const std::string& npcId, const std::string& playerId) const;
    json::Value standingsView(const std::string& chapterId) const;
    // A Chapter's ground (RatwGameEstates.cpp; doc 32, Part 5).
    estate::Estates estates_;
    double estateAccumulator_ = 0, estateRefresh_ = 0;
    std::set<std::string> rentWarned_;
    void refreshEstates();
    bool mayEnterPlace(const std::string& who, const std::string& cell) const;
    void estateTick(double dt);
    bool estateCommand(Connection* c, const json::Value& j, Result& result);
    json::Value placeView(const std::string& viewer) const;
    json::Value leasesView(const std::string& chapterId) const;
    bool campHere(const std::string& who) const;
    // Camps, Halls and Holds (RatwGameCamps.cpp; doc 32, 5.3–5.7).
    camp::Camps camps_;
    std::map<std::string, std::string> building_;                    // Player → the structure they work on.
    std::set<std::string> townCells_;
    double campAccumulator_ = 0, lastWearDay_ = -1;
    std::string whyNotGround(const std::string& cellId, int x, int y, bool town = false) const;   // (town: a town's project, doc 57)
    bool campCommand(Connection* c, const json::Value& j, Result& result);
    void campTick(double dt);
    json::Value structuresView(const std::string& viewer, const std::string& cellId) const;
    json::Value storesView(const std::string& cellId) const;     // Home storage (doc 36).
    json::Value campView(const std::string& viewer) const;
    json::Value sitesView(const std::string& chapterId) const;
    std::string groundKey_;
    void refreshGround();
    bool treatyAllows(const std::string& factionId, const std::string& chapterId, const std::string& what) const;
    // Halls and Holds (RatwGameHolds.cpp; doc 32, Phase 9).
    double holdAccumulator_ = 0;
    std::map<std::string, double> levyWeek_;
    std::uint64_t levyNext_ = 0;
    bool holdCommand(Connection* c, const json::Value& j, Result& result);
    void holdTick(double dt);
    json::Value holdView(const std::string& chapterId, const std::string& viewer) const;
    std::string swornContext(const std::string& npcId) const;
    // Folk coming to live and work at a Hold (doc 32, 5.5; doc 16's migration): the Chapter's Hold site, those living
    // there for it (sworn, or its staff), why a resident may not come, finding them a home by a building, and the
    // resentment of the faction they leave.
    const camp::Site* holdSite(const std::string& chapterId) const;
    int housedAt(const camp::Site& site) const;
    std::string whyNotMigrate(const std::string& npcId, const std::string& chapterId) const;
    Result moveToHold(const std::string& npcId, const camp::Site& site);
    void resentLoss(const std::string& npcId, const std::string& chapterId);
    void migrationTick(double day);
    void payToll(const std::string& who);
    director::Bridge director_;
    std::vector<Connection*> clients_;
    std::map<std::string, Entity> characters_;
    std::map<std::string, double> operatorActivity_, typingExpiry_, lastChat_, npcLastSpeech_, lastMovementSound_;
    // Cooldown map per (playerId + "|" + landmarkId) so ambient downwind scent whispers feel natural, never spammy.
    std::map<std::string, double> landmarkWhispered_;
    // Playable instanced opening tutorials (Core/RatwGameTutorials.cpp)
    struct TutorialPatrol
    {
        std::string npcId;
        std::vector<Vec2> waypoints;
        std::size_t nextIndex = 0;
        double pauseLeft = 0.0;
    };
    struct TutorialInstance
    {
        std::string origin, title, cellId, returnCell;
        Vec2 returnPos;
        bool clonedFromRealSump = false;
        int originX0 = 182, originY0 = 49;
        int step = 0, subPhase = 0, totalSteps = 4;
        double phaseAt = 0.0, spottedGraceUntil = 0.0, alertUntil = 0.0;
        double hiddenSeconds = 0.0, sensesSeconds = 0.0, lastSnapshotPush = 0.0;
        bool playerLocked = false, usedListen = false, usedSmell = false, pipFleeing = false, kitTaken = false;
        bool modalCheckedInjuries = false, partyInvited = false, unwinnableFight = false, journalRead = false, usedGift = false;
        std::map<std::string, std::string> extraChoices;
        int spottedCount = 0, lastReply = -1;
        std::string partnerId, crumId, verrickId, containerId, alertGuardId;
        std::vector<std::string> guardIds;
        std::set<std::string> downedGuards;
        std::vector<TutorialPatrol> patrols;
        Vec2 hideSpot{36.5, 29.0};
        Vec2 slipSpot{51.5, 27.5};
        std::string prompt, hint;
        std::vector<std::string> choices;
        // Cutscene popup dialogue state (expressive large portrait + /emotion transitions + choices/continue).
        bool cutActive = false, cutNoPortrait = false;
        std::string cutId, cutSpeaker, cutSpeakerId, cutText;
        std::vector<std::string> cutChoices;
        // Interactive UI / world spotlight state (crate, character_btn, equipment_tab, wear_side, wear_paws, etc.).
        std::string highlight, highlightLabel, openModal;
        // Scripted screen fade / title card & sound cue triggers.
        std::string fadeKey, fadeMode, fadeTitle, fadeSubtitle, fadeLocation;
        int fadeDurationMs = 2000;
        std::string soundKey, soundCue;
        bool hasSoundPos = false;
        double soundX = 0.0, soundY = 0.0;
        int seq = 0;
    };
    std::unordered_map<std::string, TutorialInstance> tutorials_;
    static bool hasPlayableTutorial(const std::string& originId);
    bool startPlayableTutorial(Connection* c, const std::string& playerId, const std::string& originId);
    void onTutorialAction(const std::string& playerId, const std::string& action);
    void onTutorialUiEvent(const std::string& playerId, const std::string& event, const std::string& modal);
    void onTutorialReply(Connection* c, const std::string& playerId, int index);
    void grantFindPipQuest(Connection* c, const std::string& playerId, bool announce = true);
    void finishPlayableTutorial(Connection* c, const std::string& playerId, bool skipped);
    void abandonPlayableTutorial(const std::string& playerId);
    void tutorialTick(double real);
    void healerArrivalTick(double real);
    void findPipQuestTick(double real);
    bool enterHealerInstance(const std::string& playerId, const Door& door);
    bool enterKnucklebonesReckoning(const std::string& playerId, const Door& door);
    // Sump Syndicate Campaign ("The Velvet Noose", Acts I-IV + 3 underworld sidequests).
    storylines::Marker sumpNpcMarker(const std::string& npcId, const std::string& label, double radius = 0.0) const;
    storylines::Marker sumpLandmarkMarker(const std::string& lmId, const std::string& label, double radius = 0.0) const;
    void awardSumpReward(Connection* c, const std::string& playerId, int standingDelta, const std::string& reason,
                         int copperBonus = 0, const std::string& itemId = {}, const std::string& itemTag = {},
                         const std::string& itemName = {}, const std::string& titleText = {});
    void startSumpCampaignAct(Connection* c, const std::string& playerId, int act, bool announce = true);
    void refreshSumpCampaignMarker(storylines::Storyline& q);
    void startSumpScene(Connection* c, const std::string& playerId, const std::string& sceneId,
                        const std::string& title, const std::string& speaker, const std::string& speakerId,
                        const std::string& text, std::vector<std::string> choices = {}, bool noPortrait = false,
                        const std::string& partnerId = {});
    bool trySumpCampaignTalk(Connection* c, const std::string& playerId, const std::string& npcId);
    bool onSumpCampaignPoi(Connection* c, const std::string& playerId, const std::string& action, const std::string& lmId);
    bool enterSumpCampaignInstance(const std::string& playerId, const Door& door);
    void sumpCampaignTick(double real);
    bool onSumpCampaignReply(Connection* c, const std::string& playerId, int index);
    // Keepers of the Old Stones: Gifted Opening ("By Candle and Ribbon"), Bridge ("A Lantern Inside the Glass"),
    // Main Campaign ("The Gospel of Fire or Silence", Acts I-IV), and 3 Clerical Sidequests.
    storylines::Marker keepersNpcMarker(const std::string& npcId, const std::string& label, double radius = 0.0) const;
    storylines::Marker keepersLandmarkMarker(const std::string& lmId, const std::string& label, double radius = 0.0) const;
    void awardKeepersReward(Connection* c, const std::string& playerId, int standingDelta, const std::string& reason,
                            int copperBonus = 0, const std::string& itemId = {}, const std::string& itemTag = {},
                            const std::string& itemName = {}, const std::string& titleText = {},
                            const std::string& factionKey = {});
    bool startKeepersTutorial(Connection* c, const std::string& playerId);
    void grantKeepersBridgeQuest(Connection* c, const std::string& playerId, bool announce = true);
    void finishKeepersTutorial(Connection* c, const std::string& playerId, bool skipped);
    bool onKeepersTutorialAction(const std::string& playerId, const std::string& action);
    bool onKeepersTutorialReply(Connection* c, const std::string& playerId, int index);
    void keepersTutorialTick(double real);
    void refreshKeepersCampaignMarker(storylines::Storyline& q);
    void startKeepersCampaignAct(Connection* c, const std::string& playerId, int act, bool announce = true);
    void startKeepersScene(Connection* c, const std::string& playerId, const std::string& sceneId,
                           const std::string& title, const std::string& speaker, const std::string& speakerId,
                           const std::string& text, std::vector<std::string> choices = {}, bool noPortrait = false,
                           const std::string& partnerId = {});
    bool tryKeepersCampaignTalk(Connection* c, const std::string& playerId, const std::string& npcId);
    bool onKeepersCampaignPoi(Connection* c, const std::string& playerId, const std::string& action, const std::string& lmId);
    bool enterKeepersCampaignInstance(const std::string& playerId, const Door& door);
    void keepersCampaignTick(double real);
    bool onKeepersCampaignReply(Connection* c, const std::string& playerId, int index);
    // The Warden Order: Quickened Opening ("Under the Silver Hem"), Bridge ("The First Mandate of the Silver Hem"),
    // Main Campaign ("The Black-and-Silver Reckoning", Acts I-IV), and 3 Chapter Duties.
    storylines::Marker wardenNpcMarker(const std::string& npcId, const std::string& label, double radius = 0.0) const;
    storylines::Marker wardenCellMarker(const std::string& cellId, const std::string& label, double radius = 0.0) const;
    storylines::Marker wardenLandmarkMarker(const std::string& lmId, const std::string& label, double radius = 0.0) const;
    void awardWardenReward(Connection* c, const std::string& playerId, int standingDelta, const std::string& reason,
                           int copperBonus = 0, const std::string& itemId = {}, const std::string& itemTag = {},
                           const std::string& itemName = {}, const std::string& titleText = {},
                           const std::string& factionKey = {});
    bool startWardenTutorial(Connection* c, const std::string& playerId);
    void grantWardenBridgeQuest(Connection* c, const std::string& playerId, bool announce = true);
    void finishWardenTutorial(Connection* c, const std::string& playerId, bool skipped);
    bool onWardenTutorialAction(const std::string& playerId, const std::string& action);
    bool onWardenTutorialReply(Connection* c, const std::string& playerId, int index);
    void wardenTutorialTick(double real);
    void refreshWardenCampaignMarker(storylines::Storyline& q);
    void startWardenCampaignAct(Connection* c, const std::string& playerId, int act, bool announce = true);
    void startWardenScene(Connection* c, const std::string& playerId, const std::string& sceneId,
                          const std::string& title, const std::string& speaker, const std::string& speakerId,
                          const std::string& text, std::vector<std::string> choices = {}, bool noPortrait = false,
                          const std::string& partnerId = {});
    bool tryWardenCampaignTalk(Connection* c, const std::string& playerId, const std::string& npcId);
    bool onWardenCampaignPoi(Connection* c, const std::string& playerId, const std::string& action, const std::string& lmId);
    bool enterWardenCampaignInstance(const std::string& playerId, const Door& door);
    bool allowCampaignHomeDoor(const std::string& playerId, const std::string& targetCell) const;
    void wardenCampaignTick(double real);
    bool onWardenCampaignReply(Connection* c, const std::string& playerId, int index);
    int currentWatchAct(const storylines::Storyline* q) const;
    storylines::Marker watchNpcMarker(const std::string& npcId, const std::string& label, double radius = 0.0) const;
    storylines::Marker watchCellMarker(const std::string& cellId, const std::string& label, double radius = 0.0) const;
    storylines::Marker watchLandmarkMarker(const std::string& lmId, const std::string& label, double radius = 0.0) const;
    void awardWatchReward(Connection* c, const std::string& playerId, int standingDelta, const std::string& standingReason,
                          int copper = 0, const std::string& itemId = {}, const std::string& itemTag = {},
                          const std::string& itemName = {}, const std::string& titleName = {},
                          const std::string& factionId = {});
    bool startWatchTutorial(Connection* c, const std::string& playerId);
    void grantWatchBridgeQuest(Connection* c, const std::string& playerId, bool announce = true,
                               const std::string& vow = {}, const std::string& stand = {});
    void finishWatchTutorial(Connection* c, const std::string& playerId, bool skipped);
    void onWatchTutorialUiEvent(const std::string& playerId, const std::string& event, const std::string& modal);
    bool onWatchTutorialAction(const std::string& playerId, const std::string& action);
    bool onWatchTutorialReply(Connection* c, const std::string& playerId, int index);
    void watchTutorialTick(double real);
    void refreshWatchCampaignMarker(storylines::Storyline& q);
    void startWatchCampaignAct(Connection* c, const std::string& playerId, int act, bool announce = true);
    void startWatchScene(Connection* c, const std::string& playerId, const std::string& originKey,
                         const std::string& title, const std::string& speaker, const std::string& speakerId,
                         const std::string& text, std::vector<std::string> choices = {}, bool noPortrait = false,
                         const std::string& partnerId = {});
    bool tryWatchCampaignTalk(Connection* c, const std::string& playerId, const std::string& npcId);
    bool onWatchCampaignPoi(Connection* c, const std::string& playerId, const std::string& action, const std::string& lmId);
    bool enterWatchCampaignInstance(const std::string& playerId, const Door& door);
    void watchCampaignTick(double real);
    bool onWatchCampaignReply(Connection* c, const std::string& playerId, int index);
    void tutorialSpeak(const std::string& npcId, const std::string& line);
    void tutorialClearCutscene(TutorialInstance& inst);
    void tutorialShowCutscene(TutorialInstance& inst, const std::string& id, const std::string& speaker,
                              const std::string& speakerId, const std::string& text,
                              std::vector<std::string> choices = {}, bool noPortrait = false);
    void tutorialTriggerFade(TutorialInstance& inst, const std::string& mode, const std::string& title = {},
                             const std::string& subtitle = {}, int durationMs = 2000);
    void tutorialTriggerSound(TutorialInstance& inst, const std::string& cue,
                              bool hasPos = false, double sx = 0.0, double sy = 0.0);
    bool tutorialLocked(const std::string& playerId) const;
    json::Value tutorialView(const std::string& playerId) const;
    std::map<std::string, double> lastSensoryPush_;
    // Active /smell & /listen sweep expiry + attentive stillness tracking per player.
    std::map<std::string, double> scentPulseUntil_;
    std::map<std::string, double> listenPulseUntil_;
    std::map<std::string, double> stillSeconds_;
    std::map<std::string, Vec2> lastStillPos_;
    double landmarkTickAccum_ = 0.0;
    // Several NPCs spoken to at once answer in turn (Docs/Design/29, phase 4): after the NPC keyed here replies, the next.
    struct TalkTurn
    {
        std::string npcId, heardText;
        SensoryResult sense;
    };
    struct TalkChain
    {
        std::string playerId;
        Voice voice = Voice::Speak;
        std::deque<TalkTurn> rest;
        std::string said;                          // What the earlier ones answered, for the later ones to hear.
    };
    std::map<std::string, TalkChain> chainAfter_;
    void continueChain(TalkChain chain);
    std::map<std::string, std::string> replyingTo_;     // NPC → the player it is answering (for "→ you").
    std::map<std::string, std::string> companionOwner_;
    std::set<std::string> pendingNpc_;
    struct QueuedTalk
    {
        std::string playerId, heardText;
        Voice voice = Voice::Speak;
        bool hasSense = false;
        SensoryResult sense;
        bool window = false;                        // Said in the dialogue window (heed: no promise from there).
    };
    static constexpr std::size_t MaxQueuedTalk = 4;
    // NPCs whose pending reply answers words said in the dialogue window, decided when the words were said, not when the
    // answer comes (the window may have closed by then: doc 84, defect 15, the slice-end review); and talkNext's word for
    // a queued line's own.
    std::set<std::string> windowAsked_;
    bool windowNext_ = false;
    std::map<std::string, std::deque<QueuedTalk>> queuedTalk_;
    std::map<std::string, std::string> npcMood_;
    // The ambient director (RatwGameAmbient.cpp, Phase 10): exchanges being voiced or spoken, and the model calls
    // made for them in the last hour (world seconds).
    struct AmbientTalk
    {
        std::uint64_t id = 0;
        AmbientPick pick;
        std::deque<std::pair<int, std::string>> lines;     // Still to say: 0 the teller, 1 the listener.
        double nextAt = 0;
        bool voiced = false, generated = false;
        // Where each line still to say came from (beside `lines`; empty for a model's or authored lines), the route,
        // and what has been said: for the transcripts and --log-talk-words (doc 84 §15), never for choosing.
        std::deque<talk::LineInfo> info;
        std::vector<std::string> chain;
        std::string route, ended;
        int spoken = 0, written = 0;
        // Doc 84 §8.2 (Phase 4): a talk the turn engine speaks a beat at a time, each line chosen when it comes due from
        // fresh facts (Game::ambientBeat). `engine` false: its lines were written whole (a model's, a library without
        // moves.json, a reaction), as before.
        bool engine = false, finished = false;
        talk::Conversation conv;
        std::vector<std::string> people;            // The teller, the listener, and one who joined (§8.9)
        // The queries it is asked from (§8.2, B1): the talk's start's, a and b the teller and the listener, with the topic's
        // facts fixed (prices at its hearer's list: doc 79, 11), and one for each other two it has had (a joiner's), by
        // "a|b". Person facts are worked out again every 30 s (`fresh`); the moment, the bonds and what is remembered
        // every line.
        std::map<std::string, talk::Query> queries;
        std::map<std::string, double> fresh;         // When each one's person facts were last worked out
        std::map<std::string, std::string> knew;     // Who held the topic's claim before it began (yes, no): `knows`
        std::set<std::string> fights;                // Fights in the place when it began (a new one breaks it off)
        bool rainAtStart = false, gist = false, marked = false;
        std::size_t effectsDone = 0, chainDone = 0;
        std::optional<talk::SaidLine> due;           // The first line, chosen as it began (said when it comes due)
        // Phase 5 (§8.5, §8.7): the director's agenda for the two (what the talk may turn to; Conversation::agenda's
        // items index it), the topic it is on (-1: the first), what it covered (topic, what about), and what the ledger's
        // note of it will keep (tags kept, entries told once a listener, claims passed).
        std::vector<AmbientTopic> agenda;
        int agendaAt = -1;
        std::string kind;                            // The topic it began on, once it turns ("": it hasn't): Slice 2's review
        std::string teller;                          // Who is telling the topic now (a joiner is told it too)
        std::vector<std::pair<std::string, std::string>> covered;
        std::map<std::string, std::pair<std::string, double>> kept;
        std::vector<std::string> toldEntries, claims;
        // Phase 6 (§8.6): whether each listener had been told a thing before this talk began ("listener|what": the
        // ledger's told set and heard set, asked once each, before anything this talk says is written there).
        std::shared_ptr<std::map<std::string, bool>> toldBefore = std::make_shared<std::map<std::string, bool>>();
    };
    std::shared_ptr<TalkTiming> talkTiming_;
    std::vector<std::string> talkListeners_;            // (setTalkListeners.)
    // A spoken line's words for the voice ledger (Options::logTalkWords): kind "words", never counted as a line said.
    void voicedWords(const char* of, const std::string& npc, const std::string& to, const std::string& text,
                     const talk::LineInfo* info);
    std::vector<AmbientTalk> ambient_;
    std::deque<double> ambientCalls_;
    double exchangeLookIn_ = 0;
    std::uint64_t ambientNext_ = 1;
    std::map<std::string, std::vector<std::string>> commandReceipts_;
    std::map<std::string, std::map<std::string, std::string>> responseReceipts_;
    std::map<std::string, std::string> currentCommands_;
    std::uint64_t sequence_ = 1, revision_ = 0;
    double dmExpiryAccumulator_ = 60;
    bool dmNotified_ = true;
    void watchStoryAlerts(double dt);
    void tellStoryAlert(Connection* c, const std::string& text);
    double storyAlertAccumulator_ = 0;
    int storyAlertsReadable_ = -1;                   // (-1 not asked yet; 0 a database without migration 0072; 1 it has it.)
    std::map<std::string, std::string> storyAlerts_; // (Doc 85, 5.6: key -> words, as last read.)
    std::map<std::string, int> storyAlertsGone_;     // (An alert told that has not been read since: how many readings ago.)
    unsigned snapshotPhase_ = 0;
    double saveSoonIn_ = -1, snapshotAccumulator_ = 0, saveAccumulator_ = 0, snapshotSaveAccumulator_ = 0,
           releaseAccumulator_ = 0, dmAccumulator_ = 0, spawnAccumulator_ = 0, prefetchAccumulator_ = 0, streamLogAccumulator_ = 0;
    std::map<std::string, double> deadSince_, spawnBackoff_;
    PgClient worldDb_;
    // One server per world (RatwGameOwner.cpp): the database lock's own connection, or the save's lock file.
    std::unique_ptr<PgClient> ownerPg_;
    int ownerFile_ = -1;
    double ownerCheck_ = 0;
    static constexpr double OwnerCheckSeconds = 30;
    bool takeOwnership(std::string& problem);
    void keepOwnership(double dt);
    void letGoOfOwnership();
    perf::Meter* meter_ = nullptr;
    std::int64_t loadedBuild_ = 0, pendingBuild_ = 0, pendingRelease_ = 0;   // (A newer build announced; its release, if any.)
    std::map<std::string, std::string> worldFiles_, cellHeaders_;
    std::map<std::string, std::pair<std::string, std::string>> exportCells_;   // A world export's cells: body, seams.
    // The realm's map, whole (RatwRealmMap.h): made once, on a thread of its own, and sent to a client that asks for it
    // (`realmMap`), at most a few times a connection; never in a snapshot.
    void startRealmMap();
    void realmMapCommand(Connection* c);
    std::thread realmThread_;
    std::atomic<bool> realmStop_{false};
    mutable std::mutex realmLock_;
    std::shared_ptr<const std::string> realmJson_;     // The event, once made.
    std::map<std::uint64_t, int> realmSent_;           // How many times each connection has had it.
    double realmSeconds_ = 0;                          // How long it took to make (realmLock_).
    bool realmNoted_ = false;
    std::string liveWorldId_;
    std::unique_ptr<health::Recorder> health_;                         // Server health kept (RatwHealth.h).
    std::unique_ptr<watch::Feed> watch_;                               // The LIVE map's positions (doc 34); a database world only.
    double watchAccumulator_ = 0;
    bool streamedBuild_ = false, releaseAnnounced_ = false, storageReady_ = false;
    int exit_ = -1;
    // Closing for maintenance: seconds of grace left (-1: not closing), the last reminder given, and whether the
    // database's state is due to be read (a notification came, or the minute's check).
    double maintenanceLeft_ = -1, maintenanceReminded_ = 0, maintenanceAccumulator_ = 0;
    bool maintenanceCheck_ = false, hostOnly_ = false;
    void watchMaintenance(double real);
    // The world's server state from admin.server_state: 1 maintenance (and why), 0 running, 2 open only to the host,
    // -1 unreadable.
    int maintenanceState(std::string& why);
    std::mt19937_64 random_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);   // Answers arriving after the game is gone are dropped.

    void note(const char* level, const std::string& text);
    static double now();                                      // Unix seconds.
    static double clock();                                    // Monotonic seconds.
    std::string guid();                                       // 32 lowercase hex digits.

    // Loading the world.
    bool loadFromDatabase(std::string& problem);
    bool loadExport(std::string& problem);
    World::CellSource cellSource();
    bool loadWithLivePeople(World& into, std::string& problem);
    void readNotifications();
    void watchReleases(double dt);
    void applyDmActions(double dt);
    // The staged economy's settings (RatwGameEconomy.cpp): read again for economy.sync (the records Authoring skipped
    // counted), put in force (the rules, the host's overrides, the slider's target and cause), and at start.
    bool readEconomy(EconomySpec& spec, std::size_t& skipped, std::string& problem);
    std::size_t applyEconomySpec(const EconomySpec& spec, bool now);   // (The host's overrides skipped or held: how many.)
    void logEconomyWarnings(const AuthoredRoster& roster);
    void startEconomy();
    void feedWatch(double dt);              // A frame for the LIVE map while a Dungeon Master watches (RatwGameWatch.cpp).
    std::string watchFrame() const;
    void makeResidents(std::size_t most = World::ResidentsAPass);
    void runSpawns(double dt);
    bool spawnTile(const std::string& area, const std::string& tilesJson, int& x, int& y);
    void applyExternalNpcStates();

    // Clients.
    void send(Connection* c, const json::Value& e);
    void system(Connection* c, const std::string& message);
    void lobby(Connection* c, bool ok = true, const std::string& message = {});
    bool enterCharacter(Connection* c, const std::string& actor, const std::string& name, const std::string& developmentId = {});
    void leaveCharacter(Connection* c);
    bool accountCommand(Connection* c, const json::Value& j, const std::string& type);
    void login(Connection* c, const json::Value& j);
    Connection* clientOf(const std::string& entityId) const;

    // The world as each client sees it.
    void stampFrame(Connection* c, json::Value& root, const std::string& cell);
    using SceneFrames = std::map<std::tuple<std::string, int, int>, json::Value>;
    json::Value viewerScene(const std::string& viewer, SceneFrames* batch = nullptr);
    void sendSnapshot(Connection* c, const json::Value* preparedScene = nullptr);
    void sendSnapshots(const std::vector<Connection*>& sending);
    void movementSounds();
    // Speech to everyone who can perceive it. `to`: whom it was meant for (each listener is told, as they can tell).
    // `group`: "party" or "chapter", said to the author's party or Chapter (its members who hear it are told so).
    std::vector<std::string> publish(const std::string& author, const ParsedPost& post, Voice voice, const std::vector<std::string>& to = {},
                                     const std::string& group = {});
    void logEvent(const char* kind, const std::string& actor, const std::string& target = {}, const std::string& detail = {});
    void followTransition(const std::string& id, const std::string& previousCell);

    // NPC conversation.
    // An NPC answers what a player said; `alsoHeard` is what others just answered (several spoken to at once). False
    // if the NPC couldn't take it up at all.
    bool talk(const std::string& npcId, const std::string& playerId, const std::string& heardText, Voice voice = Voice::Speak,
              const SensoryResult* perceived = nullptr, const std::string& alsoHeard = {});
    void consolidate();
    void heed(const std::string& npcId, const std::string& subjectId, bool identified, const mind::Reply& reply);
    void talkNext(const std::string& npcId);
    // Cheaper voices (RatwGameVoice.cpp): the game's own answer to what was said ("" leaves it to a model), a reply
    // spoken and remembered, and a line of the ledger (no words in it: who, what kind, and which route).
    void speakReply(const std::string& npcId, const std::string& subjectId, bool identified, const mind::Reply& reply,
                    const char* route);
    void voiced(const char* kind, const char* route, const std::string& npcId);
    voice::Rules voices_;
    std::ofstream voiceLog_;
    struct Said
    {
        std::string asked, answer, line;
        double at = 0;
    };
    std::map<std::string, Said> lastSaid_;                    // "npc|player": the last the game answered itself.
    std::set<std::string> voicedIncidents_;                   // Incidents an exchange was written live for.
    double polishOffUntil_ = 0;
    std::uint64_t voiceSeed_ = 0;
    // The talk library (doc 62), and what each player character has heard of it (newest last, bounded).
    talk::Library talk_;
    struct Heard
    {
        std::deque<std::string> order;
        std::set<std::string> ids;
        void add(const std::string& id)
        {
            if (!ids.insert(id).second)
                return;
            order.push_back(id);
            while (order.size() > 3000)
            {
                ids.erase(order.front());
                order.pop_front();
            }
        }
    };
    std::map<std::string, Heard> scenesHeard_;
    // What the talk library's rules remembered (doc 62, phase 4), by owner ("person:<id>", "pair:<a>|<b>" sorted,
    // "town:<region>"): key -> its value and until when (a calendar day; -1 for good). At most 32 an owner, the
    // soonest to go dropped first; expired when read. Saved with what players have heard.
    struct TalkMemo
    {
        std::string value;
        double until = -1;
    };
    std::map<std::string, std::map<std::string, TalkMemo>> talkMemory_;
    // The cooldowns and onces ("said:<entry>", by the same owners), a store of their own that no cap evicts: in the
    // 32-entry memory, busy speakers' short markers pushed them out early (doc 84 §8.7, defect 6). Until when (a calendar
    // day; -1 for good). Saved beside the memory, in the same shape.
    std::map<std::string, std::map<std::string, double>> talkSaid_;
    // How many of each town's residents fish or sail for their work (here.fishers: doc 84 §10.7, the truth of a town's
    // trade lines), worked out once a game day.
    std::map<std::string, int> townFishers_;
    std::int64_t townFishersDay_ = -1;
    int townFishers(const std::string& town);
    // Doc 84 §8.8 (Phase 6): a resident's mood (low, sore, bright, even) and why, from the last days' events; the events
    // that drift stances, looked for once a game day (opinions.json's drift, kept in the talk ledger).
    void talkMood(const Entity& e, talk::Facts& f);
    void talkDrift();
    std::int64_t talkDriftDay_ = -1;
    // A resident's stances (op.<issue>, op_strength.<issue>), kept a game day (a joiner's stake: §8.9, B1).
    const talk::Facts& stancesOf(const Entity& e);
    std::map<std::string, talk::Facts> stances_;
    std::int64_t stancesDay_ = -1;
    // A resident's stances, likes and dislikes as talkSpeaker gives them, worked out once a game day (and again when the
    // day's drift has been looked for): §16, B1.
    struct TalkDaily
    {
        std::int64_t day = -1;
        talk::Facts facts;
    };
    std::map<std::string, TalkDaily> talkDaily_;
    void talkRemember(const std::vector<talk::Effect>& effects);
    void talkSlots(const Entity& e, const Position* post, const ResidentSpec* spec, talk::Facts& f);   // (Doc 84 §11.)
    // Each resident's voice, from live.npc_voice (doc 62, phase 6): over what is worked out of them, where set.
    struct NpcVoice
    {
        std::string from, accent, quarter, quirk, persona;
        std::map<std::string, std::string> traits;
        std::string mantle;                         // The mantle they wear (doc 84: live.npc_voice.mantle_id, not released)
    };
    std::map<std::string, NpcVoice> npcVoice_;
    std::map<std::string, std::deque<RegardEntry>> regardLedger_;     // "holder|other" (saved with talk memory).
    struct RegardBudget
    {
        std::int64_t window = -1;
        double used[5] = {0, 0, 0, 0, 0};
    };
    std::map<std::string, RegardBudget> regardBudget_;                  // "holder|other|source" (not saved).
    std::set<std::string> voiceLayers_, voiceRules_;   // Residents with their own grammar, their own rules, loaded.
    // People residents know of who aren't in the game yet (live.figures, doc 62 decision 8).
    struct Figure
    {
        std::string id, name, title, role, knownIn, about, npc;
    };
    std::vector<Figure> figures_;
    // The voices, dialects and figures from the world database, at start and on the DM's voice.sync.
    void loadVoices();
    // Doc 84 Phase 9 (§9.4): the mantles worn by living residents, in one batch: from the rows (live.mantles and
    // live.mantle_lines, bound by live.npc_voice: `bindings`, resident -> mantle) or from Options::mantlesFrom. A mantle
    // that fails is skipped and logged (RATW_MANTLE refused), its wearer speaking from the library.
    void loadMantles(const std::map<std::string, std::string>& bindings);
    // One mantle's text from its rows (any state; "" if there is none), and its state.
    std::string mantleRows(const std::string& id, std::string& state, int& revision);
    void voicesChanged();                           // (The society's quarters, honesty and origins from npcVoice_.)
    std::map<std::string, std::string> mantleOf_;   // Resident -> the mantle they wear, loaded
    std::map<std::string, std::string> mantleFiles_;   // Mantle -> its file (Options::mantlesFrom)
    bool mantleTables_ = false;                     // The world database has live.mantles (migration 0066)
    // Doc 84 Phase 10 (§12, §17.7): every ready mantle's card goes to the society (its pools), with the rules (rest days,
    // fallbacks, the name pools under Data/Talk/names). A database world's bindings as live.npc_voice holds them (read by
    // loadVoices) are the ledger's truth; syncMantleLedger puts them, or an export's written_for bindings, into the
    // society's ledger after the checkpoint is read, and works out who wears what from it. tendMantles (every tick, from
    // makeResidents) writes what the society decided: releases at death, bindings at arrival, births with none; and
    // logs the pools' health once a game day.
    struct RowBinding
    {
        std::string mantle, how;
        double bound = 0, released = -1;
    };
    std::map<std::string, RowBinding> rowBindings_;
    std::vector<PoolMantle> mantlePoolCards_;
    bool mantleRulesLoaded_ = false;
    std::int64_t mantlePoolDay_ = -1;
    void loadMantleRules();
    void syncMantleLedger();
    void tendMantles();
    // A wearer's binding put to work: their mantle worn (mantleOf_), a newborn's voice from the ledger (a world from
    // files), their re-drawn marks as their own words (p_ layer; a database world writes them to their voice row).
    void wearBinding(const std::string& npc);
    std::map<std::string, std::string> drawMarks(const std::string& mantle, const std::string& bank, const std::string& wearer);
    bool writeBinding(const std::string& npc, const MantleBinding& b, std::string& problem);
    bool mantleRows() const;                        // A world whose bindings are live.npc_voice rows the game writes
    std::string talkDir_;                           // Data/Talk, as the library was read from
    // Where each home opens onto a street (its building's door, through any stairs), for neighbours (doc 62, decision
    // 8): kept until the doors change.
    std::map<std::string, std::pair<std::string, Vec2>> entrances_;
    std::size_t entranceDoors_ = 0;
    std::pair<std::string, Vec2> entranceOf(const std::string& cell);
    // A resident's neighbours: the same building first, then the nearest households on the same street (five at most).
    std::vector<std::string> neighboursOf(const std::string& id);
    // Their people by role, for talk: spouse, child, mother, father, neighbour, shopkeeper, priest, leader (IDs).
    std::map<std::string, std::string> peopleOf(const std::string& id);
    // Both kept a while (talkPeopleFresh: 30 world seconds, the same doors; doc 84 §16, B1); worked out afresh by the Now forms.
    std::map<std::string, std::string> peopleNow(const std::string& id);
    std::vector<std::string> neighboursNow(const std::string& id);
    void talkPeopleFresh();
    std::map<std::string, std::map<std::string, std::string>> peopleMemo_;
    std::map<std::string, std::vector<std::string>> neighboursMemo_;
    double peopleMemoAt_ = -1;
    std::size_t peopleMemoDoors_ = 0;
    // A third party for a line that binds x (doc 84 §7.1, Phase 2): `who`'s facts as a speaker's, and how `speaker` feels
    // about them (affinity, disposition). False if they're not here to speak of.
    bool talkThird(const std::string& speaker, const std::string& who, talk::Facts& out);
    // An owner's memories as facts: "mem.<key>" (and "said:<id>") with `prefix` before them ("", "pair.", "world.").
    void talkRecall(const std::string& owner, const std::string& prefix, talk::Facts& into);
    // Uploaded portraits (RatwGameArtwork.cpp; doc 29, phase 9): where they are kept, every record, uploads under way.
    std::unique_ptr<art::Store> artwork_;
    std::map<std::string, art::Meta> artworkMeta_;
    struct Upload
    {
        std::string id, character;
        std::vector<unsigned char> data;
        int parts = 0, received = 0;
        double startedAt = 0;
    };
    std::map<std::uint64_t, Upload> uploads_;
    bool artworkCommand(Connection* c, const json::Value& j, const std::string& type);
    std::string artworkOwner(const Connection* c) const;
    bool ownsCharacter(const Connection* c, const std::string& character) const;
    const art::Meta* portraitOf(const std::string& character) const;
    // The portrait `viewer` may see of `character` ("" for none): approved, or their own.
    std::string visiblePortrait(const std::string& character, const std::string& viewer) const;
    // Who said a line, on that listener's copy (the user's notes, 2026-11-14): the speaker's id and look (and portrait),
    // so the story puts its own face beside it, only while the listener is shown the speaker (World::shown, doc 80) or
    // is the speaker; otherwise (an unseen sneaker, one off its screen, a voice through a wall) nothing. Clears them
    // when not, so one event reused for several listeners never carries another's. `identifiable` false (a voice the
    // listener can't put to a wolf, doc 32) clears them too. The client's speech bubble reads the same `speakerId`.
    void addSpeaker(json::Value& line, const std::string& listener, const std::string& speaker, bool identifiable = true) const;
    // Armour and weapons someone has on, for the cards' little dolls (doc 35): [{place, name, weapon?, protect?}].
    json::Value gearView(const Entity& e) const;
    std::map<std::string, std::deque<std::string>> recentScenes_;   // By cell: scenes said there lately.
    // Doc 84 §8.12.3 (Phase 6, the collision filter): by cell, the last hour's lines said there (when, who, the words).
    std::map<std::string, std::deque<std::tuple<double, std::string, std::size_t>>> recentWords_;   // (The words' hash.)
    std::map<std::string, double> barkLast_;                         // By cell: when someone last called out there.
    double barkLookIn_ = 0;
    void barks(double dt);
    // Residents reacting (doc 62, phase 4): to a fight, being struck, a theft, rain starting, a customer walking into
    // their shop, a friend passing. What was seen last look, and when each place last reacted to each kind of thing.
    double reactLookIn_ = 0, reactIncidentTime_ = -1;
    std::map<std::string, double> reactLast_;
    std::map<std::string, Weather> reactWeather_;          // By watched cell.
    std::map<std::string, std::string> reactPlayerCell_;   // By player character.
    std::map<std::string, double> reactHurt_;              // By NPC in a fight.
    void reactions(double dt);
    // Restday sermons (doc 42, Phase 6): a preacher at the pulpit speaks this week's sermon, a line a minute, while a
    // player is in the church to hear it.
    struct SermonState
    {
        std::string sermon;
        std::size_t line = 0;
        double nextAt = 0;
        std::int64_t day = -1;
    };
    std::map<std::string, SermonState> sermons_;   // By preacher.
    double sermonLookIn_ = 0;
    void sermons(double dt);
    // The players in a cell who can hear `speaker` say something (for the heard lists).
    std::vector<std::string> hearersOf(const std::string& speaker) const;
    // Talk (doc 62): a resident as the library sees them, and something said for the query by `speaker`, never what
    // was said at `where` lately (the last `keep`); those who hear it remember it if `remember`.
    talk::Speaker talkSpeaker(const Entity& e);
    // How a resident speaks, for the model (doc 62, phase 5): talk::Library::voiceCard of them.
    std::string voiceCardOf(const std::string& id);
    // The two's facts (RatwGameTalk.cpp): pair.band, pair.kin, pair.boss...
    void talkPair(const std::string& a, const std::string& b, talk::Facts& facts);
    // The part of it a talk moves (a's bond to b: affinity, trust... and pair.disposition), asked again every line.
    void talkBond(const std::string& a, const std::string& b, talk::Facts& facts);
    // An exchange's context for the Mind, and its query for the talk library (the topic's facts, and the Mind's words).
    mind::ExchangeContext exchangeContext(const AmbientPick& pick);
    talk::Query exchangeQuery(const AmbientPick& pick, const mind::ExchangeContext& context);
    talk::Said talkPick(const talk::Query& q, const std::string& speaker, const std::string& where, std::size_t keep,
                        std::uint64_t seed, bool remember);
    // The per-beat director (doc 84 §8.2-8.10, Phase 4; RatwGameAmbient.cpp). ambientBegin: a talk's first line, from
    // the engine (or the authored lines, which it then carries on). ambientBeat: the next line when it is due (an
    // interruption's break first, then a third voice joining, then the engine's next), or none. ambientSaid: what a line
    // said changes (what it remembers, its moves' effects on regard, the claims it passes on or denies, who heard it).
    // ambientFinish: what the talk changes as a whole when it ends (familiarity, a curt ending's cost, a thread kept).
    bool ambientBegin(AmbientTalk& t, const talk::Query& q, const mind::ExchangeContext& context, std::uint64_t seed);
    std::optional<talk::SaidLine> ambientBeat(AmbientTalk& t);
    void ambientSaid(AmbientTalk& t, const talk::SaidLine& line);
    void ambientFinish(AmbientTalk& t, const std::string& reason);
    // The query for `speaker` speaking to `to` (indices into t.people), as Library::next asks it: fresh moment, bonds and
    // memory over facts kept for the talk (§8.2).
    talk::Query talkBeat(AmbientTalk& t, int speaker, int to);
    talk::Freshness talkFreshness(const AmbientTalk& t, int speaker) const;
    // A third voice (§8.9): one idle near both with a stake in what was said, who joins if a line fits.
    std::optional<talk::SaidLine> joiners(AmbientTalk& t, const talk::Freshness& fresh);
    // What breaks a talk off now (§8.10: "rain", "fight", "called"), and who says so; "" for nothing.
    std::string interruption(const AmbientTalk& t, int& who) const;
    // §8.6: the topic's claim as one in the talk holds it, if they do (its confidence, and from whom they had it).
    const Belief* claimHeld(const AmbientTalk& t, const std::string& who) const;
    // Whether talk may name the topic's claim as a thing one knows (a claim passed on: gossip, a camp, a deed).
    static bool claimTopic(const AmbientPick& pick) { return pick.topic.passes && !pick.topic.subject.empty() && !pick.topic.claim.empty(); }
    static bool toldTopic(const AmbientPick& pick);
    // Doc 84 §8.5, §8.7 (Phase 5). The topic's own facts (topic.*, the Mind's words: exchangeQuery's), for an agenda item.
    talk::Facts exchangeFacts(const AmbientPick& pick, const mind::ExchangeContext& context);
    // The context's words only (the subject's name as the teller knows them, the claim, the news, the day's remark): what
    // exchangeFacts needs, without the personas.
    mind::ExchangeContext exchangeWords(const AmbientPick& pick);
    // The talk ledger's facts for the two (pair.last_talk, pair.thread, pair.talked.<topic>, pair.was.<k>, kept_invite;
    // each one's was.<k>, told_me, promised): what is remembered, asked again every line.
    void talkLedgerFacts(const std::string& a, const std::string& b, talk::Query& q);
    // Each one's people by name (spouse, child...) left out where they are the one spoken to.
    static void notEachOthers(talk::Query& q);
    // A topic a talk takes up (its first, or one turned to): the place's day and the told set know it.
    void ambientTopicBegun(AmbientTalk& t, const std::string& speaker);
    // The ledger's note of a talk as it ends.
    void ambientNote(AmbientTalk& t, const std::string& reason);
    // Invitations kept or missed, promises let lapse (each look).
    void talkPledges();
    // A resident's favourite topics (topics.json's favourites, by their traits and trade; once a game day).
    std::vector<std::string> talkFavourites(const std::string& id);
    std::vector<std::string> talkCovers(const std::string& id) const;   // (Doc 84 §43: what their mantle has scenes of.)
    std::map<std::string, std::vector<std::string>> favourites_;
    std::int64_t favouritesDay_ = -1;

    // Saving.
    void saveSoon();
    void saveSoon(double seconds);                  // (Sooner than SaveSoonSeconds, if asked sooner: doc 85, Phase 7.)
    void autosave();
    bool snapshotBusy();                            // (A forked snapshot is still being written.)
    bool storyLive() const;                         // (A world story of the story runner is running.)
    void flushStoryEvents(double real);             // (Doc 85, Phase 7: the events to the log between saves.)
    double storyEventsAccumulator_ = 0;
    // Doc 85, Phase 8 (RatwGameStoryFacts.cpp): what the live world stories watch (the union of their watch lists, sent
    // with each story.phase), the world's facts written with every write of the events while one asks for them
    // (game.story_facts), and the watched events: the calendar's and the weather's, a region's count of story wolves.
    struct StoryWatch
    {
        std::set<std::string> sections, items, factions, towns, residents, cells, events;
        std::set<std::pair<std::string, std::string>> relations;
        // Doc 85, Phase 10: what "near resident", "purse crossed" and "standing crossed" look at (the residents, the purses
        // and amounts, the factions and numbers the stories' triggers name).
        std::set<std::string> near;
        std::set<std::pair<std::string, std::int64_t>> purses, standing;
        std::set<std::string> purseFacts;           // Doc 86, M2: the purses whose pennies the facts report.
        bool weatherWhereWolves = false;
        bool facts() const { return !sections.empty(); }
    };
    StoryWatch storyWatch_;
    void refreshStoryWatch();
    void handEventsToStore();                       // The world's events (and, while watched, its facts) to the store.
    void storyWatchTick(double real);
    void landmarkTick(double real);
    void discoverLandmark(Connection* c, Entity& player, const Landmark& lm, bool shareWithParty = true);
    void sharePoiActionWithParty(const Entity& actor, const Landmark& lm, const std::string& eventKind,
                                 const std::string& verbLabel, const std::string& body);
    bool leaveTrailMark(Connection* c, Entity& player, const std::string& rawNote, std::string& feedbackMsg);
    Result wardenCommand(Connection* c, const std::string& verb, const std::string& target);
    Result caseCommand(Connection* c, const std::string& verb, const std::string& target);
    std::vector<std::string> partyMemberIds(const std::string& id) const;
    double storyWatchAccumulator_ = 0, storyWeatherAccumulator_ = 0;
    int storyHour_ = -1;
    std::int64_t storyDay_ = -1;
    std::string storyPeriod_, storySeason_, storyMoon_;   // (Doc 86, J4: the moon's quarter last seen.)
  public:
    static const char* moonQuarter(double phase);         // new, waxing, full or waning (Doc 86, J4).
  private:
    std::map<std::string, std::string> storyWeather_;             // Place -> the weather last seen there.
    // Doc 85, Phase 10 (RatwGameStoryFacts.cpp, storyWorldWatch): the events Phase 8 left, each looked for only while a live
    // story listens. What each was last seen as; a first look makes no event.
    void storyWorldWatch(double real);
    double storyNearAccumulator_ = 0, storyWatchedAccumulator_ = 0;
    std::map<std::string, std::set<std::string>> storyNear_;      // Wolf -> the watched residents within three tiles.
    std::map<std::string, std::int64_t> storyPurses_;             // Purse -> what it held.
    std::map<std::string, double> storyStanding_;                 // "wolf|faction" -> their standing.
    std::map<std::string, std::pair<std::string, double>> storyRelations_;   // "a>b" -> the stance and disposition.
    std::map<std::string, std::string> storyMantles_;             // Resident -> the mantle they wore.
    bool storyRelationsSeen_ = false, storyMantlesSeen_ = false;
    std::string storyPurseAccount(const std::string& purse) const;   // A reward's purse (town:<id>...) as the account it is.
  public:
    // Doc 86, M3: House purses (house:<faction>, the account purse:<faction>), each filled once a game day by a share of
    // its businesses' tills (the posts whose work place the House claims): HouseShare percent of what a till holds over
    // HouseTillFloat, the purse holding at most HousePurseMost. Behind the world switch storyHousePurses (off: no money
    // moves and a house: purse pays nothing), set by the owner's story.house_purses on|off and kept in the checkpoint.
    static constexpr std::int64_t HouseShare = 10, HouseTillFloat = 80, HousePurseMost = 2500;
    bool storyHousePurses() const { return storyHousePurses_; }
    std::string housePurseFaction(const std::string& purse) const;   // house:<x> -> the House's faction id ("" none).
  private:
    bool storyHousePurses_ = false;
    std::int64_t housePurseDay_ = -1;               // (Saved: the game day the Houses last took their share.)
    std::int64_t storyTopicsDay_ = -1;              // (Doc 86, T6: the story topic looked at again once a game day.)
    void tendHousePurses();
  public:
    // Doc 86, C1b: a story's words with the name tokens its engines put in ({@w:<wolf>}, {@r:<resident>}, {@p:<place>},
    // {@i:<item>}, {@f:<faction>}) made names, cut at `limit` characters on a word boundary (RatwGameStorylines.cpp).
    std::string fillStoryNames(const std::string& text, std::size_t limit) const;
  private:
    json::Value fillQuestWords(const json::Value& v, const char* key, std::size_t limit) const;
    std::map<std::string, std::map<std::string, std::set<std::string>>> storyOccupants_;   // Run -> region -> its wolves inside.
    void storyRegionCrossed(const std::string& run, const std::string& region, const std::string& wolf, bool inside,
                            const std::string& cell, int x, int y);
    void recountStoryRegions(const std::string& run);
    void storyArrivedInside(const std::string& wolf);   // (Signing in inside a region counts: region entered.)
    void storyLeftWorld(const std::string& wolf);
    std::map<std::string, std::map<std::string, int>> storyReputation_;   // Town -> wolf -> liked less disliked.
    double storyReputationAt_ = -1e9;
    // A scene's request to the Mind waits until the save that consumed it is stored (never dispatched twice after a crash).
    struct SceneRequest
    {
        std::uint64_t revision;
        std::string run, instance, beat;
        json::Value context;
    };
    std::vector<SceneRequest> sceneRequestsAfterSave_;
    void dispatchSceneRequests();
    DbStore::Build capture();

    // ------------------------------------------------------------------ The journal and snapshots (RatwGameJournal.cpp)
    // What a valuable command may have changed: what the journal compares and records.
    enum Valuable : unsigned
    {
        Economy = 1,       // Purses, stock, the economy's ledger and counters.
        Careers = 2,       // Who holds and learns each position.
        Roads = 4,         // Caravans, camps and contracts.
        Crime = 8,         // Incidents, warrants, custody.
        Companions = 16,   // Who travels with whom.
        Accounts = 32,     // Sign-in accounts and the characters they own.
        StoryBook = 128,   // Story phase and its DM action receipt commit together.
        Character = 64,    // The character itself.
    };
    // Journals what a valuable command changed (or, with no journal, saves whole and waits, as before). Replies to
    // the command's client wait for the record to be written.
    void record(unsigned what, const std::string& character = {});
    void recordCharacters(unsigned what, const std::vector<std::string>& characters);
    Result applyStoryArea(const std::string& kind, const std::string& run, const json::Value& payload);
    Result applyStoryReward(const std::string& kind, const std::string& wolf, const json::Value& payload);
    Result applyStoryTell(const std::string& run, const json::Value& payload);   // (Doc 85, Phase 2: "Tell the wolves".)
    // Doc 85, Phase 9 (RatwGameStoryWorld.cpp): a world story's new world effects, each the order of its own name with the
    // run and its visit in the payload; what the game undoes when the run ends kept with the story (Storyline::held).
    static bool storyWorldOrder(const std::string& kind);
    Result applyStoryWorld(const std::string& kind, const std::string& target, const json::Value& payload);
    void endStoryWorld(storylines::Storyline& story);   // Undoes what the story's world effects left (a run that ends).
    void refreshStoryDoors();                           // The doors live stories hold open to wolves, told to the world.
    void tickStoryWorld(double dt);                     // Holds kept, locks kept, the weather and markers run out.
    std::set<std::string> storiesHolding_;              // Live world stories with something held (refreshStoryWatch).
    double storyWorldAccumulator_ = 0;
    bool heldByAnotherStory(const std::string& npc, const std::string& run) const;
    // Doc 86, C10: a story's foe made (again, after a restart) from what the story keeps of it (its held.foes entry).
    Result storyFoeFrom(storylines::Storyline& story, const std::string& camp, const json::Value& kept);
    void noteStoryHeld(const json::Value& payload, const char* key, const std::string& id);   // (A stranger.)
    // Doc 86, C15: a mantle a story binds is kept with it as {npc: the mantle they wore before, or ""} (held.mantles; how it
    // was bound in held.mantleHow), and given back when the story ends or lays it down itself (putBackMantle).
    // After review: with what it bound (held.mantleBound), put back only while they still wear it; a later story's binding
    // over it takes the "before" on (handOnStoryMantle).
    void noteStoryMantle(const json::Value& payload, const std::string& npc, const std::string& before, const std::string& how,
                         const std::string& bound);
    Result putBackMantle(const std::string& npc, const std::string& before, const std::string& how, const std::string& bound = {});
    bool storyBoundMantle(const json::Value& payload, const std::string& npc, std::string& before, std::string& how, std::string& bound);
    bool handOnStoryMantle(const std::string& run, const std::string& npc, const std::string& before, const std::string& how,
                           const std::string& bound);
    // Doc 86, Phase 1b (RatwGameStoryWorld.cpp): residents a story spares from old age or protects for a while (C11), and
    // what residents remember and come to believe from a story (C8, T7).
    std::map<std::string, std::map<std::string, std::set<std::string>>> storyHolds_;   // kind -> npc -> owners
    std::map<std::string, std::map<std::string, StoryMemo>> storyMemory_;              // owner -> key -> memo
    double storyMemoryWarnedDay_ = -1;
    Result applyStoryHold(const std::string& kind, const std::string& npc, const json::Value& payload);
    Result applyStoryTalk(const std::string& kind, const std::string& target, const json::Value& payload);
    // Doc 86, T6: the director's `story` topic is live in the world while a live story has a realm key remembered (C8,
    // talk.remember scope realm): one topic for each key's prefix (nh for nh_stage), given only when the talk library has
    // scenes for talk.story. Worked out again whenever a story's talk memory changes, a run ends and at a load.
    void storyTopicsChanged();
    // Doc 86, Phase 3 (RatwGameStoryWorld.cpp): a wolf named by a title (C4), a resident's words for one wolf the next time it
    // opens their window (C5), and a rumour put to rest (J8).
    std::map<std::string, std::map<std::string, StoryGreet>> storyGreets_;             // npc -> wolf -> greeting
    std::map<std::string, StorySentence> storySentences_;                               // npc -> sentence (doc 86, L4)
    Result applyStorySentence(const storylines::Storyline& story, const std::string& npc, const json::Value& payload);
    void tendSentences();                           // Each held where sentenced (again after a restart); served at the end.
    Result applyStoryThanks(const std::string& kind, const std::string& target, const json::Value& payload);
    // Doc 86, J3 (RatwGameSocial.cpp): a story's closure quest done by a wolf counts as a finished Story (the Quickening's
    // closedStories): one receipt a quest, at most standing().storyQuestClosuresMost from one story's program id.
    Result storyClosure(const std::string& wolf, const json::Value& payload);
    // Doc 86, Phase 5: a resident a story asks to howl (J5, RatwGameHowl.cpp); an animal a story stages for the next hunt
    // begun in one of its regions (L1, RatwGameStoryWorld.cpp: held.hunts), met by the hunt a wolf begins there.
    Result residentHowl(const std::string& npc);
    Result storyHunt(const std::string& wolf);
    // Doc 86, J9 (RatwGameStoryWorld.cpp): the stories' own items. A tagged item.give is checked (storyItemGiven) and, once
    // in the pack, names its item (storyItemHeld: id -> name, saved with the checkpoint and given to items::nameStoryItem,
    // as every name is shown) and, unless kept, lists it in the run's held.tags; endStoryWorld takes every unit of those back from every purse and the ground.
    std::map<std::string, std::string> storyItemNames_;
    Result storyItemGiven(const std::string& wolf, const std::string& item, const json::Value& payload, std::string& name);
    void storyItemHeld(const std::string& item, const json::Value& payload, const std::string& name);
    Result applyStoryWatch(const std::string& run, const json::Value& payload);   // (J6: the watch sent again.)
    std::string takeStoryGreet(const std::string& npc, const std::string& wolf);       // The greeting, once ("" none).
    void dropStoryHolds(const std::string& owner);      // Every hold of "run:<run>" or "campaign:<id>" let go.
    void sparedChanged();                               // Tells the world whom old age passes by.
    void storyRecall(const std::string& owner, const std::string& prefix, talk::Facts& into);
    void storyTalkSave(json::Value& root) const;
    void storyTalkLoad(const json::Value& saved);
    void storyGreetsSave(json::Value& root) const;
    void storyGreetsLoad(const json::Value& saved);
    // An order a story sends that the DM's own tools send too, with the story's way of naming what it acts on: a town's
    // project of a kind, a wolf's deed in its words, a wolf's personal quest from a template ("" when none is found).
    std::string storyProject(const std::string& town, const std::string& kind) const;
    std::string storyDeed(const std::string& wolf, const std::string& detail) const;
    std::string storyStoryline(const std::string& wolf, const std::string& templateId) const;
    json::Value storyJournalExtras(const storylines::Storyline& s, const std::string& viewer) const;   // notes, pings
    // The journal's view of what was last recorded, to find what changed since.
    struct Shadow
    {
        bool primed = false;
        std::map<std::string, EconomyAccount> accounts;
        std::vector<std::int64_t> economy;          // Its counters, in a fixed order.
        std::uint64_t ledgerLast = 0;
        std::size_t ledgerSize = 0;
        std::map<std::string, PositionState> positions;
        std::string roads, crime, companions, signIns;
        std::string board;                          // The Market Board (doc 79, Phase 1), as last journalled.
        std::string committed;                      // (Its committed departures alone: with the roads, doc 79 Phase 4.)
        std::string roadSteps;                      // (The roads less each wagon's place: checkpoint::roadSteps.)
        std::string notices;                        // The boards' notices (boardNotices), as last journalled.
        StagedState staged;                         // (Doc 79: all but the tallies and welcomes, which go by holder.)
    };
    void prime(Shadow& shadow) const;
    // As a checkpoint is taken: what world ticks moved since the last record (the accounts; the Board, its committed
    // departures and the roads; the staged economy's escrow sources, holds and bands) is journalled, and the checkpoint
    // covers the record. The store holds the checkpoint before until this one lands, and the journal is true over
    // either (doc 79, Phase 4, third repair).
    void journalCheckpoint();
    // After a restore: the accounts whose quarantined goods it moved (doc 79, 14), journalled whole with their quarantine.
    void journalRestored();
    std::uint64_t journalSeq_ = 0;
    Shadow shadow_;
    // Replies held for a command whose record isn't written yet: released by releaseCommitted() in each tick.
    Connection* holding_ = nullptr;
    std::vector<std::string> held_;
    std::uint64_t heldFor_ = 0;
    struct Waiting
    {
        Connection* c;
        std::uint64_t seq;
        std::string event;
    };
    std::deque<Waiting> waiting_;
    // The DM's economy acts applied (doc 79, Phase 9's first repair): by dm.actions id, saved in the checkpoint and set by
    // each act's journal record; and the dm.actions rows told "applied" only once their record is committed.
    json::Value dmActs_ = json::Value::object();
    int economyManifestFunction_ = -1;               // (live.economy_manifest there: -1 not yet asked; readEconomy.)
    std::string actingFor_;                         // (The dm.actions id record() writes into dmActs, while an act is applied.)
    struct DmStatus
    {
        std::string id, status, result;
        std::uint64_t seq;
    };
    std::vector<DmStatus> dmStatusWaiting_;
    bool journalDirector_ = false;                   // (The operator bridge's state in the next record: its commit.)
    bool dmActsAnswered_ = false;                    // (The restart's rows answered from dmActs: once, before any expiry.)
    void releaseDmStatuses();
    void keepDmAct(const std::string& id, json::Value act);   // (Into dmActs_, the oldest dropped past DmActsKept.)
    static constexpr std::size_t DmActsKept = 64;
    void beginHolding(Connection* c);
    void endHolding();
    void releaseCommitted();
    bool journalFailing_ = false;
    // A forked snapshot under way, and the ones handed to the store whose journal records can go once stored.
    int snapshotChild_ = -1;
    std::uint64_t snapshotJournal_ = 0, snapshotRevision_ = 0;
    std::string snapshotDocument_, snapshotStates_;
    int forkFailures_ = 0;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> trimWhenStored_;   // (revision, journal seq)
    bool forkSnapshot();
    void reapSnapshot(bool wait);
    void trimStored();
    void syncCharacters();
    bool replayJournal(json::Value& document, std::string& problem);
    void load(const std::string& payload);
};
} // namespace ratw::game
