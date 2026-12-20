// Wolf facial expressions (21 expressions per model): slash parsing, aliases, inline composer autocomplete,
// reading-pace beat timing, live reset to 'normal', and client post/entity integration.
import {test} from 'node:test';
import assert from 'node:assert/strict';
import {
    activeSlashAtCaret, buildExpressionTimeline, expressionAtCaret, expressionAtTime,
    Expressions, moodToExpression, parseExpressionTags, resolveExpression,
} from './expressions.ts';
import {entityExpression, postExpression} from './state.ts';
import {testGame} from './testing.ts';
import {dollColours, faceExpressionKey, FixedMouthColours} from '../ui/fur.ts';

test('expression catalog: all 21 expressions, natural aliases, and NPC mood mapping', () => {
    assert.equal(Expressions.length, 21);
    assert.equal(resolveExpression('normal'), 'normal');
    assert.equal(resolveExpression('neutral'), 'normal');
    assert.equal(resolveExpression('/angry'), 'anger');
    assert.equal(resolveExpression('ANGER'), 'anger');
    assert.equal(resolveExpression('surprised'), 'surprise');
    assert.equal(resolveExpression('worried'), 'concern');
    assert.equal(resolveExpression('smirk'), 'amused');
    assert.equal(resolveExpression('pose'), null, 'non-expression commands are not emotions');
    assert.equal(moodToExpression('warm'), 'happy');
    assert.equal(moodToExpression('cross'), 'indignant');
    assert.equal(moodToExpression('hurt'), 'pain');
    assert.equal(moodToExpression(''), 'normal');
    assert.equal(faceExpressionKey('male-large', 'normal'), 'male-large-face');
    assert.equal(faceExpressionKey('male-large', 'anger'), 'male-large-face-anger');
});

test('full-color mouth LUT entries sit cleanly after the 46 fur/eye layers', () => {
    const lut = dollColours({coat: ['charcoal', 'slate', 'ash', 'silver', 'cream'], eyes: 'amber'});
    assert.equal(lut.length, (1 + 46 + FixedMouthColours.length) * 3);
    assert.deepEqual([lut[47 * 3], lut[47 * 3 + 1], lut[47 * 3 + 2]], [225, 225, 225]);
    assert.deepEqual([lut[48 * 3], lut[48 * 3 + 1], lut[48 * 3 + 2]], [177, 126, 115]);
    assert.deepEqual([lut[49 * 3], lut[49 * 3 + 1], lut[49 * 3 + 2]], [141, 112, 106]);
});

test('inline /emotion parsing strips recognized tags cleanly without double spaces or touching non-emotions', () => {
    const raw = '/happy Henry was glad to see Jerry, but then remembered /angry that he didn\'t return his video game yesterday.';
    const parsed = parseExpressionTags(raw);
    assert.equal(parsed.bare, false);
    assert.equal(parsed.text, 'Henry was glad to see Jerry, but then remembered that he didn\'t return his video game yesterday.');
    assert.equal(parsed.beats.length, 2);
    assert.deepEqual(parsed.beats[0], {offset: 0, emotion: 'happy'});
    assert.equal(parsed.beats[1].emotion, 'anger');
    assert.equal(parsed.text.slice(parsed.beats[1].offset), 'that he didn\'t return his video game yesterday.');
    assert.equal(parsed.spans.length, 2);
    assert.equal(raw.slice(parsed.spans[0].start, parsed.spans[0].end), '/happy');
    assert.equal(raw.slice(parsed.spans[1].start, parsed.spans[1].end), '/angry');

    // Bare expression
    const bare = parseExpressionTags('  /scared  ');
    assert.equal(bare.bare, true);
    assert.equal(bare.text, '');
    assert.deepEqual(bare.beats, [{offset: 0, emotion: 'scared'}]);

    // Non-emotion slash commands and fractions stay untouched
    const keep = parseExpressionTags('/pose stretches 24/7 /unknown');
    assert.equal(keep.beats.length, 0);
    assert.equal(keep.text, '/pose stretches 24/7 /unknown');

    // Cursor expression preview follows caret across tags
    assert.equal(expressionAtCaret(raw, 10), 'happy');
    assert.equal(expressionAtCaret(raw, raw.length), 'anger');
});

