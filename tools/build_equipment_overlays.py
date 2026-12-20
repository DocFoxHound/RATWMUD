#!/usr/bin/env python3
"""Generates anatomically fitted transparent equipment overlays (1033x821) for all 6 wolf body dolls:
  - satchel            (weathered chestnut leather side satchel + cross-shoulder harness strap & brass buckle)
  - warden_cloak       (charcoal-black Warden Order cloak with gleaming double silver hem & throat clasp)
  - leather_leg_armor  (stitched leather leg guards/greaves with iron-buckled straps hugging all 4 legs)

Each overlay traces the exact pixel silhouette of its target wolf doll (wt/ink masks + anatomical anchors)
so every item hugs the neck, spine, flank, and limbs cleanly across small/medium/large male/female models.
"""
from __future__ import annotations

import math
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
WOLVES = ROOT / 'Client' / 'src' / 'assets' / 'wolves'
OUT = ROOT / 'Client' / 'src' / 'assets' / 'equipment'

# Exact anatomical anchors matching Client/src/ui/hud/dialogs.ts FurSpotsAt (1033x821 shared frame, wolves face left)
ANCHORS = {
    'female-small':  {'ears': (228, 220), 'crown': (218, 266), 'ruff': (261, 453), 'chest': (466, 514), 'back': (523, 384),
                      'fl': (399, 623), 'fr': (334, 623), 'hl': (804, 621), 'hr': (671, 621), 'tail': (848, 483)},
    'female-medium': {'ears': (171, 133), 'crown': (177, 187), 'ruff': (240, 381), 'chest': (477, 459), 'back': (528, 322),
                      'fl': (391, 594), 'fr': (315, 594), 'hl': (833, 586), 'hr': (698, 586), 'tail': (879, 425)},
    'female-large':  {'ears': (85, 53),   'crown': (107, 108), 'ruff': (210, 281), 'chest': (450, 363), 'back': (523, 213),
                      'fl': (397, 553), 'fr': (319, 553), 'hl': (828, 535), 'hr': (687, 535), 'tail': (897, 341)},
    'male-small':    {'ears': (234, 193), 'crown': (215, 239), 'ruff': (257, 417), 'chest': (491, 509), 'back': (540, 375),
                      'fl': (415, 615), 'fr': (350, 615), 'hl': (823, 603), 'hr': (702, 603), 'tail': (863, 463)},
    'male-medium':   {'ears': (176, 135), 'crown': (171, 189), 'ruff': (237, 378), 'chest': (474, 468), 'back': (531, 320),
                      'fl': (405, 594), 'fr': (322, 594), 'hl': (843, 584), 'hr': (703, 584), 'tail': (883, 439)},
    'male-large':    {'ears': (93, 48),   'crown': (113, 103), 'ruff': (240, 292), 'chest': (501, 351), 'back': (531, 203),
                      'fl': (419, 543), 'fr': (341, 543), 'hl': (858, 523), 'hr': (721, 523), 'tail': (905, 339)},
}


def load_body_mask(doll: str) -> tuple[np.ndarray, int, int]:
    wt = np.array(Image.open(WOLVES / f'{doll}-wt.png').convert('RGBA'))
    ink = np.array(Image.open(WOLVES / f'{doll}-ink.png').convert('RGBA'))
    mask = (wt[:, :, 0].astype(int) + wt[:, :, 1].astype(int) + wt[:, :, 2].astype(int) > 12) | (ink[:, :, 2] > 24)
    h, w = mask.shape
    return mask, w, h


def smooth_curve(vals: list[float], radius: int = 7) -> list[float]:
    n = len(vals)
    out = []
    for i in range(n):
        lo, hi = max(0, i - radius), min(n, i + radius + 1)
        out.append(sum(vals[lo:hi]) / (hi - lo))
    return out


def spine_and_belly(mask: np.ndarray, x0: int, x1: int, y_min: int, y_max: int) -> tuple[list[int], list[float], list[float]]:
    xs = list(range(x0, x1 + 1, 4))
    tops, bots = [], []
    last_t, last_b = float(y_min + 60), float(y_max - 60)
    for x in xs:
        col = np.where(mask[y_min:y_max, x])[0]
        if len(col) > 8:
            last_t = float(y_min + col[0])
            last_b = float(y_min + col[-1])
        tops.append(last_t)
        bots.append(last_b)
    return xs, smooth_curve(tops, 5), smooth_curve(bots, 5)


