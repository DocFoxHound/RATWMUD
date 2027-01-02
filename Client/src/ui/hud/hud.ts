// The screen around the map (Docs/Design/29-client-polish.md, phase 2; the user's notes, 2026-11-14): the story column
// on the left (story.ts), the map in the middle under its "Your surroundings" bar (the place, the time of day and the
// weather as pictures, the senses), and on the right the pages' buttons, the minimap, who is in sight and how the wolf is
// doing. No top bar, no actions panel, no bottom bar: what one does is a slash command or on the wheel a right-click
// opens (game/commands.ts). Plain HTML, updated in place each frame; the map itself is the canvas (game/paint.ts).
import {css, rgb} from '../color.ts';
import {Amber, Blue, Sage} from '../theme.ts';
import {drawPortrait, type Portraits} from '../portrait.ts';
import {arr, bool, boundedNum, clamp, envNumber, num, obj, str} from '../../game/json.ts';
import {dayLabel, lawLabel, paceLabel, postureLabel, restLabel, scentLabel, readLoad, loadCost} from '../../game/labels.ts';
import {entityExpression, GroundTarget, type EntityView, type GameState} from '../../game/state.ts';
import {inSight} from '../../game/inSight.ts';
import {Commands} from '../../game/commands.ts';
import {wheelEntries, wheelInGroup, WheelGroups} from '../../game/wheel.ts';
import {NavIcons, SenseIcons, TimeIcons, WeatherIcons, senseLevel, timeOfDay, weatherIcon, type NavIcon, type Sense} from './hudIcons.ts';
import './hud.css';
import {describeWolf, lookAt, type Look} from '../../game/look.ts';
import {Dialogs} from './dialogs.ts';
import {liftIntroCurtain, playIntroTitleCard, playScreenFade} from '../introCurtain.ts';
import {CinematicPanel} from './cinematic.ts';
import {CutsceneDialoguePanel} from './cutsceneDialogue.ts';
import {DialogueWindow} from './dialogue.ts';
import {TutorialSpotlight} from './spotlight.ts';
import {SceneStage} from './stage.ts';
import {MapRenderer, MapScales, wolfInWorld} from '../../game/minimap.ts';
import {artCache} from '../artwork.ts';
import {drawGear, gearDoll} from './gear.ts';
import {pageSurface} from '../../game/terrainLayer.ts';
import {button, el, setClass, setStyle, setText, setTitle, show} from './dom.ts';
import {FightPanel} from './fight.ts';
import {TiePanel} from './tie.ts';
import {CombatScreen} from './combat.ts';
import {PartyPanel} from './party.ts';
import {PlacePanel} from './place.ts';
import {LodgingPanel} from './lodging.ts';
import {StallPanel} from './stall.ts';
import {ProjectPanel} from './project.ts';
import {TablePanel} from './table.ts';
import {FestivalPanel} from './festival.ts';
import {CampPanel} from './camp.ts';
import {DevConsole} from './devConsole.ts';
import {OriginIntroPanel} from './originIntro.ts';
import {QuestTrackerPanel} from './questTracker.ts';
import {noRect, StoryPanel} from './story.ts';

const HostileRed = rgb(0xe0695e);
const upperFirst = (s: string) => (s ? s[0].toUpperCase() + s.slice(1) : s);
const Arrows = ['→', '↘', '↓', '↙', '←', '↖', '↑', '↗'];
/** Menu entries that aren't their own action's name: a challenge's terms (doc 37). */
const MapKeys = 'WASD move · CLICK walk there · RIGHT-CLICK what you can do here, or with someone · ALT+CLICK turn · WHEEL / PgUp PgDn pace · ' +
    'SHIFT/CTRL+WHEEL pan · +/− zoom · M map · E nearest · L listen · C character · I belongings · ENTER write · / commands';
const FightKeys = 'CLICK a tile to move (waiting: to plan) · CLICK a foe to strike · WHEEL pace · 1–9 actions · C stalk · Z aim · G guard · ' +
    'F shove · R rest · SPACE end turn · Q / E turn · ENTER write';

const MiniTitle = 'The country around · CLICK to travel there, by the roads · wheel to zoom · M for the World Map';
const icons = new WeakMap<HTMLElement, string>();
/** Puts one of the pictures (hudIcons.ts) in an element, only when it changed, with its words for the pointer. */
function setIcon(e: HTMLElement, svg: string, words: string) {
    if (icons.get(e) !== svg) {
        icons.set(e, svg);
        e.innerHTML = svg;
    }
    if (e.title !== words) e.title = words;
    if (e.getAttribute('aria-label') !== words) e.setAttribute('aria-label', words);
}

/** A player's status in words (doc 50): in character needs none. */
export const StatusWords: Record<string, string> = {ooc: 'out of character', lfs: 'looking for a scene', quill: 'storyteller'};

/** One row of the In Sight list. */
interface SightRow {
    row: HTMLElement;
    portrait: HTMLCanvasElement;
    name: HTMLElement;
    detail: HTMLElement;
    where: HTMLElement;
    drawn: string;              // The look last drawn into the portrait.
    gear: HTMLElement;          // Their armour and weapons on a little doll (doc 35), shown when they have any.
    gearKey: string;
}

export class Hud {
    readonly root: HTMLElement;
    readonly story: StoryPanel;
    readonly mapWrap: HTMLElement;
    readonly canvas: HTMLCanvasElement;
    private s: GameState;
    private portraits: Portraits;
    private dialogs: Dialogs;
    private dialogue: DialogueWindow;
    private cutscene: CutsceneDialoguePanel;
    private spotlight: TutorialSpotlight;
    private cinematic: CinematicPanel;
    private stage: SceneStage;
    // The surroundings bar: the place, the time of day, the weather, what kind of day, the senses.
    private mapPlace: HTMLElement;
    private timeIcon: HTMLElement;
    private weatherIcon: HTMLElement;
    private day: HTMLElement;
    private senseIcons = new Map<Sense, HTMLElement>();
    private keysHelp: HTMLElement;
    private localTab: HTMLButtonElement;
    private worldTab: HTMLButtonElement;
    private sneakBtn: HTMLButtonElement;
    private sneakWord: HTMLElement;
    private smellBtn: HTMLButtonElement;
    private smellWord: HTMLElement;
    private listenBtn: HTMLButtonElement;
    private listenWord: HTMLElement;
    private senseBanner: HTMLElement;
    private poiCard: HTMLElement;
    private poiKey = '';
    private tutorialWhisper: HTMLElement;
    private tutorialPrompt: HTMLElement;
    private tutorialChoices: HTMLElement;
    private tutorialSkipBtn: HTMLButtonElement;
    private tutorialKey = '';
    private seenIntroKey = '';
    private lastFadeKey = '';
    private lastTutSoundKey = '';
    private lastWorldMapOpen = false;
    private lastWorldZoomSent = false;
    private liftedCurtain = false;
    private trackingHint: HTMLElement;
    private trackingWords: HTMLElement;
    private huntButton: HTMLButtonElement;
    readonly looking: HTMLElement;
    // The side
    private sightList: HTMLElement;
    private sightEmpty: HTMLElement;
    private sightCount: HTMLElement;
    private rows = new Map<string, SightRow>();
    private sightKey = '';                  // What the In Sight list last showed (updateSight)...
    private sightSnapshot: unknown = null;  // ...from which snapshot...
    private sightPortraits = -1;            // ...with which paintings...
    private sightFilled = -1;               // ...and when its rows were last filled whole.
    private paceLabel: HTMLElement;
    private paceNote: HTMLElement;
    private paceSteps: HTMLElement[] = [];
    private staminaLabel: HTMLElement;
    private staminaNote: HTMLElement;
    private staminaFill: HTMLElement;
    private healthLabel: HTMLElement;
    private healthFill: HTMLElement;
    private manaRow: HTMLElement;
    private manaLabel: HTMLElement;
    private manaFill: HTMLElement;
    private load: HTMLElement;          // A heavy load or too much (doc 35, 1.2): only then.
    private who: HTMLElement;
    private posture: HTMLElement;
    private law: HTMLElement;
    // Floating
    private menu: HTMLElement;
    private menuKey = '';
    private toast: HTMLElement;
    private fanfare: HTMLElement;       // A fanfare (doc 49, 9.1: Quickened opened): centred, until it is closed.
    private fanfareKicker: HTMLElement;
    private fanfareTitle: HTMLElement;
    private fanfareText: HTMLElement;
    private discovery: HTMLElement;
    private discoveryTitle: HTMLElement;
    private discoverySub: HTMLElement;
    private minimap: HTMLCanvasElement;
    private mapRenderer = new MapRenderer(pageSurface);
    private tooltip: HTMLElement;
    private tipWhat: HTMLElement;
    private tipWhy: HTMLElement;
    private lookWhat: HTMLElement;
    private lookWhy: HTMLElement;
    private lookSince = -1;
    private tipVisible = false;
    private resizer: HTMLElement;
    private fight: FightPanel;
    private tie: TiePanel;
    private combat: CombatScreen;
    private party: PartyPanel;
    private place: PlacePanel;
    private lodging!: LodgingPanel;
    private stall!: StallPanel;
    private tellerButton!: HTMLElement;
    private project!: ProjectPanel;
    private table!: TablePanel;
    private festival!: FestivalPanel;
    private camp: CampPanel;
    private questTracker: QuestTrackerPanel;
    private originIntro: OriginIntroPanel;
    private devConsole: DevConsole;
    private devButton: HTMLButtonElement;
    private journalButton: HTMLButtonElement;
    private journalCount: HTMLElement;
    private friendsButton: HTMLButtonElement;
    private friendsCount: HTMLElement;

