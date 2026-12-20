#!/usr/bin/env python3
"""Prepare the layered wolf dolls (Data/Wolves/sources/dolls/*.zip) and shared face
(Data/Wolves/assets/faces/mouth_closed.zip) for the client and editor.

Each doll archive contains 48 numbered 1024x1024 RGBA layers stacked 1 (bottom) through 48 (top):
  01      eyes
  02..46  flat-coloured fur and claw layers
  47      shadow (neutral grey multiply shading)
  48      lineart (black ink plus white catchlights)

Shared face archives contain numbered 1024x1024 RGBA layers whose suffixes map to the same 1..46
DollLayers indices (head/ear/eye fur), plus fixed grayscale features (NOSE, EYE_WHITES, LINEART)
and SHADOW. Fixed features are folded into the ink channel using exact Porter-Duff top-to-bottom
weights so paintDoll renders the face identically to the artist's stack with zero shader changes.

All six dolls (female/male x small/medium/large) are cropped to one shared ground-aligned frame so
every size keeps its painted relative scale and paws sit on the same ground line. For each doll and
the face, this writes three fully opaque RGB PNGs (so canvas premultiplied-alpha never alters data
channels) into Client/src/assets/wolves/:

  <key>-idx.png   R, G, B = top 3 contributing layer indices (1..46; 0 = empty)
  <key>-wt.png    R = layer 1 share (0..255), G = layer 2 share (0..255), B = base alpha
                  (layer 3 share is 255 - R - G)
  <key>-ink.png   R = shadow alpha (multiply at 131/255), G = fixed/lineart alpha, B = fixed/lineart luma

Usage:
  python3 tools/doll_prep.py                  generate all six dolls and the shared face
  python3 tools/doll_prep.py --face-only      generate only face-{idx,wt,ink}.png
  python3 tools/doll_prep.py --spots          also print FurSpotsAt coordinates for each doll
  python3 tools/doll_prep.py --sheet FILE     render a visual contact sheet of ready coats
"""
from __future__ import annotations

import argparse
import io
import json
import sys
import zipfile
from pathlib import Path

try:
    import numpy as np
except ImportError:
    np = None  # type: ignore[assignment]
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
DOLLS_DIR = ROOT / 'Data/Wolves/sources/dolls'
ASSETS_DIR = ROOT / 'Data/Wolves/assets'
FACES_DIR = ASSETS_DIR / 'faces'
DEFAULT_FACE = FACES_DIR / 'mouth_closed.zip'
DEFAULT_EXPRESSIONS = ROOT / 'Wolf_Face_Expressions.zip'
PALETTE = ROOT / 'Data/Wolves/palette.json'
ASSETS = ROOT / 'Client/src/assets/wolves'
EXPRESSION_ASSETS = ROOT / 'Client/public/wolves/expressions'
MARGIN = 6
EXPRESSION_MAX_DIM = 512
SHADOW_LUMA = 131.0 / 255.0

# Fixed colour LUT entries appended after the 46 fur/eye layers (indices 47..49) for full-colour MOUTH layers.
# Must match FixedMouthColours in Client/src/ui/fur.ts.
MOUTH_PALETTE = (
    (225, 225, 225),   # 47: teeth
    (177, 126, 115),   # 48: tongue / light inner mouth
    (141, 112, 106),   # 49: dark inner mouth / gums
)
MOUTH_BASE_IDX = 47

EXPRESSION_FOLDERS = (
    ('female-small', 'Female_Small_Face'),
    ('female-medium', 'Female_Average_Face'),
    ('female-large', 'Female_Tall_Face'),
    ('male-small', 'Male_Small_Face'),
    ('male-medium', 'Male_Average_Face'),
    ('male-large', 'Male_Tall_Face'),
)

DOLL_ARCHIVES = (
    ('female-small', 'Female_Small.zip'),
    ('female-medium', 'Female_Average.zip'),
    ('female-large', 'Female_Tall.zip'),
    ('male-small', 'Male_Small.zip'),
    ('male-medium', 'Male_Average.zip'),
    ('male-large', 'Male_Tall.zip'),
)

# The 46 colour layers in exact stack order (1..46). Must match Data/Wolves/palette.json `layers`.
EXPECTED_SUFFIXES = (
    'EYES',
    'TAIL_TIP', 'TAIL_LWR', 'TAIL_MID', 'TAIL_UPPR', 'TAIL_ACCENT', 'TAIL_TOP',
    'BELLY', 'RIBS_LWR', 'RIBS_MID', 'RIBS_UPPR', 'BACK_ACCENT',
    'LEGS_ACCENT_REAR', 'LEGS_REAR', 'HAUNCHES_LWR', 'HAUNCHES_UPPR', 'HAUNCHES_TOP',
    'TOES_REAR', 'SOCKS_REAR', 'CLAWS_REAR',
    'LEGS_ACCENT_FRONT', 'LEGS_FRONT', 'SHOULDER_LWR', 'SHOULDER_UPPR', 'SHOULDER_TOP',
    'TOES_FRONT', 'SOCKS_FRONT', 'CLAWS_FRONT',
    'NECK_UNDER', 'NECK_1', 'NECK_2', 'NECK_3', 'TOP',
    'CHIN_JAW', 'CHEEKS_FRONT', 'CHEEKS_ACCENT', 'CHEEKS', 'UPR_HEAD', 'HEAD_ACCENTS',
    'MUZZLE', 'UPR_EYE', 'LWR_EYE', 'INNR_EAR', 'UPR_EAR', 'LWR_EAR', 'EYEBROW',
)


def _suffix(filename: str) -> str:
    stem = Path(filename).stem
    parts = stem.split('_')
    # Format: 01_AVG_FEMALE_EYES -> strip NN, SIZE, SEX
    return '_'.join(parts[3:])


