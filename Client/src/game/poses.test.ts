// Poses and emotions (Docs/Design/87-poses-and-emotions.md): doc 87's table of which painting shows a state and an
// emotion, the own wolf's gait from its own movement and pace, the moods as commands and on the wheel, and the
// packed art's list agreeing with the art's manifest.
import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync, existsSync} from 'node:fs';
import {join} from 'node:path';
import {artKey, Emotions, gaitOf, ownPose, poseCaption, Poses, readEmotion, readPose} from './poses.ts';
import {PoseCanvas, PosedDolls} from '../ui/wolfPoses.generated.ts';
import {hasPosed, poseFrame} from '../ui/wolfPaint.ts';
import {AllDolls} from '../ui/fur.ts';
import {testGame} from './testing.ts';
import {slashSuggestions, wheelCommands} from './commands.ts';
import {wheelEntries} from './wheel.ts';
import {rect} from '../ui/painter.ts';

const root = join(import.meta.dirname, '..', '..', '..');

test('poses: the gait for a pace is the owner\'s (walk 0-3, jog 4-6, run 7-9, sprint at 10 only)', () => {
    const want = ['walking', 'walking', 'walking', 'walking', 'jogging', 'jogging', 'jogging', 'running', 'running', 'running', 'sprinting'];
    assert.deepEqual(Array.from({length: 11}, (_, pace) => gaitOf(pace)), want);
});

test('poses: doc 87\'s table, state x emotion to a painting, with its fallbacks', () => {
    // Still poses have all nine expressions; scared and dominant are the art's angry_scared and angry_dominant.
    for (const pose of ['standing', 'sitting', 'lying'] as const) {
        assert.equal(artKey(pose, 'neutral'), pose);
        assert.equal(artKey(pose, 'happy'), `${pose}-happy`);
        assert.equal(artKey(pose, 'scared'), `${pose}-angry_scared`);
        assert.equal(artKey(pose, 'dominant'), `${pose}-angry_dominant`);
        assert.equal(artKey(pose, 'threatening'), `${pose}-threatening`);
        assert.equal(artKey(pose, 'surprised'), `${pose}-surprised`);
    }
    // Gaits: angry and scared; dominant and threatening look angry; the rest run neutral.
    for (const pose of ['walking', 'jogging', 'running', 'sprinting'] as const) {
        assert.equal(artKey(pose, 'angry'), `${pose}-angry`);
        assert.equal(artKey(pose, 'scared'), `${pose}-scared`);
        assert.equal(artKey(pose, 'dominant'), `${pose}-angry`);
        assert.equal(artKey(pose, 'threatening'), `${pose}-angry`);
        for (const e of ['neutral', 'happy', 'sad', 'hurt', 'tired', 'surprised'] as const) assert.equal(artKey(pose, e), pose, `${pose} ${e}`);
    }
    // No expressions: sneaking, sleeping, knocked out and the brief poses are always neutral.
    for (const pose of ['stalking', 'sleeping', 'knocked_out', 'playful', 'roll'] as const)
        for (const e of Emotions) assert.equal(artKey(pose, e), pose);
    // A doll missing a painting falls back to its pose's.
    assert.equal(artKey('standing', 'happy', k => k !== 'standing-happy'), 'standing');
    assert.equal(poseCaption('running', 'angry'), 'Running · Angry');
    assert.equal(poseCaption('stalking', 'neutral'), 'Sneaking · Neutral');
    assert.equal(poseCaption('knocked_out', 'sad', true), 'Dead · Sad');
});

test('poses: read leniently, every painting the table can pick exists for every doll', () => {
    assert.equal(readEmotion({emotion: 'angry'}), 'angry');
    assert.equal(readEmotion({}), 'neutral');
    assert.equal(readEmotion({emotion: 'furious'}), 'neutral');
    assert.equal(readPose({pose: 'sleeping'}), 'sleeping');
    assert.equal(readPose({pose: 'flying'}), 'standing');
    for (const doll of AllDolls)
        for (const pose of Poses)
            for (const e of Emotions) {
                const key = artKey(pose, e);
                assert.ok(hasPosed(doll, key), `${doll} has ${key}`);
                const [x, y, w, h] = PosedDolls[doll][key];
                assert.ok(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= PoseCanvas && y + h <= PoseCanvas, `${doll}/${key} lies on the canvas`);
                const assetPath = join(root, 'Client/src/assets/wolves/poses', doll, `${key}.webp`);
                assert.ok(existsSync(assetPath), `${doll}/${key}.webp is packed`);
            }
});

test('poses: the packed list is the art manifest\'s, all of it', () => {
    const manifest = JSON.parse(readFileSync(join(root, 'Data/Wolves/assets/manifest.json'), 'utf8'));
    for (const doll of AllDolls) {
        const want = new Set<string>(manifest.dolls[doll].poses);
        for (const [pose, expressions] of Object.entries(manifest.dolls[doll].expressions as Record<string, string[]>))
            for (const e of expressions) want.add(`${pose}-${e}`);
        assert.deepEqual(Object.keys(PosedDolls[doll]).sort(), [...want].sort(), doll);
    }
});

