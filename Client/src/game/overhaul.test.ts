import test from 'node:test';
import assert from 'node:assert/strict';
import {GameState} from './state.ts';
import type {Json} from './json.ts';
import {resolveEquipmentOverlays} from '../ui/wolfPaint.ts';
import {SoundCues} from '../ui/sound.ts';

function makeState() {
    const commands: Json[] = [];
    const composer = {text: '', focus() {}, blur() {}, insertNewline() {}};
    const state = new GameState(c => commands.push(c), composer);
    return {state, commands};
}

test('resolveEquipmentOverlays maps satchel, leather leg armor, and Warden cloak cleanly in layer order', () => {
    assert.deepEqual(resolveEquipmentOverlays({chest_left: 'satchel'}), ['satchel']);
    assert.deepEqual(resolveEquipmentOverlays({paws: 'leg_guards'}), ['leather_leg_armor']);
    assert.deepEqual(resolveEquipmentOverlays({back: 'warden_cloak'}), ['warden_cloak']);
    assert.deepEqual(
        resolveEquipmentOverlays({back: 'warden_cloak', chest_left: 'satchel', paws: 'leg_guards'}),
        ['leather_leg_armor', 'satchel', 'warden_cloak'],
    );
    assert.deepEqual(resolveEquipmentOverlays({}), []);
});

test('origin_intro freezes movement until dismissed and carries interactive choices, starter kit, and lessons', () => {
    const {state, commands} = makeState();
    const cues: string[] = [];
    state.onCue = c => cues.push(c);

    state.receiveEvent({
        type: 'origin_intro',
        origin: 'normal_street_thief',
        tier: 'normal',
        warden: false,
        name: 'Street Thief in Ridgemere',
        region: 'Ridgemere — The Sump',
        questTitle: 'Alley Shadows of the Sump',
        firstObjective: 'Smell the Iron Sump Drain.',
        firstAction: 'smell',
        firstActionLabel: 'Smell the Sump Drain & Begin',
        starterKit: ['Satchel (worn · Chest Left)', 'Leg guards & paw boots (worn · Paws)', '2× Prepared meal'],
        lessons: ['Scent & Tracking', 'Equipment & Loadout'],
        beats: [
            {kicker: 'THE SUMP', speaker: '', text: 'Rain falls outside The Knucklebones.'},
            {
                kicker: 'A WHISPER',
                speaker: 'Sump Runner',
                text: 'Watch patrol just turned down Salt Row.',
                choices: [
                    {label: 'Ask about gear', replySpeaker: 'Sump Runner', replyText: 'Fresh leg guards and a satchel, no steel.'},
                ],
            },
        ],
    });

    assert.equal(state.sceneLocked, true, 'movement is frozen during scripted origin intro');
    assert.ok(cues.includes('questStart'), 'quest start audio cue plays');
    assert.equal(state.originIntro?.beats[1]?.choices?.length, 1);
    assert.equal(state.originIntro?.starterKit.length, 3);

    // Movement commands are blocked while intro is open
    state.send({type: 'move', x: 1, y: 0});
    state.send({type: 'travel_to', x: 10, y: 10});
    assert.equal(commands.length, 0, 'movement commands suppressed while sceneLocked');

    // Dismissing intro restores movement immediately
    state.originIntro = null;
    assert.equal(state.sceneLocked, false);
    state.send({type: 'move', x: 1, y: 0});
    assert.equal(commands.length, 1);
});

test('scentFocus scales with Scent skill and standing still', () => {
    const {state} = makeState();
    const baseCell = {id: 'c1', name: 'Test', width: 20, height: 20, rows: Array(20).fill('.'.repeat(20)), visibility: Array(20).fill('2'.repeat(20))};
    state.applySnapshot({
        type: 'snapshot',
        self: {id: 'p1', x: 10, y: 10, moving: false, noseHealth: 1, scentSkill: 10},
        cell: baseCell,
        entities: [{id: 'p1', name: 'Test', kind: 'player', self: true, x: 10, y: 10, moving: false}],
    });
    const lowImmediate = state.scentFocus().clarity;
    for (let i = 1; i <= 10; ++i) state.tick(i * 0.5, 0.5);
    const lowStill = state.scentFocus().clarity;
    assert.ok(lowStill > lowImmediate, 'standing still sharpens scent clarity');

    state.applySnapshot({
        type: 'snapshot',
        self: {id: 'p1', x: 10, y: 10, moving: false, noseHealth: 1, scentSkill: 85},
        cell: baseCell,
        entities: [{id: 'p1', name: 'Test', kind: 'player', self: true, x: 10, y: 10, moving: false}],
    });
    const highStill = state.scentFocus().clarity;
    assert.ok(highStill > lowStill, 'higher Scent skill produces stronger clarity');
});

test('SoundCues includes UI, exploration, magic, lightning, listen, and combat cues', () => {
    for (const cue of ['uiClick', 'uiOpen', 'uiClose', 'equip', 'questStart', 'questStep', 'questDone', 'smell', 'eat', 'rest', 'listen', 'lightning', 'magic', 'quickened', 'guard', 'shove', 'fightStart']) {
        assert.ok(SoundCues.includes(cue), `sound cue '${cue}' registered`);
    }
});

test('active Smell and Listen stay active while still and deactivate when moving', () => {
    const {state} = makeState();
    const baseCell = {id: 'c1', name: 'Test', width: 20, height: 20, rows: Array(20).fill('.'.repeat(20)), visibility: Array(20).fill('2'.repeat(20))};
    state.applySnapshot({
        type: 'snapshot',
        self: {id: 'p1', x: 10, y: 10, moving: false, noseHealth: 1, scentSkill: 40},
        cell: baseCell,
        entities: [{id: 'p1', name: 'Test', kind: 'player', self: true, x: 10, y: 10, moving: false}],
    });

    state.toggleScenting();
    state.toggleListening();
    assert.equal(state.scenting, true);
    assert.equal(state.listening, true);

    for (let i = 1; i <= 6; ++i) state.tick(i * 0.5, 0.5);
    assert.ok(state.scentingStrength > 0.8, 'hazy scenting edge fades in while standing still');
    assert.ok(state.scentRevealSeconds >= 2.5, 'scent reveal timer climbs slowly while standing still');
    assert.ok(state.listeningStrength > 0.8, 'listening mode activates while standing still');

    state.applySnapshot({
        type: 'snapshot',
        self: {id: 'p1', x: 10, y: 10, moving: false, noseHealth: 1, scentSkill: 40},
        cell: baseCell,
        entities: [{id: 'p1', name: 'Test', kind: 'player', self: true, x: 10, y: 10, moving: false}],
        sounds: [{x: 14, y: 10, loudness: 0.7, kind: 'step'}],
    });
    assert.equal(state.soundWaves.length, 1, 'server sound pulse spawns a propagating soundwave in Listen mode');

    // Moving immediately turns off both active sensory modes
    state.send({type: 'move', x: 1, y: 0});
    assert.equal(state.scenting, false, 'moving deactivates Smell mode');
    assert.equal(state.listening, false, 'moving deactivates Listen mode');
});
