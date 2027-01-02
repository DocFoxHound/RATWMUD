// Game & UI audio engine (Web Audio API, 100% procedural — zero external audio assets to fail or block):
//  - Menu & UI feedback: soft parchment/wood clicks, sheet open/close, leather & buckle equip clink, quest chimes.
//  - Combat cues: bite, graze, blade cut, guard block, body shove, miss, fire/burn, charge, fall, rise, turn, truce, over.
//  - Magic / Gift cues: crystalline Gift shimmer ('magic') and resonant Quickened surge ('quickened').
//  - Exploration cues: wolf inhale/sniff ('smell'), meal ('eat'), rest exhale ('rest').
//  - Continuous weather & environment ambience: rain patter (muffled indoors), storm wind + distant rolling thunder,
//    snow/sandstorm wind gusts, and quiet outdoor breeze — smoothly cross-faded with zero clicks or pops.
// Volume 0 is silent (Settings: Sound & ambience). Browsers unlock audio only after the first user gesture;
// until then nothing plays, and nothing fails.

type Ctx = AudioContext;

interface AmbienceNodes {
    rainSrc: AudioBufferSourceNode;
    rainFilter: BiquadFilterNode;
    rainGain: GainNode;
    windSrc: AudioBufferSourceNode;
    windFilter: BiquadFilterNode;
    windLfo: OscillatorNode;
    windLfoDepth: GainNode;
    windGain: GainNode;
}

export class Sound {
    private ctx: Ctx | null = null;
    private noise: AudioBuffer | null = null;
    private pinkNoise: AudioBuffer | null = null;
    private out: GainNode | null = null;
    private amb: AmbienceNodes | null = null;
    private last = new Map<string, number>();           // Debounce bursts of the same cue.
    private nextThunderAt = 0;
    private disposed = false;

    /** Plays a cue (UI, combat, magic, exploration, quest) at a volume 0..1. */
    play(cue: string, volume: number) {
        if (this.disposed || volume <= 0) return;
        const ctx = this.context();
        if (!ctx || !this.out) return;
        const now = ctx.currentTime;
        const minGap = cue === 'uiClick' ? 0.05 : 0.06;
        if (now - (this.last.get(cue) ?? -1) < minGap) return;
        this.last.set(cue, now);
        this.out.gain.setTargetAtTime(Math.max(0, Math.min(1, volume)) * 0.8, now, 0.015);
        const recipe = Recipes[cue];
        if (recipe) recipe(this, ctx, now);
    }

    /** Updates the continuous weather & outdoor ambience bed smoothly each frame. */
    setAmbience(weather: string, intensity: number, outdoors: boolean, volume: number) {
        if (this.disposed) return;
        if (volume <= 0) {
            if (this.amb && this.ctx) {
                const now = this.ctx.currentTime;
                this.amb.rainGain.gain.setTargetAtTime(0, now, 0.25);
                this.amb.windGain.gain.setTargetAtTime(0, now, 0.25);
            }
            return;
        }
        // Only spin up continuous loops once AudioContext already exists and is running (after a user gesture).
        if (!this.ctx || this.ctx.state !== 'running') return;
        const amb = this.ensureAmbience(this.ctx);
        if (!amb) return;

        const now = this.ctx.currentTime;
        const w = (weather || 'clear').toLowerCase();
        const strength = Math.max(0.25, Math.min(1.5, Number.isFinite(intensity) ? intensity : 1));
        const master = Math.max(0, Math.min(1, volume));
        const indoorMuffle = outdoors ? 1 : 0.36;

        let rainTarget = 0;
        let rainFreq = outdoors ? 2200 : 720;
        let windTarget = 0;
        let windFreq = outdoors ? 420 : 210;

        if (w === 'rain') {
            rainTarget = 0.055 * strength * indoorMuffle * master;
            rainFreq = outdoors ? 2400 : 680;
            windTarget = 0.015 * strength * indoorMuffle * master;
            windFreq = outdoors ? 360 : 180;
        } else if (w === 'storm') {
            rainTarget = 0.085 * strength * indoorMuffle * master;
            rainFreq = outdoors ? 2800 : 740;
            windTarget = 0.045 * strength * indoorMuffle * master;
            windFreq = outdoors ? 520 : 240;
            if (this.nextThunderAt === 0) {
                this.nextThunderAt = now + 5 + Math.random() * 8;
            } else if (now >= this.nextThunderAt) {
                this.nextThunderAt = now + 11 + Math.random() * 14;
                this.distantThunder(this.ctx, now, master * (outdoors ? 0.26 : 0.14));
            }
        } else if (w === 'snow' || w === 'sandstorm') {
            windTarget = (w === 'sandstorm' ? 0.055 : 0.036) * strength * indoorMuffle * master;
            windFreq = w === 'sandstorm' ? (outdoors ? 680 : 260) : (outdoors ? 480 : 210);
        } else if (w === 'fog' || w === 'overcast') {
            windTarget = outdoors ? 0.014 * strength * master : 0;
            windFreq = 300;
        } else {
            // Clear: subtle open-air breeze outdoors, quiet shelter indoors.
            windTarget = outdoors ? 0.009 * strength * master : 0;
            windFreq = 260;
        }

        if (w !== 'storm') this.nextThunderAt = 0;

        amb.rainFilter.frequency.setTargetAtTime(rainFreq, now, 0.4);
        amb.rainGain.gain.setTargetAtTime(rainTarget, now, 0.45);
        amb.windFilter.frequency.setTargetAtTime(windFreq, now, 0.5);
        amb.windGain.gain.setTargetAtTime(windTarget, now, 0.5);
    }

