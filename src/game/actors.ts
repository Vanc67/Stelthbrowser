import * as THREE from "three";
import { World, Graph } from "./world";
import { paint, merge, flatten } from "./util";
import { SPECS, buildVehicle } from "./vehicles";

const mat = new THREE.MeshLambertMaterial({ vertexColors: true });
const pick = <T,>(a: T[]) => a[Math.floor(Math.random() * a.length)];

// ---------- человек ----------
export type Person = THREE.Group & { userData: { legs: THREE.Object3D[]; arms: THREE.Object3D[] } };
export function buildPerson(): Person {
  const coat = pick([0x1d2a44, 0x7a1f24, 0x222326, 0x3f5c3a, 0x6b4a2f, 0x8a8f98, 0xc87f2a, 0x4a2f5c, 0x1f6f78]);
  const pants = pick([0x1a1c22, 0x2a3348, 0x3a332c]), hat = pick([0xc0261c, 0x202226, 0xe8e8e8, 0x2a5da8, 0x6a7a3a]), skin = pick([0xd9a689, 0xc98f70, 0xe3b69a]);
  const g = new THREE.Group() as Person;
  const lathe = (p: number[][], c: number, y: number, sz = 0.68) => {
    const geo = new THREE.LatheGeometry(p.map((q) => new THREE.Vector2(q[0], q[1])), 14);
    geo.scale(1, 1, sz);
    return paint(geo, c, 0, y, 0);
  };
  const sph = (r: number, c: number, x: number, y: number, z: number) => paint(new THREE.SphereGeometry(r, 12, 9), c, x, y, z);
  const cap = (r: number, l: number, c: number, x: number, y: number, z: number) => paint(new THREE.CapsuleGeometry(r, l, 4, 10), c, x, y, z);
  const body = merge([
    lathe([[0.001, 0], [0.19, 0], [0.175, 0.18], [0.165, 0.3], [0.215, 0.52], [0.2, 0.62], [0.07, 0.68], [0.001, 0.69]], coat, 0.82),
    cap(0.055, 0.04, skin, 0, 1.53, 0), sph(0.115, skin, 0, 1.64, 0),
    paint(new THREE.SphereGeometry(0.128, 12, 8, 0, Math.PI * 2, 0, Math.PI * 0.52), hat, 0, 1.665, -0.01), sph(0.038, 0xf0f0f0, 0, 1.8, -0.01),
    paint(new THREE.TorusGeometry(0.085, 0.035, 8, 14), hat, 0, 1.5, 0, Math.PI / 2),
    sph(0.014, 0x221a16, -0.04, 1.65, 0.108), sph(0.014, 0x221a16, 0.04, 1.65, 0.108), sph(0.022, skin, 0, 1.62, 0.115),
  ]);
  g.add(new THREE.Mesh(body, mat));
  const legs: THREE.Object3D[] = [], arms: THREE.Object3D[] = [];
  for (const k of [-1, 1]) {
    const leg = new THREE.Mesh(merge([cap(0.078, 0.66, pants, 0, -0.4, 0), cap(0.066, 0.13, 0x2a1d16, 0, -0.82, 0.055).clone()]), mat);
    leg.position.set(k * 0.095, 0.9, 0);
    const arm = new THREE.Mesh(merge([cap(0.058, 0.48, coat, 0, -0.28, 0), sph(0.047, 0x333338, 0, -0.6, 0)]), mat);
    arm.position.set(k * 0.245, 1.39, 0);
    arm.rotation.z = k * 0.09;
    g.add(leg, arm);
    legs.push(leg); arms.push(arm);
  }
  g.userData = { legs, arms };
  g.traverse((o) => (o.castShadow = true));
  return g;
}
export function walkPose(p: Person, phase: number, amp = 0.55) {
  const s = Math.sin(phase) * amp;
  p.userData.legs[0].rotation.x = s; p.userData.legs[1].rotation.x = -s;
  p.userData.arms[0].rotation.x = -s * 0.8; p.userData.arms[1].rotation.x = s * 0.8;
}
export function sitPose(p: Person) {
  p.userData.legs.forEach((l) => (l.rotation.x = -1.45));
  p.userData.arms.forEach((a) => (a.rotation.x = -0.5));
}

