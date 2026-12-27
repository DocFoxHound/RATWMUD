#!/usr/bin/env node
// Reusable autonomous playtest harness for Run Against the World.
// Lets an AI agent (or human via CLI) play the live browser client purely through vision (screenshots)
// and real mouse/keyboard inputs, while recording the entire unscripted session to MP4.
//
// Usage:
//   Daemon (starts Chromium, prepares fresh test wolf on character select, records lossless frames):
//     node tools/playtest_harness.mjs daemon --game-port 17899 --control-port 17910 \
//       --session-dir /tmp/ratw-playtest --out-mp4 /path/to/playtest.mp4 \
//       --origin "Street Thief" --wolf "Kestrel"
//
//   Client commands (used by an autonomous AI player):
//     node tools/playtest_harness.mjs look [--control-port 17910]
//     node tools/playtest_harness.mjs click <x> <y>
//     node tools/playtest_harness.mjs rightclick <x> <y>
//     node tools/playtest_harness.mjs hover <x> <y>
//     node tools/playtest_harness.mjs move <w|a|s|d|wa|wd|sa|sd> [ms=700]
//     node tools/playtest_harness.mjs key <KeyName>
//     node tools/playtest_harness.mjs type <text...>
//     node tools/playtest_harness.mjs wait [ms=1500]
//     node tools/playtest_harness.mjs stop

import {createRequire} from 'node:module';
import http from 'node:http';
import {mkdirSync, writeFileSync} from 'node:fs';
import {execFileSync} from 'node:child_process';
import path from 'node:path';

const sleep = ms => new Promise(r => setTimeout(r, ms));

function parseFlags(argv) {
    const pos = [], flags = {};
    for (let i = 0; i < argv.length; ++i) {
        if (argv[i].startsWith('--')) {
            const k = argv[i].slice(2);
            const v = argv[i + 1] && !argv[i + 1].startsWith('--') ? argv[++i] : 'true';
            flags[k] = v;
        } else pos.push(argv[i]);
    }
    return {pos, flags};
}

const {pos, flags} = parseFlags(process.argv.slice(2));
const cmd = pos[0] || 'look';
const CONTROL_PORT = Number(flags['control-port'] || process.env.PLAYTEST_CONTROL_PORT || 17910);

if (cmd !== 'daemon') {
    const body = {cmd, args: pos.slice(1)};
    const res = await fetch(`http://127.0.0.1:${CONTROL_PORT}/act`, {
        method: 'POST',
        headers: {'content-type': 'application/json'},
        body: JSON.stringify(body),
    }).catch(err => {
        console.error(`Harness daemon not reachable on 127.0.0.1:${CONTROL_PORT}: ${err.message}`);
        process.exit(1);
    });
    const data = await res.json();
    if (!data.ok) {
        console.error('ERROR:', data.error || 'unknown error');
        process.exit(1);
    }
    console.log(data.message);
    process.exit(0);
}

// =========================================================================
// DAEMON MODE
// =========================================================================
const GAME_PORT = Number(flags['game-port'] || 17899);
const SESSION_DIR = flags['session-dir'] || '/tmp/ratw-playtest';
const OUT_MP4 = flags['out-mp4'] || path.join(SESSION_DIR, 'playtest.mp4');
const ORIGIN = flags['origin'] || 'Street Thief';
const WOLF_NAME = flags['wolf'] || 'Kestrel';
const USERNAME = flags['user'] || ('aiplayer_' + Math.random().toString(36).slice(2, 7));
const SHOT_PATH = path.join(SESSION_DIR, 'view.png');
const FRAMES_DIR = path.join(SESSION_DIR, 'frames');
mkdirSync(FRAMES_DIR, {recursive: true});

const require = createRequire('/home/martinb/.npm/_npx/9833c18b2d85bc59/node_modules/playwright/package.json');
const {chromium} = require('playwright');

const browser = await chromium.launch({
    headless: true,
    executablePath: '/home/martinb/.cache/ms-playwright/chromium-1243/chrome-linux64/chrome',
    args: ['--no-sandbox', '--use-gl=angle', '--use-angle=swiftshader'],
});

