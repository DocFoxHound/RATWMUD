// Fights (Docs/Design/33-combat.md) as the page receives them: the arena a fighter or watcher is in, the red squares
// an onlooker sees, a challenge waiting for an answer. The rules are the server's (Core/RatwBattle.cpp); nothing here
// decides a hit, a turn or a death.
import {arr, bool, num, obj, objects, str, type Json} from './json.ts';

/** A piece of armour or a weapon a fighter has on (doc 35): where (a wear slot or "mouth"), what, and how much it protects. */
export interface GearView {
    place: string;
    name: string;
    weapon: boolean;
    protect: number;
}

/** An animal in a hunt (doc 41). */
export interface AnimalView {
    species: string;
    glyph: string;
    color: string;              // "#rrggbb".
    aware: boolean;
    notice: number;             // What it has made of this wolf (doc 40, hunts): 0 nothing, 1 suspicious ("?"), 2 alert ("!").
    // Game that runs (doc 53): 'grazing', 'watching', 'fleeing' or 'calming' ('' for one that fights); how near a
    // watched wolf may come before it bolts; whom it watches, and whether that is this wolf.
    state: string;
    flight: number;
    watching: string;
    watchingYou: boolean;
}

export interface FighterView {
    id: string;
    name: string;
    side: number;
    x: number;
    y: number;
    facing: number;             // Eighths of a turn from east (y down).
    status: string;             // "fighting", "downed", "dead".
    npc: boolean;
    away: boolean;
    label: string;              // "Unhurt", "Scratched", "Wounded", "Badly hurt", "Limping", "Downed", "Dead".
    health: number;
    downedLeft: number;         // Seconds, for one's own side's Downed; 0 otherwise.
    mouth: string;              // "sword" when one is held in the jaws.
    burning: number;            // Turns of Burning left.
    casting: boolean;           // Gathering fire (the tell).
    truce: boolean;             // Agreed to the truce on offer.
    meter: number;              // Initiative, 0..100 as last sent; it fills at `rate` a second until full.
    rate: number;
    acting: boolean;            // Taking a turn now (several may be at once: doc 33).
    turnLeft: number;           // Seconds left in it, when acting.
    armour: ArmourView | null;  // Armour worn (doc 35, Part 8), by hit zone; and what it takes off the bar's DEX.
    stalking: boolean;          // Moving crouched (doc 40): quiet, half the move, harder to see.
    unseen: boolean;            // Sneaking in unseen (doc 40): one's own side's wolf the other side hasn't noticed yet.
    ready: boolean;             // Ready, in the positioning phase.
    hidden: boolean;            // A stalking foe this wolf has lost (doc 40): x, y are where it was last seen, seenAgo since.
    seenAgo: number;
    guarding: boolean;          // On guard (doc 37): harder to hit, turning to meet a blow, until their next turn.
    walk: Tile[];               // Walking there: the tiles still to go (doc 37: a turn shown, not just run).
    appearance: Json | null;    // How they look, for the fight screen's portraits (doc 37).
    animal?: AnimalView | null; // Game in a hunt (doc 41): drawn as its own glyph, and whether it has noticed the hunters.
    waiting?: boolean;          // One's own side lying in wait (doc 53): it springs on game stepping beside it.
    lifeStage: string;
    stamina: number;            // Everyone's (−1 if not sent).
    mana: number;               // The Gifted's (−1 otherwise), out of manaMax.
    manaMax: number;
    regen: number;              // Stamina back at the start of their next turn (doubled resting).
    fillSeconds: number;        // How long their initiative bar takes to fill from empty.
    resting: boolean;           // Resting this turn (no move): twice the stamina back at the next.
    injuries: InjuryView[];
    gear: GearView[];           // Armour and weapons, where they are (doc 35): the card's little doll.     // What is wrong with them, named (doc 38): on their card, never drawn on them.
    odds: StrikeOdds | null;    // A foe, as this wolf would strike them from where it stands now.
    fx: GiftFx[];               // What Gifts have put on them (doc 43), named, with what each does.
    gift: string;               // Their Gift's family ("" for none), and whether Quickened.
    quickened: boolean;
    intent: PlanView | null;    // Read the Line (doc 43): where a foe means to go and whom to strike.
}

/** An effect a Gift has put on a fighter (doc 43): "frozen", "doomed", "Holding Crush"... and its turns left (-1 the fight). */
export interface GiftFx {
    id: string;
    name: string;
    does: string;
    turns: number;
}

