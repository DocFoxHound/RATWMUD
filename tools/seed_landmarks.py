#!/usr/bin/env python3
"""Seed inspectable wolf-scent landmarks from a JSON file into a dev world's world.landmarks table.

Usage:
    python3 tools/seed_landmarks.py --world ridgemere3 Data/Storylines/ridgemere3/exploration/ridgemere-greenholt-landmarks.json
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_db
import world_store


def seed(world_key: str, paths: list[Path]) -> int:
    entry = world_db.world(world_key)
    if entry.get('kind') == 'live':
        raise SystemExit(f'Refusing to seed live world "{world_key}". Seed a dev world and publish normally.')

    landmarks: list[dict] = []
    for p in paths:
        data = json.loads(p.read_text(encoding='utf-8'))
        items = data['landmarks'] if isinstance(data, dict) and 'landmarks' in data else data
        if not isinstance(items, list):
            raise SystemExit(f'{p}: expected a list or {{"landmarks": [...]}}.')
        landmarks.extend(items)

    with world_db.connect(world_key, 'editor') as conn:
        if not world_store.landmarks_supported(conn):
            raise SystemExit(f'{world_key}: world.landmarks table missing — run `python3 tools/world_db.py migrate --db {world_key}` first.')
        wid = conn.execute('SELECT id FROM world.worlds LIMIT 1').fetchone()[0]
        known_cells = {r[0] for r in conn.execute('SELECT id FROM world.areas WHERE world_id = %s', (wid,)).fetchall()}
        existing_pos = {r[0]: r[1] for r in conn.execute('SELECT id, position FROM world.landmarks WHERE world_id = %s', (wid,)).fetchall()}
        next_pos = max(existing_pos.values(), default=-1) + 1

        has_concealed = world_store.landmarks_concealed_supported(conn)
        cols = world_store.tables_for(conn)['world.landmarks'][1]
        rest = [c for c in cols if c not in ('world_id', 'id')]
        sql = (
            f'INSERT INTO world.landmarks ({", ".join(cols)}) VALUES ({", ".join(["%s"] * len(cols))}) '
            f'ON CONFLICT (world_id, id) DO UPDATE SET ' + ', '.join(f'{c} = excluded.{c}' for c in rest)
        )
        written = 0
        with conn.transaction():
            for lm in landmarks:
                cid = lm['cell']
                if cid not in known_cells:
                    raise SystemExit(f'Landmark {lm["id"]}: cell "{cid}" does not exist in {world_key}.')
                pos = existing_pos.get(lm['id'])
                if pos is None:
                    pos = next_pos
                    next_pos += 1
                row = world_store.landmark_row(wid, lm, pos, concealed=has_concealed)
                conn.execute(sql, row)
                written += 1
        conn.commit()
    print(f'Seeded {written} landmarks into {world_key} ({wid}).')
    return written


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--world', default='ridgemere3', help='Dev world key (default: ridgemere3)')
    ap.add_argument('files', nargs='+', type=Path, help='Landmark JSON file(s)')
    args = ap.parse_args()
    seed(args.world, args.files)


if __name__ == '__main__':
    main()
