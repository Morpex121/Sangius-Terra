# TERRALAB-VISUAL-QUALITY-RD-3: original procedural texture generators (PIL + numpy).
# All textures are original, deterministic, no external packs. Outputs: ../textures/*.png
import os, math, random
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEX = os.path.join(ROOT, 'textures')
os.makedirs(TEX, exist_ok=True)
rng = np.random.default_rng(1337)

def save_rgb(name, arr):
    a = np.clip(arr, 0, 255).astype(np.uint8)
    Image.fromarray(a, 'RGB').save(os.path.join(TEX, name), optimize=True)

def save_rgba(name, arr):
    a = np.clip(arr, 0, 255).astype(np.uint8)
    Image.fromarray(a, 'RGBA').save(os.path.join(TEX, name), optimize=True)

def smooth(t):
    return t * t * (3.0 - 2.0 * t)

def tile_noise(size, cx, cy, seed):
    r = np.random.default_rng(seed)
    g = r.random((cy, cx))
    ys = np.linspace(0, cy, size, endpoint=False)
    xs = np.linspace(0, cx, size, endpoint=False)
    y0 = np.floor(ys).astype(int) % cy
    x0 = np.floor(xs).astype(int) % cx
    fy = smooth(ys - np.floor(ys))
    fx = smooth(xs - np.floor(xs))
    y1 = (y0 + 1) % cy
    x1 = (x0 + 1) % cx
    a = g[np.ix_(y0, x0)]; b = g[np.ix_(y0, x1)]
    c = g[np.ix_(y1, x0)]; d = g[np.ix_(y1, x1)]
    top = a * (1 - fx)[None, :] + b * fx[None, :]
    bot = c * (1 - fx)[None, :] + d * fx[None, :]
    return top * (1 - fy)[:, None] + bot * fy[:, None]

def fbm(size, cx, cy, octaves, seed, persistence=0.5):
    out = np.zeros((size, size))
    amp = 1.0; norm = 0.0
    for i in range(octaves):
        out += amp * tile_noise(size, max(1, int(cx * (2 ** i))), max(1, int(cy * (2 ** i))), seed + i * 37)
        norm += amp; amp *= persistence
    return out / norm

def normal_map(h, strength=1.0):
    gx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.5
    gy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.5
    nx, ny, nz = -gx * strength, -gy * strength, np.ones_like(h)
    ln = np.sqrt(nx * nx + ny * ny + nz * nz)
    nx /= ln; ny /= ln; nz /= ln
    return np.dstack((nx * 127.5 + 127.5, ny * 127.5 + 127.5, nz * 127.5 + 127.5))

def colorize(t, c0, c1, c2=None):
    t = t[..., None]
    if c2 is None:
        return np.array(c0)[None, None, :] * (1 - t) + np.array(c1)[None, None, :] * t
    t1 = np.clip(t * 2.0, 0, 1); t2 = np.clip(t * 2.0 - 1.0, 0, 1)
    a = np.array(c0)[None, None, :] * (1 - t1) + np.array(c1)[None, None, :] * t1
    return a * (1 - t2) + np.array(c2)[None, None, :] * t2

# ================================================================ bark
def make_bark_acacia():
    S = 1024
    vertical = fbm(S, 9, 2, 4, 101, 0.55)
    fine = fbm(S, 46, 8, 4, 202, 0.55)
    warp = fbm(S, 12, 4, 3, 303)
    ridge = 1.0 - np.abs(warp * 2.0 - 1.0)
    ridge = np.clip((ridge - 0.42) / 0.58, 0, 1)
    crack = np.clip((vertical * 0.7 + fine * 0.3 - 0.34) / 0.4, 0, 1)
    height = np.clip(ridge * 0.60 + crack * 0.32 + fine * 0.08, 0, 1)
    col = colorize(height, (34, 27, 21), (84, 69, 54), (134, 112, 88))
    # warm brown-grey patina and pale lichen flecks (muted, natural)
    patina = np.clip((fbm(S, 5, 5, 3, 404) - 0.55) * 3.0, 0, 1)
    col = col * (1 - patina[..., None] * 0.30) + np.array((106, 82, 58))[None, None, :] * patina[..., None] * 0.30
    lichen = fbm(S, 20, 20, 3, 505)
    lmask = np.clip((lichen - 0.68) * 7.0, 0, 1) * np.clip((height - 0.35) * 2.5, 0, 1)
    col = col * (1 - lmask[..., None] * 0.38) + np.array((132, 132, 110))[None, None, :] * lmask[..., None] * 0.38
    moss = np.clip((fbm(S, 7, 10, 3, 606) - 0.66) * 6.0, 0, 1)
    col = col * (1 - moss[..., None] * 0.28) + np.array((66, 82, 50))[None, None, :] * moss[..., None] * 0.28
    save_rgb('bark_acacia_basecolor.png', col)
    save_rgb('bark_acacia_normal.png', normal_map(height, 6.8))
    save_rgb('bark_acacia_rough.png', np.dstack([np.clip(0.90 - height * 0.24, 0, 1) * 255] * 3))

