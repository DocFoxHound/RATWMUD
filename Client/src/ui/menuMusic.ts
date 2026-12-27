// Unified multi-track music controller for Run Against the World:
// - 'menu': Main screen theme (plays across login, main menu, servers, character select & creator)
// - 'ridgemere': Quiet background theme while exploring Ridgemere (including city interiors & Sump intro)
// - 'battle': High-energy combat anthem while in an active fight, crossfading smoothly back when the fight ends
//
// Respects both the saved master sound volume ('ratw.sound') and the dedicated music mute toggle
// ('ratw.menuMusicMuted'), handles browser autoplay unlock seamlessly on first gesture, and crossfades
// cleanly between tracks without hard cuts.

export type MusicTrackId = 'none' | 'menu' | 'ridgemere' | 'battle';

interface TrackSpec {
    url: string;
    gain: number;
    fadeInMs: number;
    fadeOutMs: number;
    restartOnEnter: boolean;
}

const TRACKS: Record<Exclude<MusicTrackId, 'none'>, TrackSpec> = {
    menu: {
        url: './audio/main-menu.mp3',
        gain: 0.42,
        fadeInMs: 1100,
        fadeOutMs: 1000,
        restartOnEnter: false,
    },
    ridgemere: {
        url: './audio/ridgemere-theme.mp3',
        gain: 0.18,         // Quiet atmospheric background bed underneath weather & dialogue
        fadeInMs: 2000,
        fadeOutMs: 1400,
        restartOnEnter: false,
    },
    battle: {
        url: './audio/battle-theme.mp3',
        gain: 0.36,
        fadeInMs: 450,      // Brisk entry when combat erupts
        fadeOutMs: 1200,
        restartOnEnter: true,
    },
};

const MUTE_KEY = 'ratw.menuMusicMuted';
const SOUND_KEY = 'ratw.sound';

function readSoundVolume(): number {
    try {
        const stored = localStorage.getItem(SOUND_KEY);
        if (stored !== null && Number.isFinite(Number(stored))) {
            return Math.max(0, Math.min(1, Number(stored)));
        }
    } catch { /* ignore */ }
    return 0.6;
}

function readMuted(): boolean {
    try {
        return localStorage.getItem(MUTE_KEY) === '1';
    } catch {
        return false;
    }
}

function writeMuted(muted: boolean) {
    try {
        localStorage.setItem(MUTE_KEY, muted ? '1' : '0');
    } catch { /* ignore */ }
}

interface Channel {
    audio: HTMLAudioElement;
    fadeRaf: number;
    targetVol: number;
}

class MusicController {
    private channels = new Map<Exclude<MusicTrackId, 'none'>, Channel>();
    private inMenu = false;
    private worldTrack: MusicTrackId = 'none';
    private activeTrack: MusicTrackId = 'none';
    private masterVolume = readSoundVolume();
    private muted = readMuted();
    private unlockBound = false;
    private listeners = new Set<() => void>();

    /** Called when FrontDoor opens (title / login / main menu / server browser / character select & creator). */
    enterMenu() {
        this.inMenu = true;
        this.muted = readMuted();
        this.masterVolume = readSoundVolume();
        this.syncDesired(true);
        this.notify();
    }

    /** Called when FrontDoor closes (entering a world): smoothly fades out the main menu theme. */
    leaveMenu() {
        this.inMenu = false;
        this.syncDesired(true);
        this.notify();
    }

    /** Called each frame from GameView to keep Ridgemere & battle music smoothly synced with world state & volume. */
    setWorldState(inBattle: boolean, inRidgemere: boolean, masterVolume: number) {
        const nextTrack: MusicTrackId = inBattle ? 'battle' : inRidgemere ? 'ridgemere' : 'none';
        const clampedVol = Math.max(0, Math.min(1, Number.isFinite(masterVolume) ? masterVolume : readSoundVolume()));
        const trackChanged = nextTrack !== this.worldTrack;
        const volChanged = Math.abs(clampedVol - this.masterVolume) > 0.005;
        if (!trackChanged && !volChanged) return;
        this.worldTrack = nextTrack;
        this.masterVolume = clampedVol;
        if (!this.inMenu) {
            this.syncDesired(trackChanged);
            if (volChanged) this.notify();
        }
    }

    /** Called when GameView destroys (returning to character select / main menu). */
    leaveWorld() {
        this.worldTrack = 'none';
        if (!this.inMenu) this.syncDesired(true);
    }

    isMuted(): boolean {
        return this.muted || this.masterVolume <= 0;
    }

    toggleMute(): boolean {
        const wasEffectivelyMuted = this.isMuted();
        this.muted = !wasEffectivelyMuted;
        writeMuted(this.muted);
        if (!this.muted && this.masterVolume <= 0) {
            // If master sound was at 0, nudge it to quiet so unmuting actually plays music.
            this.masterVolume = 0.45;
            try { localStorage.setItem(SOUND_KEY, '0.45'); } catch { /* ignore */ }
        }
        this.syncDesired(true);
        this.notify();
        return this.isMuted();
    }

    onChange(fn: () => void): () => void {
        this.listeners.add(fn);
        return () => this.listeners.delete(fn);
    }