// Pre-create test wolf before recording so the AI player starts cleanly on the Character Select screen!
{
    const setupCtx = await browser.newContext({viewport: {width: 1280, height: 720}});
    const sp = await setupCtx.newPage();
    await sp.goto(`http://127.0.0.1:${GAME_PORT}/`, {waitUntil: 'domcontentloaded'});
    await sleep(650);
    await sp.locator('button', {hasText: /Create an account/i}).first().click();
    await sleep(250);
    await sp.locator('input[type="text"], input[name="username"]').first().fill(USERNAME);
    const pws = sp.locator('input[type="password"]');
    for (let i = 0; i < await pws.count(); ++i) await pws.nth(i).fill('PlaytestPass123!');
    await sp.locator('button', {hasText: /^CREATE ACCOUNT$/i}).first().click();
    await sleep(900);
    await sp.locator('button', {hasText: /Create a character|MAKE A WOLF/i}).first().click();
    await sleep(500);
    const originTab = sp.locator('button.tab', {hasText: /Opening Quest/i}).first();
    if (await originTab.isVisible().catch(() => false)) {
        await originTab.click();
        await sleep(300);
        const card = sp.locator('button, .origin-card, .card', {hasText: new RegExp(ORIGIN, 'i')}).first();
        if (await card.isVisible().catch(() => false)) {
            await card.click();
            await sleep(250);
        }
    }
    await sp.locator('button.tab', {hasText: /Name/i}).first().click();
    await sleep(250);
    await sp.locator('input[type="text"]').first().fill(WOLF_NAME);
    await sp.locator('button', {hasText: /REVIEW CHARACTER/i}).first().click();
    await sleep(300);
    await sp.locator('button', {hasText: /CONFIRM & CREATE/i}).first().click();
    await sleep(850);
    await setupCtx.close();
}

const context = await browser.newContext({viewport: {width: 1280, height: 720}});
const page = await context.newPage();
page.on('pageerror', e => console.error('[pageerror]', e.message));

async function installCursor() {
    await page.evaluate(() => {
        if (document.getElementById('harness-cursor')) return;
        const c = document.createElement('div');
        c.id = 'harness-cursor';
        c.style.cssText = 'position:fixed;left:640px;top:360px;width:18px;height:18px;border-radius:50%;' +
            'border:2px solid #f8e5ba;background:rgba(217,182,123,0.42);pointer-events:none;z-index:20000;' +
            'transform:translate(-50%,-50%);box-shadow:0 0 10px rgba(0,0,0,0.75);transition:transform 0.08s ease;';
        document.body.appendChild(c);
        window.addEventListener('mousemove', e => {
            c.style.left = e.clientX + 'px';
            c.style.top = e.clientY + 'px';
        }, {passive: true});
        window.addEventListener('mousedown', () => { c.style.transform = 'translate(-50%,-50%) scale(0.72)'; }, {passive: true});
        window.addEventListener('mouseup', () => { c.style.transform = 'translate(-50%,-50%) scale(1)'; }, {passive: true});
    }).catch(() => {});
}

// Sign in to the Character Select screen
await page.goto(`http://127.0.0.1:${GAME_PORT}/`, {waitUntil: 'domcontentloaded'});
await sleep(550);
await page.locator('input[type="text"], input[name="username"]').first().fill(USERNAME);
await page.locator('input[type="password"]').first().fill('PlaytestPass123!');
await page.locator('button', {hasText: /^SIGN IN$/i}).first().click();
await page.waitForSelector('button[data-action="enter"]', {timeout: 15000});
await installCursor();
await sleep(400);

// Start lossless PNG screencast capture with automatic think-pause trimming:
// frames are ONLY recorded while an action or explicit `wait` is running, so AI thinking time
// between CLI commands is cleanly paused out of the encoded MP4!
const cdp = await context.newCDPSession(page);
const frames = [];
let frameIdx = 0;
let recording = false;
let newSegment = true;
let lastWallT = 0;
let virtualT = 0;

function startRecording() {
    if (!recording) {
        recording = true;
        newSegment = true;
    }
}

function stopRecording() {
    recording = false;
}

