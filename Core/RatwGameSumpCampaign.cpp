// Sump Syndicate Campaign: "The Velvet Noose" (Acts I–IV + Underworld Sidequests).
// Runs natively inside Game so every player on both live Postgres servers and standalone/browser preview
// worlds experiences the complete expressive-cutscene campaign with persistent choices, dynamic World Map
// markers, private party-shared instanced showdowns, ally-backed tactical fights, and clean rewards.
#include "RatwGame.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace ratw::game
{
namespace
{
constexpr double TwoPi = 6.28318530717958647692;

Appearance campaignWolfLook(const std::string& seed, bool watchUniform = false, bool noble = false,
                            const char* forceSex = nullptr)
{
    const auto h = std::hash<std::string>{}(seed);
    Appearance a;
    a.sex = forceSex ? forceSex : ((h % 2 == 0) ? "male" : "female");
    a.build = noble ? "large" : (watchUniform ? "medium" : ((h % 3 == 0) ? "small" : "medium"));
    if (noble)
    {
        a.fur.shades = {"silver", "ash", "dove", "snow", "ivory"};
        a.fur.coat = {"ash", "silver", "ivory"};
        a.fur.eyes = "amber";
    }
    else if (watchUniform)
    {
        a.fur.shades = {"slate", "pewter", "flint", "cloud", "mist"};
        a.fur.coat = {"flint", "slate", "mist"};
        a.fur.eyes = "amber";
    }
    else
    {
        a.fur.shades = {"soot", "bark", "umber", "ash", "oat"};
        a.fur.coat = {"bark", "umber", "ash"};
        a.fur.eyes = "hazel";
    }
    a.fur.claws = "straw";
    return a;
}

double turnAngle(double cur, double target, double maxStep)
{
    const double diff = std::remainder(target - cur, TwoPi);
    if (std::abs(diff) <= maxStep)
        return target;
    return cur + (diff > 0.0 ? maxStep : -maxStep);
}

bool walkNpcToward(World& world, Entity& e, Vec2 goal, double speed, double dt)
{
    const double dx = goal.x - e.position.x, dy = goal.y - e.position.y;
    const double dist = std::hypot(dx, dy);
    if (dist <= 0.25)
    {
        e.velocity = {};
        return true;
    }
    const double step = std::min(dist, speed * dt);
    const double nx = e.position.x + (dx / dist) * step;
    const double ny = e.position.y + (dy / dist) * step;
    if (const auto* c = world.cell(e.cellId))
    {
        const auto* t = c->tile(int(std::floor(nx)), int(std::floor(ny)));
        if (!t || t->solid)
        {
            e.velocity = {};
            return true; // Stop cleanly before solid desks/pillars rather than clipping through them!
        }
    }
    e.position.x = nx;
    e.position.y = ny;
    e.facing = turnAngle(e.facing, std::atan2(dy, dx), dt * 6.5);
    e.velocity = {(dx / dist) * speed, (dy / dist) * speed};
    return dist <= step + 0.1;
}

void sRepositionFoesNear(World& world, const Entity& player, const std::vector<std::string>& foeIds)
{
    int i = 0;
    for (const auto& fid : foeIds)
    {
        auto* f = world.entity(fid);
        if (!f) continue;
        Vec2 want{player.position.x + 2.2, player.position.y + (i == 0 ? -0.6 : 0.9)}, spot{};
        if (world.findWalkableNear(player.cellId, want, spot))
            f->position = spot;
        f->cellId = player.cellId;
        f->facing = std::atan2(player.position.y - f->position.y, player.position.x - f->position.x);
        ++i;
    }
}

std::string choiceOf(const storylines::Storyline* q, const char* key, const std::string& fallback = {})
{
    if (!q || !q->choices.isObject())
        return fallback;
    const auto s = q->choices.string(key);
    return s.empty() ? fallback : s;
}

void setChoice(storylines::Storyline& q, const char* key, const std::string& value)
{
    if (!q.choices.isObject())
        q.choices = json::Value::object();
    q.choices.set(key, value);
}

int sumpActOf(const storylines::Storyline* q)
{
    if (!q || !q->choices.isObject())
        return 0;
    return int(q->choices.number("act", 0));
}

bool obDone(const storylines::Storyline* q, std::size_t idx)
{
    return q && !q->steps.empty() && idx < q->steps[0].objectives.size() && q->steps[0].objectives[idx].done();
}

void markObDone(storylines::Storyline& q, std::size_t idx, const std::string& who, double at)
{
    if (!q.steps.empty() && idx < q.steps[0].objectives.size() && !q.steps[0].objectives[idx].done())
    {
        q.steps[0].objectives[idx].doneAt = at;
        q.steps[0].objectives[idx].doneBy = who;
    }
}

std::string townLabelOf(const std::string& town)
{
    if (town == "ochre")
        return "Ochre Canyon";
    if (town == "fenshore")
        return "Fenshore";
    return "Sunfields";
}

std::string loweredStr(std::string s)
{
    for (char& ch : s)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}
} // namespace

// Resolve an NPC's live outdoor location (or their current building's outdoor entrance door) for World Map markers.
storylines::Marker Game::sumpNpcMarker(const std::string& npcId, const std::string& label, double radius) const
{
    if (const auto* e = world_.entity(npcId))
    {
        if (const auto* c = world_.cell(e->cellId))
        {
            if (c->outdoors)
                return {e->cellId, label, e->position.x, e->position.y, radius};
            for (const auto& [did, d] : world_.doors())
            {
                if (d.targetCell == e->cellId)
                {
                    if (const auto* src = world_.cell(d.cellId); src && src->outdoors)
                        return {d.cellId, label, d.position.x, d.position.y, radius};
                }
            }
            for (const auto& [did, d] : world_.doors())
            {
                if (d.targetCell == e->cellId)
                {
                    for (const auto& [did2, d2] : world_.doors())
                    {
                        if (d2.targetCell == d.cellId)
                        {
                            if (const auto* src2 = world_.cell(d2.cellId); src2 && src2->outdoors)
                                return {d2.cellId, label, d2.position.x, d2.position.y, radius};
                        }
                    }
                }
            }
        }
    }
    return {"w_ridgemere_0_1", label, 210.5, 67.5, radius};
}

storylines::Marker Game::sumpLandmarkMarker(const std::string& lmId, const std::string& label, double radius) const
{
    if (const auto* lm = world_.landmark(lmId))
    {
        if (const auto* c = world_.cell(lm->cellId))
        {
            if (c->outdoors)
                return {lm->cellId, label, lm->x, lm->y, radius};
            for (const auto& [did, d] : world_.doors())
            {
                if (d.targetCell == lm->cellId)
                {
                    if (const auto* src = world_.cell(d.cellId); src && src->outdoors)
                        return {d.cellId, label, d.position.x, d.position.y, radius};
                }
            }
        }
    }
    return {"w_ridgemere_0_1", label, 218.5, 118.5, radius};
}

void Game::awardSumpReward(Connection* c, const std::string& playerId, int standingDelta, const std::string& reason,
                           int copperBonus, const std::string& itemId, const std::string& itemTag,
                           const std::string& itemName, const std::string& titleText)
{
    (void)itemTag;
    if (standingDelta != 0)
    {
        json::Value p = json::Value::object();
        p.add("faction", "sump_syndicate");
        p.add("points", standingDelta);
        p.add("reason", reason);
        applyStoryReward("standing.adjust", playerId, p);
        if (auto* e = world_.entity(playerId))
        {
            e->factionStanding["sump_syndicate"] = std::clamp(e->factionStanding["sump_syndicate"] + double(standingDelta), -100.0, 100.0);
            characters_[playerId] = *e;
            record(Character, playerId);
        }
    }
    if (copperBonus > 0)
    {
        const std::int64_t room = world_.society().faucetRoom(playerId, "rewardsADay");
        const std::int64_t pay = std::min<std::int64_t>(copperBonus, std::max<std::int64_t>(0, room));
        if (pay > 0 && world_.society().shift("treasury", playerId, "", 0, pay, "sump campaign reward"))
            record(Economy, playerId);
    }
    else if (copperBonus < 0)
    {
        const std::int64_t cost = -copperBonus;
        if (const auto* acc = world_.society().account(playerId); acc && acc->cash >= cost)
        {
            if (world_.society().shift(playerId, "treasury", "", 0, cost, "sump campaign expense"))
                record(Economy, playerId);
        }
    }
    if (!itemId.empty())
    {
        if (world_.society().canCreate(playerId, itemId, 1))
        {
            world_.society().create(playerId, itemId, 1, itemName.empty() ? "sump campaign reward" : itemName);
            record(Economy, playerId);
            if (c && !itemName.empty())
                system(c, "Received: " + itemName + ".");
        }
    }
    if (!titleText.empty())
    {
        if (auto* e = world_.entity(playerId))
        {
            const double today = world_.calendarDays();
            StoryTitle t{titleText, "realm", "camp-sump-syndicate", "sump-campaign", today, -1.0};
            auto& list = e->titles;
            auto same = std::find_if(list.begin(), list.end(),
                                     [&](const StoryTitle& o) { return loweredStr(o.title) == loweredStr(titleText); });
            const bool renewed = same != list.end();
            if (renewed)
                *same = t;
            else
                list.push_back(t);
            if (!renewed)
                recordDeed("award", {playerId}, {}, e->cellId, "story", "was named " + titleText, fame::weightOf("notable"));
            characters_[playerId] = *e;
            record(Character, playerId);
        }
    }
    if (c)
        saveSoon();
}

void Game::startSumpCampaignAct(Connection* c, const std::string& playerId, int act, bool announce)
{
    const std::string qId = "sump-campaign-" + playerId;
    auto* existing = storylines_.find(qId);
    if (existing && sumpActOf(existing) >= act && existing->state == "running")
        return;

    storylines::Storyline* q = existing;
    if (!q)
    {
        storylines::Storyline fresh;
        fresh.id = qId;
        fresh.kind = "personal";
        fresh.source = "storykeeper";
        fresh.templateId = "camp-sump-syndicate";
        fresh.owner = playerId;
        fresh.state = "running";
        fresh.began = now();
        fresh.participants[playerId] = {now(), -1};
        fresh.tracking.insert(playerId);
        fresh.choices = json::Value::object();
        storylines_.add(std::move(fresh));
        q = storylines_.find(qId);
    }
    if (!q)
        return;

    q->state = "running";
    q->lastActivity = now();
    q->tracking.insert(playerId);
    if (!q->choices.isObject())
        q->choices = json::Value::object();
    q->choices.set("act", act);
    q->steps.clear();

    storylines::Step st;
    auto addOb = [&](const std::string& line) {
        storylines::Objective ob;
        ob.kind = "told";
        ob.line = line;
        st.objectives.push_back(std::move(ob));
    };

    if (act == 1)
    {
        q->title = "Sump Syndicate — Act I: Dirt Under the Claws";
        q->premise = "Verrick Coalwhisker handed you an open slot on The Knucklebones' slate. Prove your underworld instincts, buy eyes in the Watch, and settle a Wharf spice rivalry.";
        st.title = "Act I: Dirt Under the Claws";
        st.text = "Start small on Verrick's slate: lift a snooty merchant's signet ring at The Heights Bell-Step, collect protection coin from Orla Rainworth (daytime in Market Square), compromise Watch Sergeant Dagny Ropeley, settle the Wharf spice rivalry, and bring your cut back to Verrick at The Knucklebones.";
        st.marker = sumpLandmarkMarker("poi_heights_bell_step", "1.1 Lift signet ring at The Heights Bell-Step", 18.0);
        addOb("1.1 Street Tax: Search The Heights Bell-Step in the Commons to lift the merchant's signet ring.");
        addOb("1.1 Street Tax: Speak with Orla Rainworth about her overdue Sump protection coin.");
        addOb("1.2 Buying the Badge: Compromise Watch Sergeant Dagny Ropeley (bribe, blackmail, or frame).");
        addOb("1.3 Market Adjustment: Examine The Wharf & Caravan Dispatch Ledger to deal with the rival spice factor.");
        addOb("1.3 Market Adjustment: Deliver your cut to Verrick Coalwhisker at The Knucklebones.");
    }
    else if (act == 2)
    {
        const std::string town = choiceOf(q, "town", "sunfields");
        const std::string townPoi = town == "ochre" ? "poi_ochre_canyon_camp"
                                  : town == "fenshore" ? "poi_fenshore_skiff"
                                                       : "poi_sunfields_apiary";
        const std::string townName = town == "ochre" ? "Ochre Canyon (Prospectors' Rock-Shelter)"
                                   : town == "fenshore" ? "Fenshore (Half-Sunk Lantern Skiff)"
                                                        : "Sunfields (Abandoned Hillside Apiary)";
        const std::string contactName = town == "ochre" ? "Caravan-Master Darek Ochre"
                                      : town == "fenshore" ? "Bailiff Korin Fen"
                                                           : "Factor Maren Sunfield";
        q->title = "Sump Syndicate — Act II: Expanding the Territory";
        q->premise = "Promoted to Syndicate Lieutenant, you are muscling the Sump Syndicate out into the outlying towns—until Ridgemere's Royal Paw calls in his protection debt.";
        st.title = "Act II: Expanding the Territory";
        st.text = "Lead Kestrel Cinderpaw out to " + townName + ", drive out the freelance smugglers working the back roads, buy the silence of " + contactName + " to set up a front business, and answer any summons from the Palace.";
        st.marker = sumpLandmarkMarker(townPoi, "2.1 Scout expansion turf: " + townName, 36.0);
        addOb("2.1 Picking the Turf: Search " + townName + " to scout the local smuggling ring.");
        addOb("2.2 Hostile Takeover: Defeat the independent turf smugglers alongside Kestrel Cinderpaw.");
        addOb("2.2 Hostile Takeover: Set up your front and buy the silence of " + contactName + ".");
        addOb("2.3 The Royal Paw's Leash: Enter The Administrative Wing to answer Royal Paw Cedric Rook's summons.");
    }
    else if (act == 3)
    {
        q->title = "Sump Syndicate — Act III: Dirty Work for Clean Paws";
        q->premise = "Royal Paw Cedric Rook has called in his protection debt with brutal interest. Play along through his darkest orders while secretly building a treason dossier to destroy him.";
        st.title = "Act III: Dirty Work for Clean Paws";
        st.text = "Cedric Rook wants night-patrol gaps from Watch Commander Corra Slagmore, tariff hikes from Harbourmaster Dagny Rustcot, and a 'special package' moved out of Sunfields. Do what you must to survive—then hit his records, his courier, and his undercroft vault to flip the board.";
        st.marker = sumpNpcMarker("rm_corra_slagmore", "3.1 Pressure Watch Commander Corra Slagmore", 14.0);
        addOb("3.1 The Gaps in the Wall: Speak with Watch Commander Corra Slagmore at the Watch Office / Watch House.");
        addOb("3.1 The Gaps in the Wall: Intimidate Harbourmaster Dagny Rustcot at The Timberland Wharf Office.");
        addOb("3.2 The Unspeakable Cargo: Search The Ditch-Buried Bell Clapper in Sunfields to inspect the Royal Paw's cargo.");
        addOb("3.3 Flipping the Board I: Search The Concord Stone-Rubbing Table inside The Records Office for corrupt priest letters.");
        addOb("3.3 Flipping the Board II: Examine The Drowned Peat Boardwalk in the Sallow Fens to intercept the Paw's personal courier.");
        addOb("3.3 Flipping the Board III: Search The Palace Undercroft Grate inside The Administrative Wing for embezzlement ledgers.");
    }
    else if (act == 4)
    {
        q->title = "Sump Syndicate — Act IV: The Velvet Noose";
        q->premise = "Cedric Rook knows you hit his vault and has sent his off-the-books Night-Knives to burn the Sump down. Hold the line, corner him with his treason dossier, and force through the Free Passage Act.";
        st.title = "Act IV: The Velvet Noose";
        st.text = "The Royal Paw's unbadged Night-Knives are marching on The Sump Cellar Pits right now! Rally Kestrel and your crew in the courtyard behind the Sump warehouses, crush the arsonists, corner Cedric Rook in The Administrative Wing, and return to Verrick at The Knucklebones.";
        st.marker = sumpLandmarkMarker("poi_sump_fighting_pits", "4.1 Rally at The Sump Cellar Pits (Night of Knives!)", 20.0);
        addOb("4.1 The Night of Knives: Examine or search The Sump Cellar Pits courtyard to rally your crew.");
        addOb("4.1 The Night of Knives: Defeat the Royal Paw's Night-Knives arsonists in the courtyard.");
        addOb("4.2 The Cornered Rat: Enter The Administrative Wing and confront Royal Paw Cedric Rook with the treason dossier.");
        addOb("4.3 The Free Passage Act: Return to The Knucklebones to celebrate with Verrick Coalwhisker.");
    }

    q->steps.push_back(std::move(st));
    storylines_.touch();
    journalViews_.erase(playerId);
    record(StoryBook);

    if (announce && c)
    {
        system(c, "NEW CAMPAIGN ACT: " + q->title + " — Check your Journal (Jour) or World Map (M) for your next lead.");
        sendSnapshot(c);
    }
}

void Game::refreshSumpCampaignMarker(storylines::Storyline& q)
{
    if (q.steps.empty())
        return;
    auto& st = q.steps[0];
    const int act = sumpActOf(&q);
    if (act == 1)
    {
        if (!obDone(&q, 0))
            st.marker = sumpLandmarkMarker("poi_heights_bell_step", "1.1 Lift signet ring at The Heights Bell-Step", 18.0);
        else if (!obDone(&q, 1))
            st.marker = sumpNpcMarker("rm_orla_rainworth", "1.1 Collect Street Tax from Orla Rainworth (daytime Market Square)", 16.0);
        else if (!obDone(&q, 2))
            st.marker = sumpNpcMarker("rm_dagny_ropeley", "1.2 Compromise Watch Sgt. Dagny Ropeley (Watch Office)", 16.0);
        else if (!obDone(&q, 3))
            st.marker = sumpLandmarkMarker("poi_hq_wharf_guild", "1.3 Wharf & Caravan Dispatch Ledger (Harbour Office)", 14.0);
        else if (!obDone(&q, 4))
            st.marker = sumpNpcMarker("rm_sump_broker_verrick", "1.3 Deliver cut to Verrick at The Knucklebones", 12.0);
    }
    else if (act == 2)
    {
        const std::string town = choiceOf(&q, "town", "sunfields");
        const std::string townPoi = town == "ochre" ? "poi_ochre_canyon_camp"
                                  : town == "fenshore" ? "poi_fenshore_skiff"
                                                       : "poi_sunfields_apiary";
        const std::string contactId = town == "ochre" ? "rm_caravan_darek_ochre"
                                    : town == "fenshore" ? "rm_bailiff_korin_fen"
                                                         : "rm_factor_maren_sunfield";
        const std::string contactName = town == "ochre" ? "Caravan-Master Darek Ochre"
                                      : town == "fenshore" ? "Bailiff Korin Fen"
                                                           : "Factor Maren Sunfield";
        if (!obDone(&q, 0) || !obDone(&q, 1))
            st.marker = sumpLandmarkMarker(townPoi, "2.1-2.2 Hostile Takeover (" + townLabelOf(town) + ")", 32.0);
        else if (!obDone(&q, 2))
            st.marker = sumpNpcMarker(contactId, "2.2 Set up front: " + contactName, 20.0);
        else if (!obDone(&q, 3))
            st.marker = {"w_ridgemere_1_1", "2.3 Answer Royal Paw Cedric Rook (Administrative Wing)", 109.5, 146.5, 12.0};
    }
    else if (act == 3)
    {
        if (!obDone(&q, 0))
            st.marker = sumpNpcMarker("rm_corra_slagmore", "3.1 Pressure Watch Commander Corra Slagmore", 14.0);
        else if (!obDone(&q, 1))
            st.marker = sumpNpcMarker("rm_dagny_rustcot", "3.1 Intimidate Harbourmaster Dagny Rustcot", 14.0);
        else if (!obDone(&q, 2))
            st.marker = sumpLandmarkMarker("poi_sunfields_clapper_cache", "3.2 Inspect the Royal Paw's cargo (Sunfields)", 30.0);
        else if (!obDone(&q, 3))
            st.marker = sumpLandmarkMarker("poi_hq_old_stones", "3.3 I: Priest letters (Records Office)", 14.0);
        else if (!obDone(&q, 4))
            st.marker = sumpLandmarkMarker("poi_peat_boardwalk", "3.3 II: Intercept courier (Drowned Peat Boardwalk)", 32.0);
        else if (!obDone(&q, 5))
            st.marker = sumpLandmarkMarker("poi_palace_undercroft_grate", "3.3 III: Embezzlement ledgers (Administrative Wing)", 14.0);
    }
    else if (act == 4)
    {
        if (!obDone(&q, 0) || !obDone(&q, 1))
            st.marker = sumpLandmarkMarker("poi_sump_fighting_pits", "4.1 Night of Knives — The Sump Cellar Pits", 18.0);
        else if (!obDone(&q, 2))
            st.marker = {"w_ridgemere_1_1", "4.2 Corner Royal Paw Cedric Rook (Administrative Wing)", 109.5, 146.5, 12.0};
        else if (!obDone(&q, 3))
            st.marker = {"w_ridgemere_0_1", "4.3 Celebrate Free Passage Act (The Knucklebones)", 210.5, 67.5, 12.0};
    }
}

void Game::startSumpScene(Connection* c, const std::string& playerId, const std::string& sceneId,
                          const std::string& title, const std::string& speaker, const std::string& speakerId,
                          const std::string& text, std::vector<std::string> choices, bool noPortrait,
                          const std::string& partnerId)
{
    auto* player = world_.entity(playerId);
    if (!player)
        return;
    TutorialInstance inst;
    inst.origin = sceneId;
    inst.title = title;
    inst.cellId = player->cellId;
    inst.step = 20; // Sump Syndicate Campaign scripted scenes use step == 20.
    inst.subPhase = 0;
    inst.totalSteps = 1;
    inst.phaseAt = world_.time();
    inst.playerLocked = true;
    inst.partnerId = partnerId;
    world_.cancelTravel(playerId);
    player->velocity = {};
    player->path.clear();
    if (!speakerId.empty())
    {
        if (const auto* sp = world_.entity(speakerId); sp && sp->cellId == player->cellId)
            player->facing = std::atan2(sp->position.y - player->position.y, sp->position.x - player->position.x);
    }
    tutorialShowCutscene(inst, sceneId + "_0", speaker, speakerId, text, std::move(choices), noPortrait);
    tutorials_[playerId] = std::move(inst);
    updateMovementModes();
    if (c)
        sendSnapshot(c);
}

// Intercept Talk on Sump Syndicate Campaign & Sidequest NPCs so every story beat plays as an expressive cutscene!
bool Game::trySumpCampaignTalk(Connection* c, const std::string& playerId, const std::string& npcId)
{
    if (tutorials_.count(playerId) || world_.inBattle(playerId))
        return false;
    auto* npc = world_.entity(npcId);
    if (!npc)
        return false;

    const std::string qId = "sump-campaign-" + playerId;
    auto* q = storylines_.find(qId);
    const int act = q && q->state == "running" ? sumpActOf(q) : 0;
    const auto* findPip = storylines_.find("find-pip-" + playerId);
    const bool findPipActive = findPip && findPip->state == "running";

    // Do not let Sump's direct Act I offer shadow an active Keepers or Warden campaign beat on Verrick!
    const auto* kq = storylines_.find("keepers-campaign-" + playerId);
    const bool keepersNeedsVerrick = kq && kq->state == "running" && !kq->steps.empty() &&
        ((kq->steps[0].title.find("Act II") != std::string::npos && obDone(kq, 2) && !obDone(kq, 3)) ||
         (kq->steps[0].title.find("Act IV") != std::string::npos && !obDone(kq, 0) &&
          choiceOf(kq, "act4_branch") == "corrupt_verrick"));
    const auto* wq = storylines_.find("warden-campaign-" + playerId);
    const bool wardenNeedsVerrick = wq && wq->state == "running" && !wq->steps.empty() &&
        wq->steps[0].title.find("Act I") != std::string::npos && obDone(wq, 2) && !obDone(wq, 3);
    const auto* watchQ = storylines_.find("watch-campaign-" + playerId);
    const bool watchNeedsVerrick = watchQ && watchQ->state == "running" && !watchQ->steps.empty() &&
        watchQ->steps[0].title.find("Act I") != std::string::npos && obDone(watchQ, 1) && !obDone(watchQ, 2);

    // 0. Starting Act I by speaking directly to Verrick Coalwhisker (only when Find Pip / Keepers / Warden / Watch beat isn't active!):
    if (npcId == "rm_sump_broker_verrick" && !q && !findPipActive && !keepersNeedsVerrick && !wardenNeedsVerrick && !watchNeedsVerrick)
    {
        startSumpScene(
            c, playerId, "sump_start_act1", "The Sump Syndicate",
            npc->name, npcId,
            "/amused Well now—another hungry wolf wandering into The Knucklebones. /normal I'm Verrick Coalwhisker. I run the chalk-slate behind this bar, and I've got an opening for someone with quiet paws and steady nerves. Want to earn some real coin?",
            {"Slide a black coin over. I'm in.",
             "Not right now—I'm here on other business."},
            false, npcId);
        return true;
    }

    // Act I NPC talks:
    if (act == 1)
    {
        if (npcId == "rm_orla_rainworth" && obDone(q, 0) && !obDone(q, 1))
        {
            const auto* acc = world_.society().account(playerId);
            const bool canCover = acc && acc->cash >= 10;
            startSumpScene(
                c, playerId, "sump_1_1_orla", "Act I: Street Tax",
                npc->name, npcId,
                "/surprise Oh—you're wearing Knucklebones chalk on your sleeve. /anxious Look, tell Verrick my cart axle snapped twice on the north grade this week. I've barely got enough copper to pay the orchard wagon—can't you give me until Moonday?",
                {"Lean across her stall: \"Verrick doesn't eat excuses. Pay the protection coin now.\"",
                 canCover ? "Quietly put ten copper of your own onto her slate: \"I'll cover your week, Orla. Just keep your ears open for me.\""
                          : "Quietly dock ten copper from your own Syndicate cut: \"I'll cover your week, Orla. Just keep your ears open for me.\""},
                false, npcId);
            return true;
        }
        if (npcId == "rm_dagny_ropeley" && obDone(q, 1) && !obDone(q, 2))
        {
            startSumpScene(
                c, playerId, "sump_1_2_dagny", "Act I: Buying the Badge",
                npc->name, npcId,
                "/alert Keep your voice down—what's a Sump runner doing waving a black Knucklebones coin in front of a Watch sergeant?! /anxious If Commander Slagmore sees you talking to me, I'm finished...",
                {"Offer to clear her gambling slate at The Knucklebones in exchange for night patrol sheets.",
                 "Tap the cellar ledger: \"Your back-room visits are inked right beside your badge number, Sergeant.\"",
                 "Flash the stolen Heights signet ring: \"One word from me and this ring turns up in your locker.\""},
                false, npcId);
            return true;
        }
        if (npcId == "rm_sump_broker_verrick" && obDone(q, 3) && !obDone(q, 4))
        {
            const std::string spice = choiceOf(q, "spice", "flip");
            const std::string line = spice == "flip"
                ? "/happy Double-flipped the spice hit back onto the original client and walked away with twice the coin? /satisfied Now *that* is why I gave you a chair at my table."
                : spice == "poison"
                    ? "/amused Sour night-rot in the rival's spice manifests—clean, quiet, and his berth was empty by dawn. /satisfied You learn fast."
                    : "/satisfied Smashed his tally-boards right inside the Wharf Office and still walked out clean. /amused You've got teeth, pup.";
            startSumpScene(
                c, playerId, "sump_1_3_promote", "Act I Finale: Lieutenant's Key",
                npc->name, npcId,
                line + " /normal You've earned your stripes as Syndicate Lieutenant. Take this Knucklebones Master Skeleton Key—now pick which outlying town we muscle into next.",
                {"Sunfields — trade carts and farmstead roads.",
                 "Ochre Canyon — mining camps and desert caravans.",
                 "Fenshore — misty boardwalks and swamp skiffs."},
                false, npcId);
            return true;
        }
    }

    // Act II NPC talks (strictly match the player's chosen expansion town contact!):
    if (act == 2)
    {
        if (obDone(q, 1) && !obDone(q, 2))
        {
            const std::string town = choiceOf(q, "town", "sunfields");
            const std::string wantContact = town == "ochre" ? "rm_caravan_darek_ochre"
                                          : town == "fenshore" ? "rm_bailiff_korin_fen"
                                                               : "rm_factor_maren_sunfield";
            if (npcId == wantContact)
            {
                const std::string townPrompt = town == "ochre"
                    ? "/surprise Word travels fast along the red canyon—I heard someone just ran Vex's toll-fangs out of the rock-shelter. /doubt Let me guess: the Sump Syndicate wants room inside my ore wagons and a blind eye past the canyon gate?"
                    : town == "fenshore"
                        ? "/surprise Word travels fast over the peat—I heard someone just sent Mire-Tooth's skiff crew running into the reeds. /doubt Let me guess: the Sump Syndicate wants a dry marsh landing for unmarked crates and my bailiff's stamp looking the other way?"
                        : "/surprise Word travels fast across the orchards—I heard someone just ran Skarn's raiders off the hillside apiary. /doubt Let me guess: the Sump Syndicate wants a quiet cider-shed for unmarked crates and a blind eye when the tax clerk passes through?";
                startSumpScene(
                    c, playerId, "sump_2_2_bribe", "Act II: Setting the Front",
                    npc->name, npcId,
                    townPrompt,
                    {"Offer a clean monthly cut of the Syndicate's profits to run the front together.",
                     "Flash Verrick's black coin and Dagny's Watch seal: \"Look the other way and nobody's wagons burn.\""},
                    false, npcId);
                return true;
            }
        }
        // Fallback Talk on Cedric Rook if player is already inside live Administrative Wing for Act 2.3:
        if (npcId == "rmx_cedric_rook" && obDone(q, 2) && !obDone(q, 3))
        {
            Door synthetic;
            synthetic.cellId = "w_ridgemere_1_1";
            synthetic.targetCell = "r2_the_administrative_wing";
            synthetic.arrival = {23.5, 4.5};
            if (enterSumpCampaignInstance(playerId, synthetic))
                return true;
            startSumpScene(
                c, playerId, "sump_2_3_leash", "Act II: The Royal Paw's Leash",
                npc->name, npcId,
                "/amused Ah—Verrick's bright new Lieutenant. /stern Do you know why Ridgemere's Watch didn't put torches to The Knucklebones last winter? Because *I* held their leash. And now your little empire out in the outlying towns owes me interest.",
                {"What do you want from us, Cedric?",
                 "We don't wear anyone's collar."},
                false, npcId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
            {
                it->second.subPhase = 1;
                it->second.crumId = npcId;
                it->second.verrickId = "rm_sump_broker_verrick";
            }
            return true;
        }
    }

    // Act III NPC talks (Corra Slagmore & Dagny Rustcot):
    if (act == 3)
    {
        if (npcId == "rm_corra_slagmore" && !obDone(q, 0))
        {
            const std::string dagNote = choiceOf(q, "dagny") == "setup"
                ? "/anger First Sergeant Ropeley goes white-muzzled over a planted House ring, now you waltz up to my desk with Syndicate ink on your paws. "
                : "/stern First Sergeant Ropeley starts turning blind eyes on the south docks, now you waltz up to my desk with Syndicate ink on your paws. ";
            startSumpScene(
                c, playerId, "sump_3_1_corra", "Act III: The Gaps in the Wall",
                npc->name, npcId,
                dagNote + "/indignant Speak fast before I have two corporals throw you in the holding cells.",
                {"Slide Royal Paw Cedric Rook's wax-sealed order across: \"Two-hour gap on the south Wharf watch tonight. His seal, not mine.\"",
                 "Lower your voice: \"Cedric Rook is using his seal to pull your patrols off the Wharf. Leave the gap—and keep a copy of his order.\""},
                false, npcId);
            return true;
        }
        if (npcId == "rm_dagny_rustcot" && obDone(q, 0) && !obDone(q, 1))
        {
            const std::string spice = choiceOf(q, "spice", "flip");
            const std::string spiceEcho = spice == "poison"
                ? "/indignant You're the runner who smelled of night-rot when my spice berths got quarantined—now waving a Palace ribbon?! "
                : spice == "rough"
                    ? "/indignant You're the Sump muscle who wrecked a factor's tally-boards right outside my door—now waving a Palace ribbon?! "
                    : "/indignant Another slick Sump runner turning my berth slips inside out—and now waving a Palace ribbon?! ";
            startSumpScene(
                c, playerId, "sump_3_1_rustcot", "Act III: Tariff Muscle",
                npc->name, npcId,
                spiceEcho + "/stern Half the berths on Timberland Wharf are already backed up to the sea wall. What does the Administrative Wing want now?",
                {"Drop the Royal Paw's writ on her ledger: \"Double the import tariffs on House Grayrock's wine barges by sundown.\"",
                 "Lean in quietly: \"Sign the tariff hike for Cedric Rook now—and I'll make sure your Wharf clerks get tipped before the storm hits.\""},
                false, npcId);
            return true;
        }
    }

    // Act IV fallback Talk handlers (route cleanly into private instanced Admin Wing / Knucklebones!):
    if (act == 4)
    {
        if (npcId == "rmx_cedric_rook" && obDone(q, 1) && !obDone(q, 2))
        {
            Door synthetic;
            synthetic.cellId = "w_ridgemere_1_1";
            synthetic.targetCell = "r2_the_administrative_wing";
            synthetic.arrival = {23.5, 4.5};
            if (enterSumpCampaignInstance(playerId, synthetic))
                return true;
            startSumpScene(
                c, playerId, "sump_4_2_corner", "Act IV: The Cornered Rat",
                npc->name, npcId,
                "/surprise You?! /anger My Night-Knives were supposed to— /stern Guards! Someone get in here—",
                {"Slam the bound treason dossier onto his marble desk.",
                 "\"Nobody's coming, Cedric. Your arsonists are in the Sump mud, and we've got everything.\""},
                false, npcId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
            {
                it->second.subPhase = 1;
                it->second.crumId = npcId;
            }
            return true;
        }
        if (npcId == "rm_sump_broker_verrick" && obDone(q, 2) && !obDone(q, 3))
        {
            Door synthetic;
            synthetic.cellId = "w_ridgemere_0_1";
            synthetic.targetCell = "r2_the_knucklebones";
            synthetic.arrival = {1.5, 10.5};
            if (enterSumpCampaignInstance(playerId, synthetic))
                return true;
            const bool hadPip = findPip != nullptr;
            const std::string townName = townLabelOf(choiceOf(q, "town", "sunfields"));
            startSumpScene(
                c, playerId, "sump_4_3_finale", "Act IV: The Free Passage Act",
                npc->name, npcId,
                "/happy Look at this parchment—still warm from the Royal Secretary's wax! /satisfied Every single Watch search-and-seizure warrant in the Sump and " + townName + "? Dead on the page.",
                {hadPip ? "Raise a mug: \"For Pip—and for the Sump.\""
                        : "Raise a mug: \"To the Sump—and our own terms.\"",
                 "\"Cedric Rook thought he held our leash. Now we own the pen.\""},
                false, npcId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
            {
                it->second.subPhase = 1;
                it->second.verrickId = npcId;
                it->second.partnerId = "rm_sump_lieutenant_kestrel";
            }
            return true;
        }
    }

    // --- Sidequests: ALWAYS check active turn-ins BEFORE offering new sidequests! ---
    if (npcId == "rm_karin_ashgate")
    {
        // Priority 1: Fighting Pits payout turn-in
        if (auto* pq = storylines_.find("sump-side-pits-" + playerId); pq && pq->state == "running" && obDone(pq, 1) && !obDone(pq, 2))
        {
            const bool rigged = choiceOf(pq, "pit_rig") == "rigged";
            const std::string pitLine = rigged
                ? "/amused Brack was swinging at ghosts by the third round—Kestrel's drowsy herb never misses! /satisfied Half the wharf crews lost their purses betting against you. Here's forty-five copper from the pot, Pit-Champion."
                : "/happy Took Brack down straight in the chalk ring without touching his water-gourd?! /satisfied Half the wharf crews lost their purses betting against you—here's forty-five copper from the pot, Pit-Champion!";
            startSumpScene(
                c, playerId, "sump_side_pits_payout", "Underworld Job: The Sump Fighting Pits",
                npc->name, npcId,
                pitLine,
                {},
                false, npcId);
            return true;
        }
        // Priority 2: Fence's Wishlist turn-in
        const std::string fqId = "sump-side-fence-" + playerId;
        auto* fq = storylines_.find(fqId);
        if (fq && fq->state == "running" && obDone(fq, 0) && !obDone(fq, 1))
        {
            const bool tookExtra = choiceOf(fq, "fence_how") == "extra";
            const std::string fenceLine = tookExtra
                ? "/surprise You lifted the estate lockbox *and* Grayrock's private wine-shipment ledger right under the groundsman's muzzle?! /happy Velvet paws indeed—here's fifty copper and a name the Sump won't forget."
                : "/happy Not even a scratch on the brass clasp, and the Grayrock groundsman never heard a pawstep! /satisfied Here's thirty-five copper and a name the Sump won't forget.";
            startSumpScene(
                c, playerId, "sump_side_fence_turnin", "Underworld Job: The Fence's Wishlist",
                npc->name, npcId,
                fenceLine,
                {},
                false, npcId);
            return true;
        }
        // Priority 3: Offer Fence's Wishlist (only once the wolf has joined the Syndicate campaign!)
        if (!fq && q != nullptr)
        {
            startSumpScene(
                c, playerId, "sump_side_fence_offer", "Underworld Job: The Fence's Wishlist",
                npc->name, npcId,
                "/amused Looking for extra coin off Verrick's main books? /normal I've got a discreet buyer paying clean copper for a noble estate lockbox stashed along the Grayrock cliffs—tucked inside The Hedgerow Signal-Cache. Interested?",
                {"Mark the cliffs on my map. I'll lift it.",
                 "Not tonight, Karin."},
                false, npcId);
            return true;
        }
    }

    if (npcId == "rm_sump_lieutenant_kestrel")
    {
        const std::string dqId = "sump-side-debt-" + playerId;
        auto* dq = storylines_.find(dqId);
        if (dq && dq->state == "running" && obDone(dq, 0) && !obDone(dq, 1))
        {
            const std::string how = choiceOf(dq, "debt_how", "recruit");
            const std::string reply = how == "recruit"
                ? "/happy Turned a struggling fruit-seller into a Syndicate lookout in the middle of Market Square? /amused Verrick's going to love that. Here's thirty copper for the clean work."
                : how == "stall"
                    ? "/satisfied A standing cut of her stall receipts every market day—smart business. Here's thirty copper for your trouble."
                    : "/stern Heavy paw, fast coin. Word will get round Market Square not to miss a Syndicate slate. Here's your thirty copper.";
            startSumpScene(
                c, playerId, "sump_side_debt_turnin", "Underworld Job: Debt Collection",
                npc->name, npcId,
                reply,
                {"Take the thirty copper."},
                false, npcId);
            return true;
        }
        // Gate Debt Collection offer until AFTER Act 1.1b (Orla Street Tax) AND never shadow Keepers/Warden Act III beats!
        const bool keepersNeedsKestrel = kq && kq->state == "running" && !kq->steps.empty() &&
            kq->steps[0].title.find("Act III") != std::string::npos && !obDone(kq, 0);
        const bool wardenNeedsKestrel = wq && wq->state == "running" && !wq->steps.empty() &&
            wq->steps[0].title.find("Act III") != std::string::npos && !obDone(wq, 0);
        const bool watchNeedsKestrel = watchQ && watchQ->state == "running" && !watchQ->steps.empty() &&
            watchQ->steps[0].title.find("Act III") != std::string::npos && !obDone(watchQ, 0);
        const bool pastAct1Orla = q && (q->state == "completed" || sumpActOf(q) >= 2 || (sumpActOf(q) == 1 && obDone(q, 1)));
        if (!dq && pastAct1Orla && !keepersNeedsKestrel && !wardenNeedsKestrel && !watchNeedsKestrel)
        {
            startSumpScene(
                c, playerId, "sump_side_debt_offer", "Underworld Job: Debt Collection",
                npc->name, npcId,
                "/amused Hey—got a quick collection if you're free. /normal Orla Rainworth over in Market Square is three weeks behind on her wagon-loan to the Syndicate. Lean on her for the coin, take a share of her stall, or bring her onto our books as an earner.",
                {"I'll go talk to Orla.",
                 "Maybe later, Kestrel."},
                false, npcId);
            return true;
        }
    }

    if (npcId == "rm_orla_rainworth")
    {
        if (auto* dq = storylines_.find("sump-side-debt-" + playerId); dq && dq->state == "running" && !obDone(dq, 0))
        {
            const bool wasKind = choiceOf(q, "orla") == "loyal";
            const std::string intro = wasKind
                ? "/concern You again—listen, I haven't forgotten you covered my street tax last time. /sad The wagon-loan interest just piled up faster than apples sell in the rain..."
                : "/fear Please—don't wreck the stall! /anxious I know I'm three weeks behind on the Syndicate loan, I just haven't got the full purse yet!";
            startSumpScene(
                c, playerId, "sump_side_debt_orla", "Underworld Job: Debt Collection",
                npc->name, npcId,
                intro,
                {"Demand every last copper right now and make an example.",
                 "Take a quiet quarter-share of her market stall receipts until it's cleared.",
                 "Recruit her as a Syndicate informant in Market Square to work off the debt cleanly."},
                false, npcId);
            return true;
        }
    }

    return false;
}

// Trigger scripted heist / ambush / pit-ring scenes when inspecting or searching Sump campaign landmarks!
// Returns true if a scripted scene consumed the POI interaction (suppressing the generic poiInspect popup).
bool Game::onSumpCampaignPoi(Connection* c, const std::string& playerId, const std::string& action, const std::string& lmId)
{
    if (tutorials_.count(playerId) || world_.inBattle(playerId))
        return false;
    if (action != "examine_poi" && action != "search_poi" && action != "smell_poi")
        return false;

    const std::string qId = "sump-campaign-" + playerId;
    auto* q = storylines_.find(qId);
    const int act = q && q->state == "running" ? sumpActOf(q) : 0;

    // Act 1.1: Search/Examine The Heights Bell-Step -> live House Factor + 2-beat stealth choice!
    if (act == 1 && lmId == "poi_heights_bell_step" && !obDone(q, 0) && (action == "search_poi" || action == "examine_poi"))
    {
        auto* player = world_.entity(playerId);
        const std::string hfId = "inst_sump_heights_factor_" + playerId;
        if (player && !world_.entity(hfId))
        {
            Vec2 fSpot{};
            if (!world_.findWalkableNear(player->cellId, {player->position.x + 1.5, player->position.y - 0.5}, fSpot))
                fSpot = player->position;
            auto& hf = world_.addInstanceNpc(hfId, "House Grayrock Factor", player->cellId, fSpot, 3.14159,
                                             campaignWolfLook(hfId, false, true, "male"));
            hf.description = "A velvet-collared House factor sneering down at the bronze bell-post's petition list.";
        }
        startSumpScene(
            c, playerId, "sump_1_1_ring", "Act I: Street Tax",
            "House Grayrock Factor", hfId,
            "/indignant Ridiculous—half these Commons petitions aren't even sealed in proper beeswax! /normal Stand back, Sump-fur, you're dripping rain on my cloak.",
            {"Brush past his shoulder as the bronze bell hums—lift the silver signet clean off his cuff.",
             "Bump his ink-satchel so his petitions scatter, then palm the signet ring while he scrambles."},
            false, hfId);
        return true;
    }

    // Act 1.3: Examine/Search The Wharf & Caravan Dispatch Ledger -> visible Rival Spice Factor + 3-way choice!
    if (act == 1 && lmId == "poi_hq_wharf_guild" && obDone(q, 2) && !obDone(q, 3))
    {
        auto* player = world_.entity(playerId);
        const std::string fId = "inst_sump_spice_factor_" + playerId;
        if (player && !world_.entity(fId))
        {
            Vec2 fSpot{};
            if (!world_.findWalkableNear(player->cellId, {player->position.x + 1.4, player->position.y - 0.5}, fSpot))
                fSpot = player->position;
            auto& f = world_.addInstanceNpc(fId, "Rival Spice Factor", player->cellId, fSpot, 3.14159,
                                            campaignWolfLook(fId, false, true, "male"));
            f.description = "A sharp-eyed spice factor poring nervously over Harbourmaster berth slips.";
        }
        startSumpScene(
            c, playerId, "sump_1_3_market", "Act I: Market Adjustment",
            "Rival Spice Factor", fId,
            "/surprise Easy there—stand back from my berth slips! /doubt Wait... Knucklebones chalk on your sleeve? Did that miserable rival of mine really hire Sump muscle to shove my spice barges off the Wharf?!",
            {"Corner him, smash his tally-boards, and rough him off the Wharf.",
             "Wait till he turns to the clerk, then dust his spice manifests and sample sacks with sour night-rot.",
             "Drop your voice: \"Pay double what your rival paid us, and I'll burn *his* berth slips instead.\""},
            false, fId);
        return true;
    }

    // Act 2.1 / 2.2: Scout Sunfields / Ochre Canyon / Fenshore -> Kestrel + Skarn ambush RIGHT IN THIS TOWN!
    if (act == 2 && !obDone(q, 1) &&
        (lmId == "poi_sunfields_apiary" || lmId == "poi_ochre_canyon_camp" || lmId == "poi_fenshore_skiff"))
    {
        const std::string town = lmId == "poi_ochre_canyon_camp" ? "ochre"
                               : lmId == "poi_fenshore_skiff" ? "fenshore"
                                                              : "sunfields";
        setChoice(*q, "town", town);
        markObDone(*q, 0, playerId, now());
        storylines_.touch();
        journalViews_.erase(playerId);
        record(StoryBook);

        auto* player = world_.entity(playerId);
        if (!player)
            return false;

        const std::string cell = player->cellId;
        const std::string kId = "inst_sump_kestrel_" + playerId;
        const std::string bId = "inst_sump_turf_boss_" + playerId;
        const std::string mId = "inst_sump_turf_mate_" + playerId;
        const Entity* realK = world_.entity("rm_sump_lieutenant_kestrel");
        Appearance kLook = realK ? Appearance(realK->appearance) : campaignWolfLook("kestrel", false, false, "female");
        Vec2 kSpot{}, bSpot{}, mSpot{};
        if (!world_.findWalkableNear(cell, {player->position.x - 1.4, player->position.y + 0.8}, kSpot))
            kSpot = player->position;
        if (!world_.findWalkableNear(cell, {player->position.x + 2.4, player->position.y}, bSpot))
            bSpot = {player->position.x + 1.8, player->position.y};
        if (!world_.findWalkableNear(cell, {player->position.x + 2.8, player->position.y + 1.2}, mSpot))
            mSpot = bSpot;

        if (!world_.entity(kId))
        {
            auto& k = world_.addInstanceNpc(kId, "Kestrel Cinderpaw", cell, kSpot, 0.0, kLook);
            k.description = "Your Syndicate crewmate, knives loose and ears cocked for trouble.";
            k.leaderId = playerId;
            k.pace = 3;
        }
        const std::string bossName = town == "ochre" ? "Vex, Canyon Toll-Fang"
                                   : town == "fenshore" ? "Mire-Tooth, Bog Skiff-Captain"
                                                        : "Skarn, Orchard Raider";
        const std::string mateName = town == "ochre" ? "Red-Canyon Lookout"
                                   : town == "fenshore" ? "Peat-Skiff Oarsman"
                                                        : "Hillside Cart-Guard";
        const std::string bossTaunt = town == "ochre"
            ? "/anger Hold it right there, city-rats! /cruel Think the Sump Syndicate can waltz down Ochre Canyon and steal our toll-rock without bleeding for it?!"
            : town == "fenshore"
                ? "/anger Hold it right there, city-rats! /cruel Think the Sump Syndicate can claim our Fenshore landing and push our skiffs out of the reeds?!"
                : "/anger Hold it right there, city-rats! /cruel Think the Sump Syndicate can waltz into Sunfields and swallow our orchard roads without bleeding for it?!";
        if (!world_.entity(bId))
        {
            auto& b = world_.addInstanceNpc(bId, bossName, cell, bSpot, 3.14159,
                                            campaignWolfLook(bId, false, false, "male"));
            b.description = "A scarred freelance smuggler defending his rural stash with a heavy cudgel.";
            b.hurt = 25.0;
            b.pace = 3;
        }
        if (!world_.entity(mId))
        {
            auto& m = world_.addInstanceNpc(mId, mateName, cell, mSpot, 3.14159,
                                            campaignWolfLook(mId, false, false, "male"));
            m.description = "A wiry local smuggler backing up his boss.";
            m.hurt = 40.0;
            m.pace = 3;
        }

        TutorialInstance inst;
        inst.origin = "sump_2_2_ambush";
        inst.title = "Act II: Hostile Takeover";
        inst.cellId = cell;
        inst.step = 20;
        inst.subPhase = 0;
        inst.totalSteps = 1;
        inst.phaseAt = world_.time();
        inst.playerLocked = true;
        inst.partnerId = kId;
        inst.guardIds = {bId, mId};
        world_.cancelTravel(playerId);
        player->velocity = {};
        player->path.clear();
        player->facing = std::atan2(bSpot.y - player->position.y, bSpot.x - player->position.x);

        tutorialShowCutscene(
            inst, "sump_2_2_boss_0", bossName, bId,
            bossTaunt,
            {"Signal Kestrel and crush them both right here.",
             "Offer his second a clean cut to fold under the Syndicate banner (thins the fight)."});
        tutorials_[playerId] = std::move(inst);
        updateMovementModes();
        if (c)
            sendSnapshot(c);
        return true;
    }

    // Act 3.2: The Unspeakable Cargo (Sunfields Bell Clapper) -> chilling Quickened pup scene + 3-way choice!
    if (act == 3 && lmId == "poi_sunfields_clapper_cache" && obDone(q, 1) && !obDone(q, 2))
    {
        const std::string kId = "inst_sump_kestrel_" + playerId;
        auto* player = world_.entity(playerId);
        if (player && !world_.entity(kId))
        {
            const Entity* realK = world_.entity("rm_sump_lieutenant_kestrel");
            Appearance kLook = realK ? Appearance(realK->appearance) : campaignWolfLook("kestrel", false, false, "female");
            Vec2 kSpot{};
            if (!world_.findWalkableNear(player->cellId, {player->position.x - 1.4, player->position.y + 0.8}, kSpot))
                kSpot = player->position;
            auto& k = world_.addInstanceNpc(kId, "Kestrel Cinderpaw", player->cellId, kSpot, 0.0, kLook);
            k.description = "Your Syndicate lieutenant, staring grimly down at the Royal Paw's canvas crate.";
        }
        startSumpScene(
            c, playerId, "sump_3_2_cargo", "Act III: The Unspeakable Cargo",
            "", "",
            "You peel back the oilcloth beside the ditch-buried bell clapper. Inside the slatted crate—not coin, not wine—lies a shivering young wolf, forelegs and hind paws bound in hemp, smelling sharp with sweet poppy-sedative and unmistakable Quickened ozone.",
            {},
            true, kId);
        return true;
    }

    // Act 3.3 I: Records Office corrupt priest letters (2-beat atmospheric stealth beat!)
    if (act == 3 && lmId == "poi_hq_old_stones" && obDone(q, 2) && !obDone(q, 3))
    {
        startSumpScene(
            c, playerId, "sump_3_3_records", "Act III: Flipping the Board I",
            "", "",
            "Candle-tallow drips onto ancient barrow rubbings as quiet footsteps fade down the Records Office aisle. Beneath a false stack of parchment sits a ciphered packet sealed in Royal Secretary wax—letters between Cedric Rook and a corrupt Concord prelate covering up missing tithe silver.",
            {"Slip the original packet cleanly into your satchel.",
             "Copy the seals and leave a decoy blank so Cedric won't notice right away."},
            true);
        if (auto it = tutorials_.find(playerId); it != tutorials_.end())
            tutorialTriggerSound(it->second, "doorRattle", false);
        return true;
    }

    // Act 3.3 II: Drowned Peat Boardwalk — visible Marsh Courier NPC + genuine branching choice!
    if (act == 3 && lmId == "poi_peat_boardwalk" && obDone(q, 2) && !obDone(q, 4))
    {
        auto* player = world_.entity(playerId);
        const std::string cId = "inst_sump_courier_" + playerId;
        if (player && !world_.entity(cId))
        {
            Vec2 cSpot{};
            if (!world_.findWalkableNear(player->cellId, {player->position.x + 1.6, player->position.y}, cSpot))
                cSpot = player->position;
            auto& cr = world_.addInstanceNpc(cId, "Palace Marsh Courier", player->cellId, cSpot, 3.14159,
                                             campaignWolfLook(cId, false, false, "male"));
            cr.description = "A rain-slicked private courier clutching a leather dispatch pouch stamped with Royal Secretary wax.";
        }
        startSumpScene(
            c, playerId, "sump_3_3_courier", "Act III: Flipping the Board II",
            "Palace Marsh Courier", cId,
            "/surprise Whoa—easy there! /fear You're blocking the whole boardwalk! If you're after coin I'm only carrying sealed dispatches for the Royal Secretary—please don't dump me in the bog!",
            {"Toss him a Syndicate purse: \"Hand over the dispatch pouch and vanish south. Never come back to Ridgemere.\"",
             "Pin him against the boardwalk rail: \"Open the pouch and sign a sworn statement naming Cedric Rook—right now.\""},
            false, cId);
        return true;
    }

    // Act 3.3 III: Palace Undercroft Grate — embezzlement ledgers (2-beat tension + audio cue!)
    if (act == 3 && lmId == "poi_palace_undercroft_grate" && obDone(q, 2) && !obDone(q, 5))
    {
        startSumpScene(
            c, playerId, "sump_3_3_vault", "Act III: Flipping the Board III",
            "", "",
            "Your Knucklebones Master Skeleton Key clicks softly in the bronze cabinet latch beside the undercroft grate. Beneath a false cedar tray lie duplicate Palace Logistics seals and Cedric Rook's private embezzlement ledgers—while faint, frightened whimpers drift up from the stone cells far below.",
            {"Copy the embezzlement ledgers and jam the grate latch open a hair for later.",
             "Copy the embezzlement ledgers cleanly and relock the tray without a sound."},
            true);
        if (auto it = tutorials_.find(playerId); it != tutorials_.end())
            tutorialTriggerSound(it->second, "stoneSlide", false);
        return true;
    }

    // Act 4.1: The Night of Knives at The Sump Cellar Pits (real courtyard 218.5, 118.5!)
    if (act == 4 && lmId == "poi_sump_fighting_pits" && !obDone(q, 1))
    {
        markObDone(*q, 0, playerId, now());
        storylines_.touch();
        journalViews_.erase(playerId);
        record(StoryBook);

        auto* player = world_.entity(playerId);
        if (!player)
            return false;

        const std::string cell = player->cellId;
        const std::string kId = "inst_sump_kestrel_" + playerId;
        const std::string dId = "inst_sump_dagny_ally_" + playerId;
        const std::string a1 = "inst_sump_knife_1_" + playerId;
        const std::string a2 = "inst_sump_knife_2_" + playerId;
        const Entity* realK = world_.entity("rm_sump_lieutenant_kestrel");
        Appearance kLook = realK ? Appearance(realK->appearance) : campaignWolfLook("kestrel", false, false, "female");
        const Entity* realD = world_.entity("rm_dagny_ropeley");
        Appearance dLook = realD ? Appearance(realD->appearance) : campaignWolfLook("dagny", true, false, "female");

        Vec2 kSpot{}, dSpot{}, e1Spot{}, e2Spot{};
        if (!world_.findWalkableNear(cell, {player->position.x - 1.4, player->position.y - 0.8}, kSpot))
            kSpot = player->position;
        if (!world_.findWalkableNear(cell, {player->position.x - 1.4, player->position.y + 1.2}, dSpot))
            dSpot = player->position;
        if (!world_.findWalkableNear(cell, {player->position.x + 2.4, player->position.y - 0.4}, e1Spot))
            e1Spot = {player->position.x + 1.8, player->position.y};
        if (!world_.findWalkableNear(cell, {player->position.x + 2.8, player->position.y + 1.0}, e2Spot))
            e2Spot = e1Spot;

        const std::string dagHow = choiceOf(q, "dagny", "bribe");
        const bool dagFights = (dagHow != "setup");
        const auto* dq = storylines_.find("sump-side-debt-" + playerId);
        const bool orlaWarned = (choiceOf(q, "orla") == "loyal") || (dq && choiceOf(dq, "debt_how") == "recruit");
        if (!world_.entity(kId))
        {
            auto& k = world_.addInstanceNpc(kId, "Kestrel Cinderpaw", cell, kSpot, 0.0, kLook);
            k.description = "Your Syndicate crewmate, teeth bared beside a rain-slick stack of crates.";
            k.leaderId = playerId;
            k.pace = 3;
        }
        if (!world_.entity(dId))
        {
            auto& d = world_.addInstanceNpc(dId, "Sergeant Dagny Ropeley", cell, dSpot, 0.0, dLook);
            d.description = "Your compromised Watch sergeant, keeping regular patrols turned away from the courtyard.";
            if (dagFights)
                d.leaderId = playerId;
            d.pace = 3;
        }
        if (!world_.entity(a1))
        {
            auto& e = world_.addInstanceNpc(a1, "Royal Paw's Night-Knife", cell, e1Spot, 3.14159,
                                            campaignWolfLook(a1, false, true, "male"));
            e.description = "An unbadged Palace enforcer carrying oil-soaked rags and a dark iron blade.";
            e.hurt = orlaWarned ? 40.0 : (dagHow == "bribe" ? 30.0 : 22.0);
            e.pace = 3;
        }
        if (!world_.entity(a2))
        {
            auto& e = world_.addInstanceNpc(a2, "Palace Arsonist", cell, e2Spot, 3.14159,
                                            campaignWolfLook(a2, false, false, "male"));
            e.description = "A hired arsonist sent by Cedric Rook to burn the Sump Syndicate to ash.";
            e.hurt = orlaWarned ? 50.0 : (dagHow == "bribe" ? 42.0 : 35.0);
            e.pace = 3;
        }

        const std::string warnLine = orlaWarned
            ? "/alert Orla's runner got word to us ten minutes early! /satisfied We soaked their oil-packs before they even crossed the alley—now finish Cedric Rook's Night-Knives!"
            : "/alert Torches in the alley! /anger Cedric Rook sent his unbadged Night-Knives with oil flasks to burn the Sump down—hold the courtyard with us!";

        TutorialInstance inst;
        inst.origin = "sump_4_1_knives";
        inst.title = "Act IV: The Night of Knives";
        inst.cellId = cell;
        inst.step = 20;
        inst.subPhase = 0;
        inst.totalSteps = 1;
        inst.phaseAt = world_.time();
        inst.playerLocked = true;
        inst.partnerId = kId;
        inst.crumId = dId;
        inst.guardIds = {a1, a2};

        world_.cancelTravel(playerId);
        player->velocity = {};
        player->path.clear();
        player->facing = std::atan2(e1Spot.y - player->position.y, e1Spot.x - player->position.x);
        tutorialTriggerSound(inst, "doorKnock", true, e1Spot.x, e1Spot.y);
        tutorialShowCutscene(inst, "sump_4_1_rally", "Kestrel Cinderpaw", kId, warnLine);
        tutorials_[playerId] = std::move(inst);
        updateMovementModes();
        if (c)
            sendSnapshot(c);
        return true;
    }

    // Sidequest 1: The Fence's Wishlist — Grayrock Hedgerow Signal-Cache (live groundsman + 2-beat stealth choice!)
    if (lmId == "poi_grayrock_watch_cache")
    {
        const std::string sqId = "sump-side-fence-" + playerId;
        if (auto* sq = storylines_.find(sqId); sq && sq->state == "running" && !obDone(sq, 0))
        {
            auto* player = world_.entity(playerId);
            const std::string gId = "inst_sump_grayrock_guard_" + playerId;
            if (player && !world_.entity(gId))
            {
                Vec2 gSpot{};
                if (!world_.findWalkableNear(player->cellId, {player->position.x + 2.8, player->position.y - 1.2}, gSpot))
                    gSpot = player->position;
                auto& g = world_.addInstanceNpc(gId, "Grayrock Estate Groundsman", player->cellId, gSpot, 0.4,
                                                campaignWolfLook(gId, false, false, "male"));
                g.description = "A lantern-bearing Grayrock groundsman scanning the cliffside hedgerow.";
            }
            startSumpScene(
                c, playerId, "sump_side_fence_loot", "Underworld Job: The Fence's Wishlist",
                "", "",
                "Lantern-light sweeps across the wet thorns as a Grayrock groundsman paces past the cliff wall. Beneath the roots sits Karin's lacquered estate lockbox—and tucked right beside it, an unlocked pouch holding House Grayrock's private wine-shipment tally.",
                {"Take only the lacquered lockbox and melt back into the fog cleanly.",
                 "Risk an extra heartbeat to lift the private wine-shipment ledger as well (+15c bonus)."},
                true, gId);
            if (auto it = tutorials_.find(playerId); it != tutorials_.end())
                tutorialTriggerSound(it->second, "footstep", false);
            return true;
        }
    }

    // Sidequest 3: The Sump Fighting Pits (gated on Syndicate campaign membership, never hijacking strangers, Sump Act 4.1, Warden Act 3.2, or Watch Act 1.2a!)
    const auto* wq = storylines_.find("warden-campaign-" + playerId);
    const bool wardenNeedsWharf = wq && wq->state == "running" && !wq->steps.empty() &&
        wq->steps[0].title.find("Act III") != std::string::npos && obDone(wq, 0) && !obDone(wq, 2);
    const auto* watchQ = storylines_.find("watch-campaign-" + playerId);
    const bool watchNeedsPits = watchQ && watchQ->state == "running" && !watchQ->steps.empty() &&
        watchQ->steps[0].title.find("Act I") != std::string::npos && obDone(watchQ, 0) && !obDone(watchQ, 1);
    if (lmId == "poi_sump_fighting_pits" && q != nullptr && !(act == 4 && !obDone(q, 1)) && !wardenNeedsWharf && !watchNeedsPits)
    {
        const std::string sqId = "sump-side-pits-" + playerId;
        auto* sq = storylines_.find(sqId);
        if (!sq || (sq->state == "running" && !obDone(sq, 1)))
        {
            auto* player = world_.entity(playerId);
            if (!player)
                return false;
            const std::string bId = "inst_sump_pit_brawler_" + playerId;
            Vec2 bSpot{};
            if (!world_.findWalkableNear(player->cellId, {player->position.x + 2.2, player->position.y}, bSpot))
                bSpot = {player->position.x + 1.6, player->position.y};
            if (!world_.entity(bId))
            {
                auto& b = world_.addInstanceNpc(bId, "Brack, Sump Pit Brawler", player->cellId, bSpot, 3.14159,
                                                campaignWolfLook(bId, false, false, "male"));
                b.description = "A broad, scar-knuckled bare-paw champion grinning inside the chalk circle.";
                b.hurt = 30.0;
                b.pace = 3;
            }
            TutorialInstance inst;
            inst.origin = "sump_side_pits_bout";
            inst.title = "Underworld Job: The Sump Fighting Pits";
            inst.cellId = player->cellId;
            inst.step = 20;
            inst.subPhase = 0;
            inst.totalSteps = 1;
            inst.phaseAt = world_.time();
            inst.playerLocked = true;
            inst.guardIds = {bId};
            world_.cancelTravel(playerId);
            player->velocity = {};
            player->path.clear();
            player->facing = std::atan2(bSpot.y - player->position.y, bSpot.x - player->position.x);
            tutorialShowCutscene(
                inst, "sump_pit_intro", "Brack, Sump Pit Brawler", bId,
                "/amused Look who wandered into the chalk ring! /cruel Odds are three-to-one against you, runner—you stepping in to fight fair, or trying to rig my water-gourd first?",
                {"Step into the chalk circle and fight him straight.",
                 "Slip Kestrel's drowsy herb into his water-gourd before the bell (easier bout).",
                 "Back out for now."});
            tutorials_[playerId] = std::move(inst);
            updateMovementModes();
            if (c)
                sendSnapshot(c);
            return true;
        }
    }

    return false;
}

// Private party-shared instanced scenes when entering The Administrative Wing (Act 2.3 / Act 4.2, from ANY door/stairs!)
// or The Knucklebones (Act 4.3 Finale)!
bool Game::enterSumpCampaignInstance(const std::string& playerId, const Door& door)
{
    const auto* srcCell = world_.cell(door.cellId);
    const auto* targetCell = world_.cell(door.targetCell);
    if (!srcCell || !targetCell || targetCell->outdoors)
        return false;
    if (srcCell->id.rfind("inst_", 0) == 0)
        return false;

    const auto* party = parties_.of(playerId);
    const std::string groupKey = party ? party->id : playerId;

    auto findNeeding = [&](int wantAct, std::size_t prevDone, std::size_t curNotDone) -> bool {
        auto check = [&](const std::string& who) {
            const auto* q = storylines_.find("sump-campaign-" + who);
            return q && q->state == "running" && sumpActOf(q) == wantAct && obDone(q, prevDone) && !obDone(q, curNotDone);
        };
        if (check(playerId))
            return true;
        if (party)
            for (const auto& m : party->members)
                if (check(m))
                    return true;
        return false;
    };

    // 1. Administrative Wing: Act 2.3 (The Royal Paw's Leash) OR Act 4.2 (The Cornered Rat)
    if (targetCell->id == "r2_the_administrative_wing")
    {
        const bool isLeash = findNeeding(2, 2, 3);
        const bool isCorner = findNeeding(4, 1, 2);
        if (!isLeash && !isCorner)
            return false;

        const std::string instId = std::string(isCorner ? "inst_sump_admin_corner_" : "inst_sump_admin_leash_") + groupKey;
        if (!world_.cell(instId))
        {
            if (!world_.cloneIndoorInstance("r2_the_administrative_wing", instId))
                return false;
            const auto* ic = world_.cell(instId);
            const Entity* realCedric = world_.entity("rmx_cedric_rook");
            Appearance cLook = realCedric ? Appearance(realCedric->appearance) : campaignWolfLook("cedric_rook", false, true, "male");
            Vec2 center = ic ? Vec2{ic->width * 0.5, ic->height * 0.5} : Vec2{24.0, 12.0};
            Vec2 cSpot{};
            if (!world_.findWalkableNear(instId, center, cSpot))
                cSpot = center;
            auto& rook = world_.addInstanceNpc("inst_cedric_" + instId, "Royal Paw Cedric Rook", instId, cSpot,
                                               std::atan2(door.arrival.y - cSpot.y, door.arrival.x - cSpot.x), cLook);
            rook.description = "Ridgemere's Royal Paw—tall, silver-grey, with calculating amber eyes behind a flawless ribbon of office.";
            rook.age = 44;
            rook.pace = 2;

            if (isLeash)
            {
                const Entity* realV = world_.entity("rm_sump_broker_verrick");
                Appearance vLook = realV ? Appearance(realV->appearance) : campaignWolfLook("verrick", false, false, "male");
                Vec2 vSpot{};
                if (!world_.findWalkableNear(instId, {cSpot.x - 2.2, cSpot.y + 1.2}, vSpot))
                    vSpot = cSpot;
                auto& ver = world_.addInstanceNpc("inst_verrick_" + instId, "Verrick Coalwhisker", instId, vSpot,
                                                  std::atan2(cSpot.y - vSpot.y, cSpot.x - vSpot.x), vLook);
                ver.description = "Verrick stands stiffly beside the marble pillars, jaws tight as he listens to the Royal Paw.";
                ver.age = 38;
                ver.pace = 2;
            }
        }
        world_.cancelTravel(playerId);
        if (!world_.teleport(playerId, instId, door.arrival.x, door.arrival.y).ok)
            return false;
        if (auto* p = world_.entity(playerId))
        {
            p->velocity = {};
            p->path.clear();
            if (const auto* ic = world_.cell(instId))
                p->facing = std::atan2(ic->height * 0.5 - p->position.y, ic->width * 0.5 - p->position.x);
        }
        updateMovementModes();
        if (auto* c = clientOf(playerId))
            sendSnapshot(c);
        return true;
    }

    // 2. The Knucklebones: Act 4.3 Finale (The Free Passage Act celebration!)
    if (targetCell->id == "r2_the_knucklebones" && findNeeding(4, 2, 3))
    {
        const std::string instId = "inst_knucklebones_finale_" + groupKey;
        if (!world_.cell(instId))
        {
            if (!world_.cloneIndoorInstance("r2_the_knucklebones", instId))
                return false;
            const Entity* realV = world_.entity("rm_sump_broker_verrick");
            Appearance vLook = realV ? Appearance(realV->appearance) : campaignWolfLook("verrick", false, false, "male");
            const Entity* realK = world_.entity("rm_sump_lieutenant_kestrel");
            Appearance kLook = realK ? Appearance(realK->appearance) : campaignWolfLook("kestrel", false, false, "female");
            auto& ver = world_.addInstanceNpc("inst_verrick_" + instId, "Verrick Coalwhisker", instId, {6.5, 10.5}, 3.14159, vLook);
            ver.description = "Verrick holds up the stamped Municipal Commerce & Transit Reform Act with a triumphant grin.";
            auto& kes = world_.addInstanceNpc("inst_kestrel_" + instId, "Kestrel Cinderpaw", instId, {7.5, 8.8}, 2.6, kLook);
            kes.description = "Kestrel raises an ale mug beside the Knucklebones chalk-ledger.";
        }
        world_.cancelTravel(playerId);
        if (!world_.teleport(playerId, instId, 1.5, 10.5).ok)
            return false;
        if (auto* p = world_.entity(playerId))
        {
            p->velocity = {};
            p->path.clear();
            p->facing = 0.0;
        }
        updateMovementModes();
        if (auto* c = clientOf(playerId))
            sendSnapshot(c);
        return true;
    }

    return false;
}

// Launch private instanced scenes upon arrival, tick active combat/choreography, and clean up safely!
void Game::sumpCampaignTick(double real)
{
    const double nowT = world_.time();

    // 1. Clean up empty private campaign instances.
    std::vector<std::string> emptyInst;
    for (const auto& [cid, cell] : world_.cells())
    {
        if (cid.rfind("inst_sump_admin_", 0) != 0 && cid.rfind("inst_knucklebones_finale_", 0) != 0)
            continue;
        bool occ = false;
        for (const Entity* e : world_.entitiesIn(cid))
            if (e && !e->npc)
            {
                occ = true;
                break;
            }
        if (!occ)
            emptyInst.push_back(cid);
    }
    for (const auto& cid : emptyInst)
        world_.removeInstanceCell(cid);

    // 2. Auto-start private indoor scenes for players entering Administrative Wing / Knucklebones finale.
    for (auto* conn : clients_)
    {
        if (!conn || conn->entityId.empty())
            continue;
        const std::string& playerId = conn->entityId;
        auto* player = world_.entity(playerId);
        if (!player || player->dead || world_.inBattle(playerId) || tutorials_.count(playerId))
            continue;

        auto* q = storylines_.find("sump-campaign-" + playerId);
        if (!q || q->state != "running")
            continue;

        if (player->cellId.rfind("inst_sump_admin_leash_", 0) == 0 && sumpActOf(q) == 2 && obDone(q, 2) && !obDone(q, 3))
        {
            const std::string rookId = "inst_cedric_" + player->cellId;
            const std::string verId = "inst_verrick_" + player->cellId;
            if (!world_.entity(rookId))
                continue;
            TutorialInstance inst;
            inst.origin = "sump_2_3_leash";
            inst.title = "Act II: The Royal Paw's Leash";
            inst.cellId = player->cellId;
            inst.returnCell = "r2_the_administrative_wing";
            inst.returnPos = player->position;
            inst.step = 20;
            inst.subPhase = 0;
            inst.totalSteps = 1;
            inst.phaseAt = nowT;
            inst.playerLocked = true;
            inst.crumId = rookId;
            inst.verrickId = verId;
            inst.soundKey = "admin_leash_door_" + std::to_string(++inst.seq);
            inst.soundCue = "doorRattle";
            inst.hasSoundPos = true;
            inst.soundX = player->position.x;
            inst.soundY = player->position.y;
            tutorialTriggerFade(inst, "in", "", "", 1200);
            world_.cancelTravel(playerId);
            player->velocity = {};
            player->path.clear();
            tutorials_[playerId] = std::move(inst);
            updateMovementModes();
            sendSnapshot(conn);
        }
        else if (player->cellId.rfind("inst_sump_admin_corner_", 0) == 0 && sumpActOf(q) == 4 && obDone(q, 1) && !obDone(q, 2))
        {
            const std::string rookId = "inst_cedric_" + player->cellId;
            if (!world_.entity(rookId))
                continue;
            TutorialInstance inst;
            inst.origin = "sump_4_2_corner";
            inst.title = "Act IV: The Cornered Rat";
            inst.cellId = player->cellId;
            inst.returnCell = "r2_the_administrative_wing";
            inst.returnPos = player->position;
            inst.step = 20;
            inst.subPhase = 0;
            inst.totalSteps = 1;
            inst.phaseAt = nowT;
            inst.playerLocked = true;
            inst.crumId = rookId;
            inst.soundKey = "admin_corner_door_" + std::to_string(++inst.seq);
            inst.soundCue = "doorKnock";
            inst.hasSoundPos = true;
            inst.soundX = player->position.x;
            inst.soundY = player->position.y;
            tutorialTriggerFade(inst, "in", "", "", 1200);
            world_.cancelTravel(playerId);
            player->velocity = {};
            player->path.clear();
            tutorials_[playerId] = std::move(inst);
            updateMovementModes();
            sendSnapshot(conn);
        }
        else if (player->cellId.rfind("inst_knucklebones_finale_", 0) == 0 && sumpActOf(q) == 4 && obDone(q, 2) && !obDone(q, 3))
        {
            const std::string verId = "inst_verrick_" + player->cellId;
            const std::string kesId = "inst_kestrel_" + player->cellId;
            if (!world_.entity(verId))
                continue;
            TutorialInstance inst;
            inst.origin = "sump_4_3_finale";
            inst.title = "Act IV: The Free Passage Act";
            inst.cellId = player->cellId;
            inst.returnCell = "r2_the_knucklebones";
            inst.returnPos = {4.5, 10.5};
            inst.step = 20;
            inst.subPhase = 0;
            inst.totalSteps = 1;
            inst.phaseAt = nowT;
            inst.playerLocked = true;
            inst.verrickId = verId;
            inst.partnerId = kesId;
            inst.soundKey = "kb_finale_door_" + std::to_string(++inst.seq);
            inst.soundCue = "doorRattle";
            inst.hasSoundPos = true;
            inst.soundX = 0.8;
            inst.soundY = 10.5;
            tutorialTriggerFade(inst, "in", "", "", 1200);
            world_.cancelTravel(playerId);
            player->velocity = {};
            player->path.clear();
            tutorials_[playerId] = std::move(inst);
            updateMovementModes();
            sendSnapshot(conn);
        }
    }

    // 3. Tick active Sump Campaign scenes (step == 20): choreography, combat completion, and cell-exit cleanup!
    std::vector<std::string> leftCellCleanup;
    for (auto& [playerId, inst] : tutorials_)
    {
        if (inst.step != 20)
            continue;
        auto* player = world_.entity(playerId);
        Connection* conn = clientOf(playerId);
        if (!player || player->cellId != inst.cellId)
        {
            leftCellCleanup.push_back(playerId);
            continue;
        }
        const double elapsed = nowT - inst.phaseAt;

        // Act 2.2 Hostile Takeover combat watch:
        if (inst.origin == "sump_2_2_ambush" && inst.subPhase == 1)
        {
            if (elapsed >= 1.2 && !world_.inBattle(playerId))
            {
                const bool playerLost = player->downedLeft > 0.0 || player->hurt >= 99.0;
                if (playerLost)
                {
                    world_.reviveTutorialEntity(playerId, 100.0);
                    if (!inst.partnerId.empty())
                        world_.reviveTutorialEntity(inst.partnerId, 100.0);
                    for (const auto& gid : inst.guardIds)
                        world_.reviveTutorialEntity(gid, 60.0);
                    sRepositionFoesNear(world_, *player, inst.guardIds);
                    inst.phaseAt = nowT + 1.5;
                    std::vector<std::string> extras(inst.guardIds.begin() + 1, inst.guardIds.end());
                    const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extras);
                    if (!res.ok)
                        leftCellCleanup.push_back(playerId);
                    else if (conn)
                        sendSnapshot(conn);
                }
                else
                {
                    for (const auto& gid : inst.guardIds)
                    {
                        inst.downedGuards.insert(gid);
                        if (auto* g = world_.entity(gid))
                        {
                            g->downedLeft = 999.0;
                            g->state = "downed";
                            g->posture = "lying";
                            g->hurt = 100.0;
                        }
                    }
                    player->hurt = std::min(player->hurt, 15.0);
                    player->downedLeft = 0.0;
                    player->stamina = 100.0;
                    player->injuries.clear();
                    inst.playerLocked = true;
                    inst.subPhase = 2;
                    inst.phaseAt = nowT;
                    const auto* q2 = storylines_.find("sump-campaign-" + playerId);
                    const std::string tName = townLabelOf(choiceOf(q2, "town", "sunfields"));
                    tutorialShowCutscene(
                        inst, "sump_2_2_won", "Kestrel Cinderpaw", inst.partnerId,
                        "/happy That settles who runs " + tName + "! /satisfied Those freeloaders won't be back. Now go buy the local contact's silence so our crates move quiet—I'll stash the gear.",
                        {});
                    updateMovementModes();
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            continue;
        }

        // Act 4.1 Night of Knives courtyard combat watch:
        if (inst.origin == "sump_4_1_knives" && inst.subPhase == 3)
        {
            if (elapsed >= 1.2 && !world_.inBattle(playerId))
            {
                const bool playerLost = player->downedLeft > 0.0 || player->hurt >= 99.0;
                if (playerLost)
                {
                    world_.reviveTutorialEntity(playerId, 100.0);
                    if (!inst.partnerId.empty())
                        world_.reviveTutorialEntity(inst.partnerId, 100.0);
                    if (!inst.crumId.empty())
                        world_.reviveTutorialEntity(inst.crumId, 100.0);
                    for (const auto& gid : inst.guardIds)
                        world_.reviveTutorialEntity(gid, 60.0);
                    sRepositionFoesNear(world_, *player, inst.guardIds);
                    inst.phaseAt = nowT + 1.5;
                    std::vector<std::string> extras(inst.guardIds.begin() + 1, inst.guardIds.end());
                    const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extras);
                    if (!res.ok)
                        leftCellCleanup.push_back(playerId);
                    else if (conn)
                        sendSnapshot(conn);
                }
                else
                {
                    for (const auto& gid : inst.guardIds)
                    {
                        inst.downedGuards.insert(gid);
                        if (auto* g = world_.entity(gid))
                        {
                            g->downedLeft = 999.0;
                            g->state = "downed";
                            g->posture = "lying";
                            g->hurt = 100.0;
                        }
                    }
                    player->hurt = std::min(player->hurt, 15.0);
                    player->downedLeft = 0.0;
                    player->stamina = 100.0;
                    player->injuries.clear();
                    inst.playerLocked = true;
                    inst.subPhase = 4;
                    inst.phaseAt = nowT;
                    const bool dagHere = !inst.crumId.empty() && world_.entity(inst.crumId) != nullptr;
                    tutorialShowCutscene(
                        inst, "sump_4_1_won", "Kestrel Cinderpaw", inst.partnerId,
                        dagHere ? "/satisfied Every last oil flask quenched in the mud! /stern Dagny's got the alley blocked off—take the bound treason dossier up to The Administrative Wing and finish Cedric Rook!"
                                : "/satisfied Every last oil flask quenched in the mud—even without Dagny's badge! /stern Take the bound treason dossier up to The Administrative Wing and put the velvet noose around Cedric Rook's throat!",
                        {});
                    updateMovementModes();
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            continue;
        }

        // Sidequest 3: Sump Pit Brawler combat watch:
        if (inst.origin == "sump_side_pits_bout" && inst.subPhase == 1)
        {
            if (elapsed >= 1.2 && !world_.inBattle(playerId))
            {
                const auto* b = !inst.guardIds.empty() ? world_.entity(inst.guardIds[0]) : nullptr;
                const bool won = player->downedLeft <= 0.0 && player->hurt < 99.0;
                if (!won)
                {
                    world_.reviveTutorialEntity(playerId, 100.0);
                    const auto* sqP = storylines_.find("sump-side-pits-" + playerId);
                    const bool rigged = sqP && choiceOf(sqP, "pit_rig") == "rigged";
                    if (b)
                        world_.reviveTutorialEntity(inst.guardIds[0], rigged ? 45.0 : 60.0);
                    sRepositionFoesNear(world_, *player, inst.guardIds);
                    inst.phaseAt = nowT + 1.5;
                    const auto res = world_.startTutorialBattle(playerId, inst.guardIds[0]);
                    if (!res.ok)
                        leftCellCleanup.push_back(playerId);
                    else if (conn)
                        sendSnapshot(conn);
                }
                else
                {
                    if (auto* bm = world_.entity(inst.guardIds[0]))
                    {
                        inst.downedGuards.insert(bm->id);
                        bm->downedLeft = 999.0;
                        bm->state = "downed";
                        bm->posture = "lying";
                        bm->hurt = 100.0;
                    }
                    player->hurt = std::min(player->hurt, 15.0);
                    player->downedLeft = 0.0;
                    player->stamina = 100.0;
                    player->injuries.clear();
                    inst.playerLocked = true;
                    inst.subPhase = 2;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(
                        inst, "sump_pit_won", "", "",
                        "The chalk ring erupts in cheers as Brack hits the cobbles flat on his back! Wharf crews toss copper across the flagstones—head back to Karin Ashgate at The Knucklebones to collect your payout.",
                        {}, true);
                    updateMovementModes();
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            continue;
        }

        // Act 2.3 (Royal Paw's Leash) intro walk inside private Administrative Wing:
        if (inst.origin == "sump_2_3_leash")
        {
            auto* rook = world_.entity(inst.crumId);
            auto* ver = !inst.verrickId.empty() ? world_.entity(inst.verrickId) : nullptr;
            if (inst.subPhase == 0 && rook)
            {
                Vec2 goal{rook->position.x, rook->position.y + (player->position.y < rook->position.y ? -2.2 : 2.2)};
                if (std::hypot(goal.x - player->position.x, goal.y - player->position.y) > 0.4 && elapsed < 2.6)
                {
                    walkNpcToward(world_, *player, goal, 2.2, real);
                }
                else
                {
                    player->velocity = {};
                    player->facing = std::atan2(rook->position.y - player->position.y, rook->position.x - player->position.x);
                    rook->facing = std::atan2(player->position.y - rook->position.y, player->position.x - rook->position.x);
                    inst.subPhase = 1;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(
                        inst, "sump_2_3_rook_0", "Royal Paw Cedric Rook", inst.crumId,
                        "/amused Ah—Verrick's bright new Lieutenant. /stern Do you know why Ridgemere's Watch didn't put torches to The Knucklebones last winter? Because *I* held their leash. And now your little empire out in the outlying towns owes me interest.",
                        {"What do you want from us, Cedric?",
                         "We don't wear anyone's collar."});
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            if (ver && rook)
            {
                const Vec2 lookTarget = inst.subPhase >= 3 ? player->position : rook->position;
                ver->facing = turnAngle(ver->facing, std::atan2(lookTarget.y - ver->position.y, lookTarget.x - ver->position.x), real * 4.5);
            }
            continue;
        }

        // Act 4.2 (The Cornered Rat) intro walk inside private Administrative Wing:
        if (inst.origin == "sump_4_2_corner" && inst.subPhase == 0)
        {
            auto* rook = world_.entity(inst.crumId);
            if (rook)
            {
                Vec2 goal{rook->position.x, rook->position.y + (player->position.y < rook->position.y ? -2.2 : 2.2)};
                if (std::hypot(goal.x - player->position.x, goal.y - player->position.y) > 0.4 && elapsed < 2.6)
                {
                    walkNpcToward(world_, *player, goal, 2.3, real);
                }
                else
                {
                    player->velocity = {};
                    player->facing = std::atan2(rook->position.y - player->position.y, rook->position.x - player->position.x);
                    rook->facing = std::atan2(player->position.y - rook->position.y, player->position.x - rook->position.x);
                    inst.subPhase = 1;
                    inst.phaseAt = nowT;
                    tutorialShowCutscene(
                        inst, "sump_4_2_rook_0", "Royal Paw Cedric Rook", inst.crumId,
                        "/surprise You?! /anger My Night-Knives were supposed to— /stern Guards! Someone get in here—",
                        {"Slam the bound treason dossier onto his marble desk.",
                         "\"Nobody's coming, Cedric. Your arsonists are in the Sump mud, and we've got everything.\""});
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            continue;
        }

        // Act 4.3 (The Free Passage Act Finale) intro walk inside private Knucklebones:
        if (inst.origin == "sump_4_3_finale" && inst.subPhase == 0)
        {
            auto* ver = world_.entity(inst.verrickId);
            if (ver)
            {
                Vec2 goal{4.5, 10.5};
                if (std::hypot(goal.x - player->position.x, goal.y - player->position.y) > 0.3 && elapsed < 2.2)
                {
                    walkNpcToward(world_, *player, goal, 2.0, real);
                }
                else
                {
                    player->velocity = {};
                    player->facing = 0.0;
                    inst.subPhase = 1;
                    inst.phaseAt = nowT;
                    const bool hadPip = storylines_.find("find-pip-" + playerId) != nullptr;
                    const auto* qs = storylines_.find("sump-campaign-" + playerId);
                    const std::string tName = townLabelOf(choiceOf(qs, "town", "sunfields"));
                    const std::string endPath = choiceOf(qs, "sump_ending", "free_passage");
                    const std::string endLead = endPath == "burn_rook"
                        ? "/happy Look at this parchment—and the bells just rang for Cedric Rook's arrest! /satisfied The *Municipal Commerce & Transit Reform Act* passed before Corra's guards even snapped irons on him. The Sump and " + tName + " are untouchable!"
                        : endPath == "shadow_cut"
                            ? "/happy Look at this parchment—plus a quiet Palace treasury tithe inked straight into your pocket! /satisfied Every Watch search-and-seizure warrant in the Sump and " + tName + "? Dead on the page."
                            : "/happy Look at this parchment—still warm from the Royal Secretary's wax! /satisfied The *Municipal Commerce & Transit Reform Act* passed the council an hour ago. Every Watch warrant in the Sump and " + tName + "? Dead on the page.";
                    tutorialShowCutscene(
                        inst, "sump_4_3_ver_0", "Verrick Coalwhisker", inst.verrickId,
                        endLead,
                        {hadPip ? "Raise a mug: \"For Pip—and for the Sump.\""
                                : "Raise a mug: \"To the Sump—and our own terms.\"",
                         "\"Cedric Rook thought he held our leash. Now we own the pen.\""});
                    if (conn)
                        sendSnapshot(conn);
                }
            }
            continue;
        }
    }

    // Safely clean up any outdoor campaign scene if the player walked out of the cell or battle failed to start.
    for (const auto& pid : leftCellCleanup)
    {
        auto it = tutorials_.find(pid);
        if (it == tutorials_.end())
            continue;
        const auto copy = it->second;
        tutorials_.erase(it);
        if (copy.partnerId.rfind("inst_sump_", 0) == 0)
            world_.removeInstanceNpc(copy.partnerId);
        if (copy.crumId.rfind("inst_sump_", 0) == 0)
            world_.removeInstanceNpc(copy.crumId);
        for (const auto& g : copy.guardIds)
            if (g.rfind("inst_sump_", 0) == 0)
                world_.removeInstanceNpc(g);
        updateMovementModes();
        if (auto* cc = clientOf(pid))
            sendSnapshot(cc);
    }
}

// Handle cutscene button/choice replies for all Sump Syndicate Campaign scenes (step == 20)!
bool Game::onSumpCampaignReply(Connection* c, const std::string& playerId, int index)
{
    auto it = tutorials_.find(playerId);
    if (it == tutorials_.end() || it->second.step != 20)
        return false;
    auto& inst = it->second;
    if (!inst.cutActive)
        return true;
    if (index < 0)
        index = 0;
    const double nowT = world_.time();
    const std::string qId = "sump-campaign-" + playerId;
    auto* q = storylines_.find(qId);

    auto finishScene = [&]() {
        tutorialClearCutscene(inst);
        inst.playerLocked = false;
        const std::string pId = inst.partnerId;
        const std::string cId = inst.crumId;
        const std::vector<std::string> gIds = inst.guardIds;
        tutorials_.erase(it);
        if (pId.rfind("inst_sump_", 0) == 0)
            world_.removeInstanceNpc(pId);
        if (cId.rfind("inst_sump_", 0) == 0)
            world_.removeInstanceNpc(cId);
        for (const auto& g : gIds)
            if (g.rfind("inst_sump_", 0) == 0)
                world_.removeInstanceNpc(g);
        updateMovementModes();
        if (c)
            sendSnapshot(c);
    };

    // --- Start Act I directly from Verrick (2-beat accept reaction!) ---
    if (inst.origin == "sump_start_act1")
    {
        if (inst.subPhase == 0)
        {
            if (index != 0)
            {
                finishScene();
                logEvent("conversation", playerId, "rm_sump_broker_verrick"); // Don't block Watch/Warden/Old Stones/Noble campaigns!
                return true;
            }
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "sump_start_act1_yes", "Verrick Coalwhisker", inst.partnerId,
                "/happy Good. Start up at The Heights Bell-Step—a snooty House factor wears a heavy silver signet ring that belongs in our drawer. Lift it clean, then collect Orla Rainworth's overdue slate in Market Square.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        finishScene();
        startSumpCampaignAct(c, playerId, 1, true);
        return true;
    }

    // --- Act 1.1a: Bell-Step Signet Ring (2-beat stealth choice!) ---
    if (inst.origin == "sump_1_1_ring")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            if (q) setChoice(*q, "ring_how", index == 0 ? "sleight" : "distract");
            if (index == 0)
            {
                tutorialShowCutscene(
                    inst, "sump_1_1_ring_sleight", "", "",
                    "The bronze hour-bell hums overhead as you brush his velvet shoulder in the drizzle. One silky flick of your claws and the heavy silver signet drops into your satchel without a single clink.",
                    {}, true);
            }
            else
            {
                tutorialShowCutscene(
                    inst, "sump_1_1_ring_distract", "House Grayrock Factor", inst.partnerId,
                    "/anger Watch your clumsy paws—my petitions are soaked! /indignant Blast the rain... /normal (While he scrambles for wet parchment, his heavy silver signet slips straight into your satchel.)",
                    {});
            }
            if (c) sendSnapshot(c);
            return true;
        }
        if (q)
        {
            markObDone(*q, 0, playerId, now());
            refreshSumpCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c)
            system(c, "Journal updated: Signet ring lifted! Head to Orla Rainworth (marked on your World Map) to collect Street Tax.");
        return true;
    }

    // --- Act 1.1b: Orla Rainworth Street Tax ---
    if (inst.origin == "sump_1_1_orla")
    {
        if (inst.subPhase == 0)
        {
            inst.lastReply = index;
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            if (index == 0)
            {
                if (q) setChoice(*q, "orla", "press");
                awardSumpReward(c, playerId, 2, "Collected Sump Street Tax from Market Square.", 25);
                tutorialShowCutscene(
                    inst, "sump_1_1_orla_press", "Orla Rainworth", inst.partnerId,
                    "/fear Alright—alright, take the twenty-five copper! /sad Just tell Verrick my slate is clear until next week, please...",
                    {"Pocket the copper and head for Watch Sergeant Dagny Ropeley."});
            }
            else
            {
                if (q)
                {
                    setChoice(*q, "orla", "loyal");
                    const auto* acc = world_.society().account(playerId);
                    if (!acc || acc->cash < 10)
                        setChoice(*q, "orla_tab", "owe10");
                }
                awardSumpReward(c, playerId, 2, "Secured a loyal Market Square informant for the Syndicate.", -10);
                tutorialShowCutscene(
                    inst, "sump_1_1_orla_loyal", "Orla Rainworth", inst.partnerId,
                    "/surprise You're covering my week yourself? /happy Bright One bless you—I won't forget it. If I ever hear Watch boots or hired knives moving toward the Sump, you'll be the very first wolf I send word to.",
                    {});
            }
            if (c) sendSnapshot(c);
            return true;
        }
        if (q)
        {
            markObDone(*q, 1, playerId, now());
            refreshSumpCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c)
            system(c, "Journal updated: Street Tax settled! Track down Watch Sergeant Dagny Ropeley next.");
        return true;
    }

    // --- Act 1.2: Buying the Badge (Dagny Ropeley — female!) ---
    if (inst.origin == "sump_1_2_dagny")
    {
        if (inst.subPhase == 0)
        {
            inst.lastReply = index;
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            if (index == 0)
            {
                if (q) setChoice(*q, "dagny", "bribe");
                tutorialShowCutscene(
                    inst, "sump_1_2_dagny_bribe", "Dagny Ropeley", inst.partnerId,
                    "/surprise You'd wipe my entire dice debt at The Knucklebones clean? /concern ...Fine. Take this week's south Wharf rotation sheet—and if the Sump ever needs a Watch patrol turned down the wrong lane, send word.",
                    {"Take the patrol roster and head for the Harbourmaster's Office."});
            }
            else if (index == 1)
            {
                if (q) setChoice(*q, "dagny", "blackmail");
                tutorialShowCutscene(
                    inst, "sump_1_2_dagny_bm", "Dagny Ropeley", inst.partnerId,
                    "/fear Keep that ledger out of sight! /desperation Fine—take the patrol rotation sheet! Just keep my name off the Keep's inquiry board!",
                    {"Take the patrol roster and head for the Harbourmaster's Office."});
            }
            else
            {
                if (q) setChoice(*q, "dagny", "setup");
                tutorialShowCutscene(
                    inst, "sump_1_2_dagny_set", "Dagny Ropeley", inst.partnerId,
                    "/anger You dirty little gutter-fang... /fear Put that House ring away! Here's the night patrol sheet—we're done talking!",
                    {"Take the patrol roster and head for the Harbourmaster's Office."});
            }
            if (c) sendSnapshot(c);
            return true;
        }
        if (q)
        {
            markObDone(*q, 2, playerId, now());
            refreshSumpCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c)
            system(c, "Journal updated: Watch Sergeant Dagny Ropeley is in your pocket! Head to The Timberland Wharf Office to examine the Dispatch Ledger.");
        return true;
    }

    // --- Act 1.3a: Market Adjustment (Rival Spice Factor at Wharf Office) ---
    if (inst.origin == "sump_1_3_market")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            if (index == 0)
            {
                if (q) setChoice(*q, "spice", "rough");
                awardSumpReward(c, playerId, 2, "Intimidated the rival spice factor off Timberland Wharf.", 15);
                tutorialShowCutscene(
                    inst, "sump_1_3_rough", "Rival Spice Factor", inst.partnerId,
                    "/fear Stop—don't break the tally-boards! /desperation Fine—take fifteen copper from my desk tin! My spice barges cast off before dawn—we're out of Ridgemere!",
                    {});
            }
            else if (index == 1)
            {
                if (q) setChoice(*q, "spice", "poison");
                awardSumpReward(c, playerId, 3, "Quietly sabotaged the rival spice berth with night-rot.", 20);
                tutorialShowCutscene(
                    inst, "sump_1_3_poison", "", "",
                    "While the factor argues with a dock clerk, you dust his spice manifests and sample sacks with sour night-rot. By morning the Harbourmaster will quarantine his entire hold—and Verrick pays twenty copper extra for quiet work.",
                    {}, true);
            }
            else
            {
                if (q) setChoice(*q, "spice", "flip");
                awardSumpReward(c, playerId, 2, "Double-flipped the Wharf spice contract for double coin.", 35);
                tutorialShowCutscene(
                    inst, "sump_1_3_flip", "Rival Spice Factor", inst.partnerId,
                    "/surprise Double the fee to burn *his* berth slips instead? /happy Now *that's* proper Wharf business! Take thirty-five copper—and give Verrick my warmest regards.",
                    {});
            }
            if (c) sendSnapshot(c);
            return true;
        }
        if (q)
        {
            markObDone(*q, 3, playerId, now());
            refreshSumpCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c)
            system(c, "Journal updated: Market Adjustment settled! Deliver your cut to Verrick Coalwhisker at The Knucklebones.");
        return true;
    }

    // --- Act 1.3b: Promotion to Lieutenant & Launch Act II (2-beat reaction + Kestrel intro!) ---
    if (inst.origin == "sump_1_3_promote")
    {
        if (inst.subPhase == 0)
        {
            const std::string chosenTown = index == 1 ? "ochre" : (index == 2 ? "fenshore" : "sunfields");
            if (q) setChoice(*q, "town", chosenTown);
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const std::string townNote = chosenTown == "ochre"
                ? "/satisfied Ochre Canyon—red ore wagons and loose canyon tolls. Vex's toll-fangs hold the rock-shelter; Kestrel Cinderpaw will meet you on the road and back your claws."
                : chosenTown == "fenshore"
                    ? "/satisfied Fenshore—fogged boardwalks and quiet marsh skiffs. Mire-Tooth thinks he owns the landing; Kestrel Cinderpaw will meet you in the reeds and back your claws."
                    : "/satisfied Sunfields—orchard carts and rich farmstead lanes. Skarn's raiders hole up at the old apiary; Kestrel Cinderpaw will meet you out there and back your claws.";
            tutorialShowCutscene(
                inst, "sump_1_3_promote_react", "Verrick Coalwhisker", inst.partnerId,
                townNote + " /amused Clear them out, buy the local contact's silence, and keep your ears pricked.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        const int promoCoin = (q && choiceOf(q, "orla_tab") == "owe10") ? 20 : 30;
        if (q) markObDone(*q, 4, playerId, now());
        awardSumpReward(c, playerId, 8, "Proved your street-smarts and bought eyes inside the Watch.", promoCoin,
                        "key", "sump_skeleton_key", "Knucklebones Master Skeleton Key");
        finishScene();
        startSumpCampaignAct(c, playerId, 2, true);
        if (c)
            system(c, "Act I Complete! Promoted to Syndicate Lieutenant (+" + std::to_string(promoCoin) + " copper, Knucklebones Master Skeleton Key). Act II: Expanding the Territory has begun!");
        return true;
    }

    // --- Act 2.2: Hostile Takeover Ambush (with crisp thin-fight reaction beat!) ---
    if (inst.origin == "sump_2_2_ambush")
    {
        if (inst.subPhase == 0)
        {
            if (index == 1 && inst.guardIds.size() >= 2)
            {
                if (q) setChoice(*q, "town_takeover", "split");
                inst.subPhase = 10; // Reaction beat before removing second smuggler & launching 2v1!
                inst.phaseAt = nowT;
                const auto* m = world_.entity(inst.guardIds[1]);
                tutorialShowCutscene(
                    inst, "sump_2_2_split_react", m ? m->name : "Local Smuggler", inst.guardIds[1],
                    "/surprise Syndicate silver and a clean share? /satisfied Forget bleeding for this fool—I'm out! Good luck holding the road by yourself, boss!",
                    {});
                if (c) sendSnapshot(c);
                return true;
            }
            if (q) setChoice(*q, "town_takeover", "crush");
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            std::vector<std::string> extras(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extras);
            if (!res.ok)
            {
                if (c) system(c, "The freelance smugglers back down into the brush—the territory is yours!");
                if (q) { markObDone(*q, 1, playerId, now()); refreshSumpCampaignMarker(*q); storylines_.touch(); journalViews_.erase(playerId); record(StoryBook); }
                finishScene();
                return true;
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 10)
        {
            if (inst.guardIds.size() >= 2)
            {
                world_.removeInstanceNpc(inst.guardIds[1]);
                inst.guardIds.resize(1);
            }
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], {});
            if (!res.ok)
            {
                if (q) { markObDone(*q, 1, playerId, now()); refreshSumpCampaignMarker(*q); storylines_.touch(); journalViews_.erase(playerId); record(StoryBook); }
                finishScene();
                return true;
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            if (q)
            {
                markObDone(*q, 1, playerId, now());
                refreshSumpCampaignMarker(*q);
                storylines_.touch();
                journalViews_.erase(playerId);
                record(StoryBook);
            }
            finishScene();
            if (c)
                system(c, "Journal updated: Freelance smugglers driven off! Buy the silence of the local contact marked on your World Map.");
            return true;
        }
        return true;
    }

    // --- Act 2.2b: Buying the Local Town Contact (persists town_deal + town-specific voice!) ---
    if (inst.origin == "sump_2_2_bribe")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const auto* npcEnt = world_.entity(inst.partnerId);
            const std::string cName = npcEnt ? npcEnt->name : "Town Contact";
            if (q) setChoice(*q, "town_deal", index == 0 ? "cut" : "threat");
            if (index == 0)
            {
                tutorialShowCutscene(
                    inst, "sump_2_2_bribe_cut", cName, inst.partnerId,
                    "/satisfied A steady monthly cut beats dealing with back-road cutthroats any day. /normal Your Sump crates have a dry shed here from tonight on—oh, and a Palace courier dropped this black-ribboned summons for you. Royal Paw Cedric Rook wants you in The Administrative Wing.",
                    {});
            }
            else
            {
                tutorialShowCutscene(
                    inst, "sump_2_2_bribe_seal", cName, inst.partnerId,
                    "/fear Watch ink *and* a Knucklebones coin? /anxious Alright—keep the noise down and I won't look inside your crates. Wait—before you go, a Palace runner left a sealed summons for the Syndicate's new Lieutenant: Royal Paw Cedric Rook expects you in The Administrative Wing.",
                    {});
            }
            if (c) sendSnapshot(c);
            return true;
        }
        if (q)
        {
            markObDone(*q, 2, playerId, now());
            refreshSumpCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c)
            system(c, "Journal updated: Syndicate front established! Enter The Administrative Wing in Ridgemere to answer Royal Paw Cedric Rook's summons.");
        return true;
    }

    // --- Act 2.3: The Royal Paw's Leash (fixes non-sequitur on index 0 vs 1!) ---
    if (inst.origin == "sump_2_3_leash")
    {
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const std::string opener = (index == 0)
                ? "/amused Direct—I appreciate a wolf who skips the theatrics. "
                : "/cruel Spare me the street bravado—you're wearing my collar whether you like the iron or not. ";
            tutorialShowCutscene(
                inst, "sump_2_3_rook_1", "Royal Paw Cedric Rook", inst.crumId,
                opener + "/stern Here are your orders: pressure Watch Commander Corra Slagmore into opening south Wharf patrol gaps, lean on Harbourmaster Dagny Rustcot to spike Grayrock tariffs, and haul a *sealed cargo* out of Sunfields straight to my Palace gate. Fail, and the Watch hangs every wolf in The Knucklebones before sunrise.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "sump_2_3_ver_whisper", "Verrick Coalwhisker", inst.verrickId,
                "/stern Keep your muzzle shut until we're out of earshot, Lieutenant. /amused Cedric thinks he owns us—so we play along, smile nice, and skim every single scrap of treasonous ink that crosses his desk. Then we bury him.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            const std::string oldInst = inst.cellId;
            if (q)
                markObDone(*q, 3, playerId, now());
            awardSumpReward(c, playerId, 10, "Established a permanent Syndicate chapter outside Ridgemere.");
            finishScene();
            if (oldInst.rfind("inst_", 0) == 0)
            {
                Vec2 liveSpot{23.5, 4.5}, walkable{};
                if (world_.findWalkableNear("r2_the_administrative_wing", liveSpot, walkable))
                    liveSpot = walkable;
                world_.teleport(playerId, "r2_the_administrative_wing", liveSpot.x, liveSpot.y);
                bool anyLeft = false;
                for (const Entity* e : world_.entitiesIn(oldInst))
                    if (e && !e->npc) anyLeft = true;
                if (!anyLeft)
                    world_.removeInstanceCell(oldInst);
            }
            startSumpCampaignAct(c, playerId, 3, true);
            if (c)
                system(c, "Act II Complete! Act III: Dirty Work for Clean Paws has begun — check your World Map for Watch Commander Corra Slagmore.");
            return true;
        }
        return true;
    }

    // --- Act 3.1a: Corra Slagmore (Watch Patrol Gaps) ---
    if (inst.origin == "sump_3_1_corra")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            if (index == 0)
            {
                if (q) setChoice(*q, "corra", "cold");
                tutorialShowCutscene(
                    inst, "sump_3_1_corra_cold", "Corra Slagmore", inst.partnerId,
                    "/anger The Royal Secretary's wax on a Sump gutter-note... /indignant I'll pull the south Wharf watch for two hours because the Palace seal commands it. Get out of my sight before I forget that ribbon.",
                    {"Leave the Watch Office and head for Harbourmaster Dagny Rustcot."});
            }
            else
            {
                if (q) setChoice(*q, "corra", "warned");
                tutorialShowCutscene(
                    inst, "sump_3_1_corra_warn", "Corra Slagmore", inst.partnerId,
                    "/surprise ...So Cedric Rook is playing both sides of the sea wall. /stern I'll leave the two-hour gap to follow the Palace seal—and I'll lock this signed order straight in my ironbox. If you ever bring that snake down, the Watch won't shed a tear.",
                    {"Nod once and head for Harbourmaster Dagny Rustcot."});
            }
            if (c) sendSnapshot(c);
            return true;
        }
        if (q)
        {
            markObDone(*q, 0, playerId, now());
            refreshSumpCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c)
            system(c, "Journal updated: Night patrol gap secured! Lean on Harbourmaster Dagny Rustcot next.");
        return true;
    }

    // --- Act 3.1b: Dagny Rustcot (Tariff Hike — distinct reactive branches!) ---
    if (inst.origin == "sump_3_1_rustcot")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            if (index == 0)
            {
                if (q) setChoice(*q, "rustcot", "threat");
                tutorialShowCutscene(
                    inst, "sump_3_1_rustcot_threat", "Dagny Rustcot", inst.partnerId,
                    "/anger Double tariffs on House Grayrock's wine barges... the merchants will howl all the way to the Heights! /indignant Fine—Cedric Rook's writ is stamped and logged. Tell him the Wharf remembers who forced its paw.",
                    {"Head south to Sunfields to inspect the Royal Paw's 'special cargo'."});
            }
            else
            {
                if (q) setChoice(*q, "rustcot", "warned");
                tutorialShowCutscene(
                    inst, "sump_3_1_rustcot_warn", "Dagny Rustcot", inst.partnerId,
                    "/surprise A heads-up before the backlash hits my clerks? /stern Hmph. You've got more sense than the wolf who signed this writ. I'll stamp the hike and keep my ledgers neat—just don't forget that promise when the storm breaks.",
                    {"Head south to Sunfields to inspect the Royal Paw's 'special cargo'."});
            }
            if (c) sendSnapshot(c);
            return true;
        }
        if (q)
        {
            markObDone(*q, 1, playerId, now());
            refreshSumpCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c)
            system(c, "Journal updated: Tariffs spiked! Travel to The Ditch-Buried Bell Clapper in Sunfields for the Royal Paw's cargo.");
        return true;
    }

    // --- Act 3.2: The Unspeakable Cargo (3-beat sensory reveal + choice + Kestrel plan!) ---
    if (inst.origin == "sump_3_2_cargo")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            tutorialShowCutscene(
                inst, "sump_3_2_kes_shock", "Kestrel Cinderpaw", inst.partnerId,
                "/fear Bright One preserve us... it's a bound Quickened pup! /anger Cedric Rook is trafficking Quickened young straight into his Palace undercroft—and hanging the Warden Order's wrath right over our necks!",
                {"Skim a wax-stamped copy of Cedric Rook's signed delivery orders before the wagon arrives.",
                 "Secretly rub Warden silver-moss onto the pup's cloak so the Whitefang Wardens can trace Cedric.",
                 "Seal the crate coldly and say nothing—leave zero trace back to the Sump."});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            std::string kesLine;
            if (index == 0)
            {
                if (q) setChoice(*q, "pup", "orders");
                kesLine = "/satisfied Smart—a copy of Cedric Rook's own wax-signed delivery orders. That alone will put his neck on a block before the Concord.";
            }
            else if (index == 1)
            {
                if (q) setChoice(*q, "pup", "warden_scent");
                kesLine = "/surprise Warden silver-moss rubbed right into the cloak lining? /satisfied If Whitefang Wardens catch that scent inside the Palace, Cedric Rook is ash.";
            }
            else
            {
                if (q) setChoice(*q, "pup", "cold");
                kesLine = "/doubt Ice in your veins, Lieutenant... /stern Even so, this crosses every line Verrick drew. We are not taking the fall for Cedric Rook's treason.";
            }
            tutorialShowCutscene(
                inst, "sump_3_2_flip", "Kestrel Cinderpaw", inst.partnerId,
                kesLine + " /stern We flip the board right now: hit the Records Office for his priest letters, the Drowned Peat Boardwalk for his courier, and the Palace Undercroft Grate for his embezzlement ledgers.",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (q)
        {
            markObDone(*q, 2, playerId, now());
            refreshSumpCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c)
            system(c, "Journal updated: Flipping the Board! Gather all three pieces of the Royal Paw's treason dossier (Records Office, Drowned Peat Boardwalk, Palace Undercroft Grate).");
        return true;
    }

    // --- Act 3.3 II: Marsh Courier (deducts real bribe coin when bribing!) ---
    if (inst.origin == "sump_3_3_courier")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            if (index == 0)
            {
                if (q) setChoice(*q, "courier", "bribed");
                awardSumpReward(c, playerId, 0, "Bribed the Palace Marsh Courier to vanish south.", -15);
                tutorialShowCutscene(
                    inst, "sump_3_3_cour_bribe", "Palace Marsh Courier", inst.partnerId,
                    "/surprise Fifteen Syndicate copper—enough to buy passage south out of the fens?! /satisfied Take the whole dispatch pouch. You never saw me, and Cedric Rook never will either.",
                    {});
            }
            else
            {
                if (q) setChoice(*q, "courier", "confessed");
                tutorialShowCutscene(
                    inst, "sump_3_3_cour_confess", "Palace Marsh Courier", inst.partnerId,
                    "/fear Don't throw me in the bog! /desperation Here—the dispatch pouch AND my signed mark naming Cedric Rook on every drop from Fenshore to the Palace! Just let me walk away!",
                    {});
            }
            if (c) sendSnapshot(c);
            return true;
        }
        bool allThreeDone = false;
        if (q)
        {
            markObDone(*q, 4, playerId, now());
            allThreeDone = obDone(q, 3) && obDone(q, 4) && obDone(q, 5);
            refreshSumpCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (allThreeDone)
        {
            awardSumpReward(c, playerId, 10, "Assembled an airtight treason and blackmail dossier on the Royal Paw.");
            startSumpCampaignAct(c, playerId, 4, true);
            if (c)
                system(c, "Act III Complete! You have enough treason to hang the Royal Paw twice over—and he knows it! Rush to The Sump Cellar Pits right now: his Night-Knives are marching on the Sump!");
        }
        else if (c)
        {
            system(c, "Journal updated: Marsh courier's dispatches secured! Check your World Map for the next Flipping the Board target.");
        }
        return true;
    }

    // --- Act 3.3 I & III (Records Office & Undercroft Vault — 2-beat tension!) ---
    if (inst.origin == "sump_3_3_records" || inst.origin == "sump_3_3_vault")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            if (inst.origin == "sump_3_3_records")
            {
                if (q) setChoice(*q, "records_how", index == 0 ? "original" : "decoy");
                tutorialShowCutscene(
                    inst, "sump_3_3_records_done", "", "",
                    index == 0 ? "You slide the wax-sealed originals beneath your cloak and slip past the lantern alcove before the archive clerk rounds the stacks."
                               : "You sketch every seal and signature onto oil-paper and leave a clean decoy stack behind—buying yourself precious hours before Rook realizes his vault is compromised.",
                    {}, true);
            }
            else
            {
                if (q) setChoice(*q, "vault_how", index == 0 ? "jammed" : "clean");
                tutorialShowCutscene(
                    inst, "sump_3_3_vault_done", "", "",
                    index == 0 ? "Every stolen tariff column copied—and you wedge a thin brass sliver under the grate latch so the captive pup below won't stay buried forever."
                               : "Every stolen tariff column copied down to the last copper. You relock the cedar tray without leaving a single claw-scratch behind.",
                    {}, true);
            }
            if (c) sendSnapshot(c);
            return true;
        }
        const std::size_t obIdx = inst.origin == "sump_3_3_records" ? 3 : 5;
        bool allThreeDone = false;
        if (q)
        {
            markObDone(*q, obIdx, playerId, now());
            allThreeDone = obDone(q, 3) && obDone(q, 4) && obDone(q, 5);
            refreshSumpCampaignMarker(*q);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (allThreeDone)
        {
            awardSumpReward(c, playerId, 10, "Assembled an airtight treason and blackmail dossier on the Royal Paw.");
            startSumpCampaignAct(c, playerId, 4, true);
            if (c)
                system(c, "Act III Complete! You have enough treason to hang the Royal Paw twice over—and he knows it! Rush to The Sump Cellar Pits right now: his Night-Knives are marching on the Sump!");
        }
        else if (c)
        {
            system(c, "Journal updated: Dossier piece secured! Check your World Map for the next Flipping the Board target.");
        }
        return true;
    }

    // --- Act 4.1: Night of Knives courtyard defense (real Dagny + Night-Knife taunt + post-fight Dagny beat!) ---
    if (inst.origin == "sump_4_1_knives")
    {
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const std::string dagHow = choiceOf(q, "dagny", "bribe");
            const std::string dagLine = dagHow == "bribe"
                ? "/stern You cleared my dice slate, so I'm paying my end—I steered two Watch patrols up toward Northgate and tipped off their flank! /anger Let's crush Cedric's hired torches!"
                : dagHow == "blackmail"
                    ? "/anxious Keep my name out of your ledger and I'll keep the honest Watch off this lane. /stern Let's finish these palace thugs fast!"
                    : "/anger You framed me with a stolen House ring, gutter-fang—don't expect me to bleed for your alley! /cruel Fight Cedric's knives yourself—I'm gone!";
            tutorialShowCutscene(
                inst, "sump_4_1_dagny", "Sergeant Dagny Ropeley", inst.crumId,
                dagLine,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 1)
        {
            if (choiceOf(q, "dagny") == "setup" && !inst.crumId.empty())
            {
                world_.removeInstanceNpc(inst.crumId);
                inst.crumId.clear();
            }
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const std::string leadId = !inst.guardIds.empty() ? inst.guardIds[0] : std::string{};
            tutorialShowCutscene(
                inst, "sump_4_1_taunt", "Royal Paw's Night-Knife", leadId,
                "/cruel Royal Paw's orders—burn the Sump warehouse to cinders and leave no Syndicate wolf breathing! /anger Torch the crates!",
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            std::vector<std::string> extras(inst.guardIds.begin() + 1, inst.guardIds.end());
            const auto res = world_.startScriptedBattle(playerId, inst.guardIds[0], extras);
            if (!res.ok)
            {
                if (q) { markObDone(*q, 1, playerId, now()); refreshSumpCampaignMarker(*q); storylines_.touch(); journalViews_.erase(playerId); record(StoryBook); }
                finishScene();
                return true;
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 4)
        {
            if (!inst.crumId.empty() && world_.entity(inst.crumId))
            {
                inst.subPhase = 5;
                inst.phaseAt = nowT;
                tutorialShowCutscene(
                    inst, "sump_4_1_dagny_after", "Sergeant Dagny Ropeley", inst.crumId,
                    "/stern I'll haul these unbadged torches into the alley before dawn—the Keep won't ask questions. /satisfied Go end Cedric Rook's leash before he finds another knife to hire.",
                    {});
                if (c) sendSnapshot(c);
                return true;
            }
            if (q)
            {
                markObDone(*q, 1, playerId, now());
                refreshSumpCampaignMarker(*q);
                storylines_.touch();
                journalViews_.erase(playerId);
                record(StoryBook);
            }
            finishScene();
            if (c)
                system(c, "Journal updated: The Night of Knives is broken! Enter The Administrative Wing to corner Royal Paw Cedric Rook.");
            return true;
        }
        if (inst.subPhase == 5)
        {
            if (q)
            {
                markObDone(*q, 1, playerId, now());
                refreshSumpCampaignMarker(*q);
                storylines_.touch();
                journalViews_.erase(playerId);
                record(StoryBook);
            }
            finishScene();
            if (c)
                system(c, "Journal updated: The Night of Knives is broken! Enter The Administrative Wing to corner Royal Paw Cedric Rook.");
            return true;
        }
        return true;
    }

    // --- Act 4.2: The Cornered Rat (fixes pronoun, pays off rustcot, adds REAL 3-way Ending Choice!) ---
    if (inst.origin == "sump_4_2_corner")
    {
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const std::string pup = choiceOf(q, "pup", "orders");
            const std::string cour = choiceOf(q, "courier", "bribed");
            const bool corraCopy = choiceOf(q, "corra") == "warned";
            const bool rustWarn = choiceOf(q, "rustcot") == "warned";
            const std::string courBit = cour == "confessed" ? "my marsh courier's signed confession" : "my marsh courier's sealed dispatch pouch";
            const std::string corraBit = corraCopy ? "—Watch Commander Slagmore has a copy of my Wharf stand-down order locked in her ironbox" : "";
            const std::string rustBit = rustWarn ? ", and Harbourmaster Rustcot's clerks already froze my Wharf manifests!" : "!";
            const std::string pupLine = pup == "warden_scent"
                ? "/fear Wait—Warden silver-moss?! You tagged the pup's cloak for the Whitefang Wardens, and you hold " + courBit + corraBit + rustBit
                : pup == "orders"
                    ? "/fear Those are my signed delivery orders... /desperation My own wax seal on Quickened pup trafficking, corrupt Concord letters, and " + courBit + corraBit + rustBit
                    : "/fear My corrupt priest letters, " + courBit + ", *and* the undercroft embezzlement ledgers" + corraBit + rustBit + " /desperation The King and the Concord would both hang me before noon!";
            tutorialShowCutscene(
                inst, "sump_4_2_rook_crack", "Royal Paw Cedric Rook", inst.crumId,
                pupLine + " /anxious What do you want?! Coin? A pardon?! Name your terms!",
                {"[FREE PASSAGE] \"Sign the Reform Act—strip Watch warrants from the Sump and our towns, and unlock the undercroft pup's cage tonight.\"",
                 "[SHADOW TITHE] \"Sign the Reform Act AND carve a permanent personal treasury tithe straight to me and Kestrel.\"",
                 "[BURN THE PAW] \"Sign the Reform Act first—then I'm still handing copies of your pup-trafficking ledger to Corra Slagmore and the Wardens.\""});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            inst.subPhase = 3;
            inst.phaseAt = nowT;
            const std::string endPath = index == 1 ? "shadow_cut" : (index == 2 ? "burn_rook" : "free_passage");
            if (q) setChoice(*q, "sump_ending", endPath);
            const std::string pup = choiceOf(q, "pup", "orders");
            const std::string rookSign = endPath == "burn_rook"
                ? "/fear You're going to sink me even AFTER I stamp the Act?! /anger Damn your Syndicate hide—take the parchment! If I go down in irons, half the Heights goes down with me!"
                : endPath == "shadow_cut"
                    ? "/sad ...A velvet noose with a golden clasp. /desperation Fine. Take the stamped Act and your quiet treasury draft—just burn the copies before morning."
                    : (pup == "cold"
                        ? "/sad ...A velvet noose. /desperation Fine. Take the stamped Act—I'll push it through the council before dusk and slip the undercroft pup out the canal gate. Just burn those copies."
                        : "/sad ...A velvet noose. /desperation Fine. Take the stamped Act—I'll push it through the council before dusk, free the undercroft pup tonight, and keep the Wardens off my door.");
            tutorialShowCutscene(
                inst, "sump_4_2_rook_sign", "Royal Paw Cedric Rook", inst.crumId,
                rookSign,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 3)
        {
            const std::string oldInst = inst.cellId;
            if (q)
            {
                markObDone(*q, 2, playerId, now());
                refreshSumpCampaignMarker(*q);
                storylines_.touch();
                journalViews_.erase(playerId);
                record(StoryBook);
            }
            finishScene();
            if (oldInst.rfind("inst_", 0) == 0)
            {
                Vec2 liveSpot{23.5, 4.5}, walkable{};
                if (world_.findWalkableNear("r2_the_administrative_wing", liveSpot, walkable))
                    liveSpot = walkable;
                world_.teleport(playerId, "r2_the_administrative_wing", liveSpot.x, liveSpot.y);
                bool anyLeft = false;
                for (const Entity* e : world_.entitiesIn(oldInst))
                    if (e && !e->npc) anyLeft = true;
                if (!anyLeft)
                    world_.removeInstanceCell(oldInst);
            }
            if (c)
                system(c, "Journal updated: Cedric Rook folded and signed the Free Passage Act! Return to The Knucklebones to celebrate with Verrick Coalwhisker.");
            return true;
        }
        return true;
    }

    // --- Act 4.3: The Free Passage Act Finale (echoes sump_ending, chosen town, pup fate & Pip!) ---
    if (inst.origin == "sump_4_3_finale")
    {
        if (inst.subPhase == 1)
        {
            inst.subPhase = 2;
            inst.phaseAt = nowT;
            const bool hadPip = storylines_.find("find-pip-" + playerId) != nullptr;
            const std::string endPath = choiceOf(q, "sump_ending", "free_passage");
            const std::string pupNote = endPath == "burn_rook"
                ? " Watch constables already pulled that Quickened pup safe out of Rook's cellar—and the Wardens won't be kicking down our door. "
                : (choiceOf(q, "vault_how") == "jammed" || endPath == "free_passage")
                    ? " Oh, and the little Quickened pup from Sunfields slipped out the canal gate safe before dawn—clean paws all around. "
                    : " ";
            const std::string kesToast = (hadPip && index == 0)
                ? "/sad To Pip—he didn't live to see the Sump walk free, /satisfied but from half-drowned in Ridgemere Bay to owning the Royal Paw's pen, you made every last one of them answer for him." + pupNote + "The whole Sump drinks on our tab tonight, Architect!"
                : hadPip
                    ? "/happy From half-drowned in Ridgemere Bay to owning the Royal Paw's pen!" + pupNote + "/satisfied The whole Sump is drinking on the Syndicate's tab tonight, Architect!"
                    : "/happy From Sump runner to owning the Royal Paw's pen!" + pupNote + "/satisfied The whole Sump is drinking on the Syndicate's tab tonight, Architect!";
            tutorialShowCutscene(
                inst, "sump_4_3_kes_toast", "Kestrel Cinderpaw", inst.partnerId,
                kesToast,
                {});
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            const std::string oldInst = inst.cellId;
            const std::string endPath = choiceOf(q, "sump_ending", "free_passage");
            const int finalCoin = endPath == "shadow_cut" ? 140 : 100;
            if (q)
            {
                markObDone(*q, 3, playerId, now());
                q->steps[0].marker = {};
                q->steps[0].text = "You broke the Night of Knives, cornered Royal Paw Cedric Rook with his own treason dossier, and forced through the Municipal Commerce & Transit Reform Act. The Sump Syndicate now moves freely across Ridgemere and " + townLabelOf(choiceOf(q, "town", "sunfields")) + ".";
                q->state = "completed";
                q->lastActivity = now();
                storylines_.touch();
                journalViews_.erase(playerId);
                record(StoryBook);
            }
            awardSumpReward(c, playerId, 10, "Forced through the Free Passage Act, breaking the Royal Paw's leash forever.", finalCoin,
                            "silver_tail_ring", "syndicate_velvet_signet", "Velvet Noose Ring of the Sump Syndicate",
                            "Architect of the Free Passage");
            finishScene();
            if (oldInst.rfind("inst_", 0) == 0)
            {
                Vec2 liveSpot{4.5, 10.5}, walkable{};
                if (world_.findWalkableNear("r2_the_knucklebones", liveSpot, walkable))
                    liveSpot = walkable;
                world_.teleport(playerId, "r2_the_knucklebones", liveSpot.x, liveSpot.y);
                bool anyLeft = false;
                for (const Entity* e : world_.entitiesIn(oldInst))
                    if (e && !e->npc) anyLeft = true;
                if (!anyLeft)
                    world_.removeInstanceCell(oldInst);
            }
            if (c)
                system(c, "CAMPAIGN COMPLETE: The Velvet Noose! Earned title 'Architect of the Free Passage', Velvet Noose Ring of the Sump Syndicate, and " + std::to_string(finalCoin) + " copper.");
            return true;
        }
        return true;
    }

    // --- Sidequest 1: The Fence's Wishlist ---
    if (inst.origin == "sump_side_fence_offer")
    {
        finishScene();
        if (index == 0)
        {
            const std::string sqId = "sump-side-fence-" + playerId;
            storylines::Storyline sq;
            sq.id = sqId;
            sq.kind = "personal";
            sq.source = "storykeeper";
            sq.owner = playerId;
            sq.title = "Underworld Job: The Fence's Wishlist";
            sq.premise = "Burgle a noble estate lockbox along the Grayrock cliffs and fence it to Karin Ashgate at The Knucklebones.";
            sq.state = "running";
            sq.began = now();
            sq.lastActivity = now();
            sq.participants[playerId] = {now(), -1};
            sq.tracking.insert(playerId);
            storylines::Step st;
            st.title = "The Fence's Wishlist";
            st.text = "Slip out to The Hedgerow Signal-Cache along the Grayrock cliffs, lift the noble estate lockbox, and bring it back to Karin Ashgate at The Knucklebones.";
            st.marker = sumpLandmarkMarker("poi_grayrock_watch_cache", "Burgle lockbox: The Hedgerow Signal-Cache", 24.0);
            storylines::Objective o1, o2;
            o1.kind = "told"; o1.line = "Search The Hedgerow Signal-Cache along the Grayrock cliffs for the noble lockbox.";
            o2.kind = "told"; o2.line = "Fence the stolen lockbox to Karin Ashgate at The Knucklebones.";
            st.objectives.push_back(std::move(o1));
            st.objectives.push_back(std::move(o2));
            sq.steps.push_back(std::move(st));
            storylines_.add(std::move(sq));
            journalViews_.erase(playerId);
            record(StoryBook);
            if (c) { system(c, "NEW SIDEQUEST: The Fence's Wishlist — The Hedgerow Signal-Cache is marked on your World Map."); sendSnapshot(c); }
        }
        else
        {
            logEvent("conversation", playerId, "rm_karin_ashgate");
        }
        return true;
    }
    if (inst.origin == "sump_side_fence_loot")
    {
        auto* sq = storylines_.find("sump-side-fence-" + playerId);
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            if (sq) setChoice(*sq, "fence_how", index == 1 ? "extra" : "clean");
            tutorialShowCutscene(
                inst, "sump_side_fence_done", "", "",
                index == 1 ? "The groundsman's lantern sweeps inches above your ears as your claws hook BOTH the lacquered lockbox and Grayrock's private wine-shipment ledger. Silent as fog, you melt back down the cliff path."
                           : "You ease the oiled-linen lockbox clear of the thorns without snapping a twig and melt back down the cliff path while the groundsman passes on.",
                {}, true);
            if (c) sendSnapshot(c);
            return true;
        }
        if (sq && !sq->steps.empty())
        {
            markObDone(*sq, 0, playerId, now());
            sq->steps[0].marker = sumpNpcMarker("rm_karin_ashgate", "Fence lockbox to Karin Ashgate (The Knucklebones)", 12.0);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c) system(c, "Journal updated: Return the stolen lockbox to Karin Ashgate at The Knucklebones.");
        return true;
    }
    if (inst.origin == "sump_side_fence_turnin")
    {
        auto* sq = storylines_.find("sump-side-fence-" + playerId);
        const bool extra = sq && choiceOf(sq, "fence_how") == "extra";
        const int pay = extra ? 50 : 35;
        if (sq && !sq->steps.empty())
        {
            markObDone(*sq, 1, playerId, now());
            sq->steps[0].marker = {};
            sq->state = "completed";
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        awardSumpReward(c, playerId, extra ? 7 : 5, "Completed a clean noble-estate burglary for the Sump fence.", pay,
                        "", "", "", "Night-Paw of the Sump");
        finishScene();
        if (c) system(c, "Sidequest Complete: The Fence's Wishlist! Earned title 'Night-Paw of the Sump' (+" + std::to_string(pay) + " copper).");
        return true;
    }

    // --- Sidequest 2: Debt Collection ---
    if (inst.origin == "sump_side_debt_offer")
    {
        finishScene();
        if (index == 0)
        {
            const std::string sqId = "sump-side-debt-" + playerId;
            storylines::Storyline sq;
            sq.id = sqId;
            sq.kind = "personal";
            sq.source = "storykeeper";
            sq.owner = playerId;
            sq.title = "Underworld Job: Debt Collection";
            sq.premise = "Settle Orla Rainworth's overdue Syndicate slate in Market Square—by force, by stall-share, or by recruiting her.";
            sq.state = "running";
            sq.began = now();
            sq.lastActivity = now();
            sq.participants[playerId] = {now(), -1};
            sq.tracking.insert(playerId);
            storylines::Step st;
            st.title = "Debt Collection";
            st.text = "Find Orla Rainworth in Market Square, decide how to settle her overdue wagon-loan, and report back to Kestrel Cinderpaw at The Knucklebones.";
            st.marker = sumpNpcMarker("rm_orla_rainworth", "Settle Syndicate debt with Orla Rainworth", 16.0);
            storylines::Objective o1, o2;
            o1.kind = "told"; o1.line = "Confront Orla Rainworth over her overdue Syndicate slate.";
            o2.kind = "told"; o2.line = "Report back to Kestrel Cinderpaw at The Knucklebones.";
            st.objectives.push_back(std::move(o1));
            st.objectives.push_back(std::move(o2));
            sq.steps.push_back(std::move(st));
            storylines_.add(std::move(sq));
            journalViews_.erase(playerId);
            record(StoryBook);
            if (c) { system(c, "NEW SIDEQUEST: Debt Collection — Orla Rainworth is marked on your World Map."); sendSnapshot(c); }
        }
        else
        {
            logEvent("conversation", playerId, "rm_sump_lieutenant_kestrel");
        }
        return true;
    }
    if (inst.origin == "sump_side_debt_orla")
    {
        auto* sq = storylines_.find("sump-side-debt-" + playerId);
        if (inst.subPhase == 0)
        {
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            if (index == 0)
            {
                if (sq) setChoice(*sq, "debt_how", "press");
                tutorialShowCutscene(inst, "sump_debt_press", "Orla Rainworth", inst.partnerId,
                                     "/sad Take it—every last coin from the till. Tell Kestrel my slate is paid.",
                                     {"Report back to Kestrel Cinderpaw."});
            }
            else if (index == 1)
            {
                if (sq) setChoice(*sq, "debt_how", "stall");
                tutorialShowCutscene(inst, "sump_debt_stall", "Orla Rainworth", inst.partnerId,
                                     "/concern A quarter of my receipts until the loan's clear... it'll be tight, but at least I keep the stall. Deal.",
                                     {"Report back to Kestrel Cinderpaw."});
            }
            else
            {
                if (sq) setChoice(*sq, "debt_how", "recruit");
                tutorialShowCutscene(inst, "sump_debt_rec", "Orla Rainworth", inst.partnerId,
                                     "/surprise Work it off watching who buys and sells in Market Square? /satisfied I hear half the Commons' secrets anyway. Tell Kestrel I'm on the Syndicate's earner list.",
                                     {"Report back to Kestrel Cinderpaw."});
            }
            if (c) sendSnapshot(c);
            return true;
        }
        if (sq && !sq->steps.empty())
        {
            markObDone(*sq, 0, playerId, now());
            sq->steps[0].marker = sumpNpcMarker("rm_sump_lieutenant_kestrel", "Report back to Kestrel Cinderpaw (The Knucklebones)", 12.0);
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        finishScene();
        if (c) system(c, "Journal updated: Report back to Kestrel Cinderpaw at The Knucklebones.");
        return true;
    }
    if (inst.origin == "sump_side_debt_turnin")
    {
        auto* sq = storylines_.find("sump-side-debt-" + playerId);
        const std::string how = sq ? choiceOf(sq, "debt_how", "recruit") : "recruit";
        const int pay = how == "press" ? 40 : (how == "stall" ? 30 : 25);
        const int stand = how == "recruit" ? 7 : (how == "stall" ? 5 : 4);
        if (sq && !sq->steps.empty())
        {
            markObDone(*sq, 1, playerId, now());
            sq->steps[0].marker = {};
            sq->state = "completed";
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        awardSumpReward(c, playerId, stand, "Settled an overdue Sump Syndicate slate.", pay);
        finishScene();
        if (c) system(c, "Sidequest Complete: Debt Collection (+" + std::to_string(pay) + " copper, +" + std::to_string(stand) + " Sump Syndicate standing).");
        return true;
    }

    // --- Sidequest 3: The Sump Fighting Pits (saves pit_rig + Brack pre-fight reaction!) ---
    if (inst.origin == "sump_side_pits_bout")
    {
        const std::string sqId = "sump-side-pits-" + playerId;
        if (inst.subPhase == 0)
        {
            if (index == 2)
            {
                finishScene();
                return true;
            }
            auto* sq = storylines_.find(sqId);
            if (!sq)
            {
                storylines::Storyline fresh;
                fresh.id = sqId;
                fresh.kind = "personal";
                fresh.source = "storykeeper";
                fresh.owner = playerId;
                fresh.title = "Underworld Job: The Sump Fighting Pits";
                fresh.premise = "Step into the chalk-ringed Sump Cellar Pits behind the Sump warehouses and defeat the reigning brawler.";
                fresh.state = "running";
                fresh.began = now();
                fresh.lastActivity = now();
                fresh.participants[playerId] = {now(), -1};
                fresh.tracking.insert(playerId);
                storylines::Step st;
                st.title = "The Sump Fighting Pits";
                st.text = "Defeat Brack inside the Sump Cellar Pits courtyard, then collect your winnings from Karin Ashgate at The Knucklebones.";
                st.marker = sumpLandmarkMarker("poi_sump_fighting_pits", "The Sump Cellar Pits", 14.0);
                storylines::Objective o1, o2, o3;
                o1.kind = "told"; o1.line = "Step into The Sump Cellar Pits chalk ring."; o1.doneAt = now(); o1.doneBy = playerId;
                o2.kind = "told"; o2.line = "Defeat Brack, the Sump Pit Brawler.";
                o3.kind = "told"; o3.line = "Collect your payout from Karin Ashgate at The Knucklebones.";
                st.objectives.push_back(std::move(o1));
                st.objectives.push_back(std::move(o2));
                st.objectives.push_back(std::move(o3));
                fresh.steps.push_back(std::move(st));
                storylines_.add(std::move(fresh));
                sq = storylines_.find(sqId);
                journalViews_.erase(playerId);
                record(StoryBook);
            }
            if (sq) setChoice(*sq, "pit_rig", index == 1 ? "rigged" : "fair");
            if (index == 1 && !inst.guardIds.empty())
            {
                if (auto* b = world_.entity(inst.guardIds[0]))
                    b->hurt = 55.0; // Rigged drowsy water-gourd!
                inst.subPhase = 10;
                inst.phaseAt = nowT;
                tutorialShowCutscene(
                    inst, "sump_pit_rig_react", "Brack, Sump Pit Brawler", inst.guardIds[0],
                    "/doubt Ugh—what's wrong with this water-gourd? My eyes feel heavy... /anger Don't matter—I'll still drop you before the bell fades!",
                    {});
                if (c) sendSnapshot(c);
                return true;
            }
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const auto res = world_.startTutorialBattle(playerId, inst.guardIds[0]);
            if (!res.ok)
            {
                if (auto* sq2 = storylines_.find(sqId); sq2 && !sq2->steps.empty())
                {
                    markObDone(*sq2, 1, playerId, now());
                    sq2->steps[0].marker = sumpNpcMarker("rm_karin_ashgate", "Collect pit payout from Karin Ashgate (The Knucklebones)", 12.0);
                    storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
                }
                finishScene();
                return true;
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 10)
        {
            tutorialClearCutscene(inst);
            inst.playerLocked = false;
            inst.subPhase = 1;
            inst.phaseAt = nowT;
            const auto res = world_.startTutorialBattle(playerId, inst.guardIds[0]);
            if (!res.ok)
            {
                if (auto* sq2 = storylines_.find(sqId); sq2 && !sq2->steps.empty())
                {
                    markObDone(*sq2, 1, playerId, now());
                    sq2->steps[0].marker = sumpNpcMarker("rm_karin_ashgate", "Collect pit payout from Karin Ashgate (The Knucklebones)", 12.0);
                    storylines_.touch(); journalViews_.erase(playerId); record(StoryBook);
                }
                finishScene();
                return true;
            }
            updateMovementModes();
            if (c) sendSnapshot(c);
            return true;
        }
        if (inst.subPhase == 2)
        {
            if (auto* sq = storylines_.find(sqId); sq && !sq->steps.empty())
            {
                markObDone(*sq, 1, playerId, now());
                sq->steps[0].marker = sumpNpcMarker("rm_karin_ashgate", "Collect pit payout from Karin Ashgate (The Knucklebones)", 12.0);
                storylines_.touch();
                journalViews_.erase(playerId);
                record(StoryBook);
            }
            finishScene();
            if (c) system(c, "Journal updated: Collect your Pit-Champion winnings from Karin Ashgate at The Knucklebones!");
            return true;
        }
        return true;
    }
    if (inst.origin == "sump_side_pits_payout")
    {
        if (auto* sq = storylines_.find("sump-side-pits-" + playerId); sq && !sq->steps.empty())
        {
            markObDone(*sq, 2, playerId, now());
            sq->steps[0].marker = {};
            sq->state = "completed";
            storylines_.touch();
            journalViews_.erase(playerId);
            record(StoryBook);
        }
        awardSumpReward(c, playerId, 6, "Won the Sump Cellar Pits bout and boosted Syndicate street cred.", 45,
                        "", "", "", "Pit-Champion of the Sump");
        finishScene();
        if (c) system(c, "Sidequest Complete: The Sump Fighting Pits! Earned title 'Pit-Champion of the Sump' (+45 copper).");
        return true;
    }

    finishScene();
    return true;
}

} // namespace ratw::game
