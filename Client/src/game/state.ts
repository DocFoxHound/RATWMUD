// The game screen's state and rules: SRatwGame (UI/SRatwGame.cpp) without its drawing. The client is a projection of
// observer-filtered server data; no simulation lives here. paint.ts draws it; view.ts connects it to the page.
import {Cinematic} from './cinematic.ts';
import {storyCommand} from '../ui/hud/storyteller.ts';
import {arr, bool, boundedNum, clamp, envNumber, explicitTrue, isObject, num, obj, objects, str, wholeCount, type Json} from './json.ts';
import type {LetterDraft} from '../ui/hud/letters.ts';
import {heightFromChar, type EnvironmentView, type ScentCue} from './labels.ts';
import {MotionBuffer} from './motionBuffer.ts';
import {Ambient} from './ambient.ts';
import {contains, rect, type Rect} from '../ui/painter.ts';
import {FarAway, type MotionFrame} from '../net/motion.ts';
import type {DoorState, FringeGround, Walker} from './walker.ts';
import {bandFits, bandSpot} from './fringe.ts';
import {screenRect, shadeRow} from './screen.ts';
import {placeAt, apart, arenaRows, arenaSight, fighterAt, myTurn, octant, readBattle, stepToward, readChallenge, readFights, readGround, type BattleLine, type BattleView,
    type ChallengeView, type FightSquare, type GroundView, type GearView, type GiftOption, type Tile} from './battle.ts';
import {FightEffects} from './fightFx.ts';

/** One entry in the story per fight (Docs/Design/18-combat-presentation.md): the latest, and all of it when expanded. */
export interface EncounterView {
    id: string;
    lines: BattleLine[];
    actions: number;
    latest: string;
    over: boolean;
    expanded: boolean;
    version: number;
}
import {inParty, readParty, type PartyView} from './party.ts';
import {readRealm, type RealmMap} from './realm.ts';
import {wolfInWorld} from './minimap.ts';
import {bubbleSeconds, bubbleText, spokenWords} from './bubbles.ts';
import {askText} from '../ui/dialog.ts';
import {commandToRun, runCommand, slashSuggestions, wheelCommands, type SlashCommand} from './commands.ts';
import {activeSlashAtCaret, buildExpressionTimeline, expressionAtTime, expressionSuggestions, isExpressionId, parseExpressionTags, resolveExpression,
    type ExpressionBeat, type ExpressionId, type ExpressionSpec, type ExpressionTimeline} from './expressions.ts';
import {FlatWheel, wheelEntries, wheelInGroup} from './wheel.ts';
import {basketKey, shopOf} from './shop.ts';
import {chooseMessage, dialogueKey, dialogueReach, moveSelection, newDialogueUi, readDialogue, roleEntry, sayMessage, workEntry, type Dialogue} from './dialogue.ts';

export interface Post {
    id: string;
    speaker: string;
    to: string[];               // Whom it was meant for, as this player can tell ("you", a name, "someone").
    text: string;
    channel: string;
    kind: string;
    color: number;
    revealed: number;
    postedAt: number;
    system: boolean;
    party: boolean;             // Said in character to the speaker's party, and this player is in it (doc 32).
    chapter?: boolean;          // Said in character to the speaker's Chapter, and this player is in it.
    encounter?: EncounterView;  // The story's one entry for a fight (doc 18), kept up to date in place.
    muffled?: boolean;          // Said around a sword held in the jaws (doc 33).
    faint?: boolean;            // A voice heard, not a word of it made out.
    with?: string;              // A private message (doc 50): the friend it is with, by handle...
    outgoing?: boolean;         // ...whether it is one's own copy...
    kept?: boolean;             // ...or was kept for one while away (or, one's own, kept for a friend away)...
    sentAt?: number;            // ...and when it was sent (Unix seconds).
    // The scene a line belongs to (doc 51, §7), as far as this player may know: their own, or an Open or Knock scene's
    // door and place, with its colour. Absent for ordinary talk, a Private scene's included.
    scene?: {mine: boolean; colour: string; openness: string; place: string};
    sequence?: number;          // The line's number, for muting, blocking or reporting its author (doc 50): never their id.
    speakerId?: string;         // Who said it, only when this wolf could see them say it (doc 80); absent otherwise.
    face?: {appearance: Json | null; artwork: string};   // The speaker's look when it was said: its face beside the line.
    /** Ordered facial-expression beats parsed from inline /emotion tags, with reading-pace playback timing. */
    expressions?: ExpressionBeat[];
    expressionTimeline?: ExpressionTimeline;
    /** Optional override start clock when the reader clicks a post's portrait to replay its expression sequence. */
    replayAt?: number;
}

/** The ground's wheel (a right-click on the map, on no one): its menu's target. */
export const GroundTarget = '@here';

export interface LandmarkView {
    id: string;
    name: string;
    kind: string;
    x: number;
    y: number;
    glyph: string;
    discovered: boolean;
    concealed?: boolean;
    scentOnly?: boolean;
    scentSummary: string;
    hasScent: boolean;
    hasLook: boolean;
    hasListen: boolean;
    hasSearch: boolean;
}

export interface ScentInterestPoint {
    id: string;
    kind: string; // 'wolf' | 'hiding_wolf' | 'wolf_trail' | 'trail_scent' | 'quarry_scent'
    x: number;
    y: number;
    strength: number;
    windborne: boolean;
    age?: number;
}

export interface AcousticField {
    x0: number;
    y0: number;
    w: number;
    h: number;
    dist: Float32Array;
    wallBounce: Uint8Array;
}

export interface SoundWave {
    x: number;
    y: number;
    bornAt: number;
    loudness: number; // 0.25..1.0
    kind: string;     // 'step' | 'voice' | 'fight' | 'knock' | 'rattle'
    alwaysVisible?: boolean;
    field?: AcousticField;
}

export interface DiscoveredLandmarkPin {
    id: string;
    name: string;
    kind: string;
    cell: string;
    x: number;
    y: number;
    wx: number;
    wy: number;
    glyph: string;
}

export interface DiscoveryBanner {
    id: string;
    name: string;
    kind: string;
    glyph: string;
    scentSummary: string;
    until: number;
}

export interface Hit {
    rect: Rect;
    action: string;
    target: string;
}

export interface EntityView {
    id: string;
    name: string;
    kind: string;
    state: string;
    actions: string[];
    words?: Record<string, string>;   // Plain words the server gave for actions that carry an id ("take k460").
    x: number;
    y: number;
    facing: number;
    motion: MotionBuffer;
    color: number;
    self: boolean;
    typing: boolean;
    speaking: boolean;
    moving: boolean;
    spokenAt: number;
    work: string;               // A resident's trade, as the server gives it ('' for players).
    hostile: boolean;
    rel: string;                // Who they are to this wolf (doc 32): 'party', 'chapter', 'hostile' or ''.
    colour: string;             // A Chapter mate's Chapter colour ("#rrggbb").
    why: string;                // Why hostile: 'bandit', 'fighting you', 'fought your party'...
    appearance: Json | null;
    lifeStage: string;
    artwork: string;            // An uploaded portrait this player may see ('' for none).
    gear: GearView[];           // Armour and weapons they have on, plain to see (doc 35).
    rp: string;                 // A player's status mark (doc 50): 'ooc', 'lfs', 'quill', or '' for in character.
    currently: string;          // Their Currently line ("mending nets by the pier"), '' for none.
    walkup: boolean;            // Fine to approach unannounced.
    handle: string;             // A friend who shares their character with you: their handle ('' otherwise; doc 50).
    noted: boolean;             // On one's Known wolves with a note (doc 50)...
    unread: boolean;            // ...or with a profile changed since one last looked.
    nc: boolean;                // New to these parts: a newcomer's account (doc 52).
    mentor: boolean;            // Mentors newcomers (doc 52)...
    mentorFree: boolean;        // ...and, for a newcomer's eyes, is free to take one now: marked on the map.
    groomed?: boolean;          // Freshly groomed by another (doc 55, 7): anyone who looks sees it.
    beyond?: boolean;           // In a cell beside this one, on the screen past a seam (doc 80): placed in this cell's tiles.
    visionConeRange?: number;   // Directional sight cone range for patrolling guards (0 = none).
    visionConeAngle?: number;   // Half-angle in radians of the directional sight cone.
    placed?: boolean;           // The own wolf has been drawn once (it then eases instead of jumping).
    // The last line heard from them, for its bubble over them (bubbles.ts), while it lasts; its colour is theirs.
    said?: string;
    saidAt?: number;
    saidUntil?: number;
    saidColor?: number;
    /** Live facial-expression timeline playing on this wolf (resets cleanly to 'normal' once finished). */
    expressionTimeline?: ExpressionTimeline;
    expressionStartedAt?: number;
}

/** The live expression currently worn by a wolf on the map, Stage, or In Sight (defaults & resets to 'normal'). */
export function entityExpression(view: EntityView | undefined, clock: number): ExpressionId {
    if (!view?.expressionTimeline || view.expressionStartedAt === undefined) return 'normal';
    return expressionAtTime(view.expressionTimeline, Math.max(0, clock - view.expressionStartedAt), false).emotion;
}

/** The expression currently displayed on a Story Feed post card (plays beats at reading pace, rests on final). */
export function postExpression(post: Post, clock: number): {emotion: ExpressionId; beatIndex: number; active: boolean} {
    if (!post.expressionTimeline || !post.expressionTimeline.beats.length) return {emotion: 'normal', beatIndex: -1, active: false};
    const start = post.replayAt ?? post.postedAt;
    return expressionAtTime(post.expressionTimeline, Math.max(0, clock - start), true);
}

/** A single item in the unified composer autocomplete popup: either a game slash command or an inline expression. */
export type ComposerSuggestion =
    | {kind: 'command'; command: SlashCommand}
    | {kind: 'expression'; spec: ExpressionSpec; replaceStart: number; replaceEnd: number};

/** The composer, a real text box on the page (or a stand-in in tests). */
export interface Composer {
    text: string;
    caret?: number;
    focus(): void;
    blur(): void;
    insertNewline(): void;
    replaceRange?(start: number, end: number, insert: string): void;
}

export interface KeyInput {
    code: string;               // KeyboardEvent.code: a physical key, whatever the layout.
    shift?: boolean;
    alt?: boolean;
    ctrl?: boolean;
}

const MovementKeys = ['KeyW', 'KeyA', 'KeyS', 'KeyD'];
const BodyWidth = 0.5;                                  // Two wolves' bodies (Core/RatwStep.h: twice BodyRadius).
const MaxTargets = 4;
// The World Map's scales (pixels a tile): from the whole realm on a screen to eight pixels a tile.
export const WorldScaleMin = 0.02, WorldScaleMax = 8;
/** The story column's presets (CSS pixels): balanced, wide, text-first, compact. */
export const StoryWidths = [460, 600, 760, 360];
const KnownWeather = ['overcast', 'rain', 'storm', 'fog', 'snow', 'sandstorm'];
export const DevWeathers = ['clear', 'overcast', 'rain', 'storm', 'fog', 'snow', 'sandstorm'];

function defaultEnvironment(): EnvironmentView {
    return {weather: 'clear', intensity: 1, phase: 'day', lightingTone: 'neutral', lightSource: 'daylight', hour: 12, daylight: 1,
        illumination: 1, artificialLight: 0, daylightAccess: 1, glowStrength: 0, sight: 1, hearing: 1, scent: 1, movement: 1};
}

/** Whether "my scene only" (doc 51, §7) keeps a line: its own scene's, one's own, the world's, or one meant for them. */
export function keptByMyScene(post: Post, selfName: string): boolean {
    return post.system || !!post.scene?.mine || !!post.outgoing || post.speaker === selfName || post.to.includes('you');
}

export interface OriginIntroChoice {
    label: string;
    replySpeaker: string;
    replyText: string;
}

export interface OriginIntroBeat {
    kicker: string;
    speaker: string;
    text: string;
    choices?: OriginIntroChoice[];
}

export interface OriginIntro {
    origin: string;
    tier: string;
    warden: boolean;
    name: string;
    region: string;
    factionName: string;
    questTitle: string;
    firstObjective: string;
    firstAction: string;
    firstActionLabel: string;
    lessons: string[];
    starterKit: string[];
    beats: OriginIntroBeat[];
    step: number;
    chosen: Record<number, number>;
}

export interface PendingOriginQuest {
    origin: string;
    title: string;
    objective: string;
}

export class GameState {
    // What the screen is showing.
    readonly cinematic = new Cinematic();
    snapshot: Json | null = null;
    inspectedCharacter: Json | null = null;
    // One's own roleplay profile, one's account as a person, and the profile rules (doc 50), as the server last sent them.
    profileOwn: Json | null = null;
    account: Json | null = null;
    profileRules: Json | null = null;
    // One's mutes and blocks (doc 50), and the wolf or line a report or safety menu is about.
    safetyMarks: Json[] = [];
    reportTarget: {target?: string; line?: number; label: string} | null = null;
    // Friends (doc 50, 4): the list as the server last sent it, requests both ways, whom the next private message is
    // to, and how many have come since the PRIVATE tab was last open.
    friends: Json[] = [];
    friendRequestsIn: Json[] = [];
    friendRequestsOut: Json[] = [];
    privateTo = '';
    unreadPrivate = 0;
    // Known wolves (doc 50, 5): the list as last asked for, which tab of the FRIENDS sheet is open, and one entry opened
    // with all its recaps.
    knownWolves: Json[] = [];
    knownOpen: Json | null = null;
    peopleTab = 'friends';
    // Circles (doc 50, 6): one's circles and invitations as the server last sent them, and unread lines by circle id.
    // A circle's chat is the channel "circle:<id>".
    circles: Json[] = [];
    circleInvites: Json[] = [];
    unreadCircles: Record<string, number> = {};
    reputation: string[] = [];          // The last answer to "what's said of me about town" (doc 32, 1.4).
    missionBoard: Json | null = null;   // The last faction mission board asked for (doc 32, 4.5).
    missionOffer: Json | null = null;
    /** The dialogue window (Docs/Design/83-dialogue-trees.md; game/dialogue.ts, ui/hud/dialogue.ts): the conversation
     *  the server is running with a resident, what the player has picked out and written in it, and one being walked
     *  over to (opened on arrival). Not a modal: the world goes on, WASD walks (walking off ends it). */
    dialogue: Dialogue | null = null;
    dialogueUi = newDialogueUi();
    dialogueVersion = 0;
    pendingDialogue: {target: string; entry: string; until: number; asked: boolean; x: number; y: number} | null = null;
    posts: Post[] = [];
    entities = new Map<string, EntityView>();
    motionVisible = new Set<string>();
    motionClock = 0;
    motionOffset = 0;
    latestMotionTime = -1;
    motionClockReady = false;
    cellGeneration = -1;
    scentCues: ScentCue[] = [];
    landmarks: LandmarkView[] = [];
    scentInterest: ScentInterestPoint[] = [];
    scentSweepAt = -99;
    scentStillSeconds = 0;       // Accumulates while standing still so scents sharpen & tighten over time.
    scenting = false;            // Active Smell state: stays active until the wolf moves (or toggles off).
    scentingStrength = 0;        // 0..1 smooth fade for the hazy screen edge and scent trails.
    scentRevealSeconds = 0;      // Slow reveal timer (0..10s) so trails & POIs bloom gradually, never like radar.
    listening = false;           // Active Listen state: stays active until the wolf moves (or toggles off).
    listeningStrength = 0;       // 0..1 smooth fade for yellow soundwave visualization.
    soundWaves: SoundWave[] = [];
    private lastScentPos: [number, number] | null = null;
    private lastScentPulse = 0;
    private lastScentKeepalive = -99;
    private lastListenKeepalive = -99;
    private lastWaveAt = new Map<string, number>();
    discoveredLandmarks: DiscoveredLandmarkPin[] = [];
    discoveryBanner: DiscoveryBanner | null = null;
    seenPosts = new Set<string>();
    pendingDrafts = new Map<string, string>();
    failedDraft = '';
    nextRequestId = 0;
    heldKeys = new Set<string>();
    hits: Hit[] = [];
    // Set while drawing: where the map is.
    mapRect: Rect = rect(0, 0, 0, 0);
    mapOrigin: [number, number] = [0, 0];
    tileSize = 23;
    hover: [number, number] = [-1000, -1000];
    hoverHidden = false;
    mapPan: [number, number] = [0, 0];
    // After a change of cell, the camera starts where the last one left the wolf on screen and slides home.
    cameraShift: [number, number] = [0, 0];
    clock = 0;
    // The look of the sky the map is drawn in: the environment eased across cell seams (ambient.ts; paint.ts updates it).
    readonly ambient = new Ambient();
    lastTyping = -100;
    lastTypingSent = -100;
    lastMove = -100;
    revealFraction = 0;
    cellWidth = 32;
    cellHeight = 24;
    selectedColor = 0;
    transcriptScroll = 0;
    cellId = '';
    cellName = 'Connecting…';
    cellRegion = '';
    sceneDescription = '';
    selfId = '';
    channel = 'ic';
    volume = 'speak';
    modal = '';
    /** The letter case as the server last sent it (doc 55), and the writing sheet's draft. */
    lettersCase: Json | null = null;
    letterDraft: LetterDraft = {to: '', text: '', sign: '', replyTo: ''};
    letterDraftVersion = 0;
    giveTarget = '';                                // (The wolf the Give sheet gives to: doc 55.)
    archiveTask: Json | null = null;                // (Records to sort: doc 54, 7.)
    journalView: Json | null = null;                // (The journal: lore, bestiary, herbarium, places.)
    chronicleView: Json | null = null;              // (The chronicle: doc 56.)
    creditsView: Json | null = null;                // (A credits screen: doc 58.)
    taleSaveResult: Json | null = null;
    storytellerVersion = 0;                         // (The tale editor's rows, drawn again: doc 58.)
    welcomeView: Json | null = null;                // (While you were away: doc 56, 10; kept until the next logout.)
    boardView: Json | null = null;                  // (A notice board as last read: doc 54.)                         // (Bumped when the page, not the player's typing, changes the draft.)
    /** The Dev Console (a player marked Dungeon Master; ui/hud/devConsole.ts): open or not, the commands the server
     *  offers ([name, help], as it last said), and each command run with the server's answer, newest last. */
    devConsole = false;
    devCommands: [string, string][] = [];
    devLog: {command: string; ok: boolean; text: string; notice?: string}[] = [];
    private devCommandsAsked = false;
    contextTarget = '';
    /** Combat sound (doc 37, phase 3): 0 off, up to 1; Settings cycles it, and it is kept on this computer. */
    soundVolume = 0.6;
    /** Whether background/battle music is muted (synced with ui/menuMusic.ts). */
    musicMuted = false;
    /** Plays a fight's sound (set by the page: ui/sound.ts). */
    onCue: ((cue: string) => void) | null = null;
    /** Toggles music mute from Settings (set by the page: ui/menuMusic.ts). */
    onToggleMusic: (() => void) | null = null;
    /** Turning one's wolf by dragging from it (doc 37): where the drag began, and the way it points now (−1: not yet). */
    faceDrag: [number, number] | null = null;
    faceDragDir = -1;
    /** The foe the fight screen's actions are aimed at (doc 37): chosen from their card, else the nearest. */
    fightFocus = '';
    /** The fight screen's own keys, while it shows (set by ui/hud/combat.ts): true when one was used. */
    fightKeys: ((code: string) => boolean) | null = null;
    /** Cutscene dialogue popup keys (Space/Enter/1-9), while active (set by ui/hud/cutsceneDialogue.ts). */
    cutsceneKeys: ((code: string) => boolean) | null = null;
    /** "attack|<id>" once Attack has been chosen once on a resident: chosen again, it is done (a crime asks first). */
    armed = '';
    contextName = '';
    contextKind = '';
    contextPoint: [number, number] = [0, 0];
    contextActions: string[] = [];
    /** The wheel's open kind (wheel.ts): '' its first ring, a kind's id its actions, '*' a list an action opened. */
    contextCategory = '';
    /** The shop window (ui/hud/dialogs.ts, the modal 'trade'; shop.ts): whose shop (a keeper's id, or a player's stall
     *  with shopStall), the basket (lines by basketKey: how many), the server's quotes for them (by basketKey and
     *  count), and the last receipts, newest last. */
    shopStall = false;
    shopBasket = new Map<string, number>();
    shopQuotes = new Map<string, {ok: boolean; total: number; text: string}>();
    private shopAsked = new Set<string>();          // (Quotes asked for and not yet answered.)
    shopReceipts: {ok: boolean; text: string}[] = [];
    shopVersion = 0;
    /** Trade chosen on a keeper out of reach: walking there, the window opening on arrival (until the clock passes). */
    pendingTrade: {target: string; until: number} | null = null;
    openContainerId = '';
    pendingContainer: {id: string; x: number; y: number; until: number} | null = null;
    pendingPoi: {id: string; action: string; x: number; y: number; until: number} | null = null;
    poiInspect: {
        id: string; name: string; kind: string; glyph: string; action: string; text: string;
        hasScent: boolean; hasLook: boolean; hasSearch: boolean; hasListen: boolean; shownAt: number;
    } | null = null;
    slashPick = 0;                          // The command/expression chosen in the popup above the box.
    slashDismissedAt = '';                  // Draft text at which the user hit Esc to hide the inline popup.
    stageCollapsed = false;                 // Whether the Scene Stage portrait strip at the foot of the map is tucked away.
    tileRows: string[] = [];
    visibilityRows: string[] = [];
    tileHeights: Float32Array = new Float32Array(0);
    // The ground round the cell, from the cells beside it (Docs/Design/70, "Sight across seams"; fringe.ts): how wide
    // a band (0: none, indoors or far from every edge), its rows of glyphs, what the wolf sees of them ('2' in sight,
    // '1' remembered, '0' unknown, as visibilityRows) and their heights, a row at a time.
    fringe = 0;
    fringeRows: string[] = [];
    fringeVisibility: string[] = [];
    fringeHeights: Float32Array[] = [];
    private sources: {rows: unknown; visibility: unknown; heights: unknown; fringe: unknown; fringeSeen: unknown; fringeHeights: unknown} =
        {rows: null, visibility: null, heights: null, fringe: null, fringeSeen: null, fringeHeights: null};
    environment = defaultEnvironment();
    chat = false;
    worldMap = false;
    tracking = false;
    reducedMotion = false;
    flatWorld = false;
    typingSent = false;
    plainGlyphs = false;
    facingPreview = false;
    navigationFocus = true;
    movementPending = false;
    movementHeard = false;
    outdoors = false;
    windVariable = false;
    windDirection = 0;
    windStrength = 0;
    previewFacing = 0;
    revealSpeed = 64;
    requestedPace = -1;
    travelPage = 0;
    lastPaceRequest = -100;
    travelAtlas = false;
    storyWidth = 460;           // The story column, in CSS pixels (dragged, or one of the presets).
    zoom = 2;                   // Index into paint.ts ZoomTiles.
    private userZoomed = false;
    private tutorialZoomApplied = false;
    contextPage: [number, number] | null = null;   // A menu opened from a panel, at this page point (else on the map).
    highlight = '';             // A wolf pointed at in the In Sight list: ringed on the map.
    hoveredEntity = '';         // The wolf under the pointer on the map: lit in the list.
    hoverTooltips = true;       // Labels beside the pointer (the line under the map always shows).
    /** The first fights' tips (doc 37, phase 7): on unless turned off in Settings; kept on this computer. */
    fightTips = true;
    // Doc 51, §7: the IN WORLD feed showing only one's own scenes (and what is meant for one), and open scenes on the
    // map. Both off by default (the map's: the user, 2026-10-07); kept in the browser.
    mySceneOnly = false;
    mapScenes = false;
    // Where the map drew open scenes, for its pointer (the minimap's title).
    mapSceneMarks: {x: number; y: number; text: string}[] = [];
    // A fight's log, blow by blow, as last asked for (doc 51): by its scene's id.
    fightLogs = new Map<string, string[]>();
    // Howls heard (doc 51, Phase 6), by their chorus: a direction (degrees from north, clockwise), a distance in words,
    // the howler's status, how many howl, whether one may join, and until when its mark shows. Marks may be turned off.
    howls = new Map<string, {bearing: number; band: string; status: string; wolves: number; canJoin: boolean; until: number}>();
    howlMarks = true;
    // Story books (doc 51, Phase 7): the shelf as last asked for (its tab, filter, spines, whether there are more, and
    // the open books one may add a scene to), and the book open.
    shelf: {tab: string; filter: string; books: Json[]; more: boolean; open: Json[]} = {tab: 'shelf', filter: 'all', books: [], more: false, open: []};
    bookOpen: Json | null = null;
    perfOverlay = false;        // The latency overlay (Settings, or ?perf): frames, ping, input to motion, traffic.
    /** From a key that sets a standing wolf walking to the first motion frame that shows it moved (ms), the last 30. */
    readonly inputToMotion: number[] = [];
    private inputSentAt = 0;
    private inputFrom: [number, number] | null = null;
    private walking = false;
    private selfPose: [number, number] | null = null;
    // Free movement (Docs/Design/31-responsiveness.md, Phase 3): the page walks its own wolf with the server's own
    // rules (walker.ts) and says where it is; the server checks every pose. The mode is the server's: 0 free, 1 held
    // (the server walks the wolf, around a fight or along a route), 2 fighting.
    walker: Walker | null = null;
    /** Sends a pose in binary (main.ts sets it); without it (tests) a pose goes as a JSON command. */
    poseSender: ((seq: number, x: number, y: number, facing: number, ix: number, iy: number) => void) | null = null;
    movementMode = 1;
    private walkAsked = false;
    private freePose: {x: number; y: number; facing: number} | null = null;
    private poseSeq = 0;
    private poseAckSeen = 0;
    private inputSeq = 0;
    private lastPoseSent = -1;
    private poseUnsent = false;
    private easeUntil = 0;
    /** Poses the server refused (the overlay and the walking smoke look at it). */
    corrections = 0;
    private doorStates: DoorState[] = [];
    private cellVersion = 0;
    private walkerVersion = -1;
    private walkerBlocked = '';
    // Terrain shading worked out here (doc 31, Phase 4.6): which tiles are on the wolf's screen (doc 80: all of them
    // are shown as seen, whatever its line of sight; screen.ts, the server's own rectangle), on reaching a new tile;
    // the server then leaves its visibility rows out. Which tiles the page knows at all (the glyphs it was sent)
    // stays the server's.
    clientSight = false;
    private sightKey = '';
    talkTargets: string[] = []; // Whom the player is speaking to (up to four), until they leave sight or are let go.
    // A resident who glanced over at what was said in open chat (doc 84 §13.1.2, Phase 12): residents never answer chat,
    // so the server says how to talk with them ("Talk to Myrtle (T)"), and T opens their window, for a minute.
    talkHint: {npc: string; name: string; until: number} | null = null;
    // The regional weather over the cell (doc 29, phase 7): a letter (kind) and a digit (strength) every `step` tiles.
    weatherField: {cols: number; rows: number; step: number; kinds: string; amounts: string} | null = null;
    // The World Map's scale (pixels a tile; 0 fits the whole realm, or the known places without it), its pan (tiles from
    // the wolf), and as last drawn: the scale fitted and in use, for the wheel and dragging (paint.ts sets them).
    worldScale = 0;
    worldPan: [number, number] = [0, 0];
    /** Fixed anchor latched when the World Map opens so the map stays static while the wolf walks. */
    worldAnchor: [number, number] | null = null;
    worldFit = 1;
    worldScaleShown = 1;
    private worldDrag: {from: [number, number]; pan: [number, number]; moved: number} | null = null;
    // The realm's map, whole (realm.ts): asked for once in the world, kept for the session.
    realm: RealmMap | null = null;
    private realmAsked = -100;
    private realmAsks = 0;
    // Where the wolf last stood outdoors, in world tiles: the World Map centres there while it is indoors.
    lastOutdoors: [number, number] | null = null;
    miniZoom = 3;               // The minimap's scale (2 pixels a tile).
    inspectedText = '';
    // Fights (Docs/Design/33-combat.md): the arena this wolf fights in or watches, the red squares in sight, a
    // challenge to answer; when the last fight ended (everyone fades back into the world).
    battle: BattleView | null = null;
    walkShown = new Map<string, {x: number; y: number; at: number}>();   // Fighters as drawn, gliding (walkOffset).
    strikeOnArrival: {target: string; verb: string; x: number; y: number; range: number} | null = null;
    fights: FightSquare[] = [];
    challenge: ChallengeView | null = null;
    // A tie offered to this wolf as a mentor (doc 52): the newcomer's look, the starter, the town, until when.
    tieOffer: {tie: string; look: string; starter: string; town: string; until: number} | null = null;
    // An innkeeper pointing one out (or the wolves here out to one, a newcomer): introduce oneself? (Doc 52, 6.)
    introducePrompt: {target: string; text: string; until: number} | null = null;
    // The party (doc 32): who is in it and where, an invitation waiting, a party mate's fight calling.
    party: PartyView | null = null;
    fightEndedAt = -10;
    battleOverSeenAt = -10;
    battleAt = 0;               // When the fight as last sent arrived (bars and timers run on from it).
    private lastWalkHint = -10;
    aiming = '';                // Choosing where a spell goes ("flame", or "gift:<ability>"), until a tile is clicked or Escape.
    giftShape: Tile[] = [];     // A Gift's painted tiles (doc 43: Wall of Fire, Fissure, Stone Wall), as they are clicked.
    giftFoe = '';               // A Gift aimed at a foe and then a tile (Displace): the foe chosen first.
    ground: GroundView[] = [];  // Things lying in sight (a sword knocked loose).
    readonly fx = new FightEffects();
    readonly encounters = new Map<string, EncounterView>();
    private plainRows: string[] = [];
    private mergedRows: string[] | null = null;
    private arenaSightKey = '';
    private arenaSightRows: string[] = [];
    toast = '';
    toastUntil = 0;
    // A fanfare (doc 49, 9.1: Quickened opened for the account): a banner in the middle of the screen until closed.
    fanfare: {kind: string; kicker: string; title: string; text: string} | null = null;
    // Scripted opening welcoming sequence for a fresh wolf's chosen origin questline.
    originIntro: OriginIntro | null = null;
    pendingOriginQuest: PendingOriginQuest | null = null;
    private seenQuests = new Map<string, {status: string; done: number; title: string}>();
    private seenQuestsReady = false;

