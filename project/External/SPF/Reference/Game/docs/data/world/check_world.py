"""Validator for the 1024 m world spec (Game/docs/data/world).

Pure stdlib: csv, math, hashlib. Exit code 0 only when zero errors.
Checks: raster dominance, material ids/phase, anchors, water bounds, chunk budget, determinism.
"""
import csv
import hashlib
import math
import sys
from collections import Counter
from pathlib import Path

HERE = Path(__file__).resolve().parent
DATA = HERE.parent
MAT = DATA / 'materials.csv'
RASTER_STEP = 4.0
RING_NEAR = 96.0
RING_MID = 256.0
TOL = 0.15
FNV64_OFFSET = 14695981039346656037
FNV64_PRIME = 1099511628211
FNV64_MASK = 0xFFFFFFFFFFFFFFFF


def read_rows(path):
    with open(path, encoding='utf-8-sig', newline='') as f:
        return list(csv.DictReader(f))


def parse_params(text):
    out = {}
    for part in text.split(';'):
        if '=' in part:
            k, v = part.split('=', 1)
            out[k.strip()] = v.strip()
    return out


def polyline_closest(pts, x, y):
    total = sum(math.hypot(pts[i + 1][0] - pts[i][0], pts[i + 1][1] - pts[i][1])
                for i in range(len(pts) - 1))
    best_d = float('inf')
    best_s = 0.0
    acc = 0.0
    for i in range(len(pts) - 1):
        ax, ay = pts[i]
        bx, by = pts[i + 1]
        L = math.hypot(bx - ax, by - ay)
        if L == 0.0:
            continue
        t = ((x - ax) * (bx - ax) + (y - ay) * (by - ay)) / (L * L)
        t = max(0.0, min(1.0, t))
        d = math.hypot(x - (ax + t * (bx - ax)), y - (ay + t * (by - ay)))
        if d < best_d:
            best_d = d
            best_s = (acc + t * L) / total if total > 0.0 else 0.0
        acc += L
    return best_d, best_s


class Zone:
    def __init__(self, row):
        self.id = row['zone_id']
        self.shape = row['shape']
        self.p = parse_params(row['params'])
        self.material = row['material_name']
        self.phase = row['phase']
        self.temp = float(row['temp_K'])
        self.priority = int(row['priority'])
        self.blend = float(row['blend_m'])
        if self.shape == 'disc':
            self.cx = float(self.p['cx'])
            self.cy = float(self.p['cy'])
            self.r = float(self.p['r'])
        elif self.shape == 'sector':
            self.a0 = float(self.p['a0'])
            self.a1 = float(self.p['a1'])
            self.r0 = float(self.p['r0'])
            self.r1 = float(self.p['r1'])
        elif self.shape == 'polyline':
            self.pts = [tuple(map(float, s.split(':'))) for s in self.p['pts'].split('|')]
            self.w = float(self.p['w'])
        else:
            raise ValueError('unknown shape ' + self.shape)

    def contains(self, x, y):
        if self.shape == 'disc':
            return (x - self.cx) ** 2 + (y - self.cy) ** 2 <= self.r * self.r + 1e-9
        if self.shape == 'sector':
            d = math.hypot(x, y)
            if d < self.r0 - 1e-9 or d > self.r1 + 1e-9:
                return False
            ang = math.degrees(math.atan2(x, y)) % 360.0
            if self.a0 <= self.a1:
                return self.a0 - 1e-9 <= ang <= self.a1 + 1e-9
            return ang >= self.a0 - 1e-9 or ang <= self.a1 + 1e-9
        d, _ = polyline_closest(self.pts, x, y)
        return d <= self.w / 2.0 + 1e-9


def dominant(zones, x, y):
    best = None
    mats = set()
    for z in zones:
        if not z.contains(x, y):
            continue
        if best is None or z.priority > best.priority:
            best = z
            mats = {z.material}
        elif z.priority == best.priority:
            mats.add(z.material)
    return best, len(mats) > 1


def terrain_height(zones, rules, x, y):
    z, _ = dominant(zones, x, y)
    if z is None or z.id not in rules:
        return 0.0
    rule = rules[z.id]
    base = float(rule['base_m'])
    amp = float(rule['amp_m'])
    peak = float(rule['peak_m'])
    if z.shape == 'disc':
        if z.id == 'mountain':
            d = min(math.hypot(x - z.cx, y - z.cy), z.r)
            return base + peak * 0.5 * (1.0 + math.cos(math.pi * d / z.r))
        return base
    if z.shape == 'sector':
        d = math.hypot(x, y)
        t = (d - z.r0) / (z.r1 - z.r0)
        t = max(0.0, min(1.0, t))
        return base + amp * 0.5 * (1.0 + math.cos(math.pi * t))
    _, sfrac = polyline_closest(z.pts, x, y)
    return base + amp * (1.0 - sfrac)


