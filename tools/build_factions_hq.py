#!/usr/bin/env python3
"""Build all 4 expanded factions, their physical Headquarters, HQ landmarks, official mission-givers,
and inter-faction relations in ridgemere3 (idempotent).

Factions added to live.factions:
  - sump_syndicate      -> HQ: r2_the_knucklebones (The Knucklebones, Ridgemere Sump)
  - wildwood_trackers   -> HQ: wildwood_trackers_lodge (new lodge beside Greenholt's hunter's blind, w_ridgemere_6_5)
  - wharf_caravan_guild -> HQ: rm_the_harbourmaster_s_office (The Timberland Wharf Office, Ridgemere Wharf)
  - old_stones_circle   -> HQ: r2_the_records_office (The Records Office, Ridgemere) + Seven Stones field post
"""
from __future__ import annotations

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_db
import world_store


LODGE_CELL = 'w_ridgemere_6_5'
LODGE_ID = 'wildwood_trackers_lodge'
LODGE_DOOR = 'wildwood_lodge_door'
LX, LY = 171, 69
LDOOR_X, LDOOR_Y = 171, 71

LODGE_EXTERIOR = [
    '#########',
    '#fffffff#',
    '#fffffff#',
    '#fffffff#',
    '####+####',
]

LODGE_INTERIOR = [
    '##################',
    '#ff..ffffff..ffff#',
    '#ff..........ffff#',
    '#................#',
    '#....f......f....#',
    '#................#',
    '#................#',
    '#....f......f....#',
    '#................#',
    '#ff..........ffff#',
    '#ff..........ffff#',
    '########+#########',
]

FACTIONS = [
    (
        'council_of_houses', 'The Ridgemere Administration', '#7d8a96', 'npc',
        'Ridgemere\'s civic bureaucracy of clerks, bailiffs, tax assessors, and Commons factors operating out of the City Office and Administrative Wing. '
        'They oversee municipal upkeep, market tolls, civic petitions, and the day-to-day governance of the city.',
    ),
    (
        'sump_syndicate', 'The Sump Syndicate', '#7c3f58', 'npc',
        'A tight-lipped brotherhood of Sump runners, dockside fences, and alley lookouts operating out of The Knucklebones. '
        'They protect their own quarter from outside thugs and Watch overreach while trading quiet contracts under the rain.',
    ),
    (
        'wildwood_trackers', 'The Wildwood Trackers', '#3e6b48', 'npc',
        'Veteran hunters, scent-scouts, and trail-wardens headquartered at the Wildwood Trackers\' Lodge near Greenholt. '
        'They keep the outer roads and timberlines safe from poachers, predators, and brigand packs.',
    ),
    (
        'wharf_caravan_guild', 'The Wharf & Caravan Guild', '#a87c3b', 'npc',
        'The combined shipping factors, market carters, and overland caravan-masters headquartered at the Timberland Wharf Office. '
        'They hire escort guards, couriers, and honest traders across Ridgemere, Sunfields, Fenshore, and the Ochre Pass.',
    ),
    (
        'old_stones_circle', 'Keepers of the Old Stones', '#5a6b8c', 'npc',
        'Scholars, archivists, and ruin-walkers headquartered in Ridgemere\'s Records Office with a field post at the Ring of Seven Stones. '
        'They preserve pre-Concord stonework, ancient wolf-lore, and forgotten coastal chronicles.',
    ),
]