def make_bark_alder():
    S = 1024
    smooth_n = fbm(S, 7, 6, 4, 707)
    fine = fbm(S, 38, 30, 3, 808)
    col = colorize(smooth_n * 0.7 + fine * 0.3, (74, 67, 58), (118, 108, 94), (150, 138, 120))
    # horizontal lenticels: draw on separate RGBA layer and wrap
    img = Image.new('L', (S, S), 0); d = ImageDraw.Draw(img)
    rnd = random.Random(909)
    for i in range(170):
        x = rnd.randrange(S); y = rnd.randrange(S); w = rnd.randrange(14, 70); h = rnd.randrange(3, 9)
        for ox in (-S, 0, S):
            for oy in (-S, 0, S):
                d.line((x + ox, y + oy, x + ox + w, y + oy + rnd.randrange(-3, 4)), fill=rnd.randrange(90, 200), width=h)
    lmask = np.asarray(img.filter(ImageFilter.GaussianBlur(1.0)), dtype=float) / 255.0
    col = col * (1 - lmask[..., None] * 0.35) + np.array((72, 63, 55))[None, None, :] * lmask[..., None] * 0.35
    # subtle green-grey lichen blotches
    lich = np.clip((fbm(S, 10, 12, 4, 1010) - 0.62) * 5.0, 0, 1) * 0.55
    col = col * (1 - lich[..., None]) + np.array((150, 155, 128))[None, None, :] * lich[..., None]
    height = smooth_n * 0.35 + fine * 0.15 + lmask * 0.5
    save_rgb('bark_alder_basecolor.png', col)
    save_rgb('bark_alder_normal.png', normal_map(height, 2.4))
    save_rgb('bark_alder_rough.png', np.dstack([np.clip(0.78 - smooth_n * 0.20 - lmask * 0.15, 0, 1) * 255] * 3))

# ================================================================ leaf atlases
def draw_leaf(d, base, ang, length, width, color, vein_color, curve=0.0, alpha=255):
    bx, by = base
    dx, dy = math.cos(ang), math.sin(ang)
    px, py = -dy, dx
    pts = []
    N = 14
    for t in np.linspace(0.0, 1.0, N):
        hw = width * (math.sin(math.pi * (t ** 0.72)) ** 0.85) * 0.5
        cx = bx + dx * length * t + px * curve * math.sin(math.pi * t) * length
        cy = by + dy * length * t + py * curve * math.sin(math.pi * t) * length
        pts.append((cx + px * hw, cy + py * hw))
    for t in np.linspace(1.0, 0.0, N):
        hw = width * (math.sin(math.pi * (t ** 0.72)) ** 0.85) * 0.5
        cx = bx + dx * length * t + px * curve * math.sin(math.pi * t) * length
        cy = by + dy * length * t + py * curve * math.sin(math.pi * t) * length
        pts.append((cx - px * hw, cy - py * hw))
    d.polygon(pts, fill=tuple(color) + (alpha,))
    # darker edge vein + lighter midrib
    vc = tuple(int(c * 0.68) for c in color[:3]) + (alpha,)
    d.line(pts[:N] + [pts[0]], fill=vc, width=2)
    d.line((bx, by, bx + dx * length, by + dy * length), fill=vein_color + (alpha,), width=max(2, int(width * 0.055)))
    # side veins
    for k in range(2, 8, 2):
        t = k / 9.0
        cx = bx + dx * length * t + px * curve * math.sin(math.pi * t) * length
        cy = by + dy * length * t + py * curve * math.sin(math.pi * t) * length
        hw = width * (math.sin(math.pi * (t ** 0.72)) ** 0.85) * 0.4
        d.line((cx, cy, cx + dx * length * 0.12 + px * hw, cy + dy * length * 0.12 + py * hw), fill=vc, width=1)
        d.line((cx, cy, cx + dx * length * 0.12 - px * hw, cy + dy * length * 0.12 - py * hw), fill=vc, width=1)

