// The archive and the journal (Docs/Design/54-gathering-places.md, 7). The sorting sheet: six records to put in order
// by their clues (▲ ▼ to move one), handed in for the keeper to check (the page never knows the answer). The journal:
// the lore read at archives, the bestiary, the herbarium and the places been.
import {arr, bool, isObject, num, obj, str, type Json} from '../../game/json.ts';
import type {GameState} from '../../game/state.ts';
import {button, el} from './dom.ts';
import {ask} from '../dialog.ts';
import {noteLines, questButtons, questLines, questMessage, questStatus, trackerRows} from '../../game/quests.ts';

/** Moves the record at `i` one place up (-1) or down (+1); the same order if it can't. */
export function moveRecord(order: readonly string[], i: number, by: -1 | 1): string[] {
    const out = [...order];
    const j = i + by;
    if (i < 0 || i >= out.length || j < 0 || j >= out.length) return out;
    [out[i], out[j]] = [out[j], out[i]];
    return out;
}

let shownTask: Json | null = null;
let order: string[] = [];

export function renderArchive(panel: HTMLElement, s: GameState) {
    const task = s.archiveTask;
    el('div', 'label gold', panel, 'ARCHIVE WORK');
    el('h1', '', panel, 'Records to sort');
    if (!task) {
        el('p', 'muted', panel, 'Ask a keeper of records for work.');
        return;
    }
    const records = arr(task, 'records').filter(isObject);
    if (task !== shownTask) {
        shownTask = task;
        order = records.map(r => str(r, 'id'));
    }
    const words = new Map(records.map(r => [str(r, 'id'), str(r, 'text')]));
    el('p', '', panel, `${str(task, 'rule')} (${num(task, 'tries', 3)} ${num(task, 'tries', 3) === 1 ? 'try' : 'tries'} left)`);
    const list = el('div', '', panel);
    const draw = () => {
        list.replaceChildren();
        order.forEach((id, i) => {
            const row = el('div', 'story-row', list);
            el('span', 'muted small', row, `${i + 1}.`);
            el('span', '', row, words.get(id) ?? id);
            button('▲', 'small', row, () => { order = moveRecord(order, i, -1); draw(); }).disabled = i === 0;
            button('▼', 'small', row, () => { order = moveRecord(order, i, 1); draw(); }).disabled = i === order.length - 1;
        });
    };
    draw();
    const actions = el('div', 'sheet-actions', panel);
    button('HAND THEM IN', 'primary', actions, () => s.send({type: 'archive', verb: 'sort', order}));
    button('HAND THE WORK BACK', 'secondary', actions, () => { s.send({type: 'archive', verb: 'leave'}); s.archiveTask = null; });
}