NEW_NPCS = [
    {
        'id': 'rm_sump_broker_verrick',
        'name': 'Verrick Coalwhisker',
        'role': 'merchant',
        'description': 'A sleek charcoal wolf leaning over a chalk-scored cellar table in The Knucklebones, tapping a tarnished silver coin.',
        'greeting': 'Keep your voice below the rain, friend. If you want quiet work for the Sump Syndicate—or want to throw in with us—check my board.',
        'personality': 'Sly, pragmatic, and fiercely protective of Sump locals; respects wolves who move quietly and keep their word.',
        'backstory': 'Ran smuggling tallies in the Sump for fifteen winters before taking over mission brokering at The Knucklebones.',
        'work_label': 'Sump Syndicate fixer',
        'age': 36, 'voice': 2,
        'appearance': {'species': 'timber', 'sex': 'male', 'stature': 'average', 'pattern': 'saddle', 'baseColor': 0, 'gradientColor': 1, 'markingColor': 2},
        'area': 'r2_the_knucklebones', 'x': 6, 'y': 6,
    },
    {
        'id': 'rm_tracker_warden_fenn',
        'name': 'Fenn Mossstride',
        'role': 'guard',
        'description': 'A weathered cedar-brown timber wolf sharpening trail-stakes beside a pelt-hung map of the Rainwood and Whitefang passes.',
        'greeting': 'Good nose brings you through the bracken. The Wildwood Trackers always have trails, poachers, and missing wolves that need steady paws.',
        'personality': 'Calm, keen-nosed, and deeply patient; judges wolves by their woodcraft and respect for the pack.',
        'backstory': 'Built the Wildwood Trackers\' Lodge beside Greenholt\'s blind so lone hunters and scouts would have a shared hearth and board.',
        'work_label': 'Wildwood Trackers master',
        'age': 43, 'voice': 2,
        'appearance': {'species': 'timber', 'sex': 'female', 'stature': 'tall', 'pattern': 'saddle', 'baseColor': 3, 'gradientColor': 2, 'markingColor': 1},
        'area': LODGE_ID, 'x': 9, 'y': 4,
    },
    {
        'id': 'rm_archivist_elara',
        'name': 'Elara Chalkwell',
        'role': 'merchant',
        'description': 'A silver-muzzled wolf with ink-dusted forepaws sorting wax stone-rubbings across the oak tables of Ridgemere\'s Records Office.',
        'greeting': 'Mind the wet ink, scholar. The Keepers of the Old Stones have fieldwork across every barrow and monolith in the realm.',
        'personality': 'Curious, exacting, and quietly thrilled whenever a wolf brings back fresh rubbings or lore from distant ruins.',
        'backstory': 'Spent twenty years cataloguing pre-Concord waystones across Upper Mere and Ridgemere\'s coast.',
        'work_label': 'Old Stones head keeper',
        'age': 49, 'voice': 1,
        'appearance': {'species': 'timber', 'sex': 'female', 'stature': 'average', 'pattern': 'solid', 'baseColor': 2, 'gradientColor': 5, 'markingColor': 1},
        'area': 'r2_the_records_office', 'x': 14, 'y': 6,
    },
    {
        'id': 'rm_stone_keeper_torin',
        'name': 'Torin Runecrest',
        'role': 'merchant',
        'description': 'A dust-flecked grey wolf crouching beside the Ring of Seven Stones with charcoal sticks and linen rubbing-cloths.',
        'greeting': 'You feel the old hum in the granite too? Take a rubbing here, then bring word west to Elara Chalkwell at Ridgemere\'s Records Office.',
        'personality': 'Thoughtful, soft-spoken, and fascinated by how Gifted and Quickened wolves resonate with ancient stonework.',
        'backstory': 'Keeps the field camp at the Ring of Seven Stones for the Keepers of the Old Stones.',
        'work_label': 'Seven Stones field keeper',
        'age': 34, 'voice': 0,
        'appearance': {'species': 'timber', 'sex': 'male', 'stature': 'average', 'pattern': 'solid', 'baseColor': 1, 'gradientColor': 2, 'markingColor': 5},
        'area': 'w_ridgemere_10_7', 'x': 25, 'y': 25,
    },
]

