// Interactive scripted multi-beat opening sequence for a fresh wolf arriving with a starting origin:
// freezes player movement cleanly during the scene, presents local atmosphere and interactive dialogue
// choices with immediate NPC/world reactions, shows the wolf's non-weapon starting kit and tier-tailored
// tutorial guide (full hands-on gameplay for Normal wolves; ability & role mastery for Gifted/Quickened),
// and hands them straight into their first live objective.
import type {GameState, OriginIntro} from '../../game/state.ts';
import {button, el, setText, show} from './dom.ts';

export class OriginIntroPanel {
    private root: HTMLElement;
    private pips: HTMLElement;
    private kicker: HTMLElement;
    private freezePill: HTMLElement;
    private title: HTMLElement;
    private speaker: HTMLElement;
    private body: HTMLElement;
    private choicesBox: HTMLElement;
    private replyBox: HTMLElement;
    private replySpeaker: HTMLElement;
    private replyText: HTMLElement;
    private kitBox: HTMLElement;
    private kitList: HTMLElement;
    private lessonsBox: HTMLElement;
    private lessonsLabel: HTMLElement;
    private lessonsList: HTMLElement;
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
        const topRight = el('div', 'origin-intro-top-right', top);
        this.freezePill = el('span', 'origin-intro-freeze', topRight, 'SCENE · MOVEMENT PAUSED');
        this.pips = el('div', 'origin-intro-pips', topRight);
        this.title = el('h2', 'origin-intro-title', card);
        this.speaker = el('div', 'origin-intro-speaker', card);
        this.body = el('p', 'origin-intro-text', card);

        this.choicesBox = el('div', 'origin-intro-choices', card);
        this.replyBox = el('div', 'origin-intro-reply', card);
        this.replySpeaker = el('div', 'origin-intro-speaker', this.replyBox);
        this.replyText = el('p', 'origin-intro-reply-text', this.replyBox);

        this.questBox = el('div', 'origin-intro-quest', card);
        el('div', 'origin-intro-quest-label', this.questBox, 'OPENING QUEST · ACTIVE IN YOUR QUEST TRACKER');
        this.questTitle = el('div', 'origin-intro-quest-title', this.questBox);
        this.questObjective = el('div', 'origin-intro-quest-obj', this.questBox);

        this.kitBox = el('div', 'origin-intro-kit', card);
        el('div', 'origin-intro-quest-label', this.kitBox, 'STARTING KIT EQUIPPED & PACKED (NO WEAPONS)');
        this.kitList = el('div', 'origin-intro-kit-list', this.kitBox);

