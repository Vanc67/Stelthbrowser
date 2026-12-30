#!/usr/bin/env python3
"""Скачивает карту города из OpenStreetMap (по плиткам) в /tmp/osm."""
import json, os, time, urllib.request, urllib.parse
from concurrent.futures import ThreadPoolExecutor

S, W, N, E = 56.70, 60.44, 56.95, 60.80
NX, NY = 5, 5
OUT = "/tmp/osm"
URLS = ["https://maps.mail.ru/osm/tools/overpass/api/interpreter",
        "https://overpass.kumi.systems/api/interpreter",
        "https://overpass-api.de/api/interpreter"]
os.makedirs(OUT, exist_ok=True)

Q = """[out:json][timeout:180];(
way["highway"]({b});
way["building"]({b});
relation["building"]["type"="multipolygon"]({b});
way["natural"~"water|wood"]({b});
relation["natural"="water"]({b});
way["waterway"~"river|stream|canal"]({b});
way["leisure"~"park|garden|pitch|stadium"]({b});
way["landuse"~"forest|grass|cemetery|industrial|garages"]({b});
way["railway"~"^(rail|tram)$"]({b});
node["highway"~"bus_stop|traffic_signals|crossing|street_lamp"]({b});
node["natural"="tree"]({b});
node["railway"="tram_stop"]({b});
node["shop"]["name"]({b});
node["amenity"~"cafe|restaurant|fast_food|pharmacy|bank|cinema"]["name"]({b});
);out body geom qt;"""

def get(s, w, n, e, path, depth=0):
    if os.path.exists(path):
        return
    b = f"{s},{w},{n},{e}"
    split = path[:-5] + "_0.json"
    for attempt in range(0 if os.path.exists(split) else (3 if depth < 2 else 8)):
        url = URLS[attempt % 2]
        try:
            req = urllib.request.Request(url, urllib.parse.urlencode({"data": Q.format(b=b)}).encode(),
                                         {"User-Agent": "ekb-drive-game/1.0"})
            raw = urllib.request.urlopen(req, timeout=200).read()
            d = json.loads(raw)
            assert "remark" not in d
            open(path, "wb").write(raw)
            print(path, len(raw) // 1024, "KB", flush=True)
            return
        except Exception as ex:
            print("retry", path, url, ex, flush=True)
            time.sleep(3)
    if depth < 2:
        my, mx = (s + n) / 2, (w + e) / 2
        for k, q in enumerate([(s, w, my, mx), (s, mx, my, e), (my, w, n, mx), (my, mx, n, e)]):
            get(*q, path[:-5] + f"_{k}.json", depth + 1)


jobs = [(S+(N-S)*j/NY, W+(E-W)*i/NX, S+(N-S)*(j+1)/NY, W+(E-W)*(i+1)/NX, f"{OUT}/t_{i}_{j}.json")
        for j in range(NY) for i in range(NX)]
with ThreadPoolExecutor(2) as pool:
    list(pool.map(lambda a: get(*a), jobs))
print("DONE", flush=True)
