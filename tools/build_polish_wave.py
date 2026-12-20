#!/usr/bin/env python3
"""P0 + P1 world polish for ridgemere3 (idempotent):
1. Adds 2 urban scentable POIs inside Ridgemere proper (w_ridgemere_0_1 & w_ridgemere_1_1)
   so Street Thief & Noble origins have immediate scentable landmarks (fixes P0 soft-block).
2. Places 3 living Ridgemere Forward Platoon wolf NPCs beside gifted_platoon_soldier at w_ridgemere_2_6.
3. Places 3 regional road-ward/factor NPCs in Sunfields, Fenshore, and Ochre Canyon so remote
   opening tutorials finish briskly locally without an 8-minute jog across empty wilderness.
"""
from __future__ import annotations

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_db
import world_store


LANDMARKS = [
    {
        'id': 'poi_sump_alley_drain',
        'cell': 'w_ridgemere_0_1',
        'x': 207.0,
        'y': 64.0,
        'kind': 'landmark',
        'name': 'The Iron Sump Drain',
        'description': 'A rusted storm-grate in the rain-slick Sump alley just north of The Knucklebones where street-thieves cache brass pins and trade whispered rumours.',
        'examine': (
            'Heavy iron bars slick with coal-rain span a sunken runnel beneath the Sump\'s crooked eaves. '
            'Chalk paw-marks scratched under the lip show which Watch patrols turn down the Wharf at dusk—and which alleys stay quiet.'
        ),
        'smell': 'Wet coal-soot, harbour brine, oiled boot-leather, and the faint tang of copper coins stashed under dry brick.',
        'search': (
            'Behind a loose cobble beside the grate lies a dry hollow dusted with chalk—a classic street-thief dead-drop '
            'used by Sump runners watching the Wharf warehouses.'
        ),
        'listen': 'Rainwater rushes under the iron bars while distant dockhands shout over creaking hawsers.',
        'concealed': False,
    },
    {
        'id': 'poi_heights_bell_step',
        'cell': 'w_ridgemere_1_1',
        'x': 118.0,
        'y': 118.0,
        'kind': 'landmark',
        'name': 'The Heights Bell-Step',
        'description': 'A carved limestone stair-landing linking Ridgemere\'s Commons to the upper stone terraces, chalked with House heraldry and public notices.',
        'examine': (
            'Rain-polished limestone steps climb toward the terraced roofs of the Heights. Beside the bronze bell-post, '
            'freshly pressed wax seals mark House petitions, merchant disputes, and invitations to the Commons inns.'
        ),
        'smell': 'Warm sealing wax, damp limestone, cedar hearth-smoke from the upper houses, and lavender pomade.',
        'search': (
            'Tucked beneath the bell-post\'s brass rim sits a neat ledger-strip listing the week\'s House sponsors and '
            'whose word carries weight with Ridgemere\'s merchants.'
        ),
        'listen': 'The bronze hour-bell hums softly in the drizzle above the murmur of the Commons market.',
        'concealed': False,
    },
]

