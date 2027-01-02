// Full-screen fade-to-black -> opening quest & location title card -> fade-into-game transition.
// Safe no-op in non-DOM test environments; uses textContent only (no HTML sinks).

export interface IntroCardSpec {
    location: string;
    title: string;
    subtitle?: string;
}

let curtain: HTMLDivElement | null = null;
let card: HTMLDivElement | null = null;
let locEl: HTMLDivElement | null = null;
let titleEl: HTMLHeadingElement | null = null;
let subEl: HTMLDivElement | null = null;
let timers: number[] = [];
let showingCard = false;

function clearTimers() {
    for (const id of timers) clearTimeout(id);
    timers = [];
}

function ensureDom(): boolean {
    if (typeof document === 'undefined' || !document.body) return false;
    if (curtain && curtain.isConnected) return true;
    curtain = document.createElement('div');
    curtain.className = 'intro-curtain';
    card = document.createElement('div');
    card.className = 'intro-curtain-card';
    locEl = document.createElement('div');
    locEl.className = 'intro-curtain-location';
    titleEl = document.createElement('h1');
    titleEl.className = 'intro-curtain-title';
    const rule = document.createElement('div');
    rule.className = 'intro-curtain-rule';
    subEl = document.createElement('div');
    subEl.className = 'intro-curtain-subtitle';
    card.append(locEl, titleEl, rule, subEl);
    curtain.append(card);
    document.body.append(curtain);
    return true;
}

/** Smoothly fades the screen to black from the character/start menu, then runs `onBlack` once black. */
export function fadeToBlackBeforeEnter(onBlack: () => void) {
    if (!ensureDom() || !curtain || !card) {
        onBlack();
        return;
    }
    clearTimers();
    showingCard = false;
    card.classList.remove('visible');
    curtain.classList.remove('fading-out');
    curtain.classList.add('active');
    // Force layout so opacity transition 0 -> 1 runs cleanly.
    void curtain.offsetWidth;
    curtain.classList.add('opaque');
    timers.push(window.setTimeout(onBlack, 680));
}

/** Reveals the quest & location title card over the black screen, holds, then fades gently into the live game. */
export function playIntroTitleCard(spec: IntroCardSpec, holdMs = 3100) {
    if (!ensureDom() || !curtain || !card || !locEl || !titleEl || !subEl) return;
    clearTimers();
    showingCard = true;
    const hideTitleAt = Math.max(2400, holdMs);
    const liftAt = hideTitleAt + 750;
    const doneAt = liftAt + 1250;
    locEl.textContent = spec.location;
    titleEl.textContent = spec.title;
    subEl.textContent = spec.subtitle ?? '';
    subEl.style.display = spec.subtitle ? '' : 'none';
    curtain.classList.remove('fading-out');
    curtain.classList.add('active', 'opaque');
    card.classList.remove('visible');
    void card.offsetWidth;
    // Slight dark beat, then fade the title card in over black.
    timers.push(window.setTimeout(() => {
        card?.classList.add('visible');
    }, 260));
    // Hold the title card so the player absorbs the location & quest title, then fade title out.
    timers.push(window.setTimeout(() => {
        card?.classList.remove('visible');
    }, hideTitleAt));
    // Once the letters have faded, smoothly lift the black curtain into the rain-slick world.
    timers.push(window.setTimeout(() => {
        if (curtain) curtain.style.transitionDuration = '1400ms';
        curtain?.classList.add('fading-out');
        curtain?.classList.remove('opaque');
    }, liftAt));
    timers.push(window.setTimeout(() => {
        showingCard = false;
        if (curtain) curtain.style.transitionDuration = '';
        curtain?.classList.remove('active', 'fading-out', 'opaque');
    }, doneAt + 350));
}

/** Smoothly lifts the black curtain (used when entering normal open world without a title card, or on lobby error). */
export function liftIntroCurtain() {
    if (!curtain || showingCard) return;
    clearTimers();
    curtain.classList.add('fading-out');
    curtain.classList.remove('opaque');
    timers.push(window.setTimeout(() => {
        curtain?.classList.remove('active', 'fading-out', 'opaque');
    }, 650));
}

/** Immediately resets the curtain (e.g. if character_enter failed or returned to lobby). */
export function resetIntroCurtain() {
    clearTimers();
    showingCard = false;
    if (!curtain || !card) return;
    card.classList.remove('visible');
    curtain.classList.remove('active', 'opaque', 'fading-out');
}

export interface ScreenFadeSpec {
    mode: 'in' | 'out' | 'title';
    title?: string;
    subtitle?: string;
    location?: string;
    durationMs?: number;
}

/** Plays a Story Maker / cutscene screen transition: slow fade-in from black, fade-to-black, or full title card. */
export function playScreenFade(spec: ScreenFadeSpec) {
    if (!ensureDom() || !curtain || !card || !locEl || !titleEl || !subEl) return;
    clearTimers();
    const dur = Math.max(400, Math.min(6000, spec.durationMs ?? 1800));
    if (spec.mode === 'title') {
        playIntroTitleCard({
            location: spec.location ?? '',
            title: spec.title ?? 'RUN AGAINST THE WORLD',
            subtitle: spec.subtitle ?? '',
        }, Math.max(3600, dur - 400));
        return;
    }
    if (spec.mode === 'out') {
        showingCard = true;
        card.classList.remove('visible');
        curtain.style.transitionDuration = `${dur}ms`;
        curtain.classList.remove('fading-out');
        curtain.classList.add('active');
        void curtain.offsetWidth;
        curtain.classList.add('opaque');
        return;
    }
    // mode === 'in': start dark, optionally flash a brief atmospheric chapter header, then slowly fade into the world.
    showingCard = true;
    const hasTitle = Boolean(spec.title && spec.title.trim());
    curtain.style.transitionDuration = '0ms';
    curtain.classList.remove('fading-out');
    curtain.classList.add('active', 'opaque');
    if (hasTitle) {
        locEl.textContent = spec.location ?? '';
        titleEl.textContent = spec.title ?? '';
        subEl.textContent = spec.subtitle ?? '';
        subEl.style.display = spec.subtitle ? '' : 'none';
        card.classList.remove('visible');
        void card.offsetWidth;
        timers.push(window.setTimeout(() => { card?.classList.add('visible'); }, 140));
        timers.push(window.setTimeout(() => { card?.classList.remove('visible'); }, 1150));
        timers.push(window.setTimeout(() => {
            if (!curtain) return;
            curtain.style.transitionDuration = `${dur}ms`;
            curtain.classList.add('fading-out');
            curtain.classList.remove('opaque');
        }, 1550));
        timers.push(window.setTimeout(() => {
            showingCard = false;
            if (curtain) curtain.style.transitionDuration = '';
            curtain?.classList.remove('active', 'fading-out', 'opaque');
        }, 1550 + dur + 220));
        return;
    }
    card.classList.remove('visible');
    void curtain.offsetWidth;
    timers.push(window.setTimeout(() => {
        if (!curtain) return;
        curtain.style.transitionDuration = `${dur}ms`;
        curtain.classList.add('fading-out');
        curtain.classList.remove('opaque');
    }, 180));
    timers.push(window.setTimeout(() => {
        showingCard = false;
        if (curtain) curtain.style.transitionDuration = '';
        curtain?.classList.remove('active', 'fading-out', 'opaque');
    }, dur + 260));
}
