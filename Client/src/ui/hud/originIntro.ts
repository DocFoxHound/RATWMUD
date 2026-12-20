// Scripted multi-beat opening welcome sequence for a fresh wolf arriving with a starting origin:
// anchors the player in their starting quarter (e.g., Ridgemere's Sump), plays through local
// atmosphere & an opening NPC/world encounter beat, and hands them straight into their first objective.
import type {GameState, OriginIntro} from '../../game/state.ts';
import {button, el, setText, show} from './dom.ts';

export class OriginIntroPanel {
    private root: HTMLElement;
    private pips: HTMLElement;
    private kicker: HTMLElement;
    private title: HTMLElement;
    private speaker: HTMLElement;
    private body: HTMLElement;
    private questBox: HTMLElement;
    private questTitle: HTMLElement;
    private questObjective: HTMLElement;
    private actions: HTMLElement;
    private key = '';

    constructor(parent: HTMLElement, private s: GameState) {
        this.root = el('div', 'origin-intro', parent);
        const card = el('div', 'origin-intro-card', this.root);
        const top = el('div', 'origin-intro-top', card);
        this.kicker = el('div', 'origin-intro-kicker', top);
        this.pips = el('div', 'origin-intro-pips', top);
        this.title = el('h2', 'origin-intro-title', card);
        this.speaker = el('div', 'origin-intro-speaker', card);
        this.body = el('p', 'origin-intro-text', card);
        this.questBox = el('div', 'origin-intro-quest', card);
        el('div', 'origin-intro-quest-label', this.questBox, 'OPENING QUEST · ACTIVE IN YOUR QUEST TRACKER');
        this.questTitle = el('div', 'origin-intro-quest-title', this.questBox);
        this.questObjective = el('div', 'origin-intro-quest-obj', this.questBox);
        this.actions = el('div', 'origin-intro-actions', card);
        show(this.root, false);

        window.addEventListener('keydown', e => {
            const intro = this.s.originIntro;
            if (!intro) return;
            const tag = (document.activeElement?.tagName ?? '').toLowerCase();
            if (tag === 'input' || tag === 'textarea') return;
            if (e.key === 'Escape') {
                e.preventDefault();
                this.finish(intro, false);
            } else if (e.key === 'Enter' || e.key === ' ') {
                e.preventDefault();
                this.advance(intro);
            }
        });
    }

    private advance(intro: OriginIntro) {
        if (intro.step + 1 < intro.beats.length) {
            intro.step += 1;
            this.update();
            return;
        }
        this.finish(intro, Boolean(intro.firstAction));
    }

    private finish(intro: OriginIntro, runFirstAction: boolean) {
        this.s.originIntro = null;
        if (runFirstAction && intro.firstAction) this.s.sendAction(intro.firstAction);
        this.update();
    }

    update() {
        const intro = this.s.originIntro;
        show(this.root, !!intro);
        if (!intro) {
            this.key = '';
            return;
        }
        const total = Math.max(1, intro.beats.length);
        const step = Math.max(0, Math.min(total - 1, intro.step));
        const key = `${intro.origin}|${step}|${total}`;
        if (key === this.key) return;
        this.key = key;

        const beat = intro.beats[step] ?? {kicker: intro.region, speaker: '', text: intro.firstObjective};
        const last = step === total - 1;
        setText(this.kicker, beat.kicker || intro.region || intro.name);
        setText(this.title, step === 0 ? intro.name : last ? intro.questTitle : intro.name);
        setText(this.speaker, beat.speaker ? `${beat.speaker} speaks:` : '');
        show(this.speaker, !!beat.speaker);
        setText(this.body, beat.text);

        this.pips.replaceChildren();
        for (let i = 0; i < total; ++i) {
            const pip = el('span', `origin-intro-pip${i === step ? ' active' : i < step ? ' done' : ''}`, this.pips);
            pip.title = `Scene ${i + 1} of ${total}`;
        }

        show(this.questBox, last);
        if (last) {
            setText(this.questTitle, `◇ ${intro.questTitle}`);
            setText(this.questObjective, `◆ ${intro.firstObjective}`);
        }

        this.actions.replaceChildren();
        if (!last) {
            button('Skip Intro', 'origin-intro-skip', this.actions, () => this.finish(intro, false));
            button('Continue →', 'origin-intro-next', this.actions, () => this.advance(intro));
        } else {
            if (intro.firstAction) {
                button('Step Into the World', 'origin-intro-skip', this.actions, () => this.finish(intro, false));
                button(intro.firstActionLabel || 'Begin Quest', 'origin-intro-next', this.actions, () => this.finish(intro, true));
            } else {
                button(intro.firstActionLabel || 'Begin Journey', 'origin-intro-next', this.actions, () => this.finish(intro, false));
            }
        }
    }
}
