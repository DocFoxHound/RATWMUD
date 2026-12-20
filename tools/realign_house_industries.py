#!/usr/bin/env python3
"""Realign Ridgemere's four Great Houses' industries to the canonical specification:

  - House Greatly   (house_greatly)   : Construction (stone, brick, tile, lime, plaster, paint) & banking (unchanged)
  - House Fell      (house_fell)      : Iron, forging, foundries & smithies
  - House Grayrock  (house_grayrock)  : Wine, spirits, mead, preserves & farms
  - House Timberland(house_mossgrave) : The Wharf, shipping, shipbuilding, sawmilling & warehouses

Idempotent: uses placeholder tokens during text rewrites so a 3-way trade rotation never collides,
and keeps all entity/interior/faction IDs intact. Refuses PROD and DEV.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_db  # noqa: E402

REFUSED = {'prod', 'dev', 'dev-old'}
LABEL_MOST = 40

# Phase 1: Match current (pre-realignment) business names & trade phrases -> unique sentinel tokens.
# Phase 2: Replace sentinel tokens -> canonical post-realignment names & phrases.
TOKEN_SWAPS = [
    # --- Iron & Forging: Timberland -> Fell ---
    (r'\b([Tt])he Timberland Ironworks\b', '__T_FELL_IRONWORKS__', r'\1he Fell Ironworks'),
    (r'\b([Tt])he Timberland Foundry\b', '__T_FELL_FOUNDRY__', r'\1he Fell Foundry'),
    (r'\b([Tt])he Timberland Iron Store\b', '__T_FELL_IRON_STORE__', r'\1he Fell Iron Store'),
    (r"\bTimberland's Forge Row\b", '__T_FELL_FORGE_ROW__', "Fell's Forge Row"),
    (r"\bTimberland's Anchor Forge\b", '__T_FELL_ANCHOR_FORGE__', "Fell's Anchor Forge"),
    (r"\bTimberland's Nailers' Forge\b", '__T_FELL_NAILERS_FORGE__', "Fell's Nailers' Forge"),
    (r'\b([Tt])he Timberland Charcoal Store\b', '__T_FELL_CHARCOAL_STORE__', r'\1he Fell Charcoal Store'),
    (r'\bTimberland charcoal\b', '__T_FELL_CHARCOAL__', 'Fell charcoal'),
    (r'\bTimberland iron\b', '__T_FELL_IRON__', 'Fell iron'),
    (r"\bTimberland's forge-hall\b", '__T_FELL_FORGE_HALL__', "Fell's forge-hall"),
    (r"one of Timberland's\.", '__T_ONE_OF_FELLS__', "one of Fell's."),
    (r"armorer, Timberland's\.", '__T_ARMORER_FELLS__', "armorer, Fell's."),

    # --- Wine, Spirits, Preserves & Farms: Fell -> Grayrock ---
    (r'\b([Tt])he Fell Press House\b', '__T_GRAYROCK_PRESS__', r'\1he Grayrock Press House'),
    (r'\b([Tt])he Fell Distillery\b', '__T_GRAYROCK_DISTILLERY__', r'\1he Grayrock Distillery'),
    (r'\b([Tt])he Fell Preserving House\b', '__T_GRAYROCK_PRESERVING__', r'\1he Grayrock Preserving House'),
    (r'\b([Tt])he Fell Cellars\b', '__T_GRAYROCK_CELLARS__', r'\1he Grayrock Cellars'),
    (r'\b([Tt])he Fell Wine Vaults\b', '__T_GRAYROCK_WINE_VAULTS__', r'\1he Grayrock Wine Vaults'),
    (r'\bpressing at the Fell press\b', '__T_GRAYROCK_PRESSING__', 'pressing at the Grayrock press'),
    (r'\bkeeping the Fell cellars\b', '__T_GRAYROCK_CELLARS_WORK__', 'keeping the Grayrock cellars'),
    (r'\bFellhall wine\b', '__T_GRAYROCK_WINE_HALL__', 'Grayrock wine'),
    (r'\bFell wine\b', '__T_GRAYROCK_WINE__', 'Grayrock wine'),
    (r'\bFell vineyards\b', '__T_GRAYROCK_VINEYARDS__', 'Grayrock vineyards'),

    # --- Wharf, Shipping, Shipbuilding & Warehouses: Grayrock -> Timberland ---
    (r'\b([Tt])he Grayrock Wharf Office\b', '__T_TIMB_WHARF_OFFICE__', r'\1he Timberland Wharf Office'),
    (r'\bGrayrock Wharf Office\b', '__T_TIMB_WHARF_OFFICE_BARE__', 'Timberland Wharf Office'),
    (r'\bGrayrock Shipwrights\b', '__T_TIMB_SHIPWRIGHTS__', 'Timberland Shipwrights'),
    (r'\b([Tt])he Grayrock Bonded Warehouse\b', '__T_TIMB_BONDED__', r'\1he Timberland Bonded Warehouse'),
    (r'\b([Tt])he Grayrock Long Store\b', '__T_TIMB_LONG_STORE__', r'\1he Timberland Long Store'),
    (r'\b([Tt])he Grayrock New Store\b', '__T_TIMB_NEW_STORE__', r'\1he Timberland New Store'),
    (r'\bGrayrock ships\b', '__T_TIMB_SHIPS__', 'Timberland ships'),
    (r'\bGrayrock ship\b', '__T_TIMB_SHIP__', 'Timberland ship'),
    (r'\bGrayrock berth\b', '__T_TIMB_BERTH__', 'Timberland berth'),
    (r'\boverseeing the Grayrock wharf\b', '__T_TIMB_WHARF_WORK__', 'overseeing the Timberland wharf'),
    (r'\blost a brother on the wharf and does not forgive House Grayrock for it\b',
     '__T_WHARF_BROTHER__', 'lost a brother on the wharf and does not forgive House Timberland for it'),
]


def rewrite_text(text: str | None) -> str | None:
    if not text:
        return text
    s = text
    # Phase 1: substitute into unique case-preserving sentinels
    cap_flags: dict[str, list[str]] = {}
    for idx, (pat, tok, _repl) in enumerate(TOKEN_SWAPS):
        rx = re.compile(pat)
        def _sub(m, _tok=tok, _idx=idx):
            key = f'{_tok}_{len(cap_flags.get(_tok, []))}'
            cap_flags.setdefault(_tok, []).append(m.group(1) if m.lastindex else '')
            return f'@@{_idx}:{len(cap_flags[_tok]) - 1}@@'
        s = rx.sub(_sub, s)
    # Phase 2: expand sentinels to canonical replacements
    def _expand(m):
        idx = int(m.group(1))
        occ = int(m.group(2))
        _pat, tok, repl = TOKEN_SWAPS[idx]
        lead = cap_flags[tok][occ]
        return repl.replace(r'\1', lead)
    s = re.sub(r'@@(\d+):(\d+)@@', _expand, s)
    return s


INTERIOR_OVERRIDES: dict[str, tuple[str | None, str]] = {
    'rm_fellhall': (
        'Fellhall',
        "The great hall of Fellhall: the House of Fell's high seat under its banners. "
        "The Fells own the forges of Ridgemere, from the Fell Ironworks and the Fell Foundry in the Cinders to the smithies of the city, "
        "and keep their accounts in the Iron Office off this hall.",
    ),
    'rm_grayrock_hall': (
        'Grayrock Hall',
        "The great hall of Grayrock Hall: the House of Grayrock's high seat under its banners. "
        "House Grayrock owns the finest wines, meads, spirits, preserves, orchards, and farms feeding Ridgemere: "
        "its press house, distillery, preserving house, and ageing cellars supply half the realm.",
    ),
    'rm_mossgrave_court': (
        'Timberland Court',
        "The great hall of Timberland Court: the House of Timberland's high seat under its banners. "
        "The Timberlands own the wharf of Ridgemere, its piers, its shipwrights, its timber sawmills, and the bonded warehouses "
        "and ships that carry the city's trade across the Sound.",
    ),
    'rm_the_fell_sawmill': (
        'The Timberland Sawmill',
        "The Timberland Sawmill: saw benches in rows between stacks of sawn cedar; the wheel outside drives them. "
        "House Timberland's great saw, cutting cedar planks, keels, and masts for the Timberland Shipwrights and the city's beams.",
    ),
    'rm_the_grayrock_ironworks': (
        'The Fell Ironworks',
        "The Fell Ironworks: furnaces along the back wall, anvils before them, pig iron stacked by the door. "
        "House Fell's great forge-hall: the roar never stops, rain or clear, turning ore and charcoal into bar iron for Ridgemere.",
    ),
    'rm_the_grayrock_foundry': (
        'The Fell Foundry',
        "The Fell Foundry: crucible furnaces, casting pits of sand and the moulds of bells, buckles and type. "
        "House Fell's foundry in the Cinders: bronze for fittings and harbour bells, iron for tools, axles, and ship hardware.",
    ),
    'rm_the_grayrock_iron_store': (
        'The Fell Iron Store',
        "House Fell goods waiting for a ship: bar iron, nails, forged tools, and castings, stacked, tallied and guarded.",
    ),
    'r2_timberland_s_forge_row': (
        "Fell's Forge Row",
        "Fell's Forge Row, smithy. A smithy of House Fell's on the Cinders: horseshoes, hinges and cart iron, the forges glowing from dawn till dusk.",
    ),
    'r2_timberland_s_forge_row_flat': (
        "Fell's Forge Row, the flat above",
        "Up the stairs from the shop, the family keeps a plain room or two: hearth, table, chests and bedding.",
    ),
    'r2_the_fell_press_house': (
        'The Grayrock Press House',
        "The Grayrock Press House: a great screw press, treading vats and casks stacked along the walls. "
        "House Grayrock's press house: the autumn harvest of apples, berries, and grapes crushed for Ridgemere's finest wines and ciders.",
    ),
    'r2_the_fell_distillery': (
        'The Grayrock Distillery',
        "The Grayrock Distillery: copper stills over slow fires, a worm-tub of cold water and casks of spirit and mead ageing in rows. "
        "House Grayrock's still house, famed across the coast for its smooth meads, brandies, and spirits.",
    ),
    'r2_the_fell_preserving_house': (
        'The Grayrock Preserving House',
        "The Grayrock Preserving House: preserving pans on the hearths, racks of apple rings drying, and crocks sealed with wax. "
        "Where House Grayrock turns its farm and orchard yields into winter preserves for city and shipboard pantries.",
    ),
    'r2_the_fell_cellars': (
        'The Grayrock Cellars',
        "House Grayrock's cellars: wine, mead, and brandy ageing in the cool stone vaults, cask after cask.",
    ),
    'r2_the_fell_wine_vaults': (
        'The Grayrock Wine Vaults',
        "The Grayrock Wine Vaults, provisioner. House Grayrock's wine, mead, and spirits merchant in the city: casks racked to the ceiling.",
    ),
    'r2_the_fell_wine_vaults_flat': (
        'The Grayrock Wine Vaults, the flat above',
        "Up the stairs from the shop, the family keeps a plain room or two: hearth, table, chests and bedding.",
    ),
    'rm_the_harbourmaster_s_office': (
        'The Timberland Wharf Office',
        "House Timberland's office on the wharf: tide tables, berth rolls, the warehouses' ledgers and a window over the whole Sound.",
    ),
    'r2_grayrock_shipwrights': (
        'Timberland Shipwrights',
        "Timberland Shipwrights: cedar timbers, ribs, oakum, and tools; a half-shaped keel on trestles. "
        "House Timberland's shipyard at the slipway, building coastal ketches and harbour barges.",
    ),
    'rm_the_greatly_bonded_warehouse': (
        'The Timberland Bonded Warehouse',
        "Timberland goods waiting for a ship, and cargo off the ships waiting for the Customs House: stacked, tallied and guarded.",
    ),
    'rm_the_fell_timber_store': (
        'The Timberland Long Store',
        "Timberland's long store on the wharf: cargo waiting for a ship, stacked, tallied and guarded.",
    ),
    'r2_the_grayrock_new_store': (
        'The Timberland New Store',
        "Timberland's newest store on the wharf: bales, casks and crates stacked to the beams, tallied twice and guarded.",
    ),
}

FACTION_DESCRIPTIONS = {
    'house_greatly': (
        'House Greatly',
        "The richest Great House of Ridgemere, seated at Greatly House inside the walls. "
        "Greatly owns stonework, brick and tile kilns, lime and plasterworks, colour works, builders' yards, and the Greatly Bank.",
    ),
    'house_fell': (
        'House Fell',
        "Great House seated at Fellhall. House Fell controls Ridgemere's ironworks, foundries, charcoal yards, and city smithies—"
        "forging the tools, nails, fittings, and blades that keep the realm working.",
    ),
    'house_grayrock': (
        'House Grayrock',
        "Great House seated at Grayrock Hall. House Grayrock owns the estates, orchards, farms, press houses, breweries, and distilleries "
        "that supply Ridgemere's finest wines, meads, spirits, and winter preserves.",
    ),
    'house_mossgrave': (
        'House Timberland',
        "Great House seated at Timberland Court. House Timberland controls Ridgemere's wharf, piers, shipbuilding yards, "
        "coastal shipping fleets, timber sawmills, and bonded warehouses.",
    ),
    'wharf_caravan_guild': (
        'The Wharf & Caravan Guild',
        "The combined shipping factors, market carters, and overland caravan-masters headquartered at the Timberland Wharf Office. "
        "They run coastal cargo alongside House Timberland and keep goods moving between Ridgemere, Sunfields, Fenshore, and the Ochre Pass.",
    ),
}

# Reassign faction_claims on the swapped industrial interiors!
CLAIM_MOVES: dict[str, tuple[str, str]] = {
    # Iron & Forging -> house_fell
    'rm_the_grayrock_ironworks': ('house_mossgrave', 'house_fell'),
    'rm_the_grayrock_foundry': ('house_mossgrave', 'house_fell'),
    'rm_the_grayrock_iron_store': ('house_mossgrave', 'house_fell'),
    'r2_timberland_s_forge_row': ('house_mossgrave', 'house_fell'),
    'r2_timberland_s_forge_row_flat': ('house_mossgrave', 'house_fell'),
    'rm_the_anchor_forge': ('house_mossgrave', 'house_fell'),
    'rm_the_anchor_forge_flat': ('house_mossgrave', 'house_fell'),
    'rm_nailers_forge': ('house_mossgrave', 'house_fell'),
    'rm_nailers_forge_flat': ('house_mossgrave', 'house_fell'),
    'rm_the_charcoal_store': ('house_mossgrave', 'house_fell'),
    # Wine, Spirits & Preserves -> house_grayrock
    'r2_the_fell_press_house': ('house_fell', 'house_grayrock'),
    'r2_the_fell_distillery': ('house_fell', 'house_grayrock'),
    'r2_the_fell_preserving_house': ('house_fell', 'house_grayrock'),
    'r2_the_fell_cellars': ('house_fell', 'house_grayrock'),
    'r2_the_fell_wine_vaults': ('house_fell', 'house_grayrock'),
    'r2_the_fell_wine_vaults_flat': ('house_fell', 'house_grayrock'),
    # Wharf, Shipping & Shipbuilding -> house_mossgrave (House Timberland)
    'rm_the_harbourmaster_s_office': ('house_grayrock', 'house_mossgrave'),
    'r2_grayrock_shipwrights': ('house_grayrock', 'house_mossgrave'),
    'rm_the_greatly_bonded_warehouse': ('house_grayrock', 'house_mossgrave'),
    'rm_the_fell_timber_store': ('house_grayrock', 'house_mossgrave'),
    'r2_the_grayrock_new_store': ('house_grayrock', 'house_mossgrave'),
    'r2_the_bay_light': ('house_grayrock', 'house_mossgrave'),
}

# Noble family NPC profile realignments (matching novel + canonical House trades)
NPC_OVERRIDES: dict[str, dict[str, str]] = {
    'rm_aldric_grayrock_': {
        'work_label': 'overseeing Grayrock wine & farms',
        'description': (
            'A steady black red wolf with a dark saddle across the back, Lord of House Grayrock, '
            'always on the road seeking new wine, mead, and harvest contracts across warmer valleys. His family sees him a few days a year.'
        ),
        'backstory': (
            'Aldric has not slept a full week in Grayrock Hall in six years; he tells himself the Grayrock vineyards, '
            'farms, and distilleries need him on the road, and half believes it.'
        ),
    },
    'rm_tobias_grayrock_': {
        'work_label': 'keeping the Grayrock cellars',
        'description': (
            'A long-limbed russet timber wolf with pale, nearly silver eyes, the Grayrock heir, '
            'stained with must and oak-cask resin from the cellars and farms.'
        ),
        'backstory': (
            'Tobias would rather oversee the orchards, presses, and stills than court politics, and knows he will have to do both.'
        ),
    },
    'rm_corwin_fell_': {
        'work_label': 'overseeing the Fell ironworks',
        'description': (
            'A steady brown long-legged maned wolf with a coat kept meticulously clean despite the soot, '
            'the Fell heir, loud and solid as a forge anvil.'
        ),
        'backstory': (
            'Corwin wants the Administration to grant House Fell sole mining and charcoal rights in the Rainward Hills, and says so in every tavern.'
        ),
    },
    'rm_isolde_fell_': {
        'backstory': (
            'Isolde has ruled House Fell since her husband was lost in an iron-barge wreck off the coast, and has never let a debt go.'
        ),
    },
    'rm_halvard_mossgrave': {
        'description': (
            'A rangy silver timber wolf with a limp that comes and goes with the weather, '
            'Lord of House Timberland, whose wharf, shipyards, and fleets carry the city\'s trade.'
        ),
        'backstory': (
            'Halvard knows every shipwright and pier-boss on the Wharf by name, and every one of them would lie to the Administration for him.'
        ),
    },
    'rm_wenna_mossgrave': {
        'work_label': "running the House's shipping trade",
        'description': (
            'A long-limbed brown timber wolf with a notched left ear, the Timberland heir, '
            'who runs the House\'s shipyards, piers, and coastal fleets.'
        ),
        'backstory': (
            'Wenna means to sail Timberland hulls into every port on the coast, carrying Fell iron and Grayrock vintages under her House\'s flag.'
        ),
    },
}

# Safe NPC work_area realignments (using already-verified walkable home/work coordinates)
NPC_WORK_MOVES: dict[str, str] = {
    'rm_aldric_grayrock_': 'rm_grayrock_hall',
    'rm_tobias_grayrock_': 'rm_grayrock_hall',
}


def main(world_key: str = 'ridgemere3') -> None:
    if world_key in REFUSED:
        raise SystemExit(f'Refused world {world_key!r}.')

    with world_db.connect(world_key, 'editor') as econn:
        wid = econn.execute('SELECT id FROM world.worlds LIMIT 1').fetchone()[0]
        with econn.transaction():
            # 1. world.interiors: rewrite all names & descriptions, then apply exact overrides
            int_rows = econn.execute('SELECT id, name, description FROM world.interiors WHERE world_id=%s', (wid,)).fetchall()
            int_changed = 0
            for iid, name, desc in int_rows:
                new_name = rewrite_text(name)
                new_desc = rewrite_text(desc)
                if iid in INTERIOR_OVERRIDES:
                    ov_name, ov_desc = INTERIOR_OVERRIDES[iid]
                    if ov_name is not None:
                        new_name = ov_name
                    new_desc = ov_desc
                if new_name != name or new_desc != desc:
                    econn.execute('UPDATE world.interiors SET name=%s, description=%s WHERE world_id=%s AND id=%s',
                                  (new_name, new_desc, wid, iid))
                    int_changed += 1

            # 2. world.links: rewrite door/stair names
            link_rows = econn.execute('SELECT id, name FROM world.links WHERE world_id=%s', (wid,)).fetchall()
            link_changed = 0
            for lid, lname in link_rows:
                new_name = rewrite_text(lname)
                if new_name != lname:
                    econn.execute('UPDATE world.links SET name=%s WHERE world_id=%s AND id=%s', (new_name, wid, lid))
                    link_changed += 1

            # 3. world.landmarks: rewrite text columns if present
            lm_cols = [r[0] for r in econn.execute(
                "SELECT column_name FROM information_schema.columns WHERE table_schema='world' AND table_name='landmarks' AND data_type='text'"
            ).fetchall() if r[0] not in ('world_id', 'id', 'cell_id', 'kind')]
            lm_changed = 0
            if lm_cols:
                cols_sql = ', '.join(lm_cols)
                for row in econn.execute(f'SELECT id, {cols_sql} FROM world.landmarks WHERE world_id=%s', (wid,)).fetchall():
                    lid = row[0]
                    vals = list(row[1:])
                    new_vals = [rewrite_text(v) for v in vals]
                    if new_vals != vals:
                        set_sql = ', '.join(f'{c}=%s' for c in lm_cols)
                        econn.execute(f'UPDATE world.landmarks SET {set_sql} WHERE world_id=%s AND id=%s',
                                      (*new_vals, wid, lid))
                        lm_changed += 1

            econn.execute('UPDATE world.worlds SET revision = revision + 1, updated_at = now() WHERE id=%s', (wid,))
        econn.commit()

    with world_db.connect(world_key, 'dm') as dconn:
        with dconn.transaction():
            # 4. live.factions descriptions
            for fid, (fname, fdesc) in FACTION_DESCRIPTIONS.items():
                dconn.execute(
                    'UPDATE live.factions SET name=%s, description=%s, updated_at=now() WHERE world_id=%s AND id=%s',
                    (fname, fdesc, wid, fid),
                )

            # 5. live.faction_claims realignment
            claims_moved = 0
            for area_id, (old_fac, new_fac) in CLAIM_MOVES.items():
                existing = dconn.execute(
                    'SELECT faction_id FROM live.faction_claims WHERE world_id=%s AND area=%s',
                    (wid, area_id),
                ).fetchall()
                existing_ids = {r[0] for r in existing}
                if old_fac in existing_ids:
                    if new_fac in existing_ids:
                        dconn.execute('DELETE FROM live.faction_claims WHERE world_id=%s AND faction_id=%s AND area=%s',
                                      (wid, old_fac, area_id))
                    else:
                        dconn.execute(
                            'UPDATE live.faction_claims SET faction_id=%s, updated_at=now() WHERE world_id=%s AND faction_id=%s AND area=%s',
                            (new_fac, wid, old_fac, area_id),
                        )
                    claims_moved += 1
                elif not existing_ids:
                    dconn.execute(
                        "INSERT INTO live.faction_claims (world_id, faction_id, area, origin) VALUES (%s, %s, %s, 'authored') ON CONFLICT DO NOTHING",
                        (wid, new_fac, area_id),
                    )
                    claims_moved += 1

            # 6. live.npcs text rewrite + bespoke noble overrides + safe work_area moves
            npc_cols = ['work_label', 'description', 'greeting', 'personality', 'backstory']
            npc_changed = 0
            for row in dconn.execute(f'SELECT id, {", ".join(npc_cols)}, home_area, home_x, home_y, work_area FROM live.npcs WHERE world_id=%s', (wid,)).fetchall():
                nid = row[0]
                vals = dict(zip(npc_cols, row[1:6]))
                home_area, home_x, home_y, work_area = row[6:10]
                new_vals = {k: rewrite_text(v) for k, v in vals.items()}
                if nid in NPC_OVERRIDES:
                    for k, v in NPC_OVERRIDES[nid].items():
                        new_vals[k] = v
                if new_vals['work_label'] and len(new_vals['work_label']) > LABEL_MOST:
                    new_vals['work_label'] = new_vals['work_label'][:LABEL_MOST]
                moved_work = nid in NPC_WORK_MOVES and work_area != NPC_WORK_MOVES[nid]
                if new_vals != vals or moved_work:
                    if moved_work:
                        dconn.execute(
                            '''UPDATE live.npcs SET work_label=%s, description=%s, greeting=%s, personality=%s, backstory=%s,
                                 work_area=%s, work_x=%s, work_y=%s WHERE world_id=%s AND id=%s''',
                            (new_vals['work_label'], new_vals['description'], new_vals['greeting'],
                             new_vals['personality'], new_vals['backstory'],
                             home_area, home_x, home_y, wid, nid),
                        )
                    else:
                        dconn.execute(
                            '''UPDATE live.npcs SET work_label=%s, description=%s, greeting=%s, personality=%s, backstory=%s
                               WHERE world_id=%s AND id=%s''',
                            (new_vals['work_label'], new_vals['description'], new_vals['greeting'],
                             new_vals['personality'], new_vals['backstory'], wid, nid),
                        )
                    npc_changed += 1

            # 7. Other live text tables (npc_voice, profession_slots, patrol_routes, npc_areas, figures)
            other_changed = 0
            for tbl, key_col, cols in [
                ('live.npc_voice', 'npc_id', ['persona', 'grammar', 'rules']),
                ('live.profession_slots', 'id', ['name', 'work_label']),
                ('live.patrol_routes', 'id', ['name']),
                ('live.npc_areas', 'id', ['name']),
                ('live.figures', 'id', ['name', 'title', 'about']),
            ]:
                for row in dconn.execute(f'SELECT {key_col}, {", ".join(cols)} FROM {tbl} WHERE world_id=%s', (wid,)).fetchall():
                    kval = row[0]
                    old_v = list(row[1:])
                    new_v = []
                    for c, v in zip(cols, old_v):
                        nv = rewrite_text(v)
                        if c == 'work_label' and nv and len(nv) > LABEL_MOST:
                            nv = nv[:LABEL_MOST]
                        new_v.append(nv)
                    if new_v != old_v:
                        set_sql = ', '.join(f'{c}=%s' for c in cols)
                        dconn.execute(f'UPDATE {tbl} SET {set_sql} WHERE world_id=%s AND {key_col}=%s',
                                      (*new_v, wid, kval))
                        other_changed += 1

        dconn.commit()

    print(
        f'Realigned House industries in {world_key} ({wid}): '
        f'{int_changed} interiors, {link_changed} links, {lm_changed} landmarks, '
        f'{claims_moved} faction claims, {npc_changed} NPCs, {other_changed} other live rows.'
    )


if __name__ == '__main__':
    main()