/**
 * One of this wolf's Gift's fight abilities (doc 43): how it is aimed (`target`: "self", "foe", "ally", "downed", "any",
 * "tile", "dir", "shape", "foe+tile", "passive"), how far, its mana, and whether it can be used now (`why` not).
 */
export interface GiftOption {
    id: string;
    name: string;
    kind: string;               // "instant", "gathered", "channelled", "reaction", "fightlong", "passive", "shape", "twoturn".
    target: string;
    range: number;
    tiles: number;              // A shape's most tiles; an area's size.
    mana: number;
    perTurn: number;
    perTile: number;
    ready: boolean;
    why: string;
    on: boolean;                // Held, armed, on for the fight, or always on.
    cooldown: number;
    summary: string;
}

/** What a Gift has left on the arena's ground (doc 43). */
export interface GroundMark {
    x: number;
    y: number;
    kind: string;               // "fire", "fissure", "wall", "loose", "slick", "water", "well".
}

/** Armour by hit zone (doc 35, Part 8): on the head, throat, body or legs, the piece and what it takes off a cut and a bite. */
export interface ArmourView {
    dex: number;
    zones: Array<{zone: string; piece: string; cut: number; thrust: number}>;
}

/** An injury or condition, named, with what it does. */
export interface InjuryView {
    kind: string;
    name: string;
    does: string;
}

/** A blow from where this wolf stands now: the chance it lands (percent), its usual damage, and whether it reaches. */
export interface StrikeOdds {
    hit: number;
    base: number;               // The chance head on; from the side +10, from behind +20 (doc 33), within 20–95.
    damage: number;
    reach: boolean;
    ambush: boolean;            // They haven't noticed this wolf (doc 40): the first blow is an ambush.
    why: string;                // Game that runs (doc 53): what its dodge is by ("unaware", "driven", "watching you"...).
}

export type Tile = [number, number];

/** A player's turn, in seconds (battle::TurnSeconds); typing a line adds as much again, once. */
export const TurnSeconds = 20;

export interface CastView {
    caster: string;
    spell: string;              // "flame", or the Gift's ability ("heat_lance", "wave"...).
    meter: number;
    quickened: boolean;
    tiles: Tile[];
    left: number;               // Seconds until it goes off (a countdown everyone sees), and how long it gathers.
    of: number;
}

export interface BattleLine {
    seq: number;
    kind: string;
    text: string;
    actor: string;
    target: string;
    tiles: Tile[];
}

export interface BattleView {
    id: string;
    over: boolean;
    banner: string;
    pvp: boolean;
    hunt: boolean;              // A hunt (doc 41): the other side is game.
    terms: string;              // "blood", "yield" or "death" (doc 37).
    crime: boolean;             // A resident set on: the watch will hear.
    yieldBy: string;            // Who offers to yield, awaiting an answer.
    arena: {x: number; y: number; w: number; h: number};
    rows: string[];             // The arena's ground, a row a tile, from its top left.
    observer: boolean;
    side: number;
    status: string;
    struggling: boolean;
    canStruggle: boolean;
    turn: string;
    turnLeft: number;
    moved: boolean;
    acted: boolean;
    drew: boolean;              // A sword taken up or put away this turn (part of the move: doc 37).
    faced: boolean;             // This turn's facing used (doc 33): move, action and facing all used, the turn ends itself.
    round: number;
    watching: number;
    fighters: FighterView[];
    reach: Array<[number, number]>;      // On one's turn, where the move can go; planning, where the next turn's could.
    // Planning ahead while one's bar fills (doc 37, phase 5): whether one can now, what is planned (played as the turn
    // comes), and how much faster the bars fill while no one is deciding (no dead air).
    planning: boolean;
    plan: PlanView | null;
    stalking: boolean;          // This wolf, stalking (doc 40).
    aim: string;                // The hit zone this wolf aims for ("head", "throat", "body", "legs"), "" for wherever.
    // The positioning phase (doc 40): on; seconds left; this wolf ready; its side's ground row by row ('1' may be taken,
    // '0' its half but cut off from the fight, '#' no one can stand, '.' the other side's half).
    placing: boolean;
    placingLeft: number;
    ready: boolean;
    placeRows: string[];
    wind: {dir: number; strength: number};  // Over the arena: heading (east 0, south π/2) and 0..1.
    haste: number;
    rpPace: boolean;
    log: BattleLine[];
    // This wolf's own means: what is in its jaws, swords carried, a Gift and its mana; burning, gathering fire.
    mouth: string;
    swords: number;
    gift: string;
    quickened: boolean;
    mana: number;
    flame: {length: number; angle: number; mana: number} | null;
    burning: number;
    casting: boolean;
    // This wolf's pace in the fight (the wheel), how far a move goes at it, a tile's stamina, resting this turn, its stats.
    pace: number;
    moveRange: number;
    tileStamina: number;
    resting: boolean;
    stats: {dex: number; baseDex: number; str: number; wis: number} | null;
    agreed: boolean;
    truceBy: string;
    casts: CastView[];
    drops: Array<{x: number; y: number; item: string}>;
    smoke: Tile[];
    ground: GroundMark[];       // What Gifts have left on the ground (doc 43).
    gifts: GiftOption[];        // This wolf's Gift's fight abilities.
    channel: string;            // The ability it holds now ("" for none).
    manaMax: number;
}