NPCS = [
    # Forward Platoon NPCs at Hollow Watchtower (w_ridgemere_2_6) for gifted_platoon_soldier
    {
        'id': 'rm_platoon_sgt_bramwell',
        'name': 'Sergeant Bramwell Ashpaw',
        'role': 'guard',
        'description': 'A broad-shouldered ash-grey timber wolf in rain-darkened Ridgemere mail, scanning the Hollow Watchtower with calm steel in his eyes.',
        'greeting': 'Keep your muzzle low, specialist. Our platoon has Rusk Cinderjaw\'s brigands pinned inside the Watchtower—ready your Gift and check the wind.',
        'personality': 'Steady, tactical, and fiercely loyal to his platoon; trusts Gifted specialists who keep cool heads under pressure.',
        'backstory': 'Twenty winters in Ridgemere\'s road-guards; brought a small forward platoon south to end the salt-cart ambushes.',
        'work_label': 'forward platoon sergeant',
        'age': 39,
        'voice': 2,
        'appearance': {'species': 'timber', 'sex': 'male', 'stature': 'tall', 'pattern': 'saddle', 'baseColor': 2, 'gradientColor': 1, 'markingColor': 0},
        'area': 'w_ridgemere_2_6', 'x': 43, 'y': 35,
    },
    {
        'id': 'rm_platoon_cpl_tamsin',
        'name': 'Corporal Tamsin Ridge',
        'role': 'guard',
        'description': 'A wiry russet wolf checking iron spear-straps beside a damp canvas pack, ears cocked toward the ruined tower.',
        'greeting': 'Scent\'s thick with sour cider and hot pitch from that tower, specialist. Say the word and we move on your flank.',
        'personality': 'Brisk, dry-humoured, and sharp-nosed; keeps the platoon\'s nerves steady before a raid.',
        'backstory': 'Rose from Ridgemere\'s Northgate watch to second-in-command of Bramwell\'s road platoon.',
        'work_label': 'forward platoon corporal',
        'age': 29,
        'voice': 1,
        'appearance': {'species': 'red', 'sex': 'female', 'stature': 'average', 'pattern': 'solid', 'baseColor': 4, 'gradientColor': 2, 'markingColor': 1},
        'area': 'w_ridgemere_2_6', 'x': 46, 'y': 35,
    },
    {
        'id': 'rm_platoon_scout_halvor',
        'name': 'Scout Halvor Briar',
        'role': 'guard',
        'description': 'A lean mottled wolf crouched by the roadside bracken, eyes fixed on the Watchtower gate.',
        'greeting': 'Three brigands inside, maybe a lookout on the stones. Sweep the yard with your nose before we rush them.',
        'personality': 'Quiet, observant, and methodical; speaks in short scouting reports.',
        'backstory': 'Former Rainwood hunter hired onto Ridgemere\'s forward patrol for his sharp scenting.',
        'work_label': 'forward platoon scout',
        'age': 26,
        'voice': 0,
        'appearance': {'species': 'timber', 'sex': 'male', 'stature': 'average', 'pattern': 'saddle', 'baseColor': 3, 'gradientColor': 1, 'markingColor': 2},
        'area': 'w_ridgemere_2_6', 'x': 45, 'y': 32,
    },
    # Regional tutorial hand-in contacts (fixes 7.5-8.7 min tutorial jogs!)
    {
        'id': 'rm_factor_maren_sunfield',
        'name': 'Factor Maren Sunfield',
        'role': 'merchant',
        'description': 'A warm-eyed tawny wolf in a flour-dusted apron tallying wax-sealed produce baskets beside a Sunfields road-cart.',
        'greeting': 'Good harvest morning, neighbour! Bring your foraged herbs and hillside findings here—my wain runs north to Ridgemere at dusk.',
        'personality': 'Practical, encouraging, and generous with country wisdom for young wolves leaving the farms.',
        'backstory': 'Buys honey, grain, and herbs from Sunfields farmsteads and runs regular produce wains up to Ridgemere\'s Commons.',
        'work_label': 'Sunfields road-factor',
        'age': 41,
        'voice': 1,
        'appearance': {'species': 'timber', 'sex': 'female', 'stature': 'average', 'pattern': 'solid', 'baseColor': 5, 'gradientColor': 3, 'markingColor': 2},
        'area': 'w_ridgemere_7_14', 'x': 112, 'y': 116,
    },
    {
        'id': 'rm_bailiff_korin_fen',
        'name': 'Bailiff Korin Fen',
        'role': 'guard',
        'description': 'A weather-beaten slate-coated wolf wrapped in a waxed reed-cloak, holding a hooded marsh-lantern by the skiff landing.',
        'greeting': 'Steady footing on the reeds, boat-hand. If you\'ve scented salvage off the lantern skiffs, log it with me before you head north to Ridgemere\'s Wharf.',
        'personality': 'Gruff, fair, and deeply familiar with every drowned ruin and smuggler tide along Fenshore.',
        'backstory': 'Keeps the southern marsh landings safe for coastal skiffs running cargo up to Ridgemere.',
        'work_label': 'Fenshore landing bailiff',
        'age': 44,
        'voice': 2,
        'appearance': {'species': 'timber', 'sex': 'male', 'stature': 'average', 'pattern': 'saddle', 'baseColor': 1, 'gradientColor': 2, 'markingColor': 0},
        'area': 'w_ridgemere_3_13', 'x': 62, 'y': 126,
    },
    {
        'id': 'rm_caravan_darek_ochre',
        'name': 'Caravan-Master Darek Ochre',
        'role': 'merchant',
        'description': 'A sun-bleached sandy wolf with scarred forepaws and brass waybill rings clinking at his collar.',
        'greeting': 'By the Bright One—you survived that wagon ambush? Hand me the torn waybill and catch your breath; I\'ll send riders west to Ridgemere while you recover.',
        'personality': 'Hard-nosed, protective of caravan guards, and quick to pay an honest debt.',
        'backstory': 'Leads salt and copper caravans across the Ochre Canyons and keeps track of every missing escort crew on the eastern roads.',
        'work_label': 'Ochre Pass caravan-master',
        'age': 48,
        'voice': 2,
        'appearance': {'species': 'maned', 'sex': 'male', 'stature': 'tall', 'pattern': 'solid', 'baseColor': 5, 'gradientColor': 4, 'markingColor': 1},
        'area': 'w_ridgemere_11_9', 'x': 56, 'y': 112,
    },
]


