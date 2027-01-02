// Drawing the game screen: SRatwGame::OnPaint and its helpers (UI/SRatwGame.cpp), call for call, on a 1600×1000
// canvas. Reads the state; records click targets (state.hits) and where the map is (state.mapRect and friends).
import {actorPoint} from './cinematic.ts';
import {css, lerp, rgb, scale, transparent, withAlpha, type Color} from '../ui/color.ts';
import {contains, rect, type Painter, type Point, type Rect} from '../ui/painter.ts';
import {Amber, Blue, Ink, Line, Muted, Panel, Paper, Raised, Sage, speakingColor, font} from '../ui/theme.ts';
import {arr, bool, boundedNum, clamp, isObject, num, obj, objects, str, wholeCount, wrapCoordinate, type Json} from './json.ts';
import {elevationLabel, scentLabel, windLabel} from './labels.ts';
import {Size as SheetSize, type Art, type Sheets} from './weatherArt.ts';
import {entityExpression, type EntityView, type GameState} from './state.ts';
import {screenRect, screenTile} from './screen.ts';
import {apart, chanceFrom, coverTile, coneTiles, FamilyColours, giftArea, myTurn, octant, octantGap, pathTo, placeAt, stepToward, strikeFrom, type BattleView,
    type FighterView} from './battle.ts';
import type {Mark} from './fightFx.ts';
import {fitScale, MapRenderer, wolfInWorld} from './minimap.ts';
import {realmFit} from './realm.ts';
import {bubbleText, dotLift, stackBubbles, type BubbleBox} from './bubbles.ts';
import {drawPortrait, type Portraits} from '../ui/portrait.ts';
import {paintUpperTiles} from '../../../Data/Visuals/blockTexture.ts';

/** How a home's stores are drawn (doc 36). */
const StoreGlyphs: Record<string, string> = {larder: '%', chest: '=', wardrobe: 'H', woodpile: '#'};
import {groundIllumination, pageSurface, snapToDevice, TerrainLayer, terrainInfo, type Surface, type SurfaceFactory} from './terrainLayer.ts';
import {FieldSheetLeast, KindOfLetter, seamOffset, WeatherKinds, type WeatherFieldView} from './ambient.ts';
import {nightColor, nightLevel} from './lights.ts';

// Hostile wolves (doc 32), the same red as a fight's other side.
const HostileRed = rgb(0xe0695e);


export {terrainInfo};

/** Tile sizes for the zoom steps, closest last. */
export const ZoomTiles = [14, 18, 22, 28, 34];

interface Atmosphere {
    bounds: Rect;
    glowColor: Color;
    weatherColor: Color;
    darkness: number;
    glowStrength: number;
    weatherStrength: number;
    feather: number;
    haloRadius: number;
}
interface WeatherMark {
    x: number;
    y: number;
    alpha: number;
    size: number;
}
interface WeatherLayer {
    art: Art;
    scroll: Point;          // In the sheet's own pixels, along its own axes.
    scale: number;          // Sheet pixels to screen pixels.
    angle: number;
    tint: Color;
}


export class GamePainter {
    private s: GameState;
    private p: Painter;
    private sheets: Sheets;
    readonly terrain: TerrainLayer;
    readonly map: MapRenderer;
    private surfaces: SurfaceFactory;
    private patterns = new WeakMap<CanvasImageSource, CanvasPattern | null>();
    // Each tinted weather sheet scaled once to the size a layer shows it at, in device pixels (drawWeatherLayer).
    private scaledSheets = new WeakMap<CanvasImageSource, Map<number, CanvasPattern | null>>();
    private lastCell = '';
    private lastSelfScreen: Point | null = null;
    // The sky's own cell and where the wolf stood in it last frame, to tell where a new cell lies from the old.
    private skyCell = '';
    private skySelf: Point | null = null;
    private skySize: Point = [0, 0];
    // A point fixed on the ground, in the cell's tiles, that the weather's sheets are laid from: moved with the cell's
    // tiles at a crossing, so rain, mist and cloud shadows run on over a seam rather than jumping to the new cell.
    private skyAnchor: Point = [0, 0];
    private blendSurface: Surface | null = null;
    private lastLightningSlot = -1;

    /** The painted wolves' faces, for the speech bubbles (view.ts gives the page's; tests may leave it out). */
    portraits: Portraits | null = null;

    constructor(state: GameState, painter: Painter, sheets: Sheets, surfaces?: SurfaceFactory) {
        this.s = state;
        this.p = painter;
        this.sheets = sheets;
        this.terrain = new TerrainLayer(surfaces);
        this.surfaces = surfaces ?? pageSurface;
        this.map = new MapRenderer(this.surfaces);
    }


    /**
     * The map: the canvas is the map and nothing else (the panels around it are HTML, ui/hud). Coordinates are the
     * canvas's own CSS pixels; `width` and `height` are its size.
     */
    paint(width = 960, height = 617) {
        const s = this.s, p = this.p;
        s.hits = [];
        s.mapRect = rect(0, 0, width, height);
        p.box(0, 0, width, height, rgb(0x0f1718));
        if (s.worldMap && s.travelAtlas) this.legacyFrame(() => this.drawWorld());
        else if (s.worldMap) this.drawCountry(width, height);
        else this.drawLocal();
    }

    /**
     * The World Map (M): the whole realm (the user, 2026-11-14), every place's ground whether seen or not, with what the
     * wolf remembers and sees over it in detail; zoomed with the wheel (about the pointer) or the buttons, panned by
     * dragging, and named as it is zoomed in: regions first, then towns, districts, and close in the buildings.
     */
    private drawCountry(width: number, height: number) {
        const s = this.s, p = this.p;
        s.worldFit = realmFit(s.realm, width, height) || fitScale(s.snapshot, width, height);
        const scale = s.worldScale > 0 ? s.worldScale : s.worldFit;
        // Latch the map's anchor once so the World Map stays completely static even while the wolf walks.
        if (!s.worldAnchor) s.worldAnchor = wolfInWorld(s);
        // Fitted, the realm's middle is the map's middle (relative to the static anchor, never chasing the wolf).
        if (s.worldScale <= 0 && s.realm) {
            const r = s.realm;
            s.worldPan = [r.x0 + r.cols * r.step / 2 - s.worldAnchor[0], r.y0 + r.rows * r.step / 2 - s.worldAnchor[1]];
        }
        s.worldScaleShown = scale;
        this.map.draw(p.ctx, s, {x: 0, y: 0, w: width, h: height}, scale, s.worldPan, true, s.worldMapCentre());
        // Zoom: in, out, and the whole realm again.
        const button = (y: number, label: string, target: string) => {
            p.box(width - 46, y, 32, 30, Panel);
            p.frame(width - 46, y, 32, 30, Line);
            const [lw, lh] = p.measure(label, 13, true);
            p.text(width - 30 - lw / 2, y + 15 - lh / 2, label, 13, Paper, true);
            s.hits.push({rect: rect(width - 46, y, width - 14, y + 30), action: 'world_zoom', target});
        };
        button(56, '+', 'in');
        button(90, '−', 'out');
        button(124, '⤢', 'fit');
        const tab = (x: number, label: string, action: string, active: boolean) => {
            p.box(x, 12, 130, 30, active ? Raised : Panel);
            p.frame(x, 12, 130, 30, active ? Sage : Line);
            p.text(x + 12, 20, label, 9, active ? Sage : Muted, true);
            s.hits.push({rect: rect(x, 12, x + 130, 42), action, target: ''});
        };
        tab(width - 290, 'NEARBY', 'nearby', true);
        tab(width - 150, 'KNOWN ROUTES', 'atlas', false);
        const travel = obj(s.snapshot, 'travel');
        const travelling = bool(travel, 'active') || bool(travel, 'paused');
        const hintY = travelling ? height - 62 : height - 26;
        p.text(14, hintY, s.realm ? 'CLICK to travel there, by the roads · WHEEL or + − zoom · DRAG to pan · names show as you zoom in'
            : 'WHEEL zoom · DRAG pan · BRIGHT seen · DIM remembered · DARK unexplored (the whole realm is on its way)', 9, Muted, true);
        if (travelling) {
            const L = 14, w = width - 28;
            p.box(L, height - 44, w, 34, Panel);
            p.frame(L, height - 44, w, 34, Line);
            p.text(L + 10, height - 32, `TRAVEL · ${str(travel, 'status', 'Following your route')}`.slice(0, Math.max(20, Math.floor((w - 130) / 6.5))), 10,
                bool(travel, 'paused') ? Amber : Sage);
            const sx = L + w - 100;
            p.box(sx, height - 40, 92, 26, Raised);
            p.text(sx + 9, height - 32, 'STOP · ESC', 9, Paper, true);
            s.hits.push({rect: rect(sx, height - 40, sx + 92, height - 14), action: 'cancel_travel', target: ''});
        }
    }

    /**
     * The world map and travel atlas still draw in the old fixed 960×617 frame (phase 8 replaces them): fitted into
     * the map, with the pointer and click targets carried between the two.
     */
    private legacyFrame(draw: () => void) {
        const s = this.s, c = this.p.ctx, map = s.mapRect;
        const old = rect(584, 199, 1544, 816);
        const k = Math.min((map.right - map.left) / (old.right - old.left), (map.bottom - map.top) / (old.bottom - old.top));
        const dx = map.left + ((map.right - map.left) - (old.right - old.left) * k) / 2 - old.left * k;
        const dy = map.top + ((map.bottom - map.top) - (old.bottom - old.top) * k) / 2 - old.top * k;
        const hover = s.hover, from = s.hits.length;
        s.hover = [(hover[0] - dx) / k, (hover[1] - dy) / k];
        const realMap = s.mapRect;
        s.mapRect = old;
        c.save();
        c.translate(dx, dy);
        c.scale(k, k);
        try {
            draw();
        } finally {
            c.restore();
            s.hover = hover;
            s.mapRect = realMap;
        }
        for (const h of s.hits.slice(from))
            h.rect = rect(h.rect.left * k + dx, h.rect.top * k + dy, h.rect.right * k + dx, h.rect.bottom * k + dy);
    }

    // ------------------------------------------------------------------ Atmosphere and weather

    private cellBounds(): Rect {
        // The cell and the ground shown round it (doc 70): the weather falls on both alike.
        const s = this.s, g = s.groundExtent(), t = s.tileSize;
        return rect(s.mapOrigin[0] + g.x0 * t, s.mapOrigin[1] + g.y0 * t, s.mapOrigin[0] + (g.x1 + 1) * t, s.mapOrigin[1] + (g.y1 + 1) * t);
    }

    private visibleCellBounds(): Rect {
        const cell = this.cellBounds(), map = this.s.mapRect;
        const left = Math.max(cell.left, map.left + 1), top = Math.max(cell.top, map.top + 1);
        return rect(left, top, Math.max(left, Math.min(cell.right, map.right - 1)), Math.max(top, Math.min(cell.bottom, map.bottom - 1)));
    }

    private atmosphere(): Atmosphere {
        const s = this.s, a = s.ambient, e = a.env;
        const result: Atmosphere = {bounds: this.cellBounds(), glowColor: transparent, weatherColor: transparent, darkness: 0,
            glowStrength: 0, weatherStrength: 0, feather: 0, haloRadius: 0};
        if (s.worldMap) return result;
        const shortSide = Math.min(s.cellWidth * s.tileSize, s.cellHeight * s.tileSize);
        result.feather = Math.min(shortSide * 0.23, s.tileSize * 3.6);
        result.haloRadius = Math.min(34, shortSide * 0.12);
        // All from the eased look (ambient.ts): a crossing fades these rather than swapping them.
        result.darkness = 1 - e.illumination;
        result.glowStrength = s.outdoors ? 0 : e.glowStrength;
        result.glowColor = a.glow;
        if (s.outdoors) {
            const weather: Record<string, [number, number]> = {rain: [0x739bb2, 0.17], snow: [0xc8dce5, 0.24], fog: [0xbbcfca, 0.22],
                overcast: [0x9aa3a8, 0.12], storm: [0x4e6275, 0.24], sandstorm: [0xc79a5c, 0.28]};
            // Each kind's edge as strong as its wash now is; dawn and dusk tint the edge where no weather does.
            let r = 0, g = 0, b = 0, strength = 0, cover = 0;
            const add = (hex: number, amount: number) => {
                if (amount <= 0) return;
                const c = rgb(hex);
                r += c.r * amount; g += c.g * amount; b += c.b * amount; strength += amount;
            };
            for (const [kind, [hex, base]] of Object.entries(weather)) {
                add(hex, base * a.washes[kind]);
                cover += a.washes[kind];
            }
            add(0xd59664, 0.1 * (a.washes.dawn + a.washes.dusk) * Math.max(0, 1 - cover));
            if (strength > 0) {
                result.weatherColor = {r: r / strength, g: g / strength, b: b / strength, a: 1};
                result.weatherStrength = strength;
            }
        }
        return result;
    }

    private weatherMarks(): WeatherMark[] {
        // Falling rain and snow are sheets (weatherLayers); these are the splashes on the ground beneath them.
        const s = this.s, a = s.ambient;
        const rainy = a.sheets.rain + a.sheets.storm, goal = a.target('rain') + a.target('storm');
        const storm = a.sheets.storm > a.sheets.rain;
        const marks: WeatherMark[] = [];
        if (!s.outdoors || s.worldMap || rainy < 0.01) return marks;
        // As the rain comes on or passes (a crossing into or out of it), its splashes thin with it.
        const fade = goal > 0 ? Math.min(1, rainy / goal) : Math.min(1, rainy / 0.3);
        const area = this.visibleCellBounds();
        const width = area.right - area.left, height = area.bottom - area.top;
        if (width < 80 || height < 80) return marks;
        const animation = s.reducedMotion ? 0 : s.clock;
        const count = Math.round((storm ? 56 : 32) * Math.max(0.25, Math.min(1, rainy)));
        // Splashes on the ground stay on it as the wolf walks, and over a seam (skyPoint).
        const [ax, ay] = this.skyPoint();
        for (let i = 0; i < count; ++i) {
            const life = wrapCoordinate(animation * (storm ? 1.1 : 0.7) + i * 0.618, 1);
            if (life > 0.62) continue;
            marks.push({x: area.left + 24 + wrapCoordinate(i * 157.3 + ax, width - 48), y: area.top + 44 + wrapCoordinate(i * 91.7 + ay, height - 68),
                size: 1 + life * 8, alpha: (1 - life / 0.62) * 0.32 * fade});
        }
        return marks;
    }

    /** The moving sheets of one kind of weather (by default, the weather where the wolf stands). */
    private weatherLayers(weather = this.s.environment.weather): WeatherLayer[] {
        const s = this.s, e = s.ambient.env;
        const layers: WeatherLayer[] = [];
        if (!s.outdoors || s.worldMap) return layers;
        const t = s.reducedMotion ? 0 : s.clock;
        const wind: Point = [Math.cos(s.windDirection) * s.windStrength, Math.sin(s.windDirection) * s.windStrength];
        // Drift is in screen pixels a second, offset in screen pixels; a layer scrolls by them in its own pixels.
        const add = (art: Art, drift: Point, scaleBy: number, angle: number, tint: Color, offset: Point = [0, 0]) =>
            layers.push({art, scroll: [(drift[0] * t + offset[0]) / scaleBy, (drift[1] * t + offset[1]) / scaleBy], scale: scaleBy, angle, tint});
        // Sunlight: the shadows of passing clouds cross the ground; they vanish with the sun.
        if ((weather === 'clear' || weather === 'overcast') && e.daylight > 0.05) {
            const overcast = weather === 'overcast';
            const drift: Point = [wind[0] * 26 + 7, wind[1] * 26 + 3];
            add('cloud', drift, 2.2, 0, rgb(0x08100c, (overcast ? 0.24 : 0.16) * e.daylight));
            if (overcast) add('cloud', [drift[0] * 1.4, drift[1] * 1.4], 1.35, 0, rgb(0x0c1216, 0.14 * e.daylight));
        }
        if (weather === 'rain' || weather === 'storm') {
            const storm = weather === 'storm';
            // The sheets' streaks run along +Y; turn them to fall where the wind pushes.
            const angle = Math.atan2(-wind[0] * (storm ? 0.9 : 0.5), 1);
            const boost = storm ? 1.2 : 1;
            add('rain', [0, 420], 0.9, angle, rgb(0xa9c4d2, 0.26 * boost));
            add('rain', [0, 700], 1.35, angle, rgb(0xb9d0dc, 0.36 * boost));
            if (storm) add('rain', [0, 980], 1.8, angle, rgb(0xc7d9e2, 0.44));
        } else if (weather === 'snow') {
            const scales = [0.8, 1.1, 1.5], fall = [20, 32, 48], alphas = [0.45, 0.62, 0.8];
            // Each depth sways on its own phase, so the flakes never march in step.
            for (let i = 0; i < 3; ++i)
                add('snow', [wind[0] * 60, fall[i] + wind[1] * 40], scales[i], 0, rgb(0xe6eff2, alphas[i]), [Math.sin(t * 0.5 + i * 2.1) * 12, 0]);
        } else if (weather === 'fog') {
            add('mist', [wind[0] * 8 + 5, wind[1] * 8 + 1], 2.6, 0, rgb(0xc3d1cf, 0.3));
            add('mist', [wind[0] * 14 - 4, wind[1] * 14 + 2], 1.7, 0, rgb(0xc8d6d3, 0.22));
        } else if (weather === 'sandstorm') {
            // Dust streaks run along the sheet's X axis, so the sheet turns to face the wind.
            const speed = 60 + 220 * s.windStrength;
            add('mist', [wind[0] * 30 + 12, wind[1] * 30], 3, 0, rgb(0xb88f58, 0.28));
            add('dust', [speed, 0], 1.9, s.windDirection, rgb(0xc9a26a, 0.42));
            add('dust', [speed * 1.6, 0], 1.2, s.windDirection, rgb(0xdcb886, 0.3));
        }
        return layers;
    }

    private weatherSurface: Surface | null = null;
    private masks = new Map<string, Surface>();

