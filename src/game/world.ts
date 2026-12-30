import * as THREE from "three";
import { GB, clamp, rng, paint, merge } from "./util";
import * as T from "./textures";

export type Seg = { ax: number; az: number; bx: number; bz: number; la: number; lb: number; hw: number; cls: number; br: boolean; ow: number; name: string; id: number };
type Edge = [number, number, number, number, number];
type Pole = { x: number; z: number; r: number };
type Road = { c: number; w: number; lanes: number; ow: number; br: boolean; name: string; pts: number[][] };
type Bld = { s: number; h: number; seed: number; name: string; pts: number[][]; num?: string; street?: string };
export type ChunkData = {
  b: Bld[]; r: Road[]; a: [number, number[][]][]; w: [number, number[][]][]; l: [number, number[][]][];
  t: number[][]; p: { k: number; x: number; z: number; name: string }[]; s: { x: number; z: number; name: string; kind: string }[];
};
export type Signal = { x: number; z: number; dx: number; dz: number };
type Chunk = {
  i: number; j: number; data?: ChunkData; group?: THREE.Group; lod: number; loading: boolean;
  segs: Map<number, Seg[]>; polys: Map<number, number[][][]>; edges: Map<number, Edge[]>; poles: Map<number, Pole[]>; lamps: THREE.InstancedMesh[]; blink: THREE.Points[];
};
export type Meta = { x0: number; z0: number; chunk: number; cell: number; gw: number; gh: number; h0: number; lat0: number; lon0: number; chunks: string[] };
export type Graph = { n: number[]; e: number[]; names: string[] };

const cellKey = (cx: number, cz: number) => (cx + 4000) * 8192 + (cz + 4000);
const GC = 32;

export async function fetchBin(url: string) {
  const res = await fetch(url);
  if (!res.ok) throw new Error(url + " " + res.status);
  let buf = await res.arrayBuffer();
  const head = new Uint8Array(buf, 0, 2);
  if (head[0] === 0x1f && head[1] === 0x8b)
    buf = await new Response(new Blob([buf]).stream().pipeThrough(new DecompressionStream("gzip"))).arrayBuffer();
  return buf;
}
export const fetchJson = async (url: string) => JSON.parse(new TextDecoder().decode(await fetchBin(url)));

function protos() {
  const cyl = (r1: number, r2: number, h: number, c: number, x: number, y: number, z: number, seg = 6) => paint(new THREE.CylinderGeometry(r1, r2, h, seg), c, x, y, z);
  const box = (w: number, h: number, d: number, c: number, x: number, y: number, z: number, ry = 0) => paint(new THREE.BoxGeometry(w, h, d), c, x, y, z, 0, ry);
  const lamp = merge([cyl(0.09, 0.14, 8, 0x4a5058, 0, 4, 0), box(1.5, 0.1, 0.1, 0x4a5058, 0.7, 7.95, 0), box(0.6, 0.16, 0.3, 0x2c3036, 1.45, 7.9, 0)]);
  const lampGlow = box(0.45, 0.06, 0.22, 0xffffff, 1.45, 7.8, 0);
  const birch: THREE.BufferGeometry[] = [cyl(0.1, 0.18, 4.6, 0xe8e6e0, 0, 2.3, 0)];
  for (let i = 0; i < 5; i++) birch.push(box(0.23, 0.09, 0.23, 0x2a2a2a, 0, 0.6 + i * 0.8, 0, i));
  const r = rng(4);
  for (let i = 0; i < 13; i++) {
    const a = i * 2.4, y = 2.8 + (i % 7) * 0.55, len = 1.9 - (y - 2.8) * 0.3;
    birch.push(paint(new THREE.CylinderGeometry(0.012, 0.05, len, 3, 1, true), 0x6a5a52, Math.cos(a) * len * 0.36, y + len * 0.3, Math.sin(a) * len * 0.36, Math.sin(a) * 0.9, 0, -Math.cos(a) * 0.9));
    for (let j = 0; j < 3; j++) {
      const k = 0.45 + j * 0.24;
      birch.push(paint(new THREE.TetrahedronGeometry(0.11 + r() * 0.08), j % 2 ? 0xf4f7fa : 0xc9d2da, Math.cos(a) * len * k + (r() - 0.5) * 0.5, y + len * k * 0.8 - 0.1 + (r() - 0.5) * 0.3, Math.sin(a) * len * k + (r() - 0.5) * 0.5, r() * 3, r() * 3, 0));
    }
  }
  const pine: THREE.BufferGeometry[] = [cyl(0.14, 0.2, 2, 0x5a4030, 0, 1, 0)];
  for (let i = 0; i < 4; i++) {
    pine.push(paint(new THREE.ConeGeometry(1.9 - i * 0.38, 2, 7, 1, true), 0x2f4a3c, 0, 2.3 + i * 1.1, 0));
    pine.push(paint(new THREE.ConeGeometry(1.25 - i * 0.26, 1.1, 8, 1, true), 0xdde5ea, 0, 2.85 + i * 1.1, 0));
  }
  const signal = merge([cyl(0.08, 0.1, 4.2, 0x50555c, 0, 2.1, 0), box(0.34, 0.95, 0.26, 0x202226, 0, 4.55, 0)]);
  const bulb = paint(new THREE.SphereGeometry(0.11, 8, 6), 0xffffff, 0, 0, 0.13);
  const car = (color: number) => {
    const g = [box(1.82, 0.62, 4.4, color, 0, 0.72, 0), box(1.66, 0.6, 2.3, 0x28333f, 0, 1.32, -0.25), box(1.6, 0.1, 1.8, 0xeef2f6, 0, 1.68, -0.3),
      box(1.7, 0.08, 1, 0xeef2f6, 0, 1.06, 1.55), box(1.5, 0.12, 0.05, 0xa01010, 0, 0.85, -2.22), box(1.5, 0.12, 0.05, 0xdddddd, 0, 0.85, 2.22)];
    for (const x of [-0.82, 0.82]) for (const z of [-1.4, 1.4]) g.push(paint(new THREE.CylinderGeometry(0.34, 0.34, 0.24, 10), 0x141414, x, 0.34, z, 0, 0, Math.PI / 2));
    return merge(g);
  };
  return {
    lamp, lampGlow, birch: merge(birch), pine: merge(pine), signal, bulb,
    cars: [car(0xd8d8da), car(0x8a1f1f), car(0x1f2f55), car(0x25272a), car(0x7a838c)],
    stop: merge([box(4, 0.12, 1.7, 0x2a5da8, 0, 2.5, 0), box(4, 1.9, 0.06, 0x8fb4cc, 0, 1.35, -0.8), box(0.1, 2.5, 0.1, 0x444a52, -1.9, 1.25, 0.7),
      box(0.1, 2.5, 0.1, 0x444a52, 1.9, 1.25, 0.7), box(2.6, 0.1, 0.4, 0x6b4a30, 0, 0.55, -0.5), box(4.1, 0.1, 1.8, 0xf2f5f8, 0, 2.62, 0)]),
    cross: merge([cyl(0.05, 0.05, 2.6, 0x777d84, 0, 1.3, 0), box(0.72, 0.72, 0.05, 0x1d5fc4, 0, 2.95, 0), paint(new THREE.CircleGeometry(0.3, 3), 0xffffff, 0, 2.93, 0.031),
      paint(new THREE.CircleGeometry(0.3, 3), 0xffffff, 0, 2.93, -0.031, 0, Math.PI), box(0.08, 0.3, 0.07, 0x111111, 0, 2.9, 0)]),
    post: merge([cyl(0.05, 0.05, 3, 0x777d84, 0, 1.5, 0)]),
    play: merge([box(0.12, 2, 0.12, 0xd23b2f, -1, 1, 0), box(0.12, 2, 0.12, 0xd23b2f, 1, 1, 0), box(2.2, 0.1, 0.1, 0xf2c029, 0, 2, 0),
      box(0.6, 0.06, 0.3, 0x2b6fc0, 0, 0.6, 0), box(1.6, 0.1, 1.6, 0x2f9e57, 3, 1.1, 0), box(0.6, 0.08, 2.2, 0xf2c029, 3, 0.62, 1.6), paint(new THREE.ConeGeometry(1.3, 1, 4), 0xd23b2f, 3, 2.6, 0, 0, Math.PI / 4),
      box(0.1, 1.2, 0.1, 0x2b6fc0, 2.3, 1.7, -0.7), box(0.1, 1.2, 0.1, 0x2b6fc0, 3.7, 1.7, 0.7), box(1.8, 0.45, 0.5, 0x6b4a30, -3.5, 0.25, 0)]),
  };
}

export class World {
  meta!: Meta;
  heights!: Int16Array;
  road!: Graph;
  tram!: Graph;
  pois: [string, number, number][] = [];
  chunks = new Map<string, Chunk>();
  root = new THREE.Group();
  night = { value: 0 };
  signals: Signal[] = [];
  private exists = new Set<string>();
  private job: { c: Chunk; gen: Generator<void, THREE.Group>; lod: number } | null = null;
  private proto = protos();
  private base: string;
  private mats;
  radius = 3;
  pending = 0;
  maxStep = 0;