test('poses: frames keep one scale (the stage holds every pose; a pose\'s frame holds its expressions)', () => {
    const stage = poseFrame('male-large', 'standing', 'stage')!;
    for (const [, [x, y, w, h]] of Object.entries(PosedDolls['male-large']))
        assert.ok(x >= stage[0] && y >= stage[1] && x + w <= stage[0] + stage[2] && y + h <= stage[1] + stage[3]);
    const sitting = poseFrame('female-small', 'sitting-happy', 'pose')!;
    for (const key of ['sitting', 'sitting-angry', 'sitting-surprised']) {
        const [x, y, w, h] = PosedDolls['female-small'][key];
        assert.ok(x >= sitting[0] && y >= sitting[1] && x + w <= sitting[0] + sitting[2] && y + h <= sitting[1] + sitting[3], key);
    }
    assert.deepEqual(poseFrame('female-small', 'sitting', 'pose'), sitting, 'the same frame whatever the emotion');
});

test('poses: the own wolf\'s gait turns with its own movement and pace at once', () => {
    const self = {pose: 'standing', pace: 3, effectivePace: 3, health: 100};
    assert.equal(ownPose(self, false, 3), 'standing');
    assert.equal(ownPose(self, true, 3), 'walking', 'moving before the server says so');
    assert.equal(ownPose(self, true, 10), 'sprinting', 'a pace just asked for');
    assert.equal(ownPose({...self, pose: 'running'}, false, 8), 'standing', 'stopped before the server says so');
    assert.equal(ownPose({...self, exhausted: true}, true, 10), 'walking', 'exhausted: a walk');
    assert.equal(ownPose({...self, pace: 10, effectivePace: 6}, true, 10), 'jogging', 'a heavy load: what it allows');
    assert.equal(ownPose({...self, health: 20}, true, 10), 'running', 'badly hurt: no sprint');
    assert.equal(ownPose({...self, pose: 'sitting'}, true, 10), 'sitting', 'sitting is the server\'s word');
    assert.equal(ownPose({...self, pose: 'stalking'}, true, 10), 'stalking');
    assert.equal(ownPose({...self, pose: 'knocked_out'}, true, 10), 'knocked_out');
    assert.equal(ownPose({...self, pose: 'playful'}, false, 0), 'playful');
});

test('poses: the moods are commands run here, never said, and the Mood kind on the ground\'s wheel', () => {
    const g = testGame(), s = g.state;
    s.applySnapshot({cell: {id: 'square', width: 32, height: 24}, self: {id: 'me', name: 'Ash', x: 5, y: 5, posture: 'standing'},
        entities: [{id: 'me', name: 'Ash', x: 5, y: 5}], time: 0, cellGeneration: 1});
    s.mapOrigin = [0, 0];
    s.mapRect = rect(0, 0, 640, 480);
    s.tileSize = 20;
    const listed = slashSuggestions(s, '/').map(c => c.name);
    for (const name of [...Emotions, 'playful', 'rollover']) assert.ok(listed.includes(name), `/${name} is listed`);
    assert.ok(!listed.includes('roll'), '/roll stays the storyteller\'s dice');
    for (const [typed, sent] of [['/angry', {type: 'emotion', emotion: 'angry'}], ['/neutral', {type: 'emotion', emotion: 'neutral'}],
        ['/playful', {type: 'gesture', gesture: 'playful'}], ['/rollover', {type: 'gesture', gesture: 'roll'}]] as const) {
        s.setChat(true);
        s.composer.text = typed;
        s.composerChanged();
        s.composerKey({code: 'Enter'});
        assert.deepEqual(g.commands.at(-1), sent, typed);
        assert.ok(!g.commands.some(c => c.type === 'chat'), 'never said');
    }
    assert.ok(wheelCommands(s).some(c => c.name === 'happy'), 'on the wheel');
    s.mouseDown([300, 300], false, false, false);
    s.activate({rect: rect(0, 0, 0, 0), action: 'wheel_group', target: 'mood'});
    assert.deepEqual(wheelEntries(s).map(e => e.words), ['Neutral', 'Happy', 'Sad', 'Angry', 'Scared', 'Dominant', 'Threatening', 'Hurt', 'Tired',
        'Surprised', 'Play-bow', 'Roll over']);
    // Sitting: no brief poses.
    s.applySnapshot({cell: {id: 'square', width: 32, height: 24}, self: {id: 'me', name: 'Ash', x: 5, y: 5, posture: 'sitting'},
        entities: [{id: 'me', name: 'Ash', x: 5, y: 5}], time: 1, cellGeneration: 1});
    assert.ok(!slashSuggestions(s, '/').some(c => c.name === 'playful' || c.name === 'rollover'), 'the brief poses only standing still');
});