    /**
     * Each kind of weather in the field over this cell, painted on its own and then cut down by a soft mask of how
     * strong it is across the cell (the server's grid, scaled up smoothly), so rain thins toward a front's edge and
     * gives way to fog or snow where two meet. For a few seconds after a crossing the old cell's field is drawn too,
     * where it lay, fading as the new one comes in (ambient.ts): the frame after the seam is the frame before it.
     * False where it can't be done (no field, or no offscreen canvas).
     */
    private drawFieldWeather(b: Rect): boolean {
        const s = this.s, f = s.weatherField, c = this.p.ctx, a = s.ambient;
        const t = typeof c.getTransform === 'function' ? c.getTransform() : null;
        const prior = a.fieldMix < 1 ? a.priorField : null;
        if ((!f && !prior) || !t || !c.canvas || s.worldMap) return false;
        const W = c.canvas.width, H = c.canvas.height;
        // Weak fronts are already represented by the cell's tint. Compositing two full-screen canvases for
        // one- to three-ninths weather cost more than a frame in Ridgemere's broad outdoor views.
        const lettersOf = (field: WeatherFieldView | null) => {
            const letters = new Set<string>();
            if (field) for (let i = 0; i < field.kinds.length; ++i)
                if (field.kinds[i] !== 'c' && Number(field.amounts[i]) >= FieldSheetLeast) letters.add(field.kinds[i]);
            return letters;
        };
        const letters = lettersOf(f), priorLetters = lettersOf(prior);
        // How far a kind in this field has faded in (1 once it has): a crossing brings new weather on over seconds.
        const fade = (kind: string) => a.target(kind) > 0 ? Math.min(1, a.sheets[kind] / a.target(kind)) : 0;
        // Sunlit clear ground keeps its passing cloud shadows.
        if (a.sheets.clear > 0.01) for (const layer of this.weatherLayers('clear')) this.drawWeatherLayer(b, layer, undefined, a.sheets.clear);
        if (a.fieldMix < 1 && !prior) {
            // An old cell with no field: its weather was the same all over, and fades so.
            for (const kind of WeatherKinds)
                if (kind !== 'clear' && a.priorSheets[kind] > 0.01)
                    for (const layer of this.weatherLayers(kind))
                        this.drawWeatherLayer(b, layer, undefined, a.priorSheets[kind] * (1 - a.fieldMix));
        } else if (a.fieldMix >= 1) {
            for (const kind of WeatherKinds)
                if (kind !== 'clear' && a.target(kind) <= 0 && a.sheets[kind] > 0.01)
                    for (const layer of this.weatherLayers(kind)) this.drawWeatherLayer(b, layer, undefined, a.sheets[kind]);
        }
        // A new cell with no field, coming in over the old one's: its weather the same all over, as strong as it has come.
        if (!f) for (const kind of WeatherKinds)
            if (kind !== 'clear' && a.target(kind) > 0 && a.sheets[kind] > 0.01)
                for (const layer of this.weatherLayers(kind)) this.drawWeatherLayer(b, layer, undefined, a.sheets[kind] * a.fieldMix);
        if (!letters.size && !priorLetters.size) return true;
        // A forced or uniform front has no edge to mask. Draw its glyph sheet straight onto the map;
        // the full-screen offscreen copy is the main cost of rain at night.
        if (f && !prior && letters.size === 1 && f.kinds.split('').every(k => k === f.kinds[0]) &&
            f.amounts.split('').every(a => a === f.amounts[0])) {
            const kind = KindOfLetter[f.kinds[0]] ?? 'clear';
            const strength = Number(f.amounts[0]) / 9 * fade(kind) * a.fieldMix;
            for (const layer of this.weatherLayers(kind)) this.drawWeatherLayer(b, layer, undefined, strength);
            return true;
        }
        if (!this.weatherSurface || this.weatherSurface.canvas.width !== W || this.weatherSurface.canvas.height !== H)
            this.weatherSurface = this.surfaces(W, H);
        const surface = this.weatherSurface;
        if (!surface) return false;
        const oc = surface.ctx, tile = s.tileSize, [ox, oy] = s.mapOrigin;
        // The field covers the cell; past a seam its edge samples run on over the band (doc 70), so the weather falls
        // there as on the ground beside it rather than stopping in a straight line.
        type Part = {field: WeatherFieldView; at: Point; weight: number};
        const place = (on: CanvasRenderingContext2D, {field, at}: Part, letter: string) => {
            const pad = s.fringe > 0 ? Math.ceil(s.fringe / field.step) : 0, size = field.step * tile;
            const mask = this.maskFor(field, letter, pad);
            if (mask) on.drawImage(mask.canvas, ox + at[0] * tile - size / 2 - pad * size, oy + at[1] * tile - size / 2 - pad * size,
                (field.cols + 2 * pad) * size, (field.rows + 2 * pad) * size);
            return !!mask;
        };
        for (const letter of new Set([...letters, ...priorLetters])) {
            const kind = KindOfLetter[letter] ?? 'clear';
            const parts: Part[] = [];
            const share = a.shares(kind);
            if (f && letters.has(letter)) parts.push({field: f, at: [0, 0], weight: share.now});
            if (prior && priorLetters.has(letter)) parts.push({field: prior, at: a.priorOffset, weight: share.prior});
            const layers = this.weatherLayers(kind);
            const shown = parts.filter(part => part.weight > 0.001);
            if (!layers.length || !shown.length) continue;
            oc.setTransform(1, 0, 0, 1, 0, 0);
            oc.globalCompositeOperation = 'source-over';
            oc.clearRect(0, 0, W, H);
            oc.setTransform(t);
            oc.save();
            oc.beginPath();
            oc.rect(b.left, b.top, b.right - b.left, b.bottom - b.top);
            oc.clip();
            for (const layer of layers) this.drawWeatherLayer(b, layer, oc);
            oc.restore();
            oc.globalCompositeOperation = 'destination-in';
            oc.imageSmoothingEnabled = true;
            let alpha = 1;
            if (shown.length === 1) {
                if (!place(oc, shown[0], letter)) continue;
                alpha = shown[0].weight;
            } else {
                // The old field and the new both have this kind: their masks, each as strong as its share, summed
                // into one at a quarter of the screen's pixels (they are soft), and the kind drawn once through it.
                const q = 4, mw = Math.ceil(W / q), mh = Math.ceil(H / q);
                if (!this.blendSurface || this.blendSurface.canvas.width !== mw || this.blendSurface.canvas.height !== mh)
                    this.blendSurface = this.surfaces(mw, mh);
                const blend = this.blendSurface;
                if (!blend) continue;
                const bc = blend.ctx;
                bc.setTransform(1, 0, 0, 1, 0, 0);
                bc.globalCompositeOperation = 'source-over';
                bc.clearRect(0, 0, mw, mh);
                bc.setTransform(t.a / q, t.b / q, t.c / q, t.d / q, t.e / q, t.f / q);
                bc.imageSmoothingEnabled = true;
                for (const part of shown) {
                    bc.globalAlpha = Math.min(1, part.weight);
                    place(bc, part, letter);
                    bc.globalCompositeOperation = 'lighter';
                }
                bc.globalAlpha = 1;
                bc.globalCompositeOperation = 'source-over';
                oc.setTransform(1, 0, 0, 1, 0, 0);
                oc.drawImage(blend.canvas, 0, 0, W, H);
            }
            oc.globalCompositeOperation = 'source-over';
            c.save();
            c.setTransform(1, 0, 0, 1, 0, 0);
            c.globalAlpha = alpha;
            c.drawImage(surface.canvas, 0, 0);
            c.restore();
        }
        return true;
    }

    /**
     * One kind's strength over the cell as a tiny image: one pixel a grid sample, its alpha the strength, with `pad`
     * pixels more each way that repeat the edge's samples.
     */
    private maskFor(f: NonNullable<GameState['weatherField']>, letter: string, pad = 0): Surface | null {
        const key = `${f.cols}x${f.rows}+${pad}|${f.kinds}|${f.amounts}|${letter}`;
        const kept = this.masks.get(key);
        if (kept) return kept;
        const w = f.cols + 2 * pad, h = f.rows + 2 * pad;
        const surface = this.surfaces(w, h);
        if (!surface) return null;
        const image = surface.ctx.createImageData(w, h);
        for (let y = 0; y < h; ++y)
            for (let x = 0; x < w; ++x) {
                const i = clamp(y - pad, 0, f.rows - 1) * f.cols + clamp(x - pad, 0, f.cols - 1), o = (y * w + x) * 4;
                image.data[o] = image.data[o + 1] = image.data[o + 2] = 255;
                image.data[o + 3] = f.kinds[i] === letter ? Math.round(Number(f.amounts[i]) / 9 * 255) : 0;
            }
        surface.ctx.putImageData(image, 0, 0);
        if (this.masks.size > 16) this.masks.clear();
        this.masks.set(key, surface);
        return surface;
    }

    private lightningFlash(): number {
        // Brief, dim and never in reduced motion: a storm cue, not a strobe.
        const s = this.s;
        const storm = s.ambient.sheets.storm;
        if (!s.outdoors || s.worldMap || s.reducedMotion || storm < 0.05) return 0;
        const period = 7, slot = Math.floor(s.clock / period);
        const x = Math.sin(slot * 12.9898) * 43758.5453;
        const start = (x - Math.floor(x)) * (period - 1);
        const since = s.clock - slot * period - start;
        if (since < 0 || since > 0.6) return 0;
        const first = since < 0.07 ? 1 : Math.exp(-(since - 0.07) * 10);
        const second = since > 0.18 && since < 0.24 ? 0.7 : 0;
        const flash = 0.2 * Math.max(first, second) * Math.max(0.3, Math.min(1, storm));
        if (flash > 0.04 && slot !== this.lastLightningSlot) {
            this.lastLightningSlot = slot;
            s.onCue?.('lightning');
        }
        return flash;
    }

    /** Where the weather's sheets are laid from on screen: a point on the ground (skyAnchor), not the cell's middle. */
    private skyPoint(): Point {
        const s = this.s;
        return [s.mapOrigin[0] + this.skyAnchor[0] * s.tileSize, s.mapOrigin[1] + this.skyAnchor[1] * s.tileSize];
    }

    private drawWeatherLayer(area: Rect, layer: WeatherLayer, on?: CanvasRenderingContext2D, alpha = 1) {
        if (layer.tint.a <= 0.001 || layer.scale <= 0) return;
        const c = on ?? this.p.ctx;
        const sheet = this.sheets.get(layer.art, css(withAlpha(layer.tint, 1)));
        if (this.drawScaledLayer(c, area, layer, sheet, alpha)) return;
        let pattern = this.patterns.get(sheet);
        if (pattern === undefined) {
            pattern = c.createPattern(sheet, 'repeat');
            this.patterns.set(sheet, pattern);
        }
        if (!pattern) return;
        const shiftX = wrapCoordinate(layer.scroll[0], SheetSize) * layer.scale, shiftY = wrapCoordinate(layer.scroll[1], SheetSize) * layer.scale;
        const cos = Math.cos(layer.angle), sin = Math.sin(layer.angle);
        const [ax, ay] = this.skyPoint();
        const cx = ax + cos * shiftX - sin * shiftY, cy = ay + sin * shiftX + cos * shiftY;
        pattern.setTransform(new DOMMatrix().translateSelf(cx, cy).rotateSelf(layer.angle * 180 / Math.PI).scaleSelf(layer.scale));
        c.save();
        c.globalAlpha = Math.min(1, layer.tint.a * alpha);
        c.fillStyle = pattern;
        c.fillRect(area.left, area.top, area.right - area.left, area.bottom - area.top);
        c.restore();
    }

    /**
     * A layer drawn from its sheet scaled ahead to the layer's size in whole device pixels, at a whole device pixel:
     * the fill is then a straight copy of the sheet's pixels, not each pixel of the map sampled from a scaled sheet.
     * Snow's three sheets and rain's two, scaled every frame, cost a quarter of the frames walking in Ridgemere's market
     * by night (raster time, not script: 100 of 366 frames late in snow, none with the sheets scaled ahead). Rain's
     * slant is still turned as it's drawn. False where there is no offscreen canvas (Node): then drawn the old way.
     */
    private drawScaledLayer(c: CanvasRenderingContext2D, area: Rect, layer: WeatherLayer, sheet: CanvasImageSource, alpha: number): boolean {
        const t = typeof c.getTransform === 'function' ? c.getTransform() : null;
        const k = t && Number.isFinite(t.a) && t.a > 0 ? t.a : 1;
        const side = Math.max(16, Math.round(SheetSize * layer.scale * k));
        let sizes = this.scaledSheets.get(sheet);
        if (!sizes) this.scaledSheets.set(sheet, sizes = new Map());
        let pattern = sizes.get(side);
        if (pattern === undefined) {
            const surface = this.surfaces(side, side);
            pattern = null;
            if (surface) {
                const sc = surface.ctx;
                sc.imageSmoothingEnabled = true;
                sc.imageSmoothingQuality = 'high';
                // Drawn with its neighbours round it, so the scaled edges blend into the next sheet: still seamless.
                for (let dy = -1; dy <= 1; ++dy)
                    for (let dx = -1; dx <= 1; ++dx) sc.drawImage(sheet, dx * side, dy * side, side, side);
                pattern = c.createPattern(surface.canvas, 'repeat');
            }
            if (sizes.size > 8) sizes.clear();
            sizes.set(side, pattern);
        }
        if (!pattern || typeof DOMMatrix === 'undefined') return false;
        const unit = side / k / SheetSize;          // (The layer's scale, as the sheet's whole pixels make it.)
        const shiftX = wrapCoordinate(layer.scroll[0], SheetSize) * unit, shiftY = wrapCoordinate(layer.scroll[1], SheetSize) * unit;
        const cos = Math.cos(layer.angle), sin = Math.sin(layer.angle);
        const [ax, ay] = this.skyPoint();
        const [x, y] = snapToDevice(c, ax + cos * shiftX - sin * shiftY, ay + sin * shiftX + cos * shiftY);
        const m = new DOMMatrix().translateSelf(x, y);
        const turned = Math.abs(layer.angle) > 1e-4;
        if (turned) m.rotateSelf(layer.angle * 180 / Math.PI);
        pattern.setTransform(m.scaleSelf(1 / k));
        c.save();
        // Rain slanted by the wind is turned as it's drawn: each pixel from the nearest of the (already smoothly
        // scaled) sheet's, which streaks falling fast never show, where blending four for each cost one frame in
        // twenty walking in the rain at night (none so).
        if (turned) c.imageSmoothingEnabled = false;
        c.globalAlpha = Math.min(1, layer.tint.a * alpha);
        c.fillStyle = pattern;
        c.fillRect(area.left, area.top, area.right - area.left, area.bottom - area.top);
        c.restore();
        return true;
    }

    private drawEnvironment(foreground: boolean) {
        const s = this.s, p = this.p, ambient = s.ambient;
        if (s.worldMap) return;
        const map = s.mapRect;
        if (map.right - map.left <= 2 || map.bottom - map.top <= 2) return;
        // Deliberately local: exterior halos may enter empty map canvas, never roleplay text or controls.
        p.clip(rect(map.left + 1, map.top + 1, map.right - 1, map.bottom - 1), () => {
            const a = this.atmosphere();
            const b = a.bounds;
            const w = b.right - b.left, h = b.bottom - b.top;
            const darkness = a.darkness;
            if (!foreground) {
                // A halo lies outside the room: nothing of it shows when the room covers the whole map.
                const covered = b.left <= map.left && b.top <= map.top && b.right >= map.right && b.bottom >= map.bottom;
                if (!covered && a.glowStrength > 0.001) p.halo(b, a.haloRadius, withAlpha(a.glowColor, a.glowStrength * 0.42));
                if (!covered && a.weatherStrength > 0.001) p.halo(b, a.haloRadius * 0.7, withAlpha(a.weatherColor, a.weatherStrength));
                if (s.outdoors) p.clip(b, () => {
                    // The ground's shade and the sky's washes are laid over the screen, not the cell (the user,
                    // 2026-11-20: "screen color changes rather dramatically during a transition from one cell to
                    // another"): spread over a cell (and the ground round it) they were a grading 350 tiles long,
                    // the screen a slice of it, and a crossing swapped the bottom of one cell's for the top of the
                    // next's in a frame. Over the screen only their eased strengths change, so a seam never shows.
                    const sx = map.left, sy = map.top, sw = map.right - map.left, sh = map.bottom - map.top;
                    const ground = lerp(rgb(0x1e2c22), rgb(0x0a1225), darkness);
                    const horizon = lerp(rgb(0x343629), rgb(0x152339), darkness);
                    p.gradient(sx, sy, sw, sh, horizon, ground, withAlpha(scale(ground, 0.78), 1), false);
                    // Each wash as strong as it now is (ambient.ts): crossing from rain into snow, one gives way to the other.
                    const washes: Array<[string, () => void]> = [
                        ['dawn', () => p.gradient(sx, sy, sw, sh, rgb(0xd69864, 0.12), rgb(0xc0774b, 0.04), rgb(0x786992, 0.02), true)],
                        ['dusk', () => p.gradient(sx, sy, sw, sh, rgb(0xd69864, 0.12), rgb(0xc0774b, 0.04), rgb(0x786992, 0.02), false)],
                        ['rain', () => p.gradient(sx, sy, sw, sh, rgb(0x617a92, 0.08), rgb(0x34495c, 0.07), rgb(0x294859, 0.11), false)],
                        ['snow', () => p.gradient(sx, sy, sw, sh, rgb(0xb4c3ce, 0.09), rgb(0x87a0b8, 0.07), rgb(0xb7c9ce, 0.12), false)],
                        ['fog', () => p.box(sx, sy, sw, sh, rgb(0x9fafac, 0.11))],
                        ['overcast', () => p.box(sx, sy, sw, sh, rgb(0x7d868c, 0.1))],
                        ['storm', () => p.gradient(sx, sy, sw, sh, rgb(0x3c4b5c, 0.18), rgb(0x223040, 0.14), rgb(0x1b2836, 0.2), false)],
                        ['sandstorm', () => p.gradient(sx, sy, sw, sh, rgb(0xc09a62, 0.2), rgb(0xa57b45, 0.16), rgb(0x8c6a3e, 0.22), true)],
                        ['day', () => p.box(sx, sy, sw, sh, rgb(0xffd89a, 0.05))]];
                    for (const [wash, lay] of washes) {
                        const amount = ambient.washes[wash];
                        if (amount <= 0.002) continue;
                        p.ctx.save();
                        p.ctx.globalAlpha = Math.min(1, amount);
                        lay();
                        p.ctx.restore();
                    }
                });
                else if (darkness > 0.01) p.box(b.left, b.top, w, h, rgb(0x020610, darkness * 0.58));
                return;
            }
            // Every fade follows the true room bounds, even beyond this viewport. Atmosphere only: no terrain,
            // identities or click targets.
            if (darkness > 0.01) {
                const edge = rgb(0x02050c, darkness * 0.72);
                p.edgeFade(b, a.feather, edge, true);
                p.edgeFade(b, a.feather, edge, false);
            }
            const glow = withAlpha(a.glowColor, a.glowStrength * 0.2);
            const weatherEdge = withAlpha(a.weatherColor, a.weatherStrength);
            for (const horizontal of [true, false]) {
                p.edgeFade(b, a.feather * 0.75, glow, horizontal);
                p.edgeFade(b, a.feather, weatherEdge, horizontal);
            }
            p.clip(b, () => {
                // The regional field (doc 29, phase 7): each kind of weather drawn where it is, as strong as it is there.
                if (!this.drawFieldWeather(b))
                    for (const kind of WeatherKinds)
                        if (ambient.sheets[kind] > 0.01)
                            for (const layer of this.weatherLayers(kind)) this.drawWeatherLayer(b, layer, undefined, ambient.sheets[kind]);
                for (const m of this.weatherMarks())
                    p.lines([[m.x - m.size, m.y - 1], [m.x, m.y + m.size * 0.35], [m.x + m.size, m.y - 1]], rgb(0x9dbaca, m.alpha), 0.8);
                // (No night closing in round the wolf's own sight: the whole screen is shown, doc 80. The night is
                // the ground's tint, in terrainLayer.ts, the same all over.)
                const flash = this.lightningFlash();
                if (flash > 0) p.box(b.left, b.top, w, h, rgb(0xdfe8f5, flash));
                // Active Scenting hazy edge vignette (soft breathing lavender haze around viewport edges).
                if (s.scentingStrength > 0.01 && !s.battle) {
                    const breath = s.reducedMotion ? 1 : 0.88 + 0.12 * Math.sin(s.clock * 1.4);
                    const haze = withAlpha(rgb(0x9a76c8), 0.34 * s.scentingStrength * breath);
                    const feather = Math.max(48, Math.min(w, h) * 0.16);
                    for (const horizontal of [true, false]) p.edgeFade(b, feather, haze, horizontal);
                }
                // Active Listening focus vignette (soft muted-yellow edge tint).
                if (s.listeningStrength > 0.01 && !s.battle) {
                    const breath = s.reducedMotion ? 1 : 0.9 + 0.1 * Math.sin(s.clock * 1.8);
                    const tint = withAlpha(rgb(0xd4ba62), 0.22 * s.listeningStrength * breath);
                    const feather = Math.max(40, Math.min(w, h) * 0.13);
                    for (const horizontal of [true, false]) p.edgeFade(b, feather, tint, horizontal);
                }
            });
        });
    }

