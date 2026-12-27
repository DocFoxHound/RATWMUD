import assert from 'node:assert/strict';
import test from 'node:test';
import {gameMusic} from './menuMusic.ts';
import {GameState} from '../game/state.ts';

class FakeAudio {
    static instances: FakeAudio[] = [];
    src: string;
    loop = false;
    preload = '';
    volume = 0;
    paused = true;
    currentTime = 0;
    constructor(url: string) {
        this.src = url;
        FakeAudio.instances.push(this);
    }
    play() {
        this.paused = false;
        return Promise.resolve();
    }
    pause() {
        this.paused = true;
    }
}

test('music controller switches cleanly between main menu, quiet Ridgemere theme, and battle theme', async () => {
    const prevAudio = (globalThis as Record<string, unknown>).Audio;
    const prevStorage = (globalThis as Record<string, unknown>).localStorage;
    const store = new Map<string, string>([['ratw.sound', '0.6'], ['ratw.menuMusicMuted', '0']]);
    (globalThis as Record<string, unknown>).Audio = FakeAudio;
    (globalThis as Record<string, unknown>).localStorage = {
        getItem: (k: string) => store.get(k) ?? null,
        setItem: (k: string, v: string) => { store.set(k, v); },
    };
    FakeAudio.instances = [];

    try {
        // 1. Main screen plays main-menu.mp3
        gameMusic.enterMenu();
        await Promise.resolve();
        const menuAudio = FakeAudio.instances.find(a => a.src.includes('main-menu.mp3'));
        assert.ok(menuAudio, 'menu audio element created');
        assert.equal(menuAudio.paused, false);
        assert.ok(menuAudio.volume > 0.2, 'menu volume active');

        // 2. Entering Ridgemere fades out menu and starts quiet Ridgemere background theme
        gameMusic.leaveMenu();
        gameMusic.setWorldState(false, true, 0.6);
        await Promise.resolve();
        const ridgeAudio = FakeAudio.instances.find(a => a.src.includes('ridgemere-theme.mp3'));
        assert.ok(ridgeAudio, 'ridgemere theme created');
        assert.equal(menuAudio.paused, true, 'menu paused on leave');
        assert.equal(ridgeAudio.paused, false, 'ridgemere theme plays in Ridgemere');
        assert.ok(ridgeAudio.volume > 0 && ridgeAudio.volume < menuAudio.volume + 0.15, 'ridgemere plays quietly in background');

        // 3. Battle starts -> switches to battle-theme.mp3 and pauses Ridgemere theme
        gameMusic.setWorldState(true, true, 0.6);
        await Promise.resolve();
        const battleAudio = FakeAudio.instances.find(a => a.src.includes('battle-theme.mp3'));
        assert.ok(battleAudio, 'battle theme created');
        assert.equal(battleAudio.paused, false, 'battle theme plays in combat');
        assert.equal(ridgeAudio.paused, true, 'ridgemere pauses during battle');
        assert.ok(battleAudio.volume > ridgeAudio.volume, 'battle theme louder than quiet town bed');

        // 4. Battle ends -> returns to Ridgemere theme
        gameMusic.setWorldState(false, true, 0.6);
        await Promise.resolve();
        assert.equal(battleAudio.paused, true, 'battle theme stops after fight');
        assert.equal(ridgeAudio.paused, false, 'ridgemere resumes after fight');

        // 5. Mute toggle silences active track
        assert.equal(gameMusic.toggleMute(), true);
        assert.equal(ridgeAudio.paused, true);
        assert.equal(gameMusic.toggleMute(), false);
        await Promise.resolve();
        assert.equal(ridgeAudio.paused, false);

        gameMusic.leaveWorld();
    } finally {
        (globalThis as Record<string, unknown>).Audio = prevAudio;
        (globalThis as Record<string, unknown>).localStorage = prevStorage;
    }
});

test('GameState.isInRidgemere matches server region, Ridgemere cell ids, and Sump/Knucklebones instances', () => {
    const composer = {
        get text() { return ''; }, set text(_: string) {},
        get caret() { return 0; }, set caret(_: number) {},
        focus() {}, blur() {}, insertNewline() {}, replaceRange() {},
    };
    const s = new GameState(() => {}, composer);
    s.cellRegion = 'Ridgemere';
    assert.equal(s.isInRidgemere(), true);
    s.cellRegion = '';
    s.cellId = 'inst_sump_wolf1';
    assert.equal(s.isInRidgemere(), true);
    s.cellId = 'w_greenholt_1_1';
    s.cellName = 'Greenholt Meadow';
    assert.equal(s.isInRidgemere(), false);
});
