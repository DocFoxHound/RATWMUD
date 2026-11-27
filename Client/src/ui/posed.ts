// A wolf in its pose and emotion (Docs/Design/87-poses-and-emotions.md): the posed dolls (wolfPaint.ts), wherever the
// game shows what a wolf is doing: the status panel, cards, In Sight, the dialogue window. Its own module, so that a page
// that never shows them (the Editor) neither imports nor ships the 282 posed paintings.
import {artCache} from './artwork.ts';
import {drawPortrait, paintedLook, type PortraitOptions, type Portraits} from './portrait.ts';
import {hasPosed, WolfPaper} from './wolfPaint.ts';
import {artKey, type Emotion, type Pose} from '../game/poses.ts';
import type {DollKey} from './fur.ts';

/** Where a posed painting is (tools/doll_prep.py --poses): fetched only when first shown. */
export function posedUrl(doll: DollKey, key: string): string {
    return new URL(`../assets/wolves/poses/${doll}/${key}.webp`, import.meta.url).href;
}

/** How a posed portrait is drawn (doc 87): its frame (wolfPaint.ts poseFrame: 'stage' keeps every pose at one scale,
 *  'pose' fits the pose), and, as for drawPortrait, paper, flip and margin. */
export interface PosedOptions extends Omit<PortraitOptions, 'view'> {
    frame?: 'stage' | 'pose';
    picture?: boolean;          // An uploaded picture the viewer may see, first (as drawPortrait); else always the doll.
}

/**
 * Draws a wolf in its pose and emotion (Docs/Design/87-poses-and-emotions.md): the posed doll in its own fur, the
 * painting doc 87's table picks (game/poses.ts artKey). Until that painting has arrived, the pose's neutral one, else
 * the standing profile (drawPortrait). False if there is nothing to draw yet.
 */
export function drawPosed(ctx: CanvasRenderingContext2D, portraits: Portraits, appearanceJson: unknown, pose: Pose, emotion: Emotion,
    x: number, y: number, w: number, h: number, artwork?: string, options: PosedOptions = {}): boolean {
    if (options.picture && artwork && artCache.get(artwork))
        return drawPortrait(ctx, portraits, appearanceJson, x, y, w, h, artwork, options);
    const look = paintedLook(appearanceJson);
    if (!look) return false;
    const wolves = portraits.wolves;
    wolves.posedUrl ??= posedUrl;
    const key = artKey(pose, emotion, k => hasPosed(look.doll, k));
    const chosen = wolves.posedReady(look.doll, key) ? key : wolves.posedReady(look.doll, pose) ? pose : '';
    if (!chosen) return drawPortrait(ctx, portraits, appearanceJson, x, y, w, h, undefined, {...options, view: 'profile'});
    const short = Math.min(w, h), pad = short * (options.pad ?? 0.07);
    ctx.save();
    if (options.paper === true) {
        ctx.fillStyle = WolfPaper;
        ctx.beginPath();
        ctx.roundRect(x, y, w, h, options.radius ?? short * 0.06);
        ctx.fill();
    }
    if (options.flip) {
        ctx.translate(2 * x + w, 0);
        ctx.scale(-1, 1);
    }
    const drawn = wolves.drawPosed(ctx, look.doll, chosen, look.fur, options.frame ?? 'pose', x + pad, y + pad, w - 2 * pad, h - 2 * pad);
    ctx.restore();
    return drawn;
}