def slope_deg(zones, rules, x, y):
    step = 1.0
    hx = (terrain_height(zones, rules, x + step, y) - terrain_height(zones, rules, x - step, y)) / (2 * step)
    hy = (terrain_height(zones, rules, x, y + step) - terrain_height(zones, rules, x, y - step)) / (2 * step)
    return math.degrees(math.atan(math.hypot(hx, hy)))


def water_edge_dist(water_zones, x, y):
    best = float('inf')
    for z in water_zones:
        if z.shape == 'disc':
            best = min(best, math.hypot(x - z.cx, y - z.cy) - z.r)
        else:
            d, _ = polyline_closest(z.pts, x, y)
            best = min(best, d - z.w / 2.0)
    return best


def phase_problem(mat, phase, temp):
    rho = float(mat['density'])
    tm = float(mat['t_melt'])
    tb = float(mat['t_boil'])
    if rho <= 0.0:
        return 'density<=0'
    if phase == 'Liquid':
        if tm > 0.0 and temp < tm - 1e-9:
            return 'Liquid T=%.2f < t_melt=%.0f' % (temp, tm)
        if tb > 0.0 and temp >= tb:
            return 'Liquid T=%.2f >= t_boil=%.0f' % (temp, tb)
    elif phase == 'Solid':
        if tm > 0.0 and temp >= tm:
            return 'Solid T=%.2f >= t_melt=%.0f' % (temp, tm)
    elif phase == 'Gas':
        if tb > 0.0 and temp < tb:
            return 'Gas T=%.2f < t_boil=%.0f' % (temp, tb)
    else:
        return 'unknown phase ' + phase
    return None