    /** Cleanly stops ambient audio loops and closes the context when leaving the game view. */
    dispose() {
        this.disposed = true;
        if (this.amb) {
            try { this.amb.rainSrc.stop(); } catch { /* already stopped */ }
            try { this.amb.windSrc.stop(); } catch { /* already stopped */ }
            try { this.amb.windLfo.stop(); } catch { /* already stopped */ }
            this.amb = null;
        }
        if (this.ctx) {
            void this.ctx.close().catch(() => undefined);
            this.ctx = null;
        }
        this.out = null;
    }

    private context(): Ctx | null {
        if (this.ctx) {
            if (this.ctx.state === 'suspended') void this.ctx.resume().catch(() => undefined);
            return this.ctx;
        }
        const Make = (globalThis as {AudioContext?: typeof AudioContext; webkitAudioContext?: typeof AudioContext}).AudioContext ??
            (globalThis as {webkitAudioContext?: typeof AudioContext}).webkitAudioContext;
        if (!Make) return null;
        try {
            this.ctx = new Make();
        } catch {
            return null;
        }
        this.out = this.ctx.createGain();
        this.out.connect(this.ctx.destination);
        // Two seconds of white noise (crisp transients) and pink-ish noise (warm wind/rain beds).
        const length = this.ctx.sampleRate * 2;
        this.noise = this.ctx.createBuffer(1, length, this.ctx.sampleRate);
        this.pinkNoise = this.ctx.createBuffer(1, length, this.ctx.sampleRate);
        const white = this.noise.getChannelData(0);
        const pink = this.pinkNoise.getChannelData(0);
        let b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
        for (let i = 0; i < length; ++i) {
            const w = Math.random() * 2 - 1;
            white[i] = w;
            b0 = 0.99886 * b0 + w * 0.0555179;
            b1 = 0.99332 * b1 + w * 0.0750759;
            b2 = 0.96900 * b2 + w * 0.1538520;
            b3 = 0.86650 * b3 + w * 0.3104856;
            b4 = 0.55000 * b4 + w * 0.5329522;
            b5 = -0.7616 * b5 - w * 0.0168980;
            pink[i] = Math.max(-1, Math.min(1, (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362) * 0.11));
            b6 = w * 0.115926;
        }
        return this.ctx;
    }

