#!/usr/bin/env python3
"""Восстанавливает глобальные файлы карты public/city/{height,graph,pois}.bin
и подчищает meta.json (список чанков) по тем c*.bin, что реально лежат в каталоге.

Зачем: исходники build_city.py ходят в Overpass/SRTM; если их нет под рукой
(или архив карты неполный), глобальные файлы можно собрать из самих чанков:
  * graph.bin — дорожная сеть из полилиний дорог (r) и трамвайных путей (l);
  * pois.bin  — названия мест из меток (s);
  * height.bin — рельеф: если SRTM недоступен, генерируем плавный синтетический.

Запуск: python3 scripts/rebuild_globals.py   (нужен numpy)
Потом:  npm run build
"""
import gzip, json, math, os, re
import numpy as np

CITY = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "public", "city"))


def dump(name, data):
    with open(f"{CITY}/{name}", "wb") as f:
        f.write(gzip.compress(data, 9, mtime=0))


def main():
    meta = json.load(open(f"{CITY}/meta.json"))
    x0, z0, chunk, cell = meta["x0"], meta["z0"], meta["chunk"], meta["cell"]
    gw, gh = meta["gw"], meta["gh"]

    files = sorted(f for f in os.listdir(CITY) if re.fullmatch(r"c\d+_\d+\.bin", f))
    have = sorted(f[1:-4] for f in files)
    missing = sorted(set(meta["chunks"]) - set(have))
    meta["chunks"] = have
    json.dump(meta, open(f"{CITY}/meta.json", "w", encoding="utf-8"), ensure_ascii=False)
    print(f"chunks: {len(have)} на диске, {len(missing)} отсутствует (вyklyuchenы из meta.json)")

    # ---------- graph.bin ----------
    def build_graph():
        nodes, ids, edges, names, nid = [], {}, [], [""], {"": 0}

        def node(x, z, lift):
            k = (round(x * 10), round(z * 10))
            i = ids.get(k)
            if i is None:
                i = len(nodes) // 3
                ids[k] = i
                nodes.extend([k[0], k[1], round(lift * 10)])
            return i

        return nodes, ids, edges, names, nid, node

    def add_way(flat, ox, oz, c, ow, w10, lanes, name, br, nodes, ids, edges, names, nid, node):
        if name not in nid:
            nid[name] = len(names)
            names.append(name)
        prev = None
        for k in range(0, len(flat) - 2, 3):
            cur = node(ox + flat[k] / 10, oz + flat[k + 1] / 10, flat[k + 2] / 10 if br else 0)
            if prev is not None and cur != prev:
                edges.extend([prev, cur, c, ow, w10, nid[name], lanes])
            prev = cur

    rn, ri, re_, rnames, rnid, rnode = build_graph()
    tn, ti, te, tnames, tnid, tnode = build_graph()
    nroad = ntram = 0
    for f in files:
        i, j = f[1:-4].split("_")
        ox, oz = x0 + int(i) * chunk, z0 + int(j) * chunk
        d = json.loads(gzip.decompress(open(f"{CITY}/{f}", "rb").read()))
        # дороги: r-записи с классом <= 4 (как в build_city.py)
        for r in d.get("r", []):
            c, w10, lanes, owbr, name, flat = r[0], r[1], r[2], r[3], r[4], r[5]
            if c > 4:
                continue
            add_way(flat, ox, oz, c, owbr & 1, w10, lanes, name, owbr >= 2, rn, ri, re_, rnames, rnid, rnode)
            nroad += 1
        # трамвайные пути: l-записи, класс 1 == исходный c == 8
        for l in d.get("l", []):
            if l[0] != 1:
                continue
            add_way(l[1], ox, oz, 8, 0, 0, 2, "", False, tn, ti, te, tnames, tnid, tnode)
            ntram += 1
    road = {"n": rn, "e": re_, "names": rnames}
    tram = {"n": tn, "e": te, "names": tnames}
    dump("graph.bin", json.dumps({"road": road, "tram": tram}, ensure_ascii=False, separators=(",", ":")).encode())
    print(f"graph: road узлов {len(rn)//3}, рёбер {len(re_)//7} (дорог {nroad}); tram узлов {len(tn)//3}, рёбер {len(te)//7} (путей {ntram})")

    # ---------- pois.bin ----------
    seen, pois = set(), []
    for f in files:
        i, j = f[1:-4].split("_")
        ox, oz = x0 + int(i) * chunk, z0 + int(j) * chunk
        d = json.loads(gzip.decompress(open(f"{CITY}/{f}", "rb").read()))
        for s in d.get("s", []):
            name = s[2]
            if not name or name in seen:
                continue
            seen.add(name)
            pois.append([name, ox + s[0] / 10, oz + s[1] / 10])
    dump("pois.bin", json.dumps(pois, ensure_ascii=False, separators=(",", ":")).encode())
    print(f"pois: {len(pois)} названий")

    # ---------- height.bin ----------
    hpath = f"{CITY}/height.bin"
    if os.path.exists(hpath):
        print("height.bin уже есть — пропускаю")
    else:
        # плавный синтетический рельеф (амплитуда единицы — метры относительно h0)
        xs = np.arange(gw, dtype=np.float64)[None, :] * cell
        ys = np.arange(gh, dtype=np.float64)[:, None] * cell
        rng = np.random.default_rng(20261230)
        noise = rng.standard_normal((gh // 8 + 2, gw // 8 + 2))
        H = (3.2 * np.sin(xs / 1900 + 1.7) * np.cos(ys / 2300)
             + 2.1 * np.sin((xs + ys) / 3100 + 0.5)
             + 1.3 * np.sin(xs / 640) * np.sin(ys / 860 + 2.1)
             + 0.7 * np.sin((xs - ys) / 1500 + 4.0))
        # лёгкая случайная примесь
        H += np.kron(noise, np.ones((8, 8)))[:gh, :gw] * 0.35
        H -= H[int((0 - z0) / cell), int((0 - x0) / cell)]  # на точке старта рельеф = 0
        dump("height.bin", np.round(H * 10).astype("<i2").tobytes())
        print(f"height.bin: синтетический рельеф {gw}x{gh}, амплитуда ~{H.max()-H.min():.1f} м")

    print("OK")


if __name__ == "__main__":
    main()