// ---------- граф дорог ----------
export class Net {
  X: Float32Array; Z: Float32Array; L: Float32Array;
  adj: { to: number; e: number; fwd: boolean }[][];
  E: Int32Array | number[];
  private cells = new Map<string, number[]>();
  names: string[];
  constructor(g: Graph) {
    const n = g.n.length / 3;
    this.X = new Float32Array(n); this.Z = new Float32Array(n); this.L = new Float32Array(n);
    for (let i = 0; i < n; i++) { this.X[i] = g.n[i * 3] / 10; this.Z[i] = g.n[i * 3 + 1] / 10; this.L[i] = g.n[i * 3 + 2] / 10; }
    this.E = g.e; this.names = g.names;
    this.adj = Array.from({ length: n }, () => []);
    for (let e = 0; e < g.e.length / 7; e++) {
      const a = g.e[e * 7], b = g.e[e * 7 + 1];
      this.adj[a].push({ to: b, e, fwd: true });
      this.adj[b].push({ to: a, e, fwd: false });
      const k = Math.floor((this.X[a] + this.X[b]) / 800) + "_" + Math.floor((this.Z[a] + this.Z[b]) / 800);
      if (!this.cells.has(k)) this.cells.set(k, []);
      this.cells.get(k)!.push(e);
    }
  }
  a(e: number) { return this.E[e * 7]; }
  b(e: number) { return this.E[e * 7 + 1]; }
  cls(e: number) { return this.E[e * 7 + 2]; }
  ow(e: number) { return this.E[e * 7 + 3]; }
  w(e: number) { return this.E[e * 7 + 4] / 10; }
  name(e: number) { return this.names[this.E[e * 7 + 5]]; }
  lanes(e: number) { return this.E[e * 7 + 6]; }
  len(e: number) { return Math.hypot(this.X[this.b(e)] - this.X[this.a(e)], this.Z[this.b(e)] - this.Z[this.a(e)]); }
  edgesNear(x: number, z: number, r: number) {
    const out: number[] = [];
    for (let i = Math.floor((x - r) / 400); i <= Math.floor((x + r) / 400); i++)
      for (let j = Math.floor((z - r) / 400); j <= Math.floor((z + r) / 400); j++) {
        const l = this.cells.get(i + "_" + j);
        if (l) for (const e of l) out.push(e);
      }
    return out;
  }
  nearestNode(x: number, z: number, filter?: (e: number) => boolean) {
    for (const r of [300, 1200, 5000, 40000]) {
      let best = -1, bd = 1e18;
      for (const e of this.edgesNear(x, z, r)) {
        if (filter && !filter(e)) continue;
        for (const n of [this.a(e), this.b(e)]) {
          const d = (this.X[n] - x) ** 2 + (this.Z[n] - z) ** 2;
          if (d < bd) { bd = d; best = n; }
        }
      }
      if (best >= 0) return best;
    }
    return 0;
  }
  /** A* по дорогам; встречное одностороннее дорого, но возможно. */
  route(from: number, to: number) {
    const g = new Map<number, number>([[from, 0]]), prev = new Map<number, number>();
    const heap: [number, number][] = [[0, from]];
    const push = (f: number, n: number) => {
      heap.push([f, n]);
      let i = heap.length - 1;
      while (i > 0) { const p = (i - 1) >> 1; if (heap[p][0] <= heap[i][0]) break; [heap[p], heap[i]] = [heap[i], heap[p]]; i = p; }
    };
    const pop = () => {
      const top = heap[0], last = heap.pop()!;
      if (heap.length) {
        heap[0] = last;
        let i = 0;
        for (;;) {
          let m = i;
          const l = i * 2 + 1, r = l + 1;
          if (l < heap.length && heap[l][0] < heap[m][0]) m = l;
          if (r < heap.length && heap[r][0] < heap[m][0]) m = r;
          if (m === i) break;
          [heap[m], heap[i]] = [heap[i], heap[m]]; i = m;
        }
      }
      return top;
    };
    const done = new Set<number>();
    let found = false;
    while (heap.length && done.size < 60000) {
      const [, n] = pop();
      if (n === to) { found = true; break; }
      if (done.has(n)) continue;
      done.add(n);
      for (const k of this.adj[n]) {
        const cost = g.get(n)! + this.len(k.e) * (this.ow(k.e) && !k.fwd ? 5 : 1) * (1 + this.cls(k.e) * 0.08);
        if (cost < (g.get(k.to) ?? 1e18)) {
          g.set(k.to, cost); prev.set(k.to, n);
          push(cost + Math.hypot(this.X[k.to] - this.X[to], this.Z[k.to] - this.Z[to]), k.to);
        }
      }
    }
    if (!found) return [];
    const path: number[][] = [];
    for (let n: number | undefined = to; n !== undefined; n = prev.get(n)) path.push([this.X[n], this.Z[n]]);
    return path.reverse();
  }
}