    private notify() {
        for (const fn of this.listeners) fn();
    }

    private desiredTrack(): MusicTrackId {
        if (this.muted || this.masterVolume <= 0) return 'none';
        if (this.inMenu) return 'menu';
        return this.worldTrack;
    }

    private volumeFor(id: Exclude<MusicTrackId, 'none'>): number {
        if (this.muted || this.masterVolume <= 0) return 0;
        return Math.max(0, Math.min(1, this.masterVolume * TRACKS[id].gain));
    }

    private ensureChannel(id: Exclude<MusicTrackId, 'none'>): Channel | null {
        if (typeof Audio === 'undefined') return null;
        let ch = this.channels.get(id);
        if (!ch) {
            const audio = new Audio(TRACKS[id].url);
            audio.loop = true;
            audio.preload = 'auto';
            audio.volume = 0;
            ch = {audio, fadeRaf: 0, targetVol: 0};
            this.channels.set(id, ch);
        }
        return ch;
    }

    private syncDesired(trackTransition: boolean) {
        const want = this.desiredTrack();
        const prev = this.activeTrack;
        this.activeTrack = want;

        // Fade down any other playing channels cleanly.
        for (const [id, ch] of this.channels) {
            if (id !== want) {
                const spec = TRACKS[id];
                const fadeMs = want === 'battle' ? Math.min(spec.fadeOutMs, 650) : spec.fadeOutMs;
                const reset = id === 'battle' || id === 'menu';
                this.fadeOutChannel(ch, fadeMs, reset);
            }
        }

        if (want === 'none') {
            this.detachUnlock();
            return;
        }

        const ch = this.ensureChannel(want);
        if (!ch) return;
        const spec = TRACKS[want];
        const target = this.volumeFor(want);
        if (target <= 0) return;

        if (trackTransition && prev !== want && spec.restartOnEnter) {
            try { ch.audio.currentTime = 0; } catch { /* ignore */ }
        }

        if (!ch.audio.paused) {
            this.fadeChannel(ch, target, trackTransition ? spec.fadeInMs : 280);
            return;
        }

        ch.audio.volume = 0;
        const p = ch.audio.play();
        if (p && typeof p.then === 'function') {
            p.then(() => {
                if (this.activeTrack !== want || this.isMuted()) {
                    ch.audio.pause();
                    return;
                }
                this.detachUnlock();
                this.fadeChannel(ch, this.volumeFor(want), spec.fadeInMs);
            }).catch(() => {
                if (this.activeTrack === want && !this.isMuted()) this.attachUnlock();
            });
        } else {
            this.fadeChannel(ch, target, spec.fadeInMs);
        }
    }

    private onFirstGesture = () => {
        this.detachUnlock();
        if (this.activeTrack !== 'none' && !this.isMuted()) {
            this.syncDesired(false);
        }
    };

    private attachUnlock() {
        if (this.unlockBound || typeof window === 'undefined') return;
        this.unlockBound = true;
        window.addEventListener('pointerdown', this.onFirstGesture, {passive: true});
        window.addEventListener('keydown', this.onFirstGesture, {passive: true});
    }

    private detachUnlock() {
        if (!this.unlockBound || typeof window === 'undefined') return;
        this.unlockBound = false;
        window.removeEventListener('pointerdown', this.onFirstGesture);
        window.removeEventListener('keydown', this.onFirstGesture);
    }

    private cancelFade(ch: Channel) {
        if (ch.fadeRaf && typeof cancelAnimationFrame === 'function') {
            cancelAnimationFrame(ch.fadeRaf);
        }
        ch.fadeRaf = 0;
    }

    private fadeChannel(ch: Channel, to: number, durationMs: number, onDone?: () => void) {
        this.cancelFade(ch);
        ch.targetVol = Math.max(0, Math.min(1, to));
        const from = ch.audio.volume;
        if (durationMs <= 0 || typeof requestAnimationFrame !== 'function') {
            ch.audio.volume = ch.targetVol;
            onDone?.();
            return;
        }
        const started = performance.now();
        const step = (now: number) => {
            const t = Math.max(0, Math.min(1, (now - started) / durationMs));
            ch.audio.volume = Math.max(0, Math.min(1, from + (ch.targetVol - from) * t));
            if (t < 1) {
                ch.fadeRaf = requestAnimationFrame(step);
            } else {
                ch.fadeRaf = 0;
                onDone?.();
            }
        };
        ch.fadeRaf = requestAnimationFrame(step);
    }

    private fadeOutChannel(ch: Channel, durationMs: number, resetTime: boolean) {
        if (ch.audio.paused) {
            this.cancelFade(ch);
            ch.audio.volume = 0;
            if (resetTime) {
                try { ch.audio.currentTime = 0; } catch { /* ignore */ }
            }
            return;
        }
        this.fadeChannel(ch, 0, durationMs, () => {
            ch.audio.pause();
            if (resetTime) {
                try { ch.audio.currentTime = 0; } catch { /* ignore */ }
            }
        });
    }
}

export const gameMusic = new MusicController();
export const menuMusic = gameMusic;