/** A storyline in the journal (doc 58, 2): its steps (✓ done, ● current with its objectives and marker, ○ later). */
export function renderStoryline(box: HTMLElement, s: GameState, t: Json) {
    const send = (verb: string, extra: Record<string, unknown> = {}) => s.send({type: 'storyline', verb, storyline: str(t, 'id'), ...extra});
    const slId = str(t, 'id');
    const slTitle = str(t, 'title').toLowerCase();
    const isFindPip = slId.startsWith('find-pip-') || slTitle === 'find pip';
    const isWatchBridge = slId.startsWith('watch-bridge-') || slTitle === 'the waybill and the horn';
    if (isFindPip || isWatchBridge) {
        box.dataset.tut = isFindPip ? 'journal_find_pip' : 'journal_entry';
        const tutHighlight = str(obj(obj(s.snapshot, 'self'), 'tutorial'), 'highlight');
        if (tutHighlight === 'journal_find_pip' || tutHighlight === 'journal_entry') {
            box.style.cursor = 'pointer';
            box.addEventListener('click', () => s.send({type: 'ui_event', event: 'journal_entry_read', modal: isFindPip ? 'find-pip' : 'watch-bridge'}), {once: true});
        }
    }
    const head = el('div', 'letter-head', box);
    el('span', 'label', head, str(t, 'title').toUpperCase());
    el('span', 'muted small', head, ` · ${str(t, 'source')}${str(t, 'state') !== 'running' ? ` · ${str(t, 'state')}` : ''}`);
    if (str(t, 'premise')) el('p', 'small', box, str(t, 'premise'));
    const steps = arr(t, 'steps').filter(isObject);
    steps.forEach((st, i) => {
        const state = str(st, 'state');
        el('div', state === 'current' ? 'small' : 'muted small', box, `${state === 'done' ? '✓' : state === 'current' ? '●' : '○'} ${str(st, 'title')}`);
        for (const m of arr(st, 'missions').filter(isObject)) {
            const current = state === 'current';
            const finished = bool(m, 'done');
            const label = bool(m, 'credited') ? 'You completed this mission' : finished ? 'Group completed' : current ? '' : 'Unfinished';
            el('div', 'small', box, str(m, 'title') + (bool(m, 'optional') ? ' · Side mission' : '') + (label ? ' · ' + label : ''));
            if (current && str(m, 'mode') === 'individual' && num(m, 'required', 1) > 1)
                el('div', 'muted small', box, 'Finishers · ' + num(m, 'completed') + '/' + num(m, 'required'));
            if (current && !finished) {
                const goal = num(m, 'goal', 1);
                el('div', 'muted small', box, str(m, 'instruction') + (goal > 1 ? ' · ' + num(m,'amount') + '/' + goal : ''));
                if (str(m,'mode') === 'group') el('div','muted small',box,
                    'Contributors · ' + num(m,'contributors') + '/' + num(m,'requiredContributors'));
            }
        }
        if (state !== 'current') return;
        if (str(st, 'text')) el('p', 'small', box, str(st, 'text'));
        if (str(st, 'marker')) el('div', 'gold small', box, `◆ ${str(st, 'marker')}`);
        if (bool(st, 'distinct')) el('div', 'muted small', box, 'Each part by a different wolf.');
        arr(st, 'objectives').filter(isObject).forEach((o, k) => {
            if (str(o,'kind') === 'world phase' && arr(st,'missions').length) return;
            const row = el('div', 'story-row', box);
            el('span', 'small', row, `${bool(o, 'done') ? '✓' : '·'} ${str(o, 'line')}${str(o, 'by') ? ` (${str(o, 'by')})` : ''}` +
                `${!bool(o, 'done') && str(o, 'taken') ? ` · ${str(o, 'taken')} ${str(o, 'taken') === 'you' ? 'are' : 'is'} on it` : ''}` +
                `${str(o, 'suits') ? ` · suits a ${str(o, 'suits')}` : ''}`);
            if (!bool(o, 'done') && arr(t, 'participants').length > 1 && str(o, 'taken') !== 'you')
                button('TAKE', 'small', row, () => send('take', {step: i, objective: k}));
        });
    });
    // A world story's quests (doc 85, Phase 6): each with its state, objectives and buttons; then its trackers.
    for (const q of arr(t, 'quests').filter(isObject)) {
        const quest = el('div', 'story-quest', box);
        const head = el('div', 'story-row', quest);
        el('span', 'small gold', head, `◇ ${str(q, 'title')}`);
        el('span', 'muted small', head, ` · ${questStatus(q)}`);
        for (const line of questLines(q))
            el('div', line.tone === 'open' || line.tone === 'done' ? 'small' : 'muted small', quest, line.text)
                .style.textDecoration = line.tone === 'failed' ? 'line-through' : '';
        const buttons = questButtons(q);
        if (buttons.length) {
            const row = el('div', 'story-row', quest);
            for (const b of buttons)
                button(b.label, 'small', row, async () => {
                    if (!b.confirm || await ask(b.confirm)) s.send(questMessage(str(t, 'id'), str(q, 'id'), b.verb));
                });
        }
    }
    for (const row of trackerRows(t)) {
        el('div', 'muted small', box, row.text);
        if (row.fill !== undefined) {
            // (Doc 86, C1d: "This chapter: 34 / 80" over a thin bar.)
            const bar = el('div', 'story-tracker-bar', box);
            bar.style.cssText = 'height:3px;background:rgba(255,255,255,.15);border-radius:2px;margin:1px 0 4px;overflow:hidden';
            el('div', '', bar).style.cssText = `height:100%;width:${Math.round(row.fill * 100)}%;background:currentColor;opacity:.7`;
        }
    }
    // Its notes (doc 85, Phase 9: lines the story added to this wolf's journal).
    for (const line of noteLines(t)) el('div', 'small', box, line);
    const people = arr(t, 'participants').filter(isObject);
    if (people.length) el('div', 'muted small', box, people.map(p => `${str(p, 'name')} (${str(p, 'where')})`).join(', '));
    if (bool(t, 'invited')) {
        // Invited into a tale (doc 58, 6): opting in is the wolf's own.
        const row = el('div', 'story-row', box);
        button('JOIN', 'small', row, () => s.send({type: 'storyteller', verb: 'accept', tale: str(t, 'id')}));
        button('NOT NOW', 'small', row, () => s.send({type: 'storyteller', verb: 'decline', tale: str(t, 'id')}));
        return;
    }
    if (bool(t, 'asked')) {
        el('div', 'muted small', box, 'You asked to join; its storyteller will say.');
        return;
    }
    const open = str(t, 'state') === 'running' || str(t, 'state') === 'paused';
    if (!open) return;
    const actions = el('div', 'story-row', box);
    button(bool(t, 'tracked') ? 'UNTRACK' : 'TRACK', 'small', actions, () => send('track'));
    if (!bool(t, 'mine')) button(str(t, 'kind') === 'tale' ? 'LEAVE' : 'ABANDON', 'small', actions, async () => {
        if (await ask(str(t, 'kind') === 'tale' ? 'Leave this story?' : 'Put this story aside for good?')) send(str(t, 'kind') === 'tale' ? 'leave' : 'abandon');
    });
}

