#!/usr/bin/env python3
"""OSM (/tmp/osm) + рельеф SRTM -> public/city/*.bin (gzip JSON), 1 единица = 1 метр."""
import json, glob, math, os, gzip, io, re, urllib.request, collections
import numpy as np
from PIL import Image

LAT0, LON0 = 56.8380, 60.5975
S, W, N, E = 56.70, 60.44, 56.95, 60.80
K = 111320.0
KX = K * math.cos(math.radians(LAT0))
CHUNK, CELL = 480, 30
OUT = "public/city"

def xz(lat, lon):
    return ((lon - LON0) * KX, -(lat - LAT0) * K)

X0 = math.floor(xz(S, W)[0] / CHUNK) * CHUNK - CHUNK
Z0 = math.floor(xz(N, W)[1] / CHUNK) * CHUNK - CHUNK
X1 = math.ceil(xz(S, E)[0] / CHUNK) * CHUNK + CHUNK
Z1 = math.ceil(xz(S, W)[1] / CHUNK) * CHUNK + CHUNK
GW, GH = (X1 - X0) // CELL + 1, (Z1 - Z0) // CELL + 1

# ---------- рельеф ----------
def terrain():
    Zm = 13
    n = 2 ** Zm
    xs = X0 + np.arange(GW) * CELL
    zs = Z0 + np.arange(GH) * CELL
    lon = LON0 + xs / KX
    lat = LAT0 - zs / K
    px = (lon + 180) / 360 * n * 256
    r = np.radians(lat)
    py = (1 - np.log(np.tan(r) + 1 / np.cos(r)) / math.pi) / 2 * n * 256
    tx0, tx1 = int(px.min() // 256), int(px.max() // 256) + 1
    ty0, ty1 = int(py.min() // 256), int(py.max() // 256) + 1
    mos = np.zeros(((ty1 - ty0 + 1) * 256, (tx1 - tx0 + 1) * 256), np.float32)
    os.makedirs("/tmp/dem", exist_ok=True)
    for ty in range(ty0, ty1 + 1):
        for tx in range(tx0, tx1 + 1):
            p = f"/tmp/dem/{tx}_{ty}.png"
            if not os.path.exists(p):
                urllib.request.urlretrieve(f"https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{Zm}/{tx}/{ty}.png", p)
            a = np.asarray(Image.open(p).convert("RGB"), np.float32)
            mos[(ty-ty0)*256:(ty-ty0+1)*256, (tx-tx0)*256:(tx-tx0+1)*256] = a[..., 0]*256 + a[..., 1] + a[..., 2]/256 - 32768
    fx = px - tx0 * 256 - 0.5
    fy = py - ty0 * 256 - 0.5
    ix, iy = np.floor(fx).astype(int), np.floor(fy).astype(int)
    ax, ay = (fx - ix)[None, :], (fy - iy)[:, None]
    g = lambda dy, dx: mos[np.clip(iy+dy, 0, mos.shape[0]-1)][:, np.clip(ix+dx, 0, mos.shape[1]-1)]
    h = g(0, 0)*(1-ax)*(1-ay) + g(0, 1)*ax*(1-ay) + g(1, 0)*(1-ax)*ay + g(1, 1)*ax*ay
    # сглаживание, чтобы убрать «шум» от зданий в SRTM
    k = np.exp(-np.arange(-4, 5)**2 / (2 * 1.6**2)); k /= k.sum()
    h = np.apply_along_axis(lambda v: np.convolve(np.pad(v, 4, "edge"), k, "valid"), 0, h)
    h = np.apply_along_axis(lambda v: np.convolve(np.pad(v, 4, "edge"), k, "valid"), 1, h)
    h0 = h[int((0 - Z0) / CELL), int((0 - X0) / CELL)]
    return (h - h0).astype(np.float32), float(h0)

# ---------- загрузка ----------
def load():
    seen, els = set(), []
    for f in sorted(glob.glob("/tmp/osm/t_*.json")):
        for e in json.load(open(f))["elements"]:
            key = (e["type"][0], e["id"])
            if key not in seen:
                seen.add(key); els.append(e)
    return els

def geom(e):
    return [xz(p["lat"], p["lon"]) for p in e["geometry"] if p]

def rings(members):
    segs = [geom(m) for m in members if m.get("role") != "inner" and m.get("geometry")]
    out = []
    while segs:
        cur = segs.pop()
        changed = True
        while changed and cur[0] != cur[-1]:
            changed = False
            for i, s in enumerate(segs):
                if s[0] == cur[-1]: cur += s[1:]
                elif s[-1] == cur[-1]: cur += s[::-1][1:]
                elif s[-1] == cur[0]: cur = s[:-1] + cur
                elif s[0] == cur[0]: cur = s[::-1][:-1] + cur
                else: continue
                segs.pop(i); changed = True; break
        if len(cur) > 3: out.append(cur)
    return out

def rdp(pts, eps):
    if len(pts) < 3: return pts
    a, b = pts[0], pts[-1]
    dx, dz = b[0]-a[0], b[1]-a[1]
    L = math.hypot(dx, dz)
    best, bi = -1, 0
    for i in range(1, len(pts)-1):
        p = pts[i]
        d = abs((p[0]-a[0])*dz - (p[1]-a[1])*dx)/L if L > 1e-6 else math.hypot(p[0]-a[0], p[1]-a[1])
        if d > best: best, bi = d, i
    if best <= eps: return [a, b]
    return rdp(pts[:bi+1], eps)[:-1] + rdp(pts[bi:], eps)

def clip(poly, x0, z0, x1, z1):
    for axis, v, sign in ((0, x0, 1), (0, x1, -1), (1, z0, 1), (1, z1, -1)):
        out = []
        for i, p in enumerate(poly):
            q = poly[i-1]
            pin, qin = (p[axis]-v)*sign >= 0, (q[axis]-v)*sign >= 0
            if pin != qin:
                t = (v-q[axis])/(p[axis]-q[axis])
                out.append((q[0]+(p[0]-q[0])*t, q[1]+(p[1]-q[1])*t))
            if pin: out.append(p)
        poly = out
        if not poly: break
    return poly

chunks = collections.defaultdict(lambda: {"b": [], "r": [], "a": [], "w": [], "l": [], "t": [], "p": [], "s": []})
def ck(x, z): return (int((x-X0)//CHUNK), int((z-Z0)//CHUNK))
def rel(pts, key):
    ox, oz = X0+key[0]*CHUNK, Z0+key[1]*CHUNK
    out = []
    for p in pts: out += [round((p[0]-ox)*10), round((p[1]-oz)*10)]
    return out
def centroid(p): return (sum(a[0] for a in p)/len(p), sum(a[1] for a in p)/len(p))
def area(p): return abs(sum(p[i-1][0]*p[i][1]-p[i][0]*p[i-1][1] for i in range(len(p))))/2

def inpoly(p, poly):
    c = False
    for i in range(len(poly)):
        a, b = poly[i-1], poly[i]
        if (a[1] > p[1]) != (b[1] > p[1]) and p[0] < (b[0]-a[0])*(p[1]-a[1])/(b[1]-a[1])+a[0]: c = not c
    return c

# стили фасадов
PANEL, BRICK, STALIN, GLASS, MALL, HOUSE, INDUSTRY, PUBLIC, CHURCH, TOWER, GARAGE, KIOSK, OLD = range(13)

def classify(t, ring, c, rnd):
    bt = t.get("building", "yes")
    A = area(ring)
    lv = None
    try: lv = float(t.get("building:levels", "").split(";")[0].replace(",", "."))
    except ValueError: pass
    height = None
    try: height = float(t.get("height", "").replace("m", "").strip())
    except ValueError: pass
    center = math.hypot(*c) < 1600
    name = t.get("name", "")
    if bt in ("church", "cathedral", "chapel", "mosque", "temple") or t.get("amenity") == "place_of_worship" or re.search("Храм|Собор|Церковь|часовня", name):
        style = CHURCH; lv = lv or (4 if A > 600 else 3)
    elif bt in ("garage", "garages", "shed", "carport"):
        style = GARAGE; lv = 1
    elif bt in ("kiosk",) or A < 45:
        style = KIOSK; lv = 1
    elif bt in ("retail", "supermarket", "commercial", "mall") or t.get("shop") == "mall":
        style = MALL; lv = lv or (3 if A > 2500 else 2)
    elif bt in ("industrial", "warehouse", "hangar", "manufacture", "service"):
        style = INDUSTRY; lv = lv or 2
    elif bt in ("house", "detached", "bungalow", "cabin", "dacha") or (bt == "yes" and A < 170 and not lv):
        style = HOUSE; lv = lv or 1 + (rnd % 2)
    elif bt in ("school", "kindergarten", "university", "college", "hospital", "public", "civic", "government", "train_station"):
        style = PUBLIC; lv = lv or 3
    else:
        if not lv:
            if bt in ("apartments", "residential", "dormitory"):
                lv = [5, 5, 9, 9, 10, 12, 16][rnd % 7] if A > 500 else 5
            elif A > 3000: lv = 2
            elif A > 500: lv = [3, 4, 5, 5][rnd % 4]
            else: lv = 2
        if lv >= 20: style = TOWER
        elif bt == "office": style = GLASS
        elif center and lv <= 3: style = OLD
        elif center and lv <= 7: style = STALIN
        elif lv <= 5: style = BRICK if rnd % 2 else PANEL
        else: style = PANEL if rnd % 4 else BRICK
    h = height or lv * 3.05 + (0.8 if style != HOUSE else 0)
    return style, max(2.6, min(h, 215))

def main():
    H, h0 = terrain()
    print("terrain", H.shape, H.min(), H.max(), h0)
    els = load()
    print("elements", len(els))
    water_polys, road_ways, shops, pois = [], [], [], []
    nb = 0
    for e in els:
        t = e.get("tags", {})
        if e["type"] == "node":
            x, z = xz(e["lat"], e["lon"]); key = ck(x, z); c = chunks[key]
            hw = t.get("highway")
            kind = {"bus_stop": 0, "traffic_signals": 1, "crossing": 2, "street_lamp": 3}.get(hw)
            if t.get("railway") == "tram_stop": kind = 4
            if kind is not None: c["p"].append([kind] + rel([(x, z)], key) + ([t.get("name", "")] if kind in (0, 4) else []))
            elif t.get("natural") == "tree": c["t"] += rel([(x, z)], key)
            elif t.get("name") and ("shop" in t or "amenity" in t):
                c["s"].append(rel([(x, z)], key) + [t["name"][:28], t.get("shop") or t.get("amenity")])
            continue
        if e["type"] == "relation":
            rs = rings(e.get("members", []))
        else:
            rs = [geom(e)]
        if "building" in t:
            for r in rs:
                if len(r) < 4: continue
                if r[0] == r[-1]: r = r[:-1]
                r = rdp(r + [r[0]], 0.5)[:-1]
                if len(r) < 3: continue
                c = centroid(r); key = ck(*c)
                style, h = classify(t, r, c, e["id"] * 7 % 9973)
                name = t.get("name", "")[:40]
                if t.get("shop") == "mall" or style == MALL: name = name or ""
                num = t.get("addr:housenumber", "")
                street = t.get("addr:street", "")
                rec = [style, round(h*10), e["id"] % 997, name, rel(r, key)]
                if num: rec += [num[:8], street[:30]]
                chunks[key]["b"].append(rec); nb += 1
                if name and (area(r) > 250 or style == CHURCH): pois.append([name, round(c[0]), round(c[1])])
            continue
        if "highway" in t and e["type"] == "way":
            road_ways.append((e, rs[0], t)); continue
        if "railway" in t:
            if t.get("tunnel") == "yes" or t.get("service") in ("yard", "siding", "spur"): continue
            road_ways.append((e, rs[0], t)); continue
        if "waterway" in t and t.get("natural") != "water":
            if t.get("tunnel"): continue
            w = {"river": 14, "canal": 6, "stream": 3}[t["waterway"]]
            pts = rs[0]
            for i in range(len(pts)-1):
                a, b = pts[i], pts[i+1]
                chunks[ck((a[0]+b[0])/2, (a[1]+b[1])/2)]["w"].append([w, rel([a, b], ck((a[0]+b[0])/2, (a[1]+b[1])/2))])
            continue
        kind = None
        if t.get("natural") == "water": kind = 0
        elif t.get("natural") == "wood" or t.get("landuse") == "forest": kind = 2
        elif t.get("leisure") in ("park", "garden") or t.get("landuse") == "grass": kind = 1
        elif t.get("leisure") in ("pitch", "stadium"): kind = 3
        elif t.get("landuse") in ("industrial", "garages"): kind = 4
        elif t.get("landuse") == "cemetery": kind = 5
        if kind is None: continue
        for r in rs:
            if len(r) < 4: continue
            r = rdp(r, 1.5)
            if kind == 0: water_polys.append(r)
            if t.get("leisure") == "park" and t.get("name"): pois.append([t["name"], *map(round, centroid(r))])
            xsn = [p[0] for p in r]; zsn = [p[1] for p in r]
            k0, k1 = ck(min(xsn), min(zsn)), ck(max(xsn), max(zsn))
            for i in range(k0[0], k1[0]+1):
                for j in range(k0[1], k1[1]+1):
                    if not (0 <= i < (X1-X0)//CHUNK and 0 <= j < (Z1-Z0)//CHUNK): continue
                    cp = clip(r[:-1], X0+i*CHUNK, Z0+j*CHUNK, X0+(i+1)*CHUNK, Z0+(j+1)*CHUNK)
                    if len(cp) >= 3 and area(cp) > 20: chunks[(i, j)]["a"].append([kind, rel(cp, (i, j))])

    # опустить дно крупных водоёмов
    mask = np.zeros((GH, GW), bool)
    for r in water_polys:
        xsn = [p[0] for p in r]; zsn = [p[1] for p in r]
        for gz in range(max(0, int((min(zsn)-Z0)//CELL)), min(GH, int((max(zsn)-Z0)//CELL)+2)):
            z = Z0+gz*CELL
            xi = sorted((b[0]-a[0])*(z-a[1])/(b[1]-a[1])+a[0] for a, b in zip(r, r[1:]) if (a[1] > z) != (b[1] > z))
            for a, b in zip(xi[::2], xi[1::2]):
                mask[gz, max(0, math.ceil((a-X0)/CELL)):max(0, int((b-X0)//CELL)+1)] = True
    # вода ровная: сглаживаем высоты внутри водоёмов
    for _ in range(60):
        avg = (np.roll(H, 1, 0)+np.roll(H, -1, 0)+np.roll(H, 1, 1)+np.roll(H, -1, 1))/4
        H = np.where(mask, avg, H)

    # ---------- дороги ----------
    CLS = {"motorway": 0, "trunk": 0, "primary": 1, "secondary": 2, "tertiary": 3, "residential": 4, "unclassified": 4,
           "living_street": 4, "road": 4, "service": 5, "footway": 6, "path": 6, "pedestrian": 6, "steps": 6, "cycleway": 6, "track": 5}
    WIDTH = [15, 14, 11, 8.5, 7, 4.4, 2.2]
    ways = []
    for e, pts, t in road_ways:
        rail = "railway" in t
        if rail: cls = 8 if t["railway"] == "tram" else 7
        else:
            cls = CLS.get(t.get("highway", "").replace("_link", ""))
            if cls is None: continue
            if t.get("tunnel") in ("yes", "building_passage") and cls >= 5: continue
        pts2 = [(p["lon"], p["lat"]) for p in e["geometry"] if p]
        nodes = [xz(a, b) for b, a in ((q[0], q[1]) for q in [])]  # placeholder
        nodes = [xz(lat, lon) for lon, lat in pts2]
        if len(nodes) < 2: continue
        try: lanes = int(t.get("lanes", "0").split(";")[0])
        except ValueError: lanes = 0
        link = t.get("highway", "").endswith("_link")
        ow = 1 if t.get("oneway") == "yes" or t.get("junction") == "roundabout" else (-1 if t.get("oneway") == "-1" else 0)
        if ow == -1: nodes = nodes[::-1]; ow = 1
        if rail: width = 3
        elif lanes and cls < 6: width = min(30, max(3.5, lanes*3.4))
        else: width = 6 if link else WIDTH[cls] * (0.65 if ow and cls < 4 else 1)
        if not lanes: lanes = max(1, round(width/3.5)) if cls < 5 else 1
        ways.append({"n": nodes, "c": cls, "w": width, "lanes": lanes, "ow": ow, "br": t.get("bridge") not in (None, "no"),
                     "name": t.get("name", "")[:40], "lift": None, "lit": t.get("lit") != "no"})

    # мосты и эстакады: соединяем цепочки и задаём подъём над рельефом
    def hgt(x, z):
        fx, fz = (x-X0)/CELL, (z-Z0)/CELL
        ix, iz = min(max(int(fx), 0), GW-2), min(max(int(fz), 0), GH-2)
        ax, az = fx-ix, fz-iz
        a, b, c, d = H[iz, ix], H[iz, ix+1], H[iz+1, ix], H[iz+1, ix+1]
        return a+(b-a)*ax+(c-a)*az if ax+az <= 1 else d+(c-d)*(1-ax)+(b-d)*(1-az)
    def nk(p): return (round(p[0]*10), round(p[1]*10))
    ends = collections.defaultdict(list)
    bridges = [w for w in ways if w["br"]]
    for i, w in enumerate(bridges):
        ends[(nk(w["n"][0]), w["c"] >= 6)].append(i); ends[(nk(w["n"][-1]), w["c"] >= 6)].append(i)
    ground = set()
    for w in ways:
        if not w["br"]:
            for p in w["n"]: ground.add((nk(p), w["c"] >= 6))
    # «расстояние до земли» по графу мостов
    adj = collections.defaultdict(list)
    for w in bridges:
        for a, b in zip(w["n"], w["n"][1:]):
            d = math.dist(a, b); g = w["c"] >= 6
            adj[(nk(a), g)].append(((nk(b), g), d)); adj[(nk(b), g)].append(((nk(a), g), d))
    import heapq
    dist, src = {}, {}
    pq = [(0, n, n) for n in adj if n in ground]
    heapq.heapify(pq)
    while pq:
        d, n, s = heapq.heappop(pq)
        if n in dist: continue
        dist[n] = d; src[n] = s
        for m, l in adj[n]:
            if m not in dist: heapq.heappush(pq, (d+l, m, s))

    def resample(w):
        out = []
        for a, b in zip(w["n"], w["n"][1:]):
            d = math.dist(a, b); n = max(1, int(math.ceil(d/(12 if w["br"] else 30))))
            for i in range(n):
                t = i/n
                p = (a[0]+(b[0]-a[0])*t, a[1]+(b[1]-a[1])*t)
                lift = 0
                if w["br"]:
                    g = w["c"] >= 6
                    da, db = dist.get((nk(a), g), 0), dist.get((nk(b), g), 0)
                    dd = min(da+d*t, db+d*(1-t))
                    base = hgt(*a)*(1-t) + hgt(*b)*t
                    lift = max(0.15, min(5.5, dd*0.065)) + max(0, base-hgt(*p)) if dd > 0.5 else 0
                out.append((p[0], p[1], lift))
        out.append((w["n"][-1][0], w["n"][-1][1], 0 if not w["br"] or (nk(w["n"][-1]), w["c"] >= 6) in ground
                    else min(5.5, dist.get((nk(w["n"][-1]), w["c"] >= 6), 0)*0.065)))
        return out

    lifts = {}
    for w in ways:
        pts = resample(w)
        if w["br"]:
            for p in pts: lifts[(nk(p[:2]), w["c"] >= 6)] = p[2]
        # режем на части по плиткам
        i = 0
        while i < len(pts)-1:
            key = ck((pts[i][0]+pts[i+1][0])/2, (pts[i][1]+pts[i+1][1])/2)
            j = i+1
            while j < len(pts)-1 and ck((pts[j][0]+pts[j+1][0])/2, (pts[j][1]+pts[j+1][1])/2) == key: j += 1
            ox, oz = X0+key[0]*CHUNK, Z0+key[1]*CHUNK
            flat = []
            for p in pts[i:j+1]: flat += [round((p[0]-ox)*10), round((p[1]-oz)*10), round(p[2]*10)]
            if w["c"] >= 7: chunks[key]["l"].append([w["c"]-7, flat])
            else: chunks[key]["r"].append([w["c"], round(w["w"]*10), w["lanes"], w["ow"] + (2 if w["br"] else 0), w["name"], flat])
            i = j

    # ---------- граф для трафика, навигатора и карты ----------
    def graph(sel, eps):
        use = collections.Counter()
        for w in sel:
            for p in w["n"]: use[nk(p)] += 1
            use[nk(w["n"][0])] += 1; use[nk(w["n"][-1])] += 1
        nodes, ids, edges, names, nid = [], {}, [], [""], {"": 0}
        def node(p, br):
            k = nk(p)
            if k not in ids:
                ids[k] = len(nodes)//3
                nodes.extend([round(p[0]*10), round(p[1]*10), round(lifts.get((k, False), 0)*10) if br else 0])
            return ids[k]
        for w in sel:
            if w["name"] not in nid: nid[w["name"]] = len(names); names.append(w["name"])
            pts = w["n"]; start = 0
            for i in range(1, len(pts)):
                if i == len(pts)-1 or use[nk(pts[i])] > 1:
                    seg = pts[start:i+1]
                    seg = rdp(seg, eps) if not w["br"] else seg
                    for a, b in zip(seg, seg[1:]):
                        ia, ib = node(a, w["br"]), node(b, w["br"])
                        if ia != ib: edges.extend([ia, ib, w["c"], w["ow"], round(w["w"]*10), nid[w["name"]], w["lanes"]])
                    start = i
        return {"n": nodes, "e": edges, "names": names}
    g = graph([w for w in ways if w["c"] <= 4], 1.5)
    tram = graph([w for w in ways if w["c"] == 8], 1.0)

    os.makedirs(OUT, exist_ok=True)
    for f in glob.glob(f"{OUT}/*.bin"): os.remove(f)
    def dump(name, data):
        with open(f"{OUT}/{name}", "wb") as f:
            f.write(gzip.compress(data, 9, mtime=0))
    keys = []
    for (i, j), c in chunks.items():
        if 0 <= i < (X1-X0)//CHUNK and 0 <= j < (Z1-Z0)//CHUNK:
            keys.append(f"{i}_{j}")
            dump(f"c{i}_{j}.bin", json.dumps(c, ensure_ascii=False, separators=(",", ":")).encode())
    dump("height.bin", np.round(H*10).astype("<i2").tobytes())
    dump("graph.bin", json.dumps({"road": g, "tram": tram}, ensure_ascii=False, separators=(",", ":")).encode())
    seen, up = set(), []
    for p in pois:
        if p[0] not in seen: seen.add(p[0]); up.append(p)
    dump("pois.bin", json.dumps(up, ensure_ascii=False, separators=(",", ":")).encode())
    json.dump({"city": "Екатеринбург", "x0": X0, "z0": Z0, "chunk": CHUNK, "cell": CELL, "gw": GW, "gh": GH, "h0": h0,
               "lat0": LAT0, "lon0": LON0, "chunks": keys}, open(f"{OUT}/meta.json", "w"))
    total = sum(os.path.getsize(f) for f in glob.glob(f"{OUT}/*"))
    km = sum(math.dist(a, b) for w in ways if w["c"] <= 5 for a, b in zip(w["n"], w["n"][1:]))/1000
    print(f"buildings {nb}, roads {km:.0f} km, chunks {len(keys)}, pois {len(up)}, size {total/1e6:.1f} MB")

main()