        this.lessonsBox = el('div', 'origin-intro-lessons', card);
        this.lessonsLabel = el('div', 'origin-intro-quest-label', this.lessonsBox);
        this.lessonsList = el('ul', 'origin-intro-lessons-list', this.lessonsBox);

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
                const beat = intro.beats[intro.step];
                const needsChoice = Boolean(beat?.choices?.length && intro.chosen[intro.step] === undefined);
                if (needsChoice) return;
                e.preventDefault();
                this.advance(intro);
            }
        });
    }

    private advance(intro: OriginIntro) {
        if (intro.step + 1 < intro.beats.length) {
            intro.step += 1;
            this.s.onCue?.('uiClick');
            this.update();
            return;
        }
        this.finish(intro, Boolean(intro.firstAction));
    }

    private finish(intro: OriginIntro, runFirstAction: boolean, openModal = '') {
        this.s.originIntro = null;
        this.s.onCue?.('uiClose');
        if (openModal) this.s.modal = openModal;
        else if (runFirstAction && intro.firstAction) this.s.sendAction(intro.firstAction);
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
        const chosenIdx = intro.chosen[step];
        const key = `${intro.origin}|${step}|${total}|${chosenIdx ?? -1}`;
        if (key === this.key) return;
        this.key = key;

        const beat = intro.beats[step] ?? {kicker: intro.region, speaker: '', text: intro.firstObjective};
        const last = step === total - 1;
        const choices = beat.choices ?? [];
        const picked = chosenIdx !== undefined ? choices[chosenIdx] : undefined;

        setText(this.kicker, beat.kicker || intro.region || intro.name);
        setText(this.freezePill, 'SCENE · MOVEMENT PAUSED');
        setText(this.title, step === 0 ? intro.name : last ? intro.questTitle : intro.name);
        setText(this.speaker, beat.speaker ? `${beat.speaker} speaks:` : '');
        show(this.speaker, !!beat.speaker);
        setText(this.body, beat.text);

        this.pips.replaceChildren();
        for (let i = 0; i < total; ++i) {
            const pip = el('span', `origin-intro-pip${i === step ? ' active' : i < step ? ' done' : ''}`, this.pips);
            pip.title = `Scene ${i + 1} of ${total}`;
        }

        // Interactive dialogue choices on beats that offer them
        show(this.choicesBox, choices.length > 0 && !picked);
        this.choicesBox.replaceChildren();
        if (choices.length > 0 && !picked) {
            el('div', 'origin-intro-quest-label', this.choicesBox, 'CHOOSE YOUR RESPONSE');
            choices.forEach((ch, idx) => {
                button(ch.label, 'origin-intro-choice', this.choicesBox, () => {
                    intro.chosen[step] = idx;
                    this.s.onCue?.('questStep');
                    this.update();
                });
            });
        }

        // Immediate tailored NPC/world reply after a choice is picked
        show(this.replyBox, !!picked);
        if (picked) {
            setText(this.replySpeaker, picked.replySpeaker ? `${picked.replySpeaker}:` : '');
            show(this.replySpeaker, !!picked.replySpeaker);
            setText(this.replyText, picked.replyText);
        }

        show(this.questBox, last);
        if (last) {
            setText(this.questTitle, `◇ ${intro.questTitle}`);
            setText(this.questObjective, `◆ ${intro.firstObjective}`);
        }

        show(this.kitBox, last && intro.starterKit.length > 0);
        this.kitList.replaceChildren();
        if (last && intro.starterKit.length > 0) {
            for (const item of intro.starterKit) {
                el('span', 'origin-intro-kit-pill', this.kitList, item);
            }
        }

        show(this.lessonsBox, last && intro.lessons.length > 0);
        this.lessonsList.replaceChildren();
        if (last && intro.lessons.length > 0) {
            const heading = intro.tier === 'normal'
                ? 'SURVIVAL & GAMEPLAY PRIMER (SCENT · EQUIPMENT · FOOD & REST · DIALOGUE · COMBAT)'
                : intro.tier === 'gifted'
                    ? 'GIFTED MASTERY BRIEFING'
                    : intro.warden
                        ? 'WARDEN ORDER FIELD BRIEFING'
                        : 'UNBOUND MAVERICK SURVIVAL BRIEFING';
            setText(this.lessonsLabel, heading);
            for (const lesson of intro.lessons) {
                el('li', 'origin-intro-lesson', this.lessonsList, lesson);
            }
        }

        this.actions.replaceChildren();
        const awaitingChoice = choices.length > 0 && !picked;
        if (!last) {
            button('Skip Intro', 'origin-intro-skip', this.actions, () => this.finish(intro, false));
            const nextBtn = button(awaitingChoice ? 'Choose a response above' : 'Continue →', 'origin-intro-next', this.actions, () => this.advance(intro));
            nextBtn.disabled = awaitingChoice;
        } else {
            if (intro.tier === 'normal') {
                button('Open Equipment & Loadout', 'origin-intro-skip', this.actions, () => this.finish(intro, false, 'status'));
            }
            if (intro.firstAction) {
                button('Step Into the World', 'origin-intro-skip', this.actions, () => this.finish(intro, false));
                button(intro.firstActionLabel || 'Begin Quest', 'origin-intro-next', this.actions, () => this.finish(intro, true));
            } else {
                button(intro.firstActionLabel || 'Begin Journey', 'origin-intro-next', this.actions, () => this.finish(intro, false));
            }
        }
    }
}