  constructor(base: string, anisotropy: number) {
    this.base = base;
    const asphalt = T.asphaltTex(), ground = T.groundTex();
    asphalt.anisotropy = ground.anisotropy = anisotropy;
    const flat = (map: THREE.Texture, off: number) => new THREE.MeshLambertMaterial({ vertexColors: true, map, polygonOffset: true, polygonOffsetFactor: -off, polygonOffsetUnits: -off * 2 });
    this.mats = {
      ground: flat(ground, 0), area: flat(ground, 1), side: flat(ground, 2), road: flat(asphalt, 3), mark: flat(ground, 4),
      facade: T.facadeMaterial(this.night),
      solid: new THREE.MeshLambertMaterial({ vertexColors: true }),
      gold: new THREE.MeshStandardMaterial({ color: 0xffc53d, metalness: 0.75, roughness: 0.28, emissive: 0x3a2800 }),
      glow: new THREE.MeshBasicMaterial({ color: 0x555555 }),
      bulb: new THREE.MeshBasicMaterial({ color: 0xffffff }),
      pool: new THREE.MeshBasicMaterial({ map: T.glowTex(), transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, opacity: 0, polygonOffset: true, polygonOffsetFactor: -6, polygonOffsetUnits: -12 }),
      garland: new THREE.PointsMaterial({ size: 0.85, vertexColors: true, map: T.sparkTex(), transparent: true, depthWrite: false, blending: THREE.AdditiveBlending }),
      garland2: new THREE.PointsMaterial({ size: 0.85, vertexColors: true, map: T.sparkTex(), transparent: true, depthWrite: false, blending: THREE.AdditiveBlending }),
    };
  }

  async init() {
    this.meta = await (await fetch(this.base + "meta.json")).json();
    this.exists = new Set(this.meta.chunks);
    this.heights = new Int16Array(await fetchBin(this.base + "height.bin"));
    const g = await fetchJson(this.base + "graph.bin");
    this.road = g.road;
    this.tram = g.tram;
    this.pois = await fetchJson(this.base + "pois.bin");
  }

  /** Высота рельефа — ровно та же триангуляция, что и у меша земли. */
  h(x: number, z: number) {
    const m = this.meta;
    const fx = (x - m.x0) / m.cell, fz = (z - m.z0) / m.cell;
    const ix = clamp(Math.floor(fx), 0, m.gw - 2), iz = clamp(Math.floor(fz), 0, m.gh - 2);
    const ax = clamp(fx - ix, 0, 1), az = clamp(fz - iz, 0, 1), H = this.heights, w = m.gw;
    const a = H[iz * w + ix], b = H[iz * w + ix + 1], c = H[(iz + 1) * w + ix], d = H[(iz + 1) * w + ix + 1];
    return (ax + az <= 1 ? a + (b - a) * ax + (c - a) * az : d + (c - d) * (1 - ax) + (b - d) * (1 - az)) / 10;
  }

  private key(x: number, z: number) {
    return [Math.floor((x - this.meta.x0) / this.meta.chunk), Math.floor((z - this.meta.z0) / this.meta.chunk)];
  }

  private *near<K>(x: number, z: number, r: number, sel: (c: Chunk) => Map<number, K[]>) {
    const [ci, cj] = this.key(x, z);
    const x0 = Math.floor((x - r) / GC), x1 = Math.floor((x + r) / GC), z0 = Math.floor((z - r) / GC), z1 = Math.floor((z + r) / GC);
    for (let i = ci - 1; i <= ci + 1; i++)
      for (let j = cj - 1; j <= cj + 1; j++) {
        const c = this.chunks.get(i + "_" + j);
        if (!c?.data) continue;
        const map = sel(c);
        for (let a = x0; a <= x1; a++)
          for (let b = z0; b <= z1; b++) {
            const l = map.get(cellKey(a, b));
            if (l) for (const it of l) yield it;
          }
      }
  }

  private put<K>(map: Map<number, K[]>, x0: number, z0: number, x1: number, z1: number, item: K) {
    for (let a = Math.floor(Math.min(x0, x1) / GC); a <= Math.floor(Math.max(x0, x1) / GC); a++)
      for (let b = Math.floor(Math.min(z0, z1) / GC); b <= Math.floor(Math.max(z0, z1) / GC); b++) {
        const k = cellKey(a, b);
        let l = map.get(k);
        if (!l) map.set(k, (l = []));
        l.push(item);
      }
  }

  /** Дорога под точкой: расстояние до кромки меньше margin. */
  roadAt(x: number, z: number, margin = 0, maxCls = 5, skipId = -1, dirx = 0, dirz = 0): { s: Seg; t: number; d: number } | null {
    let best: { s: Seg; t: number; d: number } | null = null, bd = 1e9;
    for (const s of this.near(x, z, 18 + margin, (c) => c.segs)) {
      if (s.cls > maxCls || s.id === skipId) continue;
      const dx = s.bx - s.ax, dz = s.bz - s.az, L2 = dx * dx + dz * dz || 1;
      const t = clamp(((x - s.ax) * dx + (z - s.az) * dz) / L2, 0, 1);
      const d = Math.hypot(x - s.ax - dx * t, z - s.az - dz * t);
      if (d > s.hw + margin || d - s.hw >= bd) continue;
      if ((dirx || dirz) && Math.abs(dx * dirx + dz * dirz) / Math.sqrt(L2) > 0.9) continue;
      bd = d - s.hw;
      best = { s, t, d };
    }
    return best;
  }

  /** Высота поверхности с учётом мостов и эстакад (по текущей высоте объекта). */
  surface(x: number, z: number, curY: number) {
    const g = this.h(x, z);
    let y = g, road = false, bridge = false;
    for (const s of this.near(x, z, 18, (c) => c.segs)) {
      const dx = s.bx - s.ax, dz = s.bz - s.az, L2 = dx * dx + dz * dz || 1;
      const t = clamp(((x - s.ax) * dx + (z - s.az) * dz) / L2, 0, 1);
      if (Math.hypot(x - s.ax - dx * t, z - s.az - dz * t) > s.hw + 0.3) continue;
      if (s.br) {
        const ya = this.h(s.ax, s.az) + s.la, yb = this.h(s.bx, s.bz) + s.lb;
        const by = ya + (yb - ya) * t + 0.14;
        if (by < curY + 1.6 && by >= y) { y = by; road = true; bridge = true; }
      } else if (!bridge) {
        road = true;
        if (s.cls <= 5) y = g + 0.14;
      }
    }
    return { y, road };
  }

  streetAt(x: number, z: number) {
    const r = this.roadAt(x, z, 25, 4);
    if (r?.s.name) return r.s.name;
    let best = "", bd = 80;
    for (const s of this.near(x, z, 80, (c) => c.segs)) {
      if (!s.name) continue;
      const d = Math.hypot(x - (s.ax + s.bx) / 2, z - (s.az + s.bz) / 2);
      if (d < bd) { bd = d; best = s.name; }
    }
    return best;
  }

  /** Выталкивает окружность из зданий и столбов. */
  collide(x: number, z: number, r: number, y: number) {
    let px = 0, pz = 0;
    for (const e of this.near(x, z, r + 1, (c) => c.edges)) {
      if (y > e[4]) continue;
      const dx = e[2] - e[0], dz = e[3] - e[1], L2 = dx * dx + dz * dz || 1;
      const t = clamp(((x + px - e[0]) * dx + (z + pz - e[1]) * dz) / L2, 0, 1);
      const ox = x + px - e[0] - dx * t, oz = z + pz - e[1] - dz * t, d = Math.hypot(ox, oz);
      if (d < r && d > 1e-4) { px += (ox / d) * (r - d); pz += (oz / d) * (r - d); }
    }
    for (const p of this.near(x, z, r + 1, (c) => c.poles)) {
      const ox = x + px - p.x, oz = z + pz - p.z, d = Math.hypot(ox, oz);
      if (d < r + p.r && d > 1e-4) { px += (ox / d) * (r + p.r - d); pz += (oz / d) * (r + p.r - d); }
    }
    return [px, pz];
  }

  /** Доля отрезка, свободная от зданий (для камеры). */
  ray(ax: number, az: number, bx: number, bz: number, y: number) {
    let best = 1;
    const dx = bx - ax, dz = bz - az;
    for (const e of this.near((ax + bx) / 2, (az + bz) / 2, Math.hypot(dx, dz) / 2 + 1, (c) => c.edges)) {
      if (y > e[4]) continue;
      const ex = e[2] - e[0], ez = e[3] - e[1], den = dx * ez - dz * ex;
      if (Math.abs(den) < 1e-6) continue;
      const t = ((e[0] - ax) * ez - (e[1] - az) * ex) / den, u = ((e[0] - ax) * dz - (e[1] - az) * dx) / den;
      if (t >= 0 && u >= 0 && u <= 1 && t < best) best = t;
    }
    return best;
  }

  private parse(raw: any, i: number, j: number): ChunkData {
    const ox = this.meta.x0 + i * this.meta.chunk, oz = this.meta.z0 + j * this.meta.chunk;
    const pts = (a: number[], n = 2) => {
      const out: number[][] = [];
      for (let k = 0; k < a.length; k += n) out.push(n === 2 ? [ox + a[k] / 10, oz + a[k + 1] / 10] : [ox + a[k] / 10, oz + a[k + 1] / 10, a[k + 2] / 10]);
      return out;
    };
    return {
      b: raw.b.map((b: any) => ({ s: b[0], h: b[1] / 10, seed: b[2], name: b[3], pts: pts(b[4]), num: b[5], street: b[6] })),
      r: raw.r.map((r: any) => ({ c: r[0], w: r[1] / 10, lanes: r[2], ow: r[3] & 1, br: r[3] >= 2, name: r[4], pts: pts(r[5], 3) })),
      a: raw.a.map((a: any) => [a[0], pts(a[1])]),
      w: raw.w.map((w: any) => [w[0], pts(w[1])]),
      l: raw.l.map((l: any) => [l[0], pts(l[1], 3)]),
      t: pts(raw.t),
      p: raw.p.map((p: any) => ({ k: p[0], x: ox + p[1] / 10, z: oz + p[2] / 10, name: p[3] || "" })),
      s: raw.s.map((s: any) => ({ x: ox + s[0] / 10, z: oz + s[1] / 10, name: s[2], kind: s[3] })),
    };
  }

