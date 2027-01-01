#!/usr/bin/env python3
"""Совместимость 31.6 со старыми Android WebView (чёрный экран вместо игры).

Делает три вещи (идемпотентно):
  1. Экран диагностики: если игровой скрипт не поднялся (window.EKB31 не
     появился за 30 c) — вместо чёрного экрана выводится видимое сообщение
     с версией WebView и накопленными JS-ошибками.
  2. snd.bin грузится через XHR (работает и на http, и на file:// в WebView),
     с откатом на fetch — иначе в file://-обвязке звуков нет.
  3. Весь JS транспилируется esbuild'ом в es2016: async/await, optional
     chaining, class fields и пр. даунгрейдятся под старые WebView.

Запуск: python3 scripts/compat_31_6.py
"""
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
HTML = os.path.join(ROOT, "bimka", "www", "index.html")
ESBUILD = os.path.join(ROOT, "node_modules", ".bin", "esbuild")

BOOT = """<script id="ekb31boot">
window.__ekbE=[];window.addEventListener("error",function(e){var m=(e&&e.message)?e.message:String(e);try{window.__ekbE.push(m+(e&&e.lineno?" @"+e.lineno+":"+e.colno:""))}catch(_){window.__ekbE.push(m)}},true);
setTimeout(function(){try{if(window.EKB31)return;var b=document.getElementById("ekb31fatal");if(b)return;
b=document.createElement("div");b.id="ekb31fatal";
b.style.cssText="position:fixed;inset:0;z-index:2147483000;background:#0b0f17;color:#e8eef8;padding:22px;font:15px/1.5 system-ui;overflow:auto";
var wv=(navigator.userAgent.match(/Chrome\\/(\\S+)/)||[])[1]||"неизвестна";
var errs=window.__ekbE.slice(0,6).join("\\n")||"ошибок не зафиксировано — вероятно, очень старый WebView (нужен Chrome 61+ / Android System WebView, обнови его в Play Маркете)";
b.innerHTML="<b style='color:#ff8a1e;font-size:18px'>Игра не смогла запуститься на этом устройстве</b><br><br>"+
"Версия WebView (Chrome): <b>"+wv+"</b><br>Чтобы починить, пришли разработчику текст ниже:<br><br>"+
"<div style='background:#131a26;border:1px solid #2a3850;border-radius:10px;padding:12px;white-space:pre-wrap;-webkit-user-select:text;user-select:text;font-size:13px'>"+errs+"</div>"+
"<br><button id='ekb31w8' style='background:#17233a;color:#fff;border:1px solid #2a3850;border-radius:10px;padding:10px 14px;font:600 14px system-ui'>Подождать ещё (загрузка может идти до минуты)</button>";
document.body.appendChild(b);
document.getElementById("ekb31w8").onclick=function(){b.remove();setTimeout(arguments.callee,30000)};
}catch(e){}},30000);
</script>"""

SND_OLD = ('window.SND_BIN_P=fetch("snd.bin").then(function(r){return r.arrayBuffer()})'
           '.then(function(b){window.SND_BIN=b}).catch(function(e){console.warn("snd.bin",e)})')
SND_NEW = ('window.SND_BIN_P=new Promise(function(res,rej){try{var x=new XMLHttpRequest;'
           'x.open("GET","snd.bin",true);x.responseType="arraybuffer";'
           'x.onloadend=function(){x.response&&x.response.byteLength>1000?res(x.response):rej(0)};'
           'x.onerror=function(){rej(0)};x.send()}catch(e){rej(e)}})'
           '.then(function(b){window.SND_BIN=b})'
           '.catch(function(e){return fetch("snd.bin").then(function(r){return r.arrayBuffer()})'
           '.then(function(b){window.SND_BIN=b}).catch(function(e2){console.warn("snd.bin",e,e2)})})')


def transpile(js: str, what: str) -> str:
    p = subprocess.run([ESBUILD, "--target=es2016", "--minify-whitespace",
                        "--legal-comments=none", "--loader=js"],
                       input=js.encode(), capture_output=True, check=True)
    out = p.stdout.decode("utf-8")
    print("  esbuild %s: %.1f КБ → %.1f КБ" % (what, len(js) / 1e3, len(out) / 1e3))
    return out


def main():
    d = open(HTML, encoding="utf-8").read()
    changed = False

    # 1. экран диагностики — самым первым скриптом
    if "ekb31boot" not in d:
        anchor = "<meta charset=\"utf-8\">"
        assert d.count(anchor) == 1
        d = d.replace(anchor, anchor + "\n" + BOOT, 1)
        changed = True
        print("1. экран диагностики добавлен")

    # 2. XHR-загрузчик snd.bin
    if SND_OLD in d:
        d = d.replace(SND_OLD, SND_NEW, 1)
        changed = True
        print("2. snd.bin → XHR+fetch")
    elif SND_NEW in d or ("XMLHttpRequest" in d and "snd.bin" in d):
        print("2. snd.bin уже XHR (в т.ч. после транспиляции)")
    else:
        sys.exit("не нашёл SND_BIN_P — стоп")

    # 3. транспиляция es2016 всех inline-скриптов
    if "/*e31c*/" not in d:
        parts = []
        pos = 0
        for m in re.finditer(r"<script>(.*?)</script>", d, re.S):
            parts.append((m.start(), m.end(), m.group(1)))
        assert parts, "нет скриптов"
        out, prev = [], 0
        for a, b, code in parts:
            out.append(d[prev:a])
            tag = "<script>/*e31c*/" + transpile(code, "@%d" % a) + "</script>"
            out.append(tag)
            prev = b
        out.append(d[prev:])
        d = "".join(out)
        changed = True
        print("3. JS транспилирован в es2016 (%d скриптов)" % len(parts))

    # 4. ВЫРЕЗАТЬ «поворотный» скрипт: при портретных размерах WebView он делает
    #    document.write('</head><body>...<plaintext ...>') — тег <plaintext> превращает
    #    весь остаток документа в текст («html код на весь экран» на части устройств).
    #    Обвязка сама ставит sensorLandscape — скрипт не нужен вовсе.
    if "<plaintext" in d or "d.write(" in d:
        i = d.find("<script>/*e31c*/(function(){try{var L=location")
        assert i >= 0, "ротатор не найден"
        j = d.find("</script>", i)
        assert j > i, "конец ротатора не найден"
        d = d[:i] + "<!-- ekbuild: rotator removed (portrait hack, plaintext poison) -->" + d[j + len("</script>"):]
        changed = True
        print("4. поворотный скрипт (document.write+plaintext) вырезан")
    else:
        print("4. ротатор уже вырезан")

    if changed:
        open(HTML, "w", encoding="utf-8").write(d)
        print("index.html: %.1f МБ" % (len(d) / 1e6))
    else:
        print("всё уже применено — пропуск")


if __name__ == "__main__":
    main()