// ---------- светофоры ----------
/** 0 — красный, 1 — жёлтый, 2 — зелёный. ph: "A" — улицы восток–запад, "B" — север–юг. */
export function signalState(t: number, ph: string) {
  const c = (t + (ph === "A" ? 0 : 15)) % 30;
  return c < 12 ? 2 : c < 15 ? 1 : 0;
}

type Mover = {
  obj: THREE.Object3D; net: Net; e: number; fwd: boolean; s: number; v: number; max: number; lane: number; x: number; z: number; y: number; h: number;
  r: number; len: number; stuck: number; kx: number; kz: number; spin: number; tram: boolean;
};
type Ped = { obj: Person; e: number; s: number; dir: number; side: number; v: number; phase: number; wait: number };
export type Player = { x: number; z: number; y: number; r: number; speed: number };

function protoCar(i: number, color: number) {
  const v = buildVehicle(SPECS[i], color, false);
  v.group.traverse((o) => (o.userData.keep = false));
  const g = flatten(v.group);
  g.traverse((o) => (o.castShadow = o instanceof THREE.Mesh && !(o.material as THREE.Material).transparent));
  return g;
}

function tramModel() {
  const g = new THREE.Group();
  const geo: THREE.BufferGeometry[] = [];
  const box = (w: number, h: number, d: number, c: number, x: number, y: number, z: number) => geo.push(paint(new THREE.BoxGeometry(w, h, d), c, x, y, z));
  box(2.5, 0.9, 15, 0xd2261e, 0, 0.95, 0); box(2.46, 1.25, 14.7, 0x22303e, 0, 2.02, 0); box(2.52, 0.55, 15, 0xf0f0ec, 0, 2.92, 0); box(1.6, 0.25, 8, 0x8a8e94, 0, 3.3, 0);
  for (let z = -7; z <= 7; z += 1.55) box(2.54, 1.3, 0.12, 0xf0f0ec, 0, 2.02, z);
  for (const z of [-5, 5]) box(1.9, 0.55, 2.4, 0x2a2a2c, 0, 0.35, z);
  for (const k of [-0.8, 0.8]) box(0.35, 0.18, 0.1, 0xffffcc, k, 0.85, 7.53);
  box(0.06, 1.1, 0.06, 0x333333, 0, 3.9, 1);
  g.add(new THREE.Mesh(merge(geo), mat));
  g.children[0].castShadow = true;
  return g;
}

export class Actors {
  group = new THREE.Group();
  cars: Mover[] = [];
  peds: Ped[] = [];
  private protos: THREE.Group[];
  private busProto: THREE.Group;
  private tramProto = tramModel();
  maxCars = 26;
  maxPeds = 40;
  maxTrams = 3;
  honk = 0;
  private timer = 0;
  constructor(private world: World, public road: Net, public tram: Net) {
    this.protos = [protoCar(2, 0xc4c8ce), protoCar(2, 0xf2f2f2), protoCar(2, 0x8a1c1c), protoCar(2, 0x1c2430), protoCar(1, 0x8d939b), protoCar(1, 0x24457a), protoCar(0, 0x101216), protoCar(2, 0xf2c40c)];
    this.busProto = protoCar(5, 0xf08a10);
  }