  private index(c: Chunk) {
    const d = c.data!;
    let id = (c.i * 500 + c.j) * 2000;
    for (const r of d.r) {
      id++;
      if (r.c > 5) continue;
      for (let k = 0; k + 1 < r.pts.length; k++) {
        const a = r.pts[k], b = r.pts[k + 1], hw = r.w / 2;
        this.put(c.segs, Math.min(a[0], b[0]) - hw, Math.min(a[1], b[1]) - hw, Math.max(a[0], b[0]) + hw, Math.max(a[1], b[1]) + hw,
          { ax: a[0], az: a[1], bx: b[0], bz: b[1], la: a[2], lb: b[2], hw, cls: r.c, br: r.br, ow: r.ow, name: r.name, id });
      }
    }
    for (const b of d.b) {
      let base = 1e9;
      let x0 = 1e9, z0 = 1e9, x1 = -1e9, z1 = -1e9;
      for (const p of b.pts) { base = Math.min(base, this.h(p[0], p[1])); x0 = Math.min(x0, p[0]); x1 = Math.max(x1, p[0]); z0 = Math.min(z0, p[1]); z1 = Math.max(z1, p[1]); }
      this.put(c.polys, x0, z0, x1, z1, b.pts);
      for (let k = 0; k < b.pts.length; k++) {
        const a = b.pts[k], n = b.pts[(k + 1) % b.pts.length];
        this.put<Edge>(c.edges, a[0], a[1], n[0], n[1], [a[0], a[1], n[0], n[1], base + b.h]);
      }
    }
  }

  private async load(c: Chunk) {
    c.loading = true;
    this.pending++;
    try {
      const k = c.i + "_" + c.j;
      const raw = this.exists.has(k) ? await fetchJson(`${this.base}c${k}.bin`) : { b: [], r: [], a: [], w: [], l: [], t: [], p: [], s: [] };
      c.data = this.parse(raw, c.i, c.j);
      this.index(c);
    } catch (e) {
      console.error(e);
      c.loading = false;
    }
    this.pending--;
  }

  private dispose(g: THREE.Group) {
    this.root.remove(g);
    g.traverse((o) => {
      if (o instanceof THREE.InstancedMesh) o.dispose();
      else if (o instanceof THREE.Mesh || o instanceof THREE.Points) {
        o.geometry.dispose();
        const m = o.material as THREE.MeshBasicMaterial;
        if (m.userData?.own) { m.map?.dispose(); m.dispose(); }
      }
    });
  }

  /** Подгрузка вокруг игрока. budget — миллисекунды на постройку за кадр. */
  update(px: number, pz: number, budget: number) {
    const [ci, cj] = this.key(px, pz), R = this.radius;
    for (let i = ci - R - 1; i <= ci + R + 1; i++)
      for (let j = cj - R - 1; j <= cj + R + 1; j++) {
        const k = i + "_" + j;
        let c = this.chunks.get(k);
        if (!c) this.chunks.set(k, (c = { i, j, lod: -1, loading: false, segs: new Map(), polys: new Map(), edges: new Map(), poles: new Map(), lamps: [], blink: [] }));
        if (!c.loading && this.pending < 4) void this.load(c);
      }
    for (const [k, c] of this.chunks) {
      if (Math.max(Math.abs(c.i - ci), Math.abs(c.j - cj)) > R + 2) {
        if (c.group) this.dispose(c.group);
        if (this.job?.c === c) this.job = null;
        this.chunks.delete(k);
      }
    }
    const end = performance.now() + budget;
    do {
      if (!this.job) {
        let best: Chunk | null = null, bd = 1e9, bl = 0;
        for (const c of this.chunks.values()) {
          const ring = Math.max(Math.abs(c.i - ci), Math.abs(c.j - cj));
          if (ring > R) continue;
          const lod = ring <= 1 ? 1 : 0;
          if (c.lod >= lod) continue;
          let ready = true;
          for (let a = -1; a <= 1; a++) for (let b = -1; b <= 1; b++) if (!this.chunks.get(c.i + a + "_" + (c.j + b))?.data) ready = false;
          const d = Math.hypot(this.meta.x0 + (c.i + 0.5) * this.meta.chunk - px, this.meta.z0 + (c.j + 0.5) * this.meta.chunk - pz) + (c.lod >= 0 ? 600 : 0);
          if (ready && d < bd) { bd = d; best = c; bl = lod; }
        }
        if (!best) break;
        this.job = { c: best, gen: this.build(best, bl), lod: bl };
      }
      const t0 = performance.now();
      const step = this.job.gen.next();
      this.maxStep = Math.max(this.maxStep, performance.now() - t0);
      if (step.done) {
        const { c, lod } = this.job;
        if (c.group) this.dispose(c.group);
        c.group = step.value;
        c.lod = lod;
        c.lamps = step.value.userData.lamps;
        c.blink = step.value.userData.blink;
        this.root.add(step.value);
        this.job = null;
      }
    } while (performance.now() < end);
  }

  /** Всё ли построено вокруг (для экрана загрузки). */
  ready(px: number, pz: number) {
    const [ci, cj] = this.key(px, pz);
    let n = 0;
    for (let a = -1; a <= 1; a++) for (let b = -1; b <= 1; b++) if ((this.chunks.get(ci + a + "_" + (cj + b))?.lod ?? -1) >= 0) n++;
    return n / 9;
  }

  updateLights(t: number, night: number) {
    this.night.value = night * 1.25;
    const M = this.mats;
    M.glow.color.setRGB(0.3 + night * 1.2, 0.3 + night, 0.3 + night * 0.6);
    M.pool.opacity = night * 0.8;
    const blink = Math.floor(t * 1.4) % 2;
    M.garland.opacity = 0.25 + night * (blink ? 0.75 : 0.45);
    M.garland2.opacity = 0.25 + night * (blink ? 0.45 : 0.75);
  }