    /**
     * Speech over the wolves: while one writes, three dots bobbing in a wave; once a line is said, what was said,
     * up to a length and then "…", with a larger pop-out portrait medallion on the left synced to their live expression
     * beats (and a compact expression medallion alone when they send a bare /emotion). Bubbles stack upward cleanly.
     */
    private drawBubbles(ox: number, oy: number, tile: number) {
        const s = this.s, p = this.p, c = p.ctx;
        type Bubble = {view: EntityView; lines: string[]; alpha: number; typing: boolean; bareExpr: boolean; expr: ReturnType<typeof entityExpression>};
        const bubbles: Bubble[] = [];
        for (const view of s.entities.values()) {
            if (s.cinematic.suppressedActors.has(view.id)) continue;
            const expr = entityExpression(view, s.clock);
            const saying = view.said && (view.saidUntil ?? 0) > s.clock;
            if (saying) {
                const left = (view.saidUntil ?? 0) - s.clock;
                bubbles.push({view, lines: [], alpha: clamp(left / 0.8, 0, 1) * clamp((s.clock - (view.saidAt ?? 0)) / 0.15, 0, 1), typing: false, bareExpr: false, expr});
            } else if (view.typing) {
                bubbles.push({view, lines: [], alpha: 1, typing: true, bareExpr: false, expr});
            } else if (expr !== 'normal' && view.expressionTimeline && view.expressionStartedAt !== undefined) {
                const left = view.expressionStartedAt + view.expressionTimeline.duration - s.clock;
                if (left > 0)
                    bubbles.push({view, lines: [], alpha: clamp(left / 0.6, 0, 1) * clamp((s.clock - view.expressionStartedAt) / 0.15, 0, 1), typing: false, bareExpr: true, expr});
            }
        }
        if (!bubbles.length) return;
        // Newest last, so the newest stays nearest its wolf; at most six at once.
        bubbles.sort((a, b) => (a.typing ? 1e9 : a.view.saidAt ?? a.view.expressionStartedAt ?? 0) - (b.typing ? 1e9 : b.view.saidAt ?? b.view.expressionStartedAt ?? 0));
        const shown = bubbles.slice(-6);
        const medallion = 64, pad = 10, textSize = 11.5, lineHeight = 16, maxText = 290;
        const inset = medallion * 0.66;
        c.save();
        c.font = font(textSize);
        const wanted: BubbleBox[] = shown.map(b => {
            const x = ox + b.view.x * tile, y = oy + b.view.y * tile;
            if (b.bareExpr) return {x: x - medallion / 2, y: y - 22 - medallion, w: medallion, h: medallion};
            if (b.typing) {
                const bw = inset + pad * 2 + 30;
                const bh = 32;
                return {x: x - bw / 2, y: y - 22 - Math.max(bh, medallion), w: bw, h: Math.max(bh, medallion)};
            }
            b.lines = wrapWords(c, bubbleText(b.view.said ?? '', 130), maxText);
            const w = Math.max(...b.lines.map(l => c.measureText(l).width));
            const h = Math.max(medallion, b.lines.length * lineHeight + pad * 2);
            // Reserve full left medallion width + clean right margin so lines never kiss the rounded card border!
            const bw = (medallion + 6) + w + pad + 8;
            return {x: x - bw / 2, y: y - 22 - h, w: bw, h};
        });
        const placed = stackBubbles(wanted, 5);
        // Clamp every bubble cleanly inside the map viewport with breathing room from all borders!
        const map = s.mapRect;
        for (const box of placed) {
            box.x = clamp(box.x, map.left + 12, Math.max(map.left + 12, map.right - box.w - 14));
            box.y = clamp(box.y, map.top + 10, Math.max(map.top + 10, map.bottom - box.h - 12));
        }
        shown.forEach((b, i) => {
            const box = placed[i], view = b.view, colour = speakingColor(b.typing ? view.color : view.saidColor ?? view.color);
            const x = ox + view.x * tile;
            c.globalAlpha = b.alpha;
            if (b.bareExpr) {
                // Silent /emotion medallion floating over the wolf.
                const cx = box.x + medallion / 2, cy = box.y + medallion / 2;
                c.beginPath();
                c.arc(cx, cy, medallion / 2, 0, Math.PI * 2);
                c.fillStyle = 'rgba(17,25,27,0.94)';
                c.fill();
                c.strokeStyle = css(withAlpha(colour, 0.85));
                c.lineWidth = 1.6;
                c.stroke();
                if (this.portraits)
                    drawPortrait(c, this.portraits, view.appearance, box.x + 2, box.y + 2, medallion - 4, medallion - 4,
                        undefined, {view: 'face', expression: b.expr, paper: false, pad: 0.02});
                return;
            }
            // Bubble card starts slightly tucked behind the pop-out portrait medallion on the left.
            const cardX = box.x + medallion * 0.28;
            const cardW = box.w - medallion * 0.28;
            const cardH = b.typing ? 30 : Math.max(36, b.lines.length * lineHeight + pad * 2);
            const cardY = box.y + (box.h - cardH) / 2;
            c.beginPath();
            c.roundRect(cardX, cardY, cardW, cardH, 8);
            if (box.y === wanted[i].y) {
                const tx = clamp(x, cardX + 18, cardX + cardW - 10);
                c.moveTo(tx - 5, cardY + cardH);
                c.lineTo(tx, cardY + cardH + 6);
                c.lineTo(tx + 5, cardY + cardH);
            }
            c.fillStyle = 'rgba(17,25,27,0.94)';
            c.fill();
            c.strokeStyle = css(withAlpha(colour, 0.78));
            c.lineWidth = 1.3;
            c.stroke();
            if (box.y !== wanted[i].y) {
                // Moved up out of another's way: a faint line down to its wolf, so whose it is still shows.
                c.beginPath();
                c.moveTo(Math.max(cardX + 12, Math.min(cardX + cardW - 8, x)), cardY + cardH);
                c.lineTo(x, oy + view.y * tile - 12);
                c.strokeStyle = css(withAlpha(colour, 0.4));
                c.lineWidth = 1;
                c.stroke();
            }
            // Pop-out portrait medallion anchored on the bubble's left edge.
            const mx = box.x - 4, my = box.y + (box.h - medallion) / 2;
            const r = medallion / 2;
            c.save();
            c.beginPath();
            c.arc(mx + r, my + r, r, 0, Math.PI * 2);
            c.fillStyle = 'rgba(20, 29, 31, 0.96)';
            c.fill();
            c.strokeStyle = css(withAlpha(colour, b.expr !== 'normal' ? 0.95 : 0.75));
            c.lineWidth = b.expr !== 'normal' ? 1.8 : 1.3;
            c.stroke();
            c.clip();
            if (!this.portraits || !drawPortrait(c, this.portraits, view.appearance, mx + 2, my + 2, medallion - 4, medallion - 4,
                b.expr === 'normal' ? view.artwork : undefined, {view: 'face', expression: b.expr, paper: false, pad: 0.02})) {
                c.fillStyle = css(withAlpha(colour, 0.25));
                c.beginPath();
                c.arc(mx + r, my + r, r - 2, 0, Math.PI * 2);
                c.fill();
            }
            c.restore();

            c.fillStyle = css(colour);
            const textX = mx + medallion + 6;
            if (b.typing) {
                for (let d = 0; d < 3; ++d) {
                    const lift = s.reducedMotion ? 0 : dotLift(s.clock, d);
                    c.beginPath();
                    c.arc(textX + 5 + d * 8, cardY + cardH / 2 + 1 - lift, 2.4, 0, Math.PI * 2);
                    c.fill();
                }
            } else {
                c.font = font(textSize);
                c.textBaseline = 'middle';
                const top = cardY + cardH / 2 - ((b.lines.length - 1) * lineHeight) / 2;
                b.lines.forEach((line, n) => c.fillText(line, textX, top + n * lineHeight));
            }
        });
        c.restore();
    }

    // (Kept as a no-op for legacy callers: scents now appear over trails & POIs rather than sonar arcs around the wolf.)
    drawScent(_sx: number, _sy: number) {}

    /** Soft, drifting misty scent haze rendered over scented POIs, sneaking wolves, and trails.
     *  Accuracy, radius, and opacity scale smoothly with the wolf's Scent skill and how long they stand still scenting. */
    private drawScentMist(cx: number, cy: number, tile: number, kind: 'poi' | 'wolf' | 'track', seed: string,
        strength: number, clarity: number, hovered: boolean) {
        const c = this.p.ctx, t = this.s.clock, reduced = this.s.reducedMotion;
        // Deterministic per-target jitter offset that shrinks toward 0 as skill + stillness clarity climbs.
        let h = 2166136261;
        for (let i = 0; i < seed.length; ++i) h = Math.imul(h ^ seed.charCodeAt(i), 16777619);
        const ang = ((h >>> 0) % 360) * Math.PI / 180;
        const spreadTiles = kind === 'wolf' ? 1.85 : kind === 'poi' ? 1.15 : 0.65;
        const inaccuracy = (1 - clarity) * spreadTiles * tile;
        const x = cx + Math.cos(ang) * inaccuracy;
        const y = cy + Math.sin(ang) * inaccuracy;

        // Radius softens and spreads gently with wind; low clarity = broader, fainter atmospheric waft.
        const baseTiles = kind === 'wolf' ? 2.8 - 0.9 * clarity : kind === 'poi' ? 1.85 - 0.65 * clarity : 1.05 - 0.35 * clarity;
        const radius = clamp(tile * baseTiles * (0.9 + strength * 0.06), 18, tile * 3.6);
        const breathe = reduced ? 1 : 0.86 + 0.14 * Math.sin(t * 0.85 + ang);
        // Deliberately soft, half-opacity mist — a faint presence/trail indicator on the breeze, never luminous or whirling!
        const baseAlpha = clamp((kind === 'wolf' ? 0.10 : kind === 'poi' ? 0.12 : 0.11) + clarity * 0.21 + (hovered ? 0.12 : 0), 0.07, 0.36) * breathe;

        // Distinct subtle atmospheric palettes:
        // - POI: soft light-purplish haze
        // - Wolf scent trail / downwind waft: delicate muted lavender mist drifting gently on the breeze
        // - Hunting trail: soft warm ochre wisp
        const inner = kind === 'poi' ? '198, 166, 242' : kind === 'wolf' ? '186, 152, 232' : '216, 178, 118';
        const outer = kind === 'poi' ? '146, 112, 206' : kind === 'wolf' ? '138, 102, 196' : '176, 134, 82';

        // Gentle linear downwind drift along the cell's wind direction (zero circular whirling or orbiting motes!).
        const windDir = this.s.windDirection || 0;
        const wx = Math.cos(windDir), wy = Math.sin(windDir);
        const pxPerp = -wy, pyPerp = wx;

        c.save();
        const lobes = kind === 'track' ? 2 : 3;
        for (let i = 0; i < lobes; ++i) {
            // Each soft wisp slowly drifts downwind and fades in/out along a straight breeze path.
            const phase = reduced ? (i * 0.33) : ((t * 0.14 + ang * 0.15 + i * 0.33) % 1);
            const fade = Math.sin(phase * Math.PI); // 0 -> 1 -> 0 smooth fade-in and fade-out along the drift.
            const travel = (phase - 0.35) * radius * 0.65;
            const spread = ((i - 1) * 0.32 + Math.sin(ang + i * 1.7) * 0.12) * radius * (0.45 + 0.35 * (1 - clarity));
            const lx = x + wx * travel + pxPerp * spread;
            const ly = y + wy * travel + pyPerp * spread;
            const lr = radius * (0.72 + phase * 0.42);
            const lobeAlpha = baseAlpha * (0.45 + 0.55 * fade) * (i === 0 ? 0.92 : 0.72);
            if (lobeAlpha <= 0.008) continue;
            const g = c.createRadialGradient(lx, ly, 0, lx, ly, lr);
            g.addColorStop(0, `rgba(${inner}, ${(lobeAlpha * 0.72).toFixed(3)})`);
            g.addColorStop(0.48, `rgba(${outer}, ${(lobeAlpha * 0.32).toFixed(3)})`);
            g.addColorStop(1, `rgba(${outer}, 0)`);
            c.fillStyle = g;
            c.beginPath();
            c.arc(lx, ly, lr, 0, Math.PI * 2);
            c.fill();
        }
        if (hovered) {
            c.beginPath();
            c.arc(cx, cy, clamp(tile * 0.58, 12, 20), 0, Math.PI * 2);
            c.strokeStyle = `rgba(${inner}, 0.55)`;
            c.lineWidth = 1.2;
            c.setLineDash([4, 4]);
            c.stroke();
        }
        c.restore();
    }

    /** Misty atmospheric scent hazes over POIs and sneaking wolves, scaled by Scent skill + stillness focus. */
    private drawLandmarks(ox: number, oy: number, tile: number) {
        const s = this.s;
        if (s.battle) return;
        const focus = s.scentFocus();
        // Slow sensory reveal factor while actively scenting: smells gradually waft in over ~4s.
        const reveal = clamp(s.scentRevealSeconds / 4.0, 0.16, 1);
        const scentActive = s.scentingStrength;
        const me = s.entities.get(s.selfId);
        // 1. Time-delayed fading scent trails (behind where wolves WERE) + delicate upwind air ribbons near you
        // (never drawing a radar blob directly over an unseen wolf behind a building!).
        if (scentActive > 0.02 || focus.still > 0.35) {
            let upwindPresence = 0;
            for (const pt of s.scentInterest) {
                if (pt.kind === 'wolf_trail') {
                    const x = ox + pt.x * tile, y = oy + pt.y * tile;
                    // Delayed fading trail behind where a wolf passed (3.6s..28s), gently stretching downwind.
                    const ageFactor = clamp(1 - ((pt.age ?? 4) - 3.6) / 24.4, 0.15, 1);
                    const threshold = (1 - ageFactor) * 0.38;
                    const vis = clamp((reveal - threshold) / 0.48, 0, 1) * scentActive;
                    if (vis <= 0.02) continue;
                    const trailClarity = clamp(Math.max(0.24, focus.clarity) * (0.42 + 0.50 * vis) * ageFactor, 0.16, 0.68);
                    this.drawScentMist(x, y, tile * 0.9, 'wolf', pt.id, Math.max(0.9, pt.strength) * vis, trailClarity, false);
                } else {
                    upwindPresence = Math.max(upwindPresence, pt.strength);
                }
            }
            // Faint wind-borne scent ribbons wafting across YOUR visible neighborhood from the upwind side
            // (tells you *something is upwind on the breeze*, never pinpointing their tile behind walls!).
            if (upwindPresence > 0 && me && scentActive > 0.06) {
                const c = this.p.ctx;
                const windDir = s.windDirection || 0;
                const wx = Math.cos(windDir), wy = Math.sin(windDir);
                const pxPerp = -wy, pyPerp = wx;
                const t = s.reducedMotion ? 0 : s.clock;
                const ribbonAlpha = clamp(0.11 + reveal * 0.15, 0.08, 0.28) * scentActive;
                c.save();
                c.lineCap = 'round';
                for (let r = 0; r < 4; ++r) {
                    const phase = s.reducedMotion ? (r * 0.25) : ((t * 0.16 + r * 0.25) % 1);
                    const fade = Math.sin(phase * Math.PI);
                    const lateral = (r - 1.5) * 1.45;
                    const along = -3.4 + phase * 6.8;
                    const tx = me.x + wx * along + pxPerp * lateral;
                    const ty = me.y + wy * along + pyPerp * lateral;
                    if (s.seenAt(Math.floor(tx), Math.floor(ty)) !== '2') continue;
                    const sx = ox + tx * tile, sy = oy + ty * tile;
                    const segLen = tile * (1.2 + phase * 0.6);
                    const bend = Math.sin(t * 0.9 + r * 1.9) * tile * 0.22;
                    c.beginPath();
                    c.moveTo(sx - wx * segLen * 0.5, sy - wy * segLen * 0.5);
                    c.quadraticCurveTo(sx + pxPerp * bend, sy + pyPerp * bend, sx + wx * segLen * 0.5, sy + wy * segLen * 0.5);
                    c.strokeStyle = `rgba(192, 158, 236, ${(ribbonAlpha * fade).toFixed(3)})`;
                    c.lineWidth = 2.4;
                    c.stroke();
                }
                c.restore();
            }
        }
        // 2. World landmarks / POIs: light-purplish misty haze blooming slowly when scenting (or gently when discovered).
        for (const lm of s.landmarks) {
            const x = ox + lm.x * tile, y = oy + lm.y * tile;
            const hovered = s.hoveredEntity === lm.id;
            const poiReveal = lm.discovered
                ? Math.max(0.7, scentActive)
                : scentActive > 0.02
                    ? clamp(scentActive * (0.22 + 0.78 * reveal), 0.1, 1)
                    : lm.scentOnly
                        ? focus.still * 0.45
                        : 0.48;
            if (poiReveal <= 0.04 && !hovered) continue;
            const lmClarity = lm.discovered ? Math.max(focus.clarity, 0.72) : clamp(focus.clarity * (0.45 + 0.55 * poiReveal), 0.14, 0.95);
            this.drawScentMist(x, y, tile, 'poi', lm.id, (lm.discovered ? 2.6 : 1.8) * Math.max(0.25, poiReveal), lmClarity, hovered);
            const hitR = clamp(tile * 0.75, 16, 26);
            s.hits.push({rect: rect(x - hitR, y - hitR, x + hitR, y + hitR), action: 'target', target: lm.id});
        }
    }

    /** Computes an 8-connected acoustic shortest-path distance field around a sound origin so wavefronts
     *  physically bend, diffract, and bounce around buildings/walls (never blocked by characters). */
    private buildAcousticField(sx: number, sy: number, maxR = 11) {
        const s = this.s;
        const cx = Math.floor(sx), cy = Math.floor(sy);
        const x0 = cx - maxR, y0 = cy - maxR, w = maxR * 2 + 1, h = maxR * 2 + 1;
        const n = w * h;
        const dist = new Float32Array(n).fill(999);
        const wallBounce = new Uint8Array(n);
        const blocked = new Uint8Array(n);
        const damp = new Float32Array(n);
        for (let gy = 0; gy < h; ++gy) {
            for (let gx = 0; gx < w; ++gx) {
                const g = s.glyphAt(x0 + gx, y0 + gy);
                const info = g && g !== ' ' ? terrainInfo(g) : null;
                const idx = gy * w + gx;
                if (info && (info.kind === 'wall' || info.kind === 'cliff')) blocked[idx] = 1;
                else if (info && info.solid && (info.kind === 'nature' || info.kind === 'feature')) damp[idx] = 0.65;
            }
        }
        // Mark walkable tiles touching a wall so acoustic waves subtly reflect/bounce along alley walls.
        for (let gy = 1; gy < h - 1; ++gy) {
            for (let gx = 1; gx < w - 1; ++gx) {
                const idx = gy * w + gx;
                if (blocked[idx]) continue;
                if (blocked[idx - 1] || blocked[idx + 1] || blocked[idx - w] || blocked[idx + w]) wallBounce[idx] = 1;
            }
        }
        const startIdx = maxR * w + maxR;
        dist[startIdx] = 0;
        const open: number[] = [startIdx];
        const dirs = [
            [-1, 0, 1], [1, 0, 1], [0, -1, 1], [0, 1, 1],
            [-1, -1, 1.414], [1, -1, 1.414], [-1, 1, 1.414], [1, 1, 1.414],
        ];
        while (open.length) {
            let bestPos = 0, bestD = dist[open[0]];
            for (let i = 1; i < open.length; ++i) {
                const d = dist[open[i]];
                if (d < bestD) { bestD = d; bestPos = i; }
            }
            const cur = open[bestPos];
            open[bestPos] = open[open.length - 1];
            open.pop();
            if (bestD > maxR) continue;
            const gx = cur % w, gy = (cur / w) | 0;
            for (const [dx, dy, cost] of dirs) {
                const nx = gx + dx, ny = gy + dy;
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                const nIdx = ny * w + nx;
                if (blocked[nIdx]) continue;
                // Prevent diagonal corner-cutting through solid building corners!
                if (dx !== 0 && dy !== 0 && (blocked[gy * w + nx] || blocked[ny * w + gx])) continue;
                const nd = bestD + cost + damp[nIdx];
                if (nd < dist[nIdx] && nd <= maxR + 0.5) {
                    dist[nIdx] = nd;
                    open.push(nIdx);
                }
            }
        }
        return {x0, y0, w, h, dist, wallBounce};
    }