def jitter_col(rnd, base, amt=14):
    return tuple(max(0, min(255, int(c + rnd.randint(-amt, amt)))) for c in base)

def make_leaf_atlas(name, kind):
    S = 1024
    cells = 2
    # draw at 2x then downsample for AA
    big = S * 2
    img = Image.new('RGBA', (big, big), (0, 0, 0, 0))
    rnd = random.Random(4242 if kind == 'acacia' else 5353)
    if kind == 'acacia':
        greens = [(94, 132, 68), (74, 112, 58), (124, 152, 78), (58, 96, 54), (108, 140, 72), (138, 162, 82)]
        vein = (184, 198, 128)
    else:
        greens = [(72, 118, 78), (58, 100, 68), (92, 136, 92), (48, 88, 62), (112, 150, 100), (86, 128, 82)]
        vein = (172, 196, 146)
    for cx in range(cells):
        for cy in range(cells):
            ox, oy = cx * big // cells, cy * big // cells
            cellw = big // cells
            # main twig with two branchlets
            twig_col = (74, 62, 44, 255)
            p0 = (ox + cellw * 0.14, oy + cellw * 0.86)
            p1 = (ox + cellw * 0.84, oy + cellw * 0.18)
            d = ImageDraw.Draw(img)
            d.line((p0, p1), fill=twig_col, width=int(cellw * 0.022))
            twigs = [(p0, p1)]
            for frac, side in ((0.30, 1), (0.48, -1), (0.66, 1), (0.78, -1)):
                mx = p0[0] + (p1[0] - p0[0]) * frac; my = p0[1] + (p1[1] - p0[1]) * frac
                ang = math.atan2(p1[1] - p0[1], p1[0] - p0[0]) + side * rnd.uniform(0.55, 0.95)
                L = cellw * rnd.uniform(0.28, 0.42)
                ex, ey = mx + math.cos(ang) * L, my + math.sin(ang) * L
                d.line((mx, my, ex, ey), fill=twig_col, width=int(cellw * 0.012))
                twigs.append(((mx, my), (ex, ey)))
            # leaves along twigs
            for ti, (a, b) in enumerate(twigs):
                if ti == 0:
                    count = 16 if kind == 'acacia' else 7
                    base_fracs = [0.10 + 0.86 * i / (count + 1) for i in range(count)]
                else:
                    count = 7 if kind == 'acacia' else 4
                    base_fracs = [0.22 + 0.74 * i / (count + 1) for i in range(count)]
                for fi, frac in enumerate(base_fracs):
                    bx = a[0] + (b[0] - a[0]) * frac; by = a[1] + (b[1] - a[1]) * frac
                    tang = math.atan2(b[1] - a[1], b[0] - a[0])
                    if kind == 'acacia':
                        side = 1 if (fi % 2 == 0) else -1
                        ang = tang + side * rnd.uniform(0.65, 1.15)
                        L = cellw * rnd.uniform(0.10, 0.15)
                        W = L * rnd.uniform(0.46, 0.62)
                    else:
                        side = (-1 if fi % 2 else 1) * rnd.choice((-1, 1))
                        ang = tang + rnd.uniform(-1.15, 1.15)
                        L = cellw * rnd.uniform(0.17, 0.25)
                        W = L * rnd.uniform(0.55, 0.70)
                    col = jitter_col(rnd, rnd.choice(greens), 12)
                    # slight highlight on sunlit side
                    draw_leaf(d, (bx, by), ang, L, W, col, vein, curve=rnd.uniform(-0.08, 0.08))
                    if rnd.random() < 0.35:
                        draw_leaf(d, (bx, by), ang + rnd.uniform(-0.25, 0.25), L * 0.82, W * 0.8,
                                  jitter_col(rnd, tuple(min(255, c + 18) for c in col), 8), vein,
                                  curve=rnd.uniform(-0.08, 0.08), alpha=235)
    img = img.resize((S, S), Image.LANCZOS)
    arr = np.asarray(img).astype(np.float32)
    alpha = arr[..., 3].astype(np.float32)
    # RGB bleed: fill transparent pixels with nearest-ish leaf mid tone to prevent dark halos
    mid = np.array((92, 128, 72) if kind == 'acacia' else (88, 126, 88), dtype=np.float32)
    bg = np.ones_like(arr[..., :3]) * mid
    cov = alpha / 255.0
    rgb = bg * (1 - cov[..., None]) + arr[..., :3] * cov[..., None]
    save_rgba(name, np.dstack((rgb, alpha)))