    constructor(parent: HTMLElement, state: GameState, portraits: Portraits) {
        this.s = state;
        this.portraits = portraits;
        const act = (action: string, target = '') => state.activate({rect: noRect, action, target});
        this.root = el('div', 'game', parent);

        this.story = new StoryPanel(this.root, state, portraits);
        this.resizer = el('div', 'resizer', this.root);
        this.resizer.title = 'Drag to widen the story or the map';
        this.dragToResize();

        const center = el('main', 'center', this.root);
        this.devConsole = new DevConsole(center, state);
        const head = el('div', 'map-head', center);
        const titles = el('div', 'map-titles', head);
        el('span', 'label gold', titles, 'YOUR SURROUNDINGS');
        this.mapPlace = el('span', 'map-place', titles);
        // The time of day and the weather as pictures, their words on the pointer (no clock, no year, no day count).
        const env = el('div', 'env-icons', head);
        this.timeIcon = el('span', 'env-icon time-icon', env);
        this.weatherIcon = el('span', 'env-icon weather-icon', env);
        this.day = el('span', 'label gold day-kind', env);
        // The senses here (sight, hearing, scent) as an eye, an ear and a nose—each clickable to toggle Listen or Smell!
        const senses = el('div', 'env-icons senses-icons', head);
        for (const sense of ['sight', 'hearing', 'scent'] as const) {
            const icon = el('span', `env-icon sense-icon ${sense}`, senses);
            icon.style.cursor = 'pointer';
            icon.addEventListener('click', () => {
                if (sense === 'scent') state.toggleScenting();
                else if (sense === 'hearing') state.toggleListening();
                else state.sendAction('look');
            });
            this.senseIcons.set(sense, icon);
        }
        const views = el('div', 'tabs', head);
        button('−', 'tab zoom', views, () => act('zoom', 'out')).title = 'Zoom out (−)';
        button('+', 'tab zoom', views, () => act('zoom', 'in')).title = 'Zoom in (=)';
        this.localTab = button('LOCAL MAP', 'tab', views, () => act('local'));
        this.worldTab = button('WORLD MAP', 'tab', views, () => act('world'));
        this.worldTab.dataset.tut = 'world_map_btn';
        // Quiet subtle skip link tucked in the map header (only visible while an opening intro is running).
        this.tutorialSkipBtn = button('Skip intro', 'tab tutorial-skip-link', views, () => state.send({type: 'tutorial_skip'}));
        this.tutorialSkipBtn.title = 'Skip the opening sequence and step straight into Ridgemere with your starting kit';
        show(this.tutorialSkipBtn, false);
        // Clickable controls & map symbols legend button (plus hover tip).
        this.keysHelp = el('span', 'env-icon keys-help', head);
        this.keysHelp.style.cursor = 'pointer';
        this.keysHelp.addEventListener('click', () => {
            state.modal = state.modal === 'help' ? '' : 'help';
        });
        setIcon(this.keysHelp, NavIcons.help, `${MapKeys} · Click for Controls & Map Legend`);
        this.mapWrap = el('div', 'map', center);
        this.canvas = el('canvas', '', this.mapWrap);
        this.canvas.tabIndex = 0;
        this.canvas.setAttribute('aria-label', 'The world. WASD to move, Enter to write, right-click for what you can do.');
        this.senseBanner = el('div', 'sense-banner', this.mapWrap);
        show(this.senseBanner, false);
        this.poiCard = el('div', 'poi-inspect-card', this.mapWrap);
        show(this.poiCard, false);
        // Subtle floating tutorial whisper & reply pills overlaid at the bottom-center of the map
        // (zero layout shift on the map canvas and never triggers stray tile tooltips).
        this.tutorialWhisper = el('div', 'tutorial-whisper', this.mapWrap);
        this.tutorialChoices = el('div', 'tutorial-choices', this.tutorialWhisper);
        this.tutorialPrompt = el('div', 'tutorial-whisper-text', this.tutorialWhisper);
        show(this.tutorialWhisper, false);
        this.trackingHint = el('div', 'tracking-hint', center);
        this.trackingWords = el('span', '', this.trackingHint);
        this.huntButton = button('HUNT', 'act', this.trackingHint, () => state.send({type: 'hunt'}));
        this.fight = new FightPanel(center, state);
        this.tie = new TiePanel(center, state);
        this.looking = el('div', 'looking muted', center);
        const lookText = el('div', 'looking-text', this.looking);
        el('span', 'label muted', lookText, 'LOOKING AT  ');
        this.lookWhat = el('span', 'what', lookText);
        this.lookWhy = el('span', '', lookText);
        // Unified wolf stealth & senses action strip tucked cleanly on the right of the map footer (hidden in combat).
        const wolfActions = el('div', 'wolf-actions', this.looking);
        const makeWolfBtn = (cls: string, label: string, key: string, tip: string, run: () => void) => {
            const b = button('', `wolf-btn ${cls}`, wolfActions, run);
            const word = el('span', 'wolf-word', b, label);
            el('kbd', 'wolf-key', b, key);
            b.title = tip;
            return {btn: b, word};
        };
        const sneak = makeWolfBtn('sneak', 'SNEAK', 'X',
            'Crouch low to move quietly and stay harder to spot behind cover (X)', () => {
                const crouching = str(obj(state.snapshot, 'self'), 'posture', 'standing') === 'crouching';
                state.sendAction(crouching ? 'stand' : 'crouch');
            });
        this.sneakBtn = sneak.btn;
        this.sneakBtn.dataset.tut = 'sneak_btn';
        this.sneakWord = sneak.word;
        const smell = makeWolfBtn('smell', 'SMELL', 'N',
            'Stand still and smell: catch wind-borne scents and lingering trails (N)', () => state.toggleScenting());
        this.smellBtn = smell.btn;
        this.smellBtn.dataset.tut = 'smell_btn';
        this.smellWord = smell.word;
        const listen = makeWolfBtn('listen', 'LISTEN', 'L',
            'Stand still and listen: footsteps and voices bend around corners as sound ripples (L)', () => state.toggleListening());
        this.listenBtn = listen.btn;
        this.listenBtn.dataset.tut = 'listen_btn';
        this.listenWord = listen.word;
        const side = el('aside', 'side', this.root);
        // The pages (what the top bar held): small buttons with their pictures, their names on the pointer.
        const nav = el('nav', 'side-nav', side);
        const page = (icon: NavIcon, label: string, shortLabel: string, tip: string, run: () => void) => {
            const b = button('', `nav-button ${icon}`, nav, run);
            const iconBox = el('span', 'nav-icon', b);
            setIcon(iconBox, NavIcons[icon], tip);
            el('span', 'nav-label', b, shortLabel);
            b.title = tip;
            b.dataset.tip = tip;
            b.dataset.page = label;
            return b;
        };
        const charBtn = page('character', 'CHARACTER', 'Char', 'Character (C)', () => act('character'));
        charBtn.dataset.tut = 'character_btn';
        page('chapter', 'CHAPTER', 'Chap', 'Chapter', () => act('chapter_window'));
        page('inventory', 'INVENTORY', 'Pack', 'Inventory (I)', () => act('inventory'));
        this.journalButton = page('journal', 'JOURNAL', 'Jour', 'Journal & Quests', () => state.send({type: 'journal'}));
        this.journalButton.dataset.tut = 'journal_btn';
        this.journalCount = el('span', 'nav-count', this.journalButton);
        // Friends (doc 50): the count of requests waiting, when there are any.
        this.friendsButton = page('friends', 'FRIENDS', 'Folk', 'Friends', () => act('people'));
        this.friendsCount = el('span', 'nav-count', this.friendsButton);
        page('settings', 'SETTINGS', 'Opts', 'Settings', () => act('settings'));
        // Approved storytellers (doc 58); a player marked Dungeon Master (the Dungeon Master app): the Dev Console, also `.
        this.tellerButton = page('storyteller', 'STORYTELLER', 'Tale', 'Storyteller: your tales', () => act('storyteller'));
        show(this.tellerButton, false);
        this.devButton = page('dev', 'DEV CONSOLE', 'DM', 'The Dev Console (`): commands for Dungeon Masters', () => act('dev_console'));
        show(this.devButton, false);
        // The minimap: a click on it travels there (the user, 2026-11-20: "click to a location on the minimap and the
        // characters should travel all the way there"); the tabs above and M switch to the World Map.
        const mini = el('section', 'panel minimap', side);
        this.minimap = el('canvas', '', mini);
        this.minimap.title = MiniTitle;
        this.minimap.addEventListener('mousedown', e => e.preventDefault());
        this.minimap.addEventListener('click', e => {
            const r = this.minimap.getBoundingClientRect();
            const at = this.mapRenderer.toWorld(e.clientX - r.left, e.clientY - r.top);
            if (at) state.travelToSpot(at[0], at[1]);
        });
        // Pointing at an open scene's mark says what it is (doc 51): "3 wolves at the Wharf tavern · open".
        this.minimap.addEventListener('mousemove', e => {
            const r = this.minimap.getBoundingClientRect();
            const near = this.mapRenderer.sceneMarks.find(m => Math.hypot(m.x - (e.clientX - r.left), m.y - (e.clientY - r.top)) < 9);
            this.minimap.title = near ? near.text : MiniTitle;
        });
        this.minimap.addEventListener('mouseleave', () => {
            this.minimap.title = MiniTitle;
        });
        this.minimap.addEventListener('wheel', e => {
            e.preventDefault();
            state.miniZoom = Math.max(0, Math.min(MapScales.length - 1, state.miniZoom + (e.deltaY < 0 ? 1 : -1)));
        }, {passive: false});
        this.questTracker = new QuestTrackerPanel(side, state);
        this.party = new PartyPanel(side, state);
        this.place = new PlacePanel(side, state);
        this.lodging = new LodgingPanel(side, state);
        this.stall = new StallPanel(side, state);
        this.project = new ProjectPanel(side, state);
        this.table = new TablePanel(side, state);
        this.festival = new FestivalPanel(side, state);
        this.camp = new CampPanel(side, state);
        const sight = el('section', 'panel in-sight', side);
        const sightHead = el('div', 'panel-head', sight);
        el('span', 'label gold', sightHead, 'IN SIGHT');
        this.sightCount = el('span', 'label muted', sightHead);
        this.sightList = el('div', 'sight-list', sight);
        this.sightEmpty = el('p', 'muted small', this.sightList, 'No one in sight.');
        const status = el('section', 'panel status', side);
        this.who = el('div', 'who', status);
        this.posture = el('div', 'muted small', status);
        this.law = el('div', 'law label', status);
        this.load = el('div', 'load-chip small', status);
        const paceHead = el('div', 'meter-head', status);
        this.paceLabel = el('span', 'label', paceHead);
        this.paceNote = el('span', 'note', paceHead);
        const steps = el('div', 'pace-steps', status);
        for (let i = 0; i <= 10; ++i) {
            const step = button('', 'pace-step', steps, () => act('pace', String(i)));
            step.title = `Pace ${i}`;
            this.paceSteps.push(step);
        }
        const gaits = el('div', 'gaits label muted', status);
        for (const g of ['WALK', 'TROT', 'RUN', 'SPRINT']) el('span', '', gaits, g);
        // Health, stamina and mana, always in view (in a fight too): a click opens one's status (doc 33).
        const healthHead = el('div', 'meter-head', status);
        this.healthLabel = el('span', 'label', healthHead);
        const healthBar = el('div', 'bar health', status);
        this.healthFill = el('div', 'fill', healthBar);
        const staminaHead = el('div', 'meter-head', status);
        this.staminaLabel = el('span', 'label', staminaHead);
        const bar = el('div', 'bar', status);
        this.staminaFill = el('div', 'fill', bar);
        this.staminaNote = el('div', 'note', status);
        this.manaRow = el('div', 'mana-row', status);
        this.manaLabel = el('span', 'label', el('div', 'meter-head', this.manaRow));
        this.manaFill = el('div', 'fill', el('div', 'bar mana', this.manaRow));
        for (const part of [healthHead, healthBar, staminaHead, bar, this.manaRow]) {
            part.classList.add('opens-status');
            part.title = 'Your status, belongings and equipment (click)';
            part.addEventListener('click', () => act('status'));
        }

        this.menu = el('div', 'menu radial', this.root);
        this.toast = el('div', 'toast', this.root);
        this.fanfare = el('div', 'hud-fanfare', this.root);
        const card = el('div', 'hud-fanfare-card', this.fanfare);
        el('div', 'hud-fanfare-sigil', card);
        this.fanfareKicker = el('div', 'hud-fanfare-kicker', card);
        this.fanfareTitle = el('div', 'hud-fanfare-title', card);
        this.fanfareText = el('p', 'hud-fanfare-text', card);
        button('Onward', 'hud-fanfare-close', card, () => { state.fanfare = null; });
        show(this.fanfare, false);
        this.tooltip = el('div', 'tooltip', this.root);
        this.tipWhat = el('div', 'what', this.tooltip);
        this.tipWhy = el('div', 'why', this.tooltip);
        show(this.tooltip, false);
        this.originIntro = new OriginIntroPanel(this.mapWrap, state);
        this.dialogs = new Dialogs(this.root, state, portraits);
        this.cinematic = new CinematicPanel(this.mapWrap,state,portraits);
        this.dialogue = new DialogueWindow(this.mapWrap, state, portraits);   // (Talk and Trade: doc 83.)
        this.cutscene = new CutsceneDialoguePanel(this.mapWrap, state, portraits);
        this.spotlight = new TutorialSpotlight(this.root, state, this.canvas);
        state.cutsceneKeys = code => this.cutscene.handleKey(code);
        this.stage = new SceneStage(this.mapWrap, state, portraits);
        this.discovery = el('div', 'discovery-banner', this.mapWrap);
        this.discoveryTitle = el('div', 'discovery-title', this.discovery);
        this.discoverySub = el('div', 'discovery-sub', this.discovery);
        show(this.discovery, false);
        // The fight screen (doc 37): its parts sit in the map, the side, under the map and above the composer.
        this.combat = new CombatScreen(state, portraits, {map: this.mapWrap, side, center, before: this.looking, story: this.story.root,
            storyBefore: this.story.root.querySelector('.composer-bar') as HTMLElement});
        show(this.menu, false);
        show(this.toast, false);
    }