/** A turn planned ahead: a tile to go to (`move`), an action and its target (a fighter's id; fire, "x,y"). */
export interface PlanView {
    move: Tile | null;
    act: string;
    target: string;
}

export interface GroundView {
    id: string;
    item: string;
    x: number;
    y: number;
    near: boolean;
}

export interface FightSquare {
    id: string;
    x0: number;
    y0: number;
    x1: number;
    y1: number;
    standing: [number, number];
    names: [string, string];
    round: number;
    over: boolean;
    canJoin: boolean;
    canObserve: boolean;
    watching: boolean;
    actions: number;
    latest: string;
    // A hunt (doc 53): whose, how many hunt, how many taken; Ask to join when it is closed to one.
    hunt: boolean;
    starter: string;
    hunters: number;
    taken: number;
    canAsk: boolean;
    // A spar (doc 53, 5): how many watch it.
    spar: boolean;
    watchers: number;
}

export interface ChallengeView {
    from: string;
    name: string;
    left: number;
    terms: string;
}

/** A fight's terms, in words: "to first blood", "until one yields", "until one goes down" (no player dies: doc 38). */
export function termsWords(terms: string): string {
    return terms === 'blood' ? 'to first blood' : terms === 'yield' ? 'until one yields' : terms === 'spar' ? 'as a spar (bruises only)'
        : 'until one goes down';
}

