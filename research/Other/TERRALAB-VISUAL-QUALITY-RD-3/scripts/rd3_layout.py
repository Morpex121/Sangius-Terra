# TERRALAB-VISUAL-QUALITY-RD-3: shared scene layout / terrain height / masks.
import math

ACACIA_POS = (-3.35, 2.25)
ALDER_POS = (3.45, 2.75)
STAND_CENTER = (2.55, -1.55)
RD2_FERN_POS = (-4.25, 0.15)
RD2_HOSTA_POS = (-2.35, -3.55)
BOULDER_POS = (-4.15, 0.85)
EXTENT = (-9.5, 9.5, -7.5, 8.5)

def path_x(y):
    return -0.55 + 0.72 * math.sin((y + 1.5) * 0.37) + 0.055 * (y + 1.0)

def path_halfwidth(y):
    return 0.72 + 0.14 * math.sin(y * 0.9 + 0.8) + 0.08 * math.sin(y * 2.1 + 0.2)

def smoothstep(a, b, x):
    if a == b:
        return 0.0 if x < a else 1.0
    t = max(0.0, min(1.0, (x - a) / (b - a)))
    return t * t * (3.0 - 2.0 * t)

def ground_height(x, y):
    h = 0.085 * math.sin(x * 0.34 + y * 0.22) + 0.045 * math.sin(x * 0.83 - y * 0.51)
    h += 0.025 * math.sin(x * 1.7 + y * 1.15 + 0.7)
    if y > 2.4:
        h += 0.075 * ((y - 2.4) ** 1.26)
    if y > 5.8:
        h += 0.10 * ((y - 5.8) ** 1.22)
    if abs(x) > 6.6:
        h += 0.055 * ((abs(x) - 6.6) ** 1.22)
    if abs(x) > 9.5:
        h += 0.22 * ((abs(x) - 9.5) ** 1.30)
    # boulder mound on left
    bx, by = BOULDER_POS
    h += 0.30 * math.exp(-(((x - bx) ** 2) / 4.2 + ((y - by) ** 2) / 3.6))
    # tree mounds
    ax, ay = ACACIA_POS
    h += 0.12 * math.exp(-(((x - ax) ** 2) / 4.5 + ((y - ay) ** 2) / 4.0))
    dx, dy = ALDER_POS
    h += 0.16 * math.exp(-(((x - dx) ** 2) / 4.0 + ((y - dy) ** 2) / 3.8))
    # path depression
    px = path_x(y)
    d = abs(x - px)
    gate = smoothstep(-7.6, -6.2, y) * (1.0 - smoothstep(2.4, 3.4, y))
    h -= 0.055 * math.exp(-((d / (path_halfwidth(y) + 0.25)) ** 2)) * gate
    return h

def soil_weight(x, y):
    """0 = moss/grass ground, 1 = bare soil / path / stand apron."""
    px = path_x(y)
    w = path_halfwidth(y)
    d = abs(x - px)
    gate = smoothstep(-7.8, -6.5, y) * (1.0 - smoothstep(2.8, 3.9, y))
    # noisy path edge
    edge_noise = 0.13 * math.sin(y * 2.7 + 0.4) + 0.09 * math.sin(y * 5.3 + x * 1.7)
    path_mask = (1.0 - smoothstep(w * 0.55, w + 0.35, d + edge_noise)) * gate
    # metal stand apron (bare earth around plinth)
    sx, sy = STAND_CENTER
    dx, dy = (x - sx) / 1.35, (y - sy) / 1.05
    stand_mask = 1.0 - smoothstep(0.72, 1.14, math.sqrt(dx * dx + dy * dy) + 0.06 * math.sin(x * 4.1 + y * 3.3))
    # exposed soil around tree roots / boulder base
    bx, by = BOULDER_POS
    root_mask = 0.55 * math.exp(-(((x - bx) ** 2 + (y - by) ** 2) / 1.5))
    ax, ay = ACACIA_POS
    root_mask = max(root_mask, 0.55 * math.exp(-(((x - ax) ** 2 + (y - ay) ** 2) / 1.7)))
    dx2, dy2 = ALDER_POS
    root_mask = max(root_mask, 0.50 * math.exp(-(((x - dx2) ** 2 + (y - dy2) ** 2) / 1.4)))
    # small natural bare patches
    patch = 0.5 + 0.5 * math.sin(x * 0.63 + 1.2) * math.cos(y * 0.71 - 0.4)
    patch_mask = smoothstep(0.84, 0.96, patch) * 0.7
    val = max(path_mask, stand_mask, root_mask, patch_mask)
    return max(0.0, min(1.0, val))

def sparse_patch_mask(x, y):
    # dedicated sparse transition patch on right-front for the grass/soil composition
    return 1.0 - smoothstep(0.55, 1.05, math.sqrt(((x - 0.55) / 1.15) ** 2 + ((y + 3.35) / 1.05) ** 2))

def grass_density(x, y):
    sw = soil_weight(x, y)
    if sw >= 0.92:
        return 0.0
    base = 1.0 - sw * 0.92
    # sparse patch and natural variation
    sp = sparse_patch_mask(x, y)
    base *= (1.0 - 0.72 * sp)
    macro = 0.82 + 0.18 * math.sin(x * 0.55 + y * 0.33) * math.cos(y * 0.47 - x * 0.25)
    # keep the immediate camera foreground/path readable
    return max(0.0, min(1.0, base * macro))