# ================================================================ ground / rock / metal maps
def make_ground_soil():
    S = 1024
    n = fbm(S, 6, 6, 5, 111) * 0.6 + fbm(S, 24, 24, 4, 222) * 0.4
    col = colorize(n, (48, 37, 27), (82, 61, 43), (112, 87, 60))
    rnd = random.Random(333)
    img = Image.fromarray(np.clip(col, 0, 255).astype(np.uint8), 'RGB')
    d = ImageDraw.Draw(img)
    # pebbles with wrap
    for i in range(540):
        x = rnd.randrange(S); y = rnd.randrange(S); r = rnd.uniform(1.5, 7.0)
        base = rnd.choice([(112, 108, 98), (132, 124, 108), (86, 84, 78), (146, 138, 122), (98, 92, 82)])
        for ox in (-S, 0, S):
            for oy in (-S, 0, S):
                bb = (x + ox - r, y + oy - r * 0.75, x + ox + r, y + oy + r * 0.75)
                d.ellipse((bb[0] + 1, bb[1] + 2, bb[2] + 1, bb[3] + 2), fill=(34, 27, 20))
                d.ellipse(bb, fill=base)
                d.ellipse((bb[0] + r * 0.35, bb[1] + r * 0.2, bb[2] - r * 0.6, bb[3] - r * 0.55),
                          fill=tuple(min(255, c + 24) for c in base))
    # tiny twigs & leaf litter
    for i in range(90):
        x = rnd.randrange(S); y = rnd.randrange(S); L = rnd.uniform(8, 28); a = rnd.uniform(0, 6.28)
        for ox in (-S, 0, S):
            for oy in (-S, 0, S):
                d.line((x + ox, y + oy, x + ox + math.cos(a) * L, y + oy + math.sin(a) * L),
                       fill=rnd.choice([(72, 54, 34), (104, 78, 46), (62, 48, 32)]), width=rnd.randint(1, 2))
    for i in range(150):
        x = rnd.randrange(S); y = rnd.randrange(S); L = rnd.uniform(4, 10); a = rnd.uniform(0, 6.28)
        c = rnd.choice([(112, 86, 42), (96, 72, 38), (126, 102, 52), (78, 62, 34)])
        pts = [(x + math.cos(a + k) * L * (1 if k in (0, 3) else 0.5), y + math.sin(a + k) * L * (1 if k in (0, 3) else 0.5)) for k in (0, 1.6, 3.14, 4.7)]
        d.polygon(pts, fill=c)
    col = np.asarray(img, dtype=float)
    h = n * 0.5 + fbm(S, 48, 48, 3, 444) * 0.5
    save_rgb('ground_soil_basecolor.png', col)
    save_rgb('ground_soil_normal.png', normal_map(h, 2.8))

