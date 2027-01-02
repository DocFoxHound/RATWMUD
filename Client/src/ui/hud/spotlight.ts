// Interactive UI & World Spotlight Overlay (reusable across starting quests & Story Maker).
// Highlights one or more DOM targets (e.g., Character button, Equipment & Loadout tab, Satchel,
// BOTH Wear Left/Right Side buttons, Leg Guards, Wear Paws, Close X, Sneak button, Radial wheel options,
// Injuries panel) OR world-canvas entities/containers (crates, NPCs) with a pulsing golden ring & callout,
// without ever blocking clicks (pointer-events: none).

import {arr, isObject, num, obj, str} from '../../game/json.ts';
import {wolfInWorld} from '../../game/minimap.ts';
import {IconScale, type RealmBuilding} from '../../game/realm.ts';
import type {GameState} from '../../game/state.ts';
import {el, setText, show} from './dom.ts';

interface SpotBox {
    left: number;
    top: number;
    width: number;
    height: number;
    round?: boolean;
}

export class TutorialSpotlight {
    readonly root: HTMLElement;
    private s: GameState;
    private canvas: HTMLCanvasElement;
    private rings: HTMLElement[] = [];
    private label: HTMLElement;
    private lastScrolledKey = '';

    constructor(parent: HTMLElement, state: GameState, canvas: HTMLCanvasElement) {
        this.s = state;
        this.canvas = canvas;
        this.root = el('div', 'tut-spotlight-layer', parent);
        this.label = el('div', 'tut-spotlight-label', this.root);
        show(this.root, false);
    }

    update() {
        const s = this.s;
        const tut = obj(obj(s.snapshot, 'self'), 'tutorial');
        const target = str(tut, 'highlight');
        const text = str(tut, 'highlightLabel');
        if (!target || (s.battle && target !== 'battle_gift_btn') || (s.worldMap && !target.startsWith('world_map_'))) {
            this.lastScrolledKey = '';
            show(this.root, false);
            return;
        }

        const resolved = this.resolveTarget(target, text);
        const boxes = resolved.boxes;
        if (!boxes.length) {
            show(this.root, false);
            return;
        }

        show(this.root, true);
        while (this.rings.length < boxes.length) {
            this.rings.push(el('div', 'tut-spotlight-ring', this.root));
        }
        for (let i = 0; i < this.rings.length; ++i) {
            const ring = this.rings[i];
            if (i >= boxes.length) {
                show(ring, false);
                continue;
            }
            const b = boxes[i];
            show(ring, true);
            ring.classList.toggle('round', !!b.round);
            const pad = b.round ? 0 : 4;
            ring.style.left = `${Math.round(b.left - pad)}px`;
            ring.style.top = `${Math.round(b.top - pad)}px`;
            ring.style.width = `${Math.round(b.width + pad * 2)}px`;
            ring.style.height = `${Math.round(b.height + pad * 2)}px`;
        }

        const labelText = resolved.label;
        if (labelText) {
            show(this.label, true);
            setText(this.label, labelText);
            const anchor = boxes[0];
            const midX = anchor.left + anchor.width * 0.5;
            const halfW = Math.max(120, Math.ceil((this.label.offsetWidth || 260) * 0.5) + 14);
            const preferBelow = !!resolved.preferBelow && anchor.top + anchor.height + 56 < window.innerHeight;
            const above = !preferBelow && anchor.top > 72;
            const lx = Math.max(halfW, Math.min(window.innerWidth - halfW, midX));
            const ly = above ? anchor.top - 14 : anchor.top + anchor.height + 14;
            this.label.style.left = `${Math.round(lx)}px`;
            this.label.style.top = `${Math.round(ly)}px`;
            this.label.classList.toggle('below', !above);
        } else {
            show(this.label, false);
        }
    }