def load_archive(path: Path) -> list[np.ndarray]:
    """Read all 48 RGBA layers sorted by leading number (01..48)."""
    with zipfile.ZipFile(path) as z:
        names = sorted(n for n in z.namelist() if n.lower().endswith('.png') and not Path(n).name.startswith('.'))
        if len(names) != 48:
            raise SystemExit(f'{path}: expected 48 PNG layers, found {len(names)}')
        for i, expected in enumerate(EXPECTED_SUFFIXES):
            got = _suffix(names[i])
            if got != expected:
                raise SystemExit(f'{path}: layer {i + 1:02d} expected {expected}, got {got} ({names[i]})')
        if _suffix(names[46]) != 'SHADOW' or _suffix(names[47]) != 'LINEART':
            raise SystemExit(f'{path}: layers 47/48 must be SHADOW and LINEART')
        return [np.asarray(Image.open(io.BytesIO(z.read(n))).convert('RGBA')) for n in names]


def silhouette_bounds(layers: list[np.ndarray]) -> tuple[int, int, int, int]:
    """Tight bounding box of the wolf across all 48 layers, ignoring stray low-alpha specks."""
    mask = np.zeros(layers[0].shape[:2], bool)
    for arr in layers:
        mask |= (arr[..., 3] > 12)
    ys, xs = np.nonzero(mask)
    return int(xs.min()), int(ys.min()), int(xs.max()), int(ys.max())


def pack_doll(layers: list[np.ndarray], bounds: tuple[int, int, int, int], frame: tuple[int, int]) -> tuple[np.ndarray, np.ndarray, np.ndarray, tuple[int, int]]:
    """Pack a doll into (idx_rgb, wt_rgb, ink_rgb) placed inside the shared ground-aligned frame."""
    fh, fw = frame
    x0, y0, x1, y1 = bounds
    cw, ch = x1 - x0 + 1, y1 - y0 + 1
    dx = (fw - cw) // 2
    dy = (fh - MARGIN) - ch

    def place(arr: np.ndarray) -> np.ndarray:
        out = np.zeros((fh, fw) + arr.shape[2:], arr.dtype)
        out[dy:dy + ch, dx:dx + cw] = arr[y0:y1 + 1, x0:x1 + 1]
        return out

    rem = np.ones((fh, fw), np.float32)
    gt_a = np.zeros((fh, fw), np.float32)
    w0 = np.zeros((fh, fw), np.float32)
    w1 = np.zeros((fh, fw), np.float32)
    w2 = np.zeros((fh, fw), np.float32)
    i0 = np.zeros((fh, fw), np.uint8)
    i1 = np.zeros((fh, fw), np.uint8)
    i2 = np.zeros((fh, fw), np.uint8)

    # Porter-Duff source-over from top (46) down to bottom (1)
    for k in range(45, -1, -1):
        arr = place(layers[k])
        a = arr[..., 3].astype(np.float32) / 255.0
        w = a * rem
        rem *= (1.0 - a)
        gt_a += w
        b0 = w > w0
        b1 = (~b0) & (w > w1)
        b2 = (~b0) & (~b1) & (w > w2)
        nw2 = np.where(b0, w1, np.where(b1, w1, np.where(b2, w, w2)))
        ni2 = np.where(b0, i1, np.where(b1, i1, np.where(b2, k + 1, i2)))
        nw1 = np.where(b0, w0, np.where(b1, w, w1))
        ni1 = np.where(b0, i0, np.where(b1, k + 1, i1))
        nw0 = np.where(b0, w, w0)
        ni0 = np.where(b0, k + 1, i0)
        w0, w1, w2, i0, i1, i2 = nw0, nw1, nw2, ni0, ni1, ni2

    wsum = w0 + w1 + w2
    valid = wsum > 1e-6
    safe_sum = np.where(valid, wsum, 1.0)
    q0 = np.where(valid, np.round(w0 / safe_sum * 255.0), 0).clip(0, 255).astype(np.uint8)
    q1 = np.where(valid, np.round(w1 / safe_sum * 255.0), 0).clip(0, 255).astype(np.uint8)
    over = (q0.astype(np.int32) + q1.astype(np.int32)) > 255
    q1 = np.where(over, 255 - q0, q1).astype(np.uint8)
    # Zero out unused secondary/tertiary indices where their quantized weight is 0
    q2 = np.where(valid, 255 - q0.astype(np.int32) - q1.astype(np.int32), 0)
    i1 = np.where(q1 > 0, i1, 0).astype(np.uint8)
    i2 = np.where(q2 > 0, i2, 0).astype(np.uint8)
    base_a = np.round(gt_a * 255.0).clip(0, 255).astype(np.uint8)

    shadow = place(layers[46])
    line = place(layers[47])
    # Mask shadow strictly to inside the wolf silhouette
    shadow_a = np.where(base_a > 0, shadow[..., 3], 0).astype(np.uint8)
    line_a = line[..., 3].astype(np.uint8)
    line_l = np.round(line[..., 0] * 0.299 + line[..., 1] * 0.587 + line[..., 2] * 0.114).clip(0, 255).astype(np.uint8)
    line_l = np.where(line_a > 0, line_l, 0).astype(np.uint8)

    idx_rgb = np.dstack([i0, i1, i2])
    wt_rgb = np.dstack([q0, q1, base_a])
    ink_rgb = np.dstack([shadow_a, line_a, line_l])
    return idx_rgb, wt_rgb, ink_rgb, (dx - x0, dy - y0)