test('reading-pace timing spaces transitions naturally by text length and resets live wolves to normal', () => {
    const text = 'Henry was glad to see Jerry, but then remembered that he didn\'t return his video game yesterday.';
    const parsed = parseExpressionTags('/happy Henry was glad to see Jerry, but then remembered /angry that he didn\'t return his video game yesterday.');
    const tl = buildExpressionTimeline(text, parsed.beats);
    assert.equal(tl.beats.length, 2);
    assert.equal(tl.beats[0].at, 0);
    // ~49 chars + comma at ~14.5 chars/sec -> ~3.5s between happy and angry
    assert.ok(tl.beats[1].at > 2.5 && tl.beats[1].at < 5.0, `expected natural reading gap, got ${tl.beats[1].at}`);
    assert.equal(expressionAtTime(tl, 0.5, false).emotion, 'happy');
    assert.equal(expressionAtTime(tl, tl.beats[1].at + 0.2, false).emotion, 'anger');
    // Live avatar resets to normal after duration; transcript post rests on final expression
    assert.equal(expressionAtTime(tl, tl.duration + 0.5, false).emotion, 'normal');
    assert.equal(expressionAtTime(tl, tl.duration + 0.5, true).emotion, 'anger');

    // Very short gap respects minimum dwell (>= 1.25s)
    const shortTl = buildExpressionTimeline('Hi bye', [{offset: 0, emotion: 'happy'}, {offset: 3, emotion: 'anger'}]);
    assert.ok(shortTl.beats[1].at >= 1.25);
});

test('caret-aware composer autocomplete inserts inline /emotions mid-sentence without submitting', () => {
    const {state: s, composer, commands} = testGame();
    s.applySnapshot({cell: {id: 'sq', width: 20, height: 20}, self: {id: 'me', name: 'Henry', x: 5, y: 5},
        entities: [{id: 'me', name: 'Henry', x: 5, y: 5}], time: 0, cellGeneration: 1});
    s.setChat(true);
    composer.text = 'Henry smiled, then /an';
    composer.caret = composer.text.length;
    s.composerChanged();

    const trigger = activeSlashAtCaret(composer.text, composer.caret);
    assert.ok(trigger && !trigger.atLineStart && trigger.prefix === 'an');
    const sug = s.composerSuggestions();
    assert.ok(sug.length > 0 && sug.every(x => x.kind === 'expression'));
    assert.equal(sug[0].kind === 'expression' && sug[0].spec.id, 'anger');

    // Enter completes the inline emotion and keeps typing (does not send the message yet)
    assert.equal(s.composerKey({code: 'Enter'}), true);
    assert.equal(composer.text, 'Henry smiled, then /anger ');
    assert.equal(s.chat, true);
    assert.equal(commands.filter(c => c.type === 'chat').length, 0);

    // Visual picker helper inserts at caret too
    s.insertExpression('happy');
    assert.equal(composer.text, 'Henry smiled, then /anger /happy ');
});

test('incoming roleplay event with expression beats drives both Post and EntityView timelines', () => {
    const {state: s} = testGame();
    s.clock = 10;
    s.applySnapshot({
        cell: {id: 'sq', width: 20, height: 20},
        self: {id: 'me', name: 'Henry', x: 5, y: 5},
        entities: [{id: 'me', name: 'Henry', x: 5, y: 5, appearance: {species: 'timber', sex: 'male', stature: 'average', pattern: 'solid', baseColor: 0, gradientColor: 0, markingColor: 0, gradientAmount: 0, patternAmount: 0}}],
        time: 10, cellGeneration: 1,
    });
    s.receiveEvent({
        type: 'roleplay', channel: 'ic', id: 1, sequence: 1, speakerId: 'me', speaker: 'Henry', color: 1,
        text: 'Glad to see you, wait where is my game?',
        segments: [{kind: 'speech', text: 'Glad to see you, wait where is my game?'}],
        expressions: [{offset: 0, emotion: 'happy'}, {offset: 17, emotion: 'anger'}],
    });
    const post = s.posts.at(-1)!;
    const me = s.entities.get('me')!;
    assert.equal(postExpression(post, 10.2).emotion, 'happy');
    assert.equal(entityExpression(me, 10.2), 'happy');
    const shiftAt = post.expressionTimeline!.beats[1].at;
    assert.equal(postExpression(post, 10 + shiftAt + 0.1).emotion, 'anger');
    assert.equal(entityExpression(me, 10 + shiftAt + 0.1), 'anger');
    // After timeline ends, live wolf resets to normal while feed card holds final emotion
    assert.equal(entityExpression(me, 10 + post.expressionTimeline!.duration + 1), 'normal');
    assert.equal(postExpression(post, 10 + post.expressionTimeline!.duration + 1).emotion, 'anger');

    // Bare expression updates live wolf without appending a blank feed post
    const countBefore = s.posts.length;
    s.clock = 30;
    s.receiveEvent({
        type: 'roleplay', channel: 'ic', id: 2, sequence: 2, speakerId: 'me', speaker: 'Henry', color: 1,
        text: '', segments: [], bareExpression: true, expressions: [{offset: 0, emotion: 'surprise'}],
    });
    assert.equal(s.posts.length, countBefore);
    assert.equal(entityExpression(me, 30.5), 'surprise');
    assert.equal(entityExpression(me, 40), 'normal');
});