    private queryDom(selector: string): SpotBox[] {
        const found: SpotBox[] = [];
        const scrollKey = `${this.s.modal}|${selector}`;
        document.querySelectorAll<HTMLElement>(selector).forEach(node => {
            let r = node.getBoundingClientRect();
            if (r.width <= 2 || r.height <= 2) return;
            // Auto-scroll off-screen spotlight targets inside a sheet ONCE per target so we never fight the user's wheel!
            const sheet = node.closest<HTMLElement>('.sheet');
            if (sheet && this.lastScrolledKey !== scrollKey) {
                const sr = sheet.getBoundingClientRect();
                if (r.bottom > sr.bottom - 12 || r.top < sr.top + 48) {
                    node.scrollIntoView({block: 'nearest', behavior: 'instant'});
                    this.lastScrolledKey = scrollKey;
                    r = node.getBoundingClientRect();
                }
            }
            if (r.bottom > 0 && r.top < window.innerHeight && r.right > 0 && r.left < window.innerWidth) {
                found.push({left: r.left, top: r.top, width: r.width, height: r.height});
            }
        });
        return found;
    }

    private worldPoint(wx: number, wy: number, radius = 26): SpotBox[] {
        const s = this.s;
        if (s.tileSize <= 0) return [];
        const cr = this.canvas.getBoundingClientRect();
        const [ox, oy] = s.mapOrigin;
        const sx = cr.left + ox + wx * s.tileSize;
        const sy = cr.top + oy + wy * s.tileSize;
        if (sx < cr.left - 24 || sx > cr.right + 24 || sy < cr.top - 24 || sy > cr.bottom + 24) return [];
        return [{left: sx - radius, top: sy - radius, width: radius * 2, height: radius * 2, round: true}];
    }

