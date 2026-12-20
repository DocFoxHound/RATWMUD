// The fight panel under the map (Docs/Design/33-combat.md), out of a fight: a challenge to answer, being Downed, and the
// fights in sight to join or watch. Rebuilt only when what it shows changes. In a fight, the fight screen (combat.ts).
import {clockLabel, termsWords} from '../../game/battle.ts';
import {arr, bool, isObject, num, obj, str} from '../../game/json.ts';
import type {GameState} from '../../game/state.ts';
import {button, el, show} from './dom.ts';

export class FightPanel {
    private s: GameState;
    private root: HTMLElement;
    private key = '';

    constructor(parent: HTMLElement, state: GameState) {
        this.s = state;
        this.root = el('section', 'fight-panel', parent);
        show(this.root, false);
    }

    update() {
        const s = this.s, self = obj(s.snapshot, 'self');
        if (s.battle) {
            // In a fight, the fight screen shows all of it (combat.ts).
            show(this.root, false);
            this.key = '';
            return;
        }
        const downedLeft = num(self, 'downedLeft');
        const share = obj(self, 'huntShare');
        const work = obj(self, 'work');
        const key = JSON.stringify([s.challenge && [s.challenge.name, Math.ceil(s.challenge.left)], downedLeft > 0 && [Math.ceil(downedLeft),
            bool(self, 'canStruggle'), bool(self, 'struggling')], s.fights, share, work, obj(self, 'giveOffer'), obj(self, 'groomOffer'), obj(self, 'lendOffer'),
            obj(self, 'candidateshipOffer') && [str(obj(self, 'candidateshipOffer'), 'name'), Math.ceil(num(obj(self, 'candidateshipOffer'), 'left'))],
            obj(self, 'custodyOffer') && [str(obj(self, 'custodyOffer'), 'name'), Math.ceil(num(obj(self, 'custodyOffer'), 'left'))],
            obj(self, 'outpostArc'), arr(self, 'wardenBoard'), obj(self, 'caseOffer'),
            obj(self, 'activeCase'), obj(self, 'wardenHunt'), num(self, 'maverickHeat'), obj(self, 'factionContact')]);
        if (key === this.key) return;
        this.key = key;
        this.root.replaceChildren();
        let any = false;
        const row = () => el('div', 'fight-row', this.root);
        if (s.challenge) {
            any = true;
            const r = row();
            el('span', 'fight-alert', r, `${s.challenge.name} challenges you to a fight ${termsWords(s.challenge.terms)} · ${Math.ceil(s.challenge.left)} s`);
            button('Accept', 'act fight-go', r, () => s.sendAction('accept'));
            button('Decline', 'act', r, () => s.sendAction('decline'));
        }
        // A grooming asked (doc 55, 7): accept or decline it.
        const ask = obj(self, 'groomOffer');
        if (ask) {
            any = true;
            const r = row();
            el('span', 'fight-alert', r, `${str(ask, 'name')} would groom you · ${Math.ceil(num(ask, 'left'))} s`);
            button('Accept', 'act fight-go', r, () => s.send({type: 'groomAnswer', accept: true}));
            button('Decline', 'act', r, () => s.send({type: 'groomAnswer', accept: false}));
        }
        // A loan offered (doc 55, 8): accept or decline it.
        const loan = obj(self, 'lendOffer');
        if (loan) {
            any = true;
            const r = row();
            el('span', 'fight-alert', r, `${str(loan, 'name')} would lend you ${str(loan, 'what')} for ${num(loan, 'days')} days · ${Math.ceil(num(loan, 'left'))} s`);
            button('Accept', 'act fight-go', r, () => s.send({type: 'lendAnswer', accept: true}));
            button('Decline', 'act', r, () => s.send({type: 'lendAnswer', accept: false}));
        }
        // A gift offered (doc 55): accept or decline it.
        const offer = obj(self, 'giveOffer');
        if (offer) {
            any = true;
            const r = row();
            el('span', 'fight-alert', r, `${str(offer, 'name')} offers you ${str(offer, 'what')} · ${Math.ceil(num(offer, 'left'))} s`);
            button('Accept', 'act fight-go', r, () => s.send({type: 'giveAnswer', accept: true}));
            button('Decline', 'act', r, () => s.send({type: 'giveAnswer', accept: false}));
        }
        // Warden Candidateship offer: clickable prompt (no slash commands needed).
        const candOffer = obj(self, 'candidateshipOffer');
        if (candOffer) {
            any = true;
            const r = row();
            el('span', 'fight-alert', r, `${str(candOffer, 'name')} offers you Warden Candidateship (Black Cloak with Silver Hemming & 'Warden Candidate' title) · ${Math.ceil(num(candOffer, 'left'))} s`);
            button('Accept Candidateship', 'act fight-go', r, () => s.send({type: 'warden', verb: 'join'}));
            button('Decline', 'act', r, () => s.send({type: 'warden', verb: 'refuse'}));
        }
        // Consensual Warden Custody offer (after battle loss or face-to-face): voluntary RP escort to Whitefang Outpost.
        const custOffer = obj(self, 'custodyOffer');
        if (custOffer) {
            any = true;
            const r = row();
            el('span', 'fight-alert', r, `${str(custOffer, 'name')} offers roleplay custody to the Whitefang Warden Outpost (voluntary) · ${Math.ceil(num(custOffer, 'left'))} s`);
            button('Submit to Custody (Outpost)', 'act fight-go', r, () => s.send({type: 'warden', verb: 'submit'}));
            button('Slip Free', 'act', r, () => s.send({type: 'warden', verb: 'slip'}));
        }
        // Whitefang Warden Outpost three-path choice & RP-gated completion prompt.
        const arc = obj(self, 'outpostArc');
        if (arc) {
            any = true;
            const r = row();
            const st = str(arc, 'state');
            if (st === 'deciding') {
                el('span', 'fight-alert', r, 'Whitefang Warden Outpost — Choose your path:');
                button('Join Willingly', 'act fight-go', r, () => s.send({type: 'warden', verb: 'path', target: 'willing'}));
                button('Forced Oath (Player RP)', 'act', r, () => s.send({type: 'warden', verb: 'path', target: 'forced'}));
                button('Escape the Order', 'act', r, () => s.send({type: 'warden', verb: 'path', target: 'escape'}));
            } else if (st === 'willing') {
                el('span', 'label', r, 'Outpost Path: Join Willingly — speak with Marshal Aldric or swear the Candidate oath');
                button('Swear Candidate Oath', 'act fight-go', r, () => s.send({type: 'warden', verb: 'swear'}));
                button('Switch Path', 'act', r, () => s.send({type: 'warden', verb: 'path', target: 'deciding'}));
            } else if (st === 'forced') {
                const doneEx = num(arc, 'forcedRpExchanges'), needEx = num(arc, 'forcedRpNeed', 2), partners = num(arc, 'rpPartners');
                const unlocked = doneEx >= needEx && partners >= 1;
                el('span', 'label', r, unlocked
                    ? `Outpost Path: Forced Hard Oath — Player RP complete (${doneEx}/${needEx} exchanges)`
                    : `Outpost Path: Forced Hard Oath — Roleplay IC with another player (${doneEx}/${needEx} exchanges) to unlock`);
                const swearBtn = button('Seal Hard Oath', unlocked ? 'act fight-go' : 'act', r, () => s.send({type: 'warden', verb: 'swear'}));
                swearBtn.disabled = !unlocked;
                if (!unlocked) swearBtn.title = 'Play out at least 2 in-character exchanges with another player first.';
                button('Switch Path', 'act', r, () => s.send({type: 'warden', verb: 'path', target: 'deciding'}));
            } else if (st === 'escape') {
                const outside = bool(arc, 'outsideHall');
                const hasOutpost = bool(arc, 'hasOutpost');
                el('span', 'fight-alert', r, hasOutpost
                    ? 'Outpost Path: Escape the Order — walk out through the Outpost Gate into the snow to break free automatically!'
                    : 'Outpost Path: Escape the Order — break clear when ready');
                if (outside && !hasOutpost)
                    button('Break Free', 'act fight-go', r, () => s.send({type: 'warden', verb: 'escaped'}));
                button('Switch Path', 'act', r, () => s.send({type: 'warden', verb: 'path', target: 'deciding'}));
            }
        }
        // Whitefang Warden Dispatch Board: clickable dossier claiming (no /warden list or /warden claim needed!).
        const wBoard = arr(self, 'wardenBoard').filter(isObject);
        for (const d of wBoard) {
            any = true;
            const r = row();
            const did = str(d, 'id');
            const who = str(d, 'name', 'Unknown');
            el('span', 'label', r, `Warden Dossier [${did}] — ${who} (${str(d, 'giftFamily')}) · Last reported: ${str(d, 'lastKnown')}`);
            button('Claim Dossier', 'act fight-go', r, () => s.send({type: 'warden', verb: 'claim', target: did}));
        }
        // Nearby Investigation Case victim prompt: clickable Take Case button (no slash command needed!).
        const caseOffer = obj(self, 'caseOffer');
        if (caseOffer) {
            any = true;
            const r = row();
            const cid = str(caseOffer, 'id');
            el('span', 'fight-alert', r, `${str(caseOffer, 'victim')} needs help: ${str(caseOffer, 'title')} (${num(caseOffer, 'rewardPennies')}p)`);
            button('Take Case', 'act fight-go', r, () => s.send({type: 'case', verb: 'take', target: cid}));
        }
        // Active Investigation Case strip: Smell Trail, Case Notes, and Drop Case in one click!
        const activeCase = obj(self, 'activeCase');
        if (activeCase) {
            any = true;
            const r = row();
            const clueCount = arr(activeCase, 'clues').length;
            const name = str(activeCase, 'name') !== 'Unknown' ? str(activeCase, 'name') : str(activeCase, 'alias');
            el('span', 'label', r, `Case: ${str(activeCase, 'title')} · Quarry: ${name} · ${clueCount} ${clueCount === 1 ? 'lead' : 'leads'}`);
            button('Smell Trail', 'act fight-go', r, () => s.sendAction('smell'));
            button('Case Notes', 'act', r, () => s.send({type: 'case', verb: 'notes'}));
            button('Drop Case', 'act', r, () => s.send({type: 'case', verb: 'drop'}));
        }
        // Active Warden Hunt strip: review active Maverick dossier in one click!
        const wHunt = obj(self, 'wardenHunt');
        if (wHunt) {
            any = true;
            const r = row();
            const clueCount = arr(wHunt, 'clues').length;
            el('span', 'label', r, `Warden Dossier [${str(wHunt, 'id')}] · ${str(wHunt, 'name', 'Unknown')} · Last: ${str(wHunt, 'lastKnown')} · ${clueCount} ${clueCount === 1 ? 'clue' : 'clues'}`);
            button('Review Dossier', 'act', r, () => s.send({type: 'warden', verb: 'dossier'}));
        }
        // Active Faction Missions strip: live progress, quick Smell for scent sweeps, and one-click Turn In / Drop!
        for (const fm of arr(self, 'activeFactionMissions').filter(isObject)) {
            any = true;
            const r = row();
            const mid = str(fm, 'id');
            const kind = str(fm, 'kind');
            const ready = bool(fm, 'readyToTurnIn');
            const canTurnIn = bool(fm, 'canTurnIn');
            el('span', 'label', r,
                `[${str(fm, 'factionName')} · ${str(fm, 'tierName', 'Known')}] ${str(fm, 'title')} — ${str(fm, 'progressText')}`);
            if (canTurnIn)
                button('Turn In', 'act fight-go', r, () => s.sendFaction({verb: 'deliver', mission: mid}));
            else if (!ready && (kind === 'scent_sweep' || kind === 'cache_drop'))
                button('Smell Area', 'act fight-go', r, () => s.sendAction('smell'));
            button('Drop', 'act', r, () => s.sendFaction({verb: 'abandon', mission: mid}));
        }
        // Faction Headquarters / Official prompt: clickable Missions, Join, or Leave right under the map!
        const fContact = obj(self, 'factionContact');
        if (fContact) {
            any = true;
            const r = row();
            const fid = str(fContact, 'factionId');
            const fname = str(fContact, 'factionName', fid);
            const npcId = str(fContact, 'npcId');
            const st = Math.round(num(fContact, 'standing'));
            const member = bool(fContact, 'isMember');
            el('span', 'label', r, `${str(fContact, 'npcName')} · ${fname}${member ? ' (Member)' : ''} · Standing ${st >= 0 ? `+${st}` : st}`);
            button('Faction Missions', 'act fight-go', r, () => s.send({type: 'faction', verb: 'missions', target: npcId}));
            if (bool(fContact, 'canJoin'))
                button(`Join ${fname}`, 'act', r, () => s.send({type: 'faction', verb: 'join', target: npcId}));
            else if (bool(fContact, 'canLeave'))
                button(`Leave ${fname}`, 'act', r, () => s.send({type: 'faction', verb: 'leave', target: npcId}));
        }
        // Maverick tracking heat strip: visible automatically whenever Wardens or rumors are on your trail!
        const mavHeat = num(self, 'maverickHeat');
        if (mavHeat > 0) {
            any = true;
            const r = row();
            const text = mavHeat >= 3
                ? '⚠ Maverick Alert: A sworn Warden is close on your trail!'
                : mavHeat === 2
                    ? 'Maverick Alert: A sworn Warden is questioning locals about your coat.'
                    : 'Maverick Alert: Rumors of your Quickening are circulating toward the Whitefang Outpost.';
            el('span', 'fight-alert', r, text);
        }
        // Working together (doc 53): "Foraging with Bo · ×1.8", who does what, and Leave.
        if (work) {
            any = true;
            const r = row();
            r.classList.add('work-row');
            const others = arr(work, 'members').filter(isObject).filter(m => str(m, 'name') !== 'you');
            // Farm work (doc 53, 2.6) also says when the next spell is counted (nothing is paid for it since the economy's
            // rules were erased: Docs/Design/66-worlds-atlas-and-dm.md, Phase 5).
        const farm = str(work, 'farmer') !== '';
        const left = Math.max(0, Math.round(num(work, 'nextBeat')));
        const next = farm ? ` · next spell in ${Math.floor(left / 60)}:${String(left % 60).padStart(2, '0')}` : '';
        el('span', 'label', r, `${str(work, 'name')} with ${others.map(m => str(m, 'name')).join(', ')} · ×${num(work, 'rate').toFixed(1)}${next}`);
            el('span', 'muted small', r, arr(work, 'members').filter(isObject).map(m => `${str(m, 'name')} ${str(m, 'role')}`).join(' · '));
            // Keep watch (doc 53, 4): out in the wild, one may watch over the others instead of working.
        if (str(work, 'kind') === 'forage') {
            const watching = bool(obj(s.snapshot, 'self'), 'keepingWatch');
            button(watching ? 'Back to work' : 'Keep watch', 'act', r, () => s.send({type: 'work', verb: 'watch', on: !watching})).title =
                'Watch over the others: a creeping bandit must get past you too';
        }
        button('Leave', 'act', r, () => s.send({type: 'work', verb: 'leave'}));
        }
        // One's share of the last hunt (doc 53): Give my share to another who hunted with you, to carry.
        if (share && arr(share, 'hunters').length) {
            any = true;
            const r = row();
            el('span', 'label', r, `Your share of the hunt: ${arr(share, 'goods').filter((g): g is string => typeof g === 'string').join(', ')}`);
            for (const h of arr(share, 'hunters').filter(isObject))
                button(`Give my share to ${str(h, 'name')}`, 'act', r, () => s.sendBattle('giveShare', {target: str(h, 'id')}));
        }
        if (downedLeft > 0) {
            any = true;
            const r = row();
            const downs = num(self, 'downsSinceRest');
            el('span', 'fight-alert', r, `You are down · up in ${clockLabel(downedLeft)}`);
            if (downs >= 2) el('span', 'muted small', r, `Down ${downs} times without a full rest: it takes longer each time`);
            if (bool(self, 'struggling')) el('span', 'muted small', r, 'You are struggling to get up…');
            else if (bool(self, 'canStruggle')) button('Struggle up', 'act fight-go', r, () => s.sendAction('struggle'));
            else el('span', 'muted small', r, 'You get up when your time is up, or sooner if someone tends your wounds.');
        }
        for (const f of s.fights) {
            any = true;
            const r = row();
            if (f.hunt) {
                // A hunt (doc 53): Join hunt, or Ask to join when it is closed; never a button for the game.
                el('span', 'label', r, `${f.starter ? `${f.starter}'s hunt` : 'A hunt'} · ${f.hunters} hunting · ${f.taken} taken`);
                if (f.canJoin) button('Join hunt', 'act', r, () => s.sendBattle('join', {battle: f.id, side: 0}));
                else if (f.canAsk) button('Ask to join', 'act', r, () => s.sendBattle('ask', {battle: f.id})).title =
                    'Its hunters may let you in';
                continue;
            }
            const sides = f.names[0] && f.names[1] ? `${f.names[0]} v ${f.names[1]}` : 'A fight';
            el('span', 'label', r, f.spar ? `${sides} · a spar · round ${f.round} · ${f.watchers} watching`
                : `${sides} · ${f.standing[0]} v ${f.standing[1]} standing · round ${f.round}`);
            if (f.canJoin) {
                if (f.names[0]) button(`Join ${f.names[0]}`, 'act', r, () => s.sendBattle('join', {battle: f.id, side: 0}));
                if (f.names[1]) button(`Join ${f.names[1]}`, 'act', r, () => s.sendBattle('join', {battle: f.id, side: 1}));
            }
            if (f.watching) button('Stop watching', 'act', r, () => s.sendBattle('leave'));
            else if (f.canObserve) button('Watch', 'act', r, () => s.sendBattle('observe', {battle: f.id})).title =
                'Watch without a body. Having watched, you can only ever watch this fight.';
        }
        show(this.root, any);
    }
}