export function readBattle(snapshot: Json | null): BattleView | null {
    const b = obj(snapshot, 'battle');
    if (!b) return null;
    const arena = obj(b, 'arena');
    const you = obj(b, 'you');
    const pair = (v: unknown): [number, number] | null =>
        Array.isArray(v) && v.length === 2 && typeof v[0] === 'number' && typeof v[1] === 'number' ? [v[0], v[1]] : null;
    const tiles = (list: unknown[]): Tile[] => list.map(pair).filter((p): p is Tile => p !== null);
    return {
        id: str(b, 'id'),
        over: bool(b, 'over'),
        banner: str(b, 'banner'),
        pvp: bool(b, 'pvp'),
        hunt: bool(b, 'hunt'),
        terms: str(b, 'terms', 'death'),
        crime: bool(b, 'crime'),
        yieldBy: str(b, 'yieldBy'),
        arena: {x: Math.trunc(num(arena, 'x')), y: Math.trunc(num(arena, 'y')), w: Math.trunc(num(arena, 'w')), h: Math.trunc(num(arena, 'h'))},
        rows: arr(b, 'rows').filter((r): r is string => typeof r === 'string'),
        observer: bool(you, 'observer', true),
        side: Math.trunc(num(you, 'side', -1)),
        status: str(you, 'status'),
        struggling: bool(you, 'struggling'),
        canStruggle: bool(you, 'canStruggle'),
        turn: str(b, 'turn'),
        turnLeft: num(b, 'turnLeft'),
        moved: bool(b, 'moved'),
        acted: bool(b, 'acted'),
        faced: bool(b, 'faced'),
        drew: bool(b, 'drew'),
        round: Math.trunc(num(b, 'round')),
        watching: Math.trunc(num(b, 'watching')),
        fighters: objects(b, 'fighters').map(f => ({
            id: str(f, 'id'), name: str(f, 'name'), side: Math.trunc(num(f, 'side')), x: Math.trunc(num(f, 'x')),
            y: Math.trunc(num(f, 'y')), facing: Math.trunc(num(f, 'facing')), status: str(f, 'status', 'fighting'),
            npc: bool(f, 'npc'), away: bool(f, 'away'), label: str(f, 'label'), health: num(f, 'health'),
            downedLeft: num(f, 'downedLeft'), mouth: str(f, 'mouth'), burning: Math.trunc(num(f, 'burning')),
            gear: objects(f, 'gear').map(g => ({place: str(g, 'place'), name: str(g, 'name'), weapon: bool(g, 'weapon'), protect: num(g, 'protect')})),
            casting: bool(f, 'casting'), truce: bool(f, 'truce'), meter: num(f, 'meter'), rate: num(f, 'rate'),
            acting: bool(f, 'acting'), turnLeft: num(f, 'turnLeft'), walk: tiles(arr(f, 'walk')), guarding: bool(f, 'guarding'), stalking: bool(f, 'stalking'),
            hidden: bool(f, 'hidden'), seenAgo: num(f, 'seenAgo'), unseen: bool(f, 'unseen'), ready: bool(f, 'ready'),
            armour: obj(f, 'armour') ? {dex: num(obj(f, 'armour'), 'dex'), zones: objects(obj(f, 'armour'), 'zones').map(z => ({zone: str(z, 'zone'),
                piece: str(z, 'piece'), cut: num(z, 'cut'), thrust: num(z, 'thrust')}))} : null,
            appearance: obj(f, 'appearance'), lifeStage: str(f, 'lifeStage', 'adult'),
            animal: obj(f, 'animal') ? {species: str(obj(f, 'animal'), 'species'), glyph: str(obj(f, 'animal'), 'glyph', '?'),
                color: str(obj(f, 'animal'), 'color', '#b89a74'), aware: bool(obj(f, 'animal'), 'aware'),
                notice: num(obj(f, 'animal'), 'notice', bool(obj(f, 'animal'), 'aware') ? 2 : 0), state: str(obj(f, 'animal'), 'state'),
                flight: num(obj(f, 'animal'), 'flight'), watching: str(obj(f, 'animal'), 'watching'),
                watchingYou: bool(obj(f, 'animal'), 'watchingYou')} : null,
            waiting: bool(f, 'waiting'),
            stamina: num(f, 'stamina', -1), mana: num(f, 'mana', -1), manaMax: num(f, 'manaMax', 0),
            regen: num(f, 'regen'), fillSeconds: num(f, 'fillSeconds'), resting: bool(f, 'resting'),
            injuries: objects(f, 'injuries').map(i => ({kind: str(i, 'kind'), name: str(i, 'name'), does: str(i, 'does')})),
            odds: obj(f, 'odds') ? {hit: num(obj(f, 'odds'), 'hit'), base: num(obj(f, 'odds'), 'base', num(obj(f, 'odds'), 'hit')),
                damage: num(obj(f, 'odds'), 'damage'), reach: bool(obj(f, 'odds'), 'reach'), ambush: bool(obj(f, 'odds'), 'ambush'),
                why: str(obj(f, 'odds'), 'why')} : null,
            fx: objects(f, 'fx').map(x => ({id: str(x, 'id'), name: str(x, 'name'), does: str(x, 'does'), turns: Math.trunc(num(x, 'turns', -1))})),
            gift: str(f, 'gift'), quickened: bool(f, 'quickened'), intent: readPlan(obj(f, 'intent')),
        })),
        reach: arr(b, 'reach').map(pair).filter((p): p is [number, number] => p !== null),
        planning: bool(b, 'planning'),
        stalking: bool(b, 'stalking'),
        aim: str(b, 'aim'),
        placing: bool(b, 'placing'),
        placingLeft: num(b, 'placingLeft'),
        ready: bool(b, 'ready'),
        placeRows: arr(b, 'placeRows').filter((r): r is string => typeof r === 'string'),
        wind: {dir: num(obj(b, 'wind'), 'dir'), strength: num(obj(b, 'wind'), 'strength')},
        plan: readPlan(obj(you, 'plan')),
        haste: num(b, 'haste', 1),
        rpPace: bool(b, 'rpPace'),
        log: objects(b, 'log').map(l => ({seq: num(l, 'seq'), kind: str(l, 'kind'), text: str(l, 'text'), actor: str(l, 'actor'),
            target: str(l, 'target'), tiles: tiles(arr(l, 'tiles'))})),
        mouth: str(you, 'mouth'),
        swords: Math.trunc(num(you, 'swords')),
        gift: str(you, 'gift'),
        quickened: bool(you, 'quickened'),
        mana: num(you, 'mana'),
        flame: str(you, 'gift') === 'fire' && num(you, 'flameMana', 0) > 0 ? {length: num(you, 'flameLength', 3), angle: num(you, 'flameAngle', 23), mana: num(you, 'flameMana', 25)}
            : null,
        burning: Math.trunc(num(you, 'burning')),
        casting: bool(you, 'casting'),
        pace: Math.trunc(num(you, 'pace')),
        moveRange: Math.trunc(num(you, 'moveRange')),
        tileStamina: num(you, 'tileStamina'),
        resting: bool(you, 'resting'),
        stats: obj(you, 'stats') ? {dex: num(obj(you, 'stats'), 'dex'), baseDex: num(obj(you, 'stats'), 'baseDex'),
            str: num(obj(you, 'stats'), 'str'), wis: num(obj(you, 'stats'), 'wis')} : null,
        agreed: bool(you, 'truce'),
        truceBy: str(b, 'truceBy'),
        casts: objects(b, 'casts').map(c => ({caster: str(c, 'caster'), spell: str(c, 'spell', 'flame'), meter: num(c, 'meter'), quickened: bool(c, 'quickened'),
            tiles: tiles(arr(c, 'tiles')), left: num(c, 'left'), of: num(c, 'of')})),
        drops: objects(b, 'drops').map(d => ({x: Math.trunc(num(d, 'x')), y: Math.trunc(num(d, 'y')), item: str(d, 'item')})),
        smoke: tiles(arr(b, 'smoke')),
        ground: objects(b, 'ground').map(g => ({x: Math.trunc(num(g, 'x')), y: Math.trunc(num(g, 'y')), kind: str(g, 'kind')})),
        gifts: objects(you, 'gifts').map(g => ({id: str(g, 'id'), name: str(g, 'name'), kind: str(g, 'kind'), target: str(g, 'target'),
            range: Math.trunc(num(g, 'range')), tiles: Math.trunc(num(g, 'tiles')), mana: num(g, 'mana'), perTurn: num(g, 'perTurn'),
            perTile: num(g, 'perTile'), ready: bool(g, 'ready'), why: str(g, 'why'), on: bool(g, 'on'), cooldown: Math.trunc(num(g, 'cooldown')),
            summary: str(g, 'summary')})),
        channel: str(you, 'channel'),
        manaMax: num(you, 'manaMax'),
    };
}