  private *build(c: Chunk, lod: number): Generator<void, THREE.Group> {
    const d = c.data!, m = this.meta, M = this.mats;
    const ox = m.x0 + c.i * m.chunk, oz = m.z0 + c.j * m.chunk;
    const group = new THREE.Group();
    const lamps: THREE.InstancedMesh[] = [], blink: THREE.Points[] = [];
    group.userData = { lamps, blink };
    const rand = rng(c.i * 7919 + c.j * 104729 + 3);
    const poles = new Map<number, Pole[]>();
    const pole = (x: number, z: number, r: number) => this.put(poles, x, z, x, z, { x, z, r });
    const mesh = (gb: GB, mat: THREE.Material, shadowCast = false, receive = true, layer = false) => {
      if (gb.empty) return;
      const me = new THREE.Mesh(gb.geo(layer), mat);
      me.castShadow = shadowCast; me.receiveShadow = receive;
      me.matrixAutoUpdate = false;
      group.add(me);
    };
    const H = (x: number, z: number) => this.h(x, z);
    let tick = performance.now();
    const busy = () => performance.now() - tick > 4;
    const inside = (x: number, z: number) => this.inside(x, z);

    // ---------- земля ----------
    const ground = new GB(), cell = m.cell, n = m.chunk / cell;
    for (let a = 0; a < n; a++)
      for (let b = 0; b < n; b++) {
        const x = ox + a * cell, z = oz + b * cell;
        const p00 = [x, H(x, z), z], p10 = [x + cell, H(x + cell, z), z], p01 = [x, H(x, z + cell), z + cell], p11 = [x + cell, H(x + cell, z + cell), z + cell];
        const col = [0xdfe3ea, 0xd8dce3, 0xd3d7de, 0xdcdfe3][Math.floor(rand() * 4)];
        const uv = (p: number[]) => [p[0] / 14, p[2] / 14];
        ground.tri(p00, p01, p10, col, [uv(p00), uv(p01), uv(p10)]);
        ground.tri(p10, p01, p11, col, [uv(p10), uv(p01), uv(p11)]);
      }
    mesh(ground, M.ground);
    yield;

    // ---------- площади: вода, парки, леса ----------
    const area = new GB();
    const flatTri = (gb: GB, a: number[], b: number[], cc: number[], lift: number, col: number, depth = 0) => {
      const l1 = Math.hypot(a[0] - b[0], a[1] - b[1]), l2 = Math.hypot(b[0] - cc[0], b[1] - cc[1]), l3 = Math.hypot(cc[0] - a[0], cc[1] - a[1]);
      const mx = Math.max(l1, l2, l3);
      if (mx > 16 && depth < 12) {
        const [p, q, r] = mx === l1 ? [a, b, cc] : mx === l2 ? [b, cc, a] : [cc, a, b];
        const mid = [(p[0] + q[0]) / 2, (p[1] + q[1]) / 2];
        flatTri(gb, p, mid, r, lift, col, depth + 1);
        flatTri(gb, mid, q, r, lift, col, depth + 1);
        return;
      }
      const up = (cc[0] - a[0]) * (b[1] - a[1]) - (cc[1] - a[1]) * (b[0] - a[0]);
      if (up < 0) [b, cc] = [cc, b];
      const v = (p: number[]) => [p[0], H(p[0], p[1]) + lift, p[1]];
      gb.tri(v(a), v(b), v(cc), col, [a, b, cc].map((p) => [p[0] / 14, p[1] / 14]));
    };
    const AREA_COL = [0x8fadc6, 0xdbe4e6, 0xc3ced0, 0xcfdcec, 0xc6c4c2, 0xcdd3d2];
    let trees: number[][] = [];
    for (const [kind, poly] of d.a) {
      const contour = poly.map((p) => new THREE.Vector2(p[0], p[1]));
      for (const t of THREE.ShapeUtils.triangulateShape(contour, []))
        flatTri(area, poly[t[0]], poly[t[1]], poly[t[2]], kind === 0 ? 0.08 : 0.04 + kind * 0.004, AREA_COL[kind]);
      if (kind === 1 || kind === 2 || kind === 5) {
        let x0 = 1e9, x1 = -1e9, z0 = 1e9, z1 = -1e9;
        for (const p of poly) { x0 = Math.min(x0, p[0]); x1 = Math.max(x1, p[0]); z0 = Math.min(z0, p[1]); z1 = Math.max(z1, p[1]); }
        const step = kind === 2 ? (lod ? 10 : 17) : lod ? 14 : 22;
        for (let x = x0; x < x1; x += step)
          for (let z = z0; z < z1; z += step) {
            const px = x + rand() * step * 0.8, pz = z + rand() * step * 0.8;
            let ins = false;
            for (let k = 0, l = poly.length - 1; k < poly.length; l = k++)
              if (poly[k][1] > pz !== poly[l][1] > pz && px < ((poly[l][0] - poly[k][0]) * (pz - poly[k][1])) / (poly[l][1] - poly[k][1]) + poly[k][0]) ins = !ins;
            if (ins) trees.push([px, pz, kind === 2 ? 1 : 0]);
          }
      }
    }
    for (const [w, pts] of d.w) {
      const [a, b] = pts, dx = b[0] - a[0], dz = b[1] - a[1], L = Math.hypot(dx, dz) || 1, nx = (-dz / L) * w / 2, nz = (dx / L) * w / 2;
      const A = [a[0] + nx, a[1] + nz], B = [a[0] - nx, a[1] - nz], C = [b[0] - nx, b[1] - nz], D = [b[0] + nx, b[1] + nz];
      flatTri(area, A, B, C, 0.07, 0x87a6c0);
      flatTri(area, A, C, D, 0.07, 0x87a6c0);
    }
    mesh(area, M.area);
    yield;

    // ---------- дороги ----------
    const road = new GB(), side = new GB(), mark = new GB(), solid = new GB();
    const signs = new T.SignAtlas(), signGB = new GB();
    const plate = (text: string, x: number, y: number, z: number, nx: number, nz: number, w: number, h: number, bg: string, fg: string) => {
      const uv = signs.uv(text, bg, fg);
      if (!uv) return;
      const tx = nz * w / 2, tz = -nx * w / 2;
      signGB.quad([x - tx, y - h / 2, z - tz], [x + tx, y - h / 2, z + tz], [x + tx, y + h / 2, z + tz], [x - tx, y + h / 2, z - tz], 0xffffff, uv);
    };
    const inst: Record<string, THREE.Matrix4[]> = {};
    const q = new THREE.Quaternion(), up = new THREE.Vector3(0, 1, 0);
    const place = (name: string, x: number, y: number, z: number, rot: number, s = 1) => {
      q.setFromAxisAngle(up, rot);
      (inst[name] ||= []).push(new THREE.Matrix4().compose(new THREE.Vector3(x, y, z), q, new THREE.Vector3(s, s, s)));
    };
    const garl: number[][] = [[], []], gcol: number[][] = [[], []];
    const GC_ = [[1, 0.75, 0.3], [1, 0.2, 0.2], [0.3, 0.6, 1], [0.3, 1, 0.4], [1, 0.9, 0.7]];
    const bulbAt = (x: number, y: number, z: number, ci: number) => {
      const s = rand() > 0.5 ? 1 : 0, col = GC_[ci % 5];
      garl[s].push(x, y, z);
      gcol[s].push(col[0], col[1], col[2]);
    };
    const pools: THREE.Matrix4[] = [];
    let rid = (c.i * 500 + c.j) * 2000, nRoad = 0;
    const named = new Set<string>();
    for (const r of d.r) {
      rid++;
      const hw = r.w / 2, cls = r.c;
      // точки с шагом не более 5 м
      const P: number[][] = [];
      for (let k = 0; k + 1 < r.pts.length; k++) {
        const a = r.pts[k], b = r.pts[k + 1], L = Math.hypot(b[0] - a[0], b[1] - a[1]), steps = Math.max(1, Math.ceil(L / (cls === 6 ? 9 : 5)));
        const ya = H(a[0], a[1]) + a[2], yb = H(b[0], b[1]) + b[2];
        for (let s = 0; s < steps; s++) {
          const t = s / steps;
          P.push([a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, ya + (yb - ya) * t]);
        }
        if (k + 2 === r.pts.length) P.push([b[0], b[1], yb]);
      }
      if (P.length < 2) continue;
      const N: number[][] = [], D: number[][] = [];
      for (let k = 0; k < P.length; k++) {
        const a = P[Math.max(0, k - 1)], b = P[Math.min(P.length - 1, k + 1)];
        const dx = b[0] - a[0], dz = b[1] - a[1], L = Math.hypot(dx, dz) || 1;
        D.push([dx / L, dz / L]);
        N.push([dz / L, -dx / L]);
      }
      const V = (k: number, off: number, lift: number) => {
        const x = P[k][0] + N[k][0] * off, z = P[k][1] + N[k][1] * off;
        return [x, (r.br ? P[k][2] : H(x, z)) + lift, z];
      };
      const strip = (gb: GB, k: number, o0: number, o1: number, lift: number, col: number, uvs = 8) => {
        const a = V(k, o0, lift), b = V(k, o1, lift), cc = V(k + 1, o1, lift), e = V(k + 1, o0, lift);
        const uv = (p: number[]) => [p[0] / uvs, p[2] / uvs];
        // порядок вершин — нормаль вверх
        gb.quad(a, e, cc, b, col, [uv(a), uv(e), uv(cc), uv(b)]);
      };
      const lift = cls === 6 ? 0.09 : 0.14 + (5 - cls) * 0.004;
      const col = [0x55585f, 0x595c63, 0x5f6269, 0x666970, 0x777a82, 0x9da1aa, 0xb3b7c0][cls];
      const lanes = Math.max(1, Math.ceil(r.w / 4.5));
      for (let k = 0; k + 1 < P.length; k++)
        for (let s = 0; s < lanes; s++) strip(cls === 6 ? side : road, k, -hw + (r.w * s) / lanes, -hw + (r.w * (s + 1)) / lanes, lift, col);
      if (!r.br && cls < 6)
        for (const e of [0, P.length - 1])
          for (let a = 0; a < 10; a++) {
            const p = (ang: number) => { const x = P[e][0] + Math.cos(ang) * hw, z = P[e][1] + Math.sin(ang) * hw; return [x, H(x, z) + lift - 0.003, z]; };
            road.tri([P[e][0], H(P[e][0], P[e][1]) + lift - 0.003, P[e][1]], p(((a + 1) / 10) * Math.PI * 2), p((a / 10) * Math.PI * 2), col);
          }
      if (cls === 6) continue;
      nRoad++;
      let dist = 0, lampD = rand() * 20, sideFlip = 1;
      for (let k = 0; k + 1 < P.length; k++) {
        if (busy()) { yield; tick = performance.now(); }
        const len = Math.hypot(P[k + 1][0] - P[k][0], P[k + 1][1] - P[k][1]);
        const mx = (P[k][0] + P[k + 1][0]) / 2, mz = (P[k][1] + P[k + 1][1]) / 2;
        const crossing = cls <= 5 && !!this.roadAt(mx, mz, 0.6, 5, rid, D[k][0], D[k][1]);
        dist += len;
        lampD += len;
        // разметка
        if (!crossing && cls <= 3) {
          const dash = dist % 9 < 4;
          if (!r.ow && r.w >= 6) {
            if (cls <= 2 && r.w >= 11) { strip(mark, k, -0.25, -0.12, 0.19, 0xf4f4f0); strip(mark, k, 0.12, 0.25, 0.19, 0xf4f4f0); }
            else if (dash) strip(mark, k, -0.07, 0.07, 0.19, 0xf4f4f0);
          }
          const per = r.ow ? r.lanes : Math.floor(r.lanes / 2);
          if (dash && per > 1) {
            const laneW = r.ow ? r.w / per : hw / per;
            for (let l = 1; l < per; l++) {
              if (r.ow) strip(mark, k, -hw + l * laneW - 0.06, -hw + l * laneW + 0.06, 0.19, 0xeeeeea);
              else for (const s of [-1, 1]) strip(mark, k, s * l * laneW - 0.06, s * l * laneW + 0.06, 0.19, 0xeeeeea);
            }
          }
          if (cls <= 2) for (const s of [-1, 1]) strip(mark, k, s * (hw - 0.35) - 0.06, s * (hw - 0.35) + 0.06, 0.19, 0xe4e4e0);
        }
        // тротуары, бордюры, мостовые ограждения
        if (cls >= 1 && cls <= 4 || r.br && cls <= 5) {
          for (const s of [-1, 1]) {
            const o0 = s * hw, o1 = s * (hw + (r.br ? 1.2 : 2.6));
            const tx = mx + N[k][0] * s * (hw + 1.3), tz = mz + N[k][1] * s * (hw + 1.3);
            const bx = mx + N[k][0] * s * (hw + 0.1), bz = mz + N[k][1] * s * (hw + 0.1);
            if (!r.br && this.roadAt(tx, tz, 0.2, 5, rid)) continue;
            // на разделительной полосе тротуар не нужен
            if (!r.br && r.ow && s > 0 && this.roadAt(mx + N[k][0] * (hw + 8), mz + N[k][1] * (hw + 8), 4, 4, rid)) continue;
            strip(side, k, Math.min(o0, o1), Math.max(o0, o1), r.br ? 0.2 : 0.1, 0xbfc0c6, 3);
            if (!r.br && this.roadAt(bx, bz, 0, 5, rid)) continue;
            const a = V(k, s * (hw + 0.14), 0), b = V(k + 1, s * (hw + 0.14), 0);
            const ang = Math.atan2(-(b[2] - a[2]), b[0] - a[0]);
            solid.box((a[0] + b[0]) / 2, (a[1] + b[1]) / 2 + 0.17, (a[2] + b[2]) / 2, len * 1.02, 0.2, 0.2, ang, 0xa9a9ad);
            if (r.br) {
              const a2 = V(k, o1, 0), b2 = V(k + 1, o1, 0), a3 = (a2[1] + b2[1]) / 2;
              solid.box((a2[0] + b2[0]) / 2, a3 + 1.25, (a2[2] + b2[2]) / 2, len * 1.05, 0.12, 0.14, ang, 0x2e3a44);
              solid.box(a2[0], a2[1] + 0.7, a2[2], 0.14, 1.1, 0.14, ang, 0x2e3a44);
              solid.box((a2[0] + b2[0]) / 2, a3 - 0.45, (a2[2] + b2[2]) / 2, len * 1.05, 1.2, 0.3, ang, 0x8d8f94, false);
              pole(a2[0], a2[2], 0.5); pole((a2[0] + b2[0]) / 2, (a2[2] + b2[2]) / 2, 0.5);
            }
          }
        }
        if (r.br && k % 5 === 2) {
          const g = H(P[k][0], P[k][1]);
          if (P[k][2] - g > 2.5 && !this.roadAt(P[k][0], P[k][1], 1, 4, rid, D[k][0], D[k][1]))
            solid.box(P[k][0], (P[k][2] + g) / 2 - 0.4, P[k][1], 1.2, P[k][2] - g - 0.6, r.w * 0.6, Math.atan2(-D[k][1], D[k][0]), 0x9a9ca0);
        }
        // фонари
        if (cls <= 4 && lampD > 34) {
          lampD = 0;
          sideFlip = -sideFlip;
          const o = sideFlip * (hw + 0.9), x = P[k][0] + N[k][0] * o, z = P[k][1] + N[k][1] * o;
          if (!this.roadAt(x, z, 0.4, 5) && !inside(x, z)) {
            const y = r.br ? P[k][2] : H(x, z);
            const rot = Math.atan2(N[k][1] * sideFlip, -N[k][0] * sideFlip);
            place("lamp", x, y, z, rot);
            if (!r.br) pole(x, z, 0.16);
            const lx = x - N[k][0] * sideFlip * 2.6, lz = z - N[k][1] * sideFlip * 2.6;
            const pm = new THREE.Matrix4().makeRotationX(-Math.PI / 2);
            pm.scale(new THREE.Vector3(13, 13, 1)).setPosition(lx, (r.br ? P[k][2] : H(lx, lz)) + 0.22, lz);
            pools.push(pm);
            // гирлянды на фонарях главных улиц
            if (cls <= 3) for (let b = 0; b < 18; b++) bulbAt(x + Math.cos(b * 1.7) * 0.22, y + 3.4 + b * 0.2, z + Math.sin(b * 1.7) * 0.22, b % 2 ? 0 : 4);
          }
        }
        // таблички с названием улицы
        if (lod && r.name && cls <= 4 && !named.has(r.name) && !crossing && (dist > 8 || len > 4)) {
          const o = hw + 2, x = P[k][0] + N[k][0] * o, z = P[k][1] + N[k][1] * o;
          if (!this.roadAt(x, z, 0.3) && !inside(x, z)) {
            named.add(r.name);
            const y = H(x, z);
            place("post", x, y, z, 0);
            plate(r.name, x + D[k][0] * 0.03, y + 3.1, z + D[k][1] * 0.03, D[k][0], D[k][1], 2.6, 0.42, "#1c4f9c", "#ffffff");
            plate(r.name, x - D[k][0] * 0.03, y + 3.1, z - D[k][1] * 0.03, -D[k][0], -D[k][1], 2.6, 0.42, "#1c4f9c", "#ffffff");
          }
        }
        // припаркованные машины во дворах
        if (lod && cls === 5 && k % 2 === 0 && len > 3 && rand() < 0.3) {
          const s = rand() > 0.5 ? 1 : -1, o = s * (hw + 2.4), x = P[k][0] + N[k][0] * o, z = P[k][1] + N[k][1] * o;
          if (!this.roadAt(x, z, 1.9) && !inside(x, z) && !inside(x + N[k][0] * s * 2, z + N[k][1] * s * 2)) {
            place("car" + Math.floor(rand() * 5), x, H(x, z), z, Math.atan2(N[k][0], N[k][1]));
            pole(x, z, 1.3);
          }
        }
      }
      if (busy()) { yield; tick = performance.now(); }
    }
    // трамвайные и железнодорожные пути
    for (const [kind, pts] of d.l)
      for (let k = 0; k + 1 < pts.length; k++) {
        const a = pts[k], b = pts[k + 1], L = Math.hypot(b[0] - a[0], b[1] - a[1]), steps = Math.max(1, Math.ceil(L / 5));
        const ang = Math.atan2(-(b[1] - a[1]), b[0] - a[0]), nx = -(b[1] - a[1]) / (L || 1), nz = (b[0] - a[0]) / (L || 1);
        const ya = H(a[0], a[1]) + a[2], yb = H(b[0], b[1]) + b[2];
        for (let s = 0; s < steps; s++) {
          const t = (s + 0.5) / steps, x = a[0] + (b[0] - a[0]) * t, z = a[1] + (b[1] - a[1]) * t;
          const y = a[2] || b[2] ? ya + (yb - ya) * t : H(x, z);
          for (const o of [-0.76, 0.76]) solid.box(x + nx * o, y + 0.19, z + nz * o, (L / steps) * 1.02, 0.08, 0.09, ang, 0x6e7278);
          if (kind === 0) {
            solid.box(x, y + 0.06, z, 3.6, 0.18, 3, ang, 0x8a8580);
            for (let u = -1; u <= 1; u++) solid.box(x + ((b[0] - a[0]) / (L || 1)) * u * 1.3, y + 0.16, z + ((b[1] - a[1]) / (L || 1)) * u * 1.3, 0.26, 0.08, 2.5, ang, 0x3d322a);
          }
        }
      }
    yield;

    // ---------- остановки, переходы, светофоры ----------
    for (const p of d.p) {
      if (busy()) { yield; tick = performance.now(); }
      const near = this.roadAt(p.x, p.z, 9, 4);
      if (!near) continue;
      const s = near.s, L = Math.hypot(s.bx - s.ax, s.bz - s.az) || 1, dx = (s.bx - s.ax) / L, dz = (s.bz - s.az) / L;
      const cx = s.ax + dx * L * near.t, cz = s.az + dz * L * near.t;
      const sgn = (p.x - cx) * dz - (p.z - cz) * dx >= 0 ? 1 : -1;
      const nx = dz * sgn, nz = -dx * sgn;
      const gy = (x: number, z: number) => (s.br ? this.surface(x, z, 999).y : H(x, z));
      if (p.k === 2 || (p.k === 1 && near.d < s.hw)) {
        if (p.k === 2 && s.cls <= 4) {
          for (let o = -s.hw + 0.6; o < s.hw - 0.3; o += 1.1) {
            const x = cx + dz * o, z = cz - dx * o;
            const v = (a: number, b: number) => { const vx = x + dx * a + dz * b, vz = z + dz * a - dx * b; return [vx, gy(vx, vz) + 0.2, vz]; };
            mark.quad(v(-1.8, 0), v(1.8, 0), v(1.8, 0.55), v(-1.8, 0.55), o % 2.2 > 0 ? 0xf6f6f2 : 0xf0c43a);
          }
          for (const k of [-1, 1]) {
            const x = cx + dz * k * (s.hw + 0.7) + dx * 2.2 * k, z = cz - dx * k * (s.hw + 0.7) + dz * 2.2 * k;
            if (!this.roadAt(x, z, 0.2)) { place("cross", x, gy(x, z), z, Math.atan2(-dx * k, -dz * k)); pole(x, z, 0.1); }
          }
        }
        if (p.k === 1) {
          for (const k of [-1, 1]) {
            let off = s.hw + 0.8;
            let x = cx + dz * k * off, z = cz - dx * k * off;
            for (let tries = 0; tries < 6 && this.roadAt(x, z, 0.3); tries++) { off += 2; x = cx + dz * k * off; z = cz - dx * k * off; }
            if (this.roadAt(x, z, 0.3)) continue;
            const rot = Math.atan2(-dx * k, -dz * k), y = gy(x, z);
            place("signal", x, y, z, rot);
            pole(x, z, 0.14);
            for (let l = 0; l < 3; l++) place("bulb" + (Math.abs(dx) > Math.abs(dz) ? "A" : "B") + l, x, y + 4.86 - l * 0.3, z, rot);
          }
        }
      } else if (p.k === 0 || p.k === 4) {
        let off = s.hw + 2.1;
        const x = cx + nx * off, z = cz + nz * off;
        if (this.roadAt(x, z, 1) || inside(x, z)) continue;
        const rot = Math.atan2(-nx, -nz), y = gy(x, z);
        place("stop", x, y, z, rot);
        pole(x - dx * 1.4 + nx * 0.6, z - dz * 1.4 + nz * 0.6, 0.5); pole(x + dx * 1.4 + nx * 0.6, z + dz * 1.4 + nz * 0.6, 0.5);
        if (p.name) { off -= 0.92; plate(p.name, cx + nx * off, y + 2.9, cz + nz * off, -nx, -nz, 3.4, 0.5, "#f3c01c", "#151515"); }
      }
    }
    yield;
    mesh(road, M.road);
    mesh(side, M.side);
    mesh(mark, M.mark);
    yield;

    // ---------- здания ----------
    const fac = new GB(), gold = new GB();
    const PAL: number[][] = [
      [0xe8e4da, 0xcfc8bb, 0xf0eadf, 0xc9d1d8, 0xe3d3bd, 0xd9d9d9], [0xb5624a, 0xa4533f, 0xf0ece4, 0xc88a64, 0xd9c2a0],
      [0xe9c583, 0xe6b0a0, 0xd9d0b4, 0xc4d4b8, 0xf0d9a8, 0xb8c8dc], [0x9fc3e0, 0x7fa9c8, 0xb8d4dc, 0x6f8fb0], [0xe9e9ec, 0xd8c9b8, 0xc9d8e8, 0xf0e0d0],
      [0x9b7654, 0xc8a882, 0x8c9a78, 0xa8735a, 0x7f98b0, 0xd8d0c0], [0xaeb4ba, 0xc2bba8, 0x9aa6b0], [0xf2e2b8, 0xf0c8a0, 0xe8e8e0, 0xd6e0e8], [0xffffff, 0xfaf4ea, 0xf4d8c8],
      [0x7a9cc0, 0x50708c, 0x8cb0c8], [0xb0aca4, 0x98928a, 0xc0b8aa], [0xd8d8d8, 0x9fc0d8, 0xe0b878], [0xe8b890, 0xd8e0c0, 0xf0d890, 0xc8d8e8, 0xe8c8c8, 0xb86a50],
    ];
    const onion = (x: number, y: number, z: number, r: number) => {
      const prof = [[0.72, 0], [1.02, 0.28], [1.08, 0.6], [0.9, 0.98], [0.52, 1.3], [0.2, 1.55], [0.07, 1.9], [0.001, 2.15]];
      const seg = 12;
      const P = (i: number, a: number) => [x + Math.cos(a) * prof[i][0] * r, y + prof[i][1] * r, z + Math.sin(a) * prof[i][0] * r];
      for (let i = 0; i + 1 < prof.length; i++)
        for (let k = 0; k < seg; k++) {
          const a = (k / seg) * Math.PI * 2, b = ((k + 1) / seg) * Math.PI * 2;
          gold.quad(P(i, b), P(i, a), P(i + 1, a), P(i + 1, b), 0xffffff);
        }
      gold.box(x, y + r * 2.45, z, 0.14 * r, r * 0.8, 0.14 * r, 0, 0xffffff);
      gold.box(x, y + r * 2.55, z, 0.45 * r, 0.12 * r, 0.12 * r, 0, 0xffffff);
    };
    const drum = (x: number, y0: number, z: number, r: number, h: number, col: number, layer = T.CHURCH, seg = 10, r2 = r) => {
      for (let k = 0; k < seg; k++) {
        const a = (k / seg) * Math.PI * 2, b = ((k + 1) / seg) * Math.PI * 2;
        const u = (2 * Math.PI * r) / seg / 3.2 / 4;
        fac.quad([x + Math.cos(b) * r, y0, z + Math.sin(b) * r], [x + Math.cos(a) * r, y0, z + Math.sin(a) * r], [x + Math.cos(a) * r2, y0 + h, z + Math.sin(a) * r2], [x + Math.cos(b) * r2, y0 + h, z + Math.sin(b) * r2],
          col, [[k * u, 0], [(k + 1) * u, 0], [(k + 1) * u, h / 12.2], [k * u, h / 12.2]], layer);
      }
    };
    for (const b of d.b) {
      const pts = b.pts.slice();
      let area2 = 0, cx = 0, cz = 0, base = 1e9, top0 = -1e9;
      for (let k = 0; k < pts.length; k++) {
        const a = pts[k], e = pts[(k + 1) % pts.length];
        area2 += a[0] * e[1] - e[0] * a[1];
        cx += a[0] / pts.length; cz += a[1] / pts.length;
        const g = H(a[0], a[1]);
        base = Math.min(base, g); top0 = Math.max(top0, g);
      }
      if (area2 < 0) pts.reverse();
      let style = b.s, h = b.h, tint = PAL[style][b.seed % PAL[style].length];
      const nm = b.name;
      if (/Высоцкий/.test(nm) && h > 20) { style = T.TOWER; h = Math.max(h, 188); tint = 0x3f5f80; }
      if (/Башня .?Исеть|^Исеть$/.test(nm)) { style = T.GLASS; h = 209; tint = 0x8fc0e8; }
      const temple = /Храм.на.Крови|Всех Святых/i.test(nm), zlat = /Златоуст/.test(nm);
      if (temple) { style = T.CHURCH; h = 24; tint = 0xfdfaf2; }
      if (zlat) { style = T.CHURCH; h = 19; tint = 0xd9a088; }
      if (/Севастьянов/.test(nm)) { style = T.OLD; tint = 0x9fd8a8; }
      const circus = /цирк/i.test(nm) && Math.abs(area2) > 2000;
      if (circus) { style = T.MALL; h = 10; }
      const floorY = (top0 + base) / 2;
      const top = floorY + h;
      const fh = 3.05, gf = Math.min(3.2, h);
      const ground = style === T.PANEL || style === T.BRICK ? T.G_HOME : style === T.STALIN || style === T.OLD || style === T.TOWER || style === T.GLASS || style === T.MALL ? T.G_SHOP : style === T.GARAGE || style === T.CHURCH ? style : T.G_PLAIN;
      const shift = b.seed % 4;
      let longK = -1, longL = 0;
      for (let k = 0; k < pts.length; k++) {
        const a = pts[k], e = pts[(k + 1) % pts.length];
        const L = Math.hypot(e[0] - a[0], e[1] - a[1]);
        if (L > longL) { longL = L; longK = k; }
        const bays = Math.max(1, Math.round(L / 3.2)), u = bays / 4;
        const wall = (y0: number, y1: number, v0: number, v1: number, layer: number, col: number) =>
          fac.quad([e[0], y0, e[1]], [a[0], y0, a[1]], [a[0], y1, a[1]], [e[0], y1, e[1]], col, [[shift / 4, v0], [shift / 4 + u, v0], [shift / 4 + u, v1], [shift / 4, v1]], layer);
        // цоколь до земли
        wall(base - 0.6, floorY, 0, 0.02, T.G_PLAIN, 0x777470);
        const gv = shift + 0;
        wall(floorY, floorY + gf, gv / 4, (gv + 1) / 4, ground, ground === T.G_SHOP ? 0xd8d0c8 : tint);
        if (h > gf) wall(floorY + gf, top, (shift + 1) / 4, (shift + 1 + Math.max(1, Math.round((h - gf) / fh))) / 4, style, tint);
        const nx = (e[1] - a[1]) / (L || 1), nz = -(e[0] - a[0]) / (L || 1);
        const ang = Math.atan2(-(e[1] - a[1]), e[0] - a[0]);
        // парапет и карниз
        if (style !== T.HOUSE && L > 2) solid.box((a[0] + e[0]) / 2 + nx * 0.06, top + 0.25, (a[1] + e[1]) / 2 + nz * 0.06, L + 0.2, 0.55, 0.36, ang, style === T.STALIN || style === T.OLD ? 0xf4efe2 : 0xc9cbd0);
        if ((style === T.STALIN || style === T.OLD) && L > 3 && h > 7) solid.box((a[0] + e[0]) / 2 + nx * 0.15, floorY + gf, (a[1] + e[1]) / 2 + nz * 0.15, L + 0.3, 0.28, 0.4, ang, 0xf4efe2);
        // праздничная иллюминация
        const central = Math.hypot(cx, cz) < 2200;
        if (lod && L > 6 && (style === T.MALL || (central && (style === T.STALIN || style === T.OLD || style === T.PUBLIC))))
          for (let s = 0.5; s < L; s += 0.9) bulbAt(a[0] + ((e[0] - a[0]) * s) / L + nx * 0.4, top - 0.1 - Math.abs(Math.sin((s / 4) * Math.PI)) * 0.6, a[1] + ((e[1] - a[1]) * s) / L + nz * 0.4, style === T.MALL ? Math.floor(s / 4) : 0);
        // балконы и лоджии
        if (lod && (style === T.PANEL || style === T.BRICK) && L > 14 && h > 9 && (b.seed + k) % 5 !== 0) {
          const cols = [0xe8e8e4, 0x9ab4c8, 0xc8b89a, 0x8a9a8a, 0xb86a5a, 0xd8d8d8];
          const floors = Math.min(Math.floor((h - gf) / fh), 16);
          const step = L / bays;
          for (let s = 1; s < bays; s += 3)
            for (let f = 0; f < floors; f++) {
              const t = (s + 0.5) * step / L;
              const x = a[0] + (e[0] - a[0]) * t + nx * 0.4, z = a[1] + (e[1] - a[1]) * t + nz * 0.4, y = floorY + gf + f * fh;
              const cc = cols[(b.seed + s * 7 + f * ((s + b.seed) % 3)) % cols.length];
              solid.box(x, y + 0.55, z, step * 0.86, 1.05, 0.8, ang, cc, false);
              if ((s + f + b.seed) % 3 !== 0) solid.box(x, y + 1.75, z, step * 0.86, 1.35, 0.74, ang, 0x5d7488);
              solid.box(x, y + 2.5, z, step * 0.9, 0.12, 0.9, ang, 0xe6e9ee, false);
            }
        }
        // подъезды
        if (lod && (style === T.PANEL || style === T.BRICK || (style === T.STALIN && b.seed % 2)) && k === longKPre(pts) && L > 16) {
          // двери на дворовой (дальней от дороги) стороне
          let s0 = 1;
          if (this.roadAt((a[0] + e[0]) / 2 + nx * 16, (a[1] + e[1]) / 2 + nz * 16, 6, 4)) s0 = 0;
          const k2 = s0 ? k : opposite(pts, k);
          const A = pts[k2], E = pts[(k2 + 1) % pts.length], L2 = Math.hypot(E[0] - A[0], E[1] - A[1]) || 1;
          const mx = (E[1] - A[1]) / L2, mz = -(E[0] - A[0]) / L2, an = Math.atan2(-(E[1] - A[1]), E[0] - A[0]);
          const count = Math.max(1, Math.floor(L2 / 17));
          for (let p = 0; p < count; p++) {
            const t = (p + 0.5) / count, x = A[0] + (E[0] - A[0]) * t, z = A[1] + (E[1] - A[1]) * t;
            const y = H(x, z);
            solid.box(x + mx * 0.08, y + 1.15, z + mz * 0.08, 1.35, 2.3, 0.14, an, 0x5a3a30);
            solid.box(x + mx * 0.17, y + 1.2, z + mz * 0.17, 0.08, 0.35, 0.04, an, 0xd8d8d8);
            solid.box(x + mx * 0.75, y + 2.65, z + mz * 0.75, 2.4, 0.16, 1.5, an, 0x8a8c90, false);
            solid.box(x + mx * 0.75, y + 2.8, z + mz * 0.75, 2.45, 0.14, 1.55, an, 0xf0f3f7);
            solid.box(x + mx * 1.3 + (E[0] - A[0]) / L2 * 1.6, y + 0.32, z + mz * 1.3 + (E[1] - A[1]) / L2 * 1.6, 1.4, 0.12, 0.5, an, 0x7a5638);
            plate(`подъезд ${p + 1}`, x + mx * 0.17, y + 2.38, z + mz * 0.17, mx, mz, 1.2, 0.22, "#e8e8e8", "#222222");
            bulbAt(x + mx * 0.9, y + 2.5, z + mz * 0.9, 4);
          }
        }
        // адресная табличка
        if (lod && k === longK && b.num && b.street && L > 7)
          plate(`${b.street}, ${b.num}`, a[0] + (e[0] - a[0]) * 0.12 + nx * 0.12, floorY + 2.9, a[1] + (e[1] - a[1]) * 0.12 + nz * 0.12, nx, nz, Math.min(3.2, L * 0.5), 0.4, "#f4f4f0", "#1b3a70");
      }
      // крыша
      const contour = pts.map((p) => new THREE.Vector2(p[0], p[1]));
      if (style === T.HOUSE && pts.length < 12) {
        const rc = [0x7a2f28, 0x2f5c3c, 0x3a4a68, 0x6a6e74, 0xe8ecf2, 0xf2f4f8][b.seed % 6];
        const rh = 1.6 + (b.seed % 3) * 0.4;
        for (let k = 0; k < pts.length; k++) {
          const a = pts[k], e = pts[(k + 1) % pts.length];
          fac.tri([e[0], top, e[1]], [a[0], top, a[1]], [cx, top + rh, cz], rc, [[0, 0], [0.02, 0], [0.01, 0.02]], T.G_PLAIN);
        }
        solid.box(cx + 1, top + rh, cz + 0.6, 0.5, 1.2, 0.5, 0, 0x8a4a3a);
      } else {
        for (const t of THREE.ShapeUtils.triangulateShape(contour, [])) {
          let [i0, i1, i2] = t;
          if ((pts[i2][0] - pts[i0][0]) * (pts[i1][1] - pts[i0][1]) - (pts[i2][1] - pts[i0][1]) * (pts[i1][0] - pts[i0][0]) < 0) [i1, i2] = [i2, i1];
          solid.tri([pts[i0][0], top, pts[i0][1]], [pts[i1][0], top, pts[i1][1]], [pts[i2][0], top, pts[i2][1]], style === T.CHURCH ? 0xdfe6ee : 0xd4d8e0);
        }
        if (lod && h > 9 && Math.abs(area2) > 500 && style !== T.CHURCH) {
          solid.box(cx, top + 1.2, cz, 3.4, 2.4, 3, (b.seed % 7) * 0.4, 0xb0aaa0);
          for (let k = 0; k < 3; k++) solid.box(cx + (k - 1) * 2.2, top + 3, cz + 1, 0.06, 3, 0.06, 0, 0x444444);
        }
      }
      // ---------- особые здания ----------
      if (temple && Math.abs(area2) > 800) {
        const R = Math.sqrt(Math.abs(area2) / 2) * 0.16;
        drum(cx, top, cz, R * 1.5, 16, 0xfdfaf2); onion(cx, top + 16, cz, R * 1.55);
        for (const [dx, dz] of [[1, 1], [1, -1], [-1, 1], [-1, -1]]) { drum(cx + dx * R * 2.4, top, cz + dz * R * 2.4, R * 0.75, 9, 0xfdfaf2); onion(cx + dx * R * 2.4, top + 9, cz + dz * R * 2.4, R * 0.8); }
      } else if (zlat) {
        drum(cx, top, cz, 9, 18, 0xd9a088); drum(cx, top + 18, cz, 7.4, 16, 0xf2e6da); drum(cx, top + 34, cz, 5.6, 13, 0xd9a088); onion(cx, top + 47, cz, 5.2);
      } else if (style === T.CHURCH && Math.abs(area2) > 120) {
        const R = clamp(Math.sqrt(Math.abs(area2) / 2) * 0.17, 1, 4.5);
        drum(cx, top, cz, R, R * 2, 0xffffff); onion(cx, top + R * 2, cz, R * 1.05);
      }
      if (circus) {
        const R = Math.sqrt(Math.abs(area2) / 2 / Math.PI) * 0.9;
        for (let l = 0; l < 5; l++) drum(cx, top + Math.sin((l / 6) * Math.PI / 2) * R * 0.55, cz, R * Math.cos((l / 6) * Math.PI / 2), (Math.sin(((l + 1) / 6) * Math.PI / 2) - Math.sin((l / 6) * Math.PI / 2)) * R * 0.55, 0xc8d0d8, T.TOWER, 24, R * Math.cos(((l + 1) / 6) * Math.PI / 2));
        for (let k = 0; k < 24; k++) for (let l = 0; l < 9; l++) {
          const a = (k / 24) * Math.PI * 2 + l * 0.14, el = (l / 10) * Math.PI / 2;
          solid.box(cx + Math.cos(a) * R * 1.04 * Math.cos(el), top + Math.sin(el) * R * 0.6, cz + Math.sin(a) * R * 1.04 * Math.cos(el), 1.1, 1.1, 0.4, -a, 0xf0f2f5);
        }
      }
      if (/Высоцкий/.test(nm) && h > 100) { solid.box(cx, top + 6, cz, 0.7, 12, 0.7, 0, 0xcccccc); plate("ВЫСОЦКИЙ", cx, top - 4, cz + 15, 0, 1, 18, 2.6, "#10141c", "#ffffff"); }
      if (/(Администрация|Горсовет|городская дума)/i.test(nm) && Math.abs(area2) > 3000) {
        drum(cx, top, cz, 5, 12, 0xf0e0b0, T.STALIN); drum(cx, top + 12, cz, 3, 8, 0xf0e0b0, T.STALIN);
        gold.box(cx, top + 30, cz, 0.6, 20, 0.6, 0, 0xffffff); solid.box(cx, top + 41, cz, 2.2, 2.2, 0.4, 0, 0xc01818);
      }
      if (lod && nm && style !== T.CHURCH && Math.abs(area2) > 160 && longK >= 0) {
        const a = pts[longK], e = pts[(longK + 1) % pts.length];
        const nx = (e[1] - a[1]) / longL, nz = -(e[0] - a[0]) / longL;
        const big = style === T.MALL || Math.abs(area2) > 3000;
        plate(big ? nm.toUpperCase() : nm, (a[0] + e[0]) / 2 + nx * 0.5, floorY + (big ? Math.min(h - 0.8, 7) : 3.5), (a[1] + e[1]) / 2 + nz * 0.5, nx, nz,
          Math.min(longL * 0.85, big ? 16 : 6), big ? 1.7 : 0.6, style === T.MALL ? "#b01e28" : "#232a36", "#ffffff");
      }
      if (busy()) { yield; tick = performance.now(); }
    }
    // вывески заведений на фасадах
    if (lod) {
      const SC: Record<string, string> = { pharmacy: "#0a8a4a", bank: "#0b5cad", cafe: "#5a3320", restaurant: "#6a1a2a", fast_food: "#c22a12", supermarket: "#b01e28", convenience: "#1b6e34" };
      for (const s of d.s.slice(0, 40)) {
        if (busy()) { yield; tick = performance.now(); }
        let best: Edge | null = null, bd = 18, bt = 0;
        for (const e of this.near(s.x, s.z, 18, (cc) => cc.edges)) {
          const dx = e[2] - e[0], dz = e[3] - e[1], L2 = dx * dx + dz * dz || 1, t = clamp(((s.x - e[0]) * dx + (s.z - e[1]) * dz) / L2, 0, 1);
          const dd = Math.hypot(s.x - e[0] - dx * t, s.z - e[1] - dz * t);
          if (dd < bd && L2 > 16) { bd = dd; best = e; bt = t; }
        }
        if (!best) continue;
        const dx = best[2] - best[0], dz = best[3] - best[1], L = Math.hypot(dx, dz);
        const t = clamp(bt, 1.8 / L, 1 - 1.8 / L), x = best[0] + dx * t, z = best[1] + dz * t;
        let nx = dz / L, nz = -dx / L;
        if (inside(x + nx * 0.6, z + nz * 0.6)) { nx = -nx; nz = -nz; }
        plate(s.name, x + nx * 0.22, H(x, z) + 3.25, z + nz * 0.22, nx, nz, 3.2, 0.55, SC[s.kind] || "#2d3142", "#ffffff");
      }
    }
    mesh(fac, M.facade, true, true, true);
    mesh(solid, M.solid, true, true);
    mesh(gold, M.gold, true, false);
    if (signs.used) {
      const tex = new THREE.CanvasTexture(signs.cv);
      tex.colorSpace = THREE.SRGBColorSpace;
      tex.anisotropy = 4;
      const sm = new THREE.MeshBasicMaterial({ map: tex, color: 0xd0d0d0 });
      sm.userData.own = true;
      mesh(signGB, sm, false, false);
    }
    yield;

    // ---------- деревья и дворы ----------
    for (const t of d.t) trees.push([t[0], t[1], 0]);
    for (let x = ox + 12; x < ox + m.chunk; x += lod ? 19 : 34)
      for (let z = oz + 12; z < oz + m.chunk; z += lod ? 19 : 34) {
        const px = x + (rand() - 0.5) * 18, pz = z + (rand() - 0.5) * 18;
        if (rand() < 0.55) trees.push([px, pz, rand() < 0.2 ? 1 : 0]);
      }
    let tc = 0;
    for (const [x, z, kind] of trees) {
      if (busy()) { yield; tick = performance.now(); }
      if (tc > (lod ? 600 : 220)) break;
      if (this.roadAt(x, z, 2, 6) || this.roadAt(x, z, 2.5, 5) || inside(x, z)) continue;
      const s = 0.75 + rand() * 0.55;
      place(kind ? "pine" : "birch", x, H(x, z) - 0.1, z, rand() * 6.3, s);
      pole(x, z, 0.22 * s);
      tc++;
      if (lod && !kind && Math.hypot(x, z) < 900 && rand() < 0.4)
        for (let b = 0; b < 30; b++) { const a = rand() * 6.3, rr = 0.3 + rand() * 1.2; bulbAt(x + Math.cos(a) * rr * s, H(x, z) + (2.8 + rand() * 3) * s, z + Math.sin(a) * rr * s, 4); }
    }
    if (lod)
      for (const b of d.b.filter((q) => (q.s === T.PANEL || q.s === T.BRICK) && q.seed % 4 === 0).slice(0, 14)) {
        const x = b.pts[0][0] + 14, z = b.pts[0][1] + 11;
        if (!this.roadAt(x, z, 5, 6) && !inside(x, z) && !inside(x + 3, z) && !inside(x - 4, z)) { place("play", x, H(x, z), z, 0); pole(x, z, 1.2); pole(x + 3, z, 1.2); }
      }
    this.landmarks(ox, oz, m.chunk, group, solid, place, pole, bulbAt);

    // ---------- инстансы ----------
    const P = this.proto;
    const add = (list: THREE.Matrix4[] | undefined, geo: THREE.BufferGeometry, mat: THREE.Material, cast = false) => {
      if (!list?.length) return;
      const im = new THREE.InstancedMesh(geo, mat, list.length);
      list.forEach((mm, k) => im.setMatrixAt(k, mm));
      im.castShadow = cast;
      im.computeBoundingSphere();
      group.add(im);
      return im;
    };
    add(inst.lamp, P.lamp, M.solid);
    add(inst.lamp, P.lampGlow, M.glow);
    add(inst.birch, P.birch, M.solid, lod > 0);
    add(inst.pine, P.pine, M.solid, lod > 0);
    add(inst.signal, P.signal, M.solid);
    add(inst.stop, P.stop, M.solid, true);
    add(inst.cross, P.cross, M.solid);
    add(inst.post, P.post, M.solid);
    add(inst.play, P.play, M.solid, true);
    for (let k = 0; k < 5; k++) add(inst["car" + k], P.cars[k], M.solid, true);
    for (const ph of ["A", "B"])
      for (let l = 0; l < 3; l++) {
        const im = add(inst["bulb" + ph + l], P.bulb, M.bulb);
        if (!im) continue;
        im.userData = { ph, l };
        const off = new THREE.Color(0x222222);
        for (let k = 0; k < im.count; k++) im.setColorAt(k, off);
        lamps.push(im);
      }
    add(pools, unitPlane, M.pool);
    for (let s = 0; s < 2; s++) {
      if (!garl[s].length) continue;
      const g = new THREE.BufferGeometry();
      g.setAttribute("position", new THREE.Float32BufferAttribute(garl[s], 3));
      g.setAttribute("color", new THREE.Float32BufferAttribute(gcol[s], 3));
      const pt = new THREE.Points(g, s ? M.garland2 : M.garland);
      group.add(pt);
      blink.push(pt);
    }
    c.poles = poles;
    return group;
  }