cdp.on('Page.screencastFrame', async ev => {
    try {
        if (recording) {
            const now = Date.now() / 1000;
            if (frames.length === 0) {
                virtualT = 0;
            } else if (newSegment) {
                // Smooth short beat bridging across a trimmed AI think pause.
                virtualT += 0.16;
            } else {
                const dt = Math.max(0.02, Math.min(0.45, now - lastWallT));
                virtualT += dt;
            }
            newSegment = false;
            lastWallT = now;
            const idx = ++frameIdx;
            const file = path.join(FRAMES_DIR, `f_${String(idx).padStart(5, '0')}.png`);
            writeFileSync(file, Buffer.from(ev.data, 'base64'));
            frames.push({file, t: virtualT});
        }
        await cdp.send('Page.screencastFrameAck', {sessionId: ev.sessionId});
    } catch {}
});
await cdp.send('Page.startScreencast', {
    format: 'png', maxWidth: 1280, maxHeight: 720, everyNthFrame: 1,
});

async function snap() {
    await installCursor();
    await page.screenshot({path: SHOT_PATH});
    return SHOT_PATH;
}

// Capture a brief opening beat of the starting screen, then pause while waiting for the first command.
startRecording();
await installCursor();
await sleep(500);
await snap();
stopRecording();

const KeyMap = {
    w: 'KeyW', a: 'KeyA', s: 'KeyS', d: 'KeyD',
    x: 'KeyX', l: 'KeyL', i: 'KeyI', c: 'KeyC', m: 'KeyM', t: 'KeyT',
    escape: 'Escape', esc: 'Escape', enter: 'Enter', space: 'Space',
    '1': 'Digit1', '2': 'Digit2', '3': 'Digit3', '4': 'Digit4', '5': 'Digit5',
};

let actionCount = 0;
let stopping = false;

async function handleAction(cmdName, args) {
    ++actionCount;
    const tag = `[#${actionCount} ${cmdName} ${args.join(' ')}]`;
    console.log(tag);
    if (cmdName === 'look') {
        const p = await snap();
        return `Screenshot updated: ${p} (1280x720)`;
    }
    startRecording();
    try {
        await installCursor();
        if (cmdName === 'click' || cmdName === 'rightclick' || cmdName === 'hover') {
            const x = Math.max(0, Math.min(1279, Number(args[0])));
            const y = Math.max(0, Math.min(719, Number(args[1])));
            if (!Number.isFinite(x) || !Number.isFinite(y)) throw new Error('Coordinates must be numbers: x y');
            await page.mouse.move(x, y, {steps: 14});
            if (cmdName === 'hover') {
                await sleep(500);
            } else {
                await sleep(180);
                await page.mouse.click(x, y, {button: cmdName === 'rightclick' ? 'right' : 'left'});
                await sleep(750);
            }
            const p = await snap();
            return `${cmdName} at (${x}, ${y}) complete. Screenshot: ${p}`;
        }
        if (cmdName === 'move') {
            const dir = String(args[0] || '').toLowerCase();
            const ms = Math.max(100, Math.min(4000, Number(args[1] || 700)));
            const keys = [...dir].map(ch => KeyMap[ch]).filter(Boolean);
            if (!keys.length) throw new Error('Direction must be combinations of w, a, s, d (e.g. w, a, s, d, wd, sa)');
            for (const k of keys) await page.keyboard.down(k);
            await sleep(ms);
            for (const k of keys) await page.keyboard.up(k);
            await sleep(350);
            const p = await snap();
            return `Moved '${dir}' for ${ms}ms. Screenshot: ${p}`;
        }
        if (cmdName === 'key') {
            const raw = String(args[0] || '');
            const code = KeyMap[raw.toLowerCase()] || raw;
            if (!code) throw new Error('Provide a key name, e.g. X, L, Escape, 1');
            await page.keyboard.press(code);
            await sleep(600);
            const p = await snap();
            return `Pressed key '${code}'. Screenshot: ${p}`;
        }
        if (cmdName === 'type') {
            const text = args.join(' ');
            await page.keyboard.type(text, {delay: 35});
            await sleep(400);
            const p = await snap();
            return `Typed "${text}". Screenshot: ${p}`;
        }
        if (cmdName === 'scroll') {
            const x = Math.max(0, Math.min(1279, Number(args[0] ?? 640)));
            const y = Math.max(0, Math.min(719, Number(args[1] ?? 360)));
            const dy = Number(args[2] ?? 360);
            await page.mouse.move(x, y, {steps: 8});
            await page.mouse.wheel(0, dy);
            await sleep(450);
            const p = await snap();
            return `Scrolled (${x}, ${y}) by dy=${dy}. Screenshot: ${p}`;
        }
        if (cmdName === 'wait') {
            const ms = Math.max(100, Math.min(6500, Number(args[0] || 1500)));
            await sleep(ms);
            const p = await snap();
            return `Waited ${ms}ms. Screenshot: ${p}`;
        }
        throw new Error(`Unknown command '${cmdName}'. Use: look, click, rightclick, hover, move, key, type, scroll, wait, stop`);
    } finally {
        stopRecording();
    }
}