function readPlan(p: Json | null): PlanView | null {
    if (!p) return null;
    return {move: typeof p.x === 'number' && typeof p.y === 'number' ? [p.x, p.y] : null, act: str(p, 'act'), target: str(p, 'target')};
}

export function readGround(snapshot: Json | null): GroundView[] {
    return objects(snapshot, 'ground').map(g => ({id: str(g, 'id'), item: str(g, 'item'), x: num(g, 'x'), y: num(g, 'y'), near: bool(g, 'near')}));
}

/** Eighths of a turn from east, for a step (dx, dy), as the server counts them. */
export function octant(dx: number, dy: number): number {
    if (dx === 0 && dy === 0) return 0;
    return ((Math.round(Math.atan2(dy, dx) / (Math.PI / 4)) % 8) + 8) % 8;
}

/** The tiles a flame from (x, y) toward (tx, ty) would take in (the server locks its own; this is the preview). */
export function coneTiles(b: BattleView, x: number, y: number, tx: number, ty: number, length: number, halfAngle: number): Tile[] {
    const out: Tile[] = [];
    if (tx === x && ty === y) return out;
    const aim = Math.atan2(ty - y, tx - x);
    const {x: ax, y: ay, w, h} = b.arena;
    for (let cy = ay; cy < ay + h; ++cy)
        for (let cx = ax; cx < ax + w; ++cx) {
            const dx = cx - x, dy = cy - y, far = Math.hypot(dx, dy);
            if (far < 0.5 || far > length + 0.5) continue;
            let off = Math.abs(Math.atan2(dy, dx) - aim) * 180 / Math.PI;
            if (off > 180) off = 360 - off;
            if (off <= halfAngle + 1e-6) out.push([cx, cy]);
        }
    return out;
}

export function readFights(snapshot: Json | null): FightSquare[] {
    return objects(snapshot, 'fights').map(f => ({
        id: str(f, 'id'), x0: num(f, 'x0'), y0: num(f, 'y0'), x1: num(f, 'x1'), y1: num(f, 'y1'),
        standing: [Math.trunc(num(f, 'standing0')), Math.trunc(num(f, 'standing1'))],
        names: [str(f, 'side0'), str(f, 'side1')],
        round: Math.trunc(num(f, 'round')), over: bool(f, 'over'), canJoin: bool(f, 'canJoin'),
        canObserve: bool(f, 'canObserve'), watching: bool(f, 'watching'), actions: Math.trunc(num(f, 'actions')), latest: str(f, 'latest'),
        hunt: bool(f, 'hunt'), starter: str(f, 'starter'), hunters: Math.trunc(num(f, 'hunters')), taken: Math.trunc(num(f, 'taken')),
        canAsk: bool(f, 'canAsk'), spar: bool(f, 'spar'), watchers: Math.trunc(num(f, 'watchers')),
    }));
}

