#!/usr/bin/env python3
"""Build the Whitefang Warden Outpost (snowy mountain stronghold, interior, door link, landmarks, and Marshal NPC) in ridgemere3."""
from __future__ import annotations

import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_db
import world_store

CELL_ID = 'w_ridgemere_7_0'
OUTPOST_ID = 'warden_outpost_hall'
DOOR_ID = 'warden_outpost_gate'
OX, OY = 196, 112  # Center of snowy ridge in w_ridgemere_7_0 (weather='snow')
DOOR_OUT_X, DOOR_OUT_Y = 196, 116

# 17x13 snowy mountain stronghold exterior setpiece (centered around OX, OY; gate '+' at dy=+4 -> y=116)
EXTERIOR_STAMP = [
    '  Y   *r*r*   Y  ',
    ' Y  #########  Y ',
    ' * ##fffffff## * ',
    ' r #fh..f..hf# r ',
    ' * #f.......f# * ',
    ' * #f..f.f..f# * ',
    ' r #f.......f# r ',
    ' * #f..fff..f# * ',
    ' * ####f+f#### * ',
    '  *  *f.f.f*  *  ',
    '  Y  *..f..*  Y  ',
    '    *...f...*    ',
    '     *..f..*     ',
]

# 20x14 Whitefang Warden Outpost vaulted interior hall (door '+' at (10, 13))
INTERIOR_ROWS = [
    '####################',
    '#kK..k..hh..k..Kk###',
    '#f................f#',
    '#f..I..TTTT..I....f#',
    '#f....c....c......f#',
    '#f................f#',
    '#f..I........I....f#',
    '#f..b........b....f#',
    '#f................f#',
    '#f..I........I....f#',
    '#f..x........O....f#',
    '#f................f#',
    '#ff......f.......ff#',
    '##########+#########',
]