export function renderJournal(panel: HTMLElement, s: GameState) {
    const j = s.journalView;
    el('div', 'label gold', panel, 'THE JOURNAL');
    el('h1', '', panel, 'Your stories, and what you have found out');
    // Stories (doc 58, 2): under way, then done. Include an active playable opening tutorial right at the top.
    const stories = arr(obj(s.snapshot, 'self'), 'journal').filter(isObject);
    const going = stories.filter(t => ['running', 'paused', 'draft'].includes(str(t, 'state')));
    const tut = obj(obj(s.snapshot, 'self'), 'tutorial');
    const hasFindPip = going.some(t => str(t, 'id').startsWith('find-pip-') || str(t, 'title').toLowerCase() === 'find pip');
    el('div', 'label gold', panel, 'UNDER WAY');
    if (tut && !hasFindPip) {
        const box = el('div', 'letter', panel);
        const head = el('div', 'letter-head', box);
        el('span', 'label', head, str(tut, 'title', 'Opening').toUpperCase());
        el('span', 'muted small', head, ` · ${str(tut, 'location', 'Ridgemere')} · Opening Story`);
        if (str(tut, 'subtitle')) el('div', 'muted small', box, str(tut, 'subtitle'));
        const cur = str(tut, 'hint') || str(tut, 'prompt') || 'Continue through the opening scene.';
        el('div', 'small', box, `● ${cur}`);
    }
    if (!going.length && !tut) el('p', 'muted small', panel, 'No stories under way. Ties, residents\' troubles and good work start them.');
    for (const t of going) renderStoryline(el('div', 'letter', panel), s, t);
    // Calls on this town's board (doc 58, 6): ask to join; its storyteller admits.
    const calls = arr(obj(obj(s.snapshot, 'self'), 'storyteller'), 'calls').filter(isObject);
    if (calls.length) {
        el('div', 'label gold', panel, 'CALLS IN THIS TOWN');
        for (const c of calls) {
            const row = el('div', 'story-row', panel);
            el('span', 'small', row, `${str(c, 'text')} (${str(c, 'by')})`);
            if (bool(c, 'asked')) el('span', 'muted small', row, ' · asked');
            else button('ASK TO JOIN', 'small', row, () => s.send({type: 'storyteller', verb: 'ask', tale: str(c, 'id')}));
        }
    }
    const done = stories.filter(t => !['running', 'paused', 'draft'].includes(str(t, 'state')));
    if (done.length) {
        el('div', 'label muted', panel, 'DONE');
        for (const t of done) el('div', 'muted small', panel, `${str(t, 'title')} · ${str(t, 'state')} · ${str(t, 'source')}`);
    }
    if (!j) {
        el('p', 'muted', panel, 'Opening the journal…');
        return;
    }
    el('div', 'label gold', panel, `LORE · SCHOLARSHIP ${num(j, 'scholarship')}`);
    const lore = arr(j, 'lore').filter(isObject);
    if (!lore.length) el('p', 'muted small', panel, 'Nothing yet. Keepers of records give work, and the records tell things.');
    for (const f of lore) {
        el('div', 'label muted', panel, `${str(f, 'topic').toUpperCase()} · ${str(f, 'town')}`);
        el('p', 'small', panel, str(f, 'text'));
    }
    const section = (title: string, rows: Json[], line: (r: Json) => string, empty: string) => {
        el('div', 'label gold', panel, title);
        if (!rows.length) el('p', 'muted small', panel, empty);
        for (const r of rows) el('div', 'small', panel, line(r));
    };
    section('BESTIARY', arr(j, 'bestiary').filter(isObject), r => `${str(r, 'name')} · ${num(r, 'count')} brought down · first ${str(r, 'first')}`,
        'Nothing brought down yet.');
    section('HERBARIUM', arr(j, 'herbarium').filter(isObject), r => `${str(r, 'name')} · ${str(r, 'where')} · first ${str(r, 'first')}`,
        'Nothing foraged yet.');
    section('PLACES', arr(j, 'places').filter(isObject), r => `${str(r, 'town')}: ${num(r, 'count')} ${num(r, 'count') === 1 ? 'place' : 'places'}`,
        'Nowhere yet.');
}