export function readChallenge(snapshot: Json | null): ChallengeView | null {
    const c = obj(snapshot, 'challenge');
    return c ? {from: str(c, 'from'), name: str(c, 'name'), left: num(c, 'left'), terms: str(c, 'terms', 'yield')} : null;
}

/** Whether a fighter's own turn is now, and they may still do something with it. */
export function myTurn(b: BattleView | null, selfId: string): boolean {
    return !!b && !b.over && !b.observer && b.turn === selfId;
}

/** The fighter standing (or lying) on a tile, if any. */
export function fighterAt(b: BattleView, x: number, y: number): FighterView | undefined {
    return b.fighters.find(f => f.x === x && f.y === y && f.status !== 'fled');
}

/** The cell's rows with the arena's ground laid over them. */
export function arenaRows(rows: string[], b: BattleView): string[] {
    const out = rows.slice();
    const {x, y, w} = b.arena;
    b.rows.forEach((line, i) => {
        const row = out[y + i];
        if (row === undefined) return;
        if (row.length < x + w) return;
        out[y + i] = row.slice(0, x) + line.slice(0, w).padEnd(w, ' ') + row.slice(x + w);
    });
    return out;
}

/** What a fighter sees: the whole arena, lit; nothing outside it (only the fighters are in it). */
export function arenaSight(width: number, height: number, b: BattleView): string[] {
    const out: string[] = [];
    const {x, y, w, h} = b.arena;
    for (let ty = 0; ty < height; ++ty) {
        if (ty < y || ty >= y + h) {
            out.push('0'.repeat(width));
            continue;
        }
        out.push('0'.repeat(Math.max(0, x)) + '2'.repeat(Math.max(0, Math.min(w, width - x))) + '0'.repeat(Math.max(0, width - x - w)));
    }
    return out;
}

/** How full a fighter's initiative bar is now (0..1), from what was sent and the time since. */
export function meterNow(f: FighterView, since: number): number {
    return Math.max(0, Math.min(100, f.meter + f.rate * Math.max(0, since))) / 100;
}

/** How far apart two facings are, 0..4 eighths. */
export function octantGap(a: number, b: number): number {
    const d = (((a - b) % 8) + 8) % 8;
    return Math.min(d, 8 - d);
}

/** Where a blow from (x, y) comes at a wolf from: 'front', 'side' or 'back' of how it faces. */
export function quarter(foe: FighterView, x: number, y: number): 'front' | 'side' | 'back' {
    const gap = octantGap(foe.facing, octant(x - foe.x, y - foe.y));
    return gap >= 3 ? 'back' : gap === 2 ? 'side' : 'front';
}

/** The chance (percent) of a blow at `foe` from tile (x, y), by the rules the server rolls with. */
export function chanceFrom(foe: FighterView, x: number, y: number): number {
    if (!foe.odds) return 0;
    if (foe.odds.why) return foe.odds.hit;             // Game that runs (doc 53): its dodge, from any side.
    if (foe.odds.ambush) return foe.odds.hit;          // Unaware of this wolf (doc 40): as from behind, wherever it comes from.
    if (foe.guarding) return foe.odds.base;            // On guard, they turn to meet it: no side or back (doc 37).
    const q = quarter(foe, x, y);
    return Math.max(20, Math.min(95, foe.odds.base + (q === 'back' ? 20 : q === 'side' ? 10 : 0)));
}

/** Tiles apart, diagonals counting one (as reach is counted). */
export function apart(x: number, y: number, tx: number, ty: number): number {
    return Math.max(Math.abs(x - tx), Math.abs(y - ty));
}

/**
 * Where clicking a foe out of reach would step to: the lit tile nearest them (the nearer to oneself on a tie), and
 * whether a blow reaches from there. Null when one can't move now.
 */
export function stepToward(b: BattleView, me: FighterView, foe: FighterView, range: number): {x: number; y: number; reaches: boolean} | null {
    if (b.moved || !b.reach.length) return null;
    let best: [number, number] | null = null;
    for (const [x, y] of b.reach)
        if (!best || apart(x, y, foe.x, foe.y) < apart(best[0], best[1], foe.x, foe.y) || (apart(x, y, foe.x, foe.y) === apart(best[0], best[1], foe.x, foe.y) &&
            apart(x, y, me.x, me.y) < apart(best[0], best[1], me.x, me.y)))
            best = [x, y];
    return best ? {x: best[0], y: best[1], reaches: apart(best[0], best[1], foe.x, foe.y) <= range} : null;
}

