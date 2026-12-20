#!/usr/bin/env python3
"""Generate & validate Campaigns 1 (Ridgemere Watch) and 2 (Ridgemere Administration)."""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from faction_campaign_builder import (  # noqa: E402
    act_turn_on,
    cond_all,
    cond_obj,
    cond_quest,
    cond_sw,
    eff_foe,
    eff_journal,
    eff_ping,
    eff_quest_start,
    eff_reward,
    eff_tell,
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


def build_ridgemere_watch() -> None:
    variables = [
        var_switch('act1', 'Started Watch Act I: The Bleeding Perimeter.'),
        var_switch('act2', 'Started Watch Act II: The Scent of Treason.'),
        var_switch('pass_ambush', 'Brigand vanguard ambushed the mountain pass.', scope='story'),
        var_switch('act3', 'Started Watch Act III: Cutting the Supply Lines.'),
        var_switch('act4', 'Started Watch Act IV: The Siege of Ridgemere.'),
        var_switch('siege_begun', 'Defecting Watch Commander marched on Ridgemere Gates.', scope='story'),
        var_switch('duel_won', 'Defeated Commander Vane Ironfang at the Northgate Bridge.'),
        var_switch('resolution_chosen', 'Chose execution vs. public trial for the Defecting Officer.'),
        var_switch('side_mire', 'Started Mire Ripper regional murder mystery.'),
        var_switch('side_sand', 'Started Sand-Strider Toll regional sidequest.'),
        var_switch('sand_foes', 'Corrupt Sand-Strider toll guards challenged.', scope='story'),
        var_switch('side_harvest', 'Started Harvest Rustlers regional sidequest.'),
    ]

    quests = [
        {
            'id': 'watch_act1_perimeter',
            'title': 'Act I: The Bleeding Perimeter',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Disciplined brigands are stealing Watch armor and signal horns. Investigate the raided cart, interrogate Sump fences, and uncover the Ghost of the Garrison.',
            'objectives': [
                obj_poi('q1_1_mud_iron', '1.1 Mud and Iron: Search The Overturned Lime Cart for disciplined tracks and missing Watch gear.', 'poi searched', 'poi_lime_cart'),
                obj_poi('q1_2_sump_pits', '1.2 The Sump Suspect: Search The Sump Cellar Pits to uncover the Syndicate fence ledger.', 'poi searched', 'poi_sump_fighting_pits', ['q1_1_mud_iron']),
                obj_talk('q1_2_fence', '1.2 The Sump Suspect: Confront Verrick Coalwhisker at The Knucklebones about the patrol leaks.', 'rm_sump_broker_verrick', ['q1_2_sump_pits']),
                obj_poi('q1_3_garrison', '1.3 The Ghost of the Garrison: Examine The Oiled Flagstone at Hollow Watchtower for the defector\'s mark.', 'poi examined', 'poi_watchtower_keystone', ['q1_2_fence']),
                obj_talk('q1_3_report', '1.3 The Ghost of the Garrison: Report the former Watch Captain\'s ambush to Sergeant Bramwell.', 'rm_platoon_sgt_bramwell', ['q1_3_garrison']),
            ],
            'rewards': [
                rew_standing('ridgemere_watch', 8, 'Uncovered the former Watch Captain leading the brigands.'),
                rew_item('horn', 'watch_signal_horn', 'Ridgemere Watch Field Horn'),
            ],
        },
        {
            'id': 'watch_act2_treason',
            'title': 'Act II: The Scent of Treason',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Petition the Concord Envoy, lay a canary trap for Watch lieutenants, survive the mountain pass ambush, and smell the true mole\'s scent at the Quartermaster\'s desk.',
            'objectives': [
                obj_talk('q2_1_envoy', '2.1 Red Tape and White Cloaks: Petition Concord Envoy Valen Greymantle in the Palace Antechamber for aid.', 'rm_concord_envoy_valen'),
                obj_talk('q2_2_qm', '2.2 The Mole Hunt: Feed the northern pass canary route to Quartermaster Brand Mudridge.', 'rm_brand_mudridge', ['q2_1_envoy']),
                obj_talk('q2_2_clerk', '2.2 The Mole Hunt: Feed the second fake route to Desk Clerk Bettany Ropegate.', 'rm_bettany_ropegate', ['q2_1_envoy']),
                obj_talk('q2_2_gate', '2.2 The Mole Hunt: Feed the third fake route to Sergeant Bettany Nailley.', 'rm_bettany_nailley', ['q2_1_envoy']),
                obj_poi('q2_3_pass', '2.3 Thunder in the Pass: Ride to The Frostwatch Signal Tower to intercept the leaked route.', 'poi discovered', 'poi_north_signal_beacon', ['q2_2_qm', 'q2_2_clerk', 'q2_2_gate']),
                obj_foe('q2_3_ambush', '2.3 Thunder in the Pass: Break the brigand vanguard ambush at the northern pass.', 'watch_pass_vanguard', ['q2_3_pass']),
                obj_poi('q2_3_twist', '2.3 The Scent-Log Twist: Use Smell on The Quartermaster\'s Scent-Logged Desk at Ridgemere Keep.', 'poi smelled', 'poi_watch_quartermaster_desk', ['q2_3_ambush']),
            ],
            'rewards': [
                rew_standing('ridgemere_watch', 10, 'Survived the pass ambush and discovered the mole is still alive.'),
                rew_deed('Unmasked the canary-trap twist inside Ridgemere Keep after witnessing a Warden break a brigand flank.'),
            ],
        },
        {
            'id': 'watch_act3_supply_lines',
            'title': 'Act III: Cutting the Supply Lines',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Forge an uneasy truce with the Sump Syndicate, cripple the brigand army\'s three strongholds across swamp, desert, and forest, and unmask the Keep\'s mole.',
            'objectives': [
                obj_talk('q3_1_truce', '3.1 Shadows in the Sump: Meet Syndicate Lieutenant Kestrel Cinderpaw at The Knucklebones for the coded ledger.', 'rm_sump_lieutenant_kestrel'),
                obj_poi('q3_2_swamp', '3.2 Stronghold I (Swamp Ruins): Search The Bog-Iron Smelting Mound to burn the brigands\' stolen armory.', 'poi searched', 'poi_ne_fen_hearth', ['q3_1_truce']),
                obj_poi('q3_2_desert', '3.2 Stronghold II (Desert Canyon): Search The Sand-Strider Toll Post to cut their water-smuggling cache.', 'poi searched', 'poi_canyon_tollbooth', ['q3_1_truce']),
                obj_poi('q3_2_forest', '3.2 Stronghold III (Forest Camp): Search The Bracken Poacher Camp to free captured Watch recruits.', 'poi searched', 'poi_rainwood_poacher_camp', ['q3_1_truce']),
                obj_poi('q3_3_unmask', '3.3 The Unmasking: Use Smell at The Bracken Poacher Camp to match the parchment\'s winter-mint balm.', 'poi smelled', 'poi_rainwood_poacher_camp', ['q3_2_swamp', 'q3_2_desert', 'q3_2_forest']),
            ],
            'rewards': [
                rew_standing('ridgemere_watch', 10, 'Crippled all three brigand strongholds and unmasked the Watch mole.'),
                rew_standing('sump_syndicate', 5, 'Honoured the temporary Sump-Watch truce against the brigands.'),
            ],
        },
        {
            'id': 'watch_act4_siege',
            'title': 'Act IV: The Siege of Ridgemere',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Arrest Watch Surgeon Hale Willowbark, rally the realm\'s allies, defeat the Defecting Commander at Ridgemere\'s Gates, and decide his fate.',
            'objectives': [
                obj_talk('q4_1_arrest', '4.1 The Arrest: Confront Surgeon Hale Willowbark inside Ridgemere Keep to arrest him or secure a false horn signal.', 'rm_watch_surgeon_hale'),
                obj_talk('q4_2_rally_wharf', '4.2 Rally the Realm: Call in Harbourmaster Dagny Rustcot\'s Wharf guards for the city defense.', 'rm_dagny_rustcot', ['q4_1_arrest']),
                obj_talk('q4_2_rally_trackers', '4.2 Rally the Realm: Call in Fenn Mossstride\'s Wildwood Trackers to flank the siege.', 'rm_tracker_warden_fenn', ['q4_1_arrest']),
                obj_poi('q4_3_gates', '4.3 The Battle at the Gates: Take position at The Northgate Bridge & Palisade to face the brigand army.', 'poi examined', 'poi_ridgemere_main_gates', ['q4_2_rally_wharf', 'q4_2_rally_trackers']),
                obj_foe('q4_3_duel', '4.3 The Battle at the Gates: Defeat Commander Vane Ironfang and his siege vanguard on the bridge.', 'defecting_watch_cmdr', ['q4_3_gates']),
                obj_talk('q4_3_verdict', '4.3 Resolution: Deliver Vane\'s fate to Envoy Valen (Execute on Field) OR Commander Corra Slagmore (Public Trial).', ['rm_concord_envoy_valen', 'rm_corra_slagmore'], ['q4_3_duel']),
            ],
            'rewards': [
                rew_standing('ridgemere_watch', 10, 'Broke the Siege of Ridgemere at the Northgate Bridge.'),
                rew_item('brigandine_coat', 'watch_captain_coat', 'Ridgemere Watch Commander Brigandine'),
                rew_deed('Broke the Defecting Commander\'s brigand army at the Siege of Ridgemere.'),
                rew_remember('watch_siege_ridgemere', 'won', scope='realm'),
            ],
        },
        {
            'id': 'watch_side_mire_ripper',
            'title': 'Outpost Case: The Mire Ripper',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Mutilated bodies in the Sallow Fens are blamed on a feral Maverick. Track the marsh scents to unmask the true killer.',
            'objectives': [
                obj_poi('mire_scent', 'Use Smell along The Drowned Peat Boardwalk to track the nightshade and sour mash scent.', 'poi smelled', 'poi_peat_boardwalk'),
                obj_talk('mire_confront', 'Confront tapster Morg Peatbarrel in Fenshore about his illicit poison-moonshine operation.', 'rm_fen_tavern_morg', ['mire_scent']),
                obj_talk('mire_report', 'Report the Mire Ripper\'s true identity to Bailiff Korin Fen.', 'rm_bailiff_korin_fen', ['mire_confront']),
            ],
            'rewards': [
                rew_standing('ridgemere_watch', 6, 'Solved the Mire Ripper murders in Fenshore.'),
                rew_deed('Exposed Morg Peatbarrel as the Mire Ripper of Fenshore, clearing an innocent Maverick.'),
            ],
        },
        {
            'id': 'watch_side_sand_strider',
            'title': 'Outpost Case: The Sand-Strider Toll',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'A desert crime boss has bribed the Ochre Canyon Watch squad to tax caravans. Break the toll ring and report the corrupt sergeant.',
            'objectives': [
                obj_poi('sand_inspect', 'Examine The Sand-Strider Toll Post in Ochre Canyon for double-column bribe ledgers.', 'poi examined', 'poi_canyon_tollbooth'),
                obj_foe('sand_clear', 'Drive off the Sand-Strider enforcers guarding the crooked tollgate.', 'sand_strider_boss', ['sand_inspect']),
                obj_talk('sand_report', 'Hand the bribe roster to Caravan-Master Darek Ochre to clean out the corrupt post.', 'rm_caravan_darek_ochre', ['sand_clear']),
            ],
            'rewards': [
                rew_standing('ridgemere_watch', 6, 'Broke the Sand-Strider bribe ring in Ochre Canyon.'),
                rew_standing('wharf_caravan_guild', 5, 'Restored honest passage along the Ochre Canyon road.'),
            ],
        },
        {
            'id': 'watch_side_harvest_rustlers',
            'title': 'Outpost Case: The Harvest Rustlers',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Grain and livestock thefts in Sunfields lead to desperate farmers secretly feeding brigands for protection from heavy taxes.',
            'objectives': [
                obj_poi('harv_mill', 'Search The Burnt Windmill Ring in Sunfields to uncover the hidden grain-transfer cache.', 'poi searched', 'poi_sunfields_mill_ruin'),
                obj_talk('harv_settle', 'Report the starving farmers\' predicament to Road-Factor Maren Sunfield to broker relief.', 'rm_factor_maren_sunfield', ['harv_mill']),
            ],
            'rewards': [
                rew_standing('ridgemere_watch', 5, 'Ended the Sunfields harvest rustling without needless bloodshed.'),
                rew_deed('Resolved the Sunfields Harvest Rustlers crisis by uncovering tax desperation.'),
            ],
        },
    ]

    triggers = [
        trigger_on('tw_start_act1', 'conversation', {'target': 'rm_corra_slagmore'}, cond_sw('act1', False), [
            act_turn_on('act1'),
            eff_quest_start('watch_act1_perimeter'),
            eff_ping('w_ridgemere_3_2', 120, 120, 'Raided Supply Cart'),
            eff_tell('Commander Corra Slagmore slams a dented Watch helm on the table. "Another wagon hit north of the walls—luxury cargo untouched, only Watch armor and horns taken. Inspect the overturned cart!"'),
        ]),
        trigger_on('tw_start_act2', 'quest completed', {'detail': 'watch_act1_perimeter'}, cond_sw('act2', False), [
            act_turn_on('act2'),
            eff_quest_start('watch_act2_treason'),
            eff_journal('Act II begun: Someone inside Ridgemere Keep is feeding secret sergeant routes to the Defecting Captain.'),
            eff_tell('Corra Slagmore lowers her voice. "Only sergeants knew that relief road. First petition Envoy Valen at the Palace, then we set a canary trap for three officers."'),
        ]),
        trigger_on('tw_pass_ambush', 'poi discovered', {'target': 'poi_north_signal_beacon'}, cond_all(cond_sw('act2', True), cond_sw('pass_ambush', False)), [
            act_turn_on('pass_ambush'),
            eff_foe('watch_pass_vanguard', 'Brigand Pass Vanguard', 'w_ridgemere_8_0', 120, 122, 'tough', 3, 'Disciplined brigand wolves wearing stolen Ridgemere Watch steel and holding the frozen pass.'),
            eff_tell('Horns echo off the snow cliffs—the Quartermaster\'s canary route was leaked! As the ambush closes in, a lone black-and-silver Warden flashes down the ridge, shatters their flank in seconds, and vanishes: "The Order does not fight mortal wars. Do not ask again."'),
        ]),
        trigger_on('tw_start_act3', 'quest completed', {'detail': 'watch_act2_treason'}, cond_sw('act3', False), [
            act_turn_on('act3'),
            eff_quest_start('watch_act3_supply_lines'),
            eff_journal('The Quartermaster was killed with a spare key; the desk smells of rare winter-mint balm. Meet Kestrel Cinderpaw in the Sump.'),
            eff_tell('The Quartermaster\'s lock was opened with a spare key, and a faint whiff of winter-mint apothecary balm lingers on his blotter. The mole is still active—time for an uneasy truce with the Sump Syndicate.'),
        ]),
        trigger_on('tw_start_act4', 'quest completed', {'detail': 'watch_act3_supply_lines'}, cond_sw('act4', False), [
            act_turn_on('act4'),
            eff_quest_start('watch_act4_siege'),
            eff_journal('The parchment\'s winter-mint scent matches Watch Chief Surgeon Hale Willowbark—the Defecting Officer\'s old comrade! Confront him in Ridgemere Keep.'),
            eff_tell('The rare winter-mint and silver-moss balm belongs to only one wolf in the Keep: Chief Surgeon Hale Willowbark. Confront him before the Defecting Officer\'s army reaches the gates!'),
        ]),
        trigger_on('tw_siege_spawn', 'poi examined', {'target': 'poi_ridgemere_main_gates'}, cond_all(cond_sw('act4', True), cond_sw('siege_begun', False)), [
            act_turn_on('siege_begun'),
            eff_foe('defecting_watch_cmdr', 'Commander Vane Ironfang', 'w_ridgemere_1_0', 120, 122, 'champion', 4, 'The Defecting Watch Captain in scarred officer plate, commanding stolen siege crossbows at the Northgate Bridge.'),
            eff_tell('WAR HORNS SHAKE RIDGEMERE! Commander Vane Ironfang and his brigand army are storming the Northgate Bridge—all wolves may rally to defend the gates!', to='world'),
        ]),
        trigger_on('tw_duel_won', 'foe defeated', {'target': 'defecting_watch_cmdr'}, cond_all(cond_sw('act4', True), cond_sw('duel_won', False)), [
            act_turn_on('duel_won'),
            eff_journal('Commander Vane Ironfang has fallen! Choose his fate: Envoy Valen (Execute on Field) OR Commander Corra Slagmore (Public Trial).'),
        ]),
        trigger_on('tw_res_execute', 'conversation', {'target': 'rm_concord_envoy_valen'}, cond_all(cond_sw('duel_won', True), cond_sw('resolution_chosen', False)), [
            act_turn_on('resolution_chosen'),
            eff_reward(rew_title('Iron Hand of the Watch')),
            eff_reward(rew_standing('council_of_houses', 8, 'Executed the traitor on the field, winning hardline Concord approval.')),
            eff_reward(rew_greet('rm_concord_envoy_valen', 'Decisive steel on the Northgate Bridge. The Concord notes wolves who finish rebellions cleanly.')),
            eff_tell('You deliver Vane Ironfang\'s sword to Envoy Valen after executing the defector on the bridge. The Concord nods coldly, and hardline Watch veterans salute your iron resolve.'),
        ]),
        trigger_on('tw_res_trial', 'conversation', {'target': 'rm_corra_slagmore'}, cond_all(cond_sw('duel_won', True), cond_sw('resolution_chosen', False)), [
            act_turn_on('resolution_chosen'),
            eff_reward(rew_title('Defender of Ridgemere\'s Gates')),
            eff_reward(rew_standing('ridgemere_watch', 10, 'Brought the defector to public trial, exposing Concord neglect.')),
            eff_reward(rew_greet('rm_corra_slagmore', 'You saved our gates and gave the city the truth in open court. Ridgemere stands taller for it.')),
            eff_tell('You march Vane Ironfang in irons before Commander Slagmore for public trial. His testimony exposes the Concord\'s pension cuts, igniting fierce civic pride across Ridgemere.'),
        ]),
        # Regional sidequest triggers
        trigger_on('tw_side_mire', 'conversation', {'target': 'rm_bailiff_korin_fen'}, cond_sw('side_mire', False), [
            act_turn_on('side_mire'),
            eff_quest_start('watch_side_mire_ripper'),
            eff_tell('Bailiff Korin Fen wipes marsh rain from his muzzle. "Three bodies in the reeds, and folks scream Maverick. Put your nose to the Drowned Peat Boardwalk—something smells off."'),
        ]),
        trigger_on('tw_side_sand', 'conversation', {'target': 'rm_caravan_darek_ochre'}, cond_sw('side_sand', False), [
            act_turn_on('side_sand'),
            eff_quest_start('watch_side_sand_strider'),
            eff_tell('Darek Ochre spits red dust. "The Sand-Strider boss has the whole canyon Watch squad on his payroll. Inspect that toll post and break his grip!"'),
        ]),
        trigger_on('tw_side_sand_foe', 'poi examined', {'target': 'poi_canyon_tollbooth'}, cond_all(cond_sw('side_sand', True), cond_sw('sand_foes', False)), [
            act_turn_on('sand_foes'),
            eff_foe('sand_strider_boss', 'Sand-Strider Toll Enforcers', 'w_ridgemere_10_11', 122, 120, 'tough', 2, 'Bribed desert thugs guarding the crooked Ochre Canyon tollgate.'),
            eff_tell('Armed toll-thugs step out from behind the canyon awning with bared teeth—the Sand-Strider crew is defending its bribe ledger!'),
        ]),
        trigger_on('tw_side_harvest', 'conversation', {'target': 'rm_factor_maren_sunfield'}, cond_sw('side_harvest', False), [
            act_turn_on('side_harvest'),
            eff_quest_start('watch_side_harvest_rustlers'),
            eff_tell('Maren Sunfield glances over the golden slope. "Grain sacks keep vanishing toward the Burnt Windmill Ring, yet no farmer raises alarm. Go search the mill."'),
        ]),
    ]

    tests = [
        {
            'name': 'Full Watch Acts I-IV (Public Trial ending) + all 3 regional outpost sidequests',
            'cohort': ['player-watch1'],
            'expect': ['open'],
            'events': [
                {'id': 'e1', 'kind': 'conversation', 'day': 1, 'actor': 'player-watch1', 'target': 'rm_corra_slagmore', 'cell': 'r2_the_keep'},
                {'id': 'e2', 'kind': 'poi searched', 'day': 1, 'actor': 'player-watch1', 'target': 'poi_lime_cart', 'cell': 'w_ridgemere_3_2'},
                {'id': 'e3', 'kind': 'poi searched', 'day': 1, 'actor': 'player-watch1', 'target': 'poi_sump_fighting_pits', 'cell': 'w_ridgemere_0_1'},
                {'id': 'e4', 'kind': 'conversation', 'day': 1, 'actor': 'player-watch1', 'target': 'rm_sump_broker_verrick', 'cell': 'r2_the_knucklebones'},
                {'id': 'e5', 'kind': 'poi examined', 'day': 1, 'actor': 'player-watch1', 'target': 'poi_watchtower_keystone', 'cell': 'w_ridgemere_2_6'},
                {'id': 'e6', 'kind': 'conversation', 'day': 1, 'actor': 'player-watch1', 'target': 'rm_platoon_sgt_bramwell', 'cell': 'w_ridgemere_2_6'},
                # Act II
                {'id': 'e7', 'kind': 'conversation', 'day': 2, 'actor': 'player-watch1', 'target': 'rm_concord_envoy_valen', 'cell': 'r2_the_antechamber'},
                {'id': 'e8', 'kind': 'conversation', 'day': 2, 'actor': 'player-watch1', 'target': 'rm_brand_mudridge', 'cell': 'r2_the_keep'},
                {'id': 'e9', 'kind': 'conversation', 'day': 2, 'actor': 'player-watch1', 'target': 'rm_bettany_ropegate', 'cell': 'r2_the_keep'},
                {'id': 'e10', 'kind': 'conversation', 'day': 2, 'actor': 'player-watch1', 'target': 'rm_bettany_nailley', 'cell': 'r2_the_keep'},
                {'id': 'e11', 'kind': 'poi discovered', 'day': 2, 'actor': 'player-watch1', 'target': 'poi_north_signal_beacon', 'cell': 'w_ridgemere_8_0'},
                {'id': 'e12', 'kind': 'foe defeated', 'day': 2, 'actor': 'player-watch1', 'target': 'watch_pass_vanguard', 'cell': 'w_ridgemere_8_0'},
                {'id': 'e13', 'kind': 'poi smelled', 'day': 2, 'actor': 'player-watch1', 'target': 'poi_watch_quartermaster_desk', 'cell': 'r2_the_keep'},
                # Act III
                {'id': 'e14', 'kind': 'conversation', 'day': 3, 'actor': 'player-watch1', 'target': 'rm_sump_lieutenant_kestrel', 'cell': 'r2_the_knucklebones'},
                {'id': 'e15', 'kind': 'poi searched', 'day': 3, 'actor': 'player-watch1', 'target': 'poi_ne_fen_hearth', 'cell': 'w_ridgemere_5_12'},
                {'id': 'e16', 'kind': 'poi searched', 'day': 3, 'actor': 'player-watch1', 'target': 'poi_canyon_tollbooth', 'cell': 'w_ridgemere_10_11'},
                {'id': 'e17', 'kind': 'poi searched', 'day': 3, 'actor': 'player-watch1', 'target': 'poi_rainwood_poacher_camp', 'cell': 'w_ridgemere_3_8'},
                {'id': 'e18', 'kind': 'poi smelled', 'day': 3, 'actor': 'player-watch1', 'target': 'poi_rainwood_poacher_camp', 'cell': 'w_ridgemere_3_8'},
                # Act IV (Trial branch)
                {'id': 'e19', 'kind': 'conversation', 'day': 4, 'actor': 'player-watch1', 'target': 'rm_watch_surgeon_hale', 'cell': 'r2_the_keep'},
                {'id': 'e20', 'kind': 'conversation', 'day': 4, 'actor': 'player-watch1', 'target': 'rm_dagny_rustcot', 'cell': 'rm_the_harbourmaster_s_office'},
                {'id': 'e21', 'kind': 'conversation', 'day': 4, 'actor': 'player-watch1', 'target': 'rm_tracker_warden_fenn', 'cell': 'wildwood_trackers_lodge'},
                {'id': 'e22', 'kind': 'poi examined', 'day': 4, 'actor': 'player-watch1', 'target': 'poi_ridgemere_main_gates', 'cell': 'w_ridgemere_1_0'},
                {'id': 'e23', 'kind': 'foe defeated', 'day': 4, 'actor': 'player-watch1', 'target': 'defecting_watch_cmdr', 'cell': 'w_ridgemere_1_0'},
                {'id': 'e24', 'kind': 'conversation', 'day': 4, 'actor': 'player-watch1', 'target': 'rm_corra_slagmore', 'cell': 'r2_the_keep'},
                # 3 Sidequests
                {'id': 'e25', 'kind': 'conversation', 'day': 5, 'actor': 'player-watch1', 'target': 'rm_bailiff_korin_fen', 'cell': 'w_ridgemere_3_13'},
                {'id': 'e26', 'kind': 'poi smelled', 'day': 5, 'actor': 'player-watch1', 'target': 'poi_peat_boardwalk', 'cell': 'w_ridgemere_3_11'},
                {'id': 'e27', 'kind': 'conversation', 'day': 5, 'actor': 'player-watch1', 'target': 'rm_fen_tavern_morg', 'cell': 'w_ridgemere_3_13'},
                {'id': 'e28', 'kind': 'conversation', 'day': 5, 'actor': 'player-watch1', 'target': 'rm_bailiff_korin_fen', 'cell': 'w_ridgemere_3_13'},
                {'id': 'e29', 'kind': 'conversation', 'day': 5, 'actor': 'player-watch1', 'target': 'rm_caravan_darek_ochre', 'cell': 'w_ridgemere_10_11'},
                {'id': 'e30', 'kind': 'poi examined', 'day': 5, 'actor': 'player-watch1', 'target': 'poi_canyon_tollbooth', 'cell': 'w_ridgemere_10_11'},
                {'id': 'e31', 'kind': 'foe defeated', 'day': 5, 'actor': 'player-watch1', 'target': 'sand_strider_boss', 'cell': 'w_ridgemere_10_11'},
                {'id': 'e32', 'kind': 'conversation', 'day': 5, 'actor': 'player-watch1', 'target': 'rm_caravan_darek_ochre', 'cell': 'w_ridgemere_10_11'},
                {'id': 'e33', 'kind': 'conversation', 'day': 5, 'actor': 'player-watch1', 'target': 'rm_factor_maren_sunfield', 'cell': 'w_ridgemere_7_12'},
                {'id': 'e34', 'kind': 'poi searched', 'day': 5, 'actor': 'player-watch1', 'target': 'poi_sunfields_mill_ruin', 'cell': 'w_ridgemere_8_14'},
                {'id': 'e35', 'kind': 'conversation', 'day': 5, 'actor': 'player-watch1', 'target': 'rm_factor_maren_sunfield', 'cell': 'w_ridgemere_7_12'},
            ],
            'expectQuests': {
                'watch_act1_perimeter': {'player-watch1': 'done'},
                'watch_act2_treason': {'player-watch1': 'done'},
                'watch_act3_supply_lines': {'player-watch1': 'done'},
                'watch_act4_siege': {'player-watch1': 'done'},
                'watch_side_mire_ripper': {'player-watch1': 'done'},
                'watch_side_sand_strider': {'player-watch1': 'done'},
                'watch_side_harvest_rustlers': {'player-watch1': 'done'},
            },
        },
        {
            'name': 'Watch Act IV alternate ending: Execute on the Field (Concord Envoy)',
            'cohort': ['player-watch2'],
            'expect': ['open'],
            'events': [
                {'id': 'e1', 'kind': 'conversation', 'day': 1, 'actor': 'player-watch2', 'target': 'rm_corra_slagmore', 'cell': 'r2_the_keep'},
                {'id': 'e2', 'kind': 'poi searched', 'day': 1, 'actor': 'player-watch2', 'target': 'poi_lime_cart', 'cell': 'w_ridgemere_3_2'},
                {'id': 'e3', 'kind': 'poi searched', 'day': 1, 'actor': 'player-watch2', 'target': 'poi_sump_fighting_pits', 'cell': 'w_ridgemere_0_1'},
                {'id': 'e4', 'kind': 'conversation', 'day': 1, 'actor': 'player-watch2', 'target': 'rm_sump_broker_verrick', 'cell': 'r2_the_knucklebones'},
                {'id': 'e5', 'kind': 'poi examined', 'day': 1, 'actor': 'player-watch2', 'target': 'poi_watchtower_keystone', 'cell': 'w_ridgemere_2_6'},
                {'id': 'e6', 'kind': 'conversation', 'day': 1, 'actor': 'player-watch2', 'target': 'rm_platoon_sgt_bramwell', 'cell': 'w_ridgemere_2_6'},
                {'id': 'e7', 'kind': 'conversation', 'day': 2, 'actor': 'player-watch2', 'target': 'rm_concord_envoy_valen', 'cell': 'r2_the_antechamber'},
                {'id': 'e8', 'kind': 'conversation', 'day': 2, 'actor': 'player-watch2', 'target': 'rm_brand_mudridge', 'cell': 'r2_the_keep'},
                {'id': 'e9', 'kind': 'conversation', 'day': 2, 'actor': 'player-watch2', 'target': 'rm_bettany_ropegate', 'cell': 'r2_the_keep'},
                {'id': 'e10', 'kind': 'conversation', 'day': 2, 'actor': 'player-watch2', 'target': 'rm_bettany_nailley', 'cell': 'r2_the_keep'},
                {'id': 'e11', 'kind': 'poi discovered', 'day': 2, 'actor': 'player-watch2', 'target': 'poi_north_signal_beacon', 'cell': 'w_ridgemere_8_0'},
                {'id': 'e12', 'kind': 'foe defeated', 'day': 2, 'actor': 'player-watch2', 'target': 'watch_pass_vanguard', 'cell': 'w_ridgemere_8_0'},
                {'id': 'e13', 'kind': 'poi smelled', 'day': 2, 'actor': 'player-watch2', 'target': 'poi_watch_quartermaster_desk', 'cell': 'r2_the_keep'},
                {'id': 'e14', 'kind': 'conversation', 'day': 3, 'actor': 'player-watch2', 'target': 'rm_sump_lieutenant_kestrel', 'cell': 'r2_the_knucklebones'},
                {'id': 'e15', 'kind': 'poi searched', 'day': 3, 'actor': 'player-watch2', 'target': 'poi_ne_fen_hearth', 'cell': 'w_ridgemere_5_12'},
                {'id': 'e16', 'kind': 'poi searched', 'day': 3, 'actor': 'player-watch2', 'target': 'poi_canyon_tollbooth', 'cell': 'w_ridgemere_10_11'},
                {'id': 'e17', 'kind': 'poi searched', 'day': 3, 'actor': 'player-watch2', 'target': 'poi_rainwood_poacher_camp', 'cell': 'w_ridgemere_3_8'},
                {'id': 'e18', 'kind': 'poi smelled', 'day': 3, 'actor': 'player-watch2', 'target': 'poi_rainwood_poacher_camp', 'cell': 'w_ridgemere_3_8'},
                {'id': 'e19', 'kind': 'conversation', 'day': 4, 'actor': 'player-watch2', 'target': 'rm_watch_surgeon_hale', 'cell': 'r2_the_keep'},
                {'id': 'e20', 'kind': 'conversation', 'day': 4, 'actor': 'player-watch2', 'target': 'rm_dagny_rustcot', 'cell': 'rm_the_harbourmaster_s_office'},
                {'id': 'e21', 'kind': 'conversation', 'day': 4, 'actor': 'player-watch2', 'target': 'rm_tracker_warden_fenn', 'cell': 'wildwood_trackers_lodge'},
                {'id': 'e22', 'kind': 'poi examined', 'day': 4, 'actor': 'player-watch2', 'target': 'poi_ridgemere_main_gates', 'cell': 'w_ridgemere_1_0'},
                {'id': 'e23', 'kind': 'foe defeated', 'day': 4, 'actor': 'player-watch2', 'target': 'defecting_watch_cmdr', 'cell': 'w_ridgemere_1_0'},
                {'id': 'e24', 'kind': 'conversation', 'day': 4, 'actor': 'player-watch2', 'target': 'rm_concord_envoy_valen', 'cell': 'r2_the_antechamber'},
            ],
            'expectQuests': {'watch_act4_siege': {'player-watch2': 'done'}},
        },
    ]

    make_program(
        'camp-ridgemere-watch',
        'Ridgemere Watch Campaign: The Siege of Ridgemere',
        'cw',
        'Speak with Commander Corra Slagmore at Ridgemere Keep to begin the Ridgemere Watch campaign.',
        variables,
        quests,
        triggers,
        tests,
    )


def build_ridgemere_admin() -> None:
    variables = [
        var_switch('act1', 'Started Administration Act I: Paperwork and Rot.'),
        var_switch('priest_caught', 'Confronted the confession-selling priest Aldric Fogwell.'),
        var_switch('priest_handled', 'Decided fate of the confession-selling priest.'),
        var_switch('act2', 'Started Administration Act II: The Iron Hand.'),
        var_switch('act3', 'Started Administration Act III: The Concord\'s Scale.'),
        var_switch('act4', 'Started Administration Act IV: The Crown of Ridgemere.'),
        var_switch('skirmish_spawned', 'Succession riot enforcers spawned at the Palace approach.', scope='story'),
        var_switch('crown_decided', 'Decided who wears the Crown of Ridgemere.'),
        var_switch('side_census', 'Started The Phantom Census sidequest.'),
        var_switch('side_toll', 'Started The Unpaid Toll sidequest.'),
        var_switch('side_well', 'Started The Poisoned Well sidequest.'),
    ]

    quests = [
        {
            'id': 'admin_act1_rot',
            'title': 'Act I: Paperwork and Rot',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Audit suspiciously cheap property deeds, expose a Cathedral priest selling confessions to Sump blackmailers, and find a burned Royal Midwife letter.',
            'objectives': [
                obj_poi('a1_1_deeds', '1.1 The Quiet Deed: Examine The Heights Bell-Step and cross-check notarized transfers.', 'poi examined', 'poi_heights_bell_step'),
                obj_talk('a1_1_records', '1.1 The Quiet Deed: Audit the clerk stamps with Soren Kelpcot at The Records Office.', 'rm_soren_kelpcot', ['a1_1_deeds']),
                obj_talk('a1_2_priest', '1.2 Whispers in the Nave: Confront priest Aldric Fogwell inside Ridgemere Cathedral about the confession leaks.', 'rm_aldric_fogwell', ['a1_1_records']),
                obj_talk('a1_2_choice', '1.2 Choice: Hand him to Abbot Lionel (Church favor), Commander Corra (public arrest), or Treasurer Karin (flip informant).', ['rm_lionel_ropestack', 'rm_corra_slagmore', 'rm_karin_stanmore'], ['a1_2_priest']),
                obj_poi('a1_3_midwife', '1.3 The Bastard\'s Shadow: Search The Knucklebones Chalk-Ledger for the half-burned Royal Midwife confession.', 'poi searched', 'poi_hq_sump_syndicate', ['a1_2_choice']),
            ],
            'rewards': [
                rew_standing('council_of_houses', 8, 'Exposed the Cathedral-Syndicate property blackmail ring.'),
                rew_item('sealing_wax', 'admin_auditor_seal', 'Ridgemere Administration Field Seal'),
            ],
        },
        {
            'id': 'admin_act2_iron_hand',
            'title': 'Act II: The Iron Hand',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Investigate disproportionate Warden force at a tax riot, trace a Syndicate shell company to the Second-in-Line, and intercept brutal authorization writs.',
            'objectives': [
                obj_poi('a2_1_riot', '2.1 Scorched Jurisdiction: Smell the burned granary at The Burnt Windmill Ring for Warden fire-scent.', 'poi smelled', 'poi_sunfields_mill_ruin'),
                obj_talk('a2_2_coin', '2.2 Following the Coin: Confront Lord Cassian Harrowgate (Second-in-Line) in the Administrative Wing about the shell company.', 'rm_second_heir_cassian', ['a2_1_riot']),
                obj_poi('a2_2_ledger', '2.2 Following the Coin: Search The Wharf & Caravan Dispatch Ledger to trace the diverted military supply lines.', 'poi searched', 'poi_hq_wharf_guild', ['a2_2_coin']),
                obj_poi('a2_3_mandate', '2.3 The Brutal Mandate: Search The Frostwatch Signal Tower near Whitefang to intercept signed Warden overreach writs.', 'poi searched', 'poi_north_signal_beacon', ['a2_2_ledger']),
            ],
            'rewards': [
                rew_standing('council_of_houses', 10, 'Uncovered both heirs\' secret Warden enforcement pacts.'),
                rew_deed('Intercepted the Brutal Mandate writs implicating both royal claimants in Warden overreach.'),
            ],
        },
        {
            'id': 'admin_act3_concord_scale',
            'title': 'Act III: The Concord\'s Scale',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'As the King falls ill and a Concord Arbiter threatens Regency, gather the three decisive dossiers and sway the Administrative Council.',
            'objectives': [
                obj_talk('a3_1_chair', '3.1 The Empty Chair: Meet Concord Arbiter Valen Greymantle in the Palace Antechamber over the succession crisis.', 'rm_concord_envoy_valen'),
                obj_talk('a3_2_nurse', '3.2 Dossier I: Track down retired royal nurse Edda Fenreed in Fenshore regarding Prince Alden\'s birthright.', 'rm_royal_nurse_edda', ['a3_1_chair']),
                obj_poi('a3_2_safehouse', '3.2 Dossier II: Search The Smugglers\' Sea-Cave for Lord Cassian\'s Syndicate criminal contracts.', 'poi searched', 'poi_sea_cave_cove', ['a3_1_chair']),
                obj_talk('a3_2_warden', '3.2 Dossier III: Press Warden liaison Gorm Plankgate for the countersigned overreach writs.', 'rm_gorm_plankgate', ['a3_1_chair']),
                obj_talk('a3_3_judiciary', '3.3 The Council\'s Price: Sway Chancellor Gerrit Mudhand (Judiciary) in the Antechamber.', 'rm_gerrit_mudhand', ['a3_2_nurse', 'a3_2_safehouse', 'a3_2_warden']),
                obj_talk('a3_3_guilds', '3.3 The Council\'s Price: Sway Commons Civic Speaker Ivo Wainwright (Civic Guilds).', 'rmx_ivo_wainwright', ['a3_2_nurse', 'a3_2_safehouse', 'a3_2_warden']),
            ],
            'rewards': [
                rew_standing('council_of_houses', 10, 'Assembled the complete Royal Succession legal brief.'),
            ],
        },
        {
            'id': 'admin_act4_crown',
            'title': 'Act IV: The Crown of Ridgemere',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Present your brief at the Hearing of Claims to choose Ridgemere\'s next ruler, then crush the losing faction\'s coronation skirmish.',
            'objectives': [
                obj_talk('a4_1_hearing', '4.1 Hearing of Claims: Deliver your decisive brief to Prince Alden (Facade), Lord Cassian (Gilded Crook), Chancellor Gerrit (Clean Slate), OR Envoy Valen (Concord Regency).', ['rm_crown_heir_alden', 'rm_second_heir_cassian', 'rm_gerrit_mudhand', 'rm_concord_envoy_valen']),
                obj_foe('a4_2_edict', '4.2 Enforcing the Edict: Defeat the losing faction\'s coronation enforcers at the Northgate Bridge.', 'succession_enforcers', ['a4_1_hearing']),
            ],
            'rewards': [
                rew_standing('council_of_houses', 10, 'Secured the coronation and determined Ridgemere\'s royal succession.'),
                rew_item('gold_tail_ring', 'admin_kingmaker_signet', 'Signet of the Ridgemere Administration'),
                rew_deed('Presided over the Hearing of Claims and decided the Crown of Ridgemere.'),
                rew_remember('ridgemere_succession', 'settled', scope='realm'),
            ],
        },
        {
            'id': 'admin_side_phantom_census',
            'title': 'Field Audit: The Phantom Census',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'A Sunfields village reports double its real population—skimming grain subsidies or sheltering someone from the Concord census.',
            'objectives': [
                obj_poi('cen_well', 'Search The Beekeeper\'s Hidden Well-Niche in Sunfields for the second tally book.', 'poi searched', 'poi_sunfields_orchard_well'),
                obj_talk('cen_report', 'Settle the census discrepancy with Road-Factor Maren Sunfield.', 'rm_factor_maren_sunfield', ['cen_well']),
            ],
            'rewards': [rew_standing('council_of_houses', 5, 'Resolved the Sunfields Phantom Census audit.')],
        },
        {
            'id': 'admin_side_unpaid_toll',
            'title': 'Field Audit: The Unpaid Toll',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'A minor noble seized a road crossing charging illegal tariffs. Inspect the marker and enforce an Administrative writ.',
            'objectives': [
                obj_poi('toll_stone', 'Examine The Split Milestone to document the unlawful tariff notices.', 'poi examined', 'poi_split_milestone'),
                obj_talk('toll_writ', 'File the repeal writ with Commons Civic Factor Oda Marrowby.', 'rmx_oda_marrowby', ['toll_stone']),
            ],
            'rewards': [rew_standing('council_of_houses', 5, 'Dismantled an unlawful road tariff by Administrative writ.')],
        },
        {
            'id': 'admin_side_poisoned_well',
            'title': 'Field Audit: The Poisoned Well',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Tannery runoff is fouling Sump drinking wells. Conduct a scent audit and file zoning enforcement.',
            'objectives': [
                obj_poi('well_smell', 'Use Smell on The Iron Sump Drain to verify the tannery lime runoff.', 'poi smelled', 'poi_sump_alley_drain'),
                obj_talk('well_file', 'File the zoning enforcement order with Soren Kelpcot at The Records Office.', 'rm_soren_kelpcot', ['well_smell']),
            ],
            'rewards': [rew_standing('council_of_houses', 5, 'Enforced municipal water zoning in the Sump.')],
        },
    ]

    triggers = [
        trigger_on('ta_start_act1', 'conversation', {'target': 'rm_karin_stanmore'}, cond_sw('act1', False), [
            act_turn_on('act1'),
            eff_quest_start('admin_act1_rot'),
            eff_tell('Treasurer Karin Stanmore taps a stack of cheap property transfers. "Voluntary sales at a third of value, every seller visiting the Cathedral the day before. Audit the Heights Bell-Step and Records Office."'),
        ]),
        trigger_on('ta_priest_caught', 'conversation', {'target': 'rm_aldric_fogwell'}, cond_all(cond_sw('act1', True), cond_sw('priest_caught', False)), [
            act_turn_on('priest_caught'),
            eff_journal('Priest Aldric Fogwell confessed to selling church confessions to the Sump Syndicate! Decide his fate.'),
        ]),
        trigger_on('ta_priest_prior', 'conversation', {'target': 'rm_lionel_ropestack'}, cond_all(cond_sw('priest_caught', True), cond_sw('priest_handled', False)), [
            act_turn_on('priest_handled'),
            eff_reward(rew_standing('old_stones_circle', 5, 'Quietly handed the corrupt priest over to Abbot Lionel.')),
            eff_journal('You handed Aldric Fogwell quietly to the Prior, earning Church favors before checking the Sump blackmail ledger.'),
        ]),
        trigger_on('ta_priest_watch', 'conversation', {'target': 'rm_corra_slagmore'}, cond_all(cond_sw('priest_caught', True), cond_sw('priest_handled', False)), [
            act_turn_on('priest_handled'),
            eff_reward(rew_standing('ridgemere_watch', 5, 'Arrested the confession-selling priest publicly.')),
            eff_journal('You had Aldric Fogwell arrested in open daylight, shaking the Cathedral but bolstering Watch law.'),
        ]),
        trigger_on('ta_priest_flip', 'conversation', {'target': 'rm_karin_stanmore'}, cond_all(cond_sw('priest_caught', True), cond_sw('priest_handled', False)), [
            act_turn_on('priest_handled'),
            eff_reward(rew_standing('council_of_houses', 5, 'Flipped the corrupt priest into an Administrative informant.')),
            eff_journal('You flipped Aldric Fogwell as a quiet Administrative informant—his tips point straight to The Knucklebones.'),
        ]),
        trigger_on('ta_start_act2', 'quest completed', {'detail': 'admin_act1_rot'}, cond_sw('act2', False), [
            act_turn_on('act2'),
            eff_quest_start('admin_act2_iron_hand'),
            eff_tell('The half-burned midwife confession implies Prince Alden is illegitimate—and word just arrived that Wardens torched a Sunfields granary over a tax riot!'),
        ]),
        trigger_on('ta_start_act3', 'quest completed', {'detail': 'admin_act2_iron_hand'}, cond_sw('act3', False), [
            act_turn_on('act3'),
            eff_quest_start('admin_act3_concord_scale'),
            eff_tell('Both claimants signed brutal Warden authorization writs—and the King has just collapsed! Concord Arbiter Valen Greymantle demands a Hearing of Claims in the Antechamber.'),
        ]),
        trigger_on('ta_start_act4', 'quest completed', {'detail': 'admin_act3_concord_scale'}, cond_sw('act4', False), [
            act_turn_on('act4'),
            eff_quest_start('admin_act4_crown'),
            eff_tell('Your three dossiers are complete and the Council listens. Enter the Palace Antechamber and choose who receives your decisive brief for the Crown of Ridgemere!'),
        ]),
        trigger_on('ta_crown_facade', 'conversation', {'target': 'rm_crown_heir_alden'}, cond_all(cond_sw('act4', True), cond_sw('crown_decided', False)), [
            act_turn_on('crown_decided'),
            act_turn_on('skirmish_spawned'),
            eff_foe('succession_enforcers', 'Succession Riot Enforcers', 'w_ridgemere_1_0', 122, 124, 'fierce', 3, 'Armed factional holdouts and paid enforcers trying to break the coronation at Northgate.'),
            eff_reward(rew_title('Keeper of the Crown\'s Secret')),
            eff_reward(rew_remember('ridgemere_monarch', 'alden_facade', scope='realm')),
            eff_tell('Ending — The Legitimate Facade: You bury the midwife\'s confession and crown Prince Alden. He is quietly indebted to the Administration forever—now crush Cassian\'s enforcers at Northgate!'),
        ]),
        trigger_on('ta_crown_crook', 'conversation', {'target': 'rm_second_heir_cassian'}, cond_all(cond_sw('act4', True), cond_sw('crown_decided', False)), [
            act_turn_on('crown_decided'),
            act_turn_on('skirmish_spawned'),
            eff_foe('succession_enforcers', 'Succession Riot Enforcers', 'w_ridgemere_1_0', 122, 124, 'fierce', 3, 'Armed factional holdouts and paid enforcers trying to break the coronation at Northgate.'),
            eff_reward(rew_title('Architect of the Gilded Crown')),
            eff_reward(rew_standing('sump_syndicate', 8, 'Crowned the Syndicate-backed Second-in-Line.')),
            eff_reward(rew_remember('ridgemere_monarch', 'cassian_gilded', scope='realm')),
            eff_tell('Ending — The Gilded Crook: You expose Alden\'s birth and cut a deal with Cassian and the Syndicate. Ridgemere stays fiercely rich and independent—defeat the loyalist holdouts at Northgate!'),
        ]),
        trigger_on('ta_crown_clean', 'conversation', {'target': 'rm_gerrit_mudhand'}, cond_all(cond_sw('act4', True), cond_sw('crown_decided', False)), [
            act_turn_on('crown_decided'),
            act_turn_on('skirmish_spawned'),
            eff_foe('succession_enforcers', 'Succession Riot Enforcers', 'w_ridgemere_1_0', 122, 124, 'fierce', 3, 'Armed factional holdouts and paid enforcers trying to break the coronation at Northgate.'),
            eff_reward(rew_title('Kingmaker of the Clean Slate')),
            eff_reward(rew_remember('ridgemere_monarch', 'reform_compromise', scope='realm')),
            eff_tell('Ending — The Clean Slate: You expose BOTH heirs\' Warden writs, disqualifying them both and seating a reformist compromise monarch! Defeat the bitter holdouts at Northgate!'),
        ]),
        trigger_on('ta_crown_concord', 'conversation', {'target': 'rm_concord_envoy_valen'}, cond_all(cond_sw('act4', True), cond_sw('crown_decided', False)), [
            act_turn_on('crown_decided'),
            act_turn_on('skirmish_spawned'),
            eff_foe('succession_enforcers', 'Succession Riot Enforcers', 'w_ridgemere_1_0', 122, 124, 'fierce', 3, 'Armed factional holdouts and paid enforcers trying to break the coronation at Northgate.'),
            eff_reward(rew_title('Arbiter of the Concord Scale')),
            eff_reward(rew_remember('ridgemere_monarch', 'concord_regency', scope='realm')),
            eff_tell('Ending — The Concord\'s Leash: You yield the broken succession to Arbiter Valen, placing Ridgemere under direct Concord Regency. Break the civic rioters at Northgate!'),
        ]),
        # Sidequests
        trigger_on('ta_side_census', 'conversation', {'target': 'rm_soren_kelpstack'}, cond_sw('side_census', False), [
            act_turn_on('side_census'),
            eff_quest_start('admin_side_phantom_census'),
            eff_tell('Soren Kelpstack pushes a grain roll across the desk. "Sunfields claims twice the mouths we counted last spring. Check the Beekeeper\'s Well-Niche and ask Maren Sunfield why."'),
        ]),
        trigger_on('ta_side_toll', 'conversation', {'target': 'rmx_oda_marrowby'}, cond_sw('side_toll', False), [
            act_turn_on('side_toll'),
            eff_quest_start('admin_side_unpaid_toll'),
            eff_tell('Oda Marrowby frowns. "A minor lord has posted illegal tariffs out by the Split Milestone. Inspect the milestone and bring me proof for a repeal writ."'),
        ]),
        trigger_on('ta_side_well', 'conversation', {'target': 'rm_jasper_bilgeford'}, cond_sw('side_well', False), [
            act_turn_on('side_well'),
            eff_quest_start('admin_side_poisoned_well'),
            eff_tell('Jasper Bilgeford grimaces. "Sump residents blame tannery lime for fouling their wells. Smell the Iron Sump Drain and file a zoning notice at the Records Office."'),
        ]),
    ]

    def run_to_act4(who: str) -> list[dict]:
        return [
            {'id': 'e1', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_karin_stanmore', 'cell': 'r2_the_administrative_wing'},
            {'id': 'e2', 'kind': 'poi examined', 'day': 1, 'actor': who, 'target': 'poi_heights_bell_step', 'cell': 'w_ridgemere_1_1'},
            {'id': 'e3', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_soren_kelpcot', 'cell': 'r2_the_records_office'},
            {'id': 'e4', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_aldric_fogwell', 'cell': 'r2_the_cathedral_of_ridgemere'},
        ]

    def rest_after_priest(who: str) -> list[dict]:
        return [
            {'id': 'e6', 'kind': 'poi searched', 'day': 1, 'actor': who, 'target': 'poi_hq_sump_syndicate', 'cell': 'r2_the_knucklebones'},
            {'id': 'e7', 'kind': 'poi smelled', 'day': 2, 'actor': who, 'target': 'poi_sunfields_mill_ruin', 'cell': 'w_ridgemere_8_14'},
            {'id': 'e8', 'kind': 'conversation', 'day': 2, 'actor': who, 'target': 'rm_second_heir_cassian', 'cell': 'r2_the_administrative_wing'},
            {'id': 'e9', 'kind': 'poi searched', 'day': 2, 'actor': who, 'target': 'poi_hq_wharf_guild', 'cell': 'rm_the_harbourmaster_s_office'},
            {'id': 'e10', 'kind': 'poi searched', 'day': 2, 'actor': who, 'target': 'poi_north_signal_beacon', 'cell': 'w_ridgemere_8_0'},
            {'id': 'e11', 'kind': 'conversation', 'day': 3, 'actor': who, 'target': 'rm_concord_envoy_valen', 'cell': 'r2_the_antechamber'},
            {'id': 'e12', 'kind': 'conversation', 'day': 3, 'actor': who, 'target': 'rm_royal_nurse_edda', 'cell': 'w_ridgemere_3_13'},
            {'id': 'e13', 'kind': 'poi searched', 'day': 3, 'actor': who, 'target': 'poi_sea_cave_cove', 'cell': 'w_ridgemere_0_7'},
            {'id': 'e14', 'kind': 'conversation', 'day': 3, 'actor': who, 'target': 'rm_gorm_plankgate', 'cell': 'r2_the_keep'},
            {'id': 'e15', 'kind': 'conversation', 'day': 3, 'actor': who, 'target': 'rm_gerrit_mudhand', 'cell': 'r2_the_antechamber'},
            {'id': 'e16', 'kind': 'conversation', 'day': 3, 'actor': who, 'target': 'rmx_ivo_wainwright', 'cell': 'w_ridgemere_1_1'},
        ]

    tests = [
        {
            'name': 'Admin Path 1: Prior favor + Clean Slate ending + all 3 sidequests',
            'cohort': ['player-a1'],
            'expect': ['open'],
            'events': run_to_act4('player-a1')
            + [{'id': 'e5', 'kind': 'conversation', 'day': 1, 'actor': 'player-a1', 'target': 'rm_lionel_ropestack', 'cell': 'r2_the_cathedral_of_ridgemere'}]
            + rest_after_priest('player-a1')
            + [
                {'id': 'e17', 'kind': 'conversation', 'day': 4, 'actor': 'player-a1', 'target': 'rm_gerrit_mudhand', 'cell': 'r2_the_antechamber'},
                {'id': 'e18', 'kind': 'foe defeated', 'day': 4, 'actor': 'player-a1', 'target': 'succession_enforcers', 'cell': 'w_ridgemere_1_0'},
                {'id': 'e19', 'kind': 'conversation', 'day': 5, 'actor': 'player-a1', 'target': 'rm_soren_kelpstack', 'cell': 'r2_the_administrative_wing'},
                {'id': 'e20', 'kind': 'poi searched', 'day': 5, 'actor': 'player-a1', 'target': 'poi_sunfields_orchard_well', 'cell': 'w_ridgemere_9_12'},
                {'id': 'e21', 'kind': 'conversation', 'day': 5, 'actor': 'player-a1', 'target': 'rm_factor_maren_sunfield', 'cell': 'w_ridgemere_7_12'},
                {'id': 'e22', 'kind': 'conversation', 'day': 5, 'actor': 'player-a1', 'target': 'rmx_oda_marrowby', 'cell': 'w_ridgemere_1_1'},
                {'id': 'e23', 'kind': 'poi examined', 'day': 5, 'actor': 'player-a1', 'target': 'poi_split_milestone', 'cell': 'w_ridgemere_2_2'},
                {'id': 'e24', 'kind': 'conversation', 'day': 5, 'actor': 'player-a1', 'target': 'rmx_oda_marrowby', 'cell': 'w_ridgemere_1_1'},
                {'id': 'e25', 'kind': 'conversation', 'day': 5, 'actor': 'player-a1', 'target': 'rm_jasper_bilgeford', 'cell': 'r2_the_customs_house'},
                {'id': 'e26', 'kind': 'poi smelled', 'day': 5, 'actor': 'player-a1', 'target': 'poi_sump_alley_drain', 'cell': 'w_ridgemere_0_1'},
                {'id': 'e27', 'kind': 'conversation', 'day': 5, 'actor': 'player-a1', 'target': 'rm_soren_kelpcot', 'cell': 'r2_the_records_office'},
            ],
            'expectQuests': {
                'admin_act4_crown': {'player-a1': 'done'},
                'admin_side_phantom_census': {'player-a1': 'done'},
                'admin_side_unpaid_toll': {'player-a1': 'done'},
                'admin_side_poisoned_well': {'player-a1': 'done'},
            },
        },
        {
            'name': 'Admin Path 2: Public arrest + Legitimate Facade (Prince Alden)',
            'cohort': ['player-a2'],
            'expect': ['open'],
            'events': run_to_act4('player-a2')
            + [{'id': 'e5', 'kind': 'conversation', 'day': 1, 'actor': 'player-a2', 'target': 'rm_corra_slagmore', 'cell': 'r2_the_keep'}]
            + rest_after_priest('player-a2')
            + [
                {'id': 'e17', 'kind': 'conversation', 'day': 4, 'actor': 'player-a2', 'target': 'rm_crown_heir_alden', 'cell': 'r2_the_antechamber'},
                {'id': 'e18', 'kind': 'foe defeated', 'day': 4, 'actor': 'player-a2', 'target': 'succession_enforcers', 'cell': 'w_ridgemere_1_0'},
            ],
            'expectQuests': {'admin_act4_crown': {'player-a2': 'done'}},
        },
        {
            'name': 'Admin Path 3: Flip priest informant + Gilded Crook (Lord Cassian)',
            'cohort': ['player-a3'],
            'expect': ['open'],
            'events': run_to_act4('player-a3')
            + [{'id': 'e5', 'kind': 'conversation', 'day': 1, 'actor': 'player-a3', 'target': 'rm_karin_stanmore', 'cell': 'r2_the_administrative_wing'}]
            + rest_after_priest('player-a3')
            + [
                {'id': 'e17', 'kind': 'conversation', 'day': 4, 'actor': 'player-a3', 'target': 'rm_second_heir_cassian', 'cell': 'r2_the_administrative_wing'},
                {'id': 'e18', 'kind': 'foe defeated', 'day': 4, 'actor': 'player-a3', 'target': 'succession_enforcers', 'cell': 'w_ridgemere_1_0'},
            ],
            'expectQuests': {'admin_act4_crown': {'player-a3': 'done'}},
        },
        {
            'name': 'Admin Path 4: Concord Regency (Arbiter Valen)',
            'cohort': ['player-a4'],
            'expect': ['open'],
            'events': run_to_act4('player-a4')
            + [{'id': 'e5', 'kind': 'conversation', 'day': 1, 'actor': 'player-a4', 'target': 'rm_lionel_ropestack', 'cell': 'r2_the_cathedral_of_ridgemere'}]
            + rest_after_priest('player-a4')
            + [
                {'id': 'e17', 'kind': 'conversation', 'day': 4, 'actor': 'player-a4', 'target': 'rm_concord_envoy_valen', 'cell': 'r2_the_antechamber'},
                {'id': 'e18', 'kind': 'foe defeated', 'day': 4, 'actor': 'player-a4', 'target': 'succession_enforcers', 'cell': 'w_ridgemere_1_0'},
            ],
            'expectQuests': {'admin_act4_crown': {'player-a4': 'done'}},
        },
    ]

    make_program(
        'camp-ridgemere-admin',
        'Ridgemere Administration Campaign: The Crown of Ridgemere',
        'ca',
        'Speak with Treasurer Karin Stanmore in the Administrative Wing to begin the Ridgemere Administration campaign.',
        variables,
        quests,
        triggers,
        tests,
    )


if __name__ == '__main__':
    build_ridgemere_watch()
    build_ridgemere_admin()