    /** Soft, muted-yellow acoustic wavefronts during Listen mode:
     *  - Conform and morph around buildings/walls (never characters), entering alleyways around corners.
     *  - Strictly masked to tiles currently in the player's line of sight (never revealing hidden sources!).
     *  - No dot/marker at the origin; calm cadence with a gentle fading wall-bounce crest along alley edges. */
    private drawSoundWaves(ox: number, oy: number, tile: number) {
        const s = this.s, c = this.p.ctx;
        if (s.battle || !s.soundWaves.length) return;
        const hasScripted = s.soundWaves.some(w => w.alwaysVisible);
        if (s.listeningStrength <= 0.01 && !hasScripted) return;
        const Life = 2.8;
        c.save();
        c.lineCap = 'round';
        c.lineJoin = 'round';
        for (const wave of s.soundWaves) {
            const age = s.clock - wave.bornAt;
            if (age < 0 || age > Life) continue;
            if (!wave.alwaysVisible && s.listeningStrength <= 0.01) continue;
            if (wave.alwaysVisible) {
                // Direct dramatic shockwave rings bursting out from the doorway (e.g. Watch pounding on the pub door!).
                const ringLife = wave.kind === 'knock' ? 1.45 : 0.95;
                if (age <= ringLife) {
                    const rp = age / ringLife;
                    const rease = 1 - Math.pow(1 - rp, 1.8);
                    const maxR = (wave.kind === 'knock' ? 5.6 : 2.8) * tile;
                    const r = Math.max(tile * 0.35, rease * maxR);
                    const fade = Math.pow(1 - rp, 1.3);
                    const sx = ox + wave.x * tile, sy = oy + wave.y * tile;
                    c.beginPath();
                    c.arc(sx, sy, r, 0, Math.PI * 2);
                    c.strokeStyle = `rgba(242, 212, 134, ${(fade * (wave.kind === 'knock' ? 0.88 : 0.68)).toFixed(3)})`;
                    c.lineWidth = wave.kind === 'knock' ? Math.max(1.5, 3.6 - rp * 2.2) : Math.max(1.2, 2.4 - rp * 1.4);
                    c.stroke();
                    if (wave.kind === 'knock' && r > tile * 0.8) {
                        c.beginPath();
                        c.arc(sx, sy, r * 0.66, 0, Math.PI * 2);
                        c.strokeStyle = `rgba(248, 232, 184, ${(fade * 0.5).toFixed(3)})`;
                        c.lineWidth = Math.max(1.0, 2.0 - rp * 1.2);
                        c.stroke();
                    }
                }
            }
            if (!wave.field) wave.field = this.buildAcousticField(wave.x, wave.y, 11);
            const f = wave.field;
            const progress = age / Life;
            const isSneakStep = wave.kind === 'step' && wave.loudness < 0.4;
            const isVocal = wave.kind === 'voice' || wave.kind === 'fight' || wave.kind === 'knock';
            const maxTiles = isSneakStep
                ? 3.4 + wave.loudness * 2.0
                : (4.8 + wave.loudness * 5.2) * (wave.kind === 'fight' || wave.kind === 'knock' ? 1.2 : wave.kind === 'voice' ? 1.12 : 1.0);
            const ease = 1 - Math.pow(1 - progress, 1.45);
            const front1 = 0.85 + ease * maxTiles;
            // Vocal shouts & fights emit a crisp twin-crest ripple; footsteps emit a single clean arc + soft wall bounce.
            const front2 = isVocal ? (front1 - 0.82) : (front1 - 1.35);
            const visScale = wave.alwaysVisible ? 1.0 : s.listeningStrength;
            const baseFade = Math.pow(1 - progress, 1.35) * visScale * (isSneakStep ? 0.28 : 0.34 + 0.40 * wave.loudness);
            if (baseFade <= 0.012) continue;

            const band = isSneakStep ? 0.46 : 0.58;
            for (let gy = 1; gy < f.h - 1; ++gy) {
                for (let gx = 1; gx < f.w - 1; ++gx) {
                    const idx = gy * f.w + gx;
                    const d = f.dist[idx];
                    // Never mark the source tile itself (d < 0.85) or unreachable solid wall tiles.
                    if (d < 0.85 || d > maxTiles + 1.0) continue;
                    const tx = f.x0 + gx, ty = f.y0 + gy;
                    // Strictly draw ONLY wavefront fragments entering tiles currently visible in the player's LOS!
                    if (s.seenAt(tx, ty) !== '2') continue;

                    const delta1 = Math.abs(d - front1);
                    const delta2 = (isVocal || f.wallBounce[idx]) && front2 > 0.9 ? Math.abs(d - front2) : 99;
                    const hit1 = delta1 < band ? Math.cos((delta1 / band) * Math.PI * 0.5) : 0;
                    const hit2 = delta2 < band * 0.9 ? Math.cos((delta2 / (band * 0.9)) * Math.PI * 0.5) * (isVocal ? 0.65 : 0.45) : 0;
                    const strength = Math.max(hit1, hit2);
                    if (strength <= 0.04) continue;

                    const distFade = clamp(1 - d / (maxTiles + 1.4), 0.16, 1);
                    const alpha = baseFade * strength * distFade;
                    if (alpha <= 0.014) continue;

                    // Compute local diffracted propagation direction from neighboring acoustic distances.
                    const dL = f.dist[idx - 1] < 900 ? f.dist[idx - 1] : d;
                    const dR = f.dist[idx + 1] < 900 ? f.dist[idx + 1] : d;
                    const dU = f.dist[idx - f.w] < 900 ? f.dist[idx - f.w] : d;
                    const dD = f.dist[idx + f.w] < 900 ? f.dist[idx + f.w] : d;
                    let nx = dR - dL, ny = dD - dU;
                    const nLen = Math.hypot(nx, ny);
                    if (nLen > 0.05) {
                        nx /= nLen;
                        ny /= nLen;
                    } else {
                        const adx = (tx + 0.5) - wave.x, ady = (ty + 0.5) - wave.y;
                        const al = Math.max(0.01, Math.hypot(adx, ady));
                        nx = adx / al;
                        ny = ady / al;
                    }
                    // Tangent vector perpendicular to acoustic travel direction — naturally bends around corners!
                    const tangX = -ny, tangY = nx;
                    const px = ox + (tx + 0.5) * tile;
                    const py = oy + (ty + 0.5) * tile;
                    const halfSpan = tile * (0.44 + 0.14 * strength);
                    // Gentle outward bow along travel direction so segments read as curved acoustic ripples.
                    const bow = tile * 0.14 * (hit2 > hit1 ? -0.8 : 1.0);

                    c.beginPath();
                    c.moveTo(px - tangX * halfSpan, py - tangY * halfSpan);
                    c.quadraticCurveTo(px + nx * bow, py + ny * bow, px + tangX * halfSpan, py + tangY * halfSpan);
                    c.strokeStyle = `rgba(210, 184, 102, ${(alpha * 0.62).toFixed(3)})`;
                    c.lineWidth = Math.max(1.0, (1.7 - progress * 0.6) * (hit2 > hit1 ? 0.78 : 1.0));
                    c.stroke();

                    // Faint muted-yellow acoustic shimmer wash so fragments link smoothly across adjacent alley tiles.
                    c.fillStyle = `rgba(202, 178, 98, ${(alpha * 0.13).toFixed(3)})`;
                    c.fillRect(ox + tx * tile + 1, oy + ty * tile + 1, tile - 2, tile - 2);
                }
            }
        }
        c.restore();
    }

    /** A glyph of what just happened, or of how the fight stands (fx.ts). */
    private drawMark(m: Mark, ox: number, oy: number, tile: number) {
        const colors: Record<Mark['color'], Color> = {hit: rgb(0xf3e3c3), graze: rgb(0xd9c08c), miss: Muted, fire: rgb(0xff8a3c),
            smoke: Muted, burn: rgb(0xff6a2c), charge: rgb(0xffb35c), item: Paper, ash: rgb(0x8a8279), gift: Paper};
        const color = m.tint ? hexColor(m.tint) : m.glyph === '*' && m.color === 'fire' ? rgb(0xd4483c) : colors[m.color];
        const size = m.size ? Math.max(10, Math.round(this.s.tileSize * m.size)) : m.color === 'fire' ? Math.max(11, Math.round(this.s.tileSize * 0.7)) : 12;
        this.turnedText(ox + (m.x + 0.5) * tile, oy + (m.y + 0.5) * tile, m.glyph, size, withAlpha(color, m.alpha), 0);
    }

    /** Downed flashes orange; the dead are gray. */
    private fallenColor(state: string): Color {
        if (state === 'dead') return rgb(0x7d8285);
        return withAlpha(rgb(0xff9a3c), 0.45 + 0.55 * Math.abs(Math.sin(this.s.clock * 4)));
    }

    /** The red squares around fights an onlooker can see (their fighters stand frozen in a lineup inside). */
    private drawFights(ox: number, oy: number, tile: number) {
        const p = this.p, red = rgb(0xd4483c);
        // Things lying on the ground: a sword knocked loose in a fight. Close enough, a click picks it up.
        for (const g of this.s.ground) {
            const x = ox + g.x * tile, y = oy + g.y * tile;
            this.turnedText(x, y, g.item === 'sword' ? '†' : '?', 14, Paper, 0);
            if (g.near) this.s.hits.push({rect: rect(x - 10, y - 10, x + 10, y + 10), action: 'ground', target: g.id});
        }
        for (const f of this.s.fights) {
            const x = ox + f.x0 * tile, y = oy + f.y0 * tile, w = (f.x1 - f.x0) * tile, h = (f.y1 - f.y0) * tile;
            p.frame(x, y, w, h, withAlpha(red, f.over ? 0.4 : 0.9));
            p.frame(x + 1, y + 1, w - 2, h - 2, withAlpha(red, f.over ? 0.25 : 0.6));
            p.text(x + 3, y - 14, f.watching ? 'FIGHT · WATCHING' : 'FIGHT', 9, withAlpha(red, 0.95), true);
        }
    }