def compute_fur_spots(layers: list[np.ndarray], offset: tuple[int, int]) -> dict[str, list[int]]:
    """Compute jewellery fur spot coordinates in shared-frame pixels from actual layer masks."""
    ox, oy = offset

    def centroid(indices: tuple[int, ...], x_pct: float | None = None, y_pct: float | None = None) -> list[int]:
        mask = np.zeros(layers[0].shape[:2], bool)
        for idx in indices:
            mask |= (layers[idx - 1][..., 3] > 128)
        ys, xs = np.nonzero(mask)
        if not len(xs):
            return [0, 0]
        cx = float(np.percentile(xs, x_pct)) if x_pct is not None else float(np.mean(xs))
        cy = float(np.percentile(ys, y_pct)) if y_pct is not None else float(np.mean(ys))
        return [round(cx + ox), round(cy + oy)]

    # Paintings face left: left = near leg (further right in front pair? wait: let us place left/right on the two legs)
    # Inspect front legs (22_LEGS_FRONT) and rear legs (14_LEGS_REAR) x-distribution for the two legs:
    def leg_pair(idx: int, y_band: tuple[float, float]) -> tuple[list[int], list[int]]:
        mask = layers[idx - 1][..., 3] > 128
        ys, xs = np.nonzero(mask)
        y_lo, y_hi = np.percentile(ys, y_band[0]), np.percentile(ys, y_band[1])
        band = (ys >= y_lo) & (ys <= y_hi)
        bxs, bys = xs[band], ys[band]
        y_mid = float(np.mean(bys))
        # Near (left) leg vs far (right) leg: on these wolves, front near leg is rightmost of front pair; hind near leg is rightmost of hind pair
        left_x = float(np.percentile(bxs, 82))
        right_x = float(np.percentile(bxs, 18))
        return [round(left_x + ox), round(y_mid + oy)], [round(right_x + ox), round(y_mid + oy)]

    fore_left, fore_right = leg_pair(22, (45, 75))
    hind_left, hind_right = leg_pair(14, (55, 85))
    return {
        'ears': centroid((43, 44), 50, 40),
        'crown': centroid((38,), 50, 35),
        'ruff': centroid((29,), 45, 45),
        'chest': centroid((8, 9), 20, 65),
        'back': centroid((12,), 50, 50),
        'foreleg_left': fore_left,
        'foreleg_right': fore_right,
        'hindleg_left': hind_left,
        'hindleg_right': hind_right,
        'tail': centroid((4, 5), 55, 50),
    }


def render_packed(idx_rgb: np.ndarray, wt_rgb: np.ndarray, ink_rgb: np.ndarray, colours: np.ndarray) -> np.ndarray:
    """Render a packed doll given a (47, 3) float32 colour lookup table (index 0 unused)."""
    i0, i1, i2 = idx_rgb[..., 0], idx_rgb[..., 1], idx_rgb[..., 2]
    q0 = wt_rgb[..., 0].astype(np.float32) / 255.0
    q1 = wt_rgb[..., 1].astype(np.float32) / 255.0
    q2 = np.maximum(0.0, 1.0 - q0 - q1)
    base_a = wt_rgb[..., 2].astype(np.float32) / 255.0

    rgb = q0[..., None] * colours[i0] + q1[..., None] * colours[i1] + q2[..., None] * colours[i2]
    # Multiply shadow
    sa = ink_rgb[..., 0].astype(np.float32) / 255.0
    rgb = rgb * (1.0 - sa[..., None] * (1.0 - SHADOW_LUMA))
    # Composite lineart (source-over in straight alpha)
    la = ink_rgb[..., 1].astype(np.float32) / 255.0
    ll = ink_rgb[..., 2].astype(np.float32)[..., None]
    out_a = la + base_a * (1.0 - la)
    safe_a = np.where(out_a > 1e-6, out_a, 1.0)[..., None]
    out_rgb = (ll * la[..., None] + rgb * (base_a * (1.0 - la))[..., None]) / safe_a
    out_rgb = np.where(out_a[..., None] > 1e-6, out_rgb, 0.0)
    return np.dstack([out_rgb.clip(0, 255), (out_a * 255.0).clip(0, 255)]).round().astype(np.uint8)


def hex_rgb(s: str) -> np.ndarray:
    s = s.lstrip('#')
    return np.array([int(s[i:i + 2], 16) for i in (0, 2, 4)], np.float32)