def main(world_key: str = 'ridgemere3') -> None:
    with world_db.connect(world_key, 'editor') as conn:
        wid = conn.execute('SELECT id FROM world.worlds LIMIT 1').fetchone()[0]
        lm_cols = list(world_store.TABLES['world.landmarks'][1])
        lm_rest = [c for c in lm_cols if c not in ('world_id', 'id')]
        lm_sql = (
            f'INSERT INTO world.landmarks ({", ".join(lm_cols)}) VALUES ({", ".join(["%s"] * len(lm_cols))}) '
            f'ON CONFLICT (world_id, id) DO UPDATE SET ' + ', '.join(f'{c} = excluded.{c}' for c in lm_rest)
        )
        max_pos = conn.execute('SELECT coalesce(max(position), -1) FROM world.landmarks WHERE world_id=%s', (wid,)).fetchone()[0]
        with conn.transaction():
            for lm in LANDMARKS:
                row = conn.execute('SELECT position FROM world.landmarks WHERE world_id=%s AND id=%s', (wid, lm['id'])).fetchone()
                if row:
                    pos = row[0]
                else:
                    max_pos += 1
                    pos = max_pos
                conn.execute(lm_sql, world_store.landmark_row(wid, lm, pos, concealed=True))
            conn.execute('UPDATE world.worlds SET revision = revision + 1, updated_at = now() WHERE id = %s', (wid,))
        conn.commit()

    with world_db.connect(world_key, 'dm') as dconn:
        max_npos = dconn.execute('SELECT coalesce(max(position), -1) FROM live.npcs WHERE world_id=%s', (wid,)).fetchone()[0]
        with dconn.transaction():
            for n in NPCS:
                row = dconn.execute('SELECT position FROM live.npcs WHERE world_id=%s AND id=%s', (wid, n['id'])).fetchone()
                if row:
                    npos = row[0]
                else:
                    max_npos += 1
                    npos = max_npos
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
                         appearance=excluded.appearance,
                         home_area=excluded.home_area, home_x=excluded.home_x, home_y=excluded.home_y,
                         work_area=excluded.work_area, work_x=excluded.work_x, work_y=excluded.work_y,
                         evening_area=excluded.evening_area, evening_x=excluded.evening_x, evening_y=excluded.evening_y,
                         protected=excluded.protected''',
                    (
                        wid, n['id'], n['name'], n['role'], n['description'], n['greeting'],
                        n['personality'], n['backstory'], n['work_label'],
                        n['age'], n['voice'], world_store.Jsonb(n['appearance']), True, 45, 2, 3, 6.0, 22.0,
                        n['area'], n['x'], n['y'], n['area'], n['x'], n['y'], n['area'], n['x'], n['y'],
                        'authored', npos, False, True,
                    ),
                )
        dconn.commit()
    print(f'Polish wave applied: {len(LANDMARKS)} urban POIs + {len(NPCS)} platoon/regional NPCs in {world_key} ({wid}).')


if __name__ == '__main__':
    main()
