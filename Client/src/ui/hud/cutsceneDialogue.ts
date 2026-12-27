// Expressive Cutscene Dialogue Popup Window (reusable across starting quests and Story Maker cutscenes).
// Displays a large animated wolf portrait (FaceSlot) that smoothly transitions through inline /emotion tags
// as the line reveals at reading pace, supports no-portrait inner-monologue beats, and offers interactive
// numbered choices or player-paced Continue (Space / Enter / Click).

import {arr, bool, obj, str, type Json} from '../../game/json.ts';
import type {GameState} from '../../game/state.ts';
import {buildExpressionTimeline, expressionSpec, parseExpressionTags, type ExpressionId, type TimedBeat} from '../../game/expressions.ts';
import {FaceSlot} from './dialogue.ts';
import {readAppearance, type Portraits} from '../portrait.ts';
import {button, el, setClass, setText, show} from './dom.ts';

export class CutsceneDialoguePanel {
    readonly root: HTMLElement;
    private s: GameState;
    private card: HTMLElement;
    private portraitCol: HTMLElement;
    private face: FaceSlot;
    private emoBadge: HTMLElement;
    private speakerEl: HTMLElement;
    private lineEl: HTMLElement;
    private choicesEl: HTMLElement;
    private footEl: HTMLElement;
    private continueBtn: HTMLButtonElement;

    private activeKey = '';
    private fullText = '';
    private revealedChars = 0;
    private startedAt = 0;
    private timings: TimedBeat[] = [];
    private currentEmotion: ExpressionId = 'normal';
    private choiceCount = 0;
    private isOpen = false;

    constructor(parent: HTMLElement, state: GameState, portraits: Portraits) {
        this.s = state;
        this.root = el('div', 'cutscene-popup-wrap', parent);
        this.card = el('section', 'cutscene-popup', this.root);
        this.portraitCol = el('div', 'cutscene-portrait-col', this.card);
        this.face = new FaceSlot(this.portraitCol, portraits, 'cutscene-face');
        this.emoBadge = el('div', 'cutscene-emo-badge', this.portraitCol);

        const body = el('div', 'cutscene-body', this.card);
        const head = el('div', 'cutscene-head', body);
        this.speakerEl = el('div', 'cutscene-speaker', head);
        this.lineEl = el('p', 'cutscene-line', body);
        this.choicesEl = el('div', 'cutscene-choices', body);
        this.footEl = el('div', 'cutscene-foot', body);
        this.continueBtn = button('Continue  ▸', 'cutscene-continue', this.footEl, () => this.advance());
        this.continueBtn.title = 'Continue (Space / Enter)';

        this.card.addEventListener('click', e => {
            if ((e.target as HTMLElement | null)?.closest('button')) return;
            if (!this.isRevealed()) {
                this.revealAll();
            } else if (this.choiceCount === 0) {
                this.advance();
            }
        });
        show(this.root, false);
    }

    open(): boolean {
        return this.isOpen;
    }

    /** Handles keyboard navigation (Space/Enter to advance, 1-9 to pick choices) when popup is active. */
    handleKey(code: string): boolean {
        if (!this.isOpen) return false;
        if (code === 'Space' || code === 'Enter' || code === 'NumpadEnter') {
            if (!this.isRevealed()) {
                this.revealAll();
                return true;
            }
            if (this.choiceCount === 0) {
                this.advance();
                return true;
            }
            return true;
        }
        if (this.choiceCount > 0) {
            const m = /^(?:Digit|Numpad)([1-9])$/.exec(code);
            const idx = m ? +m[1] - 1 : -1;
            if (idx >= 0 && idx < this.choiceCount) {
                this.s.send({type: 'tutorial_reply', index: idx});
                return true;
            }
        }
        return false;
    }

