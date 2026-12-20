#!/usr/bin/env python3
"""Shared Story Maker v2 builder & validator utilities for Ridgemere 3's 8 major Faction Campaigns."""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import story_program  # noqa: E402

OUT_DIR = Path(__file__).resolve().parent.parent / 'Data' / 'Storylines' / 'ridgemere3' / 'factions'

FORBIDDEN_WORDS = re.compile(r'\b(dog|dogs|god|gods|godsend)\b', re.I)
SLASH_CMD = re.compile(r'(?<!\w)/[a-z]{2,}\b')


def clip(text: str, limit: int) -> str:
    text = text.strip()
    if len(text) <= limit:
        return text
    return text[: limit - 1].rstrip(' ,;:-') + '.'


def check_canon(obj, ctx: str = '') -> None:
    if isinstance(obj, str):
        if FORBIDDEN_WORDS.search(obj):
            raise ValueError(f'Canon word violation in {ctx}: {obj!r}')
        if SLASH_CMD.search(obj):
            raise ValueError(f'Slash command found in {ctx}: {obj!r}')
    elif isinstance(obj, list):
        for i, v in enumerate(obj):
            check_canon(v, f'{ctx}[{i}]')
    elif isinstance(obj, dict):
        for k, v in obj.items():
            check_canon(v, f'{ctx}.{k}')


def var_switch(vid: str, note: str, scope: str = 'player') -> dict:
    return {'id': vid, 'type': 'switch', 'scope': scope, 'note': clip(note, 180)}


def obj_talk(oid: str, label: str, target: str | list[str], after: list[str] | None = None) -> dict:
    m = {'target': target} if isinstance(target, str) else {'target': {'in': target}}
    o = {'id': oid, 'label': clip(label, 178), 'on': 'conversation', 'match': m}
    if after:
        o['after'] = after
    return o


def obj_poi(oid: str, label: str, on: str, target: str | list[str], after: list[str] | None = None) -> dict:
    m = {'target': target} if isinstance(target, str) else {'target': {'in': target}}
    o = {'id': oid, 'label': clip(label, 178), 'on': on, 'match': m}
    if after:
        o['after'] = after
    return o


def obj_foe(oid: str, label: str, foe_id: str, after: list[str] | None = None) -> dict:
    o = {'id': oid, 'label': clip(label, 178), 'on': 'foe defeated', 'match': {'target': foe_id}}
    if after:
        o['after'] = after
    return o


def eff_quest_start(qid: str) -> dict:
    return {'do': 'effect', 'effect': {'kind': 'quest.start', 'quest': qid, 'player': '$actor'}}


def eff_tell(text: str, to: str = 'wolf') -> dict:
    e: dict = {'kind': 'story.tell', 'to': to, 'text': clip(text, 275)}
    if to == 'wolf':
        e['player'] = '$actor'
    return {'do': 'effect', 'effect': e}


def eff_journal(text: str) -> dict:
    return {'do': 'effect', 'effect': {'kind': 'journal.note', 'player': '$actor', 'text': clip(text, 195)}}


def eff_ping(cell: str, x: int, y: int, label: str, minutes: int = 180) -> dict:
    return {'do': 'effect', 'effect': {'kind': 'story.ping', 'cell': cell, 'x': x, 'y': y, 'player': '$actor', 'label': clip(label, 38), 'minutes': minutes}}


def eff_foe(foe_id: str, name: str, cell: str, x: int, y: int, strength: str, band: int, desc: str, stance: str = 'waits', minutes: int = 90) -> dict:
    return {
        'do': 'effect',
        'effect': {
            'kind': 'foe.add',
            'foe': foe_id,
            'name': clip(name, 58),
            'cell': cell,
            'x': x,
            'y': y,
            'strength': strength,
            'band': band,
            'stance': stance,
            'minutes': minutes,
            'description': clip(desc, 195),
        },
    }