/** A path from one's tile to a lit one, through lit tiles (eight ways), for showing where a move goes. */
export function pathTo(b: BattleView, from: Tile, to: Tile): Tile[] {
    const lit = new Set(b.reach.map(([x, y]) => `${x},${y}`));
    lit.add(`${from[0]},${from[1]}`);
    const back = new Map<string, string>();
    const start = `${from[0]},${from[1]}`, goal = `${to[0]},${to[1]}`;
    const queue = [start];
    back.set(start, '');
    while (queue.length) {
        const at = queue.shift()!;
        if (at === goal) break;
        const [x, y] = at.split(',').map(Number);
        for (const [dx, dy] of [[1, 0], [-1, 0], [0, 1], [0, -1], [1, 1], [1, -1], [-1, 1], [-1, -1]]) {
            const next = `${x + dx},${y + dy}`;
            if (lit.has(next) && !back.has(next)) {
                back.set(next, at);
                queue.push(next);
            }
        }
    }
    if (!back.has(goal)) return [from, to];
    const out: Tile[] = [];
    for (let at = goal; at; at = back.get(at) ?? '') out.unshift(at.split(',').map(Number) as Tile);
    return out;
}

/** Seconds until a fighter's bar is full (0 when it is, or they are acting). */
export function secondsToTurn(f: FighterView, since: number): number {
    if (f.acting) return 0;
    const now = meterNow(f, since) * 100;
    return f.rate > 0 ? Math.max(0, (100 - now) / f.rate) : now >= 100 ? 0 : Infinity;
}

