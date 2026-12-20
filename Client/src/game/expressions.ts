// Wolf facial expressions (21 painted expressions per sex x size model, default 'normal'):
// canonical catalog, natural slash aliases (/angry -> anger, /surprised -> surprise...), NPC mood mapping,
// inline slash-tag parsing (for both the rich composer and fallback client parsing), and reading-pace beat timing.

export const ExpressionIds = [
    'normal',
    'happy', 'amused', 'satisfied', 'alert',
    'surprise', 'doubt', 'stern', 'indignant', 'anger', 'cruel', 'disgust',
    'concern', 'anxious', 'fear', 'scared', 'desperation', 'betrayed', 'sad', 'dejected', 'pain',
] as const;

export type ExpressionId = typeof ExpressionIds[number];
export type ExpressionGroup = 'neutral' | 'positive' | 'tense' | 'heavy';

export interface ExpressionSpec {
    readonly id: ExpressionId;
    readonly label: string;
    readonly group: ExpressionGroup;
    readonly hint: string;
    readonly aliases: readonly string[];
}

export const Expressions: readonly ExpressionSpec[] = [
    {id: 'normal',      label: 'Normal',      group: 'neutral',  hint: 'At rest, default',          aliases: ['neutral', 'calm', 'reset']},
    {id: 'happy',       label: 'Happy',       group: 'positive', hint: 'Warm, open smile',          aliases: ['smile', 'glad', 'joy', 'warm']},
    {id: 'amused',      label: 'Amused',      group: 'positive', hint: 'Playful, wry smile',        aliases: ['smirk', 'sly', 'chuckle']},
    {id: 'satisfied',   label: 'Satisfied',   group: 'positive', hint: 'Pleased, content',          aliases: ['pleased', 'content', 'smug', 'proud']},
    {id: 'alert',       label: 'Alert',       group: 'neutral',  hint: 'Ears up, watchful',         aliases: ['keen', 'curious', 'attentive']},
    {id: 'surprise',    label: 'Surprise',    group: 'tense',    hint: 'Startled, wide-eyed',       aliases: ['surprised', 'shock', 'shocked', 'startled', 'gasp']},
    {id: 'doubt',       label: 'Doubt',       group: 'tense',    hint: 'Skeptical, wary',           aliases: ['doubtful', 'skeptical', 'wary', 'suspicious', 'unsure']},
    {id: 'stern',       label: 'Stern',       group: 'tense',    hint: 'Firm, serious',             aliases: ['serious', 'firm', 'grim', 'formal']},
    {id: 'indignant',   label: 'Indignant',   group: 'tense',    hint: 'Offended, bristling',       aliases: ['offended', 'annoyed', 'cross', 'huff']},
    {id: 'anger',       label: 'Anger',       group: 'tense',    hint: 'Bared teeth, furious',      aliases: ['angry', 'mad', 'furious', 'snarl', 'growl', 'rage']},
    {id: 'cruel',       label: 'Cruel',       group: 'tense',    hint: 'Cold, menacing grin',       aliases: ['menacing', 'sinister', 'wicked']},
    {id: 'disgust',     label: 'Disgust',     group: 'tense',    hint: 'Recoiling in distaste',     aliases: ['disgusted', 'sneer', 'revulsion']},
    {id: 'concern',     label: 'Concern',     group: 'heavy',    hint: 'Troubled, worried',         aliases: ['concerned', 'worried', 'worry', 'uneasy']},
    {id: 'anxious',     label: 'Anxious',     group: 'heavy',    hint: 'Nervous, on edge',          aliases: ['nervous', 'jittery', 'tense']},
    {id: 'fear',        label: 'Fear',        group: 'heavy',    hint: 'Frightened, tense',         aliases: ['fearful', 'afraid', 'dread']},
    {id: 'scared',      label: 'Scared',      group: 'heavy',    hint: 'Shaken, backing away',      aliases: ['terrified', 'panicked', 'frightened']},
    {id: 'desperation', label: 'Desperation', group: 'heavy',    hint: 'Pleading, frantic',         aliases: ['desperate', 'pleading', 'frantic']},
    {id: 'betrayed',    label: 'Betrayed',    group: 'heavy',    hint: 'Stung, deeply wounded',     aliases: ['wounded', 'heartbroken', 'stung']},
    {id: 'sad',         label: 'Sad',         group: 'heavy',    hint: 'Heavy-hearted, sorrowful',  aliases: ['sorrow', 'mournful', 'grief']},
    {id: 'dejected',    label: 'Dejected',    group: 'heavy',    hint: 'Ears low, defeated',        aliases: ['downcast', 'defeated', 'tired', 'weary', 'sleepy']},
    {id: 'pain',        label: 'Pain',        group: 'heavy',    hint: 'Eyes shut, wincing',        aliases: ['pained', 'hurt', 'wince', 'agony']},
];

