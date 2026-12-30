import { useCallback, useEffect, useRef, useState } from "react";
import { Capacitor } from "@capacitor/core";
import { App as CapApp } from "@capacitor/app";
import { SplashScreen } from "@capacitor/splash-screen";
import { StatusBar, Style } from "@capacitor/status-bar";
import { Keyboard, KeyboardResize } from "@capacitor/keyboard";
import { Game, Hud, Settings, DISTRICTS } from "./game/game";
import { SPECS } from "./game/vehicles";
import { clamp } from "./game/util";
import BigMap from "./ui/BigMap";

/** Сенсорный экран (телефон/планшет): показываем экранное управление. */
export const IS_TOUCH =
  typeof window !== "undefined" &&
  (window.matchMedia?.("(pointer: coarse)").matches ||
    ("ontouchstart" in window && window.matchMedia?.("(hover: none)").matches));

// На телефоне по умолчанию средняя графика — чтобы не тормозило
const DEFAULTS: Settings = { quality: IS_TOUCH ? 1 : 2, auto: true, tod: 11.5, cycle: true, weather: 1, car: 0, color: 0 };
const load = (): Settings => {
  try { return { ...DEFAULTS, ...JSON.parse(localStorage.getItem("ekb-drive") || "{}") }; } catch { return { ...DEFAULTS }; }
};
const hex = (c: number) => "#" + c.toString(16).padStart(6, "0");

function Chip({ on, children, onClick }: { on: boolean; children: React.ReactNode; onClick: () => void }) {
  return (
    <button onClick={(e) => { onClick(); e.currentTarget.blur(); }} className={`rounded-lg px-3 py-1.5 text-sm font-semibold transition ${on ? "bg-amber-400 text-slate-900" : "bg-white/10 text-white hover:bg-white/20"}`}>
      {children}
    </button>
  );
}

