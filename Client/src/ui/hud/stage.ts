// The Scene Stage (collapsible visual-novel portrait strip at the bottom of the map):
// displays the active wolves in your current RP scene (or recent nearby speakers) at a generous ~100px portrait
// size so painted expressions read clearly while you watch the map and chat. Automatically hides during combat,
// NPC dialogue trees, or cinematics, and can be collapsed to a thin pill at any time.
import {css} from '../color.ts';
import {speakingColor} from '../theme.ts';
import {drawPortrait, type Portraits} from '../portrait.ts';
import {arr, isObject, obj} from '../../game/json.ts';
import {entityExpression, type EntityView, type GameState} from '../../game/state.ts';
import {expressionSpec, type ExpressionId} from '../../game/expressions.ts';
import {button, el, setClass, setStyle, setText, show} from './dom.ts';

const MaxCast = 5;
const RecentSpeakWindow = 120;      // Seconds a nearby speaker stays on the stage after speaking.

interface StageActor {
    id: string;
    name: string;
    view: EntityView;
    speaking: boolean;
    expr: ExpressionId;
}

interface StageCardDom {
    root: HTMLElement;
    canvas: HTMLCanvasElement;
    name: HTMLElement;
    badge: HTMLElement;
    drawn: string;
    lastExpr: ExpressionId;
}

export class SceneStage {
    readonly root: HTMLElement;
    private bar: HTMLElement;
    private toggle: HTMLButtonElement;
    private title: HTMLElement;
    private cast: HTMLElement;
    private cards = new Map<string, StageCardDom>();
    private orderKey = '';
    private s: GameState;
    private portraits: Portraits;

    constructor(parent: HTMLElement, state: GameState, portraits: Portraits) {
        this.s = state;
        this.portraits = portraits;
        this.root = el('section', 'scene-stage', parent);
        this.root.setAttribute('aria-label', 'Scene stage');
        this.bar = el('div', 'stage-bar', this.root);
        this.title = el('span', 'label gold stage-title', this.bar, 'SCENE STAGE');
        this.toggle = button('HIDE', 'small stage-toggle', this.bar, () => {
            this.s.stageCollapsed = !this.s.stageCollapsed;
            try { localStorage.setItem('ratw.stage.collapsed', this.s.stageCollapsed ? '1' : '0'); } catch { /* ignore */ }
            this.update();
        });
        this.cast = el('div', 'stage-cast', this.root);
        try {
            this.s.stageCollapsed = localStorage.getItem('ratw.stage.collapsed') === '1';
        } catch { /* ignore */ }
        show(this.root, false);
    }

    /** Gather wolves currently in our active scene or who spoke/emoted nearby recently. */
    private actors(): StageActor[] {
        const s = this.s;
        if (s.battle || s.dialogue || s.cinematic.current || s.worldMap || obj(obj(s.snapshot, 'self'), 'tutorial')) return [];

        // Check active RP scene members from snapshot.self.social
        const social = obj(obj(s.snapshot, 'self'), 'social');
        const sceneList = arr(social, 'scenes').filter(isObject);
        const scenes = sceneList.length ? sceneList : [obj(social, 'scene')].filter(isObject);
        const sceneNames = new Set<string>();
        for (const sc of scenes) {
            for (const who of arr(sc, 'with')) if (typeof who === 'string') sceneNames.add(who.toLowerCase());
        }
        const inScene = scenes.length > 0;

        const picked: EntityView[] = [];
        const seen = new Set<string>();
        const add = (v: EntityView | undefined) => {
            if (!v || seen.has(v.id) || !v.appearance) return;
            seen.add(v.id);
            picked.push(v);
        };

        // Always include wolves who recently spoke or emoted nearby, plus active scene partners, plus self when others are present.
        const candidates = [...s.entities.values()]
            .filter(v => !v.self && !!v.appearance)
            .filter(v => {
                const recentSpeech = v.spokenAt > 0 && s.clock - v.spokenAt < RecentSpeakWindow;
                const activeExpr = entityExpression(v, s.clock) !== 'normal';
                const inMyScene = inScene && sceneNames.has(v.name.toLowerCase());
                const targeted = s.talkTargets.includes(v.id);
                return recentSpeech || activeExpr || inMyScene || targeted;
            })
            .sort((a, b) => (b.spokenAt || 0) - (a.spokenAt || 0));

        for (const v of candidates) {
            if (picked.length >= MaxCast - 1) break;
            add(v);
        }

        // Show self alongside partners (or solo if self is actively emoting/speaking right now).
        const selfView = s.entities.get(s.selfId);
        const selfActive = selfView && (
            (selfView.spokenAt > 0 && s.clock - selfView.spokenAt < 18) ||
            entityExpression(selfView, s.clock) !== 'normal'
        );
        if (picked.length > 0 || selfActive) {
            if (selfView) {
                seen.add(selfView.id);
                picked.unshift(selfView);
            }
        }
        if (picked.length === 0) return [];

        return picked.slice(0, MaxCast).map(view => {
            const expr = entityExpression(view, s.clock);
            const speaking = (!!view.said && (view.saidUntil ?? 0) > s.clock) || expr !== 'normal' || view.typing;
            return {id: view.id, name: view.name || 'Wolf', view, speaking, expr};
        });
    }

