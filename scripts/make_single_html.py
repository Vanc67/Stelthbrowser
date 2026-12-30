#!/usr/bin/env python3
"""Собирает УНИВЕРСАЛЬНЫЙ одиночный HTML-файл со всей игрой: release/EkbDrive.html

Берёт собранный dist/ и упаковывает ВСЕ ресурсы (город city/*.bin, иконки,
манифест) в base64 прямо внутрь index.html + ранний shim window.fetch,
который отдаёт встроенные файлы. В результате один .html:
  - открывается двойным кликом на ПК (браузер),
  - открывается на телефоне прямо из файлового менеджера (file://) —
    fetch перехвачен, так что город грузится из самого файла,
  - не требует установки (APK/EXE не нужны).

Запуск:  python3 scripts/make_single_html.py
Выход:   release/EkbDrive.html
"""
import base64
import json
import os
import subprocess

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
DIST = os.path.join(ROOT, "dist")
OUT = os.path.join(ROOT, "release")
HTML_OUT = os.path.join(OUT, "EkbDrive.html")

MIME = {
    ".json": "application/json", ".webmanifest": "application/manifest+json",
    ".bin": "application/octet-stream", ".png": "image/png", ".jpg": "image/jpeg",
    ".ico": "image/x-icon", ".svg": "image/svg+xml", ".html": "text/html",
}

SHIM = r"""
<script>
/* === EkbDrive single-file: встроенные ресурсы + перехват fetch (работает и с file://) === */
(function () {
  var EMBED = __EMBED_JSON__;
  var origFetch = window.fetch ? window.fetch.bind(window) : null;
  function mimeFor(k) {
    var i = k.lastIndexOf(".");
    var ext = i >= 0 ? k.slice(i).toLowerCase() : "";
    return ({ ".json": "application/json", ".webmanifest": "application/manifest+json",
              ".bin": "application/octet-stream", ".png": "image/png", ".jpg": "image/jpeg",
              ".ico": "image/x-icon", ".svg": "image/svg+xml" })[ext] || "application/octet-stream";
  }
  function keyFor(url) {
    try {
      var p = new URL(url, document.baseURI).pathname.replace(/^\/+/, "");
      var segs = p.split("/");
      if (EMBED[p]) return p;
      var last = segs[segs.length - 1];
      if (EMBED[last]) return last;
      var last2 = segs.slice(-2).join("/");
      if (EMBED[last2]) return last2;
      for (var k in EMBED) if (p === k || p.endsWith("/" + k)) return k;
      return null;
    } catch (e) { return null; }
  }
  function b64ToBuf(b64) {
    var bin = atob(b64), n = bin.length, bytes = new Uint8Array(n);
    for (var i = 0; i < n; i++) bytes[i] = bin.charCodeAt(i);
    return bytes.buffer;
  }
  window.fetch = function (input, init) {
    var url = typeof input === "string" ? input : (input && input.url);
    var k = url ? keyFor(url) : null;
    if (k) {
      var buf = b64ToBuf(EMBED[k]);
      return Promise.resolve(new Response(buf, { status: 200, statusText: "OK",
        headers: { "Content-Type": mimeFor(k) } }));
    }
    if (origFetch) return origFetch(input, init);
    return Promise.reject(new Error("offline: " + url));
  };
})();
</script>
"""


def main():
    if not os.path.isdir(DIST):
        subprocess.run(["npm", "run", "build"], cwd=ROOT, check=True)
    os.makedirs(OUT, exist_ok=True)

    html = open(os.path.join(DIST, "index.html"), encoding="utf-8").read()

    # все файлы dist/, кроме самого index.html → base64-словарь
    embed = {}
    total = 0
    for base, _, files in os.walk(DIST):
        for fn in sorted(files):
            full = os.path.join(base, fn)
            rel = os.path.relpath(full, DIST).replace(os.sep, "/")
            if rel == "index.html":
                continue
            data = open(full, "rb").read()
            embed[rel] = base64.b64encode(data).decode("ascii")
            total += len(data)
    print(f"embedded {len(embed)} files, {total/1e6:.1f} MB raw")

    shim = SHIM.replace("__EMBED_JSON__", json.dumps(embed, separators=(",", ":")))

    # статичные ссылки на иконки/манифест → data: URI (на file:// они бы не грузились)
    for rel, b64 in embed.items():
        if rel.startswith("icons/") or rel.endswith(".webmanifest"):
            ext = os.path.splitext(rel)[1].lower()
            mime = MIME.get(ext, "application/octet-stream")
            html = html.replace(f'href="{rel}"', f'href="data:{mime};base64,{b64}"')

    # shim ставим в <head> — обычный script выполнится до module-бандла
    marker = "</head>"
    assert marker in html
    html = html.replace(marker, shim + "\n" + marker, 1)

    with open(HTML_OUT, "w", encoding="utf-8") as f:
        f.write(html)
    print("HTML:", HTML_OUT, f"{os.path.getsize(HTML_OUT)/1e6:.1f} MB")


if __name__ == "__main__":
    main()
