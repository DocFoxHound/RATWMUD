#!/usr/bin/env python3
"""Generate & validate Campaigns 7 (Keepers of the Old Stones) and 8 (The Four Noble Houses)."""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from faction_campaign_builder import (  # noqa: E402
    act_turn_on,
    cond_all,
    cond_sw,
    eff_foe,
    eff_journal,
    eff_ping,
    eff_quest_start,
    eff_reward,
    eff_tell,
    eff_warrant,
    make_program,
    obj_foe,
    obj_poi,
    obj_talk,
    rew_deed,
    rew_greet,
    rew_item,
    rew_remember,
    rew_standing,
    rew_title,
    trigger_on,
    var_switch,
)


def build_old_stones() -> None:
    variables = [
        var_switch('act1', 'Started Old Stones Act I: Dust and Ribbons.'),
        var_switch('act2', 'Started Old Stones Act II: The Mundane Puzzle.'),
        var_switch('act3', 'Started Old Stones Act III: The Forbidden Vault.'),
        var_switch('vault_path', 'Chose Honorable (Warden) vs. Shadow (Syndicate) path into the Warden Vault.'),
        var_switch('act4', 'Started Old Stones Act IV: The Gospel of Fire or Silence.'),
        var_switch('gospel_chosen', 'Chose Devout, Heretic, or Shadow Prelate ending.'),
        var_switch('heretic_hunters', 'Warden Hunt interceptors dispatched against the Heretic.', scope='story'),
        var_switch('side_confess', 'Started The Whispering Confessional sidequest.'),
        var_switch('side_relics', 'Started Relic Recovery sidequest.'),
        var_switch('barrow_foes', 'Barrow scavengers confronted.', scope='story'),
        var_switch('side_library', 'Started The Heretic\'s Library sidequest.'),
    ]

    quests = [
        {
            'id': 'stones_act1_ribbons',
            'title': 'Act I: Dust and Ribbons',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Assist the Canonization Project by cataloging red-ribboned scrolls, decoding a hymn of captivity, and uncovering a bricked-over mosaic in the Cathedral crypt.',
            'objectives': [
                obj_poi('o1_1_table', '1.1 The Clerk\'s Errand: Examine The Concord Stone-Rubbing Table at The Records Office to catalog antique scrolls.', 'poi examined', 'poi_hq_old_stones'),
                obj_poi('o1_1_annex', '1.1 The Clerk\'s Errand: Search The Highmere Hermitage annex to recover two missing parish scrolls.', 'poi searched', 'poi_highmere_hermitage', ['o1_1_table']),
                obj_talk('o1_2_hymn', '1.2 The Drinking Song: Translate the tattered captivity hymn with Head Keeper Elara Chalkwell.', 'rm_archivist_elara', ['o1_1_annex']),
                obj_poi('o1_3_crypt', '1.3 Beneath the Nave: Search The Bricked-Over Catacomb Mosaic inside the Cathedral crypt to uncover the falling black wolf.', 'poi searched', 'poi_cathedral_catacombs_mosaic', ['o1_2_hymn']),
            ],
            'rewards': [
                rew_standing('old_stones_circle', 8, 'Decoded the dead liturgical script and uncovered the hidden crypt mosaic.'),
                rew_item('printed_book', 'old_stones_lexicon', 'Red-Ribboned Lexicon of the Dead Script'),
            ],
        },
        {
            'id': 'stones_act2_puzzle',
            'title': 'Act II: The Mundane Puzzle',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Piece together the cipher from drowned abbey scrolls and a desert monolith—unmasking the Bright One and the Dark One—then face the Concord Inquisitor.',
            'objectives': [
                obj_poi('o2_1_abbey', '2.1 The Sunken Annex: Search The Drowned Abbey Reliquary to read the matched property deed and burial rite.', 'poi searched', 'poi_swamp_abbey_scrolls'),
                obj_poi('o2_2_monolith', '2.2 The Desert Monolith: Search The Shrine of the Falling Star in the Red Waste to read the unedited pre-Concord chronicle.', 'poi searched', 'poi_desert_dark_one_shrine', ['o2_1_abbey']),
                obj_talk('o2_3_inquisitor', '2.3 The Fork in the Robe: Meet Concord Inquisitor Thorne Ashveil at Ridgemere Cathedral.', 'rm_concord_inquisitor_thorne', ['o2_2_monolith']),
                obj_talk('o2_3_broker', '2.3 The Fork in the Robe: Hear Verrick Coalwhisker\'s quiet offer at The Knucklebones for dirt on Church leadership.', 'rm_sump_broker_verrick', ['o2_3_inquisitor']),
            ],
            'rewards': [
                rew_standing('old_stones_circle', 10, 'Decoded the hidden pre-Concord history of the Bright One and Dark One.'),
                rew_deed('Decoded the pre-Concord cipher naming the Bright One a Blood Wolf tyrant and the Dark One founder of the Wardens.'),
            ],
        },
        {
            'id': 'stones_act3_vault',
            'title': 'Act III: The Forbidden Vault',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Choose the Honorable Path (Warden permission) or Shadow Path (Syndicate burglary) to breach Whitefang\'s Archive Vault and read the unredacted Founding Accord.',
            'objectives': [
                obj_talk('o3_2_way_in', '3.2 Two Ways In: Earn scholarly access from Marshal Aldric Frosthem (Honorable Path) OR hire Kestrel Cinderpaw (Shadow Path).', ['rm_warden_marshal', 'rm_sump_lieutenant_kestrel']),
                obj_poi('o3_3_accord', '3.3 The Concord\'s Lie: Search The Black-and-Silver Archive Vault at Whitefang Outpost to read the original Founding Accord.', 'poi searched', 'poi_warden_order_vault', ['o3_2_way_in']),
            ],
            'rewards': [
                rew_standing('old_stones_circle', 10, 'Recovered the unredacted Founding Accord from the Warden Order Vault.'),
            ],
        },
        {
            'id': 'stones_act4_gospel',
            'title': 'Act IV: The Gospel of Fire or Silence',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Decide the fate of the world-shattering Codex: seal it with Abbot Lionel (Devout), preach it at Northgate Square (Heretic), or blackmail the Church via Verrick (Shadow Prelate).',
            'objectives': [
                obj_talk('o4_1_decide', '4.1 The Confrontation: Hand the Codex to Abbot Lionel (Devout), hand copies to Verrick (Shadow Prelate), OR examine Northgate Bridge to preach the raw truth (Heretic)!', ['rm_lionel_ropestack', 'rm_sump_broker_verrick']),
            ],
            'rewards': [
                rew_item('printed_book', 'unredacted_codex', 'Codex of the Unredacted Founding Accord'),
                rew_deed('Uncovered the Founding Accord and decided whether Ridgemere lives in Silence, Fire, or Shadow.'),
                rew_remember('founding_accord_truth', 'decided', scope='realm'),
            ],
        },
        {
            'id': 'stones_side_confessional',
            'title': 'Clerical Mystery: The Whispering Confessional',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Priest Agnes Wetley suffers nightmares after hearing a murderer\'s confession. Decide whether to uphold the sacred seal or tip off the Watch.',
            'objectives': [
                obj_talk('wc_choose', 'Uphold the sacred seal with Abbot Lionel Ropestack OR quietly tip off Commander Corra Slagmore.', ['rm_lionel_ropestack', 'rm_corra_slagmore']),
            ],
            'rewards': [rew_standing('old_stones_circle', 5, 'Resolved the crisis of the Whispering Confessional.')],
        },
        {
            'id': 'stones_side_relics',
            'title': 'Clerical Duty: Relic Recovery',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Clear scavengers out of the ancient Shepherd\'s Barrow to recover stolen silver chalices and pre-Concord carvings.',
            'objectives': [
                obj_poi('rr_barrow', 'Examine The Shepherd\'s Barrow in the Larkdowns to confront the relic scavengers.', 'poi examined', 'poi_shepherds_barrow'),
                obj_foe('rr_clear', 'Drive off the barrow scavengers.', 'barrow_scavengers', ['rr_barrow']),
                obj_talk('rr_return', 'Return the recovered silver chalices to Elara Chalkwell at The Records Office.', 'rm_archivist_elara', ['rr_clear']),
            ],
            'rewards': [rew_standing('old_stones_circle', 6, 'Recovered stolen pre-Concord relics from the Shepherd\'s Barrow.')],
        },
        {
            'id': 'stones_side_library',
            'title': 'Clerical Mystery: The Heretic\'s Library',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Locate a banned pre-Concord treatise hidden in the Whitefangs—turn it over to the Inquisitor to burn, or save it for Elara\'s archive.',
            'objectives': [
                obj_poi('hl_find', 'Search The Snow-Buried Courier Pack in the Whitefangs to recover the banned pre-Concord book.', 'poi searched', 'poi_whitefangs_buried_pack'),
                obj_talk('hl_decide', 'Hand the banned book to Inquisitor Thorne (burn it) OR Archivist Elara Chalkwell (preserve and study it).', ['rm_concord_inquisitor_thorne', 'rm_archivist_elara'], ['hl_find']),
            ],
            'rewards': [rew_standing('old_stones_circle', 5, 'Decided the fate of the banned pre-Concord treatise.')],
        },
    ]

    triggers = [
        trigger_on('to_start_act1', 'conversation', {'target': 'rm_lionel_ropestack'}, cond_sw('act1', False), [
            act_turn_on('act1'),
            eff_quest_start('stones_act1_ribbons'),
            eff_tell('Abbot Lionel Ropestack hands you a red-ribboned ledger. "Assist the Concord\'s Canonization Project: catalog the scrolls at The Records Office and fetch two more from Highmere Hermitage."'),
        ]),
        trigger_on('to_start_act2', 'quest completed', {'detail': 'stones_act1_ribbons'}, cond_sw('act2', False), [
            act_turn_on('act2'),
            eff_quest_start('stones_act2_puzzle'),
            eff_tell('Behind the crypt altar gleamed a bricked-over mosaic of a falling silver-eyed black wolf! Travel to the Sallow Fens abbey ruins and the Desert Shrine to trace the rest of the cipher.'),
        ]),
        trigger_on('to_start_act3', 'quest completed', {'detail': 'stones_act2_puzzle'}, cond_sw('act3', False), [
            act_turn_on('act3'),
            eff_quest_start('stones_act3_vault'),
            eff_tell('The scrolls reveal the unthinkable: the Bright One was a mortal Blood Wolf tyrant, and the Dark One was his Blinker lover who founded the Warden Order! Reach Whitefang\'s Archive Vault for the final proof.'),
        ]),
        trigger_on('to_vault_honor', 'conversation', {'target': 'rm_warden_marshal'}, cond_all(cond_sw('act3', True), cond_sw('vault_path', False)), [
            act_turn_on('vault_path'),
            eff_reward(rew_standing('warden_order', 5, 'Earned rare scholarly permission to view Whitefang\'s outer archives.')),
            eff_journal('Honorable Path: Marshal Aldric Frosthem granted you escorted access to the Black-and-Silver Archive Vault.'),
        ]),
        trigger_on('to_vault_shadow', 'conversation', {'target': 'rm_sump_lieutenant_kestrel'}, cond_all(cond_sw('act3', True), cond_sw('vault_path', False)), [
            act_turn_on('vault_path'),
            eff_reward(rew_standing('sump_syndicate', 5, 'Hired Sump burglars to slip into Whitefang\'s Archive Vault.')),
            eff_journal('Shadow Path: Kestrel Cinderpaw slipped you duplicate lock-picks for Whitefang\'s Archive Vault.'),
        ]),
        trigger_on('to_start_act4', 'quest completed', {'detail': 'stones_act3_vault'}, cond_sw('act4', False), [
            act_turn_on('act4'),
            eff_quest_start('stones_act4_gospel'),
            eff_tell('The unredacted Founding Accord proves the Canonization Project exists to DESTROY every scroll that remembers! Choose: Abbot Lionel (Devout), Examine Northgate Bridge (Heretic), or Verrick (Shadow Prelate).'),
        ]),
        trigger_on('to_end_devout', 'conversation', {'target': 'rm_lionel_ropestack'}, cond_all(cond_sw('act4', True), cond_sw('gospel_chosen', False)), [
            act_turn_on('gospel_chosen'),
            eff_reward(rew_title('Keeper of the Sealed Canon')),
            eff_reward(rew_standing('old_stones_circle', 10, 'Sealed the dangerous truth to preserve civic stability.')),
            eff_reward(rew_standing('council_of_houses', 8, 'Upheld Church and Concord stability in Ridgemere.')),
            eff_reward(rew_remember('old_stones_ending', 'devout_silence', scope='realm')),
            eff_tell('Ending — The Devout Path: You seal the unredacted Accord behind stone and velvet. The world keeps its peace, and the Cathedral raises you to high rank over Ridgemere\'s politics.'),
        ]),
        trigger_on('to_end_heretic', 'poi examined', {'target': 'poi_ridgemere_main_gates'}, cond_all(cond_sw('act4', True), cond_sw('gospel_chosen', False)), [
            act_turn_on('gospel_chosen'),
            act_turn_on('heretic_hunters'),
            {'do': 'effect', 'effect': {'kind': 'objective.complete', 'quest': 'stones_act4_gospel', 'objective': 'o4_1_decide', 'player': '$actor'}},
            eff_reward(rew_title('Heretic of the Unredacted Word')),
            eff_reward(rew_standing('old_stones_circle', -10, 'Preached the forbidden truth of the Bright One in open square.')),
            eff_reward(rew_standing('warden_order', -10, 'Declared an Enemy of the Concord and Warden Order.')),
            eff_warrant('ridgemere', 150, 'Heresy against the Concord Canon and unsealing the Founding Accord.'),
            eff_foe('warden_heretic_hunters', 'Concord & Warden Hunt Squad', 'w_ridgemere_1_0', 122, 124, 'champion', 2, 'Inquisitorial enforcers and Warden trackers dispatched immediately to silence the Heretic.'),
            eff_reward(rew_remember('old_stones_ending', 'heretic_fire', scope='realm')),
            eff_tell('HERESY AT NORTHGATE! Translated pamphlets scatter across Ridgemere proclaiming the Bright One a Blood Wolf tyrant and the Dark One founder of the Wardens! Concord Hunt Orders have been issued!', to='world'),
        ]),
        trigger_on('to_end_shadow', 'conversation', {'target': 'rm_sump_broker_verrick'}, cond_all(cond_sw('act4', True), cond_sw('gospel_chosen', False)), [
            act_turn_on('gospel_chosen'),
            eff_reward(rew_title('Shadow Prelate of Ridgemere')),
            eff_reward(rew_standing('sump_syndicate', 10, 'Turned the unredacted Founding Accord into permanent leverage over the Church.')),
            eff_reward(rew_remember('old_stones_ending', 'shadow_prelate', scope='realm')),
            eff_tell('Ending — The Shadow Prelate: With Syndicate-backed copies hanging over Abbot Lionel and Inquisitor Thorne, you rule Ridgemere\'s altar politics from behind the curtain.'),
        ]),
        # Sidequests
        trigger_on('to_side_confess', 'conversation', {'target': 'rm_agnes_wetley'}, cond_sw('side_confess', False), [
            act_turn_on('side_confess'),
            eff_quest_start('stones_side_confessional'),
            eff_tell('Agnes Wetley trembles beside the nave pillar. "A killer confessed to me last night. Do we guard the sacred seal with Abbot Lionel, or warn Commander Slagmore before he strikes again?"'),
        ]),
        trigger_on('to_side_relics', 'conversation', {'target': 'rm_archivist_elara'}, cond_sw('side_relics', False), [
            act_turn_on('side_relics'),
            eff_quest_start('stones_side_relics'),
            eff_tell('Elara Chalkwell adjusts her ink-stained cuffs. "Grave-scavengers broke into the Shepherd\'s Barrow and lifted pre-Concord silver chalices. Drive them off and bring the relics back!"'),
        ]),
        trigger_on('to_barrow_foes', 'poi examined', {'target': 'poi_shepherds_barrow'}, cond_all(cond_sw('side_relics', True), cond_sw('barrow_foes', False)), [
            act_turn_on('barrow_foes'),
            eff_foe('barrow_scavengers', 'Barrow Relic Scavengers', 'w_ridgemere_9_10', 120, 120, 'tough', 2, 'Armed tomb-robbers prying silver chalices out of the ancient Shepherd\'s Barrow.'),
            eff_tell('Scavengers scramble up from the barrow trench with stolen silver glinting in their packs!'),
        ]),
        trigger_on('to_side_library', 'conversation', {'target': 'rm_concord_inquisitor_thorne'}, cond_sw('side_library', False), [
            act_turn_on('side_library'),
            eff_quest_start('stones_side_library'),
            eff_tell('Inquisitor Thorne narrows his eyes. "A banned pre-Concord treatise was lost in a courier pack up in the Whitefangs. Recover it—and see that it reaches the right fire."'),
        ]),
    ]

    def stones_to_act4(who: str, honor: bool) -> list[dict]:
        return [
            {'id': 'e1', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_lionel_ropestack', 'cell': 'r2_the_cathedral_of_ridgemere'},
            {'id': 'e2', 'kind': 'poi examined', 'day': 1, 'actor': who, 'target': 'poi_hq_old_stones', 'cell': 'r2_the_records_office'},
            {'id': 'e3', 'kind': 'poi searched', 'day': 1, 'actor': who, 'target': 'poi_highmere_hermitage', 'cell': 'w_ridgemere_6_1'},
            {'id': 'e4', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_archivist_elara', 'cell': 'r2_the_records_office'},
            {'id': 'e5', 'kind': 'poi searched', 'day': 1, 'actor': who, 'target': 'poi_cathedral_catacombs_mosaic', 'cell': 'r2_the_cathedral_of_ridgemere_crypt'},
            {'id': 'e6', 'kind': 'poi searched', 'day': 2, 'actor': who, 'target': 'poi_swamp_abbey_scrolls', 'cell': 'w_ridgemere_4_13'},
            {'id': 'e7', 'kind': 'poi searched', 'day': 2, 'actor': who, 'target': 'poi_desert_dark_one_shrine', 'cell': 'w_ridgemere_14_10'},
            {'id': 'e8', 'kind': 'conversation', 'day': 2, 'actor': who, 'target': 'rm_concord_inquisitor_thorne', 'cell': 'r2_the_cathedral_of_ridgemere'},
            {'id': 'e9', 'kind': 'conversation', 'day': 2, 'actor': who, 'target': 'rm_sump_broker_verrick', 'cell': 'r2_the_knucklebones'},
            {'id': 'e10', 'kind': 'conversation', 'day': 3, 'actor': who, 'target': 'rm_warden_marshal' if honor else 'rm_sump_lieutenant_kestrel', 'cell': 'warden_outpost_hall' if honor else 'r2_the_knucklebones'},
            {'id': 'e11', 'kind': 'poi searched', 'day': 3, 'actor': who, 'target': 'poi_warden_order_vault', 'cell': 'warden_outpost_hall'},
        ]

    tests = [
        {
            'name': 'Old Stones Path 1: Honorable Vault + Devout ending + all 3 clerical sidequests',
            'cohort': ['player-os1'],
            'expect': ['open'],
            'events': stones_to_act4('player-os1', True)
            + [
                {'id': 'e12', 'kind': 'conversation', 'day': 4, 'actor': 'player-os1', 'target': 'rm_lionel_ropestack', 'cell': 'r2_the_cathedral_of_ridgemere'},
                # Sidequests
                {'id': 'e13', 'kind': 'conversation', 'day': 5, 'actor': 'player-os1', 'target': 'rm_agnes_wetley', 'cell': 'r2_the_cathedral_of_ridgemere'},
                {'id': 'e14', 'kind': 'conversation', 'day': 5, 'actor': 'player-os1', 'target': 'rm_corra_slagmore', 'cell': 'r2_the_keep'},
                {'id': 'e15', 'kind': 'poi examined', 'day': 5, 'actor': 'player-os1', 'target': 'poi_shepherds_barrow', 'cell': 'w_ridgemere_9_10'},
                {'id': 'e16', 'kind': 'foe defeated', 'day': 5, 'actor': 'player-os1', 'target': 'barrow_scavengers', 'cell': 'w_ridgemere_9_10'},
                {'id': 'e17', 'kind': 'conversation', 'day': 5, 'actor': 'player-os1', 'target': 'rm_archivist_elara', 'cell': 'r2_the_records_office'},
                {'id': 'e18', 'kind': 'poi searched', 'day': 5, 'actor': 'player-os1', 'target': 'poi_whitefangs_buried_pack', 'cell': 'w_ridgemere_12_2'},
                {'id': 'e19', 'kind': 'conversation', 'day': 5, 'actor': 'player-os1', 'target': 'rm_archivist_elara', 'cell': 'r2_the_records_office'},
            ],
            'expectQuests': {
                'stones_act4_gospel': {'player-os1': 'done'},
                'stones_side_confessional': {'player-os1': 'done'},
                'stones_side_relics': {'player-os1': 'done'},
                'stones_side_library': {'player-os1': 'done'},
            },
        },
        {
            'name': 'Old Stones Path 2: Shadow Vault + Heretic Path (World Announcement + Warrant + Warden Hunters)',
            'cohort': ['player-os2'],
            'expect': ['open'],
            'events': stones_to_act4('player-os2', False)
            + [{'id': 'e12', 'kind': 'poi examined', 'day': 4, 'actor': 'player-os2', 'target': 'poi_ridgemere_main_gates', 'cell': 'w_ridgemere_1_0'}],
            'expectQuests': {'stones_act4_gospel': {'player-os2': 'done'}},
        },
        {
            'name': 'Old Stones Path 3: Shadow Prelate (Syndicate Blackmail)',
            'cohort': ['player-os3'],
            'expect': ['open'],
            'events': stones_to_act4('player-os3', False)
            + [{'id': 'e12', 'kind': 'conversation', 'day': 4, 'actor': 'player-os3', 'target': 'rm_sump_broker_verrick', 'cell': 'r2_the_knucklebones'}],
            'expectQuests': {'stones_act4_gospel': {'player-os3': 'done'}},
        },
    ]

    make_program(
        'camp-old-stones',
        'Keepers of the Old Stones Campaign: The Gospel of Fire or Silence',
        'cos',
        'Speak with Abbot Lionel Ropestack inside Ridgemere Cathedral to begin the Keepers of the Old Stones campaign.',
        variables,
        quests,
        triggers,
        tests,
    )


def build_noble_houses() -> None:
    variables = [
        var_switch('house_chosen', 'Joined one of the Four Great Houses for Act I: The Family Trade.'),
        var_switch('mine_brigands', 'Brigands besieging House Fell\'s iron vein confronted.', scope='story'),
        var_switch('timb_pirates', 'River pirates preying on House Timberland hulls confronted.', scope='story'),
        var_switch('act2', 'Started Noble Houses Act II: Turning the Streets and the Labor.'),
        var_switch('act3', 'Started Noble Houses Act III: Turning the Crown\'s Pillars.'),
        var_switch('rival_coalition', 'Rival three-House coalition convoy intercepted.', scope='story'),
        var_switch('act4', 'Started Noble Houses Act IV: The Crown and the Concord.'),
        var_switch('side_espionage', 'Started Industrial Espionage sidequest.'),
        var_switch('side_scion', 'Started The Wayward Scion sidequest.'),
        var_switch('side_escort', 'Started Tax Collector\'s Escort sidequest.'),
    ]

    quests = [
        {
            'id': 'houses_act1_fell',
            'title': 'Act I (House Fell): Iron, Steel & Forge Contracts',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Prove your mettle for House Fell: break a brigand siege on the iron vein, expose watered-down steel, and win the Ridgemere Watch forging contract.',
            'objectives': [
                obj_poi('hf_mine', 'House Fell I: Examine The Miners\' Lantern Niche to confront brigands besieging the iron vein.', 'poi examined', 'poi_kestrel_mine_shrine'),
                obj_foe('hf_clear', 'House Fell I: Defeat the mountain iron-vein brigands.', 'mine_siege_brigands', ['hf_mine']),
                obj_poi('hf_smelter', 'House Fell II: Smell The Old Assay Smelter to expose a rival smelter watering down steel.', 'poi smelled', 'poi_greyteeth_forge_ruin', ['hf_clear']),
                obj_talk('hf_watch', 'House Fell III: Lock in the Watch weapon-forging contract with Commander Corra Slagmore.', 'rm_corra_slagmore', ['hf_smelter']),
            ],
            'rewards': [
                rew_standing('house_fell', 10, 'Secured House Fell\'s iron vein and Watch forging contract.'),
                rew_item('steel_sword', 'fell_master_blade', 'Fell Foundry Masterwork Blade'),
            ],
        },
        {
            'id': 'houses_act1_greatly',
            'title': 'Act I (House Greatly): Stone, Timber & Wall Charters',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Prove your mettle for House Greatly: break the quarry timber blockade, inspect sabotaged masonry, and outbid rivals for the wall-repair charter.',
            'objectives': [
                obj_poi('hg_quarry', 'House Greatly I: Search The Shored Quarry Collapse to resolve the timber blockade.', 'poi searched', 'poi_quarry_collapse_site'),
                obj_poi('hg_bridge', 'House Greatly II: Examine The Heights Bell-Step to uncover sabotaged mortar and foundations.', 'poi examined', 'poi_heights_bell_step', ['hg_quarry']),
                obj_talk('hg_charter', 'House Greatly III: Outbid rival contractors for the Ridgemere wall-repair charter with Chancellor Gerrit Mudhand.', 'rm_gerrit_mudhand', ['hg_bridge']),
            ],
            'rewards': [
                rew_standing('house_greatly', 10, 'Secured House Greatly\'s quarry lines and Ridgemere wall-repair charter.'),
                rew_item('sealing_wax', 'greatly_mason_seal', 'House Greatly Master-Builder Seal'),
            ],
        },
        {
            'id': 'houses_act1_grayrock',
            'title': 'Act I (House Grayrock): Vineyards, Farms & Mead Houses',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Prove your mettle for House Grayrock: stop Sunfields grain-rustlers, secure an exclusive imported-wine pact, and crush a bootleg mead ring.',
            'objectives': [
                obj_poi('hr_rustlers', 'House Grayrock I: Search The Burnt Windmill Ring in Sunfields to halt grain-rustlers.', 'poi searched', 'poi_sunfields_mill_ruin'),
                obj_talk('hr_wine', 'House Grayrock II: Secure an exclusive imported-wine trade pact with Caravan-Master Darek Ochre.', 'rm_caravan_darek_ochre', ['hr_rustlers']),
                obj_poi('hr_mead', 'House Grayrock III: Smell The Walled Apple Orchard outside Northgate to shut down a bootleg mead still.', 'poi smelled', 'poi_northgate_orchard', ['hr_wine']),
            ],
            'rewards': [
                rew_standing('house_grayrock', 10, 'Protected House Grayrock\'s farms, mead stills, and imported-wine pacts.'),
                rew_item('scent_locket', 'grayrock_vintage_locket', 'Grayrock Vintner\'s Silver Tasting Charm'),
            ],
        },
        {
            'id': 'houses_act1_timberland',
            'title': 'Act I (House Timberland): Wharf, Hulls & Shipwrights',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Prove your mettle for House Timberland: clear delta river-pirates, recover stolen shipwright blueprints, and break hull-smugglers.',
            'objectives': [
                obj_poi('ht_delta', 'House Timberland I: Examine The Half-Sunk Lantern Skiff in the delta to confront river-pirates.', 'poi examined', 'poi_fenshore_skiff'),
                obj_foe('ht_pirates', 'House Timberland I: Drive off the river-pirates raiding Timberland barges.', 'timberland_pirates', ['ht_delta']),
                obj_poi('ht_blueprint', 'House Timberland II: Search Wreck of the Alder Wren to recover stolen Timberland Shipwrights blueprints.', 'poi searched', 'poi_alder_wren_wreck', ['ht_pirates']),
                obj_poi('ht_smugglers', 'House Timberland III: Smell The Smugglers\' Sea-Cave to break the contraband ring using Timberland hulls.', 'poi smelled', 'poi_sea_cave_cove', ['ht_blueprint']),
            ],
            'rewards': [
                rew_standing('house_mossgrave', 10, 'Cleared delta piracy and recovered Timberland Shipwrights blueprints.'),
                rew_item('mouth_lantern', 'timberland_pier_lantern', 'Timberland Shipwright\'s Brass Sea-Lantern'),
            ],
        },
        {
            'id': 'houses_act2_streets_labor',
            'title': 'Act II: Turning the Streets and the Labor',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Bring the Sump Syndicate and the Wharf laborers into your House\'s pocket—by cunning, payoff, or strongarm—then dominate the Gala of Knives.',
            'objectives': [
                obj_talk('h2_1_syndicate', '2.1 The Shadow Partner: Cut a debt-buyout deal with Verrick Coalwhisker (Cunning) OR hire Commander Corra to raid Sump stores (Strongarm).', ['rm_sump_broker_verrick', 'rm_corra_slagmore']),
                obj_talk('h2_2_workers', '2.2 The Price of Sweat: Grant targeted wage hikes with Bram Ironback (Negotiation) OR lean on union leaders via Kestrel Cinderpaw (Blackmail).', ['rm_union_leader_bram', 'rm_sump_lieutenant_kestrel'], ['h2_1_syndicate']),
                obj_talk('h2_3_gala', '2.3 The Gala of Knives: Attend Lady Celestine Greatly\'s salon in Ridgemere to humiliate a rival House and claim an inner seat.', 'rm_celestine_greatly', ['h2_2_workers']),
            ],
            'rewards': [
                rew_standing('council_of_houses', 8, 'Brought streets, labor, and the Gala of Knives under Great House influence.'),
                rew_deed('Outmaneuvered rival nobles at the Gala of Knives after turning the streets and labor.'),
            ],
        },
        {
            'id': 'houses_act3_crown_pillars',
            'title': 'Act III: Turning the Crown\'s Pillars',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Subvert the Royal Paw, earn the Cathedral Prior\'s public blessing, and shatter the rival three-House coalition trying to block your monopoly.',
            'objectives': [
                obj_poi('h3_1_records', '3.1 The Bureaucrat\'s Ledger: Search The Concord Stone-Rubbing Table at The Records Office for leverage on the Royal Paw.', 'poi searched', 'poi_hq_old_stones'),
                obj_talk('h3_1_paw', '3.1 The Bureaucrat\'s Ledger: Bend Royal Paw Cedric Rook to rewrite tax codes in your House\'s favor.', 'rmx_cedric_rook', ['h3_1_records']),
                obj_talk('h3_2_church', '3.2 The Golden Tithe: Secure Abbot Lionel Ropestack\'s public blessing at Ridgemere Cathedral.', 'rm_lionel_ropestack', ['h3_1_paw']),
                obj_poi('h3_3_coalition', '3.3 The Rival\'s Last Stand: Examine The Bleached Caravan Ribs to intercept the rival three-House coalition convoy.', 'poi examined', 'poi_ochre_caravan_ribs', ['h3_2_church']),
                obj_foe('h3_3_shatter', '3.3 The Rival\'s Last Stand: Break the rival Houses\' coalition escort and shatter their alliance.', 'rival_coalition_guard', ['h3_3_coalition']),
            ],
            'rewards': [
                rew_standing('council_of_houses', 10, 'Turned the Royal Paw and Cathedral while shattering the rival House coalition.'),
            ],
        },
        {
            'id': 'houses_act4_kings_ear',
            'title': 'Act IV: The Crown and the Concord',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Neutralize Concord Envoy Valen and the Whitefang Wardens, then stand beside your House as the Throne signs the Royal Charter of Patronage.',
            'objectives': [
                obj_talk('h4_1_concord', '4.1 The Black-Cloak Audit: Offer Concord Envoy Valen Greymantle a below-market House supply contract to earn Concord tolerance.', 'rm_concord_envoy_valen'),
                obj_talk('h4_1_warden', '4.1 The Black-Cloak Audit: Settle regional balance concerns with Marshal Aldric Frosthem at Whitefang Outpost.', 'rm_warden_marshal', ['h4_1_concord']),
                obj_talk('h4_2_king', '4.2 The King\'s Ear: Stand before Prince Alden Harrowgate in the Palace Antechamber to seal the Royal Charter of Patronage!', 'rm_crown_heir_alden', ['h4_1_warden']),
            ],
            'rewards': [
                rew_title('First Factor & Adopted Heir'),
                rew_item('gold_tail_ring', 'royal_patronage_signet', 'Royal Charter of Patronage Gold Signet'),
                rew_deed('Turned every pillar of Ridgemere and won the Royal Charter of Patronage for your Great House.'),
                rew_remember('noble_house_patronage', 'crowned_patron', scope='realm'),
            ],
        },
        {
            'id': 'houses_side_espionage',
            'title': 'House Politics: Industrial Espionage',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Steal a rival House\'s closely guarded yeast strain or tempering-oil formula from a cliff cache without leaving scent.',
            'objectives': [
                obj_poi('ie_steal', 'Search The Hedgerow Signal-Cache quietly to lift the rival House\'s trade formula.', 'poi searched', 'poi_grayrock_watch_cache'),
                obj_talk('ie_deliver', 'Deliver the stolen formula discreetly to Julian Greatly.', 'rm_julian_greatly', ['ie_steal']),
            ],
            'rewards': [rew_standing('house_greatly', 5, 'Completed discreet industrial espionage.')],
        },
        {
            'id': 'houses_side_scion',
            'title': 'House Politics: The Wayward Scion',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Quietly cover up a scandal involving a reckless young noble caught gambling deep inside the Sump.',
            'objectives': [
                obj_poi('ws_find', 'Examine The Sump Cellar Pits to buy back the young noble\'s signed gambling notes.', 'poi examined', 'poi_sump_fighting_pits'),
                obj_talk('ws_report', 'Return the quieted debts to Lady Signe Timberland at Timberland Court.', 'rm_signe_mossgrave', ['ws_find']),
            ],
            'rewards': [rew_standing('house_mossgrave', 5, 'Quietly covered up a noble gambling scandal in the Sump.')],
        },
        {
            'id': 'houses_side_tax_escort',
            'title': 'House Politics: Tax Collector\'s Escort',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Verify safe passage for a House\'s tax-exempt cargo past the Split Milestone and clear Customs.',
            'objectives': [
                obj_poi('te_road', 'Examine The Split Milestone to confirm the tax-exempt cargo cleared the outer toll road.', 'poi examined', 'poi_split_milestone'),
                obj_talk('te_customs', 'Stamp the tax-exempt manifest with Jasper Bilgeford at The Customs House.', 'rm_jasper_bilgeford', ['te_road']),
            ],
            'rewards': [rew_standing('council_of_houses', 5, 'Cleared a tax-exempt Great House shipment through Ridgemere Customs.')],
        },
    ]

    triggers = [
        # 4 Selectable House Act I entry points!
        trigger_on('th_start_fell', 'conversation', {'target': 'rm_isolde_fell_'}, cond_sw('house_chosen', False), [
            act_turn_on('house_chosen'),
            eff_quest_start('houses_act1_fell'),
            eff_tell('Lady Isolde Fell looks down from Fellhall\'s hearth. "Swear yourself as Pupil to House Fell: break the brigands on our iron vein, expose watered steel, and win the Watch forging contract."'),
        ]),
        trigger_on('th_start_greatly', 'conversation', {'target': 'rm_ambrose_greatly'}, cond_sw('house_chosen', False), [
            act_turn_on('house_chosen'),
            eff_quest_start('houses_act1_greatly'),
            eff_tell('Lord Ambrose Greatly shuts a marble-bound ledger. "Prove yourself for House Greatly: clear our quarry blockade, inspect the Heights stonework, and win the wall-repair charter."'),
        ]),
        trigger_on('th_start_grayrock', 'conversation', {'target': 'rm_maren_grayrock_'}, cond_sw('house_chosen', False), [
            act_turn_on('house_chosen'),
            eff_quest_start('houses_act1_grayrock'),
            eff_tell('Lady Maren Grayrock sets down her silver quill. "Prove yourself for House Grayrock: halt Sunfields rustlers, seal our imported-wine contract, and crush the bootleg mead ring."'),
        ]),
        trigger_on('th_start_timberland', 'conversation', {'target': 'rm_halvard_mossgrave'}, cond_sw('house_chosen', False), [
            act_turn_on('house_chosen'),
            eff_quest_start('houses_act1_timberland'),
            eff_tell('Lord Halvard Timberland points toward the harbour mist. "Prove yourself for House Timberland: break delta piracy, recover our stolen shipwright blueprints, and purge hull smugglers."'),
        ]),
        # Act I combat spawns
        trigger_on('th_fell_brigands', 'poi examined', {'target': 'poi_kestrel_mine_shrine'}, cond_all(cond_sw('house_chosen', True), cond_sw('mine_brigands', False)), [
            act_turn_on('mine_brigands'),
            eff_foe('mine_siege_brigands', 'Iron-Vein Siege Brigands', 'w_ridgemere_8_2', 120, 120, 'tough', 2, 'Armed raiders choking House Fell\'s mountain iron supply.'),
            eff_tell('Brigands leap from the mine tailings to protect their stolen ore wagons—break their siege for House Fell!'),
        ]),
        trigger_on('th_timb_pirates', 'poi examined', {'target': 'poi_fenshore_skiff'}, cond_all(cond_sw('house_chosen', True), cond_sw('timb_pirates', False)), [
            act_turn_on('timb_pirates'),
            eff_foe('timberland_pirates', 'Delta Hull-Raiders', 'w_ridgemere_3_13', 120, 120, 'tough', 2, 'Marsh pirates boarding House Timberland\'s coastal cargo barges.'),
            eff_tell('River-pirates surge out of the reeds—break them to clear House Timberland\'s shipping lanes!'),
        ]),
        # Any of the 4 House Act I completions launches shared Act II!
        trigger_on('th_start_act2', 'quest completed', {'detail': {'in': ['houses_act1_fell', 'houses_act1_greatly', 'houses_act1_grayrock', 'houses_act1_timberland']}}, cond_sw('act2', False), [
            act_turn_on('act2'),
            eff_quest_start('houses_act2_streets_labor'),
            eff_tell('Your House\'s flagship trade is booming! Now climb into Ridgemere high politics: turn the Sump Syndicate and the Wharf workers to your House\'s side, then dominate the Gala of Knives!'),
        ]),
        trigger_on('th_start_act3', 'quest completed', {'detail': 'houses_act2_streets_labor'}, cond_sw('act3', False), [
            act_turn_on('act3'),
            eff_quest_start('houses_act3_crown_pillars'),
            eff_tell('Rivals whisper your name after the Gala of Knives! Next, subvert Royal Paw Cedric Rook and win the Cathedral Prior\'s blessing before the other three Houses unite against you.'),
        ]),
        trigger_on('th_rival_coalition', 'poi examined', {'target': 'poi_ochre_caravan_ribs'}, cond_all(cond_sw('act3', True), cond_sw('rival_coalition', False)), [
            act_turn_on('rival_coalition'),
            eff_foe('rival_coalition_guard', 'Rival Houses\' Coalition Escort', 'w_ridgemere_11_9', 120, 120, 'fierce', 3, 'Mercenary guards escorting the joint coalition convoy of the three rival Great Houses.'),
            eff_tell('The rival three-House coalition\'s armored convoy halts across the canyon road—shatter their escort and break their alliance!'),
        ]),
        trigger_on('th_start_act4', 'quest completed', {'detail': 'houses_act3_crown_pillars'}, cond_sw('act4', False), [
            act_turn_on('act4'),
            eff_quest_start('houses_act4_kings_ear'),
            eff_tell('Only the Concord Envoy and the Whitefang Wardens stand between your House and the throne\'s ear. Turn them with irresistible contracts, then claim the Royal Charter of Patronage at the Palace!'),
        ]),
        # Sidequests
        trigger_on('th_side_espionage', 'conversation', {'target': 'rm_julian_greatly'}, cond_sw('side_espionage', False), [
            act_turn_on('side_espionage'),
            eff_quest_start('houses_side_espionage'),
            eff_tell('Julian Greatly glances down the hall. "A rival House tucked their new tempering-and-yeast notes in the Hedgerow Signal-Cache. Lift them cleanly without leaving scent."'),
        ]),
        trigger_on('th_side_scion', 'conversation', {'target': 'rm_signe_mossgrave'}, cond_sw('side_scion', False), [
            act_turn_on('side_scion'),
            eff_quest_start('houses_side_scion'),
            eff_tell('Lady Signe Timberland sighs sharply. "A reckless young scion signed gambling notes at The Sump Cellar Pits. Buy back the paper before the broadsheets hear of it."'),
        ]),
        trigger_on('th_side_escort', 'conversation', {'target': 'rm_jasper_bilgeford'}, cond_sw('side_escort', False), [
            act_turn_on('side_escort'),
            eff_quest_start('houses_side_tax_escort'),
            eff_tell('Jasper Bilgeford checks a wax seal. "A tax-exempt House caravan is due past the Split Milestone. Verify it cleared the road safely and bring the tally to Customs."'),
        ]),
    ]

    def acts2_to_4(who: str) -> list[dict]:
        return [
            {'id': 'a2_1', 'kind': 'conversation', 'day': 2, 'actor': who, 'target': 'rm_sump_broker_verrick', 'cell': 'r2_the_knucklebones'},
            {'id': 'a2_2', 'kind': 'conversation', 'day': 2, 'actor': who, 'target': 'rm_union_leader_bram', 'cell': 'rm_the_harbourmaster_s_office'},
            {'id': 'a2_3', 'kind': 'conversation', 'day': 2, 'actor': who, 'target': 'rm_celestine_greatly', 'cell': 'rm_greatly_house'},
            {'id': 'a3_1', 'kind': 'poi searched', 'day': 3, 'actor': who, 'target': 'poi_hq_old_stones', 'cell': 'r2_the_records_office'},
            {'id': 'a3_2', 'kind': 'conversation', 'day': 3, 'actor': who, 'target': 'rmx_cedric_rook', 'cell': 'r2_the_administrative_wing'},
            {'id': 'a3_3', 'kind': 'conversation', 'day': 3, 'actor': who, 'target': 'rm_lionel_ropestack', 'cell': 'r2_the_cathedral_of_ridgemere'},
            {'id': 'a3_4', 'kind': 'poi examined', 'day': 3, 'actor': who, 'target': 'poi_ochre_caravan_ribs', 'cell': 'w_ridgemere_11_9'},
            {'id': 'a3_5', 'kind': 'foe defeated', 'day': 3, 'actor': who, 'target': 'rival_coalition_guard', 'cell': 'w_ridgemere_11_9'},
            {'id': 'a4_1', 'kind': 'conversation', 'day': 4, 'actor': who, 'target': 'rm_concord_envoy_valen', 'cell': 'r2_the_antechamber'},
            {'id': 'a4_2', 'kind': 'conversation', 'day': 4, 'actor': who, 'target': 'rm_warden_marshal', 'cell': 'warden_outpost_hall'},
            {'id': 'a4_3', 'kind': 'conversation', 'day': 4, 'actor': who, 'target': 'rm_crown_heir_alden', 'cell': 'r2_the_antechamber'},
        ]

    tests = [
        {
            'name': 'House Fell Track (Acts I-IV) + all 3 House Politics sidequests',
            'cohort': ['player-hf'],
            'expect': ['open'],
            'events': [
                {'id': 'f1', 'kind': 'conversation', 'day': 1, 'actor': 'player-hf', 'target': 'rm_isolde_fell_', 'cell': 'rm_fellhall'},
                {'id': 'f2', 'kind': 'poi examined', 'day': 1, 'actor': 'player-hf', 'target': 'poi_kestrel_mine_shrine', 'cell': 'w_ridgemere_8_2'},
                {'id': 'f3', 'kind': 'foe defeated', 'day': 1, 'actor': 'player-hf', 'target': 'mine_siege_brigands', 'cell': 'w_ridgemere_8_2'},
                {'id': 'f4', 'kind': 'poi smelled', 'day': 1, 'actor': 'player-hf', 'target': 'poi_greyteeth_forge_ruin', 'cell': 'w_ridgemere_13_4'},
                {'id': 'f5', 'kind': 'conversation', 'day': 1, 'actor': 'player-hf', 'target': 'rm_corra_slagmore', 'cell': 'r2_the_keep'},
            ]
            + acts2_to_4('player-hf')
            + [
                {'id': 's1', 'kind': 'conversation', 'day': 5, 'actor': 'player-hf', 'target': 'rm_julian_greatly', 'cell': 'rm_the_greatly_yard'},
                {'id': 's2', 'kind': 'poi searched', 'day': 5, 'actor': 'player-hf', 'target': 'poi_grayrock_watch_cache', 'cell': 'w_ridgemere_0_2'},
                {'id': 's3', 'kind': 'conversation', 'day': 5, 'actor': 'player-hf', 'target': 'rm_julian_greatly', 'cell': 'rm_the_greatly_yard'},
                {'id': 's4', 'kind': 'conversation', 'day': 5, 'actor': 'player-hf', 'target': 'rm_signe_mossgrave', 'cell': 'rm_mossgrave_court'},
                {'id': 's5', 'kind': 'poi examined', 'day': 5, 'actor': 'player-hf', 'target': 'poi_sump_fighting_pits', 'cell': 'w_ridgemere_0_1'},
                {'id': 's6', 'kind': 'conversation', 'day': 5, 'actor': 'player-hf', 'target': 'rm_signe_mossgrave', 'cell': 'rm_mossgrave_court'},
                {'id': 's7', 'kind': 'conversation', 'day': 5, 'actor': 'player-hf', 'target': 'rm_jasper_bilgeford', 'cell': 'r2_the_customs_house'},
                {'id': 's8', 'kind': 'poi examined', 'day': 5, 'actor': 'player-hf', 'target': 'poi_split_milestone', 'cell': 'w_ridgemere_2_2'},
                {'id': 's9', 'kind': 'conversation', 'day': 5, 'actor': 'player-hf', 'target': 'rm_jasper_bilgeford', 'cell': 'r2_the_customs_house'},
            ],
            'expectQuests': {
                'houses_act1_fell': {'player-hf': 'done'},
                'houses_act4_kings_ear': {'player-hf': 'done'},
                'houses_side_espionage': {'player-hf': 'done'},
                'houses_side_scion': {'player-hf': 'done'},
                'houses_side_tax_escort': {'player-hf': 'done'},
            },
        },
        {
            'name': 'House Greatly Track (Acts I-IV)',
            'cohort': ['player-hg'],
            'expect': ['open'],
            'events': [
                {'id': 'g1', 'kind': 'conversation', 'day': 1, 'actor': 'player-hg', 'target': 'rm_ambrose_greatly', 'cell': 'rm_greatly_house'},
                {'id': 'g2', 'kind': 'poi searched', 'day': 1, 'actor': 'player-hg', 'target': 'poi_quarry_collapse_site', 'cell': 'w_ridgemere_6_3'},
                {'id': 'g3', 'kind': 'poi examined', 'day': 1, 'actor': 'player-hg', 'target': 'poi_heights_bell_step', 'cell': 'w_ridgemere_1_1'},
                {'id': 'g4', 'kind': 'conversation', 'day': 1, 'actor': 'player-hg', 'target': 'rm_gerrit_mudhand', 'cell': 'r2_the_antechamber'},
            ]
            + acts2_to_4('player-hg'),
            'expectQuests': {'houses_act1_greatly': {'player-hg': 'done'}, 'houses_act4_kings_ear': {'player-hg': 'done'}},
        },
        {
            'name': 'House Grayrock Track (Acts I-IV)',
            'cohort': ['player-hr'],
            'expect': ['open'],
            'events': [
                {'id': 'r1', 'kind': 'conversation', 'day': 1, 'actor': 'player-hr', 'target': 'rm_maren_grayrock_', 'cell': 'rm_grayrock_hall'},
                {'id': 'r2', 'kind': 'poi searched', 'day': 1, 'actor': 'player-hr', 'target': 'poi_sunfields_mill_ruin', 'cell': 'w_ridgemere_8_14'},
                {'id': 'r3', 'kind': 'conversation', 'day': 1, 'actor': 'player-hr', 'target': 'rm_caravan_darek_ochre', 'cell': 'w_ridgemere_10_11'},
                {'id': 'r4', 'kind': 'poi smelled', 'day': 1, 'actor': 'player-hr', 'target': 'poi_northgate_orchard', 'cell': 'w_ridgemere_1_0'},
            ]
            + acts2_to_4('player-hr'),
            'expectQuests': {'houses_act1_grayrock': {'player-hr': 'done'}, 'houses_act4_kings_ear': {'player-hr': 'done'}},
        },
        {
            'name': 'House Timberland Track (Acts I-IV)',
            'cohort': ['player-ht'],
            'expect': ['open'],
            'events': [
                {'id': 't1', 'kind': 'conversation', 'day': 1, 'actor': 'player-ht', 'target': 'rm_halvard_mossgrave', 'cell': 'rm_mossgrave_court'},
                {'id': 't2', 'kind': 'poi examined', 'day': 1, 'actor': 'player-ht', 'target': 'poi_fenshore_skiff', 'cell': 'w_ridgemere_3_13'},
                {'id': 't3', 'kind': 'foe defeated', 'day': 1, 'actor': 'player-ht', 'target': 'timberland_pirates', 'cell': 'w_ridgemere_3_13'},
                {'id': 't4', 'kind': 'poi searched', 'day': 1, 'actor': 'player-ht', 'target': 'poi_alder_wren_wreck', 'cell': 'w_ridgemere_1_4'},
                {'id': 't5', 'kind': 'poi smelled', 'day': 1, 'actor': 'player-ht', 'target': 'poi_sea_cave_cove', 'cell': 'w_ridgemere_0_7'},
            ]
            + acts2_to_4('player-ht'),
            'expectQuests': {'houses_act1_timberland': {'player-ht': 'done'}, 'houses_act4_kings_ear': {'player-ht': 'done'}},
        },
    ]

    make_program(
        'camp-noble-houses',
        'The Four Noble Houses Campaign: The King\'s Ear',
        'cnh',
        'Speak with Lady Isolde Fell, Lord Ambrose Greatly, Lady Maren Grayrock, or Lord Halvard Timberland to begin your Great House campaign.',
        variables,
        quests,
        triggers,
        tests,
    )


if __name__ == '__main__':
    build_old_stones()
    build_noble_houses()
