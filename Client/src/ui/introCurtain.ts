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
export function playIntroTitleCard(spec: IntroCardSpec) {
    if (!ensureDom() || !curtain || !card || !locEl || !titleEl || !subEl) return;
    clearTimers();
    showingCard = true;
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
    }, 3100));
    // Once the letters have faded, smoothly lift the black curtain into the rain-slick world.
    timers.push(window.setTimeout(() => {
        curtain?.classList.add('fading-out');
        curtain?.classList.remove('opaque');
    }, 3850));
    timers.push(window.setTimeout(() => {
        showingCard = false;
        curtain?.classList.remove('active', 'fading-out', 'opaque');
    }, 5100));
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