    update() {
        const s = this.s, snapshot = s.snapshot, self = obj(snapshot, 'self');
        setClass(this.root, 'watching-cinematic', !!s.cinematic.current);
        setStyle(this.root, '--story', `${s.storyWidth}px`);
        setText(this.mapPlace, s.cellName);
        if (this.mapPlace.title !== s.cellName) this.mapPlace.title = s.cellName;   // (The whole name, if it is cut.)
        this.updateSurroundings();
        setClass(this.localTab, 'active', !s.worldMap);
        setClass(this.worldTab, 'active', s.worldMap);
        const sneaking = str(self, 'posture', 'standing') === 'crouching';
        setClass(this.sneakBtn, 'active', sneaking);
        setText(this.sneakWord, sneaking ? 'SNEAKING' : 'SNEAK');
        setClass(this.smellBtn, 'active', s.scenting);
        setText(this.smellWord, s.scenting ? 'SMELLING' : 'SMELL');
        setClass(this.listenBtn, 'active', s.listening);
        setText(this.listenWord, s.listening ? 'LISTENING' : 'LISTEN');
        const tut = obj(self, 'tutorial');
        if (s.snapshot && !this.liftedCurtain) {
            this.liftedCurtain = true;
            if (tut) {
                const introKey = `${s.cellId}|${str(tut, 'origin')}`;
                if (introKey !== this.seenIntroKey) {
                    this.seenIntroKey = introKey;
                    const fade = obj(tut, 'fade');
                    if (fade) {
                        const fk = str(fade, 'key');
                        this.lastFadeKey = fk;
                        playScreenFade({
                            mode: (str(fade, 'mode', 'in') as 'in' | 'out' | 'title'),
                            location: str(fade, 'location', str(tut, 'location', s.cellName)),
                            title: str(fade, 'title', str(tut, 'title', 'Opening')),
                            subtitle: str(fade, 'subtitle', str(tut, 'subtitle')),
                            durationMs: num(fade, 'durationMs', 2200),
                        });
                    } else {
                        playIntroTitleCard({
                            location: str(tut, 'location', s.cellName),
                            title: str(tut, 'title', 'Opening'),
                            subtitle: str(tut, 'subtitle'),
                        });
                    }
                }
            } else {
                liftIntroCurtain();
            }
        }
        // Trigger mid-quest screen fades / title cards and scripted sound cues (e.g. 8-bit door knock!).
        if (tut) {
            const fade = obj(tut, 'fade');
            const fk = fade ? str(fade, 'key') : '';
            if (fade && fk && fk !== this.lastFadeKey) {
                this.lastFadeKey = fk;
                playScreenFade({
                    mode: (str(fade, 'mode', 'in') as 'in' | 'out' | 'title'),
                    location: str(fade, 'location'),
                    title: str(fade, 'title'),
                    subtitle: str(fade, 'subtitle'),
                    durationMs: num(fade, 'durationMs', 2000),
                });
            }
            const soundKey = str(tut, 'soundKey');
            const soundCue = str(tut, 'soundCue');
            if (soundKey && soundCue && soundKey !== this.lastTutSoundKey) {
                this.lastTutSoundKey = soundKey;
                s.onCue?.(soundCue);
                if (typeof tut.soundX === 'number' && typeof tut.soundY === 'number') {
                    const waveKind = soundCue === 'doorRattle' || soundCue === 'chainRattle' || soundCue === 'stoneSlide'
                        ? 'rattle'
                        : soundCue === 'footstep'
                            ? 'step'
                            : soundCue === 'bellToll'
                                ? 'bell'
                                : 'knock';
                    const waveCount = waveKind === 'step' ? 1 : waveKind === 'rattle' ? 2 : 3;
                    s.emitScriptedSoundWave(tut.soundX, tut.soundY, waveKind, waveCount);
                }
            }
            const tutHighlight = str(tut, 'highlight');
            if (s.worldMap !== this.lastWorldMapOpen) {
                this.lastWorldMapOpen = s.worldMap;
                this.lastWorldZoomSent = false;
                if (s.worldMap) {
                    if (tutHighlight === 'world_map_btn' || tutHighlight === 'world_map_zoom') {
                        // Frame Ridgemere cleanly around a static anchor (north from Sump south shore, south from Watch Northgate!).
                        s.worldAnchor = wolfInWorld(s);
                        const originNow = str(tut, 'origin');
                        s.worldPan = originNow === 'normal_wagon_guard' ? [0, 140] : [0, -140];
                        s.worldScale = Math.max(s.worldFit * 1.35, 0.55);
                    }
                    s.send({type: 'ui_event', event: 'world_map_opened', modal: 'world_map'});
                } else {
                    s.send({type: 'ui_event', event: 'world_map_closed', modal: 'world_map'});
                }
            }
            if (s.worldMap && !s.travelAtlas && tutHighlight === 'world_map_zoom' && s.worldScaleShown >= 2 && !this.lastWorldZoomSent) {
                this.lastWorldZoomSent = true;
                s.send({type: 'ui_event', event: 'world_map_zoomed', modal: 'world_map'});
            }
        } else {
            this.lastWorldMapOpen = s.worldMap;
            this.lastWorldZoomSent = false;
        }
        this.cutscene.update(performance.now());
        this.spotlight.update();
        const tutHighlightNow = str(tut, 'highlight');
        const tutOriginNow = str(tut, 'origin');
        const showTut = !!tut && (!s.worldMap || tutHighlightNow.startsWith('world_map_'));
        show(this.tutorialSkipBtn, !!tut && (tutOriginNow === 'normal_street_thief' || tutOriginNow === 'normal_wagon_guard' || tutOriginNow === 'gifted_keepers_clerk' || tutOriginNow === 'quickened_warden_outpost'));
        if (showTut && (!s.battle || tutHighlightNow === 'battle_gift_btn') && !this.cutscene.open()) {
            const prompt = str(tut, 'prompt');
            const hint = str(tut, 'hint');
            const choices = arr(tut, 'choices').filter((x): x is string => typeof x === 'string' && x.length > 0);
            const whisperText = hint || prompt;
            const showWhisper = !!whisperText || choices.length > 0;
            show(this.tutorialWhisper, showWhisper);
            setClass(this.tutorialWhisper, 'top', choices.length === 0);
            const tKey = `${whisperText}|${choices.join('\0')}`;
            if (tKey !== this.tutorialKey) {
                this.tutorialKey = tKey;
                setText(this.tutorialPrompt, whisperText);
                show(this.tutorialPrompt, !!whisperText);
                this.tutorialChoices.replaceChildren();
                choices.forEach((line, idx) => {
                    const btn = button('', 'tutorial-choice', this.tutorialChoices, () =>
                        s.send({type: 'tutorial_reply', index: idx}));
                    el('span', 'tutorial-choice-num', btn, String(idx + 1));
                    el('span', '', btn, `“${line}”`);
                });
                show(this.tutorialChoices, choices.length > 0);
            }
        } else {
            show(this.tutorialWhisper, false);
            this.tutorialKey = '';
        }
        const activeModes: string[] = [];
        if (s.scenting) activeModes.push('SCENTING');
        if (s.listening) activeModes.push('LISTENING');
        show(this.senseBanner, activeModes.length > 0 && !s.worldMap && !s.battle);
        if (activeModes.length > 0) {
            const detail = s.scenting && s.listening ? 'Stand still · trails & waves'
                : s.scenting ? 'Stand still · scent trails waft in'
                : 'Stand still · listen for ripples';
            setText(this.senseBanner, `${activeModes.join(' + ')} · ${detail}`);
            setClass(this.senseBanner, 'scenting', s.scenting && !s.listening);
            setClass(this.senseBanner, 'listening', s.listening && !s.scenting);
        }
        const poi = s.poiInspect;
        const showPoi = !!poi && !s.worldMap && !s.battle && !s.modal && !this.cutscene.open();
        show(this.poiCard, showPoi);
        if (showPoi && poi) {
            const pKey = `${poi.id}|${poi.action}|${poi.text}|${poi.hasScent}|${poi.hasSearch}|${poi.hasListen}`;
            if (pKey !== this.poiKey) {
                this.poiKey = pKey;
                this.poiCard.replaceChildren();
                const head = el('div', 'poi-inspect-head', this.poiCard);
                const titleWrap = el('div', 'poi-inspect-title-wrap', head);
                el('span', 'poi-inspect-glyph', titleWrap, poi.glyph || '◈');
                el('span', 'poi-inspect-name', titleWrap, poi.name);
                const modeLabel = poi.action === 'smell_poi' ? 'Scent'
                    : poi.action === 'search_poi' ? 'Search'
                    : poi.action === 'listen_poi' ? 'Sound' : 'Sight';
                el('span', 'poi-inspect-tag', titleWrap, `${upperFirst(poi.kind)} · ${modeLabel}`);
                const closeBtn = button('×', 'poi-inspect-close', head, () => { s.poiInspect = null; });
                closeBtn.title = 'Close (Esc)';
                el('div', 'poi-inspect-body', this.poiCard, poi.text);
                const bar = el('div', 'poi-inspect-actions', this.poiCard);
                const addSense = (actId: string, label: string) => {
                    const b = button(label, `poi-inspect-btn${poi.action === actId ? ' active' : ''}`, bar,
                        () => s.inspectLandmark(poi.id, actId));
                    b.type = 'button';
                };
                addSense('examine_poi', 'Examine');
                if (poi.hasScent) addSense('smell_poi', 'Smell');
                if (poi.hasSearch) addSense('search_poi', 'Search');
                if (poi.hasListen) addSense('listen_poi', 'Listen');
            }
        } else {
            this.poiKey = '';
        }
        const wild = obj(snapshot, 'wild');
        const tracks = arr(wild, 'tracks');
        const trackingText = !s.outdoors ? 'TRACKING · Go outdoors to find game.'
            : tracks.length ? `TRACKING · ${tracks.length} trail${tracks.length === 1 ? '' : 's'} found. Follow the ∴ marks; fresh tracks improve a hunt.`
            : bool(wild, 'hunt') ? 'TRACKING · Smell to reveal trails, follow ∴, then HUNT. Sitting is optional.'
            : `TRACKING · ${str(wild, 'huntWhy', 'Find wild ground with game.')}`;
        setText(this.trackingWords, trackingText);
        show(this.trackingHint, s.tracking && !s.worldMap && !s.battle);
        show(this.huntButton, bool(wild, 'hunt'));
        this.story.update();
        this.updateSight();
        this.updateStatus(self);
        this.updateMenu();
        this.updateLook();
        // In a fight the screen is about the fight: what isn't steps aside (styles.css, .fight-mode).
        const fighting = !!s.battle;
        setClass(this.root, 'fight-mode', fighting);
        setIcon(this.keysHelp, NavIcons.help, fighting && s.battle?.observer ? 'WATCHING A FIGHT · ENTER write' : fighting ? FightKeys : MapKeys);
        this.combat.update();
        this.fight.update();
        this.tie.update();
        const activeQuests = this.questTracker.update() + (tut ? 1 : 0);
        setText(this.journalCount, activeQuests ? String(activeQuests) : '');
        const jTip = activeQuests ? `Journal · ${activeQuests} active quest${activeQuests === 1 ? '' : 's'}` : 'Journal & Quests';
        this.journalButton.title = jTip;
        this.journalButton.dataset.tip = jTip;
        setClass(this.journalButton, 'unread', activeQuests > 0);
        this.originIntro.update();
        this.party.update();
        this.place.update();
        this.lodging.update();
        this.stall.update();
        this.project.update();
        this.table.update();
        this.festival.update();
        this.camp.update();
        show(this.devButton, s.hasConsole());
        show(this.tellerButton, str(obj(obj(s.snapshot, 'self'), 'storyteller'), 'state') === 'approved');
        const waiting = s.friendRequestsIn.length + s.circleInvites.length;   // (Friend requests and circle invitations.)
        setText(this.friendsCount, waiting ? String(waiting) : '');
        this.friendsButton.title = waiting ? `Friends · ${waiting} waiting` : 'Friends';
        setClass(this.friendsButton, 'unread', waiting > 0);
        setClass(this.devButton, 'active', s.devConsole);
        this.devConsole.update();
        this.drawMinimap();
        show(this.toast, s.clock < s.toastUntil);
        setText(this.toast, s.toast);
        show(this.fanfare, !!s.fanfare);
        if (s.fanfare) {
            setText(this.fanfareKicker, s.fanfare.kicker);
            setText(this.fanfareTitle, s.fanfare.title);
            setText(this.fanfareText, s.fanfare.text);
        }
        this.dialogs.update();
        this.dialogue.update();
        this.cinematic.update();
        this.stage.update();
        const disc = s.discoveryBanner && s.clock < s.discoveryBanner.until ? s.discoveryBanner : null;
        show(this.discovery, !!disc);
        if (disc) {
            setText(this.discoveryTitle, `${disc.glyph} DISCOVERED · ${disc.name.toUpperCase()}`);
            setText(this.discoverySub, disc.scentSummary ? `On the air: ${disc.scentSummary}` : disc.kind);
        }
    }