/** Seconds as m:ss. */
export function clockLabel(seconds: number): string {
    const s = Math.max(0, Math.round(seconds));
    return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`;
}

/** The tips that fit the fight as it stands, first first (doc 37, phase 7): where each sits over the map. */
export function fightTips(b: BattleView, me: FighterView, mine: boolean): Array<{id: string; where: 'top' | 'right' | 'bottom'; text: string}> {
    const out: Array<{id: string; where: 'top' | 'right' | 'bottom'; text: string}> = [];
    if (me.status !== 'fighting') return out;
    if (b.placing) {
        out.push({id: 'place', where: 'top', text: 'Take your ground: click a green tile on your side (red is cut off from the fight), turn, and Ready.'});
        return out;
    }
    const fightingFoes = b.fighters.filter(f => f.side !== me.side && f.status === 'fighting');
    const foes = fightingFoes.length > 0;
    const nearestFoe = fightingFoes.slice().sort((a, c) => apart(me.x, me.y, a.x, a.y) - apart(me.x, me.y, c.x, c.y))[0];
    const needsTurn = !!nearestFoe && octantGap(me.facing, octant(nearestFoe.x - me.x, nearestFoe.y - me.y)) >= 2;
    if (mine && needsTurn) {
        out.push({id: 'face', where: 'top', text: 'Face your enemy to strike: press Q or E, drag from your wolf toward them, or click a golden arrow on your tile (free).'});
    }
    if (mine) out.push({id: 'turn', where: 'top', text: 'Your turn: click a lit tile to move and a foe to strike. Press Q / E or drag from your wolf to turn (free).'});
    if (mine && !b.acted && foes)
        out.push({id: 'odds', where: 'right', text: 'Point at a foe, or their card, to see your chance: from their side it is better, from behind better still.'});
    if (mine && (b.moved || b.acted)) out.push({id: 'end', where: 'bottom', text: 'Out of moves? Click End turn (Space) so your initiative bar starts filling right away.'});
    if (!mine && b.planning)
        out.push({id: 'plan', where: 'top', text: 'While your bar fills, plan your turn: click where to go and whom to strike. It plays as your turn comes.'});
    return out;
}

/** Where a blow at a foe from a tile counts as coming from, for its badge: "ambush" when they haven't noticed (doc 40). */
export function strikeFrom(foe: FighterView, x: number, y: number): 'front' | 'side' | 'back' | 'ambush' {
    return foe.odds?.ambush ? 'ambush' : quarter(foe, x, y);
}

/** Ground a stalker can hide in (doc 40): tall grass, ferns, reeds, a shrub, heather. */
export function coverTile(glyph: string): boolean {
    return glyph === '"' || glyph === '&' || glyph === 'E' || glyph === 'B' || glyph === '5';
}

/** The hit zones one may aim for, in the order the Aim button steps through them (doc 40); "" is wherever it lands. */
export const AimZones = ['', 'throat', 'head', 'body', 'legs'];

/** The next zone to aim for after this one. */
export function nextAim(aim: string): string {
    return AimZones[(AimZones.indexOf(aim) + 1) % AimZones.length];
}

/** Whether this wolf may take that tile in the positioning phase (doc 40): its own half, ground that reaches the fight. */
export function placeAt(b: BattleView, x: number, y: number): '1' | '0' | '#' | '.' | '' {
    const row = b.placeRows[y - b.arena.y];
    const c = row?.[x - b.arena.x] ?? '';
    return c === '1' || c === '0' || c === '#' || c === '.' ? c : '';
}

/** The colour of a Gift family's magic (Data/Gifts/families.json's own): its spells, its marks on the ground. */
export const FamilyColours: Record<string, string> = {fire: '#d8643a', earth: '#9a7a4e', water: '#3f86c4', wind: '#8fb8a8', sound: '#b07cc6',
    blinker: '#6f7fd8', gravity: '#7a6a9a', seer: '#c9a640', death_walker: '#8a8a8a'};

/** The family an ability belongs to, from its id (the fight's own spells: "flame" is fire). */
export function familyOfSpell(b: BattleView, caster: string): string {
    return b.fighters.find(f => f.id === caster)?.gift || 'fire';
}

/** The tiles in a line from (x, y) toward (tx, ty), out to `length` (the server's lineOut). */
export function lineTiles(x: number, y: number, tx: number, ty: number, length: number): Tile[] {
    const dx = tx - x, dy = ty - y, n = Math.max(Math.abs(dx), Math.abs(dy));
    const out: Tile[] = [];
    if (n < 1) return out;
    for (let i = 1; i <= length; ++i) out.push([x + Math.round(dx / n * i), y + Math.round(dy / n * i)]);
    return out;
}

/** The tiles a Gift aimed from (x, y) at (tx, ty) would cover, for the preview while aiming (the server locks its own). */
export function giftArea(b: BattleView, g: GiftOption, x: number, y: number, tx: number, ty: number): Tile[] {
    const id = g.id;
    if (id === 'flamethrower') return coneTiles(b, x, y, tx, ty, 5, 35);
    if (id === 'shatterhowl') return coneTiles(b, x, y, tx, ty, 5, 30);
    if (id === 'heat_lance' || id === 'pressure_jet' || id === 'battering_gust') return lineTiles(x, y, tx, ty, g.range);
    if (id === 'wave') {
        const dx = Math.sign(tx - x), dy = Math.sign(ty - y), out: Tile[] = [];
        if (!dx && !dy) return out;
        for (let i = 1; i <= g.range; ++i) for (let w = -1; w <= 1; ++w) out.push([x + dx * i - dy * w, y + dy * i + dx * w]);
        return out;
    }
    if (id === 'flood' || id === 'clear_the_air' || id === 'smother_to_smoke') {
        const out: Tile[] = [];
        for (let dy = -1; dy <= 1; ++dy) for (let dx = -1; dx <= 1; ++dx) out.push([tx + dx, ty + dy]);
        return out;
    }
    if (id === 'pressure_drop') return [[tx, ty], [tx + 1, ty], [tx, ty + 1], [tx + 1, ty + 1]];
    if (id === 'well') {
        const out: Tile[] = [];
        for (let dy = -3; dy <= 3; ++dy) for (let dx = -3; dx <= 3; ++dx) out.push([tx + dx, ty + dy]);
        return out;
    }
    return [[tx, ty]];
}

/** The tiles around oneself a Gift used on oneself covers (Blastwave, Thunderclap...), for its preview. */
export function selfArea(g: GiftOption, x: number, y: number): Tile[] {
    const r = g.id === 'blastwave' || g.id === 'whirlwind' ? 1 : g.id === 'thunderclap' ? 2 : g.id === 'dread_note' ? 4 :
        g.id === 'weightless' ? 5 : g.id === 'hush' ? 2 : g.id === 'steady_beat' || g.id === 'shared_sight' ? 3 : g.id === 'heat_sense' || g.id === 'feel_footfalls' ? 6 : 0;
    const out: Tile[] = [];
    for (let dy = -r; dy <= r; ++dy) for (let dx = -r; dx <= r; ++dx) if (dx || dy || !r) out.push([x + dx, y + dy]);
    return out;
}
