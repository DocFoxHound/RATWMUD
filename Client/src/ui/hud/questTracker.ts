// Always-visible, collapsible Active Quests tracker in the HUD right sidebar:
// surfaces every active/ready/offered quest from snapshot.self.journal (plus an immediate
// bootstrap card while a fresh character's opening quest is starting) so players always know
// what quest they are on and what their next step is without digging into the Journal modal.
import {arr, bool, isObject, num, obj, str, type Json} from '../../game/json.ts';
import {questButtons, questMessage, questStatus} from '../../game/quests.ts';
import type {GameState} from '../../game/state.ts';
import {ask} from '../dialog.ts';
import {button, el, setText, show} from './dom.ts';

export interface TrackedObjective {
    text: string;
    done: boolean;
    later: boolean;
}

export interface TrackedQuest {
    storylineId: string;
    questId: string;
    title: string;
    status: string;
    statusLabel: string;
    objectives: TrackedObjective[];
    raw?: Json;
}

const ACTIVE_STATES = new Set(['active', 'ready', 'offered']);

/** Extracts active, ready, and offered quests from snapshot.self.journal (and falls back to a fresh
 *  character's pending origin quest during the 1-2s before story_runner ticks its first quest.start). */
export function activeTrackedQuests(journal: unknown, pendingOrigin?: {origin: string; title: string; objective: string} | null): TrackedQuest[] {
    const out: TrackedQuest[] = [];
    for (const story of Array.isArray(journal) ? journal.filter(isObject) : []) {
        const storyId = str(story, 'id');
        for (const q of arr(story, 'quests').filter(isObject)) {
            const status = str(q, 'status');
            if (!ACTIVE_STATES.has(status)) continue;
            const objectives: TrackedObjective[] = [];
            for (const o of arr(q, 'objectives').filter(isObject)) {
                if (bool(o, 'failed')) continue;
                const done = bool(o, 'done');
                const later = !done && o.open === false;
                const goal = num(o, 'goal', 1);
                const count = goal > 1 && !done ? ` (${Math.min(num(o, 'amount'), goal)}/${goal})` : '';
                objectives.push({text: `${str(o, 'label')}${count}`, done, later});
            }
            if (!objectives.length && str(q, 'summary')) {
                objectives.push({text: str(q, 'summary'), done: false, later: false});
            }
            out.push({
                storylineId: storyId,
                questId: str(q, 'id'),
                title: str(q, 'title', str(story, 'title', 'Quest')),
                status,
                statusLabel: questStatus(q),
                objectives,
                raw: q,
            });
        }
    }
    if (!out.length && pendingOrigin && pendingOrigin.title) {
        out.push({
            storylineId: '',
            questId: `pending:${pendingOrigin.origin}`,
            title: pendingOrigin.title,
            status: 'active',
            statusLabel: 'Opening Quest',
            objectives: pendingOrigin.objective ? [{text: pendingOrigin.objective, done: false, later: false}] : [],
        });
    }
    return out;
}

export class QuestTrackerPanel {
    private root: HTMLElement;
    private toggleBtn: HTMLButtonElement;
    private countEl: HTMLElement;
    private body: HTMLElement;
    private collapsed = false;
    private key = '';

    constructor(parent: HTMLElement, private s: GameState) {
        this.root = el('section', 'panel quest-tracker', parent);
        const head = el('div', 'panel-head quest-tracker-head', this.root);
        const left = el('div', 'quest-tracker-left', head);
        this.toggleBtn = button('▾', 'quest-tracker-toggle', left, () => {
            this.collapsed = !this.collapsed;
            this.key = '';
            this.update();
        });
        this.toggleBtn.title = 'Collapse or expand Active Quests';
        el('span', 'label gold', left, 'ACTIVE QUESTS');
        this.countEl = el('span', 'label muted', left);
        const openBtn = button('JOURNAL', 'quest-tracker-journal', head, () => this.s.send({type: 'journal'}));
        openBtn.title = 'Open full Quest Journal';
        this.body = el('div', 'quest-tracker-body', this.root);
        show(this.root, false);
    }

    update(): number {
        const journal = obj(this.s.snapshot, 'self')?.journal;
        const quests = activeTrackedQuests(journal, this.s.pendingOriginQuest);
        show(this.root, quests.length > 0);
        if (!quests.length) {
            this.key = '';
            return 0;
        }
        const key = JSON.stringify([
            this.collapsed,
            quests.map(q => [q.storylineId, q.questId, q.title, q.status, q.statusLabel, q.objectives]),
        ]);
        if (key === this.key) return quests.length;
        this.key = key;

        setText(this.toggleBtn, this.collapsed ? '▸' : '▾');
        setText(this.countEl, String(quests.length));
        show(this.body, !this.collapsed);
        if (this.collapsed) return quests.length;

        this.body.replaceChildren();
        for (const q of quests.slice(0, 4)) {
            const card = el('div', `qt-card ${q.status}`, this.body);
            const titleRow = el('div', 'qt-title-row', card);
            el('span', 'qt-title', titleRow, `◇ ${q.title}`);
            el('span', 'qt-status', titleRow, q.statusLabel);

            // Show current open objective(s) first, then recently completed ones (compact).
            const open = q.objectives.filter(o => !o.done && !o.later);
            const done = q.objectives.filter(o => o.done);
            const shown = [...open.slice(0, 2), ...done.slice(-1)];
            for (const o of shown) {
                el('div', `qt-obj ${o.done ? 'done' : 'open'}`, card, `${o.done ? '✓' : '◆'} ${o.text}`);
            }

            if (q.raw && q.storylineId) {
                const btns = questButtons(q.raw).filter(b => b.verb === 'quest_accept' || b.verb === 'quest_decline');
                if (btns.length) {
                    const row = el('div', 'qt-actions', card);
                    for (const b of btns) {
                        button(b.label, 'small', row, async () => {
                            if (!b.confirm || await ask(b.confirm)) this.s.send(questMessage(q.storylineId, q.questId, b.verb));
                        });
                    }
                }
            }
        }
        if (quests.length > 4) {
            el('div', 'muted small qt-more', this.body, `+ ${quests.length - 4} more in Journal`);
        }
        return quests.length;
    }
}