    /**
     * Inside a fight (doc 37, phase 2): the arena, built to be read. The world outside it is dimmed and its own ground
     * quietened, so the wolves and what they do stand out; each wolf is a round token in its side's colour with a
     * health ring and a wedge where it faces; one's reach is an outline; pointing at a tile shows the way there,
     * pointing at a foe the blow (its chance, from where it would come) and where they are weak.
     */
    private drawArena(b: BattleView, ox: number, oy: number, tile: number) {
        const s = this.s, p = this.p, c = p.ctx;
        const {x: ax, y: ay, w: aw, h: ah} = b.arena;
        const red = rgb(0xd4483c), foeRed = rgb(0xe0695e);
        const map = s.mapRect;
        const left = ox + ax * tile, top = oy + ay * tile, right = left + aw * tile, bottom = top + ah * tile;
        // The world outside the arena, dimmed; the ground inside it, quietened, with a faint grid when there's room.
        c.save();
        c.beginPath();
        c.rect(map.left, map.top, map.right - map.left, map.bottom - map.top);
        c.rect(left, top, aw * tile, ah * tile);
        c.fillStyle = css(withAlpha(Ink, 0.66));
        c.fill('evenodd');
        c.restore();
        p.box(left, top, aw * tile, ah * tile, withAlpha(Ink, 0.6));
        if (tile >= 18) {
            c.save();
            c.beginPath();
            const x0 = Math.max(ax, Math.floor((map.left - ox) / tile)), x1 = Math.min(ax + aw, Math.ceil((map.right - ox) / tile));
            const y0 = Math.max(ay, Math.floor((map.top - oy) / tile)), y1 = Math.min(ay + ah, Math.ceil((map.bottom - oy) / tile));
            for (let x = x0; x <= x1; ++x) {
                c.moveTo(ox + x * tile + 0.5, oy + y0 * tile);
                c.lineTo(ox + x * tile + 0.5, oy + y1 * tile);
            }
            for (let y = y0; y <= y1; ++y) {
                c.moveTo(ox + x0 * tile, oy + y * tile + 0.5);
                c.lineTo(ox + x1 * tile, oy + y * tile + 0.5);
            }
            c.strokeStyle = css(withAlpha(Paper, 0.045));
            c.lineWidth = 1;
            c.stroke();
            c.restore();
        }
        p.frame(left, top, aw * tile, ah * tile, withAlpha(red, 0.8));
        // Cover a stalker can hide in (doc 40): tall grass, ferns, reeds, shrubs, heather, faintly green.
        {
            const x0 = Math.max(ax, Math.floor((map.left - ox) / tile)), x1 = Math.min(ax + aw - 1, Math.ceil((map.right - ox) / tile));
            const y0 = Math.max(ay, Math.floor((map.top - oy) / tile)), y1 = Math.min(ay + ah - 1, Math.ceil((map.bottom - oy) / tile));
            for (let y = y0; y <= y1; ++y) {
                const row = b.rows[y - ay] ?? '';
                for (let x = x0; x <= x1; ++x)
                    if (coverTile(row[x - ax] ?? '')) p.box(ox + x * tile + 1, oy + y * tile + 1, tile - 2, tile - 2, withAlpha(rgb(0x6f9a5a), 0.16));
            }
        }
        // The wind over the arena (doc 40: stalk with it in your face), in its top right corner.
        {
            const wx = Math.min(right, map.right) - 46, wy = Math.max(top, map.top) + 56;
            const still = b.wind.strength < 0.05;
            const label = still ? 'still air' : 'wind';
            const [lw] = p.measure(label, 10, true);
            p.box(wx - 34, wy - 22, 68, 40, withAlpha(Ink, 0.75));
            if (!still) this.turnedText(wx, wy - 6, '➜', clamp(Math.round(14 + b.wind.strength * 12), 12, 26), withAlpha(rgb(0x9fc4d8), 0.5 + b.wind.strength * 0.5), b.wind.dir);
            p.text(wx - lw / 2, wy + 4, label, 10, Muted, true);
        }
        const me = b.observer ? undefined : b.fighters.find(f => f.id === s.selfId);
        const mine = myTurn(b, s.selfId);
        // Taking one's ground (doc 40): one's own half that reaches the fight, faintly green; ground on it that is cut off
        // from the fight, hatched red (it can't be taken); the other side's half, darkened.
        if (b.placing && me && b.placeRows.length) {
            const x0 = Math.max(ax, Math.floor((map.left - ox) / tile)), x1 = Math.min(ax + aw - 1, Math.ceil((map.right - ox) / tile));
            const y0 = Math.max(ay, Math.floor((map.top - oy) / tile)), y1 = Math.min(ay + ah - 1, Math.ceil((map.bottom - oy) / tile));
            const green = rgb(0x7fc47a), cut = rgb(0xe0503c);
            for (let y = y0; y <= y1; ++y)
                for (let x = x0; x <= x1; ++x) {
                    const k = placeAt(b, x, y), px = ox + x * tile, py = oy + y * tile;
                    if (k === '1') p.box(px + 1, py + 1, tile - 2, tile - 2, withAlpha(green, 0.12));
                    else if (k === '.') p.box(px, py, tile, tile, withAlpha(Ink, 0.45));
                    else if (k === '0') {
                        p.box(px + 1, py + 1, tile - 2, tile - 2, withAlpha(cut, 0.32));
                        p.lines([[px + 2, py + 2], [px + tile - 2, py + tile - 2]], withAlpha(cut, 0.9), 2);
                        p.lines([[px + tile - 2, py + 2], [px + 2, py + tile - 2]], withAlpha(cut, 0.9), 2);
                    }
                }
            const hxp = Math.floor((s.hover[0] - ox) / tile), hyp = Math.floor((s.hover[1] - oy) / tile);
            if (placeAt(b, hxp, hyp) === '1' && !b.fighters.some(f => f.x === hxp && f.y === hyp)) {
                p.frame(ox + hxp * tile + 1, oy + hyp * tile + 1, tile - 2, tile - 2, withAlpha(green, 0.9));
                this.drawToken({...me, x: hxp, y: hyp}, [ox + (hxp + 0.5) * tile, oy + (hyp + 0.5) * tile], tile, Amber, 0.45, false);
            } else if (placeAt(b, hxp, hyp) === '0') {
                const words = 'cut off from the fight';
                const [ww] = p.measure(words, 11, true);
                p.box(s.hover[0] + 12, s.hover[1] - 8, ww + 8, 16, withAlpha(Ink, 0.9));
                p.text(s.hover[0] + 16, s.hover[1] - 7, words, 11, cut, true);
            }
        }
        // The edge rows, where one can flee from: a faint band, with arrows out at the middle of each side.
        if (me && !b.over && me.status === 'fighting') {
            const band = withAlpha(red, 0.1);
            p.box(left, top, aw * tile, 2 * tile, band);
            p.box(left, bottom - 2 * tile, aw * tile, 2 * tile, band);
            p.box(left, top + 2 * tile, 2 * tile, (ah - 4) * tile, band);
            p.box(right - 2 * tile, top + 2 * tile, 2 * tile, (ah - 4) * tile, band);
            const out = withAlpha(red, 0.55), size = clamp(Math.round(tile * 0.6), 10, 18);
            for (const [x, y, angle] of [[(left + right) / 2, top + tile, -Math.PI / 2], [(left + right) / 2, bottom - tile, Math.PI / 2],
                [left + tile, (top + bottom) / 2, Math.PI], [right - tile, (top + bottom) / 2, 0]] as const)
                this.turnedText(x, y, '➜', size, out, angle);
        }
        // What Gifts have left on the ground (doc 43): fire, fissures, walls, loose, slick or flooded ground, a well.
        this.drawGiftGround(b, ox, oy, tile);
        // Spells gathering: their cones, locked, outlined in red for everyone to see (the tell), deepening as the
        // countdown runs out; the seconds left over the cone. Another family's Gift gathers in its own colour.
        for (const cast of b.casts) {
            const remaining = Math.max(0, cast.left - (s.clock - s.battleAt));
            const near = cast.of > 0 ? 1 - remaining / cast.of : 0;
            const family = b.fighters.find(f => f.id === cast.caster)?.gift ?? 'fire';
            const tint = cast.spell === 'flame' || family === 'fire' ? red : hexColor(FamilyColours[family] ?? '#d4483c');
            let cx = 0, cy = 0;
            for (const [x, y] of cast.tiles) {
                p.box(ox + x * tile + 1, oy + y * tile + 1, tile - 2, tile - 2, withAlpha(tint, 0.12 + 0.35 * near));
                p.frame(ox + x * tile + 1, oy + y * tile + 1, tile - 2, tile - 2, withAlpha(tint, 0.75));
                cx += x;
                cy += y;
            }
            if (cast.tiles.length) {
                const words = `${remaining.toFixed(1)}s`;
                const [ww] = p.measure(words, 12, true);
                const tx = ox + (cx / cast.tiles.length + 0.5) * tile, ty = oy + (cy / cast.tiles.length + 0.5) * tile;
                p.box(tx - ww / 2 - 4, ty - 9, ww + 8, 16, withAlpha(Ink, 0.85));
                p.text(tx - ww / 2, ty - 8, words, 12, rgb(0xff9a3c), true);
            }
        }
        // Aiming a Gift (doc 43): where it reaches, and what it would take in.
        if (s.aiming.startsWith('gift:') && me) this.drawGiftAim(b, me, ox, oy, tile);
        // Aiming fire: where it would go.
        if (s.aiming === 'flame' && b.flame && me) {
            const tx = Math.floor((s.hover[0] - ox) / tile), ty = Math.floor((s.hover[1] - oy) / tile);
            for (const [x, y] of coneTiles(b, me.x, me.y, tx, ty, b.flame.length, b.flame.angle)) {
                p.box(ox + x * tile + 1, oy + y * tile + 1, tile - 2, tile - 2, withAlpha(rgb(0xff9a3c), 0.3));
                p.frame(ox + x * tile + 1, oy + y * tile + 1, tile - 2, tile - 2, withAlpha(rgb(0xff9a3c), 0.7));
            }
        }
        const hx = Math.floor((s.hover[0] - ox) / tile), hy = Math.floor((s.hover[1] - oy) / tile);
        const centre = (x: number, y: number): Point => [ox + (x + 0.5) * tile, oy + (y + 0.5) * tile];
        // The wolf under the pointer, worked out first: what is drawn below depends on it.
        const reachOf = Math.max(14, clamp(tile * 0.38, 8, 16) + 4);
        s.hoveredEntity = b.fighters.find(f => f.status !== 'fled' && !f.hidden &&
            Math.hypot(centre(f.x, f.y)[0] - s.hover[0], centre(f.x, f.y)[1] - s.hover[1]) < reachOf)?.id ?? '';
        const pointedFoe = me ? b.fighters.find(f => f.id === s.hoveredEntity && f.side !== me.side && f.status === 'fighting') : undefined;
        const range = b.mouth === 'sword' ? 2 : 1;
        // Where this wolf can go: an outline round the lit tiles. The aimed-at foe's strike tiles
        // among them are marked, brighter where the blow is likelier (their side and back).
        // Waiting for one's turn (doc 37): the same, for the next turn, dashed; a click plans it.
        const planning = !!me && !mine && b.planning;
        if (me && (mine || planning) && !b.moved && !s.aiming && b.reach.length) {
            const lit = new Set(b.reach.map(([x, y]) => `${x},${y}`));
            lit.add(`${me.x},${me.y}`);              // One's own tile is inside the outline, not a hole in it.
            const occupied = new Set(b.fighters.filter(f => f.status !== 'fled').map(f => `${f.x},${f.y}`));
            c.save();
            c.beginPath();
            for (const [x, y] of [...b.reach, [me.x, me.y] as [number, number]]) {
                const x0 = ox + x * tile, y0 = oy + y * tile;
                if (!lit.has(`${x},${y - 1}`)) { c.moveTo(x0, y0); c.lineTo(x0 + tile, y0); }
                if (!lit.has(`${x},${y + 1}`)) { c.moveTo(x0, y0 + tile); c.lineTo(x0 + tile, y0 + tile); }
                if (!lit.has(`${x - 1},${y}`)) { c.moveTo(x0, y0); c.lineTo(x0, y0 + tile); }
                if (!lit.has(`${x + 1},${y}`)) { c.moveTo(x0 + tile, y0); c.lineTo(x0 + tile, y0 + tile); }
            }
            c.strokeStyle = css(withAlpha(Amber, planning ? 0.45 : 0.75));
            c.lineWidth = 1.5;
            if (planning) c.setLineDash([3, 4]);
            c.stroke();
            c.restore();
            const aimed = b.fighters.find(f => f.id === s.fightTargetId());
            for (const [x, y] of b.reach) {
                if (aimed && !b.acted && !occupied.has(`${x},${y}`) && apart(x, y, aimed.x, aimed.y) <= range) {
                    const chance = chanceFrom(aimed, x, y);
                    p.box(ox + x * tile + 2, oy + y * tile + 2, tile - 4, tile - 4, withAlpha(foeRed, 0.08 + (chance - 20) / 75 * 0.3));
                }
            }
            // Pointing at a lit tile: the way there, and oneself there (a ghost), with the chance of a blow from it.
            if (lit.has(`${hx},${hy}`) && !(hx === me.x && hy === me.y) && !pointedFoe && !s.faceDrag) {
                p.box(ox + hx * tile + 1, oy + hy * tile + 1, tile - 2, tile - 2, withAlpha(Amber, 0.22));
                const path = pathTo(b, [me.x, me.y], [hx, hy]).map(([x, y]) => centre(x, y));
                c.save();
                c.setLineDash([4, 4]);
                p.lines(path, withAlpha(Amber, 0.8), 2);
                c.restore();
                this.drawToken({...me, x: hx, y: hy}, centre(hx, hy), tile, Amber, 0.4, false);
                if (aimed && !b.acted && apart(hx, hy, aimed.x, aimed.y) <= range)
                    this.chanceBadge(centre(hx, hy), tile, chanceFrom(aimed, hx, hy), strikeFrom(aimed, hx, hy), undefined, aimed.odds?.why ?? '');
            }
        }
        const mySide = me ? me.side : 0;
        const reduced = s.reducedMotion;
        // Names go where they don't cover another's (above, below, then beside).
        const placed: Rect[] = [];
        const overlaps = (r: Rect) => placed.some(o => r.left < o.right && r.right > o.left && r.top < o.bottom && r.bottom > o.top);
        const radius = clamp(tile * 0.38, 8, 16);
        for (const f of b.fighters) {
            const [x, y] = centre(f.x, f.y);
            placed.push(rect(x - radius - 4, y - radius - 4, x + radius + 4, y + radius + 4));
        }
        // Pointing at a foe on one's turn: the blow. From here if they're in reach; else from the tile a click would
        // step to (shown as a ghost), or "out of reach".
        if (me && ((mine && !b.acted) || planning) && pointedFoe && !s.aiming) {
            const step = apart(me.x, me.y, pointedFoe.x, pointedFoe.y) <= range ? {x: me.x, y: me.y, reaches: true}
                : stepToward(b, me, pointedFoe, range);
            const foeAt = centre(pointedFoe.x, pointedFoe.y);
            if (step) {
                const from = centre(step.x, step.y);
                if (step.x !== me.x || step.y !== me.y) {
                    c.save();
                    c.setLineDash([4, 4]);
                    p.lines(pathTo(b, [me.x, me.y], [step.x, step.y]).map(([x, y]) => centre(x, y)), withAlpha(Amber, 0.7), 2);
                    c.restore();
                    this.drawToken({...me, x: step.x, y: step.y}, from, tile, Amber, 0.4, false);
                }
                if (step.reaches) {
                    p.lines([from, foeAt], withAlpha(foeRed, 0.8), 2);
                    this.chanceBadge(foeAt, tile, chanceFrom(pointedFoe, step.x, step.y), strikeFrom(pointedFoe, step.x, step.y), placed,
                        pointedFoe.odds?.why ?? '');
                } else this.chanceBadge(foeAt, tile, -1, 'front', placed);
            } else this.chanceBadge(foeAt, tile, -1, 'front', placed);
        }
        const colorOf = (f: FighterView) => (f.id === s.selfId ? Amber : f.side === mySide ? Blue : foeRed);
        // Game watching a wolf (doc 53): a faint line from that wolf, through it and on: where it will run if it bolts.
        for (const f of b.fighters) {
            const watched = f.animal?.state === 'watching' ? b.fighters.find(o => o.id === f.animal!.watching) : undefined;
            if (!watched || f.status !== 'fighting') continue;
            const dx = f.x - watched.x, dy = f.y - watched.y, len = Math.max(1e-6, Math.hypot(dx, dy)), run = Math.max(3, f.animal!.flight * 1.5);
            c.save();
            c.setLineDash([2, 5]);
            p.lines([centre(watched.x, watched.y), centre(f.x, f.y), centre(f.x + dx / len * run, f.y + dy / len * run)], withAlpha(Paper, 0.25), 1.5);
            c.restore();
        }
        // Others walking (doc 37: a turn shown, not just run): the way they are going, and where it ends.
        for (const f of b.fighters) {
            if (!f.walk.length || f.id === s.selfId || f.status === 'fled') continue;
            const end = f.walk[f.walk.length - 1];
            c.save();
            c.setLineDash([3, 4]);
            p.lines([centre(f.x, f.y), ...f.walk.map(([x, y]) => centre(x, y))], withAlpha(colorOf(f), 0.6), 2);
            c.restore();
            const [ex, ey] = centre(end[0], end[1]);
            c.beginPath();
            c.arc(ex, ey, radius * 0.6, 0, Math.PI * 2);
            c.strokeStyle = css(withAlpha(colorOf(f), 0.6));
            c.lineWidth = 1.5;
            c.stroke();
        }
        // One's plan for the next turn: where it goes (a ghost) and at whom; what it does is said once the names are.
        const planned = me && planning && b.plan ? this.drawPlan(b, me, centre, tile, range) : null;
        // A word or two beside a wolf, where it covers no other wolf or name: `below` first, else above first.
        const say = ([x, y]: Point, text: string, color: Color, alpha: number, below: boolean) => {
            const size = tile >= 24 ? 11 : 10;
            const [w] = p.measure(text, size, true);
            const under: [number, number] = [x - w / 2, y + radius + 6], over: [number, number] = [x - w / 2, y - radius - 22];
            const spots: [number, number][] = [below ? under : over, below ? over : under, [x + radius + 10, y - 7], [x - radius - 10 - w, y - 7],
                [x - w / 2, y + radius + 22], [x - w / 2, y - radius - 38]];
            const spot = spots.find(([lx, ly]) => !overlaps(rect(lx - 4, ly, lx + w + 4, ly + 15))) ?? spots[0];
            placed.push(rect(spot[0] - 4, spot[1], spot[0] + w + 4, spot[1] + 15));
            p.box(spot[0] - 4, spot[1], w + 8, 15, withAlpha(Ink, 0.85 * alpha));
            p.frame(spot[0] - 4, spot[1], w + 8, 15, withAlpha(color, 0.75 * alpha));
            p.text(spot[0], spot[1] + 1, text, size, withAlpha(color, alpha), true);
        };
        // The wolf pointed at (not oneself): where it is weak, as a ring of three: front, sides, back.
        const pointed = b.fighters.find(f => f.id === (s.hoveredEntity || s.highlight) && f.id !== s.selfId && f.status === 'fighting');
        if (pointed) {
            const [x, y] = centre(pointed.x, pointed.y);
            for (let k = 0; k < 8; ++k) {
                const gap = octantGap(pointed.facing, k);
                const color = gap >= 3 ? withAlpha(foeRed, 0.85) : gap === 2 ? withAlpha(Amber, 0.6) : withAlpha(Paper, 0.18);
                c.beginPath();
                c.arc(x, y, radius + 9, (k - 0.5) * Math.PI / 4 + 0.04, (k + 0.5) * Math.PI / 4 - 0.04);
                c.strokeStyle = css(color);
                c.lineWidth = 4;
                c.stroke();
            }
        }
        for (const f of b.fighters) {
            if (f.status === 'fled') continue;
            if (f.hidden) {
                // Lost from sight (doc 40): only a "?" where it was last seen, fading over ten seconds.
                const fade = clamp(1 - (f.seenAgo + s.clock - s.battleAt) / 10, 0.15, 1);
                const [qx, qy] = centre(f.x, f.y);
                this.turnedText(qx, qy, '?', Math.round(clamp(tile * 0.6, 12, 22)), withAlpha(foeRed, 0.8 * fade), 0);
                continue;
            }
            // A lunge, a recoil, a sidestep, a gathering caster's tremble: offsets for the eye only.
            const [mx, my] = s.fx.offset(f.id, s.clock, reduced);
            const [tx, ty] = s.fx.tremble(f.id, b, s.clock, reduced);
            const [wx, wy] = s.walkOffset(f.id, f.x, f.y, s.clock);   // Walking there, a tile at a time.
            const x = ox + (f.x + 0.5 + mx + tx + wx) * tile, y = oy + (f.y + 0.5 + my + ty + wy) * tile;
            const self = f.id === s.selfId;
            const color = colorOf(f);
            if (f.acting && !b.over) {
                c.beginPath();
                c.arc(x, y, radius + 5, 0, Math.PI * 2);
                c.strokeStyle = css(withAlpha(Amber, 0.35 + 0.45 * Math.abs(Math.sin(s.clock * 3))));
                c.lineWidth = 2;
                c.stroke();
            }
            // Turning by dragging: the way it will face, shown as the drag goes.
            const facing = self && s.faceDrag && s.faceDragDir >= 0 ? s.faceDragDir : f.facing;
            this.drawToken({...f, facing}, [x, y], tile, color, f.status === 'yielded' ? 0.4 : f.away ? 0.55 : 1, true, s.fx.flash(f.id, s.clock),
                s.fx.lagHealth(f.id, f.health, s.clock));
            // Its name (not one's own: the gold token is oneself), where it fits.
            if (!self) {
                const label = f.name;
                const size = tile >= 24 ? 11 : 10;
                const [nw] = p.measure(label, size, true);
                const spots: [number, number][] = [[x - nw / 2, y - radius - 22], [x - nw / 2, y + radius + 8], [x + radius + 10, y - 7],
                    [x - radius - 10 - nw, y - 7], [x - nw / 2, y - radius - 36], [x - nw / 2, y + radius + 22]];
                const spot = spots.find(([lx, ly]) => !overlaps(rect(lx - 3, ly, lx + nw + 3, ly + 14))) ?? spots[0];
                placed.push(rect(spot[0] - 3, spot[1], spot[0] + nw + 3, spot[1] + 14));
                p.box(spot[0] - 3, spot[1], nw + 6, 14, withAlpha(Ink, 0.7));
                p.text(spot[0], spot[1], label, size, withAlpha(color, f.status === 'fighting' ? 0.95 : 0.6), true);
            }
            // Pointed at from the fight screen (a card or the turn order), or the foe its actions aim at: ringed.
            if (s.highlight === f.id || (s.fightFocus === f.id && f.status === 'fighting')) {
                c.beginPath();
                c.arc(x, y, radius + 5, 0, Math.PI * 2);
                c.setLineDash(s.highlight === f.id ? [] : [4, 3]);
                c.strokeStyle = css(withAlpha(s.highlight === f.id ? Paper : color, 0.9));
                c.lineWidth = 2;
                c.stroke();
                c.setLineDash([]);
            }
            const hit = Math.max(14, radius + 4);
            s.hits.push({rect: rect(x - hit, y - hit, x + hit, y + hit), action: 'fighter', target: f.id});
        }
        if (planned) say(planned.at, planned.word, Amber, 1, false);
        // What Gifts have put on each wolf (doc 43): a glyph or two beside its token; a foe whose line is read, its intent.
        this.drawGiftMarks(b, centre, tile, radius);
        // On one's own turn, draw a clear front facing arc on your wolf, plus a pulsing curved turn cue & clickable
        // "↻ FACE" pointer toward your enemy whenever they stand outside your front arc!
        if (me && (mine || b.placing) && me.status === 'fighting' && !s.aiming) {
            const x0 = ox + me.x * tile, y0 = oy + me.y * tile, third = tile / 3;
            const [mcx, mcy] = centre(me.x, me.y);
            const over = hx === me.x && hy === me.y;
            const focusFoe = b.fighters.find(f => f.id === s.fightTargetId() && f.side !== me.side && f.status === 'fighting')
                ?? b.fighters.filter(f => f.side !== me.side && f.status === 'fighting').sort((a, d) => apart(me.x, me.y, a.x, a.y) - apart(me.x, me.y, d.x, d.y))[0];
            const foeDir = focusFoe ? octant(focusFoe.x - me.x, focusFoe.y - me.y) : -1;
            const needsTurn = foeDir >= 0 && octantGap(me.facing, foeDir) >= 2;

            // 1. Subtle front facing cone so your current facing direction is visually unmistakable on the map.
            const curAng = me.facing * Math.PI / 4;
            const coneR = tile * 1.35;
            c.save();
            c.beginPath();
            c.moveTo(mcx, mcy);
            c.arc(mcx, mcy, coneR, curAng - Math.PI / 4, curAng + Math.PI / 4);
            c.closePath();
            c.fillStyle = css(withAlpha(needsTurn ? rgb(0xe0695e) : Amber, needsTurn ? 0.10 : 0.12));
            c.fill();
            c.strokeStyle = css(withAlpha(needsTurn ? rgb(0xe0695e) : Amber, needsTurn ? 0.42 : 0.45));
            c.lineWidth = 1.4;
            c.stroke();
            c.restore();

            // 2. When an enemy is to your side or behind you, draw a pulsing curved amber turn-arc + clickable "↻ FACE" badge!
            if (needsTurn && !s.faceDrag) {
                const foeAng = foeDir * Math.PI / 4;
                let diff = foeAng - curAng;
                while (diff > Math.PI) diff -= Math.PI * 2;
                while (diff < -Math.PI) diff += Math.PI * 2;
                const pulse = reduced ? 1 : 0.68 + 0.32 * Math.sin(s.clock * 5.2);
                const arcR = radius + Math.max(10, tile * 0.42);
                c.save();
                c.beginPath();
                c.arc(mcx, mcy, arcR, curAng, curAng + diff, diff < 0);
                c.strokeStyle = css(withAlpha(Amber, 0.92 * pulse));
                c.lineWidth = 2.6;
                c.setLineDash([5, 3]);
                c.stroke();
                c.setLineDash([]);
                // Bold arrowhead pointing straight toward the enemy along the turn ring
                const ax = mcx + Math.cos(foeAng) * (arcR + 4);
                const ay = mcy + Math.sin(foeAng) * (arcR + 4);
                c.translate(ax, ay);
                c.rotate(foeAng);
                c.beginPath();
                c.moveTo(8, 0);
                c.lineTo(-5, -6);
                c.lineTo(-3, 0);
                c.lineTo(-5, 6);
                c.closePath();
                c.fillStyle = css(withAlpha(Amber, 0.98 * pulse));
                c.fill();
                c.restore();

                // Clickable "↻ FACE" pill placed cleanly along the target direction
                const label = '↻ FACE';
                const [lw] = p.measure(label, 10, true);
                const bx = mcx + Math.cos(foeAng) * (arcR + 24) - (lw + 10) / 2;
                const by = mcy + Math.sin(foeAng) * (arcR + 24) - 9;
                const pill = rect(bx, by, bx + lw + 10, by + 18);
                const pillHover = contains(pill, s.hover[0], s.hover[1]);
                p.box(pill.left, pill.top, lw + 10, 18, withAlpha(Ink, 0.94));
                p.frame(pill.left, pill.top, lw + 10, 18, withAlpha(Amber, pillHover ? 1 : 0.88 * pulse));
                p.text(pill.left + 5, pill.top + 3, label, 10, withAlpha(Amber, 1), true);
                s.hits.push({rect: pill, action: 'face', target: String(foeDir)});
            }

            for (let dir = 0; dir < 8; ++dir) {
                const angle = dir * Math.PI / 4;
                const gx = Math.round(Math.cos(angle)), gy = Math.round(Math.sin(angle));
                const r = rect(x0 + (gx + 1) * third, y0 + (gy + 1) * third, x0 + (gx + 2) * third, y0 + (gy + 2) * third);
                const isFoeDir = needsTurn && dir === foeDir;
                if ((over || needsTurn) && !s.faceDrag) {
                    const near = contains(r, s.hover[0], s.hover[1]);
                    if (near || isFoeDir) p.box(r.left, r.top, third, third, withAlpha(Amber, near ? 0.45 : 0.25));
                    const alpha = dir === me.facing || near || isFoeDir ? 1 : over ? 0.65 : 0.3;
                    this.turnedText((r.left + r.right) / 2, (r.top + r.bottom) / 2, '>', Math.max(8, Math.round(third * 0.85)),
                        withAlpha(dir === me.facing || isFoeDir ? Amber : Paper, alpha), angle);
                }
                s.hits.push({rect: r, action: 'face', target: String(dir)});
            }
        }
        // Fire filling its cone: a glow under the flames.
        for (const t of s.fx.fire(s.clock))
            p.box(ox + t.x * tile + 1, oy + t.y * tile + 1, tile - 2, tile - 2, withAlpha(rgb(0xff7a2c), 0.15 + 0.4 * t.heat));
        for (const m of s.fx.marks(b, s.clock, reduced)) this.drawMark(m, ox, oy, tile);
        // A fall: rings bursting out from where they went down.
        for (const ring of s.fx.rings(s.clock, reduced)) {
            const [rx, ry] = centre(ring.x, ring.y);
            c.beginPath();
            c.arc(rx, ry, ring.radius * tile, 0, Math.PI * 2);
            c.strokeStyle = css(withAlpha(rgb(0xff9a3c), 0.8 * ring.alpha));
            c.lineWidth = 3;
            c.stroke();
        }
        // The figures rising off the wolves: what each blow did.
        const floatColors = {hit: Paper, heavy: rgb(0xfff0c8), graze: rgb(0xb8ad98), miss: Muted, fire: rgb(0xff9a3c), down: rgb(0xff6a4c),
            heal: rgb(0x9fd08f), gift: rgb(0xc9b8ff)};
        for (const f of s.fx.floats(s.clock, reduced)) {
            const [fx, fy] = centre(f.x, f.y);
            const size = Math.round(clamp(tile * 0.5, 12, 18) * f.size);
            c.save();
            c.font = font(size, true);
            c.textAlign = 'center';
            c.textBaseline = 'middle';
            c.lineWidth = 3;
            c.strokeStyle = css(withAlpha(Ink, 0.9 * f.alpha));
            c.strokeText(f.text, fx, fy);
            c.fillStyle = css(withAlpha(floatColors[f.color], f.alpha));
            c.fillText(f.text, fx, fy);
            if (f.sub) {
                // Where it landed (doc 35's hit zones), smaller, under the figure.
                const small = Math.max(9, Math.round(size * 0.6));
                c.font = font(small, true);
                c.strokeText(f.sub, fx, fy + size * 0.8);
                c.fillStyle = css(withAlpha(Muted, f.alpha));
                c.fillText(f.sub, fx, fy + size * 0.8);
            }
            c.restore();
        }
        // What the others just did, a word or two under each: "steps in", "bites".
        for (const cap of s.fx.captions(s.clock)) {
            const f = b.fighters.find(o => o.id === cap.id);
            if (!f || f.status === 'fled') continue;
            const [wx, wy] = s.walkOffset(f.id, f.x, f.y, s.clock);
            say(centre(f.x + wx, f.y + wy), cap.text, colorOf(f), cap.alpha, true);
        }
        // Over: the arena fades out (how it ended is the fight screen's result card: combat.ts).
        if (b.over) {
            const fade = clamp((s.clock - s.battleOverSeenAt - 2) / 0.5, 0, 1);
            if (fade > 0) p.box(map.left, map.top, map.right - map.left, map.bottom - map.top, withAlpha(Ink, fade));
        }
    }

    /**
     * One's plan for the next turn (doc 37, phase 5), drawn while one's bar fills: the way to the tile planned and a
     * ghost there; the action in a word over it; a planned blow's line to its foe (stepping in first, if out of reach),
     * and planned fire's cone.
     */
    private drawPlan(b: BattleView, me: FighterView, centre: (x: number, y: number) => Point, tile: number, range: number): {at: Point; word: string} {
        const p = this.p, c = p.ctx, plan = b.plan!;
        const strike = plan.act === 'bite' || plan.act === 'sword' || plan.act === 'shove';
        const foe = b.fighters.find(f => f.id === plan.target);
        let at: [number, number] = plan.move ?? [me.x, me.y];
        const reach = plan.act === 'shove' ? 1 : range;
        if (!plan.move && strike && foe && apart(me.x, me.y, foe.x, foe.y) > reach) {
            const step = stepToward(b, me, foe, reach);
            if (step) at = [step.x, step.y];
        }
        const moved = at[0] !== me.x || at[1] !== me.y;
        if (moved) {
            c.save();
            c.setLineDash([4, 4]);
            p.lines(pathTo(b, [me.x, me.y], at).map(([x, y]) => centre(x, y)), withAlpha(Amber, 0.75), 2);
            c.restore();
            this.drawToken({...me, x: at[0], y: at[1]}, centre(at[0], at[1]), tile, Amber, 0.5, false);
        }
        const from = centre(at[0], at[1]);
        if (strike && foe) {
            c.save();
            c.setLineDash([5, 4]);
            p.lines([from, centre(foe.x, foe.y)], withAlpha(rgb(0xe0695e), 0.75), 2);
            c.restore();
        }
        if (plan.act === 'flame' && b.flame) {
            const [tx, ty] = plan.target.split(',').map(Number);
            for (const [x, y] of coneTiles(b, at[0], at[1], tx, ty, b.flame.length, b.flame.angle)) {
                const [cx, cy] = centre(x, y);
                p.frame(cx - tile / 2 + 2, cy - tile / 2 + 2, tile - 4, tile - 4, withAlpha(rgb(0xff9a3c), 0.6));
            }
        }
        // The action, in a word, said over where it will be done (once the names are placed).
        const words: Record<string, string> = {bite: 'BITE', sword: 'STRIKE', flame: 'FIRE', tend: 'TEND', roll: 'ROLL', rest: 'REST', hold: 'TAKE SWORD',
            stow: 'STOW', pickup: 'PICK UP', flee: 'FLEE', guard: 'GUARD', shove: 'SHOVE'};
        return {at: from, word: plan.act ? `NEXT · ${words[plan.act] ?? plan.act.toUpperCase()}` : 'NEXT'};
    }

