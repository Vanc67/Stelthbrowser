# -*- coding: utf-8 -*-
"""
33.0 «+1000 машин»: иномарки мира. 25 брендов x 5 моделей x 8 комплектаций = 1000 машин.
Все машины - V()-клоны архетипов движка (как в 32.0), вставка сразу после 32.0-пака.
Идемпотентно: повторный запуск - пропуск. Запуск: python3 scripts/patch_33_0.py
"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HTML = os.path.join(ROOT, "bimka", "www", "index.html")

# (lat, показ, бренд номеров idx в BRN, палитра, модели)
# модель: (lat, показ, kind, base-архетип, л.с., цена новой, год с, год по, mdl для номеров)
# kind: SED/HAT/CPE/CAB/SUV/CRS/BIG/VAN/WAG; base: zarya/nord/kochevnik/shanhai/atlas/pochta
BRANDS = [
    ("toyota", "Toyota", 2, [
        (.85, .85, .86), (.55, .07, .06), (.12, .14, .18), (.45, .50, .55), (.16, .30, .50), (.20, .40, .25)],
     [("corolla", "Corolla", "SED", "nord", 110, 900000, 1985, 2026, "COROLLA"),
      ("camry", "Camry", "SED", "nord", 150, 2600000, 1990, 2026, "CAMRY"),
      ("celica", "Celica", "CPE", "nord", 170, 1500000, 1985, 2005, "CELICA"),
      ("lc80", "Land Cruiser 80", "SUV", "kochevnik", 135, 1900000, 1990, 1997, "LC80"),
      ("lc200", "Land Cruiser 200", "BIG", "atlas", 240, 5600000, 2008, 2021, "LC200")]),
    ("nissan", "Nissan", 2, [
        (.85, .85, .85), (.10, .10, .12), (.55, .10, .10), (.20, .35, .55), (.55, .55, .60), (.85, .55, .15)],
     [("skyline", "Skyline", "CPE", "nord", 200, 2200000, 1985, 2002, "SKYLINE"),
      ("silvia", "Silvia", "CPE", "nord", 160, 1400000, 1988, 2002, "SILVIA"),
      ("almera", "Almera", "SED", "zarya", 90, 550000, 1995, 2018, "ALMERA"),
      ("patrol", "Patrol", "SUV", "kochevnik", 160, 2400000, 1990, 2016, "PATROL"),
      ("qq", "Qashqai", "CRS", "shanhai", 150, 1900000, 2007, 2026, "QQ")]),
    ("honda", "Honda", 2, [
        (.85, .85, .86), (.12, .13, .16), (.50, .08, .08), (.35, .40, .45), (.20, .35, .50)],
     [("civic", "Civic", "HAT", "nord", 110, 900000, 1987, 2026, "CIVIC"),
      ("accord", "Accord", "SED", "nord", 140, 1600000, 1989, 2026, "ACCORD"),
      ("prelude", "Prelude", "CPE", "nord", 160, 1100000, 1987, 2001, "PRELUDE"),
      ("crv", "CR-V", "CRS", "shanhai", 150, 1800000, 1997, 2026, "CR-V"),
      ("pilot", "Pilot", "BIG", "atlas", 250, 3200000, 2003, 2026, "PILOT")]),
    ("mazda", "Mazda", 2, [
        (.85, .30, .10), (.10, .10, .12), (.80, .80, .82), (.20, .25, .40), (.55, .08, .08)],
     [("m323", "323", "HAT", "zarya", 85, 400000, 1985, 2003, "323"),
      ("m6", "Mazda 6", "SED", "nord", 145, 1700000, 2002, 2026, "MAZDA6"),
      ("mx5", "MX-5", "CAB", "nord", 140, 1200000, 1989, 2026, "MX-5"),
      ("rx7", "RX-7", "CPE", "nord", 240, 1800000, 1986, 2002, "RX-7"),
      ("cx5", "CX-5", "CRS", "shanhai", 190, 2400000, 2012, 2026, "CX-5")]),
    ("mitsubishi", "Mitsubishi", 2, [
        (.85, .85, .85), (.15, .20, .40), (.50, .10, .08), (.10, .10, .12), (.25, .30, .35)],
     [("lancer", "Lancer", "SED", "zarya", 100, 700000, 1986, 2017, "LANCER"),
      ("evo", "Lancer Evolution", "SED", "nord", 280, 2500000, 1992, 2016, "EVO"),
      ("galant", "Galant", "SED", "nord", 130, 800000, 1987, 2012, "GALANT"),
      ("pajero", "Pajero", "SUV", "kochevnik", 180, 1600000, 1988, 2019, "PAJERO"),
      ("outlander", "Outlander", "CRS", "shanhai", 150, 1700000, 2003, 2026, "OUTLND")]),
    ("subaru", "Subaru", 2, [
        (.20, .35, .60), (.40, .45, .50), (.15, .15, .18), (.80, .80, .82), (.55, .12, .10)],
     [("impreza", "Impreza", "SED", "nord", 160, 1200000, 1993, 2026, "IMPREZA"),
      ("wrx", "Impreza WRX STI", "SED", "nord", 300, 2600000, 1994, 2021, "WRX"),
      ("legacy", "Legacy", "WAG", "nord", 150, 1300000, 1989, 2026, "LEGACY"),
      ("forester", "Forester", "CRS", "shanhai", 170, 1800000, 1997, 2026, "FOREST"),
      ("brz", "BRZ", "CPE", "nord", 220, 2400000, 2012, 2026, "BRZ")]),
    ("suzuki", "Suzuki", 2, [
        (.85, .50, .10), (.10, .10, .12), (.80, .80, .80), (.20, .40, .55), (.50, .15, .10)],
     [("swift", "Swift", "HAT", "zarya", 90, 600000, 1988, 2026, "SWIFT"),
      ("jimny", "Jimny", "SUV", "kochevnik", 100, 1300000, 1988, 2026, "JIMNY"),
      ("gv", "Grand Vitara", "CRS", "shanhai", 140, 1200000, 1998, 2026, "GV"),
      ("samurai", "Samurai", "SUV", "kochevnik", 65, 350000, 1985, 1998, "SAMURAI"),
      ("sx4", "SX4", "CRS", "shanhai", 120, 1000000, 2006, 2026, "SX4")]),
    ("lexus", "Lexus", 2, [
        (.85, .85, .86), (.10, .10, .12), (.50, .42, .30), (.55, .56, .60), (.40, .08, .08)],
     [("ls400", "LS400", "SED", "nord", 250, 2000000, 1990, 2000, "LS400"),
      ("gs300", "GS300", "SED", "nord", 220, 1700000, 1993, 2020, "GS300"),
      ("rx300", "RX300", "CRS", "shanhai", 200, 2200000, 1998, 2026, "RX300"),
      ("lx570", "LX570", "BIG", "atlas", 370, 6000000, 2008, 2021, "LX570"),
      ("is200", "IS200", "SED", "nord", 160, 1000000, 1999, 2013, "IS200")]),
    ("hyundai", "Hyundai", 2, [
        (.85, .85, .86), (.12, .14, .20), (.50, .10, .10), (.35, .42, .50), (.18, .30, .50)],
     [("accent", "Accent", "SED", "zarya", 100, 500000, 1995, 2026, "ACCENT"),
      ("solaris", "Solaris", "SED", "nord", 120, 900000, 2011, 2026, "SOLARIS"),
      ("elantra", "Elantra", "SED", "nord", 130, 1000000, 1992, 2026, "ELANTRA"),
      ("sonata", "Sonata", "SED", "nord", 150, 1400000, 1990, 2026, "SONATA"),
      ("santafe", "Santa Fe", "CRS", "shanhai", 180, 2000000, 2001, 2026, "SANTAFE")]),
    ("kia", "Kia", 2, [
        (.85, .85, .85), (.10, .10, .12), (.50, .08, .08), (.20, .32, .50), (.50, .53, .55)],
     [("rio", "Rio", "SED", "zarya", 110, 700000, 2000, 2026, "RIO"),
      ("ceed", "Ceed", "HAT", "nord", 130, 1100000, 2007, 2026, "CEED"),
      ("sportage", "Sportage", "CRS", "shanhai", 150, 1600000, 1995, 2026, "SPORTG"),
      ("sorento", "Sorento", "BIG", "atlas", 200, 2200000, 2003, 2026, "SORENTO"),
      ("stinger", "Stinger", "CPE", "nord", 370, 3500000, 2017, 2026, "STINGER")]),
    ("bmw", "BMW", 0, [
        (.08, .09, .11), (.85, .85, .86), (.15, .25, .50), (.60, .62, .65), (.50, .10, .08)],
     [("e30", "3 серии E30", "SED", "zarya", 150, 1200000, 1983, 1994, "E30"),
      ("e36", "3 серии E36", "SED", "zarya", 150, 900000, 1991, 2000, "E36"),
      ("e39", "5 серии E39", "SED", "nord", 200, 1100000, 1995, 2004, "E39"),
      ("x5", "X5", "BIG", "atlas", 280, 3500000, 2000, 2026, "X5"),
      ("m5", "M5", "SED", "nord", 400, 4500000, 1999, 2026, "M5")]),
    ("mercedes", "Mercedes", 0, [
        (.85, .85, .86), (.08, .09, .10), (.55, .56, .58), (.20, .30, .45), (.50, .12, .10)],
     [("w124", "W124", "SED", "zarya", 150, 1100000, 1985, 1996, "W124"),
      ("w140", "W140", "SED", "nord", 280, 1600000, 1992, 1999, "W140"),
      ("w210", "W210", "SED", "nord", 180, 800000, 1996, 2003, "W210"),
      ("gelik", "G-класс", "SUV", "kochevnik", 300, 8000000, 1990, 2026, "GELIK"),
      ("ml", "ML", "CRS", "shanhai", 230, 2200000, 1998, 2026, "ML")]),
    ("audi", "Audi", 0, [
        (.85, .85, .86), (.10, .10, .12), (.55, .57, .60), (.18, .30, .50), (.45, .10, .08)],
     [("a80", "80 B3", "SED", "zarya", 110, 500000, 1987, 1996, "80B3"),
      ("a100", "100 C4", "SED", "zarya", 140, 700000, 1991, 1997, "100C4"),
      ("a4", "A4 B5", "SED", "nord", 150, 900000, 1995, 2006, "A4B5"),
      ("a6", "A6 C5", "SED", "nord", 190, 1300000, 1997, 2011, "A6C5"),
      ("q7", "Q7", "BIG", "atlas", 340, 4500000, 2006, 2026, "Q7")]),
    ("vw", "VW", 0, [
        (.75, .76, .78), (.12, .13, .16), (.20, .32, .50), (.50, .52, .55), (.50, .12, .10)],
     [("golf", "Golf", "HAT", "zarya", 110, 800000, 1985, 2026, "GOLF"),
      ("pb3", "Passat B3", "SED", "zarya", 110, 450000, 1988, 1997, "PB3"),
      ("pb5", "Passat B5", "SED", "nord", 150, 900000, 1997, 2016, "PB5"),
      ("touareg", "Touareg", "BIG", "atlas", 300, 3800000, 2003, 2026, "TOUARG"),
      ("beetle", "Beetle", "CPE", "zarya", 90, 600000, 1998, 2019, "BEETLE")]),
    ("opel", "Opel", 0, [
        (.85, .85, .85), (.15, .18, .25), (.55, .10, .10), (.35, .40, .45), (.20, .30, .50)],
     [("kadett", "Kadett E", "HAT", "zarya", 90, 350000, 1985, 1993, "KADETT"),
      ("vectra", "Vectra A", "SED", "zarya", 110, 400000, 1988, 1996, "VECTRA"),
      ("astra", "Astra F", "HAT", "zarya", 100, 350000, 1991, 2002, "ASTRA"),
      ("omega", "Omega A", "SED", "zarya", 130, 450000, 1986, 1999, "OMEGA"),
      ("frontera", "Frontera", "SUV", "kochevnik", 130, 600000, 1991, 2004, "FRONTRA")]),
    ("porsche", "Porsche", 0, [
        (.85, .55, .10), (.08, .08, .10), (.85, .85, .86), (.50, .10, .08), (.15, .20, .45)],
     [("p964", "911 964", "CPE", "nord", 250, 4500000, 1989, 1994, "964"),
      ("p993", "911 993", "CPE", "nord", 272, 5500000, 1994, 1998, "993"),
      ("cayenne", "Cayenne", "BIG", "atlas", 340, 4000000, 2003, 2026, "CAYNN"),
      ("macan", "Macan", "CRS", "shanhai", 250, 3500000, 2014, 2026, "MACAN"),
      ("p944", "944", "CPE", "zarya", 220, 900000, 1985, 1991, "944")]),
    ("skoda", "Škoda", 1, [
        (.50, .55, .60), (.15, .18, .25), (.85, .85, .85), (.30, .35, .45), (.50, .15, .10)],
     [("felicia", "Felicia", "HAT", "zarya", 70, 250000, 1994, 2001, "FELICIA"),
      ("okttr", "Octavia Tour", "SED", "zarya", 100, 500000, 1997, 2010, "OKT-T"),
      ("okta5", "Octavia A5", "SED", "nord", 140, 900000, 2004, 2020, "OKT-A5"),
      ("fabia", "Fabia", "HAT", "zarya", 90, 450000, 1999, 2026, "FABIA"),
      ("superb", "Superb", "SED", "nord", 180, 1400000, 2002, 2026, "SUPERB")]),
    ("peugeot", "Peugeot", 3, [
        (.85, .85, .85), (.10, .10, .12), (.50, .15, .10), (.20, .30, .50), (.45, .50, .55)],
     [("p205", "205", "HAT", "zarya", 80, 300000, 1984, 1998, "205"),
      ("p406", "406", "SED", "zarya", 120, 350000, 1995, 2004, "406"),
      ("p206", "206", "HAT", "zarya", 90, 300000, 1998, 2012, "206"),
      ("p307", "307", "HAT", "zarya", 110, 350000, 2001, 2008, "307"),
      ("partner", "Partner", "VAN", "pochta", 90, 700000, 1996, 2026, "PARTNR")]),
    ("renault", "Renault", 3, [
        (.80, .82, .84), (.10, .10, .12), (.45, .12, .10), (.20, .30, .45), (.85, .60, .15)],
     [("logan", "Logan", "SED", "zarya", 90, 550000, 2004, 2026, "LOGAN"),
      ("clio", "Clio", "HAT", "zarya", 90, 400000, 1991, 2026, "CLIO"),
      ("megane", "Megane", "HAT", "zarya", 110, 450000, 1995, 2026, "MEGANE"),
      ("duster", "Duster", "CRS", "shanhai", 120, 900000, 2010, 2026, "DUSTER"),
      ("trafic", "Trafic", "VAN", "pochta", 120, 900000, 1998, 2026, "TRAFIC")]),
    ("citroen", "Citroën", 3, [
        (.85, .85, .86), (.12, .14, .18), (.45, .15, .10), (.20, .32, .50), (.50, .52, .55)],
     [("zx", "ZX", "HAT", "zarya", 90, 250000, 1991, 1998, "ZX"),
      ("xsara", "Xsara", "HAT", "zarya", 100, 250000, 1997, 2006, "XSARA"),
      ("c4", "C4", "HAT", "nord", 120, 700000, 2004, 2026, "C4"),
      ("berlingo", "Berlingo", "VAN", "pochta", 90, 650000, 1996, 2026, "BERLINGO"),
      ("c5", "C5", "SED", "nord", 140, 800000, 2001, 2017, "C5")]),
    ("fiat", "Fiat", 3, [
        (.85, .85, .80), (.10, .10, .12), (.50, .12, .08), (.20, .30, .45), (.80, .45, .10)],
     [("uno", "Uno", "HAT", "zarya", 70, 200000, 1985, 1995, "UNO"),
      ("punto", "Punto", "HAT", "zarya", 80, 250000, 1993, 2018, "PUNTO"),
      ("palio", "Palio", "HAT", "zarya", 85, 250000, 1996, 2017, "PALIO"),
      ("marea", "Marea", "SED", "zarya", 110, 200000, 1996, 2007, "MAREA"),
      ("ducato", "Ducato", "VAN", "pochta", 130, 1100000, 1994, 2026, "DUCATO")]),
    ("alfa", "Alfa Romeo", 3, [
        (.55, .08, .06), (.85, .85, .85), (.10, .10, .12), (.20, .25, .40), (.40, .42, .45)],
     [("a75", "75", "SED", "zarya", 150, 700000, 1985, 1992, "ALFA75"),
      ("ar145", "145", "HAT", "zarya", 100, 300000, 1994, 2001, "AR145"),
      ("ar156", "156", "SED", "nord", 150, 500000, 1997, 2007, "AR156"),
      ("ar166", "166", "SED", "nord", 220, 600000, 1998, 2007, "AR166"),
      ("gtv", "GTV", "CPE", "zarya", 190, 600000, 1995, 2005, "GTV")]),
    ("volvo", "Volvo", 3, [
        (.45, .48, .52), (.10, .10, .12), (.75, .76, .78), (.20, .30, .40), (.40, .10, .08)],
     [("v240", "240", "SED", "zarya", 110, 450000, 1985, 1993, "240"),
      ("v940", "940", "SED", "zarya", 120, 400000, 1990, 1998, "940"),
      ("v850", "850", "SED", "zarya", 150, 400000, 1991, 1997, "850"),
      ("s70", "S70", "SED", "zarya", 150, 400000, 1997, 2000, "S70"),
      ("xc90", "XC90", "BIG", "atlas", 200, 2200000, 2002, 2026, "XC90")]),
    ("ford", "Ford", 5, [
        (.50, .12, .10), (.85, .85, .86), (.10, .10, .12), (.20, .30, .50), (.50, .52, .55)],
     [("escort", "Escort", "HAT", "zarya", 90, 250000, 1986, 2000, "ESCORT"),
      ("focus", "Focus 1", "HAT", "zarya", 100, 400000, 1998, 2008, "FOCUS"),
      ("mondeo", "Mondeo", "SED", "zarya", 120, 400000, 1993, 2026, "MONDEO"),
      ("explorer", "Explorer", "BIG", "atlas", 210, 1800000, 1995, 2026, "EXPLR"),
      ("mustang", "Mustang", "CPE", "nord", 310, 3500000, 1987, 2026, "MUSTANG")]),
    ("chevrolet", "Chevrolet", 5, [
        (.50, .10, .08), (.85, .85, .86), (.10, .10, .12), (.20, .32, .50), (.45, .48, .50)],
     [("lacetti", "Lacetti", "SED", "zarya", 110, 450000, 2004, 2017, "LACETT"),
      ("aveo", "Aveo", "SED", "zarya", 90, 350000, 2003, 2020, "AVEO"),
      ("camaro", "Camaro", "CPE", "nord", 400, 4500000, 1987, 2026, "CAMARO"),
      ("tahoe", "Tahoe", "BIG", "atlas", 300, 2800000, 1995, 2026, "TAHOE"),
      ("captiva", "Captiva", "CRS", "shanhai", 170, 1200000, 2006, 2020, "CAPTIVA")]),
]

KIND = {"SED": "Седан", "HAT": "Хэтчбек", "CPE": "Купе", "CAB": "Кабриолет",
        "SUV": "Внедорожник", "CRS": "Кроссовер", "BIG": "Внедорожник",
        "VAN": "Фургон", "WAG": "Универсал"}
TRIMS = {
    "SED": ["1.6 MT", "1.8 AT", "2.0 MT", "1.6 AT", "2.0 AT", "Turbo", "Дизель", "GT"],
    "HAT": ["1.4 MT", "1.6 MT", "1.6 AT", "2.0 GTI", "Дизель", "GT", "Sport", "Классик"],
    "CPE": ["2.0 MT", "Turbo", "GT", "Sport", "RS", "Кубок", "Классик", "Turbo S"],
    "CAB": ["1.8 MT", "2.0 AT", "Turbo", "Классик", "Sport", "GT", "Дизель", "2.0 MT"],
    "SUV": ["Карбюратор", "Дизель", "4x4", "4x4 Дизель", "Турбодизель", "Экспедиция", "Охотник", "Классик"],
    "CRS": ["2.0 AT", "1.6 AT", "4WD", "Дизель", "Turbo", "GT Line", "Панорама", "7 мест"],
    "BIG": ["4.5 AT", "4WD", "Дизель", "Luxury", "Turbo", "Black Edition", "Панорама", "7 мест"],
    "VAN": ["Грузовой", "Пассажирский", "Дизель", "Турбодизель", "Рефрижератор", "Цельнометал.", "Комби", "4x4"],
    "WAG": ["2.0 MT", "2.0 AT", "Turbo", "Дизель", "4WD", "GT", "Классик", "Sport"],
}
SPORT = ("Turbo", "GT", "RS", "Sport", "GTI")
DIESEL = ("Дизель", "Турбодизель", "Карбюратор")
AWD = ("4x4", "4WD")


def cars33():
    out = []  # (base, id, name, kind, paint, price, pw, top, br, mdl, retro)
    for blat, bru, br, pal, models in BRANDS:
        for mi, (mlat, mname, kc, base, pw, price, y0, y1, mdl) in enumerate(models):
            trims = TRIMS[kc]
            span = max(1, y1 - y0)
            for vi in range(8):
                year = y0 + int(round(span * vi / 7.0))
                trim = trims[(mi + vi) % len(trims)]
                d = 0.0
                sporty = False
                for k in SPORT:
                    if k in trim:
                        d += 0.35
                        sporty = True
                        break
                for k in DIESEL:
                    if k in trim:
                        d -= 0.12
                        break
                for k in AWD:
                    if k in trim:
                        d += 0.05
                        break
                pwv = max(40, int(round(pw * (1 + d))))
                topv = min(265, max(90, int(round(90 + pwv * 0.30)) + (8 if sporty else 0)))
                pricev = max(60000, int(round(price * (0.30 + 0.70 * vi / 7.0) / 5000.0)) * 5000)
                paint = pal[(mi * 3 + vi) % len(pal)]
                out.append((base, "%s_%s_%d" % (blat, mlat, vi),
                            "%s %s %s %d" % (bru, mname, trim, year), KIND[kc],
                            paint, pricev, pwv, topv, br, mdl, 1 if year <= 1995 else 0))
    return out


def build_pack():
    cars = cars33()
    assert len(cars) == 1000, len(cars)
    ids, names = set(), set()
    for c in cars:
        assert c[1] not in ids, c[1]
        ids.add(c[1])
        assert c[2] not in names, c[2]
        names.add(c[2])
        assert 40 <= c[6] <= 700 and 90 <= c[7] <= 265 and c[5] >= 60000
    lines = [
        ';(function(){try{',
        'if(window.EKB33)return;',
        'var V=function(b,o){var s=CARS.find(function(c){return c.id==b})||CARS.find(function(c){return c.id=="zarya"});if(!s)return;',
        'var c=Object.assign({},s,o);c.g=Object.assign({},s.g,o.g||{});CARS.push(c)};',
    ]
    for (base, cid, name, kind, paint, price, pw, top, br, mdl, retro) in cars:
        extra = ',retro:1' if retro else ''
        lines.append('V("%s",{id:"%s",name:"%s",kind:"%s",paint:[%.3f,%.3f,%.3f],price:%d,pw:%d,hp:%d,top:%d,br:%d,mdl:"%s"%s});'
                     % (base, cid, name, kind, paint[0], paint[1], paint[2], price, pw, pw, top, br, mdl, extra))
    lines += [
        'window.EKB33={count:CARS.length};',
        'window.EKB32={count:CARS.length};',
        '}catch(e){try{console.warn("EKB33 cars",e)}catch(_){}}})();',
        '',
    ]
    return "\n".join(lines)


def rep(d, old, new, what):
    n = d.count(old)
    assert n == 1, "якорь '%s' встречается %d раз" % (what, n)
    return d.replace(old, new, 1)


def main():
    d = open(HTML, encoding="utf-8").read()
    if "window.EKB33" in d:
        print("33.0 уже применён — пропуск")
        return
    # 1. версии на экранах/кнопках
    d = rep(d, "<b>Бимка на телефон <em>32.0</em></b>",
            "<b>Бимка на телефон <em>33.0</em></b>", "версия на загрузке")
    d = rep(d, "<i>32.0 ВАЗ · 50 МАШИН · КАРЬЕРА</i>",
            "<i>33.0 · +1000 МАШИН · КАРЬЕРА</i>", "версия в меню")
    d = rep(d, 'btn.textContent="32.0"', 'btn.textContent="33.0"', "кнопка версии")
    d = rep(d, 'v:"32.0"', 'v:"33.0"', "версия мода")
    d = rep(d, "\\u0411\\u0438\\u043C\\u043A\\u0430 32.0 \\xB7",
            "\\u0411\\u0438\\u043C\\u043A\\u0430 33.0 \\xB7", "заголовок панели (эскейпы)")
    d = rep(d, "<b>Карьера 32.0</b>", "<b>Карьера 33.0</b>", "тайл меню")
    # 2. пак 1000 машин — сразу после 32.0-пака (все архетипы уже есть)
    anchor = '}catch(e){try{console.warn("EKB32 cars",e)}catch(_){}}})();'
    n = d.count(anchor)
    assert n == 1, "якорь 32.0-пака: %d" % n
    d = d.replace(anchor, anchor + "\n\n" + build_pack(), 1)
    open(HTML, "w", encoding="utf-8").write(d)
    print("33.0: +1000 машин (25 брендов x 5 моделей x 8 комплектаций), всего 1187 (137+50+1000)")


if __name__ == "__main__":
    main()