    private ensureAmbience(ctx: Ctx): AmbienceNodes | null {
        if (this.amb) return this.amb;
        if (!this.pinkNoise || !this.noise) return null;
        try {
            const rainSrc = ctx.createBufferSource();
            rainSrc.buffer = this.pinkNoise;
            rainSrc.loop = true;
            const rainFilter = ctx.createBiquadFilter();
            rainFilter.type = 'lowpass';
            rainFilter.frequency.value = 1800;
            rainFilter.Q.value = 0.7;
            const rainGain = ctx.createGain();
            rainGain.gain.value = 0;
            rainSrc.connect(rainFilter).connect(rainGain).connect(ctx.destination);
            rainSrc.start();

            const windSrc = ctx.createBufferSource();
            windSrc.buffer = this.pinkNoise;
            windSrc.loop = true;
            const windFilter = ctx.createBiquadFilter();
            windFilter.type = 'bandpass';
            windFilter.frequency.value = 360;
            windFilter.Q.value = 1.4;
            const windLfo = ctx.createOscillator();
            windLfo.type = 'sine';
            windLfo.frequency.value = 0.14;
            const windLfoDepth = ctx.createGain();
            windLfoDepth.gain.value = 95;
            windLfo.connect(windLfoDepth).connect(windFilter.frequency);
            const windGain = ctx.createGain();
            windGain.gain.value = 0;
            windSrc.connect(windFilter).connect(windGain).connect(ctx.destination);
            windSrc.start();
            windLfo.start();

            this.amb = {rainSrc, rainFilter, rainGain, windSrc, windFilter, windLfo, windLfoDepth, windGain};
            return this.amb;
        } catch {
            return null;
        }
    }

    private distantThunder(ctx: Ctx, at: number, peak: number) {
        if (!this.pinkNoise) return;
        const src = ctx.createBufferSource();
        src.buffer = this.pinkNoise;
        src.loop = true;
        const filter = ctx.createBiquadFilter();
        filter.type = 'lowpass';
        filter.frequency.setValueAtTime(160, at);
        filter.frequency.exponentialRampToValueAtTime(52, at + 2.6);
        const gain = ctx.createGain();
        gain.gain.setValueAtTime(0.0001, at);
        gain.gain.exponentialRampToValueAtTime(Math.max(0.01, peak), at + 0.22);
        gain.gain.exponentialRampToValueAtTime(Math.max(0.005, peak * 0.55), at + 0.95);
        gain.gain.exponentialRampToValueAtTime(0.0001, at + 2.8);
        src.connect(filter).connect(gain).connect(ctx.destination);
        src.start(at);
        src.stop(at + 2.9);
    }

    /** Noise through a filter, shaped by an envelope: `freq` may sweep from its first value to its second. */
    hiss(ctx: Ctx, at: number, length: number, peak: number, type: BiquadFilterType, freq: [number, number], q = 1, attack = 0.005) {
        if (!this.noise || !this.out) return;
        const src = ctx.createBufferSource();
        src.buffer = this.noise;
        const filter = ctx.createBiquadFilter();
        filter.type = type;
        filter.Q.value = q;
        filter.frequency.setValueAtTime(freq[0], at);
        filter.frequency.exponentialRampToValueAtTime(Math.max(20, freq[1]), at + length);
        const gain = ctx.createGain();
        gain.gain.setValueAtTime(0.0001, at);
        gain.gain.exponentialRampToValueAtTime(peak, at + attack);
        gain.gain.exponentialRampToValueAtTime(0.0001, at + length);
        src.connect(filter).connect(gain).connect(this.out);
        src.start(at, Math.random() * 0.5);
        src.stop(at + length + 0.05);
    }

    /** A tone, its pitch sliding from `from` to `to`, shaped by an envelope. */
    tone(ctx: Ctx, at: number, length: number, peak: number, from: number, to: number, type: OscillatorType = 'sine', attack = 0.005) {
        if (!this.out) return;
        const osc = ctx.createOscillator();
        osc.type = type;
        osc.frequency.setValueAtTime(from, at);
        osc.frequency.exponentialRampToValueAtTime(Math.max(20, to), at + length);
        const gain = ctx.createGain();
        gain.gain.setValueAtTime(0.0001, at);
        gain.gain.exponentialRampToValueAtTime(peak, at + attack);
        gain.gain.exponentialRampToValueAtTime(0.0001, at + length);
        osc.connect(gain).connect(this.out);
        osc.start(at);
        osc.stop(at + length + 0.05);
    }
}