    private drawMinimap() {
        const canvas = this.minimap, dpr = window.devicePixelRatio || 1;
        const w = Math.max(1, Math.floor(canvas.clientWidth)), h = Math.max(1, Math.floor(canvas.clientHeight));
        if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
            canvas.width = Math.round(w * dpr);
            canvas.height = Math.round(h * dpr);
        }
        const c = canvas.getContext('2d');
        if (!c) return;
        c.setTransform(dpr, 0, 0, dpr, 0, 0);
        this.mapRenderer.draw(c, this.s, {x: 0, y: 0, w, h}, MapScales[this.s.miniZoom] ?? 1);
    }

    // ------------------------------------------------------------------ Looking with the pointer

    private updateLook() {
        const s = this.s;
        const pointed = s.highlight ? s.entities.get(s.highlight) : undefined;
        const look: Look | null = pointed ? describeWolf(pointed) : lookAt(s, s.hover);
        setText(this.lookWhat, look ? look.what : '');
        setText(this.lookWhy, look ? (look.why ? `  —  ${look.why}` : '') : 'Point at anything on the map to see what it is.');
        // Beside the pointer: after a brief initial hover onto the map, stay continuously visible while moving across
        // tiles and objects (updating text in place) rather than hiding/blinking on every tile boundary or passing object.
        const canTip = !!look && !pointed && !s.hoverHidden && !s.battle && !this.cutscene.open() && s.hoverTooltips && !s.modal && !s.contextTarget;
        if (!canTip) {
            this.tipVisible = false;
            this.lookSince = -1;
            show(this.tooltip, false);
            return;
        }
        if (!this.tipVisible) {
            if (this.lookSince < 0) this.lookSince = s.clock;
            if (s.clock - this.lookSince < 0.12) {
                show(this.tooltip, false);
                return;
            }
            this.tipVisible = true;
        }
        setText(this.tipWhat, look.what);
        setText(this.tipWhy, look.why);
        show(this.tooltip, true);
        const r = this.canvas.getBoundingClientRect();
        const tipW = Math.max(180, this.tooltip.offsetWidth || 240);
        const rawX = r.left + s.hover[0] + 16;
        // Flip tooltip left of the pointer when near the east border so it never bleeds over the right sidebar!
        const x = Math.round(rawX + tipW > r.right - 8
            ? Math.max(r.left + 8, r.left + s.hover[0] - tipW - 14)
            : rawX);
        const y = Math.round(Math.min(r.bottom - 62, r.top + s.hover[1] + 18));
        setStyle(this.tooltip, 'left', `${x}px`);
        setStyle(this.tooltip, 'top', `${y}px`);
    }

    // ------------------------------------------------------------------ Who is in sight

    private updateSight() {
        const s = this.s, me = s.entities.get(s.selfId);
        const others = inSight(s);
        // Each frame only what can change between snapshots: who is in the list, in what order, how far and which way
        // (to the tile), and the rings. What a wolf is (its name, words, gear, face) changes only with a snapshot, or
        // as the paintings and pictures come in: gone through again then, and once a second besides (doc 31: with a
        // market's worth in sight, the whole list each frame showed as jitter).
        const where = (e: EntityView) => {
            if (!me) return '';
            const d = Math.hypot(e.x - me.x, e.y - me.y), angle = Math.atan2(e.y - me.y, e.x - me.x);
            return d < 1.5 ? 'here' : `${Arrows[((Math.round(angle / (Math.PI / 4)) % 8) + 8) % 8]} ${d.toFixed(0)}`;
        };
        const places = others.map(where);
        const exprs = others.map(e => entityExpression(e, s.clock));
        const key = `${others.map((e, i) => `${e.id}:${places[i]}:${exprs[i]}`).join('|')}#${s.highlight}#${s.hoveredEntity}#${s.talkTargets.join(',')}`;
        const fresh = s.snapshot !== this.sightSnapshot || this.portraits.version !== this.sightPortraits || s.clock - this.sightFilled >= 1;
        if (!fresh && key === this.sightKey) return;
        this.sightKey = key;
        if (fresh) {
            this.sightSnapshot = s.snapshot;
            this.sightPortraits = this.portraits.version;
            this.sightFilled = s.clock;
        }
        setText(this.sightCount, others.length ? String(others.length) : '');
        show(this.sightEmpty, !others.length);
        const present = new Set<string>();
        let before: Element | null = this.sightEmpty.nextElementSibling;
        others.forEach((e, i) => {
            present.add(e.id);
            let r = this.rows.get(e.id);
            if (!r) r = this.makeRow(e);
            // Keep the list in order of distance without rebuilding it.
            if (r.row !== before) this.sightList.insertBefore(r.row, before);
            before = r.row.nextElementSibling;
            if (fresh || r.drawn === '' || !r.drawn.endsWith(`"${exprs[i]}"]`)) this.fillRow(r, e);
            setClass(r.row, 'targeted', s.talkTargets.includes(e.id));
            setClass(r.row, 'highlight', s.highlight === e.id || s.hoveredEntity === e.id);
            setText(r.where, places[i]);
        });
        for (const [id, r] of this.rows)
            if (!present.has(id)) {
                r.row.remove();
                this.rows.delete(id);
            }
    }

    /** What a row says of its wolf, from the snapshot: its name and marks, its words, its gear and its face. */
    private fillRow(r: SightRow, e: EntityView) {
        // Known wolves (doc 50): ✎ for a note kept on them; • for a profile changed since one last looked.
        setText(r.name, `${e.name || 'Someone'}${e.nc ? ' ✧' : ''}${e.noted ? ' ✎' : ''}${e.unread ? ' •' : ''}`);
        setTitle(r.name, [e.nc ? 'New to these parts' : '', e.noted ? 'You keep a note on them' : '',
            e.unread ? 'Their profile has changed since you last looked' : ''].filter(Boolean).join(' · '));
        setStyle(r.name, 'color', e.rel === 'chapter' && e.colour ? e.colour
            : css(e.rel === 'party' ? Amber : e.hostile ? HostileRed : e.kind === 'npc' ? Sage : Blue));
        const role = e.kind === 'npc' ? (e.work || 'resident') : 'player';
        // A friend who shares their wolf with you: their handle, subdued, under the name (doc 50).
        setText(r.detail, [upperFirst(role), e.handle ? `friend · ${e.handle}` : '', e.rel === 'party' ? 'your party' : e.rel === 'chapter' ? 'your Chapter' : '', e.hostile ? (e.why ? `hostile · ${e.why}` : 'hostile') : '',
            e.mentor ? (e.mentorFree ? 'mentor · free' : 'mentor') : '', StatusWords[e.rp] ?? '', e.walkup ? 'walk-up friendly' : '',
            e.state && e.state !== 'standing' ? e.state : '', e.beyond ? 'past the seam' : ''].filter(Boolean).join(' · '));
        setTitle(r.row, e.currently ? `Currently: ${e.currently}` : '');
        setClass(r.row, 'hostile', e.hostile);
        const gearKey = JSON.stringify(e.gear);
        if (gearKey !== r.gearKey) {
            r.gearKey = gearKey;
            drawGear(r.gear, e.gear);
            show(r.gear, e.gear.length > 0);
        }
        // The wolf's painted face in its own fur (doc 81), or its uploaded picture: painted again only when the look
        // changes (each look at this size is kept by the painted wolves, so dozens in sight cost one paint each).
        const expr = entityExpression(e, this.s.clock);
        const look = JSON.stringify([e.appearance, e.artwork, !!artCache.get(e.artwork), this.portraits.version, expr]);
        if (r.drawn !== look) {
            const c = r.portrait.getContext('2d');
            if (c) {
                c.clearRect(0, 0, r.portrait.width, r.portrait.height);
                // Nothing for a hunt's game (no appearance) or until the paintings have arrived (the version changes).
                drawPortrait(c, this.portraits, e.appearance, 0, 0, r.portrait.width, r.portrait.height,
                    expr === 'normal' ? e.artwork : undefined, {view: 'face', expression: expr, pad: 0.03});
                r.drawn = look;
            }
        }
    }

    private makeRow(e: EntityView): SightRow {
        const s = this.s;
        const row = el('div', 'sight-row');
        const portrait = el('canvas', 'thumb', row);
        portrait.width = portrait.height = 88;
        const text = el('div', 'sight-text', row);
        const name = el('div', 'sight-name', text);
        const detail = el('div', 'sight-detail', text);
        const gear = gearDoll(row, 'sight-gear');
        const where = el('div', 'sight-where', row);
        row.addEventListener('mouseenter', () => (s.highlight = e.id));
        row.addEventListener('mouseleave', () => {
            if (s.highlight === e.id) s.highlight = '';
        });
        row.addEventListener('mousedown', ev => ev.preventDefault());
        row.title = e.kind === 'npc' ? 'Click to speak to them (or stop); right-click for more' : 'Click for what you can do';
        row.addEventListener('click', ev => s.sightClicked(e.id, [ev.clientX, ev.clientY]));
        row.addEventListener('contextmenu', ev => {
            ev.preventDefault();
            s.openContextAt(e.id, [ev.clientX, ev.clientY]);
        });
        const r: SightRow = {row, portrait, name, detail, where, drawn: '', gear, gearKey: '-'};
        this.rows.set(e.id, r);
        return r;
    }

    // ------------------------------------------------------------------ How the wolf is doing

    private updateStatus(self: ReturnType<typeof obj>) {
        const s = this.s;
        setText(this.who, str(self, 'name', 'Connecting'));
        setText(this.posture, `${postureLabel(self)}${str(self, 'state') ? `  ·  ${str(self, 'state')}` : ''}${restLabel(self)}`);
        const law = lawLabel(self);
        setText(this.law, law);
        show(this.law, !!law);
        const load = readLoad(self);
        const laden = !!load && load.state !== 'comfortable';
        setText(this.load, laden ? `${load.state === 'heavy' ? 'HEAVY LOAD' : 'OVERLOADED'} · ${loadCost(load)}` : '');
        setClass(this.load, 'overloaded', load?.state === 'overloaded');
        this.load.title = laden ? `Carrying ${load.carried.toFixed(1)} of a comfortable ${load.comfortable.toFixed(1)} lb. Open Belongings (I) to see what weighs.` : '';
        show(this.load, laden);
        const pace = s.displayPace(), effective = Math.trunc(boundedNum(self, 'effectivePace', 0, 10));
        const exhausted = bool(self, 'exhausted');
        const stamina = boundedNum(self, 'stamina', 0, 100, 100), rate = boundedNum(self, 'staminaRate', -100, 100);
        const health = boundedNum(self, 'health', 0, 100, 100), downedLeft = num(self, 'downedLeft');
        setText(this.healthLabel, `HEALTH ${Math.round(health)}  ·  ${downedLeft > 0 ? 'DOWN' : health >= 100 ? 'UNHURT' : health > 75 ? 'SCRATCHED'
            : health > 50 ? 'WOUNDED' : health > 25 ? 'BADLY HURT' : 'LIMPING'}`);
        setStyle(this.healthFill, 'width', `${health}%`);
        setClass(this.healthFill, 'low', health <= 25);
        const manaMax = num(self, 'manaMax');
        show(this.manaRow, manaMax > 0);
        if (manaMax > 0) {
            setText(this.manaLabel, `MANA ${Math.floor(num(self, 'mana'))} / ${manaMax}`);
            setStyle(this.manaFill, 'width', `${clamp(num(self, 'mana') / manaMax, 0, 1) * 100}%`);
        }
        setText(this.paceLabel, `PACE · ${paceLabel(pace)} ${pace}/10`);
        setClass(this.paceLabel, 'tired', exhausted);
        setClass(this.paceLabel, 'gold', !exhausted && pace >= 9);
        setText(this.paceNote, s.requestedPace >= 0 && s.clock - s.lastPaceRequest <= 1.5 ? 'REQUESTING…'
            : exhausted ? 'EXHAUSTED · walking' : effective < pace ? 'POSTURE-LIMITED' : 'wheel / PgUp PgDn');
        this.paceSteps.forEach((step, i) => {
            setClass(step, 'on', i <= pace);
            setClass(step, 'current', i === pace);
            setClass(step, 'fast', i >= 9);
        });
        setText(this.staminaLabel, `STAMINA ${stamina.toFixed(0)}%  ·  DEX ${envNumber(self, 'effectiveDexterity', 0, 100,
            envNumber(self, 'dexterity', 0, 100, 0)).toFixed(0)}  ·  TOP ${boundedNum(self, 'topSpeed', 0, 100).toFixed(1)} t/s`);
        setStyle(this.staminaFill, 'width', `${stamina}%`);
        setClass(this.staminaFill, 'draining', rate < -0.01);
        setClass(this.staminaFill, 'tired', exhausted);
        const b = s.battle, me = b && !b.observer ? b.fighters.find(f => f.id === s.selfId) : undefined;
        if (b && me) {
            // In a fight (doc 33): how far a move goes at this pace, what it costs, what comes back next turn.
            setText(this.staminaLabel, `STAMINA ${Math.round(me.stamina >= 0 ? me.stamina : stamina)}  ·  STR ${b.stats?.str ?? '?'}  ·  DEX ${b.stats?.dex ?? '?'}`);
            setText(this.staminaNote, `MOVE ${b.moveRange} TILES AT THIS PACE  ·  ${b.tileStamina > 0 ? `${b.tileStamina.toFixed(1)} STAMINA A TILE` : 'WALKING IS FREE'}` +
                `  ·  +${me.regen} NEXT TURN${b.resting ? ' (RESTING)' : ''}`);
            this.staminaNote.title = 'Pace (the wheel) sets how far a move goes: half at a walk, as far as DEX allows at a trot, half again at ' +
                'a sprint. Faster than a trot costs stamina a tile. Stamina comes back only at the start of each turn (4 + STR ÷ 10, less hurt; ' +
                'twice that after a turn of rest). Bites cost 8, a sword 9 or 10.';
        } else {
            this.staminaNote.title = '';
            setText(this.staminaNote, rate < -0.01 ? `DRAINING ${(-rate).toFixed(1)}/s · ease pace for distance`
                : rate > 0.01 ? (stamina >= 99.95 ? 'FULL' : `RECOVERING +${rate.toFixed(1)}/s`) : 'STEADY · sustainable travel');
        }
    }

    // ------------------------------------------------------------------ The surroundings bar

    /** The time of day and the weather as pictures (their words on the pointer), the kind of day, and the senses. */
    private updateSurroundings() {
        const s = this.s, e = s.environment;
        const calendar = obj(obj(obj(s.snapshot, 'cell'), 'environment'), 'calendar');
        const time = timeOfDay(e.hour, e.phase);
        const moon = str(calendar, 'moonName').toLowerCase();
        const when = [time.words, str(calendar, 'weekday'), str(calendar, 'season').toLowerCase(),
            e.phase === 'night' && moon ? `a ${moon}` : ''].filter(Boolean).join(' · ');
        setIcon(this.timeIcon, TimeIcons[time.icon], when);
        const weather = weatherIcon(e.weather, e.intensity, s.outdoors);
        const light = s.outdoors ? '' : e.illumination < 0.25 ? 'Unlit' : e.glowStrength > 0.05 ? `${upperFirst(e.lightingTone)} light` : '';
        // Hide the bright daytime sun icon whenever rain/storm/snow/overcast obscures the sky (outdoors OR sheltered),
        // so the top bar never shows a contradictory bright sun while rain drums outside; fold time-of-day into its tooltip.
        const sunObscured = e.phase === 'day' && time.icon === 'sun' && e.weather !== 'clear';
        show(this.timeIcon, !sunObscured);
        const weatherTip = [sunObscured ? when : '', weather.words, light].filter(Boolean).join(' · ');
        setIcon(this.weatherIcon, WeatherIcons[weather.icon], weatherTip);
        const day = dayLabel(s.snapshot);
        setText(this.day, day);
        show(this.day, !!day);
        const sense = (which: Sense, value: number, extra = '', alert = false) => {
            const icon = this.senseIcons.get(which)!, level = senseLevel(which, value);
            setIcon(icon, SenseIcons[which][level.level], extra ? `${level.words}\n${extra}` : level.words);
            setClass(icon, 'alert', alert);
        };
        sense('sight', e.sight);
        sense('hearing', e.hearing, s.listening ? 'Actively listening (move to stop)' : s.movementHeard ? 'Unseen pawsteps nearby' : 'Click to listen', s.listening);
        sense('scent', e.scent, s.scenting ? 'Actively scenting (move to stop)' : upperFirst(scentLabel(s.scentCues).replace(/^SCENT · /, '')), s.scenting);
        setClass(this.senseIcons.get('hearing')!, 'active', s.listening);
        setClass(this.senseIcons.get('scent')!, 'active', s.scenting);
    }

    // ------------------------------------------------------------------ The wheel (a right-click, or a row of In Sight)

    private updateMenu() {
        const s = this.s;
        const open = !!s.contextTarget && !s.modal;
        show(this.menu, open);
        if (!open) {
            this.menuKey = '';
            return;
        }
        const ground = s.contextTarget === GroundTarget;
        const entries = wheelEntries(s), inGroup = wheelInGroup(s);
        const key = JSON.stringify([s.contextTarget, s.contextName, s.contextCategory, entries, s.contextPage, s.contextPoint, s.armed,
            window.innerWidth, window.innerHeight]);
        if (key === this.menuKey) return;
        this.menuKey = key;
        this.menu.replaceChildren();
        // Two rings (game/wheel.ts): the kinds of thing to do (Trade, Social, Work...), then the chosen kind's actions.
        // Round the middle, clockwise from the top: half down the right, half up the left, each name reading outward
        // from the ring, so long ones never cross. The digits 1–9 choose too.
        const n = entries.length, right = Math.ceil(n / 2), most = Math.max(right, n - right);
        const radius = Math.max(72, most * (entries.some(e => e.kind === 'group') ? 24 : 19));
        const ring = el('div', `radial-ring${inGroup ? ' inner' : ''}`, this.menu);
        setStyle(ring, 'width', `${radius * 2}px`);
        setStyle(ring, 'height', `${radius * 2}px`);
        // The name in the middle, at most three lines (smaller for a long one, an ellipsis past that); the whole of it
        // in the tooltip. Inside a kind, the kind under it, and a click goes back to the kinds.
        const name = s.contextName || '…';
        const centre = button('', `radial-centre${name.length > 34 ? ' longest' : name.length > 18 ? ' long' : ''}`, this.menu,
            () => s.activate({rect: noRect, action: 'wheel_back', target: ''}));
        el('span', 'radial-name', centre, name);
        const group = inGroup ? WheelGroups.find(g => g.id === s.contextCategory) : undefined;
        if (group) el('span', 'radial-group', centre, `‹ ${group.words}`);
        centre.title = group ? `${name}\nBack to all (Esc)` : `${name}\nClose (Esc)`;
        entries.forEach((entry, i) => {
            const onRight = i < right, k = onRight ? right : n - right, j = onRight ? i : n - 1 - i;
            const spread = Math.min(72, 14 * k), angle = k > 1 ? (-spread + (2 * spread * j) / (k - 1)) * Math.PI / 180 : 0;
            const x = Math.cos(angle) * radius * (onRight ? 1 : -1), y = Math.sin(angle) * radius;
            const action = entry.id, isGroup = entry.kind === 'group';
            const armed = !isGroup && s.armed === `${action}|${s.contextTarget}`;
            const item = button('', `menu-item radial-item ${onRight ? 'east' : 'west'}${isGroup ? ' group' : ''}${armed ? ' armed' : ''}`, this.menu,
                () => s.activate({rect: noRect, action: isGroup ? 'wheel_group' : 'context', target: action}));
            if (i < 9) el('span', 'radial-key', item, String(i + 1));
            // A long one (a piece of work in the keeper's words) on two lines rather than across the page.
            const words = el('span', 'radial-word', item, armed ? 'Attack · sure? (a crime)' : entry.words);
            setClass(item, 'wraps', entry.words.length > 34);
            if (isGroup) el('span', 'radial-hint', words, entry.hint);
            item.dataset[isGroup ? 'group' : 'action'] = action;
            item.dataset.tut = `wheel:${action}`;
            setStyle(item, 'left', `${x.toFixed(1)}px`);
            setStyle(item, 'top', `${y.toFixed(1)}px`);
            if (isGroup) item.title = entry.actions.length > 1 ? `${entry.words}: ${entry.hint}` : entry.hint;
            const command = ground && !isGroup ? Commands.find(c => c.name === action) : undefined;
            if (command) item.title = `/${command.name}${command.key ? ` · ${command.key}` : ''} · ${command.help}`;
        });
        // At the pointer (on the map) or where the row was clicked; the whole wheel kept on screen.
        let x: number, y: number;
        if (s.contextPage) [x, y] = s.contextPage;
        else {
            const r = this.canvas.getBoundingClientRect();
            [x, y] = [r.left + s.contextPoint[0], r.top + s.contextPoint[1]];
        }
        const reach = radius + 170;
        setStyle(this.menu, 'left', `${Math.max(reach, Math.min(window.innerWidth - reach, x))}px`);
        setStyle(this.menu, 'top', `${Math.max(radius + 24, Math.min(window.innerHeight - radius - 24, y))}px`);
    }

    // ------------------------------------------------------------------ Widening the story or the map

    private dragToResize() {
        this.resizer.addEventListener('mousedown', down => {
            down.preventDefault();
            const start = down.clientX, width = this.s.storyWidth;
            const move = (e: MouseEvent) => {
                this.s.storyWidth = Math.round(Math.max(300, Math.min(window.innerWidth * 0.6, width + e.clientX - start)));
            };
            const up = () => {
                window.removeEventListener('mousemove', move);
                window.removeEventListener('mouseup', up);
                try {
                    localStorage.setItem('ratw.storyWidth', String(this.s.storyWidth));
                } catch { /* A private window: the width lasts this visit. */ }
            };
            window.addEventListener('mousemove', move);
            window.addEventListener('mouseup', up);
        });
    }
}