    update() {
        const list = this.actors();
        const visible = list.length > 0;
        show(this.root, visible);
        if (!visible) return;

        const collapsed = this.s.stageCollapsed;
        setClass(this.root, 'collapsed', collapsed);
        setText(this.toggle, collapsed ? `STAGE (${list.length})` : 'HIDE');
        setText(this.title, collapsed ? '' : `SCENE STAGE · ${list.length} ${list.length === 1 ? 'WOLF' : 'WOLVES'}`);
        show(this.cast, !collapsed);
        if (collapsed) return;

        const order = list.map(a => a.id).join(',');
        if (order !== this.orderKey) {
            this.orderKey = order;
            const keep = new Set(list.map(a => a.id));
            for (const [id, card] of this.cards) {
                if (!keep.has(id)) {
                    card.root.remove();
                    this.cards.delete(id);
                }
            }
            for (const actor of list) {
                let card = this.cards.get(actor.id);
                if (!card) {
                    const root = el('div', 'stage-card');
                    const canvas = el('canvas', 'stage-face', root);
                    canvas.width = 200;
                    canvas.height = 208;
                    const name = el('div', 'stage-name', root);
                    const badge = el('div', 'stage-expr', root);
                    card = {root, canvas, name, badge, drawn: '', lastExpr: 'normal'};
                    this.cards.set(actor.id, card);
                }
                this.cast.append(card.root);
            }
        }

        for (const actor of list) {
            const card = this.cards.get(actor.id);
            if (!card) continue;
            const color = css(speakingColor(actor.view.color));
            setStyle(card.root, '--voice', color);
            setClass(card.root, 'speaking', actor.speaking);
            setClass(card.root, 'typing', actor.view.typing && !actor.speaking);
            setClass(card.root, 'self', actor.view.self);
            setText(card.name, actor.view.self ? `${actor.name} (you)` : actor.name);
            setText(card.badge, actor.expr !== 'normal' ? expressionSpec(actor.expr).label : actor.view.typing ? 'writing…' : '');
            show(card.badge, actor.expr !== 'normal' || actor.view.typing);

            const key = JSON.stringify([actor.view.appearance, actor.view.artwork, actor.expr, this.portraits.version]);
            if (key !== card.drawn) {
                const c = card.canvas.getContext('2d');
                if (c) {
                    c.clearRect(0, 0, card.canvas.width, card.canvas.height);
                    drawPortrait(c, this.portraits, actor.view.appearance, 0, 0, card.canvas.width, card.canvas.height,
                        actor.expr === 'normal' ? (actor.view.artwork || undefined) : undefined,
                        {view: 'face', expression: actor.expr, pad: 0.03});
                }
                if (card.lastExpr !== actor.expr && !this.s.reducedMotion) {
                    card.root.classList.remove('emo-shift');
                    void card.root.offsetWidth;
                    card.root.classList.add('emo-shift');
                }
                card.lastExpr = actor.expr;
                card.drawn = key;
            }
        }
    }
}