  private spawnMover(px: number, pz: number, tram: boolean, anywhere: boolean) {
    const net = tram ? this.tram : this.road;
    const list = net.edgesNear(px, pz, 320);
    if (!list.length) return;
    for (let tries = 0; tries < 12; tries++) {
      const e = pick(list);
      if (!tram && (net.cls(e) > 3 ? Math.random() < 0.75 : false)) continue;
      if (net.len(e) < 6) continue;
      const a = net.a(e), x = net.X[a], z = net.Z[a], d = Math.hypot(x - px, z - pz);
      if (d > 320 || d < (anywhere ? 25 : 110)) continue;
      if (this.cars.some((c) => Math.hypot(c.x - x, c.z - z) < (tram ? 40 : 14))) continue;
      const fwd = net.ow(e) || tram ? true : Math.random() < 0.5;
      const bus = !tram && net.cls(e) <= 2 && Math.random() < 0.1;
      const obj = (tram ? this.tramProto : bus ? this.busProto : pick(this.protos)).clone();
      const lanes = net.ow(e) ? net.lanes(e) : Math.max(1, Math.floor(net.lanes(e) / 2));
      const m: Mover = { obj, net, e, fwd, s: 0, v: 6, max: tram ? 10 : bus ? 11 : 11 + Math.random() * 6, lane: Math.floor(Math.random() * Math.min(3, lanes)),
        x, z, y: 0, h: 0, r: tram ? 1.4 : bus ? 1.35 : 1.0, len: tram ? 15 : bus ? 12 : 4.6, stuck: 0, kx: 0, kz: 0, spin: 0, tram };
      const t = this.target(m);
      m.x = t[0]; m.z = t[1]; m.h = t[2]; m.y = this.world.h(m.x, m.z);
      obj.position.set(m.x, m.y, m.z);
      this.group.add(obj);
      this.cars.push(m);
      return;
    }
  }

  private target(m: Mover) {
    const net = m.net, a = m.fwd ? net.a(m.e) : net.b(m.e), b = m.fwd ? net.b(m.e) : net.a(m.e);
    const dx = net.X[b] - net.X[a], dz = net.Z[b] - net.Z[a], L = Math.hypot(dx, dz) || 1, t = Math.min(1, m.s / L);
    let off = 0;
    if (!m.tram) {
      const w = net.w(m.e);
      if (net.ow(m.e)) { const n = Math.max(1, net.lanes(m.e)); off = -w / 2 + (Math.min(m.lane, n - 1) + 0.5) * (w / n); }
      else { const n = Math.max(1, Math.floor(net.lanes(m.e) / 2)); off = (Math.min(m.lane, n - 1) + 0.5) * (w / 2 / n); }
    }
    return [net.X[a] + dx * t - (dz / L) * off, net.Z[a] + dz * t + (dx / L) * off, Math.atan2(dx, dz), net.L[a] + (net.L[b] - net.L[a]) * t, dx / L, dz / L, L, b];
  }

  private spawnPed(px: number, pz: number, anywhere: boolean) {
    const net = this.road, list = net.edgesNear(px, pz, 130).filter((e) => net.cls(e) >= 1 && net.len(e) > 8);
    if (!list.length) return;
    for (let tries = 0; tries < 8; tries++) {
      const e = pick(list), s = Math.random() * net.len(e), side = net.ow(e) || Math.random() < 0.5 ? 1 : -1;
      const [x, z] = this.pedPos(e, s, side);
      const d = Math.hypot(x - px, z - pz);
      if (d > 140 || d < (anywhere ? 6 : 45) || this.world.roadAt(x, z, 0.3)) continue;
      const obj = buildPerson();
      obj.position.set(x, this.world.h(x, z) + 0.1, z);
      obj.scale.setScalar(0.92 + Math.random() * 0.12);
      this.group.add(obj);
      this.peds.push({ obj, e, s, side, dir: Math.random() < 0.5 ? -1 : 1, v: 0.9 + Math.random() * 0.6, phase: Math.random() * 6, wait: 0 });
      return;
    }
  }

  pedPos(e: number, s: number, side: number) {
    const net = this.road, a = net.a(e), b = net.b(e);
    const dx = net.X[b] - net.X[a], dz = net.Z[b] - net.Z[a], L = Math.hypot(dx, dz) || 1, off = side * (net.w(e) / 2 + 1.5);
    return [net.X[a] + (dx * s) / L - (dz / L) * off, net.Z[a] + (dz * s) / L + (dx / L) * off, dx / L, dz / L];
  }

