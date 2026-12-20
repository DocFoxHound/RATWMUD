#!/usr/bin/env python3
"""Generate & validate Campaigns 3 (The Warden Order) and 4 (The Sump Syndicate)."""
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


def build_warden_order() -> None:
    variables = [
        var_switch('act1', 'Started Warden Act I: The Quiet Disappearances.'),
        var_switch('act2', 'Started Warden Act II: Night Movements.'),
        var_switch('killbox_sprung', 'Royal Paw\'s anti-Warden kill-box triggered at Highmere.', scope='story'),
        var_switch('act3', 'Started Warden Act III: Keys to the Dungeon.'),
        var_switch('wharf_gang_sprung', 'Rival wharf enforcers confronted for Syndicate deal.', scope='story'),
        var_switch('act4', 'Started Warden Act IV: The Black-and-Silver Reckoning.'),
        var_switch('dilemma_chosen', 'Chose Path A (Rescue Pups) or Path B (Confront King & Paw).'),
        var_switch('palace_battle', 'Royal Paw\'s anti-Warden guard ring mobilized.', scope='story'),
        var_switch('side_maverick', 'Started The Maverick\'s Wake sidequest.'),
        var_switch('side_census', 'Started Warden Census Audits sidequest.'),
        var_switch('side_logistics', 'Started Chapter Logistics sidequest.'),
    ]

    quests = [
        {
            'id': 'warden_act1_disappearances',
            'title': 'Act I: The Quiet Disappearances',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Reported Quickened births have suddenly dropped. Work with Ridgemere\'s seemingly helpful Royal Paw, inspect a scorched hearth, and raid a Sump swamp cache.',
            'objectives': [
                obj_talk('w1_1_paw', '1.1 The Helpful Bureaucrat: Meet Ridgemere\'s Royal Paw Cedric Rook in the Administrative Wing for missing-wolf census files.', 'rmx_cedric_rook'),
                obj_poi('w1_2_hearth', '1.2 The Ash-Stained Hearth: Smell The Ditch-Buried Bell Clapper in Sunfields to find scorched wood and melted iron.', 'poi smelled', 'poi_sunfields_clapper_cache', ['w1_1_paw']),
                obj_poi('w1_3_swamp', '1.3 The False Trail: Search The Bog-Oak Strongbox on the swamp edge to raid the Syndicate drop.', 'poi searched', 'poi_se_fen_cache', ['w1_2_hearth']),
                obj_talk('w1_3_fence', '1.3 The False Trail: Interrogate Verrick Coalwhisker—learning a masked royal-carriage client hired the abduction.', 'rm_sump_broker_verrick', ['w1_3_swamp']),
            ],
            'rewards': [
                rew_standing('warden_order', 8, 'Uncovered the masked royal-carriage trail behind the vanished Quickened pups.'),
                rew_item('scent_locket', 'warden_ash_phial', 'Whitefang Ozone & Ash Tracking Phial'),
            ],
        },
        {
            'id': 'warden_act2_night_movements',
            'title': 'Act II: Night Movements',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Partner with a trustworthy Watch sergeant for night stakeouts, intercept a sedated-pup wagon stamped with a Palace seal, and survive the Royal Paw\'s trap.',
            'objectives': [
                obj_talk('w2_1_watch', '2.1 The Midnight Wagons: Request discreet road-stakeout aid from Watch Sergeant Bettany Nailley at Ridgemere Keep.', 'rm_bettany_nailley'),
                obj_poi('w2_1_road', '2.1 The Midnight Wagons: Examine The Bleached Caravan Ribs along the southern approach for midnight wheel-ruts.', 'poi examined', 'poi_ochre_caravan_ribs', ['w2_1_watch']),
                obj_poi('w2_2_sedative', '2.2 The Scent of Sedative: Smell The Overturned Lime Cart to uncover sedated pups and a Palace Logistics Seal.', 'poi smelled', 'poi_lime_cart', ['w2_1_road']),
                obj_talk('w2_3_confront', '2.3 The Vanishing Act: Bring the Palace Logistics Seal to Royal Paw Cedric Rook in the Administrative Wing.', 'rmx_cedric_rook', ['w2_2_sedative']),
                obj_poi('w2_3_trap', '2.3 The Vanishing Act: Investigate the "rogue noble" lead at The Highmere Hermitage in the mountains.', 'poi discovered', 'poi_highmere_hermitage', ['w2_3_confront']),
                obj_foe('w2_3_survive', '2.3 The Vanishing Act: Survive and defeat the Royal Paw\'s anti-Warden crossbow kill-box at Highmere.', 'paw_crossbow_killbox', ['w2_3_trap']),
            ],
            'rewards': [
                rew_standing('warden_order', 10, 'Survived the Royal Paw\'s kill-box and unmasked him as the mastermind.'),
                rew_deed('Survived an anti-Warden siege-crossbow ambush at Highmere and exposed Royal Paw Cedric Rook.'),
            ],
        },
        {
            'id': 'warden_act3_dungeon_keys',
            'title': 'Act III: Keys to the Dungeon',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Strike a bitter bargain with the Sump Syndicate, pay their price in three shady jobs, and infiltrate the hidden dungeon beneath Ridgemere Palace.',
            'objectives': [
                obj_talk('w3_1_bargain', '3.1 The Unlikely Bargain: Meet Syndicate lock-picker Kestrel Cinderpaw at The Knucklebones for Palace sewer blueprints.', 'rm_sump_lieutenant_kestrel'),
                obj_poi('w3_2_wharf', '3.2 Price I: Enter The Sump Cellar Pits to flush out the rival gang enforcers muscling in on the Wharf.', 'poi examined', 'poi_sump_fighting_pits', ['w3_1_bargain']),
                obj_foe('w3_2_gang', '3.2 Price I: Defeat the rival wharf enforcers.', 'wharf_rival_enforcers', ['w3_2_wharf']),
                obj_poi('w3_2_magistrate', '3.2 Price II: Search The Heights Bell-Step to lift the corrupt magistrate\'s blackmail ledger bloodlessly.', 'poi searched', 'poi_heights_bell_step', ['w3_1_bargain']),
                obj_poi('w3_2_contraband', '3.2 Price III: Examine The Smugglers\' Sea-Cave and look the other way while the Syndicate slips past.', 'poi examined', 'poi_sea_cave_cove', ['w3_1_bargain']),
                obj_poi('w3_3_undercroft', '3.3 Beneath the Throne: Search The Palace Undercroft Grate to discover the conditioned Quickened pups below.', 'poi searched', 'poi_palace_undercroft_grate', ['w3_2_gang', 'w3_2_magistrate', 'w3_2_contraband']),
            ],
            'rewards': [
                rew_standing('warden_order', 10, 'Breached the Palace undercroft and located the captive Quickened pups.'),
                rew_standing('sump_syndicate', 5, 'Paid the Syndicate\'s price for the Palace sewer blueprints.'),
            ],
        },
        {
            'id': 'warden_act4_reckoning',
            'title': 'Act IV: The Black-and-Silver Reckoning',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Make the Warden\'s Dilemma—rescue the captive pups first OR storm the Throne Room to save the King—then crush the Royal Paw\'s anti-Warden guard.',
            'objectives': [
                obj_poi('w4_1_choice_pups_or_king', '4.1 The Warden\'s Dilemma: Smell/enter The Palace Undercroft Grate (Path A: Rescue Pups First) OR speak to Prince Alden in the Antechamber (Path B: Save the Throne First).', 'poi smelled', 'poi_palace_undercroft_grate'),
                obj_foe('w4_2_battle', '4.2 The Battle of the Palace: Defeat the Royal Paw\'s anti-Warden guard ring and alchemical fire-throwers.', 'royal_paw_ring'),
                obj_talk('w4_2_marshal', '4.2 Reckoning Complete: Report the fall of the Royal Paw\'s conspiracy to Marshal Aldric Frosthem at Whitefang.', 'rm_warden_marshal', ['w4_2_battle']),
            ],
            'rewards': [
                rew_standing('warden_order', 10, 'Ended the Royal Paw\'s Quickened-pup conspiracy in Ridgemere.'),
                rew_item('warden_cloak', 'warden_reckoning_cloak', 'Silver-Hemmed Cloak of the Reckoning'),
                rew_deed('Broke Royal Paw Cedric Rook\'s Palace conspiracy and settled the Black-and-Silver Reckoning.'),
                rew_remember('warden_palace_reckoning', 'resolved', scope='realm'),
            ],
        },
        {
            'id': 'warden_side_maverick_wake',
            'title': 'Chapter Duty: The Maverick\'s Wake',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'A terrified newly Quickened wolf accidentally collapsed an Ochre mine shaft. Track them down and decide how to bring them in.',
            'objectives': [
                obj_poi('mw_adit', 'Use Smell inside The Abandoned Copper Adit in Ochre Canyon to locate the panicked Maverick.', 'poi smelled', 'poi_ochre_copper_adit'),
                obj_talk('mw_report', 'Bring them in peacefully via Marshal Aldric Frosthem OR file a harsh threat report with Gorm Plankgate.', ['rm_warden_marshal', 'rm_gorm_plankgate'], ['mw_adit']),
            ],
            'rewards': [rew_standing('warden_order', 6, 'Handled the Ochre Canyon Maverick incident.')],
        },
        {
            'id': 'warden_side_census_audits',
            'title': 'Chapter Duty: Census Audits',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Verify suspected Quickened bloodlines in outlying settlements while calming locals who fear the black-and-silver cloak.',
            'objectives': [
                obj_poi('ca_orchard', 'Examine The Walled Apple Orchard outside Northgate to inspect old parish records.', 'poi examined', 'poi_northgate_orchard'),
                obj_talk('ca_sunfield', 'Speak calmly with Maren Sunfield to complete the bloodline census without sparking panic.', 'rm_factor_maren_sunfield', ['ca_orchard']),
            ],
            'rewards': [rew_standing('warden_order', 5, 'Completed outlying Quickened bloodline census audits.')],
        },
        {
            'id': 'warden_side_chapter_logistics',
            'title': 'Chapter Duty: Chapter Logistics',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Recover rare alchemical supplies and ancient texts from a snowbound sled and deliver them up to Whitefang Outpost.',
            'objectives': [
                obj_poi('cl_sled', 'Search The Avalanche Mail-Sled in the northwest Whitefangs to salvage the Order\'s alchemical chest.', 'poi searched', 'poi_nw_avalanche_sled'),
                obj_talk('cl_marshal', 'Deliver the salvaged alchemical chest to Marshal Aldric Frosthem at Whitefang Outpost.', 'rm_warden_marshal', ['cl_sled']),
            ],
            'rewards': [rew_standing('warden_order', 5, 'Delivered critical alchemical supplies up to Whitefang Outpost.')],
        },
    ]

    # Note: Let's make Act IV objective 4.1 complete smoothly via EITHER Path A (undercroft smell) OR Path B (talking to King Gunnar)
    # using objective.complete on Path B!
    triggers = [
        trigger_on('two_start_act1', 'conversation', {'target': 'rm_warden_marshal'}, cond_sw('act1', False), [
            act_turn_on('act1'),
            eff_quest_start('warden_act1_disappearances'),
            eff_ping('r2_the_administrative_wing', 20, 12, 'Royal Paw Cedric Rook'),
            eff_tell('Marshal Aldric Frosthem folds a crisp census sheet. "Quickened birth reports across Ridgemere fell to zero this quarter. Meet Royal Paw Cedric Rook in the Administrative Wing—he offered full records."'),
        ]),
        trigger_on('two_start_act2', 'quest completed', {'detail': 'warden_act1_disappearances'}, cond_sw('act2', False), [
            act_turn_on('act2'),
            eff_quest_start('warden_act2_night_movements'),
            eff_tell('The Sump Syndicate wasn\'t keeping the pup—a masked client in a royal carriage hired them! Bypass the Royal Paw and enlist Watch Sergeant Bettany Nailley for night road stakeouts.'),
        ]),
        trigger_on('two_killbox', 'poi discovered', {'target': 'poi_highmere_hermitage'}, cond_all(cond_sw('act2', True), cond_sw('killbox_sprung', False)), [
            act_turn_on('killbox_sprung'),
            eff_foe('paw_crossbow_killbox', 'Anti-Warden Crossbow Ambush', 'w_ridgemere_6_1', 120, 120, 'fierce', 3, 'Unbadged mercenaries armed with heavy siege crossbows and lamp oil—a kill-box set by the Royal Paw.'),
            eff_tell('Lamp oil splashes across the Highmere stones as heavy crossbows snap from the ridge! Cedric Rook sent you straight into an anti-Warden kill-box—he is the mastermind!'),
        ]),
        trigger_on('two_start_act3', 'quest completed', {'detail': 'warden_act2_night_movements'}, cond_sw('act3', False), [
            act_turn_on('act3'),
            eff_quest_start('warden_act3_dungeon_keys'),
            eff_tell('The Royal Paw has locked down Ridgemere Palace with corrupted guards. Swallow Warden pride and strike a bargain with Kestrel Cinderpaw at The Knucklebones for the secret undercroft tunnels.'),
        ]),
        trigger_on('two_wharf_gang', 'poi examined', {'target': 'poi_sump_fighting_pits'}, cond_all(cond_sw('act3', True), cond_sw('wharf_gang_sprung', False)), [
            act_turn_on('wharf_gang_sprung'),
            eff_foe('wharf_rival_enforcers', 'Rival Wharf Enforcers', 'w_ridgemere_0_1', 122, 126, 'tough', 2, 'Outside muscle muscling in on Sump Syndicate piers.'),
            eff_tell('Rival gang enforcers step out of the Sump shadows—clear them to pay the first third of the Syndicate\'s price.'),
        ]),
        trigger_on('two_start_act4', 'quest completed', {'detail': 'warden_act3_dungeon_keys'}, cond_sw('act4', False), [
            act_turn_on('act4'),
            eff_quest_start('warden_act4_reckoning'),
            eff_tell('ALARMS RING THROUGH THE PALACE! Over a dozen terrified Quickened pups are caged beneath the floor while the Royal Paw moves against the Throne! Choose: Smell The Palace Undercroft Grate (Rescue Pups First) OR rush to Prince Alden in the Antechamber (Save the Throne First)!'),
        ]),
        trigger_on('two_path_a_pups', 'poi smelled', {'target': 'poi_palace_undercroft_grate'}, cond_all(cond_sw('act4', True), cond_sw('dilemma_chosen', False)), [
            act_turn_on('dilemma_chosen'),
            act_turn_on('palace_battle'),
            eff_foe('royal_paw_ring', 'Royal Paw\'s Anti-Warden Guard', 'w_ridgemere_1_0', 120, 124, 'champion', 4, 'Royal Paw Cedric Rook\'s elite guard wielding alchemical fire and Warden-countering iron nets.'),
            eff_reward(rew_title('Shield of the Quickened')),
            eff_reward(rew_remember('warden_dilemma_path', 'rescued_pups', scope='realm')),
            eff_tell('Path A — Rescue the Pups First: You smash the holding locks and free every Fire Wolf, Telekinetic, and Seer pup! Above, the Royal Paw strikes the royal chamber—cut through his guard ring at the gates!'),
        ]),
        trigger_on('two_path_b_king', 'conversation', {'target': 'rm_crown_heir_alden'}, cond_all(cond_sw('act4', True), cond_sw('dilemma_chosen', False)), [
            act_turn_on('dilemma_chosen'),
            act_turn_on('palace_battle'),
            {'do': 'effect', 'effect': {'kind': 'objective.complete', 'quest': 'warden_act4_reckoning', 'objective': 'w4_1_choice_pups_or_king', 'player': '$actor'}},
            eff_foe('royal_paw_ring', 'Royal Paw\'s Anti-Warden Guard', 'w_ridgemere_1_0', 120, 124, 'champion', 4, 'Royal Paw Cedric Rook\'s elite guard wielding alchemical fire and Warden-countering iron nets.'),
            eff_reward(rew_title('Sword of the Black-and-Silver')),
            eff_reward(rew_standing('council_of_houses', 8, 'Exposed the Royal Paw directly to the Throne, halting the coup cleanly.')),
            eff_reward(rew_remember('warden_dilemma_path', 'saved_king', scope='realm')),
            eff_tell('Path B — Confront the Throne & Paw First: You burst into the Antechamber and win royal sanction! The Royal Paw\'s enforcers flee into the streets—intercept them at Northgate!'),
        ]),
        # Sidequests
        trigger_on('two_side_mav', 'conversation', {'target': 'rm_gorm_plankgate'}, cond_sw('side_maverick', False), [
            act_turn_on('side_maverick'),
            eff_quest_start('warden_side_maverick_wake'),
            eff_tell('Gorm Plankgate whispers behind his sleeve. "A terrified adult wolf just Quickened in the Ochre Copper Adit and brought down the timbering. Track their scent before locals lynch them."'),
        ]),
        trigger_on('two_side_cen', 'poi discovered', {'target': 'poi_warden_dispatch_board'}, cond_sw('side_census', False), [
            act_turn_on('side_census'),
            eff_quest_start('warden_side_census_audits'),
            eff_journal('Whitefang Dispatch Board: Verify suspected Quickened bloodlines at Northgate Orchard and Sunfields.'),
        ]),
        trigger_on('two_side_log', 'poi examined', {'target': 'poi_warden_dispatch_board'}, cond_sw('side_logistics', False), [
            act_turn_on('side_logistics'),
            eff_quest_start('warden_side_chapter_logistics'),
            eff_journal('Whitefang Dispatch Board: Salvage the Order\'s alchemical chest from The Avalanche Mail-Sled.'),
        ]),
    ]

    def warden_to_act4(who: str) -> list[dict]:
        return [
            {'id': 'e1', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_warden_marshal', 'cell': 'warden_outpost_hall'},
            {'id': 'e2', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rmx_cedric_rook', 'cell': 'r2_the_administrative_wing'},
            {'id': 'e3', 'kind': 'poi smelled', 'day': 1, 'actor': who, 'target': 'poi_sunfields_clapper_cache', 'cell': 'w_ridgemere_7_12'},
            {'id': 'e4', 'kind': 'poi searched', 'day': 1, 'actor': who, 'target': 'poi_se_fen_cache', 'cell': 'w_ridgemere_6_14'},
            {'id': 'e5', 'kind': 'conversation', 'day': 1, 'actor': who, 'target': 'rm_sump_broker_verrick', 'cell': 'r2_the_knucklebones'},
            {'id': 'e6', 'kind': 'conversation', 'day': 2, 'actor': who, 'target': 'rm_bettany_nailley', 'cell': 'r2_the_keep'},
            {'id': 'e7', 'kind': 'poi examined', 'day': 2, 'actor': who, 'target': 'poi_ochre_caravan_ribs', 'cell': 'w_ridgemere_11_9'},
            {'id': 'e8', 'kind': 'poi smelled', 'day': 2, 'actor': who, 'target': 'poi_lime_cart', 'cell': 'w_ridgemere_3_2'},
            {'id': 'e9', 'kind': 'conversation', 'day': 2, 'actor': who, 'target': 'rmx_cedric_rook', 'cell': 'r2_the_administrative_wing'},
            {'id': 'e10', 'kind': 'poi discovered', 'day': 2, 'actor': who, 'target': 'poi_highmere_hermitage', 'cell': 'w_ridgemere_6_1'},
            {'id': 'e11', 'kind': 'foe defeated', 'day': 2, 'actor': who, 'target': 'paw_crossbow_killbox', 'cell': 'w_ridgemere_6_1'},
            {'id': 'e12', 'kind': 'conversation', 'day': 3, 'actor': who, 'target': 'rm_sump_lieutenant_kestrel', 'cell': 'r2_the_knucklebones'},
            {'id': 'e13', 'kind': 'poi examined', 'day': 3, 'actor': who, 'target': 'poi_sump_fighting_pits', 'cell': 'w_ridgemere_0_1'},
            {'id': 'e14', 'kind': 'foe defeated', 'day': 3, 'actor': who, 'target': 'wharf_rival_enforcers', 'cell': 'w_ridgemere_0_1'},
            {'id': 'e15', 'kind': 'poi searched', 'day': 3, 'actor': who, 'target': 'poi_heights_bell_step', 'cell': 'w_ridgemere_1_1'},
            {'id': 'e16', 'kind': 'poi examined', 'day': 3, 'actor': who, 'target': 'poi_sea_cave_cove', 'cell': 'w_ridgemere_0_7'},
            {'id': 'e17', 'kind': 'poi searched', 'day': 3, 'actor': who, 'target': 'poi_palace_undercroft_grate', 'cell': 'r2_the_administrative_wing'},
        ]

    tests = [
        {
            'name': 'Warden Acts I-IV (Path A: Rescue Pups First) + all 3 Chapter Duties',
            'cohort': ['player-wo1'],
            'expect': ['open'],
            'events': warden_to_act4('player-wo1')
            + [
                {'id': 'e18', 'kind': 'poi smelled', 'day': 4, 'actor': 'player-wo1', 'target': 'poi_palace_undercroft_grate', 'cell': 'r2_the_administrative_wing'},
                {'id': 'e19', 'kind': 'foe defeated', 'day': 4, 'actor': 'player-wo1', 'target': 'royal_paw_ring', 'cell': 'w_ridgemere_1_0'},
                {'id': 'e20', 'kind': 'conversation', 'day': 4, 'actor': 'player-wo1', 'target': 'rm_warden_marshal', 'cell': 'warden_outpost_hall'},
                # 3 Sidequests
                {'id': 'e21', 'kind': 'conversation', 'day': 5, 'actor': 'player-wo1', 'target': 'rm_gorm_plankgate', 'cell': 'r2_the_keep'},
                {'id': 'e22', 'kind': 'poi smelled', 'day': 5, 'actor': 'player-wo1', 'target': 'poi_ochre_copper_adit', 'cell': 'w_ridgemere_11_11'},
                {'id': 'e23', 'kind': 'conversation', 'day': 5, 'actor': 'player-wo1', 'target': 'rm_warden_marshal', 'cell': 'warden_outpost_hall'},
                {'id': 'e24', 'kind': 'poi discovered', 'day': 5, 'actor': 'player-wo1', 'target': 'poi_warden_dispatch_board', 'cell': 'warden_outpost_hall'},
                {'id': 'e25', 'kind': 'poi examined', 'day': 5, 'actor': 'player-wo1', 'target': 'poi_northgate_orchard', 'cell': 'w_ridgemere_1_0'},
                {'id': 'e26', 'kind': 'conversation', 'day': 5, 'actor': 'player-wo1', 'target': 'rm_factor_maren_sunfield', 'cell': 'w_ridgemere_7_12'},
                {'id': 'e27', 'kind': 'poi examined', 'day': 5, 'actor': 'player-wo1', 'target': 'poi_warden_dispatch_board', 'cell': 'warden_outpost_hall'},
                {'id': 'e28', 'kind': 'poi searched', 'day': 5, 'actor': 'player-wo1', 'target': 'poi_nw_avalanche_sled', 'cell': 'w_ridgemere_5_0'},
                {'id': 'e29', 'kind': 'conversation', 'day': 5, 'actor': 'player-wo1', 'target': 'rm_warden_marshal', 'cell': 'warden_outpost_hall'},
            ],
            'expectQuests': {
                'warden_act4_reckoning': {'player-wo1': 'done'},
                'warden_side_maverick_wake': {'player-wo1': 'done'},
                'warden_side_census_audits': {'player-wo1': 'done'},
                'warden_side_chapter_logistics': {'player-wo1': 'done'},
            },
        },
        {
            'name': 'Warden Acts I-IV (Path B: Confront King & Paw First)',
            'cohort': ['player-wo2'],
            'expect': ['open'],
            'events': warden_to_act4('player-wo2')
            + [
                {'id': 'e18', 'kind': 'conversation', 'day': 4, 'actor': 'player-wo2', 'target': 'rm_crown_heir_alden', 'cell': 'r2_the_antechamber'},
                {'id': 'e19', 'kind': 'foe defeated', 'day': 4, 'actor': 'player-wo2', 'target': 'royal_paw_ring', 'cell': 'w_ridgemere_1_0'},
                {'id': 'e20', 'kind': 'conversation', 'day': 4, 'actor': 'player-wo2', 'target': 'rm_warden_marshal', 'cell': 'warden_outpost_hall'},
            ],
            'expectQuests': {'warden_act4_reckoning': {'player-wo2': 'done'}},
        },
    ]

    make_program(
        'camp-warden-order',
        'Warden Order Campaign: The Black-and-Silver Reckoning',
        'cwo',
        'Speak with Marshal Aldric Frosthem at Whitefang Warden Outpost to begin the Warden Order campaign.',
        variables,
        quests,
        triggers,
        tests,
    )


def build_sump_syndicate() -> None:
    variables = [
        var_switch('act1', 'Started Syndicate Act I: Dirt Under the Claws.'),
        var_switch('act2', 'Started Syndicate Act II: Expanding the Territory.'),
        var_switch('turf_foes', 'Independent regional smugglers confronted during hostile takeover.', scope='story'),
        var_switch('act3', 'Started Syndicate Act III: Dirty Work for Clean Paws.'),
        var_switch('act4', 'Started Syndicate Act IV: The Velvet Noose.'),
        var_switch('knives_sprung', 'Royal Paw\'s Night of Knives enforcers struck The Sump.', scope='story'),
        var_switch('side_fence', 'Started The Fence\'s Wishlist sidequest.'),
        var_switch('side_debt', 'Started Debt Collection sidequest.'),
        var_switch('side_pits', 'Started The Sump Fighting Pits sidequest.'),
        var_switch('pit_brawler_sprung', 'Pit brawler stepped into the Sump ring.', scope='story'),
    ]

    quests = [
        {
            'id': 'sump_act1_dirt',
            'title': 'Act I: Dirt Under the Claws',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Run street tax collections, buy a Watch patrol sergeant\'s badge, and settle a spice-merchant rivalry to prove your Syndicate instincts.',
            'objectives': [
                obj_poi('s1_1_ring', '1.1 Street Tax: Search The Heights Bell-Step to lift the snooty merchant\'s signet ring.', 'poi searched', 'poi_heights_bell_step'),
                obj_talk('s1_1_collect', '1.1 Street Tax: Collect protection coin (or quietly cut a loyal deal) with Commons merchant Orla Rainworth.', 'rm_orla_rainworth', ['s1_1_ring']),
                obj_talk('s1_2_badge', '1.2 Buying the Badge: Compromise Watch Sergeant Dagny Ropeley at Ridgemere Keep to secure patrol intel.', 'rm_dagny_ropeley', ['s1_1_collect']),
                obj_poi('s1_3_market', '1.3 Market Adjustment: Examine The Wharf & Caravan Dispatch Ledger to rough up or double-flip the spice rival.', 'poi examined', 'poi_hq_wharf_guild', ['s1_2_badge']),
                obj_talk('s1_3_boss', '1.3 Market Adjustment: Deliver your cut to Verrick Coalwhisker at The Knucklebones.', 'rm_sump_broker_verrick', ['s1_3_market']),
            ],
            'rewards': [
                rew_standing('sump_syndicate', 8, 'Proved your street-smarts and bought eyes inside the Watch.'),
                rew_item('key', 'sump_skeleton_key', 'Knucklebones Master Skeleton Key'),
            ],
        },
        {
            'id': 'sump_act2_territory',
            'title': 'Act II: Expanding the Territory',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Lead a Syndicate crew to take over an outlying town (Sunfields, Ochre Canyon, or Fenshore), crush independent smugglers, and face the Royal Paw\'s leash.',
            'objectives': [
                obj_poi('s2_1_turf', '2.1 Picking the Turf: Scout your expansion town — Sunfields Apiary (Trade), Ochre Rock-Shelter (Mining), OR Fenshore Skiff (Swamp).', 'poi searched', ['poi_sunfields_apiary', 'poi_ochre_canyon_camp', 'poi_fenshore_skiff']),
                obj_foe('s2_2_takeover', '2.2 Hostile Takeover: Drive out the independent local smuggler crew contesting your new turf.', 'rival_turf_crew', ['s2_1_turf']),
                obj_talk('s2_2_bribe', '2.2 Hostile Takeover: Grease the palms of the local contact (Maren Sunfield, Darek Ochre, OR Bailiff Korin Fen).', ['rm_factor_maren_sunfield', 'rm_caravan_darek_ochre', 'rm_bailiff_korin_fen'], ['s2_2_takeover']),
                obj_talk('s2_3_leash', '2.3 The Royal Paw\'s Leash: Answer Royal Paw Cedric Rook\'s summons in the Administrative Wing.', 'rmx_cedric_rook', ['s2_2_bribe']),
            ],
            'rewards': [
                rew_standing('sump_syndicate', 10, 'Established a permanent Syndicate chapter outside Ridgemere.'),
                rew_deed('Expanded the Sump Syndicate into the countryside and faced the Royal Paw\'s leash.'),
            ],
        },
        {
            'id': 'sump_act3_dirty_work',
            'title': 'Act III: Dirty Work for Clean Paws',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Survive the Royal Paw\'s darkest orders—including trafficking a Quickened pup—then flip the board with a three-stage blackmail heist against him.',
            'objectives': [
                obj_talk('s3_1_watch', '3.1 The Gaps in the Wall: Pressure Sergeant Bramwell into leaving deliberate gaps in night patrols.', 'rm_platoon_sgt_bramwell'),
                obj_talk('s3_1_guild', '3.1 The Gaps in the Wall: Intimidate Harbourmaster Dagny Rustcot into hiking rival House tariffs.', 'rm_dagny_rustcot', ['s3_1_watch']),
                obj_poi('s3_2_cargo', '3.2 The Unspeakable Cargo: Search The Ditch-Buried Bell Clapper to skim a copy of the Royal Paw\'s signed Quickened-pup orders.', 'poi searched', 'poi_sunfields_clapper_cache', ['s3_1_guild']),
                obj_poi('s3_3_records', '3.3 Flipping the Board I: Search The Concord Stone-Rubbing Table at Records Office for the Paw\'s corrupt priest letters.', 'poi searched', 'poi_hq_old_stones', ['s3_2_cargo']),
                obj_poi('s3_3_courier', '3.3 Flipping the Board II: Intercept the Paw\'s personal courier along The Drowned Peat Boardwalk.', 'poi examined', 'poi_peat_boardwalk', ['s3_2_cargo']),
                obj_poi('s3_3_vault', '3.3 Flipping the Board III: Break into The Palace Undercroft Grate to copy the Paw\'s secret embezzlement ledgers.', 'poi searched', 'poi_palace_undercroft_grate', ['s3_2_cargo']),
            ],
            'rewards': [
                rew_standing('sump_syndicate', 10, 'Assembled an airtight treason and blackmail dossier on the Royal Paw.'),
            ],
        },
        {
            'id': 'sump_act4_velvet_noose',
            'title': 'Act IV: The Velvet Noose',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Hold The Sump against the Royal Paw\'s Night of Knives, corner him with his treason dossier, and force through the Free Passage Act.',
            'objectives': [
                obj_poi('s4_1_alert', '4.1 The Night of Knives: Rally your crew at The Sump Cellar Pits as the Royal Paw\'s enforcers strike.', 'poi examined', 'poi_sump_fighting_pits'),
                obj_foe('s4_1_defend', '4.1 The Night of Knives: Crush the Royal Paw\'s off-the-books arsonists and enforcers.', 'paw_night_knives', ['s4_1_alert']),
                obj_talk('s4_2_corner', '4.2 The Cornered Rat: Corner Royal Paw Cedric Rook in the Administrative Wing with his complete treason dossier.', 'rmx_cedric_rook', ['s4_1_defend']),
                obj_talk('s4_3_act', '4.3 The Free Passage Act: Return to Verrick Coalwhisker to celebrate the Municipal Commerce & Transit Reform Act.', 'rm_sump_broker_verrick', ['s4_2_corner']),
            ],
            'rewards': [
                rew_standing('sump_syndicate', 10, 'Forced through the Free Passage Act, breaking the Royal Paw\'s leash forever.'),
                rew_title('Architect of the Free Passage'),
                rew_item('silver_tail_ring', 'syndicate_velvet_signet', 'Velvet Noose Ring of the Sump Syndicate'),
                rew_deed('Defeated the Night of Knives and blackmailed the Royal Paw into passing the Free Passage Act.'),
                rew_remember('syndicate_free_passage', 'enacted', scope='realm'),
            ],
        },
        {
            'id': 'sump_side_fence_wishlist',
            'title': 'Underworld Job: The Fence\'s Wishlist',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Burgle a noble estate lockbox along the Grayrock cliffs and hand the haul quietly to Quartermaster Karin Ashgate.',
            'objectives': [
                obj_poi('fw_cache', 'Search The Hedgerow Signal-Cache for the noble estate lockbox.', 'poi searched', 'poi_grayrock_watch_cache'),
                obj_talk('fw_fence', 'Fence the stolen lockbox to Karin Ashgate at The Knucklebones.', 'rm_karin_ashgate', ['fw_cache']),
            ],
            'rewards': [rew_standing('sump_syndicate', 5, 'Completed a clean noble-estate burglary for the Sump fence.')],
        },
        {
            'id': 'sump_side_debt_collection',
            'title': 'Underworld Job: Debt Collection',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'A merchant owes the Syndicate heavy coin. Press Orla Rainworth directly or recruit her into Syndicate books via Kestrel.',
            'objectives': [
                obj_talk('dc_debtor', 'Confront Commons merchant Orla Rainworth over her overdue Syndicate slate.', 'rm_orla_rainworth'),
                obj_talk('dc_settle', 'Report the collected coin or newly recruited debtor back to Kestrel Cinderpaw.', 'rm_sump_lieutenant_kestrel', ['dc_debtor']),
            ],
            'rewards': [rew_standing('sump_syndicate', 5, 'Settled an overdue Sump Syndicate slate.')],
        },
        {
            'id': 'sump_side_fighting_pits',
            'title': 'Underworld Job: The Sump Fighting Pits',
            'scope': 'player',
            'repeat': 'once',
            'summary': 'Step into the chalk-ringed Sump Cellar Pits to win a bout or rig the odds and boost Syndicate street cred.',
            'objectives': [
                obj_poi('fp_enter', 'Search The Sump Cellar Pits to challenge the reigning bare-paw pit brawler.', 'poi searched', 'poi_sump_fighting_pits'),
                obj_foe('fp_win', 'Defeat the Sump Pit Brawler inside the chalk ring.', 'sump_pit_brawler', ['fp_enter']),
                obj_talk('fp_payout', 'Collect your street-cred payout from Karin Ashgate at The Knucklebones.', 'rm_karin_ashgate', ['fp_win']),
            ],
            'rewards': [
                rew_standing('sump_syndicate', 6, 'Won the Sump Cellar Pits bout and boosted Syndicate street cred.'),
                rew_title('Pit-King of the Sump'),
            ],
        },
    ]

    triggers = [
        trigger_on('ts_start_act1', 'conversation', {'target': 'rm_sump_broker_verrick'}, cond_sw('act1', False), [
            act_turn_on('act1'),
            eff_quest_start('sump_act1_dirt'),
            eff_tell('Verrick Coalwhisker slides a tarnish-black coin across the table. "Start small: lift a Heights signet ring, collect from Orla Rainworth, and buy us a Watch sergeant\'s badge."'),
        ]),
        trigger_on('ts_start_act2', 'quest completed', {'detail': 'sump_act1_dirt'}, cond_sw('act2', False), [
            act_turn_on('act2'),
            eff_quest_start('sump_act2_territory'),
            eff_tell('You\'re promoted to Syndicate Lieutenant! Pick our expansion turf outside Ridgemere—Sunfields Apiary, Ochre Canyon Camp, or Fenshore Skiff—and crush the local smugglers.'),
        ]),
        trigger_on('ts_turf_foes', 'poi searched', {'target': {'in': ['poi_sunfields_apiary', 'poi_ochre_canyon_camp', 'poi_fenshore_skiff']}}, cond_all(cond_sw('act2', True), cond_sw('turf_foes', False)), [
            act_turn_on('turf_foes'),
            eff_foe('rival_turf_crew', 'Independent Turf Smugglers', 'w_ridgemere_7_14', 122, 122, 'tough', 2, 'Local freelance smugglers defending their back-road stash from the Sump Syndicate.'),
            eff_tell('The local freelance smugglers step out with clubs drawn—drive them off to claim this territory for the Sump Syndicate!'),
        ]),
        trigger_on('ts_start_act3', 'quest completed', {'detail': 'sump_act2_territory'}, cond_sw('act3', False), [
            act_turn_on('act3'),
            eff_quest_start('sump_act3_dirty_work'),
            eff_tell('Royal Paw Cedric Rook just called in his protection debt with brutal interest—Watch gaps, tariff muscle, and trafficking a Quickened pup. Play along, skim his signed orders, and then flip the board!'),
        ]),
        trigger_on('ts_start_act4', 'quest completed', {'detail': 'sump_act3_dirty_work'}, cond_sw('act4', False), [
            act_turn_on('act4'),
            eff_quest_start('sump_act4_velvet_noose'),
            eff_tell('You have enough dirt to hang the Royal Paw twice over—and he knows it! His off-the-books enforcers are marching on The Sump Cellar Pits right now!'),
        ]),
        trigger_on('ts_knives', 'poi examined', {'target': 'poi_sump_fighting_pits'}, cond_all(cond_sw('act4', True), cond_sw('knives_sprung', False)), [
            act_turn_on('knives_sprung'),
            eff_foe('paw_night_knives', 'Royal Paw\'s Night-Knives', 'w_ridgemere_0_1', 120, 128, 'champion', 3, 'Unbadged palace assassins carrying oil flasks to burn down the Sump Syndicate HQ.'),
            eff_tell('NIGHT OF KNIVES! Oil-lit torches flare in the Sump alleys—hold the line with your crew and crush the Royal Paw\'s assassins!'),
        ]),
        # Sidequests
        trigger_on('ts_side_fence', 'conversation', {'target': 'rm_karin_ashgate'}, cond_sw('side_fence', False), [
            act_turn_on('side_fence'),
            eff_quest_start('sump_side_fence_wishlist'),
            eff_tell('Karin Ashgate taps a clean ledger. "Got a buyer paying silver for a Grayrock cliff lockbox. Lift it from the Hedgerow Signal-Cache and drop it behind my bar."'),
        ]),
        trigger_on('ts_side_debt', 'conversation', {'target': 'rm_sump_lieutenant_kestrel'}, cond_sw('side_debt', False), [
            act_turn_on('side_debt'),
            eff_quest_start('sump_side_debt_collection'),
            eff_tell('Kestrel Cinderpaw grins. "Orla Rainworth is three weeks late on her slate. Lean on her—or turn her into one of our earners—then report back."'),
        ]),
        trigger_on('ts_side_pits', 'poi discovered', {'target': 'poi_sump_fighting_pits'}, cond_sw('side_pits', False), [
            act_turn_on('side_pits'),
            eff_quest_start('sump_side_fighting_pits'),
            eff_tell('Chalk rings and lantern-smoke beckon at The Sump Cellar Pits—search the pit ring to step in against the reigning brawler!'),
        ]),
        trigger_on('ts_pit_brawler', 'poi searched', {'target': 'poi_sump_fighting_pits'}, cond_all(cond_sw('side_pits', True), cond_sw('pit_brawler_sprung', False)), [
            act_turn_on('pit_brawler_sprung'),
            eff_foe('sump_pit_brawler', 'Sump Pit Brawler', 'w_ridgemere_0_1', 122, 128, 'tough', 0, 'A scar-knuckled bare-paw champion of the Sump underground pits.'),
            eff_tell('The crowd roars as the Sump Pit Brawler steps into the chalk circle!'),
        ]),
    ]

    tests = [
        {
            'name': 'Full Sump Syndicate Acts I-IV (Free Passage Act) + all 3 underworld sidequests',
            'cohort': ['player-sump1'],
            'expect': ['open'],
            'events': [
                {'id': 'e1', 'kind': 'conversation', 'day': 1, 'actor': 'player-sump1', 'target': 'rm_sump_broker_verrick', 'cell': 'r2_the_knucklebones'},
                {'id': 'e2', 'kind': 'poi searched', 'day': 1, 'actor': 'player-sump1', 'target': 'poi_heights_bell_step', 'cell': 'w_ridgemere_1_1'},
                {'id': 'e3', 'kind': 'conversation', 'day': 1, 'actor': 'player-sump1', 'target': 'rm_orla_rainworth', 'cell': 'w_ridgemere_1_1'},
                {'id': 'e4', 'kind': 'conversation', 'day': 1, 'actor': 'player-sump1', 'target': 'rm_dagny_ropeley', 'cell': 'r2_the_keep'},
                {'id': 'e5', 'kind': 'poi examined', 'day': 1, 'actor': 'player-sump1', 'target': 'poi_hq_wharf_guild', 'cell': 'rm_the_harbourmaster_s_office'},
                {'id': 'e6', 'kind': 'conversation', 'day': 1, 'actor': 'player-sump1', 'target': 'rm_sump_broker_verrick', 'cell': 'r2_the_knucklebones'},
                # Act II
                {'id': 'e7', 'kind': 'poi searched', 'day': 2, 'actor': 'player-sump1', 'target': 'poi_sunfields_apiary', 'cell': 'w_ridgemere_7_14'},
                {'id': 'e8', 'kind': 'foe defeated', 'day': 2, 'actor': 'player-sump1', 'target': 'rival_turf_crew', 'cell': 'w_ridgemere_7_14'},
                {'id': 'e9', 'kind': 'conversation', 'day': 2, 'actor': 'player-sump1', 'target': 'rm_factor_maren_sunfield', 'cell': 'w_ridgemere_7_12'},
                {'id': 'e10', 'kind': 'conversation', 'day': 2, 'actor': 'player-sump1', 'target': 'rmx_cedric_rook', 'cell': 'r2_the_administrative_wing'},
                # Act III
                {'id': 'e11', 'kind': 'conversation', 'day': 3, 'actor': 'player-sump1', 'target': 'rm_platoon_sgt_bramwell', 'cell': 'w_ridgemere_2_6'},
                {'id': 'e12', 'kind': 'conversation', 'day': 3, 'actor': 'player-sump1', 'target': 'rm_dagny_rustcot', 'cell': 'rm_the_harbourmaster_s_office'},
                {'id': 'e13', 'kind': 'poi searched', 'day': 3, 'actor': 'player-sump1', 'target': 'poi_sunfields_clapper_cache', 'cell': 'w_ridgemere_7_12'},
                {'id': 'e14', 'kind': 'poi searched', 'day': 3, 'actor': 'player-sump1', 'target': 'poi_hq_old_stones', 'cell': 'r2_the_records_office'},
                {'id': 'e15', 'kind': 'poi examined', 'day': 3, 'actor': 'player-sump1', 'target': 'poi_peat_boardwalk', 'cell': 'w_ridgemere_3_11'},
                {'id': 'e16', 'kind': 'poi searched', 'day': 3, 'actor': 'player-sump1', 'target': 'poi_palace_undercroft_grate', 'cell': 'r2_the_administrative_wing'},
                # Act IV
                {'id': 'e17', 'kind': 'poi examined', 'day': 4, 'actor': 'player-sump1', 'target': 'poi_sump_fighting_pits', 'cell': 'w_ridgemere_0_1'},
                {'id': 'e18', 'kind': 'foe defeated', 'day': 4, 'actor': 'player-sump1', 'target': 'paw_night_knives', 'cell': 'w_ridgemere_0_1'},
                {'id': 'e19', 'kind': 'conversation', 'day': 4, 'actor': 'player-sump1', 'target': 'rmx_cedric_rook', 'cell': 'r2_the_administrative_wing'},
                {'id': 'e20', 'kind': 'conversation', 'day': 4, 'actor': 'player-sump1', 'target': 'rm_sump_broker_verrick', 'cell': 'r2_the_knucklebones'},
                # 3 Sidequests
                {'id': 'e21', 'kind': 'conversation', 'day': 5, 'actor': 'player-sump1', 'target': 'rm_karin_ashgate', 'cell': 'r2_the_knucklebones'},
                {'id': 'e22', 'kind': 'poi searched', 'day': 5, 'actor': 'player-sump1', 'target': 'poi_grayrock_watch_cache', 'cell': 'w_ridgemere_0_2'},
                {'id': 'e23', 'kind': 'conversation', 'day': 5, 'actor': 'player-sump1', 'target': 'rm_karin_ashgate', 'cell': 'r2_the_knucklebones'},
                {'id': 'e24', 'kind': 'conversation', 'day': 5, 'actor': 'player-sump1', 'target': 'rm_sump_lieutenant_kestrel', 'cell': 'r2_the_knucklebones'},
                {'id': 'e25', 'kind': 'conversation', 'day': 5, 'actor': 'player-sump1', 'target': 'rm_orla_rainworth', 'cell': 'w_ridgemere_1_1'},
                {'id': 'e26', 'kind': 'conversation', 'day': 5, 'actor': 'player-sump1', 'target': 'rm_sump_lieutenant_kestrel', 'cell': 'r2_the_knucklebones'},
                {'id': 'e27', 'kind': 'poi discovered', 'day': 5, 'actor': 'player-sump1', 'target': 'poi_sump_fighting_pits', 'cell': 'w_ridgemere_0_1'},
                {'id': 'e28', 'kind': 'poi searched', 'day': 5, 'actor': 'player-sump1', 'target': 'poi_sump_fighting_pits', 'cell': 'w_ridgemere_0_1'},
                {'id': 'e29', 'kind': 'foe defeated', 'day': 5, 'actor': 'player-sump1', 'target': 'sump_pit_brawler', 'cell': 'w_ridgemere_0_1'},
                {'id': 'e30', 'kind': 'conversation', 'day': 5, 'actor': 'player-sump1', 'target': 'rm_karin_ashgate', 'cell': 'r2_the_knucklebones'},
            ],
            'expectQuests': {
                'sump_act1_dirt': {'player-sump1': 'done'},
                'sump_act2_territory': {'player-sump1': 'done'},
                'sump_act3_dirty_work': {'player-sump1': 'done'},
                'sump_act4_velvet_noose': {'player-sump1': 'done'},
                'sump_side_fence_wishlist': {'player-sump1': 'done'},
                'sump_side_debt_collection': {'player-sump1': 'done'},
                'sump_side_fighting_pits': {'player-sump1': 'done'},
            },
        },
    ]

    make_program(
        'camp-sump-syndicate',
        'Sump Syndicate Campaign: The Velvet Noose',
        'css',
        'Speak with Verrick Coalwhisker at The Knucklebones to begin the Sump Syndicate campaign.',
        variables,
        quests,
        triggers,
        tests,
    )


if __name__ == '__main__':
    build_warden_order()
    build_sump_syndicate()