def write_sheet(packed: dict[str, tuple[np.ndarray, np.ndarray, np.ndarray]], palette: dict, out_path: Path) -> None:
    """Render a visual sheet showing every ready coat on female-medium and male-large."""
    fur_hex = {c['id']: hex_rgb(c['hex']) for c in palette['fur']}
    eye_hex = {c['id']: hex_rgb(c['hex']) for c in palette['eyes']}
    layer_defs = palette['layers']
    coats = palette['coats']

    cell_w, cell_h, pad = 340, 280, 24
    cols = 2
    rows = len(coats)
    w = pad * 2 + cols * cell_w + 260
    h = pad * 2 + rows * cell_h + 40
    sheet = Image.new('RGBA', (w, h), (230, 220, 203, 255))
    draw = ImageDraw.Draw(sheet)
    try:
        font = ImageFont.truetype(str(ROOT / 'Data/Fonts/Roboto-Regular.ttf'), 18)
    except OSError:
        font = ImageFont.load_default()

    for r, coat in enumerate(coats):
        lut = np.zeros((47, 3), np.float32)
        shades = coat['coat']
        claw_col = fur_hex[coat.get('claws', 'straw')]
        overrides = coat.get('layers', {})
        for idx, ldef in enumerate(layer_defs, start=1):
            lid = ldef['id']
            if lid == 'eyes':
                lut[idx] = eye_hex[coat['eyes']]
            elif lid in overrides:
                lut[idx] = fur_hex[overrides[lid]]
            elif ldef['shade'] == 'claws':
                lut[idx] = claw_col
            else:
                lut[idx] = fur_hex[shades[ldef['shade']]]
        y = pad + 30 + r * cell_h
        draw.text((pad, y + 20), coat['name'], fill=(40, 34, 28, 255), font=font)
        draw.text((pad, y + 48), ', '.join(shades), fill=(95, 82, 68, 255), font=font)
        draw.text((pad, y + 72), f"eyes: {coat['eyes']}  claws: {coat.get('claws', 'straw')}", fill=(95, 82, 68, 255), font=font)
        for c_idx, doll in enumerate(('female-medium', 'male-large')):
            rgba = render_packed(*packed[doll], lut)
            im = Image.fromarray(rgba)
            im.thumbnail((cell_w - 16, cell_h - 16), Image.LANCZOS)
            sheet.alpha_composite(im, (pad + 260 + c_idx * cell_w, y + (cell_h - im.height) // 2))
    out_path.parent.mkdir(parents=True, exist_ok=True)
    sheet.convert('RGB').save(out_path)


FIXED_FACE_SUFFIXES = ('EYE_WHITES', 'NOSE', 'TEETH')
_FUR_SUFFIX_MAP = {suf: idx + 1 for idx, suf in enumerate(EXPECTED_SUFFIXES)}
_ALL_FACE_SUFFIXES = sorted(
    [(suf, 'fur', idx) for suf, idx in _FUR_SUFFIX_MAP.items()]
    + [('MOUTH', 'mouth', 0)]
    + [(suf, 'fixed', 0) for suf in FIXED_FACE_SUFFIXES]
    + [('LINEART', 'lineart', 0), ('SHADOW', 'shadow', 0)],
    key=lambda item: -len(item[0]),
)


def _classify_face_layer(filename: str) -> tuple[str, int, str]:
    """Classify a face archive PNG by its trailing suffix -> (kind, layer_idx, suffix)."""
    stem = Path(filename).stem.upper()
    for suf, kind, idx in _ALL_FACE_SUFFIXES:
        if stem == suf or stem.endswith('_' + suf):
            return kind, idx, suf
    raise SystemExit(f'Unrecognized face layer suffix in {filename}')


def pack_face_archive(path: Path) -> tuple[Image.Image, Image.Image, Image.Image, tuple[int, int]]:
    """Pack a layered face .zip archive into (idx_im, wt_im, ink_im, (fw, fh)) opaque RGB PNGs.

    Works with pure Pillow (no numpy required) so face packing runs anywhere Python + Pillow exist.
    Uses exact Porter-Duff top-to-bottom weights so fixed grayscale features (NOSE, EYE_WHITES,
    LINEART) and fur/eye layers composite identically to the artist's stack through paintDoll().
    """
    with zipfile.ZipFile(path) as z:
        names = sorted(n for n in z.namelist() if n.lower().endswith('.png') and not Path(n).name.startswith('.'))
        if not names:
            raise SystemExit(f'{path}: no PNG layers found')
        layers: list[tuple[str, int, Image.Image]] = []
        for n in names:
            kind, idx, _ = _classify_face_layer(n)
            layers.append((kind, idx, Image.open(io.BytesIO(z.read(n))).convert('RGBA')))

    # Tight silhouette bounding box across all layers (ignoring alpha <= 12 specks)
    sw, sh = layers[0][2].size
    x0, y0, x1, y1 = sw, sh, -1, -1
    for _, _, im in layers:
        a_band = im.getchannel('A').point(lambda v: 255 if v > 12 else 0)
        bb = a_band.getbbox()
        if bb:
            x0 = min(x0, bb[0])
            y0 = min(y0, bb[1])
            x1 = max(x1, bb[2] - 1)
            y1 = max(y1, bb[3] - 1)
    if x1 < x0 or y1 < y0:
        raise SystemExit(f'{path}: all layers are empty')

    cw, ch = x1 - x0 + 1, y1 - y0 + 1
    fw, fh = cw + 2 * MARGIN, ch + 2 * MARGIN
    n_px = fw * fh
    crop_box = (x0, y0, x1 + 1, y1 + 1)

    shadow_im: Image.Image | None = None
    lineart_ims: list[Image.Image] = []
    stack: list[tuple[str, int, Image.Image]] = []
    for kind, idx, im in layers:
        cropped = im.crop(crop_box)
        if kind == 'shadow':
            shadow_im = cropped
        elif kind == 'lineart':
            lineart_ims.append(cropped)
        else:
            stack.append((kind, idx, cropped))

    shadow_a = bytearray(n_px)
    if shadow_im is not None:
        sb = shadow_im.getchannel('A').tobytes()
        for y in range(ch):
            src_off = y * cw
            dst_off = (y + MARGIN) * fw + MARGIN
            shadow_a[dst_off:dst_off + cw] = sb[src_off:src_off + cw]

    rem = [1.0] * n_px
    w_fur = [0.0] * n_px
    w_fixed = [0.0] * n_px
    fixed_luma_num = [0.0] * n_px
    w0 = [0.0] * n_px
    w1 = [0.0] * n_px
    w2 = [0.0] * n_px
    i0 = bytearray(n_px)
    i1 = bytearray(n_px)
    i2 = bytearray(n_px)

    # Walk top-to-bottom: LINEART first, then layers in reverse archive order
    ordered: list[tuple[str, int, Image.Image]] = [('lineart', 0, im) for im in reversed(lineart_ims)] + list(reversed(stack))
    shadow_scale = (1.0 - SHADOW_LUMA) / 255.0

    for kind, lidx, cropped in ordered:
        bb = cropped.getbbox()
        if not bb:
            continue
        bx0, by0, bx1, by1 = bb
        raw = cropped.tobytes()
        for y in range(by0, by1):
            row_src = y * cw
            row_dst = (y + MARGIN) * fw + MARGIN
            for x in range(bx0, bx1):
                soff = (row_src + x) * 4
                a_byte = raw[soff + 3]
                if not a_byte:
                    continue
                p = row_dst + x
                r_rem = rem[p]
                if r_rem <= 1e-6:
                    continue
                a = a_byte / 255.0
                w = a * r_rem
                rem[p] = r_rem * (1.0 - a)
                if kind == 'fur':
                    w_fur[p] += w
                    if w > w0[p]:
                        w2[p], i2[p] = w1[p], i1[p]
                        w1[p], i1[p] = w0[p], i0[p]
                        w0[p], i0[p] = w, lidx
                    elif w > w1[p]:
                        w2[p], i2[p] = w1[p], i1[p]
                        w1[p], i1[p] = w, lidx
                    elif w > w2[p]:
                        w2[p], i2[p] = w, lidx
                else:
                    luma = raw[soff] * 0.299 + raw[soff + 1] * 0.587 + raw[soff + 2] * 0.114
                    if kind == 'fixed':
                        sa = shadow_a[p]
                        if sa:
                            luma *= (1.0 - sa * shadow_scale)
                    w_fixed[p] += w
                    fixed_luma_num[p] += w * luma

    idx_bytes = bytearray(n_px * 3)
    wt_bytes = bytearray(n_px * 3)
    ink_bytes = bytearray(n_px * 3)
    for p in range(n_px):
        wf = w_fur[p]
        wx = w_fixed[p]
        if wf <= 1e-6 and wx <= 1e-6:
            continue
        o = p * 3
        la = min(255, max(0, round(wx * 255.0)))
        ll = min(255, max(0, round(fixed_luma_num[p] / wx))) if la > 0 and wx > 1e-6 else 0
        la_q = la / 255.0
        if wf > 1e-6 and (1.0 - la_q) > 1e-6:
            ba = min(255, max(0, round(min(1.0, wf / (1.0 - la_q)) * 255.0)))
        else:
            ba = 0

        if ba > 0:
            wsum = w0[p] + w1[p] + w2[p]
            if wsum > 1e-6:
                q0 = min(255, max(0, round(w0[p] / wsum * 255.0)))
                q1 = min(255, max(0, round(w1[p] / wsum * 255.0)))
                if q0 + q1 > 255:
                    q1 = 255 - q0
                q2 = 255 - q0 - q1
                idx_bytes[o] = i0[p]
                idx_bytes[o + 1] = i1[p] if q1 > 0 else 0
                idx_bytes[o + 2] = i2[p] if q2 > 0 else 0
                wt_bytes[o] = q0
                wt_bytes[o + 1] = q1
                wt_bytes[o + 2] = ba
                ink_bytes[o] = shadow_a[p]
        ink_bytes[o + 1] = la
        ink_bytes[o + 2] = ll

    return (
        Image.frombytes('RGB', (fw, fh), bytes(idx_bytes)),
        Image.frombytes('RGB', (fw, fh), bytes(wt_bytes)),
        Image.frombytes('RGB', (fw, fh), bytes(ink_bytes)),
        (fw, fh),
    )


def _mouth_barycentric(rgb: np.ndarray) -> np.ndarray:
    """Project (N, 3) float32 RGB onto the convex triangle of MOUTH_PALETTE -> (N, 3) weights summing to 1."""
    c = np.array(MOUTH_PALETTE, dtype=np.float64)
    v0, v1 = c[1] - c[0], c[2] - c[0]
    d00, d01, d11 = float(np.dot(v0, v0)), float(np.dot(v0, v1)), float(np.dot(v1, v1))
    denom = d00 * d11 - d01 * d01
    pts = rgb.astype(np.float64)
    vp = pts - c[0]
    d20 = vp @ v0
    d21 = vp @ v1
    u1 = (d11 * d20 - d01 * d21) / denom
    u2 = (d00 * d21 - d01 * d20) / denom
    u0 = 1.0 - u1 - u2
    w = np.stack([u0, u1, u2], axis=1)
    bad = (w < 0.0).any(axis=1)
    if bad.any():
        bpts = pts[bad]
        best_err = np.full(len(bpts), 1e18)
        best_w = np.zeros((len(bpts), 3))
        for a, b in ((0, 1), (1, 2), (2, 0)):
            ab = c[b] - c[a]
            t = np.clip(((bpts - c[a]) @ ab) / float(np.dot(ab, ab)), 0.0, 1.0)
            proj = c[a] + t[:, None] * ab
            err = ((bpts - proj) ** 2).sum(axis=1)
            better = err < best_err
            best_err = np.where(better, err, best_err)
            tmp = np.zeros((len(bpts), 3))
            tmp[:, a] = 1.0 - t
            tmp[:, b] = t
            best_w = np.where(better[:, None], tmp, best_w)
        w[bad] = best_w
    return w.astype(np.float32)


def pack_face_layers_np(
    layers: list[tuple[str, int, Image.Image]],
    union_bbox: tuple[int, int, int, int],
    max_dim: int = EXPRESSION_MAX_DIM,
) -> tuple[Image.Image, Image.Image, Image.Image, tuple[int, int]]:
    """Fast vectorized packer for a single face expression inside a shared per-model union bbox.

    Supports all 46 fur/eye layers (indices 1..46), full-colour MOUTH layers (mapped via barycentric
    weights onto fixed LUT indices 47..49), grayscale fixed layers (NOSE, EYE_WHITES, TEETH),
    multiply SHADOW, and crisp top LINEART.
    """
    x0, y0, x1, y1 = union_bbox
    crop_box = (x0, y0, x1 + 1, y1 + 1)
    cw, ch = x1 - x0 + 1, y1 - y0 + 1
    scale = min(1.0, (max_dim - 2 * MARGIN) / float(max(cw, ch)))
    rw = max(1, round(cw * scale))
    rh = max(1, round(ch * scale))
    fw, fh = rw + 2 * MARGIN, rh + 2 * MARGIN

    def prep(im: Image.Image) -> np.ndarray:
        c = im.crop(crop_box)
        if scale < 1.0:
            c = c.resize((rw, rh), Image.LANCZOS)
        out = np.zeros((fh, fw, 4), dtype=np.uint8)
        out[MARGIN:MARGIN + rh, MARGIN:MARGIN + rw] = np.asarray(c)
        return out

    shadow_a = np.zeros((fh, fw), dtype=np.uint8)
    lineart_arrs: list[np.ndarray] = []
    stack: list[tuple[str, int, np.ndarray]] = []
    for kind, idx, im in layers:
        arr = prep(im)
        if kind == 'shadow':
            shadow_a = arr[..., 3]
        elif kind == 'lineart':
            lineart_arrs.append(arr)
        else:
            stack.append((kind, idx, arr))

    rem = np.ones((fh, fw), dtype=np.float32)
    w_fur = np.zeros((fh, fw), dtype=np.float32)
    w_fixed = np.zeros((fh, fw), dtype=np.float32)
    fixed_luma_num = np.zeros((fh, fw), dtype=np.float32)
    w0 = np.zeros((fh, fw), dtype=np.float32)
    w1 = np.zeros((fh, fw), dtype=np.float32)
    w2 = np.zeros((fh, fw), dtype=np.float32)
    i0 = np.zeros((fh, fw), dtype=np.uint8)
    i1 = np.zeros((fh, fw), dtype=np.uint8)
    i2 = np.zeros((fh, fw), dtype=np.uint8)

    def push_slot(w_add: np.ndarray, idx_val: int) -> None:
        nonlocal w0, w1, w2, i0, i1, i2
        # Merge if idx_val is already in slot 0/1/2, else insert into top-3
        m0 = (i0 == idx_val) & (w_add > 0)
        m1 = (~m0) & (i1 == idx_val) & (w_add > 0)
        m2 = (~m0) & (~m1) & (i2 == idx_val) & (w_add > 0)
        w0 = np.where(m0, w0 + w_add, w0)
        w1 = np.where(m1, w1 + w_add, w1)
        w2 = np.where(m2, w2 + w_add, w2)
        fresh = (~m0) & (~m1) & (~m2) & (w_add > 0)
        if not fresh.any():
            return
        b0 = fresh & (w_add > w0)
        b1 = fresh & (~b0) & (w_add > w1)
        b2 = fresh & (~b0) & (~b1) & (w_add > w2)
        nw2 = np.where(b0, w1, np.where(b1, w1, np.where(b2, w_add, w2)))
        ni2 = np.where(b0, i1, np.where(b1, i1, np.where(b2, idx_val, i2)))
        nw1 = np.where(b0, w0, np.where(b1, w_add, w1))
        ni1 = np.where(b0, i0, np.where(b1, idx_val, i1))
        nw0 = np.where(b0, w_add, w0)
        ni0 = np.where(b0, idx_val, i0)
        w0, w1, w2, i0, i1, i2 = nw0, nw1, nw2, ni0, ni1, ni2

    shadow_scale = (1.0 - SHADOW_LUMA) / 255.0
    ordered = [('lineart', 0, a) for a in reversed(lineart_arrs)] + list(reversed(stack))

    for kind, lidx, arr in ordered:
        a = arr[..., 3].astype(np.float32) / 255.0
        w = a * rem
        if not (w > 1e-6).any():
            continue
        rem *= (1.0 - a)
        if kind == 'fur':
            w_fur += w
            push_slot(w, lidx)
        elif kind == 'mouth':
            w_fur += w
            active = w > 1e-6
            bary = _mouth_barycentric(arr[..., :3][active])
            for m_i in range(3):
                wm = np.zeros((fh, fw), dtype=np.float32)
                wm[active] = w[active] * bary[:, m_i]
                push_slot(wm, MOUTH_BASE_IDX + m_i)
        else:
            luma = arr[..., 0] * 0.299 + arr[..., 1] * 0.587 + arr[..., 2] * 0.114
            if kind == 'fixed':
                luma = luma * (1.0 - shadow_a.astype(np.float32) * shadow_scale)
            w_fixed += w
            fixed_luma_num += w * luma

    la = np.round(w_fixed * 255.0).clip(0, 255).astype(np.uint8)
    safe_wf = np.where(w_fixed > 1e-6, w_fixed, 1.0)
    ll = np.where((la > 0) & (w_fixed > 1e-6), np.round(fixed_luma_num / safe_wf).clip(0, 255), 0).astype(np.uint8)
    la_q = la.astype(np.float32) / 255.0
    denom = np.where((1.0 - la_q) > 1e-6, 1.0 - la_q, 1.0)
    ba = np.where((w_fur > 1e-6) & ((1.0 - la_q) > 1e-6), np.round((w_fur / denom).clip(0.0, 1.0) * 255.0), 0).clip(0, 255).astype(np.uint8)

    wsum = w0 + w1 + w2
    valid = (ba > 0) & (wsum > 1e-6)
    safe_sum = np.where(valid, wsum, 1.0)
    q0 = np.where(valid, np.round(w0 / safe_sum * 255.0), 0).clip(0, 255).astype(np.uint8)
    q1 = np.where(valid, np.round(w1 / safe_sum * 255.0), 0).clip(0, 255).astype(np.uint8)
    over = (q0.astype(np.int32) + q1.astype(np.int32)) > 255
    q1 = np.where(over, 255 - q0, q1).astype(np.uint8)
    q2 = np.where(valid, 255 - q0.astype(np.int32) - q1.astype(np.int32), 0)

    o_i0 = np.where(valid, i0, 0).astype(np.uint8)
    o_i1 = np.where(valid & (q1 > 0), i1, 0).astype(np.uint8)
    o_i2 = np.where(valid & (q2 > 0), i2, 0).astype(np.uint8)
    o_sa = np.where(valid, shadow_a, 0).astype(np.uint8)

    idx_rgb = np.dstack([o_i0, o_i1, o_i2])
    wt_rgb = np.dstack([q0, q1, ba])
    ink_rgb = np.dstack([o_sa, la, ll])
    return (
        Image.fromarray(idx_rgb, 'RGB'),
        Image.fromarray(wt_rgb, 'RGB'),
        Image.fromarray(ink_rgb, 'RGB'),
        (fw, fh),
    )


def pack_expressions_zip(
    zip_path: Path,
    base_out: Path,
    expr_out: Path,
    max_dim: int = EXPRESSION_MAX_DIM,
    sheet_path: Path | None = None,
) -> None:
    """Pack all 6 models x 21 expressions from Wolf_Face_Expressions.zip.

    Each model's 21 expressions share one union bounding box so crossfading between expressions keeps the
    head, eyes and muzzle locked in place. 'normal' is written to base_out/<doll>-face-{idx,wt,ink}.png
    (preloaded at startup); all other expressions are written to expr_out/<doll>-face-<expr>-{idx,wt,ink}.png
    (lazy-loaded on demand).
    """
    if np is None:
        raise SystemExit('numpy is required to pack expressions')
    base_out.mkdir(parents=True, exist_ok=True)
    expr_out.mkdir(parents=True, exist_ok=True)

    folder_to_key = {folder: key for key, folder in EXPRESSION_FOLDERS}
    # Group archive entries by (model_key, expr_slug)
    grouped: dict[str, dict[str, list[str]]] = {key: {} for key, _ in EXPRESSION_FOLDERS}
    with zipfile.ZipFile(zip_path) as z:
        for name in sorted(z.namelist()):
            if not name.lower().endswith('.png') or Path(name).name.startswith('.'):
                continue
            parts = name.split('/')
            if len(parts) < 3 or parts[0] not in folder_to_key:
                continue
            model_key = folder_to_key[parts[0]]
            expr_slug = parts[-2].strip().lower()
            grouped[model_key].setdefault(expr_slug, []).append(name)

        total_bytes = 0
        sample_sheet_items: list[tuple[str, np.ndarray, np.ndarray, np.ndarray]] = []
        for model_key, _ in EXPRESSION_FOLDERS:
            exprs = grouped[model_key]
            if not exprs:
                raise SystemExit(f'{zip_path}: no expressions found for {model_key}')
            # Load all images for this model once to compute exact union bbox across all 21 expressions
            loaded: dict[str, list[tuple[str, int, Image.Image]]] = {}
            x0, y0, x1, y1 = 10**9, 10**9, -1, -1
            for expr_slug in sorted(exprs):
                items: list[tuple[str, int, Image.Image]] = []
                for entry in sorted(exprs[expr_slug]):
                    kind, lidx, _ = _classify_face_layer(entry)
                    im = Image.open(io.BytesIO(z.read(entry))).convert('RGBA')
                    bb = im.getchannel('A').point(lambda v: 255 if v > 12 else 0).getbbox()
                    if bb:
                        x0 = min(x0, bb[0])
                        y0 = min(y0, bb[1])
                        x1 = max(x1, bb[2] - 1)
                        y1 = max(y1, bb[3] - 1)
                    items.append((kind, lidx, im))
                loaded[expr_slug] = items

            model_bytes = 0
            for expr_slug in sorted(loaded):
                idx_im, wt_im, ink_im, (fw, fh) = pack_face_layers_np(loaded[expr_slug], (x0, y0, x1, y1), max_dim=max_dim)
                if expr_slug == 'normal':
                    stem = base_out / f'{model_key}-face'
                else:
                    stem = expr_out / f'{model_key}-face-{expr_slug}'
                p_idx = Path(f'{stem}-idx.png')
                p_wt = Path(f'{stem}-wt.png')
                p_ink = Path(f'{stem}-ink.png')
                idx_im.save(p_idx, optimize=True)
                wt_im.save(p_wt, optimize=True)
                ink_im.save(p_ink, optimize=True)
                sz = p_idx.stat().st_size + p_wt.stat().st_size + p_ink.stat().st_size
                model_bytes += sz
                total_bytes += sz
                if sheet_path and model_key == 'male-medium':
                    sample_sheet_items.append((expr_slug, np.asarray(idx_im), np.asarray(wt_im), np.asarray(ink_im)))
            print(f'  {model_key:14s}: {len(loaded)} expressions @ {fw}x{fh} ({model_bytes // 1024} KB)')

        print(f'Total packed expression assets: {total_bytes // 1024} KB ({total_bytes / (1024 * 1024):.2f} MB)')

        if sheet_path and sample_sheet_items:
            palette = json.loads(PALETTE.read_text(encoding='utf-8'))
            fur_hex = {c['id']: hex_rgb(c['hex']) for c in palette['fur']}
            eye_hex = {c['id']: hex_rgb(c['hex']) for c in palette['eyes']}
            coat = palette['coats'][0]
            lut = np.zeros((50, 3), np.float32)
            shades = coat['coat']
            claw_col = fur_hex[coat.get('claws', 'straw')]
            overrides = coat.get('layers', {})
            for idx, ldef in enumerate(palette['layers'], start=1):
                lid = ldef['id']
                if lid == 'eyes':
                    lut[idx] = eye_hex[coat['eyes']]
                elif lid in overrides:
                    lut[idx] = fur_hex[overrides[lid]]
                elif ldef['shade'] == 'claws':
                    lut[idx] = claw_col
                else:
                    lut[idx] = fur_hex[shades[ldef['shade']]]
            for m_i, rgb in enumerate(MOUTH_PALETTE):
                lut[MOUTH_BASE_IDX + m_i] = np.array(rgb, np.float32)

            cols, cell = 7, 200
            rows = (len(sample_sheet_items) + cols - 1) // cols
            sheet = Image.new('RGBA', (cols * cell + 24, rows * (cell + 26) + 24), (24, 33, 34, 255))
            draw = ImageDraw.Draw(sheet)
            for idx_i, (slug, idx_a, wt_a, ink_a) in enumerate(sample_sheet_items):
                rgba = render_packed(idx_a, wt_a, ink_a, lut)
                im = Image.fromarray(rgba)
                im.thumbnail((cell - 16, cell - 16), Image.LANCZOS)
                cx = 12 + (idx_i % cols) * cell
                cy = 12 + (idx_i // cols) * (cell + 26)
                sheet.alpha_composite(im, (cx + (cell - im.width) // 2, cy + (cell - im.height) // 2))
                draw.text((cx + 8, cy + cell), slug, fill=(222, 213, 195, 255))
            sheet_path.parent.mkdir(parents=True, exist_ok=True)
            sheet.convert('RGB').save(sheet_path)
            print(f'Expression contact sheet written to {sheet_path}')


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--sources', type=Path, default=DOLLS_DIR)
    p.add_argument('--face', type=Path, default=DEFAULT_FACE, help='shared face .zip archive')
    p.add_argument('--face-only', action='store_true', help='pack only face-{idx,wt,ink}.png')
    p.add_argument('--expressions', type=Path, help='pack all 6x21 expressions from Wolf_Face_Expressions.zip')
    p.add_argument('--expressions-only', action='store_true', help='pack expressions and exit')
    p.add_argument('--expressions-out', type=Path, default=EXPRESSION_ASSETS)
    p.add_argument('--expressions-sheet', type=Path, help='render a contact sheet of all 21 expressions here')
    p.add_argument('--out', type=Path, default=ASSETS)
    p.add_argument('--spots', action='store_true', help='print FurSpotsAt coordinates for each doll')
    p.add_argument('--sheet', type=Path, help='render a contact sheet of all ready coats here')
    args = p.parse_args()

    args.out.mkdir(parents=True, exist_ok=True)
    if args.expressions or args.expressions_only:
        ezip = args.expressions or DEFAULT_EXPRESSIONS
        if not ezip.exists():
            raise SystemExit(f'Missing expressions archive: {ezip}')
        pack_expressions_zip(ezip, args.out, args.expressions_out, sheet_path=args.expressions_sheet)
        if args.expressions_only:
            return 0
    face_total = 0
    for key, _ in DOLL_ARCHIVES:
        face_zip = ASSETS_DIR / key / 'faces' / 'mouth_closed.zip'
        if not face_zip.exists():
            face_zip = args.face
        if not face_zip.exists():
            if args.face_only:
                raise SystemExit(f'Missing face archive for {key}: {face_zip}')
            continue
        f_idx, f_wt, f_ink, (fw, fh) = pack_face_archive(face_zip)
        p_idx = args.out / f'{key}-face-idx.png'
        p_wt = args.out / f'{key}-face-wt.png'
        p_ink = args.out / f'{key}-face-ink.png'
        f_idx.save(p_idx, optimize=True)
        f_wt.save(p_wt, optimize=True)
        f_ink.save(p_ink, optimize=True)
        fsz = p_idx.stat().st_size + p_wt.stat().st_size + p_ink.stat().st_size
        face_total += fsz
        print(f'  {key + "-face":19s}: {fw}x{fh} from {face_zip.relative_to(ROOT)} ({fsz // 1024} KB)')
    if face_total:
        print(f'Total packed face assets: {face_total // 1024} KB ({face_total / (1024 * 1024):.2f} MB)')

    if args.face_only:
        return 0

    if np is None:
        raise SystemExit('numpy is required to pack the full-body dolls (use --face-only without numpy)')

    raw: dict[str, list[np.ndarray]] = {}
    bounds: dict[str, tuple[int, int, int, int]] = {}
    for key, archive in DOLL_ARCHIVES:
        path = args.sources / archive
        if not path.exists():
            raise SystemExit(f'Missing doll archive: {path}')
        raw[key] = load_archive(path)
        bounds[key] = silhouette_bounds(raw[key])

    max_w = max(b[2] - b[0] + 1 for b in bounds.values())
    max_h = max(b[3] - b[1] + 1 for b in bounds.values())
    frame = (max_h + 2 * MARGIN, max_w + 2 * MARGIN)
    print(f'Shared ground-aligned frame: {frame[1]}x{frame[0]}')

    packed: dict[str, tuple[np.ndarray, np.ndarray, np.ndarray]] = {}
    spots: dict[str, dict[str, list[int]]] = {}
    total = 0
    for key, _ in DOLL_ARCHIVES:
        idx_rgb, wt_rgb, ink_rgb, offset = pack_doll(raw[key], bounds[key], frame)
        packed[key] = (idx_rgb, wt_rgb, ink_rgb)
        spots[key] = compute_fur_spots(raw[key], offset)
        p_idx = args.out / f'{key}-idx.png'
        p_wt = args.out / f'{key}-wt.png'
        p_ink = args.out / f'{key}-ink.png'
        Image.fromarray(idx_rgb).save(p_idx, optimize=True)
        Image.fromarray(wt_rgb).save(p_wt, optimize=True)
        Image.fromarray(ink_rgb).save(p_ink, optimize=True)
        sz = p_idx.stat().st_size + p_wt.stat().st_size + p_ink.stat().st_size
        total += sz
        b = bounds[key]
        print(f'  {key:14s}: {b[2] - b[0] + 1}x{b[3] - b[1] + 1} in {frame[1]}x{frame[0]} ({sz // 1024} KB)')
    print(f'Total packed doll assets: {total // 1024} KB ({total / (1024 * 1024):.2f} MB)')

    if args.spots:
        print(json.dumps(spots, indent=2))
    if args.sheet:
        write_sheet(packed, json.loads(PALETTE.read_text(encoding='utf-8')), args.sheet)
        print(f'Sheet written to {args.sheet}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