    readonly send: (command: Json) => void;
    readonly composer: Composer;

    /** Whether the wolf is currently in Ridgemere (city cells, interiors, or Sump/Knucklebones opening instances). */
    isInRidgemere(): boolean {
        const reg = this.cellRegion.toLowerCase();
        if (reg.includes('ridgemere')) return true;
        const cid = this.cellId.toLowerCase();
        if (cid.includes('ridgemere') || cid.startsWith('inst_sump_') || cid.startsWith('inst_knucklebones_') || cid.startsWith('inst_healer_')) return true;
        const cname = this.cellName.toLowerCase();
        return cname.includes('ridgemere') || cname.includes('the sump') || cname.includes('knucklebones');
    }

    /** True whenever a scripted scene (cinematic, opening origin intro, or tutorial hold) freezes player movement. */
    get sceneLocked(): boolean {
        return this.cinematic.locked || !!this.originIntro || bool(obj(obj(this.snapshot, 'self'), 'tutorial'), 'locked');
    }

    constructor(send: (command: Json) => void, composer: Composer) {
        this.send = command => {
            if (this.sceneLocked && ['move','path','pose','face','travel','travel_to'].includes(str(command,'type'))) return;
            const kind = str(command, 'type');
            if (kind === 'path' || kind === 'travel' || kind === 'travel_to' ||
                (kind === 'move' && (num(command, 'x') !== 0 || num(command, 'y') !== 0))) {
                this.scenting = false;
                this.listening = false;
            }
            if (kind === 'wear') this.onCue?.('equip');
            else if (kind === 'gift') {
                const isQuickened = bool(obj(this.snapshot, 'self'), 'quickened');
                this.onCue?.(isQuickened ? 'quickened' : 'magic');
            }
            send(command);
        };
        this.composer = composer;
    }

    // ------------------------------------------------------------------ Receiving

    applySnapshot(s: Json) {
        const walkerBefore = {id: this.cellId, generation: this.cellGeneration, version: this.cellVersion,
            width: this.cellWidth, height: this.cellHeight,
            rows: this.tileRows, heights: this.tileHeights, fringe: this.fringe,
            fringeRows: this.fringeRows, fringeHeights: this.fringeHeights};
        const wasLocked = this.cinematic.locked;
        this.cinematic.update(obj(s,'self'), this.clock);
        if (this.cinematic.locked && !wasLocked) {
            this.heldKeys.clear();
            this.freePose = null;
            this.walking = false;
            this.movementPending = false;
            this.facingPreview = false;
            this.pendingDialogue = null;
        }
        this.snapshot = s;
        const cell = obj(s, 'cell') ?? s;
        const newId = str(cell, 'id', str(s, 'cellId', this.cellId));
        const generation = Math.trunc(num(s, 'cellGeneration', -1));
        if (newId !== this.cellId || generation !== this.cellGeneration) {
            // Keep a held direction only across an outdoor seam. Interior doors and map reloads release it.
            if (newId === this.cellId || !this.outdoors || !bool(cell, 'outdoors')) this.heldKeys.clear();
            this.mapPan = [0, 0];
            this.contextTarget = '';
            this.facingPreview = false;
            this.entities.clear();
            this.motionVisible.clear();
            this.latestMotionTime = -1;
            this.motionClockReady = false;
            this.freePose = null;
            ++this.cellVersion;
        }
        this.cellGeneration = generation;
        this.cellId = newId;
        const poseTime = num(s, 'time', this.motionClock);
        if (poseTime >= this.latestMotionTime) this.observeMotionTime(poseTime);
        this.cellName = str(cell, 'name', this.cellName);
        this.cellRegion = str(cell, 'region', '');
        // Zoom in slightly for opening tutorials so the player immediately sees themselves, Pip, and the alley clearly.
        if (obj(obj(s, 'self'), 'tutorial')) {
            if (!this.userZoomed && !this.tutorialZoomApplied) {
                this.zoom = 3;
                this.tutorialZoomApplied = true;
            }
        } else {
            this.tutorialZoomApplied = false;
        }
        this.sceneDescription = str(cell, 'description', this.sceneDescription);
        this.cellWidth = clamp(Math.trunc(num(cell, 'width', 32)), 1, 256);
        this.cellHeight = clamp(Math.trunc(num(cell, 'height', 24)), 1, 256);
        this.outdoors = bool(cell, 'outdoors');
        const env = obj(cell, 'environment');
        const e = this.environment;
        // The weather where the wolf stands (doc 29, phase 7), else the cell's.
        const local = obj(cell, 'localWeather');
        e.weather = str(local, 'kind', str(cell, 'weather', 'clear'));
        if (!KnownWeather.includes(e.weather)) e.weather = 'clear';
        e.intensity = local ? envNumber(local, 'intensity', 0, 1, 1) : 1;
        if (e.weather === 'clear') e.intensity = 0;
        this.weatherField = null;
        const field = obj(cell, 'weatherField');
        if (field) {
            const cols = Math.trunc(num(field, 'cols')), rows = Math.trunc(num(field, 'rows')), step = Math.trunc(num(field, 'step'));
            const kinds = str(field, 'kinds'), amounts = str(field, 'amounts');
            if (cols > 0 && rows > 0 && cols * rows <= 4096 && step > 0 && kinds.length === cols * rows && amounts.length === cols * rows)
                this.weatherField = {cols, rows, step, kinds, amounts};
        }
        e.hour = envNumber(env, 'hour', 0, 24, 12);
        if (e.hour >= 24) e.hour = 0;
        e.phase = str(env, 'phase');
        if (!['day', 'dawn', 'dusk', 'night'].includes(e.phase))
            e.phase = e.hour < 5 || e.hour >= 19 ? 'night' : e.hour < 7 ? 'dawn' : e.hour < 17 ? 'day' : 'dusk';
        e.daylight = envNumber(env, 'daylight', 0, 1, 1);
        e.illumination = envNumber(env, 'illumination', 0, 1, 1);
        e.artificialLight = envNumber(env, 'artificialLight', 0, 1, 0);
        e.daylightAccess = envNumber(env, 'daylightAccess', 0, 1, 1);
        e.glowStrength = envNumber(env, 'glowStrength', 0, 1, 0);
        e.lightingTone = str(env, 'lightingTone', 'neutral');
        if (e.lightingTone !== 'warm' && e.lightingTone !== 'cool') e.lightingTone = 'neutral';
        e.lightSource = str(env, 'lightSource', 'daylight');
        if (!['dark', 'artificial', 'mixed'].includes(e.lightSource)) e.lightSource = 'daylight';
        e.sight = envNumber(env, 'sight', 0, 4, 1);
        e.hearing = envNumber(env, 'hearing', 0, 4, 1);
        e.scent = envNumber(env, 'scent', 0, 4, 1);
        e.movement = envNumber(env, 'movement', 0, 4, 1);
        const wind = obj(cell, 'wind');
        const direction = num(wind, 'direction'), strength = num(wind, 'strength');
        this.windDirection = Number.isFinite(direction) ? Math.atan2(Math.sin(direction), Math.cos(direction)) : 0;
        this.windStrength = this.outdoors && Number.isFinite(strength) ? clamp(strength, 0, 1) : 0;
        this.windVariable = this.outdoors && bool(wind, 'variable');
        const senses = obj(s, 'senses');
        this.movementHeard = bool(senses, 'movementHeard');
        const cues: ScentCue[] = [];
        for (const cue of objects(senses, 'scentCues')) {
            const sector = num(cue, 'sector', -1), intensity = num(cue, 'strength', -1);
            if (!Number.isInteger(sector) || sector < 0 || sector > 7 || !Number.isInteger(intensity) || intensity < 1 || intensity > 3) continue;
            const windborne = this.outdoors && this.windStrength > 0.01 && bool(cue, 'windborne');
            const landmark = bool(cue, 'landmark');
            const existing = cues.find(c => c.sector === sector && !!c.landmark === landmark);
            if (existing) {
                existing.strength = Math.max(existing.strength, intensity);
                existing.windborne ||= windborne;
            } else cues.push({sector, strength: intensity, windborne, ...(landmark ? {landmark: true} : {})});
        }
        this.scentCues = cues.sort((a, b) => a.sector - b.sector || (a.landmark ? 1 : 0) - (b.landmark ? 1 : 0));
        this.landmarks = objects(s, 'landmarks').map(lm => ({
            id: str(lm, 'id'), name: str(lm, 'name'), kind: str(lm, 'kind', 'landmark'),
            x: num(lm, 'x'), y: num(lm, 'y'), glyph: str(lm, 'glyph', '◈'),
            discovered: bool(lm, 'discovered'), concealed: bool(lm, 'concealed'), scentOnly: bool(lm, 'scentOnly'),
            scentSummary: str(lm, 'scentSummary'),
            hasScent: bool(lm, 'hasScent', true), hasLook: bool(lm, 'hasLook', true),
            hasListen: bool(lm, 'hasListen'), hasSearch: bool(lm, 'hasSearch'),
        })).filter(lm => !!lm.id);
        this.scentInterest = objects(s, 'scentInterest').map(pt => ({
            id: str(pt, 'id'), kind: str(pt, 'kind', 'wolf'),
            x: num(pt, 'x'), y: num(pt, 'y'),
            strength: Math.max(1, Math.min(3, Math.trunc(num(pt, 'strength', 1)))),
            windborne: bool(pt, 'windborne'),
            age: num(pt, 'age', 0),
        })).filter(pt => !!pt.id);
        if (this.listening || this.listeningStrength > 0.05) {
            for (const sp of objects(s, 'sounds')) {
                const sx = num(sp, 'x'), sy = num(sp, 'y');
                const loud = Math.max(0.2, Math.min(1, num(sp, 'loudness', 0.6)));
                const skind = str(sp, 'kind', 'step');
                this.emitSoundWave(sx, sy, loud, skind, `snd:${Math.round(sx * 0.4)},${Math.round(sy * 0.4)}:${skind}`);
            }
        }
        const pulse = num(obj(s, 'self'), 'scentPulse');
        if (pulse > this.lastScentPulse + 1.0) this.scentSweepAt = this.clock;
        this.lastScentPulse = pulse;
        this.discoveredLandmarks = objects(s, 'discoveredLandmarks').map(p => ({
            id: str(p, 'id'), name: str(p, 'name'), kind: str(p, 'kind', 'landmark'),
            cell: str(p, 'cell'), x: num(p, 'x'), y: num(p, 'y'),
            wx: num(p, 'wx', num(p, 'x')), wy: num(p, 'wy', num(p, 'y')),
            glyph: str(p, 'glyph', '◈'),
        })).filter(p => !!p.id);
        this.selfId = str(s, 'selfId', str(s, 'playerId', this.selfId));
        const self = obj(s, 'self');
        if (self) {
            this.selfId = str(self, 'id', this.selfId);
            this.selectedColor = Math.trunc(num(self, 'color', this.selectedColor));
            const pace = Math.trunc(boundedNum(self, 'pace', 0, 10));
            if (pace === this.requestedPace || this.clock - this.lastPaceRequest > 1.5) this.requestedPace = -1;
        }
        // Sections can arrive in fresh arrays even when the cell is identical. Keep the decoded terrain and the
        // walker's cell version until its contents change; loading a 256×256 city cell on each update skips frames.
        const strings = (list: unknown[]) => list.filter((v): v is string => typeof v === 'string');
        const same = (old: unknown, now: unknown[]) => old === now ||
            (Array.isArray(old) && old.length === now.length && now.every((value, i) => value === old[i]));
        const rowsSource = arr(cell, 'tiles').length ? arr(cell, 'tiles') : arr(cell, 'rows');
        if (rowsSource !== this.sources.rows || !this.tileRows.length) {
            const changed = !same(this.sources.rows, rowsSource) || !this.tileRows.length;
            this.sources.rows = rowsSource;
            if (changed) {
                this.tileRows = strings(rowsSource);
                ++this.cellVersion;
            }
        }
        // What the wolf sees: from the server, unless this page works it out itself (Phase 4.6: shadeTerrain).
        const seenSource = arr(s, 'visibility');
        if (!this.clientSight && seenSource !== this.sources.visibility) {
            this.sources.visibility = seenSource;
            this.visibilityRows = strings(seenSource);
        }
        const heights = arr(cell, 'heights');
        if (heights !== this.sources.heights || this.tileHeights.length !== this.cellWidth * this.cellHeight) {
            const changed = !same(this.sources.heights, heights) || this.tileHeights.length !== this.cellWidth * this.cellHeight;
            this.sources.heights = heights;
            if (changed) {
                ++this.cellVersion;
                this.tileHeights = new Float32Array(this.cellWidth * this.cellHeight);
                for (let y = 0; y < heights.length && y < this.cellHeight; ++y) {
                    const row = heights[y];
                    if (typeof row !== 'string') break;
                    for (let x = 0; x < Math.min(row.length, this.cellWidth); ++x) this.tileHeights[y * this.cellWidth + x] = heightFromChar(row[x]);
                }
            }
        }
        // The ground round the cell (doc 70), near an edge: kept as the same arrays while unchanged, like the rows.
        const band = Math.trunc(num(cell, 'fringe', 0));
        const fringeSource = arr(cell, 'fringeRows'), fringeHeights = arr(cell, 'fringeHeights');
        const fringeRows = strings(fringeSource);
        if (band <= 0 || !bandFits(band, this.cellWidth, this.cellHeight, fringeRows)) {
            if (this.fringe) {
                ++this.cellVersion;
                this.fringe = 0;
                this.fringeRows = [];
                this.fringeVisibility = [];
                this.fringeHeights = [];
                this.sources.fringe = this.sources.fringeSeen = this.sources.fringeHeights = null;
            }
        } else {
            if (fringeSource !== this.sources.fringe || band !== this.fringe) {
                const changed = !same(this.sources.fringe, fringeSource) || band !== this.fringe;
                this.sources.fringe = fringeSource;
                this.fringe = band;
                if (changed) {
                    this.fringeRows = fringeRows;
                    ++this.cellVersion;
                }
            }
            if (fringeHeights !== this.sources.fringeHeights || this.fringeHeights.length !== fringeRows.length) {
                const changed = !same(this.sources.fringeHeights, fringeHeights) || this.fringeHeights.length !== fringeRows.length;
                this.sources.fringeHeights = fringeHeights;
                if (changed) {
                    this.fringeHeights = fringeRows.map((row, r) => {
                        const text = typeof fringeHeights[r] === 'string' ? fringeHeights[r] as string : '';
                        return Float32Array.from({length: row.length}, (_, c) => heightFromChar(text[c] ?? ''));
                    });
                    ++this.cellVersion;
                }
            }
            const fringeSeen = arr(s, 'fringeVisibility');
            if (!this.clientSight && fringeSeen !== this.sources.fringeSeen) {
                this.sources.fringeSeen = fringeSeen;
                this.fringeVisibility = strings(fringeSeen);
            } else if (this.clientSight && this.fringeVisibility.length !== fringeRows.length)
                this.fringeVisibility = fringeRows.map(row => row.replace(/[^ ]/g, '1').replace(/ /g, '0'));
        }
        if (!this.tileRows.length && objects(cell, 'tiles').length) {
            // Tiles sent one by one, as objects.
            this.tileHeights = new Float32Array(this.cellWidth * this.cellHeight);
            this.sources = {rows: null, visibility: null, heights: null, fringe: null, fringeSeen: null, fringeHeights: null};
            const rows = Array.from({length: this.cellHeight}, () => Array(this.cellWidth).fill(' '));
            const seen = Array.from({length: this.cellHeight}, () => Array(this.cellWidth).fill('0'));
            for (const t of objects(cell, 'tiles')) {
                const x = Math.trunc(num(t, 'x')), y = Math.trunc(num(t, 'y'));
                if (x < 0 || y < 0 || x >= this.cellWidth || y >= this.cellHeight) continue;
                rows[y][x] = str(t, 'glyph', ' ')[0] ?? ' ';
                // A malformed height draws level ground, never a false cliff.
                this.tileHeights[y * this.cellWidth + x] = envNumber(t, 'height', -16, 16, 0);
                seen[y][x] = bool(t, 'visible') ? '2' : bool(t, 'remembered') ? '1' : '0';
            }
            this.tileRows = rows.map(r => r.join(''));
            this.visibilityRows = seen.map(r => r.join(''));
        }
        const doors = objects(s, 'doors').map(d => ({x: num(d, 'x'), y: num(d, 'y'), open: bool(d, 'open')}));
        if (doors.length !== this.doorStates.length || doors.some((d, i) =>
            d.open !== this.doorStates[i].open || d.x !== this.doorStates[i].x || d.y !== this.doorStates[i].y)) {
            this.doorStates = doors;
            if (this.walker && this.walkerVersion === this.cellVersion) this.walker.updateDoors(doors);
        }
        if (this.walker && this.walkerVersion === walkerBefore.version && this.cellVersion !== walkerBefore.version &&
            this.cellId === walkerBefore.id && this.cellGeneration === walkerBefore.generation &&
            this.cellWidth === walkerBefore.width && this.cellHeight === walkerBefore.height &&
            this.fringe === walkerBefore.fringe &&
            ((this.fringeRows === walkerBefore.fringeRows && this.fringeHeights === walkerBefore.fringeHeights) ||
                this.walker.updateFringe(this.fringe, walkerBefore.fringeRows, this.fringeRows, walkerBefore.fringeHeights, this.fringeHeights)) &&
            this.walker.updateTerrain(walkerBefore.rows, this.tileRows, walkerBefore.heights, this.tileHeights)) {
            this.walker.updateDoors(doors);
            this.walkerVersion = this.cellVersion;
        }
        // A client that can walk its own wolf says so once it is in the world.
        if (self && this.walker && !this.walkAsked) {
            this.walkAsked = true;
            this.clientSight = true;
            this.send({type: 'walking', mode: 'client', sight: 'client'});
        }
        const present = new Set<string>();
        const list = objects(s, 'entities');
        // Exactly one self pose per timestamp: the private row includes queued movement intent; the public duplicate
        // must never win the sample.
        if (self) list.push(self);
        for (const e of list) {
            const id = str(e, 'id');
            if (!id) continue;
            if (self && id === this.selfId && e !== self) continue;
            if (poseTime < this.latestMotionTime && !this.motionVisible.has(id)) continue;
            present.add(id);
            let view = this.entities.get(id);
            if (!view) {
                view = {id, name: '', kind: 'player', state: '', actions: [], x: 0, y: 0, facing: 0, motion: new MotionBuffer(),
                    color: 0, self: false, typing: false, speaking: false, moving: false, spokenAt: -100, work: '', hostile: false,
                    rel: '', why: '', colour: '', appearance: null, lifeStage: 'adult', artwork: '', gear: [], rp: '', currently: '', walkup: false, handle: '', noted: false, unread: false, nc: false, mentor: false, mentorFree: false};
                this.entities.set(id, view);
            }
            view.name = str(e, 'name');
            view.kind = str(e, 'kind', bool(e, 'npc') ? 'npc' : 'player');
            const rawState = str(e, 'state');
            const posture = str(e, 'posture', id === this.selfId ? str(self, 'posture') : '');
            view.state = bool(e, 'downed')
                ? 'downed'
                : (rawState && rawState !== 'standing') ? rawState : (posture || rawState || 'standing');
            view.work = str(e, 'work');
            view.rel = str(e, 'rel');
            view.why = str(e, 'why');
            view.colour = str(e, 'colour');
            view.hostile = bool(e, 'hostile') || view.rel === 'hostile';
            view.appearance = obj(e, 'appearance');
            view.lifeStage = str(e, 'lifeStage', 'adult');
            view.artwork = str(e, 'artwork');
            view.rp = str(e, 'rp');
            view.currently = str(e, 'currently');
            view.walkup = bool(e, 'walkup');
            view.handle = str(e, 'handle');
            view.noted = bool(e, 'noted');
            view.unread = bool(e, 'unread');
            view.nc = bool(e, 'nc');
            view.mentor = bool(e, 'mentor');
            view.mentorFree = bool(e, 'mentorFree');
            view.groomed = bool(e, 'groomed');
            view.beyond = !!str(e, 'cell') && str(e, 'cell') !== newId && id !== this.selfId;
            view.visionConeRange = num(e, 'visionConeRange', 0);
            view.visionConeAngle = num(e, 'visionConeAngle', 0);
            view.gear = objects(e, 'gear').map(g => ({place: str(g, 'place'), name: str(g, 'name'), weapon: bool(g, 'weapon'), protect: num(g, 'protect')}));
            view.actions = arr(e, 'actions').filter((a): a is string => typeof a === 'string');
            if (!view.actions.length) view.actions = ['inspect'];
            const words = obj(e, 'words');
            view.words = words ? Object.fromEntries(Object.entries(words).filter((w): w is [string, string] => typeof w[1] === 'string')) : undefined;
            this.applyPose(view, e, poseTime);
            view.color = Math.trunc(num(e, 'color'));
            view.self = id === this.selfId || bool(e, 'self');
            if (poseTime >= this.latestMotionTime) view.moving = bool(e, 'moving') || num(e, 'postureRemaining') > 0;
            view.typing = bool(e, 'typing');
            const speaking = bool(e, 'speaking');
            if (speaking && !view.speaking) view.spokenAt = this.clock;
            view.speaking = speaking;
        }
        for (const id of [...this.entities.keys()])
            if (!present.has(id) && poseTime >= this.latestMotionTime) this.entities.delete(id);
        this.trackQuestUpdates(s);
        this.movementPending = false;
        if (!this.canFaceAt(this.hover)) this.facingPreview = false;
        // Walking over to talk or trade: the conversation opens on arrival, or the walk gives up.
        if (this.pendingDialogue) {
            const pending = this.pendingDialogue, e = this.entities.get(pending.target), me = obj(s, 'self');
            if (e && me && !pending.asked && Math.hypot(e.x - num(me, 'x'), e.y - num(me, 'y')) <= dialogueReach(pending.entry)) {
                pending.asked = true;
                this.send({type: 'dialogue_open', npc: pending.target, entry: pending.entry});
            } else if (this.clock > pending.until || this.battle || !e) {
                this.pendingDialogue = null;
                this.showToast(e ? `${e.name} can't be reached just now.` : 'They are no longer in sight.');
            } else if (!pending.asked && Math.hypot(e.x - pending.x, e.y - pending.y) > 1.5) {
                pending.x = e.x;                      // (They walked on: after them.)
                pending.y = e.y;
                this.send({type: 'path', x: e.x, y: e.y});
            }
        }
        // Walking over to trade: the window opens as the keeper's list arrives (within reach), or the walk gives up.
        if (this.pendingTrade) {
            const pending = this.pendingTrade;
            if (str(obj(s, 'merchant'), 'id') === pending.target) this.openShopWindow(false);
            else if (this.clock > pending.until || this.battle) {
                this.pendingTrade = null;
                const e = this.entities.get(pending.target);
                this.showToast(e ? `${e.name} can't be reached to trade just now.` : 'The keeper is no longer in sight.');
            }
        }
        // Walking over to a world container (chest / crate / stash): opens the container sheet once within reach.
        if (this.pendingContainer) {
            const pending = this.pendingContainer;
            const ct = objects(s, 'containers').find(c => str(c, 'id') === pending.id);
            const me = this.entities.get(this.selfId);
            if (!ct || this.battle || this.clock > pending.until) {
                this.pendingContainer = null;
            } else if (me && Math.hypot(me.x - num(ct, 'x'), me.y - num(ct, 'y')) <= 2.25) {
                this.pendingContainer = null;
                this.send({type: 'stop'});
                this.openContainerId = pending.id;
                this.modal = 'container';
                this.contextTarget = '';
            }
        }
        if (this.modal === 'container' && !objects(s, 'containers').some(c => str(c, 'id') === this.openContainerId)) {
            this.modal = '';
            this.openContainerId = '';
        }
        // Walking over to a world landmark / POI: runs the chosen sense action once within inspect reach.
        if (this.pendingPoi) {
            const pending = this.pendingPoi;
            const lm = this.landmarks.find(l => l.id === pending.id);
            const me = this.entities.get(this.selfId);
            const selfObj = obj(s, 'self');
            const mx = selfObj && typeof selfObj.x === 'number' ? selfObj.x : me?.x;
            const my = selfObj && typeof selfObj.y === 'number' ? selfObj.y : me?.y;
            const tx = lm ? lm.x : pending.x, ty = lm ? lm.y : pending.y;
            if (this.battle || this.clock > pending.until) {
                this.pendingPoi = null;
            } else if (mx !== undefined && my !== undefined && Math.hypot(mx - tx, my - ty) <= 5.5) {
                this.pendingPoi = null;
                this.send({type: 'stop'});
                this.sendAction(pending.action, pending.id);
            }
        }
        if (this.poiInspect) {
            const me = this.entities.get(this.selfId);
            const selfObj = obj(s, 'self');
            const mx = selfObj && typeof selfObj.x === 'number' ? selfObj.x : me?.x;
            const my = selfObj && typeof selfObj.y === 'number' ? selfObj.y : me?.y;
            const lm = this.landmarks.find(l => l.id === this.poiInspect?.id);
            if (this.battle || (mx !== undefined && my !== undefined && lm && Math.hypot(mx - lm.x, my - lm.y) > 12)) {
                this.poiInspect = null;
            }
        }
        this.applyFight();
    }