    /**
     * A fighter's token: a dark disc rimmed in its side's colour, its `W`, a wedge on the rim where it faces, and a
     * ring round it for its health. Downed, it lies on its side and pulses; dead, grey. `ring` false for a ghost.
     */
    private drawToken(f: FighterView, [x, y]: Point, tile: number, color: Color, alpha: number, ring: boolean, flash = 0, was = f.health) {
        const c = this.p.ctx;
        const r = clamp(tile * 0.38, 8, 16);
        const fallen = f.status === 'downed' || f.status === 'dead';
        const rim = fallen ? this.fallenColor(f.status) : color;
        c.save();
        c.globalAlpha = alpha;
        c.beginPath();
        c.arc(x, y, r, 0, Math.PI * 2);
        c.fillStyle = css(withAlpha(Ink, 0.92));
        c.fill();
        c.strokeStyle = css(rim);
        c.lineWidth = 2;
        if (f.stalking && !fallen) c.setLineDash([3, 3]);   // Stalking (doc 40): a broken rim, low to the ground.
        c.stroke();
        c.setLineDash([]);
        if (ring && f.status !== 'dead') {
            const share = Math.max(0, Math.min(1, f.health / 100));
            c.beginPath();
            c.arc(x, y, r + 3, -Math.PI / 2, Math.PI * 1.5);
            c.strokeStyle = css(withAlpha(Ink, 0.8));
            c.lineWidth = 3;
            c.stroke();
            // What the last blow took, draining away (light), ahead of what is left.
            const before = Math.max(share, Math.min(1, was / 100));
            if (before > share) {
                c.beginPath();
                c.arc(x, y, r + 3, -Math.PI / 2 + share * Math.PI * 2, -Math.PI / 2 + before * Math.PI * 2);
                c.strokeStyle = css(withAlpha(Paper, 0.85));
                c.stroke();
            }
            if (share > 0) {
                c.beginPath();
                c.arc(x, y, r + 3, -Math.PI / 2, -Math.PI / 2 + share * Math.PI * 2);
                c.strokeStyle = css(share > 0.5 ? withAlpha(rgb(0x9fd08f), 0.9) : share > 0.25 ? withAlpha(Amber, 0.95) : withAlpha(rgb(0xe0695e), 0.95));
                c.stroke();
            }
        }
        if (flash > 0) {
            // Struck: a flash of white over the disc.
            c.beginPath();
            c.arc(x, y, r, 0, Math.PI * 2);
            c.fillStyle = css(withAlpha(rgb(0xfff4dc), 0.85 * flash));
            c.fill();
        }
        if (!fallen) {
            // The wedge: where it faces.
            const a = f.facing * Math.PI / 4;
            c.beginPath();
            c.moveTo(x + Math.cos(a) * (r + 7), y + Math.sin(a) * (r + 7));
            c.lineTo(x + Math.cos(a + 0.42) * (r - 1), y + Math.sin(a + 0.42) * (r - 1));
            c.lineTo(x + Math.cos(a - 0.42) * (r - 1), y + Math.sin(a - 0.42) * (r - 1));
            c.closePath();
            c.fillStyle = css(color);
            c.fill();
            if (f.guarding) {
                // On guard (doc 37): a bar across its front.
                c.beginPath();
                c.arc(x, y, r + 7, a - 1.05, a + 1.05);
                c.strokeStyle = css(Paper);
                c.lineWidth = 4;
                c.stroke();
            }
        }
        c.restore();
        const size = Math.round(r * 1.15);
        // Game in a hunt (doc 41) is its own glyph in its own colour; "!" once it has noticed the hunters.
        const glyph = f.animal ? f.animal.glyph : 'W';
        const tint = f.animal ? rgb(parseInt(f.animal.color.replace('#', ''), 16) || 0xb89a74) : color;
        if (fallen) this.turnedText(x, y, glyph, size, rim, Math.PI / 2);
        else {
            this.turnedText(x, y, glyph, size, withAlpha(tint, alpha), 0);
            // What it has made of you (doc 40, hunts): "?" half noticed, "!" alert; game that runs (doc 53): "!" watching,
            // "»" fleeing, "~" calming, and grazing its glyph alone ("?" when it half notices you).
            const st = f.animal?.state ?? '';
            const mark = !f.animal ? '' : st === 'fleeing' ? '»' : st === 'calming' ? '~' : st === 'watching' ? '!'
                : st === 'grazing' ? (f.animal.notice === 1 ? '?' : '')
                : f.animal.notice >= 2 || (f.animal.aware && !f.animal.notice) ? '!' : f.animal.notice === 1 ? '?' : '';
            if (mark) this.turnedText(x + r * 0.95, y - r * 0.95, mark, Math.max(9, Math.round(r * 0.9)), withAlpha(Amber, alpha), 0);
            if (f.mouth === 'sword') this.turnedText(x + r * 0.95, y - r * 0.95, '†', Math.max(9, Math.round(r * 0.9)), withAlpha(Paper, alpha), 0.6);
            if (f.waiting) this.turnedText(x, y + r * 1.25, '⋯', Math.max(9, Math.round(r * 0.9)), withAlpha(Amber, alpha), 0);   // Lying in wait (doc 53).
        }
    }

    /** A blow's chance in a badge beside a foe ("81%", and "side" or "behind" when it helps); −1: out of reach. */
    private chanceBadge([x, y]: Point, tile: number, chance: number, from: 'front' | 'side' | 'back' | 'ambush', placed?: Rect[], why = '') {
        const p = this.p;
        const words = chance < 0 ? 'out of reach'
            : why ? `${Math.round(chance)}% · ${why}`       // (Game that runs: its dodge, by what it knew of you: doc 53.)
            : `${Math.round(chance)}%${from === 'ambush' ? ' · ambush' : from === 'back' ? ' · behind' : from === 'side' ? ' · side' : ''}`;
        const size = 12;
        const [w] = p.measure(words, size, true);
        const r = clamp(tile * 0.38, 8, 16);
        const bx = x + r + 6, by = y - r - 18;
        p.box(bx - 4, by - 1, w + 8, 17, withAlpha(Ink, 0.92));
        p.frame(bx - 4, by - 1, w + 8, 17, withAlpha(chance < 0 ? Muted : Amber, 0.8));
        p.text(bx, by, words, size, chance < 0 ? Muted : Amber, true);
        placed?.push(rect(bx - 4, by - 1, bx + w + 4, by + 16));
    }

    /** A character drawn turned, centred on a point (the facing arrows). */
    private turnedText(x: number, y: number, text: string, size: number, color: Color, angle: number) {
        const c = this.p.ctx;
        c.save();
        c.translate(x, y);
        c.rotate(angle);
        c.font = font(size, true);
        c.fillStyle = css(color);
        c.textAlign = 'center';
        c.textBaseline = 'middle';
        c.fillText(text, 0, 0);
        c.restore();
    }

    // ------------------------------------------------------------------ The local map

    private fightView: {cx: number; cy: number; tile: number} | null = null;
    private lastExploreView: {cx: number; cy: number; tile: number} | null = null;

    /**
     * In a fight, keep the camera steadily centered on the player wolf so enemy steps never jolt or throw the view off!
     * Zoom stays comfortably tight around the player, easing out slightly only if the nearest fighting foe is far away.
     */
    private fightFrame(mapW: number, mapH: number): {cx: number; cy: number; tile: number} | null {
        const s = this.s, b = s.battle;
        if (!b) {
            this.fightView = null;
            return null;
        }
        const standing = b.fighters.filter(f => f.status !== 'fled');
        const me = standing.find(f => f.id === s.selfId);
        let cx = b.arena.x + b.arena.w / 2;
        let cy = b.arena.y + b.arena.h / 2;
        let maxDx = 5;
        let maxDy = 4;
        if (me) {
            cx = me.x + 0.5;
            cy = me.y + 0.5;
            const foe = standing.filter(f => f.side !== me.side && f.status === 'fighting')
                .sort((a, d) => apart(me.x, me.y, a.x, a.y) - apart(me.x, me.y, d.x, d.y))[0];
            if (foe) {
                maxDx = Math.max(maxDx, Math.min(10, Math.abs(foe.x - me.x) + 2));
                maxDy = Math.max(maxDy, Math.min(8, Math.abs(foe.y - me.y) + 2));
            }
        }
        const tile = clamp(Math.min(mapW * 0.92 / (maxDx * 2 + 4), mapH * 0.9 / (maxDy * 2 + 5)), 18, 30);
        const want = {cx, cy, tile};
        const v = this.fightView ?? this.lastExploreView;
        const ease = (a: number, c: number) => Math.abs(c - a) < 0.01 ? c : a + (c - a) * 0.16;
        this.fightView = !v ? want : {cx: ease(v.cx, want.cx), cy: ease(v.cy, want.cy), tile: ease(v.tile, want.tile)};
        return this.fightView;
    }