def build_report():
    rows = []
    errors = []

    world = read_rows(HERE / 'world.csv')[0]
    seed = int(world['seed'])
    diameter = float(world['diameter_m'])
    chunk = float(world['chunk_m'])
    hf = float(world['heightfield_m'])
    R = diameter / 2.0

    zones = [Zone(r) for r in read_rows(HERE / 'zones.csv')]
    rules = {r['zone_id']: r for r in read_rows(HERE / 'height_rules.csv')}
    anchors = read_rows(HERE / 'anchors.csv')
    water_rows = read_rows(HERE / 'water.csv')
    props = read_rows(HERE / 'props.csv')
    mats = read_rows(MAT)
    by_id = {r['id']: r for r in mats}

    zone_ids = {z.id for z in zones}
    for z in zones:
        if z.id not in rules:
            errors.append('zone %s has no height rule' % z.id)
        if z.material not in by_id:
            errors.append('zone %s material %s missing' % (z.id, z.material))
            continue
        prob = phase_problem(by_id[z.material], z.phase, z.temp)
        if prob:
            errors.append('zone %s %s: %s' % (z.id, z.material, prob))
    for pr in props:
        if pr['zone_id'] not in zone_ids:
            errors.append('prop zone %s missing' % pr['zone_id'])
        if pr['pool'] not in by_id:
            errors.append('prop pool %s missing' % pr['pool'])

    raster_points = 0
    holes = 0
    ties = 0
    mats_seen = Counter()
    raster_hash = FNV64_OFFSET
    n_steps = int(round(2.0 * R / RASTER_STEP))
    for iy in range(n_steps + 1):
        y = -R + iy * RASTER_STEP
        for ix in range(n_steps + 1):
            x = -R + ix * RASTER_STEP
            if x * x + y * y > R * R + 1e-9:
                continue
            raster_points += 1
            z, tie = dominant(zones, x, y)
            if z is None:
                holes += 1
                value = 0xFFFFFFFF
            else:
                value = zones.index(z)
                mats_seen[z.material] += 1
                if tie:
                    ties += 1
            for shift in (0, 8, 16, 24):
                raster_hash = ((raster_hash ^ ((value >> shift) & 0xFF))
                               * FNV64_PRIME) & FNV64_MASK
    if holes:
        errors.append('raster holes=%d' % holes)
    if ties:
        errors.append('raster ties=%d' % ties)

    water_zones = [z for z in zones if z.material == 'Water']
    lava_liquid = [z for z in zones if z.material == 'Basalt' and z.phase == 'Liquid']
    anchor_fail = 0
    for a in anchors:
        aid = a['anchor_id']
        x = float(a['x_m'])
        y = float(a['y_m'])
        lim = float(a['max_slope_deg'])
        if a['zone_id'] not in zone_ids:
            errors.append('anchor %s zone %s missing' % (aid, a['zone_id']))
            anchor_fail += 1
        if math.hypot(x, y) > R + 1e-9:
            errors.append('anchor %s outside disc' % aid)
            anchor_fail += 1
        in_lava = any(z.contains(x, y) for z in lava_liquid)
        in_water = any(z.contains(x, y) for z in water_zones)
        if in_lava:
            errors.append('anchor %s inside lava liquid' % aid)
            anchor_fail += 1
        elif in_water:
            bank_ok = (aid == 'river_lava' and water_edge_dist(water_zones, x, y) <= 8.0)
            if not bank_ok:
                errors.append('anchor %s in water' % aid)
                anchor_fail += 1
        sl = slope_deg(zones, rules, x, y)
        if not sl < lim:
            errors.append('anchor %s slope %.1f >= %.1f' % (aid, sl, lim))
            anchor_fail += 1

    water_fail = 0
    for w in water_rows:
        x = float(w['x_m'])
        y = float(w['y_m'])
        surf = float(w['surface_z_m'])
        bed = float(w['bed_z_m'])
        if not bed < surf:
            errors.append('water %s bed %.2f >= surface %.2f' % (w['water_id'], bed, surf))
            water_fail += 1
        p = parse_params(w['params'])
        if 'r' in p:
            rr = float(p['r'])
            if math.hypot(x, y) + rr > R + 1e-9:
                errors.append('water %s outside disc' % w['water_id'])
                water_fail += 1
        if 'pts' in p:
            pts = [tuple(map(float, s.split(':'))) for s in p['pts'].split('|')]
            half = float(p.get('w', '0')) / 2.0
            for px, py in pts:
                if math.hypot(px, py) + half > R + 1e-9:
                    errors.append('water %s outside disc' % w['water_id'])
                    water_fail += 1
                    break

    n_ch = int(round(2.0 * R / chunk))
    total = near = mid = far = 0
    for i in range(n_ch):
        cx = -R + chunk / 2.0 + i * chunk
        for j in range(n_ch):
            cy = -R + chunk / 2.0 + j * chunk
            d = math.hypot(cx, cy)
            if d > R + 1e-9:
                continue
            total += 1
            if d < RING_NEAR:
                near += 1
            elif d < RING_MID:
                mid += 1
            else:
                far += 1
    cell = chunk * chunk
    exp_total = math.pi * R * R / cell
    exp_near = math.pi * RING_NEAR * RING_NEAR / cell
    exp_mid = math.pi * (RING_MID * RING_MID - RING_NEAR * RING_NEAR) / cell
    exp_far = exp_total - exp_near - exp_mid
    budget_fail = 0
    for name, act, exp in (('total', total, exp_total), ('near', near, exp_near),
                           ('mid', mid, exp_mid), ('far', far, exp_far)):
        if abs(act - exp) > TOL * exp:
            errors.append('budget %s %d vs %.1f (tol 15%%)' % (name, act, exp))
            budget_fail += 1

    rows.append('world seed=%d diameter=%.0f chunk=%.0f heightfield=%.0f zones=%d'
                % (seed, diameter, chunk, hf, len(zones)))
    rows.append('materials total=%d missing_zones=%d missing_props=%d'
                % (len(mats), sum(1 for z in zones if z.material not in by_id),
                   sum(1 for p in props if p['pool'] not in by_id)))
    rows.append('raster step=%.0f points=%d holes=%d ties=%d'
                % (RASTER_STEP, raster_points, holes, ties))
    rows.append('raster hash fnv1a64=%d' % raster_hash)
    rows.append('anchors n=%d fails=%d' % (len(anchors), anchor_fail))
    rows.append('water n=%d fails=%d' % (len(water_rows), water_fail))
    rows.append('chunks total=%d near=%d mid=%d far=%d'
                % (total, near, mid, far))
    rows.append('expect total=%.0f near=%.0f mid=%.0f far=%.0f tol=15%%'
                % (exp_total, exp_near, exp_mid, exp_far))
    rows.append('dominant materials: ' + ', '.join('%s=%d' % kv for kv in sorted(mats_seen.items())))
    return rows, errors


def main():
    rows1, err1 = build_report()
    rows2, err2 = build_report()
    h1 = hashlib.sha256('\n'.join(rows1).encode('ascii')).hexdigest()
    h2 = hashlib.sha256('\n'.join(rows2).encode('ascii')).hexdigest()
    errors = list(err1) + list(err2)
    if h1 != h2:
        errors.append('determinism mismatch')
    rows1.append('determinism sha256=%s match=%s' % (h1[:16], 'yes' if h1 == h2 else 'no'))
    hash_row = next(r for r in rows1 if r.startswith('raster hash fnv1a64='))
    (HERE / 'zone_raster_hash.txt').write_text(
        hash_row.split('=', 1)[1] + '\n', encoding='ascii')
    print('FAIL' if errors else 'PASS')
    for line in rows1:
        print(line)
    for e in errors:
        print('ERR ' + e)
    return 0 if not errors else 1


if __name__ == '__main__':
    sys.exit(main())