    /** The fight, if any: the arena's ground and sight laid over the cell, and back to the world when it ends. */
    private applyFight() {
        const before = this.battle;
        this.battle = readBattle(this.snapshot);
        this.fights = readFights(this.snapshot);
        this.challenge = readChallenge(this.snapshot);
        this.ground = readGround(this.snapshot);
        this.battleAt = this.clock;
        this.strikeIfArrived();
        this.fx.selfId = this.selfId;
        this.fx.update(this.battle, this.clock);
        // One's own turn come round: a soft chime.
        if (this.battle && !this.battle.over && myTurn(this.battle, this.selfId) && !(before && myTurn(before, this.selfId))) this.fx.cue('turn');
        this.updateEncounters(before);
        if (!this.battle || !myTurn(this.battle, this.selfId) || (this.aiming === 'flame' && !this.battle.flame) ||
            (this.aiming.startsWith('gift:') && !this.aimedGift()?.ready)) this.aiming = '';
        if (!this.aiming.startsWith('gift:')) {
            this.giftShape = [];
            this.giftFoe = '';
        }
        this.party = readParty(obj(this.snapshot, 'self'));
        if ((this.channel === 'party' || this.channel === 'partyooc') && !inParty(this.party)) this.channel = 'ic';
        if ((this.channel === 'chapter' || this.channel === 'chapterooc') && !this.inChapter()) this.channel = 'ic';
        if (this.tileRows !== this.mergedRows) this.plainRows = this.tileRows;     // Fresh rows from the server.
        const b = this.battle;
        if (b) {
            if (!before) {
                this.heldKeys.clear();
                this.contextTarget = '';
            }
            if (b.over && !before?.over) this.battleOverSeenAt = this.clock;
            const merged = arenaRows(this.plainRows, b);
            const same = this.mergedRows && merged.length === this.mergedRows.length && merged.every((r, i) => r === this.mergedRows![i]);
            if (!same) {
                this.mergedRows = merged;
                ++this.cellVersion;
            }
            this.tileRows = this.mergedRows!;
            const key = `${b.id}|${b.arena.x},${b.arena.y},${b.arena.w},${b.arena.h}|${this.cellWidth}x${this.cellHeight}`;
            if (key !== this.arenaSightKey) {
                this.arenaSightKey = key;
                this.arenaSightRows = arenaSight(this.cellWidth, this.cellHeight, b);
            }
            this.visibilityRows = this.arenaSightRows;
        } else if (before) {
            // Back in the world: its own ground and sight again, and everyone fades in where the fight left them.
            this.fightEndedAt = this.clock;
            this.tileRows = this.plainRows;
            this.mergedRows = null;
            this.arenaSightKey = '';
            this.sightKey = '';
            this.sources.visibility = null;
            const seen = arr(this.snapshot, 'visibility').filter((v): v is string => typeof v === 'string');
            if (!this.clientSight && seen.length) this.visibilityRows = seen;
            ++this.cellVersion;
        }
    }

    /** The story's entry for each fight this wolf is in, watches or can see: kept up to date in place. */
    private updateEncounters(before: BattleView | null) {
        const touch = (id: string, lines: BattleLine[], actions: number, latest: string, over: boolean) => {
            let enc = this.encounters.get(id);
            if (!enc) {
                enc = {id, lines: [], actions: 0, latest: '', over: false, expanded: false, version: 0};
                this.encounters.set(id, enc);
                this.posts.push({id: `encounter-${id}`, speaker: 'Combat', to: [], text: '', channel: 'ic', kind: 'encounter', color: 7,
                    revealed: 1, postedAt: this.clock, system: false, party: false, encounter: enc});
                if (this.posts.length > 300) this.posts.splice(0, this.posts.length - 300);
            }
            const last = enc.lines.at(-1)?.seq ?? 0;
            const fresh = lines.filter(l => l.seq > last);
            if (fresh.length || actions !== enc.actions || latest !== enc.latest || over !== enc.over) {
                enc.lines.push(...fresh);
                enc.actions = Math.max(actions, enc.lines.length);
                enc.latest = latest || enc.lines.at(-1)?.text || '';
                enc.over = over;
                ++enc.version;
                const post = this.posts.find(p => p.encounter === enc);
                if (post) {
                    post.text = `${enc.actions} actions · Latest: ${enc.latest}${over ? ' · ended' : ''}`;
                    post.revealed = post.text.length;
                }
            }
        };
        const b = this.battle;
        if (b) touch(b.id, b.log, b.log.at(-1)?.seq ?? 0, b.log.at(-1)?.text ?? '', b.over);
        for (const f of this.fights) touch(f.id, [], f.actions, f.latest, f.over);
        // A fight gone from view: ended, as far as this wolf can tell.
        if (before && !b) {
            const enc = this.encounters.get(before.id);
            if (enc && !enc.over) touch(before.id, [], enc.actions, enc.latest, true);
        }
        for (const enc of this.encounters.values())
            if (!enc.over && enc.id !== b?.id && !this.fights.some(f => f.id === enc.id)) touch(enc.id, [], enc.actions, enc.latest, true);
    }

    /** Where a fighter is drawn, gliding after its tile: a move is walked a tile at a time (doc 33). Returns the offset
     * from its tile, in tiles. */
    walkOffset(id: string, x: number, y: number, clock: number): [number, number] {
        const shown = this.walkShown.get(id);
        if (!shown || Math.max(Math.abs(shown.x - x), Math.abs(shown.y - y)) > 8 || this.reducedMotion) {
            this.walkShown.set(id, {x, y, at: clock});
            return [0, 0];
        }
        const dt = clamp(clock - shown.at, 0, 0.25), dx = x - shown.x, dy = y - shown.y, gap = Math.hypot(dx, dy);
        const step = Math.max(3, gap * 4) * dt;
        if (gap <= step) shown.x = x, shown.y = y;
        else shown.x += dx / gap * step, shown.y += dy / gap * step;
        shown.at = clock;
        return [shown.x - x, shown.y - y];
    }

    /** Turns to face a tile, on this wolf's turn (free). */
    arenaFace(tx: number, ty: number) {
        const b = this.battle;
        const me = b?.fighters.find(f => f.id === this.selfId);
        if (!b || !me || !(myTurn(b, this.selfId) || b.placing) || (tx === me.x && ty === me.y)) return;
        this.sendBattle('face', {dir: octant(tx - me.x, ty - me.y)});
    }

    /** Turns an eighth left (−1) or right (+1), on this wolf's turn. */
    turnInFight(step: number) {
        const b = this.battle;
        const me = b?.fighters.find(f => f.id === this.selfId);
        if (!b || !me || !(myTurn(b, this.selfId) || b.placing)) return;     // (While taking their ground too: doc 40.)
        this.sendBattle('face', {dir: (me.facing + step + 8) % 8});
    }

    private seenTips: string[] | null = null;
    private seenTipsOf = '';

    /** The fight tips this character has seen (doc 37, phase 7), kept on this computer for each character. */
    tipsSeen(): string[] {
        if (this.seenTips && this.seenTipsOf === this.selfId) return this.seenTips;
        this.seenTipsOf = this.selfId;
        try {
            const kept = JSON.parse(localStorage.getItem(`ratw.tipsSeen.${this.selfId}`) ?? '[]');
            this.seenTips = Array.isArray(kept) ? kept.filter((t): t is string => typeof t === 'string') : [];
        } catch {
            this.seenTips = [];
        }
        return this.seenTips;
    }

    markTipSeen(id: string) {
        const seen = this.tipsSeen();
        if (!seen.includes(id)) seen.push(id);
        try {
            localStorage.setItem(`ratw.tipsSeen.${this.selfId}`, JSON.stringify(seen));
        } catch { /* No storage here: for this visit only. */ }
    }

    /** A fight command: move, bite, tend, flee, struggle, wait, join, observe, leave. */
    sendBattle(verb: string, extra: Json = {}) {
        this.send({type: 'battle', verb, ...extra});
    }

    /** A fighter clicked in the arena: bite an enemy, tend a fallen friend. */
    fightTarget(id: string) {
        const b = this.battle;
        if (!b || b.observer) return;
        const me = b.fighters.find(f => f.id === this.selfId);
        const f = b.fighters.find(o => o.id === id);
        if (!me || !f || f.id === me.id) return;
        if (!myTurn(b, this.selfId) && b.planning) {
            // Waiting for one's turn: the blow (or the tending) is planned, played as the turn comes (doc 37).
            const act = f.side !== me.side && f.status === 'fighting' ? (b.mouth === 'sword' ? 'sword' : 'bite')
                : f.side === me.side && f.status === 'downed' ? 'tend' : '';
            if (act) this.planAction(act, id);
            return;
        }
        if (f.side !== me.side && f.status === 'fighting') {
            // Out of reach on one's turn: step to the tile in reach that is nearest, then strike, in one click.
            const strike = b.mouth === 'sword' ? 'sword' : 'bite', range = strike === 'sword' ? 2 : 1;
            if (apart(me.x, me.y, f.x, f.y) > range && myTurn(b, this.selfId)) {
                // A move is walked (doc 33): the blow is struck on arrival, if the foe is still in reach then.
                const step = stepToward(b, me, f, range);
                if (step) this.sendBattle('move', {x: step.x, y: step.y});
                if (step?.reaches) this.strikeOnArrival = {target: id, verb: strike, x: step.x, y: step.y, range};
                return;
            }
            this.strikeOnArrival = null;
            this.sendBattle(strike, {target: id});
        }
        else if (f.side === me.side && f.status === 'downed') this.sendBattle('tend', {target: id});
    }

    /** Plans an action for one's next turn (doc 37), or takes it back when it is the one already planned. */
    planAction(act: string, target = '') {
        const plan = this.battle?.plan;
        if (plan && plan.act === act && plan.target === target) this.sendBattle('unplan', {part: 'act'});
        else this.sendBattle('plan', {act, target});
    }

    /** A strike waiting on a walk (fightTarget): struck when this wolf gets there, still in its turn and in reach. */
    private strikeIfArrived() {
        const p = this.strikeOnArrival, b = this.battle;
        if (!p) return;
        const me = b?.fighters.find(f => f.id === this.selfId), foe = b?.fighters.find(f => f.id === p.target);
        if (!b || !me || !foe || b.over || !myTurn(b, this.selfId) || b.acted || foe.status !== 'fighting') {
            this.strikeOnArrival = null;
            return;
        }
        if (me.x !== p.x || me.y !== p.y) return;   // (Still walking.)
        this.strikeOnArrival = null;
        if (apart(me.x, me.y, foe.x, foe.y) <= p.range) this.sendBattle(p.verb, {target: p.target});
    }

    /** The foe the fight screen aims at: one pointed at (on the map or a card), else the one chosen, else the nearest. */
    fightTargetId(): string {
        const b = this.battle;
        const me = b && !b.observer ? b.fighters.find(f => f.id === this.selfId) : undefined;
        if (!b || !me) return '';
        const foes = b.fighters.filter(f => f.side !== me.side && f.status === 'fighting' && !f.hidden);   // (Not one lost from sight.)
        for (const id of [this.hoveredEntity, this.highlight, this.fightFocus])
            if (id && foes.some(f => f.id === id)) return id;
        return foes.sort((a, c) => apart(a.x, a.y, me.x, me.y) - apart(c.x, c.y, me.x, me.y))[0]?.id ?? '';
    }

    /** The Gift ability being aimed now (doc 43), if any. */
    aimedGift(): GiftOption | null {
        if (!this.aiming.startsWith('gift:') || !this.battle) return null;
        return this.battle.gifts.find(g => g.id === this.aiming.slice(5)) ?? null;
    }

    /**
     * One of this wolf's Gift's abilities chosen on the fight screen (doc 43): a reaction armed or not, a held one let
     * go, one on oneself used at once; anything aimed waits for its target (a wolf, a tile, a way, painted tiles).
     */
    useGift(id: string) {
        const b = this.battle, g = b?.gifts.find(o => o.id === id);
        if (!b || !g || g.target === 'passive') return;
        if (g.kind === 'reaction') {
            this.sendBattle('react', {ability: id, on: !g.on});
            return;
        }
        if (g.kind === 'channelled' && b.channel === id) {
            this.sendBattle('letgo');
            return;
        }
        if (!g.ready) return;
        if (g.target === 'self') {
            this.aiming = '';
            this.sendBattle('gift', {ability: id});
            return;
        }
        if (this.aiming === `gift:${id}`) {
            if (g.target === 'shape' && this.giftShape.length) this.castShape();
            else this.aiming = '';
            return;
        }
        this.aiming = `gift:${id}`;
        this.giftShape = [];
        this.giftFoe = '';
    }

    /** Sends the tiles painted for a shape Gift (Enter, or its button again). */
    castShape() {
        const g = this.aimedGift();
        if (!g || !this.giftShape.length) return;
        this.sendBattle('gift', {ability: g.id, tiles: this.giftShape.map(([x, y]) => [x, y])});
        this.aiming = '';
        this.giftShape = [];
    }

    /** A tile (or the wolf on it) clicked while a Gift is aimed. */
    private giftClick(b: BattleView, g: GiftOption, tx: number, ty: number) {
        const me = b.fighters.find(f => f.id === this.selfId);
        if (!me) return;
        const there = fighterAt(b, tx, ty);
        const send = (extra: Json) => {
            this.aiming = '';
            this.giftFoe = '';
            this.sendBattle('gift', {ability: g.id, ...extra});
        };
        const foe = there && there.side !== me.side && there.status === 'fighting' ? there : undefined;
        const ally = there && there.side === me.side ? there : undefined;
        switch (g.target) {
            case 'foe':
                if (foe) send({target: foe.id});
                return;
            case 'ally':
                if (ally && ally.status === 'fighting') {
                    if (g.id === 'whisper_thread') {
                        void askText(`Whisper to ${ally.name}, along a thread no one else hears:`, {ok: 'Whisper'}).then(words => {
                            if (words) send({target: ally.id, text: words.slice(0, 400)});
                            else this.aiming = '';
                        });
                        return;
                    }
                    send({target: ally.id});
                }
                return;
            case 'downed':
                if (ally && ally.status === 'downed') send({target: ally.id});
                return;
            case 'any':
                if (ally && ally.status === 'fighting') send({target: ally.id});
                else send({x: tx, y: ty});
                return;
            case 'tile':
            case 'dir':
                send({x: tx, y: ty});
                return;
            case 'foe+tile':
                if (!this.giftFoe) {
                    if (foe) this.giftFoe = foe.id;
                } else if (!there) send({target: this.giftFoe, x: tx, y: ty});
                return;
            case 'shape': {
                const at = this.giftShape.findIndex(([x, y]) => x === tx && y === ty);
                if (at >= 0) this.giftShape.splice(at, 1);
                else if (this.giftShape.length < g.tiles && apart(tx, ty, me.x, me.y) <= g.range &&
                    (!this.giftShape.length || this.giftShape.some(([x, y]) => apart(x, y, tx, ty) === 1)))
                    this.giftShape.push([tx, ty]);
                return;
            }
        }
    }

    /** A tile clicked in the arena: go there, if it's this wolf's turn and it can. */
    arenaClick(tx: number, ty: number) {
        const b = this.battle;
        if (!b) return;
        const gift = this.aimedGift();
        if (gift) {
            this.giftClick(b, gift, tx, ty);
            return;
        }
        if (this.aiming === 'flame') {
            this.aiming = '';
            if (myTurn(b, this.selfId)) this.sendBattle('flame', {x: tx, y: ty});
            else if (b.planning) this.sendBattle('plan', {act: 'flame', x: tx, y: ty});
            return;
        }
        if (b.placing) {
            // Taking one's ground (doc 40): a tile of one's own half that reaches the fight.
            if (placeAt(b, tx, ty) === '1' && !fighterAt(b, tx, ty)) this.sendBattle('place', {x: tx, y: ty});
            return;
        }
        const there = fighterAt(b, tx, ty);
        if (there) {
            this.fightTarget(there.id);
            return;
        }
        if (myTurn(b, this.selfId) && b.reach.some(([x, y]) => x === tx && y === ty)) this.sendBattle('move', {x: tx, y: ty});
        else if (!myTurn(b, this.selfId) && b.planning) {
            // Waiting: where to go when the turn comes; the tile planned (or one's own) again takes it back.
            const me = b.fighters.find(f => f.id === this.selfId), move = b.plan?.move;
            if ((move && move[0] === tx && move[1] === ty) || (me && me.x === tx && me.y === ty)) this.sendBattle('unplan', {part: 'move'});
            else if (b.reach.some(([x, y]) => x === tx && y === ty)) this.sendBattle('plan', {x: tx, y: ty});
        }
    }

    observeMotionTime(serverTime: number) {
        const offset = this.motionClock - serverTime;
        if (this.motionClockReady && offset - this.motionOffset > 0.5) {
            // A suspended window or server may advance wall time farther than its capped simulation step: rebase
            // rather than starve the buffer forever.
            for (const view of this.entities.values()) view.motion.samples = [];
            this.motionClockReady = false;
        }
        this.motionOffset = this.motionClockReady ? Math.min(this.motionOffset, offset) : offset;
        this.motionClockReady = true;
    }

    private applyPose(view: EntityView, pose: Json, time: number) {
        const x = num(pose, 'x'), y = num(pose, 'y'), facing = num(pose, 'facing');
        if (!view.motion.add(time, x, y, facing)) return;
        if (view.motion.samples.length === 1) {
            view.x = x;
            view.y = y;
            view.facing = facing;
        }
    }

    applyMotion(frame: MotionFrame) {
        if (frame.cellId !== this.cellId || frame.cellGeneration !== this.cellGeneration) return;
        if (!(frame.time > this.latestMotionTime)) return;
        if (frame.poseAck !== undefined) this.poseAckSeen = frame.poseAck;
        if (frame.mode !== undefined) {
            this.movementMode = frame.mode;
            if (frame.mode !== 0) this.freePose = null;   // The server walks it now: its poses again.
        }
        this.latestMotionTime = frame.time;
        this.observeMotionTime(frame.time);
        this.motionVisible.clear();
        for (const pose of frame.entities) {
            this.motionVisible.add(pose.id);
            if (pose.id === this.selfId) this.noteSelfPose(pose.x, pose.y);
            // Metadata is observer-filtered too; poses never invent actors.
            const view = this.entities.get(pose.id);
            if (view) {
                this.applyPose(view, pose as unknown as Json, frame.time);
                view.moving = pose.moving;
            }
        }
        // A wolf not in the frame has gone from sight, at once; but a partial frame leaves far wolves out (Phase 4.3):
        // only one near enough that it would have been in it has gone.
        const me = this.entities.get(this.selfId);
        for (const [id, view] of [...this.entities])
            if (!this.motionVisible.has(id) &&
                (!frame.partial || !me || Math.hypot(view.x - me.x, view.y - me.y) <= FarAway - 1)) this.entities.delete(id);
        this.movementPending = false;
    }