    private drawLocal() {
        const s = this.s, p = this.p;
        // The sky's look follows the server's over a few seconds (ambient.ts), so a seam never snaps it; across an
        // outdoor seam the old cell's weather is held where it lay (seamOffset) while the new cell's comes in.
        const self = s.entities.get(s.selfId);
        let offset: [number, number] | null = null;
        if (this.skyCell && s.cellId !== this.skyCell) {
            offset = seamOffset(s.snapshot, this.skyCell, s.cellId);
            // Not on the travel map: where the wolf walked over a seam (at the edge of both cells), the new cell is
            // where its step says.
            const edge = (x: number, y: number, w: number, h: number) => Math.min(x, y, w - x, h - y) < 3;
            if (!offset && self && this.skySelf && edge(...this.skySelf, ...this.skySize) && edge(self.x, self.y, s.cellWidth, s.cellHeight))
                offset = [self.x - this.skySelf[0], self.y - this.skySelf[1]];
            this.skyAnchor = offset ? [this.skyAnchor[0] + offset[0], this.skyAnchor[1] + offset[1]] : [0, 0];
        }
        this.skyCell = s.cellId;
        this.skySelf = self ? [self.x, self.y] : null;
        this.skySize = [s.cellWidth, s.cellHeight];
        s.ambient.update(s.environment, s.weatherField, s.outdoors, s.clock, s.cellId, offset);
        const map = s.mapRect;
        const mapW = map.right - map.left, mapH = map.bottom - map.top;
        // A small room fills the map (up to 28 pixels a tile); anything larger shows at the chosen zoom.
        const fit = Math.min(mapW * 0.92 / s.cellWidth, mapH * 0.9 / s.cellHeight);
        // And never so small that the map would show more than the screen the server sends whole (doc 80, screen.ts).
        s.tileSize = Math.max(ZoomTiles[s.zoom] ?? 22, Math.min(28, fit), screenTile(mapW, mapH));
        const fight = this.fightFrame(mapW, mapH);
        if (fight) s.tileSize = fight.tile;
        // A cell that fits is centred; a larger one follows the wolf, stopping at the edges of what can be shown (the
        // cell, and the ground round it past a seam: doc 70) so no empty canvas shows. Shift/Ctrl + wheel look around
        // (mapPan) until the wolf next moves.
        const viewX = (map.left + map.right) / 2, viewY = (map.top + map.bottom) / 2;
        const me = s.entities.get(s.selfId);
        const ground = fight ? {x0: 0, y0: 0, x1: s.cellWidth - 1, y1: s.cellHeight - 1} : s.groundExtent();
        // Where tile 0 goes on screen, along one axis, for tiles `first` to `last` shown.
        const axis = (center: number, low: number, high: number, first: number, last: number, self: number) => {
            const span = (last - first + 1) * s.tileSize;
            if (span <= high - low || !me) return center - ((first + last + 1) / 2) * s.tileSize;
            return clamp(center - self * s.tileSize, high - (last + 1) * s.tileSize, low - first * s.tileSize);
        };
        // Looking around stays on the screen (doc 80): the map is never panned past the rectangle shown whole.
        if (!fight && me && (!s.outdoors || !s.fringe)) {
            const r = screenRect(me.x, me.y, s.cellWidth, s.cellHeight, s.fringe);
            const keep = (i: 0 | 1, base: number, low: number, high: number, first: number, last: number) => {
                const least = high - (last + 1) * s.tileSize - base, most = low - first * s.tileSize - base;
                if (least <= most) s.mapPan[i] = clamp(s.mapPan[i], least, most);
            };
            keep(0, axis(viewX, map.left, map.right, ground.x0, ground.x1, me.x), map.left, map.right, r.x0, r.x1);
            keep(1, axis(viewY, map.top, map.bottom, ground.y0, ground.y1, me.y), map.top, map.bottom, r.y0, r.y1);
        }
        const [shakeX, shakeY] = fight ? s.fx.shake(s.clock, s.reducedMotion) : [0, 0];
        // Outdoors, follow the wolf through a seam. Clamping the camera to the current cell's ground made it stop
        // before the wolf crossed, even though the adjoining ground was already visible in the fringe.
        s.mapOrigin = fight ? [viewX - fight.cx * s.tileSize + s.mapPan[0] + shakeX, viewY - fight.cy * s.tileSize + s.mapPan[1] + shakeY]
            : s.outdoors && s.fringe && me ? [viewX - me.x * s.tileSize + s.mapPan[0], viewY - me.y * s.tileSize + s.mapPan[1]]
                : [axis(viewX, map.left, map.right, ground.x0, ground.x1, me?.x ?? 0) + s.mapPan[0],
                    axis(viewY, map.top, map.bottom, ground.y0, ground.y1, me?.y ?? 0) + s.mapPan[1]];
        if (!fight && s.tileSize > 0) {
            this.lastExploreView = {cx: (viewX - s.mapOrigin[0]) / s.tileSize, cy: (viewY - s.mapOrigin[1]) / s.tileSize, tile: s.tileSize};
        }
        // A crossing keeps the wolf where it was on screen for a moment, then the view slides to where it belongs.
        const cellKey = `${s.cellId}|${s.cellGeneration}`;
        if (me) {
            const screen: Point = [s.mapOrigin[0] + me.x * s.tileSize, s.mapOrigin[1] + me.y * s.tileSize];
            if (this.lastCell && this.lastCell !== cellKey && this.lastSelfScreen)
                s.cameraShift = [clamp(this.lastSelfScreen[0] - screen[0], -600, 600), clamp(this.lastSelfScreen[1] - screen[1], -400, 400)];
            this.lastCell = cellKey;
            this.lastSelfScreen = [screen[0] + s.cameraShift[0], screen[1] + s.cameraShift[1]];
        }
        // On whole device pixels, as the ground's copy is drawn (TerrainLayer): every wolf, mark and bubble then moves
        // with the ground, pixel for pixel, as the camera follows (never a pixel against it, as the ground stepped
        // and the rest glided).
        s.mapOrigin = snapToDevice(p.ctx, s.mapOrigin[0] + s.cameraShift[0], s.mapOrigin[1] + s.cameraShift[1]);
        const [ox, oy] = s.mapOrigin, tile = s.tileSize;
        const cell = obj(s.snapshot, 'cell');
        this.drawEnvironment(false);
        // Only the tiles on screen (and a margin, kept offscreen) are drawn: a large cell has tens of thousands more.
        const terrainView = {x0: Math.max(ground.x0, Math.floor((map.left - ox) / tile) - 1),
            y0: Math.max(ground.y0, Math.floor((map.top - oy) / tile) - 1), x1: Math.min(ground.x1, Math.ceil((map.right - ox) / tile) + 1),
            y1: Math.min(ground.y1, Math.ceil((map.bottom - oy) / tile) + 1)};
        this.terrain.draw(p, s, terrainView, ox, oy, tile);
        // Actions come only from doors and wolves the server shows.
        // Doors and stairs are dimmed by the night as the ground is (lights.ts), a doorway's marker a little less, so it
        // can still be found: none of them is a light.
        const night = 1 - groundIllumination(s), markerNight = night * 0.75;
        for (const door of objects(s.snapshot, 'doors')) {
            const x = ox + num(door, 'x') * tile, y = oy + num(door, 'y') * tile;
            if (isStairs(s.glyphAt(Math.floor(num(door, 'x')), Math.floor(num(door, 'y'))), str(door, 'name'))) {
                // Stairs are the ground's own steps (the user, 2026-11-14: "stairs are glowing at night and it's
                // confusing"): no lit door marker over them, only a faint edge round their tile, as dim as the night
                // makes the ground, so they read as stairs and can still be found.
                const x0 = ox + Math.floor(num(door, 'x')) * tile, y0 = oy + Math.floor(num(door, 'y')) * tile;
                p.ctx.save();
                p.ctx.strokeStyle = css(nightColor(withAlpha(Paper, 0.32), night));
                p.ctx.lineWidth = 1;
                p.ctx.setLineDash?.([3, 2]);
                p.ctx.strokeRect(x0 + 1.5, y0 + 1.5, tile - 3, tile - 3);
                p.ctx.restore();
            } else {
                const locked = bool(door, 'locked');
                const mark = nightColor(locked ? Muted : Amber, markerNight);
                p.box(x - 8, y - 10, 17, 22, Ink);
                p.text(x - 7, y - 10, locked ? '×' : bool(door, 'open') ? '/' : '+', 17, mark, true);
                p.frame(x - 11, y - 13, 23, 27, withAlpha(mark, 0.25));
            }
            s.hits.push({rect: rect(x - 15, y - 16, x + 15, y + 16), action: 'target', target: str(door, 'id')});
        }
        // A Chapter's camps, Halls and Holds (doc 32, 5.7): its colour; dim while being built; grey in ruin.
        for (const st of objects(s.snapshot, 'structures')) {
            const x = ox + (num(st, 'x') + 0.5) * tile, y = oy + (num(st, 'y') + 0.5) * tile;
            const hex = str(st, 'colour');
            const base = bool(st, 'ruin') ? Muted : /^#[0-9a-f]{6}$/i.test(hex) ? rgb(parseInt(hex.slice(1), 16)) : Amber;
            const alpha = bool(st, 'built') ? 0.35 + 0.65 * Math.max(0, num(st, 'condition')) / 100 : 0.35;
            const size = clamp(Math.round(tile * 0.7), 11, 17);
            const [gw, gh] = p.measure(str(st, 'glyph', '?'), size, true);
            p.text(x - gw / 2, y - gh / 2, str(st, 'glyph', '?'), size, withAlpha(base, alpha), true);
            if (!bool(st, 'built')) p.frame(x - tile * 0.45, y - tile * 0.45, tile * 0.9, tile * 0.9, withAlpha(base, 0.3));
        }
        // The town's notice board (doc 54): a post with notices pinned to it; pointing at it says how many.
        for (const bd of objects(s.snapshot, 'boards')) {
            const x = ox + num(bd, 'x') * tile, y = oy + num(bd, 'y') * tile;
            const size = clamp(Math.round(tile * 0.7), 11, 17);
            const [gw, gh] = p.measure('¶', size, true);
            p.text(x - gw / 2, y - gh / 2, '¶', size, withAlpha(Paper, 0.85), true);
            if (Math.hypot(x - s.hover[0], y - s.hover[1]) < 14) {
                const label = `Notice board · ${num(bd, 'notices')} ${num(bd, 'notices') === 1 ? 'notice' : 'notices'}`;
                const [lw] = p.measure(label, 9, false);
                p.box(x + 10, y - 9, lw + 10, 18, Panel);
                p.text(x + 15, y - 5, label, 9, Paper);
            }
        }
        // The festival race's next mark (doc 54, 6), for a wolf running it.
        {
            const now = obj(obj(obj(s.snapshot, 'self'), 'festival'), 'now');
            if (now && str(now, 'kind') === 'race') {
                const x = ox + num(now, 'x') * tile, y = oy + num(now, 'y') * tile;
                const size = clamp(Math.round(tile * 0.8), 12, 18);
                const [gw, gh] = p.measure('⚐', size, true);
                p.text(x - gw / 2, y - gh / 2, '⚐', size, withAlpha(Amber, 1), true);
                p.frame(x - tile * 0.6, y - tile * 0.6, tile * 1.2, tile * 1.2, withAlpha(Amber, 0.6));
            }
        }
        // Players' market stalls (doc 54): a pennant over the spot; pointing at it says how many wares.
        for (const sl of objects(s.snapshot, 'stalls')) {
            const x = ox + num(sl, 'x') * tile, y = oy + num(sl, 'y') * tile;
            const size = clamp(Math.round(tile * 0.6), 10, 15);
            const [gw, gh] = p.measure('⚑', size, true);
            p.text(x - gw / 2, y - tile * 0.55 - gh / 2, '⚑', size, withAlpha(Amber, 0.9), true);
            if (Math.hypot(x - s.hover[0], y - s.hover[1]) < 14) {
                const label = `A wolf's stall · ${num(sl, 'wares')} ${num(sl, 'wares') === 1 ? 'ware' : 'wares'}`;
                const [lw] = p.measure(label, 9, false);
                p.box(x + 10, y - 9, lw + 10, 18, Panel);
                p.text(x + 15, y - 5, label, 9, Paper);
            }
        }
        // A home's stores (doc 36): larder, chest, wardrobe, woodpile; whose and what's in it when the pointer is near.
        for (const st of objects(s.snapshot, 'stores')) {
            const x = ox + num(st, 'x') * tile, y = oy + num(st, 'y') * tile;
            const glyph = StoreGlyphs[str(st, 'kind')] ?? '?';
            const size = clamp(Math.round(tile * 0.6), 10, 15);
            const [gw, gh] = p.measure(glyph, size, true);
            p.text(x - gw / 2, y - gh / 2, glyph, size, withAlpha(Amber, 0.7), true);
            if (Math.hypot(x - s.hover[0], y - s.hover[1]) < 14) {
                const kind = str(st, 'kind');
                const label = `${str(st, 'owner')} ${kind} · ${str(st, 'contents')}`;
                const [lw] = p.measure(label, 9, false);
                p.box(x + 10, y - 9, lw + 10, 18, Panel);
                p.text(x + 15, y - 5, label, 9, Paper);
            }
        }
        // Interactive world containers (chests, stash crates, supply boxes): clickable to walk over & loot!
        for (const ct of objects(s.snapshot, 'containers')) {
            const x = ox + num(ct, 'x') * tile, y = oy + num(ct, 'y') * tile;
            const items = arr(ct, 'items');
            const hasLoot = items.length > 0;
            const c = p.ctx;
            const w = clamp(Math.round(tile * 0.76), 14, 22), h = clamp(Math.round(tile * 0.60), 11, 17);
            const pulse = s.reducedMotion ? 1 : 0.72 + 0.28 * Math.sin(s.clock * 2.4);
            c.save();
            if (hasLoot) {
                const grad = c.createRadialGradient(x, y, 2, x, y, tile * 0.95);
                grad.addColorStop(0, `rgba(232, 194, 114, ${(0.28 * pulse).toFixed(3)})`);
                grad.addColorStop(1, 'rgba(232, 194, 114, 0)');
                c.fillStyle = grad;
                c.beginPath();
                c.arc(x, y, tile * 0.95, 0, Math.PI * 2);
                c.fill();
            }
            // Wooden chest/crate silhouette with brass clasp
            c.fillStyle = hasLoot ? '#5a3d24' : '#332b23';
            c.strokeStyle = hasLoot ? `rgba(235, 198, 122, ${(0.9 * pulse).toFixed(3)})` : 'rgba(138, 130, 116, 0.55)';
            c.lineWidth = 1.4;
            c.beginPath();
            c.roundRect(x - w / 2, y - h / 2, w, h, 3);
            c.fill();
            c.stroke();
            // Lid seam + brass latch
            c.beginPath();
            c.moveTo(x - w / 2 + 1, y - h * 0.12);
            c.lineTo(x + w / 2 - 1, y - h * 0.12);
            c.stroke();
            if (hasLoot) {
                c.fillStyle = '#f2cf84';
                c.fillRect(x - 2, y - h * 0.12 - 2, 4, 4.5);
            }
            c.restore();
            s.hits.push({rect: rect(x - 16, y - 16, x + 16, y + 16), action: 'container', target: str(ct, 'id')});
        }
        // Game's trails one has smelt out (doc 41): soft warm drifting mist wisps scaled by Scent skill & stillness.
        const trackFocus = s.scentFocus();
        for (const track of objects(obj(s.snapshot, 'wild'), 'tracks')) {
            const fresh = bool(track, 'fresh');
            const clarity = clamp(trackFocus.clarity * (s.tracking ? 1.15 : 0.72) * (fresh ? 1.0 : 0.65), 0.16, 1);
            let named = false;
            for (const t of arr(track, 'tiles')) {
                if (!Array.isArray(t) || t.length < 2) continue;
                const tx = Number(t[0]), ty = Number(t[1]);
                const x = ox + tx * tile, y = oy + ty * tile;
                this.drawScentMist(x + tile / 2, y + tile / 2, tile, 'track', `${str(track, 'name', 'game')}:${tx}:${ty}`, fresh ? 2.2 : 1.2, clarity, false);
                if (!named && s.hover[0] >= x && s.hover[0] < x + tile && s.hover[1] >= y && s.hover[1] < y + tile) {
                    named = true;
                    const label = `${str(track, 'name', 'game')}'s trail · ${fresh ? 'fresh' : 'old'}`;
                    const [lw] = p.measure(label, 9, false);
                    p.box(x + tile, y - 4, lw + 10, 18, Panel);
                    p.text(x + tile + 5, y, label, 9, Paper);
                }
            }
        }
        const resource = s.visibleResource();
        if (resource) {
            const x = ox + num(resource, 'x') * tile, y = oy + num(resource, 'y') * tile;
            p.text(x - 8, y - 12, '"', 19, wholeCount(resource, 'remaining') > 0 ? Sage : withAlpha(Muted, 0.5), true);
            s.hits.push({rect: rect(x - 14, y - 14, x + 14, y + 14), action: 'target', target: 'herb_patch'});
        }
        // (No sonar arcs centered on the player: scents appear over trails/POIs, sound ripples originate at the sound source.)
        let hovered = '';
        // Back from a fight, everyone fades in where it left them (doc 33).
        const fadeIn = clamp((s.clock - s.fightEndedAt) / 0.75, 0, 1);
        for (const view of s.battle ? [] : s.entities.values()) {
            if (s.cinematic.suppressedActors.has(view.id)) continue;
            const x = ox + view.x * tile, y = oy + view.y * tile;
            // Who they are to this wolf (doc 32): a party mate in the player's own amber, anyone hostile in red.
            const chapterColour = view.rel === 'chapter' && /^#[0-9a-f]{6}$/i.test(view.colour) ? rgb(parseInt(view.colour.slice(1), 16)) : null;
            const color = withAlpha(view.self || view.rel === 'party' ? Amber : view.hostile ? HostileRed : chapterColour ?? (view.kind === 'npc' ? Sage : Blue),
                fadeIn);
            if (view.self) {
                p.frame(x - 17, y - 17, 34, 34, withAlpha(Amber, 0.22 * fadeIn));
                p.box(x - 9, y - 10, 18, 21, Ink);
            } else if (view.rel === 'party') {
                // Keep party mates (including sneaking [W] mates) crisp and unmistakable against rain/cobblestones.
                p.box(x - 11, y - 10, 22, 20, withAlpha(Ink, 0.78 * fadeIn));
            }
            const wolfFont = clamp(Math.round(tile * 0.55), 10, 13);
            const reach = Math.min(13, tile * 0.55);
            if (view.state === 'downed' || view.state === 'dead') {
                // Downed: a sideways W flashing orange. Dead: a sideways W in gray.
                this.turnedText(x, y, 'W', wolfFont, withAlpha(this.fallenColor(view.state), fadeIn), Math.PI / 2);
            } else {
                const sneaking = view.state === 'crouching';
                const glyph = sneaking ? '[W]' : 'W';
                const [ww, wh] = p.measure(glyph, wolfFont, true);
                p.text(x - ww * 0.5, y - wh * 0.5, glyph, wolfFont, color, true);
                const arrowReach = sneaking ? Math.max(reach, ww * 0.5 + 5) : reach;
                this.turnedText(x + Math.cos(view.facing) * arrowReach, y + Math.sin(view.facing) * arrowReach, '>', 10, color, view.facing);
            }
            // Colour is never the only cue: a dot under a party mate, a "!" over anyone hostile.
            if (view.rel === 'party') p.box(x - 2, y + 11, 4, 3, color);
            else if (view.rel === 'chapter') p.box(x - 6, y + 12, 12, 1.5, color);     // A Chapter mate: underlined.
            else if (view.hostile && !view.self) p.text(x - 3, y - 25, '!', 12, color, true);
            // A mentor free to take a newcomer, as a newcomer sees them (doc 52): a small star over their shoulder.
            if (view.mentorFree && !view.hostile) p.text(x + 7, y - 26, '✦', 11, withAlpha(Sage, fadeIn), true);
            if (view.self && s.facingPreview && s.canFaceAt(s.hover))
                this.turnedText(x + Math.cos(s.previewFacing) * reach, y + Math.sin(s.previewFacing) * reach, '>', 10, withAlpha(color, 0.32),
                    s.previewFacing);
            s.hits.push({rect: rect(x - 14, y - 14, x + 14, y + 14), action: 'target', target: view.id});
            // Spoken to: a dashed gold ring that stays while they are chosen.
            if (s.talkTargets.includes(view.id)) {
                const c = p.ctx;
                c.save();
                c.setLineDash?.([4, 3]);
                c.beginPath();
                c.arc(x, y, 15, 0, Math.PI * 2);
                c.strokeStyle = css(withAlpha(Amber, 0.85));
                c.lineWidth = 1.6;
                c.stroke();
                c.restore();
            }
            // Pointed at in the In Sight list: a ring, so a name finds its wolf.
            if (s.highlight === view.id) {
                p.ctx.beginPath();
                p.ctx.arc(x, y, 19, 0, Math.PI * 2);
                p.ctx.strokeStyle = css(withAlpha(color, 0.8));
                p.ctx.lineWidth = 2;
                p.ctx.stroke();
            }
            if (Math.hypot(x - s.hover[0], y - s.hover[1]) < 20) hovered = view.id;
        }
        if (!s.battle) for (const actor of s.cinematic.actors.values()) {
            if (actor.cell !== s.cellId) continue;
            const [wx,wy] = actorPoint(actor,s.clock), x = ox + wx*tile, y = oy + wy*tile;
            const size = clamp(Math.round(tile*.55),10,13);
            this.turnedText(x,y,'W',size,Sage,actor.posture==='lying'?Math.PI/2:0);
            if (actor.posture==='sitting') p.box(x-4,y+6,8,1,Sage);
        }
        s.hoveredEntity = hovered;
        if (!s.battle && s.outdoors && !s.plainGlyphs) {
            const covered = paintUpperTiles(p.ctx, terrainView, ox, oy, tile,
                (x, y) => s.seenAt(x, y) === '0' ? undefined : s.glyphAt(x, y), nightLevel(1 - groundIllumination(s)));
            const radius = Math.min(12, tile * .38);
            const wolfFont = clamp(Math.round(tile * .56), 11, 15);
            const reach = Math.min(13, tile * 0.55);
            for (const ent of s.entities.values()) {
                if (!ent.self && ent.rel !== 'party') continue;
                if (s.cinematic.suppressedActors.has(ent.id)) continue;
                const x = ox + ent.x * tile, y = oy + ent.y * tile;
                if (!covered.some(r => x + radius >= r.left && x - radius <= r.right && y + radius >= r.top && y - radius <= r.bottom)) continue;
                const sneaking = ent.state === 'crouching';
                const glyph = ent.self || sneaking ? '[W]' : 'W';
                const c = p.ctx;
                c.save();
                c.font = font(wolfFont, true);
                c.textAlign = 'center'; c.textBaseline = 'middle';
                c.lineWidth = 3; c.strokeStyle = css(Ink); c.strokeText(glyph, x, y);
                c.fillStyle = css(withAlpha(Amber, .92)); c.fillText(glyph, x, y);
                c.restore();
                if (ent.rel === 'party') {
                    const arrowReach = sneaking ? Math.max(reach, wolfFont * 0.9 + 4) : reach;
                    this.turnedText(x + Math.cos(ent.facing) * arrowReach, y + Math.sin(ent.facing) * arrowReach, '>', 10, withAlpha(Amber, .92), ent.facing);
                    p.box(x - 2, y + 11, 4, 3, withAlpha(Amber, .92));
                }
            }
        }
        if (!s.battle) this.drawLandmarks(ox, oy, tile);
        if (!s.battle) this.drawSoundWaves(ox, oy, tile);
        if (!s.battle) this.drawBubbles(ox, oy, tile);
        // Where one's tie was when it was made (doc 52), for a while: a faint ring, never where they've gone since.
        const tieMark = obj(obj(obj(s.snapshot, 'self'), 'tie'), 'marker');
        if (tieMark && str(tieMark, 'cell') === s.cellId && !s.battle) {
            const x = ox + num(tieMark, 'x') * tile, y = oy + num(tieMark, 'y') * tile, c = p.ctx;
            c.save();
            c.setLineDash?.([3, 4]);
            c.beginPath();
            c.arc(x, y, 22, 0, Math.PI * 2);
            c.strokeStyle = css(withAlpha(Sage, 0.6));
            c.lineWidth = 1.5;
            c.stroke();
            c.restore();
            p.text(x - 22, y + 24, 'your tie', 9, withAlpha(Sage, 0.8));
        }
        // The tracked storyline's next place here (doc 58, 1): a gold diamond on its tile (only for specific pinpoints, not broad search zones).
        const tracked = obj(obj(s.snapshot, 'self'), 'tracked');
        if (tracked && num(tracked, 'radius', 0) <= 0 && str(tracked, 'cell') === s.cellId && !s.battle) {
            const x = ox + num(tracked, 'x') * tile, y = oy + num(tracked, 'y') * tile;
            p.text(x - 5, y - 8, '◆', 14, withAlpha(Amber, 0.9), true);
            p.text(x - 30, y + 12, str(tracked, 'label').slice(0, 30), 9, withAlpha(Amber, 0.8));
        }
        // Tutorial escape / destination lantern marker (e.g. Beat 4 exit street in Out of the Sump):
        // warm pulsing lantern ring on the map when in view, or a subtle glowing directional arrow at the viewport edge.
        const tutExit = obj(obj(obj(s.snapshot, 'self'), 'tutorial'), 'exit');
        if (tutExit && !s.battle) {
            const ex = ox + num(tutExit, 'x') * tile, ey = oy + num(tutExit, 'y') * tile;
            const exLabel = str(tutExit, 'label', 'ESCAPE');
            const pulse = s.reducedMotion ? 1 : 0.72 + 0.28 * Math.sin(s.clock * 2.6);
            const c = p.ctx;
            const onScreen = ex >= map.left + 14 && ex <= map.right - 14 && ey >= map.top + 14 && ey <= map.bottom - 14;
            c.save();
            if (onScreen) {
                const grad = c.createRadialGradient(ex, ey, 3, ex, ey, tile * 1.9);
                grad.addColorStop(0, `rgba(246, 214, 134, ${(0.34 * pulse).toFixed(3)})`);
                grad.addColorStop(1, 'rgba(246, 214, 134, 0)');
                c.fillStyle = grad;
                c.beginPath();
                c.arc(ex, ey, tile * 1.9, 0, Math.PI * 2);
                c.fill();
                c.strokeStyle = `rgba(246, 214, 134, ${(0.88 * pulse).toFixed(3)})`;
                c.lineWidth = 2;
                c.setLineDash?.([5, 3]);
                c.beginPath();
                c.arc(ex, ey, tile * 0.85, 0, Math.PI * 2);
                c.stroke();
                c.setLineDash?.([]);
                const text = `◆ ${exLabel}`;
                const [tw, th] = p.measure(text, 9.5, true);
                const lx = clamp(ex - tw / 2, map.left + 10, map.right - tw - 14);
                const ly = clamp(ey - tile * 1.15 - th, map.top + 10, map.bottom - th - 10);
                p.box(lx - 5, ly - 2, tw + 10, th + 5, withAlpha(Ink, 0.88));
                p.text(lx, ly, text, 9.5, withAlpha(Amber, 0.96), true);
            } else {
                // Clamp a crisp directional beacon pill to the edge toward the exit street.
                const cx = (map.left + map.right) / 2, cy = (map.top + map.bottom) / 2;
                const ang = Math.atan2(ey - cy, ex - cx);
                const dir = Math.cos(ang) < -0.35 ? '← ' : Math.cos(ang) > 0.35 ? '→ ' : Math.sin(ang) < 0 ? '↑ ' : '↓ ';
                const text = `${dir}${exLabel}`;
                const [tw, th] = p.measure(text, 9.5, true);
                const pillW = tw + 14, pillH = th + 8;
                const px = clamp(ex - pillW / 2, map.left + 12, map.right - pillW - 12);
                const py = clamp(ey - pillH / 2, map.top + 46, map.bottom - pillH - 42);
                c.fillStyle = 'rgba(22, 26, 22, 0.92)';
                c.strokeStyle = `rgba(246, 214, 134, ${(0.82 * pulse).toFixed(3)})`;
                c.lineWidth = 1.4;
                c.beginPath();
                c.roundRect(px, py, pillW, pillH, 999);
                c.fill();
                c.stroke();
                p.text(px + 7, py + 4, text, 9.5, withAlpha(Amber, 0.96), true);
            }
            c.restore();
        }
        if (s.battle) this.drawArena(s.battle, ox, oy, tile);
        else this.drawFights(ox, oy, tile);
        this.drawEnvironment(true);
        // Words on the map, kept to its corners: wind and height top left, travel and turning along the bottom.
        // Each on a small dark backing, so the glyphs under them never muddle them.
        const L = map.left + 14, T = map.top + 12, B = map.bottom;
        const label = (x: number, y: number, words: string, size: number, mono: boolean) => {
            const [w, h] = p.measure(words, size, mono);
            p.box(x - 5, y - 2, w + 10, h + 3, withAlpha(Ink, 0.9));
            p.text(x, y, words, size, Muted, mono);
        };
        label(L, T, 'N ^', 10, true);
        if (!s.battle) {                                            // (In a fight, the turn order has the top.)
            label(L + 46, T, windLabel(s.outdoors, s.windStrength, s.windDirection, s.windVariable), 9, false);
            label(L, T + 18, elevationLabel(s.selfHeight()), 8, true);
            // Quiet sensory scent whisper while actively Smelling: tells you *what* is on the breeze
            // (sharpening with stillness), never pinpointing exact tiles!
            if (s.scentingStrength > 0.18 && (s.scentCues.length > 0 || s.scentInterest.length > 0)) {
                const cueSummary = s.scentCues.length > 0 ? scentLabel(s.scentCues).replace(/^SCENT · /, '') : '';
                const hasTrail = s.scentInterest.some(pt => pt.kind === 'wolf_trail');
                const hasUpwind = s.scentInterest.some(pt => pt.kind !== 'wolf_trail');
                let sniff = '';
                if (s.scentRevealSeconds < 2.2) {
                    sniff = '~ faint scent drifting on the air';
                } else if (cueSummary) {
                    sniff = `~ ${cueSummary}${hasTrail ? ' · fading trail' : ''}`;
                } else if (hasUpwind && hasTrail) {
                    sniff = '~ wolf scent on the breeze · fading trail nearby';
                } else if (hasUpwind) {
                    sniff = '~ wolf scent carried on the breeze';
                } else {
                    sniff = '~ lingering wolf scent fading along the cobbles';
                }
                const [sw, sh] = p.measure(sniff, 9, false);
                p.box(L - 5, T + 34, sw + 10, sh + 4, withAlpha(Ink, 0.88));
                p.text(L, T + 36, sniff, 9, withAlpha(rgb(0xc8a4f0), clamp(s.scentingStrength, 0.25, 0.92)), false);
            }
        }
        const travel = obj(s.snapshot, 'travel');
        const travelling = bool(travel, 'active') || bool(travel, 'paused');
        if (travelling) {
            const w = mapW - 28;
            p.box(L, B - 44, w, 34, Panel);
            p.frame(L, B - 44, w, 34, Line);
            p.text(L + 10, B - 32, `TRAVEL · ${str(travel, 'status', 'Following your route')}`.slice(0, Math.max(20, Math.floor((w - 130) / 6.5))), 10,
                bool(travel, 'paused') ? Amber : Sage);
            const sx = L + w - 100;
            p.box(sx, B - 40, 92, 26, Raised);
            p.text(sx + 9, B - 32, 'STOP · ESC', 9, Paper, true);
            s.hits.push({rect: rect(sx, B - 40, sx + 92, B - 14), action: 'cancel_travel', target: ''});
        }
        if (s.facingPreview && s.canFaceAt(s.hover)) p.text(L, travelling ? B - 62 : B - 28, 'ALT · CLICK TO TURN', 9, Amber, true);
        const zLevel = Math.trunc(num(cell, 'z'));
        if (!travelling && zLevel !== 0) p.text(map.right - 92, B - 28, `FLOOR ${zLevel}`, 9, Muted, true);
    }

    // ------------------------------------------------------------------ The world map and the travel atlas

    /** The travel atlas, in the old frame, with its tabs (the nearby map is drawCountry). */
    private drawWorld() {
        const s = this.s, p = this.p;
        const tab = (x: number, label: string, action: string, active: boolean) => {
            p.box(x, 216, 130, 30, active ? Raised : Panel);
            p.frame(x, 216, 130, 30, active ? Sage : Line);
            p.text(x + 12, 224, label, 9, active ? Sage : Muted, true);
            s.hits.push({rect: rect(x, 216, x + 130, 246), action, target: ''});
        };
        tab(1250, 'NEARBY', 'nearby', !s.travelAtlas);
        tab(1390, 'KNOWN ROUTES', 'atlas', s.travelAtlas);
        this.drawTravelAtlas();
    }