def rew_standing(faction: str, points: int, reason: str) -> dict:
    return {'kind': 'standing.adjust', 'player': '$actor', 'faction': faction, 'points': points, 'reason': clip(reason, 78), 'ifRefused': 'skip'}


def rew_title(title: str, known: str = 'realm', days: int = 0) -> dict:
    return {'kind': 'title.give', 'player': '$actor', 'title': clip(title, 58), 'known': known, 'days': days}


def rew_deed(detail: str) -> dict:
    return {'kind': 'deed.award', 'player': '$actor', 'detail': clip(detail, 195)}


def rew_item(item: str, tag: str, name: str, quantity: int = 1, keep: bool = True) -> dict:
    return {'kind': 'item.give', 'player': '$actor', 'item': item, 'quantity': quantity, 'tag': tag, 'name': clip(name, 58), 'keep': keep}


def rew_remember(key: str, value: str, scope: str = 'realm', town: str | None = None, days: int = 180) -> dict:
    e: dict = {'kind': 'talk.remember', 'scope': scope, 'key': key, 'value': value, 'days': days, 'keep': True, 'ifRefused': 'skip'}
    if town:
        e['town'] = town
    return e


def rew_greet(npc: str, text: str, days: int = 28) -> dict:
    return {'kind': 'npc.greet', 'npc': npc, 'player': '$actor', 'days': days, 'ifRefused': 'skip', 'text': clip(text, 195)}


def eff_reward(reward: dict) -> dict:
    return {'do': 'effect', 'effect': reward}


def eff_warrant(town: str, fine: int, reason: str) -> dict:
    return {'do': 'effect', 'effect': {'kind': 'warrant.issue', 'player': '$actor', 'town': town, 'fine': fine, 'reason': clip(reason, 78), 'ifRefused': 'skip'}}


def trigger_on(tid: str, on: str, match: dict, cond: dict | None, actions: list[dict], audience: str = 'participant') -> dict:
    t: dict = {'id': tid, 'audience': audience, 'on': on, 'match': match, 'actions': actions}
    if cond:
        t['if'] = cond
    return t


def cond_all(*conds: dict) -> dict:
    return {'test': 'all', 'conditions': list(conds)}


def cond_sw(var: str, val: bool) -> dict:
    return {'test': 'switch', 'var': var, 'is': val}


def cond_quest(qid: str, status: str) -> dict:
    return {'test': 'quest is', 'quest': qid, 'status': status}


def cond_obj(qid: str, oid: str, status: str = 'done') -> dict:
    return {'test': 'objective is', 'quest': qid, 'objective': oid, 'status': status}


def act_turn_on(var: str) -> dict:
    return {'do': 'turn on', 'var': var}


def make_program(
    pid: str,
    title: str,
    prefix: str,
    journal_open: str,
    variables: list[dict],
    quests: list[dict],
    triggers: list[dict],
    tests: list[dict],
) -> dict:
    prog = {
        'format': 'ratw-story-program',
        'version': 2,
        'id': pid,
        'title': clip(title, 118),
        'prefix': prefix,
        'audience': {'kind': 'everyone', 'days': 60},
        'start': 'open',
        'quietAfterHours': 0,
        'regions': [],
        'variables': variables,
        'quests': quests,
        'triggers': triggers,
        'phases': [{'id': 'open', 'journal': clip(journal_open, 195), 'effects': [], 'exits': []}],
        'tests': tests,
    }
    check_canon(prog, pid)
    res = story_program.review(prog)
    if not res.get('passed') or res.get('uncovered'):
        raise RuntimeError(f'{pid} failed review: passed={res.get("passed")} uncovered={res.get("uncovered")} tests={[(t["name"], t["passed"], t.get("errors")) for t in res.get("tests", [])]}')
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    out_path = OUT_DIR / f'{pid}.json'
    out_path.write_text(json.dumps(prog, indent=2) + '\n', encoding='utf-8')
    print(f'OK {pid}: {len(quests)} quests, {len(triggers)} triggers, {len(tests)} tests, 0 uncovered -> {out_path.name}')
    return prog