let queue = Promise.resolve();

const server = http.createServer((req, res) => {
    if (req.method !== 'POST' || req.url !== '/act') {
        res.writeHead(404);
        res.end();
        return;
    }
    let raw = '';
    req.on('data', chunk => { raw += chunk; });
    req.on('end', () => {
        let parsed;
        try { parsed = JSON.parse(raw); } catch {
            res.writeHead(400, {'content-type': 'application/json'});
            res.end(JSON.stringify({ok: false, error: 'Invalid JSON'}));
            return;
        }
        if (parsed.cmd === 'stop') {
            if (stopping) {
                res.writeHead(200, {'content-type': 'application/json'});
                res.end(JSON.stringify({ok: true, message: 'Already stopping.'}));
                return;
            }
            stopping = true;
            queue = queue.then(async () => {
                recording = false;
                try { await cdp.send('Page.stopScreencast'); } catch {}
                await context.close();
                await browser.close();
                // Encode lossless frames into crisp 24fps H.264 MP4 (capping idle AI think gaps at 1.2s so video flows cleanly!).
                if (frames.length > 1) {
                    let concat = 'ffconcat version 1.0\n';
                    for (let i = 0; i < frames.length; ++i) {
                        const rawDur = i + 1 < frames.length ? (frames[i + 1].t - frames[i].t) : 0.7;
                        const dur = Math.max(0.025, Math.min(1.2, rawDur));
                        concat += `file '${frames[i].file}'\nduration ${dur.toFixed(4)}\n`;
                    }
                    concat += `file '${frames[frames.length - 1].file}'\n`;
                    const manifest = path.join(SESSION_DIR, 'frames.ffconcat');
                    writeFileSync(manifest, concat);
                    execFileSync('ffmpeg', [
                        '-y', '-f', 'concat', '-safe', '0', '-i', manifest,
                        '-vf', 'fps=24,scale=1280:720:force_original_aspect_ratio=decrease,pad=1280:720:(ow-iw)/2:(oh-ih)/2',
                        '-c:v', 'libopenh264', '-b:v', '2600k', '-pix_fmt', 'yuv420p', '-movflags', '+faststart',
                        OUT_MP4,
                    ], {stdio: 'inherit'});
                }
                res.writeHead(200, {'content-type': 'application/json'});
                res.end(JSON.stringify({ok: true, message: `Stopped & encoded ${frames.length} frames to ${OUT_MP4}`}));
                server.close(() => process.exit(0));
            });
            return;
        }
        queue = queue.then(async () => {
            try {
                const msg = await handleAction(parsed.cmd, parsed.args || []);
                res.writeHead(200, {'content-type': 'application/json'});
                res.end(JSON.stringify({ok: true, message: msg}));
            } catch (err) {
                res.writeHead(400, {'content-type': 'application/json'});
                res.end(JSON.stringify({ok: false, error: err.message}));
            }
        });
    });
});

server.listen(CONTROL_PORT, '127.0.0.1', () => {
    console.log(`HARNESS_READY port=${CONTROL_PORT} shot=${SHOT_PATH} wolf=${WOLF_NAME}`);
});