    private resolveTarget(target: string, defaultLabel: string): {boxes: SpotBox[]; label: string; preferBelow?: boolean} {
        const s = this.s;
        const wrap = (boxes: SpotBox[], label = defaultLabel, preferBelow = false) => ({boxes, label, preferBelow});
        if (target === 'crate') {
            // If the container sheet is already open, spotlight the Take All button with its label below so it never covers items!
            if (s.modal === 'container') {
                const takeAll = this.queryDom('[data-tut="container_take_all"]');
                if (takeAll.length) return wrap(takeAll, 'Click Take All to gather your gear', true);
            }
            if (s.modal) return wrap([]);
            const list = arr(s.snapshot, 'containers').filter(isObject);
            if (!list.length) return wrap([]);
            const ct = list[0];
            return wrap(this.worldPoint(num(ct, 'x'), num(ct, 'y'), 28));
        }
        if (target.startsWith('npc:')) {
            if (s.modal) return wrap([]);
            const want = target.slice(4).toLowerCase();
            for (const e of s.entities.values()) {
                if (e.id.toLowerCase() === want || e.name.toLowerCase().includes(want)) {
                    return wrap(this.worldPoint(e.x, e.y, 26));
                }
            }
            return wrap([]);
        }
        if (target.startsWith('poi:')) {
            if (s.modal) return wrap([]);
            const want = target.slice(4).toLowerCase();
            for (const lm of s.landmarks) {
                if (lm.id.toLowerCase() === want || lm.name.toLowerCase().includes(want)) {
                    return wrap(this.worldPoint(lm.x, lm.y, 28));
                }
            }
            return wrap([]);
        }
        if (target === 'wheel:party' || target.startsWith('wheel:party:')) {
            if (s.modal) return wrap(this.queryDom('[data-tut="close_modal"]'), 'Close this window first');
            const mate = target.startsWith('wheel:party:') ? target.slice(12) : 'pip';
            const mateLabel = mate.charAt(0).toUpperCase() + mate.slice(1);
            // If radial wheel is open, spotlight Invite (inside Party group) or Party group on outer ring!
            const invite = this.queryDom('[data-tut="wheel:invite"]');
            if (invite.length) return wrap(invite, `Click Invite to add ${mateLabel} to your party`);
            const partyGroup = this.queryDom('[data-tut="wheel:party"]');
            if (partyGroup.length) return wrap(partyGroup, 'Click Party');
            // Otherwise spotlight the companion on the world map so the player knows who to right-click!
            return this.resolveTarget(`npc:${mate}`, defaultLabel);
        }
        if (target === 'giftwork_btn') {
            const gbtn = this.queryDom('[data-tut="giftwork_btn"]');
            if (gbtn.length) return wrap(gbtn, defaultLabel || 'Click USE to channel your Gift', true);
            const eq = this.queryDom('[data-tut="equipment_tab"]');
            if (eq.length) return wrap(eq, 'Click EQUIPMENT & LOADOUT to view & channel your Gift', true);
            if (s.modal && s.modal !== 'character' && s.modal !== 'status') {
                return wrap(this.queryDom('[data-tut="close_modal"]'), 'Close this window first');
            }
            return wrap(this.queryDom('[data-tut="character_btn"]'), 'Open Character → Equipment & Loadout to channel your Gift');
        }
        if (target === 'battle_gift_btn') {
            const gbtns = this.queryDom('[data-tut="battle_gift_btn"]');
            if (gbtns.length) return wrap(gbtns, defaultLabel || 'Channel one of your Gifted combat abilities!');
            return wrap([]);
        }
        if (target === 'character_btn') {
            if (s.modal && s.modal !== 'character' && s.modal !== 'status') {
                return wrap(this.queryDom('[data-tut="close_modal"]'), 'Close this window first');
            }
            return wrap(this.queryDom('[data-tut="character_btn"]'));
        }
        if (target === 'injuries_panel') {
            const inj = this.queryDom('[data-tut="injuries_panel"]');
            if (inj.length) return wrap(inj);
            if (s.modal && s.modal !== 'character') return wrap(this.queryDom('[data-tut="close_modal"]'), 'Close this window first');
            return wrap(this.queryDom('[data-tut="character_btn"]'));
        }
        if (target === 'equipment_tab') {
            const eq = this.queryDom('[data-tut="equipment_tab"]');
            if (eq.length) return wrap(eq);
            if (s.modal && s.modal !== 'character' && s.modal !== 'status') return wrap(this.queryDom('[data-tut="close_modal"]'), 'Close this window first');
            return wrap(this.queryDom('[data-tut="character_btn"]'));
        }
        if (target.startsWith('item:') || target === 'wear_side' || target === 'wear_paws') {
            const direct = this.queryDom(`[data-tut="${target}"]`);
            if (direct.length) return wrap(direct);
            // Step fallback: guide them cleanly through Character -> Equipment & Loadout -> Item -> Wear!
            if (target === 'wear_side') {
                const sat = this.queryDom('[data-tut="item:satchel"]');
                if (sat.length) return wrap(sat);
            }
            if (target === 'wear_paws') {
                const lg = this.queryDom('[data-tut="item:leg_guards"]');
                if (lg.length) return wrap(lg);
            }
            const eq = this.queryDom('[data-tut="equipment_tab"]');
            if (eq.length) return wrap(eq);
            if (s.modal && s.modal !== 'character' && s.modal !== 'status') return wrap(this.queryDom('[data-tut="close_modal"]'), 'Close this window first');
            return wrap(this.queryDom('[data-tut="character_btn"]'));
        }
        if (target === 'smell_listen_btns') {
            if (s.modal) return wrap(this.queryDom('[data-tut="close_modal"]'), 'Close this window first');
            return wrap(this.queryDom('[data-tut="smell_btn"], [data-tut="listen_btn"]'), defaultLabel);
        }
        if (target === 'journal_btn') {
            if (s.modal && s.modal !== 'journal') return wrap(this.queryDom('[data-tut="close_modal"]'), 'Close this window first');
            return wrap(this.queryDom('[data-tut="journal_btn"]'));
        }
        if (target === 'journal_find_pip' || target === 'journal_entry') {
            const entry = this.queryDom(`[data-tut="${target}"]`);
            if (entry.length) return wrap(entry, defaultLabel, true);
            if (s.modal && s.modal !== 'journal') return wrap(this.queryDom('[data-tut="close_modal"]'), 'Close this window first');
            return wrap(this.queryDom('[data-tut="journal_btn"]'), defaultLabel || 'Open your Journal (J) to view your quest');
        }
        if (target === 'world_map_btn') {
            if (s.modal) return wrap(this.queryDom('[data-tut="close_modal"]'), 'Close this window first');
            return wrap(this.queryDom('[data-tut="world_map_btn"]'), defaultLabel, true);
        }
        if (target === 'world_map_zoom' || target === 'world_map_healer') {
            if (s.modal) return wrap(this.queryDom('[data-tut="close_modal"]'), 'Close this window first');
            if (!s.worldMap) return wrap(this.queryDom('[data-tut="world_map_btn"]'), 'Click WORLD MAP (or press M)', true);
            const cr = this.canvas.getBoundingClientRect();
            if (s.travelAtlas) {
                return wrap([{left: cr.left + cr.width - 290, top: cr.top + 12, width: 130, height: 30}], 'Switch to NEARBY to view Ridgemere', true);
            }
            const zoomPlusBox: SpotBox = {left: cr.left + cr.width - 46, top: cr.top + 56, width: 32, height: 30};
            if (target === 'world_map_zoom' || s.worldScaleShown < IconScale) {
                return wrap([zoomPlusBox], target === 'world_map_zoom'
                    ? (defaultLabel || 'Scroll your mouse wheel or click + to zoom in on Ridgemere')
                    : 'Zoom in a little closer (+ or scroll wheel) until Ridgemere building icons appear', true);
            }
            const healer = this.findRidgemereHealer();
            if (!healer) return wrap([zoomPlusBox], 'Scroll or click + to zoom in on Ridgemere', true);
            const scale = s.worldScaleShown || 1;
            const [cx, cy] = s.worldMapCentre();
            const sx = cr.left + cr.width / 2 + (healer.x - cx) * scale;
            const sy = cr.top + cr.height / 2 + (healer.y - cy) * scale;
            const pad = 26;
            const inView = sx >= cr.left + pad && sx <= cr.right - pad && sy >= cr.top + pad && sy <= cr.bottom - pad;
            if (inView) {
                const r = 20;
                return wrap([{left: sx - r, top: sy - r, width: r * 2, height: r * 2, round: true}],
                    `Click ${healer.name} (Healer) — your wolf will find their own path there!`);
            }
            const clampedX = Math.max(cr.left + 32, Math.min(cr.right - 32, sx));
            const clampedY = Math.max(cr.top + 54, Math.min(cr.bottom - 52, sy));
            const r = 18;
            return wrap([{left: clampedX - r, top: clampedY - r, width: r * 2, height: r * 2, round: true}],
                `Drag the map toward ${healer.name} (Ridgemere Healer), then click it to auto-walk there`);
        }
        return wrap(this.queryDom(`[data-tut="${target}"]`));
    }

    /** Finds the nearest healer/infirmary/apothecary building in Ridgemere on the World Map. */
    private findRidgemereHealer(): RealmBuilding | null {
        const realm = this.s.realm;
        if (!realm || !realm.buildings.length) return null;
        const apothecaries = realm.buildings.filter(b => b.kind === 'apothecary');
        if (!apothecaries.length) return null;
        const at = wolfInWorld(this.s);
        // Prefer Ridgemere's healers (closest to Ridgemere label / player's shore position, favoring Infirmary / House of Mending).
        const ridge = realm.labels.find(l => l.name.toLowerCase() === 'ridgemere');
        const refX = ridge ? ridge.x : at[0];
        const refY = ridge ? ridge.y : at[1];
        const score = (b: RealmBuilding) => {
            const d = Math.hypot(b.x - refX, b.y - refY);
            const low = b.name.toLowerCase();
            const bonus = (low.includes('infirmary') || low.includes('mending') || low.includes('healer')) ? -40 : 0;
            return d + bonus;
        };
        return apothecaries.reduce((best, b) => (score(b) < score(best) ? b : best));
    }
}