    private drawTravelAtlas() {
        const s = this.s, p = this.p, extra = 0;
        p.text(613 + extra, 225, 'YOUR TRAVEL ATLAS', 10, Sage, true);
        p.text(613 + extra, 251, 'Choose a place you have visited. Travel happens on foot, cell by cell.', 12, Muted);
        // Only remembered geography: never live neighbourhood data.
        const cells: Json[] = [];
        const included = new Set<string>();
        for (const c of arr(s.snapshot, 'travelMap')) {
            if (!isObject(c)) continue;
            const id = str(c, 'id');
            if (str(c, 'knowledge') !== 'visited' || !id || included.has(id)) continue;
            if (![num(c, 'x', NaN), num(c, 'y', NaN), num(c, 'z', NaN)].every(Number.isFinite)) continue;
            cells.push(c);
            included.add(id);
            if (cells.length >= 256) break;
        }
        cells.sort((a, b) => (str(a, 'name') < str(b, 'name') ? -1 : str(a, 'name') > str(b, 'name') ? 1 : 0));
        const left = 613 + extra, listX = 1302, mapWidth = listX - left - 25;
        const top = 330, mapHeight = 355;
        p.box(left, top, mapWidth, mapHeight, rgb(0x121b1c));
        p.frame(left, top, mapWidth, mapHeight, Line);
        if (!cells.length) {
            p.paragraph(left + 22, top + 35, 'No visited places have arrived yet. Places seen only in the distance cannot be travel destinations.',
                mapWidth - 44, 13, Muted);
            return;
        }
        let minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
        for (const c of cells) {
            const x = boundedNum(c, 'x', -1e6, 1e6), y = boundedNum(c, 'y', -1e6, 1e6);
            minX = Math.min(minX, x);
            minY = Math.min(minY, y);
            maxX = Math.max(maxX, x + boundedNum(c, 'width', 1, 256, 32));
            maxY = Math.max(maxY, y + boundedNum(c, 'height', 1, 256, 24));
        }
        const k = Math.min((mapWidth - 44) / Math.max(1, maxX - minX), 311 / Math.max(1, maxY - minY));
        const offX = left + (mapWidth - (maxX - minX) * k) * 0.5, offY = top + (mapHeight - (maxY - minY) * k) * 0.5;
        const centers = new Map<string, Point>();
        const travel = obj(s.snapshot, 'travel');
        const destination = str(travel, 'destination');
        let destinationName = 'Known destination';
        const labels: Array<{text: string; x: number; y: number; bounds: Rect; color: Color; places: number}> = [];
        for (const c of cells) {
            const id = str(c, 'id');
            const w = boundedNum(c, 'width', 1, 256, 32), h = boundedNum(c, 'height', 1, 256, 24);
            const cx = offX + (boundedNum(c, 'x', -1e6, 1e6) - minX + w * 0.5) * k, cy = offY + (boundedNum(c, 'y', -1e6, 1e6) - minY + h * 0.5) * k;
            const sw = Math.max(8, w * k - 4), sh = Math.max(8, h * k - 4);
            const x = cx - sw * 0.5, y = cy - sh * 0.5;
            const isCurrent = id === s.cellId, selected = id === destination;
            const color = isCurrent ? Amber : selected ? Sage : withAlpha(Muted, 0.55);
            p.box(x, y, sw, sh, isCurrent ? rgb(0x2e3325) : rgb(0x1c2927));
            p.frame(x, y, sw, sh, color);
            if (sw > 70 && sh > 35) {
                const name = str(c, 'name').slice(0, Math.max(6, Math.trunc(sw / 7) - 2));
                const [lw] = p.measure(name, 9);
                const bounds = rect(x + 7, y + 7, x + 7 + lw, y + 22);
                const overlap = labels.find(l => bounds.left < l.bounds.right && bounds.right > l.bounds.left && bounds.top < l.bounds.bottom &&
                    bounds.bottom > l.bounds.top);
                if (overlap) {
                    overlap.text = `${++overlap.places} places · use list`;
                    overlap.color = Muted;
                    overlap.bounds.right = Math.max(overlap.bounds.right, overlap.x + p.measure(overlap.text, 9)[0]);
                } else labels.push({text: name, x: x + 7, y: y + 7, bounds, color, places: 1});
            }
            if (isCurrent) p.text(cx - 8, cy - 5, 'W>', 12, Amber, true);
            if (selected) destinationName = str(c, 'name', destinationName);
            centers.set(id, [cx, cy]);
            if (!isCurrent) s.hits.push({rect: rect(x, y, x + sw, y + sh), action: 'travel', target: id});
        }
        // Off-map interiors may share an origin with another cell: colliding labels become one hint, drawn after
        // every rectangle so none hides it.
        for (const l of labels) p.text(l.x, l.y, l.text, 9, l.color);
        let previous: Point | null = null;
        for (const step of arr(travel, 'route')) {
            const center = typeof step === 'string' ? centers.get(step) : undefined;
            if (!center) {
                previous = null;
                continue;
            }
            if (previous) p.lines([previous, center], withAlpha(Sage, 0.65), 2);
            previous = center;
        }
        const perPage = 8, lastPage = Math.floor((cells.length - 1) / perPage), page = clamp(s.travelPage, 0, lastPage);
        for (let i = 0; i < perPage && page * perPage + i < cells.length; ++i) {
            const c = cells[page * perPage + i];
            const id = str(c, 'id');
            const isCurrent = id === s.cellId, selected = id === destination;
            const y = 331 + i * 43;
            p.box(listX, y, 216, 39, selected ? Raised : Panel);
            p.text(listX + 9, y + 5, str(c, 'name').slice(0, 26), 10, isCurrent ? Amber : Paper);
            p.text(listX + 9, y + 23, `${isCurrent ? 'YOU ARE HERE' : 'VISITED · TRAVEL >'} · Z ${boundedNum(c, 'z', -1e6, 1e6).toFixed(0)}`, 8,
                isCurrent ? Amber : Muted, true);
            if (!isCurrent) s.hits.push({rect: rect(listX, y, listX + 216, y + 39), action: 'travel', target: id});
        }
        p.text(left, 697, 'DIM = remembered geography · no live remote activity', 9, Muted);
        p.text(listX + 55, 695, `${page + 1} / ${lastPage + 1}`, 9, Muted, true);
        for (const direction of [-1, 1]) {
            const x = listX + (direction < 0 ? 0 : 171);
            p.text(x + 9, 695, direction < 0 ? '<' : '>', 11, Sage, true);
            if ((direction < 0 && page > 0) || (direction > 0 && page < lastPage))
                s.hits.push({rect: rect(x, 687, x + 40, 717), action: 'travel_page', target: String(direction)});
        }
        const active = bool(travel, 'active'), paused = bool(travel, 'paused');
        if (active || paused) {
            p.text(left, 734, `TO ${destinationName}`.slice(0, extra > 150 ? 55 : 85), 12, paused ? Amber : Sage, false, true);
            p.text(left, 759, str(travel, 'status', 'Following route').slice(0, extra > 150 ? 63 : 93), 11, Muted);
            p.box(1390, 738, 128, 35, Raised);
            p.text(1401, 749, 'STOP · ESC', 10, Paper, true);
            s.hits.push({rect: rect(1390, 738, 1518, 773), action: 'cancel_travel', target: ''});
        } else p.text(left, 745, 'No teleporting. Closed doors require an explicit open action.', 11, Muted);
        p.text(left, 785, 'WASD or a local click takes over · choose a comfortable pace below', 9, Muted);
    }

    // ------------------------------------------------------------------ Gifts (doc 43)

    /** What Gifts have left on the arena's ground, as glyphs: fire, a fissure, a stone wall, loose, slick or flooded ground, a well. */
    private drawGiftGround(b: BattleView, ox: number, oy: number, tile: number) {
        const p = this.p, clock = this.s.clock, reduced = this.s.reducedMotion;
        const size = Math.max(11, Math.round(tile * 0.7));
        for (const g of b.ground) {
            const x = ox + g.x * tile, y = oy + g.y * tile, cx = x + tile / 2, cy = y + tile / 2;
            const flicker = reduced ? 0 : Math.floor(clock * 8 + g.x * 3 + g.y * 5) % 3;
            switch (g.kind) {
                case 'fire':
                    p.box(x + 1, y + 1, tile - 2, tile - 2, withAlpha(rgb(0xff7a2c), 0.18 + (reduced ? 0 : 0.08 * Math.sin(clock * 9 + g.x))));
                    this.turnedText(cx, cy, '^~*'[flicker], size, withAlpha(rgb(0xff8a3c), 0.9), 0);
                    break;
                case 'water':
                    p.box(x, y, tile, tile, withAlpha(rgb(0x3f86c4), 0.28));
                    this.turnedText(cx + (reduced ? 0 : Math.sin(clock * 2 + g.y) * tile * 0.08), cy, '≈', size, withAlpha(rgb(0x8fc4f0), 0.75), 0);
                    break;
                case 'fissure':
                    p.box(x, y, tile, tile, withAlpha(Ink, 0.7));
                    this.turnedText(cx, cy, '≀', size, withAlpha(rgb(0x8a6a3e), 0.95), Math.PI / 6);
                    break;
                case 'wall':
                    p.box(x + 1, y + 1, tile - 2, tile - 2, withAlpha(rgb(0x6d665a), 0.92));
                    p.frame(x + 1, y + 1, tile - 2, tile - 2, withAlpha(rgb(0x3d382f), 1));
                    this.turnedText(cx, cy, '#', size, rgb(0xd8cfb8), 0);
                    break;
                case 'loose':
                    this.turnedText(cx, cy, '∴', size, withAlpha(rgb(0xb8956a), 0.85), 0);
                    break;
                case 'slick':
                    p.box(x + 1, y + 1, tile - 2, tile - 2, withAlpha(rgb(0x9fd0ff), 0.1));
                    this.turnedText(cx, cy + tile * 0.15, '~', size, withAlpha(rgb(0xb8e0ff), 0.7), 0);
                    break;
                case 'well': {
                    const c = p.ctx;
                    for (let ring = 0; ring < 3; ++ring) {
                        c.beginPath();
                        const r = tile * (0.5 + ring + (reduced ? 0 : (clock * 0.8) % 1)) ;
                        c.arc(cx, cy, Math.max(1, Math.min(r, tile * 3.5)), 0, Math.PI * 2);
                        c.strokeStyle = css(withAlpha(rgb(0xa294c4), 0.5 * (1 - ring / 3)));
                        c.lineWidth = 1.5;
                        c.stroke();
                    }
                    this.turnedText(cx, cy, '@', size, rgb(0xc8b8f0), reduced ? 0 : -clock * 2);
                    break;
                }
            }
        }
    }

    /** A Gift being aimed (doc 43): its reach, whom it may be aimed at, and what it would take in from the tile pointed at. */
    private drawGiftAim(b: BattleView, me: FighterView, ox: number, oy: number, tile: number) {
        const s = this.s, p = this.p, c = p.ctx, g = s.aimedGift();
        if (!g) return;
        const tint = hexColor(FamilyColours[b.gift] ?? '#c9a640');
        const hx = Math.floor((s.hover[0] - ox) / tile), hy = Math.floor((s.hover[1] - oy) / tile);
        const shade = (x: number, y: number, alpha: number, frame = 0) => {
            p.box(ox + x * tile + 1, oy + y * tile + 1, tile - 2, tile - 2, withAlpha(tint, alpha));
            if (frame) p.frame(ox + x * tile + 1, oy + y * tile + 1, tile - 2, tile - 2, withAlpha(tint, frame));
        };
        const inArena = (x: number, y: number) => x >= b.arena.x && y >= b.arena.y && x < b.arena.x + b.arena.w && y < b.arena.y + b.arena.h;
        const ring = (f: FighterView) => {
            const x = ox + (f.x + 0.5) * tile, y = oy + (f.y + 0.5) * tile;
            c.save();
            c.setLineDash([4, 3]);
            c.beginPath();
            c.arc(x, y, Math.max(10, tile * 0.5), 0, Math.PI * 2);
            c.strokeStyle = css(withAlpha(tint, f.x === hx && f.y === hy ? 1 : 0.7));
            c.lineWidth = f.x === hx && f.y === hy ? 3 : 2;
            c.stroke();
            c.restore();
        };
        const within = (x: number, y: number, r: number) => apart(x, y, me.x, me.y) <= Math.max(1, r);
        // Its reach, faintly (not for the far-seeing).
        if (g.range > 0 && g.range < 99 && g.target !== 'dir')
            for (let y = me.y - g.range; y <= me.y + g.range; ++y)
                for (let x = me.x - g.range; x <= me.x + g.range; ++x)
                    if (inArena(x, y) && (x !== me.x || y !== me.y)) shade(x, y, 0.06);
        const foes = b.fighters.filter(f => f.side !== me.side && f.status === 'fighting' && !f.hidden);
        const allies = b.fighters.filter(f => f.side === me.side);
        switch (g.target) {
            case 'foe':
                for (const f of foes) if (within(f.x, f.y, g.range)) ring(f);
                break;
            case 'ally':
                for (const f of allies) if (f.status === 'fighting' && within(f.x, f.y, g.range)) ring(f);
                break;
            case 'downed':
                for (const f of allies) if (f.status === 'downed' && within(f.x, f.y, g.range)) ring(f);
                break;
            case 'any':
                for (const f of allies) if (f.status === 'fighting' && within(f.x, f.y, g.range)) ring(f);
                if (within(hx, hy, g.range) && inArena(hx, hy)) for (const [x, y] of giftArea(b, g, me.x, me.y, hx, hy)) shade(x, y, 0.3, 0.8);
                break;
            case 'tile':
                if (within(hx, hy, g.range) && inArena(hx, hy)) for (const [x, y] of giftArea(b, g, me.x, me.y, hx, hy)) shade(x, y, 0.3, 0.8);
                break;
            case 'dir':
                if (inArena(hx, hy) && (hx !== me.x || hy !== me.y)) for (const [x, y] of giftArea(b, g, me.x, me.y, hx, hy)) if (inArena(x, y)) shade(x, y, 0.3, 0.75);
                break;
            case 'foe+tile': {
                const chosen = b.fighters.find(f => f.id === s.giftFoe);
                if (!chosen) {
                    for (const f of foes) if (within(f.x, f.y, g.range)) ring(f);
                } else {
                    ring(chosen);
                    for (let y = chosen.y - g.tiles; y <= chosen.y + g.tiles; ++y)
                        for (let x = chosen.x - g.tiles; x <= chosen.x + g.tiles; ++x)
                            if (inArena(x, y) && !b.fighters.some(f => f.x === x && f.y === y)) shade(x, y, 0.1);
                    if (apart(hx, hy, chosen.x, chosen.y) <= g.tiles) {
                        shade(hx, hy, 0.4, 1);
                        p.lines([[ox + (chosen.x + 0.5) * tile, oy + (chosen.y + 0.5) * tile], [ox + (hx + 0.5) * tile, oy + (hy + 0.5) * tile]], withAlpha(tint, 0.8), 2);
                    }
                }
                break;
            }
            case 'shape': {
                // The tiles painted so far, numbered; the one pointed at, if it can join them.
                s.giftShape.forEach(([x, y], i) => {
                    shade(x, y, 0.45, 1);
                    this.turnedText(ox + (x + 0.5) * tile, oy + (y + 0.5) * tile, String(i + 1), Math.max(9, Math.round(tile * 0.4)), Paper, 0);
                });
                const joins = !s.giftShape.length || s.giftShape.some(([x, y]) => apart(x, y, hx, hy) === 1);
                if (inArena(hx, hy) && within(hx, hy, g.range) && joins && s.giftShape.length < g.tiles && !s.giftShape.some(([x, y]) => x === hx && y === hy))
                    shade(hx, hy, 0.2, 0.9);
                const cost = g.mana + g.perTile * s.giftShape.length;
                const words = `${s.giftShape.length}/${g.tiles} tiles · ${cost} mana${s.giftShape.length ? ' · Enter' : ''}`;
                const [w] = p.measure(words, 11, true);
                p.box(s.hover[0] + 14, s.hover[1] + 8, w + 8, 16, withAlpha(Ink, 0.9));
                p.text(s.hover[0] + 18, s.hover[1] + 9, words, 11, tint, true);
                break;
            }
        }
    }

    /** Beside each wolf, a glyph for each thing a Gift has put on it (doc 43); a wolf holding a Gift wears a turning ring. */
    private drawGiftMarks(b: BattleView, centre: (x: number, y: number) => Point, tile: number, radius: number) {
        const s = this.s, c = this.p.ctx, reduced = s.reducedMotion;
        for (const f of b.fighters) {
            if (f.status === 'fled' || f.hidden || !f.fx.length) continue;
            const [mx, my] = s.fx.offset(f.id, s.clock, reduced);
            const [wx, wy] = s.walkOffset(f.id, f.x, f.y, s.clock);
            const [x, y] = centre(f.x + mx + wx, f.y + my + wy);
            let i = 0;
            for (const fx of f.fx) {
                if (fx.id === 'channel') {
                    const tint = hexColor(FamilyColours[f.gift] ?? '#c9a640');
                    const turn = reduced ? 0 : s.clock * 2;
                    c.beginPath();
                    c.arc(x, y, radius + 7, turn, turn + Math.PI * 1.3);
                    c.strokeStyle = css(withAlpha(tint, 0.85));
                    c.lineWidth = 2;
                    c.stroke();
                    continue;
                }
                const mark = FxGlyphs[fx.id];
                if (!mark || i >= 4) continue;
                const angle = -Math.PI / 4 + i * (Math.PI / 4.5);
                const gx = x + Math.cos(angle) * (radius + 9), gy = y + Math.sin(angle) * (radius + 9);
                this.turnedText(gx, gy, mark[0], Math.max(9, Math.round(tile * 0.38)), hexColor(mark[1]), 0);
                ++i;
            }
        }
        // Read the Line (doc 43): a foe's intent, a dashed gold line to whom it means to strike, and a ghost where it means to go.
        for (const f of b.fighters) {
            if (!f.intent || f.status !== 'fighting') continue;
            const gold = hexColor('#e0c060');
            const from = centre(f.x, f.y);
            c.save();
            c.setLineDash([2, 4]);
            if (f.intent.move) {
                const to = centre(f.intent.move[0], f.intent.move[1]);
                this.p.lines([from, to], withAlpha(gold, 0.8), 2);
                c.beginPath();
                c.arc(to[0], to[1], radius * 0.7, 0, Math.PI * 2);
                c.strokeStyle = css(withAlpha(gold, 0.8));
                c.stroke();
            }
            const target = b.fighters.find(o => o.id === f.intent!.target);
            if (target) this.p.lines([f.intent.move ? centre(f.intent.move[0], f.intent.move[1]) : from, centre(target.x, target.y)], withAlpha(gold, 0.9), 2);
            c.restore();
        }
    }
}

/** A Gift's colour, from "#rrggbb". */
function hexColor(hex: string): Color {
    const n = parseInt(hex.replace('#', ''), 16);
    return rgb(Number.isFinite(n) ? n : 0xc9a640);
}

/** The glyph beside a wolf for each thing a Gift has put on it (doc 43), and its colour. */
const FxGlyphs: Record<string, [string, string]> = {
    frozen: ['*', '#a8d4ff'], soaked: ['≈', '#7fb8ea'], prone: ['v', '#d9c08c'], held: ['↑', '#c8b8f0'], crushed: ['▼', '#c8b8f0'],
    burdened: ['▼', '#a294c4'], lightened: ['△', '#c8b8f0'], anchored: ['⚓', '#c8b8f0'], weightless: ['△', '#e0d8ff'],
    doomed: ['☠', '#f0a8e0'], forewarned: ['!', '#f2dc8c'], seen_opening: ['◎', '#f2dc8c'], riposte: ['↺', '#f2dc8c'], read: ['◉', '#f2dc8c'],
    splashed: ['~', '#7fb8ea'], dusted: ['∵', '#d9c08c'], deafened: ['♪', '#c493d8'], dread: ['!', '#c493d8'], breathless: ['o', '#9fd0bc'],
    breeze: ['»', '#9fd0bc'], unmoored: ['?', '#8b99ec'], disoriented: ['?', '#8b99ec'], dizzy: ['@', '#8b99ec'], nausea: ['@', '#8b99ec'],
    dissociated: ['?', '#8b99ec'], blackout: ['z', '#a294c4'], stone_armor: ['▣', '#d8cfb8'], water_screen: ['◌', '#7fb8ea'], firm: ['▪', '#b8956a'],
    cracked: ['×', '#b8956a'], warmed: ['+', '#ffb35c'], washed: ['°', '#7fb8ea'], thirsty: ['°', '#5aa0d8'], dehydrated: ['°', '#5aa0d8'],
    heavy: ['▾', '#a294c4'], double_vision: ['∞', '#dcbc58'], hoarse: ['·', '#c493d8'],
};

/** A door that is a flight of stairs: on a stairs tile, or named so ("Rope End stairs", "Loft steps"). */
export function isStairs(glyph: string, name: string): boolean {
    return glyph === '^' || /\b(stairs?|steps)\b/i.test(name);
}

/** Words broken into lines no wider than `width` (the context's font), three at most (the last trails off). */
function wrapWords(c: CanvasRenderingContext2D, text: string, width: number): string[] {
    const lines: string[] = [];
    let line = '';
    for (const word of text.split(' ')) {
        const next = line ? `${line} ${word}` : word;
        if (line && c.measureText(next).width > width) {
            lines.push(line);
            line = word;
        } else line = next;
    }
    if (line) lines.push(line);
    if (lines.length > 3) return [...lines.slice(0, 2), lines[2] + (lines[2].endsWith('…') ? '' : '…')];
    return lines;
}
