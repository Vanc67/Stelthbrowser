import * as THREE from "three";
import { mergeGeometries } from "three/examples/jsm/utils/BufferGeometryUtils.js";

export const clamp = (v: number, a: number, b: number) => (v < a ? a : v > b ? b : v);
export const lerp = (a: number, b: number, t: number) => a + (b - a) * t;
export const rng = (seed: number) => () => {
  seed = (seed * 16807 + 11) % 2147483647;
  return (seed & 0xffff) / 0x10000;
};

/** Накопитель геометрии: позиции, нормали, цвета, uv и слой текстурного массива. */
export class GB {
  p: number[] = []; n: number[] = []; c: number[] = []; u: number[] = []; l: number[] = [];
  private tmp = new THREE.Color();
  tri(a: number[], b: number[], c: number[], color: number, uv?: number[][], layer = 0) {
    const ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
    const vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
    let nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
    const len = Math.hypot(nx, ny, nz) || 1;
    nx /= len; ny /= len; nz /= len;
    this.tmp.setHex(color);
    const v = [a, b, c];
    for (let i = 0; i < 3; i++) {
      this.p.push(v[i][0], v[i][1], v[i][2]);
      this.n.push(nx, ny, nz);
      this.c.push(this.tmp.r, this.tmp.g, this.tmp.b);
      if (uv) this.u.push(uv[i][0], uv[i][1]); else this.u.push(v[i][0] / 8, v[i][2] / 8);
      this.l.push(layer);
    }
  }
  quad(a: number[], b: number[], c: number[], d: number[], color: number, uv?: number[][], layer = 0) {
    this.tri(a, b, c, color, uv && [uv[0], uv[1], uv[2]], layer);
    this.tri(a, c, d, color, uv && [uv[0], uv[2], uv[3]], layer);
  }
  /** Коробка с центром (x, y, z), повёрнутая вокруг Y; ось X коробки смотрит вдоль (cos, -sin). */
  box(x: number, y: number, z: number, w: number, h: number, d: number, rot: number, color: number, noBottom = true) {
    const cs = Math.cos(rot), sn = Math.sin(rot);
    const P = (lx: number, ly: number, lz: number) => [x + lx * cs + lz * sn, y + ly, z - lx * sn + lz * cs];
    const a = w / 2, b = h / 2, e = d / 2;
    this.quad(P(-a, -b, e), P(a, -b, e), P(a, b, e), P(-a, b, e), color);
    this.quad(P(a, -b, -e), P(-a, -b, -e), P(-a, b, -e), P(a, b, -e), color);
    this.quad(P(a, -b, e), P(a, -b, -e), P(a, b, -e), P(a, b, e), color);
    this.quad(P(-a, -b, -e), P(-a, -b, e), P(-a, b, e), P(-a, b, -e), color);
    this.quad(P(-a, b, e), P(a, b, e), P(a, b, -e), P(-a, b, -e), color);
    if (!noBottom) this.quad(P(-a, -b, -e), P(a, -b, -e), P(a, -b, e), P(-a, -b, e), color);
  }
  geo(withLayer = false) {
    const g = new THREE.BufferGeometry();
    const nrm = new Int8Array(this.n.length), col = new Uint16Array(this.c.length);
    for (let i = 0; i < nrm.length; i++) { nrm[i] = this.n[i] * 127; col[i] = Math.min(1, this.c[i]) * 65535; }
    g.setAttribute("position", new THREE.Float32BufferAttribute(this.p, 3));
    g.setAttribute("normal", new THREE.BufferAttribute(nrm, 3, true));
    g.setAttribute("color", new THREE.BufferAttribute(col, 3, true));
    g.setAttribute("uv", new THREE.Float32BufferAttribute(this.u, 2));
    if (withLayer) g.setAttribute("layer", new THREE.BufferAttribute(new Uint8Array(this.l), 1));
    g.computeBoundingSphere();
    // после отправки в видеокарту копия в оперативной памяти не нужна
    for (const a of Object.values(g.attributes) as THREE.BufferAttribute[])
      a.onUpload(function (this: THREE.BufferAttribute) { (this as { array: unknown }).array = null; });
    return g;
  }
  get empty() { return this.p.length === 0; }
}

/** Красит геометрию в один цвет (для последующего объединения). */
export function paint(g: THREE.BufferGeometry, color: number, x = 0, y = 0, z = 0, rx = 0, ry = 0, rz = 0) {
  const geo = g.index ? g.toNonIndexed() : g;
  geo.applyMatrix4(new THREE.Matrix4().compose(new THREE.Vector3(x, y, z),
    new THREE.Quaternion().setFromEuler(new THREE.Euler(rx, ry, rz)), new THREE.Vector3(1, 1, 1)));
  const c = new THREE.Color(color), n = geo.attributes.position.count, arr = new Float32Array(n * 3);
  for (let i = 0; i < n; i++) arr.set([c.r, c.g, c.b], i * 3);
  geo.setAttribute("color", new THREE.BufferAttribute(arr, 3));
  if (!geo.attributes.uv) geo.setAttribute("uv", new THREE.BufferAttribute(new Float32Array(n * 2), 2));
  return geo;
}
export const merge = (list: THREE.BufferGeometry[]) => mergeGeometries(list, false)!;

/** Объединяет все меши группы по материалам (кроме помеченных userData.keep) — меньше вызовов отрисовки. */
export function flatten(group: THREE.Group) {
  group.updateMatrixWorld(true);
  const inv = group.matrixWorld.clone().invert();
  const by = new Map<THREE.Material, THREE.BufferGeometry[]>();
  const drop: THREE.Object3D[] = [];
  const walk = (o: THREE.Object3D) => {
    if (o.userData.keep) return;
    if (o instanceof THREE.Mesh) {
      const g = (o.geometry.index ? o.geometry.toNonIndexed() : o.geometry.clone()) as THREE.BufferGeometry;
      for (const k of Object.keys(g.attributes)) if (!["position", "normal", "uv"].includes(k)) g.deleteAttribute(k);
      if (!g.attributes.uv) g.setAttribute("uv", new THREE.BufferAttribute(new Float32Array(g.attributes.position.count * 2), 2));
      g.applyMatrix4(inv.clone().multiply(o.matrixWorld));
      const m = o.material as THREE.Material;
      if (!by.has(m)) by.set(m, []);
      by.get(m)!.push(g);
      drop.push(o);
    }
    o.children.forEach(walk);
  };
  group.children.forEach(walk);
  drop.forEach((o) => o.removeFromParent());
  by.forEach((list, m) => {
    const mesh = new THREE.Mesh(merge(list), m);
    mesh.castShadow = !m.transparent;
    group.add(mesh);
  });
  return group;
}

export function canvasTex(w: number, h: number, draw: (c: CanvasRenderingContext2D) => void, repeat = false) {
  const cv = document.createElement("canvas");
  cv.width = w; cv.height = h;
  const c = cv.getContext("2d")!;
  draw(c);
  const t = new THREE.CanvasTexture(cv);
  t.colorSpace = THREE.SRGBColorSpace;
  t.anisotropy = 4;
  if (repeat) t.wrapS = t.wrapT = THREE.RepeatWrapping;
  return t;
}