export default function App() {
  const canvas = useRef<HTMLCanvasElement>(null);
  const nav = useRef<HTMLCanvasElement>(null);
  const game = useRef<Game | null>(null);
  const [settings, setSettings] = useState<Settings>(load);
  const [hud, setHud] = useState<Hud | null>(null);
  const [menu, setMenu] = useState(true);
  const [started, setStarted] = useState(false);
  const [map, setMap] = useState(false);
  const [status, setStatus] = useState("Запуск…");
  const [error, setError] = useState("");
  const [volume, setVolume] = useState(0.5);
  const [sfx, setSfx] = useState(0.7);
  const [help, setHelp] = useState(true);

  useEffect(() => {
    let g: Game;
    try {
      g = new Game(canvas.current!, nav.current!, { ...load() }, setHud);
    } catch (e) {
      setError("Не удалось включить 3D-графику (WebGL 2). Обновите драйвер видеокарты или браузер. " + String(e));
      return;
    }
    game.current = g;
    (window as unknown as { game: Game }).game = g;
    // --- нативный режим (Android APK / iOS): игра на весь экран, без системных панелей
    let backHandle: Promise<{ remove: () => void }> | null = null;
    if (Capacitor.isNativePlatform()) {
      StatusBar.hide().catch(() => {});
      StatusBar.setStyle({ style: Style.Dark }).catch(() => {});
      StatusBar.setOverlaysWebView({ overlay: true }).catch(() => {});
      Keyboard.setResizeMode({ mode: KeyboardResize.Body }).catch(() => {});
      Keyboard.setAccessoryBarVisible({ isVisible: false }).catch(() => {});
      // аппаратная "назад" = Esc (закрыть карту / меню)
      backHandle = CapApp.addListener("backButton", () =>
        window.dispatchEvent(new KeyboardEvent("keydown", { code: "Escape", bubbles: true })));
    }
    // на телефоне запрещаем контекстное меню по долгому тапу и iOS-жесты
    const noMenu = (e: Event) => e.preventDefault();
    document.addEventListener("contextmenu", noMenu);
    document.addEventListener("gesturestart", noMenu);
    g.init(setStatus).catch((e) => { console.error(e); setError("Не удалось загрузить карту города: " + String(e)); });
    return () => {
      g.dispose();
      document.removeEventListener("contextmenu", noMenu);
      document.removeEventListener("gesturestart", noMenu);
      backHandle?.then((h) => h.remove());
    };
  }, []);

  const ready = hud && hud.loading >= 1;
  useEffect(() => {
    if (ready && Capacitor.isNativePlatform()) SplashScreen.hide().catch(() => {});
  }, [ready]);

  const change = useCallback((p: Partial<Settings>) => {
    setSettings((s) => {
      const n = { ...s, ...p };
      localStorage.setItem("ekb-drive", JSON.stringify(n));
      return n;
    });
    const g = game.current;
    if (!g?.net) return;
    const color = p.color ?? (p.car !== undefined ? 0 : g.settings.color);
    Object.assign(g.settings, p);
    if (p.car !== undefined || p.color !== undefined) g.setCar(p.car ?? g.settings.car, color);
    if (p.quality !== undefined) g.applyQuality(p.quality);
  }, []);

  const play = useCallback(() => {
    const g = game.current;
    if (!g?.net) return;
    g.sound.start();
    g.paused = false;
    setMenu(false);
    if (!started) { setStarted(true); g.sound.toggleRadio(true); g.toast(IS_TOUCH ? "⇄ слева — руль · справа ГАЗ/ТОРМОЗ/РУЧНИК · 📢 — сигнал · потяни по экрану — осмотреться" : "T — взять заказ такси · M — карта города · C — камера"); setTimeout(() => setHelp(false), 20000); }
  }, [started]);

  useEffect(() => {
    const key = (e: KeyboardEvent) => {
      const g = game.current;
      if (!g || !started) return;
      if (e.code === "Escape") {
        if (map) { setMap(false); g.paused = false; return; }
        setMenu((m) => { g.paused = !m; g.keys.clear(); return !m; });
      }
      if (e.code === "KeyM" && !menu) setMap((m) => { g.paused = !m; g.keys.clear(); return !m; });
    };
    window.addEventListener("keydown", key);
    return () => window.removeEventListener("keydown", key);
  }, [started, map, menu]);

  const closeMap = () => { setMap(false); if (game.current) game.current.paused = false; };
  const car = SPECS[settings.car];
  const g = game.current;
  const touch = (code: string) => ({
    onPointerDown: () => g?.touch.add(code), onPointerUp: () => g?.touch.delete(code), onPointerLeave: () => g?.touch.delete(code), onPointerCancel: () => g?.touch.delete(code),
  });

  // --- аналоговый руль (сенсорный слайдер слева внизу) ---
  const steerRef = useRef<HTMLDivElement>(null);
  const [steer, setSteer] = useState(0);
  const steerTo = (clientX: number) => {
    const el = steerRef.current;
    if (!el) return;
    const r = el.getBoundingClientRect();
    const v = clamp(((clientX - r.left) / r.width) * 2 - 1, -1, 1);
    setSteer(v);
    if (game.current) game.current.steerAxis = v;
  };
  const steerReset = () => { setSteer(0); if (game.current) game.current.steerAxis = 0; };
  const steerSlider = (
    <div
      ref={steerRef}
      className="relative h-14 w-44 touch-none rounded-full border border-white/25 bg-white/10 sm:w-56"
      onPointerDown={(e) => { e.currentTarget.setPointerCapture(e.pointerId); steerTo(e.clientX); }}
      onPointerMove={(e) => { if (e.currentTarget.hasPointerCapture(e.pointerId)) steerTo(e.clientX); }}
      onPointerUp={(e) => { steerReset(); e.currentTarget.releasePointerCapture(e.pointerId); }}
      onPointerCancel={steerReset}
      aria-label="Руль"
    >
      <div className="absolute inset-y-2 left-3 right-3 rounded-full bg-white/10" />
      <div
        className="absolute top-1/2 flex h-11 w-11 -translate-x-1/2 -translate-y-1/2 items-center justify-center rounded-full bg-amber-400 text-xs font-black text-slate-900 shadow-lg shadow-black/50"
        style={{ left: `${((steer + 1) / 2) * 100}%` }}
      >
        ⇄
      </div>
    </div>
  );

  return (
    <div className="relative h-screen w-screen overflow-hidden text-white">
      <canvas ref={canvas} className="absolute inset-0 h-full w-full" />

      {/* навигатор (этот же холст виден на экране в машине) */}
      <div className={`absolute bottom-3 left-3 safe-left overflow-hidden rounded-2xl border border-white/20 shadow-2xl ${menu || map ? "invisible" : ""}`}>
        <canvas ref={nav} width={512} height={320} className={`block ${IS_TOUCH ? "h-20 w-32" : "h-28 w-44 sm:h-48 sm:w-[308px]"}`} />
      </div>

      {!menu && !map && hud && (
        <>
          <div className="safe-top safe-left pointer-events-none absolute left-3 top-3 rounded-2xl bg-black/55 px-4 py-2 backdrop-blur-sm">
            <div className="text-lg font-bold leading-tight sm:text-2xl">{hud.street || "Екатеринбург"}</div>
            <div className="text-xs text-sky-200 sm:text-sm">{hud.district} · Екатеринбург · {hud.clock} · −8 °C</div>
          </div>

          <div className="safe-top safe-right absolute right-3 top-3 w-44 rounded-2xl bg-black/55 p-3 text-sm backdrop-blur-sm sm:w-60">
            <div className="flex items-center justify-between gap-2">
              <div className="min-w-0">
                <div className="truncate font-bold">📻 {hud.station}</div>
                <div className={`text-xs ${hud.radio === "в эфире" ? "text-emerald-300" : "text-slate-300"}`}>{hud.radio}</div>
              </div>
              <button onClick={(e) => { g?.sound.toggleRadio(); e.currentTarget.blur(); }} className="rounded-lg bg-amber-400 px-2.5 py-1 font-bold text-slate-900">
                {hud.radio === "выключено" ? "▶" : "■"}
              </button>
            </div>
            <label className="mt-2 flex items-center gap-2 text-xs">🔊
              <input type="range" min={0} max={1} step={0.02} value={volume} aria-label="Громкость радио" className="w-full"
                onChange={(e) => { setVolume(+e.target.value); g?.sound.setVolume(+e.target.value); }} onPointerUp={(e) => e.currentTarget.blur()} />
            </label>
            <div className="mt-1 flex justify-between text-xs text-slate-300"><span>{hud.money} ₽ · {hud.rides} поездок</span><span>{hud.fps} FPS</span></div>
          </div>

          {(hud.mission || hud.toast) && (
            <div className={`pointer-events-none absolute left-1/2 w-[min(92vw,560px)] -translate-x-1/2 space-y-2 text-center sm:w-[min(40vw,560px)] ${IS_TOUCH ? "top-28" : "top-24 sm:top-4"}`}>
              {hud.mission && <div className="rounded-xl bg-amber-400 px-4 py-2 font-bold text-slate-900 shadow-lg">🚕 {hud.mission}{hud.dist > 0 && ` · ${hud.dist} м`}</div>}
              {hud.toast && <div className="rounded-xl bg-black/70 px-4 py-2 text-sm">{hud.toast}</div>}
            </div>
          )}

          <div className="safe-bottom safe-right pointer-events-none absolute bottom-3 right-3 rounded-2xl bg-black/55 px-5 py-3 text-right backdrop-blur-sm">
            <div className="text-4xl font-black tabular-nums leading-none sm:text-6xl">{hud.speed}</div>
            <div className="text-xs text-slate-300">км/ч · передача <b className="text-amber-300">{hud.gear}</b></div>
            <div className="text-xs text-slate-400">{car.name} · {hud.view}</div>
          </div>

          <div className={`flex gap-2 ${IS_TOUCH ? "absolute left-1/2 top-3 max-w-[56vw] -translate-x-1/2 flex-row flex-wrap justify-center" : "absolute bottom-32 right-3 flex-col items-end sm:bottom-36"}`}>
            <Chip on={false} onClick={() => { if (g) g.view = (g.view + 1) % 4; }}>🎥 Камера (C)</Chip>
            <Chip on={!!hud.mission} onClick={() => g?.toggleTaxi()}>🚕 Такси (T)</Chip>
            <Chip on={false} onClick={() => { setMap(true); if (g) g.paused = true; }}>🗺️ Карта (M)</Chip>
            <Chip on={false} onClick={() => { setMenu(true); if (g) g.paused = true; }}>☰ Меню (Esc)</Chip>
          </div>

          {help && !IS_TOUCH && (
            <div className="pointer-events-none absolute bottom-3 left-1/2 hidden -translate-x-1/2 rounded-xl bg-black/55 px-4 py-2 text-xs lg:block">
              WASD — ехать · Пробел — ручник/дрифт · H — сигнал · R — на дорогу · E — радио · мышь — осмотреться
            </div>
          )}

          {/* экранное управление на телефоне */}
          {IS_TOUCH && (
            <>
              <div className="absolute bottom-24 left-3 safe-left flex flex-col items-start gap-2">
                {steerSlider}
                <div className="flex gap-2">
                  <button {...touch("KeyA")} className="h-14 w-14 rounded-full border border-white/20 bg-white/20 text-xl shadow-lg shadow-black/30">◀</button>
                  <button {...touch("KeyD")} className="h-14 w-14 rounded-full border border-white/20 bg-white/20 text-xl shadow-lg shadow-black/30">▶</button>
                </div>
              </div>
              <div className="absolute bottom-28 right-3 safe-right flex flex-col items-end gap-2">
                <button {...touch("KeyW")} className="h-20 w-20 rounded-full border border-emerald-200/40 bg-emerald-500/70 text-lg font-black shadow-lg shadow-black/40">ГАЗ</button>
                <div className="flex items-center gap-2">
                  <button {...touch("Space")} className="h-12 w-16 rounded-full border border-white/20 bg-white/25 text-[11px] font-bold shadow-lg shadow-black/30">РУЧНИК</button>
                  <button {...touch("KeyS")} className="h-16 w-16 rounded-full border border-red-200/40 bg-red-500/70 text-sm font-black shadow-lg shadow-black/40">ТОРМОЗ</button>
                  <button onPointerDown={() => g?.sound.horn()} className="h-12 w-12 rounded-full border border-white/20 bg-white/20 text-lg shadow-lg shadow-black/30">📢</button>
                </div>
              </div>
            </>
          )}
        </>
      )}

      {!menu && !map && hud && hud.loading < 1 && (
        <div className="absolute inset-0 flex items-center justify-center bg-slate-950/80 text-xl font-bold">Строю район… {Math.round(hud.loading * 100)}%</div>
      )}

      {map && g && <BigMap game={g} onClose={closeMap} />}

      {menu && (
        <div className="absolute inset-0 z-20 overflow-y-auto bg-gradient-to-r from-slate-950/95 via-slate-950/75 to-slate-950/20">
          <div className="max-w-xl space-y-5 p-5 sm:p-8">
            <div>
              <div className="text-sm font-bold uppercase tracking-[0.3em] text-amber-300">Зима · Новый год</div>
              <h1 className="text-4xl font-black leading-none sm:text-5xl">ЕКАТЕРИНБУРГ<br />ЗА РУЛЁМ</h1>
              <p className="mt-2 text-sm text-slate-300">Весь город 1:1 по картам OpenStreetMap и реальному рельефу. Такси, радио и самоед на пассажирском.</p>
            </div>

            {error ? (
              <div className="rounded-xl bg-red-600 p-4">{error}</div>
            ) : (
              <button disabled={!g?.net} onClick={play} className="w-full rounded-2xl bg-amber-400 py-4 text-xl font-black text-slate-900 transition hover:bg-amber-300 disabled:opacity-50">
                {!ready && !started ? (hud ? `Строю район… ${Math.round(hud.loading * 100)}%` : status) : started ? "Продолжить" : "▶ ПОЕХАЛИ"}
              </button>
            )}

            <div>
              <div className="mb-2 text-xs font-bold uppercase text-slate-400">Машина</div>
              <div className="flex flex-wrap gap-2">
                {SPECS.map((s, i) => <Chip key={s.id} on={settings.car === i} onClick={() => change({ car: i, color: 0 })}>{s.name}</Chip>)}
              </div>
              <div className="mt-2 flex items-center gap-2">
                {car.colors.map((c, i) => (
                  <button key={c} aria-label={`Цвет ${i + 1}`} onClick={() => change({ color: i })} style={{ background: hex(c) }} className={`h-8 w-8 rounded-full border-2 ${settings.color === i ? "border-amber-300" : "border-white/30"}`} />
                ))}
                <span className="ml-2 text-xs text-slate-400">{car.desc}</span>
              </div>
            </div>

            <div>
              <div className="mb-2 text-xs font-bold uppercase text-slate-400">Район старта</div>
              <select className="w-full rounded-lg bg-slate-800 p-2 text-sm" defaultValue=""
                onChange={(e) => { const d = DISTRICTS[+e.target.value]; if (g?.net && d) g.teleport(d[1], d[2]); e.target.blur(); }}>
                <option value="" disabled>Выбрать район…</option>
                {DISTRICTS.map((d, i) => <option key={d[0]} value={i}>{d[0]}</option>)}
              </select>
            </div>

            <div className="grid gap-4 sm:grid-cols-2">
              <div>
                <div className="mb-2 text-xs font-bold uppercase text-slate-400">Время суток {Math.floor(settings.tod)}:{String(Math.floor((settings.tod % 1) * 60)).padStart(2, "0")}</div>
                <input type="range" min={0} max={23.9} step={0.1} value={settings.tod} className="w-full" aria-label="Время суток" onChange={(e) => change({ tod: +e.target.value })} />
                <div className="mt-1 flex flex-wrap gap-2">
                  <Chip on={false} onClick={() => change({ tod: 12 })}>День</Chip>
                  <Chip on={false} onClick={() => change({ tod: 16.6 })}>Закат</Chip>
                  <Chip on={false} onClick={() => change({ tod: 20 })}>Ночь</Chip>
                  <Chip on={settings.cycle} onClick={() => change({ cycle: !settings.cycle })}>Идёт время</Chip>
                </div>
              </div>
              <div>
                <div className="mb-2 text-xs font-bold uppercase text-slate-400">Погода</div>
                <div className="flex flex-wrap gap-2">
                  {["Ясно", "Снег", "Метель"].map((w, i) => <Chip key={w} on={settings.weather === i} onClick={() => change({ weather: i })}>{w}</Chip>)}
                </div>
                <div className="mb-2 mt-3 text-xs font-bold uppercase text-slate-400">Графика</div>
                <div className="flex flex-wrap gap-2">
                  {["Низкая", "Средняя", "Высокая"].map((w, i) => <Chip key={w} on={settings.quality === i} onClick={() => change({ quality: i })}>{w}</Chip>)}
                  <Chip on={settings.auto} onClick={() => change({ auto: !settings.auto })}>Авто</Chip>
                </div>
              </div>
            </div>

            <div className="grid gap-4 sm:grid-cols-2">
              <label className="text-xs font-bold uppercase text-slate-400">Громкость радио
                <input type="range" min={0} max={1} step={0.02} value={volume} className="w-full" onChange={(e) => { setVolume(+e.target.value); g?.sound.setVolume(+e.target.value); }} />
              </label>
              <label className="text-xs font-bold uppercase text-slate-400">Мотор и эффекты
                <input type="range" min={0} max={1} step={0.02} value={sfx} className="w-full" onChange={(e) => { setSfx(+e.target.value); if (g) g.sound.sfx = +e.target.value; }} />
              </label>
            </div>

            <div className="text-xs leading-relaxed text-slate-400">
              W/S — газ и тормоз · A/D — руль · Пробел — ручник · C — камера · T — такси · M — карта · H — сигнал · R — вернуть на дорогу · E — радио<br />
              Данные карты © участники OpenStreetMap (ODbL). Рельеф: SRTM / Terrain Tiles.
            </div>
          </div>
        </div>
      )}
    </div>
  );
}
