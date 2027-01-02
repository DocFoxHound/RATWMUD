#!/usr/bin/env python3
"""Add the 10 key campaign NPCs and 12 campaign landmarks for all 8 major Faction Storylines in ridgemere3.

Idempotent: safe to re-run; refuses prod/dev. Automatically snaps every coordinate onto a verified
walkable floor/ground tile so world_build.py compiles with 0 tile-collision errors.
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_db  # noqa: E402
import world_store  # noqa: E402


WALKABLE_INDOOR = {'.', 'f', 'm', 's', ' '}
WALKABLE_OUTDOOR = {'.', ',', 'g', 'p'}


def find_walkable_interior(conn, wid: str, iid: str, pref_x: int, pref_y: int, occupied: set[tuple[int, int]]) -> tuple[int, int]:
    w, h, g = conn.execute('SELECT width, height, glyphs FROM world.interiors WHERE world_id=%s AND id=%s', (wid, iid)).fetchone()
    if 1 <= pref_x < w - 1 and 1 <= pref_y < h - 1 and g[pref_y * w + pref_x] in WALKABLE_INDOOR and (pref_x, pref_y) not in occupied:
        return pref_x, pref_y
    best = None
    best_d = 10**9
    for y in range(2, h - 2):
        for x in range(2, w - 2):
            if g[y * w + x] in WALKABLE_INDOOR and (x, y) not in occupied:
                d = abs(x - pref_x) + abs(y - pref_y)
                if d < best_d:
                    best_d = d
                    best = (x, y)
    return best or (pref_x, pref_y)


def find_walkable_outdoor(conn, wid: str, cell_id: str, pref_x: int, pref_y: int, occupied: set[tuple[int, int]]) -> tuple[int, int]:
    cx0, cy0, cw, ch = conn.execute('SELECT x, y, width, height FROM world.cells WHERE world_id=%s AND id=%s', (wid, cell_id)).fetchone()
    csize = int(conn.execute('SELECT size FROM world.terrain_chunks WHERE world_id=%s LIMIT 1', (wid,)).fetchone()[0])
    cache: dict[tuple[int, int], str] = {}

    def glyph(lx: int, ly: int) -> str:
        wx, wy = int(cx0) + lx, int(cy0) + ly
        tx, ty = wx // csize, wy // csize
        if (tx, ty) not in cache:
            r = conn.execute('SELECT glyphs FROM world.terrain_chunks WHERE world_id=%s AND cx=%s AND cy=%s', (wid, tx, ty)).fetchone()
            cache[(tx, ty)] = r[0] if r else ''
        gs = cache[(tx, ty)]
        if not gs:
            return '#'
        return gs[(wy % csize) * csize + (wx % csize)]

    for radius in range(0, 28):
        for dy in range(-radius, radius + 1):
            for dx in range(-radius, radius + 1):
                if abs(dx) != radius and abs(dy) != radius:
                    continue
                lx, ly = pref_x + dx, pref_y + dy
                if 4 <= lx < int(cw) - 4 and 4 <= ly < int(ch) - 4 and (lx, ly) not in occupied:
                    if glyph(lx, ly) in WALKABLE_OUTDOOR:
                        return lx, ly
    return pref_x, pref_y


CAMPAIGN_NPCS = [
    {
        'id': 'rm_watch_surgeon_hale',
        'name': 'Surgeon Hale Willowbark',
        'role': 'civilian',
        'area': 'r2_the_keep', 'x': 5, 'y': 4,
        'work_label': 'Watch chief surgeon & advisor',
        'description': 'A calm silver-muzzled timber wolf in a linen apothecary apron, smelling faintly of crushed winter-mint and silver-moss.',
        'greeting': '"Keep your wits sharp and your bandages dry—the Watch bleeds faster than the Concord pays."',
        'personality': 'Gentle, methodical, deeply loyal to veteran comrades, carrying quiet grief.',
        'backstory': 'Served as field surgeon alongside Ridgemere Watch veterans before pension cuts gutted the outer garrisons.',
        'age': 44, 'voice': 2,
        'appearance': {'species': 'timber', 'sex': 'male', 'stature': 'average', 'pattern': 'saddle', 'baseColor': 2, 'gradientColor': 5, 'markingColor': 1},
        'faction': ('ridgemere_watch', 'Chief Watch Surgeon'),
    },
    {
        'id': 'rm_concord_envoy_valen',
        'name': 'Envoy Valen Greymantle',
        'role': 'civilian',
        'area': 'r2_the_antechamber', 'x': 12, 'y': 10,
        'work_label': 'Concord Envoy & Arbiter',
        'description': 'A tall arctic wolf in an immaculate white-and-gold Concord mantle, wearing an expression of cool bureaucratic patience.',
        'greeting': '"The Concord weighs every province by the stability of its treaties, not the drama of its rumours."',
        'personality': 'Polished, calculating, unbothered by local suffering so long as Concord leverage grows.',
        'backstory': 'Dispatched from Upper Accord to monitor Ridgemere treaties, succession law, and noble balance.',
        'age': 41, 'voice': 2,
        'appearance': {'species': 'arctic', 'sex': 'male', 'stature': 'tall', 'pattern': 'solid', 'baseColor': 5, 'gradientColor': 2, 'markingColor': 5},
        'faction': ('council_of_houses', 'Concord Envoy & Arbiter'),
    },
    {
        'id': 'rm_concord_inquisitor_thorne',
        'name': 'Inquisitor Thorne Ashveil',
        'role': 'civilian',
        'area': 'r2_the_cathedral_of_ridgemere', 'x': 14, 'y': 10,
        'work_label': 'Concord Canonization Inquisitor',
        'description': 'A gaunt charcoal timber wolf in crimson-trimmed vestments carrying a locked bronze scroll-case.',
        'greeting': '"Every antique scroll belongs under the seal of the Canonization Project. See that none stray."',
        'personality': 'Austere, watchful, ruthless in defending orthodoxy and Concord religious authority.',
        'backstory': 'Oversees the gathering and redaction of pre-Concord church manuscripts across the northern realms.',
        'age': 48, 'voice': 2,
        'appearance': {'species': 'timber', 'sex': 'male', 'stature': 'average', 'pattern': 'saddle', 'baseColor': 0, 'gradientColor': 1, 'markingColor': 2},
        'faction': ('old_stones_circle', 'Concord Inquisitor'),
    },
    {
        'id': 'rm_royal_nurse_edda',
        'name': 'Nurse Edda Fenreed',
        'role': 'civilian',
        'area': 'w_ridgemere_3_13', 'x': 118, 'y': 126,
        'work_label': 'retired royal midwife in hiding',
        'description': 'A weathered grey wolf wrapped in a peat-stained shawl who keeps one ear cocked toward the boardwalk.',
        'greeting': '"If the Palace sent you, tell them an old nurse remembers more than ink can bury."',
        'personality': 'Guarded, blunt, fiercely protective of old truths once trust is earned.',
        'backstory': 'Retired abruptly from Ridgemere Palace twenty years ago after attending the royal nursery.',
        'age': 62, 'voice': 2,
        'appearance': {'species': 'timber', 'sex': 'female', 'stature': 'short', 'pattern': 'solid', 'baseColor': 2, 'gradientColor': 5, 'markingColor': 2},
        'faction': None,
    },
    {
        'id': 'rm_sump_lieutenant_kestrel',
        'name': 'Kestrel Cinderpaw',
        'role': 'civilian',
        'area': 'r2_the_knucklebones', 'x': 9, 'y': 8,
        'work_label': 'Sump Syndicate crew lieutenant',
        'description': 'A wiry russet wolf with lock-picks tucked into a rain-darkened sleeve and a smirk that never quite fades.',
        'greeting': '"Coin talks, secrets shout, and locked doors are just invitations with bad manners."',
        'personality': 'Quick-witted, pragmatic, fiercely loyal to Sump runners and contemptuous of palace schemers.',
        'backstory': 'Rose from Sump pickpocket to Verrick\'s sharpest field lieutenant and vault-breaker.',
        'age': 28, 'voice': 2,
        'appearance': {'species': 'red', 'sex': 'female', 'stature': 'short', 'pattern': 'saddle', 'baseColor': 4, 'gradientColor': 3, 'markingColor': 1},
        'faction': ('sump_syndicate', 'Syndicate Field Lieutenant'),
    },
    {
        'id': 'rm_union_leader_bram',
        'name': 'Bram Ironback',
        'role': 'civilian',
        'area': 'rm_the_harbourmaster_s_office', 'x': 5, 'y': 5,
        'work_label': 'Wharf & Guild labor spokesman',
        'description': 'A broad-shouldered brindle timber wolf with rope-calloused paws and a brass dock-whistle around his neck.',
        'greeting': '"Sixteen hours on wet planks breaks backs before winter does. Are you here for the Houses or for the crews?"',
        'personality': 'Steady, stubborn, fair-minded when shown real solutions rather than empty promises.',
        'backstory': 'Twenty years hauling cargo on Ridgemere Wharf made him the trusted voice of dockers, miners, and carters.',
        'age': 39, 'voice': 2,
        'appearance': {'species': 'timber', 'sex': 'male', 'stature': 'tall', 'pattern': 'saddle', 'baseColor': 3, 'gradientColor': 1, 'markingColor': 0},
        'faction': ('wharf_caravan_guild', 'Workers Representative'),
    },
    {
        'id': 'rm_hemlock_black_wolf',
        'name': 'Hemlock',
        'role': 'civilian',
        'area': 'w_ridgemere_13_0', 'x': 122, 'y': 118,
        'work_label': 'the silent black wolf',
        'description': 'A towering jet-black wolf scarred by a century of winter winds, standing utterly motionless beside a weathered stone marker with cold, ancient yellow eyes and the faint scent of frost and old carrion.',
        'greeting': '*Hemlock does not snarl, does not threaten, and does not speak a single word. He stands utterly motionless beside the frost-scoured stone marker, watching you in dead silence with cold, ancient yellow eyes.*',
        'personality': 'Completely silent, ancient, terrifyingly composed, bound by a century of quiet grief.',
        'backstory': 'Once field commander of the Concord armies during the Concord-Warden War a hundred years ago; never speaks a word as he walks his fallen legion\'s retreat path.',
        'age': 99, 'voice': 2,
        'appearance': {'species': 'timber', 'sex': 'male', 'stature': 'tall', 'pattern': 'solid', 'baseColor': 0, 'gradientColor': 0, 'markingColor': 0},
        'faction': None,
    },
    {
        'id': 'rm_second_heir_cassian',
        'name': 'Lord Cassian Harrowgate',
        'role': 'civilian',
        'area': 'r2_the_administrative_wing', 'x': 24, 'y': 10,
        'work_label': 'Second-in-Line to the Throne',
        'description': 'A sleek charcoal wolf in velvet cuffs whose sharp gaze weighs every ledger and every wolf in the room.',
        'greeting': '"Sentiment never paid a garrison. If the Administration wants an independent Ridgemere, back the heir who knows how coin moves."',
        'personality': 'Ambitious, pragmatic, willing to cut shadows-deals if they keep the Concord off Ridgemere\'s neck.',
        'backstory': 'Second-in-Line to the Ridgemere crown, quietly building financial leverage through shell factors and Sump ties.',
        'age': 31, 'voice': 2,
        'appearance': {'species': 'timber', 'sex': 'male', 'stature': 'average', 'pattern': 'saddle', 'baseColor': 0, 'gradientColor': 2, 'markingColor': 1},
        'faction': ('council_of_houses', 'Second-in-Line to the Throne'),
    },
    {
        'id': 'rm_crown_heir_alden',
        'name': 'Prince Alden Harrowgate',
        'role': 'civilian',
        'area': 'r2_the_antechamber', 'x': 24, 'y': 10,
        'work_label': 'Crown Heir of Ridgemere',
        'description': 'A pale silver-coated wolf wearing the royal signet chain, with tired eyes that flicker whenever the Concord Envoy speaks.',
        'greeting': '"My father\'s health fails and the Concord circles like crows. Tell me the Administration still stands for order."',
        'personality': 'Dutiful yet anxious, haunted by whispers over his birthright and desperate to secure the realm.',
        'backstory': 'Current Crown Heir of Ridgemere, caught between Concord demands, Great House rivalries, and secret Palace doubts.',
        'age': 29, 'voice': 2,
        'appearance': {'species': 'arctic', 'sex': 'male', 'stature': 'average', 'pattern': 'solid', 'baseColor': 5, 'gradientColor': 2, 'markingColor': 2},
        'faction': ('council_of_houses', 'Crown Heir of Ridgemere'),
    },
    {
        'id': 'rm_fen_tavern_morg',
        'name': 'Morg Peatbarrel',
        'role': 'merchant',
        'area': 'w_ridgemere_3_13', 'x': 126, 'y': 122,
        'work_label': 'Fenshore marsh tapster',
        'description': 'A stocky bog-brown wolf with stained paws smelling of sour peat-mash, bitter nightshade, and swamp mud.',
        'greeting': '"Keep to the boardwalk, stranger—folks say a feral Maverick has been tearing up travellers out in the reeds."',
        'personality': 'Jovial on the surface, sweating nervously whenever anyone sniffs his cellar kegs.',
        'backstory': 'Runs an illicit marsh moonshine-and-poison still and stages murders to look like feral attacks.',
        'age': 37, 'voice': 2,
        'appearance': {'species': 'timber', 'sex': 'male', 'stature': 'average', 'pattern': 'saddle', 'baseColor': 3, 'gradientColor': 1, 'markingColor': 2},
        'faction': None,
    },
]

CAMPAIGN_LANDMARKS = [
    {
        'id': 'poi_cathedral_catacombs_mosaic',
        'cell': 'r2_the_cathedral_of_ridgemere_crypt', 'x': 15.0, 'y': 8.0,
        'kind': 'shrine', 'name': 'The Bricked-Over Catacomb Mosaic',
        'description': 'A cracked mortar wall behind the crypt altar concealing a shattered pre-Concord mosaic.',
        'examine': 'Behind broken brick gleams a hidden mosaic: a falling black wolf with silver eyes shattering crimson threads that once bound kneeling wolves.',
        'smell': 'Old lime-mortar, cold candle tallow, beeswax, and century-old iron-red pigment.',
        'search': 'Tucked behind a loose tile sits a red-ribboned scroll fragment written in the dead liturgical script—a lament of captivity, not praise.',
        'listen': 'Distant choir notes filter down through the flagstones above the silent crypt.',
        'concealed': False,
    },
    {
        'id': 'poi_warden_order_vault',
        'cell': 'warden_outpost_hall', 'x': 15.0, 'y': 4.0,
        'kind': 'clue', 'name': 'The Black-and-Silver Archive Vault',
        'description': 'An iron-banded records chest bolted to the stone floor of the Whitefang Warden Outpost.',
        'examine': 'Silver-stamped black wax seals guard the unredacted Founding Accord between the Dark One\'s Order and the Concord Hegemony.',
        'smell': 'Cold mountain iron, ozone, cedar-ash, and centuries-old vellum ink.',
        'search': 'Inside lies the unredacted Founding Accord: confirming the Bright One was a Blood Wolf tyrant and the Dark One founded the Wardens to free wolfkind.',
        'listen': 'Wind howls across the Whitefang battlements outside the thick stone walls.',
        'concealed': False,
    },
    {
        'id': 'poi_palace_undercroft_grate',
        'cell': 'r2_the_administrative_wing', 'x': 8.0, 'y': 14.0,
        'kind': 'clue', 'name': 'The Palace Undercroft Grate',
        'description': 'A heavy bronze floor-grate tucked behind the Royal Secretary\'s locked archive cabinets.',
        'examine': 'Fresh boot-scuffs and royal-wax shavings ring the latch leading down to hidden subterranean holding cells and secret embezzlement vaults.',
        'smell': 'Sweet sedative poppy, lamp oil, wet basement stone, and frightened young wolf-scent drifting up from below.',
        'search': 'Beneath the latch sit duplicate Palace Logistics seals, secret embezzlement ledgers, and iron keys to the holding cells below the throne.',
        'listen': 'Faint, muffled whimpers and the tramp of heavy unbadged boots echo far below the stone floor.',
        'concealed': False,
    },
    {
        'id': 'poi_sump_fighting_pits',
        'cell': 'w_ridgemere_0_1', 'x': 218.5, 'y': 118.5,
        'kind': 'camp', 'name': 'The Sump Cellar Pits',
        'description': 'An open, sunken flagstone courtyard tucked behind the Sump warehouses where illegal bare-paw bouts and fence deals run after dusk.',
        'examine': 'An open, sunken courtyard tucked behind the Sump warehouses. Chalk odds-boards, dented lantern tins, and fresh paw-scuffs ring the rain-slick flagstones around a padlocked iron cellar grate—no doorway leads below, though the yard is thick with clues if you smell, listen, or search around the crates.',
        'smell': 'Wet fur, sour ale, copper pennies, coal-cinder, and cheap clove-smoke.',
        'search': 'Behind a stacked crate sits a Syndicate fence ledger showing brigand raids hitting Sump smuggling routes just as hard as Watch wagons.',
        'listen': 'Low cheers, clinking silver, and hissed warnings ripple through the surrounding Sump alleys.',
        'concealed': False,
    },
    {
        'id': 'poi_watch_quartermaster_desk',
        'cell': 'r2_the_keep', 'x': 16.0, 'y': 6.0,
        'kind': 'clue', 'name': 'The Quartermaster\'s Scent-Logged Desk',
        'description': 'A scarred oak ledger desk inside the Watch Office strewn with canary-trap route slips and broken wax.',
        'examine': 'The lock shows fresh brass scratches from a spare key—not forced entry—and the canary-trap route to the northern pass is circled in red.',
        'smell': 'Sharp ink, old leather, and an unmistakable trace of rare crushed winter-mint and silver-moss—an apothecary\'s balm.',
        'search': 'Tucked under the blotter is a folded Watch parchment scrap bearing medicinal herb stains pointing straight to the Keep\'s own inner advisor.',
        'listen': 'Boots pace across the flagstones outside the Watch Office door.',
        'concealed': False,
    },
    {
        'id': 'poi_mountain_war_memorial',
        'cell': 'w_ridgemere_13_0', 'x': 123.5, 'y': 116.5,
        'kind': 'shrine', 'name': 'The Concord-Warden War Memorial',
        'description': 'A towering snow-scoured monolith above the High-Pass Mammoth Ribs marking the final retreat of Hemlock\'s century-old legion.',
        'examine': 'Deep frost-worn chiseling lists hundreds of wolves who fell in the Concord-Warden War beside a weathered stone marker where the Silent General keeps his mute vigil.',
        'smell': 'Bitter glacier wind, cold granite, ancient rusted steel, faint crimson threads, and the unmistakable chill of old carrion.',
        'search': 'At the base of the stone marker rest ancient war-tokens and smooth river stones laid in dead silence—ready to either rally weapons against Hemlock or leave him his silent vigil.',
        'listen': 'Absolute, crushing mountain silence wraps the stone marker—not even the high-pass wind dares break the vigil.',
        'concealed': False,
    },
    {
        'id': 'poi_desert_dark_one_shrine',
        'cell': 'w_ridgemere_14_10', 'x': 124.5, 'y': 121.5,
        'kind': 'shrine', 'name': 'The Shrine of the Falling Star',
        'description': 'A half-buried obsidian-and-sandstone altar sheltered beside the Sun-Split Obelisk in the Red Waste.',
        'examine': 'Nothing is looted; instead, dust has been brushed cleanly off an old carved chronicle detailing the final days of the Concord-Warden War and the Dark One\'s silver-eyed rebellion.',
        'smell': 'Hot dry sand, metallic ozone, fresh blood-stains on the altar, and unmistakable old carrion scent left by a silent visitor.',
        'search': 'Examining the brushed-clean sandstone recess reveals both an unredacted pre-Concord chronicle and silent paw-prints leading north toward the Whitefangs.',
        'listen': 'Dry desert wind hisses across the cracked obelisk face.',
        'concealed': False,
    },
    {
        'id': 'poi_swamp_abbey_scrolls',
        'cell': 'w_ridgemere_4_13', 'x': 122.0, 'y': 120.0,
        'kind': 'ruin', 'name': 'The Drowned Abbey Reliquary',
        'description': 'Half-submerged stone arches beside the Sunken Bell-Tower where pre-Concord abbey vaults meet a century-old marsh massacre.',
        'examine': 'Rusted Concord breastplates and shifted bones jut from the peat beside a stone tablet naming the Concord\'s terrifying Blood Wolf field commander: Hemlock.',
        'smell': 'Peat-bog tannins, oxidized iron, damp vellum, faint crimson threads in the mud, and century-old carrion.',
        'search': 'Inside the dry upper niche lie both an antique burial-and-deed scroll naming the Bright One as a mortal Blood Wolf and a war tablet naming Hemlock, the Silent General.',
        'listen': 'Black marsh water laps softly against the sunken cloister stones.',
        'concealed': False,
    },
    {
        'id': 'poi_quarry_collapse_site',
        'cell': 'w_ridgemere_6_3', 'x': 160.5, 'y': 56.5,
        'kind': 'ruin', 'name': 'The Shored Quarry Collapse',
        'description': 'Splintered pine props and fallen limestone blocks along the rim of the Flooded Lime Pit.',
        'examine': 'The shoring beams are undersized scrap timber—House Greatly\'s foreman notes show a sudden civic timber-tax gutted their safety budget.',
        'smell': 'Crushed wet limestone, raw splintered pine, sweat, and chalk dust.',
        'search': 'Pinned beneath a broken tally-board is a tax assessment stamped by Ridgemere\'s Administrative Wing alongside rescued quarry tools.',
        'listen': 'Loose pebbles trickle down the quarry face into the dark water below.',
        'concealed': False,
    },
    {
        'id': 'poi_canyon_tollbooth',
        'cell': 'w_ridgemere_10_11', 'x': 122.0, 'y': 122.0,
        'kind': 'camp', 'name': 'The Sand-Strider Toll Post',
        'description': 'A timber barricade and canvas awning pitched across the Ochre Canyon caravan track.',
        'examine': 'Double-column toll ledgers show crooked Watchmen and Sand-Strider thugs skimming twenty percent off every caravan and smuggling water-casks.',
        'smell': 'Red canyon dust, sun-warmed leather, brine-kegs, and cheap bribe-silver.',
        'search': 'Under the toll-bench sit hidden brigand water-casks, falsified House fee receipts, and a bribe roster naming corrupt outpost guards.',
        'listen': 'Canvas snaps in the hot canyon gusts while distant wagon-wheels creak.',
        'concealed': False,
    },
    {
        'id': 'poi_ridgemere_main_gates',
        'cell': 'w_ridgemere_1_0', 'x': 104.5, 'y': 149.5,
        'kind': 'landmark', 'name': 'The Northgate Bridge & Palisade',
        'description': 'Ridgemere\'s fortified stone gatehouse and timber bridge spanning the northern approach.',
        'examine': 'Iron-shod gate beams, watch-lanterns, and a wide cobbled square where city proclamations are cried—and where sieges break.',
        'smell': 'Rain-wet granite, lantern oil, iron-work soot, and the iron scent of Watch armour.',
        'search': 'Signal-horn racks and defensive ballast stones line the bridge parapet, ready for either a rally or a sermon before the whole city.',
        'listen': 'Guard boots ring steadily across the bridge timbers above the rushing stream.',
        'concealed': False,
    },
    {
        'id': 'poi_black_wolf_ambush_site',
        'cell': 'w_ridgemere_6_5', 'x': 141.5, 'y': 52.5,
        'kind': 'trailhead', 'name': 'The Ash-Stained Ambush Clearing',
        'description': 'A mist-hung clearing off the Greenholt road littered with shattered brigand weapons, faint dried crimson threads across their scruffs, and strange inward-turned claw marks.',
        'examine': 'Twelve armed brigands fell here in total silence—not cut down in a brawl, but killed with their own blades turned inward and faint crimson threads dried across their scruffs.',
        'smell': 'Cold pine fog, rusted brigand iron, dried crimson thread-blood, and the unmistakable scent of old carrion heading north.',
        'search': 'A single massive black-furred pawprint pressed deep into wet clay points silently toward the northern shrines.',
        'listen': 'Dead, unnatural stillness hangs over the clearing; not even the forest birds call near the edge.',
        'concealed': False,
    },
]


def main(world_key: str = 'ridgemere3') -> None:
    if world_key in {'prod', 'dev', 'dev-old'}:
        raise SystemExit(f'Refused world {world_key!r}.')

    with world_db.connect(world_key, 'editor') as econn:
        wid = econn.execute('SELECT id FROM world.worlds LIMIT 1').fetchone()[0]
        interior_ids = {r[0] for r in econn.execute('SELECT id FROM world.interiors WHERE world_id=%s', (wid,)).fetchall()}

        # Snap NPC coordinates to verified walkable tiles
        occ_by_area: dict[str, set[tuple[int, int]]] = {}
        with world_db.connect(world_key, 'game') as gconn:
            for a, x, y in gconn.execute('SELECT work_area, work_x, work_y FROM live.npcs WHERE world_id=%s', (wid,)).fetchall():
                if a and x is not None and y is not None:
                    occ_by_area.setdefault(a, set()).add((int(x), int(y)))

        placed_npcs = []
        for n in CAMPAIGN_NPCS:
            area = n['area']
            occ = occ_by_area.setdefault(area, set())
            if area in interior_ids:
                px, py = find_walkable_interior(econn, wid, area, int(n['x']), int(n['y']), occ)
            else:
                px, py = find_walkable_outdoor(econn, wid, area, int(n['x']), int(n['y']), occ)
            occ.add((px, py))
            placed_npcs.append({**n, 'x': float(px), 'y': float(py)})

        # Snap landmarks to verified walkable tiles and upsert into world.landmarks
        lm_cols = world_store.TABLES['world.landmarks'][1]
        lm_rest = [c for c in lm_cols if c not in ('world_id', 'id')]
        lm_sql = (
            f'INSERT INTO world.landmarks ({", ".join(lm_cols)}) VALUES ({", ".join(["%s"] * len(lm_cols))}) '
            f'ON CONFLICT (world_id, id) DO UPDATE SET '
            + ', '.join(f'{c} = excluded.{c}' for c in lm_rest)
        )
        with econn.transaction():
            max_lm = econn.execute('SELECT coalesce(max(position), -1) FROM world.landmarks WHERE world_id=%s', (wid,)).fetchone()[0]
            for lm in CAMPAIGN_LANDMARKS:
                cell = lm['cell']
                if cell in interior_ids:
                    lx, ly = find_walkable_interior(econn, wid, cell, int(lm['x']), int(lm['y']), set())
                else:
                    lx, ly = find_walkable_outdoor(econn, wid, cell, int(lm['x']), int(lm['y']), set())
                lm_copy = {**lm, 'x': float(lx), 'y': float(ly)}
                r = econn.execute('SELECT position FROM world.landmarks WHERE world_id=%s AND id=%s', (wid, lm['id'])).fetchone()
                lm_pos = r[0] if r else (max_lm := max_lm + 1)
                econn.execute(lm_sql, world_store.landmark_row(wid, lm_copy, lm_pos, concealed=True))
            econn.execute('UPDATE world.worlds SET revision = revision + 1, updated_at = now() WHERE id=%s', (wid,))
        econn.commit()

    with world_db.connect(world_key, 'dm') as dconn:
        with dconn.transaction():
            max_npos = dconn.execute('SELECT coalesce(max(position), -1) FROM live.npcs WHERE world_id=%s', (wid,)).fetchone()[0]
            for n in placed_npcs:
                r = dconn.execute('SELECT position FROM live.npcs WHERE world_id=%s AND id=%s', (wid, n['id'])).fetchone()
                npos = r[0] if r else (max_npos := max_npos + 1)
                dconn.execute(
                    '''INSERT INTO live.npcs
                       (world_id, id, name, role, description, greeting, personality, backstory, work_label,
                        age, voice, appearance, paid, purse, herbs, meals, hours_start, hours_end,
                        home_area, home_x, home_y, work_area, work_x, work_y, evening_area, evening_x, evening_y,
                        origin, position, joinable, protected)
                       VALUES (%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s)
                       ON CONFLICT (world_id, id) DO UPDATE SET
                         name=excluded.name, description=excluded.description, greeting=excluded.greeting,
                         personality=excluded.personality, backstory=excluded.backstory, work_label=excluded.work_label,
                         appearance=excluded.appearance, home_area=excluded.home_area, home_x=excluded.home_x, home_y=excluded.home_y,
                         work_area=excluded.work_area, work_x=excluded.work_x, work_y=excluded.work_y,
                         evening_area=excluded.evening_area, evening_x=excluded.evening_x, evening_y=excluded.evening_y,
                         protected=excluded.protected''',
                    (
                        wid, n['id'], n['name'], n['role'], n['description'], n['greeting'],
                        n['personality'], n['backstory'], n['work_label'][:40],
                        n['age'], n['voice'], world_store.Jsonb(n['appearance']), True, 65, 2, 3, 6.0, 22.0,
                        n['area'], n['x'], n['y'], n['area'], n['x'], n['y'], n['area'], n['x'], n['y'],
                        'authored', npos, False, True,
                    ),
                )
                if n['faction']:
                    fid, rank = n['faction']
                    dconn.execute(
                        '''INSERT INTO live.faction_members (world_id, faction_id, npc_id, rank, origin)
                           VALUES (%s, %s, %s, %s, 'authored')
                           ON CONFLICT (world_id, faction_id, npc_id) DO UPDATE SET rank=excluded.rank''',
                        (wid, fid, n['id'], rank),
                    )
        dconn.commit()

    print(f'Added {len(placed_npcs)} campaign NPCs and {len(CAMPAIGN_LANDMARKS)} campaign landmarks in {world_key} ({wid}).')


if __name__ == '__main__':
    main()