    update(nowMs: number) {
        const s = this.s;
        const self = obj(s.snapshot, 'self');
        const tut = obj(self, 'tutorial');
        const cut = obj(tut, 'cutscene');
        if (!cut || s.worldMap || s.battle) {
            if (this.isOpen) {
                this.isOpen = false;
                this.activeKey = '';
                show(this.root, false);
            }
            return;
        }

        this.isOpen = true;
        show(this.root, true);

        const id = str(cut, 'id');
        const speaker = str(cut, 'speaker');
        const speakerId = str(cut, 'speakerId');
        const rawText = str(cut, 'text');
        const noPortrait = bool(cut, 'noPortrait');
        const choices = arr(cut, 'choices').filter((x): x is string => typeof x === 'string' && x.length > 0);
        const key = `${id}|${speaker}|${rawText}|${noPortrait}|${choices.join('\0')}`;

        if (key !== this.activeKey) {
            this.activeKey = key;
            const parsed = parseExpressionTags(rawText);
            this.fullText = parsed.text || rawText;
            this.timings = buildExpressionTimeline(this.fullText, parsed.beats).beats;
            this.startedAt = nowMs;
            this.revealedChars = 0;
            this.choiceCount = choices.length;

            // Resolve speaker appearance (validated explicit look -> live visible entity -> player's own portrait).
            const explicitLook = obj(cut, 'appearance');
            let look: Json | null = readAppearance(explicitLook) ? explicitLook : null;
            if (!look && speakerId) {
                if (speakerId === s.selfId) look = s.portraitAppearance();
                else look = s.entities.get(speakerId)?.appearance ?? null;
            }
            if (!look && speaker && speaker.toLowerCase() === str(self, 'name').toLowerCase()) {
                look = s.portraitAppearance();
            }

            setClass(this.card, 'no-portrait', noPortrait);
            show(this.portraitCol, !noPortrait);
            if (!noPortrait) {
                this.face.setLook(look);
                const firstEmo: ExpressionId = this.timings[0]?.emotion ?? 'normal';
                this.setEmotion(firstEmo, false);
            }

            setText(this.speakerEl, speaker ? `${speaker.toUpperCase()} ⚑` : '');
            show(this.speakerEl, !!speaker);

            this.choicesEl.replaceChildren();
            choices.forEach((line, idx) => {
                const btn = button('', 'cutscene-choice', this.choicesEl, () => {
                    this.s.send({type: 'tutorial_reply', index: idx});
                });
                el('span', 'cutscene-choice-num', btn, String(idx + 1));
                el('span', 'cutscene-choice-text', btn, line);
            });
            show(this.choicesEl, choices.length > 0);
            show(this.footEl, choices.length === 0);
            setText(this.lineEl, '');
            this.card.classList.remove('beat-pulse');
            void this.card.offsetWidth;
            this.card.classList.add('beat-pulse');
        }

        // Advance smooth typewriter reveal (~42 chars/sec — natural, readable, lets portrait expressions shine).
        const elapsed = Math.max(0, nowMs - this.startedAt);
        const targetChars = s.reducedMotion
            ? this.fullText.length
            : Math.min(this.fullText.length, Math.max(1, Math.floor(elapsed / 24)));
        if (targetChars !== this.revealedChars) {
            this.revealedChars = targetChars;
            setText(this.lineEl, this.fullText.slice(0, this.revealedChars));
        }

        // Update animated expression transitions along the reading-pace beat timeline!
        if (!noPortrait) {
            const elapsedSec = elapsed / 1000;
            let activeEmo: ExpressionId = this.timings[0]?.emotion ?? 'normal';
            for (const beat of this.timings) {
                if (elapsedSec >= beat.at) activeEmo = beat.emotion;
            }
            if (activeEmo !== this.currentEmotion) this.setEmotion(activeEmo, true);
            const talking = !this.isRevealed();
            this.face.setState({
                activity: talking ? 'talking' : 'idle',
                mood: activeEmo,
                since: this.startedAt / 1000,
                speaking: talking,
            });
            this.face.tick(nowMs / 1000, s.reducedMotion);
        }

        setClass(this.continueBtn, 'ready', this.isRevealed());
    }

    private isRevealed(): boolean {
        return this.revealedChars >= this.fullText.length;
    }

    private revealAll() {
        this.revealedChars = this.fullText.length;
        setText(this.lineEl, this.fullText);
        if (this.timings.length > 0) {
            this.setEmotion(this.timings[this.timings.length - 1].emotion, true);
        }
    }

    private advance() {
        if (!this.isRevealed()) {
            this.revealAll();
            return;
        }
        this.s.send({type: 'tutorial_reply', index: -1});
    }

    private setEmotion(emo: ExpressionId, animate: boolean) {
        this.currentEmotion = emo;
        this.face.setExpression(emo);
        setText(this.emoBadge, expressionSpec(emo).label.toUpperCase());
        if (animate) {
            this.portraitCol.classList.remove('emo-shift');
            void this.portraitCol.offsetWidth;
            this.portraitCol.classList.add('emo-shift');
        }
    }
}
