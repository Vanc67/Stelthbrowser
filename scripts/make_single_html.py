#!/usr/bin/env python3
"""Один единый HTML с игрой «Бимка 31.6»: index.html + snd.bin (base64) внутри.

Никаких внешних файлов и сети: звук грузится из data-URI, шрифт Google Fonts
отваливается молча. Файл работает отовсюду: Chrome на телефоне, WebView,
file://, http:// — поэтому его можно открыть без всякого APK.

Запуск:  python3 scripts/make_single_html.py
Выход:   release/Bimka-31.6-single.html
"""
import base64
import os

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
HTML = os.path.join(ROOT, "bimka", "www", "index.html")
SND = os.path.join(ROOT, "bimka", "www", "snd.bin")
OUT = os.path.join(ROOT, "release", "Bimka-31.6-single.html")


def main():
    d = open(HTML, encoding="utf-8").read()
    snd = open(SND, "rb").read()
    b64 = base64.b64encode(snd).decode("ascii")
    print("snd.bin: %.1f МБ → base64 %.1f МБ" % (len(snd) / 1e6, len(b64) / 1e6))

    n = d.count('"snd.bin"')
    assert n >= 2, "ожидались ссылки на snd.bin в загрузчике"

    # блок с base64 (инертный <script type=text/plain>) + data-URI, вставляем
    # сразу после <title> — до любого игрового скрипта
    embed = ('<script id="snd64" type="text/plain">' + b64 + "</script>\n"
             "<script>window.SND_DATA_URI=\"data:application/octet-stream;base64,\"+"
             "document.getElementById(\"snd64\").textContent;</script>\n")
    anchor = "<title>Бимка на телефон</title>"
    assert d.count(anchor) == 1
    d = d.replace(anchor, anchor + embed, 1)

    # все ссылки на файл → data-URI (в XHR-загрузчике и fetch-фолбэке)
    d = d.replace('"snd.bin"', 'window.SND_DATA_URI')

    open(OUT, "w", encoding="utf-8").write(d)
    print("Готово:", OUT, "%.1f МБ" % (len(d) / 1e6))


if __name__ == "__main__":
    main()
