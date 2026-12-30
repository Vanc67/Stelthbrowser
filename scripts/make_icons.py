#!/usr/bin/env python3
"""Иконки игры: PWA (public/icons) + Android (android/app/src/main/res/mipmap-*).
Запуск: python3 scripts/make_icons.py   (нужен Pillow)
Рисуем зимнее такси на тёмно-синем фоне — как в установщике Windows."""
import os
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

BG = (11, 16, 32, 255)        # #0b1020
TAXI = (251, 191, 36, 255)   # #fbbf24
DARK = (18, 30, 66, 255)
GLASS = (40, 60, 100, 255)
WHEEL = (10, 10, 14, 255)


def draw_taxi(size: int) -> Image.Image:
    """Квадратная иконка size x size: сугроб, снежинки и такси."""
    s = size
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    # фон со скруглением
    r = int(s * 0.22)
    d.rounded_rectangle((0, 0, s - 1, s - 1), r, fill=BG)
    # снежинки
    for fx, fy, fr in [(0.19, 0.16, 0.035), (0.78, 0.12, 0.028), (0.5, 0.82, 0.03), (0.12, 0.78, 0.026), (0.86, 0.76, 0.03)]:
        x, y = s * fx, s * fy
        rr = s * fr
        d.ellipse((x - rr, y - rr, x + rr, y + rr), fill=(255, 255, 255, 255))
    # сугроб внизу
    d.ellipse((s * 0.05, s * 0.86, s * 0.95, s * 1.25), fill=(235, 242, 250, 255))
    # кузов
    d.rounded_rectangle((s * 0.14, s * 0.42, s * 0.86, s * 0.66), int(s * 0.09), fill=TAXI)
    # крыша + табличка такси
    d.polygon([(s * 0.28, s * 0.44), (s * 0.375, s * 0.28), (s * 0.66, s * 0.28), (s * 0.75, s * 0.44)], fill=TAXI)
    d.rounded_rectangle((s * 0.43, s * 0.20, s * 0.59, s * 0.29), int(s * 0.03), fill=TAXI)
    d.rectangle((s * 0.455, s * 0.225, s * 0.565, s * 0.265), fill=DARK)
    # стекло
    d.polygon([(s * 0.345, s * 0.44), (s * 0.405, s * 0.315), (s * 0.645, s * 0.315), (s * 0.70, s * 0.44)], fill=GLASS)
    # фары
    d.ellipse((s * 0.155, s * 0.52, s * 0.20, s * 0.57), fill=(255, 255, 220, 255))
    d.ellipse((s * 0.80, s * 0.52, s * 0.845, s * 0.57), fill=(255, 255, 220, 255))
    # колёса
    for cx in (0.27, 0.73):
        d.ellipse((s * cx - s * 0.075, s * 0.60, s * cx + s * 0.075, s * 0.75), fill=WHEEL)
        d.ellipse((s * cx - s * 0.03, s * 0.645, s * cx + s * 0.03, s * 0.705), fill=(120, 120, 130, 255))
    return im


def save(im, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    im.save(path)
    print("  ", path, im.size)


def main():
    print("PWA icons:")
    icon = draw_taxi(512)
    save(icon.resize((192, 192), Image.LANCZOS), os.path.join(ROOT, "public/icons/icon-192.png"))
    save(icon, os.path.join(ROOT, "public/icons/icon-512.png"))
    save(icon.resize((32, 32), Image.LANCZOS), os.path.join(ROOT, "public/icons/favicon.png"))
    save(icon.resize((180, 180), Image.LANCZOS), os.path.join(ROOT, "public/icons/apple-touch-icon.png"))

    res = os.path.join(ROOT, "android/app/src/main/res")
    print("Android mipmaps:")
    for name, size in [("mdpi", 48), ("hdpi", 72), ("xhdpi", 96), ("xxhdpi", 144), ("xxxhdpi", 192)]:
        im = draw_taxi(size)
        save(im, os.path.join(res, f"mipmap-{name}/ic_launcher.png"))
        save(im, os.path.join(res, f"mipmap-{name}/ic_launcher_round.png"))
    # adaptive icon foreground: содержимое в центральных 66% (безопасная зона)
    fg = Image.new("RGBA", (432, 432), (0, 0, 0, 0))
    taxi = draw_taxi(432)
    # вырезаем машину (без фона) — проще: рисуем поверх прозрачного с отступом
    fg2 = Image.new("RGBA", (432, 432), (0, 0, 0, 0))
    d = ImageDraw.Draw(fg2)
    s = 432
    d.rounded_rectangle((s * 0.14, s * 0.42, s * 0.86, s * 0.66), int(s * 0.09), fill=TAXI)
    d.polygon([(s * 0.28, s * 0.44), (s * 0.375, s * 0.28), (s * 0.66, s * 0.28), (s * 0.75, s * 0.44)], fill=TAXI)
    d.rounded_rectangle((s * 0.43, s * 0.20, s * 0.59, s * 0.29), int(s * 0.03), fill=TAXI)
    d.rectangle((s * 0.455, s * 0.225, s * 0.565, s * 0.265), fill=DARK)
    d.polygon([(s * 0.345, s * 0.44), (s * 0.405, s * 0.315), (s * 0.645, s * 0.315), (s * 0.70, s * 0.44)], fill=GLASS)
    for cx in (0.27, 0.73):
        d.ellipse((s * cx - s * 0.075, s * 0.60, s * cx + s * 0.075, s * 0.75), fill=WHEEL)
    save(fg2, os.path.join(res, "mipmap-xxxhdpi/ic_launcher_foreground.png"))
    # splash-экран (core-splashscreen) — тот же фон с машиной по центру
    splash = Image.new("RGBA", (480, 480), BG)
    sp = draw_taxi(480)
    splash.alpha_composite(sp.resize((300, 300), Image.LANCZOS), (90, 90))
    save(splash, os.path.join(res, "drawable/splash.png"))
    print("done")


if __name__ == "__main__":
    main()