const Recipes: Record<string, (s: Sound, ctx: Ctx, at: number) => void> = {
    // --- Menu & UI ---
    doorKnock: (s, ctx, at) => {
        // Three heavy, unmistakable wooden door pounds (low hollow timber body + sharp knuckle impact + resonant decay).
        for (const offset of [0, 0.34, 0.68]) {
            const t = at + offset;
            // Deep hollow door thud
            s.tone(ctx, t, 0.16, 0.58, 128, 46, 'triangle', 0.002);
            s.tone(ctx, t, 0.11, 0.42, 210, 74, 'sine', 0.002);
            // Sharp wooden knock transient
            s.hiss(ctx, t, 0.065, 0.42, 'bandpass', [1150, 380], 1.8, 0.001);
            // Secondary timber rattle/resonance
            s.tone(ctx, t + 0.014, 0.13, 0.24, 310, 145, 'square', 0.003);
        }
    },
    doorRattle: (s, ctx, at) => {
        // Bolted door handle jiggle + dull wood-on-latch thud.
        s.hiss(ctx, at, 0.055, 0.26, 'bandpass', [1800, 900], 2.4, 0.002);
        s.tone(ctx, at + 0.01, 0.08, 0.28, 185, 82, 'triangle', 0.002);
        s.hiss(ctx, at + 0.11, 0.06, 0.22, 'bandpass', [1600, 780], 2.2, 0.002);
        s.tone(ctx, at + 0.12, 0.09, 0.24, 155, 68, 'triangle', 0.002);
    },
    uiClick: (s, ctx, at) => {
        s.tone(ctx, at, 0.045, 0.09, 340, 210, 'triangle', 0.003);
        s.hiss(ctx, at, 0.028, 0.06, 'bandpass', [1900, 1200], 2.0, 0.002);
    },
    uiOpen: (s, ctx, at) => {
        s.hiss(ctx, at, 0.11, 0.09, 'bandpass', [900, 2200], 1.2, 0.015);
        s.tone(ctx, at + 0.01, 0.14, 0.08, 330, 440, 'sine', 0.015);
    },
    uiClose: (s, ctx, at) => {
        s.hiss(ctx, at, 0.09, 0.07, 'bandpass', [1700, 750], 1.2, 0.01);
        s.tone(ctx, at, 0.12, 0.07, 370, 247, 'sine', 0.01);
    },
    equip: (s, ctx, at) => {
        // Tactile leather strap pull + subtle brass buckle clink.
        s.hiss(ctx, at, 0.09, 0.16, 'lowpass', [950, 420], 0.9, 0.01);
        s.tone(ctx, at + 0.045, 0.13, 0.11, 1480, 1380, 'triangle', 0.004);
        s.tone(ctx, at + 0.065, 0.11, 0.08, 2217, 2140, 'sine', 0.004);
    },
    questStart: (s, ctx, at) => {
        s.tone(ctx, at, 0.55, 0.13, 293.66, 293.66, 'triangle', 0.03);
        s.tone(ctx, at + 0.12, 0.65, 0.14, 440, 440, 'triangle', 0.03);
        s.tone(ctx, at + 0.24, 0.72, 0.10, 587.33, 587.33, 'sine', 0.04);
    },
    questStep: (s, ctx, at) => {
        s.tone(ctx, at, 0.22, 0.11, 587.33, 587.33, 'sine', 0.01);
        s.tone(ctx, at + 0.09, 0.34, 0.11, 880, 880, 'sine', 0.01);
    },
    questDone: (s, ctx, at) => {
        s.tone(ctx, at, 0.45, 0.12, 293.66, 293.66, 'triangle', 0.02);
        s.tone(ctx, at + 0.11, 0.48, 0.12, 369.99, 369.99, 'triangle', 0.02);
        s.tone(ctx, at + 0.22, 0.55, 0.13, 440, 440, 'sine', 0.02);
        s.tone(ctx, at + 0.34, 0.75, 0.14, 587.33, 587.33, 'sine', 0.02);
    },

    // --- Exploration & Survival ---
    smell: (s, ctx, at) => {
        // Two soft wolf inhales catching scent on the wind.
        s.hiss(ctx, at, 0.13, 0.16, 'bandpass', [1100, 2100], 2.4, 0.03);
        s.hiss(ctx, at + 0.16, 0.15, 0.14, 'bandpass', [1300, 2400], 2.6, 0.03);
    },
    eat: (s, ctx, at) => {
        s.hiss(ctx, at, 0.07, 0.14, 'bandpass', [1800, 900], 1.6, 0.008);
        s.hiss(ctx, at + 0.11, 0.08, 0.12, 'bandpass', [1600, 850], 1.6, 0.008);
        s.tone(ctx, at + 0.18, 0.24, 0.08, 392, 440, 'sine', 0.03);
    },
    rest: (s, ctx, at) => {
        s.hiss(ctx, at, 0.32, 0.09, 'lowpass', [700, 320], 0.8, 0.08);
        s.tone(ctx, at + 0.05, 0.36, 0.07, 261.6, 220, 'sine', 0.06);
    },
    listen: (s, ctx, at) => {
        // Quiet rising ear-focus shimmer when activating Listen mode.
        s.tone(ctx, at, 0.18, 0.07, 520, 680, 'sine', 0.02);
        s.hiss(ctx, at, 0.12, 0.05, 'bandpass', [1800, 2600], 2.2, 0.02);
    },
    lightning: (s, ctx, at) => {
        // Sharp atmospheric lightning crack followed by deep rolling thunder boom.
        s.hiss(ctx, at, 0.14, 0.62, 'highpass', [1600, 650], 0.8, 0.003);
        s.hiss(ctx, at + 0.04, 0.45, 0.55, 'bandpass', [520, 140], 0.9, 0.015);
        s.tone(ctx, at + 0.05, 0.95, 0.48, 125, 38, 'triangle', 0.02);
        s.hiss(ctx, at + 0.22, 1.85, 0.44, 'lowpass', [220, 62], 0.7, 0.12);
        s.hiss(ctx, at + 0.85, 1.35, 0.28, 'lowpass', [160, 48], 0.8, 0.16);
    },

    // --- Magic / Gifts / Quickening ---
    magic: (s, ctx, at) => {
        s.hiss(ctx, at, 0.42, 0.15, 'bandpass', [1200, 3600], 2.2, 0.06);
        s.tone(ctx, at, 0.38, 0.12, 523.25, 783.99, 'sine', 0.02);
        s.tone(ctx, at + 0.07, 0.42, 0.10, 659.25, 1046.5, 'sine', 0.02);
        s.tone(ctx, at + 0.15, 0.48, 0.09, 987.77, 1318.5, 'triangle', 0.02);
    },
    quickened: (s, ctx, at) => {
        s.tone(ctx, at, 0.65, 0.22, 92, 185, 'triangle', 0.08);
        s.hiss(ctx, at + 0.04, 0.55, 0.22, 'bandpass', [900, 4200], 1.8, 0.08);
        s.tone(ctx, at + 0.08, 0.52, 0.14, 587.33, 1174.66, 'sine', 0.02);
        s.tone(ctx, at + 0.16, 0.58, 0.12, 880, 1760, 'sine', 0.02);
    },

    // --- Combat ---
    fightStart: (s, ctx, at) => {
        s.tone(ctx, at, 0.35, 0.26, 130, 75, 'triangle', 0.01);
        s.tone(ctx, at + 0.18, 0.48, 0.22, 196, 146.8, 'triangle', 0.02);
    },
    guard: (s, ctx, at) => {
        s.hiss(ctx, at, 0.07, 0.24, 'highpass', [1800, 1200], 1.1, 0.004);
        s.tone(ctx, at, 0.16, 0.18, 620, 390, 'triangle', 0.004);
    },
    shove: (s, ctx, at) => {
        s.tone(ctx, at, 0.24, 0.42, 135, 52, 'sine', 0.008);
        s.hiss(ctx, at + 0.02, 0.18, 0.26, 'lowpass', [680, 240], 0.9, 0.01);
    },
    // A snap of teeth and a thump of the body.
    bite: (s, ctx, at) => {
        s.hiss(ctx, at + 0.05, 0.07, 0.5, 'bandpass', [2400, 1400], 1.4);
        s.tone(ctx, at + 0.06, 0.12, 0.45, 150, 70);
    },
    graze: (s, ctx, at) => s.hiss(ctx, at + 0.05, 0.08, 0.28, 'bandpass', [2800, 1800], 1.2),
    // A blade through the air, and the cut.
    cut: (s, ctx, at) => {
        s.hiss(ctx, at, 0.16, 0.35, 'bandpass', [5200, 1600], 2.5, 0.03);
        s.hiss(ctx, at + 0.09, 0.08, 0.4, 'highpass', [2600, 2000], 0.8);
        s.tone(ctx, at + 0.1, 0.1, 0.25, 180, 90);
    },
    // A whiff: air, nothing struck.
    miss: (s, ctx, at) => s.hiss(ctx, at, 0.16, 0.18, 'bandpass', [800, 2600], 1.6, 0.04),
    // Fire: a roar that swells and fades, with crackle.
    fire: (s, ctx, at) => {
        s.hiss(ctx, at, 1.0, 0.45, 'lowpass', [500, 2200], 0.7, 0.12);
        s.hiss(ctx, at + 0.15, 0.85, 0.3, 'bandpass', [1400, 600], 1.0, 0.1);
        for (let i = 0; i < 6; ++i) s.hiss(ctx, at + 0.1 + i * 0.13 + Math.random() * 0.05, 0.03, 0.25, 'highpass', [3000, 3000], 0.7, 0.002);
    },
    // Heat gathering: a low rising hum.
    charge: (s, ctx, at) => s.tone(ctx, at, 0.7, 0.12, 110, 260, 'triangle', 0.2),
    burn: (s, ctx, at) => s.hiss(ctx, at, 0.14, 0.18, 'lowpass', [1600, 700], 0.8, 0.01),
    // A fall: a heavy thud and a breath out.
    down: (s, ctx, at) => {
        s.tone(ctx, at, 0.5, 0.6, 140, 45);
        s.hiss(ctx, at, 0.35, 0.3, 'lowpass', [420, 160], 0.7, 0.01);
    },
    // Up again: two notes rising.
    rise: (s, ctx, at) => {
        s.tone(ctx, at, 0.18, 0.14, 392, 392);
        s.tone(ctx, at + 0.12, 0.25, 0.14, 523, 523);
    },
    truce: (s, ctx, at) => s.tone(ctx, at, 0.4, 0.1, 440, 440, 'triangle', 0.05),
    over: (s, ctx, at) => {
        s.tone(ctx, at, 0.5, 0.12, 330, 330, 'triangle', 0.02);
        s.tone(ctx, at + 0.18, 0.6, 0.12, 494, 494, 'triangle', 0.02);
    },
    // One's own turn: a soft two-note chime.
    turn: (s, ctx, at) => {
        s.tone(ctx, at, 0.35, 0.12, 784, 784, 'sine', 0.01);
        s.tone(ctx, at + 0.09, 0.45, 0.1, 1175, 1175, 'sine', 0.01);
    },
    // Scripted world acoustics: muffled footsteps, clinking chains, bronze alarm/abbey bell, stone latch sliding.
    footstep: (s, ctx, at) => {
        s.hiss(ctx, at, 0.06, 0.16, 'bandpass', [900, 420], 1.1, 0.006);
        s.tone(ctx, at + 0.01, 0.07, 0.14, 115, 62, 'sine', 0.004);
    },
    chainRattle: (s, ctx, at) => {
        s.hiss(ctx, at, 0.08, 0.18, 'highpass', [2800, 2200], 1.4, 0.004);
        s.tone(ctx, at + 0.03, 0.09, 0.12, 1680, 1240, 'triangle', 0.003);
        s.hiss(ctx, at + 0.11, 0.09, 0.15, 'highpass', [2600, 1900], 1.3, 0.004);
    },
    bellToll: (s, ctx, at) => {
        s.tone(ctx, at, 1.35, 0.24, 220, 218, 'triangle', 0.01);
        s.tone(ctx, at, 1.1, 0.14, 440, 438, 'sine', 0.01);
        s.tone(ctx, at + 0.02, 0.75, 0.08, 659.25, 656, 'sine', 0.01);
    },
    stoneSlide: (s, ctx, at) => {
        s.hiss(ctx, at, 0.42, 0.22, 'lowpass', [520, 260], 0.9, 0.04);
        s.tone(ctx, at + 0.04, 0.34, 0.18, 96, 68, 'triangle', 0.03);
    },
};

export const SoundCues = Object.keys(Recipes);
