#!/usr/bin/env python3
"""Approve and publish Story Maker v2 programs into a dev world's dm.story_releases (idempotent).

Usage:
    python3 tools/publish_stories.py --world ridgemere3 Data/Storylines/ridgemere3/exploration/exp-*.json
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import story_program
import story_runner
import world_db


def publish_all(world_key: str, paths: list[Path], author: str = 'exploration') -> int:
    entry = world_db.world(world_key)
    if entry.get('kind') == 'live':
        raise SystemExit(f'Refusing to publish directly to live world "{world_key}".')

    published = 0
    with world_db.connect(world_key, 'dm') as conn:
        wid = conn.execute('SELECT id FROM world.worlds LIMIT 1').fetchone()[0]
        for p in paths:
            prog = json.loads(p.read_text(encoding='utf-8'))
            sid = prog['id']
            existing = conn.execute(
                "SELECT id, status, digest FROM dm.story_releases WHERE world_id=%s AND program->>'id'=%s AND status IN ('running','paused','held')",
                (wid, sid),
            ).fetchone()
            report = story_program.review(prog)
            if not report['passed']:
                raise SystemExit(f'{p}: rehearsal failed: {report["tests"]}')
            if existing and existing[2] == report['digest']:
                print(f'  [skip] {sid} already running with identical digest ({existing[0]})')
                continue
            with conn.transaction():
                if existing:
                    # Upgrade existing live run cleanly via approve_version / replace
                    conn.execute("UPDATE dm.story_releases SET status='stopped' WHERE id=%s", (existing[0],))
                approved = story_runner.approve(conn, wid, author, prog, report['digest'])
                res = story_runner.publish(conn, wid, approved['ticket'])
            conn.commit()
            warns = approved.get('warnings') or []
            print(f'  [live] {sid} ({prog["title"]}) -> run={res["run"]} status={res.get("status", "running")}' +
                  (f' warnings={warns}' if warns else ''))
            published += 1
    print(f'Published {published} story program(s) into {world_key} ({wid}).')
    return published


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--world', default='ridgemere3')
    ap.add_argument('--author', default='exploration')
    ap.add_argument('files', nargs='+', type=Path)
    args = ap.parse_args()
    publish_all(args.world, args.files, args.author)


if __name__ == '__main__':
    main()
