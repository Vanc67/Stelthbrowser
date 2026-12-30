import { useEffect, useRef } from "react";
import { Game, DISTRICTS } from "../game/game";

export default function BigMap({ game, onClose }: { game: Game; onClose: () => void }) {
  const ref = useRef<HTMLCanvasElement>(null);
  const view = useRef({ x: game.position.x, z: game.position.z, s: 0.07, drag: false, moved: 0 });
  const redraw = useRef(() => {});

  useEffect(() => {
    const cv = ref.current!;
    const draw = () => {
      cv.width = window.innerWidth; cv.height = window.innerHeight;
      const g = cv.getContext("2d")!, v = view.current, net = game.net, m = game.world.meta;
      const P = (x: number, z: number) => [(x - v.x) * v.s + cv.width / 2, (z - v.z) * v.s + cv.height / 2];
      g.fillStyle = "#121826"; g.fillRect(0, 0, cv.width, cv.height);
      const layers: [number, number, string, number][] = [[4, 4, "#36425a", 6], [3, 3, "#62718f", 8], [2, 2, "#8a97b0", 10], [0, 1, "#e0b44c", 13]];
      for (const [lo, hi, color, width] of layers) {
        if (lo === 4 && v.s < 0.035) continue;
        g.strokeStyle = color; g.lineWidth = Math.max(0.6, width * v.s); g.beginPath();
        for (let e = 0; e < net.E.length / 7; e++) {
          const c = net.cls(e);
          if (c < lo || c > hi) continue;
          const [ax, ay] = P(net.X[net.a(e)], net.Z[net.a(e)]);
          if (ax < -200 || ax > cv.width + 200 || ay < -200 || ay > cv.height + 200) continue;
          const [bx, by] = P(net.X[net.b(e)], net.Z[net.b(e)]);
          g.moveTo(ax, ay); g.lineTo(bx, by);
        }
        g.stroke();
      }
      g.textAlign = "center";
      if (v.s > 0.25) {
        g.font = "11px sans-serif"; g.fillStyle = "#cbd5e1";
        const used: number[][] = [];
        for (const p of game.world.pois) {
          const [x, y] = P(p[1], p[2]);
          if (x < 0 || y < 0 || x > cv.width || y > cv.height || used.some((u) => Math.abs(u[0] - x) < 110 && Math.abs(u[1] - y) < 16)) continue;
          used.push([x, y]); g.fillText(p[0], x, y);
        }
      }
      g.font = "bold 14px sans-serif";
      for (const d of DISTRICTS) {
        const [x, y] = P((d[2] - m.lon0) * 111320 * Math.cos((m.lat0 * Math.PI) / 180), -(d[1] - m.lat0) * 111320);
        g.lineWidth = 4; g.strokeStyle = "#121826"; g.strokeText(d[0].split(" · ")[0], x, y - 8);
        g.fillStyle = "#7dd3fc"; g.fillText(d[0].split(" · ")[0], x, y - 8);
      }
      const [px, py] = P(game.position.x, game.position.z);
      g.save(); g.translate(px, py); g.rotate(Math.PI - game.position.h);
      g.fillStyle = "#ff3d3d"; g.strokeStyle = "#fff"; g.lineWidth = 2;
      g.beginPath(); g.moveTo(0, -13); g.lineTo(9, 10); g.lineTo(0, 5); g.lineTo(-9, 10); g.closePath(); g.stroke(); g.fill(); g.restore();
    };
    redraw.current = draw;
    draw();
    const wheel = (e: WheelEvent) => { view.current.s = Math.min(2.5, Math.max(0.025, view.current.s * (e.deltaY < 0 ? 1.25 : 0.8))); draw(); };
    cv.addEventListener("wheel", wheel);
    window.addEventListener("resize", draw);
    return () => { cv.removeEventListener("wheel", wheel); window.removeEventListener("resize", draw); };
  }, [game]);

  const world = (e: React.PointerEvent) => {
    const v = view.current;
    return [(e.clientX - window.innerWidth / 2) / v.s + v.x, (e.clientY - window.innerHeight / 2) / v.s + v.z];
  };

  return (
    <div className="absolute inset-0 z-30">
      <canvas
        ref={ref}
        className="h-full w-full cursor-crosshair"
        onContextMenu={(e) => { e.preventDefault(); const [x, z] = world(e as unknown as React.PointerEvent); game.setDestination(x, z); game.toast("Маршрут проложен"); onClose(); }}
        onPointerDown={(e) => { if (e.button === 0) { view.current.drag = true; view.current.moved = 0; e.currentTarget.setPointerCapture(e.pointerId); } }}
        onPointerMove={(e) => {
          const v = view.current;
          if (!v.drag) return;
          v.moved += Math.abs(e.movementX) + Math.abs(e.movementY);
          v.x -= e.movementX / v.s; v.z -= e.movementY / v.s;
          redraw.current();
        }}
        onPointerUp={(e) => {
          const v = view.current;
          if (v.drag && v.moved < 6) { const [x, z] = world(e); game.teleportXZ(x, z); onClose(); }
          v.drag = false;
        }}
      />
      <div className="pointer-events-none absolute left-4 top-4 max-w-sm rounded-2xl bg-black/70 p-4 text-sm text-slate-200">
        <div className="text-lg font-bold text-white">Карта Екатеринбурга</div>
        Клик — перенестись · правый клик — маршрут · колесо — масштаб · тянуть — двигать
      </div>
      <button onClick={onClose} className="absolute right-4 top-4 rounded-xl bg-amber-400 px-4 py-2 font-bold text-slate-900">Закрыть (M)</button>
      <div className="absolute bottom-3 right-4 text-xs text-slate-400">Данные карты © участники OpenStreetMap (ODbL)</div>
    </div>
  );
}