FACTION_MEMBERS = [
    # Sump Syndicate (HQ: r2_the_knucklebones)
    ('sump_syndicate', 'rm_sump_broker_verrick', 'Syndicate Fixer & Mission Broker'),
    ('sump_syndicate', 'rm_karin_ashgate', 'Syndicate Quartermaster'),
    # Wildwood Trackers (HQ: wildwood_trackers_lodge)
    ('wildwood_trackers', 'rm_tracker_warden_fenn', 'Master of the Wildwood Trackers'),
    ('wildwood_trackers', 'rm_platoon_scout_halvor', 'Field Trail-Scout'),
    # Wharf & Caravan Guild (HQ: rm_the_harbourmaster_s_office)
    ('wharf_caravan_guild', 'rm_dagny_rustcot', 'Wharf Guild Dispatcher'),
    ('wharf_caravan_guild', 'rm_theodora_ropemarsh', 'Harbour Factor'),
    ('wharf_caravan_guild', 'rm_orla_rainworth', 'Commons Salt-Merchant'),
    ('wharf_caravan_guild', 'rm_factor_maren_sunfield', 'Sunfields Road-Factor'),
    ('wharf_caravan_guild', 'rm_caravan_darek_ochre', 'Ochre Pass Caravan-Master'),
    # Keepers of the Old Stones (HQ: r2_the_records_office)
    ('old_stones_circle', 'rm_archivist_elara', 'Head Keeper of the Old Stones'),
    ('old_stones_circle', 'rm_soren_kelpcot', 'Senior Records Keeper'),
    ('old_stones_circle', 'rm_stone_keeper_torin', 'Seven Stones Field Keeper'),
    # Existing factions — ensure key HQ officials are registered!
    ('warden_order', 'rm_warden_marshal', 'Marshal of the Whitefang Warden Outpost'),
    ('ridgemere_watch', 'rm_platoon_sgt_bramwell', 'Forward Platoon Sergeant'),
    ('ridgemere_watch', 'rm_platoon_cpl_tamsin', 'Forward Platoon Corporal'),
    ('ridgemere_watch', 'rm_bailiff_korin_fen', 'Fenshore Landing Bailiff'),
    ('council_of_houses', 'rmx_oda_marrowby', 'Commons Civic Factor'),
    ('council_of_houses', 'rmx_ivo_wainwright', 'Commons Civic Speaker'),
]

RELATIONS = [
    ('sump_syndicate', 'ridgemere_watch', -45, 'tense', 'Watch raids and Sump turf clashes'),
    ('sump_syndicate', 'wharf_caravan_guild', -20, 'tense', 'Disputes over harbour skimming and dock tolls'),
    ('wharf_caravan_guild', 'council_of_houses', 35, 'friendly', 'Shared shipping charters and trade roads'),
    ('wharf_caravan_guild', 'wildwood_trackers', 25, 'friendly', 'Trackers keep outer caravan roads clear of brigands'),
    ('wildwood_trackers', 'ridgemere_watch', 20, 'friendly', 'Shared road-patrol intelligence'),
    ('old_stones_circle', 'council_of_houses', 20, 'friendly', 'Patronage of Ridgemere\'s Records Office'),
    ('old_stones_circle', 'wildwood_trackers', 25, 'friendly', 'Trackers guide scholars safely to distant monoliths'),
]