const specById = new Map<ExpressionId, ExpressionSpec>(Expressions.map(e => [e.id, e]));
const tokenToId = new Map<string, ExpressionId>();
for (const spec of Expressions) {
    tokenToId.set(spec.id, spec.id);
    for (const alias of spec.aliases) tokenToId.set(alias, spec.id);
}

/** Look up an expression spec by canonical id. */
export function expressionSpec(id: ExpressionId): ExpressionSpec {
    return specById.get(id) ?? Expressions[0];
}

/** Resolve a canonical expression name or alias (case-insensitive, with or without leading '/'). */
export function resolveExpression(word: string): ExpressionId | null {
    const clean = word.trim().replace(/^\/+/, '').toLowerCase();
    return tokenToId.get(clean) ?? null;
}

/** True if `v` is one of the 21 canonical expression ids. */
export function isExpressionId(v: unknown): v is ExpressionId {
    return typeof v === 'string' && specById.has(v as ExpressionId);
}

/** Map an NPC dialogue FaceMood (or an expression id/alias) onto one of the 21 painted expressions. */
export function moodToExpression(mood: string): ExpressionId {
    if (!mood) return 'normal';
    const direct = resolveExpression(mood);
    if (direct) return direct;
    switch (mood.toLowerCase()) {
        case 'warm': return 'happy';
        case 'pleased': return 'satisfied';
        case 'keen': return 'alert';
        case 'formal': return 'normal';
        case 'wary': return 'doubt';
        case 'cross': return 'indignant';
        case 'worried': return 'concern';
        case 'tired':
        case 'sleepy': return 'dejected';
        case 'hurt': return 'pain';
        default: return 'normal';
    }
}

/** Filter expressions for slash autocomplete: canonical prefix matches first, then alias prefix matches. */
export function expressionSuggestions(prefix: string): ExpressionSpec[] {
    const q = prefix.trim().replace(/^\/+/, '').toLowerCase();
    if (!q) return [...Expressions];
    const direct: ExpressionSpec[] = [];
    const viaAlias: ExpressionSpec[] = [];
    for (const spec of Expressions) {
        if (spec.id.startsWith(q) || spec.label.toLowerCase().startsWith(q)) direct.push(spec);
        else if (spec.aliases.some(a => a.startsWith(q))) viaAlias.push(spec);
    }
    return [...direct, ...viaAlias];
}

/** One emotion cue in a sent message, anchored to a character offset in the cleaned visible text. */
export interface ExpressionBeat {
    offset: number;
    emotion: ExpressionId;
}

/** One recognized `/emotion` token inside a raw draft string (used for bolding/highlighting in the composer). */
export interface ExpressionTagSpan {
    start: number;
    end: number;
    raw: string;
    emotion: ExpressionId;
}

export interface ParsedExpressions {
    /** Cleaned prose with recognized `/emotion` tokens removed. */
    text: string;
    /** Ordered expression beats anchored to character offsets in `text`. */
    beats: ExpressionBeat[];
    /** Raw spans in the original input string for inline composer highlighting. */
    spans: ExpressionTagSpan[];
    /** True when the input consisted solely of one or more `/emotion` tags with no prose. */
    bare: boolean;
}