/** The chronicle (doc 56, 8): a character's life as the world remembers it, dated, oldest first. */
export function renderChronicle(panel: HTMLElement, s: GameState) {
    const c = s.chronicleView;
    el('div', 'label gold', panel, 'THE CHRONICLE');
    el('h1', '', panel, 'Your life so far');
    if (!c) {
        el('p', 'muted', panel, 'Writing it out…');
        return;
    }
    const entries = arr(c, 'entries').filter(isObject);
    if (!entries.length) el('p', 'muted', panel, 'Nothing yet: the world hasn\'t noticed you. It will.');
    for (const e of entries) el('p', 'small', panel, str(e, 'text'));
    if (c.partial) el('p', 'muted small', panel, 'Only what the world remembers lately: the older pages are elsewhere.');
}

/** While you were away (doc 56, 10): a card shown once on coming back after a break, closed with ×. */
export function renderWelcome(panel: HTMLElement, s: GameState) {
    const w = s.welcomeView;
    el('div', 'label gold', panel, 'WELCOME BACK');
    el('h1', '', panel, w && num(w, 'days') >= 1 ? `${num(w, 'days')} ${num(w, 'days') === 1 ? 'day' : 'days'} away` : 'Back after a while');
    const lines = arr(w, 'lines').map(String);
    if (!lines.length) el('p', 'muted', panel, 'All much as you left it. Folk will be glad to see you.');
    for (const l of lines) el('p', 'small', panel, l);
    el('p', 'muted small', panel, 'This stays on your character sheet until you next leave.');
}
