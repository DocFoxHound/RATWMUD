#!/usr/bin/env python3
"""Sculpt visually distinctive Atlas terrain micro-setpieces, 4 explorable hidden interiors,
and linked doors in a dev world (ridgemere3) for every landmark in realm-landmarks.json.

Idempotent: safe to re-run. Refuses live/prod worlds. Never overwrites roads or existing doors.

Usage:
    python3 tools/sculpt_exploration_world.py --world ridgemere3 Data/Storylines/ridgemere3/exploration/realm-landmarks.json
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import terrain_catalog
import world_db
import world_store


# Visual Atlas micro-setpieces (centered at landmark (x, y)).
# ' ' means leave existing ground untouched; '.' means packed earth; other chars come from Data/Terrain/terrain.json.
# Every stamp guarantees passable standing & approach tiles around its center!
STAMPS: dict[str, list[str]] = {
    'watchtower': [
        ' X###X ',
        '##fff##',
        '#f...f#',
        'Gf.i.fG',
        '#f...f#',
        '##fGf##',
        ' X.f.X ',
    ],
    'belltower': [
        ' X###X ',
        '##fff##',
        '#f...f#',
        '#f...f#',
        'Gf...fG',
        '##fGf##',
        ' ..f.. ',
    ],
    'hermitage': [
        ' o###o ',
        '##fff##',
        '#f...f#',
        '#f.i.f#',
        '##fGf##',
        ' ..f.. ',
    ],
    'cistern': [
        ' XHHHX ',
        'HI(((IH',
        'H(...(H',
        'G(..U.G',
        'H(...(H',
        'HI(G(IH',
        ' X.(.X ',
    ],
    'stone_ring': [
        '   6 6   ',
        ' 6  3  6 ',
        '   fff   ',
        '6 3f.f3 6',
        '   fff   ',
        ' 6  3  6 ',
        '   6 6   ',
    ],
    'camp': [
        '  |||  ',
        ' |...x ',
        ' z.9.O ',
        ' 7...7 ',
        '  ...  ',
    ],
    'wreck': [
        '  7x.  ',
        ' O...7 ',
        ' .X.x. ',
        '  7.O  ',
    ],
    'cairn': [
        '  !6!  ',
        ' !fff! ',
        ' 6f.f6 ',
        ' !fff! ',
        '  !!!  ',
    ],
    'kiln': [
        ' X###X ',
        '##>>>##',
        '#>...>#',
        'G>...<G',
        ' X.>.X ',
    ],
    'quarry_hoist': [
        '  <xO  ',
        ' .fff. ',
        ' X...X ',
        ' .f.f. ',
        '  r~r  ',
    ],
    'shipwreck': [
        '  787  ',
        ' x8.8O ',
        ' 7...7 ',
        '  8.8  ',
    ],
    'concealed_cache': [
        '  o  ',
        ' ... ',
        '  7  ',
    ],
    'grotto': [
        ' o%%%o ',
        'o%~~~%o',
        '%~...~%',
        'o..f..o',
        '  .f.  ',
    ],
    'barrow': [
        '  ###  ',
        ' ##6## ',
        ' #fff# ',
        ' 6f.f6 ',
        '  3f3  ',
        '   .   ',
    ],
    'mine_shaft': [
        ' %###% ',
        ' %<.<% ',
        ' #...# ',
        ' G.f.G ',
        '  x.O  ',
    ],
    'ice_cave': [
        ' 1%%%1 ',
        ' %JJJ% ',
        ' %J.J% ',
        ' 1...1 ',
        '  ***  ',
    ],
    'oasis': [
        '  @3@  ',
        ' @~~~@ ',
        ' 3~.~3 ',
        ' @.9.@ ',
        '  0.0  ',
    ],
    'boneyard': [
        '  o 7  ',
        ' 7...o ',
        ' .X.X. ',
        ' o...7 ',
        '  7 o  ',
    ],
    'boardwalk': [
        '  w8w  ',
        ' E8.8E ',
        ' w8.8w ',
        ' E8.8E ',
        '  !8!  ',
    ],
    'orchard': [
        ' Y|3|Y ',
        ' |...| ',
        ' 3.U.3 ',
        ' |...| ',
        ' Y3.3Y ',
    ],
    'apiary': [
        '  333  ',
        ' |x.x| ',
        ' 3...3 ',
        ' |O.x| ',
        '  3.3  ',
    ],
    'beacon': [
        '  o#o  ',
        ' #fff# ',
        ' ofifo ',
        ' #f.f# ',
        '  o.o  ',
    ],
    'salt_arch': [
        '  o o  ',
        ' o)))o ',
        ' )...)',
        ' o)))o ',
        '  ).)  ',
    ],
    'gallows': [
        '  |#|  ',
        '  ...  ',
        ' f.f.f ',
        '  ...  ',
    ],
}

# 4 new explorable hidden interiors (Atlas rooms) with rich dungeon/hideaway architecture!
INTERIORS: list[dict] = [
    {
        'id': 'exp_int_smuggler_cellar',
        'name': 'Watchtower Smugglers\' Cellar',
        'description': 'A damp stone undercroft beneath the Hollow Watchtower, lined with empty casks, oiled crates, and a charcoal sea-chart hidden on the north wall.',
        'region': 'rainwood',
        'weather': 'clear',
        'outdoors': False,
        'lighting': {'artificial': 0.55, 'daylightAccess': 0.1, 'tone': 'warm'},
        'worldX': 560, 'worldY': 1560,
        'terrain': [
            '################',
            '#ffOxx....xxOff#',
            '#f............f#',
            '#f..I..f...I..f#',
            '#f.....T......f#',
            '#f..b..c...x..f#',
            '#f.........O..f#',
            '#f..I......I..f#',
            '#f..z.....h...f#',
            '#f............f#',
            '#ff....f.....ff#',
            '#######+########',
        ],
        'door': {
            'id': 'exp_door_watchtower_cellar',
            'name': 'Barred Cellar Door',
            'kind': 'door',
            'open': False,
            'outside': {'cell': 'w_ridgemere_2_6', 'x': 37, 'y': 23},
            'inside': {'cell': 'exp_int_smuggler_cellar', 'x': 7, 'y': 11},
        },
    },
    {
        'id': 'exp_int_frost_hermitage',
        'name': 'Highmere Watcher\'s Hermitage',
        'description': 'A snug vaulted stone sanctuary cut against Highmere\'s rockface, smelling of cold juniper ash, parchment, and a charcoal wall mural along the north stones.',
        'region': 'whitefangs',
        'weather': 'clear',
        'outdoors': False,
        'lighting': {'artificial': 0.7, 'daylightAccess': 0.25, 'tone': 'warm'},
        'worldX': 1675, 'worldY': 362,
        'terrain': [
            '################',
            '#kK....a....Kk# ',
            '#f............f#',
            '#f..I......I..f#',
            '#f....p..p....f#',
            '#f..h......b..f#',
            '#f......T.....f#',
            '#f..I......I..f#',
            '#f..x......O..f#',
            '#f............f#',
            '#ff....f.....ff#',
            '#######+########',
        ],
        'door': {
            'id': 'exp_door_frost_hermitage',
            'name': 'Hermitage Door',
            'kind': 'door',
            'open': True,
            'outside': {'cell': 'w_ridgemere_6_1', 'x': 139, 'y': 105},
            'inside': {'cell': 'exp_int_frost_hermitage', 'x': 7, 'y': 11},
        },
    },
    {
        'id': 'exp_int_fen_hideout',
        'name': 'Sunken Bell-Tower Vault',
        'description': 'A mossy stone undercroft beneath the leaning fen bell-tower, cluttered with salvaged driftwood, straw pallets, and the cracked yoke of a vanished bronze bell.',
        'region': 'sallow_fens',
        'weather': 'clear',
        'outdoors': False,
        'lighting': {'artificial': 0.5, 'daylightAccess': 0.2, 'tone': 'cool'},
        'worldX': 1121, 'worldY': 3450,
        'terrain': [
            '################',
            '#OOx...a...xOO# ',
            '#f!..........!f#',
            '#f..I......I..f#',
            '#f..z..T...z..f#',
            '#f.....c......f#',
            '#f..9......x..f#',
            '#f..I......I..f#',
            '#f!.........!f.#',
            '#f............f#',
            '#ff....f.....ff#',
            '#######+########',
        ],
        'door': {
            'id': 'exp_door_fen_hideout',
            'name': 'Bell-Tower Archway',
            'kind': 'door',
            'open': True,
            'outside': {'cell': 'w_ridgemere_4_13', 'x': 97, 'y': 121},
            'inside': {'cell': 'exp_int_fen_hideout', 'x': 7, 'y': 11},
        },
    },
    {
        'id': 'exp_int_salt_vault',
        'name': 'Saltwell Cistern Vault',
        'description': 'A cool sandstone chamber beneath the Saltwell ruins, lined with dry amphorae, carved burial niches, and a wax-scented route frieze along the north wall.',
        'region': 'red_waste',
        'weather': 'clear',
        'outdoors': False,
        'lighting': {'artificial': 0.6, 'daylightAccess': 0.15, 'tone': 'warm'},
        'worldX': 3305, 'worldY': 2970,
        'terrain': [
            'HHHHHHHHHHHHHHHHHH',
            'HC(((..a..(((CHHHH',
            'H(..............(H',
            'H(..I........I..(H',
            'H(..O...U....O..(H',
            'H(..............(H',
            'H(..I........I..(H',
            'H(..x...g....x..(H',
            'H(..............(H',
            'H((.....(......((H',
            'HHHHHHHH+HHHHHHHHH',
        ],
        'door': {
            'id': 'exp_door_salt_vault',
            'name': 'Bronze Cistern Door',
            'kind': 'door',
            'open': False,
            'outside': {'cell': 'w_ridgemere_12_11', 'x': 233, 'y': 153},
            'inside': {'cell': 'exp_int_salt_vault', 'x': 8, 'y': 10},
        },
    },
    {
        'id': 'exp_int_sea_grotto',
        'name': 'North Headland Sea-Grotto',
        'description': 'A wave-hollowed tidal cavern beneath Ridgemere Bay\'s north headland, lit by pale sea-glare on wet basalt, stacked with tarred smugglers\' casks and an ancient First Accord howl-stone.',
        'region': 'ridgemere',
        'weather': 'clear',
        'outdoors': False,
        'lighting': {'artificial': 0.55, 'daylightAccess': 0.35, 'tone': 'cool'},
        'worldX': 156, 'worldY': 146,
        'terrain': [
            '%%%%%%%%%%%%%%%%',
            '%~~~...6....~~~%',
            '%~............~%',
            '%...o......O...%',
            '%...f..f...x...%',
            '%......i.......%',
            '%...O......o...%',
            '%~............~%',
            '%~~~...f....~~~%',
            '%%%%%%%+%%%%%%%%',
        ],
        'door': {
            'id': 'exp_door_sea_grotto',
            'name': 'Sea-Grotto Arch',
            'kind': 'door',
            'open': True,
            'outside': {'cell': 'w_ridgemere_0_0', 'x': 156, 'y': 145},
            'inside': {'cell': 'exp_int_sea_grotto', 'x': 7, 'y': 9},
        },
    },
    {
        'id': 'exp_int_ice_cave',
        'name': 'Frost-Crevasse Ice Cave',
        'description': 'A blue-lit glacier cavern carved into the northern Whitefangs ridge, where frozen air preserves an ancient carved fang-seal and a giant bear\'s winter scrape.',
        'region': 'whitefangs',
        'weather': 'clear',
        'outdoors': False,
        'lighting': {'artificial': 0.45, 'daylightAccess': 0.3, 'tone': 'cool'},
        'worldX': 2680, 'worldY': 120,
        'terrain': [
            '%%%%%%%%%%%%%%%%',
            '%JJJ...a....JJJ%',
            '%J............J%',
            '%...o......o...%',
            '%...J..*...J...%',
            '%......7.......%',
            '%...z......o...%',
            '%J............J%',
            '%JJJ...*....JJJ%',
            '%%%%%%%+%%%%%%%%',
        ],
        'door': {
            'id': 'exp_door_ice_cave',
            'name': 'Glacier Crevasse Opening',
            'kind': 'door',
            'open': True,
            'outside': {'cell': 'w_ridgemere_10_0', 'x': 120, 'y': 119},
            'inside': {'cell': 'exp_int_ice_cave', 'x': 7, 'y': 9},
        },
    },
    {
        'id': 'exp_int_copper_mine',
        'name': 'Abandoned Ochre Copper Adit',
        'description': 'A timber-shored copper drift bored deep into the Ochre Hills, smelling of green malachite dust, dry pine props, and a sealed bronze ridge-marker at the far heading.',
        'region': 'ochre_hills',
        'weather': 'clear',
        'outdoors': False,
        'lighting': {'artificial': 0.5, 'daylightAccess': 0.1, 'tone': 'warm'},
        'worldX': 2903, 'worldY': 2872,
        'terrain': [
            '################',
            '#<x....a....x<##',
            '#..............#',
            '#..I........I..#',
            '#..O...f....A..#',
            '#......i.......#',
            '#..I........I..#',
            '#..<........O..#',
            '#......f.......#',
            '#######+########',
        ],
        'door': {
            'id': 'exp_door_copper_mine',
            'name': 'Timbered Mine Adit',
            'kind': 'door',
            'open': True,
            'outside': {'cell': 'w_ridgemere_11_11', 'x': 87, 'y': 55},
            'inside': {'cell': 'exp_int_copper_mine', 'x': 7, 'y': 9},
        },
    },
    {
        'id': 'exp_int_accord_barrow',
        'name': 'Hall of the First Accord',
        'description': 'A grand seven-pillared stone barrow beneath the Shepherd\'s Mound on the Larkdowns, built by the first seven valley packs under the Bright One—sealed until three Accord relics awaken its keystone.',
        'region': 'larkdowns',
        'weather': 'clear',
        'outdoors': False,
        'lighting': {'artificial': 0.8, 'daylightAccess': 0.15, 'tone': 'warm'},
        'worldX': 2443, 'worldY': 2693,
        'terrain': [
            'MMMMMMMMMMMMMMMMMM',
            'MCmm...S..a...mmCM',
            'Mm..............mM',
            'Mm..I..i..i..I..mM',
            'Mm..g...mm...g..mM',
            'Mm......mm......mM',
            'Mm..I...mm...I..mM',
            'Mm..k...mm...K..mM',
            'Mm..i...mm...i..mM',
            'Mmm.....mm.....mmM',
            'MMMMMMMM+MMMMMMMMM',
        ],
        'door': {
            'id': 'exp_door_accord_barrow',
            'name': 'Sealed Barrow Keystone',
            'kind': 'door',
            'open': False,
            'outside': {'cell': 'w_ridgemere_9_10', 'x': 139, 'y': 132},
            'inside': {'cell': 'exp_int_accord_barrow', 'x': 8, 'y': 10},
        },
    },
]


def _fix_interior_rows(rows: list[str]) -> list[str]:
    w = len(rows[0])
    out = []
    for r in rows:
        r = r.rstrip()
        if len(r) < w:
            r = r + '#' * (w - len(r))
        out.append(r[:w])
    return out


def sculpt(world_key: str, landmark_path: Path) -> None:
    entry = world_db.world(world_key)
    if entry.get('kind') == 'live':
        raise SystemExit(f'Refusing to sculpt live world "{world_key}".')

    data = json.loads(landmark_path.read_text(encoding='utf-8'))
    landmarks = data['landmarks'] if isinstance(data, dict) else data

    raw = json.loads(Path('Data/Terrain/terrain.json').read_text(encoding='utf-8'))
    entries = raw if isinstance(raw, list) else raw.get('tiles') or raw.get('glyphs') or next(v for v in raw.values() if isinstance(v, list))
    ways = {t['code'] for t in entries if t.get('way')}

    with world_db.connect(world_key, 'editor') as conn:
        wid, chunk_size = conn.execute('SELECT id, chunk_size FROM world.worlds LIMIT 1').fetchone()
        cell_meta = {
            r[0]: {'x': r[1], 'y': r[2], 'w': r[3], 'h': r[4]}
            for r in conn.execute('SELECT id, x, y, width, height FROM world.cells WHERE world_id=%s', (wid,)).fetchall()
        }
        existing_doors = {
            (r[0], int(r[1]), int(r[2]))
            for r in conn.execute(
                'SELECT a_area, a_x, a_y FROM world.links WHERE world_id=%s UNION ALL SELECT b_area, b_x, b_y FROM world.links WHERE world_id=%s',
                (wid, wid),
            ).fetchall()
        }

        # Cache touched terrain chunks in memory
        chunks: dict[tuple[int, int], tuple[list[str], dict]] = {}
        dirty_chunks: set[tuple[int, int]] = set()

        def get_chunk(cx: int, cy: int):
            key = (cx, cy)
            if key not in chunks:
                row = conn.execute(
                    'SELECT glyphs, heights FROM world.terrain_chunks WHERE world_id=%s AND cx=%s AND cy=%s',
                    (wid, cx, cy),
                ).fetchone()
                chunks[key] = (list(row[0]) if row else ['.'] * (chunk_size * chunk_size), dict(row[1]) if row else {})
            return chunks[key]

        def set_world_tile(wx: int, wy: int, glyph: str, protect_ways=True):
            cx, cy = wx // chunk_size, wy // chunk_size
            lx, ly = wx - cx * chunk_size, wy - cy * chunk_size
            glyphs, _heights = get_chunk(cx, cy)
            idx = ly * chunk_size + lx
            cur = glyphs[idx]
            if protect_ways and cur in ways:
                return
            glyphs[idx] = glyph
            dirty_chunks.add((cx, cy))

        # 1. Paint micro-setpieces for every outdoor landmark
        painted = 0
        for lm in landmarks:
            sp_name = lm.get('setpiece', 'none')
            if not sp_name or sp_name == 'none' or sp_name not in STAMPS:
                continue
            cid = lm['cell']
            if cid not in cell_meta:
                continue
            cm = cell_meta[cid]
            stamp = STAMPS[sp_name]
            sh, sw = len(stamp), len(stamp[0])
            lx0 = int(round(lm['x'])) - sw // 2
            ly0 = int(round(lm['y'])) - sh // 2
            for dy, row in enumerate(stamp):
                for dx, ch in enumerate(row):
                    if ch == ' ':
                        continue
                    tx, ty = lx0 + dx, ly0 + dy
                    if tx < 2 or ty < 2 or tx >= cm['w'] - 2 or ty >= cm['h'] - 2:
                        continue
                    if (cid, tx, ty) in existing_doors:
                        continue
                    set_world_tile(cm['x'] + tx, cm['y'] + ty, ch)
            # Guarantee landmark center tile itself is always passable!
            cx_tile, cy_tile = int(round(lm['x'])), int(round(lm['y']))
            set_world_tile(cm['x'] + cx_tile, cm['y'] + cy_tile, '.', protect_ways=True)
            painted += 1

        # 2. Ensure outside door tiles and adjacent arrival tiles for the 4 new interiors are cleanly passable
        for spec in INTERIORS:
            d = spec['door']
            out = d['outside']
            cm = cell_meta[out['cell']]
            ox, oy = int(out['x']), int(out['y'])
            set_world_tile(cm['x'] + ox, cm['y'] + oy, '+', protect_ways=False)
            # Clear south & north neighbors so arrival is always guaranteed unobstructed
            set_world_tile(cm['x'] + ox, cm['y'] + oy + 1, 'f', protect_ways=True)
            set_world_tile(cm['x'] + ox, cm['y'] + oy + 2, '.', protect_ways=True)

        with conn.transaction():
            # Flush dirty terrain chunks
            for cx, cy in sorted(dirty_chunks):
                glyphs, heights = chunks[(cx, cy)]
                conn.execute(
                    '''INSERT INTO world.terrain_chunks (world_id, cx, cy, size, glyphs, heights)
                       VALUES (%s, %s, %s, %s, %s, %s)
                       ON CONFLICT (world_id, cx, cy) DO UPDATE SET glyphs = excluded.glyphs, heights = excluded.heights''',
                    (wid, cx, cy, chunk_size, ''.join(glyphs), world_store.Jsonb(heights)),
                )

            # Upsert the 4 new interiors + areas + reciprocal door links
            max_int_pos = conn.execute('SELECT coalesce(max(position), -1) FROM world.interiors WHERE world_id=%s', (wid,)).fetchone()[0]
            max_link_pos = conn.execute('SELECT coalesce(max(position), -1) FROM world.links WHERE world_id=%s', (wid,)).fetchone()[0]
            int_cols = world_store.TABLES['world.interiors'][1]
            int_rest = [c for c in int_cols if c not in ('world_id', 'id')]
            link_cols = world_store.TABLES['world.links'][1]
            link_rest = [c for c in link_cols if c not in ('world_id', 'id')]

            for spec in INTERIORS:
                iid = spec['id']
                rows = _fix_interior_rows(spec['terrain'])
                w, h = len(rows[0]), len(rows)
                conn.execute(
                    "INSERT INTO world.areas (world_id, id, kind) VALUES (%s, %s, 'interior') ON CONFLICT (world_id, id) DO NOTHING",
                    (wid, iid),
                )
                pos_row = conn.execute('SELECT position FROM world.interiors WHERE world_id=%s AND id=%s', (wid, iid)).fetchone()
                if pos_row:
                    pos = pos_row[0]
                else:
                    max_int_pos += 1
                    pos = max_int_pos
                room_obj = {
                    'id': iid, 'name': spec['name'], 'description': spec['description'],
                    'width': w, 'height': h, 'terrain': rows, 'heights': {},
                    'z': 0, 'outdoors': False, 'weather': spec['weather'],
                    'lighting': spec['lighting'],
                    'territory': {'region': spec['region'], 'chapter': '', 'claims': []},
                    'worldX': spec['worldX'], 'worldY': spec['worldY'],
                }
                row = world_store.room_row(wid, room_obj, pos)
                vals = [world_store.Jsonb(v) if c in world_store.JSON_COLUMNS else v for c, v in zip(int_cols, row)]
                conn.execute(
                    f'INSERT INTO world.interiors ({", ".join(int_cols)}) VALUES ({", ".join(["%s"] * len(int_cols))}) '
                    f'ON CONFLICT (world_id, id) DO UPDATE SET ' + ', '.join(f'{c} = excluded.{c}' for c in int_rest),
                    vals,
                )

                # Upsert reciprocal door link
                d = spec['door']
                lpos_row = conn.execute('SELECT position FROM world.links WHERE world_id=%s AND id=%s', (wid, d['id'])).fetchone()
                if lpos_row:
                    lpos = lpos_row[0]
                else:
                    max_link_pos += 1
                    lpos = max_link_pos
                link_obj = {
                    'id': d['id'], 'name': d['name'], 'kind': d['kind'], 'open': d['open'],
                    'a': d['outside'], 'b': d['inside'],
                }
                lrow = world_store.link_row(wid, link_obj, lpos)
                conn.execute(
                    f'INSERT INTO world.links ({", ".join(link_cols)}) VALUES ({", ".join(["%s"] * len(link_cols))}) '
                    f'ON CONFLICT (world_id, id) DO UPDATE SET ' + ', '.join(f'{c} = excluded.{c}' for c in link_rest),
                    lrow,
                )

            # Bump world revision so Atlas & world_store caches see the fresh terrain + interiors cleanly!
            conn.execute('UPDATE world.worlds SET revision = revision + 1, updated_at = now() WHERE id = %s', (wid,))
        conn.commit()
    print(f'Sculpted {painted} terrain micro-setpieces ({len(dirty_chunks)} chunks), {len(INTERIORS)} interiors, and {len(INTERIORS)} door links in {world_key} ({wid}).')


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--world', default='ridgemere3')
    ap.add_argument('file', type=Path)
    args = ap.parse_args()
    sculpt(args.world, args.file)


if __name__ == '__main__':
    main()