// A slash tag starts at string start or after whitespace / opening quote / paren / asterisk.
const TAG_RE = /(^|[\s("'*])(\/([a-zA-Z]+))(?=$|[\s.,!?;:"')*—–-])/g;

/**
 * Find all recognized inline `/emotion` tags in raw text and return both their raw highlight spans and the cleaned
 * visible prose with character-offset beats. Unrecognized `/words` (e.g. `/pose`, `/look`, `24/7`) are left untouched.
 */
export function parseExpressionTags(raw: string): ParsedExpressions {
    const spans: ExpressionTagSpan[] = [];
    const beats: ExpressionBeat[] = [];
    let cleaned = '';
    let cursor = 0;

    TAG_RE.lastIndex = 0;
    let m: RegExpExecArray | null;
    while ((m = TAG_RE.exec(raw)) !== null) {
        const prefix = m[1];
        const token = m[2];
        const word = m[3];
        const emotion = resolveExpression(word);
        if (!emotion) continue;

        const tagStart = m.index + prefix.length;
        const tagEnd = tagStart + token.length;
        spans.push({start: tagStart, end: tagEnd, raw: token, emotion});

        // Copy text before the tag
        const before = raw.slice(cursor, tagStart);
        cleaned += before;

        // If the tag had whitespace on both sides (or at start followed by horizontal whitespace), eat one following
        // space so stripping the tag never leaves double spaces or a leading space.
        let nextCursor = tagEnd;
        const prevChar = cleaned.length > 0 ? cleaned[cleaned.length - 1] : '';
        const nextChar = raw[nextCursor] ?? '';
        if (nextChar === ' ' || nextChar === '\t') {
            if (cleaned.length === 0 || /[\s("'*]/.test(prevChar)) nextCursor += 1;
        } else if ((prevChar === ' ' || prevChar === '\t') && (nextChar === '' || /[.,!?;:)\n]/.test(nextChar))) {
            cleaned = cleaned.slice(0, -1);
        }

        const offset = cleaned.length;
        // Collapse back-to-back tags at the exact same offset to the latest one.
        if (beats.length && beats[beats.length - 1].offset === offset) beats[beats.length - 1].emotion = emotion;
        else beats.push({offset, emotion});

        cursor = nextCursor;
        TAG_RE.lastIndex = nextCursor;
    }

    cleaned += raw.slice(cursor);
    // Trim leading/trailing spaces if tags were at the boundaries, adjusting offsets accordingly.
    const leadTrim = cleaned.length - cleaned.trimStart().length;
    const finalText = cleaned.trim();
    const adjustedBeats: ExpressionBeat[] = [];
    for (const b of beats) {
        const off = Math.max(0, Math.min(finalText.length, b.offset - leadTrim));
        if (adjustedBeats.length && adjustedBeats[adjustedBeats.length - 1].offset === off) adjustedBeats[adjustedBeats.length - 1].emotion = b.emotion;
        else adjustedBeats.push({offset: off, emotion: b.emotion});
    }
    return {
        text: finalText,
        beats: adjustedBeats,
        spans,
        bare: finalText.length === 0 && adjustedBeats.length > 0,
    };
}

/**
 * Find the active `/prefix` emotion trigger immediately before `caret` inside a composer draft.
 * Returns null if the cursor is not currently typing a `/word` token (or if it's after a non-space char like `24/7`).
 */
export function activeSlashAtCaret(text: string, caret: number): {start: number; end: number; prefix: string; atLineStart: boolean} | null {
    const pos = Math.max(0, Math.min(caret, text.length));
    const before = text.slice(0, pos);
    const m = /(^|[\s("'*])\/([a-zA-Z]*)$/.exec(before);
    if (!m) return null;
    const start = pos - m[2].length - 1;
    // Don't trigger if immediately followed by a letter (cursor in the middle of an existing word).
    if (pos < text.length && /[a-zA-Z]/.test(text[pos])) return null;
    return {start, end: pos, prefix: m[2].toLowerCase(), atLineStart: start === 0};
}

/** Return whichever expression is active at `caret` inside a raw draft (for the live composer preview portrait). */
export function expressionAtCaret(raw: string, caret: number): ExpressionId {
    const {spans} = parseExpressionTags(raw);
    let current: ExpressionId = 'normal';
    for (const s of spans) {
        if (s.start <= caret) current = s.emotion;
        else break;
    }
    return current;
}

// ------------------------------------------------------------------ Reading-pace beat timing

/** Comfortable, slightly deliberate RP reading pace: ~175 WPM ≈ 14.5 chars/sec. */
export const ReadingCharsPerSec = 14.5;
/** Minimum dwell before switching to the next emotion so closely placed cues never flash invisibly. */
export const MinBeatDwellSec = 1.25;
/** Minimum hold after the final expression before a live wolf avatar relaxes back to 'normal'. */
export const FinalBeatHoldSec = 2.8;

export interface TimedBeat {
    at: number;                 // Seconds after post start when this expression triggers.
    offset: number;             // Character offset in the cleaned text.
    emotion: ExpressionId;
}

export interface ExpressionTimeline {
    beats: TimedBeat[];
    /** Total duration (seconds) until a live avatar should relax back to 'normal'. */
    duration: number;
}

/** Reading seconds across a slice of prose, including subtle natural pauses for punctuation. */
export function readingSeconds(slice: string): number {
    if (!slice) return 0;
    let pauses = 0;
    for (let i = 0; i < slice.length; ++i) {
        const ch = slice[i];
        if (ch === '.' || ch === '!' || ch === '?') pauses += 0.28;
        else if (ch === ',' || ch === ';' || ch === ':' || ch === '—' || ch === '–') pauses += 0.14;
    }
    return slice.length / ReadingCharsPerSec + pauses;
}

/**
 * Compute natural reading-pace trigger times (in seconds from post start) for a message's expression beats.
 * If the first beat starts past offset 0, the speaker starts in 'normal' and shifts when the reader reaches that beat.
 */
export function buildExpressionTimeline(text: string, beats: readonly ExpressionBeat[]): ExpressionTimeline {
    if (!beats.length) return {beats: [], duration: 0};
    const timed: TimedBeat[] = [];
    let prevOffset = 0;
    let prevTime = 0;

    for (let i = 0; i < beats.length; ++i) {
        const b = beats[i];
        const clamped = Math.max(0, Math.min(text.length, b.offset));
        if (i === 0 && clamped === 0) {
            timed.push({at: 0, offset: 0, emotion: b.emotion});
            prevOffset = 0;
            prevTime = 0;
            continue;
        }
        const delta = readingSeconds(text.slice(prevOffset, clamped));
        const at = i === 0
            ? Math.max(0.6, delta)
            : Math.max(prevTime + MinBeatDwellSec, prevTime + delta);
        timed.push({at, offset: clamped, emotion: b.emotion});
        prevOffset = clamped;
        prevTime = at;
    }

    const tail = readingSeconds(text.slice(prevOffset));
    const hold = text.length === 0 ? 4.5 : Math.min(7.5, Math.max(FinalBeatHoldSec, tail + 2.2));
    return {beats: timed, duration: prevTime + hold};
}

/**
 * Which expression is active at `elapsed` seconds into a timeline.
 * - `holdFinal = true` (e.g. Story Feed cards): stays on the last expression once playback completes.
 * - `holdFinal = false` (e.g. live map / Stage / In Sight): resets to 'normal' once `duration` passes.
 */
export function expressionAtTime(timeline: ExpressionTimeline, elapsed: number, holdFinal = true): {emotion: ExpressionId; beatIndex: number; active: boolean} {
    if (!timeline.beats.length) return {emotion: 'normal', beatIndex: -1, active: false};
    if (!holdFinal && elapsed >= timeline.duration) return {emotion: 'normal', beatIndex: -1, active: false};
    let beatIndex = -1;
    let emotion: ExpressionId = 'normal';
    for (let i = 0; i < timeline.beats.length; ++i) {
        if (elapsed >= timeline.beats[i].at) {
            beatIndex = i;
            emotion = timeline.beats[i].emotion;
        } else break;
    }
    return {emotion, beatIndex, active: elapsed < timeline.duration};
}