    /** Combined scent focus (0.18..1.0): blends the wolf's scent/tracking skill, nose health, active /smell sweep,
     *  and how long the wolf has stood still scenting (stronger & more accurate the longer you stay still). */
    scentFocus(): {clarity: number; skill: number; still: number; pulse: number} {
        const self = obj(this.snapshot, 'self');
        const skill = clamp(num(self, 'scentSkill', 25), 0, 100) / 100;
        const nose = clamp(num(self, 'noseHealth', 1), 0, 1);
        const still = clamp(this.scentStillSeconds / 8.0, 0, 1);
        const sweepAge = this.clock - this.scentSweepAt;
        const pulse = sweepAge >= 0 && sweepAge < 18 ? clamp(1 - sweepAge / 18, 0, 1) : 0;
        const clarity = clamp((0.18 + 0.44 * skill + 0.32 * still + 0.16 * pulse) * Math.max(0.25, nose), 0.15, 1);
        return {clarity, skill, still, pulse};
    }

    /** Watches snapshot.self.journal for new quests, completed objectives, and finished quests so the player
     *  gets clear immediate feedback (and clears pendingOriginQuest once the live quest arrives). */
    private trackQuestUpdates(s: Json) {
        const journal = obj(s, 'self')?.journal;
        const list = Array.isArray(journal) ? journal.filter(isObject) : [];
        let hasLiveQuest = false;
        for (const story of list) {
            const storyId = str(story, 'id');
            for (const q of arr(story, 'quests').filter(isObject)) {
                const qid = `${storyId}:${str(q, 'id')}`;
                const title = str(q, 'title', str(story, 'title', 'Quest'));
                const status = str(q, 'status');
                const done = arr(q, 'objectives').filter(isObject).filter(o => bool(o, 'done')).length;
                if (status === 'active' || status === 'ready' || status === 'offered') hasLiveQuest = true;
                const prev = this.seenQuests.get(qid);
                if (this.seenQuestsReady) {
                    if (!prev && (status === 'active' || status === 'ready')) {
                        this.showToast(`Quest started: ${title}`);
                        this.onCue?.('questStart');
                    } else if (prev && status === 'done' && prev.status !== 'done') {
                        this.showToast(`Quest complete: ${title}!`);
                        this.onCue?.('questDone');
                    } else if (prev && status === 'ready' && prev.status === 'active') {
                        this.showToast(`Quest ready: ${title}`);
                        this.onCue?.('questStep');
                    } else if (prev && done > prev.done) {
                        this.showToast(`Objective complete — ${title}`);
                        this.onCue?.('questStep');
                    }
                }
                this.seenQuests.set(qid, {status, done, title});
            }
        }
        if (hasLiveQuest && this.pendingOriginQuest) {
            this.pendingOriginQuest = null;
        }
        this.seenQuestsReady = true;
    }

    private noteSelfPose(x: number, y: number) {
        this.selfPose = [x, y];
        if (!this.inputFrom || Math.hypot(x - this.inputFrom[0], y - this.inputFrom[1]) < 0.01) return;
        this.inputToMotion.push(performance.now() - this.inputSentAt);
        if (this.inputToMotion.length > 30) this.inputToMotion.shift();
        this.inputFrom = null;
    }