def mask_clip(img: Image.Image, mask: np.ndarray, dilate_px: int = 0) -> Image.Image:
    m = Image.fromarray((mask.astype(np.uint8) * 255), mode='L')
    if dilate_px > 0:
        m = m.filter(ImageFilter.MaxFilter(dilate_px * 2 + 1))
    arr = np.array(img)
    m_arr = np.array(m).astype(np.float32) / 255.0
    arr[:, :, 3] = (arr[:, :, 3].astype(np.float32) * m_arr).astype(np.uint8)
    return Image.fromarray(arr, mode='RGBA')


def add_drop_shadow(base: Image.Image, offset=(4, 6), blur=6, alpha=110) -> Image.Image:
    a = base.split()[3]
    shadow = Image.new('RGBA', base.size, (14, 10, 8, 0))
    sh_a = a.point(lambda p: int(p * alpha / 255))
    sh_layer = Image.new('RGBA', base.size, (14, 10, 8, 255))
    sh_layer.putalpha(sh_a)
    sh_layer = sh_layer.filter(ImageFilter.GaussianBlur(blur))
    shadow.alpha_composite(sh_layer, offset)
    shadow.alpha_composite(base)
    return shadow


def make_satchel(doll: str, mask: np.ndarray, w: int, h: int) -> Image.Image:
    a = ANCHORS[doll]
    scale = (a['tail'][0] - a['ruff'][0]) / 610.0
    # Compute torso bounds from ruff to rump
    x_start = int(a['ruff'][0] + 15 * scale)
    x_end = int(a['tail'][0] - 40 * scale)
    xs, tops, bots = spine_and_belly(mask, x_start, x_end, max(0, a['back'][1] - 110), min(h, a['fl'][1] + 20))

    def interp(arr_y, x):
        idx = max(0, min(len(xs) - 1, (x - xs[0]) // 4))
        return arr_y[idx]

    # 1. Cross-body leather harness strap (clipped cleanly to wolf body silhouette)
    strap_img = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    sd = ImageDraw.Draw(strap_img)
    strap_w = max(12, int(22 * scale))

    # Girth strap around mid-torso behind shoulders
    gx_top = int(a['back'][0] + 22 * scale)
    gx_bot = int(a['chest'][0] + 28 * scale)
    gy_top = int(interp(tops, gx_top) - 4)
    gy_bot = int(interp(bots, gx_bot) + 6)
    girth_pts = []
    for k in range(13):
        t = k / 12.0
        px = gx_top + (gx_bot - gx_top) * t - math.sin(t * math.pi) * 16 * scale
        py = gy_top + (gy_bot - gy_top) * t
        girth_pts.append((px, py))

    # Diagonal chest-to-back shoulder strap
    sx0, sy0 = a['ruff'][0] + 35 * scale, a['ruff'][1] + 32 * scale
    sx1, sy1 = gx_top + 10 * scale, gy_top + 14 * scale
    chest_pts = []
    for k in range(13):
        t = k / 12.0
        px = sx0 + (sx1 - sx0) * t
        py = sy0 + (sy1 - sy0) * t + math.sin(t * math.pi) * 18 * scale
        chest_pts.append((px, py))

    for pts in (chest_pts, girth_pts):
        sd.line(pts, fill=(36, 22, 14, 255), width=strap_w + 5, joint='curve')
        sd.line(pts, fill=(104, 64, 38, 255), width=strap_w, joint='curve')
        sd.line(pts, fill=(138, 88, 52, 200), width=max(4, strap_w // 3), joint='curve')
        # Subtle edge stitching
        for i in range(1, len(pts) - 1, 2):
            sd.ellipse((pts[i][0] - 2, pts[i][1] - 2, pts[i][0] + 2, pts[i][1] + 2), fill=(198, 162, 114, 175))

    strap_img = mask_clip(strap_img, mask, dilate_px=2)

    # 2. Weathered saddle-leather satchel pouch resting snugly on the near mid-flank
    pouch_img = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    pd = ImageDraw.Draw(pouch_img)
    cx = int(a['back'][0] + 46 * scale)
    top_y = int(interp(tops, cx))
    bot_y = int(interp(bots, cx))
    cy = int(top_y + (bot_y - top_y) * 0.44)
    pw = int(146 * scale)
    ph = int(118 * scale)

    # Pouch body (slightly tilted along the wolf's ribcage)
    bx0, by0, bx1, by1 = cx - pw // 2, cy - ph // 2, cx + pw // 2, cy + ph // 2
    rad = int(22 * scale)
    # Dark leather underside & side gusset for 3D depth
    pd.rounded_rectangle((bx0 - 4, by0 + 5, bx1 + 4, by1 + 6), radius=rad, fill=(58, 34, 20, 255), outline=(28, 16, 10, 255), width=4)
    # Main saddle-leather body
    pd.rounded_rectangle((bx0, by0, bx1, by1), radius=rad, fill=(122, 74, 42, 255), outline=(34, 20, 12, 255), width=4)
    # Subtle warm highlight along upper pouch
    pd.rounded_rectangle((bx0 + 6, by0 + 6, bx1 - 6, cy + int(ph * 0.12)), radius=max(6, rad - 4), fill=(144, 90, 52, 160))
    # Contoured overlapping flap
    flap_bot = cy + int(ph * 0.08)
    flap_poly = [
        (bx0 - 3, by0 + int(12 * scale)),
        (bx0 + int(10 * scale), by0 - int(4 * scale)),
        (bx1 - int(10 * scale), by0 - int(4 * scale)),
        (bx1 + 3, by0 + int(12 * scale)),
        (bx1 - int(4 * scale), flap_bot - int(8 * scale)),
        (cx, flap_bot + int(12 * scale)),
        (bx0 + int(4 * scale), flap_bot - int(8 * scale)),
    ]
    pd.polygon(flap_poly, fill=(138, 86, 48, 255), outline=(34, 20, 12, 255))
    pd.line(flap_poly + [flap_poly[0]], fill=(34, 20, 12, 255), width=4, joint='curve')
    # Light bevel highlight on top flap edge
    pd.line([(bx0 + int(14 * scale), by0 + int(3 * scale)), (bx1 - int(14 * scale), by0 + int(3 * scale))],
            fill=(182, 126, 78, 190), width=3)
    # Saddle stitching around flap edge
    for k in range(1, 10):
        t = k / 10.0
        sx = bx0 + int(12 * scale) + (pw - int(24 * scale)) * t
        sy = flap_bot - int(10 * scale) + math.sin(t * math.pi) * int(14 * scale)
        pd.line([(sx - 3, sy), (sx + 3, sy)], fill=(214, 180, 126, 200), width=2)

    # Vertical buckle strap + antique brass buckle
    bw = max(14, int(22 * scale))
    pd.rectangle((cx - bw // 2, by0 + int(6 * scale), cx + bw // 2, by1 - int(12 * scale)),
                 fill=(88, 52, 28, 255), outline=(32, 18, 10, 255), width=3)
    # Brass buckle frame
    bky = flap_bot + int(4 * scale)
    bkw, bkh = int(bw * 1.45), int(24 * scale)
    pd.rounded_rectangle((cx - bkw // 2, bky - bkh // 2, cx + bkw // 2, bky + bkh // 2),
                         radius=4, fill=(198, 158, 76, 255), outline=(48, 34, 14, 255), width=3)
    pd.rectangle((cx - bkw // 4, bky - bkh // 4, cx + bkw // 4, bky + bkh // 4), fill=(88, 52, 28, 255))
    pd.line([(cx - bkw // 2 + 2, bky), (cx + bkw // 4, bky)], fill=(238, 208, 124, 255), width=3)

    # Corner brass rivets
    for rx, ry in [(bx0 + int(16 * scale), by0 + int(16 * scale)), (bx1 - int(16 * scale), by0 + int(16 * scale))]:
        pd.ellipse((rx - 4, ry - 4, rx + 4, ry + 4), fill=(212, 174, 92, 255), outline=(48, 34, 14, 255), width=2)

    pouch_img = add_drop_shadow(pouch_img, offset=(4, 7), blur=5, alpha=115)
    out = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    out.alpha_composite(strap_img)
    out.alpha_composite(pouch_img)
    return out


def make_warden_cloak(doll: str, mask: np.ndarray, w: int, h: int) -> Image.Image:
    """Charcoal-black Warden Order cloak with gleaming double silver hemming & silver throat clasp."""
    a = ANCHORS[doll]
    scale = (a['tail'][0] - a['ruff'][0]) / 610.0
    # Start cleanly behind the head/ears at the collar so the wolf's face and ruff remain fully visible
    x_neck = int(a['ruff'][0] + 44 * scale)
    x_rump = int(a['tail'][0] - 12 * scale)
    xs, tops, bots = spine_and_belly(mask, x_neck, x_rump, max(0, a['ears'][1]), min(h, a['fl'][1] + 40))

    # Smooth top spine curve lifted slightly like thick wool resting over shoulders and back
    top_pts = []
    for i, x in enumerate(xs):
        t = i / max(1, len(xs) - 1)
        lift = (8 + 5 * math.sin(t * math.pi)) * scale
        top_pts.append((x, tops[i] - lift))

    # Sweeping lower hem curving gracefully from the throat clasp down over shoulder, flank, and haunch
    bot_pts = []
    for i in range(len(xs) - 1, -1, -1):
        x = xs[i]
        t = i / max(1, len(xs) - 1)
        torso_h = max(90.0 * scale, bots[i] - tops[i])
        # Smooth, natural mantle drape (no jagged waves)
        drape = 0.56 + 0.14 * math.sin(t * math.pi) + 0.05 * math.cos(t * math.pi * 2.0)
        y = tops[i] + torso_h * drape
        bot_pts.append((x, y))

    # Throat collar wrap curving down cleanly to the silver Order clasp on the chest ruff
    clasp_x = int(a['ruff'][0] + 18 * scale)
    clasp_y = int(a['ruff'][1] + 22 * scale)
    collar_top_x = int(x_neck - 8 * scale)
    collar_top_y = int(tops[0] + 4 * scale)

    front_pts = [
        (clasp_x + int(24 * scale), clasp_y + int(34 * scale)),
        (clasp_x + int(2 * scale), clasp_y + int(12 * scale)),
        (clasp_x + int(4 * scale), clasp_y - int(10 * scale)),
        (collar_top_x, collar_top_y),
    ]

    rear_pt = (x_rump + int(16 * scale), (top_pts[-1][1] + bot_pts[0][1]) * 0.52)
    poly = top_pts + [rear_pt] + bot_pts + front_pts

    # 1. Base charcoal wool silhouette + soft painterly shading (blurred inside the cloak mask!)
    cloak = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    cd = ImageDraw.Draw(cloak)
    cd.polygon(poly, fill=(24, 27, 34, 250))

    # Soft cloth fold shading layer, blurred & clipped to cloak silhouette
    shade = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    shd = ImageDraw.Draw(shade)
    # Soft sunlit upper spine highlight
    shd.line([(px, py + int(14 * scale)) for (px, py) in top_pts], fill=(64, 72, 86, 150), width=max(16, int(30 * scale)), joint='curve')
    # Gentle diagonal drapery folds sweeping backward like wind-brushed heavy wool
    for k in range(3):
        frac = 0.20 + k * 0.27
        idx = int(frac * (len(xs) - 1))
        fx0, fy0 = top_pts[idx]
        idx_b = max(0, len(xs) - 1 - min(len(xs) - 1, idx + int(0.14 * len(xs))))
        fx1, fy1 = bot_pts[idx_b]
        mid_x = (fx0 + fx1) * 0.5 + 16 * scale
        mid_y = (fy0 + fy1) * 0.5
        shd.line([(fx0, fy0 + 12 * scale), (mid_x, mid_y), (fx1, fy1 - 10 * scale)],
                 fill=(10, 12, 16, 165), width=max(16, int(28 * scale)), joint='curve')
        shd.line([(fx0 + 14 * scale, fy0 + 12 * scale), (mid_x + 14 * scale, mid_y), (fx1 + 14 * scale, fy1 - 12 * scale)],
                 fill=(54, 62, 76, 125), width=max(10, int(18 * scale)), joint='curve')
    shade = shade.filter(ImageFilter.GaussianBlur(max(6, int(10 * scale))))
    cloak_mask = np.array(cloak.split()[3]) > 10
    shade = mask_clip(shade, cloak_mask)
    cloak.alpha_composite(shade)
    cd = ImageDraw.Draw(cloak)

    # Folded hood resting naturally at the nape behind the ears (never over the head!)
    cowl = [
        (collar_top_x - int(4 * scale), collar_top_y + int(10 * scale)),
        (collar_top_x + int(22 * scale), collar_top_y - int(14 * scale)),
        (collar_top_x + int(82 * scale), collar_top_y + int(2 * scale)),
        (collar_top_x + int(106 * scale), collar_top_y + int(34 * scale)),
        (collar_top_x + int(56 * scale), collar_top_y + int(56 * scale)),
        (collar_top_x + int(6 * scale), collar_top_y + int(42 * scale)),
    ]
    cd.polygon(cowl, fill=(32, 36, 46, 255))
    cd.line(cowl + [cowl[0]], fill=(14, 16, 20, 255), width=4, joint='curve')
    cd.line(cowl[1:5], fill=(214, 224, 236, 235), width=max(3, int(4.5 * scale)), joint='curve')

    # Gleaming DOUBLE SILVER HEM along the sweeping lower, rear, and front edges
    hem_edge = [rear_pt] + bot_pts + front_pts[:3]
    inner_hem = [(px, py - int(10 * scale)) for (px, py) in hem_edge]
    cd.line(hem_edge, fill=(14, 16, 20, 255), width=max(10, int(15 * scale)), joint='curve')
    cd.line(hem_edge, fill=(212, 222, 234, 255), width=max(6, int(9 * scale)), joint='curve')
    cd.line(hem_edge, fill=(244, 250, 255, 225), width=max(2, int(3 * scale)), joint='curve')
    cd.line(inner_hem, fill=(158, 174, 192, 210), width=max(2, int(3 * scale)), joint='curve')

    # Clean outer ink outline matching the wolf doll
    cd.line(poly + [poly[0]], fill=(14, 15, 19, 255), width=4, joint='curve')

    # Silver Warden Order clasp gleaming at the throat
    cr = max(11, int(15 * scale))
    cd.ellipse((clasp_x - cr, clasp_y - cr, clasp_x + cr, clasp_y + cr),
               fill=(218, 228, 238, 255), outline=(24, 30, 40, 255), width=3)
    cd.ellipse((clasp_x - cr // 2, clasp_y - cr // 2, clasp_x + cr // 2, clasp_y + cr // 2),
               fill=(46, 54, 68, 255), outline=(246, 250, 255, 255), width=2)

    return add_drop_shadow(cloak, offset=(3, 7), blur=6, alpha=125)


def make_leg_armor(doll: str, mask: np.ndarray, w: int, h: int) -> Image.Image:
    """Stitched leather leg guards/greaves fitted strictly to each of the 4 legs' real pixel edges."""
    a = ANCHORS[doll]
    scale = (a['tail'][0] - a['ruff'][0]) / 610.0
    out = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(out)

    # Order: far legs first (slightly darker for natural depth), near legs on top
    legs = [
        ('fr', a['fr'], True),
        ('hr', a['hr'], True),
        ('fl', a['fl'], False),
        ('hl', a['hl'], False),
    ]

    for name, (cx, cy), is_far in legs:
        # Fit greaves cleanly on the lower shin/forearm (below elbow/hock, above paw)
        y0 = max(0, int(cy - 10 * scale))
        y1 = min(h - 46, int(cy + 106 * scale))
        half_win = int(58 * scale)
        left_pts, right_pts = [], []
        prev_l, prev_r = cx - int(22 * scale), cx + int(22 * scale)
        for y in range(y0, y1 + 1, 4):
            x_lo = max(0, cx - half_win)
            x_hi = min(w, cx + half_win)
            row = mask[y, x_lo:x_hi]
            # Find contiguous run closest to cx (avoid bleeding into neighbouring leg!)
            hits = np.where(row)[0] + x_lo
            if len(hits) >= 6:
                # Split into contiguous segments
                splits = np.where(np.diff(hits) > 3)[0] + 1
                segs = np.split(hits, splits)
                best = min(segs, key=lambda s: abs((s[0] + s[-1]) * 0.5 - cx))
                if len(best) >= 6 and len(best) <= int(96 * scale):
                    prev_l, prev_r = int(best[0]) - 2, int(best[-1]) + 2
            left_pts.append((prev_l, y))
            right_pts.append((prev_r, y))

        if len(left_pts) < 4:
            continue

        # Smooth edges gently
        ls = smooth_curve([p[0] for p in left_pts], 3)
        rs = smooth_curve([p[0] for p in right_pts], 3)
        ys = [p[1] for p in left_pts]
        poly = [(ls[i], ys[i]) for i in range(len(ys))] + [(rs[i], ys[i]) for i in range(len(ys) - 1, -1, -1)]

        # Rich dark leather palette (far legs shaded deeper)
        base_col = (84, 52, 32, 248) if is_far else (112, 70, 42, 252)
        hi_col = (114, 74, 46, 175) if is_far else (154, 102, 62, 195)
        cuff_col = (64, 38, 22, 255) if is_far else (84, 50, 28, 255)
        outline = (26, 16, 10, 255)

        d.polygon(poly, fill=base_col)
        # Cylindrical highlight strip down the lit front-left face of the greave
        hi_poly = [
            (ls[i] + (rs[i] - ls[i]) * 0.16, ys[i]) for i in range(len(ys))
        ] + [
            (ls[i] + (rs[i] - ls[i]) * 0.44, ys[i]) for i in range(len(ys) - 1, -1, -1)
        ]
        d.polygon(hi_poly, fill=hi_col)

        # Reinforced upper & lower leather cuffs
        for ci0, ci1 in [(0, min(3, len(ys) - 1)), (max(0, len(ys) - 4), len(ys) - 1)]:
            cuff = [(ls[i] - 2, ys[i]) for i in range(ci0, ci1 + 1)] + [(rs[i] + 2, ys[i]) for i in range(ci1, ci0 - 1, -1)]
            d.polygon(cuff, fill=cuff_col, outline=outline)

        # Two buckled leather fastening straps per leg guard + brushed-iron studs
        for frac in (0.33, 0.68):
            idx = int(frac * (len(ys) - 1))
            sy = ys[idx]
            lx, rx = ls[idx] - 2, rs[idx] + 2
            sw = max(6, int(10 * scale))
            d.rounded_rectangle((lx, sy - sw // 2, rx, sy + sw // 2), radius=3, fill=cuff_col, outline=outline, width=2)
            # Iron buckle near front edge
            bx = int(lx + (rx - lx) * 0.34)
            d.rectangle((bx - 5, sy - sw // 2 - 2, bx + 5, sy + sw // 2 + 2),
                        fill=(164, 170, 178, 255) if not is_far else (122, 128, 136, 255), outline=outline, width=2)

        # Crisp dark ink outline matching the wolf doll
        d.line(poly + [poly[0]], fill=outline, width=3, joint='curve')

    return add_drop_shadow(out, offset=(2, 3), blur=3, alpha=85)


def render_preview():
    """Creates a 2x3 visual inspection sheet: top row shows Satchel + Leather Leg Armor,
    bottom row shows Warden Cloak + Leather Leg Armor on male/female small/medium/large."""
    preview = Image.new('RGBA', (1033 * 3, 821 * 2), (30, 38, 36, 255))
    top_dolls = ['female-small', 'female-medium', 'male-large']
    bot_dolls = ['male-small', 'male-medium', 'female-large']
    for row_idx, (row_dolls, items) in enumerate([
        (top_dolls, ('leather_leg_armor', 'satchel')),
        (bot_dolls, ('leather_leg_armor', 'warden_cloak')),
    ]):
        for col_idx, doll in enumerate(row_dolls):
            mask, w, h = load_body_mask(doll)
            ink = Image.open(WOLVES / f'{doll}-ink.png').convert('RGBA')
            base = Image.new('RGBA', (w, h), (230, 220, 203, 255))
            body = Image.new('RGBA', (w, h), (142, 126, 110, 255))
            body = mask_clip(body, mask)
            base.alpha_composite(body)
            ink_arr = np.array(ink)
            line = np.zeros((h, w, 4), dtype=np.uint8)
            line[:, :, 3] = ink_arr[:, :, 2]
            line[:, :, :3] = 28
            base.alpha_composite(Image.fromarray(line))
            for item in items:
                base.alpha_composite(Image.open(OUT / f'{doll}-{item}.png').convert('RGBA'))
            preview.alpha_composite(base, (col_idx * w, row_idx * h))
    preview.resize((1550, 821), Image.Resampling.LANCZOS).save('/tmp/equipment_fit_preview.png')
    print('Saved visual fit preview to /tmp/equipment_fit_preview.png')


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for doll in ANCHORS:
        mask, w, h = load_body_mask(doll)
        make_satchel(doll, mask, w, h).save(OUT / f'{doll}-satchel.png', optimize=True)
        make_warden_cloak(doll, mask, w, h).save(OUT / f'{doll}-warden_cloak.png', optimize=True)
        make_leg_armor(doll, mask, w, h).save(OUT / f'{doll}-leather_leg_armor.png', optimize=True)
        print(f'Generated 3 fitted overlays for {doll}')
    render_preview()


if __name__ == '__main__':
    main()