  clear() {
    this.cars.forEach((c) => this.group.remove(c.obj));
    this.peds.forEach((p) => this.removePed(p));
    this.cars = []; this.peds = [];
  }
  private removePed(p: Ped) {
    this.group.remove(p.obj);
    p.obj.traverse((o) => o instanceof THREE.Mesh && o.geometry.dispose());
  }

  update(dt: number, t: number, player: Player, anywhere: boolean) {
    const { x: px, z: pz } = player;
    this.timer += dt;
    if (this.timer > 0.15 || anywhere) {
      this.timer = 0;
      const trams = this.cars.filter((c) => c.tram).length;
      for (let i = 0; i < (anywhere ? 40 : 2); i++) {
        if (this.cars.length - this.cars.filter((c) => c.tram).length < this.maxCars) this.spawnMover(px, pz, false, anywhere);
        if (this.peds.length < this.maxPeds) this.spawnPed(px, pz, anywhere);
      }
      if (trams < this.maxTrams) this.spawnMover(px, pz, true, anywhere);
    }
    const world = this.world;
    const signals: number[][] = [];
    for (const c of world.chunks.values()) if (c.data) for (const p of c.data.p) if (p.k === 1 && Math.abs(p.x - px) < 450 && Math.abs(p.z - pz) < 450) signals.push([p.x, p.z]);

    for (let i = this.cars.length - 1; i >= 0; i--) {
      const m = this.cars[i];
      if (Math.hypot(m.x - px, m.z - pz) > 380) { this.group.remove(m.obj); this.cars.splice(i, 1); continue; }
      let tg = this.target(m);
      const [, , , , dx, dz, L, endNode] = tg;
      let want = m.max;
      const ahead = (ox: number, oz: number, len: number) => {
        const rx = ox - m.x, rz = oz - m.z, f = rx * dx + rz * dz, side = Math.abs(rz * dx - rx * dz);
        if (f > 0 && f < 9 + m.v * 1.2 + (m.len + len) / 2 && side < 2.2) want = Math.min(want, Math.max(0, (f - (m.len + len) / 2 - 2) * 0.9));
      };
      for (const o of this.cars) if (o !== m && Math.cos(o.h - m.h) > -0.3) ahead(o.x, o.z, o.len);
      const before = want;
      ahead(px, pz, player.r * 4);
      if (want < before && want < 1 && player.speed < 2 && m.stuck > 2.5 && this.honk <= 0) this.honk = 1;
      // светофор
      if (!m.tram && L - m.s < 28 && L - m.s > 7) {
        const nx = m.net.X[endNode], nz = m.net.Z[endNode];
        if (signals.some((s) => Math.abs(s[0] - nx) < 14 && Math.abs(s[1] - nz) < 14) && signalState(t, Math.abs(dx) > Math.abs(dz) ? "A" : "B") !== 2)
          want = Math.min(want, Math.max(0, (L - m.s - 10) * 0.7));
      }
      m.stuck = m.v < 0.5 ? m.stuck + dt : 0;
      if (m.stuck > 25) { this.group.remove(m.obj); this.cars.splice(i, 1); continue; }
      if (m.stuck > 9 && Math.hypot(m.x - px, m.z - pz) > 12) want = 3;
      m.v += Math.max(-9 * dt, Math.min(2.5 * dt, want - m.v));
      m.s += m.v * dt;
      if (m.s >= L) {
        const net = m.net;
        const opts = net.adj[endNode].filter((k) => k.e !== m.e && (!net.ow(k.e) || k.fwd || m.tram));
        const straight = opts.filter((k) => {
          const vx = net.X[k.to] - net.X[endNode], vz = net.Z[k.to] - net.Z[endNode];
          return (vx * dx + vz * dz) / (Math.hypot(vx, vz) || 1) > (m.tram ? 0.5 : -0.3);
        });
        const pool = straight.length ? straight : opts;
        const major = pool.filter((k) => net.cls(k.e) <= 3);
        const nx = pool.length ? pick(major.length && Math.random() < 0.8 ? major : pool) : null;
        if (!nx) { this.group.remove(m.obj); this.cars.splice(i, 1); continue; }
        m.s -= L; m.e = nx.e; m.fwd = nx.fwd;
        tg = this.target(m);
      }
      tg = this.target(m);
      // плавное движение к целевой точке полосы
      const k = 1 - Math.exp(-dt * 7);
      m.x += dx * m.v * dt; m.z += dz * m.v * dt;
      m.x += (tg[0] - m.x) * k + m.kx * dt; m.z += (tg[1] - m.z) * k + m.kz * dt;
      m.kx *= Math.exp(-dt * 3); m.kz *= Math.exp(-dt * 3);
      let dh = tg[2] - m.h;
      dh = Math.atan2(Math.sin(dh), Math.cos(dh));
      m.h += dh * (1 - Math.exp(-dt * (m.tram ? 3 : 5))) + m.spin * dt;
      m.spin *= Math.exp(-dt * 4);
      const gy = tg[3] > 0.05 ? world.h(m.x, m.z) + tg[3] + 0.14 : world.h(m.x, m.z) + 0.16;
      m.y += (gy - m.y) * (1 - Math.exp(-dt * 12));
      m.obj.position.set(m.x, m.y, m.z);
      const fy = world.h(m.x + dx * 2, m.z + dz * 2) - world.h(m.x - dx * 2, m.z - dz * 2);
      m.obj.rotation.set(-Math.atan2(fy, 4), m.h, 0, "YXZ");
    }

    for (let i = this.peds.length - 1; i >= 0; i--) {
      const p = this.peds[i], net = this.road;
      if (Math.hypot(p.obj.position.x - px, p.obj.position.z - pz) > 170) { this.removePed(p); this.peds.splice(i, 1); continue; }
      if (p.wait > 0) { p.wait -= dt; walkPose(p.obj, 0); continue; }
      let ns = p.s + p.dir * p.v * dt, e = p.e, side = p.side, dir = p.dir;
      const L = net.len(e);
      if (ns > L || ns < 0) {
        const node = ns > L ? net.b(e) : net.a(e);
        const opts = net.adj[node].filter((k) => k.e !== e && net.cls(k.e) >= 1);
        let ok = false;
        for (const k of opts.sort(() => Math.random() - 0.5)) {
          const nd = k.fwd ? 1 : -1, s2 = k.fwd ? 0.1 : net.len(k.e) - 0.1;
          for (const sd of net.ow(k.e) ? [1] : [side, -side]) {
            const q = this.pedPos(k.e, s2, sd);
            if (Math.hypot(q[0] - p.obj.position.x, q[1] - p.obj.position.z) < 4) { e = k.e; dir = nd; side = sd; ns = s2; ok = true; break; }
          }
          if (ok) break;
        }
        if (!ok) { p.dir = -p.dir; continue; }
      }
      const [x, z, tx, tz] = this.pedPos(e, ns, side);
      // на проезжую часть не выходим — разворачиваемся на тротуаре
      if (world.roadAt(x, z, 0.25)) { p.dir = -p.dir; p.wait = Math.random() * 1.5; continue; }
      p.e = e; p.s = ns; p.dir = dir; p.side = side;
      p.phase += dt * p.v * 4.6;
      const k = 1 - Math.exp(-dt * 8);
      p.obj.position.x += (x - p.obj.position.x) * k;
      p.obj.position.z += (z - p.obj.position.z) * k;
      p.obj.position.y = world.h(p.obj.position.x, p.obj.position.z) + 0.1;
      p.obj.rotation.y = Math.atan2(tx * dir, tz * dir);
      walkPose(p.obj, p.phase);
      // отскочить от машины игрока
      const ddx = p.obj.position.x - px, ddz = p.obj.position.z - pz, d = Math.hypot(ddx, ddz);
      if (d < player.r + 1.2 && d > 0.01) { p.obj.position.x += (ddx / d) * (player.r + 1.2 - d); p.obj.position.z += (ddz / d) * (player.r + 1.2 - d); }
    }
    this.honk -= dt;
  }
}