def make_ground_moss():
    S = 1024
    n = fbm(S, 8, 8, 5, 555)
    fine = fbm(S, 42, 42, 4, 666)
    col = colorize(n * 0.65 + fine * 0.35, (26, 46, 26), (56, 84, 42), (98, 122, 58))
    # tiny bright clump highlights
    clump = np.clip((fbm(S, 30, 30, 3, 777) - 0.58) * 5.0, 0, 1)
    col = col * (1 - clump[..., None] * 0.35) + np.array((124, 148, 78))[None, None, :] * clump[..., None] * 0.35
    save_rgb('ground_moss_basecolor.png', col)
    save_rgb('ground_moss_normal.png', normal_map(n * 0.45 + fine * 0.35 + clump * 0.2, 3.2))

def make_rock():
    S = 1024
    n = fbm(S, 6, 6, 5, 888)
    fine = fbm(S, 50, 50, 3, 999)
    col = colorize(n * 0.65 + fine * 0.35, (66, 68, 70), (108, 107, 102), (144, 140, 130))
    lichen = np.clip((fbm(S, 13, 13, 4, 1212) - 0.62) * 5.0, 0, 1)
    col = col * (1 - lichen[..., None] * 0.45) + np.array((138, 142, 118))[None, None, :] * lichen[..., None] * 0.45
    warm = np.clip((fbm(S, 8, 8, 3, 1313) - 0.62) * 5.0, 0, 1) * 0.30
    col = col * (1 - warm[..., None]) + np.array((126, 106, 84))[None, None, :] * warm[..., None]
    # subtle cracks (thin, low contrast)
    crackn = np.abs(fbm(S, 9, 9, 3, 1414) - 0.5)
    crack = np.clip((0.015 - crackn) / 0.015, 0, 1)
    col *= (1 - crack[..., None] * 0.28)
    h = n * 0.4 + fine * 0.25 - crack * 0.45
    save_rgb('rock_basecolor.png', col)
    save_rgb('rock_normal.png', normal_map(h, 4.2))

def make_equirect_sky(name, hero=False):
    W, H = 2048, 1024
    u = (np.arange(W) + 0.5) / W
    v = (np.arange(H) + 0.5) / H
    az = (u[None, :] - 0.5) * 2.0 * np.pi
    elev = (0.5 - v[:, None]) * np.pi
    up = np.clip(elev / (0.5 * np.pi), 0, 1)
    # equirect cloud layer (periodic)
    clouds = fbm(1024, 5, 7, 5, 4041 if not hero else 5051) * 0.7 + fbm(1024, 13, 18, 4, 4141 if not hero else 5151) * 0.3
    clouds = np.asarray(Image.fromarray((np.clip(clouds, 0, 1) * 255).astype(np.uint8)).resize((W, H), Image.BICUBIC), dtype=float) / 255.0
    if not hero:
        zen = np.array((48, 96, 172)); mid = np.array((112, 166, 220)); hor = np.array((208, 222, 232))
        g_hor = np.array((124, 126, 102)); g_nad = np.array((54, 62, 42))
        sun_elev = math.radians(36.0); sun_az = math.radians(-45.0)
        sun_col = np.array((255, 244, 224))
    else:
        zen = np.array((46, 64, 122)); mid = np.array((128, 120, 154)); hor = np.array((250, 174, 108))
        g_hor = np.array((86, 74, 60)); g_nad = np.array((34, 34, 30))
        sun_elev = math.radians(11.0); sun_az = math.radians(-125.0)
        sun_col = np.array((255, 196, 124))
    # sky gradient
    a = np.clip(up / 0.32, 0, 1)[..., None]
    b = np.clip((up - 0.32) / 0.68, 0, 1)[..., None]
    sky = hor[None, None, :] * (1 - a) + mid[None, None, :] * a
    sky = sky * (1 - b) + zen[None, None, :] * b
    # cloud wisps more near horizon
    cmask = np.clip((clouds - 0.52) * 3.2, 0, 1) * np.clip(1.1 - up * 1.9, 0, 1) * np.clip(up * 6.0, 0, 1) * 0.55
    ccol = np.array((244, 240, 228)) if not hero else np.array((255, 214, 176))
    sky = sky * (1 - cmask[..., None]) + ccol[None, None, :] * cmask[..., None]
    # sun glow/disc
    ce = np.cos(elev); se = np.sin(elev)
    dx = ce * np.cos(az); dy = ce * np.sin(az); dz = se
    sx = math.cos(sun_elev) * math.cos(sun_az); sy = math.cos(sun_elev) * math.sin(sun_az); sz = math.sin(sun_elev)
    dot = np.clip(dx * sx + dy * sy + dz * sz, -1, 1)
    ang = np.arccos(dot)
    glow = np.exp(-(ang / (0.22 if not hero else 0.30)) ** 2) * (0.65 if not hero else 0.95)
    disc = np.exp(-(ang / (0.025 if not hero else 0.033)) ** 4)
    sky = sky + sun_col[None, None, :] * glow[..., None] * 0.55
    sky = sky * (1 - disc[..., None] * 0.95) + np.clip(sun_col * 1.15, 0, 255)[None, None, :] * disc[..., None] * 0.95
    # ground hemisphere
    down = np.clip(-elev / (0.5 * np.pi), 0, 1)[..., None]
    g = g_hor[None, None, :] * (1 - down) + g_nad[None, None, :] * down
    g = g * (0.88 + 0.24 * np.clip(clouds[..., None] - 0.3, 0, 1))
    below = (elev < 0.0)[..., None]
    img = np.where(below, g, sky)
    # soften horizon seam
    seam = np.exp(-(elev / 0.035) ** 2)[..., None]
    hcol = (hor * 0.82 + g_hor * 0.18)[None, None, :]
    img = img * (1 - seam * 0.35) + hcol * seam * 0.35
    save_rgb(name, img)