HQ_LANDMARKS = [
    {
        'id': 'poi_hq_sump_syndicate',
        'cell': 'r2_the_knucklebones',
        'x': 7.0, 'y': 5.0,
        'kind': 'landmark',
        'name': 'The Knucklebones Chalk-Ledger',
        'description': 'The Sump Syndicate\'s secret mission slate behind the tavern hearth, chalked with dockside jobs and alley favours.',
        'examine': 'Codes, tide-marks, and chalk initials fill a black slate beside Verrick\'s booth—the nerve-center of the Sump Syndicate.',
        'smell': 'Wet coal-smoke, cheap sour ale, chalk dust, and oiled lock-pins.',
        'search': 'Every job posted here pays cleanly in unmarked silver and builds standing with the Sump Syndicate.',
        'listen': 'Low voices murmur over dice cups while rain drums against the cellar steps.',
        'concealed': False,
    },
    {
        'id': 'poi_hq_wildwood_lodge',
        'cell': LODGE_ID,
        'x': 9.0, 'y': 3.0,
        'kind': 'landmark',
        'name': 'The Wildwood Pelt & Trail Board',
        'description': 'The Wildwood Trackers\' headquarters board pinned with predator spottings, poacher reports, and trail maps.',
        'examine': 'Charcoal sketches of Rainwood trails, Greenholt deer runs, and Whitefang passes are pinned under antler pegs.',
        'smell': 'Fresh cedar shavings, pine resin, cured buckskin, and hearth-wood smoke.',
        'search': 'Fenn Mossstride\'s notes welcome solo hunters and packs alike to take on Wildwood Trackers contracts.',
        'listen': 'Rain patters softly on the cedar-shingle roof above the crackle of the lodge hearth.',
        'concealed': False,
    },
    {
        'id': 'poi_hq_wharf_guild',
        'cell': 'rm_the_harbourmaster_s_office',
        'x': 5.0, 'y': 7.0,
        'kind': 'landmark',
        'name': 'The Wharf & Caravan Dispatch Ledger',
        'description': 'The headquarters shipping and caravan board of the Wharf & Caravan Guild, listing escort runs, couriers, and trade missions.',
        'examine': 'Wax-sealed bills of lading connect Ridgemere\'s Wharf to Sunfields, Fenshore, Greenholt, and the Ochre Caravan Pass.',
        'smell': 'Salt spray, dry hemp rope, beeswax seals, and damp harbour ledger-paper.',
        'search': 'Open guild contracts for escort guards, couriers, and traders are posted daily by Dagny Rustcot and the regional factors.',
        'listen': 'Gull cries and the creak of dock cranes drift through the harbour office shutters.',
        'concealed': False,
    },
    {
        'id': 'poi_hq_old_stones',
        'cell': 'r2_the_records_office',
        'x': 15.0, 'y': 7.0,
        'kind': 'landmark',
        'name': 'The Concord Stone-Rubbing Table',
        'description': 'The headquarters study table of the Keepers of the Old Stones, spread with charcoal rubbings of barrows and monoliths.',
        'examine': 'Linen rubbings from the Ring of Seven Stones, the First Accord Barrow, and drowned coastal shrines cover the wide oak table.',
        'smell': 'Dry parchment, charcoal powder, beeswax candles, and old granite dust.',
        'search': 'Elara Chalkwell posts fieldwork contracts here for scholars, scouts, and curious wolves exploring the realm\'s ruins.',
        'listen': 'Quills scratch softly across vellum in the quiet stone hall.',
        'concealed': False,
    },
]


