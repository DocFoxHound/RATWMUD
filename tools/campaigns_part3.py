#!/usr/bin/env python3
"""Generate & validate Campaigns 5 (The Wildwood Trackers) and 6 (The Wharf & Caravan Guild)."""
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


def build_wildwood_trackers() -> None:
    variables = [
        var_switch('act1', 'Started Trackers Act I: Tracks in the Ash.'),
        var_switch('shrine_watch', 'Corrupt Watchmen at the Seven Stones confronted.', scope='story'),
        var_switch('act2', 'Started Trackers Act II: Echoes of a Century-Old War.'),
        var_switch('mav_choice', 'Decided whether to aid Wardens or shelter the peaceful Maverick.'),
        var_switch('act3', 'Started Trackers Act III: The Vigilante\'s Burden.'),
        var_switch('tax_mercs_sprung', 'Corrupt tax-collector mercenaries confronted.', scope='story'),
        var_switch('act4', 'Started Trackers Act IV: The Ghost of the Concord.'),
        var_switch('met_hemlock', 'Stood face to face with silent Hemlock at the Mountain War Memorial.'),
        var_switch('stand_triggered', 'Rallied weapons for Path A: The Vigilante\'s Stand (Unwinnable Boss Fight).', scope='story'),
        var_switch('verdict_chosen', 'Resolved Act IV via Path A (Vigilante\'s Stand) or Path B (The Silent Vigil).'),
        var_switch('side_disasters', 'Started Natural Disasters frontier rescue sidequest.'),
        var_switch('side_shrines', 'Started Shrine Keeper\'s Lore sidequest.'),
        var_switch('side_bounty', 'Started Vigilante Bounties sidequest.'),
        var_switch('apex_sprung', 'Greytarn apex predator engaged.', scope='story'),
    ]

    quests = [
        {
            'id': 'trackers_act1_ash',
            'title': 'Act I: Tracks in the Ash',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Investigate an impossible silent slaughter marked by crimson threads and old carrion scent, train mountain hunters, and clear corrupt Watchmen from the First Shrine.',
            'objectives': [
                obj_poi('t1_1_smell', '1.1 The Unclaimed Slaughter: Smell The Ash-Stained Ambush Clearing for dried crimson threads and old carrion scent.', 'poi smelled', 'poi_black_wolf_ambush_site'),
                obj_poi('t1_2_hunt', '1.2 Teaching the Pack: Examine The Gouged Tarn Wallow to teach mountain youths to track, flank, and hunt elk.', 'poi examined', 'poi_kestrel_wallow', ['t1_1_smell']),
                obj_talk('t1_2_elder', '1.2 Teaching the Pack: Hear the campfire tale of "the Silent General" from Field Trail-Scout Halvor.', 'rm_platoon_scout_halvor', ['t1_2_hunt']),
                obj_poi('t1_3_shrine', '1.3 The First Shrine: Examine The Ring of Seven Stones to uncover the century-old Concord-Warden battle relief.', 'poi examined', 'poi_seven_standing_stones', ['t1_2_elder']),
                obj_foe('t1_3_watch', '1.3 The First Shrine: Drive off the corrupt Watchmen shaking down shrine pilgrims.', 'corrupt_shrine_watch', ['t1_3_shrine']),
            ],
            'rewards': [
                rew_standing('wildwood_trackers', 8, 'Tracked the Silent General\'s first crimson-thread trail to the Seven Stones.'),
                rew_item('scent_locket', 'tracker_ash_compass', 'Wildwood Caribou-Bone Trail Charm'),
            ],
        },
        {
            'id': 'trackers_act2_echoes',
            'title': 'Act II: Echoes of a Century-Old War',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Navigate the Warden-Maverick divide in the swamp, unearth a tablet naming Blood Wolf general Hemlock, and rescue canyon wolves beneath his silent yellow gaze.',
            'objectives': [
                obj_poi('t2_1_swamp', '2.1 The Maverick\'s Choice: Smell The Drowned Peat Boardwalk to track the fleeing Maverick\'s trail.', 'poi smelled', 'poi_peat_boardwalk'),
                obj_talk('t2_1_choice', '2.1 Choice: Assist Marshal Aldric Frosthem (Warden war maps) OR shelter the peaceful Maverick via Darek Ochre (chilling mass-grave account).', ['rm_warden_marshal', 'rm_caravan_darek_ochre'], ['t2_1_swamp']),
                obj_poi('t2_2_battlefield', '2.2 The Sunken Battlefield: Search The Drowned Abbey Reliquary for rusted Concord armor and the tablet naming Hemlock.', 'poi searched', 'poi_swamp_abbey_scrolls', ['t2_1_choice']),
                obj_poi('t2_3_rescue', '2.3 The Second Sighting: Search The Prospectors\' Rock-Shelter in Ochre Canyon to rescue trapped wolves while Hemlock watches silently from the ridge.', 'poi searched', 'poi_ochre_canyon_camp', ['t2_2_battlefield']),
            ],
            'rewards': [
                rew_standing('wildwood_trackers', 10, 'Identified the Silent General as Hemlock and saved trapped canyon survivors.'),
                rew_deed('Uncovered the Sunken Battlefield tablet naming Hemlock, Blood Wolf commander of the Concord-Warden War.'),
            ],
        },
        {
            'id': 'trackers_act3_vigilante',
            'title': 'Act III: The Vigilante\'s Burden',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Deliver frontier justice where the Watch won\'t tread, inspect the brushed-clean chronicle at the Desert Shrine, and plot Hemlock\'s retreat path.',
            'objectives': [
                obj_poi('t3_1_mercs', '3.1 Frontier Justice: Examine The Burnt Windmill Ring to break the corrupt tax-collector\'s mercenaries.', 'poi examined', 'poi_sunfields_mill_ruin'),
                obj_foe('t3_1_break', '3.1 Frontier Justice: Defeat the corrupt tax-collector\'s mercenary ring.', 'tax_mercs', ['t3_1_mercs']),
                obj_talk('t3_1_convoy', '3.1 Frontier Justice: Confirm safe badlands escort with Harbourmaster Dagny Rustcot.', 'rm_dagny_rustcot', ['t3_1_break']),
                obj_poi('t3_2_shrine', '3.2 The Shrine of the Falling Star: Smell The Shrine of the Falling Star for fresh altar blood and dust brushed cleanly off the war chronicle.', 'poi smelled', 'poi_desert_dark_one_shrine', ['t3_1_convoy']),
                obj_talk('t3_3_map', '3.3 The Trail Goes Hot: Plot Hemlock\'s century-old army retreat path with Master Fenn Mossstride to the Mountain War Memorial.', 'rm_tracker_warden_fenn', ['t3_2_shrine']),
            ],
            'rewards': [
                rew_standing('wildwood_trackers', 10, 'Plotted Hemlock\'s century-old retreat path straight to the Mountain War Memorial.'),
                rew_standing('wharf_caravan_guild', 5, 'Protected a desperate Caravan Guild convoy across the badlands.'),
            ],
        },
        {
            'id': 'trackers_act4_ghost',
            'title': 'Act IV: The Ghost of the Concord',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Stand face to face with silent Hemlock at the Concord-Warden War Memorial: survive his unwinnable Vigilante\'s Stand OR lower your weapons for The Silent Vigil.',
            'objectives': [
                obj_poi('t4_1_memorial', '4.1 The Convergence: Examine The Concord-Warden War Memorial ahead of brigand looters and Warden scouts.', 'poi examined', 'poi_mountain_war_memorial'),
                obj_talk('t4_2_hemlock', '4.2 Face to Face: Approach Hemlock beside the frost-scoured stone marker of his fallen legion.', 'rm_hemlock_black_wolf', ['t4_1_memorial']),
                obj_talk('t4_3_verdict', '4.3 The Tracker\'s Verdict: Search the Memorial to attack Hemlock (Path A: Unwinnable Stand) OR Listen beside the Memorial to lower weapons (Path B: Silent Vigil), then report to Fenn or Marshal Frosthem.', ['rm_tracker_warden_fenn', 'rm_warden_marshal'], ['t4_2_hemlock']),
            ],
            'rewards': [
                rew_standing('wildwood_trackers', 10, 'Survived face to face with Hemlock, the Silent General of the Concord-Warden War.'),
                rew_item('steel_sword', 'tracker_frontier_blade', 'Winter-Forged Frontier Fang Blade'),
                rew_deed('Stood before silent Hemlock at the Concord-Warden War Memorial and lived to tell of it.'),
                rew_remember('hemlock_silent_general', 'encountered', scope='realm'),
            ],
        },
        {
            'id': 'trackers_side_disasters',
            'title': 'Frontier Rescue: Natural Disasters',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Dig stranded couriers out of a Whitefang avalanche and guide lost pups clear of the Sallow Fens fog.',
            'objectives': [
                obj_poi('nd_avalanche', 'Search The Avalanche Mail-Sled in the northwest Whitefangs to dig out stranded travellers.', 'poi searched', 'poi_nw_avalanche_sled'),
                obj_poi('nd_bog', 'Examine The Mossy Bell-Causeway to guide lost pups clear of the swamp fog.', 'poi examined', 'poi_mossy_causeway', ['nd_avalanche']),
            ],
            'rewards': [rew_standing('wildwood_trackers', 6, 'Saved travellers from mountain avalanche and marsh fog.')],
        },
        {
            'id': 'trackers_side_shrine_lore',
            'title': 'Wilderness Lore: The Shrine Keeper\'s Stones',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Take charcoal rubbings from ancient boundary stones across the wilds to preserve lore of the Bright One, Dark One, and old wars.',
            'objectives': [
                obj_poi('sl_cairn', 'Examine The Weeping Cairn in the Rainward Hills to take a charcoal rubbing.', 'poi examined', 'poi_weeping_cairn'),
                obj_poi('sl_arch', 'Examine The Limestone Pasture Arch along Glasswater to record its boundary glyphs.', 'poi examined', 'poi_glasswater_border_arch'),
                obj_poi('sl_hearth', 'Examine The Rune-Carved Hearth Seam at the Seven Stones.', 'poi examined', 'poi_seven_stones_hearth'),
                obj_talk('sl_turnin', 'Deliver your complete stone-rubbings to Field Keeper Torin Runecrest.', 'rm_stone_keeper_torin', ['sl_cairn', 'sl_arch', 'sl_hearth']),
            ],
            'rewards': [
                rew_standing('wildwood_trackers', 5, 'Mapped ancient wilderness boundary stones.'),
                rew_standing('old_stones_circle', 5, 'Shared frontier stone-rubbings with the Keepers.'),
            ],
        },
        {
            'id': 'trackers_side_bounties',
            'title': 'Frontier Bounty: The Greytarn Stalker',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Track and put down an aggressive apex predator killing livestock near Greytarn where the Watch refuses to patrol.',
            'objectives': [
                obj_poi('vb_den', 'Use Smell outside The Greytarn Tusker Den to flush out the livestock-killing predator.', 'poi smelled', 'poi_greytarn_den'),
                obj_foe('vb_cull', 'Defeat the Greytarn Apex Stalker.', 'greytarn_apex', ['vb_den']),
                obj_talk('vb_report', 'Report the frontier bounty cleared to Master Fenn Mossstride.', 'rm_tracker_warden_fenn', ['vb_cull']),
            ],
            'rewards': [rew_standing('wildwood_trackers', 6, 'Cleared the Greytarn livestock-killing predator.')],
        },
    ]

    triggers = [
        trigger_on('tt_start_act1', 'conversation', {'target': 'rm_tracker_warden_fenn'}, cond_sw('act1', False), [
            act_turn_on('act1'),
            eff_quest_start('trackers_act1_ash'),
            eff_ping('w_ridgemere_6_5', 132, 116, 'Ash-Stained Ambush Clearing'),
            eff_tell('Fenn Mossstride lays a broken brigand blade on the map. "A massive, silent Black Wolf stepped out of the fog near Greenholt, slaughtered twelve armed raiders without a sound, and vanished. Go smell the clearing."'),
        ]),
        trigger_on('tt_shrine_watch', 'poi examined', {'target': 'poi_seven_standing_stones'}, cond_all(cond_sw('act1', True), cond_sw('shrine_watch', False)), [
            act_turn_on('shrine_watch'),
            eff_foe('corrupt_shrine_watch', 'Corrupt Pilgrim-Shakedown Guards', 'w_ridgemere_10_7', 120, 120, 'tough', 2, 'Rogue Watchmen extorting coin from travellers at the Ring of Seven Stones.'),
            eff_tell('Crooked Watchmen step out from behind the monoliths with clubs raised—clear them off the century-old Concord-Warden relief!'),
        ]),
        trigger_on('tt_start_act2', 'quest completed', {'detail': 'trackers_act1_ash'}, cond_sw('act2', False), [
            act_turn_on('act2'),
            eff_quest_start('trackers_act2_echoes'),
            eff_tell('Dried crimson threads, old carrion scent, and a century-old relief of white-cloaked Concord armies clashing with Wardens. Head to the Sallow Fens—a Warden patrol is hunting a Maverick along the boardwalk.'),
        ]),
        trigger_on('tt_mav_wardens', 'conversation', {'target': 'rm_warden_marshal'}, cond_all(cond_sw('act2', True), cond_sw('mav_choice', False)), [
            act_turn_on('mav_choice'),
            eff_reward(rew_standing('warden_order', 6, 'Assisted the Warden Order with a dangerous swamp Maverick.')),
            eff_journal('Marshal Frosthem shared century-old war maps marking a sunken Concord massacre site in the Sallow Fens.'),
        ]),
        trigger_on('tt_mav_shelter', 'conversation', {'target': 'rm_caravan_darek_ochre'}, cond_all(cond_sw('act2', True), cond_sw('mav_choice', False)), [
            act_turn_on('mav_choice'),
            eff_reward(rew_standing('wildwood_trackers', 6, 'Sheltered a peaceful Maverick and heard a chilling account of the silent Black Wolf.')),
            eff_journal('The terrified Maverick watched the silent Black Wolf stand motionless over a sunken mass grave as red threads drifted into the mud and buried bones shifted beneath.'),
        ]),
        trigger_on('tt_start_act3', 'quest completed', {'detail': 'trackers_act2_echoes'}, cond_sw('act3', False), [
            act_turn_on('act3'),
            eff_quest_start('trackers_act3_vigilante'),
            eff_tell('The sunken tablet names him: Hemlock, Blood Wolf general of the Concord. In Ochre Canyon, survivors saw him standing motionless in the rain on the ridge, muzzle tilted down, before vanishing toward the Red Waste.'),
        ]),
        trigger_on('tt_tax_mercs', 'poi examined', {'target': 'poi_sunfields_mill_ruin'}, cond_all(cond_sw('act3', True), cond_sw('tax_mercs_sprung', False)), [
            act_turn_on('tax_mercs_sprung'),
            eff_foe('tax_mercs', 'Corrupt Tax-Collector Mercenaries', 'w_ridgemere_8_14', 120, 120, 'tough', 2, 'Hired bullies extorting Sunfields farmers where the Watch refuses to tread.'),
            eff_tell('The corrupt tax-collector\'s hired mercenaries block the windmill path—show them Wildwood Tracker justice!'),
        ]),
        trigger_on('tt_start_act4', 'quest completed', {'detail': 'trackers_act3_vigilante'}, cond_sw('act4', False), [
            act_turn_on('act4'),
            eff_quest_start('trackers_act4_ghost'),
            eff_ping('w_ridgemere_13_0', 120, 120, 'Concord-Warden War Memorial'),
            eff_tell('Fenn traces a stark line north: "Nothing was looted at the desert shrine—only dust brushed off his war chronicle. Hemlock is walking the retreat path of his dead legion straight to the High-Pass War Memorial!"'),
        ]),
        trigger_on('tt_meet_hemlock', 'conversation', {'target': 'rm_hemlock_black_wolf'}, cond_all(cond_sw('act4', True), cond_sw('met_hemlock', False)), [
            act_turn_on('met_hemlock'),
            eff_tell('Hemlock does not snarl, does not threaten, and does not speak a single word. He stands motionless beside the stone marker of his fallen legion, watching with cold yellow eyes. Choose: Search the Memorial to attack (Path A: Vigilante\'s Stand) OR Listen beside the Memorial to lower weapons (Path B: Silent Vigil).'),
        ]),
        # Path A: Unwinnable Boss Fight -> triggers Hemlock's mechanically unwinnable encounter!
        trigger_on('tt_path_a_attack', 'poi searched', {'target': 'poi_mountain_war_memorial'}, cond_all(cond_sw('met_hemlock', True), cond_sw('stand_triggered', False), cond_sw('verdict_chosen', False)), [
            act_turn_on('stand_triggered'),
            eff_foe('hemlock_unwinnable', 'Hemlock, the Silent General', 'w_ridgemere_13_0', 120, 122, 'champion', 0, 'A towering, silent black Blood Wolf healing through every blow and binding opponents in taut crimson blood threads.'),
            eff_tell('You rally the Trackers and Warden scouts to strike! Hemlock moves in dead silence—crimson blood threads erupting from the snow as every blow you land knits shut before your eyes!'),
        ]),
        trigger_on('tt_path_a_survived', 'foe fled', {'target': 'hemlock_unwinnable'}, cond_all(cond_sw('stand_triggered', True), cond_sw('verdict_chosen', False)), [
            act_turn_on('verdict_chosen'),
            eff_reward(rew_title('Witness of the Silent General')),
            eff_reward(rew_standing('warden_order', 8, 'Stood against Hemlock in dead silence and survived his withheld blow.')),
            eff_reward(rew_standing('wildwood_trackers', 8, 'Humbled yet respected across the realm for standing against a living myth.')),
            eff_reward(rew_remember('hemlock_verdict', 'vigilante_stand_spared', scope='realm')),
            eff_tell('Path A — The Vigilante\'s Stand: Shaken to your core, you rise from the snow where Hemlock withheld the killing blow and vanished into the fog. Report back to Fenn or Marshal Frosthem.'),
        ]),
        # Path B: The Silent Vigil (Non-Violent Resolution)
        trigger_on('tt_path_b_vigil', 'poi listened', {'target': 'poi_mountain_war_memorial'}, cond_all(cond_sw('met_hemlock', True), cond_sw('verdict_chosen', False)), [
            act_turn_on('verdict_chosen'),
            eff_reward(rew_title('Keeper of the Silent Vigil')),
            eff_reward(rew_item('scent_locket', 'hemlock_concord_token', 'Century-Old Concord War-Token')),
            eff_reward(rew_standing('wildwood_trackers', 10, 'Honoured Hemlock\'s silent vigil with discipline and wisdom.')),
            eff_reward(rew_remember('hemlock_verdict', 'silent_vigil', scope='realm')),
            eff_tell('Path B — The Silent Vigil: You order every weapon lowered in complete silence. Hemlock finishes his vigil, turns, gives one slow, deliberate inclination of his head, and vanishes into the mist—leaving a century-old Concord war-token on the altar. Report back to Fenn.'),
        ]),
        # Sidequests
        trigger_on('tt_side_disasters', 'conversation', {'target': 'rm_platoon_scout_halvor'}, cond_sw('side_disasters', False), [
            act_turn_on('side_disasters'),
            eff_quest_start('trackers_side_disasters'),
            eff_tell('Scout Halvor points north and south. "Avalanche buried a mail-sled in the Whitefangs, and marsh fog swallowed two pups by the Mossy Causeway. Move fast!"'),
        ]),
        trigger_on('tt_side_shrines', 'conversation', {'target': 'rm_stone_keeper_torin'}, cond_sw('side_shrines', False), [
            act_turn_on('side_shrines'),
            eff_quest_start('trackers_side_shrine_lore'),
            eff_tell('Torin Runecrest hands you charcoal sticks. "Bring me rubbings from the Weeping Cairn, Glasswater Arch, and Seven Stones Hearth to preserve the old boundary lore."'),
        ]),
        trigger_on('tt_side_bounty', 'poi discovered', {'target': 'poi_hq_wildwood_lodge'}, cond_sw('side_bounty', False), [
            act_turn_on('side_bounty'),
            eff_quest_start('trackers_side_bounties'),
            eff_journal('Trackers Board: Put down the livestock-killing apex stalker denning at Greytarn.'),
        ]),
        trigger_on('tt_apex_spawn', 'poi smelled', {'target': 'poi_greytarn_den'}, cond_all(cond_sw('side_bounty', True), cond_sw('apex_sprung', False)), [
            act_turn_on('apex_sprung'),
            eff_foe('greytarn_apex', 'Greytarn Apex Stalker', 'w_ridgemere_13_2', 120, 120, 'fierce', 1, 'A massive frost-scarred wilderness predator terrorizing frontier flocks.'),
            eff_tell('A guttural snarl rumbles from the Greytarn den mouth—the Apex Stalker lunges into the snow!'),
        ]),
    ]

    def trackers_to_act4(who: str, aid_wardens: bool) -> list[dict]:
        return [
            {'id': 'e1', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_tracker_warden_fenn', 'cell': 'wildwood_trackers_lodge'},
            {'id': 'e2', 'kind': 'poi smelled', 'day': 1, 'actor': who, 'target': 'poi_black_wolf_ambush_site', 'cell': 'w_ridgemere_6_5'},
            {'id': 'e3', 'kind': 'poi examined', 'day': 1, 'actor': who, 'target': 'poi_kestrel_wallow', 'cell': 'w_ridgemere_9_2'},
            {'id': 'e4', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_platoon_scout_halvor', 'cell': 'w_ridgemere_2_6'},
            {'id': 'e5', 'kind': 'poi examined', 'day': 1, 'actor': who, 'target': 'poi_seven_standing_stones', 'cell': 'w_ridgemere_10_7'},
            {'id': 'e6', 'kind': 'foe defeated', 'day': 1, 'actor': who, 'target': 'corrupt_shrine_watch', 'cell': 'w_ridgemere_10_7'},
            {'id': 'e7', 'kind': 'poi smelled', 'day': 2, 'actor': who, 'target': 'poi_peat_boardwalk', 'cell': 'w_ridgemere_3_11'},
            {'id': 'e8', 'kind': 'conversation', 'day': 2, 'actor': who, 'target': 'rm_warden_marshal' if aid_wardens else 'rm_caravan_darek_ochre', 'cell': 'warden_outpost_hall' if aid_wardens else 'w_ridgemere_10_11'},
            {'id': 'e9', 'kind': 'poi searched', 'day': 2, 'actor': who, 'target': 'poi_swamp_abbey_scrolls', 'cell': 'w_ridgemere_4_13'},
            {'id': 'e10', 'kind': 'poi searched', 'day': 2, 'actor': who, 'target': 'poi_ochre_canyon_camp', 'cell': 'w_ridgemere_10_11'},
            {'id': 'e11', 'kind': 'poi examined', 'day': 3, 'actor': who, 'target': 'poi_sunfields_mill_ruin', 'cell': 'w_ridgemere_8_14'},
            {'id': 'e12', 'kind': 'foe defeated', 'day': 3, 'actor': who, 'target': 'tax_mercs', 'cell': 'w_ridgemere_8_14'},
            {'id': 'e13', 'kind': 'conversation', 'day': 3, 'actor': who, 'target': 'rm_dagny_rustcot', 'cell': 'rm_the_harbourmaster_s_office'},
            {'id': 'e14', 'kind': 'poi smelled', 'day': 3, 'actor': who, 'target': 'poi_desert_dark_one_shrine', 'cell': 'w_ridgemere_14_10'},
            {'id': 'e15', 'kind': 'conversation', 'day': 3, 'actor': who, 'target': 'rm_tracker_warden_fenn', 'cell': 'wildwood_trackers_lodge'},
            {'id': 'e16', 'kind': 'poi examined', 'day': 4, 'actor': who, 'target': 'poi_mountain_war_memorial', 'cell': 'w_ridgemere_13_0'},
            {'id': 'e17', 'kind': 'conversation', 'day': 4, 'actor': who, 'target': 'rm_hemlock_black_wolf', 'cell': 'w_ridgemere_13_0'},
        ]

    tests = [
        {
            'name': 'Trackers Path B: The Silent Vigil (non-violent + Concord war-token) + all 3 sidequests',
            'cohort': ['player-wt1'],
            'expect': ['open'],
            'events': trackers_to_act4('player-wt1', False)
            + [
                {'id': 'e18', 'kind': 'poi listened', 'day': 4, 'actor': 'player-wt1', 'target': 'poi_mountain_war_memorial', 'cell': 'w_ridgemere_13_0'},
                {'id': 'e19', 'kind': 'conversation', 'day': 4, 'actor': 'player-wt1', 'target': 'rm_tracker_warden_fenn', 'cell': 'wildwood_trackers_lodge'},
                # Sidequests
                {'id': 'e20', 'kind': 'poi searched', 'day': 5, 'actor': 'player-wt1', 'target': 'poi_nw_avalanche_sled', 'cell': 'w_ridgemere_5_0'},
                {'id': 'e21', 'kind': 'poi examined', 'day': 5, 'actor': 'player-wt1', 'target': 'poi_mossy_causeway', 'cell': 'w_ridgemere_4_10'},
                {'id': 'e22', 'kind': 'conversation', 'day': 5, 'actor': 'player-wt1', 'target': 'rm_stone_keeper_torin', 'cell': 'w_ridgemere_10_7'},
                {'id': 'e23', 'kind': 'poi examined', 'day': 5, 'actor': 'player-wt1', 'target': 'poi_weeping_cairn', 'cell': 'w_ridgemere_5_3'},
                {'id': 'e24', 'kind': 'poi examined', 'day': 5, 'actor': 'player-wt1', 'target': 'poi_glasswater_border_arch', 'cell': 'w_ridgemere_8_11'},
                {'id': 'e25', 'kind': 'poi examined', 'day': 5, 'actor': 'player-wt1', 'target': 'poi_seven_stones_hearth', 'cell': 'w_ridgemere_10_7'},
                {'id': 'e26', 'kind': 'conversation', 'day': 5, 'actor': 'player-wt1', 'target': 'rm_stone_keeper_torin', 'cell': 'w_ridgemere_10_7'},
                {'id': 'e27', 'kind': 'poi discovered', 'day': 5, 'actor': 'player-wt1', 'target': 'poi_hq_wildwood_lodge', 'cell': 'wildwood_trackers_lodge'},
                {'id': 'e28', 'kind': 'poi smelled', 'day': 5, 'actor': 'player-wt1', 'target': 'poi_greytarn_den', 'cell': 'w_ridgemere_13_2'},
                {'id': 'e29', 'kind': 'foe defeated', 'day': 5, 'actor': 'player-wt1', 'target': 'greytarn_apex', 'cell': 'w_ridgemere_13_2'},
                {'id': 'e30', 'kind': 'conversation', 'day': 5, 'actor': 'player-wt1', 'target': 'rm_tracker_warden_fenn', 'cell': 'wildwood_trackers_lodge'},
            ],
            'expectQuests': {
                'trackers_act4_ghost': {'player-wt1': 'done'},
                'trackers_side_disasters': {'player-wt1': 'done'},
                'trackers_side_shrine_lore': {'player-wt1': 'done'},
                'trackers_side_bounties': {'player-wt1': 'done'},
            },
        },
        {
            'name': 'Trackers Path A: The Vigilante\'s Stand (Unwinnable Hemlock Boss Fight -> Withheld Blow -> Vanishes)',
            'cohort': ['player-wt2'],
            'expect': ['open'],
            'events': trackers_to_act4('player-wt2', True)
            + [
                {'id': 'e18', 'kind': 'poi searched', 'day': 4, 'actor': 'player-wt2', 'target': 'poi_mountain_war_memorial', 'cell': 'w_ridgemere_13_0'},
                {'id': 'e19', 'kind': 'foe fled', 'day': 4, 'actor': 'player-wt2', 'target': 'hemlock_unwinnable', 'cell': 'w_ridgemere_13_0'},
                {'id': 'e20', 'kind': 'conversation', 'day': 4, 'actor': 'player-wt2', 'target': 'rm_warden_marshal', 'cell': 'warden_outpost_hall'},
            ],
            'expectQuests': {'trackers_act4_ghost': {'player-wt2': 'done'}},
        },
    ]

    make_program(
        'camp-wildwood-trackers',
        'Wildwood Trackers Campaign: The Ghost of the Concord',
        'cwt',
        'Speak with Master Fenn Mossstride at the Wildwood Trackers\' Lodge to begin the Wildwood Trackers campaign.',
        variables,
        quests,
        triggers,
        tests,
    )


def build_wharf_guild() -> None:
    variables = [
        var_switch('act1', 'Started Wharf Guild Act I: Broken Roads.'),
        var_switch('act2', 'Started Wharf Guild Act II: The Weight of Stone.'),
        var_switch('act3', 'Started Wharf Guild Act III: Solving the Impossible Ledger.'),
        var_switch('coal_blockade', 'Corrupt toll captain challenged on the coal road.', scope='story'),
        var_switch('river_raiders', 'Delta river-raiders confronted for House Timberland.', scope='story'),
        var_switch('act4', 'Started Wharf Guild Act IV: The Great Charter.'),
        var_switch('riot_sprung', 'Syndicate agitators tried to torch a Timberland warehouse.', scope='story'),
        var_switch('riot_stopped', 'Prevented the pre-vote warehouse massacre.'),
        var_switch('vote_cast', 'Cast the Wharf & Caravan Guild\'s deciding vote on the Labor Compact.'),
        var_switch('side_exotic', 'Started The Exotic Shipment sidequest.'),
        var_switch('side_wreck', 'Started The Wreck of the Iron-Paw sidequest.'),
        var_switch('side_market', 'Started Market Disruptions sidequest.'),
    ]

    quests = [
        {
            'id': 'wharf_act1_roads',
            'title': 'Act I: Broken Roads',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Confront a dockworker strike at House Timberland\'s piers, raided House Fell iron caravans, and a blighted House Grayrock harvest.',
            'objectives': [
                obj_talk('g1_1_bram', '1.1 The Stalled Pier (Timberland): Speak with labor spokesman Bram Ironback about the 16-hour dock shifts.', 'rm_union_leader_bram'),
                obj_talk('g1_1_timb', '1.1 The Stalled Pier (Timberland): Hear Wenna Timberland\'s side on river piracy and Concord port tariffs.', 'rm_wenna_mossgrave', ['g1_1_bram']),
                obj_poi('g1_2_fell_road', '1.2 The Rusting Road (Fell): Examine The Miners\' Lantern Niche near the iron road for raided ore carts.', 'poi examined', 'poi_kestrel_mine_shrine', ['g1_1_timb']),
                obj_talk('g1_2_fell', '1.2 The Rusting Road (Fell): Discuss the coal shortage and crooked tollmen with Corwin Fell.', 'rm_corwin_fell_', ['g1_2_fell_road']),
                obj_poi('g1_3_blight', '1.3 The Bitter Harvest (Grayrock): Smell The Abandoned Hillside Apiary in Sunfields to uncover the orchard blight.', 'poi smelled', 'poi_sunfields_apiary', ['g1_2_fell']),
                obj_talk('g1_3_grayrock', '1.3 The Bitter Harvest (Grayrock): Report the harvest blight to Tobias Grayrock at Grayrock Hall.', 'rm_tobias_grayrock_', ['g1_3_blight']),
            ],
            'rewards': [
                rew_standing('wharf_caravan_guild', 8, 'Diagnosed labor and supply crises across Timberland, Fell, and Grayrock.'),
                rew_item('sealing_wax', 'guild_factor_stamp', 'Wharf & Caravan Guild Transit Stamp'),
            ],
        },
        {
            'id': 'wharf_act2_stone',
            'title': 'Act II: The Weight of Stone',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Rescue quarry workers after a House Greatly timber collapse, expose a 20% toll-skimming ring, and prepare for the Joint Labor Compact summit.',
            'objectives': [
                obj_poi('g2_1_quarry', '2.1 The Quarry Collapse (Greatly): Search The Shored Quarry Collapse to rescue trapped laborers and find the timber-tax writ.', 'poi searched', 'poi_quarry_collapse_site'),
                obj_talk('g2_1_greatly', '2.1 The Quarry Collapse (Greatly): Confront Julian Greatly with the punitive civic timber-tax.', 'rm_julian_greatly', ['g2_1_quarry']),
                obj_poi('g2_2_toll', '2.2 The Corrupt Tollbooth: Search The Sand-Strider Toll Post to uncover crooked guards skimming 20% in "House fees".', 'poi searched', 'poi_canyon_tollbooth', ['g2_1_greatly']),
                obj_talk('g2_3_summit', '2.3 The Guild Summit: Report to Harbourmaster Dagny Rustcot before the Four Houses\' Joint Labor Compact vote.', 'rm_dagny_rustcot', ['g2_2_toll']),
            ],
            'rewards': [
                rew_standing('wharf_caravan_guild', 10, 'Exposed the toll-skimming ring stoking hatred between workers and Houses.'),
                rew_deed('Rescued trapped limestone quarry workers and uncovered the crooked 20% toll-skimming ring.'),
            ],
        },
        {
            'id': 'wharf_act3_ledger',
            'title': 'Act III: Solving the Impossible Ledger',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Solve all four Great Houses\' underlying bottlenecks—coal blockade, rigged timber-tax, yeast trade route, and delta river-raiders—to unlock the Golden Middle.',
            'objectives': [
                obj_poi('g3_fell_road', 'House Fell Bottleneck: Examine The Torn Supply Sled on the mountain coal road to flush out the blockade.', 'poi examined', 'poi_slate_tarn_sled'),
                obj_foe('g3_fell_clear', 'House Fell Bottleneck: Defeat the corrupt Watch toll-captain and coal-road brigands.', 'corrupt_toll_captain', ['g3_fell_road']),
                obj_talk('g3_greatly_tax', 'House Greatly Bottleneck: Audit and repeal the rigged timber-tax with Treasurer Karin Stanmore.', 'rm_karin_stanmore'),
                obj_poi('g3_grayrock_spice', 'House Grayrock Bottleneck: Search The Dune-Buried Spice Amphora in the southern Red Waste for alternative brewing yeast & spice.', 'poi searched', 'poi_red_south_cache'),
                obj_poi('g3_timb_delta', 'House Timberland Bottleneck: Examine The Half-Sunk Lantern Skiff in the Sallow Fens delta to locate the river-raiders.', 'poi examined', 'poi_fenshore_skiff'),
                obj_foe('g3_timb_clear', 'House Timberland Bottleneck: Drive off the Swamp Delta river-raiders.', 'delta_river_raiders', ['g3_timb_delta']),
            ],
            'rewards': [
                rew_standing('wharf_caravan_guild', 10, 'Solved all four Great Houses\' economic bottlenecks across the realm.'),
                rew_standing('house_fell', 5, 'Cleared the mountain coal road for House Fell.'),
                rew_standing('house_greatly', 5, 'Restored House Greatly\'s quarry safety budget.'),
                rew_standing('house_grayrock', 5, 'Secured desert yeast and spice routes for House Grayrock.'),
                rew_standing('house_mossgrave', 5, 'Broke the swamp river-raiders bleeding House Timberland.'),
            ],
        },
        {
            'id': 'wharf_act4_charter',
            'title': 'Act IV: The Great Charter',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Stop Syndicate agitators from burning a Timberland warehouse, then cast the Wharf & Caravan Guild\'s deciding vote on the Labor Compact.',
            'objectives': [
                obj_poi('g4_1_night', '4.1 The Night Before the Vote: Rush to The Sump Cellar Pits to intercept Syndicate warehouse arsonists.', 'poi examined', 'poi_sump_fighting_pits'),
                obj_foe('g4_1_stop', '4.1 The Night Before the Vote: Defeat the Syndicate agitators before the vote turns bloody.', 'syndicate_agitators', ['g4_1_night']),
                obj_talk('g4_2_vote', '4.2 The Labor Compact Vote: Cast the deciding vote with Dagny Rustcot (Golden Middle), Bram Ironback (Workers\' Triumph), OR Ambrose Greatly (Iron Yoke).', ['rm_dagny_rustcot', 'rm_union_leader_bram', 'rm_ambrose_greatly'], ['g4_1_stop']),
            ],
            'rewards': [
                rew_standing('wharf_caravan_guild', 10, 'Mediated the Great Labor Compact at the Ridgemere Guildhall.'),
                rew_item('gold_tail_ring', 'guild_charter_ring', 'Gold Charter Ring of the Wharf & Caravan Guild'),
                rew_deed('Mediated the historic Labor Compact between Ridgemere\'s workers and the Four Great Houses.'),
                rew_remember('ridgemere_labor_compact', 'signed', scope='realm'),
            ],
        },
        {
            'id': 'wharf_side_exotic',
            'title': 'Trade Contract: The Exotic Shipment',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Carry fragile, pungent luxury perfume vials from the Red Waste oasis back to Lady Maren Grayrock intact.',
            'objectives': [
                obj_poi('ex_oasis', 'Search The Shaded Willow Oasis in the Red Waste to collect the packed perfume crate.', 'poi searched', 'poi_red_north_oasis'),
                obj_talk('ex_deliver', 'Deliver the unbroken exotic perfume vials to Lady Maren Grayrock at Grayrock Hall.', 'rm_maren_grayrock_', ['ex_oasis']),
            ],
            'rewards': [
                rew_standing('wharf_caravan_guild', 5, 'Delivered the fragile desert perfume shipment intact.'),
                rew_standing('house_grayrock', 4, 'Supplied Lady Maren Grayrock with rare desert scents.'),
            ],
        },
        {
            'id': 'wharf_side_iron_paw',
            'title': 'Trade Contract: The Wreck of the Iron-Paw',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Salvage lost Timberland barge cargo along the wet coast before scavengers strip the wreck clean.',
            'objectives': [
                obj_poi('ip_wreck', 'Search Wreck of the Alder Wren to salvage the Iron-Paw\'s watertight manifest box.', 'poi searched', 'poi_alder_wren_wreck'),
                obj_talk('ip_return', 'Return the salvaged cargo tallies to Wenna Timberland.', 'rm_wenna_mossgrave', ['ip_wreck']),
            ],
            'rewards': [
                rew_standing('wharf_caravan_guild', 5, 'Salvaged sunken Timberland shipping cargo.'),
                rew_standing('house_mossgrave', 4, 'Recovered lost barge manifests for House Timberland.'),
            ],
        },
        {
            'id': 'wharf_side_disruptions',
            'title': 'Trade Contract: Market Disruptions',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Stabilize grain and salt shortfalls between Sunfields and Ridgemere Commons after autumn storms.',
            'objectives': [
                obj_talk('md_sun', 'Confirm outbound grain wagons with Road-Factor Maren Sunfield.', 'rm_factor_maren_sunfield'),
                obj_talk('md_commons', 'Balance the Commons salt-and-grain stalls with Orla Rainworth.', 'rm_orla_rainworth', ['md_sun']),
            ],
            'rewards': [rew_standing('wharf_caravan_guild', 5, 'Stabilized regional food and salt shortages.')],
        },
    ]

    triggers = [
        trigger_on('tg_start_act1', 'conversation', {'target': 'rm_dagny_rustcot'}, cond_sw('act1', False), [
            act_turn_on('act1'),
            eff_quest_start('wharf_act1_roads'),
            eff_tell('Harbourmaster Dagny Rustcot slams the wharf shutter. "Timberland\'s dockers just struck, Fell\'s iron road is bleeding, and Grayrock\'s farms are blighted. Start by hearing Bram Ironback and Wenna Timberland."'),
        ]),
        trigger_on('tg_start_act2', 'quest completed', {'detail': 'wharf_act1_roads'}, cond_sw('act2', False), [
            act_turn_on('act2'),
            eff_quest_start('wharf_act2_stone'),
            eff_tell('Word just arrived from the Greenholt lime quarry—House Greatly\'s timbering collapsed on a crew! Ride to the quarry and uncover why every House is stretched to breaking.'),
        ]),
        trigger_on('tg_start_act3', 'quest completed', {'detail': 'wharf_act2_stone'}, cond_sw('act3', False), [
            act_turn_on('act3'),
            eff_quest_start('wharf_act3_ledger'),
            eff_tell('The Four Houses are calling a Joint Labor Compact vote! Solve all four Houses\' root bottlenecks across the map so they can grant fair workers\' rights without bankrupting Ridgemere.'),
        ]),
        trigger_on('tg_coal_blockade', 'poi examined', {'target': 'poi_slate_tarn_sled'}, cond_all(cond_sw('act3', True), cond_sw('coal_blockade', False)), [
            act_turn_on('coal_blockade'),
            eff_foe('corrupt_toll_captain', 'Corrupt Coal-Road Toll Captain', 'w_ridgemere_4_1', 120, 120, 'tough', 2, 'A bribed Watch toll-captain and brigands blocking House Fell\'s mountain coal wagons.'),
            eff_tell('The crooked toll-captain draws steel beside the overturned coal sled—clear the blockade for House Fell!'),
        ]),
        trigger_on('tg_river_raiders', 'poi examined', {'target': 'poi_fenshore_skiff'}, cond_all(cond_sw('act3', True), cond_sw('river_raiders', False)), [
            act_turn_on('river_raiders'),
            eff_foe('delta_river_raiders', 'Swamp Delta River-Raiders', 'w_ridgemere_3_13', 120, 120, 'tough', 2, 'Skiff-borne river pirates bleeding House Timberland\'s coastal cargo.'),
            eff_tell('River-raiders pole out of the reeds with grappling hooks—break them to slash Timberland\'s shipping losses!'),
        ]),
        trigger_on('tg_start_act4', 'quest completed', {'detail': 'wharf_act3_ledger'}, cond_sw('act4', False), [
            act_turn_on('act4'),
            eff_quest_start('wharf_act4_charter'),
            eff_tell('All four bottlenecks are broken—but Sump Syndicate agitators are whipping radicalized dockers toward a Timberland warehouse tonight! Stop them before the Labor Compact vote!'),
        ]),
        trigger_on('tg_riot', 'poi examined', {'target': 'poi_sump_fighting_pits'}, cond_all(cond_sw('act4', True), cond_sw('riot_sprung', False)), [
            act_turn_on('riot_sprung'),
            eff_foe('syndicate_agitators', 'Syndicate Warehouse Agitators', 'w_ridgemere_0_1', 122, 128, 'fierce', 3, 'Paid Syndicate arsonists trying to turn the pre-vote strike into a bloody massacre.'),
            eff_tell('Syndicate agitators brandish pitch-torches near the wharf alleys—stop them before they burn a Timberland warehouse!'),
        ]),
        trigger_on('tg_riot_done', 'foe defeated', {'target': 'syndicate_agitators'}, cond_all(cond_sw('act4', True), cond_sw('riot_stopped', False)), [
            act_turn_on('riot_stopped'),
            eff_journal('The warehouse is saved! Cast the Guild\'s deciding vote: Dagny Rustcot (Golden Middle), Bram Ironback (Workers\' Triumph), or Ambrose Greatly (Iron Yoke).'),
        ]),
        trigger_on('tg_vote_middle', 'conversation', {'target': 'rm_dagny_rustcot'}, cond_all(cond_sw('riot_stopped', True), cond_sw('vote_cast', False)), [
            act_turn_on('vote_cast'),
            eff_reward(rew_title('Broker of the Golden Charter')),
            eff_reward(rew_remember('labor_compact_outcome', 'golden_middle', scope='realm')),
            eff_tell('Outcome — The Golden Middle: Because you solved every House\'s root crisis, the Ridgemere Labor Charter passes unanimously! Workers win fair hours and safety while trade booms.'),
        ]),
        trigger_on('tg_vote_workers', 'conversation', {'target': 'rm_union_leader_bram'}, cond_all(cond_sw('riot_stopped', True), cond_sw('vote_cast', False)), [
            act_turn_on('vote_cast'),
            eff_reward(rew_title('Champion of the Dockworkers')),
            eff_reward(rew_remember('labor_compact_outcome', 'workers_triumph', scope='realm')),
            eff_tell('Outcome — The Workers\' Triumph: You threw the Guild\'s weight behind Bram Ironback\'s unions! Laborers win sweeping rights across the realm, though two Houses tighten their belts.'),
        ]),
        trigger_on('tg_vote_yoke', 'conversation', {'target': 'rm_ambrose_greatly'}, cond_all(cond_sw('riot_stopped', True), cond_sw('vote_cast', False)), [
            act_turn_on('vote_cast'),
            eff_reward(rew_title('Factor of the Iron Yoke')),
            eff_reward(rew_standing('house_greatly', 8, 'Backed the Four Houses\' hardline labor terms.')),
            eff_reward(rew_remember('labor_compact_outcome', 'iron_yoke', scope='realm')),
            eff_tell('Outcome — The Iron Yoke: You sided with the Great Houses to break the strikes. Cargo moves with ruthless efficiency, though bitter laborers begin drifting toward the Sump.'),
        ]),
        # Sidequests
        trigger_on('tg_side_exotic', 'conversation', {'target': 'rm_septimus_plankmarsh'}, cond_sw('side_exotic', False), [
            act_turn_on('side_exotic'),
            eff_quest_start('wharf_side_exotic'),
            eff_tell('Septimus Plankmarsh plugs his nose. "Lady Maren Grayrock ordered pungent desert perfume waiting at the Shaded Willow Oasis. Haul it back unbroken!"'),
        ]),
        trigger_on('tg_side_wreck', 'conversation', {'target': 'rm_theodora_ropemarsh'}, cond_sw('side_wreck', False), [
            act_turn_on('side_wreck'),
            eff_quest_start('wharf_side_iron_paw'),
            eff_tell('Theodora Ropemarsh points down the Sound. "The Timberland barge Iron-Paw went down near the Wreck of the Alder Wren. Salvage her cargo tallies before scavengers pick her clean."'),
        ]),
        trigger_on('tg_side_market', 'conversation', {'target': 'rmx_grete_dunn'}, cond_sw('side_market', False), [
            act_turn_on('side_market'),
            eff_quest_start('wharf_side_disruptions'),
            eff_tell('Grete Dunn taps a rain-streaked ledger. "Storms left Sunfields and the Commons short on grain and salt. Coordinate Maren Sunfield and Orla Rainworth to steady prices."'),
        ]),
    ]

    def wharf_to_vote(who: str) -> list[dict]:
        return [
            {'id': 'e1', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_dagny_rustcot', 'cell': 'rm_the_harbourmaster_s_office'},
            {'id': 'e2', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_union_leader_bram', 'cell': 'rm_the_harbourmaster_s_office'},
            {'id': 'e3', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_wenna_mossgrave', 'cell': 'w_ridgemere_1_2'},
            {'id': 'e4', 'kind': 'poi examined', 'day': 1, 'actor': who, 'target': 'poi_kestrel_mine_shrine', 'cell': 'w_ridgemere_8_2'},
            {'id': 'e5', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_corwin_fell_', 'cell': 'rm_fellhall'},
            {'id': 'e6', 'kind': 'poi smelled', 'day': 1, 'actor': who, 'target': 'poi_sunfields_apiary', 'cell': 'w_ridgemere_7_14'},
            {'id': 'e7', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_tobias_grayrock_', 'cell': 'rm_grayrock_hall'},
            {'id': 'e8', 'kind': 'poi searched', 'day': 2, 'actor': who, 'target': 'poi_quarry_collapse_site', 'cell': 'w_ridgemere_6_3'},
            {'id': 'e9', 'kind': 'conversation', 'day': 2, 'actor': who, 'target': 'rm_julian_greatly', 'cell': 'rm_the_greatly_yard'},
            {'id': 'e10', 'kind': 'poi searched', 'day': 2, 'actor': who, 'target': 'poi_canyon_tollbooth', 'cell': 'w_ridgemere_10_11'},
            {'id': 'e11', 'kind': 'conversation', 'day': 2, 'actor': who, 'target': 'rm_dagny_rustcot', 'cell': 'rm_the_harbourmaster_s_office'},
            {'id': 'e12', 'kind': 'poi examined', 'day': 3, 'actor': who, 'target': 'poi_slate_tarn_sled', 'cell': 'w_ridgemere_4_1'},
            {'id': 'e13', 'kind': 'foe defeated', 'day': 3, 'actor': who, 'target': 'corrupt_toll_captain', 'cell': 'w_ridgemere_4_1'},
            {'id': 'e14', 'kind': 'conversation', 'day': 3, 'actor': who, 'target': 'rm_karin_stanmore', 'cell': 'r2_the_administrative_wing'},
            {'id': 'e15', 'kind': 'poi searched', 'day': 3, 'actor': who, 'target': 'poi_red_south_cache', 'cell': 'w_ridgemere_13_15'},
            {'id': 'e16', 'kind': 'poi examined', 'day': 3, 'actor': who, 'target': 'poi_fenshore_skiff', 'cell': 'w_ridgemere_3_13'},
            {'id': 'e17', 'kind': 'foe defeated', 'day': 3, 'actor': who, 'target': 'delta_river_raiders', 'cell': 'w_ridgemere_3_13'},
            {'id': 'e18', 'kind': 'poi examined', 'day': 4, 'actor': who, 'target': 'poi_sump_fighting_pits', 'cell': 'w_ridgemere_0_1'},
            {'id': 'e19', 'kind': 'foe defeated', 'day': 4, 'actor': who, 'target': 'syndicate_agitators', 'cell': 'w_ridgemere_0_1'},
        ]

    tests = [
        {
            'name': 'Wharf Guild Path 1: Golden Middle + all 3 trade sidequests',
            'cohort': ['player-wg1'],
            'expect': ['open'],
            'events': wharf_to_vote('player-wg1')
            + [
                {'id': 'e20', 'kind': 'conversation', 'day': 4, 'actor': 'player-wg1', 'target': 'rm_dagny_rustcot', 'cell': 'rm_the_harbourmaster_s_office'},
                {'id': 'e21', 'kind': 'conversation', 'day': 5, 'actor': 'player-wg1', 'target': 'rm_septimus_plankmarsh', 'cell': 'rm_the_harbourmaster_s_office'},
                {'id': 'e22', 'kind': 'poi searched', 'day': 5, 'actor': 'player-wg1', 'target': 'poi_red_north_oasis', 'cell': 'w_ridgemere_13_7'},
                {'id': 'e23', 'kind': 'conversation', 'day': 5, 'actor': 'player-wg1', 'target': 'rm_maren_grayrock_', 'cell': 'rm_grayrock_hall'},
                {'id': 'e24', 'kind': 'conversation', 'day': 5, 'actor': 'player-wg1', 'target': 'rm_theodora_ropemarsh', 'cell': 'rm_the_harbourmaster_s_office'},
                {'id': 'e25', 'kind': 'poi searched', 'day': 5, 'actor': 'player-wg1', 'target': 'poi_alder_wren_wreck', 'cell': 'w_ridgemere_1_4'},
                {'id': 'e26', 'kind': 'conversation', 'day': 5, 'actor': 'player-wg1', 'target': 'rm_wenna_mossgrave', 'cell': 'w_ridgemere_1_2'},
                {'id': 'e27', 'kind': 'conversation', 'day': 5, 'actor': 'player-wg1', 'target': 'rmx_grete_dunn', 'cell': 'rm_the_harbourmaster_s_office'},
                {'id': 'e28', 'kind': 'conversation', 'day': 5, 'actor': 'player-wg1', 'target': 'rm_factor_maren_sunfield', 'cell': 'w_ridgemere_7_12'},
                {'id': 'e29', 'kind': 'conversation', 'day': 5, 'actor': 'player-wg1', 'target': 'rm_orla_rainworth', 'cell': 'w_ridgemere_1_1'},
            ],
            'expectQuests': {
                'wharf_act4_charter': {'player-wg1': 'done'},
                'wharf_side_exotic': {'player-wg1': 'done'},
                'wharf_side_iron_paw': {'player-wg1': 'done'},
                'wharf_side_disruptions': {'player-wg1': 'done'},
            },
        },
        {
            'name': 'Wharf Guild Path 2: Workers\' Triumph',
            'cohort': ['player-wg2'],
            'expect': ['open'],
            'events': wharf_to_vote('player-wg2')
            + [{'id': 'e20', 'kind': 'conversation', 'day': 4, 'actor': 'player-wg2', 'target': 'rm_union_leader_bram', 'cell': 'rm_the_harbourmaster_s_office'}],
            'expectQuests': {'wharf_act4_charter': {'player-wg2': 'done'}},
        },
        {
            'name': 'Wharf Guild Path 3: Iron Yoke',
            'cohort': ['player-wg3'],
            'expect': ['open'],
            'events': wharf_to_vote('player-wg3')
            + [{'id': 'e20', 'kind': 'conversation', 'day': 4, 'actor': 'player-wg3', 'target': 'rm_ambrose_greatly', 'cell': 'rm_greatly_house'}],
            'expectQuests': {'wharf_act4_charter': {'player-wg3': 'done'}},
        },
    ]

    make_program(
        'camp-wharf-guild',
        'Wharf & Caravan Guild Campaign: The Great Charter',
        'cwg',
        'Speak with Harbourmaster Dagny Rustcot at the Timberland Wharf Office to begin the Wharf & Caravan Guild campaign.',
        variables,
        quests,
        triggers,
        tests,
    )


if __name__ == '__main__':
    build_wildwood_trackers()
    build_wharf_guild()