def make_metal_maps():
    S = 512
    # brushed: fine horizontal streaks
    rnd = np.random.default_rng(1515)
    lines = rnd.random((S, 1))
    smoothed = np.repeat(lines, S, axis=1)
    fine = rnd.random((S, S)) * 0.18 + 0.82
    brushed = (smoothed * 0.75 + fbm(S, 4, 80, 3, 1616) * 0.25) * fine
    save_rgb('metal_brushed_rough.png', np.dstack([np.clip(0.25 + brushed * 0.45, 0, 1) * 255] * 3))
    save_rgb('metal_brushed_normal.png', normal_map(brushed, 1.6))
    # hammered dimples
    S2 = 512
    coords = np.linspace(0, 8, S2, endpoint=False)
    X, Y = np.meshgrid(coords, coords)
    h = np.zeros((S2, S2))
    r2 = np.random.default_rng(1717)
    for i in range(90):
        cx, cy = r2.uniform(0, 8, 2); rad = r2.uniform(0.25, 0.75); amp = r2.uniform(-0.6, 0.6)
        dx = np.minimum(np.abs(X - cx), 8 - np.abs(X - cx))
        dy = np.minimum(np.abs(Y - cy), 8 - np.abs(Y - cy))
        h += amp * np.exp(-(dx * dx + dy * dy) / (rad * rad))
    h = (h - h.min()) / (h.max() - h.min())
    save_rgb('metal_hammered_normal.png', normal_map(h, 2.2))
    # forged / cast grain
    grain = fbm(S2, 32, 32, 4, 1818) * 0.6 + fbm(S2, 8, 8, 3, 1919) * 0.4
    save_rgb('metal_cast_normal.png', normal_map(grain, 1.8))
    save_rgb('metal_grain_rough.png', np.dstack([np.clip(0.28 + grain * 0.32, 0, 1) * 255] * 3))
    # copper verdigris patina mask (for PREVIEW_ONLY oxidation sample)
    pat = fbm(S2, 6, 6, 4, 2020)
    mask = np.clip((pat - 0.42) * 3.0, 0, 1)
    save_rgb('copper_patina_mask.png', np.dstack([mask * 255] * 3))

if __name__ == '__main__':
    make_bark_acacia(); make_bark_alder()
    make_leaf_atlas('leaf_acacia_atlas.png', 'acacia')
    make_leaf_atlas('leaf_alder_atlas.png', 'alder')
    make_ground_soil(); make_ground_moss(); make_rock(); make_metal_maps()
    make_equirect_sky('sky_neutral_equirect.png', hero=False)
    make_equirect_sky('sky_hero_equirect.png', hero=True)
    print('RD3_TEX_DONE', sorted(os.listdir(TEX)))