def build_outpost(world_key: str = 'ridgemere3') -> None:
    entry = world_db.world(world_key)
    if entry.get('kind') == 'live':
        raise SystemExit(f'Refusing to edit live world "{world_key}".')

    with world_db.connect(world_key, 'editor') as conn:
        wid = conn.execute('SELECT id FROM world.worlds LIMIT 1').fetchone()[0]
        cm = conn.execute(
            'SELECT x, y, width, height FROM world.cells WHERE world_id=%s AND id=%s',
            (wid, CELL_ID),
        ).fetchone()
        if not cm:
            raise SystemExit(f'Cell {CELL_ID} not found in {world_key}.')
        cell_x, cell_y, cell_w, cell_h = int(cm[0]), int(cm[1]), int(cm[2]), int(cm[3])
        csize = int(conn.execute('SELECT size FROM world.terrain_chunks WHERE world_id=%s LIMIT 1', (wid,)).fetchone()[0])

        # Load overlapping terrain chunks
        chunks: dict[tuple[int, int], tuple[list[str], dict]] = {}
        dirty: set[tuple[int, int]] = set()

        def load_chunk(cx: int, cy: int):
            key = (cx, cy)
            if key not in chunks:
                row = conn.execute(
                    'SELECT glyphs, heights FROM world.terrain_chunks WHERE world_id=%s AND cx=%s AND cy=%s',
                    (wid, cx, cy),
                ).fetchone()
                if not row:
                    raise SystemExit(f'Missing terrain chunk ({cx},{cy})')
                chunks[key] = (list(row[0]), dict(row[1] or {}))
            return chunks[key]

        def set_tile(lx: int, ly: int, ch: str):
            wx, wy = cell_x + lx, cell_y + ly
            cx, cy = wx // csize, wy // csize
            glyphs, _ = load_chunk(cx, cy)
            glyphs[(wy % csize) * csize + (wx % csize)] = ch
            dirty.add((cx, cy))

        # 1. Stamp snowy mountain stronghold exterior
        sh = len(EXTERIOR_STAMP)
        sw = len(EXTERIOR_STAMP[0])
        x0 = OX - sw // 2
        y0 = OY - 4  # so row 8 ('+'), y0+8 = OY+4 = 116 = DOOR_OUT_Y
        for dy, row in enumerate(EXTERIOR_STAMP):
            for dx, ch in enumerate(row):
                if ch != ' ':
                    set_tile(x0 + dx, y0 + dy, ch)
        set_tile(DOOR_OUT_X, DOOR_OUT_Y, '+')
        set_tile(DOOR_OUT_X, DOOR_OUT_Y + 1, 'f')
        set_tile(DOOR_OUT_X, DOOR_OUT_Y + 2, '.')

        with conn.transaction():
            # Flush dirty chunks
            for cx, cy in sorted(dirty):
                glyphs, heights = chunks[(cx, cy)]
                conn.execute(
                    '''INSERT INTO world.terrain_chunks (world_id, cx, cy, size, glyphs, heights)
                       VALUES (%s, %s, %s, %s, %s, %s)
                       ON CONFLICT (world_id, cx, cy) DO UPDATE SET glyphs = excluded.glyphs, heights = excluded.heights''',
                    (wid, cx, cy, csize, ''.join(glyphs), world_store.Jsonb(heights)),
                )

            # 2. Upsert interior warden_outpost_hall
            rows = [r.ljust(20, '#')[:20] for r in INTERIOR_ROWS]
            w, h = len(rows[0]), len(rows)
            conn.execute(
                "INSERT INTO world.areas (world_id, id, kind) VALUES (%s, %s, 'interior') ON CONFLICT (world_id, id) DO NOTHING",
                (wid, OUTPOST_ID),
            )
            int_cols = world_store.TABLES['world.interiors'][1]
            int_rest = [c for c in int_cols if c not in ('world_id', 'id')]
            pos_row = conn.execute('SELECT position FROM world.interiors WHERE world_id=%s AND id=%s', (wid, OUTPOST_ID)).fetchone()
            pos = pos_row[0] if pos_row else (conn.execute('SELECT coalesce(max(position), -1) + 1 FROM world.interiors WHERE world_id=%s', (wid,)).fetchone()[0])
            room_obj = {
                'id': OUTPOST_ID,
                'name': 'Whitefang Warden Outpost',
                'description': (
                    'A stark stone stronghold cut into the snowy northern peaks of the Whitefangs. '
                    'A wide hearth warms oiled black cloaks hung along the wall, while black-wax dossiers, '
                    'snow-dusted courier maps, and the three-peaked crest of Upper Accord line the dispatch table. '
                    'Upper Accord and the Warden Order Compound lie far beyond these mountains.'
                ),
                'width': w,
                'height': h,
                'terrain': rows,
                'heights': {},
                'z': 0,
                'outdoors': False,
                'weather': 'clear',
                'lighting': {'artificial': 0.8, 'daylightAccess': 0.25, 'tone': 'warm'},
                'territory': {'region': 'whitefangs', 'chapter': '', 'claims': []},
                'worldX': cell_x + OX,
                'worldY': cell_y + OY,
            }
            irow = world_store.room_row(wid, room_obj, pos)
            ivals = [world_store.Jsonb(v) if c in world_store.JSON_COLUMNS else v for c, v in zip(int_cols, irow)]
            conn.execute(
                f'INSERT INTO world.interiors ({", ".join(int_cols)}) VALUES ({", ".join(["%s"] * len(int_cols))}) '
                f'ON CONFLICT (world_id, id) DO UPDATE SET ' + ', '.join(f'{c} = excluded.{c}' for c in int_rest),
                ivals,
            )

            # 3. Upsert reciprocal door link
            link_cols = world_store.TABLES['world.links'][1]
            link_rest = [c for c in link_cols if c not in ('world_id', 'id')]
            lpos_row = conn.execute('SELECT position FROM world.links WHERE world_id=%s AND id=%s', (wid, DOOR_ID)).fetchone()
            lpos = lpos_row[0] if lpos_row else (conn.execute('SELECT coalesce(max(position), -1) + 1 FROM world.links WHERE world_id=%s', (wid,)).fetchone()[0])
            link_obj = {
                'id': DOOR_ID,
                'name': 'Warden Outpost Gate',
                'kind': 'door',
                'open': True,
                'a': {'cell': CELL_ID, 'x': DOOR_OUT_X, 'y': DOOR_OUT_Y},
                'b': {'cell': OUTPOST_ID, 'x': 10, 'y': 13},
            }
            lrow = world_store.link_row(wid, link_obj, lpos)
            conn.execute(
                f'INSERT INTO world.links ({", ".join(link_cols)}) VALUES ({", ".join(["%s"] * len(link_cols))}) '
                f'ON CONFLICT (world_id, id) DO UPDATE SET ' + ', '.join(f'{c} = excluded.{c}' for c in link_rest),
                lrow,
            )

            # 4. Upsert landmarks (exterior stronghold + interior dispatch board)
            landmarks = [
                {
                    'id': 'poi_whitefang_warden_outpost',
                    'cell': CELL_ID,
                    'x': float(DOOR_OUT_X),
                    'y': float(DOOR_OUT_Y + 2),
                    'kind': 'beacon',
                    'name': 'Whitefang Warden Outpost',
                    'description': 'A dark stone Warden stronghold braced into the snowy northern peaks of the Whitefangs.',
                    'examine': (
                        'Weathered granite bastions rise straight out of the snowdrifts, crowned with twin iron braziers '
                        'burning low against the mountain wind. Above the ironbound gate stands the weathered three-peaked '
                        'crest of the Concord—Upper Accord and the Order\'s true Compound lie far beyond these peaks.'
                    ),
                    'smell': 'Sharp mountain pine, coal-braziers, cold iron, and the unmistakable tang of oiled black wool.',
                    'search': (
                        'Tucked into a sheltered niche beside the gatepost sits a waxed snow-runner\'s tally marking '
                        'courier arrivals from Upper Accord and sightings down the southern passes toward Highmere and Ridgemere.'
                    ),
                    'listen': 'Wind keens over the stone parapets, punctuated by the steady crackle of the gate braziers.',
                    'concealed': False,
                },
                {
                    'id': 'poi_warden_dispatch_board',
                    'cell': OUTPOST_ID,
                    'x': 10.0,
                    'y': 4.0,
                    'kind': 'landmark',
                    'name': 'The Black-Wax Dispatch Board',
                    'description': 'The Outpost\'s dispatch table pinned with Concord writs, coastal rumors, and active Maverick dossiers.',
                    'examine': (
                        'Heavy slate weights pin black-wax dispatches across a scarred oak table: rider tallies from Upper Accord, '
                        'Watch reports from Ridgemere, and thin parchment files tracking unsworn Quickened Mavericks spotted in the shires.'
                    ),
                    'smell': 'Warm beeswax, pine pitch, old parchment, and faint traces of rain-soaked coastal ink.',
                    'search': (
                        'Marginalia in Marshal Aldric\'s crisp hand notes the Order\'s standing priority: '
                        'every reported Maverick is to be traced through local rumors and recruited under the silver hem if possible—neutralized only if they refuse.'
                    ),
                    'listen': 'The north hearth pops softly as snow sleets against the high stone slits.',
                    'concealed': False,
                },
            ]
            lm_cols = list(world_store.TABLES['world.landmarks'][1])
            lm_rest = [c for c in lm_cols if c not in ('world_id', 'id')]
            lm_sql = (
                f'INSERT INTO world.landmarks ({", ".join(lm_cols)}) VALUES ({", ".join(["%s"] * len(lm_cols))}) '
                f'ON CONFLICT (world_id, id) DO UPDATE SET ' + ', '.join(f'{c} = excluded.{c}' for c in lm_rest)
            )
            max_lm_pos = conn.execute('SELECT coalesce(max(position), -1) FROM world.landmarks WHERE world_id=%s', (wid,)).fetchone()[0]
            for lm in landmarks:
                lrow_pos = conn.execute('SELECT position FROM world.landmarks WHERE world_id=%s AND id=%s', (wid, lm['id'])).fetchone()
                if lrow_pos:
                    lm_pos = lrow_pos[0]
                else:
                    max_lm_pos += 1
                    lm_pos = max_lm_pos
                conn.execute(lm_sql, world_store.landmark_row(wid, lm, lm_pos, concealed=True))

            conn.execute('UPDATE world.worlds SET revision = revision + 1, updated_at = now() WHERE id = %s', (wid,))
        conn.commit()

    # 5. Upsert Marshal Aldric Frosthem (Outpost Commander NPC inside warden_outpost_hall) via dm role
    with world_db.connect(world_key, 'dm') as dconn:
        with dconn.transaction():
            npc_pos_row = dconn.execute('SELECT position FROM live.npcs WHERE world_id=%s AND id=%s', (wid, 'rm_warden_marshal')).fetchone()
            npc_pos = npc_pos_row[0] if npc_pos_row else (dconn.execute('SELECT coalesce(max(position), -1) + 1 FROM live.npcs WHERE world_id=%s', (wid,)).fetchone()[0])
            appearance = {
                'species': 'timber',
                'sex': 'male',
                'stature': 'tall',
                'pattern': 'saddle',
                'baseColor': 1,
                'gradientColor': 0,
                'markingColor': 0,
            }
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
                     home_area=excluded.home_area, home_x=excluded.home_x, home_y=excluded.home_y,
                     work_area=excluded.work_area, work_x=excluded.work_x, work_y=excluded.work_y,
                     evening_area=excluded.evening_area, evening_x=excluded.evening_x, evening_y=excluded.evening_y,
                     protected=excluded.protected''',
                (
                    wid, 'rm_warden_marshal', 'Marshal Aldric Frosthem', 'guard',
                    'A gaunt, iron-grey timber wolf draped in an oiled black cloak with silver hemming, bearing the quiet stillness of a veteran Warden.',
                    'Close the gate against the snow, Warden. Upper Accord is far from these peaks—our dispatches begin at this table.',
                    'Measured, austere, and watchful; weighs every case with cold fairness and prefers bringing Mavericks under the silver hem over shedding Quickened blood.',
                    'Posted to the Whitefang Warden Outpost to hold Upper Accord\'s mandate across the northern passes and Ridgemere\'s coast.',
                    'marshal of the Whitefang Warden Outpost',
                    46, 2, world_store.Jsonb(appearance), True, 60, 2, 3, 6.0, 22.0,
                    OUTPOST_ID, 10, 5, OUTPOST_ID, 10, 5, OUTPOST_ID, 10, 5,
                    'authored', npc_pos, False, True,
                ),
            )
        dconn.commit()
    print(f'Built Whitefang Warden Outpost ({OUTPOST_ID}) at {CELL_ID} ({OX},{OY}) with door {DOOR_ID}, 2 landmarks, and Marshal Aldric Frosthem in {world_key} ({wid}).')


if __name__ == '__main__':
    build_outpost()