    receiveEvent(e: Json) {
        const type = str(e, 'type', 'system');
        if (type === 'correction') {
            ++this.corrections;
            // A pose the server couldn't accept: back to where the wolf truly is, eased rather than jumped.
            if (str(e, 'cellId') === this.cellId && this.freePose) {
                this.freePose = {x: num(e, 'x'), y: num(e, 'y'), facing: num(e, 'facing')};
                this.easeUntil = this.clock + 0.15;
            }
            return;
        }
        if (type === 'chatAccepted') {
            this.pendingDrafts.delete(str(e, 'requestId'));
            return;
        }
        if (type === 'error' && str(e, 'context') === 'chat') {
            const requestId = str(e, 'requestId');
            const draft = this.pendingDrafts.get(requestId);
            if (draft !== undefined) {
                this.failedDraft = draft;
                this.pendingDrafts.delete(requestId);
                if (!this.composer.text) {
                    this.composer.text = this.failedDraft;
                    this.failedDraft = '';
                }
                this.showToast('Post not sent. Your writing has been preserved.');
            }
        }
        if (type === 'snapshot') {
            this.applySnapshot(e);
            return;
        }
        if (type === 'realmMap') {
            if (!bool(e, 'pending')) this.realm = readRealm(e) ?? this.realm;
            return;
        }
        if (type === 'safety') {
            this.safetyMarks = objects(e, 'marks');
            return;
        }
        if (type === 'known') {
            // One's Known wolves (doc 50): the list, or one entry with all its recaps (also onto an open card).
            if (Array.isArray(e.wolves)) this.knownWolves = objects(e, 'wolves');
            const entry = obj(e, 'entry');
            if (entry) {
                this.knownOpen = entry;
                this.knownWolves = this.knownWolves.map(k => (str(k, 'id') === str(entry, 'id') ? {...entry, recaps: arr(entry, 'recaps').slice(0, 1)} : k));
                if (this.inspectedCharacter && str(this.inspectedCharacter, 'id') === str(entry, 'id'))
                    this.inspectedCharacter = {...this.inspectedCharacter, known: entry, note: str(entry, 'note')};
            } else if (!Array.isArray(e.wolves)) this.knownOpen = null;
            return;
        }
        if (type === 'shelf') {
            const books = objects(e, 'books');
            this.shelf = {tab: str(e, 'tab', 'shelf'), filter: str(e, 'filter', 'all'),
                books: num(e, 'offset') > 0 ? [...this.shelf.books, ...books] : books, more: bool(e, 'more'), open: objects(e, 'open')};
            return;
        }
        if (type === 'book') {
            this.bookOpen = obj(e, 'book');
            return;
        }
        if (type === 'talkHint') {
            this.talkHint = {npc: str(e, 'npc'), name: str(e, 'name'), until: this.clock + 60};
            this.showToast(str(e, 'text') || `Talk to ${str(e, 'name')} (T)`);
            return;
        }
        if (type === 'introducePrompt') {
            this.introducePrompt = {target: str(e, 'target'), text: str(e, 'text'), until: this.clock + num(e, 'seconds', 120)};
            return;
        }
        if (type === 'fanfare') {
            this.fanfare = {kind: str(e, 'kind'), kicker: str(e, 'kicker', 'QUICKENED IS OPEN'), title: str(e, 'title', 'Your name runs ahead of you.'),
                text: str(e, 'text')};
            return;
        }
        if (type === 'origin_intro') {
            const beats: OriginIntroBeat[] = arr(e, 'beats').filter(isObject).map(b => {
                const choices = arr(b, 'choices').filter(isObject).map(ch => ({
                    label: str(ch, 'label'),
                    replySpeaker: str(ch, 'replySpeaker'),
                    replyText: str(ch, 'replyText'),
                })).filter(ch => ch.label && ch.replyText);
                return {
                    kicker: str(b, 'kicker'),
                    speaker: str(b, 'speaker'),
                    text: str(b, 'text'),
                    ...(choices.length ? {choices} : {}),
                };
            }).filter(b => b.text);
            const questTitle = str(e, 'questTitle', str(e, 'name', 'Opening Quest'));
            const firstObjective = str(e, 'firstObjective');
            this.originIntro = {
                origin: str(e, 'origin'),
                tier: str(e, 'tier', 'normal'),
                warden: bool(e, 'warden'),
                name: str(e, 'name'),
                region: str(e, 'region'),
                factionName: str(e, 'factionName'),
                questTitle,
                firstObjective,
                firstAction: str(e, 'firstAction'),
                firstActionLabel: str(e, 'firstActionLabel'),
                lessons: arr(e, 'lessons').filter((x): x is string => typeof x === 'string' && x.length > 0),
                starterKit: arr(e, 'starterKit').filter((x): x is string => typeof x === 'string' && x.length > 0),
                beats,
                step: 0,
                chosen: {},
            };
            // Freeze movement cleanly while the scripted intro plays out.
            this.heldKeys.clear();
            this.freePose = null;
            this.walking = false;
            this.movementPending = false;
            this.facingPreview = false;
            this.onCue?.('questStart');
            if (questTitle) {
                this.pendingOriginQuest = {origin: str(e, 'origin'), title: questTitle, objective: firstObjective};
            }
            return;
        }
        if (type === 'tieOffer') {
            this.tieOffer = {tie: str(e, 'tie'), look: str(e, 'look', 'a newcomer'), starter: str(e, 'starter'), town: str(e, 'town'),
                until: this.clock + num(e, 'seconds', 180)};
            this.toast = 'A tie is offered to you: see under the map.';
            return;
        }
        if (type === 'howl') {
            const id = str(e, 'id'), heard = this.howls.has(id);
            this.howls.set(id, {bearing: num(e, 'bearing'), band: str(e, 'band'), status: str(e, 'status'), wolves: Math.trunc(num(e, 'wolves', 1)),
                canJoin: bool(e, 'canJoin'), until: this.clock + num(e, 'until', 60)});
            if (!heard) this.onCue?.(str(e, 'band') === 'near' ? 'howl' : 'howlFar');     // (The sound is in the world: always.)
            return;
        }
        if (type === 'fightLog') {
            this.fightLogs.set(str(e, 'session'), arr(e, 'lines').filter((l): l is string => typeof l === 'string'));
            return;
        }
        if (type === 'circles') {
            this.circles = objects(e, 'circles');
            this.circleInvites = objects(e, 'invites');
            if (this.channel.startsWith('circle:') && !this.circles.some(c => `circle:${str(c, 'id')}` === this.channel)) this.channel = 'ic';
            return;
        }
        if (type === 'friends') {
            this.friends = objects(e, 'friends');
            this.friendRequestsIn = objects(e, 'incoming');
            this.friendRequestsOut = objects(e, 'outgoing');
            if (this.privateTo && !this.friends.some(f => str(f, 'handle') === this.privateTo)) this.privateTo = '';
            if (str(e, 'toast')) this.showToast(str(e, 'toast'));
            return;
        }
        if (type === 'profile') {
            this.profileOwn = obj(e, 'own');
            this.account = obj(e, 'account');
            if (obj(e, 'rules')) this.profileRules = obj(e, 'rules');
            return;
        }
        // (Before the duplicate check below: a closer look's `id` is the wolf looked at, not a post, and looking at the
        // same wolf again must open the card again.)
        if (type === 'inspect') {
            this.inspectedCharacter = e;
            this.inspectedText = `${str(e, 'title')}\n\n${str(e, 'description', str(e, 'text'))}\n\n${str(e, 'state')}` +
                (str(e, 'injuries') ? `\n\nYou notice ${str(e, 'injuries')}.` : '');   // (What a closer look shows of injuries, doc 38.)
            this.modal = 'inspect';
            this.facingPreview = false;
            return;
        }
        if (type === 'archive') {
            this.archiveTask = e;                   // (Records to sort: doc 54, 7.)
            this.modal = 'archive';
            return;
        }
        if (type === 'welcome') {
            this.welcomeView = e;                   // (Back after a break: doc 56, 10.)
            this.modal = 'welcome';
            return;
        }
        if (type === 'tale_save_result' || type === 'tale_draft') {
            this.taleSaveResult = e;
            ++this.storytellerVersion;
            return;
        }
        if (type === 'credits') {
            this.creditsView = e;                   // (A tale's end, or a milestone: doc 58, 7.)
            this.modal = 'credits';
            return;
        }
        if (type === 'chronicle') {
            this.chronicleView = e;                 // (Doc 56, 8.)
            this.modal = 'chronicle';
            return;
        }
        if (type === 'journal') {
            this.journalView = e;
            this.modal = 'journal';
            return;
        }
        if (type === 'storyline') {
            if (str(e, 'toast')) this.showToast(str(e, 'toast'));   // (A step done, a story begun: doc 58.)
            return;
        }
        if (type === 'lore') {
            this.archiveTask = null;
            if (this.modal === 'archive') this.modal = '';
            this.showToast(`In your journal: ${str(e, 'topic')}`);
            return;
        }
        if (type === 'board') {
            this.boardView = e;                     // (A notice board: doc 54.)
            this.modal = 'board';
            return;
        }
        if (type === 'letters') {
            this.lettersCase = e;                   // (The case: doc 55.)
            return;
        }
        if (type === 'letterArrived') {
            this.showToast('A letter has come for you.');
            if (this.modal === 'letters') this.send({type: 'letters'});
            return;
        }
        const eventId = str(e, 'id');
        if (eventId && this.seenPosts.has(eventId)) return;
        if (eventId) this.seenPosts.add(eventId);
        if (type === 'missions') {
            // A faction's mission board (doc 32, 4.5).
            this.missionBoard = e;
            this.modal = 'missions';
            return;
        }
        if (type === 'missionOffer') {
            this.missionOffer = e;
            this.modal = 'mission_offer';
            return;
        }
        if (type === 'dialogue' || type === 'dialogue_close' || type === 'dialogue_shop') {
            this.dialogueEvent(type, e);
            return;
        }
        if (type === 'poiInspect') {
            const text = str(e, 'text');
            if (text) {
                this.poiInspect = {
                    id: str(e, 'id'),
                    name: str(e, 'name', 'Landmark'),
                    kind: str(e, 'kind', 'landmark'),
                    glyph: str(e, 'glyph', '◈'),
                    action: str(e, 'action', 'examine_poi'),
                    text,
                    hasScent: bool(e, 'hasScent'),
                    hasLook: bool(e, 'hasLook', true),
                    hasSearch: bool(e, 'hasSearch'),
                    hasListen: bool(e, 'hasListen'),
                    shownAt: this.clock,
                };
            }
            return;
        }
        if (type === 'reputation') {
            // Their name about town (doc 32, 1.4), as the residents who know them would put it.
            this.reputation = arr(e, 'lines').filter((l): l is string => typeof l === 'string');
            return;
        }
        if (type === 'tradeQuote') {
            const quantity = Math.trunc(num(e, 'quantity'));
            const asked = `${bool(e, 'buy') ? 'buy' : 'sell'}|${str(e, 'item')}|${quantity}`;
            this.shopAsked.delete(asked);
            this.shopQuotes.set(asked,
                {ok: bool(e, 'ok'), total: Math.max(0, Math.trunc(num(e, 'total'))), text: str(e, 'text').slice(0, 120)});
            ++this.shopVersion;
            return;
        }
        if (type === 'tradeResult') {
            // The shop window's receipt (the story has the world's line too). Prices move with every trade: quotes again.
            this.shopReceipts = [...this.shopReceipts, {ok: bool(e, 'ok'), text: str(e, 'text').slice(0, 160)}].slice(-5);
            if (this.dialogue && str(e, 'said')) {
                this.dialogue.line = str(e, 'said').slice(0, 300);      // (The keeper's word on the sale: the shop's strip.)
                ++this.dialogueVersion;
            }
            this.shopQuotes.clear();
            this.shopAsked.clear();
            this.askQuotes();
            ++this.shopVersion;
            return;
        }
        if (type === 'devResult') {
            // The Dev Console's answer (Core/RatwGameDev.cpp): kept in its log, and said in a toast.
            this.devLog.push({command: str(e, 'command'), ok: bool(e, 'ok'), text: str(e, 'text')});
            if (this.devLog.length > 30) this.devLog.splice(0, this.devLog.length - 30);
            if (!this.devConsole) this.showToast(str(e, 'text').split('\n')[0]);
            return;
        }
        if (type === 'devNotice') {
            // A word to the Dungeon Masters from outside the console (Docs/Design/85, 5.6: a story that needs them, the story
            // runner down): kept in its log under who said it, and said in a toast.
            this.devLog.push({command: '', ok: false, text: str(e, 'text'), notice: str(e, 'from') || 'Notice'});
            if (this.devLog.length > 30) this.devLog.splice(0, this.devLog.length - 30);
            if (!this.devConsole) this.showToast(str(e, 'from') ? `${str(e, 'from')}: ${str(e, 'text')}` : str(e, 'text'));
            return;
        }
        if (type === 'devCommands') {
            this.devCommands = arr(e, 'commands')
                .filter((c): c is [string, string] => Array.isArray(c) && typeof c[0] === 'string' && typeof c[1] === 'string')
                .map(c => [c[0], c[1]] as [string, string]);
            return;
        }
        if (type === 'discovery') {
            this.discoveryBanner = {
                id: str(e, 'id'),
                name: str(e, 'name'),
                kind: str(e, 'kind', 'landmark'),
                glyph: str(e, 'glyph', '◈'),
                scentSummary: str(e, 'scentSummary'),
                until: this.clock + 6.5,
            };
            return;
        }
        if (type === 'talkTarget') {
            this.addTarget(str(e, 'id'));
            return;
        }
        const post: Post = {
            to: arr(e, 'to').filter((v): v is string => typeof v === 'string').slice(0, 6),
            id: eventId, channel: str(e, 'channel', type === 'ooc' ? 'ooc' : 'ic'), kind: type,
            speaker: str(e, 'speaker', str(e, 'name', type === 'system' ? 'THE WORLD' : 'A voice')),
            color: Math.trunc(num(e, 'color')), text: str(e, 'text'), postedAt: this.clock, revealed: 0, system: false,
            party: bool(e, 'party'), chapter: bool(e, 'chapter'),
            ...(num(e, 'sequence', -1) >= 0 && (type === 'roleplay' || type === 'ooc') ? {sequence: num(e, 'sequence')} : {}),
        };
        const scene = obj(e, 'scene');
        if (scene) post.scene = {mine: bool(scene, 'mine'), colour: str(scene, 'colour', '#8796a3'), openness: str(scene, 'openness'),
            place: str(scene, 'place')};
        if (post.channel === 'circle') {
            // A circle's line (doc 50): its own tab, counted while another is open.
            post.channel = `circle:${str(e, 'circle')}`;
            post.outgoing = bool(e, 'outgoing');
            if (!post.outgoing && this.channel !== post.channel)
                this.unreadCircles[str(e, 'circle')] = (this.unreadCircles[str(e, 'circle')] ?? 0) + 1;
        }
        if (post.channel === 'private') {
            // A private message (doc 50): whom it is with, one's own copy or not, kept while away, and when sent.
            post.with = str(e, 'with');
            post.outgoing = bool(e, 'outgoing');
            post.kept = bool(e, 'kept') || bool(e, 'away');
            post.sentAt = num(e, 'at');
            if (!post.outgoing && this.channel !== 'private') ++this.unreadPrivate;
            if (!post.outgoing && !this.privateTo) this.privateTo = post.with;   // (So a reply goes back by default.)
        }
        const segments = objects(e, 'segments');
        if (segments.length) {
            const parts = segments.map(part => {
                const body = str(part, 'text');
                return body && str(part, 'kind') === 'speech' ? `"${body}"` : body;
            }).filter(Boolean);
            post.text = parts.join(' ');
        }
        // Parse structured expression beats from the server (or strip inline tags as fallback for older servers).
        const rawExprs = objects(e, 'expressions');
        let beats: ExpressionBeat[] = [];
        for (const b of rawExprs) {
            const em = str(b, 'emotion');
            if (isExpressionId(em)) beats.push({offset: Math.max(0, Math.trunc(num(b, 'offset'))), emotion: em});
        }
        const bareExpression = bool(e, 'bareExpression');
        if (!beats.length && post.channel === 'ic' && type === 'roleplay' && post.text) {
            const parsed = parseExpressionTags(post.text);
            if (parsed.beats.length) {
                beats = parsed.beats;
                post.text = parsed.text;
            }
        }
        if (bareExpression) {
            // Silent expression cue: update the speaker's live portrait on the map / Stage / In Sight without adding an empty feed row.
            const view = this.entities.get(str(e, 'speakerId', str(e, 'entityId')));
            if (view && beats.length) {
                view.expressionTimeline = buildExpressionTimeline('', beats);
                view.expressionStartedAt = this.clock;
            }
            return;
        }
        if (!post.text) return;
        // Keep mechanical status / skill-tick / scent chatter out of the roleplay chat feed;
        // surface important skill gains gently as a brief HUD toast instead.
        if (type === 'system') {
            const t = post.text.trim();
            if (/^(Status:|Walk-up friendly|Others may approach you|You settle and let the scene unfold|You pause to listen\.|You catch the scent of nearby wolves|No distinct unseen scent reaches you|Your nose catches a drift of|A maker's scent reaches you|Faint wolf scent reaches|A distinct wolf scent reaches|(Strong|Distinct|Faint) scent from roughly|Connected to )/i.test(t)) {
                return;
            }
            if (/^(Your nose grows keener|Your .+ sharpened|You are now (sitting|lying|standing))/i.test(t)) {
                if (/^(Your nose grows keener|Your .+ sharpened)/i.test(t)) this.showToast(t);
                return;
            }
            if (/^Move closer to .+ first\.$/i.test(t)) {
                this.showToast(t);
            }
        }
        if (beats.length) {
            post.expressions = beats;
            post.expressionTimeline = buildExpressionTimeline(post.text, beats);
        }
        // A voice too far off to make out a word of: said so once, not a row of "...".
        if (bool(e, 'anonymous') && /^"?(\.\.\.|…|\s)+"?$/.test(post.text)) {
            const last = this.posts.at(-1);
            if (last?.faint && this.clock - last.postedAt < 20) return;
            post.text = 'Words too far off to make out.';
            post.faint = true;
        }
        if (bool(e, 'muffled')) post.muffled = true;
        post.system = type === 'system' || type === 'error';
        // One's own words are already known: shown at once, not written out again.
        const own = (post.speaker === str(obj(this.snapshot, 'self'), 'name') && !bool(e, 'anonymous')) || !!post.outgoing;
        post.revealed = post.system || own || post.channel !== 'ic' ? post.text.length : 0;
        if (type === 'error') this.showToast(post.text);
        // Whose face goes beside it (the user's notes, 2026-11-14): the speaker's own, by the id the line carries, with the
        // look it had when it was said (or, failing that, as In Sight has it). The server puts both on a line only while
        // this wolf is shown the speaker (doc 80); none for the world's lines, a voice not put to a wolf, or an older
        // server's line (no id: no face, never a guess by name).
        const speakerId = str(e, 'speakerId');
        if (speakerId && !post.system && !post.faint && !bool(e, 'anonymous')) {
            post.speakerId = speakerId;
            const known = this.entities.get(speakerId);
            const appearance = obj(e, 'appearance') ?? known?.appearance ?? null;
            const artwork = str(e, 'artwork') || (known?.artwork ?? '');
            if (appearance || artwork) post.face = {appearance, artwork};
        }
        this.posts.push(post);
        if (this.posts.length > 300) this.posts.splice(0, this.posts.length - 300);
        // In a scene each speaker has their own panel with their face (the user, 2026-11-20): a player's words heard
        // while it plays go into that player's panel, by the same rule as the face beside the line (only when shown).
        if (this.cinematic.current && post.channel === 'ic' && post.kind === 'roleplay' && !post.faint && post.speakerId && post.face) {
            const self = post.speakerId === str(obj(this.snapshot, 'self'), 'id');
            if (self || this.entities.get(post.speakerId)?.kind === 'player')
                this.cinematic.hear(eventId || `${post.speakerId}@${this.clock}`, {id: post.speakerId, name: post.speaker,
                    appearance: post.face.appearance, artwork: post.face.artwork, self}, post.text, this.clock);
        }
        this.transcriptScroll = 0;
        const view = this.entities.get(str(e, 'speakerId', str(e, 'entityId')));
        if (view) {
            view.spokenAt = this.clock;
            if (post.expressionTimeline?.beats.length) {
                view.expressionTimeline = post.expressionTimeline;
                view.expressionStartedAt = this.clock;
            }
            // Its bubble (the user, 2026-11-14): what was said, as far as this wolf heard it (the server sends only
            // that, and the speaker's id only when this wolf's screen shows them), trailing off past a length.
            const words = post.channel === 'ic' && !post.faint && post.kind === 'roleplay'
                ? bubbleText(spokenWords(segments.map(part => ({kind: str(part, 'kind'), text: str(part, 'text')})), post.text), 130) : '';
            if (words) {
                const dur = Math.max(bubbleSeconds(words), post.expressionTimeline?.duration ?? 0);
                view.said = words;
                view.saidAt = this.clock;
                view.saidUntil = this.clock + dur;
                view.saidColor = post.color;
            }
        }
    }

    // ------------------------------------------------------------------ Time

    /** Once a frame: `time` is seconds since the page opened, `delta` since the last frame. */
    tick(time: number, delta: number) {
        this.clock = time;
        // The shop window opened from a conversation closed (Esc, ×, or anything else): it ends with the keeper's farewell.
        if (this.modal !== 'trade' && this.dialogue?.inShop) {
            this.send({type: 'dialogue_close', session: this.dialogue.session, why: 'shop'});
            this.dialogue = null;
            ++this.dialogueVersion;
        }
        this.askForRealm();
        // The fight's sounds (doc 37, phase 3): played by the page's sound (ui/sound.ts), if it has one.
        for (const cue of this.fx.takeCues()) this.onCue?.(cue);
        this.motionClock += Math.max(0, delta);
        // Smooth 60fps stillness, active Scenting, and active Listening sensory state updates.
        const meStill = this.entities.get(this.selfId);
        if (meStill && delta > 0) {
            const dt = Math.min(0.5, delta);
            const moved = meStill.moving || this.heldKeys.size > 0 ||
                (this.lastScentPos !== null && Math.hypot(meStill.x - this.lastScentPos[0], meStill.y - this.lastScentPos[1]) > 0.04);
            this.lastScentPos = [meStill.x, meStill.y];
            if (moved || this.battle) {
                this.scentStillSeconds = Math.max(0, this.scentStillSeconds - dt * 3.5);
                if (this.scenting) this.scenting = false;
                if (this.listening) this.listening = false;
            } else {
                this.scentStillSeconds = Math.min(12, this.scentStillSeconds + dt);
            }
            // Ease hazy scenting vignette & slow reveal timer (smells bloom slowly while standing still).
            if (this.scenting) {
                this.scentingStrength = Math.min(1, this.scentingStrength + dt / 1.4);
                this.scentRevealSeconds = Math.min(10, this.scentRevealSeconds + dt);
                if (time - this.lastScentKeepalive >= 10) {
                    this.lastScentKeepalive = time;
                    this.send({type: 'action', action: 'smell', target: ''});
                }
            } else {
                this.scentingStrength = Math.max(0, this.scentingStrength - dt / 0.65);
                this.scentRevealSeconds = Math.max(0, this.scentRevealSeconds - dt * 2.5);
            }
            // Ease listening focus & spawn rhythmic yellow soundwaves for visible moving/speaking wolves too.
            if (this.listening) {
                this.listeningStrength = Math.min(1, this.listeningStrength + dt / 1.0);
                if (time - this.lastListenKeepalive >= 12) {
                    this.lastListenKeepalive = time;
                    this.send({type: 'action', action: 'listen', target: ''});
                }
                for (const e of this.entities.values()) {
                    if (e.self || e.beyond) continue;
                    const dist = Math.hypot(e.x - meStill.x, e.y - meStill.y);
                    if (dist > 28) continue;
                    const sk = `snd:${Math.round(e.x * 0.4)},${Math.round(e.y * 0.4)}`;
                    if (e.speaking) this.emitSoundWave(e.x, e.y, 0.85, 'voice', `${sk}:voice`);
                    else if (e.moving) this.emitSoundWave(e.x, e.y, e.state === 'crouching' ? 0.28 : 0.62, 'step', `${sk}:step`);
                }
            } else {
                this.listeningStrength = Math.max(0, this.listeningStrength - dt / 0.55);
            }
        }
        if (this.soundWaves.length) {
            this.soundWaves = this.soundWaves.filter(w => time - w.bornAt < 2.95);
        }
        const now = this.motionClock - this.motionOffset;
        for (const view of this.entities.values()) {
            if (!view.self) {
                // Others are drawn a tenth of a second in the past, always between two poses the server sent.
                const pose = view.motion.at(now - 0.1);
                view.x = pose.x;
                view.y = pose.y;
                view.facing = pose.facing;
                continue;
            }
            if (this.walkFreely(view, delta)) continue;
            // The player's own wolf answers at once: its newest pose, carried a little ahead while it is moving, and
            // eased toward rather than jumped to, so jitter in arrival never shows. A real jump (a door, a correction
            // of more than two tiles) is taken at once.
            const moving = view.moving || this.heldKeys.size > 0;
            let pose = view.motion.at(now - 0.03, moving ? 0.12 : 0.05);
            // Held (doc 31, Phase 3): the server walks the wolf, and the page predicts it with the same rules: from the
            // server's newest pose, the keys held walked on for the time since, never through a wall.
            const predicted = this.predictHeld(view.motion, now);
            if (predicted) pose = predicted;
            const gap = Math.hypot(pose.x - view.x, pose.y - view.y);
            const ease = gap > 2 || !view.placed ? 1 : 1 - Math.exp(-delta / 0.05);
            view.x += (pose.x - view.x) * ease;
            view.y += (pose.y - view.y) * ease;
            view.facing = pose.facing;
            view.placed = true;
        }
        // A wolf out of sight is no longer spoken to.
        if (this.talkTargets.some(id => !this.entities.has(id))) this.talkTargets = this.talkTargets.filter(id => this.entities.has(id));
        const settle = Math.exp(-delta / 0.28);
        this.cameraShift = [this.cameraShift[0] * settle, this.cameraShift[1] * settle];
        if (Math.abs(this.cameraShift[0]) + Math.abs(this.cameraShift[1]) < 0.5) this.cameraShift = [0, 0];
        if (!this.canFaceAt(this.hover)) this.facingPreview = false;
        if (this.typingSent && this.clock - this.lastTyping > 3) this.setTyping(false);
        if (this.chat && this.clock - this.lastTyping < 3 && (!this.typingSent || this.clock - this.lastTypingSent > 1)) this.setTyping(true);
        if (!this.chat && this.heldKeys.size && this.clock - this.lastMove > 0.075 && !this.freeWalking()) this.sendMove();
        this.shadeTerrain();
        for (const post of this.posts)
            if (post.channel === 'ic' && post.revealed < post.text.length) {
                if (this.revealSpeed === 0 || this.reducedMotion) post.revealed = post.text.length;
                else {
                    this.revealFraction += delta * this.revealSpeed;
                    const n = Math.floor(this.revealFraction);
                    this.revealFraction -= n;
                    post.revealed = Math.min(post.text.length, post.revealed + n);
                }
                break;
            }
    }

    // ------------------------------------------------------------------ Terrain shading

    /**
     * Works out again what is on the wolf's screen, when it stands on a new tile or the cell changed: every tile of
     * the screen's rectangle the page knows is shown as seen (doc 80: no line of sight, no range, no light), the rest
     * of what it knows as remembered.
     */
    private shadeTerrain() {
        if (!this.clientSight || this.battle) return;     // (In an arena, the whole arena is seen.)
        const me = this.entities.get(this.selfId);
        if (!me || !this.tileRows.length) return;
        const x = this.freePose ? this.freePose.x : me.x, y = this.freePose ? this.freePose.y : me.y;
        const key = `${this.cellId}|${this.cellVersion}|${Math.floor(x)},${Math.floor(y)}|${this.fringe}`;
        if (key === this.sightKey) return;
        this.sightKey = key;
        const band = this.fringe;
        const r = screenRect(x, y, this.cellWidth, this.cellHeight, band);
        const off = (glyphs: string) => shadeRow(glyphs, 0, -1);
        this.visibilityRows = this.tileRows.map((glyphs, ty) => ty < r.y0 || ty > r.y1 ? off(glyphs) : shadeRow(glyphs, r.x0, r.x1));
        if (band)
            this.fringeVisibility = this.fringeRows.map((glyphs, row) => {
                // A band row: whole above and below the cell (from -band), else its two ends (the east one from the
                // cell's width on).
                const ty = row - band;
                if (ty < r.y0 || ty > r.y1) return off(glyphs);
                if (row < band || row >= band + this.cellHeight) return shadeRow(glyphs, r.x0 + band, r.x1 + band);
                return shadeRow(glyphs.slice(0, band), r.x0 + band, r.x1 + band) + shadeRow(glyphs.slice(band), r.x0 - this.cellWidth, r.x1 - this.cellWidth);
            });
    }

    // ------------------------------------------------------------------ Walking freely

    /** The page walks its own wolf: the server allows it, the walker is here, and the wolf is on its feet. */
    freeWalking(): boolean {
        if (this.sceneLocked || !this.walker || !this.walkAsked || this.movementMode !== 0) return false;
        const posture = str(obj(this.snapshot, 'self'), 'posture', 'standing');
        return posture === 'standing' || posture === 'crouching';
    }

    /** One frame of free walking for the player's own wolf: false when the server walks it instead. */
    private walkFreely(view: {x: number; y: number; facing: number; moving: boolean; placed?: boolean; motion: MotionBuffer}, delta: number): boolean {
        if (!this.freeWalking() || !this.walker) return false;
        if (!this.freePose) {
            const newest = view.motion.samples.at(-1);
            if (!newest) return false;
            this.freePose = {x: newest.x, y: newest.y, facing: newest.facing};
        }
        const held = (code: string) => (this.heldKeys.has(code) ? 1 : 0);
        const ix = this.chat ? 0 : held('KeyD') - held('KeyA'), iy = this.chat ? 0 : held('KeyS') - held('KeyW');
        // Not walking, and every pose of its own answered: where the server has the wolf is where it is (the server
        // may have walked it: a route, a script's keys, a push).
        if (!ix && !iy && !this.poseUnsent && this.poseAckSeen >= this.poseSeq) {
            const newest = view.motion.samples.at(-1);
            if (newest && Math.hypot(newest.x - this.freePose.x, newest.y - this.freePose.y) > 1e-3) {
                this.freePose = {x: newest.x, y: newest.y, facing: newest.facing};
                this.easeUntil = this.clock + 0.15;
            }
        }
        const pose = this.freePose;
        if (ix || iy) {
            this.ensureWalkerCell();
            if (!this.walking) {
                this.walking = true;
                this.inputToMotion.push(0);        // Walked at once, on this very frame.
                if (this.inputToMotion.length > 30) this.inputToMotion.shift();
                this.facingPreview = false;
                this.mapPan = [0, 0];
            }
            const self = obj(this.snapshot, 'self');
            const step = this.walker.step(pose.x, pose.y, ix, iy, num(self, 'walkSpeed', 2.6), str(self, 'posture') === 'crouching',
                num(self, 'moveFactor', 1), Math.min(Math.max(delta, 0), 0.1));
            pose.x = step.x;
            pose.y = step.y;
            pose.facing = Math.atan2(iy, ix);
            this.poseUnsent = true;
        } else if (this.walking) {
            this.walking = false;
            this.poseUnsent = true;                // The last pose, where it stopped.
        }
        if (this.nudgeByBodies(pose)) this.poseUnsent = true;
        // Twenty poses a second while walking (also while pushing into a door: the heading takes it through).
        if (this.poseUnsent && this.clock - this.lastPoseSent >= 0.05) {
            ++this.poseSeq;
            if (this.poseSender) this.poseSender(this.poseSeq, pose.x, pose.y, pose.facing, ix, iy);
            else this.send({type: 'pose', seq: this.poseSeq, x: pose.x, y: pose.y, facing: pose.facing, ix, iy});
            this.lastPoseSent = this.clock;
            this.poseUnsent = !!(ix || iy);
            this.lastMove = this.clock;
        }
        const ease = this.clock < this.easeUntil ? 1 - Math.exp(-delta / 0.04) : 1;
        view.x += (pose.x - view.x) * ease;
        view.y += (pose.y - view.y) * ease;
        view.facing = pose.facing;
        view.moving = !!(ix || iy);
        view.placed = true;
        return true;
    }

    /**
     * Bodies (Core/RatwStep.h, BodyRadius): the page's own wolf never stands on another. Pressed against one, it gives
     * way half the overlap, so walking into someone is slowed by them; the server, which leaves a page-walked wolf to
     * its page, pushes the other the rest. True if it moved.
     */
    private nudgeByBodies(pose: {x: number; y: number}): boolean {
        if (!this.walker) return false;
        let moved = false;
        for (const [id, other] of this.entities) {
            if (id === this.selfId || other.self) continue;
            const dx = pose.x - other.x, dy = pose.y - other.y, d = Math.hypot(dx, dy);
            if (d >= BodyWidth) continue;
            // On the very same spot: apart along a direction fixed by who it is.
            const nx = d > 1e-9 ? dx / d : Math.cos(id.length), ny = d > 1e-9 ? dy / d : Math.sin(id.length);
            const push = (BodyWidth - d) / 2;
            const x = pose.x + nx * push, y = pose.y + ny * push;
            if (!this.walker.passable(x, y, pose.x, pose.y)) continue;   // Not into a wall: the other gives way instead.
            pose.x = x;
            pose.y = y;
            moved = true;
        }
        return moved;
    }

    /** Where the server will have the wolf, held: its newest pose walked on by the keys held (null when not held). */
    private predictHeld(motion: MotionBuffer, now: number): {time: number; x: number; y: number; facing: number} | null {
        if (!this.walker || this.movementMode !== 1 || this.chat) return null;
        const held = (code: string) => (this.heldKeys.has(code) ? 1 : 0);
        const ix = held('KeyD') - held('KeyA'), iy = held('KeyS') - held('KeyW');
        const newest = motion.samples.at(-1);
        if ((!ix && !iy) || !newest) return null;
        const self = obj(this.snapshot, 'self');
        const posture = str(self, 'posture', 'standing');
        if (posture !== 'standing' && posture !== 'crouching') return null;
        this.ensureWalkerCell();
        const ahead = clamp(now - newest.time, 0, 0.25);
        const step = this.walker.step(newest.x, newest.y, ix, iy, num(self, 'walkSpeed', 2.6), posture === 'crouching', num(self, 'moveFactor', 1), ahead);
        return {time: now, x: step.x, y: step.y, facing: Math.atan2(iy, ix)};
    }

    // ------------------------------------------------------------------ Sending

    /** The walker's copy of the cell, again when the cell or the Chapters' built structures in it change (doc 32, 5.7). */
    private ensureWalkerCell() {
        if (!this.walker) return;
        const blocked = objects(this.snapshot, 'structures').filter(st => bool(st, 'blocks')).map(st => `${num(st, 'x')},${num(st, 'y')}`);
        const key = blocked.join(';');
        if (this.walkerVersion === this.cellVersion && this.walkerBlocked === key) return;
        const fringe: FringeGround | null = this.fringe ? {band: this.fringe, rows: this.fringeRows, heights: this.fringeHeights} : null;
        this.walker.setCell(this.cellWidth, this.cellHeight, this.tileRows, this.tileHeights, this.doorStates, new Set(blocked), fringe);
        this.walkerVersion = this.cellVersion;
        this.walkerBlocked = key;
    }

    /** A faction command (doc 32, Part 4): taking a mission. */
    sendFaction(fields: Json) {
        this.send({type: 'faction', ...fields});
    }

    /** In a Chapter (doc 32, Part 3). */
    inChapter(): boolean {
        return !!str(obj(obj(this.snapshot, 'self'), 'chapter'), 'id');
    }

    /** A Chapter command (doc 32, Part 3): found, agree, invite, ranks, the treasury, the hostile list... */
    sendChapter(fields: Json) {
        this.send({type: 'chapter', ...fields});
    }

    /** The individual social game (doc 32, Part 1): stars, Stories, notes, a name about town. */
    /** Mute, block or report (doc 50): a wolf by its id, or a line by its number (its author is found by the server). */
    sendSafety(verb: string, extra: Json = {}) {
        this.send({type: 'safety', verb, ...extra});
    }

    /** Opens the safety menu for a wolf or a line: mute, block, or report with a category and a note. */
    openSafety(about: {target?: string; line?: number; label: string}) {
        this.reportTarget = about;
        this.modal = 'report';
    }

    /** Friends (doc 50): "request" (by handle, or `target` from a card), "accept", "decline", "cancel", "remove",
     * "share" (with `on`), each with the friend's handle. The server answers with the list. */
    sendFriends(verb: string, extra: Json = {}) {
        this.send({type: 'friends', verb, ...extra});
    }

    /** Known wolves (doc 50): "list", "get", "tag" (`tag`, `custom`), "note" (`text`), "forget", "unrecap" (`recap`). */
    /** Letters (doc 55): write, read, keep, burn, sendOn, reply; the case comes back as a `letters` event. */
    sendLetter(verb: string, extra: Json = {}) {
        this.send({type: 'letter', verb, ...extra});
    }

    openLetters() {
        if (this.chat) this.setChat(false);
        this.heldKeys.clear();
        this.sendMove();
        this.modal = 'letters';
        this.send({type: 'letters'});
    }

    sendKnown(verb: string, extra: Json = {}) {
        this.send({type: 'known', verb, ...extra});
    }

    /** Circles (doc 50): "create" (`name`), "invite"/"remove"/"officer" (`handle`), "accept", "decline", "leave", "share" (`on`),
     * "night" (`at`, `place`, `line`), "unnight" (`night`), "disband", each with the circle's id. */
    sendCircle(verb: string, extra: Json = {}) {
        this.send({type: 'circle', verb, ...extra});
    }

    /** Story books (doc 51): "start", "link", "next", "title", "summary", "chapter", "summarise", "move", "remove",
     * "share", "hide", "finish", "agree", "object", "official", "approve", "volume", "open", "shelf". */
    /** The innkeeper's prompt answered (doc 52): introduce oneself (to the newcomer, or aloud to the room), or not now. */
    answerIntroduce(introduce: boolean) {
        if (!this.introducePrompt) return;
        if (introduce) this.sendAction('introduce', this.introducePrompt.target);
        this.introducePrompt = null;
    }

    /** A tie offered to this wolf as a mentor (doc 52): taken, or passed to the next. */
    answerTie(verb: 'accept' | 'pass') {
        if (!this.tieOffer) return;
        this.send({type: 'mentor', verb, tie: this.tieOffer.tie});
        this.tieOffer = null;
    }

    sendBook(verb: string, extra: Json = {}) {
        this.send({type: 'book', verb, ...extra});
    }

    /** The bookshelf: a tab ("shelf" or "unaffiliated") and a filter, from the top (or the next forty). */
    openShelf(tab = this.shelf.tab, filter = this.shelf.filter, more = false) {
        this.sendBook('shelf', {tab, filter, offset: more ? this.shelf.books.length : 0});
        if (!more) this.shelf = {...this.shelf, tab, filter, books: [], more: false};
        this.modal = 'stories';
    }

    /** A book, opened. */
    openBook(id: string) {
        this.sendBook('open', {book: id});
        this.modal = 'book';
    }

    /** Writes to a friend: the PRIVATE tab, with them chosen. */
    messageFriend(handle: string) {
        this.privateTo = handle;
        this.channel = 'private';
        this.unreadPrivate = 0;
        this.modal = '';
        this.transcriptScroll = 0;
    }

    /** One's roleplay profile (doc 50): a change of fields, or a verb ("status", "walkup", "handle", "experience",
     * "settings", "get") with its value. The server answers with the profile as saved. */
    sendProfile(verb: string, extra: Json = {}) {
        this.send({type: 'profile', verb, ...extra});
    }

    sendSocial(fields: Json) {
        this.send({type: 'social', ...fields});
        if (fields.verb === 'note' && this.inspectedCharacter && this.inspectedCharacter.id === fields.target)
            this.inspectedCharacter = {...this.inspectedCharacter, note: fields.text};
    }

    /** Spawn unmistakable visual acoustic ripples directly from a scripted world source (e.g. Watch pounding on a door). */
    emitScriptedSoundWave(x: number, y: number, kind: 'knock' | 'rattle' | 'step' | 'bell' = 'knock', count = 3) {
        const spacing = kind === 'knock' ? 0.34 : kind === 'bell' ? 0.42 : kind === 'step' ? 0.24 : 0.18;
        const loudness = kind === 'knock' || kind === 'bell' ? 1.0 : kind === 'step' ? 0.48 : 0.72;
        for (let i = 0; i < count; ++i) {
            this.soundWaves.push({
                x,
                y,
                bornAt: this.clock + i * spacing,
                loudness,
                kind,
                alwaysVisible: true,
            });
        }
        if (this.soundWaves.length > 48) this.soundWaves.splice(0, this.soundWaves.length - 48);
    }

    /** Spawns a throttled, natural-cadence soundwave pulse at an active sound source (footstep/speech/fight). */
    emitSoundWave(x: number, y: number, loudness: number, kind: string, key: string) {
        const minGap = kind === 'voice' ? 1.60 : kind === 'fight' ? 1.05 : 1.45;
        const prev = this.lastWaveAt.get(key) ?? -99;
        if (this.clock - prev < minGap) return;
        // Also avoid stacking waves from nearly identical coordinates within a short beat.
        for (let i = this.soundWaves.length - 1; i >= 0; --i) {
            const w = this.soundWaves[i];
            if (this.clock - w.bornAt < 0.95 && Math.hypot(w.x - x, w.y - y) < 2.2) return;
        }
        this.lastWaveAt.set(key, this.clock);
        if (this.lastWaveAt.size > 120) this.lastWaveAt.clear();
        this.soundWaves.push({x, y, bornAt: this.clock, loudness, kind});
        if (this.soundWaves.length > 24) this.soundWaves.shift();
    }

    /** Toggles active Smell mode (stays active until the player moves or toggles off). */
    toggleScenting() {
        if (this.scenting) {
            this.scenting = false;
            return;
        }
        this.sendAction('smell');
    }

    /** Toggles active Listen mode (stays active until the player moves or toggles off). */
    toggleListening() {
        if (this.listening) {
            this.listening = false;
            return;
        }
        this.sendAction('listen');
    }

    inspectLandmark(id: string, action: string) {
        const lm = this.landmarks.find(l => l.id === id);
        const me = this.entities.get(this.selfId);
        if (lm && me && Math.hypot(me.x - lm.x, me.y - lm.y) > 5.8) {
            this.pendingPoi = {id: lm.id, action, x: lm.x, y: lm.y, until: this.clock + 18};
            this.send({type: 'path', x: lm.x, y: lm.y});
            this.showToast(`Moving closer to ${lm.name}…`);
            return;
        }
        this.pendingPoi = null;
        this.sendAction(action, id);
    }

    sendAction(action: string, target = '', extra: Json = {}) {
        // Introduce to a resident is the window's own (doc 84 §13.2, Phase 13): "I'm Kestrel." said there, and answered.
        if (action === 'introduce' && target && this.entities.get(target)?.kind === 'npc' && this.dialogueIntroduceServer()) {
            this.openDialogue(target, 'introduce');
            return;
        }
        // An introduction is said aloud, so whoever hears it learns the name (doc 32): "I'm Kestrel."
        if (action === 'introduce' || action.startsWith('introduce as ')) {
            const name = action === 'introduce' ? str(obj(obj(this.snapshot, 'self'), 'names'), 'name') : action.slice('introduce as '.length);
            if (!name) return;
            this.send({type: 'chat', requestId: `post_${++this.nextRequestId}`, text: `"I'm ${name}."`, channel: 'ic', volume: 'speak',
                ...(target ? {targets: [target]} : {})});
            return;
        }
        if (action === 'smell') {
            if (!target) {
                this.scenting = true;
                this.scentSweepAt = this.clock;
                this.lastScentKeepalive = this.clock;
            }
            this.onCue?.('smell');
        } else if (action === 'listen') {
            if (!target) {
                this.listening = true;
                this.lastListenKeepalive = this.clock;
            }
            this.onCue?.('listen');
        } else if (action === 'eat') this.onCue?.('eat');
        else if (action === 'lay' || action === 'sit' || action === 'sleep') this.onCue?.('rest');
        else if (action === 'guard' || action === 'brace') this.onCue?.('guard');
        else if (action === 'shove') this.onCue?.('shove');
        this.send({type: 'action', action, target, ...extra});
    }

    showToast(text: string) {
        this.toast = text;
        this.toastUntil = this.clock + 5;
    }

    setTyping(active: boolean) {
        active = active && (this.channel === 'ic' || this.channel === 'party' || this.channel === 'chapter');
        if (this.typingSent === active && (!active || this.clock - this.lastTypingSent < 1)) return;
        this.typingSent = active;
        this.lastTypingSent = this.clock;
        this.send({type: 'typing', active});
    }

    setChat(active: boolean) {
        this.chat = active;
        this.facingPreview = false;
        this.heldKeys.clear();
        this.sendMove();
        this.contextTarget = '';
        if (active) {
            this.modal = '';
            this.composer.focus();
        } else {
            this.setTyping(false);
            this.composer.blur();
        }
    }

    /** Marked a Dungeon Master by the Dungeon Master app: the Dev Console is theirs. */
    isDungeonMaster() {
        return bool(obj(this.snapshot, 'self'), 'dungeonMaster');
    }

    /** A community world's host (doc 77, 3.2): the same console, with the host's commands, never the Dev Console's. */
    isHost() {
        return bool(obj(this.snapshot, 'self'), 'host');
    }

    /** Whether the console is this player's: a Dungeon Master's Dev Console, or a host's. */
    hasConsole() {
        return this.isDungeonMaster() || this.isHost();
    }

    /** A Dev Console command ("/fight-test-1"), for the server to answer with a devResult. */
    runDevCommand(command: string) {
        const text = command.trim();
        if (!text || !this.hasConsole()) return;
        this.send({type: 'dev', command: text.startsWith('/') ? text : `/${text}`});
    }

    /** Opens or closes the Dev Console (only ever for a Dungeon Master); the first time, asks the server what it offers. */
    toggleDevConsole(open = !this.devConsole) {
        this.devConsole = open && this.hasConsole();
        if (this.devConsole) {
            this.modal = '';
            this.setChat(false);
            if (!this.devCommandsAsked || !this.devCommands.length) {
                this.devCommandsAsked = true;
                this.send({type: 'devCommands'});
            }
        }
    }

    /** The commands that begin with what is typed (a leading "/" or not), alphabetically: all of them for nothing typed. */
    devSuggestions(typed: string): [string, string][] {
        const [word = '', ...rest] = typed.trim().toLowerCase().replace(/^\/+/, '').split(/\s+/);
        return this.devCommands
            .filter(([name]) => (rest.length ? name.slice(1).toLowerCase() === word : name.slice(1).toLowerCase().startsWith(word)))
            .sort(([x], [y]) => x.localeCompare(y));
    }

    submitPost() {
        const text = this.composer.text.trim();
        // A game command (commands.ts): run here, never said. (A Dungeon Master's Dev Console keeps its own names.)
        const command = commandToRun(this, text);
        if (command && !(this.isDungeonMaster() && this.devCommands.some(([name]) => name.slice(1).toLowerCase() === command.command.name))) {
            this.composer.text = '';
            this.slashPick = 0;
            this.setChat(false);
            command.command.run!(this, command.arg);
            return;
        }
        if (text.startsWith('/') && this.isDungeonMaster()) {
            const firstWord = /^\/([a-zA-Z]+)/.exec(text)?.[1] ?? '';
            if (!resolveExpression(firstWord)) {
                // A Dungeon Master's slash command goes to the Dev Console, never into the world as words.
                this.composer.text = '';
                this.runDevCommand(text);
                this.setChat(false);
                this.toggleDevConsole(true);          // Where the answer is.
                return;
            }
        }
        const story = storyCommand(text);
        if (story) {
            // A storyteller's (or a participant's dice): to the tale, never said aloud (doc 58, 5).
            this.composer.text = '';
            this.send(story);
            this.setChat(false);
            return;
        }
        // While a dialogue window is open, words typed in the chat box are said in it (doc 84 §13.2, Phase 12): its free
        // talk, answered there.
        if (text && this.dialogue && this.channel === 'ic' && this.sayDialogue(text.replace(/^"(.*)"$/s, '$1'))) {
            this.composer.text = '';
            this.setChat(false);
            return;
        }
        if (text && this.channel === 'private' && !this.privateTo) {
            this.showToast('Choose a friend to write to, above the box.');
            return;
        }
        if (text) {
            const id = `post_${++this.nextRequestId}`;
            this.pendingDrafts.set(id, text);
            this.composer.text = '';
            this.send({type: 'chat', requestId: id, text, channel: this.channel, volume: this.volume,
                ...(this.channel === 'ic' && this.speakingTo().targets.length ? {targets: this.speakingTo().targets.map(t => t.id)} : {}),
                ...(this.channel === 'private' ? {to: this.privateTo} : {}),
                ...(this.channel.startsWith('circle:') ? {channel: 'circle', circle: this.channel.slice('circle:'.length)} : {})});
        }
        this.setChat(false);
    }

    composerChanged() {
        if (!this.chat) return;
        this.slashDismissedAt = '';
        this.lastTyping = this.clock;
        if (this.channel === 'ic' || this.channel === 'party' || this.channel === 'chapter') this.setTyping(true);
    }

    /** Current caret position inside the composer (defaults to end of text for FakeComposer when not moved). */
    composerCaret(): number {
        const len = this.composer.text.length;
        if (this.composer.caret === undefined) return len;
        return Math.max(0, Math.min(this.composer.caret, len));
    }

    /** Unified autocomplete list for the composer: game commands at line start + inline `/emotion` cues anywhere. */
    composerSuggestions(): ComposerSuggestion[] {
        if (!this.chat) return [];
        const text = this.composer.text;
        if (this.slashDismissedAt && this.slashDismissedAt === text) return [];
        const caret = this.composerCaret();
        const trigger = activeSlashAtCaret(text, caret);
        if (!trigger) return [];
        const out: ComposerSuggestion[] = [];
        if (trigger.atLineStart) {
            for (const command of slashSuggestions(this, text)) out.push({kind: 'command', command});
        }
        const icLike = this.channel === 'ic' || this.channel === 'party' || this.channel === 'chapter';
        if (icLike) {
            for (const spec of expressionSuggestions(trigger.prefix))
                out.push({kind: 'expression', spec, replaceStart: trigger.start, replaceEnd: trigger.end});
        }
        return out;
    }

    /** Apply one suggestion from the autocomplete popup (used by Tab, Enter and mouse click). */
    applySuggestion(item: ComposerSuggestion, fromEnter = false): boolean {
        if (item.kind === 'command') {
            const c = item.command;
            this.composer.text = `/${c.name}${c.args ? ' ' : ''}`;
            this.slashPick = 0;
            if (!fromEnter || c.args) return true;
            this.submitPost();
            return true;
        }
        const insert = `/${item.spec.id} `;
        if (this.composer.replaceRange) this.composer.replaceRange(item.replaceStart, item.replaceEnd, insert);
        else this.composer.text = this.composer.text.slice(0, item.replaceStart) + insert + this.composer.text.slice(item.replaceEnd);
        this.slashPick = 0;
        return true;
    }

    /** Insert an `/emotion ` token at the current caret position (used by the visual Expression Grid). */
    insertExpression(id: ExpressionId) {
        if (!this.chat) this.setChat(true);
        const text = this.composer.text;
        const caret = this.composerCaret();
        const trigger = activeSlashAtCaret(text, caret);
        if (trigger) {
            const insert = `/${id} `;
            if (this.composer.replaceRange) this.composer.replaceRange(trigger.start, trigger.end, insert);
            else this.composer.text = text.slice(0, trigger.start) + insert + text.slice(trigger.end);
        } else {
            const needsSpaceBefore = caret > 0 && !/[\s("'*]/.test(text[caret - 1]);
            const insert = `${needsSpaceBefore ? ' ' : ''}/${id} `;
            if (this.composer.replaceRange) this.composer.replaceRange(caret, caret, insert);
            else this.composer.text = text.slice(0, caret) + insert + text.slice(caret);
        }
        this.slashPick = 0;
        this.composer.focus();
        this.composerChanged();
    }

    /** A key in the composer; true when the game took it. */
    composerKey(k: KeyInput): boolean {
        // The command / expression popup above the box: Up and Down choose, Tab completes, Enter completes or sends.
        const suggestions = this.composerSuggestions();
        if (suggestions.length) {
            if (k.code === 'ArrowUp' || k.code === 'ArrowDown') {
                this.slashPick = (this.slashPick + (k.code === 'ArrowDown' ? 1 : -1) + suggestions.length) % suggestions.length;
                return true;
            }
            if (k.code === 'Escape') {
                this.slashDismissedAt = this.composer.text;
                this.slashPick = 0;
                return true;
            }
            const picked = suggestions[Math.min(this.slashPick, suggestions.length - 1)];
            const typed = this.composer.text.trim().toLowerCase();
            if (k.code === 'Tab') return this.applySuggestion(picked, false);
            if ((k.code === 'Enter' || k.code === 'NumpadEnter') && !k.shift) {
                if (picked.kind === 'command') {
                    const exactCmd = suggestions.some(s => s.kind === 'command' && `/${s.command.name}` === typed);
                    if (!exactCmd && typed.length > 1) {
                        this.composer.text = `/${picked.command.name}${picked.command.args ? ' ' : ''}`;
                        this.slashPick = 0;
                        if (picked.command.args) return true;
                    }
                } else {
                    // Mid-sentence or partial `/emo`: complete the tag and keep typing; exact bare `/angry` at start sends.
                    const trigger = activeSlashAtCaret(this.composer.text, this.composerCaret());
                    const exactBare = trigger && trigger.atLineStart && trigger.end === this.composer.text.trim().length && !!resolveExpression(trigger.prefix);
                    if (!exactBare) return this.applySuggestion(picked, true);
                }
            }
        } else this.slashPick = 0;
        if (k.code === 'Escape') {
            this.setChat(false);
            return true;
        }
        const enter = k.code === 'Enter' || k.code === 'NumpadEnter';
        if (enter && k.shift && this.chat) {
            this.composer.insertNewline();
            return true;
        }
        if (enter && !k.shift) {
            if (this.chat) this.submitPost();
            else this.setChat(true);
            return true;
        }
        return false;
    }

    sendMove() {
        const held = (code: string) => (this.heldKeys.has(code) ? 1 : 0);
        const x = held('KeyD') - held('KeyA'), y = held('KeyS') - held('KeyW');
        const travel = obj(this.snapshot, 'travel');
        // Reading, writing and focus changes release WASD, but do not reset an explicit overland route.
        if (x === 0 && y === 0 && (bool(travel, 'active') || bool(travel, 'paused'))) return;
        const walking = !this.chat && (x !== 0 || y !== 0);
        if (walking && !this.walking && this.selfPose) {
            this.inputSentAt = performance.now();
            this.inputFrom = this.selfPose;
        }
        this.walking = walking;
        if (!this.chat && (x !== 0 || y !== 0)) {
            this.movementPending = true;
            this.facingPreview = false;
            this.mapPan = [0, 0];                // Looking around ends when the wolf moves: the map follows it again.
        }
        this.send({type: 'move', x: this.chat ? 0 : x, y: this.chat ? 0 : y, seq: ++this.inputSeq});
        this.lastMove = this.clock;
    }

    displayPace(): number {
        if (this.requestedPace >= 0 && this.clock - this.lastPaceRequest <= 1.5) return this.requestedPace;
        return Math.trunc(boundedNum(obj(this.snapshot, 'self'), 'pace', 0, 10));
    }

    requestPace(pace: number) {
        if (this.chat || this.modal || !this.navigationFocus || !obj(this.snapshot, 'self')) return;
        pace = clamp(pace, 0, 10);
        if (pace === this.displayPace()) return;
        // Rapid wheel and key repeats count from the latest request, not a lagging snapshot.
        this.requestedPace = pace;
        this.lastPaceRequest = this.clock;
        this.send({type: 'pace', pace});
    }

    canTravelTo(id: string): boolean {
        if (!id || id === this.cellId) return false;
        return objects(this.snapshot, 'travelMap').some(c => str(c, 'id') === id && str(c, 'knowledge') === 'visited');
    }

    cancelTravel() {
        const travel = obj(this.snapshot, 'travel');
        if (!bool(travel, 'active') && !bool(travel, 'paused')) return;
        this.send({type: 'cancel_travel'});
    }

    canFaceAt(point: [number, number]): boolean {
        if (this.chat || this.worldMap || this.modal || !this.navigationFocus || this.movementPending || this.heldKeys.size ||
            !contains(this.mapRect, point[0], point[1]) || this.tileSize <= 0) return false;
        const wx = (point[0] - this.mapOrigin[0]) / this.tileSize, wy = (point[1] - this.mapOrigin[1]) / this.tileSize;
        // Anywhere on the ground shown: the cell, and the ground round it past a seam (doc 80: the whole screen).
        const g = this.battle ? {x0: 0, y0: 0, x1: this.cellWidth - 1, y1: this.cellHeight - 1} : this.groundExtent();
        if (wx < g.x0 || wy < g.y0 || wx >= g.x1 + 1 || wy >= g.y1 + 1) return false;
        const self = this.entities.get(this.selfId);
        return !!self && !self.moving && (wx - self.x) ** 2 + (wy - self.y) ** 2 > 0.0001;
    }

    updateFacingPreview(point: [number, number], alt: boolean) {
        this.facingPreview = alt && this.canFaceAt(point);
        if (this.facingPreview) {
            const self = this.entities.get(this.selfId)!;
            this.previewFacing = Math.atan2((point[1] - this.mapOrigin[1]) / this.tileSize - self.y,
                (point[0] - this.mapOrigin[0]) / this.tileSize - self.x);
        }
    }

    /**
     * Alt+click: the wolf turns to face the spot, anywhere in the world, without moving (the user, 2026-11-20). Walked
     * by the page, the wolf turns at once and the page's next pose tells the server (World::placeByClient takes its
     * facing: sight and sneaking go by it, docs 40 and 80); walked by the server, the server turns it (World::face).
     */
    sendFacing(point: [number, number]) {
        const x = (point[0] - this.mapOrigin[0]) / this.tileSize, y = (point[1] - this.mapOrigin[1]) / this.tileSize;
        this.contextTarget = '';
        const pose = this.freePose, view = this.entities.get(this.selfId);
        if (this.freeWalking() && pose && view) {
            pose.facing = Math.atan2(y - pose.y, x - pose.x);
            view.facing = pose.facing;
            this.poseUnsent = true;
            return;
        }
        this.send({type: 'face', x, y});
    }

    /** Fixed world-tile centre of the World Map (only changes when the player pans, zooms, or fits the map). */
    worldMapCentre(): [number, number] {
        if (!this.worldAnchor) this.worldAnchor = wolfInWorld(this);
        return [this.worldAnchor[0] + this.worldPan[0], this.worldAnchor[1] + this.worldPan[1]];
    }

    /** A point on the World Map (screen pixels) in world tiles, as drawCountry last drew it. */
    worldPointAt(point: [number, number]): [number, number] {
        const m = this.mapRect, k = this.worldScaleShown || 1, [cx, cy] = this.worldMapCentre();
        return [cx + (point[0] - (m.left + m.right) / 2) / k,
            cy + (point[1] - (m.top + m.bottom) / 2) / k];
    }

    /**
     * A spot clicked on the minimap or the World Map, in world tiles (the user, 2026-11-20): the wolf travels there,
     * across as many cells as it takes, by the roads where they go (World::travelToPoint). The keys, a click on the
     * ground, Esc or STOP end it; the server says plainly when a spot can't be reached.
     */
    travelToSpot(x: number, y: number) {
        if (this.modal || this.battle || this.sceneLocked || !this.selfId || !Number.isFinite(x) || !Number.isFinite(y)) return;
        if (this.chat) this.setChat(false);
        this.heldKeys.clear();
        this.facingPreview = false;
        this.contextTarget = '';
        this.send({type: 'travel_to', x: Math.round(x * 10) / 10, y: Math.round(y * 10) / 10});
        if (this.worldMap && obj(obj(this.snapshot, 'self'), 'tutorial')) {
            this.send({type: 'ui_event', event: 'world_map_healer_clicked', modal: 'world_map'});
        }
        this.showToast('Finding a way there, by the roads where they go…');
    }

    // ------------------------------------------------------------------ Input

    /** A key pressed on the map; true when the game took it (the page then keeps it from the browser). */
    keyDown(k: KeyInput): boolean {
        const code = k.code;
        if (this.sceneLocked && MovementKeys.includes(code) && !this.chat) return true;
        if (code === 'Escape' && this.aiming) {
            this.aiming = '';
            this.giftShape = [];
            this.giftFoe = '';
            return true;
        }
        if ((code === 'Enter' || code === 'NumpadEnter') && this.aimedGift()?.target === 'shape' && this.giftShape.length) {
            this.castShape();
            return true;
        }
        if (!this.modal && !this.chat && !this.devConsole && !this.battle && this.cutsceneKeys?.(code)) return true;
        if (this.dialogue && !this.modal && !this.chat && !this.contextTarget && !this.devConsole && this.dialogueKeyDown(code)) return true;
        if (code === 'Escape') {
            this.facingPreview = false;
            if (this.devConsole) {
                this.toggleDevConsole(false);
                return true;
            }
            if (this.modal) {
                this.modal = '';
                return true;
            }
            if (this.contextTarget) {
                if (wheelInGroup(this)) this.contextCategory = '';      // Back to the kinds first.
                else this.contextTarget = '';
                return true;
            }
            if (this.poiInspect) {
                this.poiInspect = null;
                return true;
            }
            if (this.chat) this.setChat(false);
            else if (this.talkTargets.length) this.talkTargets = [];      // Esc on the map lets go of whom you speak to.
            else this.cancelTravel();
            return true;
        }
        if (code === 'Backquote' && this.hasConsole() && !this.chat) {
            this.toggleDevConsole();                                         // The Dev Console (a Dungeon Master's).
            return true;
        }
        if (this.modal) {
            // Let Enter/Space/Tab operate focused controls inside open modals instead of opening chat!
            if (code === 'Enter' || code === 'NumpadEnter' || code === 'Space' || code === 'Tab') return false;
            return true;
        }
        if (code === 'Enter' || code === 'NumpadEnter') {
            this.setChat(true);
            return true;
        }
        if (this.chat) return false;
        if (code === 'PageUp' || code === 'PageDown') {
            this.requestPace(this.displayPace() + (code === 'PageUp' ? 1 : -1));
            return true;
        }
        if (code === 'AltLeft' || code === 'AltRight') {
            this.updateFacingPreview(this.hover, true);
            return true;
        }
        if (this.contextTarget) {
            const choice = /^(?:Digit|Numpad)([1-9])$/.exec(code);
            const entry = choice ? wheelEntries(this)[+choice[1] - 1] : undefined;
            if (entry?.kind === 'group') {
                this.activate({rect: rect(0, 0, 0, 0), action: 'wheel_group', target: entry.id});
                return true;
            }
            if (entry) {
                const picked = entry.id;
                if (this.contextTarget === GroundTarget) {
                    this.contextTarget = '';
                    runCommand(this, picked);
                    return true;
                }
                // As a click on it does (a challenge's terms, vouching, trading, giving...).
                this.activate({rect: rect(0, 0, 0, 0), action: 'context', target: picked});
                return true;
            }
        }
        // Number keys 1–9 pick active tutorial reply choices when no radial menu, modal, dialogue, or combat is open.
        if (!this.battle && !this.dialogue && !this.contextTarget) {
            const tutChoices = arr(obj(obj(this.snapshot, 'self'), 'tutorial'), 'choices')
                .filter((x): x is string => typeof x === 'string' && x.length > 0);
            if (tutChoices.length > 0) {
                const pick = /^(?:Digit|Numpad)([1-9])$/.exec(code);
                const idx = pick ? +pick[1] - 1 : -1;
                if (idx >= 0 && idx < tutChoices.length) {
                    this.send({type: 'tutorial_reply', index: idx});
                    return true;
                }
            }
        }
        // The fight screen's keys (doc 37): 1–8 its actions, Space to end the turn (ui/hud/combat.ts).
        if (this.battle && this.fightKeys?.(code)) return true;
        if (this.battle && (code === 'KeyQ' || code === 'KeyE')) {
            this.turnInFight(code === 'KeyQ' ? -1 : 1);                   // Q / E turn, on one's own turn.
            return true;
        }
        if (code === 'KeyE') {
            this.targetNearest();
            return true;
        }
        if (this.battle && MovementKeys.includes(code)) {
            // No walking in a fight: moving is by clicking a lit tile, on one's turn.
            if (this.clock - this.lastWalkHint > 4) {
                this.lastWalkHint = this.clock;
                this.showToast('In a fight, click a lit tile to move (on your turn). Use the arrows around your wolf to face.');
            }
            return true;
        }
        if (MovementKeys.includes(code)) {
            this.hoverHidden = true;
            this.heldKeys.add(code);
            this.pendingTrade = null;                // (Walking off: no window on arrival.)
            this.pendingDialogue = null;
            this.sendMove();
            return true;
        }
        if (code === 'KeyM') {
            this.facingPreview = false;
            this.worldMap = !this.worldMap;
            this.contextTarget = '';
            return true;
        }
        if (code === 'KeyI' || code === 'KeyC') {
            const page = code === 'KeyI' ? 'inventory' : 'character';
            this.facingPreview = false;
            this.modal = this.modal === page ? '' : page;
            return true;
        }
        if (code === 'KeyL' && !this.battle) {
            this.toggleListening();
            return true;
        }
        if (code === 'KeyN' && !this.battle) {
            this.toggleScenting();
            return true;
        }
        if (code === 'KeyX' && !this.battle) {
            const p = str(obj(this.snapshot, 'self'), 'posture', 'standing');
            this.sendAction(p === 'crouching' ? 'stand' : 'crouch');
            return true;
        }
        if (code === 'KeyT' && !this.dialogue && !this.battle) {
            this.talkToNearby();
            return true;
        }
        if (code === 'Equal' || code === 'NumpadAdd' || code === 'Minus' || code === 'NumpadSubtract') {
            this.activate({rect: rect(0, 0, 0, 0), action: 'zoom', target: code === 'Equal' || code === 'NumpadAdd' ? 'in' : 'out'});
            return true;
        }
        return false;
    }

    keyUp(k: KeyInput): boolean {
        if (k.code === 'AltLeft' || k.code === 'AltRight') {
            this.facingPreview = false;
            return true;             // Also keeps a browser from opening its menu bar.
        }
        if (this.heldKeys.delete(k.code)) {
            this.sendMove();
            return true;
        }
        return false;
    }

    receiveArtwork(e: Json) {
        const type = str(e, 'type');
        if (type === 'artworkError') this.showToast(str(e, 'text'));
        else if (type === 'artworkUploaded') this.showToast(str(e, 'text'));
        else if (type === 'artworkReported') this.showToast('Reported. A Dungeon Master will look at it again.');
    }

    reportPortrait(id: string) {
        if (id) this.send({type: 'artwork_report', id, reason: 'reported from a closer look'});
    }

    /** A row of the In Sight list clicked: their wheel (Talk on a resident's opens the dialogue window: residents are
     *  never spoken to in open chat, doc 84 §13.2, Phase 12). */
    sightClicked(id: string, page: [number, number]) {
        this.openContextAt(id, page);
    }

    /** T: the window with the resident who last glanced over (a talk hint), else the one resident within reach. */
    talkToNearby() {
        const hinted = this.talkHint && this.talkHint.until > this.clock ? this.entities.get(this.talkHint.npc) : undefined;
        const me = this.entities.get(this.selfId);
        const near = me ? [...this.entities.values()].filter(e => e.kind === 'npc' && !e.self && !e.beyond && e.actions.includes('talk') &&
            Math.hypot(e.x - me.x, e.y - me.y) <= 6).sort((a, b) => Math.hypot(a.x - me.x, a.y - me.y) - Math.hypot(b.x - me.x, b.y - me.y)) : [];
        const target = hinted && !hinted.beyond ? hinted : near[0];
        if (!target) {
            this.showToast('No one close enough to talk to.');
            return;
        }
        this.talkHint = null;
        if (this.dialogueServer()) this.openDialogue(target.id, 'talk');
        else this.sendAction('talk', target.id);
    }

    toggleTarget(id: string) {
        if (this.talkTargets.includes(id)) this.talkTargets = this.talkTargets.filter(t => t !== id);
        else this.addTarget(id);
    }

    addTarget(id: string) {
        const e = this.entities.get(id);
        // (Players only: a resident is talked with in the window, never as a target of open chat. Doc 84 §13.2.)
        if (!e || e.self || e.kind === 'npc' || this.talkTargets.includes(id)) return;
        if (this.talkTargets.length >= MaxTargets) {
            this.showToast(`You can speak to ${MaxTargets} at once. Let one go first.`);
            return;
        }
        this.talkTargets = [...this.talkTargets, id];
    }

    /** Who will hear the next words as meant for them, for the hint above the composer. */
    speakingTo(): {targets: EntityView[]; nearby: EntityView | null} {
        // (No resident is ever "nearby" to be spoken to: residents don't answer open chat, doc 84 §13.2, Phase 12.)
        const targets = this.talkTargets.map(id => this.entities.get(id)).filter((e): e is EntityView => !!e && e.kind !== 'npc');
        return {targets, nearby: null};
    }

    /** The ground's wheel: what one can do here, on no one (commands.ts). */
    openGroundWheel() {
        this.contextTarget = GroundTarget;
        this.contextCategory = '';
        this.contextName = 'Here';
        this.contextKind = 'ground';
        this.contextActions = wheelCommands(this).map(c => c.name);
    }

    /** A wolf's menu, opened from a panel (the In Sight list) at a point on the page. */
    openContextAt(id: string, page: [number, number]) {
        const e = this.entities.get(id);
        if (!e || e.self) return;
        this.contextTarget = id;
        this.contextCategory = '';
        this.contextName = e.name;
        this.contextKind = e.kind;
        this.contextActions = e.actions;
        this.contextPage = page;
    }

    /**
     * Attacking a resident is a crime that brings the watch: the first choice of Attack says so and keeps the menu
     * open; choosing it again goes for them. (Bandits and other foes are fought without asking.)
     */
    private askFirst(action: string): boolean {
        const key = `${action}|${this.contextTarget}`;
        const e = this.entities.get(this.contextTarget);
        if (action !== 'attack' || !e || e.kind !== 'npc' || e.hostile || this.armed === key) {
            this.armed = '';
            return false;
        }
        this.armed = key;
        this.showToast('Attacking a resident is a crime: whoever sees it tells the watch, and a guard on duty nearby joins in. Choose Attack again to go for them.');
        return true;
    }

    /** E: the nearest wolf, door or thing, as if clicked. */
    private targetNearest() {
        let sx = 0, sy = 0;
        for (const v of this.entities.values()) if (v.self) [sx, sy] = [v.x, v.y];
        let best = 1e9, target = '', tx = 0, ty = 0;
        for (const [id, v] of this.entities)
            if (!v.self) {
                const d = Math.hypot(v.x - sx, v.y - sy);
                if (d < best) [best, target, tx, ty] = [d, id, v.x, v.y];
            }
        for (const door of objects(this.snapshot, 'doors')) {
            const dx = num(door, 'x'), dy = num(door, 'y');
            const d = Math.hypot(dx - sx, dy - sy);
            if (d < best) [best, target, tx, ty] = [d, str(door, 'id'), dx, dy];
        }
        if (!target) return;
        const px = this.mapOrigin[0] + tx * this.tileSize, py = this.mapOrigin[1] + ty * this.tileSize;
        this.activate({rect: rect(px - 14, py - 14, px + 14, py + 14), action: 'target', target});
    }

    focusGained() {
        this.navigationFocus = true;
        this.facingPreview = false;
    }

    /** The page lost focus (another window, another tab, the composer): nothing stays held. */
    focusLost() {
        this.heldKeys.clear();
        this.navigationFocus = false;
        this.facingPreview = false;
        this.sendMove();
    }

    /** The realm's map, once in the world: asked for again while the server is still making it, a few times at most. */
    private askForRealm() {
        if (this.realm || !this.selfId || !this.snapshot || this.realmAsks >= 8 || this.clock - this.realmAsked < 6) return;
        this.realmAsked = this.clock;
        ++this.realmAsks;
        this.send({type: 'realmMap'});
    }

    /** The World Map zoomed by `factor` about a point on the map (the pointer, or its middle). */
    zoomWorld(factor: number, about?: [number, number]) {
        const scale = this.worldScale > 0 ? this.worldScale : this.worldFit;
        const next = clamp(scale * factor, WorldScaleMin, WorldScaleMax);
        const m = this.mapRect;
        const cx = (m.left + m.right) / 2, cy = (m.top + m.bottom) / 2;
        const [px, py] = about ?? [cx, cy];
        // The world point under the pointer stays under it.
        this.worldPan = [clamp(this.worldPan[0] + (px - cx) / scale - (px - cx) / next, -9000, 9000),
            clamp(this.worldPan[1] + (py - cy) / scale - (py - cy) / next, -9000, 9000)];
        this.worldScale = next;
    }

    mouseMove(point: [number, number], alt: boolean) {
        this.hover = point;
        this.hoverHidden = false;
        if (this.worldDrag) {
            const k = this.worldScaleShown || 1, d = this.worldDrag;
            d.moved = Math.max(d.moved, Math.hypot(point[0] - d.from[0], point[1] - d.from[1]));
            this.worldPan = [clamp(d.pan[0] - (point[0] - d.from[0]) / k, -9000, 9000), clamp(d.pan[1] - (point[1] - d.from[1]) / k, -9000, 9000)];
        }
        this.updateFacingPreview(point, alt);
        if (this.faceDrag) {
            const c = this.ownTokenCentre();
            this.faceDragDir = c && Math.hypot(point[0] - c[0], point[1] - c[1]) > this.tileSize * 0.55
                ? octant(point[0] - c[0], point[1] - c[1]) : -1;
        }
    }

    /** One's own wolf on the screen, in a fight, on one's own turn (for turning it by dragging). */
    private ownTokenCentre(): [number, number] | null {
        const b = this.battle, me = b?.fighters.find(f => f.id === this.selfId);
        if (!b || !me || !(myTurn(b, this.selfId) || b.placing) || me.status !== 'fighting' || this.aiming) return null;
        return [this.mapOrigin[0] + (me.x + 0.5) * this.tileSize, this.mapOrigin[1] + (me.y + 0.5) * this.tileSize];
    }

    /** The button let go: a drag from one's wolf turns it that way; a plain click on its tile is a click as ever. */
    mouseUp() {
        // A press on the World Map let go where it was pressed (not a drag to pan): travel there.
        const drag = this.worldDrag;
        this.worldDrag = null;
        if (drag && drag.moved < 5 && this.worldMap && !this.travelAtlas) {
            const [x, y] = this.worldPointAt(drag.from);
            this.travelToSpot(x, y);
        }
        const start = this.faceDrag;
        if (!start) return;
        const dir = this.faceDragDir;
        this.faceDrag = null;
        this.faceDragDir = -1;
        if (dir >= 0) {
            this.sendBattle('face', {dir});
            return;
        }
        for (let i = this.hits.length - 1; i >= 0; --i)
            if (contains(this.hits[i].rect, start[0], start[1])) {
                this.activate(this.hits[i]);
                return;
            }
    }

    mouseLeave() {
        this.facingPreview = false;
        this.hover = [-1000, -1000];
    }

    /** The wheel: positive is up (away from the player). True when the game took it. */
    wheel(point: [number, number], delta: number, shift: boolean, ctrl: boolean): boolean {
        this.facingPreview = false;
        if (this.modal) return false;
        // In a fight the wheel sets pace even while writing: it is how far the next move goes (doc 33).
        if (contains(this.mapRect, point[0], point[1]) && !this.worldMap && (!this.chat || this.battle)) {
            if (ctrl) this.mapPan[0] = clamp(this.mapPan[0] + delta * 60, -1000, 1000);
            else if (shift) this.mapPan[1] = clamp(this.mapPan[1] + delta * 60, -1000, 1000);
            else if (delta) this.requestPace(this.displayPace() + (delta > 0 ? 1 : -1));
            return true;
        }
        if (contains(this.mapRect, point[0], point[1]) && this.worldMap && !this.travelAtlas && !this.chat) {
            // The wheel zooms about the pointer (the user, 2026-11-14: "The map of the world should be zoom-able");
            // Shift or Ctrl with it pans, as before; dragging pans too (mouseDown).
            const step = 200 / (this.worldScaleShown || 1);
            if (ctrl) this.worldPan[0] = clamp(this.worldPan[0] + delta * step, -9000, 9000);
            else if (shift) this.worldPan[1] = clamp(this.worldPan[1] + delta * step, -9000, 9000);
            else if (delta) this.zoomWorld(Math.pow(1.25, delta), point);
            return true;
        }
        if (contains(this.mapRect, point[0], point[1]) && this.worldMap && this.travelAtlas && !this.chat) {
            this.travelPage = clamp(this.travelPage + (delta > 0 ? -1 : 1), 0, this.lastTravelPage());
            return true;
        }
        return false;
    }

    lastTravelPage(): number {
        return Math.max(0, Math.floor((Math.min(256, arr(this.snapshot, 'travelMap').length) - 1) / 8));
    }

    /** A click. Returns where keyboard focus should go: the composer or the map. */
    mouseDown(point: [number, number], left: boolean, alt: boolean, ctrl: boolean): 'composer' | 'map' {
        // Brief click-through guard right after combat ends so a click on a foe's final blow never walks you away!
        if (left && !this.battle && !this.worldMap && !this.modal && this.clock - this.fightEndedAt < 0.55) {
            return 'map';
        }
        // Modifier clicks own map input, entities and doors included. An unavailable facing action must never fall
        // through into pathing, inspection or an action menu.
        // In a fight, pressing on one's own wolf on one's turn begins a drag to turn it (let go: mouseUp).
        const own = left && !alt && !ctrl ? this.ownTokenCentre() : null;
        if (own && Math.hypot(point[0] - own[0], point[1] - own[1]) <= this.tileSize * 0.5) {
            this.faceDrag = point;
            this.faceDragDir = -1;
            return 'map';
        }
        if ((alt || ctrl) && this.battle && contains(this.mapRect, point[0], point[1])) {
            // In a fight, Alt/Ctrl+click turns to face that tile (free, on one's turn).
            this.arenaFace(Math.floor((point[0] - this.mapOrigin[0]) / this.tileSize), Math.floor((point[1] - this.mapOrigin[1]) / this.tileSize));
            return 'map';
        }
        if ((alt || ctrl) && contains(this.mapRect, point[0], point[1])) {
            if (left && this.canFaceAt(point)) {
                this.sendFacing(point);
                this.updateFacingPreview(point, alt);
            } else this.facingPreview = false;
            return 'map';
        }
        if (!left && !this.battle && !this.worldMap && !this.modal && contains(this.mapRect, point[0], point[1])) {
            // A right-click (the user's notes, 2026-11-14): a wolf's or a door's wheel of actions, else the ground's.
            this.facingPreview = false;
            if (this.chat) this.setChat(false);
            const hit = [...this.hits].reverse().find(h => h.action === 'target' && contains(h.rect, point[0], point[1]));
            if (hit) this.activate(hit);
            else this.openGroundWheel();
            if (this.contextTarget) {
                this.contextPage = null;
                this.contextPoint = point;
            }
            return 'map';
        }
        for (let i = this.hits.length - 1; i >= 0; --i)
            if (contains(this.hits[i].rect, point[0], point[1])) {
                // A left click on a door walks into it, as the keys do (the user, 2026-11-14: "I can't click into a
                // doorway"); its menu is a right click away.
                if (left && this.hits[i].action === 'target' && this.walkIntoDoor(this.hits[i].target)) return 'map';
                this.activate(this.hits[i]);
                return this.chat && !this.modal ? 'composer' : 'map';
            }
        if (this.modal) return 'map';
        if (left && this.worldMap && !this.travelAtlas && contains(this.mapRect, point[0], point[1])) {
            this.worldDrag = {from: point, pan: [this.worldPan[0], this.worldPan[1]], moved: 0};
            this.contextTarget = '';
            return 'map';
        }
        if (!this.worldMap && contains(this.mapRect, point[0], point[1])) {
            this.facingPreview = false;
            this.contextTarget = '';
            if (this.chat) this.setChat(false);
            const wx = (point[0] - this.mapOrigin[0]) / this.tileSize, wy = (point[1] - this.mapOrigin[1]) / this.tileSize;
            // Past the edge, on the ground round the cell (doc 70): the server heads for the seam there.
            const extent = this.battle ? {x0: 0, y0: 0, x1: this.cellWidth - 1, y1: this.cellHeight - 1} : this.groundExtent();
            // Past what is known round the cell (zoomed out, the screen runs on beyond the band): said, not ignored.
            const beyond = wx < extent.x0 || wy < extent.y0 || wx >= extent.x1 + 1 || wy >= extent.y1 + 1;
            if (beyond && (this.battle || this.fringe <= 0)) return 'map';
            if (beyond || (!this.battle && !this.inCell(Math.floor(wx), Math.floor(wy)) && this.glyphAt(Math.floor(wx), Math.floor(wy)) === ' ')) {
                // (Where the wolf has never seen, there is nothing to pick a way over: the server is not asked.)
                this.showToast(beyond ? 'That ground is too far past the edge to pick a way to. Walk nearer first.'
                    : 'You haven\'t seen that ground yet, so there is no way to pick to it. Walk nearer the edge first.');
                return 'map';
            }
            if (this.battle) {
                this.arenaClick(Math.floor(wx), Math.floor(wy));
                return 'map';
            }
            this.movementPending = true;
            this.pendingTrade = null;
            this.pendingContainer = null;
            this.pendingPoi = null;
            this.send({type: 'path', x: wx, y: wy});
            return 'map';
        }
        this.contextTarget = '';
        return 'map';
    }

    /** Walks into a door the snapshot shows, by its id: to it and through it (the server opens a closed one the wolf
     *  may open, as walking into it does). False if it is no door, or not now (a fight, the World Map). */
    walkIntoDoor(id: string): boolean {
        if (this.battle || this.worldMap) return false;
        const door = objects(this.snapshot, 'doors').find(d => str(d, 'id') === id);
        if (!door) return false;
        this.facingPreview = false;
        this.contextTarget = '';
        if (this.chat) this.setChat(false);
        this.movementPending = true;
        this.send({type: 'path', x: num(door, 'x'), y: num(door, 'y')});
        return true;
    }

    activate(h: Hit) {
        this.facingPreview = false;
        const a = h.action;
        if (a === 'hunt' || a === 'forage' || a === 'leaveHunt') this.send({type: a});   // Out in the wild (doc 41).
        if (a === 'container') {
            const ct = objects(this.snapshot, 'containers').find(c => str(c, 'id') === h.target);
            if (!ct) return;
            const me = this.entities.get(this.selfId);
            const cx = num(ct, 'x'), cy = num(ct, 'y');
            if (this.chat) this.setChat(false);
            this.contextTarget = '';
            if (me && Math.hypot(me.x - cx, me.y - cy) <= 2.65) {
                this.pendingContainer = null;
                this.openContainerId = h.target;
                this.modal = 'container';
            } else {
                this.pendingContainer = {id: h.target, x: cx, y: cy, until: this.clock + 15};
                this.send({type: 'path', x: cx, y: cy});
            }
            return;
        }
        if (a === 'post') this.send({type: 'post'});   // A training ground's practice post (doc 53).
        if (a === 'groomSelf') this.send({type: 'groom', target: 'self'});   // Grooming oneself (doc 55, 7).
        if (a === 'board') this.send({type: 'board', verb: 'read'});   // The notice board (doc 54).
        if (a === 'perform') {
            // Performing (doc 54): an instrument carried if any, else a song; again to stop.
            const self = obj(this.snapshot, 'self');
            const instrument = ['hurdy_gurdy', 'paw_drum', 'handbell', 'mouth_pipe'].find(i => this.inventoryQuantity(i) > 0);
            this.send(str(self, 'performing') ? {type: 'perform', verb: 'stop'} : {type: 'perform', verb: 'start', kind: instrument ?? 'sing'});
        }
        else if (a === 'leave_character') this.modal = 'leave_character';
        else if (a === 'leave_confirm') this.leaveCharacter();
        else if (a === 'leave_cancel') this.modal = 'character';
        else if (a === 'local') {
            this.worldMap = false;
            this.contextTarget = '';
        } else if (a === 'world') {
            this.worldMap = true;
            this.contextTarget = '';
        } else if (a === 'track') {
            this.tracking = !this.tracking;
            if (this.tracking) {
                this.worldMap = false;
                this.sendAction('smell');
            }
            this.contextTarget = '';
        } else if (a === 'world_zoom') {
            if (h.target === 'fit') {
                this.worldScale = 0;
                this.worldPan = [0, 0];
            } else this.zoomWorld(h.target === 'in' ? 1.6 : 1 / 1.6);
        } else if (a === 'nearby' || a === 'atlas') {
            this.worldMap = true;
            this.travelAtlas = a === 'atlas';
            this.contextTarget = '';
        } else if (a === 'pace') {
            if (/^\d+$/.test(h.target)) this.requestPace(+h.target);
        } else if (a === 'travel_page') {
            this.travelPage = clamp(this.travelPage + clamp(Math.trunc(+h.target || 0), -1, 1), 0, this.lastTravelPage());
        } else if (a === 'travel') {
            if (this.chat || this.modal || !this.worldMap || !this.travelAtlas || !this.canTravelTo(h.target)) return;
            this.heldKeys.clear();
            this.send({type: 'travel', target: h.target});
            this.showToast('Finding a route through places you have visited…');
        } else if (a === 'cancel_travel') {
            if (!this.chat && !this.modal) this.cancelTravel();
        } else if (a === 'ic' || a === 'ooc' || ((a === 'party' || a === 'partyooc') && inParty(this.party)) ||
            ((a === 'chapter' || a === 'chapterooc') && this.inChapter()) || a === 'private' ||
            (a.startsWith('circle:') && this.circles.some(c => `circle:${str(c, 'id')}` === a))) {
            this.setTyping(false);
            this.channel = a;
            this.transcriptScroll = 0;
            if (a === 'private') this.unreadPrivate = 0;
            if (a.startsWith('circle:')) {
                this.unreadCircles[a.slice('circle:'.length)] = 0;
                this.modal = '';
            }
        } else if (a === 'private_to') {
            this.privateTo = h.target;
        } else if (a === 'name_add' || a === 'name_retire') {
            // Aliases (doc 32): names this wolf also goes by.
            const name = h.target.trim();
            if (name) this.send({type: 'names', verb: a === 'name_add' ? 'add' : 'retire', name});
        } else if (a === 'party_verb') {
            // The party's commands (doc 32): "accept", "decline", "leave", "disband", "stayout", "autojoin:on|off",
            // "remove:<id>", "lead:<id>".
            const [verb, rest] = h.target.split(':', 2);
            if (verb === 'autojoin') this.send({type: 'party', verb, on: rest !== 'off'});
            else if (verb === 'goal') this.send({type: 'party', verb, goal: h.target.slice('goal:'.length).trim()});
            else if (['accept', 'decline', 'leave', 'disband', 'stayout', 'remove', 'lead'].includes(verb))
                this.send({type: 'party', verb, ...(rest ? {target: rest} : {})});
        } else if (a === 'character' || a === 'inventory' || a === 'settings' || a === 'chapter_window' || a === 'status' || a === 'profile' || a === 'people' || a === 'storyteller' ||
            ((a === 'their_equipment' || a === 'back_to_inspect') && this.inspectedCharacter)) {
            if (this.chat) this.setChat(false);
            this.heldKeys.clear();
            this.sendMove();
            this.modal = a === 'back_to_inspect' ? 'inspect' : a;
            this.contextTarget = '';
        } else if (a === 'close') this.modal = '';
        else if (a === 'dev_console') this.toggleDevConsole();
        else if (a === 'volume') this.volume = this.volume === 'speak' ? 'whisper' : this.volume === 'whisper' ? 'yell' : 'speak';
        else if (a === 'send') {
            if (this.chat) this.submitPost();
            else this.setChat(true);
        } else if (a === 'recover') {
            const draft = this.composer.text;
            this.composer.text = draft + (draft ? '\n\n' : '') + this.failedDraft;
            this.failedDraft = '';
            this.setChat(true);
        } else if (a === 'speed') this.revealSpeed = this.revealSpeed === 64 ? 120 : this.revealSpeed === 120 ? 0 : 64;
        else if (a === 'motion') this.reducedMotion = !this.reducedMotion;
        else if (a === 'projection') this.flatWorld = !this.flatWorld;
        else if (a === 'glyphs') this.plainGlyphs = !this.plainGlyphs;
        else if (a === 'tooltips') this.hoverTooltips = !this.hoverTooltips;
        else if (a === 'howl') this.send({type: 'howl'});
        else if (a === 'howl_marks') {
            this.howlMarks = !this.howlMarks;
            try {
                localStorage.setItem('ratw.map.howls', this.howlMarks ? '1' : '0');
            } catch { /* No storage here: for this visit only. */ }
        }
        else if (a === 'my_scene' || a === 'map_scenes') {
            if (a === 'my_scene') this.mySceneOnly = !this.mySceneOnly;
            else this.mapScenes = !this.mapScenes;
            try {
                localStorage.setItem(a === 'my_scene' ? 'ratw.feed.myScene' : 'ratw.map.scenes', (a === 'my_scene' ? this.mySceneOnly : this.mapScenes) ? '1' : '0');
            } catch { /* No storage here: for this visit only. */ }
        }
        else if (a === 'nopvp') this.send({type: 'noPvp', on: !bool(obj(this.snapshot, 'self'), 'noPvp')});   // (Kept with the character: doc 40.)
        else if (a === 'huntpartners' || a === 'workpartners')         // (Doc 53: kept with the character; on by default.)
            this.send({type: 'partners', kind: a === 'huntpartners' ? 'hunt' : 'work', on: bool(obj(this.snapshot, 'self'), a === 'huntpartners' ? 'noHuntPartners' : 'noWorkPartners')});
        else if (a === 'fighttips') {
            this.fightTips = !this.fightTips;
            try {
                localStorage.setItem('ratw.fightTips', this.fightTips ? '1' : '0');
                if (this.fightTips) localStorage.removeItem(`ratw.tipsSeen.${this.selfId}`);     // On again: shown again.
            } catch { /* No storage here: for this visit only. */ }
            this.seenTips = [];
        }
        else if (a === 'sound') {
            const steps = [0, 0.3, 0.6, 1];
            this.soundVolume = steps[(steps.findIndex(v => Math.abs(v - this.soundVolume) < 0.05) + 1) % steps.length];
            try {
                localStorage.setItem('ratw.sound', String(this.soundVolume));
            } catch { /* No storage here: for this visit only. */ }
            if (this.soundVolume > 0) this.onCue?.('turn');            // A sample at the new level.
        }
        else if (a === 'music') {
            this.onToggleMusic?.();
        }
        else if (a === 'perf') {
            this.perfOverlay = !this.perfOverlay;
            try {
                localStorage.setItem('ratw.perfOverlay', this.perfOverlay ? '1' : '');
            } catch { /* No storage here: for this visit only. */ }
        }
        else if (a === 'split') {
            const presets = StoryWidths, at = presets.indexOf(this.storyWidth);
            this.storyWidth = presets[(at + 1) % presets.length];
            this.mapPan = [0, 0];
            this.contextTarget = '';
        } else if (a === 'color') {
            this.selectedColor = Math.trunc(+h.target || 0);
            this.send({type: 'color', index: this.selectedColor});
        } else if (a === 'trade_open') this.openTrade(h.target);
        else if (a === 'trade_buy' || a === 'trade_sell') {
            const buy = a === 'trade_buy';
            if (this.modal !== 'trade' || !this.canTradeItem(h.target, buy)) {
                this.showToast('That offer is no longer available. Check the current stock and purses.');
                return;
            }
            this.send({type: 'trade', target: str(obj(this.snapshot, 'merchant'), 'id'), item: h.target, quantity: this.tradeCount(h.target, buy), buy});
        } else if (a === 'eat' || a === 'gather') {
            if ((a === 'eat' && this.inventoryQuantity('meal') <= 0) || (a === 'gather' && !this.canGather())) {
                this.showToast(a === 'eat' ? 'You have no prepared meal to eat.' : 'Approach a visible herb patch with bundles remaining.');
                return;
            }
            this.send({type: a});
        } else if (a === 'zoom') {
            this.userZoomed = true;
            this.zoom = clamp(this.zoom + (h.target === 'in' ? 1 : -1), 0, 4);
            this.mapPan = [0, 0];
        } else if (a === 'target') {
            this.contextTarget = h.target;
            this.contextCategory = '';
            this.contextPage = null;
            this.contextPoint = [Math.max(this.mapRect.left, Math.min(this.mapRect.right - 200, h.rect.right + 12)),
                Math.max(this.mapRect.top, Math.min(this.mapRect.bottom - 260, h.rect.top))];
            this.contextName = h.target;
            this.contextActions = ['inspect'];
            this.contextKind = 'object';
            const e = this.entities.get(h.target);
            if (e) {
                this.contextName = e.name;
                this.contextKind = e.kind;
                this.contextActions = e.actions;
            }
            for (const door of objects(this.snapshot, 'doors'))
                if (str(door, 'id') === h.target) {
                    this.contextName = str(door, 'name');
                    this.contextKind = 'door';
                    this.contextActions = arr(door, 'actions').filter((v): v is string => typeof v === 'string');
                    if (!this.contextActions.length) this.contextActions = ['inspect', 'open', 'knock'];
                    break;
                }
            const resource = this.visibleResource();
            if (resource && str(resource, 'id') === h.target) {
                this.contextName = 'Cooking herbs';
                this.contextKind = 'resource';
                this.contextActions = ['gather'];
            }
            const lm = this.landmarks.find(l => l.id === h.target);
            if (lm) {
                this.contextName = lm.name;
                this.contextKind = 'landmark';
                const acts: string[] = [];
                if (lm.hasScent) acts.push('smell_poi');
                acts.push('examine_poi');
                if (lm.hasSearch) acts.push('search_poi');
                if (lm.hasListen) acts.push('listen_poi');
                this.contextActions = acts;
            }
        } else if (a === 'fighter') {
            if (this.aiming) {
                const f = this.battle?.fighters.find(o => o.id === h.target);
                if (f) this.arenaClick(f.x, f.y);
            } else this.fightTarget(h.target);
        } else if (a === 'face') {
            this.sendBattle('face', {dir: Number(h.target)});
        } else if (a === 'ground') {
            this.sendAction('take', h.target);
        } else if (a === 'shop_qty') {
            // The shop window's steppers and boxes: "buy|<item>|<count>".
            const [side, item, count] = h.target.split('|');
            this.setBasket(side === 'buy', item ?? '', Number(count));
        } else if (a === 'shop_confirm') this.confirmBasket();
        else if (a === 'shop_clear') {
            this.shopBasket.clear();
            ++this.shopVersion;
        } else if (a === 'shop_stall') this.openShopWindow(true);
        else if (a === 'wheel_group') {
            // A kind on the wheel's first ring: its actions, or its one action done at once.
            const group = wheelEntries(this).find(e => e.kind === 'group' && e.id === h.target);
            if (!group) return;
            if (group.actions.length === 1) this.activate({rect: h.rect, action: 'context', target: group.actions[0]});
            else this.contextCategory = group.id;
        } else if (a === 'wheel_back') {
            if (wheelInGroup(this)) this.contextCategory = '';
            else this.contextTarget = '';
        } else if (a === 'context') {
            if (this.contextTarget === GroundTarget) {
                this.contextTarget = '';
                runCommand(this, h.target);
                return;
            }
            if (this.askFirst(h.target)) return;
            // A challenge names its terms (doc 37): the menu offers them, the default first.
            if (h.target === 'challenge') {
                this.contextActions = ['challenge:yield', 'challenge:blood', 'challenge:spar', 'challenge:death'];
                this.contextCategory = FlatWheel;
                return;
            }
            // Vouching (doc 52): for which wolf in sight, to this resident.
            if (h.target === 'vouch') {
                this.contextActions = [...this.entities.values()].filter(e => e.kind !== 'npc' && !e.self).slice(0, 8).map(e => `vouch:${e.id}`);
                if (!this.contextActions.length) this.showToast('There is no one here to vouch for.');
                this.contextCategory = FlatWheel;
                return;
            }
            // Lodging (doc 54): ask this resident for its spare bed.
            if (h.target === 'ask to lodge') {
                this.send({type: 'lodge', verb: 'ask', target: this.contextTarget});
                this.contextTarget = '';
                return;
            }
            // Grooming (doc 55, 7): asked of this wolf.
            if (h.target === 'groom') {
                this.send({type: 'groom', target: this.contextTarget});
                this.contextTarget = '';
                return;
            }
            // Giving and lending (doc 55): their sheets, for this wolf.
            if (h.target === 'lend') {
                this.giveTarget = this.contextTarget;
                this.contextTarget = '';
                this.modal = 'lend';
                return;
            }
            if (h.target === 'give') {
                this.giveTarget = this.contextTarget;
                this.contextTarget = '';
                this.modal = 'give';
                return;
            }
            // The Wardens (doc 53, 4): of which Quickened partner whose magic one saw.
            if (h.target === 'tell the wardens' || h.target === 'vouch to the wardens') {
                const verb = h.target.startsWith('tell') ? 'tell' : 'vouch';
                const seen = arr(obj(this.snapshot, 'self'), 'witnessed').filter(isObject).filter(w => verb === 'vouch' || !bool(w, 'told'));
                this.contextActions = seen.map(w => `wardens-${verb}:${str(w, 'id')}`);
                if (!this.contextActions.length) this.showToast(verb === 'tell' ? 'You have told them all you saw.' : 'There is no one to vouch for.');
                this.contextCategory = FlatWheel;
                return;
            }
            if (h.target.startsWith('wardens-')) {
                const [verb, about] = h.target.slice('wardens-'.length).split(':');
                this.send({type: 'wardens', verb, about, at: this.contextTarget});
                this.contextTarget = '';
                return;
            }
            if (h.target.startsWith('vouch:')) {
                this.send({type: 'vouch', resident: this.contextTarget, for: h.target.slice('vouch:'.length)});
                this.contextTarget = '';
                return;
            }
            if (h.target.startsWith('challenge:')) {
                this.sendAction('challenge', this.contextTarget, {terms: h.target.slice('challenge:'.length)});
                this.contextTarget = '';
                return;
            }
            if (h.target === 'trade') this.openTrade(this.contextTarget);
            else if ((h.target === 'talk' || h.target === 'speak') && this.dialogueServer()) {
                const target = this.contextTarget;
                this.contextTarget = '';
                this.openDialogue(target, 'talk');
                return;
            }
            else if (workEntry(h.target) && this.dialogueWorkServer()) {
                // A giver's work (doc 83, Phase 2): their dialogue, at the job, the board or the hand-in.
                const target = this.contextTarget;
                this.contextTarget = '';
                this.openDialogue(target, workEntry(h.target) ?? 'talk');
                return;
            }
            else if (roleEntry(h.target) && this.dialogueRolesServer()) {
                // A role's own (doc 83, Phase 3): a master's trade, the watch's crime or fine, in their dialogue.
                const target = this.contextTarget;
                this.contextTarget = '';
                this.openDialogue(target, roleEntry(h.target) ?? 'talk');
                return;
            }
            else if (h.target === 'gather') this.activate({rect: rect(0, 0, 0, 0), action: 'gather', target: ''});
            else if (h.target === 'examine_poi' || h.target === 'smell_poi' || h.target === 'search_poi' || h.target === 'listen_poi') {
                this.inspectLandmark(this.contextTarget, h.target);
            }
            else this.sendAction(h.target, this.contextTarget);
            this.contextTarget = '';
        } else if (['weather', 'wind', 'time', 'lighting', 'calendar', 'front'].includes(a)) {
            if (!bool(this.snapshot, 'devTools')) return;
            if (a === 'calendar' && h.target !== 'day' && h.target !== 'year') return;
            this.send({type: a, value: h.target});
        } else this.sendAction(a, h.target);
    }

    leaveCharacter() {
        this.welcomeView = null;                    // (Kept on the sheet until the next logout: doc 56, 10.)
        this.setTyping(false);
        this.heldKeys.clear();
        this.sendMove();
        this.send({type: 'character_leave'});
        this.showToast('Returning to character selection…');
    }

    /** Pages the tools and screenshots ask for (the Unreal client's SetPresentationPage). */
    setPresentationPage(page: string) {
        this.facingPreview = false;
        if (page === 'text-first') this.storyWidth = 760;
        if (page === 'balanced') this.storyWidth = 460;
        this.travelAtlas = page === 'travel';
        this.worldMap = page === 'world' || this.travelAtlas;
        this.modal = ['character', 'inventory', 'settings', 'trade'].includes(page) ? page : '';
        this.contextTarget = '';
    }

    // ------------------------------------------------------------------ What the snapshot allows

    inventoryQuantity(id: string): number {
        const item = objects(this.snapshot, 'inventory').find(i => str(i, 'id') === id);
        return item ? wholeCount(item, 'quantity', 0) : 0;
    }

    /** Whether the keeper's list is the staged economy's (doc 79, 7.1): lots, budgets and trend markers. */
    stagedTrade(): boolean {
        return explicitTrue(obj(this.snapshot, 'merchant'), 'staged');
    }

    tradeItem(id: string): Json | null {
        // The staged list deals in every ware it names; the old one in herbs and meals only.
        if (!this.stagedTrade() && id !== 'herbs' && id !== 'meal') return null;
        const merchant = obj(this.snapshot, 'merchant');
        if (!str(merchant, 'id')) return null;
        return objects(merchant, 'items').find(i => str(i, 'id') === id) ?? null;
    }

    /** How many a buy or sell button trades: the staged list's lot (a dozen, the smallest sell lot), else one. */
    tradeCount(id: string, buy: boolean): number {
        const item = this.tradeItem(id);
        if (!this.stagedTrade()) return 1;
        const n = wholeCount(item, buy ? 'buyCount' : 'sellLot', 0, 99);
        return n >= 1 ? n : 0;
    }

    /** Why a buy or sell button is off, in the keeper's words as the server gave them (doc 79, 7.5: "I've no room for
     *  more today.", "I've spent all I'll spend today.", "Not worth the counting. I buy those by the half-dozen."). */
    tradeReason(id: string, buy: boolean): string {
        const item = this.tradeItem(id);
        const key = this.stagedTrade() ? (buy ? 'buyLotReason' : 'sellLotReason') : (buy ? 'buyReason' : 'sellReason');
        return str(item, key, 'This offer is currently unavailable.').slice(0, 102);
    }

    canTradeItem(id: string, buy: boolean): boolean {
        const item = this.tradeItem(id), merchant = obj(this.snapshot, 'merchant');
        if (this.stagedTrade()) {
            // The lot's price, not a piece's (a single loaf of a 1p good is worth nothing sold): the shop's budget is
            // the server's to judge (the till is topped up), the buyer's purse the client's to check.
            const count = this.tradeCount(id, buy), price = wholeCount(item, buy ? 'buyLotPrice' : 'sellLotPrice');
            return !!item && count >= 1 && explicitTrue(item, buy ? 'canBuyLot' : 'canSellLot') && price > 0 &&
                wholeCount(item, buy ? 'stock' : 'owned') >= count &&
                (!buy || wholeCount(obj(this.snapshot, 'self'), 'cash') >= price);
        }
        const price = wholeCount(item, buy ? 'buyPrice' : 'sellPrice');
        return !!item && explicitTrue(item, buy ? 'canBuy' : 'canSell') && price > 0 &&
            wholeCount(item, buy ? 'stock' : 'owned') > 0 && wholeCount(buy ? obj(this.snapshot, 'self') : merchant, 'cash') >= price;
    }

    visibleResource(): Json | null {
        const resource = obj(this.snapshot, 'resource');
        if (!this.outdoors || str(resource, 'id') !== 'herb_patch' || wholeCount(resource, 'remaining') < 0) return null;
        for (const [key, limit] of [['x', this.cellWidth], ['y', this.cellHeight]] as const) {
            const v = resource![key];
            if (typeof v !== 'number' || !Number.isFinite(v) || v < 0 || v >= limit) return null;
        }
        return resource;
    }

    canGather(): boolean {
        const resource = this.visibleResource(), self = obj(this.snapshot, 'self');
        return !!resource && wholeCount(resource, 'remaining') > 0 && !!self &&
            Math.hypot(num(resource, 'x') - num(self, 'x', -1000), num(resource, 'y') - num(self, 'y', -1000)) <= 1.7;
    }

    /**
     * Trade on a keeper's wheel: the shop window (shop.ts). Within reach, it opens on their list (the server told whose:
     * {"type": "shop"}); further off, the wolf walks over and it opens on arrival. (Before 2026-11-15 a keeper more than
     * two tiles off only said "Trading requires the trader to be awake, visible, and nearby", though the wheel offered
     * Trade from anywhere in sight: the user's "Trade doesn't seem to work".)
     */
    openTrade(target: string) {
        const merchant = obj(this.snapshot, 'merchant');
        if (!target) return;
        this.contextTarget = '';
        if (this.dialogueServer()) {
            this.openDialogue(target, 'trade');       // (The keeper's greeting first: two clicks to the goods, doc 83.)
            return;
        }
        this.send({type: 'shop', target});
        if (this.chat) this.setChat(false);
        if (str(merchant, 'id') === target) {
            this.openShopWindow(false);
            return;
        }
        const e = this.entities.get(target);
        if (!e) {
            this.showToast('They are no longer in sight.');
            return;
        }
        if (/sleep/i.test(e.state)) {
            this.showToast(`${e.name} is asleep: the shop is shut until they wake.`);
            return;
        }
        this.pendingTrade = {target, until: this.clock + 20};
        this.movementPending = true;
        this.send({type: 'path', x: e.x, y: e.y});
        this.showToast(`Going over to ${e.name}'s counter…`);
    }

    /** Whether the server runs dialogue trees (doc 83): an older one doesn't say so, and Trade and Talk work as they did. */
    dialogueServer(): boolean {
        return bool(this.snapshot, 'dialogue');
    }

    /** Whether the server's givers speak through dialogue trees too (doc 83, Phase 2): the wheel's work opens their
     *  window, not the offer window or the missions board (an older server keeps those). */
    dialogueWorkServer(): boolean {
        return this.dialogueServer() && bool(this.snapshot, 'dialogueWork');
    }

    /** Whether the server's roles speak through their trees too (doc 83, Phase 3): Apprentice, Report and Pay fine open
     *  the master's and the watch's dialogue. */
    dialogueRolesServer(): boolean {
        return this.dialogueWorkServer() && bool(this.snapshot, 'dialogueRoles');
    }

    /** A server whose window takes Introduce to a resident (doc 84 Phase 13): the wheel's Introduce opens it there. */
    dialogueIntroduceServer(): boolean {
        return this.dialogueServer() && bool(this.snapshot, 'dialogueIntroduce');
    }

    /** Talk, Trade or a giver's work on a resident's wheel (doc 83): the dialogue window, opened by the server on the
     *  tree's entry (trade, talk, work, job:<id>, missions, deliver:<id>). Within reach it opens at once; further off,
     *  the wolf walks over and it opens on arrival. */
    openDialogue(target: string, entry: string) {
        const e = this.entities.get(target), me = obj(this.snapshot, 'self');
        if (!e) {
            this.showToast('They are no longer in sight.');
            return;
        }
        if (this.chat) this.setChat(false);
        if (entry === 'trade') this.send({type: 'shop', target});     // (Its list before a nearer keeper's.)
        const near = !!me && Math.hypot(e.x - num(me, 'x'), e.y - num(me, 'y')) <= dialogueReach(entry);
        this.pendingDialogue = {target, entry, until: this.clock + 20, asked: near, x: e.x, y: e.y};
        if (near) this.send({type: 'dialogue_open', npc: target, entry});
        else {
            this.movementPending = true;
            this.send({type: 'path', x: e.x, y: e.y});
            this.showToast(`Going over to ${e.name}…`);
        }
    }

    private dialogueEvent(type: string, e: Json) {
        if (type === 'dialogue') {
            const d = readDialogue(e);
            const changed = !this.dialogue || this.dialogue.key !== d.key;
            d.inShop = !!this.dialogue?.inShop && this.dialogue.session === d.session;
            d.wantsShop = !!this.dialogue?.wantsShop && this.dialogue.session === d.session;
            this.pendingDialogue = null;
            if (changed) {
                const reset = !this.dialogue || this.dialogue.session !== d.session || this.dialogue.node !== d.node;
                const keep = this.dialogueUi;
                this.dialogueUi = {...newDialogueUi(), lineAt: this.clock, free: reset ? '' : keep.free,
                    drafts: reset ? new Map() : keep.drafts, selected: reset ? Math.max(0, d.choices.findIndex(c => !c.locked)) : keep.selected};
                if (this.dialogueUi.selected >= d.choices.length) this.dialogueUi.selected = 0;
            }
            this.dialogue = d;
            this.heldKeys.clear();
            this.sendMove();
            if (this.modal === 'mission_offer' || this.modal === 'missions') this.modal = '';
            ++this.dialogueVersion;
            return;
        }
        if (type === 'dialogue_shop') {
            // "Let me see your wares.": the shop window, the conversation behind it.
            const npc = str(e, 'npc');
            if (this.dialogue && this.dialogue.session === Math.trunc(num(e, 'session'))) {
                this.dialogue.wantsShop = true;
                if (str(e, 'note')) this.dialogue.note = str(e, 'note').slice(0, 160);
            }
            if (str(obj(this.snapshot, 'merchant'), 'id') === npc) this.openShopWindow(false);
            else {
                // Not quite at the counter: a step nearer, and the window opens as the keeper's list arrives.
                const t = this.entities.get(npc);
                this.pendingTrade = {target: npc, until: this.clock + 10};
                if (t) this.send({type: 'path', x: t.x, y: t.y});
            }
            ++this.dialogueVersion;
            return;
        }
        // dialogue_close: ended (walked off, asleep, a fight...), or refused before it opened.
        const why = str(e, 'why'), npc = str(e, 'npc'), entry = str(e, 'entry');
        if (why === 'far' && this.pendingDialogue?.target === npc) {
            const t = this.entities.get(npc);
            this.pendingDialogue.asked = false;
            if (t) {
                this.pendingDialogue.x = t.x;
                this.pendingDialogue.y = t.y;
                this.movementPending = true;
                this.send({type: 'path', x: t.x, y: t.y});
                this.showToast(`Going over to ${t.name}…`);
            }
            return;
        }
        if ((why === 'none' || why === 'gone') && entry && entry !== 'trade' && entry !== 'talk' && this.pendingDialogue?.target === npc) {
            // A giver's work they can't speak of (taken meanwhile, nothing for them): said in words, nothing opens.
            this.pendingDialogue = null;
            this.showToast(str(e, 'text') || 'There is nothing to talk about there.');
            return;
        }
        if (why === 'none' && entry && this.pendingDialogue?.target === npc) {
            // No tree for them: the shop window for trade; for talk, nothing (never a talk target in open chat: doc 84
            // §13.2, Phase 12).
            this.pendingDialogue = null;
            if (entry === 'trade') {
                this.pendingTrade = {target: npc, until: this.clock + 20};
                if (str(obj(this.snapshot, 'merchant'), 'id') === npc) this.openShopWindow(false);
            } else this.showToast(str(e, 'text') || `${this.entities.get(npc)?.name ?? 'They'} has nothing to say to you just now.`);
            return;
        }
        if (entry) this.pendingDialogue = null;
        const session = Math.trunc(num(e, 'session', -1));
        if (this.dialogue && (session < 0 || session === this.dialogue.session)) {
            const name = this.dialogue.name;
            this.dialogue = null;
            ++this.dialogueVersion;
            const words: Record<string, string> = {away: `You walked away from ${name}.`, asleep: `${name} has fallen asleep.`,
                sight: `${name} is out of sight.`, fight: 'The conversation is broken off by the fighting.', downed: 'You are down.'};
            if (words[why]) this.showToast(words[why]);
        }
    }

    /** The window's keys (doc 83): 1-9 say a choice, Up and Down pick one out, Enter says it, Tab edits its words, Esc
     *  says goodbye. Anything else (WASD) goes on to the map. */
    dialogueKeyDown(code: string): boolean {
        const d = this.dialogue;
        if (!d) return false;
        const k = dialogueKey(code, d);
        if (!k) return false;
        const ui = this.dialogueUi;
        if (k.kind === 'choose') this.chooseDialogue(k.n);
        else if (k.kind === 'up' || k.kind === 'down') moveSelection(d, ui, k.kind === 'up' ? -1 : 1);
        else if (k.kind === 'send') {
            if (d.ends) this.closeDialogue(false);
            else if (d.choices[ui.selected]) this.chooseDialogue(d.choices[ui.selected].n);
        } else if (k.kind === 'bye') this.closeDialogue(!d.ends);
        else if (k.kind === 'edit') ui.focus = 'edit';
        else if (k.kind === 'free') ui.focus = 'free';
        else if (k.kind === 'whole') ui.whole = true;
        ++this.dialogueVersion;
        return true;
    }

    /** A choice said: its default line, or the words the player wrote for it. */
    chooseDialogue(n: number) {
        const d = this.dialogue;
        if (!d) return;
        const message = chooseMessage(d, this.dialogueUi, n);
        if (!message) {
            const locked = d.choices.find(c => c.n === n);
            if (locked?.why) this.showToast(locked.why);
            return;
        }
        this.dialogueUi.focus = '';
        this.send(message);
    }

    /** Free talk: the player's own line, said aloud, answered in the window. */
    sayDialogue(text: string): boolean {
        const d = this.dialogue;
        const message = d && sayMessage(d, text);
        if (!message) return false;
        this.dialogueUi.free = '';
        this.dialogueUi.focus = '';
        this.send(message);
        return true;
    }

    /** Esc, or the window's ×: goodbye (the tree's farewell, said aloud), and the window closes. */
    closeDialogue(sayBye = true) {
        const d = this.dialogue;
        if (!d) return;
        this.send({type: 'dialogue_close', session: d.session, why: sayBye ? 'bye' : 'closed'});
        this.dialogue = null;
        ++this.dialogueVersion;
    }

    /** The shop window, on the keeper's list (or a player's stall the wolf stands at: doc 54, 3). */
    openShopWindow(stall: boolean) {
        if (this.chat) this.setChat(false);
        if (!stall && this.dialogue?.wantsShop) this.dialogue.inShop = true;   // (The conversation waits behind it: doc 83.)
        this.heldKeys.clear();
        this.sendMove();
        this.pendingTrade = null;
        if (this.shopStall !== stall || this.modal !== 'trade') {
            this.shopBasket.clear();
            this.shopQuotes.clear();
            this.shopAsked.clear();
            this.shopReceipts = [];
        }
        this.shopStall = stall;
        this.modal = 'trade';
        this.contextTarget = '';
        ++this.shopVersion;
    }

    /** A basket line set to `quantity` (0 takes it out), kept to the shop's step and what there is; a keeper's priced
     *  by the server. */
    setBasket(buy: boolean, item: string, quantity: number) {
        const shop = shopOf(this);
        const row = shop && (buy ? shop.buy : shop.sell).find(r => r.id === item);
        const key = basketKey(buy, item);
        if (!shop || !row || !row.ok || !Number.isFinite(quantity) || quantity < row.step) this.shopBasket.delete(key);
        else this.shopBasket.set(key, Math.min(row.most, Math.floor(quantity / row.step) * row.step));
        this.askQuotes();
        ++this.shopVersion;
    }

    /** Asks the keeper's price of each basket line not yet quoted (the shop window's totals). */
    private askQuotes() {
        const shop = shopOf(this);
        if (!shop || !shop.quoted) return;
        for (const [key, quantity] of this.shopBasket) {
            const buy = key.startsWith('buy|'), item = key.slice(key.indexOf('|') + 1);
            const asked = `${key}|${quantity}`;
            if (this.shopQuotes.has(asked) || this.shopAsked.has(asked)) continue;
            this.shopAsked.add(asked);
            this.send({type: 'trade_quote', target: shop.id, item, quantity, buy});
        }
    }

    /** CONFIRM: the basket's lines as trades, sales first (their coin pays for the buying); each answered by a receipt. */
    confirmBasket() {
        const shop = shopOf(this);
        if (!shop) return;
        const lines = [...this.shopBasket].filter(([, n]) => n > 0)
            .map(([key, quantity]) => ({buy: key.startsWith('buy|'), item: key.slice(key.indexOf('|') + 1), quantity}))
            .sort((a, b) => Number(a.buy) - Number(b.buy));
        for (const l of lines)
            this.send(shop.stall ? {type: 'stall', verb: 'buy', id: shop.id, item: l.item, quantity: l.quantity}
                : {type: 'trade', target: shop.id, item: l.item, quantity: l.quantity, buy: l.buy});
        this.shopBasket.clear();
        ++this.shopVersion;
    }

    /** The tiles the local map can show: the cell, and the ground round it when there is some (doc 70). */
    groundExtent(): {x0: number; y0: number; x1: number; y1: number} {
        const band = this.fringe;
        return {x0: -band, y0: -band, x1: this.cellWidth + band - 1, y1: this.cellHeight + band - 1};
    }

    private inCell(x: number, y: number): boolean {
        return x >= 0 && y >= 0 && x < this.cellWidth && y < this.cellHeight;
    }

    /** The tile's code at (x, y), in the cell or the ground round it: ' ' where nothing is known. */
    glyphAt(x: number, y: number): string {
        if (this.inCell(x, y)) return this.tileRows[y]?.[x] ?? ' ';
        const at = bandSpot(this.fringe, this.cellWidth, this.cellHeight, x, y);
        return at ? this.fringeRows[at[0]]?.[at[1]] ?? ' ' : ' ';
    }

    /** Whether the wolf sees the tile now ('2'), remembers it ('1') or knows nothing of it ('0'). */
    seenAt(x: number, y: number): string {
        if (this.inCell(x, y)) return this.visibilityRows[y]?.[x] ?? '2';
        const at = bandSpot(this.fringe, this.cellWidth, this.cellHeight, x, y);
        return at ? this.fringeVisibility[at[0]]?.[at[1]] ?? '0' : '0';
    }

    heightAt(x: number, y: number): number {
        // Edges repeat their neighbour, so the rim of what is known never shades as a false slope.
        if (!this.inCell(x, y)) {
            const at = bandSpot(this.fringe, this.cellWidth, this.cellHeight, x, y);
            if (at && (this.fringeRows[at[0]]?.[at[1]] ?? ' ') !== ' ') return this.fringeHeights[at[0]]?.[at[1]] ?? 0;
        }
        x = clamp(x, 0, this.cellWidth - 1);
        y = clamp(y, 0, this.cellHeight - 1);
        return this.tileHeights[y * this.cellWidth + x] ?? 0;
    }

    selfHeight(): number {
        const self = this.entities.get(this.selfId);
        return self ? this.heightAt(Math.floor(self.x), Math.floor(self.y)) : 0;
    }

    portraitAppearance(): Json | null {
        return obj(this.modal === 'inspect' || this.modal === 'their_equipment' ? this.inspectedCharacter : obj(this.snapshot, 'self'), 'appearance');
    }

    portraitAge(): number {
        if (this.modal !== 'inspect' && this.modal !== 'their_equipment') return num(obj(this.snapshot, 'self'), 'age', 18);
        // Inspecting another shows an age band, never their exact age.
        const stage = str(this.inspectedCharacter, 'lifeStage', 'adult');
        return stage === 'young' ? 6 : stage === 'adolescent' ? 13 : stage === 'old' ? 65 : 18;
    }
}