  /** Точка внутри какого-нибудь здания. */
  inside(x: number, z: number) {
    for (const p of this.near(x, z, 0, (c) => c.polys)) {
      let c = false;
      for (let k = 0, l = p.length - 1; k < p.length; l = k++)
        if (p[k][1] > z !== p[l][1] > z && x < ((p[l][0] - p[k][0]) * (z - p[k][1])) / (p[l][1] - p[k][1]) + p[k][0]) c = !c;
      if (c) return true;
    }
    return false;
  }

  /** Памятники и новогодний городок, которых нет среди контуров зданий. */
  private landmarks(ox: number, oz: number, size: number, group: THREE.Group, _s: GB, _place: unknown,
    pole: (x: number, z: number, r: number) => void, _bulb: unknown) {
    const m = this.meta;
    const geo = (lat: number, lon: number) => [(lon - m.lon0) * 111320 * Math.cos((m.lat0 * Math.PI) / 180), -(lat - m.lat0) * 111320];
    const here = (p: number[]) => p[0] >= ox && p[0] < ox + size && p[1] >= oz && p[1] < oz + size;
    const gb = new GB(), lights: number[] = [], cols: number[] = [];
    const bulb = (x: number, y: number, z: number, c: number[]) => { lights.push(x, y, z); cols.push(...c); };
    // главная ёлка на площади 1905 года
    const tree = geo(56.83755, 60.59655);
    if (here(tree)) {
      const [x, z] = tree, y = this.h(x, z);
      const cone = paint(new THREE.ConeGeometry(8, 24, 20), 0x1f5c35, x, y + 13, z);
      const star = paint(new THREE.OctahedronGeometry(1.3), 0xff2020, x, y + 26, z);
      const me = new THREE.Mesh(merge([cone, star]), this.mats.solid);
      group.add(me);
      pole(x, z, 6);
      const C = [[1, 0.2, 0.2], [1, 0.8, 0.2], [0.3, 0.6, 1], [1, 1, 1]];
      for (let i = 0; i < 900; i++) {
        const t = i / 900, a = i * 0.47, rr = 8.2 * (1 - t);
        bulb(x + Math.cos(a) * rr, y + 1.4 + t * 23.6, z + Math.sin(a) * rr, C[i % 4]);
      }
      // ледяной городок
      for (let k = 0; k < 28; k++) {
        const a = (k / 28) * Math.PI * 2;
        if (k % 7 === 0) continue;
        const wx = x + Math.cos(a) * 17, wz = z + Math.sin(a) * 17;
        gb.box(wx, this.h(wx, wz) + 1.2, wz, 3.4, 2.4 + (k % 2) * 0.9, 0.8, -a + Math.PI / 2, 0xaedcf4);
        pole(wx, wz, 1.3);
        for (let j = -1; j <= 1; j++) bulb(wx - Math.sin(a) * j, this.h(wx, wz) + 2.7 + (k % 2) * 0.9, wz + Math.cos(a) * j, C[(k + j + 4) % 4]);
      }
    }
    // памятник Ленину
    const lenin = geo(56.83712, 60.59752);
    if (here(lenin)) {
      const [x, z] = lenin, y = this.h(x, z);
      gb.box(x, y + 3.5, z, 3.6, 7, 3.6, 0, 0x7a3b36); gb.box(x, y + 8.6, z, 1.2, 3, 0.9, 0, 0x2e342f);
      gb.box(x, y + 10.5, z, 0.65, 0.75, 0.65, 0, 0x2e342f); gb.box(x + 0.9, y + 9.6, z, 1.4, 0.3, 0.3, 0, 0x2e342f);
      pole(x, z, 2.4);
    }
    // памятник Клавиатуре на набережной Исети
    const kb = geo(56.83519, 60.61051);
    if (here(kb)) {
      const [x, z] = kb, y = this.h(x, z);
      for (let a = 0; a < 13; a++) for (let b = 0; b < 5; b++) gb.box(x + (a - 6) * 0.62 + b * 0.15, y + 0.35, z + b * 0.62, 0.5, 0.55, 0.5, 0, 0x9c9c98);
    }
    if (!gb.empty) group.add(new THREE.Mesh(gb.geo(), this.mats.solid));
    if (lights.length) {
      const g = new THREE.BufferGeometry();
      g.setAttribute("position", new THREE.Float32BufferAttribute(lights, 3));
      g.setAttribute("color", new THREE.Float32BufferAttribute(cols, 3));
      group.add(new THREE.Points(g, this.mats.garland));
    }
  }
}

const unitPlane = new THREE.PlaneGeometry(1, 1);
function longKPre(pts: number[][]) {
  let best = 0, bl = 0;
  for (let k = 0; k < pts.length; k++) {
    const a = pts[k], e = pts[(k + 1) % pts.length], L = Math.hypot(e[0] - a[0], e[1] - a[1]);
    if (L > bl + 0.01) { bl = L; best = k; }
  }
  return best;
}
/** Стена, смотрящая в противоположную сторону от k. */
function opposite(pts: number[][], k: number) {
  const dir = (i: number) => { const a = pts[i], e = pts[(i + 1) % pts.length]; return [e[0] - a[0], e[1] - a[1]]; };
  const [x, z] = dir(k);
  let best = k, bv = 0;
  for (let i = 0; i < pts.length; i++) {
    const [u, v] = dir(i), dot = x * u + z * v;
    if (dot < bv) { bv = dot; best = i; }
  }
  return best;
}