def main(world_key: str = 'ridgemere3') -> None:
    with world_db.connect(world_key, 'editor') as conn:
        wid = conn.execute('SELECT id FROM world.worlds LIMIT 1').fetchone()[0]
        cm = conn.execute('SELECT x, y, width, height FROM world.cells WHERE world_id=%s AND id=%s', (wid, LODGE_CELL)).fetchone()
        cell_x, cell_y = int(cm[0]), int(cm[1])
        csize = int(conn.execute('SELECT size FROM world.terrain_chunks WHERE world_id=%s LIMIT 1', (wid,)).fetchone()[0])

        chunks: dict[tuple[int, int], tuple[list[str], dict]] = {}
        dirty: set[tuple[int, int]] = set()

        def set_tile(lx: int, ly: int, ch: str):
            wx, wy = cell_x + lx, cell_y + ly
            cx, cy = wx // csize, wy // csize
            if (cx, cy) not in chunks:
                row = conn.execute('SELECT glyphs, heights FROM world.terrain_chunks WHERE world_id=%s AND cx=%s AND cy=%s', (wid, cx, cy)).fetchone()
                chunks[(cx, cy)] = (list(row[0]), dict(row[1] or {}))
            chunks[(cx, cy)][0][(wy % csize) * csize + (wx % csize)] = ch
            dirty.add((cx, cy))

        # 1. Stamp Wildwood Trackers' Lodge exterior at w_ridgemere_6_5 (171, 69)
        x0 = LX - len(LODGE_EXTERIOR[0]) // 2
        y0 = LDOOR_Y - (len(LODGE_EXTERIOR) - 1)
        for dy, row in enumerate(LODGE_EXTERIOR):
            for dx, ch in enumerate(row):
                set_tile(x0 + dx, y0 + dy, ch)
        set_tile(LDOOR_X, LDOOR_Y, '+')
        set_tile(LDOOR_X, LDOOR_Y + 1, '.')

        with conn.transaction():
            for cx, cy in sorted(dirty):
                glyphs, heights = chunks[(cx, cy)]
                conn.execute(
                    '''INSERT INTO world.terrain_chunks (world_id, cx, cy, size, glyphs, heights)
                       VALUES (%s, %s, %s, %s, %s, %s)
                       ON CONFLICT (world_id, cx, cy) DO UPDATE SET glyphs = excluded.glyphs, heights = excluded.heights''',
                    (wid, cx, cy, csize, ''.join(glyphs), world_store.Jsonb(heights)),
                )

            # 2. Upsert wildwood_trackers_lodge interior
            rows = [r.ljust(18, '#')[:18] for r in LODGE_INTERIOR]
            conn.execute("INSERT INTO world.areas (world_id, id, kind) VALUES (%s, %s, 'interior') ON CONFLICT (world_id, id) DO NOTHING", (wid, LODGE_ID))
            int_cols = world_store.TABLES['world.interiors'][1]
            int_rest = [c for c in int_cols if c not in ('world_id', 'id')]
            pos_row = conn.execute('SELECT position FROM world.interiors WHERE world_id=%s AND id=%s', (wid, LODGE_ID)).fetchone()
            pos = pos_row[0] if pos_row else (conn.execute('SELECT coalesce(max(position), -1) + 1 FROM world.interiors WHERE world_id=%s', (wid,)).fetchone()[0])
            room_obj = {
                'id': LODGE_ID,
                'name': "The Wildwood Trackers' Lodge",
                'description': (
                    'A warm cedar-timber lodge tucked beside Greenholt\'s moss-roofed hunter\'s blind. '
                    'Cured pelts, charcoal maps of the Rainwood and Whitefang passes, and trail contracts line the walls around a glowing stone hearth.'
                ),
                'width': len(rows[0]),
                'height': len(rows),
                'terrain': rows,
                'heights': {},
                'z': 0,
                'outdoors': False,
                'weather': 'clear',
                'lighting': {'artificial': 0.85, 'daylightAccess': 0.35, 'tone': 'warm'},
                'territory': {'region': 'rainwood', 'chapter': '', 'claims': ['wildwood_trackers']},
                'worldX': cell_x + LX,
                'worldY': cell_y + LY,
            }
            irow = world_store.room_row(wid, room_obj, pos)
            ivals = [world_store.Jsonb(v) if c in world_store.JSON_COLUMNS else v for c, v in zip(int_cols, irow)]
            conn.execute(
                f'INSERT INTO world.interiors ({", ".join(int_cols)}) VALUES ({", ".join(["%s"] * len(int_cols))}) '
                f'ON CONFLICT (world_id, id) DO UPDATE SET ' + ', '.join(f'{c} = excluded.{c}' for c in int_rest),
                ivals,
            )

            # 3. Reciprocal door link
            link_cols = world_store.TABLES['world.links'][1]
            link_rest = [c for c in link_cols if c not in ('world_id', 'id')]
            lpos_row = conn.execute('SELECT position FROM world.links WHERE world_id=%s AND id=%s', (wid, LODGE_DOOR)).fetchone()
            lpos = lpos_row[0] if lpos_row else (conn.execute('SELECT coalesce(max(position), -1) + 1 FROM world.links WHERE world_id=%s', (wid,)).fetchone()[0])
            link_obj = {
                'id': LODGE_DOOR,
                'name': "Wildwood Trackers' Lodge Door",
                'kind': 'door',
                'open': True,
                'a': {'cell': LODGE_CELL, 'x': LDOOR_X, 'y': LDOOR_Y},
                'b': {'cell': LODGE_ID, 'x': 8, 'y': 11},
            }
            conn.execute(
                f'INSERT INTO world.links ({", ".join(link_cols)}) VALUES ({", ".join(["%s"] * len(link_cols))}) '
                f'ON CONFLICT (world_id, id) DO UPDATE SET ' + ', '.join(f'{c} = excluded.{c}' for c in link_rest),
                world_store.link_row(wid, link_obj, lpos),
            )

            # 4. Upsert 4 HQ landmarks
            lm_cols = list(world_store.TABLES['world.landmarks'][1])
            lm_rest = [c for c in lm_cols if c not in ('world_id', 'id')]
            lm_sql = (
                f'INSERT INTO world.landmarks ({", ".join(lm_cols)}) VALUES ({", ".join(["%s"] * len(lm_cols))}) '
                f'ON CONFLICT (world_id, id) DO UPDATE SET ' + ', '.join(f'{c} = excluded.{c}' for c in lm_rest)
            )
            max_lm = conn.execute('SELECT coalesce(max(position), -1) FROM world.landmarks WHERE world_id=%s', (wid,)).fetchone()[0]
            for lm in HQ_LANDMARKS:
                r = conn.execute('SELECT position FROM world.landmarks WHERE world_id=%s AND id=%s', (wid, lm['id'])).fetchone()
                lm_pos = r[0] if r else (max_lm := max_lm + 1)
                conn.execute(lm_sql, world_store.landmark_row(wid, lm, lm_pos, concealed=True))

            conn.execute('UPDATE world.worlds SET revision = revision + 1, updated_at = now() WHERE id = %s', (wid,))
        conn.commit()

    # 5. Upsert factions, new official NPCs, faction_members, and faction_relations via dm role
    with world_db.connect(world_key, 'dm') as dconn:
        with dconn.transaction():
            max_fpos = dconn.execute('SELECT coalesce(max(position), -1) FROM live.factions WHERE world_id=%s', (wid,)).fetchone()[0]
            for fid, fname, color, kind, desc in FACTIONS:
                r = dconn.execute('SELECT position FROM live.factions WHERE world_id=%s AND id=%s', (wid, fid)).fetchone()
                fpos = r[0] if r else (max_fpos := max_fpos + 1)
                dconn.execute(
                    '''INSERT INTO live.factions (world_id, id, position, name, color, kind, description, origin)
                       VALUES (%s, %s, %s, %s, %s, %s, %s, 'authored')
                       ON CONFLICT (world_id, id) DO UPDATE SET
                         name=excluded.name, color=excluded.color, kind=excluded.kind, description=excluded.description''',
                    (wid, fid, fpos, fname, color, kind, desc),
                )

            max_npos = dconn.execute('SELECT coalesce(max(position), -1) FROM live.npcs WHERE world_id=%s', (wid,)).fetchone()[0]
            for n in NEW_NPCS:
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
                        n['personality'], n['backstory'], n['work_label'],
                        n['age'], n['voice'], world_store.Jsonb(n['appearance']), True, 55, 2, 3, 6.0, 22.0,
                        n['area'], n['x'], n['y'], n['area'], n['x'], n['y'], n['area'], n['x'], n['y'],
                        'authored', npos, False, True,
                    ),
                )

            for fid, nid, rank in FACTION_MEMBERS:
                if not dconn.execute('SELECT 1 FROM live.npcs WHERE world_id=%s AND id=%s', (wid, nid)).fetchone():
                    continue
                dconn.execute(
                    '''INSERT INTO live.faction_members (world_id, faction_id, npc_id, rank, origin)
                       VALUES (%s, %s, %s, %s, 'authored')
                       ON CONFLICT (world_id, faction_id, npc_id) DO UPDATE SET rank=excluded.rank''',
                    (wid, fid, nid, rank),
                )

            for a, b, disp, stance, reason in RELATIONS:
                for x, y in ((a, b), (b, a)):
                    dconn.execute(
                        '''INSERT INTO live.faction_relations (world_id, faction_id, other_id, disposition, stance, reason, updated_by, origin)
                           VALUES (%s, %s, %s, %s, %s, %s, 'authored', 'authored')
                           ON CONFLICT (world_id, faction_id, other_id) DO UPDATE SET
                             disposition=excluded.disposition, stance=excluded.stance, reason=excluded.reason''',
                        (wid, x, y, disp, stance, reason),
                    )
        dconn.commit()
    print(f'Built 4 expanded factions, Wildwood Trackers Lodge ({LODGE_ID}), 4 HQ landmarks, {len(NEW_NPCS)} officials, and {len(FACTION_MEMBERS)} faction official bindings in {world_key} ({wid}).')


if __name__ == '__main__':
    main()
